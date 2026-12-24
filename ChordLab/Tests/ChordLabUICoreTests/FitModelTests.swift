import Foundation
import XCTest
@testable import ChordLabUICore

/// What the fit popover decides that is not drawing (UI/Core/FitModel.swift, fit design F1, F6, F10, F11, F12).
///
/// The snapshot-fit fixture: chords 1 (C), 2 (Am), 3 (G) at beats 0, 4, 8 in 4/4; track 1 "Lead" with three active
/// notes on chord 2; the fit list targets chord 2 with `targets` [2] and nine rows (F first, Am last and `now`).
final class FitModelTests: XCTestCase {
  /// The fixture's JSON object, patched.
  private func object(_ patch: (inout [String: Any]) -> Void = { _ in }) throws -> [String: Any] {
    let url = try SnapshotTests.fixturesDirectory().appendingPathComponent("snapshot-fit.json")
    var object = try XCTUnwrap(try JSONSerialization.jsonObject(with: Data(contentsOf: url)) as? [String: Any])
    patch(&object)
    return object
  }

  private func snapshot(_ patch: (inout [String: Any]) -> Void = { _ in }) throws -> Snapshot {
    try JSONDecoder().decode(Snapshot.self, from: JSONSerialization.data(withJSONObject: try object(patch)))
  }

  /// The fixture's fit list with `patch` applied to the `fit` object.
  private func fit(_ patch: @escaping (inout [String: Any]) -> Void = { _ in }) throws -> FitJSON {
    try XCTUnwrap(try snapshot { object in
      var fit = object["fit"] as? [String: Any] ?? [:]
      patch(&fit)
      object["fit"] = fit
    }.fit)
  }

  /// Event `id` of the object with `startBeat` and `playStart` set.
  private func moveEvent(_ id: Int, startBeat: Double, playStart: Double?) -> (inout [String: Any]) -> Void {
    { object in
      var events = object["events"] as? [[String: Any]] ?? []
      for i in events.indices where events[i]["id"] as? Int == id {
        events[i]["startBeat"] = startBeat
        if let playStart { events[i]["playStart"] = playStart } else { events[i].removeValue(forKey: "playStart") }
      }
      object["events"] = events
    }
  }

  // MARK: - meterSteps

  func testMeterSteps() {
    XCTAssertEqual(FitModel.meterSteps(fit: -100), 0)
    XCTAssertEqual(FitModel.meterSteps(fit: 0), 0)
    XCTAssertEqual(FitModel.meterSteps(fit: 1), 1)
    XCTAssertEqual(FitModel.meterSteps(fit: 20), 1, "20 / 20 = 1")
    XCTAssertEqual(FitModel.meterSteps(fit: 21), 2, "21 / 20 rounds up to 2")
    XCTAssertEqual(FitModel.meterSteps(fit: 80), 4)
    XCTAssertEqual(FitModel.meterSteps(fit: 81), 5)
    XCTAssertEqual(FitModel.meterSteps(fit: 100), 5, "100 / 20 = 5")
  }

  // MARK: - step

  func testStepAlongTheTargets() throws {
    let list = try fit { $0["targets"] = [2, 5, 9, 12]; $0["eventId"] = 5 }
    XCTAssertEqual(FitModel.step(list, by: 1), 9)
    XCTAssertEqual(FitModel.step(list, by: -1), 2)
    XCTAssertEqual(FitModel.step(list, by: 2), 12)
    XCTAssertEqual(FitModel.step(list, by: 0), 5)
    let first = try fit { $0["targets"] = [2, 5, 9, 12]; $0["eventId"] = 2 }
    XCTAssertNil(FitModel.step(first, by: -1), "before the first")
    XCTAssertEqual(FitModel.step(first, by: 1), 5)
    let last = try fit { $0["targets"] = [2, 5, 9, 12]; $0["eventId"] = 12 }
    XCTAssertNil(FitModel.step(last, by: 1), "past the last")
    XCTAssertEqual(FitModel.step(last, by: -1), 9)
    let missing = try fit { $0["targets"] = [2, 5, 9, 12]; $0["eventId"] = 7 }
    XCTAssertNil(FitModel.step(missing, by: 1), "a target that is not among the targets")
    XCTAssertNil(FitModel.step(missing, by: -1))
  }

