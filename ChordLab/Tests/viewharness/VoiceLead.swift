import AppKit
import SwiftUI

extension Harness {
  nonisolated static let voiceLeadSizes = [CGSize(width: 700, height: 632), CGSize(width: 879, height: 800),
                                           CGSize(width: 880, height: 800), CGSize(width: 900, height: 800)]

  /// The Voices menu's native rows and actions, its place in the editor, and the voicing texts.
  func checkVoiceLead(size: CGSize) {
    for mode in VoiceLeadingOptions.allCases {
      let defaults = MemoryDefaults()
      let shell = ShellStub()
      let state = ChordLabState(sendCommand: { tag, data in shell.receive(tag: tag, data: data) },
                                mouseButtonsDown: { false }, clipboardToken: "doc-1", defaults: defaults,
                                followDismissals: FollowDismissals())
      state.applySnapshot(json: json("snapshot-tracks.json") {
        $0["voiceLeading"] = mode.rawValue
        $0["autoVoiceLead"] = mode != .off
        $0["selectedEventIds"] = [Int]()
        $0["selectedEventId"] = NSNull()
        $0["newChordBeats"] = 63.75   // "New: 63.75 beats", with the custom length dot
      })
      if size == Self.voiceLeadSizes[0] {
        checkVoiceLeadMenu(state, shell: shell, mode: mode)
      }
      for follow in [false, true] {
        if follow { state.applyLinkState(json: data("link-state-leader.json")) }
        let name = "voice-lead-\(mode.rawValue)\(follow ? "-follow" : "")-\(Int(size.width))x\(Int(size.height))"
        print("  -- \(name)")
        let probe = FrameProbe()
        let (host, window) = render(editorRoot(state, defaults: defaults, probe: probe, size: size), size: size, probe: probe)
        let r = Render(scenario: name, size: size, state: state, shell: shell, frames: probe.frames, host: host)
        writePNG(host, to: out.appendingPathComponent(name + ".png"))
        check(!window.isVisible, "\(name): the window was never on screen")
        checkEditor(r, banner: false, followMenu: follow)
        let layout = checkTransportLayouts(r)
        // The widest Length title. The rows per width are those of the switch this menu replaced: 3, 2, 2, 2
        // without Follow and 3, 3, 2, 2 with it. 879 pt without Follow is the tight one: there the Transpose
        // switch is still in this row, and the longest title ("Voices: Contrary") leaves about 2 pt.
        let expected = size.width == 700 || (size.width == 879 && follow) ? 3 : 2
        check(layout == expected, "\(name): uses \(expected) rows (measured \(layout.map(String.init) ?? "none"))")
        checkVoiceLeadPlacement(r)
        window.contentView = nil
        window.close()
      }
      if size == Self.voiceLeadSizes[0] {
        checkVoicingTexts(state, mode: mode)
      }
    }
  }

  /// The menu fits its group. Transpose is either after Voices in that group or in the key bar.
  private func checkVoiceLeadPlacement(_ r: Render) {
    guard let menu = r.frames["transport.voiceLead"], let voicing = r.frames["transport.voicing"],
          let keyBar = r.frames["keyBar"] else {
      check(false, "\(r.scenario): the Voices menu, voicing row and key bar were laid out")
      return
    }
    check(inside(menu, voicing), "\(r.scenario): Voices lies inside its row")
    let inTransport = r.frames["transport.transpose"]
    let inKeyBar = r.frames["keyBar.transpose"]
    if r.size.width < ContentView.keyBarSwitchMinWidth {
      check(inKeyBar == nil && inTransport.map { inside($0, voicing) && $0.minX >= menu.maxX } == true,
            "\(r.scenario): Transpose with key follows Voices (\(describe(inTransport)))")
    } else {
      check(inTransport == nil && inKeyBar.map { inside($0, keyBar) } == true,
            "\(r.scenario): Transpose with key sits in the key bar (\(describe(inKeyBar)))")
    }
  }

