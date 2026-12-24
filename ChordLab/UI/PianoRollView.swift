import AppKit
import SwiftUI

/// The open track's piano roll (tracks design D14), in the place the suggestions, palette and home row take with
/// Chords open (D13), taking the flexible height. Top to bottom:
///
/// - **Toolbar** (`toolbarHeight`, the small controls of the lane tab row's size): Grid (`RollGrid`, the current one
///   checked), Snap pitch (`PitchSnap`), Mode (Notes | Velocity), zoom − / + (time, ×2 / ÷2 about the grid's
///   centre, each disabled at its limit), View (which parts of the harmonic guides are drawn, `GuideDisplay`, an
///   editor-wide preference; and Other tracks' notes, the faint outlines of the other tracks' notes, per track,
///   default on), and the nudge buttons ◀ ▶ ▲ ▼ (`RollNudge`: one `updateNotes` per press for the selected notes,
///   each enabled only for a direction the selection can move in). Grid, Snap pitch, Mode, zoom and View change the
///   view state (`ChordLabState.rolls`, `guideDisplay`), never the document: nothing is sent. Generate ▸ (after
///   Mode, D14, D22) writes the lines the track's role offers (`GenerateOptions`: a lead line on a Lead track, a bass
///   line on a Bass track, either on an Other track; one `generateLead` or `generateBass` per choice, for the
///   selected chords or every chord) and then scrolls the roll to the notes it wrote. Fit (after Generate, fit design
///   F1, F10) opens the fit list, a popover under the button (`FitPopoverView`).
/// - **Chord ribbon** (`ribbonHeight`) over the grid: the meter's bar numbers and pulse ticks (the sequence ruler's
///   look), then the chord symbols over their playback spans on their sections' tints (`SectionStyle`), the chord
///   boundaries, the dashed end line, and the playhead; while the fit list shows, its target chord outlined.
/// - **Keyboard column** (`PianoKeyboardView`, `keyboardWidth`) left of the grid, a key press previewing its pitch
///   (`PianoKeyInputView`), and the **grid** (`PianoRollCanvas`).
///
/// The playhead (and over the grid the insert marker) is a light overlay (`RollMarkersOverlay`) above the ribbon's
/// and the grid's canvases, never an input of them: a transport push (display rate while playing) moves two thin
/// rectangles and redraws neither canvas, which only take the snapshot, the track, the view state and the timing
/// (`PianoRollCanvas` is `Equatable` and compared with `.equatable()`). The toolbar likewise takes plain values and
/// an actions struct, so it re-renders only when one of its values changes.
///
/// Scrolling has no `ScrollView`: the grid is a viewport that draws its content at the track's `scroll`, the ribbon
/// follows it horizontally and the keyboard vertically, all from the same value. The grid region is one view (a
/// `ZStack` holding the canvas, the markers overlay and `RollInputView` over them, covering the grid only, which
/// turns the grid's mouse, wheel and pinch into the gesture machine's events and the scroll and zoom setters); its
/// measured size is the viewport (`onGeometryChange` → `ChordLabState.setRollViewport`), which
/// also performs the track's first open (bar 1, the role's register). Scroll and zoom are set from outside through
/// `ChordLabState` (`setRollScroll`, `scrollRoll`, `zoomRoll`, `zoomRollIn/Out`; the input view and the toolbar). Each track gets a fresh view
/// (`.id(track.id)` in `ContentView`), so its grid measures itself when it opens.
struct PianoRollView: View {
  @EnvironmentObject var state: ChordLabState
  @ObservedObject var rolls: RollViewStore
  let track: TrackJSON

  static let toolbarHeight: CGFloat = 22
  static let ribbonHeight: CGFloat = 30
  static let ribbonBarStripHeight: CGFloat = 12
  static let keyboardWidth: CGFloat = 44
  static let spacing: CGFloat = 6
  static let cornerRadius: CGFloat = 6

  var body: some View {
    let name = LaneTabs.label(for: track)
    VStack(spacing: Self.spacing) {
      if let snapshot = state.snapshot {
        let view = rolls.states[track.id]
        let timing = state.rollTiming ?? RollTiming(snapshot: snapshot)
        let geometry = view.geometry(ticksPerBeat: timing.ticksPerBeat)
        // The fit list shows while this editor wants one and the snapshot carries it (fit design F10, F12).
        let fitShowing = state.fitWanted && snapshot.fit != nil
        RollToolbar(trackId: track.id, grid: view.grid, snap: view.snap, mode: view.mode,
                    showsOtherTracks: view.showsOtherTracks, guides: state.guideDisplay, canZoomIn: geometry.canZoomIn,
                    canZoomOut: geometry.canZoomOut,
                    nudges: RollNudge.availability(trackId: track.id, snapshot: snapshot, timing: timing, grid: view.grid),
                    generate: GenerateOptions.menu(snapshot, trackId: track.id, role: track.role,
                                                   refused: view.refusedTakes, sevenths: state.generateSevenths,
                                                   lineage: state.clipboardToken),
                    fitAvailable: FitModel.isAvailable(track: track), fitHelp: FitModel.help(track: track),
                    fitShowing: fitShowing,
                    actions: .roll(of: state, trackId: track.id))
          .equatable()
        VStack(spacing: 0) {
          HStack(spacing: 0) {
            Color.clear.frame(width: Self.keyboardWidth)
            RollRibbonView(snapshot: snapshot, timing: timing, geometry: geometry, scrollX: view.scroll.x,
                           fitEventId: fitShowing ? snapshot.fit?.eventId : nil)
              .equatable()
              .overlay(RollPlayheadOverlay(playhead: state.playhead, endBeat: snapshot.endBeat,
                                           loop: snapshot.progressionLoop, geometry: geometry,
                                           scrollX: view.scroll.x, ticksPerBeat: timing.ticksPerBeat))
          }
          .frame(height: Self.ribbonHeight)
          .background(RollColors.ribbonGround)
          HStack(spacing: 0) {
            PianoKeyboardView(geometry: geometry, scrollY: view.scroll.y)
              .overlay(PianoKeyInputView(trackId: track.id, state: state).accessibilityHidden(true))
              .frame(width: Self.keyboardWidth)
            grid(snapshot: snapshot, view: view, timing: timing, geometry: geometry, name: name)
          }
        }
        .clipShape(RoundedRectangle(cornerRadius: Self.cornerRadius))
        .overlay(RoundedRectangle(cornerRadius: Self.cornerRadius).strokeBorder(RollColors.frame, lineWidth: 1))
      }
    }
    .frame(maxWidth: .infinity, maxHeight: .infinity)
    .probeFrame("roll")
    .accessibilityElement(children: .contain)
    .accessibilityLabel("Piano roll — \(name)")
    .accessibilityIdentifier("chordlab.rollArea")
  }