  // MARK: - position, countLine

  func testPosition() throws {
    XCTAssertEqual(FitModel.position(try fit { $0["targets"] = [2, 5, 9, 12]; $0["eventId"] = 5 }), "2 of 4")
    XCTAssertEqual(FitModel.position(try fit { $0["targets"] = [2, 5, 9, 12]; $0["eventId"] = 12 }), "4 of 4")
    XCTAssertEqual(FitModel.position(try fit()), "1 of 1", "the fixture: chord 2 is the only chord with notes")
    XCTAssertEqual(FitModel.position(try fit { $0["targets"] = [2, 5]; $0["eventId"] = 7 }), "",
                   "not among the targets")
    XCTAssertEqual(FitModel.position(try fit { $0["targets"] = []; $0["eventId"] = 7 }), "")
  }

  func testCountLine() throws {
    XCTAssertEqual(FitModel.countLine(try fit()), "3 notes")
    XCTAssertEqual(FitModel.countLine(try fit { $0["noteCount"] = 1 }), "1 note")
    XCTAssertEqual(FitModel.countLine(try fit { $0["noteCount"] = 3; $0["selectedOnly"] = true }), "3 selected notes")
    XCTAssertEqual(FitModel.countLine(try fit { $0["noteCount"] = 1; $0["selectedOnly"] = true }), "1 selected note")
    XCTAssertNil(FitModel.countLine(try fit { $0["noteCount"] = 0 }))
    XCTAssertNil(FitModel.countLine(try fit { $0["noteCount"] = 0; $0["selectedOnly"] = true }))
  }

  // MARK: - title

  func testTitleNamesTheTrackTheChordAndTheBar() throws {
    // Am starts at beat 4 = tick 3840 = one bar of 4/4 (4 * 960), so it lies in bar 1 + 1 = 2.
    let plain = try snapshot()
    XCTAssertEqual(FitModel.title(try XCTUnwrap(plain.fit), in: plain), "Fit chords · Lead · Am in bar 2")
    // Beat 8 = tick 7680 = two bars: bar 3.
    let third = try snapshot(moveEvent(2, startBeat: 8, playStart: 8))
    XCTAssertEqual(FitModel.title(try XCTUnwrap(third.fit), in: third), "Fit chords · Lead · Am in bar 3")
  }

  func testTheBarComesFromTheBoundaryTickNotTheStartBeat() throws {
    // Authored at 3.9996 beats: round(3.9996 * 960) = round(3839.616) = 3840, the tick the engine publishes as
    // `playStart` 4.0; 3840 / 3840 + 1 = bar 2 (the start beat would floor to bar 1).
    let snap = try snapshot(moveEvent(2, startBeat: 3.9996, playStart: 4.0))
    XCTAssertEqual(FitModel.title(try XCTUnwrap(snap.fit), in: snap), "Fit chords · Lead · Am in bar 2")
  }

  func testTheBarFollowsThePlaybackStartWhenTheTwoSourcesDisagree() throws {
    // Synthetic: start beat 3.0 = tick round(3.0 * 960) = 2880, 2880 / 3840 + 1 = bar 1; playback start 4.5 = tick
    // round(4.5 * 960) = 4320, 4320 / 3840 + 1 = bar 2. The title reads the playback start (the roll's ribbon's tick).
    let snap = try snapshot(moveEvent(2, startBeat: 3.0, playStart: 4.5))
    XCTAssertEqual(FitModel.title(try XCTUnwrap(snap.fit), in: snap), "Fit chords · Lead · Am in bar 2")
    // And the other way round: start beat 4.5 (tick 4320, bar 2), playback start 3.0 (tick 2880, bar 1).
    let back = try snapshot(moveEvent(2, startBeat: 4.5, playStart: 3.0))
    XCTAssertEqual(FitModel.title(try XCTUnwrap(back.fit), in: back), "Fit chords · Lead · Am in bar 1")
  }

  // MARK: - startTick (the title's bar and the roll's reveal)

