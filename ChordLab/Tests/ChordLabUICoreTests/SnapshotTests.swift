import Foundation
import XCTest
@testable import ChordLabUICore

/// Decoding the engine's snapshot JSON (UI/Core/Snapshot.swift): inline Phase 1 / Phase 2 / homeTriads
/// cases, the small message payloads, and the fixtures the engine tests write to engine/tests/fixtures.
///
/// The fixtures are required. The directory is engine/tests/fixtures (found from this file's path), or
/// `CHORDLAB_UI_FIXTURES_DIR` when that is set; a missing directory or a missing required file
/// (`requiredFixtures`) fails the fixture tests, it never skips them. The one opt-out is
/// `CHORDLAB_UI_SKIP_FIXTURES=1` (honoured only without `CHORDLAB_UI_FIXTURES_DIR`), which skips the
/// fixture tests with `XCTSkip`, for running the package on its own:
/// `CHORDLAB_UI_SKIP_FIXTURES=1 swift test`.
final class SnapshotTests: XCTestCase {
  // MARK: - Inline JSON

  /// A Phase 1 snapshot: none of the Phase 2 fields.
  static let phase1 = """
    {"schema":1,"projectKey":{"tonic":{"letter":"C","alter":0},"mode":"Ionian"},"browsedKey":{"tonic":{"letter":"C","alter":0},"mode":"Ionian"},
     "projectKeyName":"C Ionian","browsedKeyName":"C Ionian","progressionLoop":true,"followHost":true,"endBeat":4.0,
     "events":[{"id":1,"root":0,"type":"maj","symbol":"C","roman":"I","startBeat":0.0,"lengthBeats":4.0,"velocity":100,"voicing":[60,64,67]}],
     "palette":{"tiers":1,"cells":[{"degree":0,"tier":0,"root":0,"type":"5","symbol":"C5","roman":"I","family":"Other","filled":true,"voicing":[48,55]}]}}
    """

  /// A Phase 2 snapshot without `homeTriads` (before P2-M3).
  static let phase2 = """
    {"schema":1,"projectKey":{"tonic":{"letter":"C","alter":0},"mode":"Ionian"},"browsedKey":{"tonic":{"letter":"C","alter":0},"mode":"Ionian"},
     "projectKeyName":"C Ionian","browsedKeyName":"C Ionian","progressionLoop":true,"followHost":true,"autoVoiceLead":true,"endBeat":8.0,
     "selectedEventId":null,
     "events":[{"id":1,"root":7,"type":"7","symbol":"G7","roman":"V7","family":"Major","function":"D","tension":30,"startBeat":0.0,"lengthBeats":4.0,
                "velocity":100,"inversion":0,"octave":0,"manualVoicing":false,"voicing":[55,59,62,65],"outOfKey":[],"why":null},
               {"id":2,"root":0,"type":"maj","symbol":"C","roman":"I","family":"Major","function":"T","tension":3,"startBeat":4.0,"lengthBeats":4.0,
                "velocity":100,"inversion":1,"octave":0,"manualVoicing":true,"voicing":[64,67,72],"outOfKey":[],
                "why":{"commonTones":1,"commonPcs":[7],"commonNames":["G"],"rootMotion":"down a fifth","voiceLeadingCost":4,
                       "borrowedFrom":null,"borrowedFromName":null,"text":"G7 → C: down a fifth"}}],
     "sections":[{"id":1,"name":"Verse","colourIndex":2,"firstEventIndex":0}],
     "suggestions":[{"root":5,"type":"maj","symbol":"F","roman":"IV","function":"PD","score":2.35,"reasons":["commonTones"],"reasonTexts":["1 common tone (C)"]}],
     "palette":{"tiers":1,"cells":[{"degree":0,"tier":0,"root":0,"type":"5","symbol":"C5","roman":"I","family":"Other","function":"T","tension":0,"filled":true,"voicing":[48,55],"outOfKey":[]}]}}
    """

  /// Seven `homeTriads` entries as the engine writes them while another key is browsed.
  static let homeEntries: String = {
    let symbols = ["C", "Dm", "Em", "F", "G", "Am", "Bmb5"]
    let roots = [0, 2, 4, 5, 7, 9, 11]
    let types = ["maj", "min", "min", "maj", "maj", "min", "dim"]
    return (0..<7).map { i in
      "{\"id\":\"home-\(i)\",\"degree\":\(i),\"tier\":1,\"root\":\(roots[i]),\"type\":\"\(types[i])\",\"symbol\":\"\(symbols[i])\"," +
        "\"roman\":\"I\",\"family\":\"Major\",\"function\":\"T\",\"tension\":3,\"filled\":true,\"voicing\":[60,64,67],\"outOfKey\":[]}"
    }.joined(separator: ",")
  }()

  /// `json` with a `homeTriads` array of `entries` inserted before the palette.
  static func withHome(_ json: String, _ entries: String) -> String {
    json.replacingOccurrences(of: "\"palette\":", with: "\"homeTriads\":[\(entries)],\"palette\":")
  }

  static func decode<T: Decodable>(_ type: T.Type = Snapshot.self, _ json: String) throws -> T {
    try JSONDecoder().decode(T.self, from: Data(json.utf8))
  }

  // MARK: - Phase 1

  func testPhase1SnapshotDecodes() throws {
    let snapshot = try Self.decode(Snapshot.self, Self.phase1)
    XCTAssertEqual(snapshot.schema, 1)
    XCTAssertEqual(snapshot.events.map(\.symbol), ["C"])
    XCTAssertEqual(snapshot.palette.cells.map(\.symbol), ["C5"])
  }

  func testPhase1SnapshotHasNilPhase2Fields() throws {
    let snapshot = try Self.decode(Snapshot.self, Self.phase1)
    XCTAssertNil(snapshot.events[0].function)
    XCTAssertNil(snapshot.events[0].why)
    XCTAssertNil(snapshot.suggestions)
    XCTAssertNil(snapshot.sections)
    XCTAssertNil(snapshot.selectedEventId)
    XCTAssertNil(snapshot.autoVoiceLead)
  }

  func testPhase1SnapshotHasNoHomeTriadsAndAnEmptyHomeRow() throws {
    let snapshot = try Self.decode(Snapshot.self, Self.phase1)
    XCTAssertNil(snapshot.homeTriads)
    XCTAssertTrue(snapshot.homeRow.isEmpty)
  }

  func testPhase1SnapshotHasNoKeyTransposeFlags() throws {
    let snapshot = try Self.decode(Snapshot.self, Self.phase1)
    XCTAssertNil(snapshot.transposeWithKey)
    XCTAssertNil(snapshot.keyHintSeen)
  }

  /// `json` with the two key-transpose flags written before the palette.
  private static func withKeyFlags(_ json: String, transposeWithKey: Bool, keyHintSeen: Bool) -> String {
    json.replacingOccurrences(
      of: "\"palette\":",
      with: "\"transposeWithKey\":\(transposeWithKey),\"keyHintSeen\":\(keyHintSeen),\"palette\":")
  }

  func testKeyTransposeFlagsDecodeExplicitTrueAndFalseIndependently() throws {
    for (switchOn, seen) in [(true, true), (false, false), (true, false), (false, true)] {
      let snapshot = try Self.decode(
        Snapshot.self, Self.withKeyFlags(Self.phase2, transposeWithKey: switchOn, keyHintSeen: seen))
      XCTAssertEqual(snapshot.transposeWithKey, switchOn)
      XCTAssertEqual(snapshot.keyHintSeen, seen)
    }
  }

  func testTheProgressionOctaveDecodesAndIsNilWhenAbsent() throws {
    let json = Self.phase2.replacingOccurrences(
      of: "\"palette\":", with: "\"progressionOctave\":{\"value\":-2,\"min\":-3,\"max\":2},\"palette\":")
    XCTAssertEqual(try Self.decode(Snapshot.self, json).progressionOctave, ProgressionOctaveJSON(value: -2, min: -3, max: 2))
    XCTAssertNil(try Self.decode(Snapshot.self, Self.phase2).progressionOctave)
  }

  // MARK: - Phase 2

  func testPhase2SnapshotDecodes() throws {
    XCTAssertNoThrow(try Self.decode(Snapshot.self, Self.phase2))
  }

  func testNullSelectionIsNilAndAutoVoiceLeadIsRead() throws {
    let snapshot = try Self.decode(Snapshot.self, Self.phase2)
    XCTAssertNil(snapshot.selectedEventId)
    XCTAssertEqual(snapshot.autoVoiceLead, true)
  }

