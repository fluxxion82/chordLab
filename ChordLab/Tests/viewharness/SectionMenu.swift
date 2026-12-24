import AppKit
import SwiftUI

// MARK: - A section's preset items and its targeted Presets list (section presets D8, D9, R3, R11–R13)

extension Harness {
  /// The targeted Presets list rendered alone (the `presets-popover` pattern) for `place` on section `sectionId` of
  /// `snapshot`, its presentation opened through the state first; hands `body` the probe's frames and texts, the state
  /// and the presentation.
  func withSectionPresetsPopover(_ name: String, snapshot: Data, sectionId: Int, place: SectionPlace,
                                 _ body: (_ frames: [String: CGRect], _ texts: [String: String], _ state: ChordLabState,
                                          _ shown: SectionPresetsShown?) -> Void) {
    print("  -- \(name)")
    let defaults = MemoryDefaults()
    let shell = ShellStub()
    let state = ChordLabState(sendCommand: { tag, data in shell.receive(tag: tag, data: data) },
                              mouseButtonsDown: { false }, clipboardToken: "doc-1", defaults: defaults,
                              followDismissals: FollowDismissals())
    state.applySnapshot(json: snapshot)
    if let target = state.sectionPresetTarget(sectionId, place: place) { state.openSectionPresets(target) }
    drainMainQueue()
    let shown = state.sectionPresets
    let probe = FrameProbe()
    let size = Self.presetsPopoverCanvas
    let root = PresetsPopoverView(target: shown) { if let shown { state.dismissSectionPresets(shown) } }
      .probeFrame("presets.container")
      .environmentObject(state)
      .environment(\.frameProbe, probe)
      .defaultAppStorage(defaults)
      .frame(width: size.width, height: size.height, alignment: .topLeading)
      .background(Color(nsColor: .windowBackgroundColor))
    let (host, window) = render(root, size: size, probe: probe)
    printFrames(probe.frames)
    writePNG(host, to: out.appendingPathComponent("\(currentMode)-\(name)-\(Int(size.width))x\(Int(size.height)).png"))
    check(window.isVisible == false, "\(name): the window was never on screen")
    body(probe.frames, probe.texts, state, shown)
    window.contentView = nil
    window.close()
  }

  /// Lets the main queue run what was put on it (a deferred open), a few run-loop turns.
  func drainMainQueue() {
    for _ in 0..<5 { RunLoop.main.run(until: Date().addingTimeInterval(0.02)) }
  }

  /// The `presets-popover` mode's targeted cases (Task 5): replace on the home progression (no notes), replace on the
  /// tracks fixture (Chorus's chords own notes), before and after. The heading text, no picker, the rows, the content
  /// width (336 pt). A row's click is not driven here: SwiftUI's Button takes no synthetic click in a window that is
  /// never key, and builds no accessibility tree without a client; its action (`ChordLabState.loadPresetAtSection`)
  /// is checked in `section-menu-hosted`, the close on a load and the stay on a refusal in Live.
  func checkSectionPresetsPopover() {
    // A 64-byte name (the engine's longest): the heading wraps inside the content width.
    let longName = String(repeating: "Wide name ", count: 6) + "end!"
    let long = json("snapshot-tracks.json") { object in
      var sections = object["sections"] as! [[String: Any]]
      sections[1]["name"] = longName
      object["sections"] = sections
    }
    let cases: [(name: String, snapshot: Data, place: SectionPlace, section: String, heading: String)] = [
      ("section-replace", data("snapshot-home-progression.json"), .replace, "Chorus", "Replace Chorus"),
      ("section-replace-notes", data("snapshot-tracks.json"), .replace, "Chorus", "Replace Chorus and its notes"),
      ("section-before", data("snapshot-tracks.json"), .before, "Chorus", "Insert before Chorus"),
      ("section-after", data("snapshot-tracks.json"), .after, "Chorus", "Insert after Chorus"),
      ("section-long-name", long, .replace, longName, "Replace \(longName) and its notes"),
    ]
    for c in cases {
      withSectionPresetsPopover(c.name, snapshot: c.snapshot, sectionId: 2, place: c.place) {
        frames, texts, state, shown in
        check(shown?.target == SectionPresetTarget(sectionId: 2, place: c.place, name: c.section, lineage: "doc-1"),
              "\(c.name): the state opened the presentation for section 2, \(c.place.rawValue)")
        check(texts["presets.heading"] == c.heading,
              "\(c.name): the heading reads \"\(c.heading)\" (\(texts["presets.heading"] ?? "none"))")
        check(frames["presets.picker"] == nil, "\(c.name): no Add to end / Replace picker")
        let width = SectionPresets.popoverWidth
        let contentWidth = PresetsPopoverView.contentWidth(targeted: true, tracksHaveNotes: true)
        check(contentWidth == 336, "\(c.name): the content width is 336 pt (\(contentWidth))")
        guard let container = frames["presets.container"], let heading = frames["presets.heading"] else {
          return check(false, "\(c.name): the popover and its heading were laid out")
        }
        check(abs(container.width - width) < 0.5, "\(c.name): the popover is \(Int(width)) pt wide (\(container.width))")
        let content = CGRect(x: container.minX + PresetsPopoverView.padding, y: container.minY, width: contentWidth,
                             height: container.height)
        let ids = state.snapshot?.presets?.map(\.id) ?? []
        let rows = ids.map { "presets.row.\($0)" }
        let missing = rows.filter { frames[$0] == nil }
        check(!ids.isEmpty && missing.isEmpty, "\(c.name): all \(ids.count) rows are present (missing \(missing.count))")
        var outside: [String] = []
        for name in ["presets.heading", "presets.scroll"] + rows {
          if let frame = frames[name], frame.minX < content.minX - 0.5 || frame.maxX > content.maxX + 0.5 {
            outside.append(name)
          }
        }
        check(outside.isEmpty, "\(c.name): the heading, scroll view and rows lie inside the content width (outside: \(outside))")
        if let scroll = frames["presets.scroll"] {
          check(abs(scroll.width - contentWidth) < 0.5 && scroll.minY > heading.maxY,
                "\(c.name): the scroll view is exactly the content width, under the heading")
        } else {
          check(false, "\(c.name): the scroll view (presets.scroll) was laid out")
        }
        if c.name == "section-long-name" {
          check(heading.height > 30, "\(c.name): the long heading wraps to more than one line (\(heading.height) pt tall)")
        } else {
          check(heading.height < 30, "\(c.name): the heading is one line (\(heading.height) pt tall)")
        }
      }
    }
  }

