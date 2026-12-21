import SwiftUI

/// Transport row above the sequence bar: Follow Live (the progression plays while Live's transport runs;
/// off, it is silent and previews still work), Loop (the progression repeats; off, it plays once and stops
/// at its end), Thru (the notes on the MIDI input pass to the output; `ChordLabState.thru` over the
/// snapshot's `midiThru`, sending `setMidiThru`; hidden when the snapshot has no `midiThru`, an older
/// plug-in), and Panic. The Follow Live and Loop switches show the snapshot's `followHost` and `progressionLoop`
/// and send `setFollowHost` and `setProgressionLoop`. `AccentSwitchToggleStyle` keeps their on state visible
/// while Live's key window is elsewhere. The Voices menu shows the snapshot's Off, Smooth or Contrary mode and sends
/// `setVoiceLeading` when another mode is chosen. Smooth and Contrary can re-voice chords after the first,
/// keeping manual voicings. The switches and menu follow the plug-in's snapshots.
/// "+ Section" starts a section (P2-D6) on the selected block, else the last one (`addSection {index, name: ""}`;
/// the engine names it). "Presets"
/// opens `PresetsPopoverView` (plan P7); it is hidden when the snapshot has no `presets` (an older
/// plug-in build). "Feel" opens `FeelPopoverView` (rhythm, strum, humanise and the meter, plan D1, D2); a
/// dot beside its title says the progression plays with a feel (`FeelOptions.isDefault` is false). Like
/// Presets, it is hidden when the snapshot has no `feel` (an older plug-in build, which would refuse
/// `setFeel`). Record (before Presets, `ChordLabState.recording`, D9) turns palette presses into blocks as long
/// as the cell was held. Length (after Feel, D8) is a menu titled by `LengthOptions.title` (the selection's common
/// length, "Mixed", or "New: …" with nothing selected), with a dot beside it while new chords have a chosen
/// length; a pick sends `setLengths` for the selection, or `setNewChordLength` with none; Custom… opens
/// `CustomLengthView`. Both are hidden for an older plug-in (no `selectedEventIds` in the snapshot). Follow (after
/// Length, `FollowMenu`) is the picker of another ChordLab's tracks to play here, shown only while there is one.
///
/// Below the width the key bar needs to keep it beside the Key pickers (`ContentView.keyBarSwitchMinWidth`),
/// the Transpose with key switch (`TransposeWithKeyToggle`) is here instead, right after Voices
/// (`showsTransposeSwitch`).
///
/// Three layouts, the first that fits (`ViewThatFits`): one row, a row each for playback and editing,
/// or separate rows for playback, voicing (Voices, Transpose with key when shown here, + Section), and
/// strip editing (Record, Presets, Feel, Length, Follow). One row and two rows are tried twice, the second time with
/// smaller gaps (`tightSpacing`): the Voices menu is up to 18.5 pt wider than the switch it replaced, and the tight
/// layouts win that back, so no window has more rows than it had with the switch (some have fewer). Each group keeps its ideal width
/// (`fixedSize`), so a candidate fits only when every row fits without wrapping. The harness measured, at the normal
/// gaps, playback at 333 pt, voicing at 378.5 / 406 / 412 pt (Off / Smooth / Contrary) with Transpose here and
/// 212 / 239.5 / 245.5 pt without it, and strip editing with the widest Length title at 409 pt or 511.5 pt with Follow.
/// The third row costs 32 pt. The 632-pt minimum height keeps one full palette row (76 pt or more) in view.
struct TransportBarView: View {
  @EnvironmentObject var state: ChordLabState
  @State private var showingFeel = false
  @State private var showingCustomLength = false
  /// Whether the Transpose with key switch sits here, after Voices (ContentView's width rule).
  var showsTransposeSwitch = false

  private var followHost: Binding<Bool> {
    Binding(get: { state.snapshot?.followHost ?? true },
            set: { state.send(command: ["cmd": "setFollowHost", "on": $0]) })
  }

