import XCTest
@testable import ChordLabUICore

/// When "Auto voicing" (the context menu) and the popover's "Auto" are available (UI/Core/VoicingReset.swift):
/// for a manual chord, and for any chord a transpose left off inversion 0 / octave 0.
final class VoicingResetTests: XCTestCase {
  func testManualChordCanBeReset() {
    XCTAssertTrue(VoicingReset.isAvailable(manual: true, inversion: 0, octave: 0))
  }

  func testNonManualChordAtOctaveZeroRootPositionHasNothingToReset() {
    XCTAssertFalse(VoicingReset.isAvailable(manual: false, inversion: 0, octave: 0))
  }

  func testNonManualChordLeftAtAnotherOctaveCanBeReset() {
    XCTAssertTrue(VoicingReset.isAvailable(manual: false, inversion: 0, octave: -1))
    XCTAssertTrue(VoicingReset.isAvailable(manual: false, inversion: 0, octave: 1))
  }

  func testNonManualChordLeftInAnInversionCanBeReset() {
    XCTAssertTrue(VoicingReset.isAvailable(manual: false, inversion: 2, octave: 0))
  }

  func testMissingFieldsFromOlderSnapshotsCountAsNotManualAndZero() {
    XCTAssertFalse(VoicingReset.isAvailable(manual: nil, inversion: nil, octave: nil))
    XCTAssertTrue(VoicingReset.isAvailable(manual: nil, inversion: nil, octave: -1))
    XCTAssertTrue(VoicingReset.isAvailable(manual: true, inversion: nil, octave: nil))
  }

  /// Moved notes (move a note design M5, M8a): a move makes the chord hand-set, so the manual flag alone says there is
  /// something to reset, also once every note is back home (the chord stays frozen until Auto).
  func testAChordWhoseOnlyChangeIsAMoveOrThatAMoveFrozeCanBeReset() throws {
    func available(_ event: EventJSON) -> Bool {
      VoicingReset.isAvailable(manual: event.manualVoicing, inversion: event.inversion, octave: event.octave)
    }
    let url = try SnapshotTests.fixturesDirectory().appendingPathComponent("snapshot-moved-notes.json")
    var object = try XCTUnwrap(JSONSerialization.jsonObject(with: Data(contentsOf: url)) as? [String: Any])
    let moved = try JSONDecoder().decode(Snapshot.self, from: JSONSerialization.data(withJSONObject: object)).events[0]
    XCTAssertEqual([moved.inversion, moved.octave], [0, 0])
    XCTAssertEqual(moved.toneMoves, [1, 0, 0])
    XCTAssertTrue(available(moved), "only the root is moved")

    var events = try XCTUnwrap(object["events"] as? [[String: Any]])
    events[0]["toneMoves"] = [0, 0, 0]
    events[0]["voicing"] = [60, 64, 67]
    events[0]["voicingTones"] = [0, 1, 2]
    events[0]["voicingNames"] = ["C4", "E4", "G4"]
    object["events"] = events
    let after = try JSONDecoder().decode(Snapshot.self, from: JSONSerialization.data(withJSONObject: object)).events
    XCTAssertEqual(after[0].toneMoves, [0, 0, 0])
    XCTAssertTrue(available(after[0]), "every note back home: still hand-set")
    XCTAssertFalse(available(after[2]), "G9, never touched")
  }
}