  func testStartTickIsThePlaybackStartElseTheStartBeat() throws {
    // Synthetic: start beat 3.0 = tick 2880, playback start 4.5 = tick 4320 (4.5 * 960). The reveal and the title
    // both read this function, so a viewport whose edge lies between 2880 and 4320 reveals 4320, not 2880.
    let snap = try snapshot(moveEvent(2, startBeat: 3.0, playStart: 4.5))
    let event = try XCTUnwrap(snap.events.first { $0.id == 2 })
    XCTAssertEqual(FitModel.startTick(of: event, ticksPerBeat: 960), 4320)
    // Without a span: round(3.0004 * 960) = round(2880.384) = 2880.
    let bare = try snapshot { object in
      var events = object["events"] as? [[String: Any]] ?? []
      for i in events.indices where events[i]["id"] as? Int == 2 {
        events[i]["startBeat"] = 3.0004
        events[i].removeValue(forKey: "playStart")
        events[i].removeValue(forKey: "playEnd")
      }
      object["events"] = events
    }
    XCTAssertEqual(FitModel.startTick(of: try XCTUnwrap(bare.events.first { $0.id == 2 }), ticksPerBeat: 960), 2880)
  }

  func testTheBarInThreeFour() throws {
    // 3/4 at 960 ticks per beat: a bar is 3 * 960 = 2880 ticks. Beat 4 = 3840 ticks: 3840 / 2880 = 1, bar 2.
    // Beat 9 = 8640 ticks: 8640 / 2880 = 3, bar 4.
    func meter(_ object: inout [String: Any]) { object["meter"] = ["num": 3, "den": 4] }
    let first = try snapshot(meter)
    XCTAssertEqual(FitModel.title(try XCTUnwrap(first.fit), in: first), "Fit chords · Lead · Am in bar 2")
    let later = try snapshot { meter(&$0); moveEvent(2, startBeat: 9, playStart: 9)(&$0) }
    XCTAssertEqual(FitModel.title(try XCTUnwrap(later.fit), in: later), "Fit chords · Lead · Am in bar 4")
  }

  func testTheTitleShowsGlyphsAndSurvivesAMissingSpan() throws {
    let flat = try snapshot { object in
      var events = object["events"] as? [[String: Any]] ?? []
      for i in events.indices where events[i]["id"] as? Int == 2 {
        events[i]["symbol"] = "Bbm7"
        events[i].removeValue(forKey: "playStart")
        events[i].removeValue(forKey: "playEnd")
        events[i]["startBeat"] = 8.0
      }
      object["events"] = events
    }
    XCTAssertEqual(FitModel.title(try XCTUnwrap(flat.fit), in: flat), "Fit chords · Lead · B♭m7 in bar 3",
                   "an event without a span falls back to its start beat in ticks")
  }

  // MARK: - isAvailable, help

  private func track(_ patch: (inout [String: Any]) -> Void) throws -> TrackJSON {
    try XCTUnwrap(try snapshot { object in
      var tracks = object["tracks"] as? [[String: Any]] ?? []
      var first = tracks[0]
      var notes = first["notes"] as? [String: Any] ?? [:]
      patch(&notes)
      first["notes"] = notes
      tracks[0] = first
      object["tracks"] = tracks
    }.tracks?.first)
  }

  func testAvailabilityNeedsAnActiveNote() throws {
    XCTAssertFalse(FitModel.isAvailable(track: nil))
    XCTAssertTrue(FitModel.isAvailable(track: try track { _ in }))
    let empty = try track { notes in
      for key in ["id", "pitch", "start", "length", "velocity", "anchor", "offset", "active"] { notes[key] = [] as [Int] }
    }
    XCTAssertFalse(FitModel.isAvailable(track: empty), "no notes")
    XCTAssertFalse(FitModel.isAvailable(track: try track { $0["active"] = [false, false, false] }), "all inactive")
    XCTAssertTrue(FitModel.isAvailable(track: try track { $0["active"] = [false, false, true] }), "one active")
  }

