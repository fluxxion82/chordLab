import SwiftUI

/// The sections (P2-D6) as a row of coloured spans above the blocks, in the blocks' own geometry: each
/// span runs from its first block's left edge to the next section's first block (`SequenceGeometry
/// .sectionSpans`), so a span sits exactly over its chords. Everything shown is the snapshot's `sections`;
/// every change is a command:
/// - double-click a span → rename it in place (`renameSection`, the name kept within the engine's 64
///   UTF-8 bytes); Return commits, Escape cancels, and losing focus commits (a click elsewhere in the
///   window takes it: `EditorKeyRouter` resigns the field editor);
/// - right-click → on a variation first Another take (2 of 6) (`retakeVariation`; greyed with its reason when it cannot
///   step, left out for Half time and Double time, which have one take), then a greyed line with the bars the section
///   covers ("Chorus · bars 3–4", `SectionBars`; the span's tooltip says the same), what its chords say about keeping a
///   note (keep a note design K13: "Every chord has E." greyed, or "Change G to Gsus4 to keep C in every chord…", which
///   opens Try another chord on that chord), a divider, Replace “Verse” with a
///   preset…, Insert a preset before / after “Verse”… (the Presets list with a heading, attached to the span:
///   `loadPresetAtSection`, section presets D9), the submenu Variation of “Verse” with the six kinds
///   (`insertVariation`, a kind that cannot apply greyed with its reason; section variations D22), a divider, then
///   Rename…, the Colour submenu (`setSectionColour`) and Remove section (`removeSection`); while following, no
///   variation item and no preset item;
/// - drag a span's left edge → `moveSectionStart` to the nearest block boundary when the drag ends (the
///   edge follows the mouse meanwhile; the first section is pinned to the start and has no edge handle);
/// - drag the "♫" at a span's right end onto a MIDI track → that section of the OPEN lane as a .mid clip
///   (tracks design D13: the chords with Chords open, the track's own notes with a track open;
///   `kMsgTagExportClip` → `kMsgTagExportReady`, as `ExportDragView` does for the whole progression); dimmed and
///   inert when the open track has no sounding notes there.
/// Without sections the row holds the whole progression's hint about keeping a note instead, when it has one: one quiet
/// line at its leading edge (`standingLine`). The row is always there and always `height` tall.
/// The sequence bar draws the matching boundary lines through the block row.
struct SectionsHeaderView: View {
  @EnvironmentObject var state: ChordLabState
  /// The text size asked for: only the standing line grows with it, as far as the row allows.
  @Environment(\.dynamicTypeSize) private var typeSize
  let sections: [SectionJSON]
  let layout: SequenceGeometry.Layout
  let width: CGFloat

  static let height: CGFloat = 20
  static let edgeWidth: CGFloat = 8
  static let cornerRadius: CGFloat = 4
  /// The header's own coordinate space: edge drags are measured in it, so the translation stays true
  /// while the span under the mouse is redrawn at its dragged position.
  static let coordinateSpace = "chordlab.sectionsHeader"
  /// The span label's size, and the most the standing line grows to at large text: what one line of this row fits.
  static let labelSize: CGFloat = 11
  static let maxLabelSize: CGFloat = 14

  /// A left-edge drag in progress: section `id`'s start is drawn `dx` points from its place.
  struct EdgeDrag: Equatable {
    let id: Int
    var dx: CGFloat
  }

  @State private var edgeDrag: EdgeDrag?
  @State private var renamingId: Int?
  @State private var draft = ""
  @FocusState private var renameFocused: Bool

  /// Whether this instance follows another ChordLab: the editor is hidden behind the follower's panel, and the menu offers
  /// no editing item for it (`LinkGate`).
  private var following: Bool { LinkKeys.isFollowing(state.linkState) }

  var body: some View {
    let spans = SequenceGeometry.sectionSpans(starts: sections.map(\.firstEventIndex), in: layout)
    ZStack(alignment: .topLeading) {
      Color.clear.frame(width: width, height: Self.height)
      if sections.isEmpty, let hint = KeepHint.standing(in: state.snapshot, following: following) {
        standingLine(hint)
      }
      ForEach(Array(sections.enumerated()), id: \.element.id) { i, section in
        let frame = displayedSpan(section, spans[i])
        if frame.width > 0 {
          // Placed by leading padding, not an offset, so the span's own frame (its probe, the Presets list's anchor)
          // is where it is drawn (section presets R12).
          span(section, frame: frame)
            .frame(width: frame.width, height: Self.height)
            .probeFrame("section.span.\(section.id)")
            .popover(item: Self.presentation(section.id, state: state), arrowEdge: .bottom) { shown in
              Self.presetsList(shown, state: state).id(shown.serial)
            }
            .padding(.leading, frame.x)
        }
      }
    }
    .frame(width: width, height: Self.height, alignment: .topLeading)
    .coordinateSpace(name: Self.coordinateSpace)
    .accessibilityElement(children: .contain)
    .accessibilityLabel("Sections")
  }

