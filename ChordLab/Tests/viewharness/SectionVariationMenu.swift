import AppKit
import SwiftUI

// MARK: - The section menu's variation items (section variations plan D21, D22; Task 9)

extension Harness {
  /// A menu's tree as text, one item per line (a submenu's items indented under it): the title, `[off]` for a greyed
  /// item, `—` for a separator (the Colour submenu is not expanded). Printed for the record (the open menu cannot be drawn offscreen) and read by the checks.
  func menuTree(_ menu: NSMenu, indent: String = "") -> [String] {
    var lines: [String] = []
    for item in menu.items {
      if item.isSeparatorItem {
        lines.append(indent + "—")
        continue
      }
      lines.append(indent + item.title + (item.isEnabled ? "" : "  [off]"))
      // The Colour submenu's eight colours are not listed: they are the section menu's own and checked elsewhere.
      if let sub = item.submenu, item.title != "Colour" { lines.append(contentsOf: menuTree(sub, indent: indent + "    ")) }
    }
    return lines
  }

  /// The six kinds as the engine's snapshot lists them, with `blocked` kinds carrying their reason.
  func variationItems(blocked: [String: String] = [:]) -> [[String: Any]] {
    [("ending", "Different ending"), ("turnaround", "Turnaround"), ("secondHalf", "New second half"),
     ("colour", "New colour"), ("halfTime", "Half time"), ("doubleTime", "Double time")].map { kind, label in
      ["kind": kind, "label": label, "reason": blocked[kind].map { $0 as Any } ?? NSNull()]
    }
  }

  /// A snapshot `variation` member as the engine writes it.
  func variationRecord(kind: String = "ending", label: String = "Different ending", take: Int = 0, takeCount: Int = 6,
                       next: Int? = 2, source: Int = 1, reason: String? = nil) -> [String: Any] {
    ["kind": kind, "label": label, "take": take, "takeCount": takeCount, "next": next.map { $0 as Any } ?? NSNull(),
     "source": source, "reason": reason.map { $0 as Any } ?? NSNull()]
  }

  /// snapshot-tracks with section `index` (0 Verse, 1 Chorus) given `variations` and `variation`; with `older`, both
  /// members and the hint are left out of every section (an older plug-in's snapshot); `firstEventIndex` moves the section's start.
  func variationSnapshot(section index: Int = 1, variations: [[String: Any]]? = nil, variation: [String: Any]? = nil,
                         older: Bool = false, firstEventIndex: Int? = nil) -> Data {
    json("snapshot-tracks.json") { object in
      var sections = object["sections"] as! [[String: Any]]
      for i in sections.indices where older {
        sections[i].removeValue(forKey: "variations")
        sections[i].removeValue(forKey: "variation")
        sections[i].removeValue(forKey: "hint")
      }
      if !older {
        sections[index]["variations"] = variations ?? variationItems()
        sections[index]["variation"] = variation ?? NSNull()
        if let firstEventIndex { sections[index]["firstEventIndex"] = firstEventIndex }
      }
      object["sections"] = sections
    }
  }

  /// Whether `commands` is exactly one `command` for `sectionId` stamped with `lineage` (and with `kind` for an insert).
  func isOneVariationCommand(_ commands: [[String: Any]], _ command: String, sectionId: Int = 2, kind: String? = nil,
                             lineage: String = "doc-1") -> Bool {
    guard commands.count == 1, let sent = commands.first else { return false }
    return sent["cmd"] as? String == command && sent["sectionId"] as? Int == sectionId
      && sent["kind"] as? String == kind && sent["lineage"] as? String == lineage && sent["schema"] as? Int == 1
  }

