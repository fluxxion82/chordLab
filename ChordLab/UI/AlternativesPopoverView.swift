import AppKit
import SwiftUI

/// Try another chord's list (try another chord T13, plan D19), the popover a block menu's "Try another chord…" opens on
/// that block: the start row first, without a heading, then "Same root", "One note different" and "Bolder" for the
/// groups that have rows. A row shows the chord's symbol, its numeral (secondary), the engine's sentence and, on a row
/// outside the project key, a quiet caption with the engine's outside tag; the row of the chord now in the block wears
/// a trailing "✓". A list with only its start row shows "Nothing close." under it (D20: the engine never sends one).
///
/// Everything drawn comes from the opening's frozen answer (`AlternativesOpening.answer`) through
/// `ChordLabState.alternativesSections` (`AlternativesModel.sections`): the rows, their text and the current mark; the
/// view computes no row and no sentence. The rows stay those of the chord the list was opened for; a swap, an undo or a
/// redo only moves the mark. Its width is fixed at `width`, sentences wrap.
///
/// Rows take their own mouse handling (`PressRowMouseView`, as the fit list's): press and hold to hear a row, a quick
/// click (under 0.35 s) swaps the block's chord for it, the list stays open. Escape closes it where Escape reaches it; a
/// click outside closes it through the presenter's binding (`SequenceBarView.alternativesPresentation`).
struct AlternativesPopoverView: View {
  @EnvironmentObject var state: ChordLabState
  /// The text size asked for (review round 1, finding 9): every font and the symbol and numeral columns scale with it
  /// (`textScale`) at the list's fixed width; sentences and captions wrap.
  @Environment(\.dynamicTypeSize) private var typeSize
  /// The opening this list belongs to: its rows, its serial (every press, Hear, Use and dismissal names it).
  let opening: AlternativesOpening

  /// The content's fixed width (D15, as the fit list's).
  static let width: CGFloat = 400

  /// The factor the list's fonts and columns take at `size` (1 at the default `.large`). SwiftUI on macOS sets no
  /// size of its own; a host or the harness may.
  static func textScale(_ size: DynamicTypeSize) -> CGFloat {
    switch size {
    case .xSmall: return 0.85
    case .small: return 0.9
    case .medium: return 0.95
    case .large: return 1
    case .xLarge: return 1.1
    case .xxLarge: return 1.2
    case .xxxLarge: return 1.3
    case .accessibility1: return 1.45
    case .accessibility2: return 1.6
    case .accessibility3: return 1.75
    case .accessibility4: return 1.9
    case .accessibility5: return 2.05
    @unknown default: return 1
    }
  }

  var body: some View {
    VStack(alignment: .leading, spacing: 6) {
      ForEach(state.alternativesSections(opening), id: \.group) { section in
        VStack(alignment: .leading, spacing: 2) {
          if let heading = section.heading {
            Text(heading)
              .font(.system(size: 10 * Self.textScale(typeSize), weight: .semibold))
              .foregroundStyle(.secondary)
              .padding(.top, 4)
              .probeFrame("alternatives.heading.\(section.group.rawValue)", text: heading)
              .accessibilityAddTraits(.isHeader)
          }
          ForEach(section.rows, id: \.index) { row in
            rowView(row)
          }
          if section.group == .start, let result = opening.answer, AlternativesModel.isEmpty(result) {
            Text(AlternativesModel.emptyText)
              .font(.system(size: 12 * Self.textScale(typeSize))).foregroundStyle(.secondary)
              .frame(maxWidth: .infinity, alignment: .leading)
              .padding(.top, 4)
              .probeFrame("alternatives.empty", text: AlternativesModel.emptyText)
          }
        }
      }
    }
    .padding(12)
    .frame(width: Self.width, alignment: .leading)
    .onExitCommand { state.dismissAlternatives(serial: opening.serial) }
    .accessibilityElement(children: .contain)
    .accessibilityLabel(AlternativesModel.title)
  }

  /// One row with its mouse view over it and its accessibility actions.
  private func rowView(_ row: AlternativeDisplayRow) -> some View {
    let actions = Self.accessibilityActions(index: row.index, opening: opening, state: state)
    return AlternativeRowView(row: row,
                              isPressed: state.heldCellId == AlternativesModel.previewId(serial: opening.serial,
                                                                                         index: row.index),
                              actions: actions, scale: Self.textScale(typeSize))
      .overlay(PressRowMouseView(press: Self.pressAction(index: row.index, serial: opening.serial, state: state),
                                 release: Self.releaseAction(state: state))
        .accessibilityHidden(true))
      .probeFrame("alternatives.row.\(row.index)")
  }

  /// The press a row's mouse view makes (`ChordLabState.pressAlternativeRow`).
  static func pressAction(index: Int, serial: Int, state: ChordLabState) -> @MainActor () -> Int? {
    { [weak state] in state?.pressAlternativeRow(index: index, serial: serial) }
  }

  /// The release a row's mouse view reports (`ChordLabState.releaseAlternativeRow`).
  static func releaseAction(state: ChordLabState) -> @MainActor (Int, PressRelease) -> Void {
    { [weak state] token, release in state?.releaseAlternativeRow(release, token: token) }
  }

