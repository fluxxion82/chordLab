import AppKit
import Combine
import SwiftUI

// MARK: - Keep a note: the hints in the editor (keep a note plan Task 8)

extension Scenario {
  /// The Keep a note modes, one size each (`keep-small` draws the smallest window itself).
  static let keepHints: [Scenario] = {
    let one = [ViewHarness.sizes[0]]
    let modes: [(String, @MainActor (Harness) -> Void)] = [
      ("keep-menu-shared", { $0.checkKeepMenuShared() }),
      ("keep-menu-swap", { $0.checkKeepMenuSwap() }),
      ("keep-menu-nothing", { $0.checkKeepMenuNothing() }),
      ("keep-menu-stale", { $0.checkKeepMenuStale() }),
      ("keep-open-several-selected", { $0.checkKeepOpenSeveralSelected() }),
      ("keep-open-scrolls", { $0.checkKeepOpenScrolls() }),
      ("keep-open-visible-already", { $0.checkKeepOpenVisibleAlready() }),
      ("keep-strip-fits", { $0.checkKeepStripFits() }),
      ("keep-open-wide", { $0.checkKeepOpenWide() }),
      ("keep-open-scrolled-away", { $0.checkKeepOpenScrolledAway() }),
      ("keep-open-edit-in-selection", { $0.checkKeepOpenEditInSelection() }),
      ("keep-open-edit-in-reply", { $0.checkKeepOpenEditInReply() }),
      ("keep-open-edit-before-look", { $0.checkKeepOpenEditBeforeLook() }),
      ("keep-open-edit-after", { $0.checkKeepOpenEditAfter() }),
      ("keep-open-superseded", { $0.checkKeepOpenSuperseded() }),
      ("keep-line-shared", { $0.checkKeepLineShared() }),
      ("keep-line-swap", { $0.checkKeepLineSwap() }),
      ("keep-line-nothing", { $0.checkKeepLineNothing() }),
      ("keep-line-sections", { $0.checkKeepLineSections() }),
      ("keep-following", { $0.checkKeepFollowing() }),
      ("keep-list-shared", { $0.checkKeepListShared() }),
      ("keep-list-live", { $0.checkKeepListLive() }),
      ("keep-list-row", { $0.checkKeepListRow() }),
      ("keep-list-press-revision", { $0.checkKeepListPressRevision() }),
      ("keep-list-press-unchanged", { $0.checkKeepListPressUnchanged() }),
      ("keep-small", { $0.checkKeepSmall() }),
      ("keep-large-text", { $0.checkKeepLargeText() }),
      ("keep-refused", { $0.checkKeepRefused() }),
    ]
    return modes.map { name, run in Scenario.custom(name: name, sizes: one) { h, _ in run(h) } }
  }()
}

/// The hints of the modes, as the engine writes them, and the sentences they must show.
enum KeepHints {
  static let swapText = "Change G to Gsus4 to keep C in every chord."
  static let swapMenuTitle = "Change G to Gsus4 to keep C in every chord…"
  static let keepsC = "Keeps C in every chord."
  static let keepsA = "Keeps A in every chord."
  static let sharedText = "Every chord has E."

  /// Verse's: chord 2, G, to Gsus4 for C.
  static let swap = swapHint(eventId: 2, from: (7, "maj", "G"), to: (7, "sus4", "Gsus4"), note: (0, "C"))
  /// The same chord to Gsus2 for A: what the engine offers for F G Am F.
  static let swapToSus2 = swapHint(eventId: 2, from: (7, "maj", "G"), to: (7, "sus2", "Gsus2"), note: (9, "A"))
  /// Chorus's: every chord has E.
  static let shared: [String: Any] = ["kind": "shared", "note": ["pc": 4, "name": "E", "spoken": "E"], "text": sharedText]

  static func swapHint(eventId: Int, from: (Int, String, String), to: (Int, String, String),
                       note: (Int, String)) -> [String: Any] {
    ["kind": "swap", "note": ["pc": note.0, "name": note.1, "spoken": note.1], "eventId": eventId,
     "from": ["root": from.0, "type": from.1, "symbol": from.2], "to": ["root": to.0, "type": to.1, "symbol": to.2],
     "text": "Change \(from.2) to \(to.2) to keep \(note.1) in every chord.", "rowText": "Keeps \(note.1) in every chord."]
  }
}

extension AlternativesRig {
  /// The rig on `snapshot-keep-a-note.json` (Verse C G Am F, chords 1 to 4, whose hint is chord 2's swap; Chorus FΔ7
  /// Em7 Am7 CΔ7, chords 5 to 8, which share E) with `selection` selected and `edit` applied before the first snapshot.
  /// A selection answers with the revision unmoved, as the engine's does.
  static func keep(_ h: Harness, selection: [Int] = [1], edit: (inout [String: Any]) -> Void = { _ in }) -> AlternativesRig {
    var object = try! JSONSerialization.jsonObject(with: h.data("snapshot-keep-a-note.json")) as! [String: Any]
    object["selectedEventIds"] = selection
    object["selectedEventId"] = selection.last.map { $0 as Any } ?? NSNull()
    edit(&object)
    return AlternativesRig(h, document: object, selectionMovesRevision: false)
  }

  /// The rig on Verse's four chords alone, without sections: a sketch whose own hint is `hint` (nil: none).
  static func axis(_ h: Harness, selection: [Int] = [1], hint: [String: Any]? = KeepHints.swap,
                   edit: (inout [String: Any]) -> Void = { _ in }) -> AlternativesRig {
    keep(h, selection: selection) { object in
      object["events"] = Array((object["events"] as! [[String: Any]]).prefix(4))
      object["sections"] = [Any]()
      setHint(hint, section: nil, in: &object)
      var tracks = object["tracks"] as! [[String: Any]]
      for i in tracks.indices {
        tracks[i]["fill"] = nil
        var notes = tracks[i]["notes"] as! [String: [Any]]
        let kept = (notes["anchor"] ?? []).indices.filter { ((notes["anchor"]![$0] as? Int) ?? 0) <= 4 }
        for (key, column) in notes { notes[key] = kept.map { column[$0] } }
        tracks[i]["notes"] = notes
      }
      object["tracks"] = tracks
      edit(&object)
    }
  }

  /// Chord `id` made `beats` long in `object`, for a strip wider than its window.
  static func lengthen(_ id: Int, to beats: Double, in object: inout [String: Any]) {
    var events = object["events"] as! [[String: Any]]
    for i in events.indices where events[i]["id"] as? Int == id { events[i]["lengthBeats"] = beats }
    object["events"] = events
  }

  /// Section `id`'s hint made `hint` (nil: none), or the standing one with `id` nil; not pushed.
  static func setHint(_ hint: [String: Any]?, section id: Int?, in object: inout [String: Any]) {
    guard let id else {
      object["hint"] = hint.map { $0 as Any } ?? NSNull()
      return
    }
    var sections = object["sections"] as! [[String: Any]]
    for i in sections.indices where sections[i]["id"] as? Int == id {
      sections[i]["hint"] = hint.map { $0 as Any } ?? NSNull()
    }
    object["sections"] = sections
  }

  /// What the plug-in sends when someone writes a B in the Lead under chord 2, G, of the sketch without sections: a new
  /// revision whose hint is gone (a B rules Gsus4 out), chord 2 selected alone, and every chord, the key and the lineage
  /// as they were.
  func writeB(_ h: Harness) {
    let edited = Harness.adding(noteId: 900, pitch: 71, start: 1920, length: 480, anchor: 2, trackId: 2,
                                to: try! JSONSerialization.data(withJSONObject: document))
    document = try! JSONSerialization.jsonObject(with: edited) as! [String: Any]
    Self.setHint(nil, section: nil, in: &document)
    document["selectedEventIds"] = [2]
    document["selectedEventId"] = 2
    push()
  }

  /// The commands sent since the last `clear`.
  var sentCommands: [[String: Any]] { shell.sent.filter { $0.tag == kMsgTagCommand }.compactMap(\.json) }