  // MARK: - Grid

  /// The grid region: the canvas, the markers overlay (playhead, insert marker; never hit-tested) and the input view
  /// (`RollInputView`) over them, in one frame that is the viewport. The canvas gets the view state without the
  /// insert marker, so a hover that only moves the marker redraws the overlay alone.
  private func grid(snapshot: Snapshot, view: RollViewState, timing: RollTiming, geometry: RollGeometry,
                    name: String) -> some View {
    var drawn = view
    drawn.editState.insertMarker = nil
    return ZStack(alignment: .topLeading) {
      PianoRollCanvas(snapshot: snapshot, track: track, view: drawn, timing: timing,
                      bands: rolls.bands.bands(snapshot: snapshot, geometry: geometry, trackRole: track.role,
                                               display: state.guideDisplay))
        .equatable()
      RollPlayheadOverlay(playhead: state.playhead, endBeat: snapshot.endBeat, loop: snapshot.progressionLoop,
                          geometry: geometry, scrollX: view.scroll.x, ticksPerBeat: timing.ticksPerBeat,
                          insertMarker: view.editState.insertMarker)
      // The input view covers the grid region only (the overlay beneath takes no events): mouse, wheel, pinch and
      // cursor for this track, into ChordLabState.handleRollPointer and the roll setters.
      RollInputView(trackId: track.id, state: state)
    }
    .clipped()
    .contentShape(Rectangle())
    .onGeometryChange(for: CGSize.self) { $0.size } action: { size in
      state.setRollViewport(trackId: track.id, size)
    }
    .accessibilityElement(children: .ignore)
    .accessibilityLabel("\(name) notes")
    .accessibilityValue("\(track.notes.count) notes")
  }
}

/// What the roll's toolbar does (`RollToolbar`): the `ChordLabState` roll setters of one track, the editor-wide
/// guide display and Add sevenths switch, its nudge and its Generate menu (the toolbar actions that send a command).
struct RollToolbarActions {
  let setGrid: @MainActor (RollGrid) -> Void
  let setSnap: @MainActor (PitchSnap) -> Void
  let setMode: @MainActor (RollMode) -> Void
  let setShowsOtherTracks: @MainActor (Bool) -> Void
  let setGuides: @MainActor (GuideDisplay) -> Void
  let zoomIn: @MainActor () -> Void
  let zoomOut: @MainActor () -> Void
  let nudge: @MainActor (ArrowDirection) -> Void
  let generate: @MainActor (GenerateEntry) -> Void
  /// The Generate menu's Add sevenths switch (`ChordLabState.setGenerateSevenths`): sends nothing.
  let setGenerateSevenths: @MainActor (Bool) -> Void
  /// Opens the fit list of the track (fit design F1, `ChordLabState.openFit`).
  let fit: @MainActor () -> Void
  /// Closes the fit list (fit design F10, `ChordLabState.closeFit`): the popover was dismissed.
  let closeFit: @MainActor () -> Void

  /// Track `trackId`'s setters on `state`.
  static func roll(of state: ChordLabState, trackId: Int) -> RollToolbarActions {
    RollToolbarActions(setGrid: { state.setRollGrid(trackId: trackId, $0) },
                       setSnap: { state.setRollSnap(trackId: trackId, $0) },
                       setMode: { state.setRollMode(trackId: trackId, $0) },
                       setShowsOtherTracks: { state.setRollShowsOtherTracks(trackId: trackId, $0) },
                       setGuides: { state.setGuideDisplay($0) },
                       zoomIn: { state.zoomRollIn(trackId: trackId) },
                       zoomOut: { state.zoomRollOut(trackId: trackId) },
                       nudge: { state.nudgeRoll(trackId: trackId, $0) },
                       generate: { state.generate($0) },
                       setGenerateSevenths: { state.setGenerateSevenths($0) },
                       fit: { state.openFit(trackId: trackId) },
                       closeFit: { state.closeFit() })
  }
}

