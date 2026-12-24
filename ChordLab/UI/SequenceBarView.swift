import SwiftUI

/// The progression as a strip of blocks over a beat ruler, above the palette: one block per event,
/// `lengthBeats × pxPerBeat` wide, coloured by family, a ring instead of a fill when the chord has notes
/// outside the project key, labelled per the label mode, with the function dot at the top left and a
/// 2-pt tension strip along the bottom edge (the function colour at 40 %, brightened over `tension`/100
/// of the width). Resting the mouse on a block shows its tip (`BlockDetailView`: the voicing, the
/// tension and the engine's "why" against the previous chord; `HoverTip`). Everything drawn comes from
/// the snapshot, and every position comes from `SequenceGeometry`: the blocks, the ruler, the playhead and
/// the reorder arithmetic share one linear layout, so what is drawn is what is computed.
///
/// Editing, every step a command to the plugin (the snapshot it answers with redraws the strip):
/// - drop a palette cell anywhere on the strip → `appendChord` (the new-chord length, strip editing design D3);
/// - click a block → that block alone; ⇧-click → every block from the anchor to it; ⌘-click → toggles it
///   (`SelectionLogic.resolve`, D7); click the empty strip → none; ⌘A → every block. One `selectEvent` or
///   `selectEvents` each. The snapshot's `selectedEventIds` is the selection: every selected block wears the white
///   ring, the anchor (`selectedEventId`, which the suggestions strip, the relations and the large tension dot
///   follow) at full strength, the others at `groupRingOpacity`;
/// - Delete / Forward Delete → `removeChords` of the selection, and ⌘C ⌘X ⌘V ⌘D, through the key routes
///   (`ChordLabState.perform`); the block menu offers the same, on the selection when the block is part of it,
///   else on the block alone (`SelectionLogic.targets`), with Paste after inserting after that block;
/// - drag the handle at a block's right edge → `setLength`, snapped to quarter beats and clamped to
///   0.25…64, sent when the drag ends (the width follows the mouse meanwhile, as gesture state);
/// - drag a block sideways → `moveChord` to the index its centre lands on, sent when the drag ends
///   (only the dragged block moves meanwhile). Both drags act on the block under the mouse alone; a selection
///   it belongs to stays selected, and a block outside the selection becomes the selection when its drag starts;
/// - click the "v" badge at a block's bottom right → the voicing popover (`VoicingPopoverView`:
///   the notes, each movable by an octave, inversion, octave, Auto); right-click a block → the block menu (Copy, Cut,
///   Paste after, Duplicate, Remove), then "Try another chord…" (the alternatives list, `AlternativesPopoverView`, hung
///   on a presenter with the block's bounds), then the voicing choices and "Voicing…" for the popover. A chord with its
///   own voicing wears a "manual" badge at the top right.
/// Where each block is in the strip's viewport is kept in `ChordLabState.stripFrames`, and a chord that a hint about
/// keeping a note opens the list on is scrolled into view first (`ChordLabState.alternativesScroll`; keep a note plan
/// D23).
/// The sections (P2-D6) sit in a header row above the blocks (`SectionsHeaderView`, in the same scroll
/// and geometry), and a thin line through the block row marks each section's start.
///
/// Both drags measure their translation in the `.global` space. In the block's own space the handle, which
/// sits at the trailing edge of a block whose width follows the drag, moved the space each next translation
/// was measured in (the flicker of the first Live session); and a space attached to the strip is no better,
/// because shortening the last block shrinks the scrolled content and, with the strip scrolled to its right
/// end, the clamped scroll offset moves the content under the mouse, which would feed back into the length.
/// The window does not move during a drag. That same clamping would still slide the strip under a resize
/// (the length right, the handle no longer under the mouse), so while a handle is dragged the content keeps
/// its width from before the drag, with trailing space for what the block gave up. The handle's hit target
/// is `handleHitWidth` (14 pt) wide on a block of 28 pt or more, around a `handleWidth` bar, and the voicing
/// badge and "manual" text keep clear of it; a block drag starts only after `moveThreshold` (8 pt), so a
/// slightly missed handle press does not slide the block. The drag in progress lives in `@GestureState`, which SwiftUI resets when the gesture
/// ends and when it is cancelled, so no block is left at a dragged length or offset. One cursor rule: the
/// resize cursor shows while a handle is under the mouse or a resize is in progress, pushed and popped
/// exactly once each way (`setResizeCursor`), and popped when the bar goes away.
///
/// Between the header and the blocks, an 18-pt strip draws the progression's tension as a curve: a point
/// per chord at its block's centre (`SequenceGeometry.tensionPoints`), tension 0 at the bottom and 100 at
/// the top, straight neutral segments between the points and a function-coloured dot on each (larger on
/// the selected chord). It follows a block being resized or dragged, takes no clicks and is hidden from
/// accessibility (the block's hover tip shows the tension); with any chord lacking a tension (an older
/// plug-in build) nothing is drawn there.
/// Undo/redo are the key bar's buttons, and ⌘Z / ⇧⌘Z through the key routes.
///
/// The playhead (`state.playhead`, ~15 Hz from the plug-in) is a 2-pt line at the position's beat, folded
/// into the progression when it loops; the block sounding there is drawn brighter. Hidden while the
/// progression is not playing (transport stopped or Follow Live off), before beat 0, with no progression,
/// or past the end when the loop is off. Both are small views of their own (`StripPlayhead`, `StripSoundingFill`)
/// that observe the playhead's store: this view's body must not run on a push, or a block's open menu is built
/// anew fifteen times a second and its submenus never open.
struct SequenceBarView: View {
  @EnvironmentObject var state: ChordLabState
  /// The harness's probe (nil in the plug-in): `block` reports each run to it.
  @Environment(\.frameProbe) private var probe
  @AppStorage(LabelMode.storageKey) private var labelMode = LabelMode.defaultMode

