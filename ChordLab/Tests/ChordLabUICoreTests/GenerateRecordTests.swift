import XCTest
@testable import ChordLabUICore

/// The snapshot's per-track `generated` record, `takes` and `recent` list (generate takes design K6, K9, K15, K16;
/// plan Task 5, going-back plan Task 3) and the value that reads them (`GenerateTrackTakes`).
///
/// The fixture is the engine's snapshot-generated.json: track 1 (Bass) carries a current bass Riff record, take 5 of
/// 64, takes {bass riff 5} and recent [bass riff 5, bass roots 0]; track 2 (Lead) a current lead Stepwise record, take
/// 0 of 1, takes {lead motif 3} and recent [lead stepwise 0, lead motif 3]; track 3 (Other) no record and no takes,
/// its stale Arpeggio record being left out by the engine, but its recent list [lead arpeggio 0] (live history).
final class GenerateRecordTests: XCTestCase {
  /// The generated fixture's snapshot.
  private func fixture() throws -> Snapshot {
    let url = try SnapshotTests.fixturesDirectory().appendingPathComponent("snapshot-generated.json")
    return try JSONDecoder().decode(Snapshot.self, from: Data(contentsOf: url))
  }

  /// The fixture re-encoded as JSON, `patch` applied to the track `index`'s dictionary, decoded again.
  private func patched(track index: Int, _ patch: (inout [String: Any]) -> Void) throws -> TrackJSON {
    let url = try SnapshotTests.fixturesDirectory().appendingPathComponent("snapshot-generated.json")
    var root = try XCTUnwrap(JSONSerialization.jsonObject(with: Data(contentsOf: url)) as? [String: Any])
    var tracks = try XCTUnwrap(root["tracks"] as? [[String: Any]])
    patch(&tracks[index])
    root["tracks"] = tracks
    let snapshot = try JSONDecoder().decode(Snapshot.self, from: JSONSerialization.data(withJSONObject: root))
    return try XCTUnwrap(snapshot.tracks?[index])
  }

  func testTheGeneratedFixtureDecodesItsRecordsAndTakes() throws {
    let tracks = try XCTUnwrap(fixture().tracks)
    XCTAssertEqual(tracks.map(\.id), [1, 2, 3])
    XCTAssertEqual(tracks[0].generated, TrackGeneratedJSON(family: "bass", pattern: "riff", take: 5, takeCount: 64))
    XCTAssertEqual(tracks[0].takes, ["bass": ["riff": 5]])
    XCTAssertEqual(tracks[1].generated, TrackGeneratedJSON(family: "lead", pattern: "stepwise", take: 0, takeCount: 1))
    XCTAssertEqual(tracks[1].takes, ["lead": ["motif": 3]])
    XCTAssertNil(tracks[2].generated)
    XCTAssertNil(tracks[2].takes)
  }

  func testTheGeneratedBassTrackTicksRiffWithItsTake() throws {
    let tracks = try XCTUnwrap(fixture().tracks)
    let takes = GenerateTrackTakes(tracks[0])
    XCTAssertEqual(takes.ticked, GenerateTrackTakes.Ticked(pattern: .bass(.riff), take: 5, takeCount: 64))
    XCTAssertEqual(takes.ticked?.take, 5)
    XCTAssertEqual(takes.take(for: .bass(.riff)), 5)
    XCTAssertEqual(takes.take(for: .lead(.motif)), 0)
  }

  func testTheGeneratedLeadTrackTicksStepwiseAndKeepsMotifsTake() throws {
    let tracks = try XCTUnwrap(fixture().tracks)
    let takes = GenerateTrackTakes(tracks[1])
    XCTAssertEqual(takes.ticked, GenerateTrackTakes.Ticked(pattern: .lead(.stepwise), take: 0, takeCount: 1))
    XCTAssertEqual(takes.take(for: .lead(.motif)), 3)
    XCTAssertEqual(takes.take(for: .lead(.stepwise)), 0)
    XCTAssertEqual(takes.take(for: .bass(.riff)), 0)
  }