  func testSpelledNoteNamesDecodeAndAreNilWhenAbsent() throws {
    let older = try Self.decode(Snapshot.self, Self.phase2)
    XCTAssertNil(older.events[0].voicingNames)
    XCTAssertNil(older.events[0].outOfKeyNames)
    XCTAssertNil(older.palette.cells[0].voicingNames)
    XCTAssertNil(older.palette.cells[0].outOfKeyNames)
    let json = Self.phase2
      .replacingOccurrences(of: "\"voicing\":[55,59,62,65],\"outOfKey\":[]",
                            with: "\"voicing\":[55,59,62,65],\"voicingNames\":[\"G3\",\"B3\",\"D4\",\"F4\"],\"outOfKey\":[],\"outOfKeyNames\":[]")
      .replacingOccurrences(of: "\"voicing\":[48,55],\"outOfKey\":[]",
                            with: "\"voicing\":[48,55],\"voicingNames\":[\"C3\",\"G3\"],\"outOfKey\":[3],\"outOfKeyNames\":[\"Eb\"]")
    let snapshot = try Self.decode(Snapshot.self, json)
    XCTAssertEqual(snapshot.events[0].voicingNames, ["G3", "B3", "D4", "F4"])
    XCTAssertEqual(snapshot.events[0].outOfKeyNames, [])
    XCTAssertEqual(snapshot.palette.cells[0].voicingNames, ["C3", "G3"])
    XCTAssertEqual(snapshot.palette.cells[0].outOfKeyNames, ["Eb"])
  }

  func testWhyIsNullOnTheFirstEventAndDataOnTheSecond() throws {
    let snapshot = try Self.decode(Snapshot.self, Self.phase2)
    XCTAssertNil(snapshot.events[0].why)
    XCTAssertEqual(snapshot.events[1].why?.commonNames, ["G"])
  }

  func testVoicingFields() throws {
    let snapshot = try Self.decode(Snapshot.self, Self.phase2)
    XCTAssertEqual(snapshot.events[1].manualVoicing, true)
    XCTAssertEqual(snapshot.events[1].inversion, 1)
  }

  func testSections() throws {
    let snapshot = try Self.decode(Snapshot.self, Self.phase2)
    XCTAssertEqual(snapshot.sections?.first?.name, "Verse")
    XCTAssertEqual(snapshot.sections?.first?.colourIndex, 2)
  }

  func testSuggestions() throws {
    let snapshot = try Self.decode(Snapshot.self, Self.phase2)
    XCTAssertEqual(snapshot.suggestions?.first?.symbol, "F")
    XCTAssertEqual(snapshot.suggestions?.first?.reasonTexts, ["1 common tone (C)"])
    XCTAssertEqual(snapshot.suggestions?.first?.id, "5/maj", "a suggestion's id is its chord")
  }

  func testCellFunctionAndTension() throws {
    let snapshot = try Self.decode(Snapshot.self, Self.phase2)
    XCTAssertEqual(snapshot.palette.cells[0].function, "T")
    XCTAssertEqual(snapshot.palette.cells[0].tension, 0)
  }

  // MARK: - homeTriads (P2-M3)

  func testSnapshotWithoutHomeTriadsHasAnEmptyHomeRow() throws {
    let snapshot = try Self.decode(Snapshot.self, Self.phase2)
    XCTAssertNil(snapshot.homeTriads)
    XCTAssertTrue(snapshot.homeRow.isEmpty)
  }

  func testPaletteCellWithoutEngineIdIsIdentifiedByTierAndDegree() throws {
    let snapshot = try Self.decode(Snapshot.self, Self.phase2)
    XCTAssertNil(snapshot.palette.cells[0].engineId)
    XCTAssertEqual(snapshot.palette.cells[0].id, "0/0")
  }

  func testEmptyHomeTriadsAtHomeDecodeToAnEmptyRow() throws {
    let snapshot = try Self.decode(Snapshot.self, Self.withHome(Self.phase2, ""))
    XCTAssertEqual(snapshot.homeTriads?.isEmpty, true)
    XCTAssertTrue(snapshot.homeRow.isEmpty)
  }

  func testSevenHomeTriadsDecode() throws {
    let away = try Self.decode(Snapshot.self, Self.withHome(Self.phase2, Self.homeEntries))
    XCTAssertEqual(away.homeRow.count, 7)
  }

  func testHomeCellsTakeTheEnginesIds() throws {
    let away = try Self.decode(Snapshot.self, Self.withHome(Self.phase2, Self.homeEntries))
    XCTAssertEqual(away.homeRow.map(\.id), (0..<7).map { "home-\($0)" })
  }

  func testHomeCellsCarryTheChordInDegreeOrder() throws {
    let away = try Self.decode(Snapshot.self, Self.withHome(Self.phase2, Self.homeEntries))
    XCTAssertEqual(away.homeRow.map(\.symbol), ["C", "Dm", "Em", "F", "G", "Am", "Bmb5"])
    XCTAssertEqual(away.homeRow.last?.type, "dim")
  }

  func testNoHomeIdIsAPaletteCellId() throws {
    let away = try Self.decode(Snapshot.self, Self.withHome(Self.phase2, Self.homeEntries))
    XCTAssertTrue(Set(away.homeRow.map(\.id)).isDisjoint(with: away.palette.cells.map(\.id)))
  }

  func testHomeTriadsLeaveTheRestOfTheSnapshotUnaffected() throws {
    let plain = try Self.decode(Snapshot.self, Self.phase2)
    let away = try Self.decode(Snapshot.self, Self.withHome(Self.phase2, Self.homeEntries))
    XCTAssertEqual(away.palette, plain.palette)
    XCTAssertEqual(away.events, plain.events)
  }

  // MARK: - Tonic table

  /// `phase1` with `modes` and/or `tonics` added: an Ionian row of twelve tonics and an empty Dorian row.
  private static func withTonicTable(modes: Bool, tonics: Bool) -> String {
    let row = (0..<12).map { "{\"letter\":\"C\",\"alter\":0,\"text\":\"C\($0)\"}" }.joined(separator: ",")
    var fields = ""
    if modes { fields += "\"modes\":[\"Ionian\",\"Dorian\"]," }
    if tonics { fields += "\"tonics\":{\"Ionian\":[\(row)],\"Dorian\":[]}," }
    return phase1.replacingOccurrences(of: "\"events\":", with: fields + "\"events\":")
  }

  func testTonicTableWithModesAndTonics() throws {
    let snapshot = try Self.decode(Snapshot.self, Self.withTonicTable(modes: true, tonics: true))
    XCTAssertTrue(snapshot.hasTonicTable)
    XCTAssertEqual(snapshot.tonics(for: "Ionian")?.count, 12)
    XCTAssertEqual(snapshot.tonics(for: "Ionian")?[3].text, "C3")
  }

  func testNoTonicTableWithoutModes() throws {
    XCTAssertFalse(try Self.decode(Snapshot.self, Self.withTonicTable(modes: false, tonics: true)).hasTonicTable)
  }

  func testNoTonicTableWithoutTonics() throws {
    XCTAssertFalse(try Self.decode(Snapshot.self, Self.withTonicTable(modes: true, tonics: false)).hasTonicTable)
  }

  func testNoTonicTableWithNeither() throws {
    XCTAssertFalse(try Self.decode(Snapshot.self, Self.phase1).hasTonicTable)
  }

  func testTonicRowWithoutTwelveEntriesIsNotUsed() throws {
    let snapshot = try Self.decode(Snapshot.self, Self.withTonicTable(modes: true, tonics: true))
    XCTAssertNil(snapshot.tonics(for: "Dorian"))
  }

  func testTonicsForAModeWithoutARowAreNil() throws {
    let snapshot = try Self.decode(Snapshot.self, Self.withTonicTable(modes: true, tonics: true))
    XCTAssertNil(snapshot.tonics(for: "Locrian"))
  }

  // MARK: - Chord relations (plan R6)

  /// `phase2` with the top-level relation fields: `relationMode` and, unless `reference` is nil, a
  /// `relationReference` (`"null"` or an object, written as given).
  private static func withRelations(mode: String?, reference: String?) -> String {
    var fields = ""
    if let mode = mode { fields += "\"relationMode\":\"\(mode)\"," }
    if let reference = reference { fields += "\"relationReference\":\(reference)," }
    return phase2.replacingOccurrences(of: "\"events\":", with: fields + "\"events\":")
  }

  /// One palette cell, with `relation` / `relationText` when `relation` is given.
  private static func relationCell(degree: Int, relation: Int?) -> String {
    let extra = relation.map { ",\"relation\":\($0),\"relationText\":\"2 common tones (C, E) · up a fourth · cost 3\"" } ?? ""
    return "{\"degree\":\(degree),\"tier\":1,\"root\":0,\"type\":\"maj\",\"symbol\":\"C\",\"roman\":\"I\",\"family\":\"Major\"," +
      "\"function\":\"T\",\"tension\":3,\"filled\":true,\"voicing\":[60,64,67],\"outOfKey\":[]\(extra)}"
  }

  /// `json` with its palette replaced by one tier-1 row of `cells`.
  private static func withPaletteCells(_ json: String, _ cells: [String]) -> String {
    let start = json.range(of: "\"palette\":")!.lowerBound
    return String(json[..<start]) + "\"palette\":{\"tiers\":2,\"cells\":[\(cells.joined(separator: ","))]}}"
  }