  static let pxPerBeat: CGFloat = 24
  /// The space left and right of the scrolled content.
  static let sidePadding: CGFloat = 4
  static let height: CGFloat = 132   // header 20 + curve 18 + blocks 56 + ruler 20 + 3 gaps + 12 padding
  static let blockHeight: CGFloat = 56
  static let rulerHeight: CGFloat = 20
  static let handleWidth: CGFloat = 6
  /// The handle's hit target, wider than the bar drawn in it (narrower on a narrow block).
  static let handleHitWidth: CGFloat = 14
  /// How far a press on a block must travel before it becomes a move.
  static let moveThreshold: CGFloat = 8
  static let snapBeats = 0.25
  static let lengthRange = 0.25...64.0   // kMinLengthBeats...kMaxLengthBeats
  static let cornerRadius: CGFloat = 6
  static let dotSize: CGFloat = 6
  static let tensionStripHeight: CGFloat = 2
  /// The tension curve's strip above the blocks, and its dots (the selected chord's is larger).
  static let curveHeight: CGFloat = 18
  static let curveDotSize: CGFloat = 4
  static let curveSelectedDotSize: CGFloat = 6
  /// Vertical spacing between the header, the curve, the blocks and the ruler.
  static let rowSpacing: CGFloat = 2
  /// The ring's strength on a selected block that is not the anchor (the anchor's is full).
  static let groupRingOpacity = 0.6

  /// A resize in progress: the handle of `id` is being dragged and the block shows `lengthBeats`.
  /// `startEndX` is the progression's end before the drag, captured on its first update: the strip keeps
  /// its content at least that wide until the drag ends (see `body`).
  struct Resize: Equatable {
    let id: Int
    var lengthBeats: Double
    var startEndX: CGFloat
  }

  /// A reorder in progress: block `id` is drawn `offset` points from its place.
  struct Move: Equatable {
    let id: Int
    var offset: CGFloat
  }

  /// A block's identity in the scroll view (keep a note plan D23): a type of its own, since the section lines and the
  /// alternatives' presenter are identified by bare integers in the same content.
  struct BlockScrollId: Hashable {
    let eventId: Int
  }

  /// The strip's viewport as a coordinate space: a block's frame in it says whether the block can be seen.
  static let viewportSpace = "chordlab.sequenceBar.viewport"

  @GestureState private var resize: Resize?
  @GestureState private var move: Move?
  /// The block whose handle is under the mouse, if any: suppresses its tip and asks for the resize cursor.
  @State private var handleHovered: Int?
  /// Whether this bar has pushed the resize cursor (and owes the one pop).
  @State private var resizeCursorPushed = false
  /// The open voicing popover, if any: its block, and the document lineage it was opened on (`VoicingActions.open`).
  @State private var voicingPopover: VoicingOpening?
  private var voicingPopoverId: Int? { voicingPopover?.eventId }
  @State private var dropTargeted = false

  private var events: [EventJSON] { state.snapshot?.events ?? [] }
  private var sections: [SectionJSON] { state.snapshot?.sections ?? [] }
  /// The document's meter (nil from an older plug-in build: 4/4).
  private var meter: MeterJSON? { state.snapshot?.meter }

  /// The store's live selection as the last snapshot reported it: every selected block in strip order (an older
  /// plug-in reports the anchor alone), and the anchor among them.
  private var selection: [Int] { state.snapshot?.selection ?? [] }
  private var selectedEventId: Int? { state.snapshot?.selectedEventId }

  /// The progression's end and loop, what `Playhead.beat` folds the transport's position with (no snapshot: no
  /// progression, so no playhead).
  private var endBeat: Double { state.snapshot?.endBeat ?? 0 }
  private var loops: Bool { state.snapshot?.progressionLoop ?? false }

