import XCTest
@testable import ChordLabUICore

/// The block menu's progression octave items (UI/Core/ProgressionOctave.swift, progression octave design O12): the
/// status line, when each item is enabled, and what it sends.
final class ProgressionOctaveTests: XCTestCase {
  /// A snapshot at the setting `value`, with the engine's range unless another is given.
  private func snapshot(value: Int, min: Int = -3, max: Int = 2) -> Snapshot? {
    var snapshot = try? SnapshotTests.decode(Snapshot.self, SnapshotTests.phase2)
    XCTAssertNotNil(snapshot, "the inline snapshot decodes")
    snapshot?.progressionOctave = ProgressionOctaveJSON(value: value, min: min, max: max)
    return snapshot
  }

  private func json(_ command: [String: Any]) throws -> String {
    String(decoding: try JSONSerialization.data(withJSONObject: command, options: [.sortedKeys]), as: UTF8.self)
  }

  func testTheTitles() {
    XCTAssertEqual(ProgressionOctaveMenu.upTitle, "Up an octave")
    XCTAssertEqual(ProgressionOctaveMenu.downTitle, "Down an octave")
  }

  func testTheValueIsZeroWithoutAnEntry() throws {
    XCTAssertEqual(ProgressionOctaveMenu.value(in: snapshot(value: -2)), -2)
    XCTAssertEqual(ProgressionOctaveMenu.value(in: nil), 0)
    let older = try SnapshotTests.decode(Snapshot.self, SnapshotTests.phase2)
    XCTAssertEqual(ProgressionOctaveMenu.value(in: older), 0, "an older plug-in build")
    XCTAssertNil(ProgressionOctaveMenu.status(in: older))
    XCTAssertTrue(ProgressionOctaveMenu.isEnabled(direction: 1, in: older))
  }

  func testStatusLine() {
    XCTAssertNil(ProgressionOctaveMenu.status(in: snapshot(value: 0)))
    XCTAssertNil(ProgressionOctaveMenu.status(in: nil))
    XCTAssertEqual(ProgressionOctaveMenu.status(in: snapshot(value: -1)), "Chords are 1 octave down")
    XCTAssertEqual(ProgressionOctaveMenu.status(in: snapshot(value: -2)), "Chords are 2 octaves down")
    XCTAssertEqual(ProgressionOctaveMenu.status(in: snapshot(value: -3)), "Chords are 3 octaves down")
    XCTAssertEqual(ProgressionOctaveMenu.status(in: snapshot(value: 1)), "Chords are 1 octave up")
    XCTAssertEqual(ProgressionOctaveMenu.status(in: snapshot(value: 2)), "Chords are 2 octaves up")
  }

  func testItemsAreDisabledAtTheEndsOfTheRange() {
    XCTAssertFalse(ProgressionOctaveMenu.isEnabled(direction: -1, in: snapshot(value: -3)))
    XCTAssertTrue(ProgressionOctaveMenu.isEnabled(direction: 1, in: snapshot(value: -3)))
    XCTAssertFalse(ProgressionOctaveMenu.isEnabled(direction: 1, in: snapshot(value: 2)))
    XCTAssertTrue(ProgressionOctaveMenu.isEnabled(direction: -1, in: snapshot(value: 2)))
    XCTAssertTrue(ProgressionOctaveMenu.isEnabled(direction: 1, in: snapshot(value: 0)))
    XCTAssertTrue(ProgressionOctaveMenu.isEnabled(direction: -1, in: nil))   // no entry: the engine answers
  }

  func testTheEndsAreTheSnapshotsOwn() {   // a range narrower than the engine's: the editor holds no limits of its own
    XCTAssertFalse(ProgressionOctaveMenu.isEnabled(direction: -1, in: snapshot(value: -1, min: -1, max: 1)))
    XCTAssertTrue(ProgressionOctaveMenu.isEnabled(direction: 1, in: snapshot(value: -1, min: -1, max: 1)))
    XCTAssertFalse(ProgressionOctaveMenu.isEnabled(direction: 1, in: snapshot(value: 1, min: -1, max: 1)))
    XCTAssertTrue(ProgressionOctaveMenu.isEnabled(direction: -1, in: snapshot(value: 1, min: -1, max: 1)))
    XCTAssertTrue(ProgressionOctaveMenu.isEnabled(direction: -1, in: snapshot(value: 0, min: -1, max: 1)))
    XCTAssertTrue(ProgressionOctaveMenu.isEnabled(direction: 1, in: snapshot(value: 0, min: -1, max: 1)))
  }

  func testTheCommand() throws {   // sorted-keys JSON text; a local helper (the one in ClipboardChordsTests is private)
    XCTAssertEqual(try json(XCTUnwrap(ProgressionOctaveMenu.command(direction: -1, drawn: "a", current: "a"))),
                   #"{"cmd":"shiftProgressionOctave","direction":-1}"#)
    XCTAssertEqual(try json(XCTUnwrap(ProgressionOctaveMenu.command(direction: 1, drawn: "a", current: "a"))),
                   #"{"cmd":"shiftProgressionOctave","direction":1}"#)
    XCTAssertNil(ProgressionOctaveMenu.command(direction: 1, drawn: "a", current: "b"))   // another document now
  }
}