  /// The target of the hint of section `id` (nil: the standing one) as a view would take it now.
  func hintTarget(_ id: Int?) -> HintTarget? {
    KeepHint.target(sectionId: id, snapshot: state.snapshot, lineage: state.clipboardToken, following: false)
  }
}

/// What the strip showed in the very turn an opening became presented: `ChordLabState.alternatives` is watched, not
/// read afterwards.
@MainActor final class PresentationWatch {
  private(set) var count = 0
  private(set) var serial: Int?
  /// The probed frame of the opening's block, and the strip's visible span in the window, at that moment.
  private(set) var block: CGRect?
  private(set) var visible: ClosedRange<CGFloat>?
  private var watching: AnyCancellable?

  init(_ state: ChordLabState, probe: FrameProbe, scroll: NSScrollView?) {
    watching = state.$alternatives.sink { [weak self] opening in
      MainActor.assumeIsolated {
        guard let self, let opening, opening.presented else { return }
        self.count += 1
        self.serial = opening.serial
        self.block = probe.frames["block.\(opening.target.eventId)"]
        if let clip = scroll?.contentView {
          let frame = clip.convert(clip.bounds, to: nil)
          self.visible = frame.minX...frame.maxX
        }
      }
    }
  }

  /// Whether the whole width of the block lay in the visible span then; for a block wider than it, its leading edge.
  var blockWasInside: Bool {
    guard let block, let visible else { return false }
    let wide = block.width > visible.upperBound - visible.lowerBound
    return block.minX >= visible.lowerBound - 0.5 && (wide ? block.minX < visible.upperBound : block.maxX <= visible.upperBound + 0.5)
  }
}

extension Harness {
  // MARK: Helpers

  /// Runs the main run loop, laying `editor` out, until `done` or `seconds` have passed; whether `done` came true.
  @discardableResult
  func wait(_ editor: AlternativesEditor, upTo seconds: TimeInterval = 5, until done: () -> Bool) -> Bool {
    let end = Date().addingTimeInterval(seconds)
    while !done() {
      if Date() >= end { return false }
      editor.host.layoutSubtreeIfNeeded()
      RunLoop.main.run(until: Date().addingTimeInterval(0.01))
    }
    return true
  }

  /// The menu of section `id`'s span as a right-click asks for it.
  func spanMenu(_ editor: AlternativesEditor, _ id: Int) -> NSMenu? {
    guard let span = editor.probe.frames["section.span.\(id)"] else { return nil }
    return contextMenu(at: CGPoint(x: span.midX, y: span.midY), in: editor.window, host: editor.host)
  }

  /// The strip's horizontal scroll view (found under the row of blocks), when its content is wider than it.
  func strip(_ editor: AlternativesEditor) -> NSScrollView? {
    guard let row = editor.probe.frames["block.1"] else { return nil }
    return scrollView(in: editor.host, containing: CGPoint(x: editor.host.bounds.midX, y: row.midY), window: editor.window)
  }

  /// Scrolls the strip to `x` of its content (its far end for `.infinity`).
  func scrollStrip(_ editor: AlternativesEditor, to x: CGFloat) {
    guard let scroll = strip(editor) else { return check(false, "the strip's scroll view was found") }
    let clip = scroll.contentView
    let furthest = max(0, (scroll.documentView?.frame.width ?? 0) - clip.bounds.width)
    clip.scroll(to: CGPoint(x: min(x, furthest), y: clip.bounds.minY))
    scroll.reflectScrolledClipView(clip)
    editor.settled()
  }

  /// Whether `commands` is exactly one selection of chord `id`, under the first document.
  func isOneSelection(_ commands: [[String: Any]], of id: Int) -> Bool {
    commands.count == 1 && commands[0]["cmd"] as? String == "selectEvent" && commands[0]["id"] as? Int == id
      && commands[0]["lineage"] as? String == "doc-1"
  }

  func writeEditor(_ editor: AlternativesEditor, _ name: String = "editor") {
    let size = editor.host.bounds.size
    writePNG(editor.host, to: out.appendingPathComponent("\(currentMode)-\(name)-\(Int(size.width))x\(Int(size.height)).png"))
  }

  /// One item of a menu for the checks: its title, its place and whether it can be chosen.
  func menuItem(_ title: String, in menu: NSMenu) -> (index: Int, enabled: Bool)? {
    menuIndex(of: title, in: menu, currentMode).map { ($0, menu.items[$0].isEnabled) }
  }

  // MARK: The section menu (D21)

  func checkKeepMenuShared() {
    let rig = AlternativesRig.keep(self)
    let editor = alternativesEditor(rig)
    defer { editor.window.close() }
    writeEditor(editor)
    guard let menu = spanMenu(editor, 2) else { return check(false, "Chorus's span answers with its menu") }
    let titles = blockMenuTitles(menu)
    check(titles.prefix(3) == ["Chorus · bars 5–8", KeepHints.sharedText, "—"],
          "straight under the bars line is the shared note, then the divider (\(titles.prefix(4)))")
    check(menuItem(KeepHints.sharedText, in: menu)?.enabled == false, "the shared note is greyed")
    check(editor.probe.frames["keep.line"] == nil, "no standing line beside the sections")
    rig.shell.clear()
    choose(KeepHints.sharedText, in: menu, currentMode)
    editor.settled()
    check(rig.shell.sent.isEmpty && rig.state.alternatives == nil, "choosing it sends and opens nothing")
  }

  func checkKeepMenuSwap() {
    let rig = AlternativesRig.keep(self, selection: [1])
    let editor = alternativesEditor(rig)
    defer { editor.window.close() }
    guard let menu = spanMenu(editor, 1) else { return check(false, "Verse's span answers with its menu") }
    let titles = blockMenuTitles(menu)
    check(titles.prefix(3) == ["Verse · bars 1–4", KeepHints.swapMenuTitle, "—"],
          "straight under the bars line is the swap with \"…\", then the divider (\(titles.prefix(4)))")
    check(menuItem(KeepHints.swapMenuTitle, in: menu)?.enabled == true, "the swap can be chosen")
    rig.shell.clear()
    choose(KeepHints.swapMenuTitle, in: menu, currentMode)
    check(rig.state.presentedAlternatives == nil, "nothing is presented inside the menu's action")
    check(isOneSelection(rig.sentCommands, of: 2), "one selection, of chord 2 (\(commandNames(rig.sentCommands)))")
    check(rig.requests.count == 1 && rig.requests.first?["eventId"] as? Int == 2
            && rig.requests.first?["lineage"] as? String == "doc-1", "one alternatives request, for chord 2 (\(rig.requests))")
    check(wait(editor) { rig.state.presentedAlternatives != nil }, "the list presents")
    check(rig.state.presentedAlternatives?.target.eventId == 2 && rig.state.snapshot?.selection == [2],
          "on chord 2, now selected alone")
    check(rig.state.alternativesScroll == nil, "the scroll it asked for is forgotten once it shows")
    editor.settled()
    if let presenter = editor.probe.frames["alternatives.presenter"], let block = editor.probe.frames["block.2"] {
      check(abs(presenter.minX - block.minX) < 0.5 && abs(presenter.width - block.width) < 0.5,
            "the presenter has chord 2's bounds")
    } else {
      check(false, "the presenter and chord 2 were laid out")
    }
    check(rig.requests.count == 1 && rig.sentCommands.count == 1 && rig.state.lastError == nil,
          "nothing more was sent and no error shows")
  }

  func checkKeepMenuNothing() {
    let rig = AlternativesRig.keep(self) { object in
      AlternativesRig.setHint(nil, section: 1, in: &object)
      AlternativesRig.setHint(nil, section: 2, in: &object)
    }
    let editor = alternativesEditor(rig)
    defer { editor.window.close() }
    for (id, name, bars) in [(1, "Verse", "1–4"), (2, "Chorus", "5–8")] {
      let titles = blockMenuTitles(spanMenu(editor, id))
      check(titles == ["\(name) · bars \(bars)", "—", "Replace “\(name)” with a preset…",
                       "Insert a preset before “\(name)”…", "Insert a preset after “\(name)”…",
                       "Variation of “\(name)”", "—", "Rename…", "Colour", "—", "Remove section"],
            "without a hint \(name)'s menu is the one from before this feature (\(titles))")
    }
  }