  var body: some View {
    GeometryReader { geometry in
      // The layout of what is drawn: the snapshot's lengths, except for a block being resized, which
      // follows the mouse. The ruler's end marker and the content width follow it too.
      let layout = SequenceGeometry.layout(lengths: events.map(displayedLength), pxPerBeat: Self.pxPerBeat)
      // Room for the progression plus a bar of the meter to drop into; never narrower than the strip. While a
      // handle is dragged the content also keeps its width from before the drag (trailing space for what
      // the shortened block gave up): content that shrank under a strip scrolled to its right end would
      // make the scroll view clamp its offset and slide the strip, so the handle would leave the mouse.
      // The space goes with the gesture state when the drag ends or is cancelled.
      let keptEndX = max(layout.endX, resize?.startEndX ?? 0)
      // The strip's own width less the content's side padding: content any wider than the strip could be scrolled by
      // the difference and rest there, with the first block's edge cut off.
      let contentWidth = SequenceGeometry.contentWidth(visible: geometry.size.width - 2 * Self.sidePadding, endX: keptEndX,
                                                       slackBeats: RulerMarks.barBeats(meter), pxPerBeat: Self.pxPerBeat)
      ScrollViewReader { scroller in
        ScrollView(.horizontal) {
          ZStack(alignment: .topLeading) {
            VStack(alignment: .leading, spacing: Self.rowSpacing) {
              SectionsHeaderView(sections: sections, layout: layout, width: contentWidth)
              tensionCurve(layout: layout, width: contentWidth)
              ZStack(alignment: .leading) {
                Color.clear
                  .frame(width: contentWidth, height: Self.blockHeight)
                  .contentShape(Rectangle())
                  .onTapGesture {                                // click the empty strip: deselect
                    state.targetChords()
                    state.select(.none)
                  }
                HStack(spacing: 0) {
                  ForEach(Array(events.enumerated()), id: \.element.id) { index, event in
                    block(event, frame: layout.frames[index])
                      .probeFrame("block.\(event.id)")
                      .onGeometryChange(for: CGRect.self) { $0.frame(in: .named(Self.viewportSpace)) } action: {
                        state.stripFrames.frames[event.id] = $0
                      }
                      .onDisappear { state.stripFrames.frames[event.id] = nil }
                      .id(BlockScrollId(eventId: event.id))
                  }
                }
                alternativesPresenter(layout: layout)
                ForEach(sections.filter { $0.firstEventIndex > 0 && layout.frames.indices.contains($0.firstEventIndex) }) { section in
                  Rectangle()
                    .fill(Color.white.opacity(0.55))
                    .frame(width: 1, height: Self.blockHeight)
                    .offset(x: layout.frames[section.firstEventIndex].x)
                    .allowsHitTesting(false)
                    .accessibilityHidden(true)
                }
                if events.isEmpty {
                  Text("Drag chords here")
                    .foregroundStyle(.gray)
                    .frame(width: geometry.size.width, height: Self.blockHeight)
                    .allowsHitTesting(false)
                }
              }
              ruler(width: contentWidth, endX: layout.endX)
            }
            StripPlayhead(playhead: state.playhead, endBeat: endBeat, loop: loops,
                          height: SectionsHeaderView.height + Self.curveHeight + Self.blockHeight + Self.rulerHeight
                                  + 3 * Self.rowSpacing)
          }
          .padding(.vertical, 6)
          .padding(.horizontal, Self.sidePadding)
        }
        .coordinateSpace(name: Self.viewportSpace)
        .onGeometryChange(for: CGSize.self) { $0.size } action: { state.stripFrames.viewport = $0 }
        .onChange(of: state.alternativesScroll) { _, wanted in
          // A hint's chord, before its list opens: at once, not animated, no further than it takes; one wider than the
          // strip by its leading edge, since it could show its middle already.
          guard let wanted, let index = events.firstIndex(where: { $0.id == wanted.eventId }),
                layout.frames.indices.contains(index) else { return }
          scroller.scrollTo(BlockScrollId(eventId: wanted.eventId),
                            anchor: layout.frames[index].width > geometry.size.width ? .leading : nil)
        }
      }
    }
    .frame(height: Self.height)
    .background(RoundedRectangle(cornerRadius: 8).fill(Color.white.opacity(0.04)))
    .overlay(
      RoundedRectangle(cornerRadius: 8)
        .strokeBorder(Color.white.opacity(dropTargeted ? 0.8 : 0.12), lineWidth: dropTargeted ? 2 : 1))
    .dropDestination(for: ChordRef.self) { refs, _ in
      guard let ref = refs.first else { return false }
      state.send(command: ["cmd": "appendChord", "root": ref.root, "type": ref.type])
      return true
    } isTargeted: { dropTargeted = $0 }
    .onChange(of: wantsResizeCursor) { _, on in setResizeCursor(on) }
    .onDisappear {
      setResizeCursor(false)
      state.stripFrames.empty()
    }
    .onChange(of: state.snapshot) { _, snapshot in
      // The voicing popover belongs to a chord: removed or undone away, the popover goes with it.
      if let id = voicingPopoverId, snapshot?.events.contains(where: { $0.id == id }) != true {
        voicingPopover = nil
      }
    }
    // Another document (a state load): the popover goes too, even when the new one reuses its chord's id.
    .onChange(of: state.clipboardToken) { voicingPopover = nil }
    .accessibilityLabel("Progression")
  }

  // MARK: - Geometry (SequenceGeometry, with this view's constants)

  /// The strip's layout for `events` at the snapshot's lengths: what the ruler, the playhead and the
  /// reorder arithmetic agree on.
  static func layout(events: [EventJSON], pxPerBeat: CGFloat = pxPerBeat) -> SequenceGeometry.Layout {
    SequenceGeometry.layout(lengths: events.map(\.lengthBeats), pxPerBeat: pxPerBeat)
  }

  /// `lengthBeats` after dragging its handle by `dx` points.
  static func resizedLength(_ lengthBeats: Double, by dx: CGFloat) -> Double {
    SequenceGeometry.resizedLength(lengthBeats, by: dx, pxPerBeat: pxPerBeat, snap: snapBeats, range: lengthRange)
  }

  /// The length a block is drawn with: the resize in progress if it is this block's, else the snapshot's.
  private func displayedLength(_ event: EventJSON) -> Double {
    if let resize = resize, resize.id == event.id { return resize.lengthBeats }
    return event.lengthBeats
  }

