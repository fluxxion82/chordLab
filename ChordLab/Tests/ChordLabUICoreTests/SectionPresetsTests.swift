import Foundation
import XCTest
@testable import ChordLabUICore

/// The section menu's preset items and the targeted Presets list (UI/Core/SectionPresets.swift; section presets D7–D9,
/// R3, R11): the titles, the headings, which notes a section's chords own, whether a target is current, the command.
///
/// snapshot-tracks: chords 1 (C), 2 (Am), 3 (F), 4 (G7); sections Verse (id 1, chords 1–2) and Chorus (id 2, chords
/// 3–4); Bass notes anchored to 1, 2 and 3 (the one on 3 inactive), Lead notes anchored to 1 and 4.
final class SectionPresetsTests: XCTestCase {
  private let lineage = "doc-1"

  private func snapshot(_ name: String = "snapshot-tracks",
                        patch: (inout [String: Any]) -> Void = { _ in }) throws -> Snapshot {
    let url = try SnapshotTests.fixturesDirectory().appendingPathComponent(name + ".json")
    var object = try XCTUnwrap(try JSONSerialization.jsonObject(with: Data(contentsOf: url)) as? [String: Any])
    patch(&object)
    return try JSONDecoder().decode(Snapshot.self, from: JSONSerialization.data(withJSONObject: object))
  }

  /// Track `index`'s note columns replaced by sounding notes anchored to `anchors`, each `offsets` ticks (by default 0)
  /// after its chord's start and lasting `lengths` ticks (by default an eighth): starts and the active flag consistent
  /// with the chords, as the engine keeps them (a note is active while its offset lies inside its chord).
  private func notes(track index: Int, anchors: [Int], offsets: [Int]? = nil,
                     lengths: [Int]? = nil) -> (inout [String: Any]) -> Void {
    { object in
      let events = object["events"] as! [[String: Any]]
      func chord(_ id: Int) -> (start: Int, length: Int) {
        let event = events.first { $0["id"] as? Int == id }!
        return (Int((event["startBeat"] as! Double) * 960), Int((event["lengthBeats"] as! Double) * 960))
      }
      var tracks = object["tracks"] as! [[String: Any]]
      let n = anchors.count
      let offsets = offsets ?? Array(repeating: 0, count: n)
      tracks[index]["notes"] = ["id": Array(100..<(100 + n)), "pitch": Array(repeating: 40, count: n),
                                "start": anchors.indices.map { chord(anchors[$0]).start + offsets[$0] },
                                "length": lengths ?? Array(repeating: 480, count: n),
                                "velocity": Array(repeating: 100, count: n), "anchor": anchors, "offset": offsets,
                                "active": anchors.indices.map { offsets[$0] < chord(anchors[$0]).length }]
      object["tracks"] = tracks
    }
  }

  /// Only the fixture's own inactive note: Bass note 3, owned by chord 3 (F, one beat from tick 7680), starting at
  /// tick 9120, 1440 ticks after its chord's start and so past its end (a shortened chord's dashed note), inside chord
  /// 4's time; every other note removed.
  private func onlyTheInactiveBassNote(_ object: inout [String: Any]) {
    var tracks = object["tracks"] as! [[String: Any]]
    var bass = tracks[0]["notes"] as! [String: Any]
    let keep = (bass["id"] as! [Int]).indices.filter { (bass["id"] as! [Int])[$0] == 3 }
    for key in Array(bass.keys) { bass[key] = keep.map { (bass[key] as! [Any])[$0] } }
    precondition((bass["active"] as! [Bool]) == [false] && (bass["offset"] as! [Int]) == [1440],
                 "the fixture's Bass note 3 is the inactive one")
    tracks[0]["notes"] = bass
    tracks[1]["notes"] = ["id": [Int](), "pitch": [Int](), "start": [Int](), "length": [Int](),
                          "velocity": [Int](), "anchor": [Int](), "offset": [Int](), "active": [Bool]()]
    object["tracks"] = tracks
  }

