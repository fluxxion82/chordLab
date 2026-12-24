import AppKit
import SwiftUI

// MARK: - Try another chord: the state (plan Task 9) and the menu, popover and row input (Task 10)

/// One editor state on a stub shell that plays the plug-in for Try another chord: it keeps a document (the home
/// progression, event 4 made G so the engine's G fixture fits), answers a selection or a `replaceChord` with a new
/// snapshot inside the send, and an alternatives request with `answer` (by default the engine's G-in-C-major fixture,
/// re-aimed at the asked event's chord, request and the document's revision). Keep a note's modes hand it a document of
/// their own (`KeepHintScenarios.swift`).
@MainActor final class AlternativesRig {
  let state: ChordLabState
  let shell = ShellStub()
  private unowned let harness: Harness
  /// The snapshot object the stub serves.
  var document: [String: Any]
  /// The reply to an alternatives request; nil stays silent.
  var answer: ((ShellStub.Message) -> Data?)?
  /// Whether a selection comes back as a new revision. The engine's does not; the modes on `document` say so, since a
  /// hint's opening compares the revision after its own selection (keep a note plan D23, Task 8).
  private let selectionMovesRevision: Bool

  /// The rig on the home progression with chords `selection` selected.
  convenience init(_ h: Harness, selection: [Int] = [1], lineage: String = "doc-1") {
    var object = try! JSONSerialization.jsonObject(with: h.data("snapshot-home-progression.json")) as! [String: Any]
    var events = object["events"] as! [[String: Any]]
    for i in events.indices where events[i]["id"] as? Int == 4 {
      events[i]["root"] = 7
      events[i]["type"] = "maj"
      events[i]["symbol"] = "G"
      events[i]["roman"] = "V"
    }
    object["events"] = events
    object["selectedEventIds"] = selection
    object["selectedEventId"] = selection.last.map { $0 as Any } ?? NSNull()
    self.init(h, document: object, selectionMovesRevision: true, lineage: lineage)
  }

  /// The rig on `document`, a whole snapshot object.
  init(_ h: Harness, document object: [String: Any], selectionMovesRevision: Bool, lineage: String = "doc-1") {
    harness = h
    self.selectionMovesRevision = selectionMovesRevision
    document = object
    let shell = self.shell
    state = ChordLabState(sendCommand: { tag, data in shell.receive(tag: tag, data: data) },
                          mouseButtonsDown: { false }, clipboardToken: lineage, defaults: MemoryDefaults(),
                          followDismissals: FollowDismissals())
    state.applySnapshot(json: try! JSONSerialization.data(withJSONObject: document))
    answer = { [unowned self] message in self.engineAnswer(to: message) }
    // The state holds its sender, which holds the shell: the shell's closures hold the rig weakly (no cycle).
    shell.onCommand = { [weak self] message in self?.command(message) }
    shell.onChordAlternatives = { [weak self] message in
      guard let self, let reply = self.answer?(message) else { return }
      self.state.applyChordAlternatives(json: reply)
    }
  }

  /// The document's events.
  var events: [[String: Any]] { document["events"] as? [[String: Any]] ?? [] }

  /// The chord of event `id` in the document.
  func chord(_ id: Int) -> (root: Int, type: String)? {
    events.first { $0["id"] as? Int == id }.flatMap { event in
      (event["root"] as? Int).flatMap { root in (event["type"] as? String).map { (root, $0) } }
    }
  }

  /// The engine's G list, aimed at `message`'s request and event: its start and start row become that event's chord,
  /// its revision the document's; `edit` last.
  func engineAnswer(to message: ShellStub.Message, edit: ((inout [String: Any]) -> Void)? = nil) -> Data? {
    guard let ask = message.json, let request = ask["request"] as? Int, let eventId = ask["eventId"] as? Int else {
      return nil
    }
    return harness.json("alternatives-g-c-major.json") { object in
      object["request"] = request
      object["eventId"] = eventId
      object["revision"] = self.document["revision"] ?? 10
      if let chord = self.chord(eventId), chord.root != 7 || chord.type != "maj" {
        object["start"] = ["root": chord.root, "type": chord.type]
        var rows = object["rows"] as! [[String: Any]]
        rows[0]["root"] = chord.root
        rows[0]["type"] = chord.type
        rows[0]["symbol"] = Self.symbol(root: chord.root, type: chord.type)
        // Keep the answer valid (D31): the Same root rows move to the new root, and any row that is now the start chord
        // or repeats another goes.
        for i in rows.indices where rows[i]["group"] as? String == "sameRoot" {
          rows[i]["root"] = chord.root
          rows[i]["symbol"] = Self.symbol(root: chord.root, type: rows[i]["type"] as? String ?? "")
        }
        var seen: Set<String> = []
        rows = rows.filter { row in seen.insert("\(row["root"] as? Int ?? -1)/\(row["type"] as? String ?? "")").inserted }
        object["rows"] = rows
      }
      edit?(&object)
    }
  }

  /// A spelling for the stub's snapshots (display only).
  static func symbol(root: Int, type: String) -> String {
    let names = ["C", "Db", "D", "Eb", "E", "F", "F#", "G", "Ab", "A", "Bb", "B"]
    let suffix = ["maj": "", "min": "m", "sus4": "sus4", "sus2": "sus2"][type] ?? type
    return names[((root % 12) + 12) % 12] + suffix
  }

  /// Pushes the document, as the next revision unless told otherwise.
  func push(movesRevision: Bool = true) {
    if movesRevision { document["revision"] = ((document["revision"] as? Int) ?? 10) + 1 }
    state.applySnapshot(json: try! JSONSerialization.data(withJSONObject: document))
  }

  /// The document edited by `edit`, then pushed.
  func edit(_ edit: (inout [String: Any]) -> Void) {
    edit(&document)
    push()
  }

  /// Event `id` made `root` `type` (an edit here or elsewhere, an undo, a redo), pushed.
  func setChord(_ id: Int, root: Int, type: String) {
    edit { object in
      var events = object["events"] as! [[String: Any]]
      for i in events.indices where events[i]["id"] as? Int == id {
        events[i]["root"] = root
        events[i]["type"] = type
        events[i]["symbol"] = Self.symbol(root: root, type: type)
      }
      object["events"] = events
    }
  }

  /// The selection made `ids` (anchor last), pushed.
  func select(_ ids: [Int]) {
    document["selectedEventIds"] = ids
    document["selectedEventId"] = ids.last.map { $0 as Any } ?? NSNull()
    push(movesRevision: selectionMovesRevision)
  }

  /// The shell's answer to a command: a selection, a replacement or a progression octave step inside its range
  /// applied, answered with the snapshot.
  private func command(_ message: ShellStub.Message) {
    guard let command = message.json, let name = command["cmd"] as? String else { return }
    switch name {
    case "selectEvent":
      select((command["id"] as? Int).map { [$0] } ?? [])
    case "selectEvents":
      select(command["ids"] as? [Int] ?? [])
    case "replaceChord":
      if let id = command["id"] as? Int, let root = command["root"] as? Int, let type = command["type"] as? String {
        setChord(id, root: root, type: type)
      }
    case "shiftProgressionOctave":
      if let direction = command["direction"] as? Int, var octave = document["progressionOctave"] as? [String: Int],
         let value = octave["value"], let min = octave["min"], let max = octave["max"],
         (min...max).contains(value + direction) {
        octave["value"] = value + direction
        edit { $0["progressionOctave"] = octave }
      }
    default:
      break
    }
  }

  /// The alternatives requests sent so far.
  var requests: [[String: Any]] { shell.sent.filter { $0.tag == kMsgTagChordAlternatives }.compactMap(\.json) }
  /// The preview messages sent so far.
  var previews: [[String: Any]] { shell.sent.filter { $0.tag == kMsgTagPreview }.compactMap(\.json) }
}