  /// The span as drawn: the snapshot's, except for a left edge being dragged, which follows the mouse
  /// (its right end stays put; it never shrinks past a point).
  private func displayedSpan(_ section: SectionJSON, _ span: SequenceGeometry.SpanFrame) -> SequenceGeometry.SpanFrame {
    guard let drag = edgeDrag, drag.id == section.id else { return span }
    let end = span.x + span.width
    let x = min(end - 1, max(0, span.x + drag.dx))
    return SequenceGeometry.SpanFrame(x: x, width: end - x)
  }

  // MARK: - The standing line (keep a note design K13, plan D22)

  /// What a click on `hint` does, in section `sectionId`'s menu or, with nil, on the standing line: a swap opens Try
  /// another chord on its chord, the target taken now, as the item or the line is drawn, and checked when it is clicked
  /// (`ChordLabState.openHint`). A shared note has nothing to click: nil, as for a snapshot that names no revision.
  @MainActor static func hintAction(_ hint: KeepHint, sectionId: Int?, state: ChordLabState) -> (() -> Void)? {
    guard case .swap = hint,
          let target = KeepHint.target(sectionId: sectionId, snapshot: state.snapshot, lineage: state.clipboardToken,
                                       following: LinkKeys.isFollowing(state.linkState)) else { return nil }
    return { MainActor.assumeIsolated { state.openHint(target) } }
  }

  /// The hint of a progression without sections, at the row's leading edge and so scrolling with the chords: one line at
  /// its natural width in the span label's font, quiet. A shared note is plain text and takes no click; a swap is a
  /// plain button.
  @ViewBuilder private func standingLine(_ hint: KeepHint) -> some View {
    let text = Text(hint.sentence)
      .font(.system(size: min(Self.labelSize * AlternativesPopoverView.textScale(typeSize), Self.maxLabelSize),
                    weight: .medium))
      .foregroundStyle(.secondary)
      .lineLimit(1)
      .fixedSize()
      .frame(height: Self.height)
    Group {
      if let action = Self.hintAction(hint, sectionId: nil, state: state) {
        Button(action: action) { text.contentShape(Rectangle()) }.buttonStyle(.plain)
      } else {
        text.allowsHitTesting(false)
      }
    }
    .accessibilityLabel(hint.spoken)
    .probeFrame("keep.line", text: hint.sentence)
  }

  // MARK: - One span

  private func span(_ section: SectionJSON, frame: SequenceGeometry.SpanFrame) -> some View {
    let color = SectionStyle.color(section.colourIndex)
    let dragging = edgeDrag?.id == section.id
    let first = sections.first?.id == section.id
    return ZStack(alignment: .leading) {
      // The name's help sits on the span's background and name, not around the whole span, so the export handle's
      // own help (which says why it is inert when it is) is not overridden by it.
      RoundedRectangle(cornerRadius: Self.cornerRadius).fill(color.opacity(dragging ? 0.55 : 0.35))
        .help(Self.tip(section, in: state.snapshot))
      RoundedRectangle(cornerRadius: Self.cornerRadius).strokeBorder(color.opacity(0.9), lineWidth: 1)
      HStack(spacing: 4) {
        if renamingId == section.id {
          renameField(section)
        } else {
          Text(section.name)
            .font(.system(size: Self.labelSize, weight: .medium))
            .foregroundStyle(.white)
            .lineLimit(1)
            .truncationMode(.tail)
            .help(Self.tip(section, in: state.snapshot))
        }
        Spacer(minLength: 0)
        exportHandle(section)
      }
      .padding(.leading, first ? 6 : Self.edgeWidth)
      .padding(.trailing, 4)
    }
    .clipped()
    .overlay(alignment: .leading) { if !first { edgeHandle(section) } }
    .contentShape(Rectangle())
    .onTapGesture(count: 2) { beginRename(section) }
    .contextMenu { menu(section) }
    .accessibilityElement(children: .contain)
    .accessibilityLabel("Section " + section.name)
  }