  func testATrackWithoutARecordOrTakesTicksNothingAndHasNoTakes() throws {
    // The third track has history now (its recent list), but no record and no takes.
    let tracks = try XCTUnwrap(fixture().tracks)
    let takes = GenerateTrackTakes(tracks[2])
    XCTAssertNil(takes.ticked)
    XCTAssertEqual(takes.take(for: .bass(.riff)), 0)
    XCTAssertEqual(takes.recent, [GenerateTrackTakes.Ticked(pattern: .lead(.arpeggio), take: 0, takeCount: 1)])
    XCTAssertEqual(takes, GenerateTrackTakes(try patched(track: 0) {
      $0.removeValue(forKey: "generated")
      $0.removeValue(forKey: "takes")
      $0["recent"] = [["family": "lead", "pattern": "arpeggio", "take": 0, "takeCount": 1]]
    }))
    XCTAssertEqual(GenerateTrackTakes(try patched(track: 2) { $0.removeValue(forKey: "recent") }), GenerateTrackTakes(),
                   "without its list, as a track the snapshot lacks")
  }

  func testTheGeneratedFixtureDecodesEachTracksRecentTakes() throws {
    let tracks = try XCTUnwrap(fixture().tracks)
    XCTAssertEqual(tracks[0].recent, [TrackGeneratedJSON(family: "bass", pattern: "riff", take: 5, takeCount: 64),
                                      TrackGeneratedJSON(family: "bass", pattern: "roots", take: 0, takeCount: 8)])
    XCTAssertEqual(tracks[1].recent, [TrackGeneratedJSON(family: "lead", pattern: "stepwise", take: 0, takeCount: 1),
                                      TrackGeneratedJSON(family: "lead", pattern: "motif", take: 3, takeCount: 64)])
    XCTAssertEqual(tracks[2].recent, [TrackGeneratedJSON(family: "lead", pattern: "arpeggio", take: 0, takeCount: 1)])
    XCTAssertEqual(GenerateTrackTakes(tracks[0]).recent,
                   [GenerateTrackTakes.Ticked(pattern: .bass(.riff), take: 5, takeCount: 64),
                    GenerateTrackTakes.Ticked(pattern: .bass(.roots), take: 0, takeCount: 8)], "newest first")
    XCTAssertEqual(GenerateTrackTakes(tracks[1]).recent,
                   [GenerateTrackTakes.Ticked(pattern: .lead(.stepwise), take: 0, takeCount: 1),
                    GenerateTrackTakes.Ticked(pattern: .lead(.motif), take: 3, takeCount: 64)])
    XCTAssertEqual(GenerateTrackTakes().recent, [])
  }

  func testUnknownNamesInTheRecentListAreDroppedAndTheRestKeptInOrder() throws {
    let track = try patched(track: 0) {
      $0["recent"] = [["family": "bass", "pattern": "futurePattern", "take": 1, "takeCount": 4],
                      ["family": "lead", "pattern": "motif", "take": 2, "takeCount": 64],
                      ["family": "drums", "pattern": "riff", "take": 1, "takeCount": 64],
                      ["family": "bass", "pattern": "motif", "take": 0, "takeCount": 64],
                      ["family": "bass", "pattern": "followFeel", "take": 3, "takeCount": 4],
                      ["family": "lead", "pattern": "followFeel", "take": 0, "takeCount": 1]]
    }
    XCTAssertEqual(track.recent?.count, 6, "every entry decodes")
    XCTAssertEqual(GenerateTrackTakes(track).recent,
                   [GenerateTrackTakes.Ticked(pattern: .lead(.motif), take: 2, takeCount: 64),
                    GenerateTrackTakes.Ticked(pattern: .bass(.followFeel), take: 3, takeCount: 4),
                    GenerateTrackTakes.Ticked(pattern: .lead(.followFeel), take: 0, takeCount: 1)])
    XCTAssertEqual(GenerateTrackTakes(track).ticked?.pattern, .bass(.riff), "the record is unaffected")
  }

  func testTheOlderFixturesDecodeWithBothMembersNil() throws {
    for name in ["snapshot-tracks.json", "snapshot-home-progression.json", "snapshot-fit.json"] {
      let url = try SnapshotTests.fixturesDirectory().appendingPathComponent(name)
      let snapshot = try JSONDecoder().decode(Snapshot.self, from: Data(contentsOf: url))
      for track in snapshot.tracks ?? [] {
        XCTAssertNil(track.generated, name)
        XCTAssertNil(track.takes, name)
        XCTAssertNil(track.recent, name)
        XCTAssertEqual(GenerateTrackTakes(track).recent, [], name)
      }
    }
  }

  // MARK: - fill (fill the empty chords design F10, plan D5)