extension Scenario {
  /// The Try another chord modes, one size each.
  static let alternatives: [Scenario] = {
    let one = [ViewHarness.sizes[0]]
    let modes: [(String, @MainActor (Harness) -> Void)] = [
      ("alternatives-open", { $0.checkAlternativesOpen() }),
      ("alternatives-menu-reused-id", { $0.checkAlternativesMenuReusedId() }),
      ("alternatives-open-twice", { $0.checkAlternativesOpenTwice() }),
      ("alternatives-swap", { $0.checkAlternativesSwap() }),
      ("alternatives-gesture-across-edit", { $0.checkAlternativesGestureAcrossEdit() }),
      ("alternatives-hold", { $0.checkAlternativesHold() }),
      ("alternatives-close", { $0.checkAlternativesClose() }),
      ("alternatives-menu", { $0.checkAlternativesMenu() }),
      ("alternatives-menu-outside-multiselection", { $0.checkAlternativesMenuOutsideMultiselection() }),
      ("alternatives-popover", { $0.checkAlternativesPopover() }),
      ("alternatives-popover-reopen", { $0.checkAlternativesPopoverReopen() }),
      ("alternatives-empty-defensive", { $0.checkAlternativesEmptyDefensive() }),
      ("alternatives-mouse", { $0.checkAlternativesMouse() }),
      ("alternatives-accessibility", { $0.checkAlternativesAccessibility() }),
      ("alternatives-large-text", { $0.checkAlternativesLargeText() }),
      ("fit-mouse", { $0.checkFitMouse() }),
    ]
    return modes.map { name, run in Scenario.custom(name: name, sizes: one) { h, _ in run(h) } }
  }()
}

extension Harness {
  // MARK: Task 9: the state

  /// Opens the list on event `eventId` through the menu's path and lets the deferred presentation run.
  @discardableResult
  func openAlternatives(_ rig: AlternativesRig, eventId: Int = 4, drain: Bool = true) -> AlternativesOpening? {
    guard let target = rig.state.alternativesTarget(eventId: eventId) else { return nil }
    rig.state.openAlternatives(target)
    if drain { drainMainQueue() }
    return rig.state.alternatives
  }

  /// The binding the presenter gives its popover now: for the opening the state holds, presented or not yet.
  func presenterBinding(_ rig: AlternativesRig) -> Binding<AlternativesOpening?> {
    SequenceBarView.alternativesPresentation(state: rig.state, serial: rig.state.alternatives?.serial ?? 0)
  }

  /// An accessibility Use built now and run at once.
  func useNow(_ rig: AlternativesRig, index: Int, serial: Int) {
    let drawn = rig.state.alternativesUseCapture
    rig.state.useAlternativeRow(index: index, serial: serial, drawnOn: drawn.chord, epoch: drawn.epoch,
                                requiredRevision: nil)
  }

  /// A button-up after `held` seconds.
  func altUp(_ held: TimeInterval) -> PressRelease { PressRelease(reason: .buttonUp, heldSeconds: held) }

  func checkAlternativesOpen() {
    let rig = AlternativesRig(self, selection: [1])
    check(rig.state.alternativesMenuItem.title == "Try another chord…" && rig.state.alternativesMenuItem.enabled,
          "one chord selected: the item is enabled")
    guard let target = rig.state.alternativesTarget(eventId: 4) else { return check(false, "block 4 has a target") }
    check(target.eventId == 4 && target.chord == AlternativeChord(root: 7, type: "maj")
            && target.projectKey == KeyJSON(tonic: TonicJSON(letter: "C", alter: 0), mode: "Ionian")
            && target.clipboardToken == "doc-1", "the menu captures the event, its chord, the key and the lineage")
    rig.shell.clear()
    rig.state.openAlternatives(target)
    let sent = rig.shell.sent
    let commands = sent.filter { $0.tag == kMsgTagCommand }.compactMap(\.json)
    check(commands.count == 1 && commands.first?["cmd"] as? String == "selectEvent" && commands.first?["id"] as? Int == 4
            && commands.first?["lineage"] as? String == "doc-1",
          "the unselected block is selected alone, under the lineage (\(commandNames(commands)))")
    check(rig.state.snapshot?.selection == [4], "block 4 is the sole selection")
    let requests = rig.requests
    check(requests.count == 1, "one request (\(requests.count))")
    if let request = requests.first {
      check(request["schema"] as? Int == 1 && request["request"] as? Int == 1 && request["eventId"] as? Int == 4
              && request["lineage"] as? String == "doc-1" && request.count == 4,
            "the request carries schema 1, request 1, event 4 and the captured lineage, nothing else (\(request))")
    }
    let order = sent.map(\.tag).filter { $0 == kMsgTagCommand || $0 == kMsgTagChordAlternatives }
    check(order == [kMsgTagCommand, kMsgTagChordAlternatives], "the selection goes before the request")
    check(rig.state.alternatives?.answer?.eventId == 4 && rig.state.alternatives?.request == nil,
          "the inline answer is frozen")
    check(rig.state.alternatives?.presented == false && rig.state.presentedAlternatives == nil,
          "nothing is presented inside the menu's action")
    drainMainQueue()
    check(rig.state.presentedAlternatives?.target == target, "the list is presented on the next main-queue turn")
    check(rig.state.lastError == nil && !sent.contains { $0.tag == kMsgTagRequestSnapshot },
          "no error, no snapshot request")
    let selected = AlternativesRig(self, selection: [4])
    selected.shell.clear()
    openAlternatives(selected)
    check(selected.shell.sent.filter { $0.tag == kMsgTagCommand }.isEmpty && selected.requests.count == 1,
          "a block already selected alone is not selected again")
  }

  func checkAlternativesMenuReusedId() {
    let rig = AlternativesRig(self, selection: [4])
    guard let target = rig.state.alternativesTarget(eventId: 4) else { return check(false, "block 4 has a target") }
    // Document B is loaded: the shell renews the token, then B's snapshot arrives with an event 4 of its own.
    rig.state.clipboardToken = "doc-2"
    rig.push()
    rig.shell.clear()
    rig.state.openAlternatives(target)
    drainMainQueue()
    check(rig.shell.sent.isEmpty, "the menu built on document A sends nothing on document B (\(rig.shell.sent.map(\.tag)))")
    check(rig.state.alternatives == nil, "no opening")
    check(rig.state.alternativesTarget(eventId: 4)?.clipboardToken == "doc-2", "a menu built now targets document B")
  }

  func checkAlternativesOpenTwice() {
    // Two openings before the deferred turn: only the newer presents.
    let rig = AlternativesRig(self, selection: [4])
    guard let first = rig.state.alternativesTarget(eventId: 4) else { return check(false, "block 4 has a target") }
    rig.state.openAlternatives(first)
    let firstRequest = rig.requests.last?["request"] as? Int
    guard let second = rig.state.alternativesTarget(eventId: 3) else { return check(false, "block 3 has a target") }
    rig.state.openAlternatives(second)
    drainMainQueue()
    check(rig.state.presentedAlternatives?.target.eventId == 3, "only the newer opening (block 3) is presented")
    check(rig.requests.map { $0["eventId"] as? Int } == [4, 3], "one request each")
    // An old stale reply after it opened changes nothing.
    let before = rig.state.alternatives
    rig.state.applyChordAlternatives(json: json("alternatives-stale.json") { $0["request"] = firstRequest ?? 1 })
    check(rig.state.alternatives == before, "an old stale reply leaves the newer opening as it was")
    rig.state.applyChordAlternatives(json: json("alternatives-g-c-major.json") { object in
      object["request"] = firstRequest ?? 1
      object["eventId"] = 4
    })
    check(rig.state.alternatives == before, "an old normal reply leaves it as it was too")

    // A reply with a wrong start or key ends the opening.
    let edits: [(String, (inout [String: Any]) -> Void)] = [
      ("a wrong start", { object in
        object["start"] = ["root": 0, "type": "maj"]
        var rows = object["rows"] as! [[String: Any]]
        rows[0]["root"] = 0
        rows[0]["symbol"] = "C"
        object["rows"] = rows
      }),
      ("a wrong key", { $0["projectKey"] = ["tonic": ["letter": "A", "alter": 0], "mode": "Aeolian"] }),
      ("another event", { $0["eventId"] = 3 }),
      ("a stale reply", { object in object = ["schema": 1, "request": object["request"]!, "stale": true, "rows": []] }),
      ("a missing event", { object in
        object["start"] = NSNull()
        object["rows"] = [Any]()
      }),
      ("a malformed reply", { $0["schema"] = 2 }),
    ]
    for (what, edit) in edits {
      let wrong = AlternativesRig(self, selection: [4])
      wrong.answer = { [unowned wrong] message in wrong.engineAnswer(to: message, edit: edit) }
      openAlternatives(wrong)
      check(wrong.state.alternatives == nil && wrong.state.presentedAlternatives == nil,
            "\(what) ends the opening; nothing is presented")
      check(wrong.state.lastError == nil, "\(what): no error shown")
    }

    // Silence at send return ends it; so does a failed send.
    let silent = AlternativesRig(self, selection: [4])
    silent.answer = nil
    openAlternatives(silent)
    check(silent.requests.count == 1 && silent.state.alternatives == nil, "silence at send return ends the opening")
    let failing = AlternativesRig(self, selection: [4])
    failing.state.encodeSuggestionRequest = { _ in nil }
    openAlternatives(failing)
    check(failing.requests.isEmpty && failing.state.alternatives == nil, "a failed send ends the opening")

    // An old dismissal after reopening the same block leaves the new one open.
    let again = AlternativesRig(self, selection: [4])
    guard let old = openAlternatives(again)?.serial else { return check(false, "the first opening presented") }
    guard let new = openAlternatives(again)?.serial, new != old else { return check(false, "a second opening") }
    again.state.dismissAlternatives(serial: old)
    check(again.state.presentedAlternatives?.serial == new, "an old dismissal leaves the new opening open")
    again.state.dismissAlternatives(serial: new)
    check(again.state.alternatives == nil, "its own dismissal closes it")

    // The request counter wraps to 1, separate from the serials.
    let wraps = AlternativesRig(self, selection: [4])
    wraps.state.lastAlternativesRequest = Int(Int32.max)
    openAlternatives(wraps)
    check(wraps.requests.last?["request"] as? Int == 1 && wraps.state.presentedAlternatives != nil,
          "after Int32.max the request number wraps to 1")
  }

