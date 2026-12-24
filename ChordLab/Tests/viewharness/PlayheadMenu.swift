import AppKit
import Combine
import SwiftUI

/// The playhead and the menus (a look in Live, 2026-12-24): while Live played, the submenus of a chord's right-click
/// menu would not open. The plug-in pushes the playhead about 15 times a second, and each push used to be a change of
/// the editor's state, so every view that observes it ran its body again and SwiftUI built the open menu's items anew
/// under the mouse: no submenu got its turn. A menu that is not on screen is never rebuilt, so the harness cannot
/// see the menu fail; it checks the cause instead: a push moves the playhead's own views and announces nothing else.
extension Scenario {
  static let playheadMenu: [Scenario] = [
    Scenario.custom(name: "menu-while-playing", sizes: [ViewHarness.sizes[0]]) { h, _ in h.checkMenuWhilePlaying() }
  ]
}

extension Harness {
  /// A transport push at `ppq` beats, playing, as the plug-in sends it.
  func pushPlayhead(_ state: ChordLabState, ppq: Double, playing: Bool = true) {
    state.applyTransport(json: Data("{\"schema\":1,\"ppq\":\(ppq),\"playing\":\(playing),\"bpm\":96}".utf8))
  }

  func checkMenuWhilePlaying() {
    let rig = AlternativesRig(self, selection: [4])
    let editor = alternativesEditor(rig)
    defer { editor.window.close() }
    guard let events = rig.state.snapshot?.events, events.count >= 2 else {
      return check(false, "the rig has a progression")
    }
    let first = events[0], second = events[1]
    var announced = 0
    let watch = rig.state.objectWillChange.sink { _ in announced += 1 }
    defer { watch.cancel() }

    // Seven pushes inside the first chord, a fifteenth of a beat apart.
    for step in 0...6 {
      pushPlayhead(rig.state, ppq: first.startBeat + 0.1 + Double(step) / 15)
      editor.settled()
    }
    check(announced == 0, "seven playhead pushes: the editor's state announces no change (\(announced) announced)")
    check(rig.state.transport?.ppq == first.startBeat + 0.1 + 6.0 / 15 && rig.state.bpm == 96,
          "the state still reads the last push and its tempo (\(String(describing: rig.state.transport)))")
    check(editor.probe.frames["strip.sounding.\(first.id)"] != nil && editor.probe.frames["strip.sounding.\(second.id)"] == nil,
          "the first chord is drawn as sounding, the second is not")

    // On to the second chord's first beat: the line sits on its leading edge, and the brighter block follows.
    pushPlayhead(rig.state, ppq: second.startBeat)
    editor.settled()
    if let line = editor.probe.frames["strip.playhead"], let block = editor.probe.frames["block.\(second.id)"] {
      check(abs(line.midX - block.minX) < 0.5 && line.width == 2,
            "the playhead is a 2-point line on the second chord's leading edge (\(describe(line)), \(describe(block)))")
    } else {
      check(false, "the playhead and the second chord were laid out")
    }
    check(editor.probe.frames["strip.sounding.\(first.id)"] == nil && editor.probe.frames["strip.sounding.\(second.id)"] != nil,
          "the second chord is drawn as sounding now, the first no longer")
    check(announced == 0, "the chord change announces nothing either (\(announced) announced)")

    // Stopped: the line and the brighter block go.
    pushPlayhead(rig.state, ppq: second.startBeat, playing: false)
    editor.settled()
    check(editor.probe.frames["strip.playhead"] == nil && editor.probe.frames["strip.sounding.\(second.id)"] == nil,
          "stopped: no playhead, no sounding chord")

    // The chord's menu is what it was (built from the snapshot alone).
    let titles = blockMenuTitles(editor.blockMenu(4))
    check(titles.contains("Octave") && titles.contains("Inversion") && titles.contains("Transpose all chords"),
          "the chord's menu still has its three submenus (\(titles))")
  }
}
