import AppKit
import SwiftUI

/// The fit list (fit design F10), the popover the roll toolbar's Fit button opens: a header with the title
/// (`FitModel.title`), ◀ the target's place among the chords with notes ▶ (`FitModel.position`, a step each way with
/// `ChordLabState.stepFit`, disabled at either end) and the count line (`FitModel.countLine`), then one row per
/// candidate of the snapshot's `fit` (`FitRowView`), or "No notes over this chord" when the list has none.
///
/// Everything shown comes from `state.snapshot?.fit`, so the rows follow a replace, an undo or a step as the engine
/// answers; the view keeps no state of its own. Its width is fixed at `width` (never `maxWidth` alone: Live has
/// collapsed such text to one line in a window opened straight into a view). Escape closes it (`closeFit`); a click
/// outside closes it through the presenter's binding (`RollToolbar`).
///
/// Rows take their own mouse handling (F11, `FitRowMouseView`): a popover is a window of its own, which the editor's
/// press tracking (`pressAction`) does not see.
struct FitPopoverView: View {
  @EnvironmentObject var state: ChordLabState
  @AppStorage(LabelMode.storageKey) private var labelMode = LabelMode.defaultMode

  /// The content's fixed width (fit design F10).
  static let width: CGFloat = 400
  /// The text shown in place of the rows when no note counts over the target (F10, F12); the count line is nil then.
  static let emptyText = "No notes over this chord"

  var body: some View {
    VStack(alignment: .leading, spacing: 8) {
      if let snapshot = state.snapshot, let fit = snapshot.fit {
        header(fit, in: snapshot)
        Divider()
        if fit.rows.isEmpty {
          Text(Self.emptyText)
            .font(.callout).foregroundStyle(.secondary)
            .frame(maxWidth: .infinity, alignment: .leading)
            .probeFrame("fit.empty")
        } else {
          let lineage = state.clipboardToken
          VStack(alignment: .leading, spacing: 2) {
            ForEach(Array(fit.rows.enumerated()), id: \.element.id) { index, row in
              FitRowView(row: row, labelMode: labelMode,
                         isPressed: state.heldCellId == FitModel.press(row: row, in: fit, lineage: lineage).previewId)
                .overlay(FitRowMouseView(row: row, state: state).accessibilityHidden(true))
                .probeFrame("fit.row.\(index)")
            }
          }
        }
      }
    }
    .padding(12)
    .frame(width: Self.width, alignment: .leading)
    .onExitCommand { state.closeFit() }
    .accessibilityElement(children: .contain)
    .accessibilityLabel("Fit chords")
  }

  /// The title with ◀ position ▶ beside it, and the count line under them when a note counts.
  private func header(_ fit: FitJSON, in snapshot: Snapshot) -> some View {
    VStack(alignment: .leading, spacing: 2) {
      HStack(alignment: .firstTextBaseline, spacing: 8) {
        Text(FitModel.title(fit, in: snapshot))
          .font(.headline)
          .lineLimit(2)
          .fixedSize(horizontal: false, vertical: true)
          .frame(maxWidth: .infinity, alignment: .leading)
        HStack(spacing: 2) {
          stepButton("chevron.left", label: "Previous chord", delta: -1, fit: fit)
          Text(FitModel.position(fit))
            .font(.callout.monospacedDigit())
            .fixedSize()
          stepButton("chevron.right", label: "Next chord", delta: 1, fit: fit)
        }
        .fixedSize()
      }
      .probeFrame("fit.header")
      if let count = FitModel.countLine(fit) {
        Text(count)
          .font(.callout).foregroundStyle(.secondary)
          .probeFrame("fit.count")
      }
    }
  }

  /// ◀ or ▶: one step along the chords with notes (fit design F1), disabled past either end (`FitModel.step`).
  private func stepButton(_ symbol: String, label: String, delta: Int, fit: FitJSON) -> some View {
    Button { state.stepFit(by: delta) } label: {
      Image(systemName: symbol)
        .font(.system(size: 11, weight: .semibold))
        .frame(width: 18, height: 18)
        .contentShape(Rectangle())
    }
    .buttonStyle(.borderless)
    .disabled(FitModel.step(fit, by: delta) == nil)
    .help(delta < 0 ? "The previous chord with notes" : "The next chord with notes")
    .accessibilityLabel(label)
  }
}