  func checkAlternativesSwap() {
    let rig = AlternativesRig(self, selection: [4])
    guard let opening = openAlternatives(rig), opening.presented else { return check(false, "the list is presented") }
    check(rig.state.alternativesCurrentRow(opening) == 0, "the start row is current at the opening")
    // A quick click on Em (row 4).
    var token: Int?
    let swap = commands(rig.shell) {
      token = rig.state.pressAlternativeRow(index: 4, serial: opening.serial, requiredRevision: nil)
      if let token { rig.state.releaseAlternativeRow(altUp(0.1), token: token) }
    }
    check(token != nil, "the press on Em started")
    check(isOneReplace(swap, id: 4, root: 4, type: "min"), "a quick click sends exactly replaceChord {4, 4, min} (\(swap))")
    guard let after = rig.state.alternatives else { return check(false, "the list stays open") }
    check(after.serial == opening.serial && after.answer == opening.answer, "the same opening, its frozen list")
    check(rig.state.alternativesCurrentRow(after) == 4, "Em is current")
    let again = commands(rig.shell) {
      if let t = rig.state.pressAlternativeRow(index: 4, serial: after.serial, requiredRevision: nil) {
        rig.state.releaseAlternativeRow(altUp(0.1), token: t)
      }
    }
    check(again.isEmpty, "a click on the current row sends nothing")
    check(!rig.state.alternativesOffersUse(index: 4, of: after) && rig.state.alternativesOffersUse(index: 0, of: after),
          "Use is offered on every row but the current one")
    rig.setChord(4, root: 7, type: "maj")   // undo
    check(rig.state.alternatives.map { rig.state.alternativesCurrentRow($0) } == 0, "undo marks the start row")
    rig.setChord(4, root: 4, type: "min")   // redo
    check(rig.state.alternatives.map { rig.state.alternativesCurrentRow($0) } == 4, "redo marks Em")
    let back = commands(rig.shell) {
      if let t = rig.state.pressAlternativeRow(index: 0, serial: after.serial, requiredRevision: nil) {
        rig.state.releaseAlternativeRow(altUp(0.2), token: t)
      }
    }
    check(isOneReplace(back, id: 4, root: 7, type: "maj"), "the start row swaps back (\(back))")
    check(rig.state.alternatives.map { rig.state.alternativesCurrentRow($0) } == 0, "the start row is current again")
    check(rig.state.alternatives?.serial == opening.serial, "the list is still the one opened")
    // A swap from Use goes through the same checks.
    let use = commands(rig.shell) { useNow(rig, index: 2, serial: opening.serial) }
    check(isOneReplace(use, id: 4, root: 7, type: "sus4"), "Use on Gsus4 swaps (\(use))")
    let useCurrent = commands(rig.shell) { useNow(rig, index: 2, serial: opening.serial) }
    check(useCurrent.isEmpty, "Use on the current row sends nothing")
    let useOld = commands(rig.shell) { useNow(rig, index: 4, serial: opening.serial + 1) }
    check(useOld.isEmpty, "Use for another opening sends nothing")
  }

  func checkAlternativesGestureAcrossEdit() {
    let rig = AlternativesRig(self, selection: [4])
    guard let opening = openAlternatives(rig) else { return check(false, "the list is presented") }
    guard let token = rig.state.pressAlternativeRow(index: 4, serial: opening.serial, requiredRevision: nil) else {
      return check(false, "the press on Em started")
    }
    rig.setChord(4, root: 5, type: "maj")   // changed elsewhere while held
    check(rig.state.alternatives?.serial == opening.serial, "an edit of the same block keeps the list")
    check(rig.state.alternatives.map { rig.state.alternativesCurrentRow($0) } == .some(nil),
          "F is no row: none is current")
    let sent = commands(rig.shell) { rig.state.releaseAlternativeRow(altUp(0.1), token: token) }
    check(sent.isEmpty, "the quick release after the edit sends nothing (\(sent))")
    let next = commands(rig.shell) {
      if let t = rig.state.pressAlternativeRow(index: 4, serial: opening.serial, requiredRevision: nil) {
        rig.state.releaseAlternativeRow(altUp(0.1), token: t)
      }
    }
    check(isOneReplace(next, id: 4, root: 4, type: "min"), "a new press uses the latest chord and swaps (\(next))")

    // Review round 1, finding 2: press Em on G, G changed to F elsewhere, undone back to G, then a quick release: the
    // press lost its chord at the first different snapshot, so nothing swaps; the list stays, one Stop.
    rig.setChord(4, root: 7, type: "maj")
    rig.shell.clear()
    guard let held = rig.state.pressAlternativeRow(index: 4, serial: opening.serial, requiredRevision: nil) else {
      return check(false, "the press on Em started on G")
    }
    rig.setChord(4, root: 5, type: "maj")
    rig.setChord(4, root: 7, type: "maj")
    let undone = commands(rig.shell) { rig.state.releaseAlternativeRow(altUp(0.1), token: held) }
    check(undone.isEmpty, "an edit and its undo during the press: the quick release swaps nothing (\(undone))")
    check(rig.state.alternatives?.serial == opening.serial, "the list stays open")
    let heldStops = rig.previews.filter { $0["on"] as? Bool == false && $0["id"] as? Int == held }
    check(heldStops.count == 1 && rig.previews.filter { $0["on"] as? Bool == false }.count == 1,
          "exactly one preview Stop (\(rig.previews))")
    let after = commands(rig.shell) {
      if let t = rig.state.pressAlternativeRow(index: 4, serial: opening.serial, requiredRevision: nil) {
        rig.state.releaseAlternativeRow(altUp(0.1), token: t)
      }
    }
    check(isOneReplace(after, id: 4, root: 4, type: "min"), "the next press swaps again (\(after))")
  }

  func checkAlternativesHold() {
    let rig = AlternativesRig(self, selection: [4])
    guard let opening = openAlternatives(rig) else { return check(false, "the list is presented") }
    rig.state.recording = true
    rig.shell.clear()
    guard let token = rig.state.pressAlternativeRow(index: 4, serial: opening.serial, requiredRevision: nil) else {
      return check(false, "the press on Em started")
    }
    let starts = rig.previews.filter { $0["on"] as? Bool == true }
    check(starts.count == 1 && starts.first?["pitches"] as? [Int] == [64, 67, 71] && starts.first?["velocity"] as? Int == 100
            && starts.first?["id"] as? Int == token && starts.first?["track"] == nil,
          "one Start on the chords lane with Em's voicing and the press's id (\(starts))")
    check(rig.state.heldCellId == "alt-\(opening.serial)-4", "the hold is the cell alt-<serial>-4")
    check(rig.state.isKeepingPreviewAlive, "the keep-alive runs while it is held")
    rig.state.releaseAlternativeRow(altUp(0.5), token: token)
    let stops = rig.previews.filter { $0["on"] as? Bool == false }
    check(stops.count == 1 && stops.first?["id"] as? Int == token, "the release after 0.35 s ends it with one Stop")
    check(rig.shell.sent.filter { $0.tag == kMsgTagCommand }.isEmpty,
          "a hold sends no command, with Record on no insert either")
    check(!rig.state.isKeepingPreviewAlive && rig.state.heldCellId == nil, "nothing is held afterwards")
    rig.state.releaseAlternativeRow(altUp(0.1), token: token)
    check(rig.previews.count == 2 && rig.shell.sent.filter { $0.tag == kMsgTagCommand }.isEmpty,
          "a second release of the same token does nothing")
    // Exactly 0.35 s is a hold, as Fit.
    let edge = commands(rig.shell) {
      if let t = rig.state.pressAlternativeRow(index: 4, serial: opening.serial, requiredRevision: nil) {
        rig.state.releaseAlternativeRow(altUp(0.35), token: t)
      }
    }
    check(edge.isEmpty, "a release at exactly 0.35 s swaps nothing")
    // Out of range, another serial, while following: no press.
    check(rig.state.pressAlternativeRow(index: 8, serial: opening.serial, requiredRevision: nil) == nil, "no press out of range")
    check(rig.state.pressAlternativeRow(index: 1, serial: opening.serial + 1, requiredRevision: nil) == nil, "no press for another opening")
  }