  /// The section menu's variation items on the editor of `checkSectionMenuHosted`: titles, greyed states, the commands each
  /// pick sends (one, with the build-time lineage), what a stale or disabled pick sends (nothing), and the follower and
  /// older-snapshot cases. `reload` applies a snapshot under a lineage; `spanMenu` reads a span's menu as a right-click
  /// asks for it; its items are chosen by their titles (`choose`).
  func checkSectionVariationMenu(state: ChordLabState, shell: ShellStub, host: NSView, window: NSWindow, probe: FrameProbe,
                                 settled: () -> Void, reload: (String, Data?) -> Void,
                                 spanMenu: (Int) -> NSMenu?) {
    let name = "variation menu"
    func tree(_ menu: NSMenu?) -> [String] { menu.map { menuTree($0) } ?? [] }
    func show(_ what: String, _ menu: NSMenu?) {
      print("  \(name) titles, \(what):")
      for line in tree(menu) { print("      \(line)") }
    }
    let labels = ["Different ending", "Turnaround", "New second half", "New colour", "Half time", "Double time"]
    let kinds = ["ending", "turnaround", "secondHalf", "colour", "halfTime", "doubleTime"]
    func submenuItems(_ menu: NSMenu) -> NSMenu? { menu.items.first { $0.title == "Variation of “Chorus”" }?.submenu }
    let barsLine = "Chorus · bars 3–4  [off]"   // the greyed first line, as `menuTree` writes it
    let sharedNote = "Every chord has F."       // under it, greyed too (keep a note plan D21)
    let sectionTail = ["—", "Rename…", "Colour", "—", "Remove section"]
    let chorusPresets = ["Replace “Chorus” with a preset…", "Insert a preset before “Chorus”…",
                         "Insert a preset after “Chorus”…"]

    // 1. A plain Chorus: the bars line and the note every chord has, a separator, the three preset items, the submenu with six enabled items, a
    // separator (moved here from after the preset items), Rename…, Colour, a separator, Remove section.
    state.openLane = .chords
    state.keyTarget = .chords
    reload("doc-1", variationSnapshot())
    guard let plain = spanMenu(2) else { return check(false, "\(name): the Chorus span answers menu(for:)") }
    show("plain Chorus", plain)
    let plainTitles = plain.items.map { $0.isSeparatorItem ? "—" : $0.title }
    check(plainTitles == ["Chorus · bars 3–4", sharedNote, "—"] + chorusPresets + ["Variation of “Chorus”"] + sectionTail,
          "\(name): a plain Chorus's menu reads the bars line, the preset items, the submenu and the section items "
            + "(\(plainTitles))")
    let submenu = plain.items.first { $0.title == "Variation of “Chorus”" }?.submenu
    check(submenu?.items.map(\.title) == labels && submenu?.items.allSatisfy(\.isEnabled) == true,
          "\(name): the submenu holds the six kinds, all enabled (\(submenu?.items.map(\.title) ?? []))")
    let verseSubmenu = spanMenu(1)?.items.first { $0.title == "Variation of “Verse”" }?.submenu
    check(verseSubmenu?.items.count == 6, "\(name): Verse's menu has its own submenu, named for Verse")
    check(plain.items.first?.isEnabled == false
            && chorusPresets.allSatisfy { title in menuIndex(of: title, in: plain, name).map { plain.items[$0].isEnabled } == true },
          "\(name): the bars line is greyed and the preset items stay enabled")

    // 2. Each pick sends exactly one insertVariation {2, kind} with the build-time lineage, aims the keys at the chords,
    // and shows no notice.
    for (index, kind) in kinds.enumerated() {
      guard let menu = spanMenu(2), let items = submenuItems(menu) else {
        check(false, "\(name): the submenu of \(kind) was built")
        continue
      }
      state.keyTarget = .notes(trackId: 2)
      let errors = state.lastError
      let sent = commands(shell) { choose(labels[index], in: items, name); settled() }
      check(isOneVariationCommand(sent, "insertVariation", kind: kind) && state.keyTarget == .chords
              && state.lastError == errors,
            "\(name): \(labels[index]) sends one insertVariation {2, \(kind), doc-1}, aims the keys at the chords and shows "
              + "no notice (\(sent), \(state.keyTarget))")
    }

    // 2b. What a successful insert and retake leave (the stub answers inline, as the shell does): a variation of three
    // chords, section 3 (chords 2-4), its non-contiguous changed chords 2 and 4 selected and 4 the anchor. The selection
    // is kept, it lies inside the variation, and Generate's scope is those chords in strip order, after both.
    func variationReply(take: Int) -> Data {
      json("snapshot-tracks.json") { object in
        let rec = variationRecord(kind: "colour", label: "New colour", take: take, takeCount: 4, next: (take + 1) % 4 + 1,
                                  source: 1)
        object["sections"] = [
          ["id": 1, "name": "Verse", "colourIndex": 0, "firstEventIndex": 0, "variations": variationItems(),
           "variation": NSNull()],
          ["id": 3, "name": "Verse 2", "colourIndex": 0, "firstEventIndex": 1, "variations": variationItems(),
           "variation": rec],
        ]
        object["selectedEventIds"] = [2, 4]
        object["selectedEventId"] = 4
        object["revision"] = 100 + take
      }
    }
    func checkGenerateAfter(_ what: String, take: Int) {
      guard let snapshot = state.snapshot, let own = SectionPresets.eventIds(ofSection: 3, in: snapshot) else {
        return check(false, "\(name): \(what): the variation section is in the snapshot")
      }
      check(own == [2, 3, 4] && snapshot.selection == [2, 4] && snapshot.selectedEventId == 4
              && Set(snapshot.selection).isSubset(of: own) && snapshot.sections?.last?.variation?.take == take,
            "\(name): \(what): the variation holds chords 2-4 with 2 and 4 selected, 4 the anchor, take \(take) "
              + "(\(own), \(snapshot.selection), \(String(describing: snapshot.selectedEventId)))")
      check(GenerateOptions.scope(snapshot) == .chords([2, 4]),
            "\(name): \(what): Generate offers chords 2 and 4 as its scope (\(GenerateOptions.scope(snapshot)))")
    }
    reload("doc-1", variationSnapshot())
    if let built = spanMenu(2), let items = submenuItems(built) {
      shell.onCommand = { message in
        if message.json?["cmd"] as? String == "insertVariation" { state.applySnapshot(json: variationReply(take: 0)) }
      }
      let sent = commands(shell) { choose("New colour", in: items, name); settled() }
      shell.onCommand = nil
      check(isOneVariationCommand(sent, "insertVariation", kind: "colour"), "\(name): the insert went out (\(sent))")
      checkGenerateAfter("after an insert", take: 0)
      if let varied = spanMenu(3) {
        check(varied.items.first?.title == "Another take (2 of 4)",
              "\(name): the new variation's menu opens with Another take (2 of 4) (\(varied.items.first?.title ?? "none"))")
        shell.onCommand = { message in
          if message.json?["cmd"] as? String == "retakeVariation" { state.applySnapshot(json: variationReply(take: 1)) }
        }
        let retaken = commands(shell) { choose("Another take (2 of 4)", in: varied, name); settled() }
        shell.onCommand = nil
        check(isOneVariationCommand(retaken, "retakeVariation", sectionId: 3),
              "\(name): the retake went out for section 3 (\(retaken))")
        checkGenerateAfter("after a retake", take: 1)
        check(spanMenu(3)?.items.first?.title == "Another take (3 of 4)",
              "\(name): the next Another take reads 3 of 4 (\(spanMenu(3)?.items.first?.title ?? "none"))")
      } else {
        check(false, "\(name): the new variation's span answers menu(for:)")
      }
    } else {
      check(false, "\(name): the menu for the insert reply")
    }
    reload("doc-1", variationSnapshot())

    // 3. A real one-chord section (Chorus starts at chord 4, so Verse is chords 1-3 and Chorus the last chord alone): the
    // three kinds that need two chords are greyed with their reason and send nothing, even when their action is run; the
    // other three (New colour, Half time, Double time) each still send.
    let oneChord = variationSnapshot(variations: variationItems(blocked: [
      "ending": "needs two chords", "turnaround": "needs two chords", "secondHalf": "needs two chords"]),
                                     firstEventIndex: 3)
    reload("doc-1", oneChord)
    if let menu = spanMenu(2), let items = submenuItems(menu) {
      show("a one-chord section whose kinds are greyed", menu)
      check(state.snapshot.flatMap { SectionPresets.eventIds(ofSection: 2, in: $0) } == [4],
            "\(name): Chorus covers exactly one chord, chord 4")
      check(items.items.map(\.title) == ["Different ending (needs two chords)", "Turnaround (needs two chords)",
                                         "New second half (needs two chords)", "New colour", "Half time", "Double time"]
              && items.items.map(\.isEnabled) == [false, false, false, true, true, true],
            "\(name): the three kinds that need two chords are greyed with their reason (\(items.items.map(\.title)))")
      let disabled = commands(shell) {
        for label in labels.prefix(3) { choose("\(label) (needs two chords)", in: items, name) }
        settled()
      }
      check(disabled.isEmpty, "\(name): a greyed kind sends nothing, even when its action is run (\(disabled))")
      for (label, kind) in [("New colour", "colour"), ("Half time", "halfTime"), ("Double time", "doubleTime")] {
        let enabled = commands(shell) { choose(label, in: items, name); settled() }
        check(isOneVariationCommand(enabled, "insertVariation", kind: kind),
              "\(name): \(kind) is still sent beside the greyed ones (\(enabled))")
      }
    } else {
      check(false, "\(name): the submenu of the one-chord section")
    }
    // The longest reason fits its item's title.
    reload("doc-1", variationSnapshot(variations: variationItems(blocked: [
      "doubleTime": "a chord would be shorter than a quarter beat", "halfTime": "a chord would be longer than 64 beats",
      "colour": "no take fits"])))
    show("the longest reasons", spanMenu(2))

    // 4. A variation: Another take (2 of 6) first, then the bars line and the rest.
    let record = variationRecord()
    reload("doc-1", variationSnapshot(variation: record))
    guard let varied = spanMenu(2) else { return check(false, "\(name): the variation Chorus answers menu(for:)") }
    show("a variation (Chorus 2 after Verse)", varied)
    let variedTitles = varied.items.map { $0.isSeparatorItem ? "—" : $0.title }
    check(variedTitles == ["Another take (2 of 6)", "Chorus · bars 3–4", sharedNote, "—"] + chorusPresets + ["Variation of “Chorus”"]
            + sectionTail,
          "\(name): a variation's menu opens with Another take, then the bars line (\(variedTitles))")
    check(varied.items.first?.isEnabled == true, "\(name): Another take is enabled")
    state.keyTarget = .notes(trackId: 2)
    let retaken = commands(shell) { choose("Another take (2 of 6)", in: varied, name); settled() }
    check(isOneVariationCommand(retaken, "retakeVariation") && retaken.first?["kind"] == nil && state.keyTarget == .chords,
          "\(name): Another take sends one retakeVariation {2, doc-1} and aims the keys at the chords (\(retaken))")
    // The next take wraps in the title; a single take reads "1 of 1" and still sends.
    reload("doc-1", variationSnapshot(variation: variationRecord(take: 5, takeCount: 6, next: 1)))
    check(spanMenu(2)?.items.first?.title == "Another take (1 of 6)",
          "\(name): after the last take the item reads 1 of 6 (\(spanMenu(2)?.items.first?.title ?? "none"))")
    reload("doc-1", variationSnapshot(variation: variationRecord(kind: "colour", label: "New colour", takeCount: 1, next: 1)))
    if let single = spanMenu(2) {
      let sent = commands(shell) { choose("Another take (1 of 1)", in: single, name); settled() }
      check(single.items.first?.title == "Another take (1 of 1)" && single.items.first?.isEnabled == true
              && isOneVariationCommand(sent, "retakeVariation"),
            "\(name): a single take reads Another take (1 of 1) and still sends (\(single.items.first?.title ?? "none"), \(sent))")
    }
    // The submenu of a variation still names it and offers the six.
    reload("doc-1", variationSnapshot(variation: record))
    check(spanMenu(2).flatMap(submenuItems)?.items.count == 6,
          "\(name): a variation's own menu still has the six kinds")

    // 5. Half time and Double time have one take: no Another take, the bars line first, the same as a plain section.
    for (kind, label) in [("halfTime", "Half time"), ("doubleTime", "Double time")] {
      reload("doc-1", variationSnapshot(variation: variationRecord(kind: kind, label: label, takeCount: 1, next: nil)))
      let titles = tree(spanMenu(2)).first
      check(titles == barsLine, "\(name): a \(label) variation draws no Another take (\(titles ?? "none"))")
    }
    reload("doc-1", variationSnapshot(variation: variationRecord(kind: "halfTime", label: "Half time", takeCount: 1,
                                                                   next: nil, source: 77)))
    check(tree(spanMenu(2)).first == barsLine,
          "\(name): not even with the section it came from gone")

    // 6. Greyed Another take: the source gone, a kind that cannot apply to the source now; it sends nothing.
    for reason in ["the section it came from is gone", "needs two chords"] {
      reload("doc-1", variationSnapshot(variation: variationRecord(takeCount: 0, next: nil, reason: reason)))
      if let menu = spanMenu(2) {
        let sent = commands(shell) { choose("Another take (\(reason))", in: menu, name); settled() }
        check(menu.items.first?.title == "Another take (\(reason))" && menu.items.first?.isEnabled == false && sent.isEmpty,
              "\(name): Another take with \(reason) is greyed and sends nothing (\(menu.items.first?.title ?? "none"), \(sent))")
      } else {
        check(false, "\(name): the greyed variation's menu")
      }
    }

    // 7. Stale picks send nothing: built for doc-1 and chosen in doc-2 (which has a section 2 of its own); Chorus removed
    // in the same document; Chorus no longer a variation (a preset replaced it).
    reload("doc-1", variationSnapshot(variation: record))
    let removeChorus = json("snapshot-tracks.json") { object in
      object["sections"] = [(object["sections"] as! [[String: Any]])[0]]
    }
    let noLongerVaried = variationSnapshot()
    for staleCase in 0..<3 {
      let what = ["a menu built for doc-1 and chosen in doc-2", "Chorus removed in the same document",
                  "a load of another document"][staleCase]
      guard let built = spanMenu(2), let items = submenuItems(built) else {
        check(false, "\(name): the menu for the stale case (\(what))")
        continue
      }
      let sent = commands(shell) {
        switch staleCase {
        case 0: reload("doc-2", variationSnapshot(variation: record))
        case 1: state.applySnapshot(json: removeChorus)
        default:
          state.clipboardToken = "doc-2"
          state.applySnapshot(json: variationSnapshot(variation: record))
        }
        choose("Another take (2 of 6)", in: built, name)
        choose("Different ending", in: items, name)
        settled()
      }
      check(sent.isEmpty, "\(name): \(what): neither Another take nor a kind sends anything (\(sent))")
      reload("doc-1", variationSnapshot(variation: record))
    }
    // A retake chosen after a preset made the section plain sends nothing; an insert still goes (the section is there).
    if let built = spanMenu(2), let items = submenuItems(built) {
      let sent = commands(shell) {
        state.applySnapshot(json: noLongerVaried)
        choose("Another take (2 of 6)", in: built, name)
        settled()
      }
      check(sent.isEmpty, "\(name): Another take after a preset made the section plain sends nothing (\(sent))")
      let insert = commands(shell) { choose("Turnaround", in: items, name); settled() }
      check(isOneVariationCommand(insert, "insertVariation", kind: "turnaround"),
            "\(name): a kind picked from the same older menu still goes: the section is still there (\(insert))")
    }
    reload("doc-1", variationSnapshot(variation: record))
    // The control: a menu built before a re-render of the same document still sends when chosen.
    if let built = spanMenu(2) {
      reload("doc-1", variationSnapshot(variation: record))
      let sent = commands(shell) { choose("Another take (2 of 6)", in: built, name); settled() }
      check(isOneVariationCommand(sent, "retakeVariation"),
            "\(name): a menu built before a re-render of the same document still sends (\(sent))")
    }

    // 8. A refusal shows as lastError, with no notice of success: the stub answers the command with the engine's error.
    reload("doc-1", variationSnapshot())
    if let built = spanMenu(2), let items = submenuItems(built) {
      shell.onCommand = { message in
        guard message.json?["cmd"] as? String == "insertVariation" else { return }
        state.applyError(json: Data(#"{"schema":1,"error":"\"insertVariation\" refused: the document would hold more than 256 chords"}"#.utf8))
      }
      _ = commands(shell) { choose("Different ending", in: items, name); settled() }
      shell.onCommand = nil
      check(state.lastError?.contains("more than 256 chords") == true,
            "\(name): a refusal shows as the editor's error (\(state.lastError ?? "none"))")
      state.lastError = nil
    }

    // 9. Following hides both items (and the preset items, as before); stopping brings them back.
    reload("doc-1", variationSnapshot(variation: record))
    state.applyLinkState(json: Scenario.follower(self, status: "playing"))
    settled()
    let following = spanMenu(2)
    show("while following", following)
    let followingTitles = tree(following)
    check(!followingTitles.contains { $0.hasPrefix("Another take") || $0.hasPrefix("Variation of") },
          "\(name): following hides Another take and the submenu (\(followingTitles))")
    state.applyLinkState(json: freshLink())
    settled()
    check(tree(spanMenu(2)).first == "Another take (2 of 6)",
          "\(name): Another take is back when following stops")
    if let built = spanMenu(2) {
      state.applyLinkState(json: Scenario.follower(self, status: "playing"))
      let sent = commands(shell) { choose("Another take (2 of 6)", in: built, name); settled() }
      check(sent.isEmpty, "\(name): a menu built before following, chosen while following: nothing sent (\(sent))")
      state.applyLinkState(json: freshLink())
      settled()
    }

    // 10. An older snapshot (no variations members): the menu is today's, with no submenu and no Another take.
    reload("doc-1", variationSnapshot(older: true))
    let older = spanMenu(2)
    show("an older snapshot", older)
    check(tree(older) == [barsLine, "—"] + chorusPresets + sectionTail,
          "\(name): an older snapshot's menu has neither the submenu nor Another take (\(tree(older)))")

    // The editor with a variation section drawn, for the record.
    reload("doc-1", variationSnapshot(variation: record))
    let bounds = window.contentView?.bounds ?? .zero
    writePNG(host, to: out.appendingPathComponent("\(currentMode)-variation-chorus-\(Int(bounds.width))x\(Int(bounds.height)).png"))
    reload("doc-1", nil)
  }
}
