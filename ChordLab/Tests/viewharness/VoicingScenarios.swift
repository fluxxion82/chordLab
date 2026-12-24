import AppKit
import SwiftUI

// MARK: - The voicing popover's note rows (move a note plan Task 7)

extension Scenario {
  /// The note-row modes, one run each: they draw the popover's content alone, not the window.
  static let voicingRows: [Scenario] = {
    let one = [ViewHarness.sizes[0]]
    let modes: [(String, @MainActor (Harness) -> Void)] = [
      ("voicing-rows", { $0.checkVoicingRows() }),
      ("voicing-rows-actions", { $0.checkVoicingRowsActions() }),
      ("voicing-rows-auto-to-manual", { $0.checkVoicingRowsAutoToManual() }),
      ("voicing-rows-large-text", { $0.checkVoicingRowsLargeText() }),
    ]
    return modes.map { name, run in Scenario.custom(name: name, sizes: one) { h, _ in run(h) } }
  }()
}

/// One chord's voicing as the engine writes it in the snapshot: what the stub answers a command with. The values below
/// are the engine's own answers to the same commands (json_api, `moveChordNote`, `setInversion`, `setOctave`,
/// `resetVoicing`) on the same chords.
struct EngineVoicing {
  var inversion = 0
  var octave = 0
  var manual = true
  let moves: [Int]
  let voicing: [Int]
  let names: [String]
  let tones: [Int]

  /// C (event 5 of snapshot-moved-notes, its third down: 52 60 67) after each command.
  static let thirdHome = EngineVoicing(moves: [0, 0, 0], voicing: [60, 64, 67], names: ["C4", "E4", "G4"], tones: [0, 1, 2])
  static let thirdUp = EngineVoicing(moves: [0, 1, 0], voicing: [60, 67, 76], names: ["C4", "G4", "E5"], tones: [0, 2, 1])
  static let firstInversion = EngineVoicing(inversion: 1, moves: [0, -1, 0], voicing: [52, 67, 72],
                                            names: ["E3", "G4", "C5"], tones: [1, 2, 0])
  static let octaveUp = EngineVoicing(octave: 1, moves: [0, -1, 0], voicing: [64, 72, 79], names: ["E4", "C5", "G5"],
                                      tones: [1, 0, 2])
  static let auto = EngineVoicing(manual: false, moves: [0, 0, 0], voicing: [60, 64, 67], names: ["C4", "E4", "G4"],
                                  tones: [0, 1, 2])
  /// D major in the same place, as built.
  static let dMajor = EngineVoicing(manual: false, moves: [0, 0, 0], voicing: [62, 66, 69], names: ["D4", "F#4", "A4"],
                                    tones: [0, 1, 2])
  /// G (event 2 of snapshot-contrary, which Contrary set to 71 74 79) with its third moved down: hand-set from the
  /// inversion that sounded.
  static let contraryThirdDown = EngineVoicing(inversion: 1, moves: [0, -1, 0], voicing: [59, 74, 79],
                                               names: ["B3", "D5", "G5"], tones: [1, 2, 0])

  func write(into event: inout [String: Any]) {
    event["inversion"] = inversion
    event["octave"] = octave
    event["manualVoicing"] = manual
    event["toneMoves"] = moves
    event["voicing"] = voicing
    event["voicingNames"] = names
    event["voicingTones"] = tones
  }
}

/// A state on one fixture, lineage "doc-1", whose stub shell answers each command inside the send as `reply` says.
@MainActor final class VoicingRig {
  enum Reply {
    /// The plug-in stays silent.
    case nothing
    /// Applied: event `eventId` voiced so, at the next revision.
    case applied(EngineVoicing)
    /// Accepted, nothing changed: the same snapshot at the same revision.
    case unchanged
    case refused
  }

  let shell = ShellStub()
  let state: ChordLabState
  let eventId: Int
  var reply = Reply.nothing
  private var object: [String: Any]

  init(_ h: Harness, _ fixture: String, eventId: Int, edit: (inout [String: Any]) -> Void = { _ in }) {
    let shell = self.shell
    state = ChordLabState(sendCommand: { tag, data in shell.receive(tag: tag, data: data) }, mouseButtonsDown: { false },
                          clipboardToken: "doc-1", defaults: MemoryDefaults(), followDismissals: FollowDismissals())
    self.eventId = eventId
    object = try! JSONSerialization.jsonObject(with: h.json(fixture, edit: edit)) as! [String: Any]
    push()
    shell.onCommand = { [unowned self] _ in self.answer() }
  }

  var event: EventJSON? { state.snapshot?.events.first { $0.id == eventId } }

