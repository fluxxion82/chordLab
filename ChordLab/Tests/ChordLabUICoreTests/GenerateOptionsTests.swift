import CoreGraphics
import XCTest
@testable import ChordLabUICore

/// The roll toolbar's Generate menu (UI/Core/GenerateOptions.swift, tracks design D14, D16, D22, plan Tasks 23 and 27;
/// generators design G10, G11, G12; generate takes design K1-K8): the ten bass and twelve lead patterns (keep a note
/// design K3), one entry each, the families a track's role offers, the tick and the takes read from the track's `generated` and `takes`,
/// "again", the refused takes, the Arpeggio submenu, the Add sevenths switch, the scope from the chord selection, the
/// `generateBass` and `generateLead` commands, availability, the Walking note about Loop, the menu model the view
/// renders and the click-time check.
///
/// The snapshot-tracks fixture: chords 1 (C), 2 (Am), 3 (F), 4 (G7) in strip order, chords [2, 3] selected, Loop on;
/// tracks Bass (1) and Lead (2), neither with a `generated` record or `takes` (patched in where a test needs them).
final class GenerateOptionsTests: XCTestCase {
  private typealias Patch = (inout [String: Any]) -> Void

  private func fixture(_ patch: Patch = { _ in }) throws -> Snapshot {
    try load("snapshot-tracks.json", patch)
  }

  private func load(_ name: String, _ patch: Patch = { _ in }) throws -> Snapshot {
    let url = try SnapshotTests.fixturesDirectory().appendingPathComponent(name)
    var object = try XCTUnwrap(try JSONSerialization.jsonObject(with: Data(contentsOf: url)) as? [String: Any])
    patch(&object)
    return try JSONDecoder().decode(Snapshot.self, from: JSONSerialization.data(withJSONObject: object))
  }

  /// The chord selection `ids` (anchor the last one), or none for an empty array.
  private func selecting(_ ids: [Int]) -> Patch {
    { object in
      object["selectedEventIds"] = ids
      object["selectedEventId"] = ids.last.map { $0 as Any } ?? NSNull()
    }
  }

  /// `change` applied to track `trackId`'s object.
  private func track(_ trackId: Int, _ change: @escaping Patch) -> Patch {
    { object in
      var tracks = object["tracks"] as! [[String: Any]]
      let i = tracks.firstIndex { ($0["id"] as? Int) == trackId }!
      change(&tracks[i])
      object["tracks"] = tracks
    }
  }

  /// Track `trackId`'s role set to `role` (the fixture's tracks: Bass 1, Lead 2).
  private func role(_ role: String, of trackId: Int) -> Patch {
    track(trackId) { $0["role"] = role }
  }

  /// Track `trackId`'s `generated` record, as the engine writes it while current: `family` `pattern`, take `take`
  /// (from 0) of `count`. The engine's counts (`takeCount`): bass Roots, Root pulse, Root-fifth, Octaves, Arpeggio and
  /// Root-fifth-seventh 8, Follow feel 4, Walking 12, Riff 64; lead Motif and Pentatonic riff 64; Keep a note 2 in
  /// both families; every other lead pattern 1. A test that gives a pattern another count (a lead Stepwise or Arpeggio down of 16 or 8, say) does so on
  /// purpose, to exercise how the menu shows the record's own count, and says so where it matters.
  private func record(_ family: String, _ pattern: String, take: Int, of count: Int, on trackId: Int) -> Patch {
    track(trackId) { $0["generated"] = ["family": family, "pattern": pattern, "take": take, "takeCount": count] }
  }

  /// Track `trackId`'s `takes`, as the engine writes them: family, then pattern wire name, then the last take (below
  /// the pattern's count; see `record` for the counts and for the tests that feed other values on purpose).
  private func taken(_ takes: [String: [String: Int]], on trackId: Int) -> Patch {
    track(trackId) { $0["takes"] = takes }
  }

  /// Track `trackId`'s `recent` list, newest first, as the engine writes it (generate takes design K15): each entry
  /// `(family, pattern, take, takeCount)`, the count the engine's (see `record`).
  private func recent(_ entries: [(String, String, Int, Int)], on trackId: Int) -> Patch {
    track(trackId) { track in
      track["recent"] = entries.map { ["family": $0.0, "pattern": $0.1, "take": $0.2, "takeCount": $0.3] }
    }
  }

  /// Track `trackId`'s `fill` as the engine writes it (fill design F10): `chords` empty chords and, when given, `as`
  /// `(family, pattern, take, takeCount)`. The fixture's own: Bass 1 `{chords 1}`, Lead 2 `{chords 2}`, no `as`.
  private func filling(_ chords: Int, as written: (String, String, Int, Int)? = nil, on trackId: Int) -> Patch {
    track(trackId) { track in
      var fill: [String: Any] = ["chords": chords]
      if let written {
        fill["as"] = ["family": written.0, "pattern": written.1, "take": written.2, "takeCount": written.3]
      }
      track["fill"] = fill
    }
  }

  /// Track `trackId` without `fill`: every chord holds a note of it, or it has none.
  private func noFill(on trackId: Int) -> Patch {
    track(trackId) { $0.removeValue(forKey: "fill") }
  }

  private func all(_ patches: Patch...) -> Patch {
    { object in for patch in patches { patch(&object) } }
  }

  private func both(_ a: @escaping Patch, _ b: @escaping Patch) -> Patch { all(a, b) }

  private func emptyProgression(_ object: inout [String: Any]) {
    object["events"] = [Any]()
    object["selectedEventIds"] = [Int]()
    object["selectedEventId"] = NSNull()
  }

  /// The menu of track `trackId` in `snapshot` with its role from the snapshot, `refused` the editor's refused takes
  /// of the track, `sevenths` the Add sevenths switch.
  private func menu(_ snapshot: Snapshot, trackId: Int, refused: [GeneratePattern: Int] = [:],
                    sevenths: Bool = false, lineage: String = "") throws -> GenerateMenu {
    let track = try XCTUnwrap(snapshot.track(id: trackId))
    return GenerateOptions.menu(snapshot, trackId: trackId, role: track.role, refused: refused, sevenths: sevenths,
                                lineage: lineage)
  }

  /// The click-time check for `entry` against `snapshot`, with `refused`, the switch and the lineage now.
  private func command(_ entry: GenerateEntry, in snapshot: Snapshot, refused: [GeneratePattern: Int] = [:],
                       sevenths: Bool = false, lineage: String = "") -> [String: Any]? {
    GenerateOptions.command(for: entry, in: snapshot, refused: refused, sevenths: sevenths, lineage: lineage)
  }

  /// The entry of `pattern` of `kind` in `entries`.
  private func entry(_ pattern: GeneratePattern, _ kind: GenerateEntry.Kind = .pattern, in entries: [GenerateEntry],
                     file: StaticString = #filePath, line: UInt = #line) throws -> GenerateEntry {
    try XCTUnwrap(entries.first { $0.pattern == pattern && $0.kind == kind }, "\(pattern) \(kind)",
                  file: file, line: line)
  }

  private func assertCommand(_ command: [String: Any], _ expected: [String: Any],
                             file: StaticString = #filePath, line: UInt = #line) {
    XCTAssertTrue(NSDictionary(dictionary: command).isEqual(to: expected), "\(command) != \(expected)",
                  file: file, line: line)
  }

  private func json(_ command: [String: Any]?) throws -> String {
    let command = try XCTUnwrap(command)
    let data = try JSONSerialization.data(withJSONObject: command, options: [.sortedKeys])
    return String(decoding: data, as: UTF8.self)
  }

  /// The ten bass patterns' titles, in menu order (generators design G10, keep a note design K3).
  private let bassPatternTitles = ["Roots", "Root pulse", "Keep a note", "Root–fifth", "Root–fifth–seventh", "Octaves",
                                   "Arpeggio", "Walking", "Follow feel", "Riff"]

  /// The titles of an unticked Bass menu's entries, flat, in menu order: one per pattern (generate takes design K1).
  private var bassTitles: [String] { bassPatternTitles }

  /// The titles of an unticked Lead menu's entries, flat, in menu order: one per pattern, the Arpeggio submenu's four
  /// with their full titles.
  private let leadTitles = ["Motif", "Pentatonic riff", "Held tone", "Keep a note", "Colour tone", "Guide tones",
                            "Arpeggio, up", "Arpeggio, down", "Arpeggio, up and down", "Arpeggio, broken", "Stepwise",
                            "Follow feel"]

  // MARK: - Patterns

  func testTheTenBassPatternsInMenuOrderWithTheirWireNamesAndTitles() {
    XCTAssertEqual(GenerateOptions.bassPatterns.map(\.rawValue),
                   ["roots", "rootPulse", "keepANote", "rootFifth", "rootFifthSeventh", "octaves", "arpeggio",
                    "walking", "followFeel", "riff"],
                   "the menu's order (G10, keep a note K3); the engine's bassPatternName strings (json_api.h)")
    XCTAssertEqual(GenerateOptions.bassPatterns.map(\.title), bassPatternTitles)
  }

  func testTheTwelveLeadPatternsInMenuOrderWithTheirWireNamesAndTitles() {
    XCTAssertEqual(GenerateOptions.leadPatterns.map(\.rawValue),
                   ["motif", "pentatonicRiff", "heldTone", "keepANote", "colourTone", "guideTones", "arpeggio",
                    "arpeggioDown", "arpeggioUpDown", "arpeggioBroken", "stepwise", "followFeel"],
                   "Motif first (the suggested starting point), the menu's order (G10); the engine's leadPatternName "
                     + "strings")
    XCTAssertEqual(GenerateOptions.leadPatterns.map(\.title),
                   ["Motif", "Pentatonic riff", "Held tone", "Keep a note", "Colour tone", "Guide tones",
                    "Arpeggio, up", "Arpeggio, down", "Arpeggio, up and down", "Arpeggio, broken", "Stepwise", "Follow feel"])
  }

  func testTheMenuListsHoldEveryPattern() {
    // The lists are written out (keep a note plan D19), so a pattern added to an enumeration could be left out of the
    // menu: each list holds every case, once.
    XCTAssertEqual(Set(GenerateOptions.bassPatterns), Set(BassPattern.allCases))
    XCTAssertEqual(GenerateOptions.bassPatterns.count, BassPattern.allCases.count, "none twice")
    XCTAssertEqual(Set(GenerateOptions.leadPatterns), Set(LeadPattern.allCases))
    XCTAssertEqual(GenerateOptions.leadPatterns.count, LeadPattern.allCases.count, "none twice")
    XCTAssertEqual(BassPattern.allCases.last, .keepANote, "declared last; the menu's order is the lists'")
    XCTAssertEqual(LeadPattern.allCases.last, .keepANote)
  }

  func testAPatternKnowsItsFamilyWireNameAndTitle() {
    XCTAssertEqual(GeneratePattern.bass(.walking).family, .bass)
    XCTAssertEqual(GeneratePattern.lead(.motif).family, .lead)
    XCTAssertEqual(GeneratePattern.lead(.followFeel).wireName, "followFeel")
    XCTAssertEqual(GeneratePattern.bass(.followFeel).wireName, "followFeel")
    XCTAssertNotEqual(GeneratePattern.lead(.followFeel), GeneratePattern.bass(.followFeel),
                      "the same wire name in two families is two patterns")
    XCTAssertEqual(GeneratePattern.lead(.guideTones).title, "Guide tones")
    XCTAssertEqual(GenerateFamily.lead.title, "Lead line")
    XCTAssertEqual(GenerateFamily.bass.title, "Bass line")
  }

  // MARK: - Families by role

  func testTheFamiliesATrackOffersByItsRole() {
    XCTAssertEqual(GenerateOptions.families(for: .bass), [.bass])
    XCTAssertEqual(GenerateOptions.families(for: .lead), [.lead])
    XCTAssertEqual(GenerateOptions.families(for: .other), [.lead, .bass], "both, lead first")
  }

  // MARK: - The tick and the takes, from the track (generate takes design K2-K8)

  func testALeadMenuFromTheEnginesStepwiseRecordTicksStepwise() throws {
    // snapshot-generated.json, written by the engine: track 2 (Lead) carries a current lead Stepwise record, take 0 of
    // 1, and takes {lead motif 3} (a take of 0 is never written, so Stepwise has none); track 1 (Bass) a current Riff
    // record, take 5 of 64, and takes {bass riff 5}; track 3 (Other) nothing.
    let snapshot = try load("snapshot-generated.json", selecting([]))
    let lead = try menu(snapshot, trackId: 2).groups[0]
    let stepwise = try entry(.lead(.stepwise), in: lead.entries)
    XCTAssertTrue(stepwise.isTicked)
    XCTAssertEqual(stepwise.title, "Stepwise", "one take: no number")
    XCTAssertEqual(stepwise.menuTitle, "Stepwise")
    XCTAssertEqual(stepwise.shownTake, 0)
    XCTAssertEqual(stepwise.takeCount, 1)
    XCTAssertEqual(stepwise.take, 1, "the ticked entry sends takes[stepwise] + 1 = 0 + 1 (the engine reduces 1 mod 1)")
    XCTAssertEqual(stepwise.accessibilityLabel, "Stepwise, wrote the current notes")
    XCTAssertEqual(lead.entries.filter { $0.isTicked && $0.kind == .pattern }, [stepwise], "one ticked pattern entry")
    XCTAssertEqual(lead.recent.filter(\.isTicked).map(\.title), ["Stepwise"],
                   "and the Recent takes item of the record's take (generate takes design K15)")
    let motif = try entry(.lead(.motif), in: lead.entries)
    XCTAssertFalse(motif.isTicked)
    XCTAssertEqual(motif.title, "Motif")
    XCTAssertEqual(motif.take, 3, "another pattern sends its last take")
    let again = try XCTUnwrap(lead.again)
    XCTAssertEqual(again.kind, .again)
    XCTAssertEqual(again.title, "Write Stepwise again", "one take: no number")
    XCTAssertEqual(again.take, 0, "again sends the record's take")
    XCTAssertFalse(again.isTicked)

    let bass = try menu(snapshot, trackId: 1).groups[0]
    let riff = try entry(.bass(.riff), in: bass.entries)
    XCTAssertTrue(riff.isTicked)
    XCTAssertEqual(riff.title, "Riff · take 6 of 64", "take 5 counted from 1")
    XCTAssertEqual(riff.take, 6, "takes[riff] 5 + 1")
    XCTAssertEqual(riff.accessibilityLabel, "Riff, take 6 of 64, wrote the current notes")
    XCTAssertEqual(bass.again?.title, "Write Riff take 6 again")
    XCTAssertEqual(bass.again?.take, 5)

    let other = try menu(snapshot, trackId: 3)
    XCTAssertTrue(other.groups.allSatisfy { $0.again == nil && !$0.entries.contains(where: \.isTicked) },
                  "track 3 has no current record: no tick, no again")
  }