  func checkKeepMenuStale() {
    let rig = AlternativesRig.keep(self)
    let editor = alternativesEditor(rig)
    defer { editor.window.close() }
    guard let menu = spanMenu(editor, 1) else { return check(false, "Verse's span answers with its menu") }
    let before = rig.state.snapshot?.revision
    rig.push()
    editor.settled()
    check(rig.state.snapshot?.revision != before && KeepHint.forSection(1, in: rig.state.snapshot, following: false) != nil,
          "a snapshot of another revision came in, the same hint in it")
    rig.shell.clear()
    choose(KeepHints.swapMenuTitle, in: menu, currentMode)
    editor.settled()
    check(rig.shell.sent.isEmpty && rig.state.alternatives == nil,
          "the item of the menu built before it sends and opens nothing (\(rig.shell.sent.map(\.tag)))")
    check(rig.state.snapshot?.selection == [1], "the selection is untouched")
  }

  // MARK: Opening from a hint (D23)

  func checkKeepOpenSeveralSelected() {
    let rig = AlternativesRig.keep(self, selection: [1, 3, 4])
    let editor = alternativesEditor(rig)
    defer { editor.window.close() }
    if let block = editor.blockMenu(2) {
      check(menuItem("Try another chord (select one chord)", in: block)?.enabled == false,
            "with chords 1, 3 and 4 selected the block menu's own item is disabled")
    } else {
      check(false, "chord 2 answers with its menu")
    }
    guard let menu = spanMenu(editor, 1) else { return check(false, "Verse's span answers with its menu") }
    rig.shell.clear()
    choose(KeepHints.swapMenuTitle, in: menu, currentMode)
    check(wait(editor) { rig.state.presentedAlternatives != nil }, "the hint opens the list all the same")
    check(rig.state.snapshot?.selection == [2] && isOneSelection(rig.sentCommands, of: 2), "chord 2 alone is left selected")
    editor.settled()
    if let block = editor.blockMenu(2) {
      check(menuItem("Try another chord…", in: block)?.enabled == true, "the block menu's item is enabled again")
    } else {
      check(false, "chord 2 answers with its menu afterwards")
    }
  }

  func checkKeepOpenScrolls() {
    let rig = AlternativesRig.keep(self, selection: [8]) { AlternativesRig.lengthen(7, to: 64, in: &$0) }
    let editor = alternativesEditor(rig)
    defer { editor.window.close() }
    guard let target = rig.hintTarget(1) else { return check(false, "Verse's hint has a target") }
    scrollStrip(editor, to: .infinity)
    check(!rig.state.stripFrames.shows(eventId: 2), "at the click chord 2 is outside the strip "
            + "(\(String(describing: rig.state.stripFrames.frames[2])) in \(String(describing: rig.state.stripFrames.viewport)))")
    let watch = PresentationWatch(rig.state, probe: editor.probe, scroll: strip(editor))
    rig.state.openHint(target)
    check(wait(editor) { watch.count > 0 }, "the list presents")
    check(watch.blockWasInside, "at that moment chord 2 lay inside the strip (\(String(describing: watch.block)) in "
            + "\(String(describing: watch.visible)))")
    editor.settled()
    check(rig.state.presentedAlternatives?.target.eventId == 2 && watch.count == 1, "it stays, presented once")
    writeEditor(editor)
  }

  func checkKeepOpenVisibleAlready() {
    let rig = AlternativesRig.keep(self, selection: [1])
    let editor = alternativesEditor(rig)
    defer { editor.window.close() }
    guard let target = rig.hintTarget(1) else { return check(false, "Verse's hint has a target") }
    check(rig.state.stripFrames.shows(eventId: 2), "chord 2 is in view at the click")
    let before = editor.probe.frames["block.2"]
    rig.state.openHint(target)
    check(wait(editor) { rig.state.presentedAlternatives != nil }, "the list presents though nothing scrolls")
    check(editor.probe.frames["block.2"] == before, "chord 2 did not move")
    // Clicked again while it is open: a new opening for the same chord presents too.
    let first = rig.state.presentedAlternatives?.serial
    rig.state.openHint(target)
    check(wait(editor) { rig.state.presentedAlternatives.map { $0.serial != first } == true },
          "a second click on the same hint opens it anew")
  }

  /// A sketch shorter than the strip leaves it nothing to scroll: content a few points wider than the strip let it rest
  /// scrolled by that much, with the standing line's first letter and the first block's edge cut off (seen in Live,
  /// 2026-12-23).
  func checkKeepStripFits() {
    let rig = AlternativesRig.axis(self)
    let editor = alternativesEditor(rig)
    defer { editor.window.close() }
    // `strip` only knows a strip with something to scroll, so the smallest scroll view around chord 1 is taken.
    guard let row = editor.probe.frames["block.1"], let height = editor.window.contentView?.bounds.height else {
      return check(false, "chord 1 is laid out")
    }
    let point = CGPoint(x: row.midX, y: height - row.midY)
    var stack: [NSView] = [editor.host]
    var around: [NSScrollView] = []
    while let view = stack.popLast() {
      if let scroll = view as? NSScrollView, scroll.convert(scroll.bounds, to: nil).contains(point) { around.append(scroll) }
      stack.append(contentsOf: view.subviews)
    }
    guard let scroll = around.min(by: { $0.bounds.width * $0.bounds.height < $1.bounds.width * $1.bounds.height }),
          let content = scroll.documentView else {
      return check(false, "the strip's scroll view was found")
    }
    let before = (1...4).map { editor.probe.frames["block.\($0)"] }
    check(before.allSatisfy { $0 != nil }, "the four chords are laid out")
    check(abs(content.frame.width - scroll.contentView.bounds.width) < 0.5,
          "the content is as wide as the strip (\(content.frame.width) in \(scroll.contentView.bounds.width))")
    let clip = scroll.contentView
    clip.scroll(to: CGPoint(x: max(0, content.frame.width - clip.bounds.width), y: clip.bounds.minY))
    scroll.reflectScrolledClipView(clip)
    editor.settled()
    check((1...4).map { editor.probe.frames["block.\($0)"] } == before, "scrolled to its far end, no chord moved")
    check(scroll.contentView.bounds.minX == 0, "the strip still rests at its start (\(scroll.contentView.bounds.minX))")
  }

  func checkKeepOpenWide() {
    // Chords 1, 2 and 3 each 64 beats, 1,536 points: chord 2 starts at 1,536 and is wider than the strip.
    for (what, x) in [("the strip left of it", CGFloat(0)), ("the strip right of it", .infinity), ("its middle in view", 2000)] {
      let rig = AlternativesRig.keep(self, selection: [1]) { object in
        for id in 1...3 { AlternativesRig.lengthen(id, to: 64, in: &object) }
      }
      let editor = alternativesEditor(rig)
      defer { editor.window.close() }
      guard let target = rig.hintTarget(1) else { return check(false, "Verse's hint has a target") }
      scrollStrip(editor, to: x)
      let frames = rig.state.stripFrames
      guard let block = frames.frames[2], let viewport = frames.viewport else {
        check(false, "\(what): chord 2 and the viewport were laid out")
        continue
      }
      check(block.width > viewport.width && !frames.shows(eventId: 2), "\(what): chord 2 is wider than the strip and "
              + "does not show by its leading edge (\(describe(block)) in \(viewport.width))")
      if x == 2000 {
        check(block.minX < 0 && block.maxX > viewport.width, "\(what): it fills the strip")
      }
      let watch = PresentationWatch(rig.state, probe: editor.probe, scroll: strip(editor))
      rig.state.openHint(target)
      check(wait(editor) { watch.count > 0 }, "\(what): the list presents")
      check(watch.blockWasInside, "\(what): its leading edge was inside then (\(String(describing: watch.block)) in "
              + "\(String(describing: watch.visible)))")
    }
  }

