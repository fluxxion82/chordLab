import XCTest
@testable import ChordLabUICore

/// The press decisions of a palette cell (UI/Core/PressLogic.swift): when a press starts and ends, why it ended,
/// and how long a press released by its own button was held (strip editing design D9).
final class PressLogicTests: XCTestCase {
  private let frame = CGRect(x: 100, y: 100, width: 40, height: 40)
  private var region: PressRegion { PressRegion(frame: frame, visible: frame, circular: false) }
  private let inside = CGPoint(x: 120, y: 120)
  private let outside = CGPoint(x: 10, y: 10)

  private func released(_ reason: PressRelease.Reason, after seconds: TimeInterval = 0) -> PressLogic.Event {
    .release(PressRelease(reason: reason, heldSeconds: seconds))
  }

  func testPressInsideThenReleaseOnUpWithTheHeldTime() {
    var logic = PressLogic()
    var before = MouseButton()
    var after = before
    after.down(at: inside, time: 1.0)
    XCTAssertEqual(logic.update(from: before, to: after, region: region), [.press([])])
    XCTAssertTrue(logic.pressed)
    before = after
    after.up(time: 1.8)
    XCTAssertEqual(logic.update(from: before, to: after, region: region), [released(.buttonUp, after: 0.8)])
    XCTAssertFalse(logic.pressed)
    before = after
    XCTAssertEqual(logic.update(from: before, to: after, region: region), [], "nothing changed, nothing owed")
  }

  func testPressOutsideIsNotOurs() {
    var logic = PressLogic()
    let before = MouseButton()
    var after = before
    after.down(at: outside)
    XCTAssertEqual(logic.update(from: before, to: after, region: region), [])
    var up = after
    up.up()
    XCTAssertEqual(logic.update(from: after, to: up, region: region), [], "an up of a press that was never ours")
  }

  func testOnlyTheCellUnderTheDownPresses() {
    var left = PressLogic()
    var right = PressLogic()
    let before = MouseButton()
    var after = before
    after.down(at: inside)
    XCTAssertEqual(left.update(from: before, to: after, region: region), [.press([])])
    XCTAssertEqual(right.update(from: before, to: after, region: PressRegion(frame: frame.offsetBy(dx: 40, dy: 0), visible: frame.offsetBy(dx: 40, dy: 0), circular: false)), [])
  }

  func testDownAndUpInOneUpdateStillPressAndReleaseWithTheRealHeldTime() {
    var logic = PressLogic()
    let before = MouseButton()
    var after = before
    after.down(at: inside, time: 1.0)
    after.up(time: 1.8)                                             // coalesced: the button is already back up
    XCTAssertEqual(logic.update(from: before, to: after, region: region), [.press([]), released(.buttonUp, after: 0.8)])
    XCTAssertFalse(logic.pressed)
  }

  func testSeparateAndCoalescedDeliveryGiveTheSameRelease() {
    let start = MouseButton()
    var down = start
    down.down(at: inside, time: 2.0)
    var up = down
    up.up(time: 2.5)
    var separate = PressLogic()
    let first = separate.update(from: start, to: down, region: region) + separate.update(from: down, to: up, region: region)
    var coalesced = PressLogic()
    XCTAssertEqual(first, [.press([]), released(.buttonUp, after: 0.5)])
    XCTAssertEqual(coalesced.update(from: start, to: up, region: region), first)
  }

  func testDragReleasesWhileTheButtonIsStillDown() {
    var logic = PressLogic()
    var before = MouseButton()
    var after = before
    after.down(at: inside)
    XCTAssertEqual(logic.update(from: before, to: after, region: region), [.press([])])
    before = after
    after.dragged(to: CGPoint(x: inside.x + 1, y: inside.y))
    XCTAssertEqual(logic.update(from: before, to: after, region: region), [], "a wobble is still a hold")
    before = after
    after.dragged(to: CGPoint(x: inside.x + 10, y: inside.y))
    XCTAssertEqual(logic.update(from: before, to: after, region: region), [released(.dragged)])
    XCTAssertTrue(after.isDown)
    before = after
    after.up()
    XCTAssertEqual(logic.update(from: before, to: after, region: region), [], "released once, at the drag")
  }

  func testADragAndItsUpInOneUpdateReleaseOnceAsADrag() {
    var logic = PressLogic()
    var before = MouseButton()
    var after = before
    after.down(at: inside, time: 1.0)
    XCTAssertEqual(logic.update(from: before, to: after, region: region), [.press([])])
    before = after
    after.dragged(to: CGPoint(x: inside.x + 20, y: inside.y))
    after.up(time: 1.8)                                             // coalesced: the drop's up came with the drag
    XCTAssertEqual(logic.update(from: before, to: after, region: region), [released(.dragged)], "a drag, never a click")
    before = after
    XCTAssertEqual(logic.update(from: before, to: after, region: region), [], "released once")
  }

  func testADownItsDragAndItsUpInOneUpdateAreAPressAndADrag() {
    var logic = PressLogic()
    let before = MouseButton()
    var after = before
    after.down(at: inside, time: 1.0)
    after.dragged(to: CGPoint(x: inside.x + 20, y: inside.y))
    after.up(time: 1.8)
    XCTAssertEqual(logic.update(from: before, to: after, region: region), [.press([]), released(.dragged)])
  }