  func testHelpWhenFitCannotOpen() throws {
    XCTAssertEqual(FitModel.help(track: nil), "Draw notes first")
    XCTAssertEqual(FitModel.help(track: try track { $0["active"] = [false, false, false] }), "Draw notes first")
    XCTAssertNil(FitModel.help(track: try track { _ in }))
  }

  // MARK: - press, outcome

  private func pressOnTarget(_ eventId: Int = 2, row: Int = 0, lineage: String = "L") throws -> (FitPress, FitJSON) {
    let list = try fit { $0["eventId"] = eventId }
    return (FitModel.press(row: list.rows[row], in: list, lineage: lineage, token: 1), list)
  }

  func testPressIdentifiesTheChordOnTheTarget() throws {
    let (press, list) = try pressOnTarget()
    XCTAssertEqual(press.previewId, "fit-2-5/maj")
    XCTAssertEqual(press.trackId, 1)
    XCTAssertEqual(press.eventId, 2)
    XCTAssertEqual(press.rowId, list.rows[0].id)
    XCTAssertEqual(press.lineage, "L")
    let (other, _) = try pressOnTarget(3)
    XCTAssertEqual(other.previewId, "fit-3-5/maj", "the same chord on another target is another press")
    XCTAssertNotEqual(press.previewId, other.previewId)
  }

  private func release(_ held: TimeInterval) -> PressRelease {
    PressRelease(reason: .buttonUp, heldSeconds: held)
  }

  private func release(_ reason: PressRelease.Reason, _ held: TimeInterval) -> PressRelease {
    PressRelease(reason: reason, heldSeconds: held)
  }

  func testAClickReplacesOnlyBelowTheTapTime() throws {
    let (press, list) = try pressOnTarget()
    XCTAssertEqual(FitModel.clickSeconds, 0.35)
    XCTAssertEqual(FitModel.outcome(of: release(0.349), press: press, fit: list, lineage: "L"), .replace)
    XCTAssertEqual(FitModel.outcome(of: release(0), press: press, fit: list, lineage: "L"), .replace)
    XCTAssertEqual(FitModel.outcome(of: release(0.35), press: press, fit: list, lineage: "L"), .none)
    XCTAssertEqual(FitModel.outcome(of: release(2.0), press: press, fit: list, lineage: "L"), .none)
  }

  /// The quick-click rule Fit and Try another chord share (try another chord D18): a button-up sooner than 0.35 s;
  /// exactly 0.35 s is a hold, as Fit always had it; no other release is a click.
  func testQuickClickRule() {
    XCTAssertEqual(PressRelease.quickClickSeconds, 0.35)
    XCTAssertEqual(FitModel.clickSeconds, PressRelease.quickClickSeconds)
    XCTAssertTrue(release(0).isQuickClick)
    XCTAssertTrue(release(0.349).isQuickClick)
    XCTAssertFalse(release(0.35).isQuickClick, "exactly 0.35 s is not a click")
    XCTAssertFalse(release(2.0).isQuickClick)
    for reason in [PressRelease.Reason.dragged, .superseded, .disappeared] {
      XCTAssertFalse(release(reason, 0.1).isQuickClick, "\(reason) is not a button up")
      XCTAssertFalse(release(reason, 0).isQuickClick, "\(reason) is not a button up")
    }
  }

  /// Fit's outcome through the shared rule: the same answers as before for every release.
  func testFitOutcomeUnchanged() throws {
    let (press, list) = try pressOnTarget()
    let releases: [(PressRelease, FitPressOutcome)] = [
      (release(0), .replace), (release(0.1), .replace), (release(0.349), .replace), (release(0.35), .none),
      (release(0.5), .none), (release(.dragged, 0.1), .none), (release(.superseded, 0.1), .none),
      (release(.disappeared, 0.1), .none),
    ]
    for (up, expected) in releases {
      XCTAssertEqual(FitModel.outcome(of: up, press: press, fit: list, lineage: "L"), expected, "\(up)")
      XCTAssertEqual(FitModel.outcome(of: up, press: press, fit: list, lineage: "M"), .none, "\(up), another document")
    }
  }