  // MARK: - Tension curve

  /// The curve strip, `width` wide and `curveHeight` tall in the blocks' coordinates: the points come from
  /// the same layout as the blocks (a resize in progress included), the dragged block's point moves with
  /// it, and the band is inset by half the selected dot so no dot is clipped at 0 or 100.
  private func tensionCurve(layout: SequenceGeometry.Layout, width: CGFloat) -> some View {
    let events = self.events
    let selected = selectedEventId
    let move = self.move
    let points = SequenceGeometry.tensionPoints(tensions: events.map(\.tension), in: layout,
                                                height: Self.curveHeight, inset: Self.curveSelectedDotSize / 2)?
      .enumerated().map { index, point in
        move?.id == events[index].id ? CGPoint(x: point.x + (move?.offset ?? 0), y: point.y) : point
      }
    return Canvas { context, _ in
      guard let points else { return }
      if points.count > 1 {
        var line = Path()
        line.addLines(points)
        context.stroke(line, with: .color(.white.opacity(0.45)),
                       style: StrokeStyle(lineWidth: 1.25, lineCap: .round, lineJoin: .round))
      }
      for (point, event) in zip(points, events) {
        let size = event.id == selected ? Self.curveSelectedDotSize : Self.curveDotSize
        let dot = Path(ellipseIn: CGRect(x: point.x - size / 2, y: point.y - size / 2, width: size, height: size))
        context.fill(dot, with: .color(FunctionStyle.color(event.function)))
      }
    }
    .frame(width: width, height: Self.curveHeight)
    .allowsHitTesting(false)
    .accessibilityHidden(true)
  }

  // MARK: - Blocks

  /// One block, exactly `frame.width` wide: the hairline between neighbours is inset inside that frame,
  /// never added to it, so the HStack lands every block where the layout says.
  private func block(_ event: EventJSON, frame: SequenceGeometry.BlockFrame) -> some View {
    probe?.ran("strip.block")
    let color = PaletteCellView.color(family: event.family ?? "Other")
    let filled = (event.outOfKey ?? []).isEmpty
    let selected = selection.contains(event.id)
    let isAnchor = selectedEventId == event.id
    let moving = move?.id == event.id
    let offset = moving ? (move?.offset ?? 0) : 0
    return ZStack {
      if filled {
        RoundedRectangle(cornerRadius: Self.cornerRadius).fill(color)
      } else {
        RoundedRectangle(cornerRadius: Self.cornerRadius).strokeBorder(color, lineWidth: 2)
      }
      StripSoundingFill(playhead: state.playhead, endBeat: endBeat, loop: loops, eventId: event.id,
                        startBeat: event.startBeat, lengthBeats: event.lengthBeats, opacity: filled ? 0.25 : 0.15)
      if selected {
        RoundedRectangle(cornerRadius: Self.cornerRadius)
          .strokeBorder(Color.white.opacity(isAnchor ? 1 : Self.groupRingOpacity), lineWidth: 2)
      }
      labels(event)
      FunctionDot(function: event.function, size: Self.dotSize)
        .frame(maxWidth: .infinity, maxHeight: .infinity, alignment: .topLeading)
        .padding(4)
      if event.manualVoicing == true {
        Text("manual")
          .font(.system(size: 8)).foregroundStyle(.white.opacity(0.75))
          .frame(maxWidth: .infinity, maxHeight: .infinity, alignment: .topTrailing)
          .padding(.top, 3).padding(.trailing, Self.handleHitWidth + 3)
          .accessibilityHidden(true)
      }
      tensionStrip(event, width: frame.width)
        .frame(maxWidth: .infinity, maxHeight: .infinity, alignment: .bottom)
    }
    .padding(.horizontal, 0.5)
    .frame(width: frame.width, height: Self.blockHeight)
    .clipped()
    .overlay(alignment: .trailing) { handle(event, selected: selected, blockWidth: frame.width) }
    .overlay(alignment: .bottomTrailing) { voicingBadge(event, blockWidth: frame.width) }
    .contentShape(Rectangle())
    .onTapGesture { click(event) }
    .gesture(moveGesture(event))
    .hoverTip(id: "event-\(event.id)",
              suppressed: moving || resize?.id == event.id || voicingPopoverId == event.id || handleHovered == event.id) {
      BlockDetailView(event: event, snapshot: state.snapshot)
    }
    .popover(isPresented: voicingPresented(event), arrowEdge: .bottom) {
      // Closed already ("" is no document's lineage): what is still on screen while it goes away sends nothing.
      VoicingPopoverView(eventId: event.id, openedOn: voicingPopover?.lineage ?? "").environmentObject(state).padding(12)
    }
    .contextMenu { blockMenu(event) }
    .offset(x: offset)
    .zIndex(moving ? 1 : 0)
    .opacity(moving ? 0.85 : 1)
    .accessibilityElement(children: .ignore)
    .accessibilityLabel(ChordSymbol.spokenName(symbol: event.symbol, type: event.type) +
                        ", \(event.lengthBeats.formatted()) beats" + (selected ? ", selected" : ""))
  }