  /// The grab area at the left edge: dragging it moves the section's start (`moveSectionStart`) to the
  /// block boundary nearest to where it is dropped, computed from the section's original boundary plus
  /// the translation in the header's coordinate space (`SequenceGeometry.droppedBoundaryIndex`), as block
  /// moves do; the span as drawn mid-drag already carries the translation and is never the origin. A child
  /// of the span, so its gesture wins.
  private func edgeHandle(_ section: SectionJSON) -> some View {
    RoundedRectangle(cornerRadius: 1)
      .fill(Color.white.opacity(edgeDrag?.id == section.id ? 0.7 : 0.3))
      .frame(width: 3, height: Self.height - 8)
      .padding(.horizontal, (Self.edgeWidth - 3) / 2)
      .contentShape(Rectangle())
      .probeFrame("section.edge.\(section.id)")
      .gesture(
        DragGesture(minimumDistance: 2, coordinateSpace: .named(Self.coordinateSpace))
          .onChanged { value in edgeDrag = EdgeDrag(id: section.id, dx: value.translation.width) }
          .onEnded { value in
            edgeDrag = nil
            let index = SequenceGeometry.droppedBoundaryIndex(from: section.firstEventIndex,
                                                               draggedBy: value.translation.width, in: layout)
            if index != section.firstEventIndex {
              state.send(command: ["cmd": "moveSectionStart", "id": section.id, "index": index])
            }
          })
      .onHover { over in
        if over { NSCursor.resizeLeftRight.push() } else { NSCursor.pop() }
      }
      .accessibilityHidden(true)
  }

  /// "♫": drag it onto a MIDI track and the open lane's part of the section lands there as a .mid clip
  /// (`ChordLabState.dragExport(.openLaneSection)`). The plug-in writes the file when the drag starts (synchronous
  /// round trip, like `ExportDragView`), so the clip is the section as it is at that moment. With nothing to export
  /// there (an open track without sounding notes in the section) the handle is dimmed and inert, and its help says why.
  private func exportHandle(_ section: SectionJSON) -> some View {
    let grip = ExportGrip.openLaneSection(section.id)
    let text = ClipExport.text(for: grip, in: state.snapshot, open: state.openLane)
    return Text("♫")
      .font(.system(size: 11))
      .foregroundStyle(.white.opacity(text.enabled ? 0.8 : 0.3))
      .padding(.horizontal, 3)
      .contentShape(Rectangle())
      .probeFrame("section.export.\(section.id)")
      .exportDragSource(enabled: text.enabled) { state.dragExport(grip).provider }
      .help(text.help)
      .accessibilityLabel(text.label)
  }

  // MARK: - Context menu

  /// The span's tooltip and the menu's first line: "Chorus · bars 3–4"; just the name when the snapshot cannot say
  /// the bars (no such section there, or no chord). Static so the harness reads exactly this.
  static func tip(_ section: SectionJSON, in snapshot: Snapshot?) -> String {
    snapshot.flatMap { SectionBars.title(sectionId: section.id, in: $0) } ?? section.name
  }

  @ViewBuilder private func menu(_ section: SectionJSON) -> some View {
    // Another take, first on a variation (section variations D22, Q2), greyed with its reason when it cannot step; the
    // target is taken now, as the menu is built, and checked again when it is chosen. Left out following (no target).
    if !following, let retake = SectionVariations.retake(of: section) {
      let target = state.sectionRetakeTarget(section.id)
      Button(retake.title) { if let target { state.chooseSectionVariation(target) } }
        .disabled(!retake.enabled || target == nil)
    }
    // The bars the section covers, greyed (section playback D17), left out when the snapshot cannot say them; then what
    // its chords say about keeping a note (keep a note design K13, plan D21): greyed for a note they share, an item that
    // opens the list on the chord to change for a swap, its target taken now, as the menu is built. A divider after
    // either.
    let bars = state.snapshot.flatMap { SectionBars.title(sectionId: section.id, in: $0) }
    let hint = KeepHint.forSection(section.id, in: state.snapshot, following: following)
    if let bars { Button(bars) {}.disabled(true) }
    if let hint {
      switch hint {
      case .shared:
        Button(hint.sentence) {}.disabled(true)
      case .swap:
        let action = Self.hintAction(hint, sectionId: section.id, state: state)
        Button(hint.menuTitle) { action?() }.disabled(action == nil)
      }
    }
    if bars != nil || hint != nil { Divider() }
    // The preset items (section presets D9, R3): each target is taken now, as the menu is built, and checked again
    // when the list opens and when a row is clicked.
    let targets = SectionPlace.allCases.compactMap { state.sectionPresetTarget(section.id, place: $0) }
    ForEach(targets, id: \.place) { target in
      Button(SectionPresets.menuTitle(target.place, name: target.name)) { state.openSectionPresets(target) }
    }
    // The variation submenu (D22): six items from the snapshot, a greyed one showing its reason; none for an older
    // snapshot or while following. Every target is taken now and checked again when chosen.
    let entries = SectionVariations.items(of: section)
    if !entries.isEmpty, !following {
      Menu(SectionVariations.submenuTitle(name: section.name)) {
        ForEach(entries, id: \.kind) { entry in
          let target = state.sectionVariationTarget(section.id, kind: entry.kind)
          Button(entry.title) { if let target { state.chooseSectionVariation(target) } }
            .disabled(!entry.enabled || target == nil)
        }
      }
    }
    if !targets.isEmpty || (!entries.isEmpty && !following) { Divider() }
    Button("Rename…") { beginRename(section) }
    Menu("Colour") {
      ForEach(0..<SectionStyle.colors.count, id: \.self) { index in
        Button(SectionStyle.names[index] + (index == section.colourIndex ? "  ✓" : "")) {
          state.send(command: ["cmd": "setSectionColour", "id": section.id, "colourIndex": index])
        }
      }
    }
    Divider()
    Button("Remove section") { state.send(command: ["cmd": "removeSection", "id": section.id]) }
  }