/// One row of the fit list (fit design F10): the five-step meter (`FitModel.meterSteps`), the symbol and the numeral
/// as a palette cell shows them under the names / numerals setting, the function dot with its code, then the marks
/// ("now", "from these notes") and the engine's reasons (`FitModel.display`) joined by " · ", two lines at most. The
/// row of the held press draws pressed. It takes no events: `FitRowMouseView` lies over it.
struct FitRowView: View {
  let row: FitRowJSON
  let labelMode: LabelMode
  var isPressed = false

  /// The meter's steps and their size.
  static let meterSteps = 5
  static let meterBarWidth: CGFloat = 3
  static let meterBarHeight: CGFloat = 10
  /// The symbol's and the numeral's columns, so the rows line up.
  static let symbolWidth: CGFloat = 54
  static let numeralWidth: CGFloat = 62
  static let functionWidth: CGFloat = 30

  /// The marks and the reasons as one line of text (F10): "now", "from these notes", then each reason, each through
  /// `FitModel.display`, joined by " · ".
  static func detail(_ row: FitRowJSON) -> String {
    var parts: [String] = []
    if row.now { parts.append("now") }
    if row.fromNotes { parts.append("from these notes") }
    parts += row.reasonTexts
    return parts.map(FitModel.display).joined(separator: " · ")
  }

  var body: some View {
    HStack(alignment: .center, spacing: 8) {
      meter
      if labelMode != .numerals {
        Text(ChordSymbol.glyphs(row.symbol))
          .font(.system(size: 13, weight: .medium))
          .lineLimit(1).minimumScaleFactor(0.7)
          .frame(width: Self.symbolWidth, alignment: .leading)
      }
      if labelMode != .names {
        // The function goes in its own column with the dot, so the numeral line leaves it out ("IV", not "IV · PD").
        Text(PaletteCellView.numeralLabel(roman: row.roman, function: nil, labelMode: labelMode))
          .font(.system(size: 11)).opacity(0.85)
          .lineLimit(1).minimumScaleFactor(0.7)
          .frame(width: Self.numeralWidth, alignment: .leading)
      }
      HStack(spacing: 3) {
        FunctionDot(function: row.function, size: 6)
        Text(row.function).font(.system(size: 10)).foregroundStyle(.secondary)
      }
      .frame(width: Self.functionWidth, alignment: .leading)
      Text(Self.detail(row))
        .font(.system(size: 11))
        .foregroundStyle(row.now ? .primary : .secondary)
        .lineLimit(2)
        .fixedSize(horizontal: false, vertical: true)
        .frame(maxWidth: .infinity, alignment: .leading)
    }
    .padding(.horizontal, 6).padding(.vertical, 4)
    .frame(maxWidth: .infinity, minHeight: 26, alignment: .leading)
    .background(RoundedRectangle(cornerRadius: 5).fill(Color.primary.opacity(isPressed ? 0.18 : 0)))
    .overlay(RoundedRectangle(cornerRadius: 5).strokeBorder(Color.primary.opacity(isPressed ? 0.5 : 0), lineWidth: 1))
    .contentShape(Rectangle())
    .accessibilityElement(children: .ignore)
    .accessibilityLabel(ChordSymbol.spokenName(symbol: row.symbol, type: row.type) + ", " + ChordSymbol.glyphs(row.roman)
                        + ", fit \(FitModel.meterSteps(fit: row.fit)) of \(Self.meterSteps)"
                        + (Self.detail(row).isEmpty ? "" : ", " + Self.detail(row)))
  }

  /// Five small bars, `FitModel.meterSteps` of them lit (none for a fit of 0 or less).
  private var meter: some View {
    let lit = FitModel.meterSteps(fit: row.fit)
    return HStack(spacing: 1.5) {
      ForEach(0..<Self.meterSteps, id: \.self) { step in
        RoundedRectangle(cornerRadius: 1)
          .fill(Color.primary.opacity(step < lit ? 0.85 : 0.18))
          .frame(width: Self.meterBarWidth, height: Self.meterBarHeight)
      }
    }
    .fixedSize()
  }
}

