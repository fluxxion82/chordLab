import XCTest
@testable import ChordLabUICore

/// The snapshot's per-track `generated` record and `takes` (generate takes design K6, K9; plan Task 5) and the value
/// that reads them (`GenerateTrackTakes`).
///
/// The fixture is the engine's snapshot-generated.json: track 1 (Bass) carries a current bass Riff record, take 5 of
/// 64, and takes {bass riff 5}; track 2 (Lead) a current lead Stepwise record, take 0 of 1, and takes {lead motif 3};
/// track 3 (Other) nothing, its stale Arpeggio record being left out by the engine.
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

  func testATrackWithoutMembersTicksNothingAndHasNoTakes() throws {
    let tracks = try XCTUnwrap(fixture().tracks)
    let takes = GenerateTrackTakes(tracks[2])
    XCTAssertNil(takes.ticked)
    XCTAssertEqual(takes.take(for: .bass(.riff)), 0)
    XCTAssertEqual(takes, GenerateTrackTakes(try patched(track: 0) { $0.removeValue(forKey: "generated"); $0.removeValue(forKey: "takes") }))
  }

  func testTheOlderFixturesDecodeWithBothMembersNil() throws {
    for name in ["snapshot-tracks.json", "snapshot-home-progression.json", "snapshot-fit.json"] {
      let url = try SnapshotTests.fixturesDirectory().appendingPathComponent(name)
      let snapshot = try JSONDecoder().decode(Snapshot.self, from: Data(contentsOf: url))
      for track in snapshot.tracks ?? [] {
        XCTAssertNil(track.generated, name)
        XCTAssertNil(track.takes, name)
      }
    }
  }

  func testTheMemberwiseInitialiserNeedsNeitherMember() {
    let track = TrackJSON(id: 9, name: "x", role: .bass, mute: false, solo: false, audible: true,
                          notes: TrackNotesJSON(id: [], pitch: [], start: [], length: [], velocity: [], anchor: [], offset: [], active: []))
    XCTAssertNil(track.generated)
    XCTAssertNil(track.takes)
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
