import Foundation
import XCTest
@testable import ChordLabUICore

/// Swapping the selected chord for a palette or home-row chord (UI/Core/ChordSwap.swift; swap plan D3, R2–R4): which
/// chord a cell replaces, the menu, the tip line, what an ⌥-press and its release do, and Record beside it.
///
/// The progression fixtures: chords 1 (C), 2 (Am), 3 (F), 4 (G7), blocks 2 and 3 selected with 3 the anchor. In
/// snapshot-browsing-progression the palette browses A Aeolian under a C Ionian project (its home row shows C's
/// triads); in snapshot-home-progression it is home, so the same slot ids hold other chords.
final class ChordSwapTests: XCTestCase {
  private let lineage = "doc-1"

  private func snapshot(_ name: String = "snapshot-home-progression",
                        patch: (inout [String: Any]) -> Void = { _ in }) throws -> Snapshot {
    let url = try SnapshotTests.fixturesDirectory().appendingPathComponent(name + ".json")
    var object = try XCTUnwrap(try JSONSerialization.jsonObject(with: Data(contentsOf: url)) as? [String: Any])
    patch(&object)
    return try JSONDecoder().decode(Snapshot.self, from: JSONSerialization.data(withJSONObject: object))
  }

  /// The selection patched to `ids` with `anchor` (JSON null for none).
  private func select(_ ids: [Int], anchor: Int?) -> (inout [String: Any]) -> Void {
    { object in
      object["selectedEventIds"] = ids
      object["selectedEventId"] = anchor.map { $0 as Any } ?? NSNull()
    }
  }

  /// The target as the chords lane shows it, not following.
  private func target(_ snapshot: Snapshot?, lineage: String? = nil) -> SwapTarget? {
    ChordSwap.target(snapshot: snapshot, lineage: lineage ?? self.lineage, openLane: .chords, following: false)
  }

  /// The release action replacing `press`'s target with its chord.
  private func replaced(_ press: SwapPress) -> CellReleaseAction {
    .replace(target: press.target!, root: press.root, type: press.type)
  }

  private func buttonUp(_ seconds: TimeInterval = 0.1) -> PressRelease {
    PressRelease(reason: .buttonUp, heldSeconds: seconds)
  }

  // MARK: - Target, menu and tip

  func testNoSelection() throws {
    let none = try snapshot(patch: select([], anchor: nil))
    XCTAssertNil(target(none))
    XCTAssertNil(target(nil), "no snapshot yet")
    XCTAssertEqual(ChordSwap.menuTitle(nil), "Replace selected chord")
    XCTAssertFalse(ChordSwap.menuEnabled(nil))
    XCTAssertNil(ChordSwap.tipLine(nil), "no tip line without a selection")
    XCTAssertEqual(ChordSwap.pressKind(modifiers: [.option], target: nil), .optionPreview(nil),
                   "an ⌥-press with nothing selected previews only: it never records")
  }

  func testOneSelection() throws {
    let one = try XCTUnwrap(target(try snapshot(patch: select([2], anchor: 2))))
    XCTAssertEqual(one, SwapTarget(eventId: 2, symbol: "Am", lineage: lineage))
    XCTAssertEqual(ChordSwap.menuTitle(one), "Replace Am")
    XCTAssertTrue(ChordSwap.menuEnabled(one))
    XCTAssertEqual(ChordSwap.tipLine(one), "⌥-click or right-click: replace Am")
    XCTAssertEqual(ChordSwap.pressKind(modifiers: [.option], target: one), .optionPreview(one))
    XCTAssertEqual(ChordSwap.pressKind(modifiers: [], target: one), .preview, "a press without ⌥ only previews")
  }

  func testSeveralSelectedActOnTheAnchor() throws {
    let several = try XCTUnwrap(target(try snapshot()))
    XCTAssertEqual(several.eventId, 3, "blocks 2 and 3 are selected; 3 is the anchor")
    XCTAssertEqual(ChordSwap.menuTitle(several), "Replace F")
    let other = try XCTUnwrap(target(try snapshot(patch: select([2, 3], anchor: 2))))
    XCTAssertEqual(other.eventId, 2, "the anchor, not the first or last selected block")
  }

  func testTheTitleAndTipSpellAccidentalsAsGlyphs() throws {
    let flat = try XCTUnwrap(target(try snapshot { object in
      var events = object["events"] as? [[String: Any]] ?? []
      for i in events.indices where events[i]["id"] as? Int == 3 { events[i]["symbol"] = "Bbm7" }
      object["events"] = events
    }))
    XCTAssertEqual(ChordSwap.menuTitle(flat), "Replace B♭m7")
    XCTAssertEqual(ChordSwap.tipLine(flat), "⌥-click or right-click: replace B♭m7")
  }