  /// Whether `commands` is exactly one `loadPresetAtSection` with these fields, stamped with `lineage`.
  func isOneSectionLoad(_ commands: [[String: Any]], presetId: String, sectionId: Int, place: String,
                        lineage: String = "doc-1") -> Bool {
    guard commands.count == 1, let command = commands.first else { return false }
    return command["cmd"] as? String == "loadPresetAtSection" && command["id"] as? String == presetId
      && command["sectionId"] as? Int == sectionId && command["place"] as? String == place
      && command["lineage"] as? String == lineage
  }

  // MARK: - The section menu in the real editor (section-menu-hosted)

  /// Axis's four chords in C (I – V – vi – IV), as a replace of Chorus brings them.
  static let axisChords: [(root: Int, type: String, symbol: String, roman: String)] =
    [(0, "maj", "C", "I"), (7, "maj", "G", "V"), (9, "min", "Am", "vi"), (5, "maj", "F", "IV")]

  /// The engine's answer to a replace of Chorus with Axis, as snapshot-tracks: Axis's four chords under fresh ids 5–8,
  /// four beats each, all selected with 8 the anchor; the notes Chorus's chords owned gone; Lead's note 4 (Verse's)
  /// still selected.
  func axisReplyOfChorus() -> Data {
    json("snapshot-tracks.json") { object in
      var events = object["events"] as! [[String: Any]]
      let template = events[0]
      events = Array(events.prefix(2))
      for (i, chord) in Self.axisChords.enumerated() {
        var event = template
        event["id"] = 5 + i
        event["root"] = chord.root
        event["type"] = chord.type
        event["symbol"] = chord.symbol
        event["roman"] = chord.roman
        event["startBeat"] = 8.0 + Double(i) * 4
        event["lengthBeats"] = 4.0
        event["velocity"] = 101 + i                                  // each chord told apart on the pasteboard too
        events.append(event)
      }
      object["events"] = events
      object["selectedEventIds"] = [5, 6, 7, 8]
      object["selectedEventId"] = 8
      object["noteSelection"] = ["ids": [4], "trackId": 2] as [String: Any]
      object["revision"] = 99
      var tracks = object["tracks"] as! [[String: Any]]
      for t in tracks.indices {
        var notes = tracks[t]["notes"] as! [String: Any]
        let anchors = notes["anchor"] as! [Int]
        let keep = anchors.indices.filter { ![3, 4].contains(anchors[$0]) }
        for key in Array(notes.keys) {
          let column = notes[key] as! [Any]
          notes[key] = keep.map { column[$0] }
        }
        tracks[t]["notes"] = notes
      }
      object["tracks"] = tracks
    }
  }

  /// The place of the one item of `menu` titled `title`; a failed check when it is missing or there twice. Every item a
  /// menu scenario chooses is found this way, so that a line added above it moves nothing (keep a note plan Task 8).
  func menuIndex(of title: String, in menu: NSMenu, _ what: String) -> Int? {
    let found = menu.items.indices.filter { menu.items[$0].title == title }
    guard found.count == 1 else {
      check(false, "\(what): the menu has one item \"\(title)\" (\(found.count) in \(menu.items.map(\.title)))")
      return nil
    }
    return found[0]
  }

