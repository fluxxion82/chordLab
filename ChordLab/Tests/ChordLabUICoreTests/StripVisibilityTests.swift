import CoreGraphics
import XCTest
@testable import ChordLabUICore

/// Whether a block can be seen in the strip, and the frames that says it from (UI/Core/StripVisibility.swift; keep a
/// note plan D23).
final class StripVisibilityTests: XCTestCase {
  private let viewport = CGSize(width: 400, height: 90)

  private func shows(_ x: CGFloat, _ width: CGFloat) -> Bool {
    StripVisibility.shows(block: CGRect(x: x, y: 20, width: width, height: 64), viewport: viewport)
  }

  func testABlockInsideTheViewportShows() {
    XCTAssertTrue(shows(100, 96))
    XCTAssertTrue(shows(0, 96), "touching the left edge")
    XCTAssertTrue(shows(304, 96), "touching the right edge")
    XCTAssertTrue(shows(0, 400), "exactly as wide")
    XCTAssertTrue(shows(-0.5, 96), "half a point over the left edge is rounding")
    XCTAssertTrue(shows(304.5, 96), "half a point over the right edge is rounding")
  }

  func testACutOffBlockDoesNotShow() {
    XCTAssertFalse(shows(-0.75, 96), "cut at the left")
    XCTAssertFalse(shows(304.75, 96), "cut at the right")
    XCTAssertFalse(shows(-96, 96), "past the left edge")
    XCTAssertFalse(shows(400, 96), "past the right edge")
  }

  func testAWiderBlockShowsWithItsLeadingEdgeInside() {
    XCTAssertTrue(shows(0, 1536))
    XCTAssertTrue(shows(-0.5, 1536))
    XCTAssertTrue(shows(120, 1536))
    XCTAssertFalse(shows(-300, 1536), "its middle fills the strip, its start is out of sight")
    XCTAssertFalse(shows(400, 1536), "right of the strip")
  }

  func testWithoutAFrameOrAViewportNothingShows() {
    XCTAssertFalse(StripVisibility.shows(block: nil, viewport: viewport))
    XCTAssertFalse(StripVisibility.shows(block: CGRect(x: 0, y: 0, width: 96, height: 64), viewport: nil))
    XCTAssertFalse(StripVisibility.shows(block: CGRect(x: 0, y: 0, width: 96, height: 64), viewport: .zero),
                   "a strip not laid out yet")
  }

  func testTheFramesForgetWhatLeft() {
    let strip = StripFrames()
    strip.viewport = viewport
    strip.frames[2] = CGRect(x: 0, y: 20, width: 96, height: 64)
    strip.frames[3] = CGRect(x: 96, y: 20, width: 96, height: 64)
    XCTAssertTrue(strip.shows(eventId: 2))
    XCTAssertFalse(strip.shows(eventId: 9), "a block that never was")
    strip.frames[2] = nil
    XCTAssertFalse(strip.shows(eventId: 2), "a removed block")
    XCTAssertTrue(strip.shows(eventId: 3))
    strip.empty()
    XCTAssertTrue(strip.frames.isEmpty)
    XCTAssertNil(strip.viewport)
    XCTAssertFalse(strip.shows(eventId: 3), "the strip is gone")
  }
}