  private var loop: Binding<Bool> {
    Binding(get: { state.snapshot?.progressionLoop ?? true },
            set: { state.send(command: ["cmd": "setProgressionLoop", "on": $0]) })
  }

  /// Where "+ Section" starts one: the selected block's index, else the last block's; nil without chords.
  private var sectionIndex: Int? {
    guard let events = state.snapshot?.events, !events.isEmpty else { return nil }
    return events.firstIndex { $0.id == state.snapshot?.selectedEventId } ?? events.count - 1
  }

  private func addSection() {
    guard let index = sectionIndex else { return }
    state.send(command: ["cmd": "addSection", "index": index, "name": ""])
  }

  /// The gap between two controls, and the one the tight layouts use.
  static let spacing: CGFloat = 16
  static let tightSpacing: CGFloat = 12

  var body: some View {
    ViewThatFits(in: .horizontal) {
      oneRow(Self.spacing)
      oneRow(Self.tightSpacing)
      twoRows(Self.spacing)
      twoRows(Self.tightSpacing)
      VStack(alignment: .leading, spacing: 8) {
        row(Self.spacing) { playbackControls(Self.spacing) }
        row(Self.spacing) { voicingControls(Self.spacing) }
        row(Self.spacing) { stripControls(Self.spacing) }
      }
    }
    .font(.body)
    .probeFrame("transportBar")
  }

  private func oneRow(_ spacing: CGFloat) -> some View {
    row(spacing) {
      playbackControls(spacing)
      editingControls(spacing)
    }
  }

  private func twoRows(_ spacing: CGFloat) -> some View {
    VStack(alignment: .leading, spacing: 8) {
      row(spacing) { playbackControls(spacing) }
      row(spacing) { editingControls(spacing) }
    }
  }

  private func row<Controls: View>(_ spacing: CGFloat, @ViewBuilder _ controls: () -> Controls) -> some View {
    HStack(spacing: spacing) {
      controls()
      Spacer(minLength: 0)
    }
  }

  private func playbackControls(_ spacing: CGFloat) -> some View {
    HStack(spacing: spacing) {
      Toggle(isOn: followHost) { Text("Follow Live").foregroundStyle(.white) }
        .toggleStyle(.accentSwitch)
        .help("Play the progression while Live's transport runs")
        .accessibilityLabel("Follow Live")
      Toggle(isOn: loop) { Text("Loop").foregroundStyle(.white) }
        .toggleStyle(.accentSwitch)
        .help("Repeat the progression; off, it plays once and stops at its end")
        .accessibilityLabel("Loop the progression")
      ThruToggle()
      PanicButton()
    }
    .fixedSize(horizontal: true, vertical: false)
    .probeFrame("transport.playback")
  }

  private func editingControls(_ spacing: CGFloat) -> some View {
    HStack(spacing: spacing) {
      voicingControls(spacing)
      stripControls(spacing)
    }
    .fixedSize(horizontal: true, vertical: false)
  }

  /// Voices, the Transpose with key switch when it is here, and + Section.
  private func voicingControls(_ spacing: CGFloat) -> some View {
    HStack(spacing: spacing) {
      voiceLeadMenu
      if showsTransposeSwitch {
        TransposeWithKeyToggle()
          .probeFrame("transport.transpose")
      }
      Button("+ Section") { addSection() }
        .disabled(sectionIndex == nil)
        .help("Start a section on the selected chord (else the last one)")
        .accessibilityLabel("Add a section")
    }
    .fixedSize(horizontal: true, vertical: false)
    .probeFrame("transport.voicing")
  }