  /// The row of `tone` as the snapshot shows it now, as the popover draws it.
  func row(_ tone: Int) -> VoicingRow? { event.flatMap { VoicingRows.rows(of: $0).first { $0.tone == tone } } }

  func push() { state.applySnapshot(json: try! JSONSerialization.data(withJSONObject: object)) }

  /// The host loads another document whose chords reuse the ids: the shell renews the token first.
  func load(_ lineage: String) {
    state.clipboardToken = lineage
    push()
  }

  /// The document changes at the next revision: event `eventId` becomes what `edit` leaves of it.
  func change(_ edit: (inout [String: Any]) -> Void) {
    var events = object["events"] as! [[String: Any]]
    edit(&events[events.firstIndex { $0["id"] as? Int == eventId }!])
    object["events"] = events
    object["revision"] = (object["revision"] as! Int) + 1
    push()
  }

  private func answer() {
    switch reply {
    case .nothing: break
    case .unchanged: push()
    case .refused: state.applyError(json: Data(#"{"schema":1,"error":"refused"}"#.utf8))
    case .applied(let voicing): change { voicing.write(into: &$0) }
    }
  }
}

/// The popover's content hosted alone and kept, so that the stub's answers redraw it.
@MainActor struct VoicingHost {
  let view: VoicingPopoverView
  let probe: FrameProbe
  let host: NSView
  let window: NSWindow
  var container: CGRect? { probe.frames["voicing.container"] }
}

/// One note row as drawn: its tone, its text and its buttons' states.
struct DrawnNoteRow: Equatable {
  let tone: Int
  let text: String
  let down: String
  let up: String

  init(_ tone: Int, _ text: String, down: String = "on", up: String = "on") {
    (self.tone, self.text, self.down, self.up) = (tone, text, down, up)
  }
}

extension Harness {
  /// The popover at its widest (280) inside the 12-pt padding the strip gives it (SequenceBarView).
  nonisolated static let voicingCanvas = CGSize(width: 304, height: 400)
  /// The same, as tall as the smallest window.
  nonisolated static let voicingTallCanvas = CGSize(width: 304, height: ViewHarness.sizes[0].height)

  /// Hosts the popover of event `eventId` as the strip opens it: with the lineage it is opened on.
  func voicingPopover(_ state: ChordLabState, eventId: Int, canvas: CGSize = voicingCanvas,
                      dynamicType: DynamicTypeSize = .large) -> VoicingHost {
    let probe = FrameProbe()
    let view = VoicingPopoverView(eventId: eventId, openedOn: state.clipboardToken)
    let root = view
      .probeFrame("voicing.container")
      .padding(12)
      .dynamicTypeSize(dynamicType)
      .environmentObject(state)
      .environment(\.frameProbe, probe)
      .frame(width: canvas.width, height: canvas.height, alignment: .topLeading)
      .background(Color(nsColor: .windowBackgroundColor))
    let (host, window) = render(root, size: canvas, probe: probe)
    return VoicingHost(view: view, probe: probe, host: host, window: window)
  }

  func writeVoicing(_ popover: VoicingHost, _ name: String) {
    let size = popover.host.bounds.size
    writePNG(popover.host, to: out.appendingPathComponent(
      "\(currentMode)-\(name)-\(Int(size.width))x\(Int(size.height)).png"))
    check(!popover.window.isVisible, "\(name): the window was never on screen")
  }

  /// The tones that have a row in `probe`, from the top of the screen down.
  func drawnTones(_ probe: FrameProbe) -> [Int] {
    probe.frames.compactMap { name, frame -> (tone: Int, y: CGFloat)? in
      guard name.hasPrefix("voicing.note."), let tone = Int(name.dropFirst("voicing.note.".count)) else { return nil }
      return (tone, frame.minY)
    }
    .sorted { $0.y < $1.y }.map(\.tone)
  }

  /// The rows `popover` draws are exactly `expected`, top to bottom, none over another, each with its down button left
  /// of its up button at its right end, all inside the content, which is 280 points wide and inside the canvas.
  func checkNoteRows(_ popover: VoicingHost, _ expected: [DrawnNoteRow], _ name: String) {
    let probe = popover.probe
    let tones = drawnTones(probe)
    let drawn = tones.map { tone in
      DrawnNoteRow(tone, probe.texts["voicing.note.\(tone)"] ?? "", down: probe.texts["voicing.note.\(tone).down"] ?? "",
                   up: probe.texts["voicing.note.\(tone).up"] ?? "")
    }
    func words(_ rows: [DrawnNoteRow]) -> String {
      rows.map { "\($0.tone) \"\($0.text)\" down \($0.down) up \($0.up)" }.joined(separator: ", ")
    }
    check(!expected.isEmpty && drawn == expected, "\(name): the rows read \(words(expected)) (\(words(drawn)))")
    guard let container = popover.container else { return check(false, "\(name): the content was laid out") }
    check(abs(container.width - 280) < 0.5 && inside(container, popover.host.bounds.insetBy(dx: 12, dy: 12)),
          "\(name): the content is 280 points wide and inside its canvas' padding (\(describe(container)))")
    var bottom = container.minY
    var wrong: [String] = []
    for tone in tones {
      guard let row = probe.frames["voicing.note.\(tone)"], let down = probe.frames["voicing.note.\(tone).down"],
            let up = probe.frames["voicing.note.\(tone).up"] else {
        wrong.append("\(tone) lacks a button")
        continue
      }
      if !inside(row, container) || row.minY < bottom - 0.5 { wrong.append("\(tone) \(describe(row))") }
      if !inside(down, row) || !inside(up, row) || down.maxX > up.minX + 0.5 || abs(up.maxX - container.maxX) > 0.5 {
        wrong.append("\(tone)'s buttons \(describe(down)) \(describe(up))")
      }
      bottom = row.maxY
    }
    check(tones.count == expected.count && wrong.isEmpty,
          "\(name): all \(tones.count) rows and their buttons lie inside the content, one under another (wrong: \(wrong))")
  }

  // MARK: voicing-rows

  /// Every chord of the fixture: its rows, and the hover tip's one line of notes in sounding order.
  func checkVoicingRows() {
    let expected: [(id: Int, rows: [DrawnNoteRow], tip: String)] = [
      (1, [DrawnNoteRow(2, "G4"), DrawnNoteRow(1, "E4"), DrawnNoteRow(0, "C5 up", up: "off")], "E4  G4  C5"),
      (2, [DrawnNoteRow(0, "A5"), DrawnNoteRow(3, "G4 down", down: "off"), DrawnNoteRow(2, "E5"), DrawnNoteRow(1, "C5")],
       "G4  C5  E5  A5"),
      (3, [DrawnNoteRow(4, "A5"), DrawnNoteRow(3, "F5"), DrawnNoteRow(2, "D5"), DrawnNoteRow(1, "B4"),
           DrawnNoteRow(0, "G4")], "G4  B4  D5  F5  A5"),
      (4, [DrawnNoteRow(1, "A5 up", up: "off"), DrawnNoteRow(0, "D4")], "D4  A5"),
      (5, [DrawnNoteRow(2, "G4"), DrawnNoteRow(1, "E3 down", down: "off"), DrawnNoteRow(0, "C4")], "E3  C4  G4"),
    ]
    let rig = VoicingRig(self, "snapshot-moved-notes.json", eventId: 1)
    check(rig.state.snapshot?.events.map(\.id) == expected.map(\.id), "the fixture holds the five chords")
    for (id, rows, tip) in expected {
      guard let event = rig.state.snapshot?.events.first(where: { $0.id == id }) else {
        check(false, "chord \(id) is there")
        continue
      }
      let popover = voicingPopover(rig.state, eventId: id)
      writeVoicing(popover, "chord-\(id)")
      checkNoteRows(popover, rows, "chord \(id), \(event.symbol)")
      let core = VoicingRows.rows(of: event)
      check(!core.isEmpty && core.map(\.tone) == drawnTones(popover.probe),
            "chord \(id): the drawn order is VoicingRows' (\(core.map(\.tone)))")
      popover.window.close()

      let probe = FrameProbe()
      let size = CGSize(width: 324, height: 300)
      let root = BlockDetailView(event: event, snapshot: rig.state.snapshot)
        .environment(\.frameProbe, probe)
        .padding(12)
        .frame(width: size.width, height: size.height, alignment: .topLeading)
      let (_, window) = render(root, size: size, probe: probe)
      let notes = probe.frames["blockDetail.notes"]
      check(probe.texts["blockDetail.notes"] == tip && notes.map { $0.height > 0 && $0.height < 24 } == true,
            "chord \(id): the hover tip has one line, in sounding order, \"\(tip)\" "
              + "(\"\(probe.texts["blockDetail.notes"] ?? "none")\", \(describe(notes)))")
      window.close()
    }
  }

  // MARK: voicing-rows-actions

  /// A voicing action as a control makes it, drawn for `drawn`, with the command it must send.
  struct VoicingCase {
    let name: String
    let command: [String: Any]
    let answer: EngineVoicing
    let run: @MainActor (VoicingRig, _ drawn: String) -> Void
  }

  /// The four actions on the C whose third is down, each with the engine's answer.
  static let voicingCases = [
    VoicingCase(name: "move", command: ["cmd": "moveChordNote", "id": 5, "tone": 1, "direction": 1],
                answer: .thirdHome) { rig, drawn in
      if let row = rig.row(1) { VoicingActions.move(row, up: true, eventId: 5, drawn: drawn, state: rig.state) }
    },
    VoicingCase(name: "setInversion", command: ["cmd": "setInversion", "id": 5, "inversion": 1],
                answer: .firstInversion) { rig, drawn in
      VoicingActions.setInversion(1, eventId: 5, drawn: drawn, state: rig.state)
    },
    VoicingCase(name: "setOctave", command: ["cmd": "setOctave", "id": 5, "octave": 1],
                answer: .octaveUp) { rig, drawn in
      VoicingActions.setOctave(1, eventId: 5, drawn: drawn, state: rig.state)
    },
    VoicingCase(name: "auto", command: ["cmd": "resetVoicing", "id": 5], answer: .auto) { rig, drawn in
      VoicingActions.auto(eventId: 5, drawn: drawn, state: rig.state)
    },
  ]

  /// `command` as the state sends it: the schema and the lineage added.
  static func stamped(_ command: [String: Any], lineage: String = "doc-1") -> [String: Any] {
    command.merging(["schema": 1, "lineage": lineage]) { _, stamp in stamp }
  }

  /// Runs the main queue until a block due `seconds` from now has run: whatever was due before has run by then,
  /// however busy the Mac is. A queue that is stuck fails a check.
  func passMainQueue(_ seconds: TimeInterval) {
    let sentinel = Sentinel()
    DispatchQueue.main.asyncAfter(deadline: .now() + seconds) { MainActor.assumeIsolated { sentinel.ran = true } }
    let limit = Date().addingTimeInterval(seconds + 30)
    while !sentinel.ran && Date() < limit { RunLoop.main.run(until: Date().addingTimeInterval(0.01)) }
    if !sentinel.ran { check(false, "the main queue ran for \(seconds) s") }
  }

  func checkVoicingRowsActions() {
    checkVoicingOpening()
    checkVoicingMoveAcross()
    checkVoicingFastMoves()
    checkVoicingFollowMidHold()
    checkVoicingChordChangedUnderRow()
    checkVoicingOtherDocument()
    for c in Self.voicingCases { checkVoicingHeard(c) }
  }

  /// The badge's and the block menu's opening (`VoicingActions.open`) on chord 5: over the document its control was drawn
  /// for it selects the chord, unless it is selected, and opens; over another it sends and opens nothing, and nothing
  /// opens either when the selection's own answer brings the other document.
  private func checkVoicingOpening() {
    let select = Self.stamped(["cmd": "selectEvent", "id": 5])
    for (what, selection, expected) in [("outside the selection", [1], [select]), ("in the selection", [4, 5], [])] {
      let rig = VoicingRig(self, "snapshot-moved-notes.json", eventId: 5) { object in
        object["selectedEventIds"] = selection
        object["selectedEventId"] = selection[0]
      }
      var opening: VoicingOpening?
      let sent = messages(rig.shell) { opening = VoicingActions.open(eventId: 5, drawn: "doc-1", state: rig.state) }
      check(opening == VoicingOpening(eventId: 5, lineage: "doc-1")
              && sent.map { Self.canonical($0.json) } == expected.map(Self.canonical),
            "chord 5 \(what), drawn for doc-1: opens on doc-1 after \(expected.count) selection (\(Self.describe(sent)))")
      rig.load("doc-2")
      let stale = messages(rig.shell) { opening = VoicingActions.open(eventId: 5, drawn: "doc-1", state: rig.state) }
      check(opening == nil && stale.isEmpty,
            "chord 5 \(what), drawn for doc-1 over doc-2: opens and sends nothing (\(Self.describe(stale)))")
      opening = VoicingActions.open(eventId: 5, drawn: "doc-2", state: rig.state)
      check(opening == VoicingOpening(eventId: 5, lineage: "doc-2"), "chord 5 \(what), drawn for doc-2: opens on doc-2")
    }
    let rig = VoicingRig(self, "snapshot-moved-notes.json", eventId: 5) { object in
      object["selectedEventIds"] = [1]
      object["selectedEventId"] = 1
    }
    rig.shell.onCommand = { [unowned rig] _ in rig.load("doc-2") }
    var opening: VoicingOpening?
    let sent = messages(rig.shell) { opening = VoicingActions.open(eventId: 5, drawn: "doc-1", state: rig.state) }
    check(opening == nil && Self.isOnly(sent, select) && rig.state.clipboardToken == "doc-2",
          "a selection answered with doc-2 opens nothing (\(Self.describe(sent)))")
  }

  /// A preview message as "start 1" or "stop 1", in the order the shell got them.
  private func previewOrder(_ shell: ShellStub) -> [String] {
    shell.sent.filter { $0.tag == kMsgTagPreview }.map { message in
      let what = (message.json?["on"] as? Bool).map { $0 ? "start" : "stop" } ?? "extend"
      return "\(what) \(message.json?["id"] as? Int ?? -1)"
    }
  }

  /// Two moves of the third in quick succession, each applied: the second hold ends the first, and the first's release,
  /// due while the second sounds, leaves it alone. The main thread sleeps between the moves, so that release cannot run
  /// before the second move however busy the Mac is, and the look between the two releases is ordered by its deadline.
  private func checkVoicingFastMoves() {
    let rig = VoicingRig(self, "snapshot-moved-notes.json", eventId: 5)
    guard let row = rig.row(1) else { return check(false, "the third has a row") }
    rig.reply = .applied(.thirdHome)
    VoicingActions.move(row, up: true, eventId: 5, drawn: "doc-1", state: rig.state)
    Thread.sleep(forTimeInterval: 0.3)
    rig.reply = .applied(.thirdUp)
    let second = DispatchTime.now()
    VoicingActions.move(row, up: true, eventId: 5, drawn: "doc-1", state: rig.state)
    let ids = previewIds(rig.shell).starts
    guard ids.count == 2, ids[0] != ids[1] else { return check(false, "two moves start two holds (\(ids))") }
    let moved = ["start \(ids[0])", "stop \(ids[0])", "start \(ids[1])"]
    check(previewOrder(rig.shell) == moved,
          "two quick moves: the first hold stops before the second starts (\(previewOrder(rig.shell)))")
    // 0.2 s or more after the first hold's deadline, 0.1 s or more before the second's.
    var between: [String]?
    DispatchQueue.main.asyncAfter(deadline: second + VoicingRows.hearSeconds - 0.1) {
      MainActor.assumeIsolated { between = self.previewOrder(rig.shell) }
    }
    passMainQueue(VoicingRows.hearSeconds + 0.2)
    check(between == moved, "past the first hold's deadline the second still sounds (\(between ?? []))")
    check(previewOrder(rig.shell) == moved + ["stop \(ids[1])"],
          "the second hold stops once, at its own deadline (\(previewOrder(rig.shell)))")
  }

  /// This instance starts following another ChordLab while a moved chord sounds: the hold ends there, once.
  private func checkVoicingFollowMidHold() {
    let rig = VoicingRig(self, "snapshot-moved-notes.json", eventId: 5)
    guard let row = rig.row(1) else { return check(false, "the third has a row") }
    rig.reply = .applied(.thirdHome)
    VoicingActions.move(row, up: true, eventId: 5, drawn: "doc-1", state: rig.state)
    let started = previewOrder(rig.shell)
    rig.state.applyLinkState(json: Scenario.follower(self, status: "playing"))
    let id = previewIds(rig.shell).starts.first ?? -1
    let followed = previewOrder(rig.shell)
    check(started == ["start \(id)"] && followed == ["start \(id)", "stop \(id)"],
          "following in the middle of a hold stops it (\(started), then \(followed))")
    passMainQueue(VoicingRows.hearSeconds + 0.2)
    check(previewOrder(rig.shell) == followed, "its own deadline then sends no second stop (\(previewOrder(rig.shell)))")
  }

  /// The same event becomes D major in the same document (an undo) after C's rows were drawn: none of them moves a note
  /// of D, and D's own do.
  private func checkVoicingChordChangedUnderRow() {
    let rig = VoicingRig(self, "snapshot-moved-notes.json", eventId: 5)
    let drawn = rig.event.map(VoicingRows.rows) ?? []
    rig.change { event in
      event["root"] = 2
      event["symbol"] = "D"
      EngineVoicing.dMajor.write(into: &event)
    }
    let stale = messages(rig.shell) {
      for row in drawn { VoicingActions.move(row, up: true, eventId: 5, drawn: "doc-1", state: rig.state) }
    }
    check(drawn.count == 3 && stale.isEmpty, "C's rows over D send nothing (\(Self.describe(stale)))")
    guard let row = rig.row(1) else { return check(false, "D's third has a row") }
    let current = messages(rig.shell) { VoicingActions.move(row, up: true, eventId: 5, drawn: "doc-1", state: rig.state) }
    check(Self.isOnly(current, Self.stamped(["cmd": "moveChordNote", "id": 5, "tone": 1, "direction": 1])),
          "D's own third moves (\(Self.describe(current)))")
  }

  /// Three moves up at one place: the third goes home, then up past the fifth, then no further. The row to move is read
  /// each time from the button drawn at that place, as a mouse left there would find it.
  private func checkVoicingMoveAcross() {
    let rig = VoicingRig(self, "snapshot-moved-notes.json", eventId: 5)
    let popover = voicingPopover(rig.state, eventId: 5)
    defer { popover.window.close() }
    let probe = popover.probe
    let g = DrawnNoteRow(2, "G4"), c = DrawnNoteRow(0, "C4")
    checkNoteRows(popover, [g, DrawnNoteRow(1, "E3 down", down: "off"), c], "third down")
    guard let button = probe.frames["voicing.note.1.up"] else {
      return check(false, "the third's up button was laid out")
    }
    let drawn = popover.view.openedOn
    let place = CGPoint(x: button.midX, y: button.midY)
    func tonesAtPlace() -> [Int] {
      drawnTones(probe).filter { probe.frames["voicing.note.\($0).up"]?.contains(place) == true }
    }
    var firstRow: VoicingRow?
    for (step, answer, text, up) in [("the first", EngineVoicing.thirdHome, "E4", "on"),
                                     ("the second", .thirdUp, "E5 up", "off")] {
      let tones = tonesAtPlace()
      guard tones.count == 1, let row = rig.row(tones[0]) else {
        return check(false, "\(step) move: one up button is at that place (\(tones))")
      }
      if firstRow == nil { firstRow = row }
      rig.reply = .applied(answer)
      let sent = messages(rig.shell) {
        VoicingActions.move(row, up: true, eventId: 5, drawn: drawn, state: rig.state)
      }.filter { $0.tag == kMsgTagCommand }
      let expected = Self.stamped(["cmd": "moveChordNote", "id": 5, "tone": 1, "direction": 1])
      check(Self.isOnly(sent, expected)
              && Self.canonical(Self.stamped(VoicingRows.command(eventId: 5, row: row, up: true))) == Self.canonical(expected),
            "\(step) move at that place sends one moveChordNote of tone 1, up (\(Self.describe(sent)))")
      settle(popover.host, probe: probe)
      checkNoteRows(popover, [g, DrawnNoteRow(1, text, up: up), c], "after \(step) move")
      let now = probe.frames["voicing.note.1.up"]
      check(now.map { abs($0.minX - button.minX) < 0.5 && abs($0.minY - button.minY) < 0.5
                        && abs($0.width - button.width) < 0.5 && abs($0.height - button.height) < 0.5 } == true,
            "after \(step) move the third's up button has not moved (\(describe(button)), \(describe(now)))")
    }
    // At its limit: neither the row as drawn now nor the one drawn before the note got there sends anything.
    rig.reply = .unchanged
    guard let last = rig.row(1), let firstRow else { return check(false, "the third still has a row") }
    for (what, row) in [("as drawn now", last), ("as drawn at first", firstRow)] {
      let sent = messages(rig.shell) { VoicingActions.move(row, up: true, eventId: 5, drawn: drawn, state: rig.state) }
      check(sent.isEmpty, "a third move up, the row \(what), sends nothing (\(Self.describe(sent)))")
    }
    writeVoicing(popover, "third-up")
    passMainQueue(VoicingRows.hearSeconds + 0.1)
  }

  /// The popover opened on doc-1 stays up while the host loads doc-2, whose chord 5 it now shows: none of its controls
  /// sends anything, and the same actions drawn for doc-2 do.
  private func checkVoicingOtherDocument() {
    let rig = VoicingRig(self, "snapshot-moved-notes.json", eventId: 5)
    let popover = voicingPopover(rig.state, eventId: 5)
    defer { popover.window.close() }
    rig.load("doc-2")
    settle(popover.host, probe: popover.probe)
    check(rig.state.clipboardToken == "doc-2" && popover.view.openedOn == "doc-1" && drawnTones(popover.probe).count == 3,
          "the popover opened on doc-1 still draws chord 5's three rows over doc-2")
    for c in Self.voicingCases {
      let stale = messages(rig.shell) { c.run(rig, popover.view.openedOn) }
      check(stale.isEmpty, "\(c.name) drawn for doc-1 sends nothing over doc-2 (\(Self.describe(stale)))")
      let current = messages(rig.shell) { c.run(rig, "doc-2") }
      check(Self.isOnly(current, Self.stamped(c.command, lineage: "doc-2")),
            "\(c.name) drawn for doc-2 sends its command and, unanswered, sounds nothing (\(Self.describe(current)))")
    }
  }

  /// What sounds after `c`: applied, one hold with the answering snapshot's notes and the chord's velocity, ended after
  /// `hearSeconds`; changed nothing, refused or following, nothing.
  private func checkVoicingHeard(_ c: VoicingCase) {
    func rig(_ reply: VoicingRig.Reply) -> VoicingRig {
      let rig = VoicingRig(self, "snapshot-moved-notes.json", eventId: 5) { object in
        var events = object["events"] as! [[String: Any]]
        events[4]["velocity"] = 87   // the other chords' is 100
        object["events"] = events
      }
      rig.reply = reply
      return rig
    }
    func isStop(_ message: ShellStub.Message) -> Bool {
      message.tag == kMsgTagPreview && message.json?["on"] as? Bool == false
    }
    let applied = rig(.applied(c.answer))
    let before = applied.event?.voicing
    let start = Date()
    let sent = messages(applied.shell) { c.run(applied, "doc-1") }
    let id = sent.last?.json?["id"] as? Int
    let hold: [String: Any] = ["id": id ?? -1, "on": true, "pitches": c.answer.voicing, "schema": 1, "velocity": 87]
    check(sent.count == 2 && Self.isOnly(Array(sent.prefix(1)), Self.stamped(c.command))
            && sent[1].tag == kMsgTagPreview && Self.canonical(sent[1].json) == Self.canonical(hold)
            && before == [52, 60, 67] && before != c.answer.voicing,
          "\(c.name), applied: its command, then one hold of \(c.answer.voicing) at velocity 87 (\(Self.describe(sent)))")
    var stoppedEarly = false
    while !stoppedEarly && Date().timeIntervalSince(start) < VoicingRows.hearSeconds {
      stoppedEarly = applied.shell.sent.contains(where: isStop)
      RunLoop.main.run(until: Date().addingTimeInterval(0.01))
    }
    passMainQueue(0.2)
    let previews = previewIds(applied.shell)
    check(!stoppedEarly && id != nil && previews.starts == [id] && previews.stops == [id] && applied.state.heldCellId == nil,
          "\(c.name), applied: that hold ends once, not before \(VoicingRows.hearSeconds) s (starts \(previews.starts), stops \(previews.stops))")

    for (what, reply) in [("changed nothing", VoicingRig.Reply.unchanged), ("refused", .refused)] {
      let rig = rig(reply)
      let sent = messages(rig.shell) { c.run(rig, "doc-1"); drainMainQueue() }
      check(Self.isOnly(sent, Self.stamped(c.command)) && (rig.state.lastError != nil) == (what == "refused"),
            "\(c.name), \(what): its command and no preview (\(Self.describe(sent)))")
    }
    let following = rig(.applied(c.answer))
    following.state.applyLinkState(json: Scenario.follower(self, status: "playing"))
    let gated = messages(following.shell) { c.run(following, "doc-1"); drainMainQueue() }
    check(LinkKeys.isFollowing(following.state.linkState) && gated.isEmpty,
          "\(c.name), following another ChordLab: nothing leaves (\(Self.describe(gated)))")
  }

  // MARK: voicing-rows-auto-to-manual

  /// G as Contrary set it, then its third moved down: the explanation goes and the rows stay whole.
  func checkVoicingRowsAutoToManual() {
    let rig = VoicingRig(self, "snapshot-contrary.json", eventId: 2)
    let popover = voicingPopover(rig.state, eventId: 2)
    defer { popover.window.close() }
    let explanation = "voicing.explanation.Voice leading chose these notes; moving one or changing a setting below makes the chord manual."
    func explanations() -> [String] { popover.probe.frames.keys.filter { $0.hasPrefix("voicing.explanation.") } }
    writeVoicing(popover, "automatic")
    check(popover.probe.frames["voicing.status.Automatic voicing"] != nil && explanations() == [explanation],
          "a chord voice leading chose says so, with the explanation (\(explanations()))")
    checkNoteRows(popover, [DrawnNoteRow(0, "G5"), DrawnNoteRow(2, "D5"), DrawnNoteRow(1, "B4")], "automatic")
    let tall = popover.container?.height ?? 0
    guard let row = rig.row(1) else { return check(false, "G's third has a row") }
    rig.reply = .applied(.contraryThirdDown)
    let sent = commands(rig.shell) { VoicingActions.move(row, up: false, eventId: 2, drawn: popover.view.openedOn, state: rig.state) }
    check(sent.count == 1 && Self.canonical(sent.first)
            == Self.canonical(Self.stamped(["cmd": "moveChordNote", "id": 2, "tone": 1, "direction": -1])),
          "the move sends one moveChordNote of tone 1, down (\(sent.map(Self.canonical)))")
    settle(popover.host, probe: popover.probe)
    writeVoicing(popover, "manual")
    check(popover.probe.frames["voicing.status.Manual voicing"] != nil && explanations().isEmpty,
          "after it the chord is manual and the explanation is gone (\(explanations()))")
    check(popover.probe.frames["voicing.inversion.Inversion 1 · bass B3"] != nil, "its inversion reads as it sounds")
    checkNoteRows(popover, [DrawnNoteRow(0, "G5"), DrawnNoteRow(2, "D5"), DrawnNoteRow(1, "B3 down", down: "off")], "manual")
    check((popover.container?.height ?? tall) < tall, "the content closed up (\(tall) to \(popover.container?.height ?? 0))")
    passMainQueue(VoicingRows.hearSeconds + 0.1)
  }

  // MARK: voicing-rows-large-text

  /// At the largest text setting, the fullest content (five notes and the explanation) and one with a moved note: every
  /// row has room for its whole name, arrow and buttons, and the content fits the smallest window's height. The room a
  /// name needs is SwiftUI's own measure of the same text at the same setting. macOS does not scale the system text
  /// styles the popover uses, so today it draws the same at every setting; the checks hold either way.
  func checkVoicingRowsLargeText() {
    let rig = VoicingRig(self, "snapshot-moved-notes.json", eventId: 3) { $0["voiceLeading"] = "smooth" }
    let expected: [(id: Int, explained: Bool, rows: [DrawnNoteRow])] = [
      (3, true, [DrawnNoteRow(4, "A5"), DrawnNoteRow(3, "F5"), DrawnNoteRow(2, "D5"), DrawnNoteRow(1, "B4"),
                 DrawnNoteRow(0, "G4")]),
      (2, false, [DrawnNoteRow(0, "A5"), DrawnNoteRow(3, "G4 down", down: "off"), DrawnNoteRow(2, "E5"),
                  DrawnNoteRow(1, "C5")]),
    ]
    for (id, explained, rows) in expected {
      let popover = voicingPopover(rig.state, eventId: id, canvas: Self.voicingTallCanvas, dynamicType: .accessibility5)
      defer { popover.window.close() }
      let name = "chord \(id) at .accessibility5"
      writeVoicing(popover, "chord-\(id)")
      checkNoteRows(popover, rows, name)
      let explanations = popover.probe.frames.filter { $0.key.hasPrefix("voicing.explanation.") }.map(\.value)
      check(explanations.count == (explained ? 1 : 0)
              && explanations.allSatisfy { frame in popover.container.map { inside(frame, $0) } == true },
            "\(name): \(explained ? "the explanation lies inside the content" : "no explanation")")
      let (names, arrow) = wholeNoteTexts(rows.map { String($0.text.prefix { $0 != " " }) }, dynamicType: .accessibility5)
      for (row, whole) in zip(rows, names) {
        guard let frame = popover.probe.frames["voicing.note.\(row.tone)"], whole.width > 0, arrow.width > 0,
              let down = popover.probe.frames["voicing.note.\(row.tone).down"] else {
          check(false, "\(name): row \(row.tone), its name and its buttons were measured")
          continue
        }
        // With less room than this the name wraps or is cut.
        let spacing = VoicingPopoverView.noteSpacing
        let needed = whole.width + (row.text.contains(" ") ? spacing + arrow.width : 0)
          + spacing + VoicingPopoverView.noteMinGap + spacing
        let room = down.minX - frame.minX
        check(needed <= room && whole.height <= frame.height + 0.5,
              "\(name): \"\(row.text)\" is not cut (needs \(needed) x \(whole.height), has \(room) x \(frame.height))")
      }
    }
  }

  /// The sizes the note `names`, in order, and a moved row's arrow take uncut at `dynamicType`, in the rows' fonts.
  private func wholeNoteTexts(_ names: [String], dynamicType: DynamicTypeSize) -> (names: [CGSize], arrow: CGSize) {
    let probe = FrameProbe()
    let size = CGSize(width: 600, height: 900)
    let root = VStack(alignment: .leading) {
      ForEach(names.indices, id: \.self) { i in
        Text(names[i]).font(VoicingPopoverView.noteFont).fixedSize().probeFrame("name.\(i)")
      }
      Image(systemName: "arrow.down").font(VoicingPopoverView.noteArrowFont).fixedSize().probeFrame("arrow")
    }
    .dynamicTypeSize(dynamicType)
    .environment(\.frameProbe, probe)
    .frame(width: size.width, height: size.height, alignment: .topLeading)
    let (_, window) = render(root, size: size, probe: probe)
    window.close()
    return (names.indices.map { probe.frames["name.\($0)"]?.size ?? .zero }, probe.frames["arrow"]?.size ?? .zero)
  }
}
