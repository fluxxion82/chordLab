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
///
/// Above the list, inside the scroll view, a group of one to three presets that follow the place the list loads into
/// (presets that follow D18–D25): "Suggestions after Verse" (Add to end) or "Suggestions" (a section place), each row
/// the preset's name, its chords in the project key (wrapping only between chords, `ChordLineLayout`) and one reason
/// line. The list asks for them once per context (`queryContext`, the one `.onChange` below); the state keeps the
/// answer. A row's click loads exactly what its row lower down would, through the same `PresetListLoads`: Add to end
/// always as an append, a section's into this opening's own presentation, and only while the row's context is still
/// current (and, for Add to end, the picker read live at the click is Add to end).
struct PresetsPopoverView: View {
  @EnvironmentObject var state: ChordLabState
  @AppStorage(PresetLoadMode.storageKey) private var mode = PresetLoadMode.defaultMode
  /// The section presentation this list loads into; nil for the transport row's list.
  let target: SectionPresetsShown?
  /// The opening this list belongs to (presets that follow D19): its section presentation's serial, or the transport
  /// row's presentation's; nil for a list with no opening (it draws no suggestions).
  let opening: Int?
  /// Closes the popover (the transport row's presentation's or the section presentation's dismissal).
  let dismiss: () -> Void

  /// A section's list (`target`), or a list of no opening when `target` is nil.
  init(target: SectionPresetsShown? = nil, dismiss: @escaping () -> Void) {
    self.target = target
    self.opening = target?.serial
    self.dismiss = dismiss
  }

