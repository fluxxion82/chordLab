import CoreGraphics
import XCTest
@testable import ChordLabUICore

/// The roll toolbar's Generate menu (UI/Core/GenerateOptions.swift, tracks design D14, D16, D22, plan Tasks 23 and 27;
/// generators design G10, G11, G12): the nine bass and eleven lead patterns, the families a track's role offers, the
/// takes of Motif, Pentatonic riff and Riff, the submenus, the Add sevenths switch, the scope from the chord selection,
/// the `generateBass` and `generateLead` commands, availability, the Walking note about Loop, the menu model the view
/// renders and the click-time check.
///
/// The snapshot-tracks fixture: chords 1 (C), 2 (Am), 3 (F), 4 (G7) in strip order, chords [2, 3] selected, Loop on;
/// tracks Bass (1) and Lead (2).
final class GenerateOptionsTests: XCTestCase {
  private func fixture(_ patch: (inout [String: Any]) -> Void = { _ in }) throws -> Snapshot {
    let url = try SnapshotTests.fixturesDirectory().appendingPathComponent("snapshot-tracks.json")
    var object = try XCTUnwrap(try JSONSerialization.jsonObject(with: Data(contentsOf: url)) as? [String: Any])
    patch(&object)
    return try JSONDecoder().decode(Snapshot.self, from: JSONSerialization.data(withJSONObject: object))
  }

  /// The chord selection `ids` (anchor the last one), or none for an empty array.
  private func selecting(_ ids: [Int]) -> (inout [String: Any]) -> Void {
    { object in
      object["selectedEventIds"] = ids
      object["selectedEventId"] = ids.last.map { $0 as Any } ?? NSNull()
    }
  }

  /// Track `trackId`'s role set to `role` (the fixture's tracks: Bass 1, Lead 2).
  private func role(_ role: String, of trackId: Int) -> (inout [String: Any]) -> Void {
    { object in
      var tracks = object["tracks"] as! [[String: Any]]
      let i = tracks.firstIndex { ($0["id"] as? Int) == trackId }!
      tracks[i]["role"] = role
      object["tracks"] = tracks
    }
  }

  private func both(_ a: @escaping (inout [String: Any]) -> Void,
                    _ b: @escaping (inout [String: Any]) -> Void) -> (inout [String: Any]) -> Void {
    { object in a(&object); b(&object) }
  }

  private func emptyProgression(_ object: inout [String: Any]) {
    object["events"] = [Any]()
    object["selectedEventIds"] = [Int]()
    object["selectedEventId"] = NSNull()
  }

  /// The menu of track `trackId` in `snapshot` with its role from the snapshot: `take` is the Motif take (every other
  /// take 0) unless `takes` is given; `sevenths` the Add sevenths switch.
  private func menu(_ snapshot: Snapshot, trackId: Int, take: Int = 0, takes given: GenerateTakes? = nil,
                    sevenths: Bool = false, lineage: String = "") throws -> GenerateMenu {
    let track = try XCTUnwrap(snapshot.track(id: trackId))
    return GenerateOptions.menu(snapshot, trackId: trackId, role: track.role, takes: given ?? takes(take),
                                sevenths: sevenths, lineage: lineage)
  }

  /// A `GenerateTakes` whose Motif take is `motif`, Pentatonic riff take `pentatonic` and Riff take `riff`.
  private func takes(_ motif: Int, pentatonic: Int = 0, riff: Int = 0) -> GenerateTakes {
    var takes = GenerateTakes()
    takes.set(motif, for: .lead(.motif))
    takes.set(pentatonic, for: .lead(.pentatonicRiff))
    takes.set(riff, for: .bass(.riff))
    return takes
  }

