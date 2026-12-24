import Foundation
import XCTest
@testable import ChordLabUICore

/// The rows of a chord's notes (UI/Core/VoicingRows.swift, move a note design M9–M12): their order, names, moves and
/// labels, the command a button sends, and what sounds after it.
///
/// The snapshot-moved-notes fixture (C major, voice leading Off): 1 C with its root up; 2 Am7, first inversion, its
/// seventh down; 3 G9 as built; 4 the power chord on D with its fifth up; 5 C with its third down.
final class VoicingRowsTests: XCTestCase {
  private func fixture() throws -> Snapshot {
    let url = try SnapshotTests.fixturesDirectory().appendingPathComponent("snapshot-moved-notes.json")
    return try JSONDecoder().decode(Snapshot.self, from: Data(contentsOf: url))
  }

  private func rows(_ id: Int, in snapshot: Snapshot) throws -> [VoicingRow] {
    VoicingRows.rows(of: try XCTUnwrap(snapshot.events.first { $0.id == id }))
  }

  /// A C chord with the voicing members given.
  private func event(voicing: [Int], names: [String]?, tones: [Int]?, moves: [Int]?, velocity: Int = 100) -> EventJSON {
    EventJSON(id: 5, root: 0, type: "maj", symbol: "C", roman: "I", family: "Major", startBeat: 0, lengthBeats: 4,
              velocity: velocity, voicing: voicing, voicingNames: names, outOfKey: nil, outOfKeyNames: nil,
              function: nil, tension: nil, inversion: 0, octave: 0, manualVoicing: true, why: nil,
              voicingTones: tones, toneMoves: moves)
  }

  /// The one row of a one-note chord named `name` with `move`.
  private func row(_ name: String, move: Int = 0) throws -> VoicingRow {
    try XCTUnwrap(VoicingRows.rows(of: event(voicing: [64], names: [name], tones: [0], moves: [move])).first)
  }

  private func check(_ rows: [VoicingRow], tones: [Int], pitches: [Int], names: [String], moves: [Int],
                     line: UInt = #line) {
    XCTAssertEqual(rows.map(\.tone), tones, "tones", line: line)
    XCTAssertEqual(rows.map(\.id), tones, "ids", line: line)
    XCTAssertEqual(rows.map(\.pitch), pitches, "pitches", line: line)
    XCTAssertEqual(rows.map(\.name), names, "names", line: line)
    XCTAssertEqual(rows.map(\.move), moves, "moves", line: line)
    XCTAssertEqual(rows.map(\.canMoveUp), moves.map { $0 < 1 }, "up", line: line)
    XCTAssertEqual(rows.map(\.canMoveDown), moves.map { $0 > -1 }, "down", line: line)
  }

  // MARK: - Rows

  func testTheFixturesChordsHaveOneRowPerNoteInHomeOrderHighestFirst() throws {
    let snapshot = try fixture()
    check(try rows(1, in: snapshot), tones: [2, 1, 0], pitches: [67, 64, 72], names: ["G4", "E4", "C5"], moves: [0, 0, 1])
    check(try rows(2, in: snapshot), tones: [0, 3, 2, 1], pitches: [81, 67, 76, 72], names: ["A5", "G4", "E5", "C5"],
          moves: [0, -1, 0, 0])
    check(try rows(3, in: snapshot), tones: [4, 3, 2, 1, 0], pitches: [81, 77, 74, 71, 67],
          names: ["A5", "F5", "D5", "B4", "G4"], moves: [0, 0, 0, 0, 0])
    check(try rows(4, in: snapshot), tones: [1, 0], pitches: [81, 62], names: ["A5", "D4"], moves: [1, 0])
    check(try rows(5, in: snapshot), tones: [2, 1, 0], pitches: [67, 52, 60], names: ["G4", "E3", "C4"], moves: [0, -1, 0])
  }

