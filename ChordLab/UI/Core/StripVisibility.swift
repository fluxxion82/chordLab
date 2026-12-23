import CoreGraphics

/// Whether a block can be seen in the strip (keep a note plan D23): a hint opens Try another chord on a chord that may
/// be scrolled away, and the list may only come up on a block in view.
///
/// Depends on nothing but CoreGraphics; unit-tested by the `ChordLabUICore` package
/// (Tests/ChordLabUICoreTests/StripVisibilityTests.swift).
enum StripVisibility {
  /// Rounding a frame may be over an edge by.
  private static let tolerance: CGFloat = 0.5

  /// Whether `block`, a frame in the strip's own space (0 at the viewport's left edge), shows in `viewport`: all of its
  /// width inside, to within half a point; a block wider than the viewport by its leading edge inside. No frame, and
  /// no viewport laid out, show nothing.
  static func shows(block: CGRect?, viewport: CGSize?) -> Bool {
    guard let block, let viewport, viewport.width > 0, block.minX >= -tolerance else { return false }
    return block.width > viewport.width ? block.minX < viewport.width : block.maxX <= viewport.width + tolerance
  }
}

/// Where the strip's blocks are now (keep a note plan D23): the viewport's size and each block's frame in the strip's
/// space, by event id. The strip writes them as layout and scrolling move them, and takes a removed block out; the state
/// reads them once, in the turn that presents. Nothing is published, so scrolling redraws nothing. A block scrolled away
/// still has a true frame (the blocks are in a plain `HStack`); only a removed one has none.
final class StripFrames {
  var viewport: CGSize?
  var frames: [Int: CGRect] = [:]

  /// Whether event `eventId`'s block shows now.
  func shows(eventId: Int) -> Bool {
    StripVisibility.shows(block: frames[eventId], viewport: viewport)
  }

  /// The strip left the window: no viewport and no block.
  func empty() {
    viewport = nil
    frames = [:]
  }
}