  func testNothingToReplaceOffTheChordsLaneOrWhileFollowing() throws {
    let shown = try snapshot("snapshot-tracks")
    XCTAssertNotNil(ChordSwap.target(snapshot: shown, lineage: lineage, openLane: .chords, following: false))
    XCTAssertNil(ChordSwap.target(snapshot: shown, lineage: lineage, openLane: .track(1), following: false),
                 "a track's roll is open: the palette is hidden")
    XCTAssertNil(ChordSwap.target(snapshot: shown, lineage: lineage, openLane: .chords, following: true),
                 "a follower's editor is hidden behind its panel")
  }

  func testAnAnchorTheStripLacksIsNoTarget() throws {
    XCTAssertNil(target(try snapshot(patch: select([], anchor: 99))))
  }

  // MARK: - Is the target still current (R3)

  func testTheTargetMustStayTheAnchorOfTheSameDocument() throws {
    let taken = try XCTUnwrap(target(try snapshot()))
    XCTAssertTrue(ChordSwap.isCurrent(taken, now: target(try snapshot())))
    let undone = try snapshot { object in   // an undo changed the anchor's chord; the block is the same
      var events = object["events"] as? [[String: Any]] ?? []
      for i in events.indices where events[i]["id"] as? Int == 3 { events[i]["symbol"] = "Dm" }
      object["events"] = events
    }
    XCTAssertTrue(ChordSwap.isCurrent(taken, now: target(undone)), "the same block, whatever its chord now")
    let removed = try snapshot { object in   // the anchor removed: the store promotes another selected block
      object["events"] = (object["events"] as? [[String: Any]] ?? []).filter { $0["id"] as? Int != 3 }
      object["selectedEventIds"] = [2]
      object["selectedEventId"] = 2
    }
    XCTAssertFalse(ChordSwap.isCurrent(taken, now: target(removed)), "anchor removed, another promoted")
    XCTAssertFalse(ChordSwap.isCurrent(taken, now: target(try snapshot(patch: select([2, 3], anchor: 2)))),
                   "the anchor moved to another selected block")
    XCTAssertFalse(ChordSwap.isCurrent(taken, now: target(try snapshot(patch: select([], anchor: nil)))), "deselected")
    XCTAssertFalse(ChordSwap.isCurrent(taken, now: target(try snapshot(), lineage: "doc-2")),
                   "a load: event 3 of another document")
    XCTAssertFalse(ChordSwap.isCurrent(taken, now: ChordSwap.target(snapshot: try snapshot(), lineage: lineage,
                                                                    openLane: .track(1), following: false)),
                   "the lane switched to a track")
  }

  // MARK: - Presses and releases (R2)

  /// The press an ⌥-down on `cell` makes while `target` is the anchor, as `ChordLabState.pressCell` keeps it.
  private func swapPress(_ cell: CellJSON, token: Int, target: SwapTarget) -> SwapPress {
    SwapPress(token: token, root: cell.root, type: cell.type, target: target)
  }

  func testAControlClickOpensTheMenuAndPressesNothing() throws {
    let anchor = try XCTUnwrap(target(try snapshot()))
    XCTAssertEqual(ChordSwap.pressKind(modifiers: [.control], target: anchor), .menu)
    XCTAssertEqual(ChordSwap.pressKind(modifiers: [.control, .option], target: anchor), .menu)
    XCTAssertEqual(ChordSwap.pressKind(modifiers: [.control], target: nil), .menu)
  }

  func testAClickReplacesOnItsOwnButtonUp() throws {
    let shown = try snapshot()
    let anchor = try XCTUnwrap(target(shown))
    let press = swapPress(shown.palette.cells[0], token: 7, target: anchor)
    XCTAssertEqual(ChordSwap.releaseAction(buttonUp(), press: press, heldToken: 7, now: target(shown)), replaced(press))
  }

  func testALongHoldStillReplaces() throws {
    let shown = try snapshot()
    let anchor = try XCTUnwrap(target(shown))
    let press = swapPress(shown.palette.cells[0], token: 7, target: anchor)
    XCTAssertEqual(ChordSwap.releaseAction(buttonUp(30), press: press, heldToken: 7, now: target(shown)),
                   replaced(press), "a 30 s hold is still a replace, not a recorded length")
  }