/// The roll's toolbar (tracks design D14; see `PianoRollView`): plain values and an actions struct, no observed
/// object, and `Equatable` over the values (the actions are the same setters of the same track, `trackId`), so
/// with `.equatable()` it re-renders only when a value changes: never on a scroll or a transport push. The Generate
/// menu's model is one of the values (built from the track's role, its generated record, takes and recent takes in
/// the snapshot, the editor's refused takes, the Add sevenths switch, the selection, Loop and the document lineage),
/// so a role, record, take, recent takes, refused take, switch, selection, Loop (where the Walking note shows) or
/// lineage change updates the menu; the View menu's values are the guide display and Other tracks, so a choice there
/// updates its checkmarks.
///
/// The row is laid out twice in a `ViewThatFits`: Generate reads "Generate" when the row has room for it, and shrinks
/// to its icon (same menu, same accessibility label) when not, as at the 700-pt minimum width with the widest Grid
/// (1/16T) and Snap (Chord + tensions) titles. Fit (fit design F1, F10) stands directly after Generate in both rows,
/// "Fit" in the text row and an icon in the compact one.
///
/// The fit list's popover has ONE presenter, on the toolbar's stable container outside the `ViewThatFits` (fit design
/// F10; the critique's finding 9): the two rows are different views, and a presenter inside a row would go away when
/// the row switches, dismissing the list and clearing the engine's target while the other row still showed it open.
/// The visible Fit button reports its bounds (`FitButtonAnchorKey`; only the row `ViewThatFits` shows is laid out),
/// and the popover hangs from that rect. Its content, `FitPopoverView`, reads the editor's state itself, so it follows
/// every snapshot (a replace, a step) although `.equatable()` re-renders the toolbar only when a value changes.
struct RollToolbar: View, Equatable {
  let trackId: Int
  let grid: RollGrid
  let snap: PitchSnap
  let mode: RollMode
  let showsOtherTracks: Bool
  /// What the guides draw (`GuideDisplay`, the View menu's Guides section).
  let guides: GuideDisplay
  let canZoomIn: Bool
  let canZoomOut: Bool
  /// Which nudge buttons are enabled (`RollNudge.availability`).
  let nudges: RollNudgeAvailability
  /// The Generate menu (`GenerateOptions.menu` for this track's role, record and take history in the snapshot, the
  /// editor's refused takes and Add sevenths): the switch, groups and families, their entries and submenus, the tick,
  /// "again", "Back to", Recent takes, the Walking note, whether it is enabled, value and help.
  let generate: GenerateMenu
  /// Whether Fit can open (`FitModel.isAvailable`: the track has an active note; fit design F1).
  let fitAvailable: Bool
  /// Why Fit cannot open ("Draw notes first", `FitModel.help`), nil when it can.
  let fitHelp: String?
  /// Whether the fit list shows (`ChordLabState.fitWanted` and the snapshot carries a list; fit design F10, F12).
  let fitShowing: Bool
  let actions: RollToolbarActions

  static func == (a: RollToolbar, b: RollToolbar) -> Bool {
    a.trackId == b.trackId && a.grid == b.grid && a.snap == b.snap && a.mode == b.mode
      && a.showsOtherTracks == b.showsOtherTracks && a.guides == b.guides && a.canZoomIn == b.canZoomIn && a.canZoomOut == b.canZoomOut
      && a.nudges == b.nudges && a.generate == b.generate
      && a.fitAvailable == b.fitAvailable && a.fitHelp == b.fitHelp && a.fitShowing == b.fitShowing
  }

  /// An icon button's square (zoom, nudges): borderless, like the lane tab row's +, so the widest toolbar (Grid
  /// 1/16T, Snap Chord + tensions) still fits the 700-pt minimum width.
  static let iconSize: CGFloat = 20

  var body: some View {
    ViewThatFits(in: .horizontal) {
      row(compactGenerate: false)
      row(compactGenerate: true)
    }
    .font(.system(size: 12))
    .controlSize(.small)
    .frame(height: PianoRollView.toolbarHeight)
    .backgroundPreferenceValue(FitButtonAnchorKey.self) { anchor in fitPresenter(anchor) }
    .probeFrame("roll.toolbar")
  }

  /// The fit list's one presenter (fit design F10), behind the toolbar's container so it never takes a click: a
  /// clear view filling the container, presenting `FitPopoverView` below the visible Fit button's rect (the
  /// container's bounds before any button has reported). Dismissing the popover (a click outside) closes the list.
  private func fitPresenter(_ anchor: Anchor<CGRect>?) -> some View {
    GeometryReader { proxy in
      let rect = anchor.map { proxy[$0] } ?? CGRect(origin: .zero, size: proxy.size)
      ZStack(alignment: .topLeading) {
        Color.clear
          .popover(isPresented: Binding(get: { fitShowing }, set: { if !$0 { actions.closeFit() } }),
                   attachmentAnchor: .rect(.rect(rect)), arrowEdge: .bottom) {
            FitPopoverView()
          }
        // Where the popover hangs, for the render harness.
        Color.clear
          .frame(width: rect.width, height: rect.height)
          .probeFrame("roll.fit.anchor")
          .position(x: rect.midX, y: rect.midY)
      }
    }
  }