  /// The current mode as a system menu button, like Length and Follow.
  private var voiceLeadMenu: some View {
    let current = VoiceLeadingOptions.current(in: state.snapshot)
    return Menu {
      Self.voiceLeadMenuItems(state)
    } label: {
      Text(current.menuTitle)
    }
    .fixedSize()
    .help(VoiceLeadingOptions.help)
    .accessibilityLabel(VoiceLeadingOptions.menuName)
    .accessibilityValue(current.accessibilityValue)
    .probeFrame("transport.voiceLead")
  }

  /// Native menu toggles with subtitles. The snapshot supplies the single tick.
  @ViewBuilder static func voiceLeadMenuItems(_ state: ChordLabState) -> some View {
    let current = VoiceLeadingOptions.current(in: state.snapshot)
    ForEach(VoiceLeadingOptions.allCases, id: \.self) { choice in
      Toggle(isOn: Binding(get: { choice == current }, set: { _ in
        // The snapshot may have changed since the menu opened (an undo, say), so the click means this choice and is
        // compared with the snapshot of now, not with the tick the menu shows.
        let current = VoiceLeadingOptions.current(in: state.snapshot)
        guard let command = VoiceLeadingOptions.command(choosing: choice, current: current) else { return }
        state.send(command: command)
      })) {
        Text(choice.title)
        Text(choice.explanation)
      }
    }
  }

  /// The presentation of the Presets list (`ChordLabState.transportPresets`, presets that follow D19), as the button's
  /// popover binds it: one opening, identified by its serial and handed to the content. Closing it (Escape, a click
  /// outside) ends only the opening this binding was drawn for, never a later one. Static so the harness binds exactly
  /// this.
  static func presentation(state: ChordLabState) -> Binding<TransportPresetsShown?> {
    let drawn = state.transportPresets
    return Binding(get: { state.transportPresets },
                   set: { if $0 == nil, let drawn { state.endOpening(drawn.serial) } })
  }

  /// The list of the opening `shown`: its dismissal ends only `shown`. Static so the harness drives exactly this content.
  static func presetsList(_ shown: TransportPresetsShown, state: ChordLabState) -> PresetsPopoverView {
    PresetsPopoverView(transport: shown) { state.endOpening(shown.serial) }
  }

  /// Record, Presets, Feel and Length, each hidden for an older plug-in that lacks what it needs; then Follow, shown
  /// while another ChordLab offers tracks to play.
  private func stripControls(_ spacing: CGFloat) -> some View {
    HStack(spacing: spacing) {
      if state.snapshot?.selectedEventIds != nil {
        Toggle(isOn: $state.recording) { Text("Record").foregroundStyle(.white) }
          .toggleStyle(.accentSwitch)
          .help("Pressing a palette chord adds it after the selected one, as long as you hold it (a press under 0.2 s: the new-chord length)")
          .accessibilityLabel("Record palette presses")
      }
      if state.snapshot?.presets != nil {
        Button("Presets") {
          if let shown = state.transportPresets { state.endOpening(shown.serial) } else { state.openTransportPresets() }
        }
          .help("Load a well-known progression in the project key")
          .accessibilityLabel("Progression presets")
          .popover(item: Self.presentation(state: state), arrowEdge: .bottom) { shown in
            Self.presetsList(shown, state: state).id(shown.serial)
          }
      }
      if state.snapshot?.feel != nil {
        feelButton
      }
      if state.snapshot?.selectedEventIds != nil {
        lengthMenu
      }
      FollowMenu()
    }
    .fixedSize(horizontal: true, vertical: false)
    .probeFrame("transport.strip")
  }

  /// "Feel", with a dot while the progression plays with one; opens the feel popover.
  private var feelButton: some View {
    let isDefault = FeelOptions.isDefault(state.snapshot?.feel)
    return Button { showingFeel.toggle() } label: {
      HStack(spacing: 5) {
        Text("Feel")
        if !isDefault {
          Circle().fill(Color.accentColor).frame(width: 6, height: 6).accessibilityHidden(true)
        }
      }
    }
    .help("Rhythm, strum, humanise and the meter, for playback and the dragged-out clip")
    .accessibilityLabel("Feel")
    .accessibilityValue(isDefault ? "Block chords" : "On")
    // Beside the button, to its left: the button ends the row, and a popover below it would run past the
    // window's right edge at 700 pt (FeelPopoverView).
    .popover(isPresented: $showingFeel, arrowEdge: .leading) {
      FeelPopoverView()
    }
  }

