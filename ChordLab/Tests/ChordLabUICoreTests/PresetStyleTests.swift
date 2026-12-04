import XCTest
@testable import ChordLabUICore

/// The Presets popover's pure logic (UI/Core/PresetStyle.swift, plan P7): the load mode, grouping by genre,
/// sections by the key, the row's accessibility label, the `loadPreset` command, and when the
/// popover closes after a click.
final class PresetStyleTests: XCTestCase {
  private static func preset(_ id: String, genre: String, tonality: String = "Major", fits: Bool = true,
                             name: String? = nil, numerals: String = "I – IV – V – I") -> PresetJSON {
    PresetJSON(id: id, name: name ?? id, genre: genre, tonality: tonality, numerals: numerals, fits: fits)
  }

  // MARK: - PresetLoadMode

  /// The raw values are the engine's wire names (`loadPreset {id, mode}`).
  func testLoadModeRawValuesArePinned() {
    XCTAssertEqual(PresetLoadMode.append.rawValue, "append")
    XCTAssertEqual(PresetLoadMode.replace.rawValue, "replace")
    XCTAssertNil(PresetLoadMode(rawValue: "Append"))
  }

  func testLoadModesInPickerOrderWithTitles() {
    XCTAssertEqual(PresetLoadMode.allCases, [.append, .replace])
    XCTAssertEqual(PresetLoadMode.allCases.map(\.title), ["Add to end", "Replace progression"])
    XCTAssertEqual(PresetLoadMode.allCases.map { $0.title(tracksHaveNotes: false) }, ["Add to end", "Replace progression"])
    XCTAssertEqual(PresetLoadMode.allCases.map { $0.title(tracksHaveNotes: true) }, ["Add to end", "Replace progression and notes"],
                   "plan Task 20: Replace also clears the tracks' notes")
    XCTAssertEqual(PresetLoadMode.allCases.map(\.id), ["append", "replace"])
  }

  func testLoadModeDefaultAndStorageKey() {
    XCTAssertEqual(PresetLoadMode.defaultMode, .append)
    XCTAssertEqual(PresetLoadMode.storageKey, "chordlab.presetLoadMode")
  }

  // MARK: - Grouping

  func testGroupsByGenreInFirstAppearanceOrder() {
    let presets = [Self.preset("axis", genre: "Pop"), Self.preset("sensitive", genre: "Pop"),
                   Self.preset("mixolydian-rock", genre: "Rock"), Self.preset("blues-12", genre: "Blues", tonality: "Any")]
    let groups = PresetStyle.groups(presets)
    XCTAssertEqual(groups.map(\.genre), ["Pop", "Rock", "Blues"])
    XCTAssertEqual(groups.map { $0.presets.map(\.id) }, [["axis", "sensitive"], ["mixolydian-rock"], ["blues-12"]])
    XCTAssertEqual(groups.map(\.id), ["Pop", "Rock", "Blues"])
  }

  /// A genre that reappears later joins its first group, keeping the table order within it.
  func testNonContiguousGenreJoinsItsFirstGroupInOrder() {
    let presets = [Self.preset("a", genre: "Pop"), Self.preset("b", genre: "Jazz"),
                   Self.preset("c", genre: "Pop"), Self.preset("d", genre: "Jazz"), Self.preset("e", genre: "Pop")]
    let groups = PresetStyle.groups(presets)
    XCTAssertEqual(groups.map(\.genre), ["Pop", "Jazz"])
    XCTAssertEqual(groups.map { $0.presets.map(\.id) }, [["a", "c", "e"], ["b", "d"]])
  }

  func testNoPresetsNoGroups() {
    XCTAssertEqual(PresetStyle.groups([]), [])
  }

  /// Genres are compared exactly: "Folk / Country" is one genre, "pop" is not "Pop".
  func testGenresAreComparedExactly() {
    let presets = [Self.preset("a", genre: "Folk / Country"), Self.preset("b", genre: "Folk / Country"),
                   Self.preset("c", genre: "pop"), Self.preset("d", genre: "Pop")]
    XCTAssertEqual(PresetStyle.groups(presets).map(\.genre), ["Folk / Country", "pop", "Pop"])
  }

  // MARK: - Sections