  func checkKeepOpenScrolledAway() {
    let rig = AlternativesRig.keep(self, selection: [8]) { AlternativesRig.lengthen(7, to: 64, in: &$0) }
    let editor = alternativesEditor(rig)
    defer { editor.window.close() }
    let frames = rig.state.stripFrames
    guard let target = rig.hintTarget(1) else { return check(false, "Verse's hint has a target") }
    scrollStrip(editor, to: .infinity)
    check(!frames.shows(eventId: 2), "chord 2 is out of view at the click")
    rig.state.hintPresentationDelay = 60
    rig.state.openHint(target)
    guard let waiting = rig.state.alternatives else { return check(false, "the opening waits for its look") }
    check(!waiting.presented && waiting.answer != nil && rig.state.alternativesScroll?.serial == waiting.serial,
          "it has its answer, asked for its scroll and is not presented")
    check(wait(editor) { frames.shows(eventId: 2) }, "the strip scrolled chord 2 into view")
    scrollStrip(editor, to: .infinity)
    check(wait(editor) { !frames.shows(eventId: 2) }, "then he scrolls it away again")
    check(rig.state.alternatives == waiting, "the opening still waits")
    rig.state.presentHint(serial: waiting.serial)
    check(rig.state.presentedAlternatives == nil && rig.state.alternatives == nil && rig.state.alternativesScroll == nil,
          "the look presents nothing and leaves no opening")
    check(rig.state.snapshot?.selection == [2] && rig.state.lastError == nil, "chord 2 stays selected, and nothing is said")
    rig.state.hintPresentationDelay = 0.1
    guard let again = rig.hintTarget(1) else { return check(false, "the hint is still there") }
    check(again == target, "the hint is as it was")
    rig.state.openHint(again)
    check(wait(editor) { rig.state.presentedAlternatives?.target.eventId == 2 }, "the next click opens it")
    check(frames.shows(eventId: 2), "with chord 2 in view")
  }

  /// Chord 2 as it was (its chord, the key and the lineage) and selected alone: what `presentAlternatives` checks, so
  /// that only the hint can have stopped an opening.
  func checkOnlyTheHintChanged(_ rig: AlternativesRig, from before: Snapshot?) {
    let now = rig.state.snapshot
    check(AlternativesModel.chord(of: 2, in: now) == AlternativeChord(root: 7, type: "maj")
            && now?.projectKey == before?.projectKey && rig.state.clipboardToken == "doc-1" && now?.selection == [2],
          "chord 2, the key and the lineage are as they were, and chord 2 is the sole selection")
    check(now?.revision != before?.revision && KeepHint.standing(in: now, following: false) == nil,
          "only the revision moved and the hint is gone")
  }

  func checkKeepOpenEditInSelection() {
    let rig = AlternativesRig.axis(self, selection: [1])
    guard let target = rig.hintTarget(nil) else { return check(false, "the sketch's hint has a target") }
    let before = rig.state.snapshot
    check(before?.selection == [1], "chord 1 is selected at the click")
    rig.shell.onCommand = { [unowned self, unowned rig] message in
      if message.json?["cmd"] as? String == "selectEvent" { rig.writeB(self) }
    }
    rig.shell.clear()
    rig.state.openHint(target)
    check(isOneSelection(rig.sentCommands, of: 2), "exactly one selection command went out (\(commandNames(rig.sentCommands)))")
    check(rig.requests.isEmpty && rig.state.alternatives == nil, "no alternatives request and no opening "
            + "(\(rig.requests.count) requests)")
    checkOnlyTheHintChanged(rig, from: before)
  }

  func checkKeepOpenEditInReply() {
    let rig = AlternativesRig.axis(self, selection: [2])
    guard let target = rig.hintTarget(nil) else { return check(false, "the sketch's hint has a target") }
    let before = rig.state.snapshot
    var accepted: Bool?
    rig.answer = { [unowned self, unowned rig] message in
      rig.writeB(self)
      if let reply = rig.engineAnswer(to: message) { rig.state.applyChordAlternatives(json: reply) }
      accepted = rig.state.alternatives?.answer != nil
      return nil
    }
    rig.shell.clear()
    rig.state.openHint(target)
    check(rig.sentCommands.isEmpty && rig.requests.count == 1, "no selection, one request")
    check(accepted == true, "inside the send the reply was accepted: neither it nor the snapshot ended the opening")
    check(rig.state.alternatives == nil && rig.state.alternativesScroll == nil,
          "when openHint returns there is no opening and no scroll was asked for")
    checkOnlyTheHintChanged(rig, from: before)
  }

  func checkKeepOpenEditBeforeLook() {
    for edits in [true, false] {
      let what = edits ? "with the edit" : "without it"
      let rig = AlternativesRig.axis(self, selection: [2])
      let editor = alternativesEditor(rig)
      defer { editor.window.close() }
      guard let target = rig.hintTarget(nil) else { return check(false, "the sketch's hint has a target") }
      let before = rig.state.snapshot
      rig.state.hintPresentationDelay = 60
      rig.state.openHint(target)
      editor.settled()
      guard let waiting = rig.state.alternatives else { return check(false, "\(what): the opening waits for its look") }
      check(waiting.answer != nil && !waiting.presented && rig.state.alternativesScroll?.serial == waiting.serial
              && rig.state.stripFrames.shows(eventId: 2),
            "\(what): answered, not presented, its scroll asked for, chord 2 in view")
      if edits {
        rig.writeB(self)
        editor.settled()
        check(rig.state.alternatives == waiting && rig.state.stripFrames.shows(eventId: 2),
              "\(what): the opening is still there and chord 2 still in view")
      }
      rig.state.presentHint(serial: waiting.serial)
      if edits {
        check(rig.state.presentedAlternatives == nil && rig.state.alternatives == nil && rig.state.alternativesScroll == nil,
              "\(what): the look presents nothing and leaves no opening")
        checkOnlyTheHintChanged(rig, from: before)
      } else {
        check(rig.state.presentedAlternatives?.serial == waiting.serial && rig.state.alternativesScroll == nil,
              "\(what): the same look presents the list")
      }
    }
  }

  func checkKeepOpenEditAfter() {
    let rig = AlternativesRig.axis(self, selection: [1])
    let editor = alternativesEditor(rig)
    defer { editor.window.close() }
    guard let target = rig.hintTarget(nil) else { return check(false, "the sketch's hint has a target") }
    let before = rig.state.snapshot
    rig.state.openHint(target)
    check(wait(editor) { rig.state.presentedAlternatives != nil }, "the list presents")
    guard let shown = rig.state.presentedAlternatives else { return }
    check(drawnRow(rig.state, index: 2)?.row.keeps == KeepHints.keepsC, "Gsus4 has its line")
    rig.writeB(self)
    editor.settled()
    check(rig.state.presentedAlternatives == shown, "after the same edit the list stays, its rows as they were")
    check(drawnRow(rig.state, index: 2)?.row.keeps == nil && editor.probe.frames["keep.line"] == nil,
          "Gsus4's line and the standing line are gone")
    checkOnlyTheHintChanged(rig, from: before)
  }