  /// Runs the action of the one item of `menu` titled `title` (`menuIndex`).
  func choose(_ title: String, in menu: NSMenu, _ what: String) {
    if let index = menuIndex(of: title, in: menu, what) { menu.performActionForItem(at: index) }
  }

  /// The editor (`ContentView`) at 900 x 800 on snapshot-tracks (Verse = chords 1–2, Chorus = chords 3–4, both with
  /// notes) in an offscreen window. The Chorus span's menu is read as a right-click asks for it (`contextMenu(at:)`), its
  /// items performed. The list cannot be presented offscreen, so the span's own presentation binding and list content
  /// (`SectionsHeaderView.presentation`, `.presetsList`) are taken, and a row is clicked through the list's own row
  /// action (`PresetListLoads.load`, what every row's Button calls) with the list's target and dismissal.
  func checkSectionMenuHosted() {
    let (state, shell) = swapState("snapshot-tracks")
    let pasteboard = MemoryPasteboard()
    state.pasteboard = pasteboard
    let probe = FrameProbe()
    let size = CGSize(width: 900, height: 800)
    let (host, window) = render(editorRoot(state, defaults: MemoryDefaults(), probe: probe, size: size), size: size,
                                probe: probe)
    defer { window.close() }
    writePNG(host, to: out.appendingPathComponent("\(currentMode)-\(Int(size.width))x\(Int(size.height)).png"))
    func settled() { settle(host, probe: probe); drainMainQueue() }
    func reload(_ lineage: String = "doc-1", _ fixture: Data? = nil) {
      if state.clipboardToken != lineage { state.clipboardToken = lineage }
      state.applySnapshot(json: fixture ?? data("snapshot-tracks.json"))
      settled()
    }
    func spanMenu(_ sectionId: Int = 2) -> NSMenu? {
      guard let span = probe.frames["section.span.\(sectionId)"] else { return nil }
      return contextMenu(at: CGPoint(x: span.midX, y: span.midY), in: window, host: host)
    }
    let replace = "Replace “Chorus” with a preset…"
    let before = "Insert a preset before “Chorus”…", after = "Insert a preset after “Chorus”…"
    /// Opens Chorus's list through its menu's item `title`, one of its three preset items, and returns the opening; nil (a
    /// failed check) otherwise.
    func open(_ title: String, _ what: String) -> SectionPresetsShown? {
      guard let menu = spanMenu() else {
        check(false, "hosted menu (\(what)): the Chorus span answers menu(for:)")
        return nil
      }
      choose(title, in: menu, "hosted menu (\(what))")
      settled()
      guard let shown = state.sectionPresets else {
        check(false, "hosted menu (\(what)): the list opened")
        return nil
      }
      return shown
    }
    let removeChorus = json("snapshot-tracks.json") { object in
      object["sections"] = [(object["sections"] as! [[String: Any]])[0]]
    }

    // 1. The spans lie over their own blocks (R12: placed by padding, not an offset), with the edge handle at Chorus's
    // left end and the export handle at its right end.
    checkSpansOverBlocks(probe, "hosted menu")
    if let chorus = probe.frames["section.span.2"], let edge = probe.frames["section.edge.2"],
       let export = probe.frames["section.export.2"] {
      check(inside(edge, chorus) && edge.minX - chorus.minX < SectionsHeaderView.edgeWidth,
            "hosted menu: Chorus's edge handle lies at its left end (\(describe(edge)))")
      check(inside(export, chorus) && chorus.maxX - export.maxX < 8,
            "hosted menu: Chorus's export handle lies at its right end (\(describe(export)))")
    } else {
      check(false, "hosted menu: Chorus's span, edge handle and export handle were laid out")
    }

    // 2. The titles with Lead open and its notes 4 and 5 selected: the bars line and the note every chord has (both
    // greyed; keep a note plan D21) and a separator, three preset items, the Variation submenu, a separator, then Rename…, Colour, a separator, Remove section; Verse, under Chorus's leading
    // padding, answers with its own.
    state.openLane = .track(2)
    state.keyTarget = .notes(trackId: 2)
    settled()
    guard let menu = spanMenu() else {
      return check(false, "hosted menu: a view under the Chorus span answers menu(for:) with the section's menu")
    }
    let titles = menu.items.map { $0.isSeparatorItem ? "—" : $0.title }
    let expected = ["Chorus · bars 3–4", "Every chord has F.", "—", replace, before, after, "Variation of “Chorus”", "—", "Rename…", "Colour", "—",
                    "Remove section"]
    check(titles == expected, "hosted menu: the Chorus menu reads \(expected) (\(titles))")
    let verseTitles = spanMenu(1)?.items.prefix(6).map { $0.isSeparatorItem ? "—" : $0.title } ?? []
    check(verseTitles == ["Verse · bars 1–2", "Every chord has C.", "—", "Replace “Verse” with a preset…",
                          "Insert a preset before “Verse”…", "Insert a preset after “Verse”…"],
          "hosted menu: the Verse span answers with its own items (\(verseTitles))")
    // The bars line is greyed and does nothing (section playback D17); the menu's titles are printed for the record.
    check(menu.items.first?.isEnabled == false, "hosted menu: the bars line is disabled")
    for title in [replace, before, after] {
      check(menuIndex(of: title, in: menu, "hosted menu").map { menu.items[$0].isEnabled } == true,
            "hosted menu: \"\(title)\" is enabled")
    }
    print("section menu titles: \(titles)")
    let barsLine = commands(shell) { choose("Chorus · bars 3–4", in: menu, "hosted menu"); settled() }
    check(barsLine.isEmpty && state.sectionPresets == nil, "hosted menu: choosing the bars line sends and opens nothing")
    checkBarsLine(state: state, host: host, window: window, probe: probe, settled: settled, reload: reload,
                  spanMenu: spanMenu)

    // 3. Replace opens nothing at once and the target on the next main-queue turn; the keys target the chords (R13).
    let chosen = commands(shell) {
      choose(replace, in: menu, "hosted menu")
      check(state.sectionPresets == nil, "hosted menu: the choice opens nothing while the menu is still closing")
      settled()
    }
    guard let shown = state.sectionPresets else { return check(false, "hosted menu: Replace opened the list") }
    check(shown.target == SectionPresetTarget(sectionId: 2, place: .replace, name: "Chorus", lineage: "doc-1"),
          "hosted menu: once the main queue drains the target is Chorus, replace, doc-1 (\(shown.target))")
    check(chosen.isEmpty && state.keyTarget == .chords,
          "hosted menu: choosing sends nothing and the keys act on the chords (\(commandNames(chosen)), \(state.keyTarget))")
    let binding = SectionsHeaderView.presentation(2, state: state)
    check(binding.wrappedValue == shown && SectionsHeaderView.presentation(1, state: state).wrappedValue == nil,
          "hosted menu: Chorus's span presents the opening, Verse's none")

    // 4. A row of the opening's own list, clicked through the list's row action with the remembered mode Replace
    // progression, then Add to end: a refusal answered inline sends one loadPresetAtSection (never loadPreset) and
    // keeps the list; a load answered inline closes it. A note of Lead, Verse's, was targeted again in between (a click
    // in the roll while the list was open): the row targets the chords, so after the load Delete, ⌘C and ⌘X act on the
    // four new chords and not on the note still selected (R13).
    let list = SectionsHeaderView.presetsList(shown, state: state)
    let loads = PresetListLoads()
    check(list.target == shown, "hosted menu: the span's list belongs to the opening")
    state.keyTarget = .notes(trackId: 2)
    shell.onCommand = { message in
      guard message.json?["cmd"] as? String == "loadPresetAtSection" else { return }
      state.applyError(json: Data(#"{"schema":1,"error":"\"loadPresetAtSection\" refused: the document would hold more than 256 chords"}"#.utf8))
    }
    let refused = commands(shell) { list.rowAction("axis", mode: .replace, state: state, loads: loads)() }
    check(isOneSectionLoad(refused, presetId: "axis", sectionId: 2, place: "replace")
            && state.sectionPresets == shown && loads.watch == nil,
          "hosted menu: a refused row (Replace progression remembered) sends one loadPresetAtSection, not loadPreset, "
            + "and the list stays (\(commandNames(refused)))")
    state.keyTarget = .notes(trackId: 2)
    let reply = axisReplyOfChorus()
    shell.onCommand = { message in
      guard message.json?["cmd"] as? String == "loadPresetAtSection" else { return }
      state.applySnapshot(json: reply)
    }
    let loaded = commands(shell) { list.rowAction("axis", mode: .append, state: state, loads: loads)() }
    shell.onCommand = nil
    check(isOneSectionLoad(loaded, presetId: "axis", sectionId: 2, place: "replace") && state.sectionPresets == nil,
          "hosted menu: a loaded row (Add to end remembered) sends one loadPresetAtSection and the list closes "
            + "(\(commandNames(loaded)), open \(state.sectionPresets != nil))")
    check(state.keyTarget == .chords && state.snapshot?.noteSelection?.ids == [4],
          "hosted menu: after the load the keys act on the chords, Lead's note 4 still selected")
    let deleted = commands(shell) { state.perform(.deleteSelection) }
    check(commandNames(deleted) == ["removeChords"] && deleted.first?["ids"] as? [Int] == [5, 6, 7, 8],
          "hosted menu: Delete after the load removes the four new chords, not the note (\(deleted))")
    // The pasteboard after each: one item of ChordLab's chord type holding exactly Axis's four chords (root, type,
    // four beats, velocities 101–104, root position, octave 0, automatic voicing, and no notes: the old chords' notes
    // went with them and Verse's are not theirs), copied under this document's token, with their names as text.
    let expectedChords = Self.axisChords.enumerated().map { i, chord in
      ClipChord(root: chord.root, type: chord.type, lengthBeats: 4, velocity: 101 + i, inversion: 0, octave: 0,
                manualVoicing: false, notes: nil)
    }
    let expectedBoard = ClipboardChords.Contents(chords: expectedChords, token: "doc-1")
    func boardIsAxis() -> (ok: Bool, seen: String) {
      guard pasteboard.items.count == 1, let item = pasteboard.items.first else {
        return (false, "\(pasteboard.items.count) items")
      }
      let contents = ClipboardChords.decodeContents(item.data)
      let ok = item.type == ClipboardChords.pasteboardType && contents == expectedBoard && item.text == "C – G – Am – F"
      return (ok, "\(item.type), \(String(describing: contents)), \(item.text)")
    }
    pasteboard.clear()
    let copied = commands(shell) { state.perform(.copy) }
    let afterCopy = boardIsAxis()
    check(copied.isEmpty && afterCopy.ok,
          "hosted menu: ⌘C puts exactly the four new chords on the pasteboard, sending nothing (\(afterCopy.seen))")
    pasteboard.clear()
    let cut = commands(shell) { state.perform(.cut) }
    let afterCut = boardIsAxis()
    check(commandNames(cut) == ["removeChords"] && cut.first?["ids"] as? [Int] == [5, 6, 7, 8] && afterCut.ok,
          "hosted menu: ⌘X puts exactly the four new chords on the pasteboard and removes them (\(cut); "
            + "\(afterCut.seen))")
    state.openLane = .chords
    reload()

    // 5. The span's binding closes its opening; each insert item opens its own place.
    if let again = open(replace, "binding") {
      SectionsHeaderView.presentation(2, state: state).wrappedValue = nil
      check(state.sectionPresets == nil && again.target.place == .replace, "hosted menu: the span's binding closes it")
    }
    for (title, place) in [(before, SectionPlace.before), (after, .after)] {
      guard let opened = open(title, place.rawValue) else { continue }
      check(opened.target.place == place && opened.target.sectionId == 2,
            "hosted menu: \"\(title)\" opens \(place.rawValue) on Chorus")
      // Its row, through its list's own action, with either mode remembered: the insert goes out as such.
      let list = SectionsHeaderView.presetsList(opened, state: state)
      for mode in PresetLoadMode.allCases {
        let sent = commands(shell) { list.rowAction("axis", mode: mode, state: state, loads: PresetListLoads())() }
        check(isOneSectionLoad(sent, presetId: "axis", sectionId: 2, place: place.rawValue),
              "hosted menu: the row of \"\(title)\" with \(mode.title) remembered sends exactly one loadPresetAtSection "
                + "{axis, 2, \(place.rawValue), doc-1} (\(sent))")
      }
      state.dismissSectionPresets(opened)
    }

    // 6. Stale targets (R3), every interval required. The control first: a menu built before a re-render of the same
    // document still opens when chosen.
    if let built = spanMenu() {
      reload("doc-1")
      choose(replace, in: built, "hosted menu")
      settled()
      check(state.sectionPresets?.target.lineage == "doc-1",
            "hosted menu: a menu built before a re-render of the same document still opens when chosen")
      if let shown = state.sectionPresets { state.dismissSectionPresets(shown) }
    } else {
      check(false, "hosted menu: the menu for the control")
    }
    // Built for doc-1, chosen in doc-2 (which has a section 2 of its own).
    if let built = spanMenu() {
      reload("doc-2")
      let sent = commands(shell) { choose(replace, in: built, "hosted menu"); settled() }
      check(state.sectionPresets == nil && sent.isEmpty,
            "hosted menu: a menu built for doc-1, chosen in doc-2: nothing opens, nothing sent")
      reload("doc-1")
    } else {
      check(false, "hosted menu: the menu for the stale-build case")
    }
    // Chosen, then Chorus removed in the same document before the deferred open runs: only its check stops it.
    if let built = spanMenu() {
      let sent = commands(shell) {
        choose(replace, in: built, "hosted menu")
        state.applySnapshot(json: removeChorus)                     // same lineage, before the main queue drains
        settled()
      }
      check(state.sectionPresets == nil && sent.isEmpty,
            "hosted menu: Chorus removed between the choice and the deferred open (same document): nothing opens, "
              + "nothing sent")
      reload()
    } else {
      check(false, "hosted menu: the menu for the removed-before-open case")
    }
    // Chosen, then a load before the deferred open runs.
    if let built = spanMenu() {
      let sent = commands(shell) {
        choose(replace, in: built, "hosted menu")
        state.clipboardToken = "doc-2"
        state.applySnapshot(json: data("snapshot-tracks.json"))
        settled()
      }
      check(state.sectionPresets == nil && sent.isEmpty,
            "hosted menu: a load between the choice and the deferred open: nothing opens, nothing sent")
      reload("doc-1")
    } else {
      check(false, "hosted menu: the menu for the load-before-open case")
    }
    // Open, then a load: the list closes, and its row (through its own action) sends nothing in the new document.
    if let open = open(replace, "load after open") {
      reload("doc-2")
      check(state.sectionPresets == nil, "hosted menu: a load closes the open list at once")
      let list = SectionsHeaderView.presetsList(open, state: state)
      let sent = commands(shell) { list.rowAction("axis", mode: .append, state: state, loads: PresetListLoads())() }
      check(sent.isEmpty, "hosted menu: the closed list's row then sends nothing in the new document (\(sent))")
      reload("doc-1")
    }
    // Open, then a snapshot without Chorus: the list closes, and its row sends nothing.
    if let open = open(replace, "section removed after open") {
      state.applySnapshot(json: removeChorus)
      check(state.sectionPresets == nil, "hosted menu: a snapshot without Chorus closes the list at once")
      settled()
      let list = SectionsHeaderView.presetsList(open, state: state)
      let sent = commands(shell) { list.rowAction("axis", mode: .append, state: state, loads: PresetListLoads())() }
      check(sent.isEmpty, "hosted menu: the closed list's row then sends nothing (\(sent))")
      reload()
    }

    // 7. Follower transitions (R11): following closes an open list and cancels a pending open; a target taken before
    // following opens nothing while following; stopping following cancels a pending open too.
    guard let target = state.sectionPresetTarget(2, place: .replace) else {
      return check(false, "hosted menu: a target for Chorus")
    }
    let following = Scenario.follower(self, status: "playing")
    let notFollowing = freshLink()
    state.openSectionPresets(target)
    settled()
    let beforeFollow = state.sectionPresets
    state.applyLinkState(json: following)
    settled()
    check(beforeFollow != nil && state.sectionPresets == nil, "hosted menu: following closes the open list")
    state.openSectionPresets(target)
    settled()
    check(state.sectionPresets == nil, "hosted menu: a target opens nothing while following")
    check(state.sectionPresetTarget(2, place: .replace) == nil, "hosted menu: no target is offered while following")
    state.applyLinkState(json: notFollowing)
    settled()
    state.openSectionPresets(target)
    state.applyLinkState(json: following)                            // before the deferred open runs
    settled()
    check(state.sectionPresets == nil, "hosted menu: following before the deferred open cancels it")
    state.applyLinkState(json: notFollowing)
    state.openSectionPresets(target)
    settled()
    let afterUnfollow = state.sectionPresets
    state.openSectionPresets(target)
    state.applyLinkState(json: following)
    state.applyLinkState(json: notFollowing)                         // follow and unfollow before the open runs
    settled()
    check(afterUnfollow != nil && state.sectionPresets == nil,
          "hosted menu: a follow and unfollow before the deferred open cancel it (and close the open list)")

    // 8. Across a reopen (R11): the first opening's binding, drawn while it was open, and its list's content (its
    // dismissal and its row) leave the second opening open and send nothing; the second's own row sends.
    if let first = open(replace, "first of a reopen") {
      let firstBinding = SectionsHeaderView.presentation(2, state: state)
      firstBinding.wrappedValue = nil
      if let second = open(replace, "second of a reopen") {
        // The first opening's content built only now, while the second is open (as SwiftUI may evaluate a closing
        // popover's content late): it must still be the first opening's.
        let firstList = SectionsHeaderView.presetsList(first, state: state)
        check(firstList.target == first, "hosted menu: the first opening's content, built after the reopen, is still "
                + "the first's (\(String(describing: firstList.target?.serial)) vs \(first.serial))")
        let late = commands(shell) {
          firstBinding.wrappedValue = nil
          firstList.dismiss()
          firstList.rowAction("axis", mode: .append, state: state, loads: PresetListLoads())()
        }
        check(first != second && state.sectionPresets == second && late.isEmpty,
              "hosted menu: the first opening's late binding write, dismissal and row leave the reopened one open and "
                + "send nothing (\(late))")
        let secondList = SectionsHeaderView.presetsList(second, state: state)
        check(secondList.target == second && SectionsHeaderView.presentation(2, state: state).wrappedValue == second,
              "hosted menu: the span presents the second opening and its content belongs to it")
        let current = commands(shell) {
          secondList.rowAction("axis", mode: .append, state: state, loads: PresetListLoads())()
        }
        check(isOneSectionLoad(current, presetId: "axis", sectionId: 2, place: "replace"),
              "hosted menu: the reopened opening's row sends (\(current))")
        state.dismissSectionPresets(second)
      }
    }

    // 9. Scrolled sideways: a progression wider than the strip, scrolled right; the spans still lie over their blocks
    // and the menu under Chorus's moved span is still Chorus's.
    reload("doc-1", json("snapshot-tracks.json") { object in
      var events = object["events"] as! [[String: Any]]
      events[3]["lengthBeats"] = 40.0
      object["events"] = events
    })
    if let chorusBefore = probe.frames["section.span.2"],
       let scroll = scrollView(in: host, containing: CGPoint(x: chorusBefore.midX, y: chorusBefore.midY), window: window) {
      let clip = scroll.contentView
      clip.scroll(to: CGPoint(x: clip.bounds.minX + 150, y: clip.bounds.minY))
      scroll.reflectScrolledClipView(clip)
      settled()
      let moved = probe.frames["section.span.2"].map { chorusBefore.minX - $0.minX } ?? 0
      check(abs(moved - 150) < 0.5, "hosted menu: the strip scrolled 150 pt (Chorus moved \(moved) pt)")
      checkSpansOverBlocks(probe, "hosted menu, scrolled")
      let scrolled = spanMenu()
      check(scrolled.flatMap { menuIndex(of: replace, in: $0, "hosted menu, scrolled") } != nil,
            "hosted menu, scrolled: the menu under Chorus is Chorus's (\(scrolled?.items.first?.title ?? "none"))")
    } else {
      check(false, "hosted menu: the strip's scroll view was found under Chorus")
    }
    reload("doc-1")
    // 9b. The variation items (section variations D22): Another take, the submenu, greyed items and what a pick sends.
    checkSectionVariationMenu(state: state, shell: shell, host: host, window: window, probe: probe, settled: settled,
                              reload: reload, spanMenu: spanMenu)

    // 10. The span's other uses after the placement change: Colour and Remove section from its menu, its edge dragged,
    // and Rename… (last: it leaves a field open).
    checkSpanEditing(state: state, shell: shell, host: host, window: window, probe: probe, settled: settled,
                     spanMenu: { spanMenu() })

    check(window.isVisible == false, "hosted menu: the window was never on screen")
  }

  /// The bars line after a rename and on another meter (section playback D17): a renamed Chorus updates the line in its
  /// menu, the line follows the meter, and the span's tooltip is the same text.
  private func checkBarsLine(state: ChordLabState, host: NSView, window: NSWindow, probe: FrameProbe,
                             settled: () -> Void, reload: (String, Data?) -> Void, spanMenu: (Int) -> NSMenu?) {
    func line(_ sectionId: Int = 2) -> String? {
      spanMenu(sectionId)?.items.first.map { $0.title }
    }
    // The tooltip: a span's `.help` is not readable here (no accessibility tree without a client, and SwiftUI adds no
    // NSView tooltip offscreen), so the text both the tooltip and the menu's first line take, `SectionsHeaderView.tip`,
    // is checked to be the menu's line, and the tooltip itself is a Live look.
    func tipsMatchLines(_ what: String) {
      for section in state.snapshot?.sections ?? [] {
        let tip = SectionsHeaderView.tip(section, in: state.snapshot)
        check(tip == line(section.id), "bars line (\(what)): \(section.name)'s tooltip text equals its menu line "
                + "(\(tip) vs \(line(section.id) ?? "none"))")
      }
    }
    tipsMatchLines("fixture")
    reload("doc-1", json("snapshot-tracks.json") { object in
      var sections = object["sections"] as! [[String: Any]]
      sections[1]["name"] = "Bridge"
      object["sections"] = sections
    })
    check(line() == "Bridge · bars 3–4", "bars line: a renamed Chorus updates the line (\(line() ?? "none"))")
    tipsMatchLines("renamed")
    reload("doc-1", json("snapshot-tracks.json") { $0["meter"] = ["num": 3, "den": 4] })
    check(line(1) == "Verse · bars 1–3" && line() == "Chorus · bars 3–5",
          "bars line: in 3/4 Verse covers bars 1–3 and Chorus bars 3–5 (\(line(1) ?? "none"), \(line() ?? "none"))")
    reload("doc-1", nil)
  }

  /// Each section span's edges at its own blocks' edges, all probed: Verse from block 1's left edge to block 3's, Chorus
  /// from block 3's left edge to the last block's right edge.
  func checkSpansOverBlocks(_ probe: FrameProbe, _ what: String) {
    let f = probe.frames
    guard let verse = f["section.span.1"], let chorus = f["section.span.2"], let b1 = f["block.1"],
          let b3 = f["block.3"], let b4 = f["block.4"] else {
      return check(false, "\(what): both spans and blocks 1, 3 and 4 were laid out")
    }
    let edges = [verse.minX - b1.minX, verse.maxX - b3.minX, chorus.minX - b3.minX, chorus.maxX - b4.maxX]
    check(edges.allSatisfy { abs($0) < 0.5 } && abs(chorus.height - SectionsHeaderView.height) < 0.5,
          "\(what): Verse spans blocks 1–2 and Chorus blocks 3–4, edge for edge (offsets \(edges); verse "
            + "\(describe(verse)), chorus \(describe(chorus)))")
  }

  /// The horizontal scroll view under `point` (the window's top-left coordinates).
  func scrollView(in root: NSView, containing point: CGPoint, window: NSWindow) -> NSScrollView? {
    let height = window.contentView?.bounds.height ?? 0
    let windowPoint = CGPoint(x: point.x, y: height - point.y)
    var stack: [NSView] = [root]
    var found: NSScrollView?
    while let view = stack.popLast() {
      if let scroll = view as? NSScrollView, scroll.convert(scroll.bounds, to: nil).contains(windowPoint),
         (scroll.documentView?.frame.width ?? 0) > scroll.contentView.bounds.width {
        found = scroll
      }
      stack.append(contentsOf: view.subviews)
    }
    return found
  }

  /// Colour, Remove section, an edge drag and Rename… on Chorus's span after its placement change.
  private func checkSpanEditing(state: ChordLabState, shell: ShellStub, host: NSView, window: NSWindow,
                                probe: FrameProbe, settled: () -> Void, spanMenu: () -> NSMenu?) {
    guard let menu = spanMenu(), let colourIndex = menuIndex(of: "Colour", in: menu, "span editing"),
          let colours = menu.items[colourIndex].submenu, colours.items.count == SectionStyle.colors.count else {
      return check(false, "span editing: the menu has a Colour submenu of \(SectionStyle.colors.count) colours")
    }
    let recoloured = commands(shell) { choose(SectionStyle.names[5], in: colours, "span editing"); settled() }
    check(recoloured.count == 1 && recoloured.first?["cmd"] as? String == "setSectionColour"
            && recoloured.first?["id"] as? Int == 2 && recoloured.first?["colourIndex"] as? Int == 5,
          "span editing: Colour › \(SectionStyle.names[5]) sends setSectionColour {2, 5} (\(recoloured))")
    guard let removeMenu = spanMenu() else { return check(false, "span editing: the menu has Remove section") }
    let removed = commands(shell) { choose("Remove section", in: removeMenu, "span editing"); settled() }
    check(removed.count == 1 && removed.first?["cmd"] as? String == "removeSection" && removed.first?["id"] as? Int == 2,
          "span editing: Remove section sends removeSection {2} (\(removed))")

    // The edge handle. Its drag is a SwiftUI DragGesture, which takes no synthetic events in a window that is never
    // key (tried: a down, six drags and an up through NSApp.sendEvent sent nothing), so it stays a Live check. What the
    // placement change could break is checked: the handle sits at the span's drawn left edge (above), and a drag
    // from it to block 2's left edge, measured as the gesture measures it (a translation in the header's own space),
    // lands on chord 2 by the gesture's own arithmetic.
    if let edge = probe.frames["section.edge.2"], let chorus = probe.frames["section.span.2"],
       let b2 = probe.frames["block.2"], let events = state.snapshot?.events {
      let layout = SequenceGeometry.layout(lengths: events.map(\.lengthBeats), pxPerBeat: SequenceBarView.pxPerBeat)
      let index = SequenceGeometry.droppedBoundaryIndex(from: 2, draggedBy: b2.minX - chorus.minX, in: layout)
      check(abs(edge.minX - chorus.minX) < SectionsHeaderView.edgeWidth && index == 1,
            "span editing: a drag of Chorus's edge to block 2's left edge lands on chord 2 (index \(index))")
    } else {
      check(false, "span editing: Chorus's edge handle and block 2 were laid out")
    }

    // Rename… opens the name field in the span.
    guard let renameMenu = spanMenu() else { return check(false, "span editing: the menu has Rename…") }
    let renaming = commands(shell) { choose("Rename…", in: renameMenu, "span editing"); settled() }
    check(renaming.isEmpty && state.editingText && probe.frames["section.rename.2"] != nil,
          "span editing: Rename… opens the name field in Chorus's span, sending nothing (editing "
            + "\(state.editingText), field \(describe(probe.frames["section.rename.2"])))")
  }
}

/// A pasteboard in memory: the harness never touches the user's.
final class MemoryPasteboard: ChordPasteboard {
  private(set) var items: [ClipboardItem] = []
  private(set) var changeCount = 0
  func clear() {
    items = []
    changeCount += 1
  }
  func write(_ item: ClipboardItem) -> Bool {
    items.append(item)
    changeCount += 1
    return true
  }
  func data(forType type: String) -> Data? { items.last { $0.type == type }?.data }
}