  func checkAlternativesClose() {
    let closers: [(String, @MainActor (AlternativesRig) -> Void)] = [
      ("the event removed", { rig in
        rig.edit { object in
          object["events"] = (object["events"] as! [[String: Any]]).filter { $0["id"] as? Int != 4 }
          object["selectedEventIds"] = [Int]()
          object["selectedEventId"] = NSNull()
        }
      }),
      ("the key changed", { rig in
        rig.edit { $0["projectKey"] = ["tonic": ["letter": "A", "alter": 0], "mode": "Aeolian"] }
      }),
      ("the lineage changed", { rig in rig.state.clipboardToken = "doc-2" }),
      ("another block selected", { rig in rig.select([3]) }),
      ("a second block selected", { rig in rig.select([3, 4]) }),
      ("follower mode", { [unowned self] rig in rig.state.applyLinkState(json: Scenario.follower(self, status: "playing")) }),
      ("the editor closing", { rig in rig.state.tearDownAlternatives() }),
      ("a click outside", { rig in rig.state.dismissAlternatives(serial: rig.state.alternatives?.serial ?? 0) }),
    ]
    for (what, close) in closers {
      let rig = AlternativesRig(self, selection: [4])
      guard let opening = openAlternatives(rig) else { check(false, "\(what): the list is presented"); continue }
      guard let token = rig.state.pressAlternativeRow(index: 4, serial: opening.serial, requiredRevision: nil) else {
        check(false, "\(what): the press on Em started"); continue
      }
      rig.shell.clear()
      close(rig)
      check(rig.state.alternatives == nil, "\(what) ends the opening")
      let stops = rig.previews.filter { $0["on"] as? Bool == false && $0["id"] as? Int == token }
      check(stops.count == 1, "\(what): the held preview ends with one Stop (\(rig.previews))")
      check(!rig.state.isKeepingPreviewAlive, "\(what): no keep-alive left")
      let count = rig.shell.sent.count
      rig.state.releaseAlternativeRow(altUp(0.1), token: token)
      check(rig.shell.sent.count == count, "\(what): a late release sends nothing")
    }
    // An edit of the same block, a swap, undo and redo keep it (only the marker moves).
    let rig = AlternativesRig(self, selection: [4])
    guard let opening = openAlternatives(rig) else { return check(false, "the list is presented") }
    rig.setChord(4, root: 9, type: "min")
    rig.edit { $0["progressionLoop"] = false }
    check(rig.state.alternatives?.serial == opening.serial, "an edit of the block and a new revision keep the list")
    // While following nothing opens.
    let follower = AlternativesRig(self, selection: [4])
    let target = follower.state.alternativesTarget(eventId: 4)
    follower.state.applyLinkState(json: Scenario.follower(self, status: "playing"))
    follower.shell.clear()
    if let target { follower.state.openAlternatives(target) }
    drainMainQueue()
    check(follower.shell.sent.isEmpty && follower.state.alternatives == nil, "a follower opens nothing")
    check(follower.state.alternativesTarget(eventId: 4) == nil, "a follower's menu has no target")
  }

  // MARK: Task 10: the menu, the popover and the row input

  /// The editor (`ContentView`) at 900 x 800 on `rig`'s state in an offscreen window: the frames probe, the host, the
  /// window, a settle that also drains the main queue, and the block menu of event `id` as a right-click asks for it.
  struct AlternativesEditor {
    let probe: FrameProbe
    let host: NSView
    let window: NSWindow
    let settled: () -> Void
    let blockMenu: (Int) -> NSMenu?
  }

  func alternativesEditor(_ rig: AlternativesRig, size: CGSize = CGSize(width: 900, height: 800),
                          dynamicType: DynamicTypeSize = .large) -> AlternativesEditor {
    let probe = FrameProbe()
    let root = editorRoot(rig.state, defaults: MemoryDefaults(), probe: probe, size: size).dynamicTypeSize(dynamicType)
    let (host, window) = render(root, size: size, probe: probe)
    let settled = { [unowned self] in self.settle(host, probe: probe); self.drainMainQueue() }
    let menu: (Int) -> NSMenu? = { [unowned self] id in
      guard let block = probe.frames["block.\(id)"] else { return nil }
      return self.contextMenu(at: CGPoint(x: block.midX, y: block.midY), in: window, host: host)
    }
    return AlternativesEditor(probe: probe, host: host, window: window, settled: settled, blockMenu: menu)
  }

  func blockMenuTitles(_ menu: NSMenu?) -> [String] {
    menu?.items.map { $0.isSeparatorItem ? "—" : $0.title } ?? []
  }

  func checkAlternativesMenu() {
    let rig = AlternativesRig(self, selection: [4])
    let editor = alternativesEditor(rig)
    defer { editor.window.close() }
    writePNG(editor.host, to: out.appendingPathComponent("\(currentMode)-900x800.png"))
    let menu = editor.blockMenu(4)
    let titles = blockMenuTitles(menu)
    print("block menu titles: \(titles)")
    guard let menu, let item = titles.firstIndex(of: "Try another chord…") else {
      return check(false, "one selected: the block menu has \"Try another chord…\" (\(titles))")
    }
    check(menu.items[item].isEnabled, "one selected: the item is enabled")
    let remove = titles.firstIndex(of: "Remove chord") ?? -1
    let voicing = titles.firstIndex(of: "Voicing…") ?? -1
    check(remove >= 0 && item == remove + 2 && titles[remove + 1] == "—",
          "the item follows Remove after a separator (\(titles))")
    check(voicing > item, "the item sits above \"Voicing…\" (\(item) < \(voicing))")
    rig.shell.clear()
    menu.performActionForItem(at: item)
    check(rig.state.presentedAlternatives == nil, "nothing is presented while the menu closes")
    editor.settled()
    check(rig.requests.count == 1 && rig.state.presentedAlternatives?.target.eventId == 4,
          "choosing it sends one request and presents the list on the next turn")
    if let presenter = editor.probe.frames["alternatives.presenter"], let block = editor.probe.frames["block.4"] {
      check(abs(presenter.minX - block.minX) < 0.5 && abs(presenter.width - block.width) < 0.5
              && abs(presenter.minY - block.minY) < 0.5 && abs(presenter.height - block.height) < 0.5
              && presenter.width > 0, "the presenter has block 4's bounds (\(describe(presenter)), \(describe(block)))")
    } else {
      check(false, "the presenter and block 4 were laid out")
    }
    if let opening = rig.state.presentedAlternatives { rig.state.dismissAlternatives(serial: opening.serial) }
    editor.settled()
    check(editor.probe.frames["alternatives.presenter"] == nil, "a closed list leaves no presenter")

    // Two selected, the block inside the selection: disabled with its reason.
    rig.select([3, 4])
    editor.settled()
    let two = editor.blockMenu(4)
    let twoTitles = blockMenuTitles(two)
    if let index = twoTitles.firstIndex(of: "Try another chord (select one chord)"), let two {
      check(!two.items[index].isEnabled, "two selected, block inside: the item is disabled")
    } else {
      check(false, "two selected, block inside: \"Try another chord (select one chord)\" (\(twoTitles))")
    }
    check(!twoTitles.contains("Try another chord…"), "no enabled form beside it")

    // A block without voicing items still has the item.
    let plain = AlternativesRig(self, selection: [4])
    plain.edit { object in
      var events = object["events"] as! [[String: Any]]
      for i in events.indices where events[i]["id"] as? Int == 4 { events[i].removeValue(forKey: "inversion") }
      object["events"] = events
    }
    let plainEditor = alternativesEditor(plain)
    defer { plainEditor.window.close() }
    let plainTitles = blockMenuTitles(plainEditor.blockMenu(4))
    check(plainTitles.contains("Try another chord…") && !plainTitles.contains("Voicing…"),
          "a block without voicing items still has the item (\(plainTitles))")
    check(plainTitles.last == "Try another chord…", "it is the menu's last item there")
  }