  /// One layout of the row: `compactGenerate` draws Generate and Fit as icons and tightens the gaps from 8 to 6 pt.
  /// With the widest titles at the 700-pt minimum width the compact row shows (before Fit it left about 53 pt of
  /// slack; Fit's icon and gap take 26 of it), while the text row (Fit about 34 pt there) does not fit the roll's
  /// 676; with the default titles the text row fits at 700 pt, and at 900 pt it fits with either titles. The render
  /// harness's `roll-toolbar` mode checks which row shows in these four cases.
  private func row(compactGenerate: Bool) -> some View {
    HStack(spacing: compactGenerate ? 6 : 8) {
      Menu {
        ForEach(RollGrid.allCases, id: \.self) { option in
          Button(option.title + (option == grid ? "  ✓" : "")) { actions.setGrid(option) }
        }
      } label: {
        Text("Grid \(grid.title)")
      }
      .fixedSize()
      .help("The grid notes are drawn and moved on")
      .accessibilityLabel("Grid")
      .accessibilityValue(grid.title)

      Menu {
        ForEach(PitchSnap.allCases, id: \.self) { option in
          Button(option.title + (option == snap ? "  ✓" : "")) { actions.setSnap(option) }
        }
      } label: {
        Text("Snap \(snap.title)")
      }
      .fixedSize()
      .help("Snap drawn and moved notes to the chord's scale or tones")
      .accessibilityLabel("Snap pitch")
      .accessibilityValue(snap.title)

      Picker("Mode", selection: Binding(get: { mode }, set: { actions.setMode($0) })) {
        Text("Notes").tag(RollMode.notes)
        Text("Velocity").tag(RollMode.velocity)
      }
      .pickerStyle(.segmented)
      .labelsHidden()
      .fixedSize()
      .help("Notes: double-click to draw, drag to move and resize; Velocity: drag a note up or down to change how hard it plays")

      generateMenu(compact: compactGenerate)
        .probeFrame("roll.generate")

      fitButton(compact: compactGenerate)

      HStack(spacing: 0) {
        iconButton("minus.magnifyingglass", label: "Zoom out", help: "Zoom out in time",
                   enabled: canZoomOut) { actions.zoomOut() }
        iconButton("plus.magnifyingglass", label: "Zoom in", help: "Zoom in in time",
                   enabled: canZoomIn) { actions.zoomIn() }
      }

      Spacer(minLength: 0)

      viewMenu

      HStack(spacing: 0) {
        // The arrow keys' nudges as buttons, for hosts that keep the arrow keys (design D15 "Keyboard").
        iconButton("arrowtriangle.left.fill", label: "Nudge left", help: "Move the selected notes one grid step earlier",
                   enabled: nudges.left) { actions.nudge(.left) }
        iconButton("arrowtriangle.right.fill", label: "Nudge right", help: "Move the selected notes one grid step later",
                   enabled: nudges.right) { actions.nudge(.right) }
        iconButton("arrowtriangle.up.fill", label: "Nudge up", help: "Move the selected notes up a semitone",
                   enabled: nudges.up) { actions.nudge(.up) }
        iconButton("arrowtriangle.down.fill", label: "Nudge down", help: "Move the selected notes down a semitone",
                   enabled: nudges.down) { actions.nudge(.down) }
      }
      .probeFrame("roll.nudges")
    }
    .probeFrame(compactGenerate ? "roll.toolbar.compact" : "roll.toolbar.wide")
  }

  /// The SF Symbol of the compact Fit button (fit design F10): a puzzle piece, so that it cannot be taken for
  /// Generate's wand, which stands beside it.
  static let fitSymbol = "puzzlepiece"
  /// Fit's tooltip while it can open.
  static let fitDefaultHelp = "Chords that fit this track's notes"

  /// Fit (fit design F1, F10): opens the fit list (`actions.fit`). "Fit" in the text row; in the compact row an icon
  /// button of `iconSize`. Disabled while the track has no active note, its tooltip then saying why (`fitHelp`). It
  /// reports its bounds to the popover's presenter (`FitButtonAnchorKey`).
  @ViewBuilder private func fitButton(compact: Bool) -> some View {
    let help = fitHelp ?? Self.fitDefaultHelp
    Group {
      if compact {
        iconButton(Self.fitSymbol, label: "Fit chords", help: help, enabled: fitAvailable) { actions.fit() }
      } else {
        Button("Fit") { actions.fit() }
          .fixedSize()
          .disabled(!fitAvailable)
          .help(help)
          .accessibilityLabel("Fit chords")
      }
    }
    .anchorPreference(key: FitButtonAnchorKey.self, value: .bounds) { $0 }
    .probeFrame("roll.fit")
  }

  /// The View menu's last entry: the other tracks' notes as faint outlines (per track).
  static let otherTracksTitle = "Other tracks' notes"

  /// View ▸: a Guides section with `GuideDisplay`'s entries (Root, Chord tones, Tensions, Avoid notes, Degree labels),
  /// then Other tracks' notes; each a checkable item showing its on state as the Grid and Snap menus show their
  /// current choice (a trailing "  ✓"). Choosing one switches it over and leaves the menu's other entries alone.
  private var viewMenu: some View {
    Menu {
      Section("Guides") {
        ForEach(guides.entries) { entry in
          Button(entry.title + (entry.isOn ? "  ✓" : "")) { actions.setGuides(guides.toggled(entry.part)) }
        }
      }
      Divider()
      Button(Self.otherTracksTitle + (showsOtherTracks ? "  ✓" : "")) { actions.setShowsOtherTracks(!showsOtherTracks) }
    } label: {
      Text("View")
    }
    .fixedSize()
    .help("Choose which harmonic guides the roll draws and whether it shows the other tracks' notes")
    .accessibilityLabel("View")
    .accessibilityValue(guides.summary)
  }

  /// The SF Symbol of the compact Generate menu.
  static let generateSymbol = "wand.and.stars"