  private func noNotes(_ object: inout [String: Any]) {
    var tracks = object["tracks"] as! [[String: Any]]
    for i in tracks.indices {
      tracks[i]["notes"] = ["id": [Int](), "pitch": [Int](), "start": [Int](), "length": [Int](),
                            "velocity": [Int](), "anchor": [Int](), "offset": [Int](), "active": [Bool]()]
    }
    object["tracks"] = tracks
  }

  // MARK: - Titles and headings

  func testMenuTitles() {
    XCTAssertEqual(SectionPresets.menuTitle(.replace, name: "Verse"), "Replace “Verse” with a preset…")
    XCTAssertEqual(SectionPresets.menuTitle(.before, name: "Verse"), "Insert a preset before “Verse”…")
    XCTAssertEqual(SectionPresets.menuTitle(.after, name: "Verse"), "Insert a preset after “Verse”…")
    XCTAssertEqual(SectionPlace.allCases, [.replace, .before, .after], "the menu's order")
  }

  func testHeadings() {
    XCTAssertEqual(SectionPresets.heading(.replace, name: "Verse", hasNotes: false), "Replace Verse")
    XCTAssertEqual(SectionPresets.heading(.replace, name: "Verse", hasNotes: true), "Replace Verse and its notes")
    XCTAssertEqual(SectionPresets.heading(.before, name: "Verse", hasNotes: true), "Insert before Verse")
    XCTAssertEqual(SectionPresets.heading(.after, name: "Verse", hasNotes: false), "Insert after Verse")
  }

  func testHeadingReadsTheCurrentSection() throws {
    let target = SectionPresetTarget(sectionId: 2, place: .replace, name: "Chorus", lineage: lineage)
    XCTAssertEqual(SectionPresets.heading(for: target, in: try snapshot()), "Replace Chorus and its notes")
    let renamed = try snapshot { object in
      var sections = object["sections"] as! [[String: Any]]
      sections[1]["name"] = "Drop"
      object["sections"] = sections
      self.noNotes(&object)
    }
    XCTAssertEqual(SectionPresets.heading(for: target, in: renamed), "Replace Drop",
                   "the section's name and notes as they are now, not as the menu showed them")
    let gone = try snapshot { object in object["sections"] = [(object["sections"] as! [[String: Any]])[0]] }
    XCTAssertNil(SectionPresets.heading(for: target, in: gone))
    XCTAssertNil(SectionPresets.heading(for: target, in: nil))
  }

  // MARK: - The section's chords and their notes

  func testEventIds() throws {
    let tracks = try snapshot()
    XCTAssertEqual(SectionPresets.eventIds(ofSection: 1, in: tracks), [1, 2])
    XCTAssertEqual(SectionPresets.eventIds(ofSection: 2, in: tracks), [3, 4], "the last section runs to the end")
    XCTAssertNil(SectionPresets.eventIds(ofSection: 9, in: tracks))
    let none = try snapshot { $0["sections"] = [[String: Any]]() }
    XCTAssertNil(SectionPresets.eventIds(ofSection: 1, in: none))
    let absent = try snapshot { $0["sections"] = nil }
    XCTAssertNil(SectionPresets.eventIds(ofSection: 1, in: absent), "an older build without sections")
  }

  func testHasNotesFromTheFixture() throws {
    let tracks = try snapshot()
    XCTAssertTrue(SectionPresets.hasNotes(sectionId: 1, in: tracks))
    XCTAssertTrue(SectionPresets.hasNotes(sectionId: 2, in: tracks))
    XCTAssertFalse(SectionPresets.hasNotes(sectionId: 9, in: tracks), "no such section")
    XCTAssertFalse(SectionPresets.hasNotes(sectionId: 1, in: try snapshot(patch: noNotes)))
    XCTAssertFalse(SectionPresets.hasNotes(sectionId: 1, in: try snapshot("snapshot-home-progression")),
                   "a snapshot without tracks")
  }