  func checkAlternativesMenuOutsideMultiselection() {
    // Review round 1, finding 5: a menu built with one chord selected, chosen after the selection became two chords,
    // sends no selection and opens nothing.
    do {
      let rig = AlternativesRig(self, selection: [4])
      let editor = alternativesEditor(rig)
      defer { editor.window.close() }
      let menu = editor.blockMenu(4)
      guard let menu, let index = blockMenuTitles(menu).firstIndex(of: "Try another chord…") else {
        return check(false, "the menu built with one chord selected has the enabled item")
      }
      rig.select([3, 4])
      editor.settled()
      rig.shell.clear()
      menu.performActionForItem(at: index)
      editor.settled()
      let sent = rig.shell.sent.filter { $0.tag == kMsgTagCommand }.compactMap(\.json)
      check(sent.isEmpty && rig.requests.isEmpty && rig.state.alternatives == nil,
            "chosen after the selection became [3, 4]: no selection, no query, no opening (\(commandNames(sent)))")
      check(rig.state.snapshot?.selection == [3, 4], "the selection stays [3, 4]")
    }
    let rig = AlternativesRig(self, selection: [2, 3])
    let editor = alternativesEditor(rig)
    defer { editor.window.close() }
    let menu = editor.blockMenu(4)
    let titles = blockMenuTitles(menu)
    guard let menu, let index = titles.firstIndex(of: "Try another chord (select one chord)") else {
      return check(false, "two selected, a third right-clicked: the disabled caption (\(titles))")
    }
    check(!menu.items[index].isEnabled, "the item is disabled on a block outside the selection")
    check(rig.state.alternativesTarget(eventId: 4) == nil, "no target is offered")
    rig.shell.clear()
    menu.performActionForItem(at: index)
    editor.settled()
    let commands = rig.shell.sent.filter { $0.tag == kMsgTagCommand }.compactMap(\.json)
    check(commands.isEmpty && rig.requests.isEmpty && rig.state.alternatives == nil,
          "invoking its action directly sends no selection, query or replacement (\(commandNames(commands)))")
    check(rig.state.snapshot?.selection == [2, 3], "the selection is unchanged")
  }

  /// The popover's canvas, as the fit popover's.
  static let alternativesCanvas = CGSize(width: 460, height: 720)

  /// The list of `opening` rendered alone (the fit-popover pattern) from `rig`'s state; the probe's frames and texts.
  func renderAlternatives(_ name: String, _ rig: AlternativesRig, _ opening: AlternativesOpening,
                          dynamicType: DynamicTypeSize = .large,
                          height: CGFloat? = nil) -> (frames: [String: CGRect], texts: [String: String]) {
    print("  -- \(name)")
    let probe = FrameProbe()
    let size = CGSize(width: Self.alternativesCanvas.width, height: height ?? Self.alternativesCanvas.height)
    let root = AlternativesPopoverView(opening: opening)
      .probeFrame("alternatives.container")
      .dynamicTypeSize(dynamicType)
      .environmentObject(rig.state)
      .environment(\.frameProbe, probe)
      .defaultAppStorage(MemoryDefaults())
      .frame(width: size.width, height: size.height, alignment: .topLeading)
      .background(Color(nsColor: .windowBackgroundColor))
    let (host, window) = render(root, size: size, probe: probe)
    printFrames(probe.frames)
    writePNG(host, to: out.appendingPathComponent("\(currentMode)-\(name)-\(Int(size.width))x\(Int(size.height)).png"))
    check(window.isVisible == false, "\(name): the window was never on screen")
    let result = (probe.frames, probe.texts)
    window.contentView = nil
    window.close()
    return result
  }

  /// The rows' frames in index order, checked: each inside the 400-pt content, in order top to bottom, none
  /// overlapping, and each one's sentence inside its row.
  @discardableResult
  func checkAlternativesRows(_ frames: [String: CGRect], name: String, rows: Int) -> [CGRect] {
    guard let container = frames["alternatives.container"] else {
      check(false, "\(name): the list was laid out")
      return []
    }
    check(abs(container.width - AlternativesPopoverView.width) < 0.5,
          String(format: "%@: the content is %.0f pt wide (%.1f)", name, AlternativesPopoverView.width, container.width))
    let found = (0..<rows).compactMap { frames["alternatives.row.\($0)"] }
    check(found.count == rows && frames["alternatives.row.\(rows)"] == nil,
          "\(name): \(rows) row probes (\(found.count))")
    for (index, row) in found.enumerated() {
      check(inside(row, container), "\(name): row \(index) lies inside the content (\(describe(row)))")
      if let sentence = frames["alternatives.sentence.\(index)"] {
        check(inside(sentence, row), "\(name): row \(index)'s sentence lies inside its row, unclipped")
      } else {
        check(false, "\(name): row \(index) has its sentence")
      }
    }
    for (upper, lower) in zip(found, found.dropFirst()) {
      check(upper.maxY <= lower.minY + 0.5, "\(name): rows in order, none overlapping (\(describe(upper)) above \(describe(lower)))")
    }
    return found
  }

  func checkAlternativesPopover() {
    let rig = AlternativesRig(self, selection: [4])
    guard let opening = openAlternatives(rig) else { return check(false, "the G list opened") }
    let (frames, texts) = renderAlternatives("g-c-major", rig, opening)
    let rows = checkAlternativesRows(frames, name: "g-c-major", rows: 8)
    check(frames["alternatives.heading.start"] == nil, "the start row has no heading")
    let headings = ["sameRoot": ("Same root", 1), "oneNoteDifferent": ("One note different", 4), "bolder": ("Bolder", 6)]
    for (group, (title, first)) in headings {
      guard let heading = frames["alternatives.heading.\(group)"] else {
        check(false, "the \(title) heading was laid out"); continue
      }
      check(texts["alternatives.heading.\(group)"] == title, "the \(group) heading reads \(title)")
      if rows.indices.contains(first) {
        check(heading.maxY <= rows[first].minY + 0.5 && (first == 0 || heading.minY >= rows[first - 1].maxY - 0.5),
              "the \(title) heading sits between rows \(first - 1) and \(first)")
      }
    }
    let outside = (0..<8).filter { frames["alternatives.outside.\($0)"] != nil }
    check(outside == [1, 5, 6, 7], "the outside caption on the four outside rows (\(outside))")
    check(texts["alternatives.outside.5"] == "outside C major", "the caption reads the engine's tag")
    check(texts["alternatives.sentence.5"] == "Keeps B and D. G moves down to F♯.", "a sentence shows glyphs")
    check(texts["alternatives.symbol.6"] == "E♭" && texts["alternatives.roman.6"] == "♭III", "symbol and numeral glyphs")
    check((0..<8).filter { frames["alternatives.current.\($0)"] != nil } == [0], "the start row wears the current mark")
    check(texts["alternatives.sentence.0"] == "G, where you started.", "the start row's sentence")

    // Long sentences and caption wrap, unclipped, inside the width.
    let long = AlternativesRig(self, selection: [4])
    long.answer = { [unowned long] message in
      long.engineAnswer(to: message) { object in
        var rows = object["rows"] as! [[String: Any]]
        rows[5]["sentence"] = "Keeps B, D and F#. G moves down to F# while C# moves up to D#, and Eb stays where it was."
        rows[7]["sentence"] = "Keeps B."
        object["rows"] = rows
        object["outside"] = ["text": "outside F# Lydian dominant with a much longer caption than usual",
                             "spoken": "outside F sharp Lydian dominant"]
      }
    }
    guard let longOpening = openAlternatives(long) else { return check(false, "the long list opened") }
    let (longFrames, _) = renderAlternatives("long", long, longOpening)
    let longRows = checkAlternativesRows(longFrames, name: "long", rows: 8)
    if longRows.count == 8, let caption = longFrames["alternatives.outside.5"] {
      check(longRows[5].height - longRows[2].height >= 12,
            "the long sentence and caption wrap: row 5 is taller than row 2 (\(longRows[5].height) vs \(longRows[2].height))")
      check(inside(caption, longRows[5]), "the long caption lies inside its row")
    }

    // In the editor, scrolled sideways: the presenter keeps block 4's bounds.
    let wide = AlternativesRig(self, selection: [4])
    wide.edit { object in
      var events = object["events"] as! [[String: Any]]
      events[0]["lengthBeats"] = 40.0
      object["events"] = events
    }
    let editor = alternativesEditor(wide)
    defer { editor.window.close() }
    openAlternatives(wide)
    editor.settled()
    func samePlace(_ what: String) {
      guard let presenter = editor.probe.frames["alternatives.presenter"], let block = editor.probe.frames["block.4"] else {
        return check(false, "\(what): the presenter and block 4 were laid out")
      }
      check(abs(presenter.minX - block.minX) < 0.5 && abs(presenter.maxX - block.maxX) < 0.5
              && abs(presenter.minY - block.minY) < 0.5 && abs(presenter.maxY - block.maxY) < 0.5 && presenter.width > 0,
            "\(what): the presenter has block 4's bounds (\(describe(presenter)), \(describe(block)))")
    }
    samePlace("before scrolling")
    if let before = editor.probe.frames["block.4"],
       let scroll = scrollView(in: editor.host, containing: CGPoint(x: 300, y: before.midY), window: editor.window) {
      let clip = scroll.contentView
      clip.scroll(to: CGPoint(x: clip.bounds.minX + 150, y: clip.bounds.minY))
      scroll.reflectScrolledClipView(clip)
      editor.settled()
      let moved = editor.probe.frames["block.4"].map { before.minX - $0.minX } ?? 0
      check(abs(moved - 150) < 0.5, "the strip scrolled 150 pt (block 4 moved \(moved) pt)")
      samePlace("after a horizontal scroll")
    } else {
      check(false, "the strip's scroll view was found")
    }
  }