  func checkKeepOpenSuperseded() {
    for byHint in [true, false] {
      let what = byHint ? "a second hint" : "the block menu"
      // Chorus offers a swap of its own here, on chord 7.
      let rig = AlternativesRig.keep(self, selection: [1]) { object in
        AlternativesRig.setHint(KeepHints.swapHint(eventId: 7, from: (9, "m7", "Am7"), to: (9, "min", "Am"), note: (4, "E")),
                                section: 2, in: &object)
      }
      let editor = alternativesEditor(rig)
      defer { editor.window.close() }
      guard let first = rig.hintTarget(1), let second = rig.hintTarget(2) else { return check(false, "both hints have targets") }
      rig.state.hintPresentationDelay = 60
      rig.state.openHint(first)
      guard let old = rig.state.alternatives, !old.presented else { return check(false, "\(what): the first opening waits") }
      let watch = PresentationWatch(rig.state, probe: editor.probe, scroll: nil)
      if byHint {
        rig.state.openHint(second)
        guard let waiting = rig.state.alternatives, waiting.serial != old.serial else {
          return check(false, "\(what): the second opening waits")
        }
        let scroll = AlternativesScroll(serial: waiting.serial, eventId: 7)
        check(rig.state.alternativesScroll == scroll, "\(what): the scroll is the second's")
        // The first one's look, let through while the second still waits for its own: everything the look asks for holds
        // for the second (its hint, its chord in view), so only the serial keeps it from being shown early.
        editor.settled()
        check(!waiting.presented && waiting.answer != nil && rig.state.stripFrames.shows(eventId: 7),
              "\(what): it has its answer, waits, and its chord is in view")
        rig.state.presentHint(serial: old.serial)
        check(rig.state.alternatives == waiting && rig.state.presentedAlternatives == nil
                && rig.state.alternativesScroll == scroll && watch.count == 0,
              "\(what): the first one's look while the second waits changes nothing and presents nothing")
        rig.state.presentHint(serial: waiting.serial)
        check(rig.state.presentedAlternatives?.serial == waiting.serial && rig.state.alternativesScroll == nil,
              "\(what): its own look presents it")
      } else {
        guard let target = rig.state.alternativesTarget(eventId: 3) else { return check(false, "chord 3 has a target") }
        rig.state.openAlternatives(target)
        check(rig.state.alternativesScroll == nil, "\(what): the first's scroll is forgotten and the block menu asks for none")
      }
      let eventId = byHint ? 7 : 3
      check(wait(editor) { rig.state.presentedAlternatives?.target.eventId == eventId }, "\(what): the second presents")
      let shown = rig.state.alternatives
      rig.state.presentHint(serial: old.serial)
      editor.settled()
      check(rig.state.alternatives == shown && shown?.presented == true && watch.count == 1 && watch.serial == shown?.serial,
            "\(what): the first one's look, let through afterwards, touches nothing (\(watch.count) presented)")
    }
  }

  // MARK: The standing line (D22)

  /// The sketch without sections drawn with `hint`; the editor for more checks. The line, when there is one, stands at
  /// the strip's leading edge inside its row, 20 points high; the blocks stand where they do without it.
  func keepLineEditor(_ hint: [String: Any]?, _ sentence: String?) -> (AlternativesRig, AlternativesEditor) {
    let bare = AlternativesRig.axis(self, hint: nil)
    let bareEditor = alternativesEditor(bare)
    let blocks = (1...4).map { bareEditor.probe.frames["block.\($0)"] }
    check(bareEditor.probe.frames["keep.line"] == nil && blocks.allSatisfy { $0 != nil }, "without a hint no line is drawn")
    bareEditor.window.close()
    let rig = AlternativesRig.axis(self, hint: hint)
    let editor = alternativesEditor(rig)
    writeEditor(editor)
    check((1...4).map { editor.probe.frames["block.\($0)"] } == blocks, "the blocks stand where they do without a line")
    checkStandingLine(editor, sentence)
    return (rig, editor)
  }

  func checkStandingLine(_ editor: AlternativesEditor, _ sentence: String?) {
    let line = editor.probe.frames["keep.line"]
    guard let sentence else { return check(line == nil, "no line is drawn") }
    guard let line, let block = editor.probe.frames["block.1"] else { return check(false, "the line and chord 1 were laid out") }
    check(editor.probe.texts["keep.line"] == sentence, "it reads \"\(sentence)\" (\(editor.probe.texts["keep.line"] ?? "none"))")
    check(abs(line.height - SectionsHeaderView.height) < 0.5 && SectionsHeaderView.height == 20,
          "its row is 20 points high (\(line.height))")
    check(abs(line.minX - block.minX) < 0.5 && line.maxY <= block.minY, "it stands at the leading edge, above the chords "
            + "(\(describe(line)), \(describe(block)))")
    let natural = (sentence as NSString).size(withAttributes: [.font: NSFont.systemFont(ofSize: 11, weight: .medium)])
    check(line.width + 1 >= natural.width, "one line at its natural width (\(line.width) for \(natural.width))")
  }

  func checkKeepLineShared() {
    let (rig, editor) = keepLineEditor(KeepHints.shared, KeepHints.sharedText)
    defer { editor.window.close() }
    guard let hint = KeepHint.standing(in: rig.state.snapshot, following: false) else { return check(false, "the hint is there") }
    // The line is a button exactly when `hintAction` answers one. (A SwiftUI Button takes no synthetic click in a window
    // that was never shown, so what it calls is taken instead; a click itself is a look in Live.)
    check(SectionsHeaderView.hintAction(hint, sectionId: nil, state: rig.state) == nil, "it takes no click")
  }

  func checkKeepLineSwap() {
    let (rig, editor) = keepLineEditor(KeepHints.swap, KeepHints.swapText)
    defer { editor.window.close() }
    guard let hint = KeepHint.standing(in: rig.state.snapshot, following: false),
          let action = SectionsHeaderView.hintAction(hint, sectionId: nil, state: rig.state) else {
      return check(false, "the line is a button")
    }
    rig.shell.clear()
    action()
    check(isOneSelection(rig.sentCommands, of: 2) && rig.requests.count == 1,
          "its click selects chord 2 and asks for its list (\(commandNames(rig.sentCommands)), \(rig.requests.count))")
    check(wait(editor) { rig.state.presentedAlternatives?.target.eventId == 2 }, "the list presents")
  }

  func checkKeepLineNothing() {
    let (_, editor) = keepLineEditor(nil, nil)
    editor.window.close()
  }

  func checkKeepLineSections() {
    // The engine sends null beside sections; one sent all the same is not drawn.
    let rig = AlternativesRig.keep(self) { AlternativesRig.setHint(KeepHints.swap, section: nil, in: &$0) }
    let editor = alternativesEditor(rig)
    defer { editor.window.close() }
    check(rig.state.snapshot?.hint != nil && editor.probe.frames["section.span.1"] != nil, "sections and a hint of its own")
    checkStandingLine(editor, nil)
  }

  func checkKeepFollowing() {
    // The follower's panel takes the whole editor's place, so the header is also drawn alone, as it would be in the turn
    // before the panel shows: the spans and their menus without a hint, and the bare row without a line.
    let sectioned = AlternativesRig.keep(self), bare = AlternativesRig.axis(self)
    for (rig, following) in [(sectioned, false), (sectioned, true), (bare, false), (bare, true)] {
      rig.state.applyLinkState(json: following ? Scenario.follower(self, status: "playing") : freshLink())
      let header = sectionsHeader(rig)
      defer { header.window.close() }
      let hasSections = rig === sectioned, what = following ? "while following" : "not following"
      if hasSections {
        for (id, name, hint) in [(1, "Verse", KeepHints.swapMenuTitle), (2, "Chorus", KeepHints.sharedText)] {
          let titles = blockMenuTitles(spanMenu(header, id))
          check(titles.contains(hint) == !following && titles.first?.hasPrefix(name) == true,
                "\(what): \(name)'s menu \(following ? "has no hint line" : "has its hint line") (\(titles.prefix(3)))")
        }
      }
      check((header.probe.frames["keep.line"] != nil) == (!hasSections && !following),
            "\(what): \(hasSections || following ? "no standing line" : "the standing line")")
    }
    let rig = AlternativesRig.axis(self)
    guard let target = rig.hintTarget(nil) else { return check(false, "the sketch's hint has a target") }
    let line = alternativesEditor(rig)
    defer { line.window.close() }
    check(line.probe.frames["keep.line"] != nil, "a leader's sketch draws its line")
    rig.state.applyLinkState(json: Scenario.follower(self, status: "playing"))
    line.settled()
    check(line.probe.frames["keep.line"] == nil, "following takes it away")
    rig.shell.clear()
    rig.state.openHint(target)
    check(rig.shell.sent.isEmpty && rig.state.alternatives == nil, "a click that comes late opens nothing")
  }