  /// The 2-pt strip along the bottom edge: the function colour at 40 % over the whole width, at full
  /// strength over `tension`/100 of it (so 0 is a dim line, 100 a bright one). Nothing without a tension
  /// (an older plug-in build).
  private func tensionStrip(_ event: EventJSON, width: CGFloat) -> some View {
    let color = FunctionStyle.color(event.function)
    return ZStack(alignment: .leading) {
      if let tension = event.tension {
        Rectangle().fill(color.opacity(0.4))
        Rectangle().fill(color).frame(width: width * HarmonyText.tensionFraction(tension))
      }
    }
    .frame(height: Self.tensionStripHeight)
    .padding(.horizontal, Self.cornerRadius / 2)   // inside the rounded corners
    .accessibilityHidden(true)
  }

  private func labels(_ event: EventJSON) -> some View {
    VStack(spacing: 1) {
      if labelMode != .numerals {
        Text(ChordSymbol.glyphs(event.symbol)).font(.system(size: 13, weight: .medium))
      }
      if labelMode != .names {
        Text(PaletteCellView.numeralLabel(roman: event.roman, function: event.function, labelMode: labelMode))
          .font(.system(size: 11)).opacity(labelMode == .both ? 0.85 : 1)
      }
    }
    .foregroundStyle(.white)
    .lineLimit(1)
    .minimumScaleFactor(0.6)
    .padding(.horizontal, 4)
    .padding(.trailing, Self.handleWidth)
  }

  /// Whether `event`'s voicing popover is open; closing it (the popover dismissing itself) clears the id.
  private func voicingPresented(_ event: EventJSON) -> Binding<Bool> {
    Binding(get: { voicingPopoverId == event.id },
            set: { if !$0 && voicingPopoverId == event.id { voicingPopover = nil } })
  }

  /// The "v" badge at the bottom right, left of the handle's hit target, when the block is wide enough to
  /// hold it. A child of the block, so its click wins over the block's tap and move gestures. It is in a
  /// later overlay than the handle, so it would win the handle's clicks where they overlap: hence the
  /// clearance.
  @ViewBuilder private func voicingBadge(_ event: EventJSON, blockWidth: CGFloat) -> some View {
    if event.inversion != nil && blockWidth >= 40 {
      let drawn = state.clipboardToken
      Button { openVoicing(event, drawn: drawn) } label: {
        Text("v")
          .font(.system(size: 9, weight: .semibold))
          .foregroundStyle(.white.opacity(voicingPopoverId == event.id ? 1 : 0.7))
          .frame(width: 13, height: 13)
          .background(RoundedRectangle(cornerRadius: 3).fill(Color.black.opacity(0.35)))
      }
      .buttonStyle(.plain)
      .padding(.trailing, Self.handleHitWidth + 2)
      .padding(.bottom, Self.tensionStripHeight + 3)
      .help("Inversion and octave")
      .accessibilityLabel("Voicing of " + ChordSymbol.spokenName(symbol: event.symbol, type: event.type))
    }
  }

  /// The block menu (D7): Copy, Cut, Paste after, Duplicate and Remove, on the selection when the block is part of
  /// it, else on the block alone (Paste after goes right after this block, disabled while the pasteboard holds no
  /// ChordLab chords), then "Try another chord…" (try another chord D14), then the voicing choices.
  @ViewBuilder private func blockMenu(_ event: EventJSON) -> some View {
    let targets = SelectionLogic.targets(block: event.id, selection: selection)
    let count = targets.count > 1 ? " \(targets.count) chords" : ""
    // Each action first targets the chords (a right-click on the strip is a press on it), so the keys that follow
    // (a ⌘V after Cut) act on the chords, not on the notes a roll click targeted before.
    Button("Copy" + count) { state.targetChords(); state.copyChords(targets) }
    Button("Cut" + count) { state.targetChords(); state.cutChords(targets) }
    Button("Paste after") {
      state.targetChords()
      state.pasteChords(at: (events.firstIndex { $0.id == event.id } ?? events.count - 1) + 1)
    }
    .disabled(!state.canPaste)
    Button("Duplicate" + count) { state.targetChords(); state.duplicateChords(targets) }
    Button(targets.count > 1 ? "Remove" + count : "Remove chord") {
      state.targetChords()
      state.send(command: ClipboardChords.removeCommand(targets))
    }
    Divider()
    alternativesItem(event)
    if event.inversion != nil {
      Divider()
      voicingMenu(event)
    }
  }

  /// The block menu's "Try another chord…" (try another chord D14, D15): the target (the event, its chord, the key, the
  /// lineage, the progression octave) is captured while the menu is built and the list opens through
  /// `ChordLabState.openAlternatives`, which checks it again. Disabled, as "Try another chord (select one chord)", while more than one chord is selected, the
  /// clicked block inside the selection or not; its action then does nothing.
  @ViewBuilder private func alternativesItem(_ event: EventJSON) -> some View {
    let item = state.alternativesMenuItem
    let target = state.alternativesTarget(eventId: event.id)
    Button(item.title) {
      guard let target else { return }
      MainActor.assumeIsolated { state.openAlternatives(target) }
    }
    .disabled(!item.enabled)
  }