  func testOlderSnapshotHasNoRelationFields() throws {
    let snapshot = try Self.decode(Snapshot.self, Self.phase2)
    XCTAssertNil(snapshot.relationMode)
    XCTAssertNil(snapshot.relationReference)
    XCTAssertNil(snapshot.palette.cells[0].relation)
    XCTAssertNil(snapshot.palette.cells[0].relationText)
  }

  func testRelationModeAndReferenceObjectDecode() throws {
    let snapshot = try Self.decode(Snapshot.self, Self.withRelations(mode: "commonTones",
                                                                      reference: "{\"eventId\":2,\"symbol\":\"G7\"}"))
    XCTAssertEqual(snapshot.relationMode, "commonTones")
    XCTAssertEqual(snapshot.relationModeValue, .commonTones)
    XCTAssertEqual(snapshot.relationReference, RelationReferenceJSON(eventId: 2, symbol: "G7"))
  }

  func testNullRelationReferenceIsNil() throws {
    let snapshot = try Self.decode(Snapshot.self, Self.withRelations(mode: "blend", reference: "null"))
    XCTAssertEqual(snapshot.relationModeValue, .blend)
    XCTAssertNil(snapshot.relationReference)
  }

  func testAbsentRelationReferenceIsNil() throws {
    let snapshot = try Self.decode(Snapshot.self, Self.withRelations(mode: "off", reference: nil))
    XCTAssertEqual(snapshot.relationModeValue, .off)
    XCTAssertNil(snapshot.relationReference)
  }

  /// A mode this UI does not know still decodes (the snapshot is never lost over it); it has no case.
  func testUnknownRelationModeDecodesWithoutACase() throws {
    let snapshot = try Self.decode(Snapshot.self, Self.withRelations(mode: "tension", reference: "null"))
    XCTAssertEqual(snapshot.relationMode, "tension")
    XCTAssertNil(snapshot.relationModeValue)
  }

  func testCellsWithAndWithoutRelation() throws {
    let json = Self.withPaletteCells(Self.withRelations(mode: "blend", reference: "{\"eventId\":2,\"symbol\":\"C\"}"),
                                     [Self.relationCell(degree: 0, relation: 72), Self.relationCell(degree: 1, relation: nil)])
    let snapshot = try Self.decode(Snapshot.self, json)
    XCTAssertEqual(snapshot.palette.cells.map(\.relation), [72, nil])
    XCTAssertEqual(snapshot.palette.cells[0].relationText, "2 common tones (C, E) · up a fourth · cost 3")
    XCTAssertNil(snapshot.palette.cells[1].relationText)
  }

  func testHomeCellsCarryRelations() throws {
    let entry = Self.relationCell(degree: 0, relation: 100)
      .replacingOccurrences(of: "{\"degree\"", with: "{\"id\":\"home-0\",\"degree\"")
    let snapshot = try Self.decode(Snapshot.self, Self.withHome(Self.phase2, entry))
    XCTAssertEqual(snapshot.homeRow.first?.id, "home-0")
    XCTAssertEqual(snapshot.homeRow.first?.relation, 100)
    XCTAssertEqual(snapshot.homeRow.first?.relationText, "2 common tones (C, E) · up a fourth · cost 3")
  }

  // MARK: - Progression presets (plan P6)

  /// `phase2` with a top-level `presets` value (written as given) before the events.
  private static func withPresets(_ presets: String) -> String {
    phase2.replacingOccurrences(of: "\"events\":", with: "\"presets\":\(presets),\"events\":")
  }

  static let twoPresets = """
    [{"id":"axis","name":"Axis","genre":"Pop","tonality":"Major","numerals":"I – V – vi – IV","fits":true},
     {"id":"andalusian","name":"Andalusian","genre":"Film / Epic","tonality":"Minor","numerals":"i – bVII – bVI – V7","fits":false}]
    """

  func testOlderSnapshotHasNoPresets() throws {
    XCTAssertNil(try Self.decode(Snapshot.self, Self.phase1).presets)
    XCTAssertNil(try Self.decode(Snapshot.self, Self.phase2).presets)
  }

  func testPresetsDecodeInOrderWithEveryField() throws {
    let snapshot = try Self.decode(Snapshot.self, Self.withPresets(Self.twoPresets))
    XCTAssertEqual(snapshot.presets, [
      PresetJSON(id: "axis", name: "Axis", genre: "Pop", tonality: "Major", numerals: "I – V – vi – IV", fits: true),
      PresetJSON(id: "andalusian", name: "Andalusian", genre: "Film / Epic", tonality: "Minor",
                 numerals: "i – bVII – bVI – V7", fits: false),
    ])
    XCTAssertEqual(snapshot.presets?.map(\.id), ["axis", "andalusian"])
  }

  func testEmptyPresetsArrayIsEmptyNotNil() throws {
    XCTAssertEqual(try Self.decode(Snapshot.self, Self.withPresets("[]")).presets, [])
  }

  func testPresetsLeaveTheRestOfTheSnapshotUnaffected() throws {
    let plain = try Self.decode(Snapshot.self, Self.phase2)
    let withPresets = try Self.decode(Snapshot.self, Self.withPresets(Self.twoPresets))
    XCTAssertEqual(withPresets.events, plain.events)
    XCTAssertEqual(withPresets.sections, plain.sections)
    XCTAssertEqual(withPresets.suggestions, plain.suggestions)
  }

  /// A preset missing a required field fails the decode (the engine always sends all six).
  func testPresetWithoutFitsFailsToDecode() {
    let bad = #"[{"id":"axis","name":"Axis","genre":"Pop","tonality":"Major","numerals":"I"}]"#
    XCTAssertThrowsError(try Self.decode(Snapshot.self, Self.withPresets(bad)))
  }

  // MARK: - Applied chords (plan A3, A5)

  /// `phase2` with a top-level `applied` value (written as given) before the events.
  private static func withApplied(_ applied: String) -> String {
    phase2.replacingOccurrences(of: "\"events\":", with: "\"applied\":\(applied),\"events\":")
  }

  /// Two applied entries as the engine writes them in C Ionian: V7/ii (A7, tier 1 over column 1) with a
  /// relation, and vii°7/ii (C#dim7, tier 0) without one.
  static let twoApplied = """
    [{"id":"applied-1-1","degree":1,"tier":1,"root":9,"type":"7","symbol":"A7","roman":"VI7","family":"Major",
      "function":"D","tension":45,"filled":false,"voicing":[57,61,64,67],"outOfKey":[1],
      "relation":64,"relationText":"1 common tone (E) · up a sixth · cost 5","label":"V7/ii","target":"Dm"},
     {"id":"applied-1-0","degree":1,"tier":0,"root":1,"type":"dim7","symbol":"C#dim7","roman":"#Idim7","family":"Other",
      "function":"D","tension":70,"filled":false,"voicing":[49,52,55,58],"outOfKey":[1,10],"label":"vii°7/ii","target":"Dm"}]
    """

  func testOlderSnapshotHasNoApplied() throws {
    XCTAssertNil(try Self.decode(Snapshot.self, Self.phase1).applied)
    XCTAssertNil(try Self.decode(Snapshot.self, Self.phase2).applied)
  }

  func testEmptyAppliedArrayIsEmptyNotNil() throws {
    XCTAssertEqual(try Self.decode(Snapshot.self, Self.withApplied("[]")).applied, [])
  }

  func testAppliedCellsDecodeWithLabelTargetAndEngineIds() throws {
    let applied = try XCTUnwrap(try Self.decode(Snapshot.self, Self.withApplied(Self.twoApplied)).applied)
    XCTAssertEqual(applied.map(\.id), ["applied-1-1", "applied-1-0"])
    XCTAssertEqual(applied.map(\.degree), [1, 1])
    XCTAssertEqual(applied.map(\.tier), [1, 0])
    XCTAssertEqual(applied.map(\.symbol), ["A7", "C#dim7"])
    XCTAssertEqual(applied.map(\.roman), ["VI7", "#Idim7"])
    XCTAssertEqual(applied.map(\.label), ["V7/ii", "vii°7/ii"])
    XCTAssertEqual(applied.map(\.target), ["Dm", "Dm"])
    XCTAssertEqual(applied.map(\.filled), [false, false])
    XCTAssertEqual(applied.map(\.outOfKey), [[1], [1, 10]])
    XCTAssertEqual(applied.map(\.relation), [64, nil])
    XCTAssertEqual(applied[0].relationText, "1 common tone (E) · up a sixth · cost 5")
    XCTAssertNil(applied[1].relationText)
  }

  /// No applied id is a palette or home id, so a held applied cell never lights one of those.
  func testAppliedIdsDifferFromPaletteAndHomeIds() throws {
    let snapshot = try Self.decode(Snapshot.self, Self.withHome(Self.withApplied(Self.twoApplied), Self.homeEntries))
    let applied = Set(try XCTUnwrap(snapshot.applied).map(\.id))
    XCTAssertTrue(applied.isDisjoint(with: snapshot.palette.cells.map(\.id)))
    XCTAssertTrue(applied.isDisjoint(with: snapshot.homeRow.map(\.id)))
  }

