import SwiftUI

/// Transport row above the sequence bar: Follow Live (the progression plays while Live's transport runs;
/// off, it is silent and previews still work), Loop (the progression repeats; off, it plays once and stops
/// at its end), Thru (the notes on the MIDI input pass to the output; `ChordLabState.thru` over the
/// snapshot's `midiThru`, sending `setMidiThru`; hidden when the snapshot has no `midiThru`, an older
/// plug-in), and Panic. The Follow Live and Loop switches show the snapshot's `followHost` and `progressionLoop`
/// and send `setFollowHost` and `setProgressionLoop`. `AccentSwitchToggleStyle` keeps their on state visible
/// while Live's key window is elsewhere. The Voices menu shows the snapshot's Off, Smooth or Contrary mode and sends
/// `setVoiceLeading` when another mode is chosen. Smooth and Contrary can re-voice chords after the first,
/// keeping manual voicings (contrary motion design D4). The switches and menu follow the plug-in's snapshots.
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
/// strip editing (Record, Presets, Feel, Length, Follow). Each group keeps its ideal width (`fixedSize`),
/// so a candidate fits only when every row fits without wrapping. The harness measured playback at 333 pt,
/// voicing at 378.5 / 406 / 412 pt (Off / Smooth / Contrary) with Transpose here and 212 / 239.5 / 245.5 pt
/// without it, and strip editing with the widest Length title at 409 pt or 511.5 pt with Follow.
/// The third row costs 32 pt. The 632-pt minimum height keeps one full palette row (76 pt or more) in view.
struct TransportBarView: View {
  @EnvironmentObject var state: ChordLabState
  @State private var showingPresets = false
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

  var body: some View {
    ViewThatFits(in: .horizontal) {
      HStack(spacing: 16) {
        playbackControls
        editingControls
        Spacer(minLength: 0)
      }
      VStack(alignment: .leading, spacing: 8) {
        HStack(spacing: 16) {
          playbackControls
          Spacer(minLength: 0)
        }
        HStack(spacing: 16) {
          editingControls
          Spacer(minLength: 0)
        }
      }
      VStack(alignment: .leading, spacing: 8) {
        HStack(spacing: 16) {
          playbackControls
          Spacer(minLength: 0)
        }
        HStack(spacing: 16) {
          voicingControls
          Spacer(minLength: 0)
        }
        HStack(spacing: 16) {
          stripControls
          Spacer(minLength: 0)
        }
      }
    }
    .font(.body)
    .probeFrame("transportBar")
  }

  private var playbackControls: some View {
    HStack(spacing: 16) {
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

  private var editingControls: some View {
    HStack(spacing: 16) {
      voicingControls
      stripControls
    }
    .fixedSize(horizontal: true, vertical: false)
  }

  /// Voices, the Transpose with key switch when it is here, and + Section.
  private var voicingControls: some View {
    HStack(spacing: 16) {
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
      Toggle(isOn: Binding(get: { choice == current }, set: { isOn in
        let current = VoiceLeadingOptions.current(in: state.snapshot)
        guard isOn, let command = VoiceLeadingOptions.command(choosing: choice, current: current) else { return }
        state.send(command: command)
      })) {
        Text(choice.title)
        Text(choice.explanation)
      }
    }
  }

  /// Record, Presets, Feel and Length, each hidden for an older plug-in that lacks what it needs; then Follow, shown
  /// while another ChordLab offers tracks to play.
  private var stripControls: some View {
    HStack(spacing: 16) {
      if state.snapshot?.selectedEventIds != nil {
        Toggle(isOn: $state.recording) { Text("Record").foregroundStyle(.white) }
          .toggleStyle(.accentSwitch)
          .help("Pressing a palette chord adds it after the selected one, as long as you hold it (a press under 0.2 s: the new-chord length)")
          .accessibilityLabel("Record palette presses")
      }
      if state.snapshot?.presets != nil {
        Button("Presets") { showingPresets.toggle() }
          .help("Load a well-known progression in the project key")
          .accessibilityLabel("Progression presets")
          .popover(isPresented: $showingPresets, arrowEdge: .bottom) {
            PresetsPopoverView { showingPresets = false }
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