  /// The strip's header row hosted alone on `rig`'s state, laid out for its chords.
  func sectionsHeader(_ rig: AlternativesRig) -> AlternativesEditor {
    let probe = FrameProbe()
    let size = CGSize(width: 900, height: 40)
    let snapshot = rig.state.snapshot
    let layout = SequenceGeometry.layout(lengths: snapshot?.events.map(\.lengthBeats) ?? [], pxPerBeat: SequenceBarView.pxPerBeat)
    let root = SectionsHeaderView(sections: snapshot?.sections ?? [], layout: layout, width: size.width)
      .environmentObject(rig.state)
      .environment(\.frameProbe, probe)
      .defaultAppStorage(MemoryDefaults())
      .frame(width: size.width, height: size.height, alignment: .topLeading)
    let (host, window) = render(root, size: size, probe: probe)
    return AlternativesEditor(probe: probe, host: host, window: window,
                              settled: { [unowned self] in self.settle(host, probe: probe); self.drainMainQueue() },
                              blockMenu: { _ in nil })
  }

  // MARK: The list's two lines (D26)

  /// The list of `opening` hosted alone and kept, so that snapshots redraw it: its probe, and a settle.
  func keepList(_ rig: AlternativesRig, _ opening: AlternativesOpening, dynamicType: DynamicTypeSize = .large,
                height: CGFloat = 720) -> AlternativesEditor {
    let probe = FrameProbe()
    let size = CGSize(width: Self.alternativesCanvas.width, height: height)
    let root = AlternativesPopoverView(opening: opening)
      .probeFrame("alternatives.container")
      .dynamicTypeSize(dynamicType)
      .environmentObject(rig.state)
      .environment(\.frameProbe, probe)
      .defaultAppStorage(MemoryDefaults())
      .frame(width: size.width, height: size.height, alignment: .topLeading)
      .background(Color(nsColor: .windowBackgroundColor))
    let (host, window) = render(root, size: size, probe: probe)
    return AlternativesEditor(probe: probe, host: host, window: window,
                              settled: { [unowned self] in self.settle(host, probe: probe); self.drainMainQueue() },
                              blockMenu: { _ in nil })
  }

  /// The rows with a keep line in `list`, by index, with its text.
  func keepLines(_ list: AlternativesEditor) -> [Int: String] {
    Dictionary(uniqueKeysWithValues: (0..<8).compactMap { i in
      list.probe.frames["alternatives.keeps.\(i)"] == nil ? nil : (i, list.probe.texts["alternatives.keeps.\(i)"] ?? "")
    })
  }

  /// Every row's own texts in `list`, which nothing live may change.
  func rowTexts(_ list: AlternativesEditor) -> [String: String] {
    list.probe.texts.filter { name, _ in
      ["alternatives.symbol.", "alternatives.roman.", "alternatives.sentence.", "alternatives.outside."]
        .contains { name.hasPrefix($0) }
    }
  }

  func checkKeepListShared() {
    for id in 5...8 {
      let rig = AlternativesRig.keep(self, selection: [id])
      guard let opening = openAlternatives(rig, eventId: id) else { check(false, "the list of chord \(id) opened"); continue }
      let list = keepList(rig, opening)
      defer { list.window.close() }
      if id == 5 { writeEditor(list, "list") }
      let f = list.probe.frames
      check(list.probe.texts["alternatives.shared"] == KeepHints.sharedText && keepLines(list).isEmpty,
            "chord \(id): \"\(KeepHints.sharedText)\" stands once, on no row")
      if let line = f["alternatives.shared"], let row = f["alternatives.row.0"], let container = f["alternatives.container"] {
        check(line.maxY <= row.minY + 0.5 && inside(line, container), "chord \(id): above the rows")
      } else {
        check(false, "chord \(id): the line and the first row were laid out")
      }
    }
    let verse = AlternativesRig.keep(self, selection: [1])
    guard let opening = openAlternatives(verse, eventId: 1) else { return check(false, "the list of chord 1 opened") }
    let list = keepList(verse, opening)
    defer { list.window.close() }
    check(list.probe.frames["alternatives.shared"] == nil && keepLines(list).isEmpty,
          "a Verse chord the hint does not name has neither line")
  }

  func checkKeepListLive() {
    // The shared line, on a Chorus chord.
    let chorus = AlternativesRig.keep(self, selection: [6])
    guard let shared = openAlternatives(chorus, eventId: 6) else { return check(false, "the list of chord 6 opened") }
    let list = keepList(chorus, shared)
    defer { list.window.close() }
    let texts = rowTexts(list)
    check(list.probe.frames["alternatives.shared"] != nil && !texts.isEmpty, "the shared line stands at first")
    chorus.edit { AlternativesRig.setHint(nil, section: 2, in: &$0) }
    list.settled()
    check(list.probe.frames["alternatives.shared"] == nil, "a snapshot without the hint takes it away")
    chorus.edit { AlternativesRig.setHint(KeepHints.shared, section: 2, in: &$0) }
    list.settled()
    check(list.probe.texts["alternatives.shared"] == KeepHints.sharedText, "one with it brings it back")
    check(rowTexts(list) == texts && chorus.requests.count == 1 && chorus.state.presentedAlternatives == shared,
          "the rows stay as they were, asked for once")

    // The row's line, on chord 2.
    let verse = AlternativesRig.keep(self, selection: [2])
    guard let swap = openAlternatives(verse, eventId: 2) else { return check(false, "the list of chord 2 opened") }
    let rows = keepList(verse, swap)
    defer { rows.window.close() }
    let frozen = rowTexts(rows)
    check(keepLines(rows) == [2: KeepHints.keepsC], "Gsus4 alone has its line at first (\(keepLines(rows)))")
    verse.edit { AlternativesRig.setHint(nil, section: 1, in: &$0) }
    rows.settled()
    check(keepLines(rows).isEmpty, "a snapshot without the hint takes it away")
    verse.edit { AlternativesRig.setHint(KeepHints.swap, section: 1, in: &$0) }
    rows.settled()
    check(keepLines(rows) == [2: KeepHints.keepsC], "one with it brings it back")
    AlternativesRig.setHint(KeepHints.swapToSus2, section: 1, in: &verse.document)
    verse.setChord(1, root: 5, type: "maj")
    rows.settled()
    check(keepLines(rows) == [3: KeepHints.keepsA], "with F first it leaves Gsus4 and stands on Gsus2 (\(keepLines(rows)))")
    check(rowTexts(rows) == frozen && verse.requests.count == 1 && verse.state.presentedAlternatives == swap,
          "the rows' texts are the same throughout, asked for once")
  }

  func checkKeepListRow() {
    let rig = AlternativesRig.keep(self, selection: [2])
    guard let opening = openAlternatives(rig, eventId: 2) else { return check(false, "the list of chord 2 opened") }
    let list = keepList(rig, opening)
    defer { list.window.close() }
    writeEditor(list, "with")
    check(keepLines(list) == [2: KeepHints.keepsC], "the second line on Gsus4 only (\(keepLines(list)))")
    check(list.probe.frames["alternatives.shared"] == nil, "no shared line")
    let with = checkAlternativesRows(list.probe.frames, name: "with", rows: 8)
    if with.count == 8, let line = list.probe.frames["alternatives.keeps.2"],
       let sentence = list.probe.frames["alternatives.sentence.2"] {
      check(inside(line, with[2]) && line.minY >= sentence.maxY - 0.5, "it lies in its row, under the sentence")
    } else {
      check(false, "the line and Gsus4's sentence were laid out")
    }
    check(drawnRow(rig.state, index: 2)?.row.label.hasSuffix("Same root, no third. \(KeepHints.keepsC)") == true,
          "the label speaks it after the sentence (\(drawnRow(rig.state, index: 2)?.row.label ?? "none"))")
    rig.edit { AlternativesRig.setHint(nil, section: 1, in: &$0) }
    list.settled()
    writeEditor(list, "without")
    check(keepLines(list).isEmpty, "a snapshot without the hint removes it")
    let without = checkAlternativesRows(list.probe.frames, name: "without", rows: 8)
    if with.count == 8, without.count == 8 {
      check(without[0] == with[0] && without[1] == with[1] && without[2].minY == with[2].minY
              && without[2].height < with[2].height, "the rows above stay, Gsus4's gets shorter")
      let up = (3..<8).map { with[$0].minY - without[$0].minY }
      check(up.allSatisfy { abs($0 - up[0]) < 0.5 && $0 > 0 }
              && (3..<8).allSatisfy { abs(with[$0].height - without[$0].height) < 0.5 },
            "the rows below move up together, otherwise as they were (\(up))")
    }
    check(drawnRow(rig.state, index: 2)?.row.label.hasSuffix("Same root, no third.") == true,
          "its label without it (\(drawnRow(rig.state, index: 2)?.row.label ?? "none"))")
  }