  /// Palette and home cells carry no `label` / `target`.
  func testPaletteAndHomeCellsHaveNoLabelOrTarget() throws {
    let snapshot = try Self.decode(Snapshot.self, Self.withHome(Self.withApplied(Self.twoApplied), Self.homeEntries))
    for cell in snapshot.palette.cells + snapshot.homeRow {
      XCTAssertNil(cell.label, "cell \(cell.id)")
      XCTAssertNil(cell.target, "cell \(cell.id)")
    }
  }

  func testAppliedLeavesTheRestOfTheSnapshotUnaffected() throws {
    let plain = try Self.decode(Snapshot.self, Self.phase2)
    let withApplied = try Self.decode(Snapshot.self, Self.withApplied(Self.twoApplied))
    XCTAssertEqual(withApplied.events, plain.events)
    XCTAssertEqual(withApplied.palette, plain.palette)
    XCTAssertEqual(withApplied.suggestions, plain.suggestions)
  }

  /// An applied entry missing a required cell field fails the decode, as a palette cell would.
  func testAppliedCellWithoutSymbolFailsToDecode() {
    let bad = #"[{"id":"applied-1-1","degree":1,"tier":1,"root":9,"type":"7","roman":"VI7","family":"Major","filled":false,"voicing":[57]}]"#
    XCTAssertThrowsError(try Self.decode(Snapshot.self, Self.withApplied(bad)))
  }

  // MARK: - Other payloads