  private static let minorKey = "D♯ Phrygian"
  private static let caption = "They still load, starting on D♯; some of their chords fall outside D♯ Phrygian."

  /// A minor key: the Major presets leave the first section for "Written for major keys" with the caption; Any stays.
  func testMinorKeyPutsMajorPresetsInASecondSection() {
    let presets = [Self.preset("axis", genre: "Pop", tonality: "Major", fits: false),
                   Self.preset("blues", genre: "Blues", tonality: "Any"),
                   Self.preset("lament", genre: "Classical", tonality: "Minor"),
                   Self.preset("rock", genre: "Rock", tonality: "Major", fits: false)]
    let sections = PresetStyle.sections(presets, keyName: Self.minorKey, tonicName: "D♯")
    XCTAssertEqual(sections.map(\.title), ["For minor keys like D♯ Phrygian", "Written for major keys"])
    XCTAssertEqual(sections.map(\.caption), [nil, Self.caption])
    XCTAssertEqual(sections[0].groups.map(\.genre), ["Blues", "Classical"])
    XCTAssertEqual(sections[1].groups.map { $0.presets.map(\.id) }, [["axis"], ["rock"]])
    XCTAssertEqual(sections.map(\.id), ["fits", "other-Major"])
  }

  func testMajorKeyPutsMinorPresetsInASecondSection() {
    let presets = [Self.preset("axis", genre: "Pop"), Self.preset("blues", genre: "Blues", tonality: "Any"),
                   Self.preset("lament", genre: "Classical", tonality: "Minor", fits: false)]
    let sections = PresetStyle.sections(presets, keyName: "C Major", tonicName: "C")
    XCTAssertEqual(sections.map(\.title), ["For major keys like C Major", "Written for minor keys"])
    XCTAssertEqual(sections[1].caption, "They still load, starting on C; some of their chords fall outside C Major.")
    XCTAssertEqual(sections[0].groups.flatMap(\.presets).map(\.id), ["axis", "blues"])
  }

  func testEverythingFittingIsOneSection() {
    let presets = [Self.preset("axis", genre: "Pop"), Self.preset("blues", genre: "Blues", tonality: "Any")]
    let sections = PresetStyle.sections(presets, keyName: "C Major", tonicName: "C")
    XCTAssertEqual(sections.map(\.title), ["For major keys like C Major"])
    XCTAssertNil(sections[0].caption)
  }

  func testOnlyAnyFittingSaysForThisKey() {
    let presets = [Self.preset("blues", genre: "Blues", tonality: "Any"),
                   Self.preset("axis", genre: "Pop", fits: false)]
    XCTAssertEqual(PresetStyle.sections(presets, keyName: "C Major", tonicName: "C").map(\.title), ["For this key", "Written for major keys"])
  }

  /// Fitting presets that disagree about their tonality also say "For this key".
  func testDisagreeingFittingPresetsSayForThisKey() {
    let presets = [Self.preset("a", genre: "Pop"), Self.preset("b", genre: "Pop", tonality: "Minor")]
    XCTAssertEqual(PresetStyle.sections(presets, keyName: "C Major", tonicName: "C").map(\.title), ["For this key"])
  }

  func testAnUnknownTonalityGetsOtherKeys() {
    let presets = [Self.preset("a", genre: "Pop"), Self.preset("x", genre: "Pop", tonality: "Modal", fits: false),
                   Self.preset("y", genre: "Pop", tonality: "Modal", fits: false),
                   Self.preset("z", genre: "Pop", tonality: "Dorian", fits: false),
                   Self.preset("w", genre: "Pop", tonality: "", fits: false)]
    let sections = PresetStyle.sections(presets, keyName: "C Major", tonicName: "C")
    XCTAssertEqual(sections.map(\.title), ["For major keys like C Major", "Written for modal keys",
                                           "Written for dorian keys", "Written for other keys"])
    XCTAssertEqual(sections[1].groups.flatMap(\.presets).map(\.id), ["x", "y"])
    XCTAssertEqual(Set(sections.map(\.id)).count, 4)
  }