  /// The compact Generate menu's icon at the icon buttons' 12-pt medium weight. Made as an `NSImage` with its own
  /// accessibility description, because the menu button reports its image's description ("Magic wand with sparkles"
  /// for `Image(systemName:)`) before the menu's label.
  static let generateIcon: Image = {
    let config = NSImage.SymbolConfiguration(pointSize: 12, weight: .medium)
    guard let image = NSImage(systemSymbolName: generateSymbol, accessibilityDescription: "Generate")?
      .withSymbolConfiguration(config) else { return Image(systemName: generateSymbol) }
    return Image(nsImage: image)
  }()

  /// Generate ▸ (`GenerateOptions.menu`, generators design G10): first the checkable Add sevenths, in a section of its
  /// own, bound to `GenerateMenu.sevenths` and `actions.setGenerateSevenths`; then, when the track has notes and an
  /// empty chord, the Fill submenu (`GenerateMenu.fill`, fill the empty chords design F1: its "as before" button and a
  /// divider, then the families as below, every row a plain button); then a header per group naming what it
  /// replaces; under it the items of the track's one family listed flat, or, when the track offers two
  /// (`nestsFamilies`, an Other track), a submenu per family ("Lead line", "Bass line", its title ending in the
  /// trailing check mark when it holds the ticked entry, `Self.generateFamilyTitle`): a pattern entry as a checkable
  /// item (`generateEntry`, AppKit's native check on the ticked one), a submenu (the four lead arpeggios) as a menu of
  /// such items, its title checked the same way when it holds the ticked entry (generate takes design K2, plan
  /// clarification 6); then the group's "again" entry (`GenerateMenu.Group.again`, generate takes design K5) and its
  /// "Back to" entry (`GenerateMenu.Group.previous`, K14) as buttons after its sections, then, when it has any, its
  /// Recent takes (`GenerateMenu.Group.recent`, K15) as checkable items (`generateEntry`) in a "Recent takes" submenu
  /// whose title carries no check mark; the Walking note when bass patterns are offered, last in a flat menu, last
  /// inside each Bass line submenu of a nested one (`GenerateMenu.Section.note`). Choosing an entry sends its one
  /// `generateLead` or `generateBass`. Everything comes from `generate`: nothing here reads the track's record. The
  /// text and the icon button draw the same items, `generateMenuItems`.
  /// Disabled on an empty progression, its tooltip then saying why.
  /// `compact` draws only the icon, borderless and without the menu arrow, in an icon button's square.
  @ViewBuilder private func generateMenu(compact: Bool) -> some View {
    let menu = Menu {
      Self.generateMenuItems(generate, actions: actions)
    } label: {
      if compact {
        Self.generateIcon
          .frame(width: Self.iconSize, height: Self.iconSize)
          .contentShape(Rectangle())
      } else {
        Text("Generate")
      }
    }
    Group {
      if compact {
        menu.menuStyle(.borderlessButton).menuIndicator(.hidden)
          .frame(width: Self.iconSize, height: Self.iconSize)
          .contentShape(Rectangle())
      } else {
        menu
      }
    }
    .fixedSize()
    .disabled(!generate.isEnabled)
    .help(generate.help)
    .accessibilityLabel("Generate")
    .accessibilityValue(generate.value)
  }

  /// The items shared by both Generate menu buttons. Under Add sevenths the Fill submenu when offered (fill the empty
  /// chords design F1: "Fill both empty chords", its "as before" row and a divider first, then the families as a
  /// group draws them). Each scope draws its families, then "again", "Back to" (generate takes design K14) and the
  /// Recent takes submenu (generate takes design K15) when offered.
  @ViewBuilder static func generateMenuItems(_ generate: GenerateMenu, actions: RollToolbarActions) -> some View {
    Section {
      Toggle("Add sevenths", isOn: Binding(get: { generate.sevenths },
                                           set: { actions.setGenerateSevenths($0) }))
    }
    if let fill = generate.fill {
      Section {
        Menu(fill.title) {
          if let asBefore = fill.asBefore {
            generateEntry(asBefore, choose: actions.generate)
            Divider()
          }
          generateSections(fill.sections, nests: generate.nestsFamilies, choose: actions.generate)
        }
      }
    }
    ForEach(generate.groups) { group in
      Section(group.title) {
        generateSections(group.sections, nests: generate.nestsFamilies, choose: actions.generate)
        if let again = group.again {
          generateEntry(again, choose: actions.generate)
        }
        if let previous = group.previous {
          generateEntry(previous, choose: actions.generate)
        }
        if !group.recent.isEmpty {
          Menu("Recent takes") {
            ForEach(group.recent) { generateEntry($0, choose: actions.generate) }
          }
        }
      }
    }
    if let note = generate.walkingNote {
      Section { Text(note) }
    }
  }

  /// A group's (or Fill's) family sections: each in its own "Lead line" / "Bass line" submenu, the Walking note last
  /// inside Bass line, when the menu nests its families (`generateFamilyTitle`); listed flat otherwise.
  @ViewBuilder private static func generateSections(_ sections: [GenerateMenu.Section], nests: Bool,
                                                    choose: @escaping @MainActor (GenerateEntry) -> Void) -> some View {
    ForEach(sections) { section in
      if let title = generateFamilyTitle(section, nests: nests) {
        Menu(title) {
          generateItems(section.items, choose: choose)
          if let note = section.note {
            Section { Text(note) }
          }
        }
      } else {
        generateItems(section.items, choose: choose)
      }
    }
  }