  func testHasNotesCountsOnlyTheSectionsOwnChordsInactiveIncluded() throws {
    // Only an inactive Bass note, owned by chord 3 (Chorus): Chorus has notes, Verse none.
    let inactive = try snapshot(patch: onlyTheInactiveBassNote)
    XCTAssertTrue(SectionPresets.hasNotes(sectionId: 2, in: inactive), "an inactive note counts: a replace removes it")
    XCTAssertFalse(SectionPresets.hasNotes(sectionId: 1, in: inactive))
    // A long note of chord 2 (Verse, from tick 3840) lasting 5000 ticks rings past Chorus's start at tick 7680: it
    // still belongs to Verse, and Chorus has none.
    let ringing = try snapshot { object in
      self.noNotes(&object)
      self.notes(track: 1, anchors: [2], lengths: [5000])(&object)
    }
    XCTAssertFalse(SectionPresets.hasNotes(sectionId: 2, in: ringing), "ownership follows the start (the anchor)")
    XCTAssertTrue(SectionPresets.hasNotes(sectionId: 1, in: ringing))
    // The last section runs to the end: a note on chord 4 is Chorus's.
    let last = try snapshot { object in
      self.noNotes(&object)
      self.notes(track: 1, anchors: [4])(&object)
    }
    XCTAssertTrue(SectionPresets.hasNotes(sectionId: 2, in: last))
    XCTAssertFalse(SectionPresets.hasNotes(sectionId: 1, in: last))
  }

  func testOwnershipFollowsIdsNotPositions() throws {
    // Event ids out of order and far from their positions: Verse = 10, 7; Chorus = 42, 3.
    let shuffled: (inout [String: Any]) -> Void = { object in
      var events = object["events"] as! [[String: Any]]
      for (i, id) in [10, 7, 42, 3].enumerated() { events[i]["id"] = id }
      object["events"] = events
      self.noNotes(&object)
    }
    XCTAssertEqual(SectionPresets.eventIds(ofSection: 2, in: try snapshot(patch: shuffled)), [42, 3])
    let onVerse = try snapshot { object in
      shuffled(&object)
      self.notes(track: 0, anchors: [7])(&object)
    }
    XCTAssertFalse(SectionPresets.hasNotes(sectionId: 2, in: onVerse), "a note of chord 7 (Verse's second)")
    XCTAssertTrue(SectionPresets.hasNotes(sectionId: 1, in: onVerse))
    let onChorus = try snapshot { object in
      shuffled(&object)
      self.notes(track: 0, anchors: [3])(&object)
    }
    XCTAssertTrue(SectionPresets.hasNotes(sectionId: 2, in: onChorus), "a note of chord 3 (Chorus's second)")
    XCTAssertFalse(SectionPresets.hasNotes(sectionId: 1, in: onChorus))
  }

  // MARK: - The destructive heading, from the notes the section's own chords own

  func testReplaceHeadingFollowsTheSectionsOwnNotes() throws {
    let chorus = SectionPresetTarget(sectionId: 2, place: .replace, name: "Chorus", lineage: lineage)
    // Notes only in Verse (chords 1 and 2, on both tracks): replacing Chorus takes none.
    let elsewhere = try snapshot { object in
      self.noNotes(&object)
      self.notes(track: 0, anchors: [1, 2])(&object)
      self.notes(track: 1, anchors: [1])(&object)
    }
    XCTAssertEqual(SectionPresets.heading(for: chorus, in: elsewhere), "Replace Chorus")
    // Only an inactive (dashed) note, the fixture's Bass note owned by chord 3: replacing Chorus takes it.
    let inactiveOnly = try snapshot(patch: onlyTheInactiveBassNote)
    XCTAssertEqual(SectionPresets.heading(for: chorus, in: inactiveOnly), "Replace Chorus and its notes")
    // Verse's long note ringing into Chorus is Verse's: replacing Chorus takes none.
    let ringing = try snapshot { object in
      self.noNotes(&object)
      self.notes(track: 1, anchors: [2], lengths: [5000])(&object)
    }
    XCTAssertEqual(SectionPresets.heading(for: chorus, in: ringing), "Replace Chorus")
    // The inserts never mention notes.
    for place in [SectionPlace.before, .after] {
      let target = SectionPresetTarget(sectionId: 2, place: place, name: "Chorus", lineage: lineage)
      XCTAssertEqual(SectionPresets.heading(for: target, in: inactiveOnly), "Insert \(place.rawValue) Chorus")
    }
  }