  /// The presentation of opening `serial` (`ChordLabState.presentedAlternatives` while it is that opening), as its
  /// presenter's popover binds it: the popover presents one opening (identified by its serial) and hands it to its
  /// content, so the content always belongs to the opening shown. Both reading and closing (Escape, a click outside)
  /// keep to opening `serial`, taken from the presenter before its presentation, never a later one (D15; review round 1,
  /// finding 4). Static so the harness binds exactly this.
  static func alternativesPresentation(state: ChordLabState, serial: Int) -> Binding<AlternativesOpening?> {
    Binding(get: { state.presentedAlternatives.flatMap { $0.serial == serial ? $0 : nil } },
            set: { if $0 == nil { MainActor.assumeIsolated { state.dismissAlternatives(serial: serial) } } })
  }

  /// The alternatives list's presenter (D15): a clear, non-hit-testing view with the target block's bounds in the block
  /// row, placed by leading padding so its own frame (its probe, the popover's anchor) is the block's, carrying the
  /// list's popover; never a second `.popover` on the block, which carries the voicing popover. There while an opening
  /// exists and its block is drawn; its going away (the anchor gone) dismisses that opening only.
  @ViewBuilder private func alternativesPresenter(layout: SequenceGeometry.Layout) -> some View {
    if let opening = state.alternatives, let index = events.firstIndex(where: { $0.id == opening.target.eventId }),
       layout.frames.indices.contains(index), layout.frames[index].width > 0 {
      let frame = layout.frames[index]
      let serial = opening.serial
      Color.clear
        .frame(width: frame.width, height: Self.blockHeight)
        .allowsHitTesting(false)
        .accessibilityHidden(true)
        .probeFrame("alternatives.presenter")
        .popover(item: Self.alternativesPresentation(state: state, serial: serial), arrowEdge: .bottom) { shown in
          AlternativesPopoverView(opening: shown).environmentObject(state).id(shown.serial)
        }
        .onDisappear { MainActor.assumeIsolated { state.dismissAlternatives(serial: serial) } }
        .padding(.leading, frame.x)
        .id(serial)
    }
  }

  /// The voicing choices: the voicing popover, the inversions and octaves directly, Auto, and Transpose all
  /// chords (the whole sequence by a semitone, or by an octave: `octaveItem`, under a greyed line that says where the
  /// chords are when that is not the normal octave). The popover's opening, the inversions, octaves and Auto go through
  /// `VoicingActions`, as the popover's controls do, with the document lineage read while the menu is built.
  @ViewBuilder private func voicingMenu(_ event: EventJSON) -> some View {
    let drawn = state.clipboardToken
    Button("Voicing…") { state.targetChords(); openVoicing(event, drawn: drawn) }
    Menu("Inversion") {
      ForEach(0..<max(1, event.voicing.count), id: \.self) { inversion in
        Button(VoicingPopoverView.inversionName(inversion) + ((event.inversion ?? 0) == inversion ? "  ✓" : "")) {
          state.targetChords()
          VoicingActions.setInversion(inversion, eventId: event.id, drawn: drawn, state: state)
        }
      }
    }
    Menu("Octave") {
      ForEach([1, 0, -1], id: \.self) { octave in
        Button(HarmonyText.octaveLabel(octave) + ((event.octave ?? 0) == octave ? "  ✓" : "")) {
          state.targetChords()
          VoicingActions.setOctave(octave, eventId: event.id, drawn: drawn, state: state)
        }
      }
    }
    Button("Auto voicing") {
      state.targetChords()
      VoicingActions.auto(eventId: event.id, drawn: drawn, state: state)
    }
    .disabled(!VoicingReset.isAvailable(manual: event.manualVoicing, inversion: event.inversion, octave: event.octave))
    // Every chord in the sequence, not just this one (one undo step each).
    Menu("Transpose all chords") {
      Button("Up a semitone") { state.targetChords(); state.send(command: ["cmd": "transposeProgression", "semitones": 1]) }
      Button("Down a semitone") { state.targetChords(); state.send(command: ["cmd": "transposeProgression", "semitones": -1]) }
      Divider()
      if let status = ProgressionOctaveMenu.status(in: state.snapshot) {
        Button(status) {}.disabled(true)
      }
      octaveItem(ProgressionOctaveMenu.upTitle, direction: 1, drawn: drawn)
      octaveItem(ProgressionOctaveMenu.downTitle, direction: -1, drawn: drawn)
    }
  }

  /// One step of the progression octave in `direction` (-1 or 1), greyed at that end of the range. Sends nothing when
  /// the document's lineage is no longer `drawn`, the one the menu was built on (`ProgressionOctaveMenu.command`).
  private func octaveItem(_ title: String, direction: Int, drawn: String) -> some View {
    Button(title) {
      guard let command = ProgressionOctaveMenu.command(direction: direction, drawn: drawn,
                                                        current: state.clipboardToken) else { return }
      state.targetChords()
      state.send(command: command)
    }
    .disabled(!ProgressionOctaveMenu.isEnabled(direction: direction, in: state.snapshot))
  }

  /// Opens the voicing popover on `event` from a control drawn for the lineage `drawn`, or does nothing
  /// (`VoicingActions.open`).
  private func openVoicing(_ event: EventJSON, drawn: String) {
    if let opening = VoicingActions.open(eventId: event.id, drawn: drawn, state: state) { voicingPopover = opening }
  }