  func testOnlyAButtonUpCanReplace() throws {
    let (press, list) = try pressOnTarget()
    for reason in [PressRelease.Reason.dragged, .superseded, .disappeared] {
      XCTAssertEqual(FitModel.outcome(of: release(reason, 0.1), press: press, fit: list, lineage: "L"), .none, "\(reason)")
    }
  }

  func testAReleaseOnAnotherListDoesNothing() throws {
    let (press, list) = try pressOnTarget()
    let up = release(0.1)
    let moved = try fit { $0["eventId"] = 3 }
    XCTAssertEqual(FitModel.outcome(of: up, press: press, fit: moved, lineage: "L"), .none, "target 2 became 3")
    let otherTrack = try fit { $0["eventId"] = 2; $0["trackId"] = 9 }
    XCTAssertEqual(FitModel.outcome(of: up, press: press, fit: otherTrack, lineage: "L"), .none, "another track")
    XCTAssertEqual(FitModel.outcome(of: up, press: press, fit: list, lineage: "M"), .none, "another document")
    XCTAssertEqual(FitModel.outcome(of: up, press: press, fit: nil, lineage: "L"), .none, "no list")
    let withoutRow = try fit { fit in
      fit["rows"] = (fit["rows"] as? [[String: Any]] ?? []).filter { $0["symbol"] as? String != "F" }
    }
    XCTAssertEqual(FitModel.outcome(of: up, press: press, fit: withoutRow, lineage: "L"), .none, "the row left")
  }

  func testTheCurrentChordRowNeverReplaces() throws {
    let list = try fit()
    let nowRow = try XCTUnwrap(list.rows.firstIndex { $0.now })
    let press = FitModel.press(row: list.rows[nowRow], in: list, lineage: "L", token: 1)
    XCTAssertEqual(FitModel.outcome(of: release(0.1), press: press, fit: list, lineage: "L"), .none)
  }

  /// A target with a moved note (move a note design M7): Fit's click sends the plain `replaceChord`, which puts the
  /// notes home; every row, the current chord's too, previews the candidate's own notes, not the moved ones; and the
  /// current chord's row still sends nothing.
  func testAMovedTargetChangesNothingInFit() throws {
    let moved = try snapshot { object in
      var events = object["events"] as? [[String: Any]] ?? []
      for i in events.indices where events[i]["id"] as? Int == 2 {   // Am with its root up
        events[i]["voicing"] = [72, 76, 81]
        events[i]["voicingNames"] = ["C5", "E5", "A5"]
        events[i]["voicingTones"] = [1, 2, 0]
        events[i]["toneMoves"] = [1, 0, 0]
        events[i]["manualVoicing"] = true
      }
      object["events"] = events
    }
    XCTAssertEqual(moved.events[1].toneMoves, [1, 0, 0])
    let list = try XCTUnwrap(moved.fit)
    let f = FitModel.press(row: list.rows[0], in: list, lineage: "L", token: 1)
    XCTAssertEqual(FitModel.outcome(of: release(0.1), press: f, fit: list, lineage: "L"), .replace)
    XCTAssertEqual(FitCommands.replaceChord(id: f.eventId, root: list.rows[0].root, type: list.rows[0].type) as NSDictionary,
                   ["cmd": "replaceChord", "id": 2, "root": 5, "type": "maj"] as NSDictionary)
    XCTAssertEqual(list.rows[0].voicing, [65, 69, 72], "F's own notes")
    let now = try XCTUnwrap(list.rows.first { $0.now })
    XCTAssertEqual(now.symbol, "Am")
    XCTAssertEqual(now.voicing, [69, 72, 76], "Am's own notes, not the moved 72 76 81")
    let same = FitModel.press(row: now, in: list, lineage: "L", token: 2)
    XCTAssertEqual(FitModel.outcome(of: release(0.1), press: same, fit: list, lineage: "L"), .none,
                   "the chord it already has sends nothing, moved or not")
  }

  func testEachPressCarriesItsOwnToken() throws {
    let list = try fit()
    let first = FitModel.press(row: list.rows[0], in: list, lineage: "L", token: 7)
    let again = FitModel.press(row: list.rows[0], in: list, lineage: "L", token: 8)
    XCTAssertEqual(first.token, 7)
    XCTAssertEqual(first.previewId, again.previewId, "the same row on the same target sounds under the same owner")
    XCTAssertNotEqual(first, again, "but pressing it twice gives two presses, told apart by their tokens")
    XCTAssertEqual(FitModel.previewId(row: list.rows[0], in: list), first.previewId)
  }