  // MARK: The row's content check (D26a)

  /// One gesture on row `index` of `rig`'s open list, the callbacks taken as the drawn row's are; `between` runs between
  /// its two halves (button down and up, or the action taken and run), `before` before a click's first, on the row
  /// already drawn. The commands sent, and the preview's starts and stops.
  func rowGesture(_ rig: AlternativesRig, index: Int, use: Bool, before: () -> Void = {},
                  between: () -> Void) -> (commands: [[String: Any]], starts: Int, stops: Int) {
    guard let drawn = drawnRow(rig.state, index: index) else {
      check(false, "row \(index) is drawn")
      return ([], 0, 0)
    }
    rig.shell.clear()
    if use {
      let action = drawn.callbacks.actions.first { $0.name == "Use" }
      check(action != nil, "row \(index) offers Use")
      between()
      action?.run()
    } else {
      let mouse = AlternativesMouseRig(drawn.callbacks)
      let inside = CGPoint(x: 100, y: 300 - 15)
      let t0 = ProcessInfo.processInfo.systemUptime
      before()
      mouse.view.mouseDown(with: mouseEvent(.leftMouseDown, at: inside, in: mouse.window, timestamp: t0))
      between()
      mouse.view.mouseUp(with: mouseEvent(.leftMouseUp, at: inside, in: mouse.window, timestamp: t0 + 0.1))
      mouse.view.removeFromSuperview()
      mouse.window.close()
    }
    let on = rig.previews.map { $0["on"] as? Bool }
    return (rig.sentCommands, on.filter { $0 == true }.count, on.filter { $0 == false }.count)
  }

  func checkKeepListPressRevision() {
    for use in [false, true] {
      let what = use ? "Use" : "a quick click"
      for (index, name, type) in [(2, "Gsus4, with the line", "sus4"), (1, "Gm, without one", "min")] {
        let rig = AlternativesRig.keep(self, selection: [2])
        guard openAlternatives(rig, eventId: 2) != nil else { return check(false, "the list of chord 2 opened") }
        check((drawnRow(rig.state, index: index)?.row.keeps != nil) == (index == 2), "\(what): \(name)")
        let before = (rig.state.snapshot, rig.state.alternativesUseCapture, rig.state.clipboardToken)
        let done = rowGesture(rig, index: index, use: use) {
          rig.push()
          let now = (rig.state.snapshot, rig.state.alternativesUseCapture, rig.state.clipboardToken)
          check(now.0?.revision != before.0?.revision && now.0?.projectKey == before.0?.projectKey && now.2 == before.2
                  && now.1.chord == before.1.chord && now.1.epoch == before.1.epoch
                  && AlternativesModel.chord(of: 2, in: now.0) == AlternativeChord(root: 7, type: "maj"),
                "\(what), \(name): in between only the revision moved")
        }
        if index == 2 {
          check(done.commands.isEmpty, "\(what), \(name): no command goes out (\(done.commands))")
        } else {
          check(isOneReplace(done.commands, id: 2, root: 7, type: type), "\(what), \(name): it swaps (\(done.commands))")
        }
        if !use {
          check(done.starts == 1 && done.stops == 1, "\(what), \(name): it sounds once and stops once "
                  + "(\(done.starts), \(done.stops))")
        }
        check(rig.state.alternatives != nil && !rig.state.isKeepingPreviewAlive, "\(what), \(name): the list stays, nothing held")
      }
    }
    // The new revision comes after the row was drawn and before the button goes down: the press carries the revision the
    // row was drawn at, not the one it finds.
    let rig = AlternativesRig.keep(self, selection: [2])
    guard openAlternatives(rig, eventId: 2) != nil else { return check(false, "the list of chord 2 opened") }
    let drawnAt = drawnRow(rig.state, index: 2)?.row.keepsRevision
    let done = rowGesture(rig, index: 2, use: false, before: { rig.push() }, between: {})
    check(drawnAt != nil && rig.state.snapshot?.revision != drawnAt
            && drawnRow(rig.state, index: 2)?.row.keepsRevision == rig.state.snapshot?.revision,
          "a click on a row drawn before the new revision: the row drawn now would carry the new one")
    check(done.commands.isEmpty, "a click on a row drawn before the new revision: no command goes out (\(done.commands))")
    check(done.starts == 1 && done.stops == 1, "a click on a row drawn before the new revision: it sounds once and stops "
            + "once (\(done.starts), \(done.stops))")
  }

  func checkKeepListPressUnchanged() {
    for use in [false, true] {
      let what = use ? "Use" : "a quick click"
      let rig = AlternativesRig.keep(self, selection: [2])
      guard openAlternatives(rig, eventId: 2) != nil else { return check(false, "the list of chord 2 opened") }
      check(drawnRow(rig.state, index: 2)?.row.keepsRevision == rig.state.snapshot?.revision, "\(what): Gsus4 has its line")
      let done = rowGesture(rig, index: 2, use: use) {}
      check(isOneReplace(done.commands, id: 2, root: 7, type: "sus4"),
            "\(what) at an unchanged revision sends exactly one replacement of chord 2 with Gsus4 (\(done.commands))")
    }
  }

  // MARK: Sizes

  func checkKeepSmall() {
    let size = ViewHarness.sizes[0]
    let sectioned = AlternativesRig.keep(self)
    let editor = alternativesEditor(sectioned, size: size)
    defer { editor.window.close() }
    writeEditor(editor, "sections")
    let titles = [1, 2].map { Array(blockMenuTitles(spanMenu(editor, $0)).prefix(2)) }
    check(titles == [["Verse · bars 1–4", KeepHints.swapMenuTitle], ["Chorus · bars 5–8", KeepHints.sharedText]],
          "both menus have their lines in the smallest window (\(titles))")
    if let menu = spanMenu(editor, 1) {
      choose(KeepHints.swapMenuTitle, in: menu, currentMode)
      check(wait(editor) { sectioned.state.presentedAlternatives?.target.eventId == 2 }, "and the swap opens its list")
    }
    let rig = AlternativesRig.axis(self, selection: [2])
    let line = alternativesEditor(rig, size: size)
    defer { line.window.close() }
    writeEditor(line, "line")
    checkStandingLine(line, KeepHints.swapText)
    if let frame = line.probe.frames["keep.line"] {
      check(frame.maxX <= size.width, "the whole line is in the window (\(describe(frame)))")
    }
    guard let opening = openAlternatives(rig, eventId: 2) else { return check(false, "the list of chord 2 opened") }
    let list = keepList(rig, opening, height: size.height)
    defer { list.window.close() }
    writeEditor(list, "list")
    checkAlternativesRows(list.probe.frames, name: "list", rows: 8)
    if let container = list.probe.frames["alternatives.container"] {
      check(container.maxY <= size.height, "the list with its line is no taller than the window (\(describe(container)))")
    }
  }