  /// Sections follow each tonality's first appearance; genres and presets keep the table order inside them.
  func testTableOrderIsKeptInsideSections() {
    let presets = [Self.preset("m1", genre: "Jazz", tonality: "Minor", fits: false),
                   Self.preset("a1", genre: "Pop", tonality: "Major", fits: false),
                   Self.preset("m2", genre: "Rock", tonality: "Minor", fits: false),
                   Self.preset("a2", genre: "Jazz", tonality: "Major", fits: false),
                   Self.preset("m3", genre: "Jazz", tonality: "Minor", fits: false),
                   Self.preset("f1", genre: "Rock", tonality: "Any"), Self.preset("f2", genre: "Pop", tonality: "Any")]
    let sections = PresetStyle.sections(presets, keyName: "C Major", tonicName: "C")
    XCTAssertEqual(sections.map(\.title), ["For this key", "Written for minor keys", "Written for major keys"])
    XCTAssertEqual(sections[0].groups.map(\.genre), ["Rock", "Pop"])
    XCTAssertEqual(sections[1].groups.map(\.genre), ["Jazz", "Rock"])
    XCTAssertEqual(sections[1].groups.map { $0.presets.map(\.id) }, [["m1", "m3"], ["m2"]])
    XCTAssertEqual(sections[2].groups.map { $0.presets.map(\.id) }, [["a1"], ["a2"]])
  }

  func testWithoutAKeyThereIsOnePlainUntitledSection() {
    let presets = [Self.preset("a", genre: "Pop", fits: false), Self.preset("b", genre: "Rock", tonality: "Minor")]
    let sections = PresetStyle.sections(presets, keyName: nil)
    XCTAssertEqual(sections.count, 1)
    XCTAssertNil(sections[0].title)
    XCTAssertNil(sections[0].caption)
    XCTAssertEqual(sections[0].groups, PresetStyle.groups(presets))
  }

  func testNoPresetsNoSections() {
    XCTAssertEqual(PresetStyle.sections([], keyName: "C Major"), [])
    XCTAssertEqual(PresetStyle.sections([], keyName: nil), [])
  }

  // MARK: - Numerals

  /// The engine's ASCII accidentals become glyphs, as on every other numeral; the separators and the
  /// quality marks pass through.
  func testNumeralsTakeGlyphs() {
    let andalusian = Self.preset("andalusian", genre: "Film / Epic", tonality: "Minor", numerals: "i – bVII – bVI – V7")
    XCTAssertEqual(PresetStyle.numerals(andalusian), "i – ♭VII – ♭VI – V7")
    let rnb = Self.preset("rnb-ii-v", genre: "R&B / Neo-soul", numerals: "ii9 – V7 – IΔ9 – vi7")
    XCTAssertEqual(PresetStyle.numerals(rnb), "ii9 – V7 – IΔ9 – vi7")
  }

  // MARK: - Accessibility

  func testAccessibilityLabelOfAFittingPreset() {
    let axis = Self.preset("axis", genre: "Pop", name: "Axis", numerals: "I – V – vi – IV")
    XCTAssertEqual(PresetStyle.accessibilityLabel(axis), "Axis, Pop, I – V – vi – IV, written for a major key")
  }

  func testAccessibilityLabelOfAPresetThatDoesNotFit() {
    let lament = Self.preset("lament", genre: "Classical", tonality: "Minor", fits: false, name: "Lament",
                             numerals: "i – bVII – bVI – V")
    XCTAssertEqual(PresetStyle.accessibilityLabel(lament),
                   "Lament, Classical, i – ♭VII – ♭VI – V, written for a minor key, does not fit the project key")
  }

  func testAccessibilityLabelForAnyAndUnknownTonality() {
    let blues = Self.preset("blues-12", genre: "Blues", tonality: "Any", name: "12-bar blues", numerals: "I7 – IV7")
    XCTAssertEqual(PresetStyle.accessibilityLabel(blues), "12-bar blues, Blues, I7 – IV7, fits any key")
    let anyNotFitting = Self.preset("b2", genre: "Blues", tonality: "Any", fits: false, name: "B", numerals: "I7")
    XCTAssertEqual(PresetStyle.accessibilityLabel(anyNotFitting), "B, Blues, I7, fits any key")
    let odd = Self.preset("x", genre: "Pop", tonality: "Modal", name: "X", numerals: "I")
    XCTAssertEqual(PresetStyle.accessibilityLabel(odd), "X, Pop, I")
  }