  // MARK: - Section presets

  /// The presentation of section `sectionId`'s Presets list (`ChordLabState.sectionPresets` while it is that
  /// section's), as the span's popover binds it: the popover presents one opening (`SectionPresetsShown`, identified by
  /// its serial) and hands it to its content, so the content always belongs to the opening shown. Closing it (Escape, a
  /// click outside) dismisses only the opening this binding was drawn for, never a later one (R11, R12; as the voicing
  /// popover's binding, `SequenceBarView.voicingPresented`). Static so the harness binds exactly this.
  static func presentation(_ sectionId: Int, state: ChordLabState) -> Binding<SectionPresetsShown?> {
    let drawn = state.sectionPresets.flatMap { $0.target.sectionId == sectionId ? $0 : nil }
    return Binding(get: { state.sectionPresets.flatMap { $0.target.sectionId == sectionId ? $0 : nil } },
                   set: { if $0 == nil, let drawn { MainActor.assumeIsolated { state.dismissSectionPresets(drawn) } } })
  }

  /// The list of the opening `shown`: its rows load into `shown` only while it is the open opening
  /// (`ChordLabState.loadPresetAtSection`), and its dismissal closes only `shown`. Static so the harness drives exactly
  /// this content.
  static func presetsList(_ shown: SectionPresetsShown, state: ChordLabState) -> PresetsPopoverView {
    PresetsPopoverView(target: shown) { MainActor.assumeIsolated { state.dismissSectionPresets(shown) } }
  }

  // MARK: - Rename

  private func renameField(_ section: SectionJSON) -> some View {
    TextField("Name", text: $draft)
      .textFieldStyle(.plain)
      .font(.system(size: Self.labelSize, weight: .medium))
      .foregroundStyle(.white)
      .focused($renameFocused)
      .onChange(of: draft) { _, now in
        let bounded = HarmonyText.boundedSectionName(now)
        if bounded != now { draft = bounded }
      }
      .onSubmit { commitRename(section) }
      .onExitCommand { cancelRename() }
      .onChange(of: renameFocused) { _, focused in
        if !focused { commitRename(section) }
      }
      .onDisappear { cancelRename() }
      .probeFrame("section.rename.\(section.id)")
      .accessibilityLabel("Section name")
  }

  private func beginRename(_ section: SectionJSON) {
    draft = section.name
    renamingId = section.id
    state.editingText = true
    DispatchQueue.main.async { renameFocused = true }   // the field exists on the next pass
  }

  /// Sends the new name if it is non-blank and differs; an unchanged or blank draft is a cancel.
  private func commitRename(_ section: SectionJSON) {
    guard renamingId == section.id else { return }
    renamingId = nil
    state.editingText = false
    let name = HarmonyText.boundedSectionName(draft.trimmingCharacters(in: .whitespacesAndNewlines))
    if !name.isEmpty && name != section.name {
      state.send(command: ["cmd": "renameSection", "id": section.id, "name": name])
    }
  }

  private func cancelRename() {
    guard renamingId != nil else { return }
    renamingId = nil
    state.editingText = false
  }
}

struct SectionsHeaderView_Previews: PreviewProvider {
  static var previews: some View {
    let layout = SequenceGeometry.layout(lengths: [4, 4, 2, 4], pxPerBeat: SequenceBarView.pxPerBeat)
    SectionsHeaderView(sections: [SectionJSON(id: 1, name: "Verse", colourIndex: 0, firstEventIndex: 0),
                                  SectionJSON(id: 2, name: "Chorus", colourIndex: 1, firstEventIndex: 2)],
                       layout: layout, width: 600)
      .environmentObject(ChordLabState(numParams: kNumParams))
      .padding().background(PaletteView.background)
  }
}
