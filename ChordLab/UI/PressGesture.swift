import SwiftUI

/// Press/release semantics for a view (SwiftUI's Button only reports taps): `onPress` when the left
/// mouse button goes down inside the view, with the modifier keys that down went with (`PressModifiers`, swap plan R2), `onRelease` when it comes up, when the press turns into a drag
/// (the native drag session of a `.draggable` view takes over from there), and on disappearance (the `PressRelease` says which). The
/// button comes from the window's own events (`MouseButton`, published by `TipHost` through the
/// environment) and the decisions are `PressLogic`'s, which owns a press by where the down fell against
/// this view's `PressRegion` (its frame in the root's space, cut to the enclosing scroll view's viewport
/// so a scrolled-out view never claims a click, and the inscribed circle when `circular`) and reconciles
/// each change from the whole value (a down and its up delivered in one update still press and release;
/// a press whose up was missed does not block the next). No gesture: a zero-distance `DragGesture` here,
/// even a simultaneous one, stopped `.draggable` on the same view from ever starting a drag. A release
/// the window never reports (the mouse-up went to a drag session, the window resigned mid-press) is
/// caught by `ChordLabState`'s keep-alive, which releases a held cell once no button is down.
///
/// `onPress` is given how the press began (`PressStart`: the down's keys and its serial, the window's press count) and
/// returns the press's token, nil when it started nothing; `onRelease` is called only for a press that returned one,
/// with that token (swap plan review finding 3: the release names its own press, so a stale release of an earlier
/// press on the same view never ends a newer one). A press is always the window's latest down (`PressLogic`), so its
/// serial is `MouseButton.presses` of the update that reports it.
struct PressAction: ViewModifier {
  let onPress: (PressStart) -> Int?
  let onRelease: (PressRelease, Int) -> Void
  let circular: Bool
  @Environment(\.mouseButton) private var button
  @State private var logic = PressLogic()
  @State private var region = PressRegion.nowhere
  /// The token of the press in progress, as `onPress` returned it.
  @State private var token: Int?

  func body(content: Content) -> some View {
    content
      .onGeometryChange(for: PressRegion.self) { proxy in
        let frame = proxy.frame(in: .named(MouseButton.coordinateSpace))
        let local = CGRect(origin: .zero, size: proxy.size)
        let shown = local.intersection(proxy.bounds(of: .scrollView) ?? local)
        let visible = shown.isNull ? CGRect.zero : shown.offsetBy(dx: frame.minX, dy: frame.minY)
        return PressRegion(frame: frame, visible: visible, circular: circular)
      } action: { region = $0 }
      .onChange(of: button) { old, new in
        apply(logic.update(from: old, to: new, region: region), serial: new.presses)
      }
      .onDisappear { apply(logic.disappear(), serial: nil) }
  }

  /// Runs `events` in order; the token is kept in a local while they run, so a press and its release delivered in one
  /// update pair up whatever SwiftUI does with the state write in between.
  private func apply(_ events: [PressLogic.Event], serial: Int?) {
    var current = token
    for event in events {
      switch event {
      case .press(let modifiers):
        current = onPress(PressStart(modifiers: modifiers, serial: serial))
      case .release(let release):
        if let held = current { onRelease(release, held) }
        current = nil
      }
    }
    if current != token { token = current }
  }
}

extension View {
  /// `circular`: the view's hit shape is the circle inscribed in its frame (a palette cell), not the frame.
  /// `onPress` is given how the press began and returns its token (nil: nothing started); `onRelease` is told why the
  /// press ended and, for a button-up, how long it was held (`PressRelease`), with the token.
  func pressAction(circular: Bool = false, onPress: @escaping (PressStart) -> Int?,
                   onRelease: @escaping (PressRelease, Int) -> Void) -> some View {
    modifier(PressAction(onPress: onPress, onRelease: onRelease, circular: circular))
  }
}