  // MARK: - Command

  func testLoadCommand() {
    let command = PresetStyle.loadCommand(id: "axis", mode: .replace)
    XCTAssertEqual(command.count, 3)
    XCTAssertEqual(command["cmd"] as? String, "loadPreset")
    XCTAssertEqual(command["id"] as? String, "axis")
    XCTAssertEqual(command["mode"] as? String, "replace")
    XCTAssertEqual(PresetStyle.loadCommand(id: "lament", mode: .append)["mode"] as? String, "append")
  }

  // MARK: - Closing after a click (P7)

  func testSnapshotChangeMeansLoaded() {
    let watch = PresetLoadWatch(snapshot: 1, errorSerial: 0)
    XCTAssertEqual(watch.outcome(snapshot: 2, errorSerial: 0), .loaded)
    XCTAssertEqual(PresetLoadWatch<Int>(snapshot: nil, errorSerial: 0).outcome(snapshot: 1, errorSerial: 0), .loaded)
  }

  /// A good snapshot arriving together with a bumped serial is still a load (the snapshot wins).
  func testSnapshotChangeWinsOverTheSerial() {
    XCTAssertEqual(PresetLoadWatch(snapshot: 1, errorSerial: 3).outcome(snapshot: 2, errorSerial: 4), .loaded)
  }

  func testBumpedSerialWithTheSameSnapshotMeansRefused() {
    XCTAssertEqual(PresetLoadWatch(snapshot: 1, errorSerial: 0).outcome(snapshot: 1, errorSerial: 1), .refused)
  }

  /// The same refusal twice in a row: each click is answered, because the serial moves even when the
  /// text does not. (The popover disarms its watch on `.refused`, so a later unrelated snapshot cannot
  /// close it.)
  func testAnIdenticalRepeatedRefusalIsStillAnAnswer() {
    let first = PresetLoadWatch(snapshot: 1, errorSerial: 5)
    XCTAssertEqual(first.outcome(snapshot: 1, errorSerial: 6), .refused)
    let second = PresetLoadWatch(snapshot: 1, errorSerial: 6)
    XCTAssertEqual(second.outcome(snapshot: 1, errorSerial: 7), .refused)
  }

  func testNothingChangedIsPending() {
    XCTAssertEqual(PresetLoadWatch(snapshot: 1, errorSerial: 0).outcome(snapshot: 1, errorSerial: 0), .pending)
    XCTAssertEqual(PresetLoadWatch(snapshot: 1, errorSerial: 9).outcome(snapshot: 1, errorSerial: 9), .pending)
  }

  // MARK: - Whether any track has notes (the Replace label, plan Task 20)

  private func track(_ id: Int, notes: Int) -> TrackJSON {
    TrackJSON(id: id, name: "T\(id)", role: .bass, mute: false, solo: false, audible: true,
              notes: TrackNotesJSON(id: Array(0..<notes), pitch: Array(repeating: 36, count: notes),
                                    start: Array(repeating: 0, count: notes), length: Array(repeating: 480, count: notes),
                                    velocity: Array(repeating: 100, count: notes), anchor: Array(repeating: 1, count: notes),
                                    offset: Array(repeating: 0, count: notes), active: Array(repeating: true, count: notes)))
  }

  func testTracksHaveNotesWhenAnyTrackHasOne() {
    XCTAssertFalse(PresetStyle.tracksHaveNotes(nil), "an engine without tracks")
    XCTAssertFalse(PresetStyle.tracksHaveNotes([]))
    XCTAssertFalse(PresetStyle.tracksHaveNotes([track(1, notes: 0), track(2, notes: 0)]))
    XCTAssertTrue(PresetStyle.tracksHaveNotes([track(1, notes: 0), track(2, notes: 1)]))
  }

  func testThePopoverWidensForTheLongReplaceLabel() {
    // The segmented control gives both segments the longer title's width: "Replace progression and notes" needs two
    // 211-pt segments (measured offscreen), 422 pt plus the 12-pt padding on each side.
    XCTAssertEqual(PresetStyle.popoverWidth(tracksHaveNotes: false), 360)
    XCTAssertEqual(PresetStyle.popoverWidth(tracksHaveNotes: true), 450)
  }
}
