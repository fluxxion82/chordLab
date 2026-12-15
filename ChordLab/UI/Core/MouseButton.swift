import CoreGraphics
import Foundation

/// The left mouse button as the editor's window sees it, kept by the root from the window's own mouse
/// events and read by the views that act on a press: a palette cell (`PressAction`, through `PressLogic`)
/// and a hover tip (`HoverTip`). It replaces a zero-distance `DragGesture` on those views: such a gesture,
/// even a simultaneous one, keeps `.draggable` on the same view from ever starting a drag session (a
/// palette cell could not be dragged at all, in Live and in the standalone), while a press read from the
/// window's events leaves the drag alone.
///
/// `presses` counts the downs, so a view comparing two values sees a new press even when the button is
/// already back up (SwiftUI may deliver a down and its up in one update); `pressDragged` says whether the
/// latest press travelled past `dragThreshold` (per press, never carried into the next one); `isDown` is
/// the button itself and `pressLocation` where the latest press began, in `coordinateSpace`, so a view
/// can tell whether the press is its own. A down with the button already down (its up was missed)
/// counts as a new press. `pressTime` and `releaseTime` are the latest press's down and up in the events' own
/// clock (`NSEvent.timestamp`), so a press's duration (`heldSeconds`) does not depend on when, or in how many
/// updates, SwiftUI delivers the change (strip editing design D9: Record). `pressModifiers` are the keys held at the
/// latest press's down, read from that down event's own flags (swap plan R2): SwiftUI may deliver the change after the
/// button (and the key) are back up, so a flag read later could belong to another moment. `pressCancelled` says the
/// latest press was cancelled (`cancel()`: the window resigned key or the application resigned active mid-press), so a
/// view ends it without a button-up and an up that arrives later belongs to no press.
public struct MouseButton: Equatable {
  /// The name of the coordinate space `pressLocation` is in: the editor root's, which `TipHost` names
  /// and the root's event monitor reports in. A view reads its own frame `in: .named(coordinateSpace)`.
  public static let coordinateSpace = "ChordLab.editorRoot"
  /// Points of travel from the down that make a press a drag, an application threshold: the preview of a
  /// pressed cell ends here, before or as the native drag session (which has its own threshold) begins.
  public static let dragThreshold: CGFloat = 3

  public private(set) var isDown = false
  public private(set) var presses = 0
  public private(set) var pressDragged = false
  public private(set) var pressLocation: CGPoint?
  /// When the latest press went down and when its button came up, in the events' clock (`NSEvent.timestamp`,
  /// seconds since boot); `releaseTime` is nil while that press is held (and before any up).
  public private(set) var pressTime: TimeInterval = 0
  public private(set) var releaseTime: TimeInterval?
  /// The modifier keys held when the latest press went down (per press, never carried into the next one).
  public private(set) var pressModifiers: PressModifiers = []
  /// Whether the latest press was cancelled before its up (per press, never carried into the next one).
  public private(set) var pressCancelled = false

  /// The latest press's down-to-up time; nil while it is held, or before any press.
  public var heldSeconds: TimeInterval? { releaseTime.map { max(0, $0 - pressTime) } }
  /// Where the current press began, until it has travelled past the threshold.
  private var origin: CGPoint?

  public init() {}

  public mutating func down(at point: CGPoint, time: TimeInterval = 0, modifiers: PressModifiers = []) {
    isDown = true
    presses += 1
    pressDragged = false
    pressLocation = point
    origin = point
    pressTime = time
    releaseTime = nil
    pressModifiers = modifiers
    pressCancelled = false
  }

  public mutating func dragged(to point: CGPoint) {
    guard isDown, let origin else { return }
    let dx = point.x - origin.x
    let dy = point.y - origin.y
    if dx * dx + dy * dy > Self.dragThreshold * Self.dragThreshold {
      pressDragged = true
      self.origin = nil
    }
  }

  /// The press in progress ends without its up (swap plan review: focus loss): the button reads up, the press is marked
  /// cancelled, and its later up records nothing. Nothing when no press is in progress.
  public mutating func cancel() {
    guard isDown else { return }
    isDown = false
    pressCancelled = true
    origin = nil
  }

  /// The button came up at `time`. An up older than the latest down (`time < pressTime`) is a stale event of an earlier
  /// press delivered after a newer down (swap plan review round 2, finding 2): it ends nothing, so it can never be read
  /// as the newer press's button-up.
  public mutating func up(time: TimeInterval = 0) {
    guard isDown else {   // an up with no down records nothing
      origin = nil
      return
    }
    guard time >= pressTime else { return }
    releaseTime = time
    isDown = false
    origin = nil
  }
}

/// How a press began, as a pressable view hands it on (`PressAction.onPress`): the keys its down went with and its
/// `serial`, the window's press count (`MouseButton.presses`) at that down, which names the down so the state can find
/// what it took at that very event (`ChordLabState.noteMouseDown`, swap plan review finding 1). `serial` nil: no window
/// down to look up (a direct call), the state reads its current values.
public struct PressStart: Equatable {
  public let modifiers: PressModifiers
  public let serial: Int?

  public init(modifiers: PressModifiers = [], serial: Int? = nil) {
    self.modifiers = modifiers
    self.serial = serial
  }
}

/// The modifier keys a press went down with (`MouseButton.pressModifiers`), only those a pressable view acts on: ⌥
/// makes a palette or home-row press a replace of the selected chord (swap plan R2), and ⌃ makes a left-button down a
/// secondary click, which opens the cell's menu rather than pressing it (`ChordSwap.pressKind`).
public struct PressModifiers: OptionSet, Equatable {
  public let rawValue: Int
  public init(rawValue: Int) { self.rawValue = rawValue }

  public static let option = PressModifiers(rawValue: 1 << 0)
  public static let control = PressModifiers(rawValue: 1 << 1)
}