  func testAnEarlierPressesDragNeverReleasesANewPress() {
    var logic = PressLogic()
    var before = MouseButton()
    var after = before
    after.down(at: inside)
    XCTAssertEqual(logic.update(from: before, to: after, region: region), [.press([])])
    before = after
    after.dragged(to: CGPoint(x: inside.x + 20, y: inside.y))      // one update holds: the drag, its up, and
    after.up()                                                      // a new down in this cell that has not moved
    after.down(at: inside)
    XCTAssertEqual(logic.update(from: before, to: after, region: region), [released(.superseded), .press([])])
    XCTAssertTrue(logic.pressed)
    XCTAssertTrue(after.isDown)
    before = after
    XCTAssertEqual(logic.update(from: before, to: after, region: region), [])
  }

  func testAHiddenCellTakesNoPress() {
    var logic = PressLogic()
    let before = MouseButton()
    var after = before
    after.down(at: inside)
    let hidden = PressRegion(frame: frame, visible: .zero, circular: false)       // scrolled out of the viewport
    XCTAssertEqual(logic.update(from: before, to: after, region: hidden), [])
    let half = PressRegion(frame: frame, visible: CGRect(x: 100, y: 100, width: 40, height: 10), circular: false)
    XCTAssertEqual(logic.update(from: before, to: after, region: half), [], "the down is in the clipped part")
    let shown = PressRegion(frame: frame, visible: CGRect(x: 100, y: 100, width: 40, height: 25), circular: false)
    XCTAssertEqual(logic.update(from: before, to: after, region: shown), [.press([])])
  }

  func testAMissedUpDoesNotBlockTheNextPress() {
    var logic = PressLogic()
    var before = MouseButton()
    var after = before
    after.down(at: inside)
    XCTAssertEqual(logic.update(from: before, to: after, region: region), [.press([])])
    before = after
    after.down(at: inside)                                          // the up went to a drag session; a new press
    XCTAssertEqual(logic.update(from: before, to: after, region: region), [released(.superseded), .press([])])
    XCTAssertTrue(logic.pressed)
  }

  func testAMissedUpThenAPressElsewhereReleases() {
    var logic = PressLogic()
    var before = MouseButton()
    var after = before
    after.down(at: inside)
    _ = logic.update(from: before, to: after, region: region)
    before = after
    after.down(at: outside)
    XCTAssertEqual(logic.update(from: before, to: after, region: region), [released(.superseded)])
    XCTAssertFalse(logic.pressed)
  }

  func testDisappearReleasesAHeldPressOnly() {
    var logic = PressLogic()
    XCTAssertEqual(logic.disappear(), [])
    let before = MouseButton()
    var after = before
    after.down(at: inside)
    _ = logic.update(from: before, to: after, region: region)
    XCTAssertEqual(logic.disappear(), [released(.disappeared)])
    XCTAssertEqual(logic.disappear(), [], "never twice")
  }

  /// A press reports the keys its own down went with (swap plan R2), also when the down and its up arrive in one
  /// update, and each press its own.
  func testAPressCarriesItsDownsModifiers() {
    var logic = PressLogic()
    let start = MouseButton()
    var clicked = start
    clicked.down(at: inside, time: 1.0, modifiers: [.option])
    clicked.up(time: 1.5)
    XCTAssertEqual(logic.update(from: start, to: clicked, region: region),
                   [.press([.option]), released(.buttonUp, after: 0.5)], "coalesced: still an ⌥-press")
    var plain = clicked
    plain.down(at: inside, time: 2.0)
    XCTAssertEqual(logic.update(from: clicked, to: plain, region: region), [.press([])], "the next press is plain")
    var held = plain
    held.up(time: 2.5)
    var optionAgain = held
    optionAgain.down(at: inside, time: 3.0, modifiers: [.option])
    _ = logic.update(from: plain, to: held, region: region)
    XCTAssertEqual(logic.update(from: held, to: optionAgain, region: region), [.press([.option])])
  }

  /// A cancelled press (the window resigned key mid-press) is released as `.disappeared`, never as a button-up, and an
  /// up delivered after it releases nothing (swap plan review finding 2).
  func testACancelledPressIsReleasedOnceAndALateUpDoesNothing() {
    var logic = PressLogic()
    let start = MouseButton()
    var down = start
    down.down(at: inside, time: 1.0, modifiers: [.option])
    XCTAssertEqual(logic.update(from: start, to: down, region: region), [.press([.option])])
    var cancelled = down
    cancelled.cancel()
    XCTAssertEqual(logic.update(from: down, to: cancelled, region: region), [released(.disappeared)])
    var late = cancelled
    late.up(time: 2.0)
    XCTAssertEqual(logic.update(from: cancelled, to: late, region: region), [])
    var coalesced = start
    coalesced.down(at: inside, time: 1.0)
    coalesced.cancel()
    var other = PressLogic()
    XCTAssertEqual(other.update(from: start, to: coalesced, region: region), [.press([]), released(.disappeared)],
                   "a down and its cancel in one update: a press, then a cancel, never a click")
  }

  /// Two presses on the same view, the first's up missed: the first is released as superseded when the second goes
  /// down, and the first's up delivered late releases nothing (review round 2, finding 2); the second's own up does.
  func testALateUpOfAnEarlierPressDoesNotReleaseTheNewerOne() {
    var logic = PressLogic()
    let start = MouseButton()
    var first = start
    first.down(at: inside, time: 1.0, modifiers: [.option])
    XCTAssertEqual(logic.update(from: start, to: first, region: region), [.press([.option])])
    var second = first
    second.down(at: inside, time: 2.0)
    XCTAssertEqual(logic.update(from: first, to: second, region: region), [released(.superseded), .press([])])
    var late = second
    late.up(time: 1.5)
    XCTAssertEqual(logic.update(from: second, to: late, region: region), [], "the stale up releases nothing")
    var own = late
    own.up(time: 2.5)
    XCTAssertEqual(logic.update(from: late, to: own, region: region), [released(.buttonUp, after: 0.5)])
  }
}

