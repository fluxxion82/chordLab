import SwiftUI

/// The progression presets (plan P7), opened from the transport row's Presets button: a segmented
/// *Add to end / Replace progression* choice (remembered per user; Replace reads "Replace progression and notes"
/// while any track has notes, plan Task 20), then the snapshot's `presets` grouped
/// in sections (`PresetStyle.sections`): the presets that fit the project key first, then those written for
/// another kind of key under their own title and a caption, each by genre in table order. Each row is a button: the
/// name and the numerals (read against the project key once loaded; the engine's spelling, wrapping to two lines).
/// A preset that does not fit still loads.
///
/// Clicking a row sends `loadPreset {id, mode}` and remembers the snapshot and error serial it saw
/// (`PresetLoadWatch`): the next snapshot means it loaded, and the popover closes; an error instead means
/// the engine refused it, and the popover stays open while the status line shows why. Escape closes it.
struct PresetsPopoverView: View {
  @EnvironmentObject var state: ChordLabState
  @AppStorage(PresetLoadMode.storageKey) private var mode = PresetLoadMode.defaultMode
  /// Closes the popover (the transport row's presentation flag).
  let dismiss: () -> Void
  /// Set from a click until its answer arrives.
  @State private var watch: PresetLoadWatch<Snapshot>?

  static let maxListHeight: CGFloat = 440
  /// The padding around the content.
  static let padding: CGFloat = 12

  private var sections: [PresetSection] {
    PresetStyle.sections(state.snapshot?.presets ?? [], keyName: state.snapshot.map { KeyNames.displayName($0.projectKey) })
  }
  /// The first and last preset shown (the harness probes them).
  private var firstLastIds: (first: String?, last: String?) {
    let all = sections.flatMap(\.groups).flatMap(\.presets)
    return (all.first?.id, all.last?.id)
  }
  /// Whether any track has notes: Replace then reads "Replace progression and notes" and the popover widens to fit it.
  private var tracksHaveNotes: Bool { PresetStyle.tracksHaveNotes(state.snapshot?.tracks) }

  var body: some View {
    VStack(alignment: .leading, spacing: 10) {
      Picker("Load as", selection: $mode) {
        ForEach(PresetLoadMode.allCases) {
          Text($0.title(tracksHaveNotes: tracksHaveNotes)).tag($0)
        }
      }
      .pickerStyle(.segmented)
      .labelsHidden()
      .accessibilityLabel("How a preset is loaded")
      .probeFrame("presets.picker")
      if let key = state.snapshot?.projectKey {
        Text("Numerals play in \(KeyNames.displayName(key)), the project key.")
          .font(.caption).foregroundStyle(.secondary)
      }
      ScrollView {
        VStack(alignment: .leading, spacing: 14) {
          ForEach(Array(sections.enumerated()), id: \.element.id) { index, section in
            VStack(alignment: .leading, spacing: 12) {
              if let title = section.title {
                VStack(alignment: .leading, spacing: 2) {
                  Text(title)
                    .font(.headline).foregroundStyle(.primary)
                    .padding(.horizontal, 6)
                    .accessibilityAddTraits(.isHeader)
                    .probeFrame("presets.section.\(index)")
                  if let caption = section.caption {
                    Text(caption)
                      .font(.caption).foregroundStyle(.secondary)
                      .padding(.horizontal, 6)
                      .fixedSize(horizontal: false, vertical: true)
                  }
                }
              }
              ForEach(section.groups) { group in
                VStack(alignment: .leading, spacing: 2) {
                  Text(group.genre)
                    .font(.subheadline.weight(.semibold)).foregroundStyle(.secondary)
                    .padding(.horizontal, 6)
                    .accessibilityAddTraits(.isHeader)
                  ForEach(group.presets) { preset in
                    PresetRowView(preset: preset) { load(preset) }
                      .probeFrame(preset.id == firstLastIds.first ? "presets.row.first"
                                  : preset.id == firstLastIds.last ? "presets.row.last" : "presets.row")
                  }
                }
              }
            }
          }
        }
        .frame(maxWidth: .infinity, alignment: .leading)
      }
      // A definite width: the scroll view must not report its widest row's one-line width (seen in Live, where the
      // rows then came out wider than the popover and were cut on both sides); the rows wrap to it.
      .frame(width: Self.contentWidth(tracksHaveNotes: tracksHaveNotes))
      .frame(maxHeight: Self.maxListHeight)
      .probeFrame("presets.scroll")
    }
    .padding(Self.padding)
    .frame(width: PresetStyle.popoverWidth(tracksHaveNotes: tracksHaveNotes))
    .onChange(of: state.snapshot) { _, _ in checkAnswer() }
    .onChange(of: state.errorSerial) { _, _ in checkAnswer() }
    .onExitCommand(perform: dismiss)
  }

  /// The width of the content inside the padding.
  static func contentWidth(tracksHaveNotes: Bool) -> CGFloat {
    PresetStyle.popoverWidth(tracksHaveNotes: tracksHaveNotes) - 2 * padding
  }

  private func load(_ preset: PresetJSON) {
    watch = PresetLoadWatch(snapshot: state.snapshot, errorSerial: state.errorSerial)
    state.send(command: PresetStyle.loadCommand(id: preset.id, mode: mode))
    checkAnswer()   // the plug-in usually answers inside `send`, before any onChange
  }

  private func checkAnswer() {
    guard let watch = watch else { return }
    switch watch.outcome(snapshot: state.snapshot, errorSerial: state.errorSerial) {
    case .pending: break
    case .loaded:
      self.watch = nil
      dismiss()
    case .refused:
      self.watch = nil
    }
  }
}

/// One preset row: name and numerals.
private struct PresetRowView: View {
  let preset: PresetJSON
  let action: () -> Void
  @State private var hovering = false

  var body: some View {
    Button(action: action) {
      VStack(alignment: .leading, spacing: 2) {
        HStack(alignment: .firstTextBaseline, spacing: 8) {
          VStack(alignment: .leading, spacing: 1) {
            Text(preset.name).font(.body).foregroundStyle(.primary)
            Text(PresetStyle.numerals(preset))
              .font(.callout).foregroundStyle(.secondary)
              .lineLimit(2)
              .fixedSize(horizontal: false, vertical: true)
          }
          Spacer(minLength: 0)
        }
      }
      .padding(.vertical, 4).padding(.horizontal, 6)
      .frame(maxWidth: .infinity, alignment: .leading)
      .background(RoundedRectangle(cornerRadius: 5).fill(Color.primary.opacity(hovering ? 0.08 : 0)))
      .contentShape(Rectangle())
    }
    .buttonStyle(.plain)
    .onHover { hovering = $0 }
    .accessibilityLabel(PresetStyle.accessibilityLabel(preset))
  }
}