  func checkAlternativesPopoverReopen() {
    // Review round 1, finding 4: a binding keeps to its own opening for reads too.
    do {
      let rig = AlternativesRig(self, selection: [4])
      guard let a = openAlternatives(rig) else { return check(false, "opening A presented") }
      let bindingA = presenterBinding(rig)
      bindingA.wrappedValue = nil
      guard let b = openAlternatives(rig), b.serial != a.serial else { return check(false, "opening B presented") }
      check(bindingA.wrappedValue == nil, "A's retained binding reads nothing once B is open (\(String(describing: bindingA.wrappedValue?.serial)))")
      bindingA.wrappedValue = nil
      check(rig.state.presentedAlternatives == b, "A's binding leaves B open")
      // A binding built before the deferred presentation reads its opening once presented and closes it.
      guard let target = rig.state.alternativesTarget(eventId: 4) else { return check(false, "a target") }
      rig.state.openAlternatives(target)
      let early = presenterBinding(rig)
      check(early.wrappedValue == nil, "before its presentation the binding reads nothing")
      drainMainQueue()
      guard let c = rig.state.presentedAlternatives else { return check(false, "opening C presented") }
      check(early.wrappedValue == c, "the early binding reads its opening once presented")
      early.wrappedValue = nil
      check(rig.state.alternatives == nil, "the early binding closes its opening")
    }
    let rig = AlternativesRig(self, selection: [4])
    guard let first = openAlternatives(rig) else { return check(false, "the first opening presented") }
    let firstBinding = presenterBinding(rig)
    check(firstBinding.wrappedValue == first, "the presenter binds the opening shown")
    firstBinding.wrappedValue = nil
    check(rig.state.alternatives == nil, "closing through the binding ends it")
    guard let second = openAlternatives(rig), second.serial != first.serial else {
      return check(false, "a reopen is a new opening")
    }
    firstBinding.wrappedValue = nil
    check(rig.state.presentedAlternatives == second, "the first binding's late write leaves the reopened list open")
    // Another block: the content belongs to its own opening; the old rows are never drawn.
    guard let third = openAlternatives(rig, eventId: 3), third.target.eventId == 3 else {
      return check(false, "the list opened on block 3")
    }
    let binding = presenterBinding(rig)
    check(binding.wrappedValue == third && binding.wrappedValue?.serial != second.serial,
          "the presenter binds block 3's opening")
    let (frames, texts) = renderAlternatives("block-3", rig, third)
    check(texts["alternatives.symbol.0"] == "F" && frames["alternatives.current.0"] != nil,
          "the drawn start row is block 3's F (\(texts["alternatives.symbol.0"] ?? "none")), never G's")
    presenterBinding(rig).wrappedValue = nil
    check(rig.state.alternatives == nil, "its own binding closes it")
  }

  func checkAlternativesEmptyDefensive() {
    let rig = AlternativesRig(self, selection: [4])
    rig.answer = { [unowned rig] message in
      rig.engineAnswer(to: message) { object in
        object["rows"] = [(object["rows"] as! [[String: Any]])[0]]
      }
    }
    guard let opening = openAlternatives(rig) else { return check(false, "the list with only its start row opened") }
    let (frames, texts) = renderAlternatives("empty", rig, opening)
    checkAlternativesRows(frames, name: "empty", rows: 1)
    check(texts["alternatives.empty"] == "Nothing close.", "the defensive line reads \"Nothing close.\"")
    if let empty = frames["alternatives.empty"], let start = frames["alternatives.row.0"] {
      check(empty.minY >= start.maxY - 0.5, "the line sits under the start row")
    } else {
      check(false, "the defensive line was laid out")
    }
    check(["sameRoot", "oneNoteDifferent", "bolder"].allSatisfy { frames["alternatives.heading.\($0)"] == nil },
          "no heading")
    let full = AlternativesRig(self, selection: [4])
    guard let fullOpening = openAlternatives(full) else { return check(false, "the G list opened") }
    let (fullFrames, _) = renderAlternatives("full", full, fullOpening)
    check(fullFrames["alternatives.empty"] == nil, "a full list has no defensive line")
  }

  /// Row `index` of the open list as the popover draws it now, and its callbacks from the popover's own factory (keep a
  /// note plan D26a), so that everything a row passes on is under test; nil without a list or such a row.
  func drawnRow(_ state: ChordLabState, index: Int) -> (row: AlternativeDisplayRow,
                                                        callbacks: AlternativesPopoverView.RowCallbacks)? {
    guard let opening = state.alternatives,
          let row = state.alternativesSections(opening).flatMap(\.rows).first(where: { $0.index == index }) else {
      return nil
    }
    return (row, AlternativesPopoverView.callbacks(for: row, opening: opening, state: state))
  }

  /// A row's mouse view configured as the popover configures it, in an offscreen window at a known place.
  @MainActor final class AlternativesMouseRig {
    let window: NSWindow
    let view: PressRowMouseNSView
    init(_ callbacks: AlternativesPopoverView.RowCallbacks) {
      window = NSWindow(contentRect: CGRect(x: -30000, y: -30000, width: 400, height: 300), styleMask: [.borderless],
                        backing: .buffered, defer: false)
      window.isReleasedWhenClosed = false
      view = PressRowMouseNSView(frame: CGRect(x: 0, y: 0, width: 200, height: 30))
      AlternativesPopoverView.configure(view, callbacks: callbacks)
      window.contentView?.addSubview(view)
    }
  }