  func checkKeepLargeText() {
    let size = CGSize(width: 900, height: 800)
    // The standing line stays in its row, and the row keeps its height.
    for (name, hint, sentence) in [("swap", KeepHints.swap, KeepHints.swapText), ("shared", KeepHints.shared, KeepHints.sharedText)] {
      let rig = AlternativesRig.axis(self, hint: hint)
      let plain = alternativesEditor(rig, size: size)
      let block = plain.probe.frames["block.1"], normal = plain.probe.frames["keep.line"]
      plain.window.close()
      let large = alternativesEditor(rig, size: size, dynamicType: .accessibility5)
      defer { large.window.close() }
      writeEditor(large, name)
      checkStandingLine(large, sentence)
      guard let line = large.probe.frames["keep.line"], let drawn = large.probe.frames["block.1"], let normal, let block else {
        check(false, "\(name): the line and chord 1 were laid out at both sizes")
        continue
      }
      check(abs((drawn.minY - line.maxY) - (block.minY - normal.maxY)) < 0.5, "\(name): the row under it starts where it did")
      let font = NSFont.systemFont(ofSize: SectionsHeaderView.maxLabelSize, weight: .medium)
      let widest = (sentence as NSString).size(withAttributes: [.font: font]).width
      check(line.width > normal.width * 1.1 && line.width <= widest + 2,
            "\(name): its text grew, to the largest size it takes and no further (\(normal.width) to \(line.width), at most \(widest))")
      let height = font.ascender - font.descender + font.leading
      check(height <= SectionsHeaderView.height, "\(name): one line of that size fits the row's 20 points (\(height))")
    }
    // The list's lines wrap and are not cut. A long sentence, since the engine's own fits one line.
    let long = "Keeps B double sharp in every chord, from the first of them to the very last one of the section."
    for (name, id) in [("row", 2), ("shared", 6)] {
      let rig = AlternativesRig.keep(self, selection: [id]) { object in
        var hint = id == 2 ? KeepHints.swap : KeepHints.shared
        hint[id == 2 ? "rowText" : "text"] = long
        AlternativesRig.setHint(hint, section: id == 2 ? 1 : 2, in: &object)
      }
      guard let opening = openAlternatives(rig, eventId: id) else { check(false, "the list of chord \(id) opened"); continue }
      let rows = opening.answer?.rows.count ?? 0
      let normal = keepList(rig, opening)
      let probeName = id == 2 ? "alternatives.keeps.2" : "alternatives.shared"
      let before = normal.probe.frames[probeName]
      normal.window.close()
      let list = keepList(rig, opening, dynamicType: .accessibility5, height: 1600)
      defer { list.window.close() }
      writeEditor(list, "list-\(name)")
      checkAlternativesRows(list.probe.frames, name: "list, \(name)", rows: rows)
      guard let line = list.probe.frames[probeName], let before,
            let container = list.probe.frames["alternatives.container"] else {
        check(false, "\(name): the line was laid out at both sizes")
        continue
      }
      let font = NSFont.systemFont(ofSize: 10 * AlternativesPopoverView.textScale(.accessibility5))
      let needed = (long as NSString).boundingRect(with: CGSize(width: line.width, height: 1000),
                                                   options: [.usesLineFragmentOrigin], attributes: [.font: font])
      check(line.height > before.height * 1.4 && line.height + 1 >= needed.height && needed.height > font.pointSize * 2
              && inside(line, container),
            "\(name): the line wraps to as many lines as its text needs, uncut (\(line.height) for \(needed.height))")
      if id == 2, let row = list.probe.frames["alternatives.row.2"] { check(inside(line, row), "\(name): inside its row") }
    }
  }

  // MARK: The refusal (D7a)

  static let keepRefusal = "Keep a note has nothing to play here."

  /// The engine's error message `error` as the plug-in sends it.
  func errorMessage(_ error: String) -> Data { try! JSONSerialization.data(withJSONObject: ["schema": 1, "error": error]) }

  func checkKeepRefused() {
    for (command, trackId, pattern) in [("generateBass", 1, GeneratePattern.bass(.keepANote)),
                                        ("generateLead", 2, .lead(.keepANote))] {
      let wire = "\"\(command)\" refused: \(Self.keepRefusal)"
      let rig = AlternativesRig.keep(self, selection: [])   // nothing selected: the menu has one Replace group
      let editor = alternativesEditor(rig)
      defer { editor.window.close() }
      var refusal: String? = wire
      rig.shell.onCommand = { [unowned self, unowned rig] _ in
        if let refusal { rig.state.applyError(json: self.errorMessage(refusal)) }
      }
      /// Chooses the item titled `title` of `menu`: the commands sent.
      func pick(_ title: String, in menu: NSMenu?, _ what: String) -> [[String: Any]] {
        guard let menu else { check(false, "\(what): the menu was built"); return [] }
        rig.shell.clear()
        choose(title, in: menu, "\(command), \(what)")
        editor.settled()
        return rig.sentCommands
      }
      func isOne(_ sent: [[String: Any]], fill: Bool = false) -> Bool {
        sent.count == 1 && sent[0]["cmd"] as? String == command && sent[0]["pattern"] as? String == "keepANote"
          && sent[0]["trackId"] as? Int == trackId && (sent[0]["fill"] as? Bool == true) == fill
      }
      func take(_ sent: [[String: Any]]) -> Int? { (sent.first?["variation"] as? Int).map { $0 % 2 } }
      func refusedTake() -> Int? { rig.state.rolls.states[trackId].refusedTakes[pattern] }
      let row = "Keep a note · Held · take 1 of 2"

      // "Write … again", a Recent row and a made-up "as before" first: none of them steps.
      let menu = nativeGenerateMenu(rig.state, trackId)
      check(menu?.items.first { $0.title == row }?.state == .on, "\(command): the row is ticked, with its take's name "
              + "(\(menuTitles(menu)))")
      let again = pick("Write Keep a note take 1 again", in: menu, "again")
      check(isOne(again) && take(again) == 0 && refusedTake() == nil, "\(command): a refused \"again\" leaves the take (\(again))")
      check(editor.probe.texts["status.error"] == Self.keepRefusal,
            "\(command): the status line reads exactly the sentence (\(editor.probe.texts["status.error"] ?? "none"))")
      if command == "generateBass" { writeEditor(editor) }
      let recent = pick("Keep a note · take 1", in: recentMenus(menu).first, "Recent")
      check(isOne(recent) && take(recent) == 0 && refusedTake() == nil, "\(command): a refused Recent row too (\(recent))")
      if command == "generateBass" {
        let before = pick("Keep a note, take 1, as before", in: submenu(menu, "Fill the 5 empty chords"), "as before")
        check(isOne(before, fill: true) && refusedTake() == nil, "\(command): a refused \"as before\" too (\(before))")
      }
      let first = pick(row, in: nativeGenerateMenu(rig.state, trackId), "the ticked row")
      check(isOne(first) && take(first) == 1, "\(command): the ticked row still sends the next take, 2 (\(first))")
      check(editor.probe.texts["status.error"] == Self.keepRefusal, "\(command): refused with the same sentence")
      let second = pick(row, in: nativeGenerateMenu(rig.state, trackId), "the row again")
      check(isOne(second) && take(second) == 0, "\(command): the next pick sends the other take, 1 (\(second))")

      // Another refusal keeps its form.
      refusal = "\"\(command)\" refused: At most 1024 notes per track"
      _ = pick(row, in: nativeGenerateMenu(rig.state, trackId), "the full track")
      check(editor.probe.texts["status.error"] == "Error: \"\(command)\" refused: At most 1024 notes per track",
            "\(command): a full track reads with \"Error: \" and the command (\(editor.probe.texts["status.error"] ?? "none"))")
      refusal = nil

      // The follower's panel, which replaces the editor's bottom row, reads it the same way.
      let follower = AlternativesRig.keep(self)
      follower.state.applyLinkState(json: Scenario.follower(self, status: "playing"))
      follower.state.applyError(json: errorMessage(wire))
      let panel = alternativesEditor(follower)
      defer { panel.window.close() }
      check(panel.probe.frames["block.1"] == nil && panel.probe.texts["status.error"] == Self.keepRefusal,
            "\(command): the follower's panel reads exactly the sentence (\(panel.probe.texts["status.error"] ?? "none"))")
      if command == "generateBass" { writeEditor(panel, "follower") }
    }
  }
}