  func testMessagePayloadsDecode() throws {
    XCTAssertEqual(try Self.decode(ErrorJSON.self, #"{"schema":1,"error":"bad"}"#).error, "bad")
    XCTAssertEqual(try Self.decode(StatusJSON.self, #"{"schema":1,"incompleteBlocks":3}"#).incompleteBlocks, 3)
    XCTAssertEqual(try Self.decode(TransportJSON.self, #"{"schema":1,"ppq":12.5,"playing":true}"#),
                   TransportJSON(schema: 1, ppq: 12.5, playing: true))
    XCTAssertEqual(try Self.decode(ExportReadyJSON.self, #"{"schema":1,"path":"/tmp/x.mid"}"#).path, "/tmp/x.mid")
  }

  func testMissingRequiredFieldFailsToDecode() {
    let broken = Self.phase1.replacingOccurrences(of: "\"endBeat\":4.0,", with: "")
    XCTAssertThrowsError(try Self.decode(Snapshot.self, broken))
  }

  // MARK: - Strip editing (the selection, the new-chord length, the tempo)

  func testSelectionAndNewChordBeatsDecode() throws {
    let json = Self.phase2.replacingOccurrences(of: "\"selectedEventId\":null,", with:
      "\"selectedEventId\":2,\"selectedEventIds\":[1,2],\"newChordBeats\":1.5,")
    let snapshot = try Self.decode(Snapshot.self, json)
    XCTAssertEqual(snapshot.selectedEventIds, [1, 2])
    XCTAssertEqual(snapshot.selectedEventId, 2)
    XCTAssertEqual(snapshot.newChordBeats, 1.5)
    XCTAssertEqual(snapshot.selection, [1, 2])
  }

  func testAnEmptySelectionAndANullNewChordBeatsDecode() throws {
    let json = Self.phase2.replacingOccurrences(of: "\"selectedEventId\":null,", with:
      "\"selectedEventId\":null,\"selectedEventIds\":[],\"newChordBeats\":null,")
    let snapshot = try Self.decode(Snapshot.self, json)
    XCTAssertEqual(snapshot.selectedEventIds, [])
    XCTAssertNil(snapshot.newChordBeats)
    XCTAssertEqual(snapshot.selection, [])
  }

  /// A plug-in built before multi-selection sends `selectedEventId` only: the selection is that block alone.
  func testAnOlderSnapshotsSelectionIsTheSelectedEventAlone() throws {
    let older = Self.phase2.replacingOccurrences(of: "\"selectedEventId\":null,", with: "\"selectedEventId\":2,")
    let snapshot = try Self.decode(Snapshot.self, older)
    XCTAssertNil(snapshot.selectedEventIds)
    XCTAssertNil(snapshot.newChordBeats)
    XCTAssertEqual(snapshot.selection, [2])
    XCTAssertEqual(try Self.decode(Snapshot.self, Self.phase2).selection, [])
    XCTAssertEqual(try Self.decode(Snapshot.self, Self.phase1).selection, [])
  }

  func testTheFixturesCarryTheMultiSelectionAndTheNewChordLength() throws {
    let home = try snapshotFixture("snapshot-home-progression.json")
    XCTAssertEqual(home.selectedEventIds, [2, 3])
    XCTAssertEqual(home.selectedEventId, 3)
    XCTAssertNil(home.newChordBeats)
    XCTAssertEqual(try snapshotFixture("snapshot-feel.json").newChordBeats, 1.5)
    XCTAssertEqual(try snapshotFixture("snapshot-home-empty.json").selectedEventIds, [])
    XCTAssertNil(try snapshotFixture("snapshot-legacy-phase1.json").selectedEventIds)
  }

  func testTheTransportDecodesWithAndWithoutTheTempo() throws {
    let withTempo = try Self.decode(TransportJSON.self, #"{"schema":1,"ppq":2.5,"playing":false,"bpm":96.5}"#)
    XCTAssertEqual(withTempo, TransportJSON(schema: 1, ppq: 2.5, playing: false, bpm: 96.5))
    XCTAssertEqual(withTempo.tempo, 96.5)
    let older = try Self.decode(TransportJSON.self, #"{"schema":1,"ppq":2.5,"playing":false}"#)
    XCTAssertNil(older.bpm)
    XCTAssertEqual(older.tempo, 120)
    XCTAssertEqual(TransportJSON(schema: 1, ppq: 0, playing: false, bpm: 0).tempo, 120)
    XCTAssertEqual(TransportJSON(schema: 1, ppq: 0, playing: false, bpm: -5).tempo, 120)
    XCTAssertEqual(TransportJSON(schema: 1, ppq: 0, playing: false, bpm: .nan).tempo, 120)
  }

  // MARK: - Engine fixtures (engine/tests/fixtures)

  /// The files the engine tests write and these tests read; each missing one is a failure.
  static let requiredFixtures = [
    "snapshot-home-empty.json",
    "snapshot-home-progression.json",
    "snapshot-browsing-progression.json",
    "snapshot-legacy-phase1.json",
    "snapshot-feel.json",
    "snapshot-tracks.json",
    "snapshot-fit.json",
    "snapshot-generated.json",
    "snapshot-contrary.json",
    "snapshot-keep-a-note.json",
    "snapshot-moved-notes.json",
    "snapshot-progression-octave.json",
    "state-progression.json",
    "state-contrary.json",
    "state-moved-notes.json",
    "link-state-leader.json",
    "link-state-follower.json",
    "link-state-waiting.json",
    "link-state-copy.json",
  ]

  /// A missing fixture directory or file: thrown from a test, it fails that test (never a skip).
  struct FixtureMissing: Error, CustomStringConvertible {
    let description: String
  }

  /// engine/tests/fixtures from this file's path (ChordLab/Tests/ChordLabUICoreTests/ → repo root).
  static let defaultFixturesDirectory = URL(fileURLWithPath: #filePath)
    .deletingLastPathComponent()   // ChordLabUICoreTests
    .deletingLastPathComponent()   // Tests
    .deletingLastPathComponent()   // ChordLab
    .deletingLastPathComponent()   // repo root
    .appendingPathComponent("engine/tests/fixtures", isDirectory: true)

  /// The fixture directory under the rules in the class comment: `CHORDLAB_UI_FIXTURES_DIR` when set,
  /// else the default unless `CHORDLAB_UI_SKIP_FIXTURES=1` (XCTSkip); a missing directory throws
  /// `FixtureMissing`.
  static func fixturesDirectory() throws -> URL {
    let environment = ProcessInfo.processInfo.environment
    let directory: URL
    if let override = environment["CHORDLAB_UI_FIXTURES_DIR"], !override.isEmpty {
      directory = URL(fileURLWithPath: override, isDirectory: true)
    } else if environment["CHORDLAB_UI_SKIP_FIXTURES"] == "1" {
      throw XCTSkip("fixture tests skipped: CHORDLAB_UI_SKIP_FIXTURES=1")
    } else {
      directory = defaultFixturesDirectory
    }
    var isDirectory: ObjCBool = false
    guard FileManager.default.fileExists(atPath: directory.path, isDirectory: &isDirectory), isDirectory.boolValue else {
      throw FixtureMissing(description: "no fixtures directory at \(directory.path) (set CHORDLAB_UI_SKIP_FIXTURES=1 to skip)")
    }
    return directory
  }

  /// The fixture `name`; throws `FixtureMissing` when it does not exist.
  private func fixtureURL(_ name: String) throws -> URL {
    let url = try Self.fixturesDirectory().appendingPathComponent(name)
    guard FileManager.default.fileExists(atPath: url.path) else {
      throw FixtureMissing(description: "missing fixture \(url.path)")
    }
    return url
  }

  /// The snapshot fixture `name`, decoded.
  private func snapshotFixture(_ name: String) throws -> Snapshot {
    try JSONDecoder().decode(Snapshot.self, from: Data(contentsOf: fixtureURL(name)))
  }

  /// The fixture files whose names start with `prefix` and end in .json, sorted.
  private func fixtures(prefix: String) throws -> [URL] {
    try FileManager.default.contentsOfDirectory(at: Self.fixturesDirectory(), includingPropertiesForKeys: nil)
      .filter { $0.lastPathComponent.hasPrefix(prefix) && $0.pathExtension == "json" }
      .sorted { $0.lastPathComponent < $1.lastPathComponent }
  }

  func testContraryFixturesCarryTheNewModeBesideTheLegacyFlag() throws {
    let snapshot = try JSONDecoder().decode(Snapshot.self, from: Data(contentsOf: fixtureURL("snapshot-contrary.json")))
    XCTAssertEqual(snapshot.voiceLeading, "contrary")
    XCTAssertEqual(snapshot.autoVoiceLead, true)
    XCTAssertEqual(VoiceLeadingOptions.current(in: snapshot), .contrary)

    let state = try JSONDecoder().decode(StateFixture.self, from: Data(contentsOf: fixtureURL("state-contrary.json")))
    XCTAssertEqual(state.voiceLeading, "contrary")
    XCTAssertEqual(state.autoVoiceLead, true)
  }

  func testFeelFixtureDecodesTheFeelFields() throws {
    let snapshot = try snapshotFixture("snapshot-feel.json")
    XCTAssertEqual(snapshot.feel, FeelJSON(rhythm: "arpeggio", strum: "downUp", strumSpeed: "tight", humanise: "light",
                      arpPattern: "pinkyUpDown", arpRate: "half", arpRange: "two"))
    XCTAssertEqual(snapshot.meter, MeterJSON(num: 6, den: 8))
    XCTAssertEqual(snapshot.feelLimited, false)
  }

  func testHomeFixtureDecodesTheDefaultFeel() throws {
    let snapshot = try snapshotFixture("snapshot-home-progression.json")
    XCTAssertEqual(snapshot.feel, FeelJSON(rhythm: "block", strum: "off", strumSpeed: "medium", humanise: "off",
                                           arpPattern: "up", arpRate: "subdivision", arpRange: "one"))
    XCTAssertEqual(snapshot.meter, MeterJSON(num: 4, den: 4))
    XCTAssertEqual(snapshot.feelLimited, false)
  }

  func testFeelFieldsDecodeFromLiteralJSON() throws {
    let json = Self.phase2.replacingOccurrences(of: "\"followHost\":true,", with:
      "\"followHost\":true,\"feel\":{\"rhythm\":\"pulse\",\"strum\":\"up\",\"strumSpeed\":\"loose\",\"humanise\":\"heavy\"},"
      + "\"meter\":{\"num\":7,\"den\":8},\"feelLimited\":true,")
    let snapshot = try Self.decode(Snapshot.self, json)
    XCTAssertEqual(snapshot.feel, FeelJSON(rhythm: "pulse", strum: "up", strumSpeed: "loose", humanise: "heavy"))
    XCTAssertEqual(snapshot.meter, MeterJSON(num: 7, den: 8))
    XCTAssertEqual(snapshot.feelLimited, true)
  }

  func testAFourKeyFeelDecodesWithoutTheArpeggioFields() throws {
    let json = #"{"rhythm":"arpUpDown","strum":"off","strumSpeed":"medium","humanise":"off"}"#
    let feel = try Self.decode(FeelJSON.self, json)
    XCTAssertEqual(feel, FeelJSON(rhythm: "arpUpDown", strum: "off", strumSpeed: "medium", humanise: "off"))
    XCTAssertNil(feel.arpPattern)
    XCTAssertNil(feel.arpRate)
    XCTAssertNil(feel.arpRange)
  }

  func testASevenKeyFeelRoundTrips() throws {
    let feel = FeelJSON(rhythm: "arpeggio", strum: "off", strumSpeed: "medium", humanise: "off",
                        arpPattern: "thumbUpDown", arpRate: "half", arpRange: "two")
    let data = try JSONEncoder().encode(feel)
    XCTAssertEqual(try JSONDecoder().decode(FeelJSON.self, from: data), feel)
  }

  func testSnapshotsWithoutFeelFieldsStillDecode() throws {
    for json in [Self.phase1, Self.phase2] {
      let snapshot = try Self.decode(Snapshot.self, json)
      XCTAssertNil(snapshot.feel)
      XCTAssertNil(snapshot.meter)
      XCTAssertNil(snapshot.feelLimited)
    }
    XCTAssertNil(try snapshotFixture("snapshot-legacy-phase1.json").feel)
  }

  // MARK: - Keep a note (keep a note plan D17, D20)

  /// The engine's own keep-a-note snapshot (plan Task 5): C G Am F in Verse, FΔ7 Em7 Am7 CΔ7 in Chorus.
  func testTheKeepANoteFixtureDecodes() throws {
    let snapshot = try snapshotFixture("snapshot-keep-a-note.json")
    XCTAssertEqual(snapshot.revision, 16)
    XCTAssertNil(snapshot.hint, "with sections the top-level hint is null")
    let sections = try XCTUnwrap(snapshot.sections)
    XCTAssertEqual(sections.map(\.name), ["Verse", "Chorus"])
    XCTAssertEqual(sections[0].hint,
                   HintJSON(kind: "swap", note: HintNoteJSON(pc: 0, name: "C", spoken: "C"),
                            text: "Change G to Gsus4 to keep C in every chord.", eventId: 2,
                            from: HintChordJSON(root: 7, type: "maj", symbol: "G"),
                            to: HintChordJSON(root: 7, type: "sus4", symbol: "Gsus4"),
                            rowText: "Keeps C in every chord."))
    XCTAssertEqual(sections[1].hint, HintJSON(kind: "shared", note: HintNoteJSON(pc: 4, name: "E", spoken: "E"),
                                              text: "Every chord has E."))
    let tracks = try XCTUnwrap(snapshot.tracks)
    let bass = TrackGeneratedJSON(family: "bass", pattern: "keepANote", take: 0, takeCount: 2)
    let lead = TrackGeneratedJSON(family: "lead", pattern: "keepANote", take: 0, takeCount: 2)
    XCTAssertEqual(tracks.map(\.name), ["Bass", "Lead", "Track"])
    XCTAssertEqual(tracks.map(\.generated), [bass, lead, nil])
    XCTAssertEqual(tracks.map(\.recent), [[bass], [lead], nil])
    XCTAssertEqual(tracks.map(\.fill), [TrackFillJSON(chords: 5, asBefore: bass, keepANote: true),
                                        TrackFillJSON(chords: 1, asBefore: lead, keepANote: false), nil])
    XCTAssertEqual(tracks[0].notes.pitch, [36, 36, 36])
    XCTAssertEqual(tracks[0].notes.anchor, [1, 3, 4])
    XCTAssertEqual(tracks[1].notes.pitch, [84, 84, 84, 76, 76, 76, 76])
    XCTAssertEqual(tracks[1].notes.anchor, [1, 3, 4, 5, 6, 7, 8])
    XCTAssertEqual(tracks[2].notes.count, 0)
  }

  // MARK: - Move a note (design M9)

  /// The engine's own snapshot with moved notes: the tone of each sounding note and the move of each tone.
  func testTheMovedNotesFixtureDecodes() throws {
    let snapshot = try snapshotFixture("snapshot-moved-notes.json")
    XCTAssertEqual(snapshot.events.map(\.symbol), ["C", "Am7", "G9", "D5", "C"])
    XCTAssertEqual(snapshot.events.map(\.voicing), [[64, 67, 72], [67, 72, 76, 81], [67, 71, 74, 77, 81], [62, 81], [52, 60, 67]])
    XCTAssertEqual(snapshot.events.map(\.voicingTones), [[1, 2, 0], [3, 1, 2, 0], [0, 1, 2, 3, 4], [0, 1], [1, 0, 2]])
    XCTAssertEqual(snapshot.events.map(\.toneMoves), [[1, 0, 0], [0, 0, 0, -1], [0, 0, 0, 0, 0], [0, 1], [0, -1, 0]])
    XCTAssertEqual(snapshot.events.map(\.manualVoicing), [true, true, false, true, true])
  }

  func testASnapshotWithoutTheMoveANoteMembersDecodesThemAsNil() throws {
    for event in try Self.decode(Snapshot.self, Self.phase2).events + snapshotFixture("snapshot-legacy-phase1.json").events {
      XCTAssertNil(event.voicingTones, event.symbol)
      XCTAssertNil(event.toneMoves, event.symbol)
    }
  }

  func testTheTopLevelHintDecodes() throws {
    XCTAssertEqual(try snapshotFixture("snapshot-contrary.json").hint?.text, "Change G to Gsus2 to keep A in every chord.")
  }

  /// A snapshot from before keep a note has none of its three members (plan D18).
  func testASnapshotWithoutTheKeepANoteMembersDecodes() throws {
    XCTAssertNil(try snapshotFixture("snapshot-legacy-phase1.json").hint)
    let url = try Self.fixturesDirectory().appendingPathComponent("snapshot-keep-a-note.json")
    var object = try XCTUnwrap(try JSONSerialization.jsonObject(with: Data(contentsOf: url)) as? [String: Any])
    object.removeValue(forKey: "hint")
    object["sections"] = try XCTUnwrap(object["sections"] as? [[String: Any]]).map { section in
      section.filter { $0.key != "hint" }
    }
    object["tracks"] = try XCTUnwrap(object["tracks"] as? [[String: Any]]).map { track -> [String: Any] in
      var track = track
      if let fill = track["fill"] as? [String: Any] { track["fill"] = fill.filter { $0.key != "keepANote" } }
      return track
    }
    let older = try JSONDecoder().decode(Snapshot.self, from: JSONSerialization.data(withJSONObject: object))
    XCTAssertNil(older.hint)
    XCTAssertEqual(older.sections?.map(\.hint), [nil, nil])
    XCTAssertEqual(older.tracks?.map { $0.fill?.chords }, [5, 1, nil])
    XCTAssertEqual(older.tracks?.map { $0.fill?.keepANote }, [nil, nil, nil])
  }

  /// `keepANote` is read off the wire (`TrackFillJSON` names its keys, so a property alone would stay nil for ever).
  func testTheFillReportDecodesFromJSON() throws {
    func fill(_ json: String) throws -> TrackFillJSON {
      try JSONDecoder().decode(TrackFillJSON.self, from: Data(json.utf8))
    }
    XCTAssertEqual(try fill(#"{"chords":2,"keepANote":true}"#).keepANote, true)
    XCTAssertEqual(try fill(#"{"chords":2,"keepANote":false}"#).keepANote, false)
    XCTAssertNil(try fill(#"{"chords":2}"#).keepANote)
  }

  func testRequiredFixturesArePresent() throws {
    let directory = try Self.fixturesDirectory()
    for name in Self.requiredFixtures {
      XCTAssertTrue(FileManager.default.fileExists(atPath: directory.appendingPathComponent(name).path), "missing \(name)")
    }
  }

  func testEverySnapshotFixtureDecodes() throws {
    let files = try fixtures(prefix: "snapshot-")
    XCTAssertGreaterThanOrEqual(files.count, 4, "the four required snapshot fixtures")
    for url in files {
      let name = url.lastPathComponent
      do {
        let snapshot = try JSONDecoder().decode(Snapshot.self, from: Data(contentsOf: url))
        XCTAssertEqual(snapshot.schema, 1, name)
        XCTAssertGreaterThan(snapshot.palette.tiers, 0, name)
        XCTAssertFalse(snapshot.palette.cells.isEmpty, name)
        XCTAssertEqual(Set(snapshot.palette.cells.map(\.id)).count, snapshot.palette.cells.count, "\(name): cell ids unique")
        XCTAssertEqual(Set(snapshot.events.map(\.id)).count, snapshot.events.count, "\(name): event ids unique")
        if let applied = snapshot.applied {
          XCTAssertEqual(Set(applied.map(\.id)).count, applied.count, "\(name): applied ids unique")
        }
      } catch {
        XCTFail("\(name) does not decode: \(error)")
      }
    }
  }

  /// The home progression two octaves down (progression octave design): the setting, and notes that sound 24 lower.
  func testTheProgressionOctaveFixtureSoundsTwoOctavesDown() throws {
    let down = try snapshotFixture("snapshot-progression-octave.json")
    let home = try snapshotFixture("snapshot-home-progression.json")
    XCTAssertEqual(down.progressionOctave, ProgressionOctaveJSON(value: -2, min: -3, max: 2))
    XCTAssertEqual(home.progressionOctave, ProgressionOctaveJSON(value: 0, min: -3, max: 2))
    XCTAssertEqual(try XCTUnwrap(down.events.first).voicing, try XCTUnwrap(home.events.first).voicing.map { $0 - 24 })
  }

  /// The legacy Phase 1 fixture predates presets; the generated ones decode with or without them.
  func testLegacyFixtureHasNoPresets() throws {
    XCTAssertNil(try snapshotFixture("snapshot-legacy-phase1.json").presets)
  }

  /// The persistent state (`stateJson`) as far as these tests read it. The UI itself has no type for it
  /// (the plug-in shell stores and loads the text), so this lives here.
  private struct StateFixture: Decodable {
    struct Event: Decodable {
      let id: Int
      let root: Int
      let type: String
      let lengthBeats: Double
      let inversion: Int?
      let manualVoicing: Bool?
    }
    let schema: Int
    let projectKey: KeyJSON
    let browsedKey: KeyJSON
    let autoVoiceLead: Bool?
    let voiceLeading: String?
    let transposeWithKey: Bool?
    let keyHintSeen: Bool?
    let events: [Event]
    /// A saved state's section: the four core members and, only for a variation, `{kind, take, source}` (section
    /// variations plan D4), which is not the snapshot's `variation` (`SectionVariationJSON`).
    struct Section: Decodable {
      let id: Int
      let name: String
      let colourIndex: Int
      let firstEventIndex: Int
      let variation: Variation?
      /// The core members as the snapshot's `SectionJSON`, to compare against it.
      var core: SectionJSON { SectionJSON(id: id, name: name, colourIndex: colourIndex, firstEventIndex: firstEventIndex) }
    }
    struct Variation: Decodable, Equatable {
      let kind: String
      let take: Int
      let source: Int
    }
    let sections: [Section]?
  }

  /// A saved state with a variation record (`{kind, take, source}` only, section variations plan D4): the state's sections
  /// have their own shape, not the snapshot's `SectionJSON`, whose record also needs `label` and `takeCount`.
  func testAStateWithAVariationRecordDecodesThroughTheStatesOwnSectionMirror() throws {
    let inline = """
      {"schema":1,"projectKey":{"tonic":{"letter":"C","alter":0},"mode":"Ionian"},
       "browsedKey":{"tonic":{"letter":"C","alter":0},"mode":"Ionian"},"events":[],
       "sections":[{"id":1,"name":"Verse","colourIndex":0,"firstEventIndex":0},
                   {"id":2,"name":"Verse 2","colourIndex":0,"firstEventIndex":2,
                    "variation":{"kind":"ending","take":3,"source":1}}]}
      """
    let state = try Self.decode(StateFixture.self, inline)
    XCTAssertEqual(state.sections?.map(\.core), [
      SectionJSON(id: 1, name: "Verse", colourIndex: 0, firstEventIndex: 0),
      SectionJSON(id: 2, name: "Verse 2", colourIndex: 0, firstEventIndex: 2)])
    XCTAssertNil(state.sections?[0].variation)
    XCTAssertEqual(state.sections?[1].variation, StateFixture.Variation(kind: "ending", take: 3, source: 1))
  }

  func testStateReadsTheKeyTransposeFlags() throws {
    let state = try JSONDecoder().decode(StateFixture.self, from: Data(contentsOf: fixtureURL("state-progression.json")))
    XCTAssertEqual(state.transposeWithKey, false)
    XCTAssertEqual(state.keyHintSeen, false)
    let inline = """
      {"schema":1,"projectKey":{"tonic":{"letter":"C","alter":0},"mode":"Ionian"},
       "browsedKey":{"tonic":{"letter":"C","alter":0},"mode":"Ionian"},
       "transposeWithKey":true,"keyHintSeen":true,"events":[]}
      """
    let on = try Self.decode(StateFixture.self, inline)
    XCTAssertEqual(on.transposeWithKey, true)
    XCTAssertEqual(on.keyHintSeen, true)
    let absent = """
      {"schema":1,"projectKey":{"tonic":{"letter":"C","alter":0},"mode":"Ionian"},
       "browsedKey":{"tonic":{"letter":"C","alter":0},"mode":"Ionian"},"events":[]}
      """
    let none = try Self.decode(StateFixture.self, absent)
    XCTAssertNil(none.transposeWithKey)
    XCTAssertNil(none.keyHintSeen)
  }

  func testEveryStateFixtureIsASchemaOneDocument() throws {
    let files = try fixtures(prefix: "state-")
    XCTAssertFalse(files.isEmpty, "at least state-progression.json")
    for url in files {
      let name = url.lastPathComponent
      do {
        let state = try JSONDecoder().decode(StateFixture.self, from: Data(contentsOf: url))
        XCTAssertEqual(state.schema, 1, name)
        XCTAssertFalse(state.events.isEmpty, "\(name) has events")
      } catch {
        XCTFail("\(name) does not decode: \(error)")
      }
    }
  }

  /// The progression every progression fixture holds: C (4 beats), Am (4, manual, inversion 1), F (2),
  /// G7 (6) in C major, auto voice-leading on, sections "Verse" at 0 (colour 0) and "Chorus" at 2
  /// (colour 3).
  private static let progressionRoots = [0, 9, 5, 7]
  private static let progressionTypes = ["maj", "min", "maj", "7"]
  private static let progressionLengths: [Double] = [4, 4, 2, 6]
  private static let progressionSections = [
    SectionJSON(id: 1, name: "Verse", colourIndex: 0, firstEventIndex: 0),
    SectionJSON(id: 2, name: "Chorus", colourIndex: 3, firstEventIndex: 2),
  ]

  func testStateProgressionFixture() throws {
    let state = try JSONDecoder().decode(StateFixture.self, from: Data(contentsOf: fixtureURL("state-progression.json")))
    XCTAssertEqual(state.projectKey, KeyJSON(tonic: TonicJSON(letter: "C", alter: 0), mode: "Ionian"))
    XCTAssertEqual(state.events.map(\.id), [1, 2, 3, 4])
    XCTAssertEqual(state.events.map(\.root), Self.progressionRoots)
    XCTAssertEqual(state.events.map(\.type), Self.progressionTypes)
    XCTAssertEqual(state.events.map(\.lengthBeats), Self.progressionLengths)
    XCTAssertEqual(state.events.map(\.manualVoicing), [false, true, false, false])
    XCTAssertEqual(state.events.map(\.inversion), [0, 1, 0, 0])
    XCTAssertEqual(state.autoVoiceLead, true)
    XCTAssertEqual(state.sections?.map(\.core), Self.progressionSections)
  }

  /// Checks `snapshot` against the progression fixture's document (both progression snapshots share it).
  private func checkProgression(_ snapshot: Snapshot, file: StaticString = #filePath, line: UInt = #line) {
    XCTAssertEqual(snapshot.projectKey, KeyJSON(tonic: TonicJSON(letter: "C", alter: 0), mode: "Ionian"), file: file, line: line)
    XCTAssertEqual(snapshot.events.map(\.id), [1, 2, 3, 4], file: file, line: line)
    XCTAssertEqual(snapshot.events.map(\.symbol), ["C", "Am", "F", "G7"], file: file, line: line)
    XCTAssertEqual(snapshot.events.map(\.root), Self.progressionRoots, file: file, line: line)
    XCTAssertEqual(snapshot.events.map(\.type), Self.progressionTypes, file: file, line: line)
    XCTAssertEqual(snapshot.events.map(\.roman), ["I", "vi", "IV", "V7"], file: file, line: line)
    XCTAssertEqual(snapshot.events.map(\.function), ["T", "T", "PD", "D"], file: file, line: line)
    XCTAssertEqual(snapshot.events.map(\.lengthBeats), Self.progressionLengths, file: file, line: line)
    XCTAssertEqual(snapshot.events.map(\.startBeat), [0, 4, 8, 10], file: file, line: line)
    XCTAssertEqual(snapshot.endBeat, 16, file: file, line: line)
    XCTAssertEqual(snapshot.events.map(\.manualVoicing), [false, true, false, false], "Am is manual", file: file, line: line)
    XCTAssertEqual(snapshot.events.map(\.inversion), [0, 1, 0, 0], file: file, line: line)
    XCTAssertEqual(snapshot.autoVoiceLead, true, file: file, line: line)
    // The snapshot's sections carry the variation members the state's do not (section variations plan D18): the core
    // members are the state's, the new ones are asserted on their own.
    XCTAssertEqual(snapshot.sections?.map(\.core), Self.progressionSections, file: file, line: line)
    for section in snapshot.sections ?? [] {
      XCTAssertEqual(section.variations?.map(\.kind),
                     ["ending", "turnaround", "secondHalf", "colour", "halfTime", "doubleTime"],
                     "\(section.name) lists the six kinds", file: file, line: line)
      XCTAssertEqual(section.variations?.compactMap(\.reason), [], "\(section.name): every kind free", file: file, line: line)
      XCTAssertNil(section.variation, "\(section.name) is a plain section", file: file, line: line)
    }
    XCTAssertEqual(snapshot.selectedEventId, 3, file: file, line: line)
    XCTAssertFalse(snapshot.suggestions?.isEmpty ?? true, "suggestions after the selected chord", file: file, line: line)
    guard snapshot.events.count >= 2 else {
      return XCTFail("the why checks need at least two events", file: file, line: line)
    }
    XCTAssertNil(snapshot.events[0].why, "the first event has no why", file: file, line: line)
    for event in snapshot.events.dropFirst() {
      XCTAssertFalse(event.why?.text.isEmpty ?? true, "event \(event.id) has a why sentence", file: file, line: line)
    }
  }

  func testHomeProgressionFixture() throws {
    let snapshot = try snapshotFixture("snapshot-home-progression.json")
    checkProgression(snapshot)
    XCTAssertEqual(snapshot.browsedKey, snapshot.projectKey)
    XCTAssertEqual(snapshot.homeTriads, [], "home: homeTriads present and empty")
    XCTAssertTrue(snapshot.homeRow.isEmpty)
  }

  func testBrowsingProgressionFixtureCarriesTheHomeRow() throws {
    let snapshot = try snapshotFixture("snapshot-browsing-progression.json")
    checkProgression(snapshot)
    XCTAssertEqual(snapshot.browsedKey, KeyJSON(tonic: TonicJSON(letter: "A", alter: 0), mode: "Aeolian"))
    XCTAssertEqual(snapshot.browsedKeyName, "A Aeolian")
    XCTAssertEqual(snapshot.homeRow.map(\.id), (0..<7).map { "home-\($0)" })
    XCTAssertEqual(snapshot.homeRow.map(\.degree), Array(0..<7))
    XCTAssertTrue(snapshot.homeRow.allSatisfy { $0.tier == 1 })
    XCTAssertEqual(snapshot.homeRow.map(\.symbol), ["C", "Dm", "Em", "F", "G", "Am", "Bmb5"], "the project key's triads")
    XCTAssertEqual(snapshot.homeRow.map(\.roman), ["I", "ii", "iii", "IV", "V", "vi", "vii°"])
    XCTAssertEqual(snapshot.palette.cells.filter { $0.tier == 1 }.map(\.symbol), ["Am", "Bmb5", "C", "Dm", "Em", "F", "G"],
                   "the browsed key's triads")
    XCTAssertTrue(Set(snapshot.homeRow.map(\.id)).isDisjoint(with: snapshot.palette.cells.map(\.id)))
  }

  func testHomeEmptyFixture() throws {
    let snapshot = try snapshotFixture("snapshot-home-empty.json")
    XCTAssertTrue(snapshot.events.isEmpty)
    XCTAssertEqual(snapshot.endBeat, 0)
    XCTAssertEqual(snapshot.browsedKey, snapshot.projectKey)
    XCTAssertNil(snapshot.selectedEventId)
    XCTAssertEqual(snapshot.sections, [])
    XCTAssertEqual(snapshot.homeTriads, [])
    XCTAssertFalse(snapshot.suggestions?.isEmpty ?? true, "the \"Start with\" suggestions")
    XCTAssertEqual(snapshot.suggestions?.first?.symbol, "C", "an empty document opens with the tonic triad")
  }

  func testLegacyPhase1FixtureHasNoPhase2Fields() throws {
    let snapshot = try snapshotFixture("snapshot-legacy-phase1.json")
    XCTAssertEqual(snapshot.events.map(\.symbol), ["C", "G7"])
    XCTAssertEqual(snapshot.events.map(\.type), ["maj", "7"])
    XCTAssertEqual(snapshot.events.last?.voicing, [67, 71, 74, 77])
    XCTAssertNil(snapshot.autoVoiceLead)
    XCTAssertNil(snapshot.selectedEventId)
    XCTAssertNil(snapshot.sections)
    XCTAssertNil(snapshot.suggestions)
    XCTAssertNil(snapshot.homeTriads)
    XCTAssertTrue(snapshot.homeRow.isEmpty)
    XCTAssertNil(snapshot.applied)
    for event in snapshot.events {
      XCTAssertNil(event.function, "event \(event.id)")
      XCTAssertNil(event.tension, "event \(event.id)")
      XCTAssertNil(event.inversion, "event \(event.id)")
      XCTAssertNil(event.octave, "event \(event.id)")
      XCTAssertNil(event.manualVoicing, "event \(event.id)")
      XCTAssertNil(event.why, "event \(event.id)")
    }
    for cell in snapshot.palette.cells {
      XCTAssertNil(cell.function, "cell \(cell.id)")
      XCTAssertNil(cell.tension, "cell \(cell.id)")
      XCTAssertNil(cell.engineId, "cell \(cell.id)")
    }
  }

  // MARK: - Tracks (tracks design D6)

  func testTracksFixtureCarriesTheTopLevelKeys() throws {
    let snapshot = try snapshotFixture("snapshot-tracks.json")
    XCTAssertEqual(snapshot.ticksPerBeat, 960)
    XCTAssertEqual(snapshot.revision, 15)
    XCTAssertEqual(snapshot.chordsMuted, false)
    XCTAssertEqual(snapshot.chordsSolo, false)
    XCTAssertEqual(snapshot.chordsAudible, false)
    XCTAssertEqual(snapshot.noteSelection, NoteSelectionJSON(trackId: 2, ids: [4, 5]))
    XCTAssertEqual(snapshot.trackLimits, TrackLimitsJSON(maxTracks: 4, maxNotesPerTrack: 1024, minNoteTicks: 30, maxPolyphony: 8,
                                                         maxOnsetsPerBeat: 15))
  }

  func testTracksFixtureDecodesBothTracks() throws {
    let snapshot = try snapshotFixture("snapshot-tracks.json")
    let tracks = try XCTUnwrap(snapshot.tracks)
    XCTAssertEqual(tracks.map(\.id), [1, 2])
    XCTAssertEqual(tracks.map(\.name), ["Bass", "Lead"])
    XCTAssertEqual(tracks.map(\.role), [.bass, .lead])
    XCTAssertEqual(tracks.map(\.mute), [true, false])
    XCTAssertEqual(tracks.map(\.solo), [false, true])
    XCTAssertEqual(tracks.map(\.audible), [false, true])

    let bass = tracks[0].notes
    XCTAssertEqual(bass.count, 3)
    XCTAssertEqual(bass.id, [1, 2, 3])
    XCTAssertEqual(bass.pitch, [36, 45, 41])
    XCTAssertEqual(bass.start, [0, 3840, 9120])
    XCTAssertEqual(bass.length, [960, 1920, 480])
    XCTAssertEqual(bass.velocity, [100, 90, 80])
    XCTAssertEqual(bass.anchor, [1, 2, 3])
    XCTAssertEqual(bass.offset, [0, 0, 1440])
    XCTAssertEqual(bass.active, [true, true, false])
    let inactive = bass[2]
    XCTAssertFalse(inactive.active)
    XCTAssertEqual(inactive.start, 9120, "the derived absolute tick: chord 3 starts at beat 8 (7680) plus the 1440 offset")
    XCTAssertEqual(inactive.end, 9600)
    XCTAssertEqual(bass.index(ofId: 2), 1)
    XCTAssertNil(bass.index(ofId: 4))

    let lead = tracks[1].notes
    XCTAssertEqual(lead.count, 2)
    XCTAssertEqual(lead[0], RollNote(id: 4, pitch: 72, start: 960, length: 480, velocity: 110, anchor: 1, offset: 960, active: true))
    XCTAssertEqual(lead.index(ofId: 5), 1)
    XCTAssertEqual(tracks[1].selectedIds(in: snapshot.noteSelection), [4, 5])
    XCTAssertEqual(tracks[0].selectedIds(in: snapshot.noteSelection), [])
    XCTAssertEqual(snapshot.track(id: 2)?.name, "Lead")
  }

  func testTracksFixtureEventsCarryPlaySpansAndGuides() throws {
    let snapshot = try snapshotFixture("snapshot-tracks.json")
    XCTAssertEqual(snapshot.events.map(\.playStart), [0, 4, 8, 9])
    XCTAssertEqual(snapshot.events.map(\.playEnd), [4, 8, 9, 15])
    let guide = try XCTUnwrap(snapshot.events[0].guide)
    XCTAssertEqual(guide.roles, [.root, .outside, .tension, .outside, .chord, .avoid, .outside, .chord, .outside, .tension, .outside,
                                 .tension])
    XCTAssertEqual(guide.scale, 2741)
    XCTAssertEqual(guide.degrees, ["R", "b2", "2", "b3", "3", "4", "#4", "5", "b6", "6", "b7", "7"])
    XCTAssertEqual(guide.names, ["C", "Db", "D", "Eb", "E", "F", "F#", "G", "Ab", "A", "Bb", "B"])
    XCTAssertEqual(guide.role(pc: 0), .root)
    XCTAssertEqual(guide.role(pc: 4), .chord)
    XCTAssertEqual(guide.role(pc: 5), .avoid)
    XCTAssertTrue(guide.inScale(pc: 5))
    XCTAssertFalse(guide.inScale(pc: 6))
    // Event 2 is Am over C major: A is the root, F is an avoid note.
    let am = try XCTUnwrap(snapshot.events[1].guide)
    XCTAssertEqual(am.role(pc: 9), .root)
    XCTAssertEqual(am.role(pc: 0), .chord)
    XCTAssertEqual(am.names[1], "C#")
    XCTAssertEqual(am.displayName(pc: 10), "B♭")
    XCTAssertEqual(am.role(pc: 5), .avoid)
    XCTAssertEqual(am.displayDegree(pc: 10), "♭2")
    XCTAssertEqual(am.displayDegree(pc: 22), "♭2")
    XCTAssertEqual(am.displayDegree(pc: 9), "R")
    XCTAssertEqual(GuideJSON(roles: [], scale: 0, degrees: ["R"], names: ["C"]).displayDegree(pc: 5), "")
  }

  /// Every fixture that predates the tracks (the legacy Phase 1 file, the inline Phase 2 string) decodes with
  /// every tracks field nil, and the fixtures written after them carry them all.
  func testSnapshotsWithoutTheTracksKeysDecodeThemAsNil() throws {
    let legacy = try snapshotFixture("snapshot-legacy-phase1.json")
    let phase2 = try Self.decode(Snapshot.self, Self.phase2)
    for snapshot in [legacy, phase2, try Self.decode(Snapshot.self, Self.phase1)] {
      XCTAssertNil(snapshot.ticksPerBeat)
      XCTAssertNil(snapshot.revision)
      XCTAssertNil(snapshot.tracks)
      XCTAssertNil(snapshot.chordsMuted)
      XCTAssertNil(snapshot.chordsSolo)
      XCTAssertNil(snapshot.chordsAudible)
      XCTAssertNil(snapshot.noteSelection)
      XCTAssertNil(snapshot.trackLimits)
      XCTAssertNil(snapshot.fit)
      XCTAssertEqual(snapshot.ticksPerBeatOrDefault, 960)
      for event in snapshot.events {
        XCTAssertNil(event.playStart, "event \(event.id)")
        XCTAssertNil(event.playEnd, "event \(event.id)")
        XCTAssertNil(event.guide, "event \(event.id)")
      }
    }
  }

  func testNewerFixturesCarryTheTracksKeys() throws {
    for name in ["snapshot-home-progression.json", "snapshot-feel.json", "snapshot-home-empty.json"] {
      let snapshot = try snapshotFixture(name)
      XCTAssertEqual(snapshot.ticksPerBeat, 960, name)
      XCTAssertNotNil(snapshot.revision, name)
      XCTAssertEqual(snapshot.tracks?.count, 0, "\(name): no tracks")
      XCTAssertNil(snapshot.noteSelection, name)
      XCTAssertEqual(snapshot.trackLimits?.maxTracks, 4, name)
    }
  }

  func testTheFitFixtureDecodesTheFitList() throws {
    let fit = try XCTUnwrap(try snapshotFixture("snapshot-fit.json").fit)
    XCTAssertEqual(fit.trackId, 1)
    XCTAssertEqual(fit.eventId, 2)
    XCTAssertEqual(fit.targets, [2])
    XCTAssertEqual(fit.noteCount, 3)
    XCTAssertFalse(fit.selectedOnly)
    XCTAssertEqual(fit.rows.count, 9)
    let first = fit.rows[0]
    XCTAssertEqual(first.symbol, "F")
    XCTAssertEqual(first.voicing, [65, 69, 72])
    XCTAssertEqual(first.id, "5/maj")
    XCTAssertEqual(fit.rows.filter(\.now).count, 1)
    XCTAssertEqual(fit.rows.last?.symbol, "Am")
    XCTAssertEqual(fit.rows.last?.now, true)
  }

  func testEveryOlderFixtureAndAnExplicitNullDecodeFitAsNil() throws {
    for url in try fixtures(prefix: "snapshot-") where url.lastPathComponent != "snapshot-fit.json" {
      let snapshot = try JSONDecoder().decode(Snapshot.self, from: Data(contentsOf: url))
      XCTAssertNil(snapshot.fit, url.lastPathComponent)
    }
    var object = try XCTUnwrap(
      try JSONSerialization.jsonObject(with: Data(contentsOf: fixtureURL("snapshot-fit.json"))) as? [String: Any])
    object["fit"] = NSNull()
    let nulled = try JSONDecoder().decode(Snapshot.self, from: JSONSerialization.data(withJSONObject: object))
    XCTAssertNil(nulled.fit)
  }
}

extension SectionJSON {
  /// The four members the state's sections write too, without the snapshot's `variations` and `variation`
  /// (`sectionCore`, section variations plan Task 6b): the full-section comparisons of state against snapshot compare these.
  var core: SectionJSON { SectionJSON(id: id, name: name, colourIndex: colourIndex, firstEventIndex: firstEventIndex) }
}