  /// "Length" (D8): a menu titled by `LengthOptions.title`, the note values, the bars of the meter, "Default (one
  /// bar)" with nothing selected, and Custom…; the entry that matches is checked. A dot beside it while new chords
  /// have a chosen length, like Feel's. The Custom popover opens to its left, like Feel's: Length ends the row.
  private var lengthMenu: some View {
    let snapshot = state.snapshot
    let selection = snapshot?.selection ?? []
    let lengths = LengthOptions.lengths(of: selection, in: snapshot?.events ?? [])
    let newChordBeats = snapshot?.newChordBeats
    let meter = snapshot?.meter
    let title = LengthOptions.title(selectionLengths: lengths, newChordBeats: newChordBeats, meter: meter)
    return HStack(spacing: 5) {
      Menu {
        ForEach(Array(LengthOptions.groups(meter: meter).enumerated()), id: \.offset) { index, group in
          if index > 0 { Divider() }
          ForEach(group) { entry in
            let checked = LengthOptions.isChecked(entry, selectionLengths: lengths, newChordBeats: newChordBeats)
            Button(entry.title + (checked ? "  ✓" : "")) {
              state.send(command: LengthOptions.command(beats: entry.beats, selection: selection))
            }
          }
        }
        if selection.isEmpty {
          Divider()
          Button("Default (one bar)" + (newChordBeats == nil ? "  ✓" : "")) {
            state.send(command: LengthOptions.command(beats: nil, selection: []))
          }
        }
        Divider()
        Button("Custom…") { showingCustomLength = true }
      } label: {
        Text(title)
      }
      .fixedSize()
      if newChordBeats != nil {
        Circle().fill(Color.accentColor).frame(width: 6, height: 6).accessibilityHidden(true)
      }
    }
    .help(selection.isEmpty ? "The length of the chords you add from now on" : "Set the length of the selected chords")
    .accessibilityElement(children: .contain)
    .accessibilityLabel("Length")
    .accessibilityValue(title)
    .probeFrame("transport.length")
    .popover(isPresented: $showingCustomLength, arrowEdge: .leading) {
      CustomLengthView(initial: lengths.first ?? LengthOptions.newChordBeats(newChordBeats, meter: meter)) { beats in
        showingCustomLength = false
        state.send(command: LengthOptions.command(beats: beats, selection: selection))
      }
      .environmentObject(state)
    }
  }
}

/// The Thru switch (`ChordLabState.thru`): the transport row's, and the follower panel's (a follower keeps its own
/// Thru). Hidden when the snapshot has no `midiThru` (an older plug-in).
struct ThruToggle: View {
  @EnvironmentObject var state: ChordLabState

  var body: some View {
    if state.snapshot?.midiThru != nil {
      Toggle(isOn: state.thru) { Text("Thru").foregroundStyle(.white) }
        .toggleStyle(.accentSwitch)
        .help("Pass incoming MIDI notes to the output")
        .accessibilityLabel("Pass MIDI through")
    }
  }
}

/// Panic (`ChordLabState.panic`): the transport row's, and the follower panel's.
struct PanicButton: View {
  @EnvironmentObject var state: ChordLabState

  var body: some View {
    Button("Panic") { state.panic() }
      .help("Silence every sounding note")
      .accessibilityLabel("Silence every sounding note")
  }
}

struct TransportBarView_Previews: PreviewProvider {
  static var previews: some View {
    TransportBarView().environmentObject(ChordLabState(numParams: kNumParams))
      .padding().background(PaletteView.background).frame(width: 900)
  }
}