  /// A second click lands on the same note (design M10): C's third down, home and up keeps the middle row, though it
  /// sounds lowest, in the middle and highest.
  func testARowKeepsItsPlaceWhileItsNoteCrossesOthers() {
    let down = event(voicing: [52, 60, 67], names: ["E3", "C4", "G4"], tones: [1, 0, 2], moves: [0, -1, 0])
    let home = event(voicing: [60, 64, 67], names: ["C4", "E4", "G4"], tones: [0, 1, 2], moves: [0, 0, 0])
    let up = event(voicing: [60, 67, 76], names: ["C4", "G4", "E5"], tones: [0, 2, 1], moves: [0, 1, 0])
    XCTAssertEqual(VoicingRows.rows(of: down).map(\.name), ["G4", "E3", "C4"])
    XCTAssertEqual(VoicingRows.rows(of: home).map(\.name), ["G4", "E4", "C4"])
    XCTAssertEqual(VoicingRows.rows(of: up).map(\.name), ["G4", "E5", "C4"])
    for chord in [down, home, up] { XCTAssertEqual(VoicingRows.rows(of: chord).map(\.tone), [2, 1, 0]) }
  }

  func testAnOlderSnapshotOrListsThatDoNotFitGiveNoRows() throws {
    let names = ["C4", "E4", "G4"]
    func count(_ names: [String]?, _ tones: [Int]?, _ moves: [Int]?) -> Int {
      VoicingRows.rows(of: event(voicing: [60, 64, 67], names: names, tones: tones, moves: moves)).count
    }
    XCTAssertEqual(count(names, [0, 1, 2], [0, 0, 0]), 3, "lists that fit")
    XCTAssertEqual(count(names, nil, [0, 0, 0]), 0, "no voicingTones")
    XCTAssertEqual(count(names, [0, 1, 2], nil), 0, "no toneMoves")
    XCTAssertEqual(count(nil, [0, 1, 2], [0, 0, 0]), 0, "no voicingNames")
    XCTAssertEqual(count(names, [0, 1], [0, 0, 0]), 0, "voicingTones too short")
    XCTAssertEqual(count(names, [0, 1, 2, 3], [0, 0, 0]), 0, "voicingTones too long")
    XCTAssertEqual(count(names, [0, 1, 2], [0, 0]), 0, "toneMoves too short")
    XCTAssertEqual(count(names, [0, 1, 2], [0, 0, 0, 0]), 0, "toneMoves too long")
    XCTAssertEqual(count(["C4", "E4"], [0, 1, 2], [0, 0, 0]), 0, "voicingNames too short")
    XCTAssertEqual(count(names, [0, 1, 3], [0, 0, 0]), 0, "a tone the chord does not have")
    XCTAssertEqual(count(names, [0, -1, 2], [0, 0, 0]), 0, "a negative tone")
    XCTAssertEqual(count(names, [0, 1, 1], [0, 0, 0]), 0, "two notes of one tone")
    let older = try SnapshotTests.decode(Snapshot.self, SnapshotTests.phase2)
    for event in older.events { XCTAssertEqual(VoicingRows.rows(of: event), [], event.symbol) }
  }

  func testNumbersOutOfRangeGiveNoRows() {
    func count(_ voicing: [Int], _ moves: [Int]) -> Int {
      VoicingRows.rows(of: event(voicing: voicing, names: ["C4", "E4", "G4"], tones: [0, 1, 2], moves: moves)).count
    }
    XCTAssertEqual(count([0, 64, 127], [-1, 0, 1]), 3, "the ends of both ranges")
    for move in [2, -2, Int.max, Int.min] { XCTAssertEqual(count([60, 64, 67], [0, move, 0]), 0, "a move of \(move)") }
    for pitch in [-1, 128, Int.max, Int.min] { XCTAssertEqual(count([60, pitch, 67], [0, -1, 1]), 0, "a pitch of \(pitch)") }
  }

