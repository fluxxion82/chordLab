import Foundation
import XCTest
@testable import ChordLabUICore

/// The bars a section covers (UI/Core/SectionBars.swift; section playback D16): the menu's first line and the span's
/// tooltip. The table is the phone's `SectionsMapper.bars` rule, one case list shared with its suite.
///
/// snapshot-tracks: 4/4; chords 1–4 at beats 0 (4 long), 4 (4), 8 (1), 9 (6); Verse (id 1, chords 1–2) and Chorus
/// (id 2, chords 3–4), so Verse covers beats 0–8 and Chorus 8–15.
final class SectionBarsTests: XCTestCase {
  private func snapshot(patch: (inout [String: Any]) -> Void = { _ in }) throws -> Snapshot {
    let url = try SnapshotTests.fixturesDirectory().appendingPathComponent("snapshot-tracks.json")
    var object = try XCTUnwrap(try JSONSerialization.jsonObject(with: Data(contentsOf: url)) as? [String: Any])
    patch(&object)
    return try JSONDecoder().decode(Snapshot.self, from: JSONSerialization.data(withJSONObject: object))
  }

  // MARK: - bars(startBeat:endBeat:barBeats:)

  func testBarsTable() {
    // (bar length in beats, start, end, text): 4/4 = 4, 3/4 and 6/8 = 3, 7/8 = 3.5, 9/8 = 4.5, 12/8 = 6, 3/8 = 1.5.
    let table: [(Double, Double, Double, String)] = [
      (4, 0, 16, "bars 1–4"), (4, 2, 10, "bars 1–3"), (4, 8, 10, "bar 3"), (4, 16, 32, "bars 5–8"), (4, 0, 4, "bar 1"),
      (3, 0, 12, "bars 1–4"),
      (3, 3, 9, "bars 2–3"),
      (3.5, 0, 7, "bars 1–2"), (3.5, 3.5, 7, "bar 2"),
      (4.5, 0, 9, "bars 1–2"),
      (6, 6, 12, "bar 2"),
      (1.5, 1.499999, 2, "bars 1–2"), (1.5, 1.5 - 1e-12, 3 + 1e-12, "bar 2"),
      (1.5, 0, 1.499999, "bar 1"), (1.5, 0, 1.500001, "bars 1–2"),
    ]
    for (bar, start, end, text) in table {
      XCTAssertEqual(SectionBars.bars(startBeat: start, endBeat: end, barBeats: bar), text,
                     "bar \(bar), \(start)–\(end)")
    }
  }

  /// The bar length of each meter, through the same `RulerMarks.barBeats` the table's first column comes from.
  func testBarLengthsOfTheMeters() {
    let meters: [(Int, Int, Double)] = [(4, 4, 4), (3, 4, 3), (6, 8, 3), (7, 8, 3.5), (9, 8, 4.5), (12, 8, 6), (3, 8, 1.5)]
    for (num, den, beats) in meters {
      XCTAssertEqual(RulerMarks.barBeats(num: num, den: den), beats, "\(num)/\(den)")
    }
  }

  func testANonPositiveBarCountsAsFour() {
    XCTAssertEqual(SectionBars.bars(startBeat: 4, endBeat: 12, barBeats: 0), "bars 2–3")
    XCTAssertEqual(SectionBars.bars(startBeat: 4, endBeat: 12, barBeats: -3), "bars 2–3")
  }

  func testAnEmptyRangeIsItsOneBar() {
    XCTAssertEqual(SectionBars.bars(startBeat: 5, endBeat: 5, barBeats: 4), "bar 2")
    XCTAssertEqual(SectionBars.bars(startBeat: 5, endBeat: 2, barBeats: 4), "bar 2")
  }

  // MARK: - title(sectionId:in:)

  func testTitlesOfTheFixture() throws {
    let s = try snapshot()
    XCTAssertEqual(SectionBars.title(sectionId: 1, in: s), "Verse · bars 1–2")
    XCTAssertEqual(SectionBars.title(sectionId: 2, in: s), "Chorus · bars 3–4")
  }

  func testTheSeparatorsAreTheMiddleDotAndTheEnDash() throws {
    let title = try XCTUnwrap(SectionBars.title(sectionId: 2, in: try snapshot()))
    XCTAssertEqual(title.unicodeScalars.map(\.value).filter { $0 > 127 }, [0xB7, 0x2013])
    XCTAssertEqual(title, "Chorus\u{20}\u{B7}\u{20}bars 3\u{2013}4")
  }

  func testAnUnknownIdHasNoTitle() throws {
    let s = try snapshot()
    XCTAssertNil(SectionBars.title(sectionId: 0, in: s))
    XCTAssertNil(SectionBars.title(sectionId: 99, in: s))
  }

  func testNoSectionsAndNoChordsHaveNoTitle() throws {
    XCTAssertNil(SectionBars.title(sectionId: 1, in: try snapshot { $0["sections"] = [[String: Any]]() }))
    XCTAssertNil(SectionBars.title(sectionId: 1, in: try snapshot { $0.removeValue(forKey: "sections") }))
    XCTAssertNil(SectionBars.title(sectionId: 1, in: try snapshot { $0["events"] = [[String: Any]]() }))
  }