  // MARK: - pressStarts (the list a row was drawn for)

  /// The fixture's list (track 1, target 2) as a row drawn under lineage "L" saw it.
  private let drawn = FitRenderedList(trackId: 1, eventId: 2, lineage: "L")

  func testAPressStartsOnTheListItWasDrawnFor() throws {
    let list = try fit()
    XCTAssertTrue(FitModel.pressStarts(rowId: list.rows[0].id, rendered: drawn, on: list, lineage: "L", wanted: true))
    XCTAssertTrue(FitModel.pressStarts(rowId: list.rows[8].id, rendered: drawn, on: list, lineage: "L", wanted: true),
                  "the current chord's row starts a press too (it auditions; only its replace is refused)")
  }

  func testAPressDrawnForAnotherListStartsNothing() throws {
    let list = try fit()
    let row = list.rows[0].id
    let stepped = try fit { $0["eventId"] = 3 }
    XCTAssertFalse(FitModel.pressStarts(rowId: row, rendered: drawn, on: stepped, lineage: "L", wanted: true),
                   "drawn for target 2, the list moved to target 3")
    let otherTrack = try fit { $0["trackId"] = 9 }
    XCTAssertFalse(FitModel.pressStarts(rowId: row, rendered: drawn, on: otherTrack, lineage: "L", wanted: true),
                   "drawn for track 1, the list is track 9's")
    XCTAssertFalse(FitModel.pressStarts(rowId: row, rendered: drawn, on: list, lineage: "M", wanted: true),
                   "drawn under lineage L, the document is M now")
    XCTAssertFalse(FitModel.pressStarts(rowId: "11/maj", rendered: drawn, on: list, lineage: "L", wanted: true),
                   "the list holds no row with that id")
    XCTAssertFalse(FitModel.pressStarts(rowId: row, rendered: drawn, on: list, lineage: "L", wanted: false),
                   "a list nobody wants")
    XCTAssertFalse(FitModel.pressStarts(rowId: row, rendered: drawn, on: nil, lineage: "L", wanted: true),
                   "no list at all")
  }

  // MARK: - isStale

  func testIsStale() {
    XCTAssertTrue(FitModel.isStale(snapshotHasFit: true, wanted: false), "a list nobody asked for")
    XCTAssertFalse(FitModel.isStale(snapshotHasFit: true, wanted: true))
    XCTAssertFalse(FitModel.isStale(snapshotHasFit: false, wanted: true), "awaiting it")
    XCTAssertFalse(FitModel.isStale(snapshotHasFit: false, wanted: false))
  }

  // MARK: - display

  func testDisplayTurnsReasonAccidentalsIntoGlyphs() {
    XCTAssertEqual(FitModel.display("F is an avoid note (b6)"), "F is an avoid note (♭6)")
    XCTAssertEqual(FitModel.display("C is the b7, E the 9"), "C is the ♭7, E the 9")
    XCTAssertEqual(FitModel.display("G# is outside the scale"), "G♯ is outside the scale")
    XCTAssertEqual(FitModel.display("#11"), "♯11")
    XCTAssertEqual(FitModel.display("cadence (V7→I)"), "cadence (V7→I)")
    XCTAssertEqual(FitModel.display("F and Bb are avoid notes (b6, 4)"), "F and B♭ are avoid notes (♭6, 4)")
    XCTAssertEqual(FitModel.display("bb7"), "♭♭7")
    XCTAssertEqual(FitModel.display("Fx is outside the scale"), "Fx is outside the scale")
  }

  func testDisplayLeavesWordsAndLongNumbersAlone() {
    XCTAssertEqual(FitModel.display("a b chord, b123 and b"), "a b chord, b123 and b", "a lone b, three digits")
    XCTAssertEqual(FitModel.display("bar 3 and b6"), "bar 3 and ♭6")
    XCTAssertEqual(FitModel.display(""), "")
  }
}