  func testADragWithOptionNeitherReplacesNorRecords() throws {
    let shown = try snapshot()
    let press = swapPress(shown.palette.cells[0], token: 7, target: try XCTUnwrap(target(shown)))
    XCTAssertEqual(ChordSwap.releaseAction(PressRelease(reason: .dragged), press: press, heldToken: 7,
                                           now: target(shown)), .nothing, "the drop appends by itself, once")
  }

  func testASupersededOrVanishedPressSendsNothing() throws {
    let shown = try snapshot()
    let press = swapPress(shown.palette.cells[0], token: 7, target: try XCTUnwrap(target(shown)))
    for reason in [PressRelease.Reason.superseded, .disappeared] {
      XCTAssertEqual(ChordSwap.releaseAction(PressRelease(reason: reason), press: press, heldToken: 7,
                                             now: target(shown)), .nothing, "\(reason)")
    }
  }

  /// ⌥ is read from the down event and carried with the press, so letting it go before the mouse-up changes nothing:
  /// the window's button, the press logic, the press kind and the release, end to end.
  func testOptionReleasedBeforeTheUpStillReplaces() throws {
    let shown = try snapshot()
    let anchor = try XCTUnwrap(target(shown))
    let frame = CGRect(x: 0, y: 0, width: 40, height: 40)
    let region = PressRegion(frame: frame, visible: frame, circular: false)
    var logic = PressLogic()
    let idle = MouseButton()
    var down = idle
    down.down(at: CGPoint(x: 20, y: 20), time: 1.0, modifiers: [.option])
    guard case .press(let modifiers)? = logic.update(from: idle, to: down, region: region).first else {
      return XCTFail("the down is a press")
    }
    let kind = ChordSwap.pressKind(modifiers: modifiers, target: anchor)
    XCTAssertEqual(kind, .optionPreview(anchor))
    var up = down
    up.up(time: 1.4)                                   // ⌥ was let go meanwhile: the up carries no keys at all
    guard case .release(let release)? = logic.update(from: down, to: up, region: region).last else {
      return XCTFail("the up releases")
    }
    let press = swapPress(shown.palette.cells[0], token: 3, target: anchor)
    XCTAssertEqual(ChordSwap.releaseAction(release, press: press, heldToken: 3, now: target(shown)), replaced(press))
  }

  func testTheAnchorRemovedBetweenPressAndReleaseSendsNothing() throws {
    let shown = try snapshot()
    let press = swapPress(shown.palette.cells[0], token: 7, target: try XCTUnwrap(target(shown)))
    let removed = try snapshot { object in
      object["events"] = (object["events"] as? [[String: Any]] ?? []).filter { $0["id"] as? Int != 3 }
      object["selectedEventIds"] = [2]
      object["selectedEventId"] = 2
    }
    XCTAssertEqual(ChordSwap.releaseAction(buttonUp(), press: press, heldToken: 7, now: target(removed)), .nothing,
                   "never the promoted block 2")
  }

  func testTheLaneSwitchedBetweenPressAndReleaseSendsNothing() throws {
    let shown = try snapshot("snapshot-tracks")
    let press = swapPress(shown.palette.cells[0], token: 7, target: try XCTUnwrap(target(shown)))
    let now = ChordSwap.target(snapshot: shown, lineage: lineage, openLane: .track(1), following: false)
    XCTAssertEqual(ChordSwap.releaseAction(buttonUp(), press: press, heldToken: 7, now: now), .nothing)
  }

  // MARK: - Record (R2)

  /// With Record on, a replace press never records, even when the cell is the anchor's own chord (the engine's
  /// replace is then a no-op); the next ordinary press records as before; an intent left from another hold (its press
  /// ended by Panic or a lost release) does not stop an ordinary press from recording.
  func testRecordNeverRecordsAnOptionPressAndTheNextOrdinaryPressRecords() throws {
    let shown = try snapshot()
    let anchor = try XCTUnwrap(target(shown))
    let same = try XCTUnwrap(shown.palette.cells.first { $0.root == 5 && $0.type == "maj" }, "F, the anchor's chord")
    let press = swapPress(same, token: 7, target: anchor)
    for release in [buttonUp(), buttonUp(2), PressRelease(reason: .dragged), PressRelease(reason: .superseded),
                    PressRelease(reason: .disappeared)] {
      XCTAssertNotEqual(ChordSwap.releaseAction(release, press: press, heldToken: 7, now: target(shown)), .record,
                        "\(release.reason)")
    }
    let gone = try snapshot(patch: select([], anchor: nil))
    XCTAssertEqual(ChordSwap.releaseAction(buttonUp(), press: press, heldToken: 7, now: target(gone)), .nothing,
                   "a replace press whose target is gone does not fall back to recording")
    XCTAssertEqual(ChordSwap.releaseAction(buttonUp(), press: nil, heldToken: 8, now: target(shown)), .record,
                   "the next ordinary press")
    XCTAssertEqual(ChordSwap.releaseAction(buttonUp(), press: press, heldToken: 8, now: target(shown)), .record,
                   "an intent of another hold is not this press's")
  }

