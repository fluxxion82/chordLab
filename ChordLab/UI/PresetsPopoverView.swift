import SwiftUI

/// The progression presets (plan P7), opened from the transport row's Presets button: a segmented
/// *Add to end / Replace progression* choice (remembered per user; Replace reads "Replace progression and notes"
/// while any track has notes, plan Task 20), then the snapshot's `presets` grouped
/// in sections (`PresetStyle.sections`): the presets that fit the project key first, then those written for
/// another kind of key under their own title and a caption, each by genre in table order. Each row is a button: the
/// name and the numerals (read against the project key once loaded; the engine's spelling, wrapping to two lines).
/// A preset that does not fit still loads.
///
/// Clicking a row (`PresetListLoads.load`) sends `loadPreset {id, mode}` and remembers the snapshot and error serial it
/// saw (`PresetLoadWatch`): the next snapshot means it loaded, and the popover closes; an error instead means
/// the engine refused it, and the popover stays open while the status line shows why. Escape closes it.
///
/// Opened from a section's menu (section presets D9) it has a `target`: a heading says what a click does ("Replace
/// Verse", "Replace Verse and its notes", "Insert before Verse", "Insert after Verse": the section as the snapshot shows
/// it now) in place of the Add to end / Replace choice, the popover is 360 pt wide, and a row sends
/// `loadPresetAtSection` through the state (`ChordLabState.loadPresetAtSection`, which checks the presentation and its
/// target first).
struct PresetsPopoverView: View {
  @EnvironmentObject var state: ChordLabState
  @AppStorage(PresetLoadMode.storageKey) private var mode = PresetLoadMode.defaultMode
  /// The section presentation this list loads into; nil for the transport row's list.
  let target: SectionPresetsShown?
  /// Closes the popover (the transport row's presentation flag, or the section presentation's dismissal).
  let dismiss: () -> Void

  init(target: SectionPresetsShown? = nil, dismiss: @escaping () -> Void) {
    self.target = target
    self.dismiss = dismiss
  }
  /// The rows' clicks and their answers (`PresetListLoads`), kept across redraws.
  @State private var loads = PresetListLoads()

  static let maxListHeight: CGFloat = 440
  /// The padding around the content.
  static let padding: CGFloat = 12

  private var sections: [PresetSection] {
    PresetStyle.sections(state.snapshot?.presets ?? [], keyName: state.snapshot.map { KeyNames.displayName($0.projectKey) },
                          tonicName: state.snapshot.map { KeyNames.tonicName($0.projectKey.tonic) } ?? "")
  }
  /// Whether any track has notes: Replace then reads "Replace progression and notes" and the popover widens to fit it.
  private var tracksHaveNotes: Bool { PresetStyle.tracksHaveNotes(state.snapshot?.tracks) }
  /// The popover's width: 360 pt for a section's list (no picker), else `PresetStyle.popoverWidth`.
  private var width: CGFloat { Self.width(targeted: target != nil, tracksHaveNotes: tracksHaveNotes) }

  var body: some View {
    VStack(alignment: .leading, spacing: 10) {
      if let target {
        let heading = SectionPresets.heading(for: target.target, in: state.snapshot) ?? SectionPresets.goneText
        Text(heading)
          .font(.headline)
          .fixedSize(horizontal: false, vertical: true)
          .accessibilityAddTraits(.isHeader)
          .probeFrame("presets.heading", text: heading)
      } else {
        Picker("Load as", selection: $mode) {
          ForEach(PresetLoadMode.allCases) {
            Text($0.title(tracksHaveNotes: tracksHaveNotes)).tag($0)
          }
        }
        .pickerStyle(.segmented)
        .labelsHidden()
        .accessibilityLabel("How a preset is loaded")
        .probeFrame("presets.picker")
      }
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
                    PresetRowView(preset: preset, action: rowAction(preset.id, mode: mode, state: state,
                                                                    loads: loads))
                      .probeFrame("presets.row.\(preset.id)")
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
      .frame(width: width - 2 * Self.padding)
      .frame(maxHeight: Self.maxListHeight)
      .probeFrame("presets.scroll")
    }
    .padding(Self.padding)
    .frame(width: width)
    .onChange(of: state.snapshot) { _, _ in loads.checkAnswer(state: state, dismiss: dismiss) }
    .onChange(of: state.errorSerial) { _, _ in loads.checkAnswer(state: state, dismiss: dismiss) }
    .onExitCommand(perform: dismiss)
  }

  /// What a click on preset `presetId`'s row does, as the row's Button calls it: `loads.load` with this list's own
  /// target and dismissal, the remembered `mode` and `state`. The view passes its environment object, its
  /// `@AppStorage` mode and its `@State` loads; the harness gets the action from a list built as the span builds it
  /// (`SectionsHeaderView.presetsList`), so the target and the dismissal are the list's.
  func rowAction(_ presetId: String, mode: PresetLoadMode, state: ChordLabState,
                 loads: PresetListLoads) -> () -> Void {
    let target = target
    let dismiss = dismiss
    return { MainActor.assumeIsolated { loads.load(presetId, target: target, mode: mode, state: state, dismiss: dismiss) } }
  }

  /// The popover's width: a section's list (`targeted`) is `SectionPresets.popoverWidth`, the transport row's
  /// `PresetStyle.popoverWidth`.
  static func width(targeted: Bool, tracksHaveNotes: Bool) -> CGFloat {
    targeted ? SectionPresets.popoverWidth : PresetStyle.popoverWidth(tracksHaveNotes: tracksHaveNotes)
  }

  /// The width of the content inside the padding.
  static func contentWidth(targeted: Bool = false, tracksHaveNotes: Bool) -> CGFloat {
    width(targeted: targeted, tracksHaveNotes: tracksHaveNotes) - 2 * padding
  }
}

/// A Presets list's row clicks and their answers (plan P7, section presets D9): what every row's Button calls
/// (`load`) and what the list's snapshot and error watchers call (`checkAnswer`), outside the view so the harness drives
/// exactly this path. A click remembers the snapshot and error serial it saw (`PresetLoadWatch`): the next snapshot
/// means it loaded and the list is dismissed; an error instead means the engine refused it and the list stays.
final class PresetListLoads {
  /// Set from a click until its answer arrives.
  private(set) var watch: PresetLoadWatch<Snapshot>?

  /// A row click: preset `presetId` into the section opening `target` (`ChordLabState.loadPresetAtSection`, which sends
  /// nothing for an opening that is no longer the open one or whose section or document has gone; `mode` is not read),
  /// else `loadPreset` in `mode`. The plug-in usually answers inside the send, so the answer is checked at once.
  @MainActor func load(_ presetId: String, target: SectionPresetsShown?, mode: PresetLoadMode, state: ChordLabState,
                       dismiss: () -> Void) {
    watch = PresetLoadWatch(snapshot: state.snapshot, errorSerial: state.errorSerial)
    if let target {
      guard state.loadPresetAtSection(presetId: presetId, shown: target) else {
        watch = nil
        return
      }
    } else {
      state.send(command: PresetStyle.loadCommand(id: presetId, mode: mode))
    }
    checkAnswer(state: state, dismiss: dismiss)
  }

  /// The answer to the click in flight, if it has come: a load dismisses the list, a refusal keeps it.
  @MainActor func checkAnswer(state: ChordLabState, dismiss: () -> Void) {
    guard let watch else { return }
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