  /// Reads and clicks the same items the transport menu builds. Each click starts from the same snapshot.
  private func checkVoiceLeadMenu(_ state: ChordLabState, shell: ShellStub, mode: VoiceLeadingOptions) {
    let menu = NSHostingMenu(rootView: TransportBarView.voiceLeadMenuItems(state))
    menu.update()
    let items = menu.items
    let names = ["off", "smooth", "contrary"]
    check(items.map(\.title) == ["Off", "Smooth", "Contrary"], "\(mode.title): native titles in order")
    check(items.map(\.subtitle) == ["Each chord keeps its own inversion and octave",
                                     "Each chord moves as little as possible from the one before",
                                     "Chords move against the bass where they can"], "\(mode.title): native subtitles")
    check(items.map(\.state) == names.map { $0 == mode.rawValue ? .on : .off }, "\(mode.title): only the current choice is ticked")
    if mode == .contrary { writeVoiceLeadChoices(items) }
    for (index, name) in names.enumerated() where items.indices.contains(index) {
      let sent = messages(shell) { menu.performActionForItem(at: index) }
      let expected: [String: Any] = ["schema": 1, "lineage": state.clipboardToken, "cmd": "setVoiceLeading", "mode": name]
      check(name == mode.rawValue ? sent.isEmpty : Self.isOnly(sent, expected),
            "\(mode.title): choosing \(name) sends \(name == mode.rawValue ? "nothing" : "one mode change") (\(Self.describe(sent)))")
    }
  }

  /// Draws the native items' contents because a menu cannot open in the offscreen window.
  private func writeVoiceLeadChoices(_ items: [NSMenuItem]) {
    let size = CGSize(width: 420, height: 138)
    let root = VStack(alignment: .leading, spacing: 10) {
      ForEach(items.indices, id: \.self) { index in
        let item = items[index]
        HStack(alignment: .top, spacing: 8) {
          Text(item.state == .on ? "✓" : "").frame(width: 12)
          VStack(alignment: .leading, spacing: 2) {
            Text(item.title)
            if let subtitle = item.subtitle {
              Text(subtitle).font(.callout).foregroundStyle(.secondary)
            }
          }
        }
      }
    }
    .padding(12)
    .frame(width: size.width, height: size.height, alignment: .topLeading)
    .background(Color(nsColor: .windowBackgroundColor))
    let (host, window) = render(root, size: size, probe: FrameProbe())
    writePNG(host, to: out.appendingPathComponent("voice-lead-choices.png"))
    check(!window.isVisible, "the choices window was never on screen")
    window.contentView = nil
    window.close()
  }

  /// The popover and hover tip are rendered together offscreen for each chord of the Contrary fixture.
  private func checkVoicingTexts(_ state: ChordLabState, mode: VoiceLeadingOptions) {
    state.applySnapshot(json: json("snapshot-contrary.json") {
      $0["voiceLeading"] = mode.rawValue
      $0["autoVoiceLead"] = mode != .off
      if mode != .contrary {
        var events = $0["events"] as! [[String: Any]]
        events[1]["voicing"] = [67, 71, 74]
        events[1]["voicingNames"] = ["G4", "B4", "D5"]
        $0["events"] = events
      }
    })
    let second = mode == .off ? ("Default voicing", "Inversion 0 · bass G4", "Octave 0",
                                 "Default voicing · Inversion 0 · bass G4 · Octave 0")
      : ("Automatic voicing", "Manual inversion 0", "Manual Octave 0",
         "Automatic voicing · bass \(mode == .smooth ? "G4" : "B4")")
    let expected = [("Default voicing", "Inversion 0 · bass A4", "Octave 0",
                     "Default voicing · Inversion 0 · bass A4 · Octave 0"), second,
                    ("Manual voicing", "Inversion 1 · bass A4", "Octave 0",
                     "Manual voicing · Inversion 1 · bass A4 · Octave 0")]
    let events = state.snapshot?.events ?? []
    check(events.count == expected.count, "\(mode.title): the fixture supplies the three chords")
    for (event, (status, inversion, octave, detail)) in zip(events, expected) {
      let probe = FrameProbe()
      let size = CGSize(width: 640, height: 280)
      let root = HStack(alignment: .top, spacing: 20) {
        VoicingPopoverView(eventId: event.id)
        BlockDetailView(event: event, snapshot: state.snapshot)
      }
      .environmentObject(state)
      .environment(\.frameProbe, probe)
      .padding(12)
      .frame(width: size.width, height: size.height, alignment: .topLeading)
      let (_, window) = render(root, size: size, probe: probe)
      let name = "\(mode.title), chord \(event.id)"
      for (key, text) in [("voicing.status", status), ("voicing.inversion", inversion), ("voicing.octave", octave),
                          ("blockDetail.voicing", detail)] {
        check(probe.frames["\(key).\(text)"] != nil, "\(name): \(key) reads \(text)")
      }
      let explanations = probe.frames.keys.filter { $0.hasPrefix("voicing.explanation.") }
      let explanation = "voicing.explanation.Voice leading chose these notes; changing a setting below makes the chord manual."
      check(explanations == (status == "Automatic voicing" ? [explanation] : []), "\(name): the explanation matches the status")
      window.contentView = nil
      window.close()
    }
  }
}