  // MARK: - The chord sent (R4)

  /// The command names the anchor and the chord the cell showed when the press went down or the menu was built: a
  /// browsed-key palette cell, an applied cell and a Home cell each send their own root and type, and a palette slot
  /// whose id now holds another chord (the browse came home) does not change what was taken.
  func testTheCommandSendsTheCellsChordAsShown() throws {
    let browsing = try snapshot("snapshot-browsing-progression")
    let anchor = try XCTUnwrap(target(browsing))
    XCTAssertEqual(anchor.eventId, 3)
    let palette = try XCTUnwrap(browsing.palette.cells.first { $0.id == "0/0" })
    XCTAssertEqual(palette.symbol, "A5", "A Aeolian's first power chord")
    let applied = try XCTUnwrap(browsing.applied?.first)
    let home = try XCTUnwrap(browsing.homeRow.first)
    for cell in [palette, applied, home] {
      let press = swapPress(cell, token: 1, target: anchor)
      let command = ChordSwap.command(anchor, root: press.root, type: press.type)
      XCTAssertEqual(command["cmd"] as? String, "replaceChord")
      XCTAssertEqual(command["id"] as? Int, 3, cell.id)
      XCTAssertEqual(command["root"] as? Int, cell.root, cell.id)
      XCTAssertEqual(command["type"] as? String, cell.type, cell.id)
      XCTAssertEqual(command.count, 4, "cmd, id, root, type: the sender adds schema and lineage")
    }
    let homeKey = try snapshot("snapshot-home-progression")
    let sameSlot = try XCTUnwrap(homeKey.palette.cells.first { $0.id == "0/0" })
    XCTAssertNotEqual(sameSlot.root, palette.root, "slot 0/0 holds another chord at home")
    let press = swapPress(palette, token: 1, target: anchor)
    XCTAssertEqual(ChordSwap.releaseAction(buttonUp(), press: press, heldToken: 1, now: target(homeKey)),
                   replaced(press), "the browse coming home keeps the anchor")
    XCTAssertEqual(press.root, 9, "A, as taken at the down")
  }

  /// An anchor with a moved note (move a note design M7): the swap is the plain `replaceChord`, which puts the notes home;
  /// the cell previews its own notes; and the cell of the chord the anchor already has sends the same command as ever
  /// (the engine then changes nothing).
  func testAMovedAnchorChangesNothingInTheSwap() throws {
    let moved = try snapshot("snapshot-moved-notes")
    let anchor = try XCTUnwrap(target(moved))
    XCTAssertEqual(anchor.eventId, 5)
    let event = try XCTUnwrap(moved.events.first { $0.id == 5 })
    XCTAssertEqual(event.toneMoves, [0, -1, 0])
    XCTAssertEqual(event.voicing, [52, 60, 67])
    let f = try XCTUnwrap(moved.palette.cells.first { $0.root == 5 && $0.type == "maj" })
    let c = try XCTUnwrap(moved.palette.cells.first { $0.root == 0 && $0.type == "maj" }, "the anchor's own chord")
    XCTAssertEqual(f.voicing, [65, 69, 72], "F's own notes")
    XCTAssertEqual(c.voicing, [60, 64, 67], "C's own notes, not the moved 52 60 67")
    for (cell, root) in [(f, 5), (c, 0)] {
      let press = swapPress(cell, token: 1, target: anchor)
      XCTAssertEqual(ChordSwap.releaseAction(buttonUp(), press: press, heldToken: 1, now: target(moved)), replaced(press))
      XCTAssertEqual(ChordSwap.command(anchor, root: press.root, type: press.type) as NSDictionary,
                     ["cmd": "replaceChord", "id": 5, "root": root, "type": "maj"] as NSDictionary, cell.symbol)
    }
  }

  /// An ⌥-press made with nothing selected only previews (swap plan review finding 1b): its button-up neither replaces
  /// nor records, even if a chord is selected by then.
  func testAnOptionPressWithoutATargetNeverRecords() throws {
    let shown = try snapshot()
    let press = SwapPress(token: 4, root: 0, type: "maj", target: nil)
    for release in [buttonUp(), buttonUp(2), PressRelease(reason: .dragged), PressRelease(reason: .disappeared)] {
      XCTAssertEqual(ChordSwap.releaseAction(release, press: press, heldToken: 4, now: target(shown)), .nothing,
                     "\(release.reason)")
    }
  }