  /// snapshot-fill.json: chords 1-4 (C Am F G) and two appended (5, 6). Bass 1: Walking over the four, current, so
  /// `as` is the record; Lead 2: Motif take 2 made stale by a hand edit, so `as` is the newest recent take; Other 3:
  /// one hand note in chord 1 ringing through chord 2, no `as`; Bass 4: no notes, no `fill`.
  func testTheFillFixtureDecodesEachTracksFill() throws {
    let url = try SnapshotTests.fixturesDirectory().appendingPathComponent("snapshot-fill.json")
    let tracks = try XCTUnwrap(try JSONDecoder().decode(Snapshot.self, from: Data(contentsOf: url)).tracks)
    XCTAssertEqual(tracks.map(\.id), [1, 2, 3, 4])
    XCTAssertEqual(tracks[0].fill, TrackFillJSON(chords: 2, asBefore: TrackGeneratedJSON(family: "bass", pattern: "walking",
                                                                                       take: 0, takeCount: 12),
                                                 keepANote: true))
    XCTAssertEqual(tracks[1].fill, TrackFillJSON(chords: 2, asBefore: TrackGeneratedJSON(family: "lead", pattern: "motif",
                                                                                       take: 2, takeCount: 64),
                                                 keepANote: true))
    XCTAssertNil(tracks[1].generated, "the hand edit made the record stale: `as` came from recent")
    XCTAssertEqual(tracks[2].fill, TrackFillJSON(chords: 4, asBefore: nil, keepANote: true), "chord 2 rings: 3-6 are empty")
    XCTAssertNil(tracks[3].fill, "a track with no notes has no fill")
  }

  func testTheTracksAndGeneratedFixturesCarryFillWhereAChordIsEmpty() throws {
    func tracks(_ name: String) throws -> [TrackJSON] {
      let url = try SnapshotTests.fixturesDirectory().appendingPathComponent(name)
      return try XCTUnwrap(try JSONDecoder().decode(Snapshot.self, from: Data(contentsOf: url)).tracks, name)
    }
    XCTAssertEqual(try tracks("snapshot-tracks.json").map(\.fill),
                   [TrackFillJSON(chords: 1, asBefore: nil, keepANote: true),
                    TrackFillJSON(chords: 2, asBefore: nil, keepANote: true)])
    XCTAssertEqual(try tracks("snapshot-fit.json").map(\.fill),
                   [TrackFillJSON(chords: 2, asBefore: nil, keepANote: true)])
    XCTAssertEqual(try tracks("snapshot-generated.json").map(\.fill),
                   [nil, nil, TrackFillJSON(chords: 3, asBefore: TrackGeneratedJSON(family: "lead", pattern: "arpeggio",
                                                                                     take: 0, takeCount: 1),
                                            keepANote: true)])
  }

  /// The snapshot's convention for a malformed optional member (synthesized decoding, as `presets` and `applied` in
  /// SnapshotTests): the whole snapshot is rejected, and `ChordLabState.applySnapshot` keeps the one it had. A
  /// malformed `fill` does exactly what a malformed `generated` or `recent` does; absent or null is no fill.
  func testAMalformedFillRejectsTheSnapshotAsGeneratedAndRecentDo() throws {
    let url = try SnapshotTests.fixturesDirectory().appendingPathComponent("snapshot-generated.json")
    func decodes(_ patch: (inout [String: Any]) -> Void) throws -> Bool {
      var root = try XCTUnwrap(JSONSerialization.jsonObject(with: Data(contentsOf: url)) as? [String: Any])
      var tracks = try XCTUnwrap(root["tracks"] as? [[String: Any]])
      patch(&tracks[0])
      root["tracks"] = tracks
      return (try? JSONDecoder().decode(Snapshot.self, from: JSONSerialization.data(withJSONObject: root))) != nil
    }
    XCTAssertTrue(try decodes { $0["fill"] = NSNull() }, "null: no fill")
    XCTAssertTrue(try decodes { $0["fill"] = ["chords": 2] }, "no as")
    XCTAssertTrue(try decodes { $0["fill"] = ["chords": 2, "as": NSNull()] }, "null as")
    let malformed: [(String, Any)] = [
      ("fill a string", "two"), ("fill an array", [2]), ("chords a string", ["chords": "2"]),
      ("chords missing", ["as": ["family": "bass", "pattern": "riff", "take": 1, "takeCount": 64]]),
      ("as a string", ["chords": 2, "as": "riff"]),
      ("as without take", ["chords": 2, "as": ["family": "bass", "pattern": "riff", "takeCount": 64]]),
      ("as take a string", ["chords": 2, "as": ["family": "bass", "pattern": "riff", "take": "1", "takeCount": 64]]),
    ]
    for (what, value) in malformed {
      XCTAssertFalse(try decodes { $0["fill"] = value }, "\(what): the snapshot is rejected")
    }
    XCTAssertFalse(try decodes { $0["generated"] = ["family": "bass", "pattern": "riff", "take": "1", "takeCount": 64] },
                   "the same convention as a malformed generated record")
    XCTAssertFalse(try decodes { $0["recent"] = "riff" }, "and a malformed recent list")
  }