  /// A section's items: an entry as its item (`generateEntry`), a submenu as a `Menu` of its entries' items, titled
  /// with the trailing check mark when it holds the ticked entry (`GenerateMenu.Item.isTicked`).
  private static func generateItems(_ items: [GenerateMenu.Item],
                                    choose: @escaping @MainActor (GenerateEntry) -> Void) -> some View {
    ForEach(items) { item in
      switch item {
      case .entry(let entry):
        generateEntry(entry, choose: choose)
      case .submenu(_, let entries):
        Menu(Self.generateSubmenuTitle(item) ?? "") {
          ForEach(entries) { generateEntry($0, choose: choose) }
        }
      }
    }
  }

  /// One entry's item, showing its `menuTitle` and choosing it through `choose` (the roll's `actions.generate`;
  /// generate takes design K2, plan clarification 6): a pattern entry as a `Toggle`, on when it is the ticked entry
  /// (`GenerateEntry.isTicked`), so AppKit draws its native check, read by VoiceOver as `accessibilityLabel` ("Riff,
  /// take 3 of 64, wrote the current notes"); any change of the toggle, on or off, is one click and chooses the
  /// entry, and the tick moves only with the snapshot that follows (`generateToggle`). A Recent takes item likewise
  /// (K15: on when it names the record's pattern and take, "Riff · take 12, wrote the current notes"). "Again" and
  /// "Back to" (K14) as plain buttons, and so every Fill row and Fill's "as before" (fill the empty chords design F1:
  /// never ticked, so never a check to read).
  @ViewBuilder private static func generateEntry(_ entry: GenerateEntry,
                                                 choose: @escaping @MainActor (GenerateEntry) -> Void) -> some View {
    switch entry.kind {
    case .pattern, .recent:
      Toggle(entry.menuTitle, isOn: generateToggle(entry, choose: choose))
        .accessibilityLabel(entry.accessibilityLabel)
    case .again, .previous, .fill, .fillAsBefore:
      Button(entry.menuTitle) { choose(entry) }
    }
  }

  /// A pattern or Recent takes entry's toggle state (generate takes plan clarification 6, design K15): on exactly when
  /// the entry is ticked (`GenerateEntry.isTicked`, from the menu model, never from the track); setting it, to on or
  /// off, chooses the entry once through `choose` and changes nothing else, so the check follows the snapshot the
  /// generate brings.
  static func generateToggle(_ entry: GenerateEntry,
                             choose: @escaping @MainActor (GenerateEntry) -> Void) -> Binding<Bool> {
    Binding(get: { entry.isTicked }, set: { _ in choose(entry) })
  }

  /// A family section's submenu title, when the menu nests its families (`GenerateMenu.nestsFamilies`, an Other
  /// track): "Lead line", "Bass line", with the trailing check mark when the section holds the ticked entry
  /// (`checkedTitle`); nil for a flat menu, which draws no submenu, so nothing there shows the section's tick.
  static func generateFamilyTitle(_ section: GenerateMenu.Section, nests: Bool) -> String? {
    nests ? checkedTitle(section.title, section.isTicked) : nil
  }

  /// A submenu item's title (the Arpeggio submenu), with the trailing check mark when it holds the ticked entry
  /// (`GenerateMenu.Item.isTicked`, `checkedTitle`); nil for an entry.
  static func generateSubmenuTitle(_ item: GenerateMenu.Item) -> String? {
    guard case .submenu(let title, _) = item else { return nil }
    return checkedTitle(title, item.isTicked)
  }

  /// A submenu's title with the trailing "  ✓" (two spaces, U+2713) the app's other menus use for their current
  /// choice (Grid, Snap, View) when `isTicked`: a submenu cannot carry AppKit's native check (plan clarification 6).
  static func checkedTitle(_ title: String, _ isTicked: Bool) -> String {
    title + (isTicked ? "  ✓" : "")
  }

  private func iconButton(_ symbol: String, label: String, help: String, enabled: Bool,
                          action: @escaping () -> Void) -> some View {
    Button(action: action) {
      Image(systemName: symbol)
        .font(.system(size: 12, weight: .medium))
        .frame(width: Self.iconSize, height: Self.iconSize)
        .contentShape(Rectangle())
    }
    .buttonStyle(.borderless)
    .disabled(!enabled)
    .help(help)
    .accessibilityLabel(label)
  }
}

/// The visible Fit button's bounds, for the fit list's one presenter on the roll toolbar (fit design F10): each row's
/// Fit button reports itself, and only the row `ViewThatFits` shows is laid out, so the first value is the visible
/// button's.
struct FitButtonAnchorKey: PreferenceKey {
  static let defaultValue: Anchor<CGRect>? = nil

  /// Keeps the first button's bounds.
  static func reduce(value: inout Anchor<CGRect>?, nextValue: () -> Anchor<CGRect>?) {
    value = value ?? nextValue()
  }
}

/// The chord ribbon above the grid (tracks design D14), one `Canvas` at the grid's horizontal scroll: a
/// `PianoRollView.ribbonBarStripHeight` strip of bar numbers and pulse ticks (the sequence ruler's look: bar ticks
/// 9 pt at 60 %, pulses 4 pt at 30 %, 9-pt numbers), then the chord strip: section tints (`SectionStyle` at
/// `RollColors.sectionTint`) behind each chord's symbol over its playback span, boundary lines at the span starts,
/// the area after the end dimmed with the ruler's dashed end line. A symbol stays at the left edge while its span
/// runs on past it, clipped to its span. The playhead is `RollMarkersOverlay` over it (not an input, so a transport
/// push does not redraw it). While the fit list shows, its target chord is outlined (`fitEventId`, 1.5 pt in
/// `RollColors.fitTarget`; fit design F10).
struct RollRibbonView: View, Equatable {
  let snapshot: Snapshot
  let timing: RollTiming
  let geometry: RollGeometry
  let scrollX: CGFloat
  /// The fit list's target chord (`FitJSON.eventId`) while the list shows, else nil (fit design F10). One of the
  /// compared values, so a step redraws the ribbon.
  var fitEventId: Int? = nil