  // MARK: - Targets

  func testTarget() throws {
    let tracks = try snapshot()
    XCTAssertEqual(SectionPresets.target(sectionId: 2, place: .after, snapshot: tracks, lineage: lineage,
                                         following: false),
                   SectionPresetTarget(sectionId: 2, place: .after, name: "Chorus", lineage: lineage))
    XCTAssertNil(SectionPresets.target(sectionId: 9, place: .replace, snapshot: tracks, lineage: lineage,
                                       following: false), "no such section")
    XCTAssertNil(SectionPresets.target(sectionId: 2, place: .replace, snapshot: tracks, lineage: lineage,
                                       following: true), "a follower's editor is hidden")
    XCTAssertNil(SectionPresets.target(sectionId: 2, place: .replace, snapshot: nil, lineage: lineage,
                                       following: false))
  }

  func testIsCurrent() throws {
    let tracks = try snapshot()
    let target = SectionPresetTarget(sectionId: 2, place: .replace, name: "Chorus", lineage: lineage)
    XCTAssertTrue(SectionPresets.isCurrent(target, snapshot: tracks, lineage: lineage, following: false))
    XCTAssertFalse(SectionPresets.isCurrent(target, snapshot: tracks, lineage: "doc-2", following: false),
                   "another document, even one with a section 2")
    XCTAssertFalse(SectionPresets.isCurrent(target, snapshot: tracks, lineage: lineage, following: true))
    XCTAssertFalse(SectionPresets.isCurrent(target, snapshot: nil, lineage: lineage, following: false))
    let gone = try snapshot { object in object["sections"] = [(object["sections"] as! [[String: Any]])[0]] }
    XCTAssertFalse(SectionPresets.isCurrent(target, snapshot: gone, lineage: lineage, following: false),
                   "the section has gone")
    let renamed = try snapshot { object in
      var sections = object["sections"] as! [[String: Any]]
      sections[1]["name"] = "Drop"
      object["sections"] = sections
    }
    XCTAssertTrue(SectionPresets.isCurrent(target, snapshot: renamed, lineage: lineage, following: false),
                  "a renamed section is still the one picked")
  }

  // MARK: - The command

  func testCommand() throws {
    for place in SectionPlace.allCases {
      let target = SectionPresetTarget(sectionId: 2, place: place, name: "Chorus", lineage: lineage)
      let command = SectionPresets.command(target, presetId: "axis")
      XCTAssertEqual(Set(command.keys), ["cmd", "id", "sectionId", "place"], "the lineage is the sender's")
      XCTAssertEqual(command["cmd"] as? String, "loadPresetAtSection")
      XCTAssertEqual(command["id"] as? String, "axis")
      XCTAssertEqual(command["sectionId"] as? Int, 2)
      XCTAssertEqual(command["place"] as? String, place.rawValue)
    }
    XCTAssertEqual(SectionPlace.allCases.map(\.rawValue), ["replace", "before", "after"], "the wire names")
  }

  func testPopoverWidthIsThePlainPresetsWidth() {
    XCTAssertEqual(SectionPresets.popoverWidth, PresetStyle.popoverWidth(tracksHaveNotes: false))
    XCTAssertEqual(SectionPresets.popoverWidth, 360)
  }
}