  /// A note that would pass the MIDI range does not move (progression octave plan, Task 2), so its button greys. The last
  /// case is the accepted corner: a note moved down that cannot come home until the progression is lower.
  func testANoteCannotMovePastTheMidiRange() throws {
    func row(pitch: Int, move: Int = 0) throws -> VoicingRow {
      try XCTUnwrap(VoicingRows.rows(of: event(voicing: [pitch], names: ["C4"], tones: [0], moves: [move])).first)
    }
    XCTAssertEqual(try row(pitch: 116).canMoveUp, false)
    XCTAssertEqual(try row(pitch: 116).canMoveDown, true)
    XCTAssertEqual(try row(pitch: 115).canMoveUp, true)
    XCTAssertEqual(try row(pitch: 11).canMoveDown, false)
    XCTAssertEqual(try row(pitch: 11).canMoveUp, true)
    XCTAssertEqual(try row(pitch: 12).canMoveDown, true)
    let stuck = try row(pitch: 116, move: -1)
    XCTAssertFalse(stuck.canMoveUp)
    XCTAssertFalse(stuck.canMoveDown)
    XCTAssertEqual(stuck.value, "moved down an octave")
  }

  // MARK: - The row a button acts on

  /// Two quick moves up of one note, both from the row drawn at first: the note is found home, then an octave up.
  func testARowFindsItsNoteAgainAfterMoves() throws {
    let down = event(voicing: [52, 60, 67], names: ["E3", "C4", "G4"], tones: [1, 0, 2], moves: [0, -1, 0])
    let home = event(voicing: [60, 64, 67], names: ["C4", "E4", "G4"], tones: [0, 1, 2], moves: [0, 0, 0])
    let up = event(voicing: [60, 67, 76], names: ["C4", "G4", "E5"], tones: [0, 2, 1], moves: [0, 1, 0])
    let drawn = try XCTUnwrap(VoicingRows.rows(of: down).first { $0.tone == 1 })
    XCTAssertEqual([down, home, up].map { VoicingRows.current(drawn, in: $0)?.name }, ["E3", "E4", "E5"])
    XCTAssertEqual([down, home, up].map { VoicingRows.current(drawn, in: $0)?.canMoveUp }, [true, true, false])
  }

  /// The event turned from C into D under the row (an undo): its tone 1 is an F sharp, not the E drawn.
  func testARowFindsNothingOnceTheChordChanged() throws {
    let c = event(voicing: [60, 64, 67], names: ["C4", "E4", "G4"], tones: [0, 1, 2], moves: [0, 0, 0])
    let d = event(voicing: [62, 66, 69], names: ["D4", "F#4", "A4"], tones: [0, 1, 2], moves: [0, 0, 0])
    let power = event(voicing: [60, 67], names: ["C4", "G4"], tones: [0, 1], moves: [0, 0])
    let rows = VoicingRows.rows(of: c)
    XCTAssertEqual(rows.compactMap { VoicingRows.current($0, in: d) }, [])
    XCTAssertEqual(rows.compactMap { VoicingRows.current($0, in: power)?.name }, ["C4"], "only the root is the same note")
    XCTAssertEqual(rows.compactMap { VoicingRows.current($0, in: c) }, rows)
  }

  // MARK: - Texts