  func testATickedEntryShowsItsRecordsTakeAndSendsTheNext() throws {
    let snapshot = try fixture(all(selecting([]), record("lead", "stepwise", take: 2, of: 16, on: 2),
                                   taken(["lead": ["stepwise": 2, "motif": 5]], on: 2)))
    let group = try menu(snapshot, trackId: 2).groups[0]
    let stepwise = try entry(.lead(.stepwise), in: group.entries)
    XCTAssertTrue(stepwise.isTicked)
    XCTAssertEqual(stepwise.title, "Stepwise · take 3 of 16", "shownTake 2 + 1 of the record's count")
    XCTAssertEqual(stepwise.menuTitle, "Stepwise · take 3 of 16")
    XCTAssertEqual(stepwise.accessibilityLabel, "Stepwise, take 3 of 16, wrote the current notes")
    XCTAssertEqual(stepwise.take, 3, "takes[stepwise] 2 + 1")
    let motif = try entry(.lead(.motif), in: group.entries)
    XCTAssertFalse(motif.isTicked)
    XCTAssertEqual(motif.title, "Motif", "only the ticked entry shows a take")
    XCTAssertEqual(motif.accessibilityLabel, "Motif")
    XCTAssertNil(motif.shownTake)
    XCTAssertEqual(motif.takeCount, 1)
    XCTAssertEqual(motif.take, 5, "another pattern sends its last take")
    XCTAssertEqual(try entry(.lead(.heldTone), in: group.entries).take, 0, "no take yet: 0")
    let again = try XCTUnwrap(group.again)
    XCTAssertEqual(again.title, "Write Stepwise take 3 again")
    XCTAssertEqual(again.menuTitle, "Write Stepwise take 3 again")
    XCTAssertEqual(again.accessibilityLabel, "Write Stepwise take 3 again")
    XCTAssertEqual(again.take, 2, "the record's take")
    XCTAssertEqual(again.shownTake, 2)
    XCTAssertEqual(again.takeCount, 16)
    XCTAssertEqual(try json(stepwise.command), #"{"cmd":"generateLead","pattern":"stepwise","trackId":2,"variation":3}"#)
    XCTAssertEqual(try json(again.command), #"{"cmd":"generateLead","pattern":"stepwise","trackId":2,"variation":2}"#)
  }

  func testAfterAnUndoTheTitleKeepsTheRecordsTakeAndTheTickedEntrySendsPastTheCursor() throws {
    // Takes 3 and 4 were written, then undone back to take 2's notes: `generated` is take 2 again, `takes` (live state,
    // not undone) still says 4. The title follows the record, the sent take the cursor (plan clarification 9).
    let snapshot = try fixture(all(selecting([]), record("lead", "stepwise", take: 2, of: 16, on: 2),
                                   taken(["lead": ["stepwise": 4]], on: 2)))
    let group = try menu(snapshot, trackId: 2).groups[0]
    let stepwise = try entry(.lead(.stepwise), in: group.entries)
    XCTAssertEqual(stepwise.title, "Stepwise · take 3 of 16", "from shownTake 2, never from the sent take")
    XCTAssertEqual(stepwise.take, 5, "takes[stepwise] 4 + 1")
    XCTAssertEqual(group.again?.take, 2)
    XCTAssertEqual(group.again?.title, "Write Stepwise take 3 again")
  }

  func testTheLastTakeSendsOnePastTheCountForTheEngineToWrap() throws {
    let snapshot = try fixture(all(selecting([]), record("bass", "riff", take: 63, of: 64, on: 1),
                                   taken(["bass": ["riff": 63]], on: 1)))
    let riff = try entry(.bass(.riff), in: try menu(snapshot, trackId: 1).groups[0].entries)
    XCTAssertEqual(riff.title, "Riff · take 64 of 64")
    XCTAssertEqual(riff.take, 64, "63 + 1, not wrapped: the engine reduces 64 mod 64 to 0")
    XCTAssertEqual(riff.command["variation"] as? Int, 64)
  }

  func testARefusedTakeIsSentPlusOneTickedOrNot() throws {
    // Riff ticked at take 3 (cursor 3); the engine refused take 9 of Riff: the ticked entry sends 10, not 4.
    let riffTicked = try fixture(all(selecting([]), record("bass", "riff", take: 3, of: 64, on: 1),
                                     taken(["bass": ["riff": 3]], on: 1)))
    let ticked = try entry(.bass(.riff), in: try menu(riffTicked, trackId: 1, refused: [.bass(.riff): 9])
      .groups[0].entries)
    XCTAssertTrue(ticked.isTicked)
    XCTAssertEqual(ticked.take, 10, "refused 9 + 1")
    XCTAssertEqual(ticked.title, "Riff · take 4 of 64", "the title still shows the record's take")
    XCTAssertEqual(try entry(.bass(.riff), .again, in: try menu(riffTicked, trackId: 1, refused: [.bass(.riff): 9])
      .groups[0].entries).take, 3, "again still sends the record's take")
    // Motif ticked on an Other track; the engine refused Riff's take 0: the unticked Riff entry sends 1, not 0.
    let motifTicked = try fixture(all(selecting([]), role("other", of: 2),
                                      record("lead", "motif", take: 4, of: 64, on: 2),
                                      taken(["lead": ["motif": 4]], on: 2)))
    let entries = try menu(motifTicked, trackId: 2, refused: [.bass(.riff): 0]).groups[0].entries
    let riff = try entry(.bass(.riff), in: entries)
    XCTAssertFalse(riff.isTicked)
    XCTAssertEqual(riff.take, 1, "refused 0 + 1")
    XCTAssertEqual(try entry(.lead(.motif), in: entries).take, 5, "another pattern's refusal leaves Motif at 4 + 1")
    XCTAssertEqual(try entry(.bass(.roots), in: entries).take, 0)
  }

  func testEachPatternReadsItsOwnTakeFromTheTrack() throws {
    // An Other track offers both families; Follow feel is two patterns, one per family, each with its own take. The
    // lead Follow feel's 2 is not a valid take of a one-take pattern: fed on purpose, the menu sends whatever the
    // track stores.
    let snapshot = try fixture(all(selecting([]), role("other", of: 2),
                                   taken(["lead": ["motif": 3, "pentatonicRiff": 10, "followFeel": 2],
                                          "bass": ["riff": 7, "followFeel": 1, "walking": 10]], on: 2)))
    let group = try menu(snapshot, trackId: 2).groups[0]
    XCTAssertNil(group.again, "takes without a record: no again")
    let expected: [(GeneratePattern, Int)] = [(.lead(.motif), 3), (.lead(.pentatonicRiff), 10), (.lead(.followFeel), 2),
                                              (.lead(.stepwise), 0), (.bass(.riff), 7), (.bass(.followFeel), 1),
                                              (.bass(.walking), 10), (.bass(.roots), 0)]
    for (pattern, take) in expected {
      let entry = try entry(pattern, in: group.entries)
      XCTAssertEqual(entry.take, take, "\(pattern)")
      XCTAssertFalse(entry.isTicked, "\(pattern)")
      XCTAssertEqual(entry.title, pattern.title, "an unticked entry shows no take")
    }
  }

  func testARefusedTakeOfOneFamilysFollowFeelLeavesTheOthersAlone() throws {
    // An Other track offers both Follow feels, two patterns with the same wire name; only the bass one was refused.
    let snapshot = try fixture(all(selecting([]), role("other", of: 2)))
    let entries = try menu(snapshot, trackId: 2, refused: [.bass(.followFeel): 4]).groups[0].entries
    XCTAssertEqual(try entry(.lead(.followFeel), in: entries).take, 0, "the lead Follow feel: nothing refused, no take")
    XCTAssertEqual(try entry(.bass(.followFeel), in: entries).take, 5, "the bass Follow feel: refused 4 + 1")
  }

  func testTheTickAndAgainAreInBothGroupsEachOverItsOwnScope() throws {
    // Chords 2 and 3 selected: the selection's group, then every chord's (generate takes design K4).
    let snapshot = try fixture(all(record("lead", "stepwise", take: 2, of: 16, on: 2),
                                   taken(["lead": ["stepwise": 2]], on: 2)))
    let groups = try menu(snapshot, trackId: 2).groups
    XCTAssertEqual(groups.count, 2)
    for (group, scope) in zip(groups, [GenerateScope.chords([2, 3]), .everyChord]) {
      let ticked = group.entries.filter(\.isTicked)
      XCTAssertEqual(ticked.map(\.pattern), [.lead(.stepwise)], group.title)
      XCTAssertEqual(ticked.first?.scope, scope, group.title)
      XCTAssertEqual(ticked.first?.take, 3, group.title)
      let again = try XCTUnwrap(group.again, group.title)
      XCTAssertEqual(again.scope, scope, "\(group.title): again over its own group's chords")
      XCTAssertEqual(Array(group.entries.suffix(2)), [again, try XCTUnwrap(group.previous)],
                     "\(group.title): again, then Back to, end the group (no recent takes)")
    }
    XCTAssertEqual(try json(groups[0].again?.command),
                   #"{"cmd":"generateLead","pattern":"stepwise","scope":[2,3],"trackId":2,"variation":2}"#)
    XCTAssertEqual(try json(groups[1].again?.command),
                   #"{"cmd":"generateLead","pattern":"stepwise","trackId":2,"variation":2}"#)
  }

  func testOnAnOtherTrackAgainIsTheGroupsLastItemNotInsideAFamily() throws {
    let recorded = all(role("other", of: 2), record("lead", "stepwise", take: 2, of: 16, on: 2),
                       taken(["lead": ["stepwise": 2]], on: 2))
    for snapshot in [try fixture(recorded), try fixture(both(selecting([]), recorded))] {
      let menu = try menu(snapshot, trackId: 2)
      XCTAssertTrue(menu.nestsFamilies)
      for group in menu.groups {
        let again = try XCTUnwrap(group.again, group.title)
        XCTAssertEqual(again.title, "Write Stepwise take 3 again")
        XCTAssertFalse(group.sections.contains { $0.entries.contains { $0.kind == .again } },
                       "\(group.title): again sits in no Lead line or Bass line submenu")
        XCTAssertEqual(Array(group.entries.suffix(2)), [again, try XCTUnwrap(group.previous)], group.title)
        XCTAssertFalse(group.sections.contains { $0.entries.contains { $0.kind == .previous } },
                       "\(group.title): Back to sits in no Lead line or Bass line submenu either")
        XCTAssertEqual(group.sections.map(\.isTicked), [true, false],
                       "\(group.title): the Lead line submenu holds the tick")
      }
    }
  }

  func testATickedArpeggioTicksItsSubmenu() throws {
    // One take (today's count for every arpeggio): the direction alone.
    let one = try fixture(all(selecting([]), record("lead", "arpeggioDown", take: 0, of: 1, on: 2)))
    let oneGroup = try menu(one, trackId: 2).groups[0]
    let section = oneGroup.sections[0]
    guard case .submenu(let title, let arpeggios) = section.items[6] else {
      return XCTFail("the Arpeggio submenu is the seventh item")
    }
    XCTAssertEqual(title, "Arpeggio")
    XCTAssertTrue(section.items[6].isTicked, "the submenu holding the ticked entry is ticked")
    // An arpeggio's title holds a comma, so "again" closes it with one; one take: no number.
    XCTAssertEqual(oneGroup.again?.title, "Write Arpeggio, down, again")
    XCTAssertEqual(oneGroup.again?.accessibilityLabel, "Write Arpeggio, down, again", "again reads its menu title")
    let down = try entry(.lead(.arpeggioDown), in: arpeggios)
    XCTAssertTrue(down.isTicked)
    XCTAssertEqual(down.menuTitle, "Down")
    XCTAssertEqual(down.title, "Arpeggio, down")
    XCTAssertEqual(down.accessibilityLabel, "Down, wrote the current notes")
    XCTAssertEqual(arpeggios.filter(\.isTicked), [down])
    // Eight takes (patched, as steps 3 and 4 will give them): take 2 shows as take 3 of 8.
    let eight = try fixture(all(selecting([]), record("lead", "arpeggioDown", take: 2, of: 8, on: 2),
                                taken(["lead": ["arpeggioDown": 2]], on: 2)))
    let group = try menu(eight, trackId: 2).groups[0]
    let downEight = try entry(.lead(.arpeggioDown), in: group.entries)
    XCTAssertEqual(downEight.menuTitle, "Down · take 3 of 8")
    XCTAssertEqual(downEight.title, "Arpeggio, down · take 3 of 8")
    XCTAssertEqual(downEight.accessibilityLabel, "Down, take 3 of 8, wrote the current notes")
    XCTAssertEqual(downEight.take, 3)
    XCTAssertEqual(group.again?.title, "Write Arpeggio, down, take 3 again")
    XCTAssertEqual(group.again?.menuTitle, "Write Arpeggio, down, take 3 again")
    // No arpeggio ticked: the submenu is not.
    let unticked = try menu(try fixture(selecting([])), trackId: 2).groups[0].sections[0].items[6]
    guard case .submenu = unticked else { return XCTFail("the Arpeggio submenu") }
    XCTAssertFalse(unticked.isTicked)
  }

  func testABassRecordOnAnOtherTrackTicksTheBassLineSection() throws {
    let snapshot = try fixture(all(role("other", of: 2), record("bass", "riff", take: 1, of: 64, on: 2),
                                   taken(["bass": ["riff": 1]], on: 2)))
    for group in try menu(snapshot, trackId: 2).groups {
      XCTAssertEqual(group.sections.map(\.family), [.lead, .bass])
      XCTAssertEqual(group.sections.map(\.isTicked), [false, true], "\(group.title): the Bass line submenu is ticked")
      XCTAssertEqual(group.entries.filter(\.isTicked).map(\.title), ["Riff · take 2 of 64"], group.title)
      XCTAssertEqual(group.again?.title, "Write Riff take 2 again", group.title)
    }
  }

  func testABassRecordOnALeadTrackShowsNoTickAndNoAgain() throws {
    // Track 2 was Other when Riff wrote its notes, then became Lead: its role no longer offers the bass family.
    let snapshot = try fixture(all(record("bass", "riff", take: 1, of: 64, on: 2), taken(["bass": ["riff": 1]], on: 2)))
    let menu = try menu(snapshot, trackId: 2)
    XCTAssertEqual(menu.families, [.lead])
    for group in menu.groups {
      XCTAssertFalse(group.entries.contains(where: \.isTicked), group.title)
      XCTAssertNil(group.again, group.title)
      XCTAssertFalse(group.sections.contains(where: \.isTicked), group.title)
    }
  }

  func testWithoutARecordNothingIsTickedAndThereIsNoAgain() throws {
    for roleName in ["bass", "lead", "other"] {
      for snapshot in [try fixture(role(roleName, of: 2)),
                       try fixture(both(role(roleName, of: 2), taken(["lead": ["motif": 9], "bass": ["riff": 9]], on: 2)))] {
        for group in try menu(snapshot, trackId: 2).groups {
          XCTAssertFalse(group.entries.contains(where: \.isTicked), "\(roleName) \(group.title)")
          XCTAssertTrue(group.entries.allSatisfy { $0.kind == .pattern && $0.shownTake == nil && $0.takeCount == 1 },
                        "\(roleName) \(group.title)")
          XCTAssertNil(group.again, "\(roleName) \(group.title)")
        }
      }
    }
  }

  func testNoEntrySaysNextTake() throws {
    let recorded = all(record("lead", "motif", take: 5, of: 64, on: 2), taken(["lead": ["motif": 5]], on: 2))
    for roleName in ["bass", "lead", "other"] {
      for snapshot in [try fixture(role(roleName, of: 2)), try fixture(both(role(roleName, of: 2), recorded))] {
        for entry in try menu(snapshot, trackId: 2).groups.flatMap(\.entries) {
          for text in [entry.title, entry.menuTitle, entry.accessibilityLabel] {
            XCTAssertFalse(text.lowercased().contains("next take"), text)
          }
        }
      }
    }
  }

  func testAnArpeggioEntrysMenuTitleIsItsDirection() throws {
    let entries = try menu(try fixture(selecting([])), trackId: 2).groups[0].entries
    let arpeggios: [LeadPattern] = [.arpeggio, .arpeggioDown, .arpeggioUpDown, .arpeggioBroken]
    XCTAssertEqual(try arpeggios.map { try entry(.lead($0), in: entries).menuTitle },
                   ["Up", "Down", "Up and down", "Broken"])
    XCTAssertEqual(try arpeggios.map { try entry(.lead($0), in: entries).title },
                   ["Arpeggio, up", "Arpeggio, down", "Arpeggio, up and down", "Arpeggio, broken"])
    let bass = try menu(try fixture(selecting([])), trackId: 1).groups[0].entries
    XCTAssertEqual(try entry(.bass(.arpeggio), in: bass).menuTitle, "Arpeggio",
                   "the bass Arpeggio is one top-level entry")
    for entry in entries + bass where entry.pattern != .lead(.arpeggio) && entry.pattern != .lead(.arpeggioDown)
      && entry.pattern != .lead(.arpeggioUpDown) && entry.pattern != .lead(.arpeggioBroken) {
      XCTAssertEqual(entry.menuTitle, entry.title, "a top-level entry shows its title")
    }
  }

  // MARK: - Back to the previous take (generate takes design K14)

  func testBackToTheTakeBeforeTheRecordsOne() throws {
    // Riff wrote take 11 (shown as take 12 of 64): "Back to Riff take 11" writes wire take 10.
    let snapshot = try fixture(all(selecting([]), record("bass", "riff", take: 11, of: 64, on: 1),
                                   taken(["bass": ["riff": 11]], on: 1)))
    let group = try menu(snapshot, trackId: 1).groups[0]
    let back = try XCTUnwrap(group.entries.first { $0.title == "Back to Riff take 11" },
                             "\(group.entries.map(\.title))")
    XCTAssertEqual(back.command["variation"] as? Int, 10)
  }

  func testBackToIsAButtonEntryTitledAndSentFromTheRecord() throws {
    let snapshot = try fixture(all(selecting([]), record("bass", "riff", take: 11, of: 64, on: 1),
                                   taken(["bass": ["riff": 11]], on: 1)))
    let group = try menu(snapshot, trackId: 1).groups[0]
    let back = try XCTUnwrap(group.previous)
    XCTAssertEqual(back.kind, .previous)
    XCTAssertEqual(back.pattern, .bass(.riff))
    XCTAssertEqual(back.take, 10)
    XCTAssertEqual(back.shownTake, 10)
    XCTAssertEqual(back.takeCount, 64, "the record's count")
    XCTAssertFalse(back.isTicked)
    XCTAssertEqual(back.title, "Back to Riff take 11")
    XCTAssertEqual(back.menuTitle, "Back to Riff take 11")
    XCTAssertEqual(back.accessibilityLabel, "Back to Riff take 11")
    XCTAssertEqual(try json(back.command), #"{"cmd":"generateBass","pattern":"riff","trackId":1,"variation":10}"#)
    XCTAssertEqual(group.entries, group.sections.flatMap(\.entries) + [try XCTUnwrap(group.again), back],
                   "sections, again, then Back to (no recent takes here)")
  }

  func testBackToBeforeTakeOneIsTheLastTake() throws {
    let snapshot = try fixture(all(selecting([]), record("bass", "riff", take: 0, of: 64, on: 1)))
    let back = try XCTUnwrap(try menu(snapshot, trackId: 1).groups[0].previous)
    XCTAssertEqual(back.title, "Back to Riff take 64")
    XCTAssertEqual(back.take, 63, "the one place the editor wraps (K14)")
    XCTAssertEqual(back.command["variation"] as? Int, 63)
    let roots = try fixture(all(selecting([]), record("bass", "roots", take: 0, of: 8, on: 1)))
    XCTAssertEqual(try menu(roots, trackId: 1).groups[0].previous?.title, "Back to Roots take 8")
    XCTAssertEqual(try menu(roots, trackId: 1).groups[0].previous?.take, 7)
    let two = try fixture(all(selecting([]), record("lead", "stepwise", take: 1, of: 2, on: 2)))
    XCTAssertEqual(try menu(two, trackId: 2).groups[0].previous?.take, 0, "two takes: 1 - 1 does not wrap")
  }

  func testNoBackToWithoutARecordWithOneTakeOrForAFamilyTheRoleDoesNotOffer() throws {
    for snapshot in [try fixture(), try fixture(taken(["bass": ["riff": 11]], on: 1))] {
      XCTAssertTrue(try menu(snapshot, trackId: 1).groups.allSatisfy { $0.previous == nil }, "no record")
    }
    let stepwise = try fixture(record("lead", "stepwise", take: 0, of: 1, on: 2))
    for group in try menu(stepwise, trackId: 2).groups {
      XCTAssertNotNil(group.again, group.title)
      XCTAssertNil(group.previous, "\(group.title): a one-take record has no take before it")
      XCTAssertFalse(group.entries.contains { $0.kind == .previous }, group.title)
    }
    // A bass record on a track made Lead since: no "again", no "Back to".
    let riffOnLead = try fixture(record("bass", "riff", take: 11, of: 64, on: 2))
    XCTAssertTrue(try menu(riffOnLead, trackId: 2).groups.allSatisfy { $0.previous == nil && $0.again == nil })
    let riffOnOther = try fixture(both(role("other", of: 2), record("bass", "riff", take: 11, of: 64, on: 2)))
    XCTAssertTrue(try menu(riffOnOther, trackId: 2).groups.allSatisfy { $0.previous != nil },
                  "an Other track offers the bass family")
  }

  func testBackToIsInBothGroupsEachOverItsOwnChords() throws {
    let snapshot = try fixture(record("lead", "motif", take: 5, of: 64, on: 2))
    let groups = try menu(snapshot, trackId: 2).groups
    XCTAssertEqual(groups.count, 2)
    XCTAssertEqual(groups.map { $0.previous?.scope }, [.chords([2, 3]), .everyChord])
    XCTAssertEqual(groups.map { $0.previous?.title }, ["Back to Motif take 5", "Back to Motif take 5"])
    XCTAssertEqual(try json(groups[0].previous?.command),
                   #"{"cmd":"generateLead","pattern":"motif","scope":[2,3],"trackId":2,"variation":4}"#)
    XCTAssertEqual(try json(groups[1].previous?.command),
                   #"{"cmd":"generateLead","pattern":"motif","trackId":2,"variation":4}"#)
  }

  func testBackToALeadArpeggioClosesItsTitleWithAComma() throws {
    let snapshot = try fixture(all(selecting([]), record("lead", "arpeggioDown", take: 3, of: 8, on: 2)))
    let back = try XCTUnwrap(try menu(snapshot, trackId: 2).groups[0].previous)
    XCTAssertEqual(back.title, "Back to Arpeggio, down, take 3", "as again names it")
    XCTAssertEqual(back.menuTitle, "Back to Arpeggio, down, take 3", "not the direction: Back to sits in no submenu")
    XCTAssertEqual(back.take, 2)
  }

  func testARefusedTakeOfThePatternLeavesBackToAndRecentItemsAlone() throws {
    // K10 of the plan: Back to and a Recent item send their own take, never a refused take + 1.
    let snapshot = try fixture(all(selecting([]), record("bass", "riff", take: 11, of: 64, on: 1),
                                   taken(["bass": ["riff": 11]], on: 1),
                                   recent([("bass", "riff", 11, 64), ("bass", "riff", 3, 64)], on: 1)))
    let refused: [GeneratePattern: Int] = [.bass(.riff): 20]
    let group = try menu(snapshot, trackId: 1, refused: refused).groups[0]
    XCTAssertEqual(try entry(.bass(.riff), in: group.entries).take, 21, "the pattern entry: refused 20 + 1")
    XCTAssertEqual(group.previous?.take, 10)
    XCTAssertEqual(group.recent.map(\.take), [11, 3])
    XCTAssertEqual(group.previous, try menu(snapshot, trackId: 1).groups[0].previous, "the same entry as unrefused")
    XCTAssertEqual(group.recent, try menu(snapshot, trackId: 1).groups[0].recent)
    for entry in [try XCTUnwrap(group.previous)] + group.recent {
      XCTAssertNotNil(command(entry, in: snapshot, refused: refused), entry.title)
      XCTAssertEqual(entry.command["variation"] as? Int, entry.take, entry.title)
    }
  }

  func testAfterAnUndoBackToAndRecentFollowTheRecordAndTheListNotTheCursor() throws {
    // Riff 0, Riff 1, then undo: the record is take 0 again, `takes` (live) says 1, the list (live) [1, 0].
    let snapshot = try fixture(all(selecting([]), record("bass", "riff", take: 0, of: 64, on: 1),
                                   taken(["bass": ["riff": 1]], on: 1),
                                   recent([("bass", "riff", 1, 64), ("bass", "riff", 0, 64)], on: 1)))
    let group = try menu(snapshot, trackId: 1).groups[0]
    XCTAssertEqual(group.previous?.take, 63, "from the record's take 0, not from the cursor")
    XCTAssertEqual(group.previous?.title, "Back to Riff take 64")
    XCTAssertEqual(group.recent.map(\.title), ["Riff · take 2", "Riff · take 1"])
    XCTAssertEqual(group.recent.map(\.isTicked), [false, true], "the second item names the record's take")
    XCTAssertEqual(group.again?.take, 0)
    let riff = try entry(.bass(.riff), in: group.entries)
    XCTAssertTrue(riff.isTicked)
    XCTAssertEqual(riff.take, 2, "the cursor 1 + 1")
    XCTAssertEqual(group.entries,
                   group.sections.flatMap(\.entries) + [try XCTUnwrap(group.again), try XCTUnwrap(group.previous)]
                     + group.recent,
                   "sections, again, Back to, then the recent takes")
  }

  // MARK: - Recent takes (generate takes design K15)

  func testRecentTakesInListOrderTitledWithTheirTakes() throws {
    let snapshot = try fixture(all(selecting([]),
                                   recent([("bass", "riff", 11, 64), ("bass", "walking", 2, 12),
                                           ("bass", "roots", 0, 8), ("bass", "riff", 3, 64)], on: 1)))
    let group = try menu(snapshot, trackId: 1).groups[0]
    XCTAssertEqual(group.recent.map(\.title),
                   ["Riff · take 12", "Walking · take 3", "Roots · take 1", "Riff · take 4"],
                   "newest first, counting from 1, no \"of\"")
    XCTAssertEqual(group.recent.map(\.menuTitle), group.recent.map(\.title))
    XCTAssertEqual(group.recent.map(\.accessibilityLabel), group.recent.map(\.title), "none ticked")
    XCTAssertEqual(group.recent.map(\.take), [11, 2, 0, 3], "each sends exactly its take")
    XCTAssertEqual(group.recent.map(\.shownTake), [11, 2, 0, 3])
    XCTAssertEqual(group.recent.map(\.takeCount), [64, 12, 8, 64], "the entry's own count")
    XCTAssertTrue(group.recent.allSatisfy { $0.kind == .recent && !$0.isTicked && $0.scope == .everyChord })
    XCTAssertEqual(try group.recent.map { try json($0.command) }, [
      #"{"cmd":"generateBass","pattern":"riff","trackId":1,"variation":11}"#,
      #"{"cmd":"generateBass","pattern":"walking","trackId":1,"variation":2}"#,
      #"{"cmd":"generateBass","pattern":"roots","trackId":1,"variation":0}"#,
      #"{"cmd":"generateBass","pattern":"riff","trackId":1,"variation":3}"#,
    ])
    XCTAssertNil(group.again, "no record")
    XCTAssertNil(group.previous)
    XCTAssertEqual(group.entries, group.sections.flatMap(\.entries) + group.recent, "the recent takes end the group")
  }

  func testAOneTakePatternInRecentShowsNoNumberAndALeadArpeggioItsFullTitle() throws {
    let snapshot = try fixture(all(selecting([]),
                                   recent([("lead", "stepwise", 0, 1), ("lead", "arpeggioDown", 2, 8),
                                           ("lead", "heldTone", 0, 1), ("lead", "motif", 9, 64)], on: 2)))
    let recentTakes = try menu(snapshot, trackId: 2).groups[0].recent
    XCTAssertEqual(recentTakes.map(\.title), ["Stepwise", "Arpeggio, down · take 3", "Held tone", "Motif · take 10"])
    XCTAssertEqual(recentTakes.map(\.menuTitle), recentTakes.map(\.title), "Recent sits in no Arpeggio submenu")
  }

  func testTheRecentItemOfTheRecordsPatternAndTakeIsTicked() throws {
    let snapshot = try fixture(all(selecting([]), record("bass", "riff", take: 3, of: 64, on: 1),
                                   taken(["bass": ["riff": 3, "walking": 3]], on: 1),
                                   recent([("bass", "riff", 3, 64), ("bass", "riff", 4, 64),
                                           ("bass", "walking", 3, 12)], on: 1)))
    let group = try menu(snapshot, trackId: 1).groups[0]
    XCTAssertEqual(group.recent.map(\.isTicked), [true, false, false],
                   "Riff take 3 only: not Riff at another take, not another pattern at take 3")
    XCTAssertEqual(group.recent.map(\.accessibilityLabel),
                   ["Riff · take 4, wrote the current notes", "Riff · take 5", "Walking · take 4"])
    XCTAssertEqual(group.recent.map(\.title), ["Riff · take 4", "Riff · take 5", "Walking · take 4"],
                   "the tick is not in the title")
    XCTAssertEqual(group.recent[0].take, 3, "the ticked item rewrites its own take (unlike the ticked entry)")
    XCTAssertEqual(try entry(.bass(.riff), in: group.entries).take, 4)
    // A one-take record ticks its item too.
    let stepwise = try fixture(all(selecting([]), record("lead", "stepwise", take: 0, of: 1, on: 2),
                                   recent([("lead", "stepwise", 0, 1)], on: 2)))
    let item = try XCTUnwrap(try menu(stepwise, trackId: 2).groups[0].recent.first)
    XCTAssertTrue(item.isTicked)
    XCTAssertEqual(item.accessibilityLabel, "Stepwise, wrote the current notes")
  }

  func testRecentTakesOfAFamilyTheRoleDoesNotOfferAreLeftOut() throws {
    let list: [(String, String, Int, Int)] = [("lead", "motif", 4, 64), ("bass", "riff", 11, 64),
                                              ("lead", "followFeel", 0, 1), ("bass", "followFeel", 2, 4),
                                              ("bass", "walking", 1, 12)]
    let bassTitles = ["Riff · take 12", "Follow feel · take 3", "Walking · take 2"]
    let leadTitles = ["Motif · take 5", "Follow feel"]
    let onBass = try fixture(all(selecting([]), recent(list, on: 1)))
    XCTAssertEqual(try menu(onBass, trackId: 1).groups[0].recent.map(\.title), bassTitles)
    let onLead = try fixture(all(selecting([]), recent(list, on: 2)))
    XCTAssertEqual(try menu(onLead, trackId: 2).groups[0].recent.map(\.title), leadTitles)
    let onOther = try fixture(all(role("other", of: 2), recent(list, on: 2)))
    for group in try menu(onOther, trackId: 2).groups {
      XCTAssertEqual(group.recent.map(\.title),
                     ["Motif · take 5", "Riff · take 12", "Follow feel", "Follow feel · take 3", "Walking · take 2"],
                     "\(group.title): both families, in the list's order")
      XCTAssertEqual(group.recent.map(\.family), [.lead, .bass, .lead, .bass, .bass], group.title)
      XCTAssertFalse(group.sections.contains { $0.entries.contains { $0.kind == .recent } },
                     "\(group.title): Recent takes sit in no Lead line or Bass line submenu")
    }
  }

  func testAnEmptyOrFullyLeftOutListGivesNoRecentTakes() throws {
    XCTAssertTrue(try menu(try fixture(), trackId: 1).groups.allSatisfy { $0.recent.isEmpty }, "no member")
    XCTAssertTrue(try menu(try fixture(recent([], on: 1)), trackId: 1).groups.allSatisfy { $0.recent.isEmpty })
    let leadOnly = try fixture(recent([("lead", "motif", 4, 64), ("lead", "stepwise", 0, 1)], on: 1))
    XCTAssertTrue(try menu(leadOnly, trackId: 1).groups.allSatisfy { $0.recent.isEmpty }, "lead takes on a Bass track")
    let unknown = try fixture(recent([("bass", "futurePattern", 1, 4), ("drums", "riff", 1, 64)], on: 1))
    XCTAssertTrue(try menu(unknown, trackId: 1).groups.allSatisfy { $0.recent.isEmpty }, "unknown names")
  }

  func testUnknownNamesInTheListAreDroppedAndTheRestKept() throws {
    let snapshot = try fixture(all(selecting([]),
                                   recent([("bass", "futurePattern", 1, 4), ("bass", "riff", 2, 64),
                                           ("drums", "riff", 1, 64), ("bass", "motif", 0, 64),
                                           ("bass", "roots", 1, 8)], on: 1)))
    XCTAssertEqual(try menu(snapshot, trackId: 1).groups[0].recent.map(\.title), ["Riff · take 3", "Roots · take 2"])
  }

  func testRecentTakesAreInBothGroupsEachOverItsOwnChords() throws {
    let snapshot = try fixture(recent([("bass", "riff", 11, 64), ("bass", "roots", 0, 8)], on: 1))
    let groups = try menu(snapshot, trackId: 1).groups
    XCTAssertEqual(groups.count, 2)
    for (group, scope) in zip(groups, [GenerateScope.chords([2, 3]), .everyChord]) {
      XCTAssertEqual(group.recent.map(\.title), ["Riff · take 12", "Roots · take 1"], group.title)
      XCTAssertTrue(group.recent.allSatisfy { $0.scope == scope }, group.title)
    }
    XCTAssertEqual(try json(groups[0].recent[0].command),
                   #"{"cmd":"generateBass","pattern":"riff","scope":[2,3],"trackId":1,"variation":11}"#)
    XCTAssertEqual(try json(groups[1].recent[0].command),
                   #"{"cmd":"generateBass","pattern":"riff","trackId":1,"variation":11}"#)
    let on = try menu(snapshot, trackId: 1, sevenths: true).groups[1].recent[1]
    XCTAssertEqual(try json(on.command),
                   #"{"cmd":"generateBass","pattern":"roots","sevenths":true,"trackId":1,"variation":0}"#)
  }

  func testTheEnginesFixtureGivesBackToAndRecentTakes() throws {
    // snapshot-generated.json: track 1 (Bass) Riff take 5 of 64 current, recent [riff 5, roots 0]; track 2 (Lead)
    // Stepwise take 0 of 1 current, recent [stepwise 0, motif 3]; track 3 (Other) no record, recent [lead arpeggio 0].
    let snapshot = try load("snapshot-generated.json", selecting([]))
    let bass = try menu(snapshot, trackId: 1).groups[0]
    XCTAssertEqual(bass.previous?.title, "Back to Riff take 5")
    XCTAssertEqual(bass.previous?.take, 4)
    XCTAssertEqual(bass.recent.map(\.title), ["Riff · take 6", "Roots · take 1"])
    XCTAssertEqual(bass.recent.map(\.isTicked), [true, false])
    let lead = try menu(snapshot, trackId: 2).groups[0]
    XCTAssertNil(lead.previous, "a one-take record")
    XCTAssertEqual(lead.recent.map(\.title), ["Stepwise", "Motif · take 4"])
    XCTAssertEqual(lead.recent.map(\.isTicked), [true, false])
    let other = try menu(snapshot, trackId: 3).groups[0]
    XCTAssertNil(other.previous)
    XCTAssertEqual(other.recent.map(\.title), ["Arpeggio, up"], "a one-take lead arpeggio, its full title")
    XCTAssertEqual(other.recent.map(\.isTicked), [false], "no current record")
  }

  // MARK: - Back to and Recent takes at the click (the click-time check, Made exact 11)

  func testARecentItemThatFellOffOrWhoseTickOrFamilyOrChordsChangedIsDropped() throws {
    let drawnList = recent([("bass", "riff", 3, 64), ("bass", "roots", 0, 8)], on: 2)
    let drawnAt = try fixture(all(role("other", of: 2), record("bass", "riff", take: 3, of: 64, on: 2),
                                  taken(["bass": ["riff": 3]], on: 2), drawnList))
    let drawn = try menu(drawnAt, trackId: 2).groups[0].recent
    XCTAssertEqual(drawn.map(\.title), ["Riff · take 4", "Roots · take 1"])
    XCTAssertEqual(drawn.map(\.isTicked), [true, false])
    for entry in drawn { XCTAssertNotNil(command(entry, in: drawnAt), entry.title) }
    let riff = drawn[0], roots = drawn[1]
    // Roots fell off the list (eight newer takes were written; here: the list no longer holds it).
    let fellOff = try fixture(all(role("other", of: 2), record("bass", "riff", take: 3, of: 64, on: 2),
                                  taken(["bass": ["riff": 3]], on: 2), recent([("bass", "riff", 3, 64)], on: 2)))
    XCTAssertNil(command(roots, in: fellOff), "no longer in the list")
    XCTAssertNotNil(command(riff, in: fellOff))
    // The notes were edited: no record, so Riff take 3 is no longer ticked.
    let untick = try fixture(all(role("other", of: 2), taken(["bass": ["riff": 3]], on: 2), drawnList))
    XCTAssertNil(command(riff, in: untick), "drawn ticked, clicked once unticked")
    XCTAssertNotNil(command(roots, in: untick), "its tick did not change")
    // Roots take 0 rewritten since (its notes current): Roots ticked now.
    let rootsTicked = try fixture(all(role("other", of: 2), record("bass", "roots", take: 0, of: 8, on: 2),
                                      taken(["bass": ["riff": 3]], on: 2),
                                      recent([("bass", "roots", 0, 8), ("bass", "riff", 3, 64)], on: 2)))
    XCTAssertNil(command(roots, in: rootsTicked), "drawn unticked, clicked once ticked")
    XCTAssertNil(command(riff, in: rootsTicked), "drawn ticked, clicked once unticked")
    // The track became Lead: the bass items are no longer offered.
    let asLead = try fixture(all(record("bass", "riff", take: 3, of: 64, on: 2), taken(["bass": ["riff": 3]], on: 2),
                                 drawnList))
    XCTAssertNil(command(riff, in: asLead))
    XCTAssertNil(command(roots, in: asLead))
    // Another selection: the items wrote chords [2, 3].
    let otherChords = try fixture(all(selecting([2]), role("other", of: 2),
                                      record("bass", "riff", take: 3, of: 64, on: 2),
                                      taken(["bass": ["riff": 3]], on: 2), drawnList))
    XCTAssertNil(command(riff, in: otherChords))
    XCTAssertNil(command(roots, in: otherChords))
    // An every-chord item drawn over four chords, a fifth chord added since.
    let everyChord = try menu(drawnAt, trackId: 2).groups[1].recent
    XCTAssertEqual(everyChord.map(\.scope), [.everyChord, .everyChord])
    let grown = try fixture(all(role("other", of: 2), record("bass", "riff", take: 3, of: 64, on: 2),
                                taken(["bass": ["riff": 3]], on: 2), drawnList, addingChord5))
    for entry in everyChord {
      XCTAssertNotNil(command(entry, in: drawnAt), entry.title)
      XCTAssertNil(command(entry, in: grown), "\(entry.title): drawn for all 4 chords")
    }
  }

  func testAPatternEntryAndARecentItemSendingTheSameTakeStayApart() throws {
    // Riff take 5 recorded, the engine refused take 4: the ticked Riff entry sends take 5 over the same chords, as does
    // the Recent item for Riff take 5. Every field but the kind is equal, so only the kind keeps their clicks apart.
    let refused: [GeneratePattern: Int] = [.bass(.riff): 4]
    let current = all(record("bass", "riff", take: 5, of: 64, on: 1), taken(["bass": ["riff": 5]], on: 1))
    let drawnAt = try fixture(all(current, recent([("bass", "riff", 5, 64)], on: 1)))
    let group = try menu(drawnAt, trackId: 1, refused: refused).groups[0]
    let ticked = try entry(.bass(.riff), in: group.sections.flatMap(\.entries))
    let item = try XCTUnwrap(group.recent.first)
    XCTAssertEqual(ticked.take, 5)
    XCTAssertEqual(item.take, 5)
    XCTAssertEqual(try json(ticked.command), try json(item.command), "the same command")
    XCTAssertEqual([ticked.kind, item.kind], [.pattern, .recent])
    XCTAssertNotNil(command(ticked, in: drawnAt, refused: refused))
    XCTAssertNotNil(command(item, in: drawnAt, refused: refused))
    // The Recent row left the list: the pattern entry still sends take 5, the old Recent item is not offered.
    let listEmptied = try fixture(current)
    XCTAssertNotNil(command(ticked, in: listEmptied, refused: refused))
    XCTAssertNil(command(item, in: listEmptied, refused: refused), "the list no longer holds it")
    // The refusal was cleared: the Recent item still sends take 5, the pattern entry now sends take 6.
    XCTAssertNotNil(command(item, in: drawnAt))
    XCTAssertNil(command(ticked, in: drawnAt), "the pattern entry no longer sends take 5")
  }

  func testARecentItemMovedToAnotherRowStillSends() throws {
    let drawnAt = try fixture(recent([("bass", "riff", 3, 64), ("bass", "roots", 0, 8)], on: 1))
    let drawn = try menu(drawnAt, trackId: 1).groups[0].recent
    let moved = try fixture(all(taken(["bass": ["walking": 1]], on: 1),
                                recent([("bass", "walking", 1, 12), ("bass", "roots", 0, 8), ("bass", "riff", 3, 64)],
                                       on: 1)))
    XCTAssertEqual(try menu(moved, trackId: 1).groups[0].recent.map(\.title),
                   ["Walking · take 2", "Roots · take 1", "Riff · take 4"])
    for entry in drawn {
      XCTAssertEqual(try json(command(entry, in: moved)), try json(entry.command),
                     "\(entry.title): the same item on another row writes what it said")
    }
  }

  func testABackToDrawnBeforeTheRecordChangedIsDropped() throws {
    let drawnAt = try fixture(all(record("bass", "riff", take: 11, of: 64, on: 1),
                                  taken(["bass": ["riff": 11]], on: 1)))
    let back = try XCTUnwrap(try menu(drawnAt, trackId: 1).groups[0].previous)
    XCTAssertNotNil(command(back, in: drawnAt))
    let changed: [(String, Snapshot)] = [
      ("another take", try fixture(all(record("bass", "riff", take: 12, of: 64, on: 1),
                                       taken(["bass": ["riff": 12]], on: 1)))),
      ("another pattern", try fixture(all(record("bass", "walking", take: 11, of: 12, on: 1),
                                          taken(["bass": ["riff": 11]], on: 1)))),
      ("another count", try fixture(all(record("bass", "riff", take: 11, of: 32, on: 1),
                                        taken(["bass": ["riff": 11]], on: 1)))),
      ("no record", try fixture(taken(["bass": ["riff": 11]], on: 1))),
    ]
    for (what, snapshot) in changed {
      XCTAssertNil(command(back, in: snapshot), what)
    }
    let cursorMoved = try fixture(all(record("bass", "riff", take: 11, of: 64, on: 1),
                                      taken(["bass": ["riff": 20, "walking": 3]], on: 1),
                                      recent([("bass", "riff", 11, 64)], on: 1)))
    XCTAssertEqual(try json(command(back, in: cursorMoved)), try json(back.command),
                   "the record is unchanged: takes and the list do not matter to Back to")
  }

  func testNeitherBackToNorARecentItemRemembersARefusedTake() throws {
    let snapshot = try fixture(all(record("bass", "riff", take: 11, of: 64, on: 1),
                                   taken(["bass": ["riff": 11]], on: 1),
                                   recent([("bass", "riff", 11, 64), ("bass", "roots", 2, 8)], on: 1)))
    let group = try menu(snapshot, trackId: 1).groups[0]
    let entries = [try XCTUnwrap(group.previous)] + group.recent
    XCTAssertEqual(entries.map(\.kind), [.previous, .recent, .recent])
    for entry in entries {
      for result in [GenerateOutcome.refused, .applied, .unchanged, .otherDocument, .noReply] {
        XCTAssertNil(result.refusedTake(for: entry), "\(entry.title), \(result)")
      }
    }
  }

  func testIdsAreUniqueWithBackToAndRecentTakesInBothGroups() throws {
    let snapshot = try fixture(all(role("other", of: 2), record("lead", "motif", take: 4, of: 64, on: 2),
                                   taken(["lead": ["motif": 4]], on: 2),
                                   recent([("lead", "motif", 4, 64), ("bass", "followFeel", 1, 4),
                                           ("lead", "followFeel", 0, 1), ("bass", "riff", 4, 64),
                                           ("lead", "motif", 3, 64)], on: 2)))
    let groups = try menu(snapshot, trackId: 2).groups
    let entries = groups.flatMap(\.entries)
    XCTAssertEqual(entries.count, 2 * (22 + 1 + 1 + 5), "two groups of 22 entries, again, Back to and 5 recent takes")
    XCTAssertEqual(Set(entries.map(\.id)).count, entries.count)
    XCTAssertEqual(groups.map { $0.previous?.id }, ["2,3/lead/motif/previous", "all/lead/motif/previous"])
    XCTAssertEqual(groups[0].recent.map(\.id), ["2,3/recent/lead/motif/4", "2,3/recent/bass/followFeel/1",
                                                "2,3/recent/lead/followFeel/0", "2,3/recent/bass/riff/4",
                                                "2,3/recent/lead/motif/3"])
    XCTAssertEqual(groups[1].recent.first?.id, "all/recent/lead/motif/4")
    XCTAssertEqual(groups.map { $0.again?.id }, ["2,3/lead/motif/again", "all/lead/motif/again"], "unchanged")
  }

  func testTheMenuChangesWithTheRecentList() throws {
    let base = try menu(try fixture(), trackId: 1)
    XCTAssertNotEqual(try menu(try fixture(recent([("bass", "riff", 1, 64)], on: 1)), trackId: 1), base)
    XCTAssertEqual(try menu(try fixture(recent([("lead", "motif", 1, 64)], on: 1)), trackId: 1), base,
                   "a lead take changes nothing on a Bass menu")
    XCTAssertEqual(try menu(try fixture(recent([("bass", "riff", 1, 64)], on: 2)), trackId: 1), base,
                   "another track's list changes nothing")
  }

  // MARK: - Scope

  func testTheScopeIsTheSelectedChordsInStripOrder() throws {
    XCTAssertEqual(GenerateOptions.scope(try fixture()), .chords([2, 3]))
    XCTAssertEqual(GenerateOptions.scope(try fixture(selecting([4, 1]))), .chords([1, 4]),
                   "strip order, whatever order the selection arrives in")
    XCTAssertEqual(GenerateOptions.scope(try fixture(selecting([3]))), .chords([3]))
  }

  func testWithoutASelectionTheScopeIsEveryChord() throws {
    XCTAssertEqual(GenerateOptions.scope(try fixture(selecting([]))), .everyChord)
    let legacy = try fixture { object in
      object.removeValue(forKey: "selectedEventIds")
      object["selectedEventId"] = NSNull()
    }
    XCTAssertEqual(GenerateOptions.scope(legacy), .everyChord, "an older build without selectedEventIds, nothing selected")
    let legacyOne = try fixture { object in
      object.removeValue(forKey: "selectedEventIds")
      object["selectedEventId"] = 4
    }
    XCTAssertEqual(GenerateOptions.scope(legacyOne), .chords([4]), "an older build's one selectedEventId")
  }

  func testSelectedIdsNoChordHasAreDropped() throws {
    XCTAssertEqual(GenerateOptions.scope(try fixture(selecting([3, 42]))), .chords([3]))
    XCTAssertEqual(GenerateOptions.scope(try fixture(selecting([42]))), .everyChord,
                   "a selection naming no chord is no selection (the engine would refuse it: No chord with id 42)")
    XCTAssertEqual(GenerateOptions.scope(try fixture(selecting([3, 3]))), .chords([3]), "a repeat counts once")
    let legacyUnknown = try fixture { object in
      object.removeValue(forKey: "selectedEventIds")
      object["selectedEventId"] = 42
    }
    XCTAssertEqual(GenerateOptions.scope(legacyUnknown), .everyChord, "an older build's one id, naming no chord")
  }

  func testEveryChordSelectedIsEveryChord() throws {
    // Selecting all four chords and selecting none write the same notes: one scope, one group, no `scope` sent.
    let all = try fixture(selecting([1, 2, 3, 4]))
    XCTAssertEqual(GenerateOptions.scope(all), .everyChord)
    XCTAssertEqual(GenerateOptions.scope(try fixture(selecting([4, 2, 1, 3]))), .everyChord)
    XCTAssertEqual(GenerateOptions.scope(try fixture(selecting([1, 2, 3, 4, 42]))), .everyChord)
    XCTAssertEqual(GenerateOptions.scope(try fixture(selecting([1, 2, 3]))), .chords([1, 2, 3]), "one short of all")
    for trackId in [1, 2] {
      let menu = try menu(all, trackId: trackId)
      XCTAssertEqual(menu.groups.map(\.title), ["Replace notes in all 4 chords"])
      XCTAssertNil(menu.groups[0].entries[0].command["scope"])
    }
  }

  func testTheScopeTitleSaysWhatWillBeReplaced() {
    XCTAssertEqual(GenerateOptions.scopeTitle(.everyChord, chordCount: 4), "Replace notes in all 4 chords")
    XCTAssertEqual(GenerateOptions.scopeTitle(.everyChord, chordCount: 2), "Replace notes in both chords")
    XCTAssertEqual(GenerateOptions.scopeTitle(.everyChord, chordCount: 1), "Replace notes in the only chord")
    XCTAssertEqual(GenerateOptions.scopeTitle(.chords([3]), chordCount: 4), "Replace notes in the selected chord")
    XCTAssertEqual(GenerateOptions.scopeTitle(.chords([1, 2, 4]), chordCount: 4),
                   "Replace notes in the 3 selected chords")
    XCTAssertEqual(GenerateOptions.scopeTitle(.chords([2, 3]), chordCount: 4), "Replace notes in the 2 selected chords")
  }

  // MARK: - Commands

  func testTheBassCommandForEveryChordHasNoScope() {
    let command = GenerateOptions.command(trackId: 1, pattern: .walking, scope: .everyChord)
    assertCommand(command, ["cmd": "generateBass", "trackId": 1, "pattern": "walking", "variation": 0])
    XCTAssertNil(command["scope"], "absent, never an empty array")
    XCTAssertNil(command["baseRevision"], "generateBass takes no baseRevision")
  }

  func testTheBassCommandForASelectionCarriesItsIds() throws {
    assertCommand(GenerateOptions.command(trackId: 1, pattern: .walking, scope: .chords([3, 5])),
                  ["cmd": "generateBass", "trackId": 1, "pattern": "walking", "scope": [3, 5], "variation": 0])
    assertCommand(GenerateOptions.command(trackId: 2, pattern: .rootFifth, scope: .chords([4])),
                  ["cmd": "generateBass", "trackId": 2, "pattern": "rootFifth", "scope": [4], "variation": 0])
  }

  func testTheBassCommandIsExactlyTheDocumentedJSON() throws {
    XCTAssertEqual(try json(GenerateOptions.command(trackId: 1, pattern: .walking, scope: .chords([3, 5]))),
                   #"{"cmd":"generateBass","pattern":"walking","scope":[3,5],"trackId":1,"variation":0}"#)
  }

  func testEveryLeadPatternsCommandIsExactlyTheDocumentedJSON() throws {
    // Every chord: no scope; a variation on every pattern (generate takes design K8), sent as given.
    XCTAssertEqual(try json(GenerateOptions.command(trackId: 2, pattern: .motif, scope: .everyChord, take: 0)),
                   #"{"cmd":"generateLead","pattern":"motif","trackId":2,"variation":0}"#)
    XCTAssertEqual(try json(GenerateOptions.command(trackId: 2, pattern: .motif, scope: .chords([1, 3]), take: 9)),
                   #"{"cmd":"generateLead","pattern":"motif","scope":[1,3],"trackId":2,"variation":9}"#,
                   "the design's example (D22)")
    for (pattern, wire) in [(LeadPattern.heldTone, "heldTone"), (.guideTones, "guideTones"), (.arpeggio, "arpeggio"),
                            (.stepwise, "stepwise"), (.followFeel, "followFeel")] {
      XCTAssertEqual(try json(GenerateOptions.command(trackId: 2, pattern: pattern, scope: .everyChord)),
                     #"{"cmd":"generateLead","pattern":"\#(wire)","trackId":2,"variation":0}"#)
      XCTAssertEqual(try json(GenerateOptions.command(trackId: 3, pattern: pattern, scope: .chords([2, 3]), take: 7)),
                     #"{"cmd":"generateLead","pattern":"\#(wire)","scope":[2,3],"trackId":3,"variation":7}"#,
                     "every pattern accepts a variation now")
    }
  }

  func testEveryEntrysCommandInTheMenu() throws {
    // An Other track with a current Motif record (take 4 of 64) and takes {motif 4, pentatonicRiff 7, riff 63,
    // walking 2}, chords 2 and 3 selected: the selection's group, then every chord's.
    let snapshot = try fixture(all(role("other", of: 2), record("lead", "motif", take: 4, of: 64, on: 2),
                                   taken(["lead": ["motif": 4, "pentatonicRiff": 7], "bass": ["riff": 63, "walking": 2]],
                                         on: 2)))
    let menu = try menu(snapshot, trackId: 2)
    let lead = menu.groups[0].sections[0].entries.map { try! json($0.command) }
    XCTAssertEqual(lead, [
      #"{"cmd":"generateLead","pattern":"motif","scope":[2,3],"trackId":2,"variation":5}"#,
      #"{"cmd":"generateLead","pattern":"pentatonicRiff","scope":[2,3],"trackId":2,"variation":7}"#,
      #"{"cmd":"generateLead","pattern":"heldTone","scope":[2,3],"trackId":2,"variation":0}"#,
      #"{"cmd":"generateLead","pattern":"keepANote","scope":[2,3],"trackId":2,"variation":0}"#,
      #"{"cmd":"generateLead","pattern":"colourTone","scope":[2,3],"trackId":2,"variation":0}"#,
      #"{"cmd":"generateLead","pattern":"guideTones","scope":[2,3],"trackId":2,"variation":0}"#,
      #"{"cmd":"generateLead","pattern":"arpeggio","scope":[2,3],"trackId":2,"variation":0}"#,
      #"{"cmd":"generateLead","pattern":"arpeggioDown","scope":[2,3],"trackId":2,"variation":0}"#,
      #"{"cmd":"generateLead","pattern":"arpeggioUpDown","scope":[2,3],"trackId":2,"variation":0}"#,
      #"{"cmd":"generateLead","pattern":"arpeggioBroken","scope":[2,3],"trackId":2,"variation":0}"#,
      #"{"cmd":"generateLead","pattern":"stepwise","scope":[2,3],"trackId":2,"variation":0}"#,
      #"{"cmd":"generateLead","pattern":"followFeel","scope":[2,3],"trackId":2,"variation":0}"#,
    ], "the ticked Motif sends 4 + 1, Pentatonic riff its last take 7, the rest 0")
    XCTAssertEqual(try json(menu.groups[0].again?.command),
                   #"{"cmd":"generateLead","pattern":"motif","scope":[2,3],"trackId":2,"variation":4}"#)
    let bass = menu.groups[1].sections[1].entries.map { try! json($0.command) }
    XCTAssertEqual(bass, [
      #"{"cmd":"generateBass","pattern":"roots","trackId":2,"variation":0}"#,
      #"{"cmd":"generateBass","pattern":"rootPulse","trackId":2,"variation":0}"#,
      #"{"cmd":"generateBass","pattern":"keepANote","trackId":2,"variation":0}"#,
      #"{"cmd":"generateBass","pattern":"rootFifth","trackId":2,"variation":0}"#,
      #"{"cmd":"generateBass","pattern":"rootFifthSeventh","trackId":2,"variation":0}"#,
      #"{"cmd":"generateBass","pattern":"octaves","trackId":2,"variation":0}"#,
      #"{"cmd":"generateBass","pattern":"arpeggio","trackId":2,"variation":0}"#,
      #"{"cmd":"generateBass","pattern":"walking","trackId":2,"variation":2}"#,
      #"{"cmd":"generateBass","pattern":"followFeel","trackId":2,"variation":0}"#,
      #"{"cmd":"generateBass","pattern":"riff","trackId":2,"variation":63}"#,
    ], "every chord: no scope; an unticked pattern sends its last take as it is")
    XCTAssertEqual(try json(menu.groups[1].again?.command),
                   #"{"cmd":"generateLead","pattern":"motif","trackId":2,"variation":4}"#)
    for entry in menu.groups.flatMap(\.entries) {
      XCTAssertNotNil(entry.command["variation"] as? Int, "\(entry.title): every command carries variation")
    }
  }

  func testTheNewPatternsCommands() throws {
    assertCommand(GenerateOptions.command(trackId: 1, pattern: .riff, scope: .everyChord, take: 5),
                  ["cmd": "generateBass", "trackId": 1, "pattern": "riff", "variation": 5])
    assertCommand(GenerateOptions.command(trackId: 1, pattern: .riff, scope: .everyChord, take: 5, sevenths: true),
                  ["cmd": "generateBass", "trackId": 1, "pattern": "riff", "variation": 5, "sevenths": true])
    assertCommand(GenerateOptions.command(trackId: 1, pattern: BassPattern.arpeggio, scope: .everyChord, take: 5),
                  ["cmd": "generateBass", "trackId": 1, "pattern": "arpeggio", "variation": 5])
    assertCommand(GenerateOptions.command(trackId: 1, pattern: .rootFifthSeventh, scope: .chords([2]), take: 5),
                  ["cmd": "generateBass", "trackId": 1, "pattern": "rootFifthSeventh", "scope": [2], "variation": 5])
    assertCommand(GenerateOptions.command(trackId: 2, pattern: .pentatonicRiff, scope: .everyChord, take: 0),
                  ["cmd": "generateLead", "trackId": 2, "pattern": "pentatonicRiff", "variation": 0])
    assertCommand(GenerateOptions.command(trackId: 2, pattern: .colourTone, scope: .everyChord, take: 9),
                  ["cmd": "generateLead", "trackId": 2, "pattern": "colourTone", "variation": 9])
    assertCommand(GenerateOptions.command(trackId: 2, pattern: .colourTone, scope: .everyChord, sevenths: true),
                  ["cmd": "generateLead", "trackId": 2, "pattern": "colourTone", "variation": 0, "sevenths": true])
    for pattern in [LeadPattern.arpeggioDown, .arpeggioUpDown, .arpeggioBroken] {
      assertCommand(GenerateOptions.command(trackId: 2, pattern: pattern, scope: .chords([1, 3]), take: 9),
                    ["cmd": "generateLead", "trackId": 2, "pattern": pattern.rawValue, "scope": [1, 3],
                     "variation": 9])
    }
    XCTAssertEqual(try json(GenerateOptions.command(trackId: 1, pattern: .riff, scope: .chords([3, 5]), take: 9,
                                                    sevenths: true)),
                   #"{"cmd":"generateBass","pattern":"riff","scope":[3,5],"sevenths":true,"trackId":1,"variation":9}"#)
    XCTAssertEqual(GenerateOptions.command(trackId: 1, pattern: .riff, scope: .everyChord, take: 130)["variation"] as? Int,
                   130, "the editor never reduces a take: the engine does")
  }

  func testWithTheSwitchOffNoCommandCarriesSevenths() throws {
    // With Add sevenths off a command carries no `sevenths` key at all (generators design G12); every command
    // carries `variation`. A current Stepwise record on track 2 puts the tick and "again" in every role's menu that
    // offers the lead family.
    for roleName in ["bass", "lead", "other"] {
      let snapshot = try fixture(all(role(roleName, of: 2), record("lead", "stepwise", take: 2, of: 16, on: 2),
                                     taken(["lead": ["motif": 3, "stepwise": 2], "bass": ["riff": 5]], on: 2)))
      let off = try menu(snapshot, trackId: 2)
      let on = try menu(snapshot, trackId: 2, sevenths: true)
      XCTAssertFalse(off.sevenths, roleName)
      XCTAssertTrue(on.sevenths, roleName)
      let offEntries = off.groups.flatMap(\.entries), onEntries = on.groups.flatMap(\.entries)
      XCTAssertEqual(offEntries.count, onEntries.count, roleName)
      XCTAssertEqual(offEntries.contains { $0.kind == .again }, roleName != "bass", "\(roleName): again when offered")
      for (a, b) in zip(offEntries, onEntries) {
        XCTAssertFalse(a.sevenths, a.title)
        XCTAssertNil(a.command["sevenths"], "\(roleName) \(a.title): no sevenths key with the switch off")
        XCTAssertNotNil(a.command["variation"] as? Int, "\(roleName) \(a.title): variation always")
        XCTAssertTrue(b.sevenths, b.title)
        XCTAssertEqual(b.command["sevenths"] as? Bool, true, "\(roleName) \(b.title)")
        var withoutSevenths = b.command
        withoutSevenths.removeValue(forKey: "sevenths")
        assertCommand(withoutSevenths, a.command)
        XCTAssertEqual(a.id, b.id, "the switch is not part of an entry's id")
        XCTAssertEqual(a.title, b.title)
        XCTAssertNotEqual(a, b, "but it is part of its equality")
      }
    }
  }

  // MARK: - Availability

  func testAnEmptyProgressionCanGenerateNothing() throws {
    let empty = try fixture(emptyProgression)
    XCTAssertFalse(GenerateOptions.isAvailable(empty))
    XCTAssertTrue(GenerateOptions.isAvailable(try fixture()))
    XCTAssertTrue(GenerateOptions.isAvailable(try fixture(selecting([]))))
    XCTAssertEqual(GenerateOptions.unavailableReason, "Add chords first", "the engine's own refusal text")
  }

  // MARK: - Walking and Loop

  func testTheWalkingNoteFollowsLoop() throws {
    XCTAssertEqual(GenerateOptions.walkingNote(loop: true),
                   "Loop is on now, so Walking leads the last chord back into the first")
    XCTAssertEqual(GenerateOptions.walkingNote(loop: false),
                   "Loop is off now, so Walking lets the last chord walk on")
    XCTAssertEqual(try menu(try fixture(), trackId: 1).walkingNote, GenerateOptions.walkingNote(loop: true))
    XCTAssertEqual(try menu(try fixture { $0["progressionLoop"] = false }, trackId: 1).walkingNote,
                   GenerateOptions.walkingNote(loop: false))
  }

  func testTheWalkingNoteAppearsOnlyWithBassPatterns() throws {
    XCTAssertNotNil(try menu(try fixture(), trackId: 1).walkingNote, "Bass")
    XCTAssertNil(try menu(try fixture(), trackId: 2).walkingNote, "Lead offers no Walking")
    let other = try menu(try fixture(role("other", of: 2)), trackId: 2)
    XCTAssertNil(other.walkingNote, "nested: not at the top level")
    for group in other.groups {
      XCTAssertEqual(group.sections.map(\.note), [nil, GenerateOptions.walkingNote(loop: true)],
                     "Other: the note is the last item inside each Bass line submenu")
    }
    let bass = try menu(try fixture(), trackId: 1)
    XCTAssertTrue(bass.groups.allSatisfy { $0.sections.allSatisfy { $0.note == nil } },
                  "flat Bass: the note stays at the end of the menu, in no section")
    XCTAssertNotEqual(try menu(try fixture(both({ $0["progressionLoop"] = false }, role("other", of: 2))), trackId: 2), other,
                      "Loop still changes an Other menu (its Bass line note)")
  }

  // MARK: - The menu by role

  func testABassTracksMenuIsTheBassPatternsFlat() throws {
    let none = try menu(try fixture(selecting([])), trackId: 1)
    XCTAssertTrue(none.isEnabled)
    XCTAssertEqual(none.families, [.bass])
    XCTAssertFalse(none.nestsFamilies, "one family: listed flat")
    XCTAssertEqual(none.groups.map(\.title), ["Replace notes in all 4 chords"])
    XCTAssertEqual(none.groups[0].sections.map(\.family), [.bass])
    XCTAssertEqual(none.groups[0].entries.map(\.title), bassTitles)
    XCTAssertEqual(none.groups[0].entries.map(\.pattern), GenerateOptions.bassPatterns.map(GeneratePattern.bass),
                   "one entry per pattern (generate takes design K1)")
    XCTAssertEqual(none.groups[0].entries.map(\.scope), Array(repeating: .everyChord, count: 10))
    XCTAssertEqual(none.value, "Replace notes in all 4 chords")
    XCTAssertEqual(none.help, "Generate a bass line on this track, replacing its notes in the chosen chords (one undo step)")

    let partial = try menu(try fixture(), trackId: 1)
    XCTAssertEqual(partial.groups.map(\.title), ["Replace notes in the 2 selected chords", "Replace notes in all 4 chords"],
                   "the same words for every chord, whether or not chords are selected")
    XCTAssertEqual(partial.groups[0].entries.map(\.scope), Array(repeating: .chords([2, 3]), count: 10))
    XCTAssertEqual(partial.groups[1].entries.map(\.scope), Array(repeating: .everyChord, count: 10))
    for group in partial.groups { XCTAssertEqual(group.entries.map(\.title), bassTitles) }
    XCTAssertEqual(partial.value, "Replace notes in the 2 selected chords")
    XCTAssertNotNil(partial.walkingNote)
  }

  func testALeadTracksMenuIsTheLeadPatternsFlat() throws {
    let none = try menu(try fixture(selecting([])), trackId: 2)
    XCTAssertTrue(none.isEnabled)
    XCTAssertEqual(none.families, [.lead])
    XCTAssertFalse(none.nestsFamilies)
    XCTAssertEqual(none.groups.map(\.title), ["Replace notes in all 4 chords"])
    XCTAssertEqual(none.groups[0].sections.map(\.family), [.lead])
    XCTAssertEqual(none.groups[0].entries.map(\.title), leadTitles)
    XCTAssertTrue(none.groups[0].entries.allSatisfy { $0.family == .lead && $0.trackId == 2 })
    XCTAssertNil(none.walkingNote, "no bass patterns, no Walking note")
    XCTAssertEqual(none.value, "Replace notes in all 4 chords")
    XCTAssertEqual(none.help, "Generate a lead line on this track, replacing its notes in the chosen chords (one undo step)")

    let partial = try menu(try fixture(), trackId: 2)
    XCTAssertEqual(partial.groups.map(\.title), ["Replace notes in the 2 selected chords", "Replace notes in all 4 chords"])
    XCTAssertEqual(partial.groups[0].entries.map(\.scope), Array(repeating: .chords([2, 3]), count: 12))
    XCTAssertEqual(partial.groups[1].entries.map(\.scope), Array(repeating: .everyChord, count: 12))
    for group in partial.groups {
      XCTAssertEqual(group.entries.map(\.title), leadTitles, "each scope group has one entry per pattern")
    }
    XCTAssertNil(partial.walkingNote)
  }

  /// A section's items as plain words: an entry's menu title, or a submenu's title (with " (ticked)" when ticked)
  /// and its entries' menu titles.
  private func shape(_ items: [GenerateMenu.Item]) -> [String] {
    items.map { item in
      switch item {
      case .entry(let entry): return entry.menuTitle
      case .submenu(let title, let entries):
        return "\(title)\(item.isTicked ? " (ticked)" : "") > " + entries.map(\.menuTitle).joined(separator: " | ")
      }
    }
  }

  func testTheBassMenuIsTenEntriesFlat() throws {
    let menu = try menu(try fixture(selecting([])), trackId: 1)
    let section = menu.groups[0].sections[0]
    XCTAssertEqual(shape(section.items), bassPatternTitles, "no Riff submenu any more (generate takes design K1)")
    XCTAssertEqual(section.entries.count, 10)
    XCTAssertTrue(section.items.allSatisfy { if case .entry = $0 { return true } else { return false } })
    XCTAssertEqual(section.entries, section.items.flatMap(\.entries),
                   "the flat view lists every item's entries in order")
    XCTAssertNil(menu.groups[0].again, "no record: no again")
  }

  func testTheLeadMenuIsEightEntriesAndTheArpeggioSubmenuOfFour() throws {
    let menu = try menu(try fixture(all(selecting([]), taken(["lead": ["motif": 2, "pentatonicRiff": 63]], on: 2))),
                        trackId: 2)
    let section = menu.groups[0].sections[0]
    XCTAssertEqual(shape(section.items), [
      "Motif", "Pentatonic riff", "Held tone", "Keep a note", "Colour tone", "Guide tones",
      "Arpeggio > Up | Down | Up and down | Broken",
      "Stepwise", "Follow feel",
    ])
    XCTAssertEqual(section.items.filter { if case .entry = $0 { return true } else { return false } }.count, 8,
                   "eight entries and the Arpeggio submenu")
    XCTAssertEqual(section.entries.count, 12)
    XCTAssertEqual(section.entries.map(\.title), leadTitles, "takes alone show no number: only a tick does")
    XCTAssertEqual(try entry(.lead(.motif), in: section.entries).take, 2)
    XCTAssertEqual(try entry(.lead(.pentatonicRiff), in: section.entries).take, 63)
    XCTAssertEqual(Set(section.items.map(\.id)).count, section.items.count, "items are distinct within a section")
  }

  func testAnOtherTracksMenuNestsBothFamiliesLeadFirst() throws {
    for snapshot in [try fixture(both(selecting([]), role("other", of: 2))), try fixture(role("other", of: 2))] {
      let menu = try menu(snapshot, trackId: 2)
      XCTAssertEqual(menu.families, [.lead, .bass])
      XCTAssertTrue(menu.nestsFamilies, "two families: each in its submenu")
      for group in menu.groups {
        XCTAssertEqual(group.sections.map(\.family), [.lead, .bass])
        XCTAssertEqual(group.sections.map(\.title), ["Lead line", "Bass line"])
        XCTAssertEqual(group.sections[0].entries.map(\.title), leadTitles)
        XCTAssertEqual(group.sections[1].entries.map(\.title), bassTitles)
        XCTAssertEqual(group.entries.count, 22, "twelve lead entries and ten bass entries")
        XCTAssertEqual(shape(group.sections[1].items).last, "Riff")
        XCTAssertEqual(group.sections.map(\.isTicked), [false, false])
      }
      XCTAssertNil(menu.walkingNote, "nested: the note sits inside each Bass line submenu")
      XCTAssertTrue(menu.groups.allSatisfy { $0.sections[1].note == GenerateOptions.walkingNote(loop: true) })
      XCTAssertEqual(menu.help,
                     "Generate a bass or lead line on this track, replacing its notes in the chosen chords (one undo step)")
    }
    let partial = try menu(try fixture(role("other", of: 2)), trackId: 2)
    XCTAssertEqual(partial.groups.map(\.title), ["Replace notes in the 2 selected chords", "Replace notes in all 4 chords"])
    XCTAssertEqual(partial.value, "Replace notes in the 2 selected chords")
    let one = try menu(try fixture(both(selecting([4]), role("other", of: 2))), trackId: 2)
    XCTAssertEqual(one.groups.map(\.title), ["Replace notes in the selected chord", "Replace notes in all 4 chords"])
    XCTAssertEqual(one.groups[0].entries.map(\.scope), Array(repeating: .chords([4]), count: 22))
  }

  func testAnUnknownRoleReadsAsOther() throws {
    let snapshot = try fixture(role("drums", of: 2))
    XCTAssertEqual(snapshot.track(id: 2)?.role, .other)
    XCTAssertEqual(try menu(snapshot, trackId: 2).families, [.lead, .bass])
  }

  func testEntryIdsAreUniqueAcrossGroupsFamiliesAndAgain() throws {
    // An Other track with a current Follow feel record of the lead family: Follow feel exists in both families, and
    // "again" repeats the ticked pattern in each group.
    let recorded = try fixture(all(role("other", of: 2), record("lead", "followFeel", take: 0, of: 1, on: 2)))
    let entries = try menu(recorded, trackId: 2).groups.flatMap(\.entries)
    XCTAssertEqual(entries.count, 46, "two groups of 12 lead and 10 bass entries and one again")
    XCTAssertEqual(Set(entries.map(\.id)).count, 46)
    XCTAssertEqual(entries.filter { $0.kind == .again }.map(\.id), ["2,3/lead/followFeel/again", "all/lead/followFeel/again"])
    let ids = try menu(try fixture(role("other", of: 2)), trackId: 2).groups.flatMap { $0.entries.map(\.id) }
    XCTAssertEqual(ids.count, 44, "no record: two groups of 12 lead and 10 bass entries")
    XCTAssertEqual(Set(ids).count, 44)
    let lead = try menu(try fixture(), trackId: 2).groups.flatMap { $0.entries.map(\.id) }
    XCTAssertEqual(Set(lead).count, 24)
    let bass = try menu(try fixture(), trackId: 1).groups.flatMap { $0.entries.map(\.id) }
    XCTAssertEqual(Set(bass).count, 20)
    for group in try menu(recorded, trackId: 2).groups {
      XCTAssertEqual(Set(group.sections.map(\.id)).count, 2)
    }
    // Items too (an entry or a submenu each): per group 9 of the lead family (the Arpeggio submenu and eight entries)
    // and 10 of the bass family.
    let items = try menu(recorded, trackId: 2).groups.flatMap { $0.sections.flatMap { $0.items.map(\.id) } }
    XCTAssertEqual(items.count, 38)
    XCTAssertEqual(Set(items).count, 38)
  }

  func testEntriesCarryTheTrackAndLineage() throws {
    let snapshot = try fixture(all(record("lead", "motif", take: 3, of: 64, on: 2), taken(["lead": ["motif": 3]], on: 2)))
    let menu = try menu(snapshot, trackId: 2, lineage: "A")
    XCTAssertTrue(menu.groups.allSatisfy { $0.again != nil })
    for entry in menu.groups.flatMap(\.entries) {
      XCTAssertEqual(entry.trackId, 2)
      XCTAssertEqual(entry.lineage, "A")
      XCTAssertEqual(entry.command["trackId"] as? Int, 2)
    }
  }

  func testAnEmptyProgressionDisablesTheMenuWithTheReasonOnEveryRole() throws {
    for (trackId, roleName) in [(1, "bass"), (2, "lead"), (2, "other")] {
      let snapshot = try fixture(both(emptyProgression, role(roleName, of: trackId)))
      let menu = try menu(snapshot, trackId: trackId)
      XCTAssertFalse(menu.isEnabled, roleName)
      XCTAssertEqual(menu.groups, [], roleName)
      XCTAssertNil(menu.walkingNote, roleName)
      XCTAssertEqual(menu.value, "Add chords first", roleName)
      XCTAssertEqual(menu.help, "Add chords first", roleName)
    }
    let stillSelected = try fixture { object in
      object["events"] = [Any]()
      object["selectedEventIds"] = [2]
      object["selectedEventId"] = 2
    }
    XCTAssertEqual(try menu(stillSelected, trackId: 1), try menu(try fixture(emptyProgression), trackId: 1),
                   "a selection naming no chord changes nothing")
    XCTAssertEqual(GenerateOptions.scope(stillSelected), .everyChord)
  }

  // MARK: - Choosing an entry (the click-time check)

  func testAnEntryTheCurrentMenuOffersGivesItsCommand() throws {
    let snapshot = try fixture()
    let bass = try menu(snapshot, trackId: 1)
    XCTAssertEqual(try json(command(try entry(.bass(.walking), in: bass.groups[0].entries), in: snapshot)),
                   #"{"cmd":"generateBass","pattern":"walking","scope":[2,3],"trackId":1,"variation":0}"#)
    XCTAssertEqual(try json(command(bass.groups[1].entries[0], in: snapshot)),
                   #"{"cmd":"generateBass","pattern":"roots","trackId":1,"variation":0}"#)
    let recorded = try fixture(all(record("lead", "motif", take: 5, of: 64, on: 2), taken(["lead": ["motif": 5]], on: 2)))
    let lead = try menu(recorded, trackId: 2)
    XCTAssertEqual(try json(command(try entry(.lead(.motif), in: lead.groups[0].entries), in: recorded)),
                   #"{"cmd":"generateLead","pattern":"motif","scope":[2,3],"trackId":2,"variation":6}"#)
    XCTAssertEqual(try json(command(try entry(.lead(.motif), .again, in: lead.groups[1].entries), in: recorded)),
                   #"{"cmd":"generateLead","pattern":"motif","trackId":2,"variation":5}"#)
    XCTAssertEqual(try json(command(try entry(.lead(.arpeggio), in: lead.groups[1].entries), in: recorded)),
                   #"{"cmd":"generateLead","pattern":"arpeggio","trackId":2,"variation":0}"#)
    let riffTaken = try fixture(taken(["bass": ["riff": 5]], on: 1))
    let on = try menu(riffTaken, trackId: 1, sevenths: true)
    XCTAssertEqual(try json(command(try entry(.bass(.riff), in: on.groups[1].entries), in: riffTaken, sevenths: true)),
                   #"{"cmd":"generateBass","pattern":"riff","sevenths":true,"trackId":1,"variation":5}"#)
    let refused = try menu(snapshot, trackId: 1, refused: [.bass(.roots): 2])
    XCTAssertEqual(try json(command(try entry(.bass(.roots), in: refused.groups[1].entries), in: snapshot,
                                    refused: [.bass(.roots): 2])),
                   #"{"cmd":"generateBass","pattern":"roots","trackId":1,"variation":3}"#)
  }

  func testARoleChangeWhileTheMenuIsOpenDropsTheClick() throws {
    // The menu was drawn for Lead track 2; the track became Bass (the Role submenu, an undo) before the click.
    let asLead = try fixture()
    let lead = try menu(asLead, trackId: 2)
    let asBass = try fixture(role("bass", of: 2))
    for entry in lead.groups.flatMap(\.entries) {
      XCTAssertNotNil(command(entry, in: asLead), entry.title)
      XCTAssertNil(command(entry, in: asBass), "\(entry.title): a lead entry on a track that is Bass now sends nothing")
    }
    // A Bass track's entries once it is Lead.
    let bass = try menu(asLead, trackId: 1)
    let bassNowLead = try fixture(role("lead", of: 1))
    for entry in bass.groups.flatMap(\.entries) {
      XCTAssertNil(command(entry, in: bassNowLead), entry.title)
    }
    // An Other track's bass entries once it is Lead, its lead entries once it is Bass.
    let other = try menu(try fixture(role("other", of: 2)), trackId: 2)
    let otherBass = other.groups[0].sections[1].entries, otherLead = other.groups[0].sections[0].entries
    XCTAssertTrue(otherBass.allSatisfy { command($0, in: asLead) == nil })
    XCTAssertTrue(otherLead.allSatisfy { command($0, in: asBass) == nil })
    // Other to Lead keeps the lead family offered: an Other menu's lead entry still sends exactly what it said.
    XCTAssertTrue(otherLead.allSatisfy { command($0, in: asLead) != nil },
                  "Other to Lead: the lead family is still offered, the lead entry sends")
    // Lead to Other likewise: a Lead menu's entry clicked after the role became Other is still sent.
    let asOther = try fixture(role("other", of: 2))
    for entry in lead.groups.flatMap(\.entries) {
      XCTAssertNotNil(command(entry, in: asOther), "Lead to Other: \(entry.title) is still offered")
    }
    // A bass record's "again" on an Other track, clicked after the track became Lead: the bass family is gone.
    let otherRiff = try fixture(all(role("other", of: 2), record("bass", "riff", take: 1, of: 64, on: 2)))
    let again = try XCTUnwrap(try menu(otherRiff, trackId: 2).groups[0].again)
    XCTAssertNotNil(command(again, in: otherRiff))
    XCTAssertNil(command(again, in: try fixture(record("bass", "riff", take: 1, of: 64, on: 2))),
                 "the track is Lead now: no again for a bass record")
  }

  func testAMenuDrawnBeforeTheTickOrItsTakeChangedDropsTheClick() throws {
    // Drawn with no record; Stepwise wrote take 0 (of 16) before the click: the Stepwise entry drawn unticked, and
    // "again" never drawn, no longer describe the menu.
    let before = try fixture(selecting([]))
    let drawn = try menu(before, trackId: 2).groups[0].entries
    let afterStepwise = try fixture(all(selecting([]), record("lead", "stepwise", take: 0, of: 16, on: 2)))
    XCTAssertNil(command(try entry(.lead(.stepwise), in: drawn), in: afterStepwise),
                 "Stepwise drawn unticked, clicked once it is ticked")
    // Drawn ticked at take 2; the record moved on to take 3 (and the cursor with it): the ticked entry and again drop.
    let atTake2 = try fixture(all(selecting([]), record("lead", "stepwise", take: 2, of: 16, on: 2),
                                  taken(["lead": ["stepwise": 2, "motif": 5]], on: 2)))
    let atTake3 = try fixture(all(selecting([]), record("lead", "stepwise", take: 3, of: 16, on: 2),
                                  taken(["lead": ["stepwise": 3, "motif": 5]], on: 2)))
    let ticked = try menu(atTake2, trackId: 2).groups[0]
    XCTAssertNotNil(command(try entry(.lead(.stepwise), in: ticked.entries), in: atTake2))
    XCTAssertNil(command(try entry(.lead(.stepwise), in: ticked.entries), in: atTake3), "take 3 of 16 was drawn")
    XCTAssertNil(command(try XCTUnwrap(ticked.again), in: atTake3), "again drawn for take 3, the record is take 4 now")
    XCTAssertNotNil(command(try entry(.lead(.motif), in: ticked.entries), in: atTake3),
                    "Motif's take and tick did not change: its click still sends")
    // The notes changed under the tick (no record now): the ticked entry and again drop; the rest still send.
    let noRecord = try fixture(all(selecting([]), taken(["lead": ["stepwise": 2, "motif": 5]], on: 2)))
    XCTAssertNil(command(try entry(.lead(.stepwise), in: ticked.entries), in: noRecord))
    XCTAssertNil(command(try XCTUnwrap(ticked.again), in: noRecord))
    XCTAssertNotNil(command(try entry(.lead(.heldTone), in: ticked.entries), in: noRecord))
    // Motif's own take moved (written elsewhere, then undone): its entry drops.
    let motifMoved = try fixture(all(selecting([]), record("lead", "stepwise", take: 2, of: 16, on: 2),
                                     taken(["lead": ["stepwise": 2, "motif": 6]], on: 2)))
    XCTAssertNil(command(try entry(.lead(.motif), in: ticked.entries), in: motifMoved), "Motif drawn sending 5")
    XCTAssertNotNil(command(try entry(.lead(.stepwise), in: ticked.entries), in: motifMoved),
                    "only another pattern's take changed: the ticked entry still sends")
    // A refusal of the entry's own pattern since the menu was drawn: it drops (it would re-send the refused take).
    XCTAssertNil(command(try entry(.lead(.motif), in: ticked.entries), in: atTake2, refused: [.lead(.motif): 5]))
    XCTAssertNotNil(command(try entry(.lead(.stepwise), in: ticked.entries), in: atTake2, refused: [.lead(.motif): 5]))
  }

  func testAMenuDrawnBeforeOnlyAnotherPatternsTakeChangedStillSends() throws {
    // An Other track, both families: Riff's take moves from 1 to 2; every entry but Riff's still sends.
    let drawnAt = try fixture(all(selecting([]), role("other", of: 2),
                                  taken(["lead": ["motif": 3, "pentatonicRiff": 5], "bass": ["riff": 1]], on: 2)))
    let riffMoved = try fixture(all(selecting([]), role("other", of: 2),
                                    taken(["lead": ["motif": 3, "pentatonicRiff": 5], "bass": ["riff": 2]], on: 2)))
    let entries = try menu(drawnAt, trackId: 2).groups[0].entries
    XCTAssertEqual(entries.count, 22)
    for entry in entries {
      XCTAssertNotNil(command(entry, in: drawnAt), entry.title)
      if entry.pattern == .bass(.riff) {
        XCTAssertNil(command(entry, in: riffMoved), "\(entry.title): drawn sending 1, Riff's take is 2 now")
      } else {
        XCTAssertNotNil(command(entry, in: riffMoved), "\(entry.title) does not depend on Riff's take")
      }
    }
    // A Bass track: the lead takes are no part of its menu.
    let bass = try menu(drawnAt, trackId: 1).groups[0].entries
    let leadMoved = try fixture(all(selecting([]), taken(["lead": ["motif": 40]], on: 1)))
    for entry in bass {
      XCTAssertNotNil(command(entry, in: leadMoved), entry.title)
    }
  }

  func testASwitchChangeWhileTheMenuIsOpenDropsTheClick() throws {
    // Generators design G11 (made exact while planning): an entry carries the switch it was drawn with.
    for roleName in ["bass", "lead", "other"] {
      let snapshot = try fixture(both(role(roleName, of: 2), record("bass", "roots", take: 0, of: 8, on: 2)))
      for drawn in [false, true] {
        let entries = try menu(snapshot, trackId: 2, sevenths: drawn).groups.flatMap(\.entries)
        XCTAssertFalse(entries.isEmpty)
        for entry in entries {
          XCTAssertNotNil(command(entry, in: snapshot, sevenths: drawn), "\(roleName) \(entry.title)")
          XCTAssertNil(command(entry, in: snapshot, sevenths: !drawn),
                       "\(roleName) \(entry.title): drawn with the switch \(drawn ? "on" : "off"), clicked after "
                         + "it flipped")
        }
      }
    }
  }

  func testAnEntryForAnotherTrackOrAMissingTrackSendsNothing() throws {
    let snapshot = try fixture()
    let lead = try entry(.lead(.heldTone), in: try menu(snapshot, trackId: 2).groups[0].entries)
    let gone = try fixture { object in
      var tracks = object["tracks"] as! [[String: Any]]
      tracks.removeAll { ($0["id"] as? Int) == 2 }
      object["tracks"] = tracks
    }
    XCTAssertNil(command(lead, in: gone), "the track was removed")
    let forged = GenerateEntry(pattern: .lead(.heldTone), scope: .chords([2, 3]), trackId: 1)
    XCTAssertNil(command(forged, in: snapshot), "track 1 is Bass: no lead entry is offered for it")
  }

  func testAnEntryFromAnotherDocumentSendsNothing() throws {
    // Document A's menu is open with nothing selected; the host loads document B, which reuses the track and chord ids.
    // Every progression offers "every chord", so only the document lineage (the state's clipboard token, renewed by a
    // load) tells the two apart.
    let snapshot = try fixture(selecting([]))
    for trackId in [1, 2] {
      let offeredForA = try menu(snapshot, trackId: trackId, lineage: "A").groups[0].entries[0]
      XCTAssertEqual(offeredForA.scope, .everyChord)
      XCTAssertEqual(offeredForA.lineage, "A")
      XCTAssertNotNil(command(offeredForA, in: snapshot, lineage: "A"))
      XCTAssertNil(command(offeredForA, in: snapshot, lineage: "B"),
                   "the same ids in another document: nothing is replaced there")
      XCTAssertNotEqual(try menu(snapshot, trackId: trackId, lineage: "A"), try menu(snapshot, trackId: trackId, lineage: "B"),
                        "a loaded document redraws the toolbar's menu")
    }
    let selected = try fixture()
    let walking = try entry(.bass(.walking), in: try menu(selected, trackId: 1, lineage: "A").groups[0].entries)
    XCTAssertEqual(walking.scope, .chords([2, 3]))
    XCTAssertNil(command(walking, in: selected, lineage: "B"))
  }

  func testAnEntryFromAnOlderSelectionSendsNothing() throws {
    // The menu was drawn for chords [2, 3]; the selection (or a loaded document) changed while it was open. The
    // entry's ids may name other chords now, so it is dropped: the reopened menu shows the new scope.
    for (trackId, pattern) in [(1, GeneratePattern.bass(.walking)), (2, .lead(.stepwise))] {
      let stale = GenerateEntry(pattern: pattern, scope: .chords([2, 3]), trackId: trackId)
      XCTAssertNotNil(command(stale, in: try fixture()))
      XCTAssertNil(command(stale, in: try fixture(selecting([]))), "nothing selected any more")
      XCTAssertNil(command(stale, in: try fixture(selecting([2]))), "another selection")
      XCTAssertNil(command(stale, in: try fixture { $0["events"] = [Any]() }), "no chords left")
      let everyChord = GenerateEntry(pattern: pattern, scope: .everyChord, chordIds: [1, 2, 3, 4], trackId: trackId)
      XCTAssertNotNil(command(everyChord, in: try fixture(selecting([]))))
      XCTAssertNotNil(command(everyChord, in: try fixture(selecting([1]))), "every chord is offered under any selection")
      XCTAssertNil(command(everyChord, in: try fixture(emptyProgression)), "an empty progression offers nothing")
    }
  }

  /// A fifth chord (id 5, a copy of chord 4 after it) added to the progression: what a follower receiving its leader's
  /// change, or a listening Add, does in the same document while a menu is open.
  private func addingChord5(_ object: inout [String: Any]) {
    var events = object["events"] as! [[String: Any]]
    var fifth = events[3]
    fifth["id"] = 5
    fifth["startBeat"] = 16.0
    events.append(fifth)
    object["events"] = events
  }

  /// Chord 1 removed: chords 2, 3, 4 are left.
  private func removingChord1(_ object: inout [String: Any]) {
    var events = object["events"] as! [[String: Any]]
    events.removeFirst()
    object["events"] = events
  }

  /// Chords 1 and 4 trade places in the strip: the same four chord ids in another order.
  private func swappingChords1And4(_ object: inout [String: Any]) {
    var events = object["events"] as! [[String: Any]]
    events.swapAt(0, 3)
    object["events"] = events
  }

  func testAnEveryChordEntryDrawnBeforeAChordWasAddedOrRemovedDropsTheClick() throws {
    // The every-chord group of a menu drawn over chords 1-4 said "all 4 chords"; a fifth chord arrived in the same
    // lineage with the record still current. Its entries ("every chord" on the wire) would write over five chords, so
    // each is dropped, pattern entries and "again" alike; the menu drawn now sends as before, with no scope on the
    // wire. The selection's group (chords [2, 3]) still writes what it said, so it still sends.
    let stepwise = record("lead", "stepwise", take: 2, of: 16, on: 2)
    let riff = record("bass", "riff", take: 1, of: 64, on: 1)
    for (selection, everyChordGroup) in [([Int](), 0), ([2, 3], 1)] {
      let drawnAt = try fixture(all(selecting(selection), stepwise, riff))
      let grown = try fixture(all(selecting(selection), stepwise, riff, addingChord5))
      let shrunk = try fixture(all(selecting(selection), stepwise, riff, removingChord1))
      for trackId in [1, 2] {
        let drawn = try menu(drawnAt, trackId: trackId)
        let group = drawn.groups[everyChordGroup]
        XCTAssertEqual(group.title, "Replace notes in all 4 chords")
        XCTAssertNotNil(group.again, "track \(trackId): the record draws again")
        for entry in group.entries {
          XCTAssertEqual(entry.scope, .everyChord)
          XCTAssertNotNil(command(entry, in: drawnAt), "track \(trackId) \(entry.title)")
          XCTAssertNil(command(entry, in: grown),
                       "track \(trackId) \(entry.title): drawn for all 4 chords, the progression has 5 now")
          XCTAssertNil(command(entry, in: shrunk),
                       "track \(trackId) \(entry.title): drawn for all 4 chords, the progression has 3 now")
        }
        let fresh = try menu(grown, trackId: trackId).groups[everyChordGroup]
        XCTAssertEqual(fresh.title, "Replace notes in all 5 chords")
        XCTAssertEqual(fresh.entries.map(\.id), group.entries.map(\.id), "ids do not name the chords")
        XCTAssertEqual(fresh.entries.map(\.title), group.entries.map(\.title), "titles unchanged")
        for entry in [fresh.entries[0], try XCTUnwrap(fresh.again)] {
          let sent = try XCTUnwrap(command(entry, in: grown), "track \(trackId) \(entry.title), drawn now")
          XCTAssertNil(sent["scope"], "track \(trackId) \(entry.title): every chord sends no scope")
          XCTAssertEqual(try json(sent), try json(entry.command))
        }
        if everyChordGroup == 1 {
          for entry in drawn.groups[0].entries {
            XCTAssertNotNil(command(entry, in: grown),
                            "track \(trackId) \(entry.title): the selection [2, 3] is what it was, so it still sends")
          }
        }
      }
    }
    // Reordering the chords keeps the same chords: the every-chord entries still send.
    let drawnAt = try fixture(all(selecting([]), stepwise))
    let reordered = try fixture(all(selecting([]), stepwise, swappingChords1And4))
    for entry in try menu(drawnAt, trackId: 2).groups[0].entries {
      XCTAssertNotNil(command(entry, in: reordered), "\(entry.title): the same four chords in another order")
    }
  }

  // MARK: - What changes the menu

  func testTheMenuChangesWithTheSelectionLoopRoleTickTakeAndLineageOnly() throws {
    for trackId in [1, 2] {
      let base = try menu(try fixture(), trackId: trackId)
      XCTAssertEqual(try menu(try fixture { $0["revision"] = 99 }, trackId: trackId), base,
                     "a content revision alone changes nothing the menu shows")
      let edited = try fixture { object in
        var events = object["events"] as! [[String: Any]]
        events[0]["symbol"] = "Dm7"
        events[0]["root"] = 2
        events[0]["velocity"] = 64
        events[0]["lengthBeats"] = 2.0
        object["events"] = events
      }
      XCTAssertEqual(try menu(edited, trackId: trackId), base, "a chord edit that keeps the ids changes nothing either")
      XCTAssertNotEqual(try menu(try fixture(selecting([1])), trackId: trackId), base)
      XCTAssertNotEqual(try menu(try fixture(), trackId: trackId, lineage: "B"), base)
      XCTAssertNotEqual(try menu(try fixture(role("other", of: trackId)), trackId: trackId), base)
    }
    XCTAssertNotEqual(try menu(try fixture { $0["progressionLoop"] = false }, trackId: 1), try menu(try fixture(), trackId: 1),
                      "Loop changes the Walking note")
    XCTAssertEqual(try menu(try fixture { $0["progressionLoop"] = false }, trackId: 2), try menu(try fixture(), trackId: 2),
                   "a Lead menu has no Walking note: Loop changes nothing there")
    XCTAssertNotEqual(try menu(try fixture(taken(["lead": ["motif": 1]], on: 2)), trackId: 2),
                      try menu(try fixture(), trackId: 2), "a lead take changes a Lead menu")
    XCTAssertEqual(try menu(try fixture(taken(["lead": ["motif": 1]], on: 1)), trackId: 1),
                   try menu(try fixture(), trackId: 1), "and nothing on a Bass menu, which has no Motif")
    XCTAssertNotEqual(try menu(try fixture(taken(["bass": ["riff": 1]], on: 1)), trackId: 1),
                      try menu(try fixture(), trackId: 1), "the Riff take changes a Bass menu")
    XCTAssertEqual(try menu(try fixture(taken(["bass": ["riff": 1]], on: 2)), trackId: 2),
                   try menu(try fixture(), trackId: 2), "the Riff take changes nothing on a Lead menu")
    XCTAssertNotEqual(try menu(try fixture(record("lead", "heldTone", take: 0, of: 1, on: 2)), trackId: 2),
                      try menu(try fixture(), trackId: 2), "a record ticks an entry and adds again")
    XCTAssertEqual(try menu(try fixture(record("lead", "heldTone", take: 0, of: 1, on: 1)), trackId: 1),
                   try menu(try fixture(), trackId: 1), "a lead record changes nothing on a Bass menu")
    XCTAssertEqual(try menu(try fixture(record("lead", "heldTone", take: 0, of: 1, on: 1)), trackId: 2),
                   try menu(try fixture(), trackId: 2), "another track's record changes nothing")
    XCTAssertNotEqual(try menu(try fixture(), trackId: 2, refused: [.lead(.motif): 0]),
                      try menu(try fixture(), trackId: 2), "a refused take changes the menu that offers its pattern")
    XCTAssertEqual(try menu(try fixture(), trackId: 1, refused: [.lead(.motif): 0]),
                   try menu(try fixture(), trackId: 1), "and nothing on one that does not")
    for trackId in [1, 2] {
      XCTAssertNotEqual(try menu(try fixture(), trackId: trackId, sevenths: true),
                        try menu(try fixture(), trackId: trackId), "the switch changes every menu")
    }
    let empty = try fixture(emptyProgression)
    XCTAssertNotEqual(try menu(empty, trackId: 1, sevenths: true), try menu(empty, trackId: 1),
                      "even a disabled menu shows the switch it would draw")
  }

  func testAScrollOrZoomLeavesTheMenuAlone() throws {
    // The roll view state's refused takes are the only part of it the menu reads.
    let snapshot = try fixture()
    let timing = RollTiming(snapshot: snapshot)
    var states = RollViewStates()
    states.setViewport(CGSize(width: 600, height: 300), trackId: 2, role: .lead, timing: timing)
    states.edit(trackId: 2, timing: timing) { state, _, _ in state.refusedTakes[.lead(.motif)] = 7 }
    let before = GenerateOptions.menu(snapshot, trackId: 2, role: .lead, refused: states[2].refusedTakes,
                                      sevenths: false)
    states.edit(trackId: 2, timing: timing) { state, viewport, timing in
      state.scroll(by: CGSize(width: 200, height: 150), viewport: viewport, timing: timing)
      state.zoomIn(viewport: viewport, timing: timing)
      state.grid = .sixteenthTriplet
    }
    XCTAssertEqual(GenerateOptions.menu(snapshot, trackId: 2, role: .lead, refused: states[2].refusedTakes,
                                        sevenths: false),
                   before)
    XCTAssertEqual(states[2].refusedTakes, [.lead(.motif): 7])
  }

  // MARK: - What happened to a sent generate, and which refused take the editor keeps

  /// The outcome of the counters, revisions and lineages before and after a send; by default the content revision
  /// moved (15 to 16), as it does whenever a generate changed the notes.
  private func outcome(errors: (Int, Int) = (3, 3), snapshots: (Int, Int) = (7, 7),
                       revisions: (UInt64?, UInt64?) = (15, 16),
                       lineage: (String, String) = ("A", "A")) -> GenerateOutcome {
    GenerateOutcome(errorsBefore: errors.0, errorsAfter: errors.1, snapshotsBefore: snapshots.0,
                    snapshotsAfter: snapshots.1, revisionBefore: revisions.0, revisionAfter: revisions.1,
                    lineageBefore: lineage.0, lineageAfter: lineage.1)
  }

  func testAGenerateThatChangedNothingIsUnchangedNotApplied() {
    // Plan clarification 8: a Generate whose result equals the current notes is accepted (a snapshot, no error) but
    // commits nothing, so the content revision stays (DocumentStore::revision, document.h: "a refused or no-op call
    // ... leave it as it is"). It is not an applied generate (clarification 4).
    XCTAssertEqual(outcome(snapshots: (7, 8), revisions: (15, 15)), .unchanged, "a snapshot, the same revision")
    XCTAssertEqual(outcome(snapshots: (7, 8), revisions: (15, 16)), .applied, "a snapshot, the revision moved")
    XCTAssertEqual(outcome(snapshots: (7, 8), revisions: (nil, nil)), .applied,
                   "a snapshot without a revision (a build before tracks, which has no generate): as before")
    XCTAssertEqual(outcome(snapshots: (7, 8), revisions: (15, nil)), .applied)
    XCTAssertEqual(outcome(errors: (3, 4), snapshots: (7, 8), revisions: (15, 15)), .refused, "an error wins")
    XCTAssertEqual(outcome(snapshots: (7, 8), revisions: (15, 15), lineage: ("A", "B")), .otherDocument,
                   "a changed lineage wins")
    XCTAssertEqual(outcome(revisions: (15, 15)), .noReply, "no snapshot: no reply, whatever the revision")
    XCTAssertFalse(GenerateOutcome.unchanged.reveals, "nothing was written, nothing to reveal")
    for result in [GenerateOutcome.applied, .unchanged, .refused, .otherDocument, .noReply] {
      XCTAssertEqual(result.forgetsRefusedTake, result == .applied,
                     "\(result): only an applied generate forgets the pattern's refused take")
    }
  }

  func testTheOutcomeOfASentGenerate() {
    XCTAssertEqual(outcome(snapshots: (7, 8)), .applied, "a new snapshot, no error, the same document")
    XCTAssertEqual(outcome(errors: (3, 4)), .refused, "an error, the same document")
    XCTAssertEqual(outcome(errors: (3, 4), snapshots: (7, 8)), .refused,
                   "an error with a snapshot (the current one re-sent before it) is still a refusal")
    XCTAssertEqual(outcome(snapshots: (7, 8), lineage: ("A", "B")), .otherDocument,
                   "a stale command answered with the loaded document's snapshot and a new token")
    XCTAssertEqual(outcome(errors: (3, 4), snapshots: (7, 8), lineage: ("A", "B")), .otherDocument)
    XCTAssertEqual(outcome(lineage: ("A", "B")), .otherDocument)
    XCTAssertEqual(outcome(), .noReply, "nothing arrived (no plug-in answering)")
  }

  func testOnlyAnAppliedGenerateReveals() {
    XCTAssertTrue(GenerateOutcome.applied.reveals)
    XCTAssertFalse(GenerateOutcome.refused.reveals)
    XCTAssertFalse(GenerateOutcome.otherDocument.reveals)
    XCTAssertFalse(GenerateOutcome.noReply.reveals)
  }

  func testARefusedGenerateRemembersTheTakeItSent() throws {
    let snapshot = try fixture(all(selecting([]), record("lead", "motif", take: 5, of: 64, on: 2),
                                   taken(["lead": ["motif": 5, "heldTone": 2]], on: 2)))
    let group = try menu(snapshot, trackId: 2).groups[0]
    let ticked = try entry(.lead(.motif), in: group.entries), again = try XCTUnwrap(group.again)
    let heldTone = try entry(.lead(.heldTone), in: group.entries)
    let roots = try menu(try fixture(selecting([])), trackId: 1).groups[0].entries[0]
    // Refused by the same document: a pattern entry's take is the one it sent (plan clarification 4), ticked or not;
    // a refused "again" (it rewrote the record's take, 5) remembers nothing.
    for (entry, sent, remembered) in [(ticked, 6, 6), (again, 5, nil), (heldTone, 2, 2), (roots, 0, 0)] {
      XCTAssertEqual(entry.take, sent, entry.title)
      XCTAssertEqual(GenerateOutcome.refused.refusedTake(for: entry), remembered, "\(entry.title): refused")
      for result in [GenerateOutcome.applied, .unchanged, .otherDocument, .noReply] {
        XCTAssertNil(result.refusedTake(for: entry), "\(entry.title), \(result): nothing to remember")
      }
    }
    // The next menu with that refusal remembered sends the take after it.
    let next = try menu(snapshot, trackId: 2, refused: [.lead(.motif): 6]).groups[0]
    XCTAssertEqual(try entry(.lead(.motif), in: next.entries).take, 7, "refused 6 + 1")
    XCTAssertEqual(next.again?.take, 5, "again keeps the record's take")
  }

  // MARK: - Which chords' notes the roll reveals afterwards

  func testAScopesChordIdsAreItsChordsOrNilForEveryChord() {
    XCTAssertNil(GenerateScope.everyChord.chordIds)
    XCTAssertEqual(GenerateScope.chords([3, 1]).chordIds, [1, 3])
    XCTAssertEqual(GenerateEntry(pattern: .bass(.roots), scope: .chords([2]), trackId: 1).scope.chordIds, [2])
  }

  // MARK: - Fill the empty chords (fill design F1-F7, F10, F11; plan D7, Task 5)

  /// The Fill submenu of track `trackId`'s menu in `snapshot`; fails when the menu has none.
  private func fillMenu(_ snapshot: Snapshot, trackId: Int, refused: [GeneratePattern: Int] = [:],
                        sevenths: Bool = false, lineage: String = "",
                        file: StaticString = #filePath, line: UInt = #line) throws -> GenerateMenu.Fill {
    try XCTUnwrap(try menu(snapshot, trackId: trackId, refused: refused, sevenths: sevenths, lineage: lineage).fill,
                  "track \(trackId) offers Fill", file: file, line: line)
  }

  /// The lead family's items as `shape` reads them: the Arpeggio submenu by its directions.
  private let leadShape = ["Motif", "Pentatonic riff", "Held tone", "Keep a note", "Colour tone", "Guide tones",
                           "Arpeggio > Up | Down | Up and down | Broken", "Stepwise", "Follow feel"]

  func testTheFillTitleCountsTheEmptyChords() throws {
    XCTAssertEqual(GenerateOptions.fillTitle(1), "Fill the empty chord")
    XCTAssertEqual(GenerateOptions.fillTitle(2), "Fill both empty chords")
    XCTAssertEqual(GenerateOptions.fillTitle(4), "Fill the 4 empty chords")
    for (count, title) in [(1, "Fill the empty chord"), (2, "Fill both empty chords"), (4, "Fill the 4 empty chords")] {
      XCTAssertEqual(GenerateOptions.scopeTitle(.emptyChords(count), chordCount: 6), title,
                     "the heading does not depend on how many chords the progression has")
    }
    XCTAssertEqual(try fillMenu(try fixture(), trackId: 1).title, "Fill the empty chord", "the fixture's Bass: chord 4")
    XCTAssertEqual(try fillMenu(try fixture(), trackId: 2).title, "Fill both empty chords", "the fixture's Lead: 2, 3")
    XCTAssertEqual(try fillMenu(try fixture(filling(4, on: 1)), trackId: 1).title, "Fill the 4 empty chords")
    XCTAssertTrue(try fillMenu(try fixture(filling(4, on: 1)), trackId: 1).entries.allSatisfy { $0.scope == .emptyChords(4) })
  }

  func testTheFillSubmenuIsAbsentWithoutFillAndOnAnEmptyProgression() throws {
    for trackId in [1, 2] {
      XCTAssertNotNil(try menu(try fixture(), trackId: trackId).fill)
      XCTAssertNil(try menu(try fixture(noFill(on: trackId)), trackId: trackId).fill,
                   "track \(trackId): no fill in the snapshot, no submenu (absent, not greyed)")
      let empty = try menu(try fixture(emptyProgression), trackId: trackId)
      XCTAssertFalse(empty.isEnabled)
      XCTAssertNil(empty.fill, "track \(trackId): a disabled menu offers no Fill, whatever the snapshot says")
    }
    XCTAssertNotNil(try menu(try fixture(noFill(on: 1)), trackId: 2).fill, "another track's fill is its own")
    XCTAssertNil(try menu(try fixture(filling(0, on: 1)), trackId: 1).fill, "no empty chord: nothing to fill")
  }

  func testAsBeforeTitlesAndTake() throws {
    let cases: [(role: String, written: (String, String, Int, Int), title: String, cmd: String)] = [
      ("bass", ("bass", "riff", 2, 64), "Riff, take 3, as before", "generateBass"),
      ("lead", ("lead", "stepwise", 0, 1), "Stepwise, as before", "generateLead"),
      ("lead", ("lead", "arpeggioDown", 0, 1), "Arpeggio, down, as before", "generateLead"),
      ("bass", ("bass", "walking", 0, 12), "Walking, take 1, as before", "generateBass"),
    ]
    for c in cases {
      let snapshot = try fixture(both(role(c.role, of: 2), filling(1, as: c.written, on: 2)))
      let row = try XCTUnwrap(try fillMenu(snapshot, trackId: 2).asBefore, c.title)
      XCTAssertEqual(row.kind, .fillAsBefore, c.title)
      XCTAssertEqual(row.title, c.title)
      XCTAssertEqual(row.menuTitle, c.title, "the full name, also for a lead arpeggio")
      XCTAssertEqual(row.accessibilityLabel, c.title)
      XCTAssertFalse(row.isTicked, c.title)
      XCTAssertEqual(row.take, c.written.2, c.title)
      XCTAssertEqual(row.scope, .emptyChords(1), c.title)
      let sent = try XCTUnwrap(command(row, in: snapshot), c.title)
      XCTAssertEqual(sent["cmd"] as? String, c.cmd, c.title)
      XCTAssertEqual(sent["pattern"] as? String, c.written.1, c.title)
      XCTAssertEqual(sent["variation"] as? Int, c.written.2, "\(c.title) sends the take it names")
    }
  }

  func testWithoutAsThereIsNoAsBeforeRow() throws {
    let fill = try fillMenu(try fixture(), trackId: 1)
    XCTAssertNil(fill.asBefore, "a track only drawn by hand: just the patterns")
    XCTAssertEqual(fill.entries.count, 10)
    XCTAssertEqual(fill.entries, fill.sections.flatMap(\.entries))
    for written in [("bass", "futurePattern", 0, 4), ("drums", "riff", 0, 64), ("bass", "motif", 0, 64)] {
      let unknown = try fillMenu(try fixture(filling(1, as: written, on: 1)), trackId: 1)
      XCTAssertNil(unknown.asBefore, "\(written.0) \(written.1): a name this build cannot name draws no row")
      XCTAssertEqual(unknown.entries.count, 10)
    }
  }

  func testAnAsBeforeTakeOutsideItsCountDrawsNoRow() throws {
    // The engine never sends these; the editor draws no row that could misstate (or overflow) its take.
    let bad: [(String, Int, Int)] = [("negative take", -1, 64), ("take equal to the count", 64, 64),
                                     ("take past the count", 70, 64), ("huge take", Int.max, 64),
                                     ("zero count", 0, 0), ("negative count", 0, -3), ("huge negative", Int.min, 64)]
    for (what, take, count) in bad {
      let fill = try fillMenu(try fixture(filling(1, as: ("bass", "riff", take, count), on: 1)), trackId: 1)
      XCTAssertNil(fill.asBefore, what)
      XCTAssertEqual(fill.entries.count, 10, "\(what): the pattern rows stay")
    }
    for (take, count, title) in [(0, 64, "Riff, take 1, as before"), (63, 64, "Riff, take 64, as before"),
                                 (0, 1, "Riff, as before")] {
      let fill = try fillMenu(try fixture(filling(1, as: ("bass", "riff", take, count), on: 1)), trackId: 1)
      XCTAssertEqual(fill.asBefore?.title, title, "the edges inside 0..<count draw their row")
    }
  }

  func testFillRowsSendTheStoredTakeNeverTheNext() throws {
    // Riff ticked at take 3, its stored take 3.
    let snapshot = try fixture(all(selecting([]), record("bass", "riff", take: 3, of: 64, on: 1),
                                   taken(["bass": ["riff": 3]], on: 1)))
    XCTAssertEqual(try entry(.bass(.riff), in: try menu(snapshot, trackId: 1).groups[0].entries).take, 4,
                   "the ticked Replace row sends the next take")
    let fill = try fillMenu(snapshot, trackId: 1)
    XCTAssertEqual(try entry(.bass(.riff), .fill, in: fill.entries).take, 3, "the Fill row sends the stored take")
    XCTAssertEqual(try entry(.bass(.roots), .fill, in: fill.entries).take, 0, "never written: take 1")
    // A refused take moves the Replace row only.
    let refused: [GeneratePattern: Int] = [.bass(.riff): 7]
    XCTAssertEqual(try entry(.bass(.riff), in: try menu(snapshot, trackId: 1, refused: refused).groups[0].entries).take, 8)
    XCTAssertEqual(try entry(.bass(.riff), .fill, in: try fillMenu(snapshot, trackId: 1, refused: refused).entries).take, 3)
    XCTAssertEqual(try fillMenu(snapshot, trackId: 1, refused: refused), fill, "Fill reads no refused take")
  }

  func testAfterAnUndoAsBeforeSendsTheRecordAndFillRowsTheCursor() throws {
    // Riff take 3 (wire 2) is the record again after an undo; the stored take is 4 (wire 3, live); take 5 (wire 4)
    // was refused. The engine's fill.as is the current record.
    let snapshot = try fixture(all(selecting([]), record("bass", "riff", take: 2, of: 64, on: 1),
                                   taken(["bass": ["riff": 3]], on: 1), filling(1, as: ("bass", "riff", 2, 64), on: 1)))
    let refused: [GeneratePattern: Int] = [.bass(.riff): 4]
    let menu = try menu(snapshot, trackId: 1, refused: refused)
    let fill = try XCTUnwrap(menu.fill)
    let asBefore = try XCTUnwrap(fill.asBefore)
    XCTAssertEqual(asBefore.title, "Riff, take 3, as before")
    XCTAssertEqual(asBefore.take, 2, "the record's take")
    let riff = try entry(.bass(.riff), .fill, in: fill.entries)
    XCTAssertEqual(riff.take, 3, "the stored take, whatever is ticked or refused")
    XCTAssertEqual(riff.menuTitle, "Riff", "no number: it could misstate what it writes")
    let group = menu.groups[0]
    XCTAssertEqual(try entry(.bass(.riff), in: group.entries).take, 5, "Replace: the refused take + 1, as today")
    XCTAssertEqual(try entry(.bass(.riff), in: group.entries).title, "Riff · take 3 of 64")
    XCTAssertEqual(group.again?.take, 2)
    XCTAssertEqual(group.previous?.take, 1)
    for (row, take) in [(asBefore, 2), (riff, 3)] {
      XCTAssertEqual(try json(command(row, in: snapshot, refused: refused)),
                     #"{"cmd":"generateBass","fill":true,"pattern":"riff","trackId":1,"variation":\#(take)}"#)
    }
  }

  func testFillRowsAreNeverTicked() throws {
    let bass = try fixture(all(record("bass", "riff", take: 3, of: 64, on: 1), taken(["bass": ["riff": 3]], on: 1),
                               filling(1, as: ("bass", "riff", 3, 64), on: 1)))
    let fill = try fillMenu(bass, trackId: 1)
    XCTAssertTrue(fill.entries.allSatisfy { !$0.isTicked })
    XCTAssertTrue(fill.sections.allSatisfy { !$0.isTicked })
    XCTAssertEqual(shape(fill.sections[0].items), bassPatternTitles, "no number on any row")
    XCTAssertEqual(try entry(.bass(.riff), .fill, in: fill.entries).accessibilityLabel, "Riff")
    XCTAssertTrue(try entry(.bass(.riff), in: try menu(bass, trackId: 1).groups[0].entries).isTicked,
                  "the Replace row still is")
    let lead = try fixture(record("lead", "arpeggioDown", take: 0, of: 1, on: 2))
    let leadFill = try fillMenu(lead, trackId: 2)
    XCTAssertEqual(shape(leadFill.sections[0].items), leadShape, "the Arpeggio submenu carries no mark in Fill")
    XCTAssertFalse(leadFill.sections[0].items.contains(where: \.isTicked))
    XCTAssertTrue(try menu(lead, trackId: 2).groups[0].sections[0].items.contains(where: \.isTicked))
  }

  func testFillCommandsCarryFillAndNoScope() throws {
    let snapshot = try fixture(both(filling(1, as: ("bass", "riff", 2, 64), on: 1),
                                    filling(2, as: ("lead", "motif", 5, 64), on: 2)))
    XCTAssertEqual(GenerateOptions.scope(snapshot), .chords([2, 3]), "chords are selected: Fill ignores them")
    for sevenths in [false, true] {
      let on = sevenths ? #""sevenths":true,"# : ""
      let bass = try fillMenu(snapshot, trackId: 1, sevenths: sevenths)
      let lead = try fillMenu(snapshot, trackId: 2, sevenths: sevenths)
      XCTAssertEqual(try json(command(try entry(.bass(.walking), .fill, in: bass.entries), in: snapshot,
                                      sevenths: sevenths)),
                     #"{"cmd":"generateBass","fill":true,"pattern":"walking","# + on + #""trackId":1,"variation":0}"#)
      XCTAssertEqual(try json(command(try XCTUnwrap(bass.asBefore), in: snapshot, sevenths: sevenths)),
                     #"{"cmd":"generateBass","fill":true,"pattern":"riff","# + on + #""trackId":1,"variation":2}"#)
      XCTAssertEqual(try json(command(try entry(.lead(.arpeggioBroken), .fill, in: lead.entries), in: snapshot,
                                      sevenths: sevenths)),
                     #"{"cmd":"generateLead","fill":true,"pattern":"arpeggioBroken","# + on + #""trackId":2,"variation":0}"#)
      XCTAssertEqual(try json(command(try XCTUnwrap(lead.asBefore), in: snapshot, sevenths: sevenths)),
                     #"{"cmd":"generateLead","fill":true,"pattern":"motif","# + on + #""trackId":2,"variation":5}"#)
    }
    assertCommand(GenerateOptions.command(trackId: 3, pattern: BassPattern.roots, scope: .emptyChords(3), take: 4),
                  ["cmd": "generateBass", "trackId": 3, "pattern": "roots", "variation": 4, "fill": true])
    assertCommand(GenerateOptions.command(trackId: 3, pattern: LeadPattern.stepwise, scope: .emptyChords(1),
                                          sevenths: true),
                  ["cmd": "generateLead", "trackId": 3, "pattern": "stepwise", "variation": 0, "fill": true,
                   "sevenths": true])
  }

  func testAnOtherTracksFillNestsLeadThenBassWithTheWalkingNote() throws {
    let snapshot = try fixture(both(role("other", of: 2), filling(2, as: ("lead", "arpeggioDown", 0, 1), on: 2)))
    let menu = try menu(snapshot, trackId: 2)
    let fill = try XCTUnwrap(menu.fill)
    XCTAssertEqual(fill.sections.map(\.family), [.lead, .bass])
    XCTAssertEqual(fill.sections.map(\.title), ["Lead line", "Bass line"])
    XCTAssertEqual(shape(fill.sections[0].items), leadShape, "the four direction titles inside Arpeggio")
    XCTAssertEqual(fill.sections[0].entries.map(\.title), leadTitles, "their full titles")
    XCTAssertEqual(shape(fill.sections[1].items), bassPatternTitles)
    XCTAssertNil(fill.sections[0].note)
    XCTAssertEqual(fill.sections[1].note, GenerateOptions.walkingNote(loop: true), "the Walking note last in Bass line")
    XCTAssertEqual(fill.asBefore?.menuTitle, "Arpeggio, down, as before", "the as-before row keeps the full name")
    XCTAssertEqual(fill.entries.count, 23, "as before, twelve lead rows and ten bass rows")
    XCTAssertTrue(fill.sections.flatMap(\.entries).allSatisfy { $0.kind == .fill })
    // A flat Bass or Lead track: one section, and no note inside Fill (the menu's own note is at its end).
    let bass = try fillMenu(try fixture(), trackId: 1)
    XCTAssertEqual(bass.sections.map(\.family), [.bass])
    XCTAssertNil(bass.sections[0].note)
    XCTAssertNotNil(try self.menu(try fixture(), trackId: 1).walkingNote)
    let lead = try fillMenu(try fixture(), trackId: 2)
    XCTAssertEqual(lead.sections.map(\.family), [.lead])
    XCTAssertEqual(shape(lead.sections[0].items), leadShape)
  }

  func testAnAsBeforeRowKeepsItsFamilyWhateverTheRole() throws {
    // A Bass track with a current Walking record made Lead: the engine still names Walking (F4 as amended).
    let snapshot = try fixture(filling(2, as: ("bass", "walking", 0, 12), on: 2))
    let fill = try fillMenu(snapshot, trackId: 2)
    let row = try XCTUnwrap(fill.asBefore)
    XCTAssertEqual(row.pattern, .bass(.walking))
    XCTAssertEqual(row.title, "Walking, take 1, as before")
    XCTAssertEqual(fill.sections.map(\.family), [.lead], "the pattern rows are the ones the role offers")
    XCTAssertEqual(try json(command(row, in: snapshot)),
                   #"{"cmd":"generateBass","fill":true,"pattern":"walking","trackId":2,"variation":0}"#)
    let bass = try fixture(filling(1, as: ("lead", "motif", 5, 64), on: 1))
    XCTAssertEqual(try json(command(try XCTUnwrap(try fillMenu(bass, trackId: 1).asBefore), in: bass)),
                   #"{"cmd":"generateLead","fill":true,"pattern":"motif","trackId":1,"variation":5}"#)
  }

  func testFillIdsAreUniqueAcrossTheMenu() throws {
    let snapshot = try fixture(all(role("other", of: 2), record("lead", "followFeel", take: 0, of: 1, on: 2),
                                   recent([("lead", "followFeel", 0, 1), ("bass", "riff", 4, 64)], on: 2),
                                   filling(2, as: ("lead", "followFeel", 0, 1), on: 2)))
    let menu = try menu(snapshot, trackId: 2)
    let fill = try XCTUnwrap(menu.fill)
    let ids = menu.groups.flatMap(\.entries).map(\.id) + fill.entries.map(\.id)
    XCTAssertEqual(Set(ids).count, ids.count)
    XCTAssertEqual(fill.asBefore?.id, "fill/asBefore/lead/followFeel/0")
    XCTAssertEqual(try entry(.lead(.followFeel), .fill, in: fill.entries).id, "fill/lead/followFeel")
    XCTAssertEqual(try entry(.bass(.followFeel), .fill, in: fill.entries).id, "fill/bass/followFeel")
    let items = fill.sections.flatMap { $0.items.map(\.id) } + menu.groups.flatMap { $0.sections.flatMap { $0.items.map(\.id) } }
    XCTAssertEqual(Set(items).count, items.count)
    XCTAssertEqual(try fillMenu(try fixture(filling(3, as: ("lead", "followFeel", 0, 1), on: 2)), trackId: 2).asBefore?.id,
                   fill.asBefore?.id, "the count is not part of the id")
  }

  func testTheReplaceGroupsAndValueAreUnchangedByFill() throws {
    let history = all(record("bass", "riff", take: 3, of: 64, on: 1), taken(["bass": ["riff": 3]], on: 1),
                      recent([("bass", "riff", 3, 64)], on: 1), record("lead", "motif", take: 1, of: 64, on: 2))
    for selection in [[], [2, 3]] {
      for (trackId, roleName) in [(1, "bass"), (2, "lead"), (2, "other")] {
        let base = all(selecting(selection), history, role(roleName, of: trackId))
        let with = try menu(try fixture(all(base, filling(2, as: ("bass", "riff", 3, 64), on: trackId))), trackId: trackId)
        let without = try menu(try fixture(all(base, noFill(on: trackId))), trackId: trackId)
        let what = "track \(trackId) \(roleName) \(selection)"
        XCTAssertNotNil(with.fill, what)
        XCTAssertNil(without.fill, what)
        XCTAssertEqual(with.groups, without.groups, what)
        XCTAssertEqual(with.value, without.value, what)
        XCTAssertEqual(with.help, without.help, what)
        XCTAssertEqual(with.walkingNote, without.walkingNote, what)
        XCTAssertEqual(with.families, without.families, what)
        XCTAssertEqual(with.value, with.groups[0].title, what)
      }
    }
  }

  func testAFillClickIsDroppedWhenItsMenuChanged() throws {
    let walking = ("bass", "walking", 0, 12)
    let base = all(selecting([]), record("bass", "walking", take: 0, of: 12, on: 1), filling(2, as: walking, on: 1))
    let drawnAt = try fixture(base)
    let drawn = try fillMenu(drawnAt, trackId: 1, lineage: "A").entries
    XCTAssertEqual(drawn.count, 11, "as before and ten patterns")
    for entry in drawn {
      XCTAssertNotNil(command(entry, in: drawnAt, lineage: "A"), entry.title)
      XCTAssertNotNil(command(entry, in: try fixture(all(base, selecting([2]))), lineage: "A"),
                      "\(entry.title): the selection is no part of Fill")
    }
    let asOther = try fixture(all(base, role("other", of: 1)))
    let anotherAs = try fixture(all(base, filling(2, as: ("bass", "roots", 0, 8), on: 1)))
    let changes: [(String, Snapshot, Bool, String)] = [
      ("the count", try fixture(all(base, filling(1, as: walking, on: 1))), false, "A"),
      ("the as's take", try fixture(all(base, filling(2, as: ("bass", "walking", 1, 12), on: 1))), false, "A"),
      ("the as's pattern", anotherAs, false, "A"),
      ("no as", try fixture(all(base, filling(2, on: 1))), false, "A"),
      ("a chord added", try fixture(all(base, addingChord5)), false, "A"),
      ("the switch", drawnAt, true, "A"),
      ("the role", asOther, false, "A"),
      ("the lineage", drawnAt, false, "B"),
      ("no empty chord", try fixture(all(base, noFill(on: 1))), false, "A"),
    ]
    for (what, snapshot, sevenths, lineage) in changes {
      for entry in drawn {
        XCTAssertNil(command(entry, in: snapshot, sevenths: sevenths, lineage: lineage), "\(what): \(entry.title)")
      }
    }
    // The two that only the entry's role and `as` catch: the Walking row looks the same in the new menu.
    let walkingRow = try entry(.bass(.walking), .fill, in: drawn)
    for (what, snapshot) in [("Bass to Other", asOther), ("as names Roots now", anotherAs)] {
      let now = try entry(.bass(.walking), .fill, in: try fillMenu(snapshot, trackId: 1, lineage: "A").entries)
      XCTAssertEqual(now.id, walkingRow.id, what)
      XCTAssertEqual(now.take, walkingRow.take, what)
      XCTAssertEqual(now.chordIds, walkingRow.chordIds, what)
      XCTAssertEqual(now.scope, walkingRow.scope, what)
      XCTAssertNotEqual(now, walkingRow, what)
    }
  }

  func testAFillClickStillSendsAfterARefusedTakeChanged() throws {
    let snapshot = try fixture(filling(2, as: ("bass", "riff", 2, 64), on: 1))
    let drawn = try fillMenu(snapshot, trackId: 1).entries
    let refused: [GeneratePattern: Int] = [.bass(.riff): 9, .bass(.roots): 1]
    for entry in drawn {
      XCTAssertNotNil(command(entry, in: snapshot, refused: refused), entry.title)
    }
    XCTAssertEqual(command(try entry(.bass(.riff), .fill, in: drawn), in: snapshot, refused: refused)?["variation"] as? Int, 0)
    XCTAssertEqual(command(try XCTUnwrap(drawn.first), in: snapshot, refused: refused)?["variation"] as? Int, 2,
                   "the as-before row, first, sends its take")
  }

  func testARefusedFillRemembersNothing() throws {
    let fill = try fillMenu(try fixture(filling(2, as: ("bass", "riff", 2, 64), on: 1)), trackId: 1)
    XCTAssertEqual(Set(fill.entries.map(\.kind)), [.fill, .fillAsBefore])
    for entry in fill.entries {
      for result in [GenerateOutcome.applied, .unchanged, .refused, .otherDocument, .noReply] {
        XCTAssertNil(result.refusedTake(for: entry), "\(entry.title), \(result)")
      }
    }
  }

  func testFillRevealAnchorsAreTheChordsWithoutNotesBefore() throws {
    // snapshot-fill.json: Bass 1 owns chords 1-4; Other 3 one note on chord 1 ringing through chord 2.
    let before = try load("snapshot-fill.json")
    let bassRow = try XCTUnwrap(try fillMenu(before, trackId: 1).asBefore)
    XCTAssertEqual(GenerateOptions.revealAnchors(for: bassRow, before: before), [5, 6])
    let otherRow = try entry(.lead(.motif), .fill, in: try fillMenu(before, trackId: 3).entries)
    let anchors = GenerateOptions.revealAnchors(for: otherRow, before: before)
    XCTAssertEqual(anchors, [2, 3, 4, 5, 6], "chord 2 rings, is not filled, and still has no note of its own after")
    // snapshot-tracks.json: Bass's dashed note keeps chord 3; Lead owns 1 and 4.
    let tracks = try fixture()
    XCTAssertEqual(GenerateOptions.revealAnchors(for: try fillMenu(tracks, trackId: 1).entries[0], before: tracks), [4])
    XCTAssertEqual(GenerateOptions.revealAnchors(for: try fillMenu(tracks, trackId: 2).entries[0], before: tracks), [2, 3])
    // After the fill, the Other track's notes on 3-6 are exactly those anchored to the reveal's chords.
    let after = try load("snapshot-fill.json", track(3) { track in
      var notes = track["notes"] as! [String: [Any]]
      for (id, pitch, start, anchor) in [(40, 45, 7680, 3), (41, 50, 11520, 4), (42, 43, 15360, 5), (43, 48, 19200, 6)] {
        for (key, value) in [("id", id), ("pitch", pitch), ("start", start), ("length", 960), ("velocity", 100),
                             ("anchor", anchor), ("offset", 0)] as [(String, Any)] {
          notes[key]!.append(value)
        }
        notes["active"]!.append(true)
      }
      track["notes"] = notes
    })
    let written = try XCTUnwrap(after.track(id: 3)).notes
    XCTAssertEqual(RollNoteSpan(notes: written, anchors: anchors), RollNoteSpan(pitches: 43...50, firstStart: 7680),
                   "the new notes only: the old one (pitch 60 at 0) is anchored to chord 1")
    // A Replace entry still reveals its own chords (the selection's, every chord's).
    let replace = try menu(tracks, trackId: 1)
    XCTAssertEqual(GenerateOptions.revealAnchors(for: replace.groups[0].entries[0], before: tracks), [2, 3])
    XCTAssertNil(GenerateOptions.revealAnchors(for: replace.groups[1].entries[0], before: tracks))
  }

  // MARK: - Keep a note (keep a note design K3, K5, K7; plan D19, D24, D25)

  func testTheOtherTracksNestedListsPlaceKeepANoteTheSame() throws {
    let menu = try menu(try fixture(both(role("other", of: 2), filling(2, on: 2))), trackId: 2)
    let fill = try XCTUnwrap(menu.fill)
    for sections in menu.groups.map(\.sections) + [fill.sections] {
      XCTAssertEqual(sections[0].entries.map(\.pattern), GenerateOptions.leadPatterns.map(GeneratePattern.lead))
      XCTAssertEqual(sections[1].entries.map(\.pattern), GenerateOptions.bassPatterns.map(GeneratePattern.bass))
      XCTAssertEqual(Array(shape(sections[0].items)[2...4]), ["Held tone", "Keep a note", "Colour tone"],
                     "Lead line: right after Held tone")
      XCTAssertEqual(Array(shape(sections[1].items)[1...3]), ["Root pulse", "Keep a note", "Root–fifth"],
                     "Bass line: right after Root pulse")
    }
  }

  func testTheTickedKeepANoteNamesItsTake() throws {
    for (family, trackId, pattern) in [("bass", 1, GeneratePattern.bass(.keepANote)),
                                       ("lead", 2, GeneratePattern.lead(.keepANote))] {
      for (take, name) in [(0, "Held"), (1, "Pulses")] {
        let snapshot = try fixture(all(record(family, "keepANote", take: take, of: 2, on: trackId),
                                       taken([family: ["keepANote": take]], on: trackId),
                                       recent([(family, "keepANote", take, 2)], on: trackId),
                                       filling(1, as: (family, "keepANote", take, 2), on: trackId)))
        let menu = try menu(snapshot, trackId: trackId)
        for group in menu.groups {
          let row = try entry(pattern, in: group.entries)
          XCTAssertTrue(row.isTicked)
          XCTAssertEqual(row.title, "Keep a note · \(name) · take \(take + 1) of 2", family)
          XCTAssertEqual(row.menuTitle, row.title, family)
          XCTAssertEqual(row.accessibilityLabel, "Keep a note, \(name), take \(take + 1) of 2, wrote the current notes",
                         family)
          // Every other place keeps the form every pattern has (plan D24).
          XCTAssertEqual(group.again?.title, "Write Keep a note take \(take + 1) again")
          XCTAssertEqual(group.previous?.title, "Back to Keep a note take \(2 - take)")
          XCTAssertEqual(group.recent.map(\.title), ["Keep a note · take \(take + 1)"])
          XCTAssertEqual(group.recent.map(\.accessibilityLabel),
                         ["Keep a note · take \(take + 1), wrote the current notes"])
        }
        let fill = try XCTUnwrap(menu.fill)
        XCTAssertEqual(fill.asBefore?.title, "Keep a note, take \(take + 1), as before")
        XCTAssertEqual(try entry(pattern, .fill, in: fill.entries).menuTitle, "Keep a note", "a Fill row has no tick")
      }
      let unticked = try entry(pattern, in: try menu(try fixture(), trackId: trackId).groups[0].entries)
      XCTAssertEqual(unticked.title, "Keep a note")
      XCTAssertEqual(unticked.accessibilityLabel, "Keep a note")
    }
    // Another two-take pattern has no names.
    let colour = try fixture(record("lead", "colourTone", take: 1, of: 2, on: 2))
    XCTAssertEqual(try entry(.lead(.colourTone), in: try menu(colour, trackId: 2).groups[0].entries).title,
                   "Colour tone · take 2 of 2")
    XCTAssertNil(GenerateOptions.takeName(.lead(.keepANote), take: 2), "no third take, no name")
  }

  /// `snapshot` through the tracks fixture's JSON text: track `trackId` with `fill` exactly `json`.
  private func fillText(_ json: String, on trackId: Int, _ patch: @escaping Patch = { _ in }) throws -> Snapshot {
    let fill = try JSONSerialization.jsonObject(with: Data(json.utf8))
    return try fixture(both(track(trackId) { $0["fill"] = fill }, patch))
  }

  func testFillLeavesKeepANoteOutWhenItWouldWriteNothing() throws {
    func asJSON(_ family: String, _ pattern: String, _ count: Int) -> String {
      #""as":{"family":"\#(family)","pattern":"\#(pattern)","take":0,"takeCount":\#(count)}"#
    }
    for (family, trackId, pattern, other) in [
      ("bass", 1, GeneratePattern.bass(.keepANote), "riff"), ("lead", 2, GeneratePattern.lead(.keepANote), "motif"),
    ] {
      let count = GenerateOptions.items(pattern.family, scope: .emptyChords(1), chordIds: [], trackId: trackId,
                                        takes: GenerateTrackTakes(), refused: [:], sevenths: false, lineage: "")
        .flatMap(\.entries).count
      // False: neither the pattern row nor an "as before" naming it.
      let without = try fillText(#"{"chords":1,"keepANote":false,\#(asJSON(family, "keepANote", 2))}"#, on: trackId)
      let menuWithout = try menu(without, trackId: trackId)
      let fill = try XCTUnwrap(menuWithout.fill, "the other patterns stay, so Fill does")
      XCTAssertEqual(fill.title, "Fill the empty chord", "the count is the engine's, unchanged")
      XCTAssertFalse(fill.entries.contains { $0.pattern == pattern }, "\(family): no Keep a note row in Fill")
      XCTAssertNil(fill.asBefore, "\(family): no \"Keep a note, as before\"")
      XCTAssertEqual(fill.entries.count, count - 1, "\(family): nothing else goes")
      XCTAssertNoThrow(try entry(pattern, in: menuWithout.groups[0].entries), "Replace still offers it")
      // Another pattern's "as before" stays.
      let otherAs = try fillText(#"{"chords":1,"keepANote":false,\#(asJSON(family, other, 64))}"#, on: trackId)
      XCTAssertNotNil(try fillMenu(otherAs, trackId: trackId).asBefore, "\(family): \(other)'s row stays")
      // True and no member keep both.
      for (what, member) in [("true", #""keepANote":true,"#), ("no member", "")] {
        let with = try fillText(#"{"chords":1,\#(member)\#(asJSON(family, "keepANote", 2))}"#, on: trackId)
        let fill = try fillMenu(with, trackId: trackId)
        XCTAssertEqual(fill.asBefore?.pattern, pattern, "\(family), \(what)")
        XCTAssertTrue(fill.entries.contains { $0.pattern == pattern && $0.kind == .fill }, "\(family), \(what)")
        XCTAssertEqual(fill.entries.count, count + 1, "\(family), \(what)")
      }
    }
    // The Other track's two lists.
    let other = try fillMenu(try fillText(#"{"chords":1,"keepANote":false}"#, on: 2, role("other", of: 2)), trackId: 2)
    XCTAssertEqual(other.sections.map { $0.entries.count }, [11, 9], "gone from Lead line and from Bass line")
    XCTAssertFalse(other.entries.contains { $0.title.hasPrefix("Keep a note") })
    // A row drawn while Fill offered it, clicked once it would write nothing: dropped.
    let offered = try fillText(#"{"chords":1,"keepANote":true}"#, on: 1)
    let row = try entry(.bass(.keepANote), .fill, in: try fillMenu(offered, trackId: 1).entries)
    XCTAssertNotNil(command(row, in: offered))
    XCTAssertNil(command(row, in: try fillText(#"{"chords":1,"keepANote":false}"#, on: 1)))
  }

  // MARK: - Add sevenths

  func testAddSeventhsIsStoredUnderItsOwnKey() {
    XCTAssertEqual(GenerateSevenths.storageKey, "chordlab.generateSevenths")
    XCTAssertNotEqual(GenerateSevenths.storageKey, GuideDisplay.storageKey)
    XCTAssertFalse(GenerateEntry(pattern: .bass(.roots), scope: .everyChord, trackId: 1).sevenths, "off by default")
  }
}
