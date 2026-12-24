import AppKit
import SwiftUI

// MARK: - The block menu's Transpose all chords submenu (progression octave design O12, O13; plan Task 6)

extension Scenario {
  /// The Transpose all chords mode, one size.
  static let transposeMenu: [Scenario] = [
    Scenario.custom(name: "transpose-menu", sizes: [ViewHarness.sizes[0]]) { h, _ in h.checkTransposeMenu() },
  ]
}

extension Harness {
  /// The submenu "Transpose all chords" of block 4's menu, read from the editor as a right-click asks for it, at four
  /// settings of the progression octave: its items, the status line and the greyed ends of the range. Then "Down an
  /// octave" and "Up an octave" chosen: one command each and nothing else, no preview (O15); and chosen from a menu
  /// built on another document: none.
  func checkTransposeMenu() {
    let title = "Transpose all chords"
    let rig = AlternativesRig(self, selection: [4])
    let editor = alternativesEditor(rig)
    defer { editor.window.close() }
    func show(_ value: Int) {
      rig.edit { $0["progressionOctave"] = ["value": value, "min": -3, "max": 2] }
      editor.settled()
    }
    func commands() -> [[String: Any]] { rig.shell.sent.filter { $0.tag == kMsgTagCommand }.compactMap(\.json) }

    let trees: [(value: Int, items: [String])] = [
      (0, ["Up an octave", "Down an octave"]),
      (-2, ["Chords are 2 octaves down  [off]", "Up an octave", "Down an octave"]),
      (-3, ["Chords are 3 octaves down  [off]", "Up an octave", "Down an octave  [off]"]),
      (2, ["Chords are 2 octaves up  [off]", "Up an octave  [off]", "Down an octave"]),
    ]
    for (value, items) in trees {
      show(value)
      let tree = submenu(editor.blockMenu(4), title).map { menuTree($0) } ?? []
      print("transpose menu at \(value): \(tree)")
      check(tree == ["Up a semitone", "Down a semitone", "—"] + items,
            "at \(value): the semitones, a separator, then \(items) (\(tree))")
    }

    // Chosen: one command, one step, answered inside the send with the moved setting as a new revision, and still no
    // other message of any kind once that answer is in (a preview after an applied edit would be one).
    for (item, direction) in [("Down an octave", -1), ("Up an octave", 1)] {
      show(0)
      guard let menu = submenu(editor.blockMenu(4), title) else {
        return check(false, "the block menu has \"\(title)\"")
      }
      rig.shell.clear()
      let revision = rig.state.snapshot?.revision ?? 0
      choose(item, in: menu, "at 0")
      editor.settled()
      check(rig.state.snapshot?.progressionOctave?.value == direction && rig.state.snapshot?.revision == revision + 1,
            "\"\(item)\" is answered: the setting is \(direction), one revision on")
      let sent = rig.shell.sent
      let command = sent.first?.json
      check(sent.count == 1 && sent.first?.tag == kMsgTagCommand
              && command?["cmd"] as? String == "shiftProgressionOctave" && command?["direction"] as? Int == direction,
            "\"\(item)\" sends one shiftProgressionOctave, direction \(direction), and nothing else (\(sent))")
    }

    // The menu built on document A, chosen once document B is loaded.
    guard let stale = submenu(editor.blockMenu(4), title) else {
      return check(false, "the block menu has \"\(title)\" again")
    }
    rig.state.clipboardToken = "doc-2"
    rig.shell.clear()
    choose("Down an octave", in: stale, "a stale menu")
    check(rig.shell.sent.isEmpty,
          "the menu built on document A sends nothing on document B (\(commandNames(commands())))")
  }
}