  /// Hands `view` the callbacks a row's `PressRowMouseView` gives it: the harness drives exactly these.
  @MainActor static func configure(_ view: PressRowMouseNSView, index: Int, serial: Int, state: ChordLabState) {
    view.press = pressAction(index: index, serial: serial, state: state)
    view.release = releaseAction(state: state)
  }

  /// A row's accessibility actions (D19): Hear (a short preview through the press's checks) on every row of a list
  /// still open, and Use (the swap through a quick click's checks) on every row but the current one. Static so the
  /// harness runs exactly these.
  @MainActor static func accessibilityActions(index: Int, opening: AlternativesOpening,
                                              state: ChordLabState) -> [(name: String, run: () -> Void)] {
    guard state.alternatives?.serial == opening.serial, let live = state.alternatives,
          live.answer?.rows.indices.contains(index) == true else { return [] }
    var actions: [(name: String, run: () -> Void)] = [
      ("Hear", { [weak state] in MainActor.assumeIsolated { state?.hearAlternativeRow(index: index, serial: opening.serial) } }),
    ]
    if state.alternativesOffersUse(index: index, of: live) {
      let drawn = state.alternativesUseCapture   // the chord drawn now (review round 1, finding 3)
      actions.append(("Use", { [weak state] in
        MainActor.assumeIsolated {
          state?.useAlternativeRow(index: index, serial: opening.serial, drawnOn: drawn.chord, epoch: drawn.epoch)
        }
      }))
    }
    return actions
  }
}

/// One row of the list (D19): the symbol and the numeral in their columns, the sentence (wrapping) with an outside
/// row's caption under it, and the current row's "✓". The held row draws pressed. It takes no events:
/// `PressRowMouseView` lies over it; it speaks as one element with the row's label and its actions.
struct AlternativeRowView: View {
  let row: AlternativeDisplayRow
  var isPressed = false
  /// Its accessibility actions (`AlternativesPopoverView.accessibilityActions`): Hear, and Use but on the current row.
  var actions: [(name: String, run: () -> Void)] = []
  /// The list's text scale (`AlternativesPopoverView.textScale`): fonts and columns grow with it.
  var scale: CGFloat = 1

  /// The symbol's and the numeral's columns, as the fit list's, so the rows line up.
  static let symbolWidth: CGFloat = 54
  static let numeralWidth: CGFloat = 62
  static let markWidth: CGFloat = 14

  var body: some View {
    HStack(alignment: .firstTextBaseline, spacing: 8) {
      Text(row.symbol)
        .font(.system(size: 13 * scale, weight: .medium))
        .lineLimit(1).minimumScaleFactor(0.7)
        .frame(width: Self.symbolWidth * scale, alignment: .leading)
        .probeFrame("alternatives.symbol.\(row.index)", text: row.symbol)
      Text(row.roman)
        .font(.system(size: 11 * scale)).foregroundStyle(.secondary)
        .lineLimit(1).minimumScaleFactor(0.7)
        .frame(width: Self.numeralWidth * scale, alignment: .leading)
        .probeFrame("alternatives.roman.\(row.index)", text: row.roman)
      VStack(alignment: .leading, spacing: 1) {
        Text(row.sentence)
          .font(.system(size: 11 * scale))
          .foregroundStyle(row.current ? .primary : .secondary)
          .fixedSize(horizontal: false, vertical: true)
          .frame(maxWidth: .infinity, alignment: .leading)
          .probeFrame("alternatives.sentence.\(row.index)", text: row.sentence)
        if let outside = row.outside {
          Text(outside)
            .font(.system(size: 10 * scale)).foregroundStyle(.tertiary)
            .fixedSize(horizontal: false, vertical: true)
            .frame(maxWidth: .infinity, alignment: .leading)
            .probeFrame("alternatives.outside.\(row.index)", text: outside)
        }
      }
      .frame(maxWidth: .infinity, alignment: .leading)
      Group {
        if row.current {
          Text("✓")
            .font(.system(size: 12 * scale, weight: .semibold))
            .probeFrame("alternatives.current.\(row.index)", text: "✓")
        } else {
          Color.clear.frame(height: 1)
        }
      }
      .frame(width: Self.markWidth * scale, alignment: .trailing)
    }
    .padding(.horizontal, 6).padding(.vertical, 4)
    .frame(maxWidth: .infinity, minHeight: 26 * scale, alignment: .leading)
    .background(RoundedRectangle(cornerRadius: 5).fill(Color.primary.opacity(isPressed ? 0.18 : 0)))
    .overlay(RoundedRectangle(cornerRadius: 5).strokeBorder(Color.primary.opacity(isPressed ? 0.5 : 0), lineWidth: 1))
    .contentShape(Rectangle())
    .accessibilityElement(children: .ignore)
    .accessibilityLabel(row.label)
    .accessibilityActions {
      ForEach(actions.indices, id: \.self) { i in
        Button(actions[i].name) { actions[i].run() }
      }
    }
  }
}