  var body: some View {
    Canvas { context, size in
      let strip = PianoRollView.ribbonBarStripHeight
      let scroll = CGPoint(x: scrollX, y: 0)
      let ticks = geometry.visibleTicks(viewport: size, scroll: scroll)
      let events = snapshot.events
      let rate = timing.ticksPerBeat
      func x(_ tick: Int) -> CGFloat { geometry.x(tick: tick) - scrollX }
      let chordStrip = CGRect(x: 0, y: strip, width: size.width, height: size.height - strip)

      for span in RollRibbon.sectionSpans(snapshot) where span.ticks.overlaps(ticks) {
        let rect = CGRect(x: x(span.ticks.lowerBound), y: chordStrip.minY, width: geometry.x(tick: span.ticks.count),
                          height: chordStrip.height)
        context.fill(Path(rect), with: .color(SectionStyle.color(span.colourIndex).opacity(RollColors.sectionTint)))
      }
      let endX = x(timing.endTick)
      if endX < size.width {
        context.fill(Path(CGRect(x: max(endX, 0), y: 0, width: size.width - max(endX, 0), height: size.height)),
                     with: .color(RollColors.afterEnd))
      }

      var boundaries = Path()
      var fitOutline: CGRect?
      for index in PlaySpans.eventIndices(intersecting: ticks, in: events, ticksPerBeat: rate) {
        guard let span = events[index].playTicks(ticksPerBeat: rate) else { continue }
        let start = x(span.lowerBound)
        let end = x(span.upperBound)
        if let fitEventId, events[index].id == fitEventId {
          // Inset by half the line so the whole 1.5-pt outline lies over the chord's span.
          fitOutline = CGRect(x: start, y: chordStrip.minY, width: end - start, height: chordStrip.height - 1)
            .insetBy(dx: 0.75, dy: 0.75)
        }
        if span.lowerBound > 0 {
          boundaries.move(to: CGPoint(x: start.rounded(.down) + 0.5, y: chordStrip.minY))
          boundaries.addLine(to: CGPoint(x: start.rounded(.down) + 0.5, y: chordStrip.maxY))
        }
        let left = max(start, 0) + 4
        guard end - left > 10 else { continue }
        let symbol = Text(ChordSymbol.glyphs(events[index].symbol))
          .font(RollColors.chordFont).foregroundColor(RollColors.chordText)
        context.drawLayer { layer in
          layer.clip(to: Path(CGRect(x: left, y: chordStrip.minY, width: end - left - 2, height: chordStrip.height)))
          layer.draw(symbol, at: CGPoint(x: left, y: chordStrip.midY), anchor: .leading)
        }
      }
      context.stroke(boundaries, with: .color(RollColors.ribbonBoundary), lineWidth: 1)
      // The fit target over its boundary line.
      if let fitOutline, fitOutline.width > 0, fitOutline.height > 0 {
        context.stroke(Path(roundedRect: fitOutline, cornerRadius: 2), with: .color(RollColors.fitTarget),
                       lineWidth: RollColors.fitTargetWidth)
      }

      // Bar numbers and pulse ticks: every bar is numbered unless bars are closer than 24 pt.
      let barWidth = geometry.x(tick: timing.barTicks)
      let every = max(1, Int((24 / max(barWidth, 1)).rounded(.up)))
      let marks = RollLines.lines(ticks: ticks, barTicks: timing.barTicks,
                                  pulseTicks: RollLines.pulseTicks(meter: snapshot.meter, ticksPerBeat: rate),
                                  gridTicks: timing.barTicks, geometry: geometry)
      var barTicks = Path()
      var pulseTicks = Path()
      for mark in marks {
        let px = x(mark.tick).rounded(.down) + 0.5
        if mark.kind == .bar {
          barTicks.move(to: CGPoint(x: px, y: 0))
          barTicks.addLine(to: CGPoint(x: px, y: 9))
          let bar = mark.tick / max(1, timing.barTicks)
          if bar % every == 0 {
            context.draw(Text("\(bar + 1)").font(.system(size: 9)).foregroundColor(.white.opacity(0.6)),
                         at: CGPoint(x: px + 3, y: 0), anchor: .topLeading)
          }
        } else {
          pulseTicks.move(to: CGPoint(x: px, y: 0))
          pulseTicks.addLine(to: CGPoint(x: px, y: 4))
        }
      }
      context.stroke(barTicks, with: .color(.white.opacity(0.6)), lineWidth: 1)
      context.stroke(pulseTicks, with: .color(.white.opacity(0.3)), lineWidth: 1)

      if endX >= 0, endX <= size.width {
        var end = Path()
        end.move(to: CGPoint(x: endX.rounded(.down) + 0.5, y: 0))
        end.addLine(to: CGPoint(x: endX.rounded(.down) + 0.5, y: size.height))
        context.stroke(end, with: .color(RollColors.endLine), style: StrokeStyle(lineWidth: 1, dash: [2, 2]))
      }
      // The line between the ribbon and the grid.
      context.fill(Path(CGRect(x: 0, y: size.height - 1, width: size.width, height: 1)), with: .color(RollColors.frame))
    }
    .accessibilityHidden(true)
  }
}