  func testTheMemberwiseInitialiserNeedsNeitherMember() {
    let track = TrackJSON(id: 9, name: "x", role: .bass, mute: false, solo: false, audible: true,
                          notes: TrackNotesJSON(id: [], pitch: [], start: [], length: [], velocity: [], anchor: [], offset: [], active: []))
    XCTAssertNil(track.generated)
    XCTAssertNil(track.takes)
    XCTAssertNil(track.recent)
    XCTAssertNil(track.fill)
  }

  func testAnUnknownPatternNameInTheRecordStillDecodesAndTicksNothing() throws {
    let track = try patched(track: 0) { $0["generated"] = ["family": "bass", "pattern": "futurePattern", "take": 2, "takeCount": 4] }
    XCTAssertEqual(track.generated?.pattern, "futurePattern")
    XCTAssertNil(GenerateTrackTakes(track).ticked)
    XCTAssertEqual(GenerateTrackTakes(track).take(for: .bass(.riff)), 5)   // the takes member is unaffected
  }

  func testAnUnknownFamilyInTheRecordStillDecodesAndTicksNothing() throws {
    let track = try patched(track: 0) { $0["generated"] = ["family": "drums", "pattern": "riff", "take": 1, "takeCount": 64] }
    XCTAssertNil(GenerateTrackTakes(track).ticked)
  }

  func testUnknownNamesInTheTakesGiveTakeZeroAndKeepTheKnownOnes() throws {
    let track = try patched(track: 0) {
      $0["takes"] = ["bass": ["riff": 5, "futurePattern": 7], "drums": ["riff": 9], "lead": ["motif": 2]]
    }
    let takes = GenerateTrackTakes(track)
    XCTAssertEqual(takes.take(for: .bass(.riff)), 5)
    XCTAssertEqual(takes.take(for: .lead(.motif)), 2)
    XCTAssertEqual(takes.take(for: .bass(.roots)), 0)
    XCTAssertEqual(takes.take(for: .lead(.pentatonicRiff)), 0)
  }

  func testFollowFeelAndArpeggioMapByFamily() {
    XCTAssertEqual(GeneratePattern(family: "bass", wireName: "followFeel"), .bass(.followFeel))
    XCTAssertEqual(GeneratePattern(family: "lead", wireName: "followFeel"), .lead(.followFeel))
    XCTAssertEqual(GeneratePattern(family: "bass", wireName: "arpeggio"), .bass(.arpeggio))
    XCTAssertEqual(GeneratePattern(family: "lead", wireName: "arpeggio"), .lead(.arpeggio))
    XCTAssertNotEqual(GeneratePattern(family: "bass", wireName: "followFeel"), GeneratePattern(family: "lead", wireName: "followFeel"))
    XCTAssertNotEqual(GeneratePattern(family: "bass", wireName: "arpeggio"), GeneratePattern(family: "lead", wireName: "arpeggio"))
  }

  func testAPatternNameOfTheOtherFamilyOrAnUnknownOneIsNil() {
    XCTAssertNil(GeneratePattern(family: "bass", wireName: "motif"))
    XCTAssertNil(GeneratePattern(family: "lead", wireName: "riff"))
    XCTAssertNil(GeneratePattern(family: "drums", wireName: "riff"))
    XCTAssertNil(GeneratePattern(family: "bass", wireName: ""))
  }

  func testEveryPatternRoundTripsThroughItsWireName() {
    for pattern in BassPattern.allCases {
      XCTAssertEqual(GeneratePattern(family: "bass", wireName: GeneratePattern.bass(pattern).wireName), .bass(pattern))
    }
    for pattern in LeadPattern.allCases {
      XCTAssertEqual(GeneratePattern(family: "lead", wireName: GeneratePattern.lead(pattern).wireName), .lead(pattern))
    }
  }
}