  /// The entry of `pattern` in `entries`: the next take's when `another`.
  private func entry(_ pattern: GeneratePattern, another: Bool = false, in entries: [GenerateEntry],
                     file: StaticString = #filePath, line: UInt = #line) throws -> GenerateEntry {
    try XCTUnwrap(entries.first { $0.pattern == pattern && $0.isAnotherTake == another }, "\(pattern)",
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

  /// The nine bass patterns' titles, in menu order (generators design G10).
  private let bassPatternTitles = ["Roots", "Root pulse", "Root–fifth", "Root–fifth–seventh", "Octaves", "Arpeggio",
                                   "Walking", "Follow feel", "Riff"]

  /// The titles of a Bass menu's entries, flat, in menu order: eight patterns, then the Riff submenu (the next take,
  /// then the current take `riff`).
  private func bassTitles(riff: Int = 0) -> [String] {
    Array(bassPatternTitles.dropLast())
      + ["Riff, next take (\(GenerateOptions.nextTake(after: riff) + 1) of 64)", "Riff, take \(riff + 1) of 64"]
  }

  /// The titles of a Lead menu's entries, flat, in menu order: the Motif submenu and the Pentatonic riff submenu (each
  /// the next take, then the current take), three entries, the Arpeggio submenu's four, two entries.
  private func leadTitles(take: Int, pentatonic: Int = 0) -> [String] {
    ["Motif, next take (\(GenerateOptions.nextTake(after: take) + 1) of 64)", "Motif, take \(take + 1) of 64",
     "Pentatonic riff, next take (\(GenerateOptions.nextTake(after: pentatonic) + 1) of 64)",
     "Pentatonic riff, take \(pentatonic + 1) of 64",
     "Held tone", "Colour tone", "Guide tones",
     "Arpeggio, up", "Arpeggio, down", "Arpeggio, up and down", "Arpeggio, broken",
     "Stepwise", "Follow feel"]
  }

  // MARK: - Patterns

  func testTheNineBassPatternsInMenuOrderWithTheirWireNamesAndTitles() {
    XCTAssertEqual(GenerateOptions.bassPatterns.map(\.rawValue),
                   ["roots", "rootPulse", "rootFifth", "rootFifthSeventh", "octaves", "arpeggio", "walking",
                    "followFeel", "riff"],
                   "the menu's order (G10); the engine's bassPatternName strings (json_api.h)")
    XCTAssertEqual(GenerateOptions.bassPatterns.map(\.title), bassPatternTitles)
  }

  func testTheElevenLeadPatternsInMenuOrderWithTheirWireNamesAndTitles() {
    XCTAssertEqual(GenerateOptions.leadPatterns.map(\.rawValue),
                   ["motif", "pentatonicRiff", "heldTone", "colourTone", "guideTones", "arpeggio", "arpeggioDown",
                    "arpeggioUpDown", "arpeggioBroken", "stepwise", "followFeel"],
                   "Motif first (the suggested starting point), the menu's order (G10); the engine's leadPatternName "
                     + "strings")
    XCTAssertEqual(GenerateOptions.leadPatterns.map(\.title),
                   ["Motif", "Pentatonic riff", "Held tone", "Colour tone", "Guide tones", "Arpeggio, up",
                    "Arpeggio, down", "Arpeggio, up and down", "Arpeggio, broken", "Stepwise", "Follow feel"])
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

  // MARK: - Takes

  func testTakesWrapAt64() {
    XCTAssertEqual(GenerateOptions.takeCount, 64)
    XCTAssertEqual(GenerateOptions.nextTake(after: 0), 1)
    XCTAssertEqual(GenerateOptions.nextTake(after: 5), 6)
    XCTAssertEqual(GenerateOptions.nextTake(after: 62), 63)
    XCTAssertEqual(GenerateOptions.nextTake(after: 63), 0, "63 wraps to 0")
    XCTAssertEqual(GenerateOptions.take(64), 0)
    XCTAssertEqual(GenerateOptions.take(-1), 63)
    XCTAssertEqual(GenerateOptions.take(130), 2)
  }

  func testATracksTakeLivesInItsRollViewStateDefaultZero() {
    var state = RollViewState()
    XCTAssertEqual(state.takes.take(for: .lead(.motif)), 0)
    state.takes.set(63, for: .lead(.motif))
    XCTAssertEqual(state.takes.take(for: .lead(.motif)), 63)
    state.takes.set(64, for: .lead(.motif))
    XCTAssertEqual(state.takes.take(for: .lead(.motif)), 0, "kept in 0…63")
    state.takes.set(-1, for: .lead(.motif))
    XCTAssertEqual(state.takes.take(for: .lead(.motif)), 63)
    var states = RollViewStates()
    XCTAssertEqual(states[2].takes.take(for: .lead(.motif)), 0, "a track without an entry reads take 0")
    let timing = RollTiming(ticksPerBeat: 960, barTicks: 3840, endTick: 15360, minNoteTicks: 30)
    states.edit(trackId: 2, timing: timing) { state, _, _ in state.takes.set(5, for: .lead(.motif)) }
    XCTAssertEqual(states[2].takes.take(for: .lead(.motif)), 5)
    XCTAssertEqual(states[1].takes.take(for: .lead(.motif)), 0, "per track")
  }

  func testGenerateTakesStartAtZeroAndKeepEveryTakeIn0To63() {
    var takes = GenerateTakes()
    XCTAssertEqual(takes.take(for: .lead(.motif)), 0, "all take patterns start at 0")
    XCTAssertEqual(takes, GenerateTakes())
    takes.set(63, for: .lead(.motif))
    XCTAssertEqual(takes.take(for: .lead(.motif)), 63)
    takes.set(64, for: .lead(.motif))
    XCTAssertEqual(takes.take(for: .lead(.motif)), 0, "64 reduces to 0")
    takes.set(-1, for: .lead(.motif))
    XCTAssertEqual(takes.take(for: .lead(.motif)), 63, "-1 reduces to 63")
    takes.set(0, for: .lead(.motif))
    XCTAssertEqual(takes, GenerateTakes(), "a take of 0 is the same value as never set")
    takes.set(Int.max, for: .lead(.motif))
    XCTAssertEqual(takes.take(for: .lead(.motif)), 63, "Int.max = 2^63 - 1 = 63 modulo 64")
    takes.set(Int.min, for: .lead(.motif))
    XCTAssertEqual(takes.take(for: .lead(.motif)), 0, "Int.min = -2^63 = 0 modulo 64")
  }

  /// Every pattern of either family.
  private let allPatterns = BassPattern.allCases.map(GeneratePattern.bass)
    + LeadPattern.allCases.map(GeneratePattern.lead)

  func testTheTakePatternsAreRiffMotifAndPentatonicRiff() {
    XCTAssertEqual(Set(allPatterns.filter(\.hasTakes)), [.bass(.riff), .lead(.motif), .lead(.pentatonicRiff)],
                   "generators design G11, G12: the engine accepts a variation for these three only")
  }

  func testEachTakePatternKeepsItsOwnTakeInOneValue() {
    var takes = GenerateTakes()
    takes.set(3, for: .lead(.motif))
    takes.set(10, for: .lead(.pentatonicRiff))
    takes.set(-2, for: .bass(.riff))
    XCTAssertEqual(takes.take(for: .lead(.motif)), 3)
    XCTAssertEqual(takes.take(for: .lead(.pentatonicRiff)), 10)
    XCTAssertEqual(takes.take(for: .bass(.riff)), 62, "-2 reduces to 62")
    takes.set(64, for: .lead(.pentatonicRiff))
    XCTAssertEqual(takes.take(for: .lead(.pentatonicRiff)), 0)
    XCTAssertEqual(takes.take(for: .lead(.motif)), 3, "a set for one pattern leaves the others")
    XCTAssertEqual(takes.take(for: .bass(.riff)), 62)
  }

  func testAPatternWithoutTakesReadsZeroAndASetForItChangesNothing() {
    var takes = GenerateTakes()
    takes.set(5, for: .lead(.motif))
    takes.set(6, for: .lead(.pentatonicRiff))
    takes.set(7, for: .bass(.riff))
    let before = takes
    for pattern in allPatterns.filter({ !$0.hasTakes }) {
      XCTAssertEqual(takes.take(for: pattern), 0, pattern.title)
      takes.set(7, for: pattern)
      XCTAssertEqual(takes.take(for: pattern), 0, "\(pattern.title): a set changes nothing")
      XCTAssertEqual(takes, before, pattern.title)
    }
  }

  func testTheMotifEntriesShowTheTakeTheyWrite() throws {
    let snapshot = try fixture(selecting([]))
    for (take, title, nextTitle, next) in [(0, "Motif, take 1 of 64", "Motif, next take (2 of 64)", 1),
                                           (5, "Motif, take 6 of 64", "Motif, next take (7 of 64)", 6),
                                           (63, "Motif, take 64 of 64", "Motif, next take (1 of 64)", 0)] {
      // The Motif submenu holds the next take first, then the current take (generators design G10).
      let entries = try menu(snapshot, trackId: 2, take: take).groups[0].entries
      XCTAssertEqual(entries[1].title, title)
      XCTAssertEqual(entries[1].take, take, "plain Motif rewrites the current take")
      XCTAssertFalse(entries[1].isAnotherTake)
      XCTAssertNil(entries[1].takeAfterSending, "plain Motif leaves the track's take alone")
      XCTAssertEqual(entries[0].title, nextTitle, "named by the take it writes; after 64 comes 1")
      XCTAssertEqual(entries[0].take, next, "another take writes take + 1, wrapping 63 to 0")
      XCTAssertTrue(entries[0].isAnotherTake)
      XCTAssertEqual(entries[0].takeAfterSending, next, "and makes it the track's take")
      XCTAssertEqual(try json(entries[1].command),
                     #"{"cmd":"generateLead","pattern":"motif","trackId":2,"variation":\#(take)}"#)
      XCTAssertEqual(try json(entries[0].command),
                     #"{"cmd":"generateLead","pattern":"motif","trackId":2,"variation":\#(next)}"#)
      for entry in entries where !entry.pattern.hasTakes {
        XCTAssertNil(entry.take, "\(entry.title) carries no take")
        XCTAssertNil(entry.command["variation"], "\(entry.title) sends no variation")
      }
    }
  }

  func testEachTakePatternHasItsOwnTake() throws {
    // An Other track offers all three take patterns; each entry reads its own pattern's take.
    let snapshot = try fixture(both(selecting([]), role("other", of: 2)))
    let entries = try menu(snapshot, trackId: 2, takes: takes(3, pentatonic: 10, riff: 0)).groups[0].entries
    XCTAssertEqual(try entry(.lead(.motif), in: entries).title, "Motif, take 4 of 64")
    XCTAssertEqual(try entry(.lead(.pentatonicRiff), in: entries).title, "Pentatonic riff, take 11 of 64")
    XCTAssertEqual(try entry(.bass(.riff), in: entries).title, "Riff, take 1 of 64")
    XCTAssertEqual(try entry(.lead(.motif), another: true, in: entries).title, "Motif, next take (5 of 64)")
    XCTAssertEqual(try entry(.lead(.pentatonicRiff), another: true, in: entries).title,
                   "Pentatonic riff, next take (12 of 64)")
    XCTAssertEqual(try entry(.bass(.riff), another: true, in: entries).title, "Riff, next take (2 of 64)")
    XCTAssertEqual(try entry(.lead(.pentatonicRiff), in: entries).command["variation"] as? Int, 10)
    XCTAssertEqual(try entry(.bass(.riff), another: true, in: entries).command["variation"] as? Int, 1)
    XCTAssertEqual(try entry(.bass(.riff), another: true, in: entries).takeAfterSending, 1)
    XCTAssertNil(try entry(.bass(.riff), in: entries).takeAfterSending, "the current take leaves the track's take")
  }

  func testATakeEntrysMenuTitleIsTheShortFormAndItsTitleTheFullOne() throws {
    let entries = try menu(try fixture(selecting([])), trackId: 1, takes: takes(0, riff: 2)).groups[0].entries
    let next = try entry(.bass(.riff), another: true, in: entries), current = try entry(.bass(.riff), in: entries)
    XCTAssertEqual(next.title, "Riff, next take (4 of 64)")
    XCTAssertEqual(next.menuTitle, "Next take (4 of 64)")
    XCTAssertEqual(current.title, "Riff, take 3 of 64")
    XCTAssertEqual(current.menuTitle, "Take 3 of 64")
    for entry in entries where !entry.pattern.hasTakes {
      XCTAssertEqual(entry.menuTitle, entry.title, "a top-level entry shows its title")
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
    assertCommand(command, ["cmd": "generateBass", "trackId": 1, "pattern": "walking"])
    XCTAssertNil(command["scope"], "absent, never an empty array")
    XCTAssertNil(command["baseRevision"], "generateBass takes no baseRevision")
    XCTAssertNil(command["variation"])
  }

  func testTheBassCommandForASelectionCarriesItsIds() throws {
    assertCommand(GenerateOptions.command(trackId: 1, pattern: .walking, scope: .chords([3, 5])),
                  ["cmd": "generateBass", "trackId": 1, "pattern": "walking", "scope": [3, 5]])
    assertCommand(GenerateOptions.command(trackId: 2, pattern: .rootFifth, scope: .chords([4])),
                  ["cmd": "generateBass", "trackId": 2, "pattern": "rootFifth", "scope": [4]])
  }

  func testTheBassCommandIsExactlyTheDocumentedJSON() throws {
    XCTAssertEqual(try json(GenerateOptions.command(trackId: 1, pattern: .walking, scope: .chords([3, 5]))),
                   #"{"cmd":"generateBass","pattern":"walking","scope":[3,5],"trackId":1}"#)
  }

  func testEveryLeadPatternsCommandIsExactlyTheDocumentedJSON() throws {
    // Every chord: no scope; variation only on a take pattern (of the first six lead patterns, Motif).
    XCTAssertEqual(try json(GenerateOptions.command(trackId: 2, pattern: .motif, scope: .everyChord, take: 0)),
                   #"{"cmd":"generateLead","pattern":"motif","trackId":2,"variation":0}"#)
    XCTAssertEqual(try json(GenerateOptions.command(trackId: 2, pattern: .motif, scope: .chords([1, 3]), take: 9)),
                   #"{"cmd":"generateLead","pattern":"motif","scope":[1,3],"trackId":2,"variation":9}"#,
                   "the design's example (D22)")
    for (pattern, wire) in [(LeadPattern.heldTone, "heldTone"), (.guideTones, "guideTones"), (.arpeggio, "arpeggio"),
                            (.stepwise, "stepwise"), (.followFeel, "followFeel")] {
      XCTAssertEqual(try json(GenerateOptions.command(trackId: 2, pattern: pattern, scope: .everyChord)),
                     #"{"cmd":"generateLead","pattern":"\#(wire)","trackId":2}"#)
      XCTAssertEqual(try json(GenerateOptions.command(trackId: 3, pattern: pattern, scope: .chords([2, 3]), take: 7)),
                     #"{"cmd":"generateLead","pattern":"\#(wire)","scope":[2,3],"trackId":3}"#,
                     "a take never reaches another pattern (the engine refuses a non-zero variation there)")
    }
  }

  func testEveryEntrysCommandInTheMenu() throws {
    let snapshot = try fixture(role("other", of: 2))
    let menu = try menu(snapshot, trackId: 2, takes: takes(4, pentatonic: 7, riff: 63))
    let lead = menu.groups[0].sections[0].entries.map { try! json($0.command) }
    XCTAssertEqual(lead, [
      #"{"cmd":"generateLead","pattern":"motif","scope":[2,3],"trackId":2,"variation":5}"#,
      #"{"cmd":"generateLead","pattern":"motif","scope":[2,3],"trackId":2,"variation":4}"#,
      #"{"cmd":"generateLead","pattern":"pentatonicRiff","scope":[2,3],"trackId":2,"variation":8}"#,
      #"{"cmd":"generateLead","pattern":"pentatonicRiff","scope":[2,3],"trackId":2,"variation":7}"#,
      #"{"cmd":"generateLead","pattern":"heldTone","scope":[2,3],"trackId":2}"#,
      #"{"cmd":"generateLead","pattern":"colourTone","scope":[2,3],"trackId":2}"#,
      #"{"cmd":"generateLead","pattern":"guideTones","scope":[2,3],"trackId":2}"#,
      #"{"cmd":"generateLead","pattern":"arpeggio","scope":[2,3],"trackId":2}"#,
      #"{"cmd":"generateLead","pattern":"arpeggioDown","scope":[2,3],"trackId":2}"#,
      #"{"cmd":"generateLead","pattern":"arpeggioUpDown","scope":[2,3],"trackId":2}"#,
      #"{"cmd":"generateLead","pattern":"arpeggioBroken","scope":[2,3],"trackId":2}"#,
      #"{"cmd":"generateLead","pattern":"stepwise","scope":[2,3],"trackId":2}"#,
      #"{"cmd":"generateLead","pattern":"followFeel","scope":[2,3],"trackId":2}"#,
    ], "the next take first, then the current take (G10); a variation only for the take patterns")
    let bass = menu.groups[1].sections[1].entries.map { try! json($0.command) }
    XCTAssertEqual(bass, ["roots", "rootPulse", "rootFifth", "rootFifthSeventh", "octaves", "arpeggio", "walking",
                          "followFeel"].map {
      #"{"cmd":"generateBass","pattern":"\#($0)","trackId":2}"#
    } + [#"{"cmd":"generateBass","pattern":"riff","trackId":2,"variation":0}"#,
         #"{"cmd":"generateBass","pattern":"riff","trackId":2,"variation":63}"#],
    "every chord: no scope; a variation only on Riff (63's next take wraps to 0)")
  }

  func testTheNewPatternsCommands() throws {
    assertCommand(GenerateOptions.command(trackId: 1, pattern: .riff, scope: .everyChord, take: 5),
                  ["cmd": "generateBass", "trackId": 1, "pattern": "riff", "variation": 5])
    assertCommand(GenerateOptions.command(trackId: 1, pattern: .riff, scope: .everyChord, take: 5, sevenths: true),
                  ["cmd": "generateBass", "trackId": 1, "pattern": "riff", "variation": 5, "sevenths": true])
    assertCommand(GenerateOptions.command(trackId: 1, pattern: BassPattern.arpeggio, scope: .everyChord, take: 5),
                  ["cmd": "generateBass", "trackId": 1, "pattern": "arpeggio"])
    assertCommand(GenerateOptions.command(trackId: 1, pattern: .rootFifthSeventh, scope: .chords([2]), take: 5),
                  ["cmd": "generateBass", "trackId": 1, "pattern": "rootFifthSeventh", "scope": [2]])
    assertCommand(GenerateOptions.command(trackId: 2, pattern: .pentatonicRiff, scope: .everyChord, take: 0),
                  ["cmd": "generateLead", "trackId": 2, "pattern": "pentatonicRiff", "variation": 0])
    assertCommand(GenerateOptions.command(trackId: 2, pattern: .colourTone, scope: .everyChord, take: 9),
                  ["cmd": "generateLead", "trackId": 2, "pattern": "colourTone"])
    assertCommand(GenerateOptions.command(trackId: 2, pattern: .colourTone, scope: .everyChord, sevenths: true),
                  ["cmd": "generateLead", "trackId": 2, "pattern": "colourTone", "sevenths": true])
    for pattern in [LeadPattern.arpeggioDown, .arpeggioUpDown, .arpeggioBroken] {
      assertCommand(GenerateOptions.command(trackId: 2, pattern: pattern, scope: .chords([1, 3]), take: 9),
                    ["cmd": "generateLead", "trackId": 2, "pattern": pattern.rawValue, "scope": [1, 3]])
    }
    XCTAssertEqual(try json(GenerateOptions.command(trackId: 1, pattern: .riff, scope: .chords([3, 5]), take: 9,
                                                    sevenths: true)),
                   #"{"cmd":"generateBass","pattern":"riff","scope":[3,5],"sevenths":true,"trackId":1,"variation":9}"#)
  }

  func testWithTheSwitchOffNoCommandCarriesSevenths() throws {
    // With Add sevenths off a command is today's dictionary (generators design G12): no `sevenths` key at all.
    for roleName in ["bass", "lead", "other"] {
      let snapshot = try fixture(role(roleName, of: 2))
      let off = try menu(snapshot, trackId: 2, takes: takes(3, pentatonic: 4, riff: 5))
      let on = try menu(snapshot, trackId: 2, takes: takes(3, pentatonic: 4, riff: 5), sevenths: true)
      XCTAssertFalse(off.sevenths, roleName)
      XCTAssertTrue(on.sevenths, roleName)
      let offEntries = off.groups.flatMap(\.entries), onEntries = on.groups.flatMap(\.entries)
      XCTAssertEqual(offEntries.count, onEntries.count, roleName)
      for (a, b) in zip(offEntries, onEntries) {
        XCTAssertFalse(a.sevenths, a.title)
        XCTAssertNil(a.command["sevenths"], "\(roleName) \(a.title): no sevenths key with the switch off")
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
    XCTAssertEqual(none.groups[0].entries.map(\.title), bassTitles())
    XCTAssertEqual(none.groups[0].entries.map(\.pattern),
                   GenerateOptions.bassPatterns.map(GeneratePattern.bass) + [.bass(.riff)],
                   "Riff twice: its next take and its current take")
    XCTAssertEqual(none.groups[0].entries.map(\.scope), Array(repeating: .everyChord, count: 10))
    XCTAssertEqual(none.value, "Replace notes in all 4 chords")
    XCTAssertEqual(none.help, "Generate a bass line on this track, replacing its notes in the chosen chords (one undo step)")

    let partial = try menu(try fixture(), trackId: 1)
    XCTAssertEqual(partial.groups.map(\.title), ["Replace notes in the 2 selected chords", "Replace notes in all 4 chords"],
                   "the same words for every chord, whether or not chords are selected")
    XCTAssertEqual(partial.groups[0].entries.map(\.scope), Array(repeating: .chords([2, 3]), count: 10))
    XCTAssertEqual(partial.groups[1].entries.map(\.scope), Array(repeating: .everyChord, count: 10))
    for group in partial.groups { XCTAssertEqual(group.entries.map(\.title), bassTitles()) }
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
    XCTAssertEqual(none.groups[0].entries.map(\.title), leadTitles(take: 0))
    XCTAssertTrue(none.groups[0].entries.allSatisfy { $0.family == .lead && $0.trackId == 2 })
    XCTAssertNil(none.walkingNote, "no bass patterns, no Walking note")
    XCTAssertEqual(none.value, "Replace notes in all 4 chords")
    XCTAssertEqual(none.help, "Generate a lead line on this track, replacing its notes in the chosen chords (one undo step)")

    let partial = try menu(try fixture(), trackId: 2)
    XCTAssertEqual(partial.groups.map(\.title), ["Replace notes in the 2 selected chords", "Replace notes in all 4 chords"])
    XCTAssertEqual(partial.groups[0].entries.map(\.scope), Array(repeating: .chords([2, 3]), count: 13))
    XCTAssertEqual(partial.groups[1].entries.map(\.scope), Array(repeating: .everyChord, count: 13))
    for group in partial.groups {
      XCTAssertEqual(group.entries.map(\.title), leadTitles(take: 0),
                     "each scope group has both entries of each take pattern")
    }
    XCTAssertNil(partial.walkingNote)
  }

  /// A section's items as plain words: an entry's menu title, or a submenu's title and its entries' menu titles.
  private func shape(_ items: [GenerateMenu.Item]) -> [String] {
    items.map { item in
      switch item {
      case .entry(let entry): return entry.menuTitle
      case .submenu(let title, let entries): return "\(title) > " + entries.map(\.menuTitle).joined(separator: " | ")
      }
    }
  }

  func testTheBassMenuIsEightEntriesThenTheRiffSubmenu() throws {
    let menu = try menu(try fixture(selecting([])), trackId: 1)
    let section = menu.groups[0].sections[0]
    XCTAssertEqual(shape(section.items), ["Roots", "Root pulse", "Root–fifth", "Root–fifth–seventh", "Octaves",
                                          "Arpeggio", "Walking", "Follow feel",
                                          "Riff > Next take (2 of 64) | Take 1 of 64"])
    XCTAssertEqual(section.entries.count, 10)
    guard case .submenu(let title, let riff) = try XCTUnwrap(section.items.last) else {
      return XCTFail("Riff is a submenu")
    }
    XCTAssertEqual(title, "Riff")
    XCTAssertEqual(riff.map(\.take), [1, 0], "the next take first, then the current take")
    XCTAssertEqual(riff.map(\.isAnotherTake), [true, false])
    XCTAssertEqual(riff.map(\.title), ["Riff, next take (2 of 64)", "Riff, take 1 of 64"])
    XCTAssertEqual(riff.map(\.menuTitle), ["Next take (2 of 64)", "Take 1 of 64"])
    XCTAssertEqual(section.entries, section.items.flatMap(\.entries),
                   "the flat view lists every item's entries in order")
  }

  func testTheLeadMenuNestsTheTakePatternsAndTheArpeggios() throws {
    let menu = try menu(try fixture(selecting([])), trackId: 2, takes: takes(2, pentatonic: 63))
    let section = menu.groups[0].sections[0]
    XCTAssertEqual(shape(section.items), [
      "Motif > Next take (4 of 64) | Take 3 of 64",
      "Pentatonic riff > Next take (1 of 64) | Take 64 of 64",
      "Held tone", "Colour tone", "Guide tones",
      "Arpeggio > Up | Down | Up and down | Broken",
      "Stepwise", "Follow feel",
    ])
    XCTAssertEqual(section.entries.count, 13)
    XCTAssertEqual(section.entries.map(\.title), leadTitles(take: 2, pentatonic: 63))
    XCTAssertEqual(Set(section.items.map(\.id)).count, section.items.count, "items are distinct within a section")
  }

  func testAnOtherTracksMenuNestsBothFamiliesLeadFirst() throws {
    for snapshot in [try fixture(both(selecting([]), role("other", of: 2))), try fixture(role("other", of: 2))] {
      let menu = try menu(snapshot, trackId: 2, take: 2)
      XCTAssertEqual(menu.families, [.lead, .bass])
      XCTAssertTrue(menu.nestsFamilies, "two families: each in its submenu")
      for group in menu.groups {
        XCTAssertEqual(group.sections.map(\.family), [.lead, .bass])
        XCTAssertEqual(group.sections.map(\.title), ["Lead line", "Bass line"])
        XCTAssertEqual(group.sections[0].entries.map(\.title), leadTitles(take: 2))
        XCTAssertEqual(group.sections[1].entries.map(\.title), bassTitles())
        XCTAssertEqual(group.entries.count, 23, "thirteen lead entries and ten bass entries")
        XCTAssertEqual(shape(group.sections[1].items).last, "Riff > Next take (2 of 64) | Take 1 of 64")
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
    XCTAssertEqual(one.groups[0].entries.map(\.scope), Array(repeating: .chords([4]), count: 23))
  }

  func testAnUnknownRoleReadsAsOther() throws {
    let snapshot = try fixture(role("drums", of: 2))
    XCTAssertEqual(snapshot.track(id: 2)?.role, .other)
    XCTAssertEqual(try menu(snapshot, trackId: 2).families, [.lead, .bass])
  }

  func testEntryIdsAreUniqueAcrossGroupsAndFamilies() throws {
    let ids = try menu(try fixture(role("other", of: 2)), trackId: 2).groups.flatMap { $0.entries.map(\.id) }
    XCTAssertEqual(ids.count, 46, "two groups of 13 lead and 10 bass entries")
    XCTAssertEqual(Set(ids).count, 46)
    let lead = try menu(try fixture(), trackId: 2).groups.flatMap { $0.entries.map(\.id) }
    XCTAssertEqual(Set(lead).count, 26)
    let bass = try menu(try fixture(), trackId: 1).groups.flatMap { $0.entries.map(\.id) }
    XCTAssertEqual(Set(bass).count, 20)
    for group in try menu(try fixture(role("other", of: 2)), trackId: 2).groups {
      XCTAssertEqual(Set(group.sections.map(\.id)).count, 2)
    }
    // Items too (an entry or a submenu each): per group 8 of the lead family (two take submenus, the Arpeggio
    // submenu and five entries) and 9 of the bass family (eight entries and the Riff submenu).
    let items = try menu(try fixture(role("other", of: 2)), trackId: 2).groups
      .flatMap { $0.sections.flatMap { $0.items.map(\.id) } }
    XCTAssertEqual(items.count, 34)
    XCTAssertEqual(Set(items).count, 34)
  }

  func testEntriesCarryTheTrackAndLineage() throws {
    let menu = try menu(try fixture(), trackId: 2, take: 3, lineage: "A")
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
    XCTAssertEqual(try json(GenerateOptions.command(for: try entry(.bass(.walking), in: bass.groups[0].entries),
                                                    in: snapshot, takes: takes(0), sevenths: false, lineage: "")),
                   #"{"cmd":"generateBass","pattern":"walking","scope":[2,3],"trackId":1}"#)
    XCTAssertEqual(try json(GenerateOptions.command(for: bass.groups[1].entries[0], in: snapshot, takes: takes(0),
                                                    sevenths: false, lineage: "")),
                   #"{"cmd":"generateBass","pattern":"roots","trackId":1}"#)
    let lead = try menu(snapshot, trackId: 2, take: 5)
    XCTAssertEqual(try json(GenerateOptions.command(for: try entry(.lead(.motif), in: lead.groups[0].entries),
                                                    in: snapshot, takes: takes(5), sevenths: false, lineage: "")),
                   #"{"cmd":"generateLead","pattern":"motif","scope":[2,3],"trackId":2,"variation":5}"#)
    XCTAssertEqual(try json(GenerateOptions.command(for: try entry(.lead(.motif), another: true,
                                                                   in: lead.groups[1].entries),
                                                    in: snapshot, takes: takes(5), sevenths: false, lineage: "")),
                   #"{"cmd":"generateLead","pattern":"motif","trackId":2,"variation":6}"#)
    XCTAssertEqual(try json(GenerateOptions.command(for: try entry(.lead(.arpeggio), in: lead.groups[1].entries),
                                                    in: snapshot, takes: takes(5), sevenths: false, lineage: "")),
                   #"{"cmd":"generateLead","pattern":"arpeggio","trackId":2}"#)
    let on = try menu(snapshot, trackId: 1, takes: takes(0, riff: 5), sevenths: true)
    XCTAssertEqual(try json(GenerateOptions.command(for: try entry(.bass(.riff), in: on.groups[1].entries),
                                                    in: snapshot, takes: takes(0, riff: 5), sevenths: true,
                                                    lineage: "")),
                   #"{"cmd":"generateBass","pattern":"riff","sevenths":true,"trackId":1,"variation":5}"#)
  }

  func testARoleChangeWhileTheMenuIsOpenDropsTheClick() throws {
    // The menu was drawn for Lead track 2; the track became Bass (the Role submenu, an undo) before the click.
    let asLead = try fixture()
    let lead = try menu(asLead, trackId: 2)
    let asBass = try fixture(role("bass", of: 2))
    for entry in lead.groups.flatMap(\.entries) {
      XCTAssertNotNil(GenerateOptions.command(for: entry, in: asLead, takes: takes(0),
                                              sevenths: false, lineage: ""), entry.title)
      XCTAssertNil(GenerateOptions.command(for: entry, in: asBass, takes: takes(0), sevenths: false, lineage: ""),
                   "\(entry.title): a lead entry on a track that is Bass now sends nothing")
    }
    // A Bass track's entries once it is Lead.
    let bass = try menu(asLead, trackId: 1)
    let bassNowLead = try fixture(role("lead", of: 1))
    for entry in bass.groups.flatMap(\.entries) {
      XCTAssertNil(GenerateOptions.command(for: entry, in: bassNowLead, takes: takes(0),
                                           sevenths: false, lineage: ""), entry.title)
    }
    // An Other track's bass entries once it is Lead, its lead entries once it is Bass.
    let other = try menu(try fixture(role("other", of: 2)), trackId: 2)
    let otherBass = other.groups[0].sections[1].entries, otherLead = other.groups[0].sections[0].entries
    XCTAssertTrue(otherBass.allSatisfy { GenerateOptions.command(for: $0, in: asLead, takes: takes(0),
                                                                 sevenths: false, lineage: "") == nil })
    XCTAssertTrue(otherLead.allSatisfy { GenerateOptions.command(for: $0, in: asBass, takes: takes(0),
                                                                 sevenths: false, lineage: "") == nil })
    // Other to Lead keeps the lead family offered: an Other menu's lead entry still sends exactly what it said.
    XCTAssertTrue(otherLead.allSatisfy { GenerateOptions.command(for: $0, in: asLead, takes: takes(0),
                                                                 sevenths: false, lineage: "") != nil },
                  "Other to Lead: the lead family is still offered, the lead entry sends")
    // Lead to Other likewise: a Lead menu's entry clicked after the role became Other is still sent.
    let asOther = try fixture(role("other", of: 2))
    for entry in lead.groups.flatMap(\.entries) {
      XCTAssertNotNil(GenerateOptions.command(for: entry, in: asOther, takes: takes(0), sevenths: false, lineage: ""),
                      "Lead to Other: \(entry.title) is still offered")
    }
  }

  func testATakeChangeWhileTheMenuIsOpenDropsTheMotifEntries() throws {
    let snapshot = try fixture(selecting([]))
    let entries = try menu(snapshot, trackId: 2, take: 3).groups[0].entries
    XCTAssertNotNil(GenerateOptions.command(for: entries[0], in: snapshot, takes: takes(3),
                                            sevenths: false, lineage: ""))
    XCTAssertNotNil(GenerateOptions.command(for: entries[1], in: snapshot, takes: takes(3),
                                            sevenths: false, lineage: ""))
    // The Motif submenu: the next take (entries[0]), then the current take (entries[1]).
    XCTAssertNil(GenerateOptions.command(for: entries[1], in: snapshot, takes: takes(4), sevenths: false, lineage: ""),
                 "Motif, take 4 after the take became 5 elsewhere: the entry no longer describes it")
    XCTAssertNil(GenerateOptions.command(for: entries[0], in: snapshot, takes: takes(4), sevenths: false, lineage: ""),
                 "another take would write take 5 again")
    for entry in entries.dropFirst(2) {
      XCTAssertNotNil(GenerateOptions.command(for: entry, in: snapshot, takes: takes(4), sevenths: false, lineage: ""),
                      "\(entry.title) does not depend on the Motif take")
    }
  }

  func testASwitchChangeWhileTheMenuIsOpenDropsTheClick() throws {
    // Generators design G11 (made exact while planning): an entry carries the switch it was drawn with.
    for roleName in ["bass", "lead", "other"] {
      let snapshot = try fixture(role(roleName, of: 2))
      for drawn in [false, true] {
        let entries = try menu(snapshot, trackId: 2, sevenths: drawn).groups.flatMap(\.entries)
        XCTAssertFalse(entries.isEmpty)
        for entry in entries {
          XCTAssertNotNil(GenerateOptions.command(for: entry, in: snapshot, takes: takes(0), sevenths: drawn,
                                                  lineage: ""), "\(roleName) \(entry.title)")
          XCTAssertNil(GenerateOptions.command(for: entry, in: snapshot, takes: takes(0), sevenths: !drawn,
                                               lineage: ""),
                       "\(roleName) \(entry.title): drawn with the switch \(drawn ? "on" : "off"), clicked after "
                         + "it flipped")
        }
      }
    }
  }

  func testARiffTakeChangeDropsOnlyTheRiffEntries() throws {
    // An Other track offers all three take patterns in one menu.
    let snapshot = try fixture(both(selecting([]), role("other", of: 2)))
    let drawnAt = takes(3, pentatonic: 5, riff: 0)
    let entries = try menu(snapshot, trackId: 2, takes: drawnAt).groups[0].entries
    let riff = entries.filter { $0.pattern == .bass(.riff) }
    XCTAssertEqual(riff.count, 2)
    for entry in entries {
      XCTAssertNotNil(GenerateOptions.command(for: entry, in: snapshot, takes: drawnAt, sevenths: false, lineage: ""),
                      entry.title)
      let riffMoved = GenerateOptions.command(for: entry, in: snapshot, takes: takes(3, pentatonic: 5, riff: 1),
                                              sevenths: false, lineage: "")
      if entry.pattern == .bass(.riff) {
        XCTAssertNil(riffMoved, "\(entry.title): drawn at riff take 0, clicked at riff take 1")
      } else {
        XCTAssertNotNil(riffMoved, "\(entry.title) does not depend on the Riff take")
      }
      for other in [takes(4, pentatonic: 5, riff: 0), takes(3, pentatonic: 6, riff: 0)] {
        let kept = GenerateOptions.command(for: entry, in: snapshot, takes: other, sevenths: false, lineage: "")
        if entry.pattern == .bass(.riff) {
          XCTAssertNotNil(kept, "\(entry.title): only another pattern's take changed")
        }
      }
    }
    let pentatonic = try entry(.lead(.pentatonicRiff), in: entries)
    XCTAssertNil(GenerateOptions.command(for: pentatonic, in: snapshot, takes: takes(3, pentatonic: 6, riff: 0),
                                         sevenths: false, lineage: ""), "its own take changed")
    XCTAssertNotNil(GenerateOptions.command(for: pentatonic, in: snapshot, takes: takes(4, pentatonic: 5, riff: 9),
                                            sevenths: false, lineage: ""), "only the Motif and Riff takes changed")
    // A Bass track: the Motif take is no part of its menu.
    let bass = try menu(snapshot, trackId: 1, takes: drawnAt).groups[0].entries
    for entry in bass {
      XCTAssertNotNil(GenerateOptions.command(for: entry, in: snapshot, takes: takes(40, pentatonic: 41, riff: 0),
                                              sevenths: false, lineage: ""), entry.title)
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
    XCTAssertNil(GenerateOptions.command(for: lead, in: gone, takes: takes(0),
                                         sevenths: false, lineage: ""), "the track was removed")
    let forged = GenerateEntry(pattern: .lead(.heldTone), scope: .chords([2, 3]), trackId: 1)
    XCTAssertNil(GenerateOptions.command(for: forged, in: snapshot, takes: takes(0), sevenths: false, lineage: ""),
                 "track 1 is Bass: no lead entry is offered for it")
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
      XCTAssertNotNil(GenerateOptions.command(for: offeredForA, in: snapshot, takes: takes(0),
                                              sevenths: false, lineage: "A"))
      XCTAssertNil(GenerateOptions.command(for: offeredForA, in: snapshot, takes: takes(0),
                                           sevenths: false, lineage: "B"),
                   "the same ids in another document: nothing is replaced there")
      XCTAssertNotEqual(try menu(snapshot, trackId: trackId, lineage: "A"), try menu(snapshot, trackId: trackId, lineage: "B"),
                        "a loaded document redraws the toolbar's menu")
    }
    let selected = try fixture()
    let walking = try entry(.bass(.walking), in: try menu(selected, trackId: 1, lineage: "A").groups[0].entries)
    XCTAssertEqual(walking.scope, .chords([2, 3]))
    XCTAssertNil(GenerateOptions.command(for: walking, in: selected, takes: takes(0), sevenths: false, lineage: "B"))
  }

  func testAnEntryFromAnOlderSelectionSendsNothing() throws {
    // The menu was drawn for chords [2, 3]; the selection (or a loaded document) changed while it was open. The
    // entry's ids may name other chords now, so it is dropped: the reopened menu shows the new scope.
    for (trackId, pattern) in [(1, GeneratePattern.bass(.walking)), (2, .lead(.stepwise))] {
      let stale = GenerateEntry(pattern: pattern, scope: .chords([2, 3]), trackId: trackId)
      XCTAssertNotNil(GenerateOptions.command(for: stale, in: try fixture(), takes: takes(0),
                                              sevenths: false, lineage: ""))
      XCTAssertNil(GenerateOptions.command(for: stale, in: try fixture(selecting([])), takes: takes(0),
                                           sevenths: false, lineage: ""),
                   "nothing selected any more")
      XCTAssertNil(GenerateOptions.command(for: stale, in: try fixture(selecting([2])), takes: takes(0),
                                           sevenths: false, lineage: ""),
                   "another selection")
      XCTAssertNil(GenerateOptions.command(for: stale, in: try fixture { $0["events"] = [Any]() }, takes: takes(0),
                                           sevenths: false, lineage: ""),
                   "no chords left")
      let everyChord = GenerateEntry(pattern: pattern, scope: .everyChord, trackId: trackId)
      XCTAssertNotNil(GenerateOptions.command(for: everyChord, in: try fixture(selecting([])), takes: takes(0),
                                              sevenths: false, lineage: ""))
      XCTAssertNotNil(GenerateOptions.command(for: everyChord, in: try fixture(selecting([1])), takes: takes(0),
                                              sevenths: false, lineage: ""),
                      "every chord is offered under any selection")
      XCTAssertNil(GenerateOptions.command(for: everyChord, in: try fixture(emptyProgression), takes: takes(0),
                                           sevenths: false, lineage: ""),
                   "an empty progression offers nothing")
    }
  }

  // MARK: - What changes the menu

  func testTheMenuChangesWithTheSelectionLoopRoleTakeAndLineageOnly() throws {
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
    XCTAssertNotEqual(try menu(try fixture(), trackId: 2, take: 1), try menu(try fixture(), trackId: 2, take: 0),
                      "the take changes a Lead menu")
    XCTAssertEqual(try menu(try fixture(), trackId: 1, take: 1), try menu(try fixture(), trackId: 1, take: 0),
                   "and nothing on a Bass menu, which has no Motif")
    XCTAssertNotEqual(try menu(try fixture(), trackId: 1, takes: takes(0, riff: 1)),
                      try menu(try fixture(), trackId: 1), "the Riff take changes a Bass menu")
    XCTAssertNotEqual(try menu(try fixture(), trackId: 2, takes: takes(0, pentatonic: 1)),
                      try menu(try fixture(), trackId: 2), "the Pentatonic riff take changes a Lead menu")
    XCTAssertEqual(try menu(try fixture(), trackId: 2, takes: takes(0, riff: 1)), try menu(try fixture(), trackId: 2),
                   "the Riff take changes nothing on a Lead menu")
    for trackId in [1, 2] {
      XCTAssertNotEqual(try menu(try fixture(), trackId: trackId, sevenths: true),
                        try menu(try fixture(), trackId: trackId), "the switch changes every menu")
    }
    let empty = try fixture(emptyProgression)
    XCTAssertNotEqual(try menu(empty, trackId: 1, sevenths: true), try menu(empty, trackId: 1),
                      "even a disabled menu shows the switch it would draw")
  }

  func testAScrollOrZoomLeavesTheMenuAlone() throws {
    // The roll view state's take is the only part of it the menu reads.
    let snapshot = try fixture()
    let timing = RollTiming(snapshot: snapshot)
    var states = RollViewStates()
    states.setViewport(CGSize(width: 600, height: 300), trackId: 2, role: .lead, timing: timing)
    states.edit(trackId: 2, timing: timing) { state, _, _ in state.takes.set(7, for: .lead(.motif)) }
    let before = GenerateOptions.menu(snapshot, trackId: 2, role: .lead, takes: states[2].takes, sevenths: false)
    states.edit(trackId: 2, timing: timing) { state, viewport, timing in
      state.scroll(by: CGSize(width: 200, height: 150), viewport: viewport, timing: timing)
      state.zoomIn(viewport: viewport, timing: timing)
      state.grid = .sixteenthTriplet
    }
    XCTAssertEqual(GenerateOptions.menu(snapshot, trackId: 2, role: .lead, takes: states[2].takes, sevenths: false),
                   before)
    XCTAssertEqual(states[2].takes.take(for: .lead(.motif)), 7)
  }

  // MARK: - What happened to a sent generate, and which take the track keeps

  private func outcome(errors: (Int, Int) = (3, 3), snapshots: (Int, Int) = (7, 7),
                       lineage: (String, String) = ("A", "A")) -> GenerateOutcome {
    GenerateOutcome(errorsBefore: errors.0, errorsAfter: errors.1, snapshotsBefore: snapshots.0,
                    snapshotsAfter: snapshots.1, lineageBefore: lineage.0, lineageAfter: lineage.1)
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

  func testTheTakeTheTrackKeepsAfterAGenerate() throws {
    let entries = try menu(try fixture(selecting([])), trackId: 2, take: 5).groups[0].entries
    let next = entries[0], plain = entries[1], heldTone = try entry(.lead(.heldTone), in: entries)
    let bass = try menu(try fixture(selecting([])), trackId: 1).groups[0].entries[0]
    // "Motif, next take": the take it carried, applied or refused (a refused take must not trap the track on it:
    // Motif's note count depends on the take, so take 6 can hit a limit while take 7 fits).
    XCTAssertEqual(GenerateOutcome.applied.takeToStore(for: next), 6)
    XCTAssertEqual(GenerateOutcome.refused.takeToStore(for: next), 6, "refused: the next click offers take 7")
    XCTAssertNil(GenerateOutcome.otherDocument.takeToStore(for: next), "another document's answer: the take stays")
    XCTAssertNil(GenerateOutcome.noReply.takeToStore(for: next), "no answer: the take stays")
    for entry in [plain, heldTone, bass] {
      for result in [GenerateOutcome.applied, .refused, .otherDocument, .noReply] {
        XCTAssertNil(result.takeToStore(for: entry), "\(entry.title), \(result): the take stays")
      }
    }
  }

  func testALoadedDocumentStartsEveryTrackAtTake1() {
    let timing = RollTiming(ticksPerBeat: 960, barTicks: 3840, endTick: 15360, minNoteTicks: 30)
    var states = RollViewStates()
    states.edit(trackId: 1, timing: timing) { state, _, _ in state.takes.set(9, for: .lead(.motif)); state.grid = .sixteenthTriplet }
    states.edit(trackId: 2, timing: timing) { state, _, _ in state.takes.set(63, for: .lead(.motif)) }
    states.resetTakes()
    XCTAssertEqual(states[1].takes.take(for: .lead(.motif)), 0)
    XCTAssertEqual(states[2].takes.take(for: .lead(.motif)), 0)
    XCTAssertEqual(states[1].grid, .sixteenthTriplet, "only the takes are reset")
    XCTAssertEqual(states.trackIds, [1, 2])
    var untouched = RollViewStates()
    untouched.resetTakes()
    XCTAssertEqual(untouched, RollViewStates(), "no entry is made")
  }

  // MARK: - Which chords' notes the roll reveals afterwards

  func testAScopesChordIdsAreItsChordsOrNilForEveryChord() {
    XCTAssertNil(GenerateScope.everyChord.chordIds)
    XCTAssertEqual(GenerateScope.chords([3, 1]).chordIds, [1, 3])
    XCTAssertEqual(GenerateEntry(pattern: .bass(.roots), scope: .chords([2]), trackId: 1).scope.chordIds, [2])
  }

  // MARK: - Add sevenths

  func testAddSeventhsIsStoredUnderItsOwnKey() {
    XCTAssertEqual(GenerateSevenths.storageKey, "chordlab.generateSevenths")
    XCTAssertNotEqual(GenerateSevenths.storageKey, GuideDisplay.storageKey)
    XCTAssertFalse(GenerateEntry(pattern: .bass(.roots), scope: .everyChord, trackId: 1).sevenths, "off by default")
  }
}