  /// The grab handle at the right edge: a `handleWidth` bar drawn inside a `handleHitWidth` target (the
  /// target extends inward over the block; narrower on a narrow block). A child of the block, so its
  /// gesture wins over the block's move gesture. Hovering it suppresses the block's tip (so the tip never
  /// sits where the mouse is about to press) and asks for the resize cursor.
  private func handle(_ event: EventJSON, selected: Bool, blockWidth: CGFloat) -> some View {
    let width = min(Self.handleWidth, max(2, blockWidth / 2))
    let hit = min(Self.handleHitWidth, max(width, blockWidth / 2))
    return RoundedRectangle(cornerRadius: 2)
      .fill(Color.white.opacity(selected || resize?.id == event.id ? 0.6 : 0.25))
      .frame(width: width, height: Self.blockHeight - 16)
      .frame(width: hit)
      .contentShape(Rectangle())
      .gesture(resizeGesture(event))
      .onHover { over in
        if over { handleHovered = event.id } else if handleHovered == event.id { handleHovered = nil }
      }
      .onDisappear { if handleHovered == event.id { handleHovered = nil } }
      .accessibilityHidden(true)
  }

  /// One cursor rule: the resize cursor while a handle is under the mouse or a resize is in progress,
  /// pushed and popped exactly once each way, and popped when the bar goes away.
  private var wantsResizeCursor: Bool { handleHovered != nil || resize != nil }

  private func setResizeCursor(_ on: Bool) {
    guard on != resizeCursorPushed else { return }
    if on { NSCursor.resizeLeftRight.push() } else { NSCursor.pop() }
    resizeCursorPushed = on
  }

  // MARK: - Gestures

  /// A click on a block (D7): the click's modifiers decide (`SelectionLogic.resolve`); the store gets the
  /// result in one command, and the snapshot it answers with draws the rings. A chord removed or undone away is
  /// dropped from the selection by the store itself.
  private func click(_ event: EventJSON) {
    state.targetChords()   // a press on the strip: the keys act on the chords (tracks design D15 "Keyboard")
    state.select(SelectionLogic.resolve(click: event.id, modifiers: Self.clickModifiers(), ids: events.map(\.id),
                                        current: selection, anchor: selectedEventId))
  }

  /// The modifiers held at this moment (a tap gesture reports none of its own on macOS).
  private static func clickModifiers() -> ClickModifiers {
    let flags = NSEvent.modifierFlags.intersection(.deviceIndependentFlagsMask)
    return ClickModifiers(shift: flags.contains(.shift), command: flags.contains(.command))
  }

  /// `event` alone, as the anchor (a drag starting on a block outside the selection).
  private func select(_ event: EventJSON) {
    state.targetChords()
    state.select(StripSelection(ids: [event.id], anchor: event.id))
  }

  /// The handle drag. `.global`: see the header (neither the handle nor the strip's scrolling may move the
  /// space the translation is measured in).
  private func resizeGesture(_ event: EventJSON) -> some Gesture {
    DragGesture(minimumDistance: 1, coordinateSpace: .global)
      .updating($resize) { value, state, _ in
        let startEndX = state?.startEndX ?? Self.layout(events: events).endX
        state = Resize(id: event.id, lengthBeats: Self.resizedLength(event.lengthBeats, by: value.translation.width),
                       startEndX: startEndX)
      }
      .onChanged { _ in
        state.targetChords()
        if !selection.contains(event.id) { select(event) }
      }
      .onEnded { value in
        let length = Self.resizedLength(event.lengthBeats, by: value.translation.width)
        if length != event.lengthBeats {
          state.send(command: ["cmd": "setLength", "id": event.id, "lengthBeats": length])
        }
      }
  }

  /// The block drag, in `.global` space for the same reason, from `moveThreshold`.
  private func moveGesture(_ event: EventJSON) -> some Gesture {
    DragGesture(minimumDistance: Self.moveThreshold, coordinateSpace: .global)
      .updating($move) { value, state, _ in state = Move(id: event.id, offset: value.translation.width) }
      .onChanged { _ in
        state.targetChords()
        if !selection.contains(event.id) { select(event) }
      }
      .onEnded { value in
        let events = self.events
        guard let from = events.firstIndex(where: { $0.id == event.id }) else { return }
        let target = SequenceGeometry.targetIndex(from: from, droppedBy: value.translation.width,
                                                  in: Self.layout(events: events))
        if target != from {
          state.send(command: ["cmd": "moveChord", "id": event.id, "index": target])
        }
      }
  }

  // MARK: - Ruler

  /// A tick per pulse of the meter (`RulerMarks`: beats in 4/4 and 3/4, dotted quarters in 6/8, eighths in
  /// 7/8), taller on bar lines with the bar number beside them, and a line where the progression ends
  /// (`endX`, from the same layout as the blocks).
  private func ruler(width: CGFloat, endX: CGFloat) -> some View {
    let shown = FeelOptions.currentMeter(meter)
    return Canvas { context, size in
      for mark in RulerMarks.marks(num: shown.num, den: shown.den, totalBeats: Double(size.width / Self.pxPerBeat)) {
        let x = SequenceGeometry.x(ofBeat: mark.beat, pxPerBeat: Self.pxPerBeat) + 0.5
        var tick = Path()
        tick.move(to: CGPoint(x: x, y: 0))
        tick.addLine(to: CGPoint(x: x, y: mark.isBarStart ? 9 : 4))
        context.stroke(tick, with: .color(.white.opacity(mark.isBarStart ? 0.6 : 0.3)), lineWidth: 1)
        if let bar = mark.bar {
          context.draw(Text("\(bar)").font(.system(size: 9)).foregroundStyle(.white.opacity(0.6)),
                       at: CGPoint(x: x + 3, y: 10), anchor: .topLeading)
        }
      }
      if endX > 0 {
        let x = endX + 0.5
        var end = Path()
        end.move(to: CGPoint(x: x, y: 0))
        end.addLine(to: CGPoint(x: x, y: size.height))
        context.stroke(end, with: .color(.white.opacity(0.5)), style: StrokeStyle(lineWidth: 1, dash: [2, 2]))
      }
    }
    .frame(width: width, height: Self.rulerHeight)
    .accessibilityHidden(true)
  }
}