  func checkAlternativesMouse() {
    let rig = AlternativesRig(self, selection: [4])
    guard openAlternatives(rig) != nil else { return check(false, "the list opened") }
    let inside = CGPoint(x: 100, y: 300 - 15)    // the window's top-left coordinates: inside the view
    let outside = CGPoint(x: 300, y: 300 - 15)
    func starts() -> [Int] { rig.previews.filter { $0["on"] as? Bool == true }.compactMap { $0["id"] as? Int } }
    func stops() -> [Int] { rig.previews.filter { $0["on"] as? Bool == false }.compactMap { $0["id"] as? Int } }
    func commandCount() -> Int { rig.shell.sent.filter { $0.tag == kMsgTagCommand }.count }
    /// One case: a fresh mouse view on row `index`, `body` driving it; then every accepted press has exactly one
    /// matching Stop, no keep-alive is left, and exactly `replaces` commands went.
    func run(_ what: String, index: Int = 4, replaces: Int = 0, _ body: (AlternativesMouseRig, NSWindow) -> Void) {
      rig.shell.clear()
      guard let drawn = drawnRow(rig.state, index: index) else { return check(false, "\(what): row \(index) is drawn") }
      let mouse = AlternativesMouseRig(drawn.callbacks)
      body(mouse, mouse.window)
      let started = starts(), stopped = stops()
      check(started.allSatisfy { id in stopped.filter { $0 == id }.count == 1 } && stopped.count == started.count,
            "\(what): every accepted press has exactly one matching Stop (starts \(started), stops \(stopped))")
      check(!rig.state.isKeepingPreviewAlive, "\(what): no keep-alive is left")
      check(commandCount() == replaces, "\(what): \(replaces) replacement(s) (\(commandCount()))")
      mouse.view.removeFromSuperview()
      mouse.window.close()
    }
    let t0 = ProcessInfo.processInfo.systemUptime
    run("a ⌃-click") { m, w in
      m.view.mouseDown(with: mouseEvent(.leftMouseDown, at: inside, in: w, flags: .control, timestamp: t0))
      m.view.mouseUp(with: mouseEvent(.leftMouseUp, at: inside, in: w, flags: .control, timestamp: t0 + 0.1))
      check(starts().isEmpty && stops().isEmpty, "a ⌃-click sends neither Start nor Stop")
    }
    run("a hold released inside") { m, w in
      m.view.mouseDown(with: mouseEvent(.leftMouseDown, at: inside, in: w, timestamp: t0))
      check(starts().count == 1, "the press starts one preview")
      m.view.mouseUp(with: mouseEvent(.leftMouseUp, at: inside, in: w, timestamp: t0 + 0.5))
    }
    run("a quick click inside", replaces: 1) { m, w in
      m.view.mouseDown(with: mouseEvent(.leftMouseDown, at: inside, in: w, timestamp: t0))
      m.view.mouseUp(with: mouseEvent(.leftMouseUp, at: inside, in: w, timestamp: t0 + 0.1))
    }
    check(rig.state.alternatives.map { rig.state.alternativesCurrentRow($0) } == 4, "the click made Em current")
    rig.setChord(4, root: 7, type: "maj")
    // Review round 1, finding 1: press at 1.0 s, again at 1.2 s, the first press's delayed up stamped 1.1 s: older than
    // the held press's down, so it ends nothing and swaps nothing; the second press's own up then acts.
    run("a superseded press's delayed up", replaces: 1) { m, w in
      m.view.mouseDown(with: mouseEvent(.leftMouseDown, at: inside, in: w, timestamp: t0 + 1.0))
      m.view.mouseDown(with: mouseEvent(.leftMouseDown, at: inside, in: w, timestamp: t0 + 1.2))
      m.view.mouseUp(with: mouseEvent(.leftMouseUp, at: inside, in: w, timestamp: t0 + 1.1))
      check(commandCount() == 0 && starts().count == 2 && stops().count == 1,
            "the first press's delayed up swaps nothing and leaves the second press held")
      m.view.mouseUp(with: mouseEvent(.leftMouseUp, at: inside, in: w, timestamp: t0 + 1.25))
    }
    rig.setChord(4, root: 7, type: "maj")
    run("a ⌃-click after a missed up") { m, w in
      m.view.mouseDown(with: mouseEvent(.leftMouseDown, at: inside, in: w, timestamp: t0))
      m.view.mouseDown(with: mouseEvent(.leftMouseDown, at: inside, in: w, flags: .control, timestamp: t0 + 0.1))
      check(stops().count == 1, "the ⌃-click's down ends the press whose up was missed")
      m.view.mouseUp(with: mouseEvent(.leftMouseUp, at: inside, in: w, timestamp: t0 + 0.15))
    }
    run("a quick button up outside") { m, w in
      m.view.mouseDown(with: mouseEvent(.leftMouseDown, at: inside, in: w, timestamp: t0))
      m.view.mouseUp(with: mouseEvent(.leftMouseUp, at: outside, in: w, timestamp: t0 + 0.1))
    }
    run("focus loss") { m, w in
      m.view.mouseDown(with: mouseEvent(.leftMouseDown, at: inside, in: w, timestamp: t0))
      NotificationCenter.default.post(name: NSWindow.didResignKeyNotification, object: w)
      m.view.mouseUp(with: mouseEvent(.leftMouseUp, at: inside, in: w, timestamp: t0 + 0.1))
    }
    run("the application resigning active") { m, w in
      m.view.mouseDown(with: mouseEvent(.leftMouseDown, at: inside, in: w, timestamp: t0))
      NotificationCenter.default.post(name: NSApplication.didResignActiveNotification, object: nil)
      m.view.mouseUp(with: mouseEvent(.leftMouseUp, at: inside, in: w, timestamp: t0 + 0.1))
    }
    run("a dismantle mid-press") { m, w in
      m.view.mouseDown(with: mouseEvent(.leftMouseDown, at: inside, in: w, timestamp: t0))
      PressRowMouseView.dismantleNSView(m.view, coordinator: ())
      m.view.mouseUp(with: mouseEvent(.leftMouseUp, at: inside, in: w, timestamp: t0 + 0.1))
    }
    run("a superseded down") { m, w in
      m.view.mouseDown(with: mouseEvent(.leftMouseDown, at: inside, in: w, timestamp: t0))
      m.view.mouseDown(with: mouseEvent(.leftMouseDown, at: inside, in: w, timestamp: t0 + 0.2))
      check(starts().count == 2 && stops().count == 1, "the second down ends the first press, then starts its own")
      m.view.mouseUp(with: mouseEvent(.leftMouseUp, at: inside, in: w, timestamp: t0 + 0.9))
    }
    run("Panic mid-press") { m, w in
      m.view.mouseDown(with: mouseEvent(.leftMouseDown, at: inside, in: w, timestamp: t0))
      rig.state.panic()
      m.view.mouseUp(with: mouseEvent(.leftMouseUp, at: inside, in: w, timestamp: t0 + 0.1))
    }
    run("a lost release (the keep-alive's)") { m, w in
      m.view.mouseDown(with: mouseEvent(.leftMouseDown, at: inside, in: w, timestamp: t0))
      rig.state.releaseHeld()
      m.view.mouseUp(with: mouseEvent(.leftMouseUp, at: inside, in: w, timestamp: t0 + 0.1))
    }
    run("an old token's release after a reopen") { m, w in
      m.view.mouseDown(with: mouseEvent(.leftMouseDown, at: inside, in: w, timestamp: t0))
      openAlternatives(rig)                       // a newer opening of the same block ends the press
      check(stops().count == 1, "the reopen ends the held press once")
      m.view.mouseUp(with: mouseEvent(.leftMouseUp, at: inside, in: w, timestamp: t0 + 0.1))
    }
    run("a press on a closed list") { m, w in
      if let open = rig.state.alternatives { rig.state.dismissAlternatives(serial: open.serial) }
      m.view.mouseDown(with: mouseEvent(.leftMouseDown, at: inside, in: w, timestamp: t0))
      m.view.mouseUp(with: mouseEvent(.leftMouseUp, at: inside, in: w, timestamp: t0 + 0.1))
      check(starts().isEmpty, "a press on a closed list starts nothing")
    }
  }