  func testTheLabelsSpeakTheNoteAsSpelled() throws {
    let natural = try row("E4")
    XCTAssertEqual(natural.name, "E4")
    XCTAssertEqual(natural.upLabel, "Move E 4 up an octave")
    XCTAssertEqual(natural.downLabel, "Move E 4 down an octave")
    let flat = try row("Eb5")
    XCTAssertEqual(flat.name, "E♭5")
    XCTAssertEqual(flat.upLabel, "Move E flat 5 up an octave")
    XCTAssertEqual(flat.downLabel, "Move E flat 5 down an octave")
    let sharp = try row("F#4")
    XCTAssertEqual(sharp.name, "F♯4")
    XCTAssertEqual(sharp.upLabel, "Move F sharp 4 up an octave")
    XCTAssertEqual(sharp.downLabel, "Move F sharp 4 down an octave")
    let doubleFlat = try row("Bbb3")
    XCTAssertEqual(doubleFlat.name, "B♭♭3")
    XCTAssertEqual(doubleFlat.upLabel, "Move B double flat 3 up an octave")
    let doubleSharp = try row("Fx5")
    XCTAssertEqual(doubleSharp.name, "Fx5")
    XCTAssertEqual(doubleSharp.downLabel, "Move F double sharp 5 down an octave")
  }

  /// The tooltip is read on screen, so it shows the note as the row draws it; the label speaks it.
  func testTheTooltipsUseTheDrawnName() throws {
    let natural = try row("E4")
    XCTAssertEqual(natural.upTip, "Move E4 up an octave")
    XCTAssertEqual(natural.downTip, "Move E4 down an octave")
    XCTAssertEqual(natural.upLabel, "Move E 4 up an octave")
    let flat = try row("Eb5")
    XCTAssertEqual(flat.upTip, "Move E♭5 up an octave")
    XCTAssertEqual(flat.downTip, "Move E♭5 down an octave")
    XCTAssertEqual(flat.upLabel, "Move E flat 5 up an octave")
  }

  func testTheValueSaysWhereAMovedNoteWent() throws {
    XCTAssertEqual(try row("E4", move: 1).value, "moved up an octave")
    XCTAssertEqual(try row("E4", move: -1).value, "moved down an octave")
    XCTAssertNil(try row("E4", move: 0).value)
  }

  // MARK: - The command

  func testTheCommandNamesTheEventTheToneAndTheDirection() throws {
    let third = try XCTUnwrap(try rows(5, in: fixture()).first { $0.name == "E3" })
    XCTAssertEqual(VoicingRows.command(eventId: 5, row: third, up: true) as NSDictionary,
                   ["cmd": "moveChordNote", "id": 5, "tone": 1, "direction": 1] as NSDictionary)
    XCTAssertEqual(VoicingRows.command(eventId: 5, row: third, up: false) as NSDictionary,
                   ["cmd": "moveChordNote", "id": 5, "tone": 1, "direction": -1] as NSDictionary)
  }

  // MARK: - What sounds

  func testOnlyAnAppliedCommandSounds() throws {
    var snapshot = try fixture()
    let heard = try XCTUnwrap(VoicingRows.heard(after: .applied, eventId: 5, in: snapshot))
    XCTAssertEqual(heard.pitches, [52, 60, 67])
    XCTAssertEqual(heard.velocity, 100)
    for outcome in [GenerateOutcome.unchanged, .refused, .otherDocument, .noReply] {
      XCTAssertNil(VoicingRows.heard(after: outcome, eventId: 5, in: snapshot), "\(outcome)")
    }
    XCTAssertNil(VoicingRows.heard(after: .applied, eventId: 99, in: snapshot), "the event is gone")
    XCTAssertNil(VoicingRows.heard(after: .applied, eventId: 5, in: nil), "no snapshot")

    let url = try SnapshotTests.fixturesDirectory().appendingPathComponent("snapshot-moved-notes.json")
    var object = try XCTUnwrap(JSONSerialization.jsonObject(with: Data(contentsOf: url)) as? [String: Any])
    var events = try XCTUnwrap(object["events"] as? [[String: Any]])
    events[4]["velocity"] = 71
    object["events"] = events
    snapshot = try JSONDecoder().decode(Snapshot.self, from: JSONSerialization.data(withJSONObject: object))
    XCTAssertEqual(VoicingRows.heard(after: .applied, eventId: 5, in: snapshot)?.velocity, 71, "the event's own velocity")
    XCTAssertEqual(VoicingRows.hearSeconds, 0.6)
  }
}