/// A fit row's mouse input (fit design F11): an AppKit view over the row, modelled on `PianoKeyInputView`, because
/// the popover is a window of its own and the editor's press tracking does not reach it. A left press starts the
/// row's audition (`ChordLabState.pressFitRow`); its end reports why it ended (`ChordLabState.releaseFitRow`): the
/// button coming up inside the row (`.buttonUp` with the held time, which `FitModel.outcome` makes a click or a hold),
/// coming up outside it (`.dragged`: a press dragged off the row only auditions), or the row's going away mid-press
/// (`.disappeared`: the view leaving its window, its window resigning key, the application resigning active). A new
/// down while a press is still counted (its up was missed) ends that one first (`.superseded`). Exactly one release
/// per press. The view never reads the current target: the press `ChordLabState` holds carries it.
struct FitRowMouseView: NSViewRepresentable {
  let row: FitRowJSON
  let state: ChordLabState

  func makeNSView(context: Context) -> FitRowMouseNSView {
    let view = FitRowMouseNSView()
    configure(view)
    return view
  }

  func updateNSView(_ view: FitRowMouseNSView, context: Context) {
    configure(view)
  }

  static func dismantleNSView(_ view: FitRowMouseNSView, coordinator: ()) {
    view.stopObserving()
    view.end(.disappeared)
  }

  private func configure(_ view: FitRowMouseNSView) {
    let row = row
    view.press = { [weak state] in state?.pressFitRow(row) }
    view.release = { [weak state] release in state?.releaseFitRow(release) }
  }
}

/// The AppKit half of `FitRowMouseView` (fit design F11): flipped, first mouse accepted (a popover's window is often
/// not key), never first responder, never moves the window, not an accessibility element (the row speaks for
/// itself). It remembers its press's down time and ends that press exactly once.
final class FitRowMouseNSView: NSView {
  /// Starts the row's press (`ChordLabState.pressFitRow`).
  var press: @MainActor () -> Void = {}
  /// Ends the press with why it ended (`ChordLabState.releaseFitRow`).
  var release: @MainActor (PressRelease) -> Void = { _ in }
  /// The press in progress: its down's event timestamp, between the down and its up (or a cancel).
  private(set) var downTimestamp: TimeInterval?
  var pressing: Bool { downTimestamp != nil }
  private var observers: [NSObjectProtocol] = []

  override func isAccessibilityElement() -> Bool { false }

  override var isFlipped: Bool { true }
  override var acceptsFirstResponder: Bool { false }
  override var mouseDownCanMoveWindow: Bool { false }
  override func acceptsFirstMouse(for event: NSEvent?) -> Bool { true }

  /// A left press (not a ⌃-click, the secondary click): a press still counted is superseded, then this one starts.
  override func mouseDown(with event: NSEvent) {
    guard !event.modifierFlags.contains(.control) else { return }
    end(.superseded)
    downTimestamp = event.timestamp
    press()
  }

  /// The button came up: a button-up with its held time inside the row, a drag-off outside it.
  override func mouseUp(with event: NSEvent) {
    guard let down = downTimestamp else { return }
    downTimestamp = nil
    if bounds.contains(convert(event.locationInWindow, from: nil)) {
      release(PressRelease(reason: .buttonUp, heldSeconds: max(0, event.timestamp - down)))
    } else {
      release(PressRelease(reason: .dragged))
    }
  }

  override func rightMouseDown(with event: NSEvent) {}

  override func viewDidMoveToWindow() {
    super.viewDidMoveToWindow()
    stopObserving()
    guard let window else {
      end(.disappeared)
      return
    }
    let center = NotificationCenter.default
    let cancel: (Notification) -> Void = { [weak self] _ in MainActor.assumeIsolated { self?.end(.disappeared) } }
    observers = [
      center.addObserver(forName: NSWindow.didResignKeyNotification, object: window, queue: .main, using: cancel),
      center.addObserver(forName: NSApplication.didResignActiveNotification, object: nil, queue: .main, using: cancel),
    ]
  }

  func stopObserving() {
    observers.forEach { NotificationCenter.default.removeObserver($0) }
    observers = []
  }

  /// Ends this view's press without its button-up, for `reason`: once, and nothing when no press is in progress.
  func end(_ reason: PressRelease.Reason) {
    guard downTimestamp != nil else { return }
    downTimestamp = nil
    release(PressRelease(reason: reason))
  }
}