  func checkAlternativesAccessibility() {
    let rig = AlternativesRig(self, selection: [4])
    guard let opening = openAlternatives(rig), let result = opening.answer else { return check(false, "the list opened") }
    func actions(_ index: Int) -> [(name: String, run: () -> Void)] {
      drawnRow(rig.state, index: index)?.callbacks.actions ?? []
    }
    check(actions(0).map(\.name) == ["Hear"], "the current row offers Hear and no Use (\(actions(0).map(\.name)))")
    check(actions(4).map(\.name) == ["Hear", "Use"], "Em offers Hear and Use (\(actions(4).map(\.name)))")
    check(AlternativesModel.label(result.rows[4], outside: result.outside, current: false)
            == "E minor, iii, Keeps G and B. D moves up to E.", "Em's label (D19)")
    rig.shell.clear()
    actions(4).first { $0.name == "Hear" }?.run()
    let started = rig.previews.filter { $0["on"] as? Bool == true }
    check(started.count == 1 && started.first?["pitches"] as? [Int] == [64, 67, 71], "Hear starts one preview of Em")
    RunLoop.main.run(until: Date().addingTimeInterval(ChordLabState.alternativesHearSeconds + 0.3))
    let stopped = rig.previews.filter { $0["on"] as? Bool == false }
    check(stopped.count == 1 && stopped.first?["id"] as? Int == started.first?["id"] as? Int,
          "Hear ends its one preview after \(ChordLabState.alternativesHearSeconds) s")
    check(rig.shell.sent.filter { $0.tag == kMsgTagCommand }.isEmpty && !rig.state.isKeepingPreviewAlive,
          "Hear sends no command and leaves nothing held")
    // Hear, then another press before its end: the other press ends it; its late end does nothing.
    rig.shell.clear()
    actions(4).first { $0.name == "Hear" }?.run()
    let token = rig.state.pressAlternativeRow(index: 2, serial: opening.serial, requiredRevision: nil)
    RunLoop.main.run(until: Date().addingTimeInterval(ChordLabState.alternativesHearSeconds + 0.3))
    check(rig.state.heldCellId == "alt-\(opening.serial)-2", "Hear's late end leaves the newer press held")
    if let token { rig.state.releaseAlternativeRow(altUp(0.5), token: token) }
    let use = commands(rig.shell) { actions(4).first { $0.name == "Use" }?.run() }
    check(isOneReplace(use, id: 4, root: 4, type: "min"), "Use swaps to Em (\(use))")
    check(actions(4).map(\.name) == ["Hear"], "Em, now current, offers no Use")
    check(actions(0).map(\.name) == ["Hear", "Use"], "the start row offers Use again")
    rig.setChord(4, root: 5, type: "maj")         // changed elsewhere: Use goes through the same checks
    let other = commands(rig.shell) { actions(6).first { $0.name == "Use" }?.run() }
    check(isOneReplace(other, id: 4, root: 3, type: "maj"), "Use swaps from the latest chord (\(other))")
    // Review round 1, finding 3: Use carries the chord drawn when its action was built; an edit before it runs makes it
    // do nothing, and an action built after the edit swaps.
    rig.setChord(4, root: 7, type: "maj")
    let built = actions(4)
    check(built.map(\.name) == ["Hear", "Use"], "Em offers Use while the block holds G")
    rig.setChord(4, root: 5, type: "maj")
    let stale = commands(rig.shell) { built.first { $0.name == "Use" }?.run() }
    check(stale.isEmpty, "a Use built on G does nothing once the block holds F (\(stale))")
    rig.setChord(4, root: 7, type: "maj")
    let staleAfterUndo = commands(rig.shell) { built.first { $0.name == "Use" }?.run() }
    check(staleAfterUndo.isEmpty, "back on G after the edit, it still does nothing (finding 2's rule) (\(staleAfterUndo))")
    rig.setChord(4, root: 5, type: "maj")
    let fresh = commands(rig.shell) { actions(4).first { $0.name == "Use" }?.run() }
    check(isOneReplace(fresh, id: 4, root: 4, type: "min"), "a Use built after the edit swaps (\(fresh))")
    rig.state.applyLinkState(json: Scenario.follower(self, status: "playing"))
    check(actions(4).isEmpty, "a follower has no list and no actions")
  }

  // MARK: Review round 1, finding 9: large text

  /// The text scale the list must take at `.accessibility3`, and the row's fonts at 1.
  static let largeTextScale: CGFloat = 1.75

  /// The G list (with a long sentence and caption) at the ordinary size and at `.accessibility3`, both at the fixed
  /// width: at large text every row, sentence, symbol, numeral and outside caption is laid out whole inside the content,
  /// the symbol and numeral columns are wide enough for their text at the larger size, and the rows really grew.
  func checkAlternativesLargeText() {
    let rig = AlternativesRig(self, selection: [4])
    rig.answer = { [unowned rig] message in
      rig.engineAnswer(to: message) { object in
        var rows = object["rows"] as! [[String: Any]]
        rows[5]["sentence"] = "Keeps B and D. G moves down to F# while the bass stays where it was before."
        object["rows"] = rows
        object["outside"] = ["text": "outside C major, borrowed from a key far away", "spoken": "outside C major"]
      }
    }
    guard let opening = openAlternatives(rig) else { return check(false, "the list opened") }
    check(AlternativesPopoverView.textScale(.accessibility3) == Self.largeTextScale
            && AlternativesPopoverView.textScale(.large) == 1, "the list scales its text 1.75 times at .accessibility3")
    let (normal, _) = renderAlternatives("normal", rig, opening)
    let (large, texts) = renderAlternatives("large", rig, opening, dynamicType: .accessibility3, height: 1600)
    let rows = checkAlternativesRows(large, name: "large", rows: 8)
    guard rows.count == 8, let container = large["alternatives.container"] else { return }
    check(container.maxY <= 1600, "the whole list lies inside the canvas (\(describe(container)))")
    for index in 0..<8 {
      guard let normalRow = normal["alternatives.row.\(index)"] else { check(false, "row \(index) at normal size"); continue }
      check(rows[index].height >= normalRow.height * 1.4,
            "row \(index) grew with the text (\(normalRow.height) to \(rows[index].height))")
      for part in ["symbol", "roman"] {
        guard let frame = large["alternatives.\(part).\(index)"], let text = texts["alternatives.\(part).\(index)"] else {
          check(false, "row \(index)'s \(part) was laid out"); continue
        }
        let size: CGFloat = part == "symbol" ? 13 : 11
        let weight: NSFont.Weight = part == "symbol" ? .medium : .regular
        let ideal = (text as NSString).size(withAttributes: [.font: NSFont.systemFont(ofSize: size * Self.largeTextScale,
                                                                                        weight: weight)]).width
        check(frame.width + 0.5 >= ideal && inside(frame, rows[index]),
              "row \(index)'s \(part) \"\(text)\" has room at the larger size (\(frame.width) for \(ideal))")
      }
    }
    for index in [1, 5, 6, 7] {
      if let caption = large["alternatives.outside.\(index)"] {
        check(inside(caption, rows[index]) && caption.height > 0, "row \(index)'s outside caption lies whole in its row")
      } else {
        check(false, "row \(index)'s outside caption was laid out")
      }
    }
  }

  // MARK: Review round 1, finding 1: the Fit list's rows share the mouse view

  func checkFitMouse() {
    let (state, shell) = fitState()
    state.openFit(trackId: 1)
    guard let fit = state.snapshot?.fit, let row = fit.rows.first(where: { !$0.now }), let drawn = renderedList(state) else {
      return check(false, "the open fit list has a row that is not the current chord")
    }
    let window = NSWindow(contentRect: CGRect(x: -30000, y: -30000, width: 400, height: 300), styleMask: [.borderless],
                          backing: .buffered, defer: false)
    window.isReleasedWhenClosed = false
    defer { window.close() }
    let view = PressRowMouseNSView(frame: CGRect(x: 0, y: 0, width: 200, height: 30))
    let rowView = PressRowMouseView(row: row, rendered: drawn, state: state)
    view.press = rowView.press
    view.release = rowView.release
    window.contentView?.addSubview(view)
    let inside = CGPoint(x: 100, y: 300 - 15)
    let t0 = ProcessInfo.processInfo.systemUptime
    func stops() -> Int { shell.sent.filter { $0.tag == kMsgTagPreview && $0.json?["on"] as? Bool == false }.count }
    shell.clear()
    let delayed = replaces(shell) {
      view.mouseDown(with: mouseEvent(.leftMouseDown, at: inside, in: window, timestamp: t0 + 1.0))
      view.mouseDown(with: mouseEvent(.leftMouseDown, at: inside, in: window, timestamp: t0 + 1.2))
      view.mouseUp(with: mouseEvent(.leftMouseUp, at: inside, in: window, timestamp: t0 + 1.1))
    }
    check(delayed.isEmpty && stops() == 1, "fit: the first press's delayed up replaces nothing (\(delayed))")
    let own = replaces(shell) {
      view.mouseUp(with: mouseEvent(.leftMouseUp, at: inside, in: window, timestamp: t0 + 1.25))
    }
    check(own.count == 1 && stops() == 2, "fit: the second press's own quick up replaces once (\(own))")
    state.openFit(trackId: 1)
    guard let again = state.snapshot?.fit?.rows.first(where: { !$0.now }), let redrawn = renderedList(state) else {
      return check(false, "fit: the list is open again with a row that is not current")
    }
    let next = PressRowMouseView(row: again, rendered: redrawn, state: state)
    view.press = next.press
    view.release = next.release
    shell.clear()
    let control = replaces(shell) {
      view.mouseDown(with: mouseEvent(.leftMouseDown, at: inside, in: window, timestamp: t0 + 2.0))
      view.mouseDown(with: mouseEvent(.leftMouseDown, at: inside, in: window, flags: .control, timestamp: t0 + 2.1))
      view.mouseUp(with: mouseEvent(.leftMouseUp, at: inside, in: window, timestamp: t0 + 2.15))
    }
    check(control.isEmpty && stops() == 1, "fit: a ⌃-click after a missed up replaces nothing and ends the press once (\(control))")
    check(!state.isKeepingPreviewAlive, "fit: no keep-alive is left")
  }
}