  func testSectionsOutOfOrderAreSorted() throws {
    let s = try snapshot { object in
      var sections = object["sections"] as! [[String: Any]]
      sections.reverse()
      object["sections"] = sections
    }
    XCTAssertEqual(SectionBars.title(sectionId: 1, in: s), "Verse · bars 1–2")
    XCTAssertEqual(SectionBars.title(sectionId: 2, in: s), "Chorus · bars 3–4")
  }

  func testTheLastSectionRunsToTheEndOfTheLastChord() throws {
    // Chorus holds chords 3–4: beats 8 to 15 (chord 4 starts at 9, 6 long) = bars 3–4; stretch chord 4 to 9 beats
    // and the section reaches beat 18 = bar 5.
    let s = try snapshot { object in
      var events = object["events"] as! [[String: Any]]
      events[3]["lengthBeats"] = 9.0
      object["events"] = events
    }
    XCTAssertEqual(SectionBars.title(sectionId: 2, in: s), "Chorus · bars 3–5")
  }

  func testAMiddleSectionEndsWithItsLastChordNotWithTheNextSectionsStart() throws {
    // 3/4, chord 2 only half a beat long: Verse ends at beat 4.5 (bar 2), though Chorus starts at 8 (bar 3).
    let s = try snapshot { object in
      var events = object["events"] as! [[String: Any]]
      events[1]["lengthBeats"] = 0.5
      object["events"] = events
      object["meter"] = ["num": 3, "den": 4]
    }
    XCTAssertEqual(SectionBars.title(sectionId: 1, in: s), "Verse · bars 1–2")
  }

  func testNoMeterIsFourFour() throws {
    let s = try snapshot { $0.removeValue(forKey: "meter") }
    XCTAssertEqual(SectionBars.title(sectionId: 2, in: s), "Chorus · bars 3–4")
  }

  func testTheMetersBarLengthIsUsed() throws {
    // 3/4: Verse 0–8 is bars 1–3, Chorus 8–15 is bars 3–5.
    let s = try snapshot { $0["meter"] = ["num": 3, "den": 4] }
    XCTAssertEqual(SectionBars.title(sectionId: 1, in: s), "Verse · bars 1–3")
    XCTAssertEqual(SectionBars.title(sectionId: 2, in: s), "Chorus · bars 3–5")
  }

  func testEighthNoteMetersGoThroughTheTitle() throws {
    // 7/8: a bar is 3.5 beats, so Verse 0–8 is bars 1–3 and Chorus 8–15 is bars 3–5 (the numerator alone, 7, would
    // give bars 1–2 and 2–3). 3/8: a bar is 1.5 beats.
    let seven = try snapshot { $0["meter"] = ["num": 7, "den": 8] }
    XCTAssertEqual(SectionBars.title(sectionId: 1, in: seven), "Verse · bars 1–3")
    XCTAssertEqual(SectionBars.title(sectionId: 2, in: seven), "Chorus · bars 3–5")
    // The phone's 3/8 case: a first chord 1.500001 long reaches into bar 2 (ChordsMapperTest).
    let three = try snapshot { object in
      var events = object["events"] as! [[String: Any]]
      events[0]["lengthBeats"] = 1.500001
      object["events"] = Array(events.prefix(1))
      object["sections"] = [(object["sections"] as! [[String: Any]])[0]]
      object["meter"] = ["num": 3, "den": 8]
    }
    XCTAssertEqual(SectionBars.title(sectionId: 1, in: three), "Verse · bars 1–2")
  }

  /// The phone computes the length as `end - start` and ends the span at `start + length`; the sum can differ from
  /// `end` in the last bit and tip the ceiling over a bar line (SectionsMapper.kt). Chords of 4.1, 0.9 and 19.000000001
  /// beats, the second section from chord 2: the end is 24.000000001 but `4.1 + (24.000000001 - 4.1)` is a hair more,
  /// so the phone says bars 2–7.
  func testTheEndIsTheStartPlusTheLengthAsThePhoneComputesIt() throws {
    let s = try snapshot { object in
      var events = Array((object["events"] as! [[String: Any]]).prefix(3))
      for (i, (start, length)) in [(0.0, 4.1), (4.1, 0.9), (5.0, 19.000000001)].enumerated() {
        events[i]["startBeat"] = start
        events[i]["lengthBeats"] = length
      }
      object["events"] = events
      var sections = object["sections"] as! [[String: Any]]
      sections[1]["firstEventIndex"] = 1
      object["sections"] = sections
    }
    XCTAssertEqual(SectionBars.title(sectionId: 2, in: s), "Chorus · bars 2–7")
  }

  func testARenamedSectionUpdatesTheLine() throws {
    let s = try snapshot { object in
      var sections = object["sections"] as! [[String: Any]]
      sections[1]["name"] = "Bridge"
      object["sections"] = sections
    }
    XCTAssertEqual(SectionBars.title(sectionId: 2, in: s), "Bridge · bars 3–4")
  }

  func testASectionWhoseFirstChordIsMissingHasNoTitle() throws {
    let s = try snapshot { object in
      var sections = object["sections"] as! [[String: Any]]
      sections[1]["firstEventIndex"] = 9
      object["sections"] = sections
    }
    XCTAssertNil(SectionBars.title(sectionId: 2, in: s))
  }
}