/// The playhead (2 pt white, the sequence bar's) and, over the grid, the insert marker (1 pt in the accent colour)
/// at the roll's horizontal scroll: two positioned rectangles over the ribbon's or the grid's canvas, so that a
/// transport push or a hover moves them without redrawing a canvas. Never hit-tested (`RollInputView` owns the
/// grid's events) and hidden from accessibility; the canvas beneath clips them to its frame.
struct RollMarkersOverlay: View {
  let geometry: RollGeometry
  let scrollX: CGFloat
  let ticksPerBeat: Int
  /// The playhead's beat (`Playhead.beat`), nil when hidden.
  let playheadBeat: Double?
  /// The insert marker's tick (`RollEditState.insertMarker`), nil for none.
  var insertMarker: Int? = nil

  var body: some View {
    ZStack(alignment: .topLeading) {
      Color.clear
      if let marker = insertMarker {
        let x = (geometry.x(tick: marker) - scrollX).rounded(.down) + 0.5
        Rectangle().fill(Color.accentColor.opacity(0.9)).frame(width: 1).offset(x: x - 0.5)
      }
      if let beat = playheadBeat {
        let x = geometry.x(tick: Int((beat * Double(ticksPerBeat)).rounded())) - scrollX
        Rectangle().fill(Color.white).frame(width: 2).offset(x: x - 1)
      }
    }
    .clipped()
    .allowsHitTesting(false)
    .accessibilityHidden(true)
  }
}

/// `RollMarkersOverlay` at the playhead's beat now (`Playhead.beat`): the one view of the roll that observes the
/// playhead's store, so a transport push moves the line and runs no other body (the roll's toolbar and menus stay
/// as they are; see `ChordLabState.transport`).
struct RollPlayheadOverlay: View {
  @ObservedObject var playhead: PlayheadStore
  let endBeat: Double
  let loop: Bool
  let geometry: RollGeometry
  let scrollX: CGFloat
  let ticksPerBeat: Int
  /// The insert marker's tick (`RollEditState.insertMarker`), nil for none.
  var insertMarker: Int? = nil

  var body: some View {
    RollMarkersOverlay(geometry: geometry, scrollX: scrollX, ticksPerBeat: ticksPerBeat,
                       playheadBeat: Playhead.beat(transport: playhead.transport, endBeat: endBeat, loop: loop),
                       insertMarker: insertMarker)
  }
}

/// The roll's colours, alphas, sizes and fonts in one place (tracks design D14's visual language: the app's dark
/// ground, the sequence ruler's ticks and playhead, low-contrast lines, guide bands as the main information and notes
/// readable over any band).
enum RollColors {
  /// The grid's ground over the editor's navy (the roll placeholder's 25 % black, a little deeper).
  static let gridGround = Color.black.opacity(0.30)
  /// A black key's row: a subtle darker stripe, under the guide bands.
  static let blackKeyRow = Color.black.opacity(0.16)
  static let rowLine = Color.white.opacity(0.035)
  /// Rows shorter than this get no line of their own (the octave lines stay).
  static let minRowLineHeight: CGFloat = 10
  static let octaveLine = Color.white.opacity(0.10)
  static let gridLine = Color.white.opacity(0.045)
  static let beatLine = Color.white.opacity(0.09)
  static let barLine = Color.white.opacity(0.20)
  static let chordBoundary = Color.white.opacity(0.30)
  /// After the progression's end: a darker area, faint diagonals every `hatchSpacing` points, the dashed end line.
  static let afterEnd = Color.black.opacity(0.22)
  static let hatch = Color.white.opacity(0.07)
  static let hatchSpacing: CGFloat = 10
  static let endLine = Color.white.opacity(0.5)
  /// Notes: corner radius, the dark edge, an inactive note's faint fill, Velocity mode's bar, other tracks' outlines.
  static let noteCorner: CGFloat = 2.5
  static let noteEdge = Color.black.opacity(0.45)
  static let inactiveFill = 0.10
  static let velocityBar = Color.white.opacity(0.75)
  static let otherTrackOpacity = 0.45
  /// Degree labels (font and colour per guide role: `GuideStyle.labelFont`, `labelColor`): none on a span narrower
  /// than `minLabelSpan`.
  static let minLabelSpan: CGFloat = 14
  /// The ribbon: its ground (the sequence bar's 4 % white), section tints, boundaries, chord symbols.
  static let ribbonGround = Color.white.opacity(0.04)
  static let sectionTint = 0.30
  static let ribbonBoundary = Color.white.opacity(0.35)
  static let chordFont = Font.system(size: 11, weight: .medium)
  static let chordText = Color.white.opacity(0.92)
  /// The fit list's target chord on the ribbon (fit design F10): an outline of this colour and width.
  static let fitTarget = Color.accentColor
  static let fitTargetWidth: CGFloat = 1.5
  /// The keyboard column.
  static let whiteKey = Color(red: 0.80, green: 0.82, blue: 0.88)
  static let blackKey = Color(red: 0.10, green: 0.11, blue: 0.16)
  static let keySeam = Color.black.opacity(0.22)
  static let keyLabel = Color.black.opacity(0.55)
  static let keyLabelFont = Font.system(size: 9, weight: .medium)
  static let keyEdge = Color.black.opacity(0.35)
  /// The roll's outline and the ribbon's bottom line.
  static let frame = Color.white.opacity(0.10)
}
