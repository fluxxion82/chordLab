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
    let board = MemoryPasteboard()
    rig.state.pasteboard = board
    // The chords two octaves down, so Transpose all chords carries every item it can have, its status line included.
    rig.edit { $0["progressionOctave"] = ["value": -2, "min": -3, "max": 2] }
    let editor = alternativesEditor(rig)
    defer { editor.window.close() }
    guard let events = rig.state.snapshot?.events, events.count >= 2 else {
      return check(false, "the rig has a progression")
    }
    let first = events[0], second = events[1]
    var announced = 0
    let watch = rig.state.objectWillChange.sink { _ in announced += 1 }
    defer { watch.cancel() }
    editor.settled()
    let blocksBuilt = editor.probe.runs["strip.block"] ?? 0
    check(blocksBuilt >= events.count, "the strip built its blocks (\(blocksBuilt) runs)")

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
    let blocksNow = editor.probe.runs["strip.block"] ?? 0
    check(blocksNow == blocksBuilt,
          "eight pushes built no block of the strip, and so no block's menu, again (\(blocksNow - blocksBuilt) runs)")

    // The chord's menu while it plays: its three submenus with their entries.
    let playing = editor.blockMenu(4)
    let octaves = submenu(playing, "Octave")?.items.map(\.title) ?? []
    let inversions = submenu(playing, "Inversion")?.items.count ?? 0
    let transposes = submenu(playing, "Transpose all chords").map { menuTree($0) } ?? []
    check(octaves.count == 3 && inversions >= 3
            && transposes == ["Up a semitone", "Down a semitone", "—", "Chords are 2 octaves down  [off]",
                              "Up an octave", "Down an octave"],
          "playing: Octave, Inversion and Transpose all chords are submenus with their entries (\(octaves), \(inversions), \(transposes))")

    // Stopped: the line and the brighter block go.
    pushPlayhead(rig.state, ppq: second.startBeat, playing: false)
    editor.settled()
    check(editor.probe.frames["strip.playhead"] == nil && editor.probe.frames["strip.sounding.\(second.id)"] == nil,
          "stopped: no playhead, no sounding chord")

    // Paste after follows a copy, though the pasteboard is not published and no push redraws the strip any more.
    func pasteAfterEnabled() -> Bool? { editor.blockMenu(4)?.items.first { $0.title == "Paste after" }?.isEnabled }
    check(pasteAfterEnabled() == false, "nothing copied yet: Paste after is disabled")
    check(rig.state.copyChords([4]), "the chord is copied")
    editor.settled()
    check(pasteAfterEnabled() == true, "after the copy, with nothing else changed: Paste after is enabled")

    // Another writer (another app, a copy of notes): the chords are gone, and the editor's timer finds out.
    board.clear()
    _ = board.write(ClipboardItem(type: "public.utf8-plain-text", data: Data("words".utf8), text: "words"))
    announced = 0
    rig.state.notePasteboardChange()
    editor.settled()
    check(announced == 1 && pasteAfterEnabled() == false,
          "another writer replaced the chords: one change announced, Paste after is disabled (\(announced) announced)")

    // Another app copies something else: still no chords, so nothing to say.
    board.clear()
    _ = board.write(ClipboardItem(type: "public.utf8-plain-text", data: Data("more words".utf8), text: "more words"))
    rig.state.notePasteboardChange()
    check(announced == 1, "a change that leaves Paste after as it is announces nothing (\(announced) announced)")

    // A second ChordLab on the same pasteboard copies a chord: this one's Paste after follows.
    let other = AlternativesRig(self, selection: [4])
    other.state.pasteboard = board
    check(other.state.copyChords([4]), "another ChordLab copies a chord")
    rig.state.notePasteboardChange()
    editor.settled()
    check(pasteAfterEnabled() == true, "after a copy in another ChordLab: Paste after is enabled here")

    // Nothing changed: the timer's call announces nothing.
    announced = 0
    rig.state.notePasteboardChange()
    rig.state.notePasteboardChange()
    check(announced == 0, "the pasteboard unchanged: the timer's call announces nothing (\(announced) announced)")
  }
}