  /// The transport row's list of the opening `transport`.
  init(transport: TransportPresetsShown?, dismiss: @escaping () -> Void) {
    self.target = nil
    self.opening = transport?.serial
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
        Picker("Load as", selection: pickerBinding($mode, state: state)) {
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
          // First inside the scroll view, so the 440-pt cap holds and the group scrolls with the list (D24).
          if let group = state.suggestionGroup(opening: opening, target: target, pickerMode: mode) {
            SuggestionGroupView(group: group) { row in suggestionAction(row, mode: $mode, state: state, loads: loads) }
          }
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
    // The one trigger (D19): asks once for each context it has no answer for.
    .onChange(of: Self.queryContext(state: state, opening: opening, target: target, mode: mode), initial: true) {
      _, context in Self.ask(context, state: state)
    }
    .onExitCommand(perform: dismiss)
  }

  /// What this list asks for now (`PresetSuggestions.queryContext`): nil without an opening, for the transport list
  /// while the picker is Replace progression, without a current context, or when the accepted answer has it.
  static func queryContext(state: ChordLabState, opening: Int?, target: SectionPresetsShown?,
                           mode: PresetLoadMode) -> SuggestionContext? {
    guard let opening else { return nil }
    let place = target.map { SuggestionPlace($0.target.place) } ?? .end
    let current = state.suggestionContext(opening: opening, place: place, sectionId: target?.target.sectionId)
    return PresetSuggestions.queryContext(current: current, targeted: target != nil, mode: mode,
                                          accepted: state.acceptedSuggestions)
  }

  /// What the trigger does with a new `queryContext`: asks for a non-nil one (`ChordLabState.askSuggestions`).
  static func ask(_ context: SuggestionContext?, state: ChordLabState) {
    guard let context else { return }
    MainActor.assumeIsolated { state.askSuggestions(context) }
  }

  /// The picker's binding over the remembered mode `store` (the popover's `@AppStorage`): choosing Replace progression
  /// drops this opening's suggestions at once (D19), before the next redraw.
  func pickerBinding(_ store: Binding<PresetLoadMode>, state: ChordLabState) -> Binding<PresetLoadMode> {
    let opening = opening
    return Binding(get: { store.wrappedValue }, set: { chosen in
      if chosen == .replace, let opening { state.choseReplaceProgression(opening: opening) }
      store.wrappedValue = chosen
    })
  }

  /// What a click on suggestion `row` does (D18, D19): nothing unless the state still allows it
  /// (`ChordLabState.suggestionClickAllowed`, with the picker read from `mode` now, at the click, never as drawn);
  /// else `loads.load` exactly as a row lower down: Add to end with the literal mode `.append`, a section's row into the
  /// opening's own presentation. The harness calls the action as the row's Button does.
  func suggestionAction(_ row: PresetSuggestionRow, mode: Binding<PresetLoadMode>, state: ChordLabState,
                        loads: PresetListLoads) -> () -> Void {
    let dismiss = dismiss
    return {
      MainActor.assumeIsolated {
        let picker: PresetLoadMode? = row.load == .append ? mode.wrappedValue : nil
        guard state.suggestionClickAllowed(row, pickerMode: picker) else { return }
        switch row.load {
        case .append:
          loads.load(row.presetId, target: nil, mode: .append, state: state, dismiss: dismiss)
        case .section(let shown):
          loads.load(row.presetId, target: shown, mode: .append, state: state, dismiss: dismiss)
        }
      }
    }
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

/// The suggestions above the list (presets that follow D22–D24): the heading, then one button per row.
private struct SuggestionGroupView: View {
  let group: PresetSuggestionGroup
  let action: (PresetSuggestionRow) -> () -> Void

  var body: some View {
    VStack(alignment: .leading, spacing: 2) {
      Text(group.heading)
        .font(.headline).foregroundStyle(.primary)
        .padding(.horizontal, 6)
        .fixedSize(horizontal: false, vertical: true)
        .accessibilityAddTraits(.isHeader)
        .probeFrame("suggest.heading", text: group.heading)
      ForEach(group.rows) { row in
        SuggestionRowView(row: row, action: action(row))
      }
    }
    .probeFrame("suggest.group")
  }
}

/// One suggestion: the name, the chords it loads (one unbreakable token per chord, `ChordLineLayout`) and the reason,
/// as one button with one spoken label (`PresetSuggestionRow.label`). The padding and button style of `PresetRowView`.
private struct SuggestionRowView: View {
  let row: PresetSuggestionRow
  let action: () -> Void
  @State private var hovering = false

  var body: some View {
    Button(action: action) {
      VStack(alignment: .leading, spacing: 1) {
        Text(row.name).font(.body).foregroundStyle(.primary)
        ChordLineLayout {
          ForEach(Array(row.chordTokens.enumerated()), id: \.offset) { index, token in
            HStack(spacing: 0) {
              Text(token).probeFrame("suggest.row.\(row.presetId).chord.\(index)")
              if index < row.chordTokens.count - 1 { Text(" · ") }
            }
            .fixedSize()
          }
        }
        .font(.callout).foregroundStyle(.secondary)
        Text(row.reason)
          .font(.caption).foregroundStyle(.secondary)
          .lineLimit(nil)
          .fixedSize(horizontal: false, vertical: true)
          .probeFrame("suggest.row.\(row.presetId).reason", text: row.reason)
      }
      .padding(.vertical, 4).padding(.horizontal, 6)
      .frame(maxWidth: .infinity, alignment: .leading)
      .background(RoundedRectangle(cornerRadius: 5).fill(Color.primary.opacity(hovering ? 0.08 : 0)))
      .contentShape(Rectangle())
    }
    .buttonStyle(.plain)
    .onHover { hovering = $0 }
    .accessibilityLabel(row.label)
    .probeFrame("suggest.row.\(row.presetId)", text: row.label)
  }
}

/// A chord line that wraps only between its subviews (D24): each subview (a chord and the separator after it) keeps
/// its ideal size and starts a new line when it would not fit the proposed width, so a break inside a chord cannot
/// happen. The height is whatever the lines take; nothing predicts their number.
struct ChordLineLayout: Layout {
  func sizeThatFits(proposal: ProposedViewSize, subviews: Subviews, cache: inout ()) -> CGSize {
    let lines = Self.lines(subviews.map { $0.sizeThatFits(.unspecified) }, width: proposal.width ?? .infinity)
    return CGSize(width: lines.width, height: lines.height)
  }

  func placeSubviews(in bounds: CGRect, proposal: ProposedViewSize, subviews: Subviews, cache: inout ()) {
    let sizes = subviews.map { $0.sizeThatFits(.unspecified) }
    let lines = Self.lines(sizes, width: bounds.width)
    for (index, subview) in subviews.enumerated() {
      let origin = lines.origins[index]
      subview.place(at: CGPoint(x: bounds.minX + origin.x, y: bounds.minY + origin.y), proposal: ProposedViewSize(sizes[index]))
    }
  }

  /// Where each of `sizes` goes when the line is `width` wide, and the size of the whole: left to right, a new line
  /// when the next one would pass `width` (never before the first of a line).
  static func lines(_ sizes: [CGSize], width: CGFloat) -> (origins: [CGPoint], width: CGFloat, height: CGFloat) {
    var origins: [CGPoint] = []
    var x: CGFloat = 0, y: CGFloat = 0, lineHeight: CGFloat = 0, widest: CGFloat = 0
    for size in sizes {
      if x > 0 && x + size.width > width + 0.5 {
        y += lineHeight
        x = 0
        lineHeight = 0
      }
      origins.append(CGPoint(x: x, y: y))
      x += size.width
      widest = max(widest, x)
      lineHeight = max(lineHeight, size.height)
    }
    return (origins, widest, y + lineHeight)
  }
}