  // MARK: - The target at the down (review finding 1)

  /// A press's target is the one taken at its own down event, not the selection by the time SwiftUI delivers the
  /// press: a later change of anchor, or a cleared selection, does not move it; a down that was not taken (its serial
  /// is not the one stored) has none; a start without a serial (a direct call) reads the current target.
  func testThePressTakesTheTargetOfItsOwnDown() throws {
    let shown = try snapshot()
    let cells = ChordSwap.shownChords(shown)
    let atDown = try XCTUnwrap(target(shown))
    let later = try XCTUnwrap(target(try snapshot(patch: select([2], anchor: 2))))
    let taken = SwapDown(serial: 5, target: atDown, shown: cells)
    func down(_ serial: Int?, _ taken: SwapDown?, now: SwapTarget?) -> SwapTarget? {
      ChordSwap.downTarget(PressStart(modifiers: [.option], serial: serial), taken: taken, now: now, shownNow: cells)
    }
    XCTAssertEqual(down(5, taken, now: later), atDown, "the selection moved to block 2 after the down: still block 3")
    XCTAssertEqual(down(5, taken, now: nil), atDown,
                   "a load cleared the selection after the down: the down's target, which the release then checks")
    XCTAssertNil(down(6, taken, now: later), "another down than the one taken: no target")
    XCTAssertNil(down(5, nil, now: later), "nothing taken: no target")
    XCTAssertEqual(down(nil, taken, now: later), later, "no serial: the target now")
    XCTAssertNil(down(7, SwapDown(serial: 7, target: nil, shown: cells), now: later),
                 "nothing was selected at the down: a chord selected since is not replaced")
    // The down's target moved before the release: the release sends nothing (R3).
    let press = SwapPress(token: 1, root: 0, type: "maj", target: atDown)
    XCTAssertEqual(ChordSwap.releaseAction(buttonUp(), press: press, heldToken: 1, now: later), .nothing)
  }

  /// The cells' chords are stamped at the down (review round 2, finding 1): a cell keeps its id when the browsed key
  /// changes, so a press SwiftUI delivers after the change would carry another chord (slot 0/0 is A5 browsing A Aeolian,
  /// C5 at home). Any cell's chord changed between the down and the press: no target, the press only previews.
  func testAKeyChangeBetweenTheDownAndThePressDropsTheTarget() throws {
    let browsing = try snapshot("snapshot-browsing-progression")
    let home = try snapshot("snapshot-home-progression")
    XCTAssertEqual(browsing.palette.cells.first { $0.id == "0/0" }?.symbol, "A5")
    XCTAssertEqual(home.palette.cells.first { $0.id == "0/0" }?.symbol, "C5")
    let anchor = try XCTUnwrap(target(browsing))
    let taken = SwapDown(serial: 1, target: anchor, shown: ChordSwap.shownChords(browsing))
    let start = PressStart(modifiers: [.option], serial: 1)
    XCTAssertEqual(ChordSwap.downTarget(start, taken: taken, now: target(home), shownNow: ChordSwap.shownChords(browsing)),
                   anchor, "nothing changed: the down's target")
    XCTAssertNil(ChordSwap.downTarget(start, taken: taken, now: target(home), shownNow: ChordSwap.shownChords(home)),
                 "the browse came home before the press arrived: no replace with a chord not clicked")
    XCTAssertEqual(ChordSwap.pressKind(modifiers: start.modifiers, target: nil), .optionPreview(nil),
                   "the press then previews only, never records")
    let homeCell = try snapshot("snapshot-browsing-progression") { object in   // only the Home row's first cell changes
      var row = object["homeTriads"] as? [[String: Any]] ?? []
      row[0]["root"] = 2
      row[0]["type"] = "min"
      object["homeTriads"] = row
    }
    XCTAssertNil(ChordSwap.downTarget(start, taken: taken, now: anchor, shownNow: ChordSwap.shownChords(homeCell)),
                 "one Home cell changed: no target")
    XCTAssertEqual(ChordSwap.shownChords(nil), [])
    XCTAssertTrue(ChordSwap.shownChords(browsing).contains(ShownChord(id: "home-0", root: 0, type: "maj")))
    XCTAssertTrue(ChordSwap.shownChords(browsing).contains { $0.id.hasPrefix("applied-") })
  }
}