/// A block's hover tip: symbol and numeral, family and function word, the voicing that sounds (note
/// names, C4 = MIDI 60) with one line on how it was chosen (`HarmonyText.voicingStatus`: the stored
/// inversion and octave only when they are what sounds), the tension bar, then the engine's "why"
/// against the previous chord: its
/// sentence (`why.text`; "first chord" on the first block) and the reason chips (`HarmonyText.whyChips`).
/// Lines whose field an older plug-in build does not send are omitted.
struct BlockDetailView: View {
  let event: EventJSON
  private let isFirst: Bool
  private let voiceLeading: VoiceLeadingOptions

  init(event: EventJSON, snapshot: Snapshot?) {
    self.event = event
    isFirst = snapshot?.events.first?.id == event.id
    voiceLeading = VoiceLeadingOptions.current(in: snapshot)
  }

  var body: some View {
    VStack(alignment: .leading, spacing: 6) {
      HStack(alignment: .firstTextBaseline, spacing: 10) {
        Text(ChordSymbol.glyphs(event.symbol)).font(.title2.weight(.semibold))
        Text(ChordSymbol.glyphs(event.roman)).font(.title3).foregroundStyle(.secondary)
      }
      HStack(spacing: 6) {
        Text(event.family ?? "").font(.callout).foregroundStyle(.secondary)
        if let word = HarmonyText.functionWord(event.function) {
          FunctionDot(function: event.function)
          Text(word).font(.callout).foregroundStyle(.secondary)
        }
      }
      let notes = HarmonyText.voicingText(event.voicing, names: event.voicingNames)
      Text(notes).font(.body.monospacedDigit())
        .probeFrame("blockDetail.notes", text: notes)
      if let inversion = event.inversion, let octave = event.octave {
        let status = HarmonyText.voicingStatus(inversion: inversion, octave: octave, manual: event.manualVoicing ?? false,
                                              isFirst: isFirst, voiceLeading: voiceLeading, bass: event.voicing.first,
                                              bassName: event.voicingNames?.first)
        Text(status)
          .font(.caption).foregroundStyle(.secondary)
          .probeFrame("blockDetail.voicing.\(status)")
      }
      if let tension = event.tension {
        TensionBar(tension: tension, function: event.function)
      }
      if event.function != nil {   // a Phase 2 snapshot: `why` is null on the first event, never absent
        Divider()
        Text(HarmonyText.whyHeadline(event.why)).font(.callout)
          .fixedSize(horizontal: false, vertical: true)
        let chips = HarmonyText.whyChips(event.why)
        if !chips.isEmpty {
          ChipRow(chips: chips)
        }
      }
    }
    .frame(minWidth: 160, maxWidth: 300, alignment: .leading)
  }
}

struct SequenceBarView_Previews: PreviewProvider {
  static var previews: some View {
    SequenceBarView().environmentObject(ChordLabState(numParams: kNumParams))
      .padding().background(PaletteView.background).frame(width: 900)
  }
}

/// The strip's playhead: a 2-pt white line at the transport's beat (`Playhead.beat`), over the strip's rows. The one
/// view of the line that observes the playhead's store, so a push moves it and runs no other body.
private struct StripPlayhead: View {
  @ObservedObject var playhead: PlayheadStore
  let endBeat: Double
  let loop: Bool
  let height: CGFloat

  var body: some View {
    if let beat = Playhead.beat(transport: playhead.transport, endBeat: endBeat, loop: loop) {
      Rectangle()
        .fill(Color.white)
        .frame(width: 2, height: height)
        .probeFrame("strip.playhead")
        .offset(x: SequenceGeometry.x(ofBeat: beat, pxPerBeat: SequenceBarView.pxPerBeat) - 1)
        .allowsHitTesting(false)
        .accessibilityHidden(true)
    }
  }
}

/// The brighter fill of the block the playhead is in (`Playhead.isSounding`), inside the block between its colour
/// and its ring and labels. It observes the playhead's store itself, so the block around it is not drawn again.
private struct StripSoundingFill: View {
  @ObservedObject var playhead: PlayheadStore
  let endBeat: Double
  let loop: Bool
  let eventId: Int
  let startBeat: Double
  let lengthBeats: Double
  let opacity: Double

  var body: some View {
    if Playhead.isSounding(beat: Playhead.beat(transport: playhead.transport, endBeat: endBeat, loop: loop),
                           startBeat: startBeat, lengthBeats: lengthBeats) {
      RoundedRectangle(cornerRadius: SequenceBarView.cornerRadius).fill(Color.white.opacity(opacity))
        .probeFrame("strip.sounding.\(eventId)")
    }
  }
}
