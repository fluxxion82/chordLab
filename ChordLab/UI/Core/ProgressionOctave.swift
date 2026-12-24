import Foundation

/// The progression octave in the block menu's "Transpose all chords" submenu (progression octave design O12): the two
/// items' titles, the status line above them, when each item is enabled and the command it sends. The setting is the
/// snapshot's `progressionOctave`; the engine moves the chords and refuses a step it cannot take.
///
/// Depends on nothing but Foundation and the snapshot's types; unit-tested by the `ChordLabUICore` package
/// (Tests/ChordLabUICoreTests/ProgressionOctaveTests.swift).
enum ProgressionOctaveMenu {
  static let upTitle = "Up an octave"
  static let downTitle = "Down an octave"

  /// The setting; 0 when the snapshot has none.
  static func value(in snapshot: Snapshot?) -> Int {
    snapshot?.progressionOctave?.value ?? 0
  }

  /// The greyed status line ("Chords are 2 octaves down"); nil at the normal octave.
  static func status(in snapshot: Snapshot?) -> String? {
    let value = value(in: snapshot)
    guard value != 0 else { return nil }
    return "Chords are \(value.magnitude) \(value.magnitude == 1 ? "octave" : "octaves") \(value < 0 ? "down" : "up")"
  }

  /// Whether one step in `direction` (-1 or 1) stays inside the snapshot's range; true when it gives none (the engine
  /// answers then).
  static func isEnabled(direction: Int, in snapshot: Snapshot?) -> Bool {
    guard let octave = snapshot?.progressionOctave else { return true }
    return direction < 0 ? octave.value > octave.min : octave.value < octave.max
  }

  /// What the item sends, or nil when the document's lineage (`current`) is no longer the one the menu was built on
  /// (`drawn`).
  static func command(direction: Int, drawn: String, current: String) -> [String: Any]? {
    guard drawn == current else { return nil }
    return ["cmd": "shiftProgressionOctave", "direction": direction]
  }
}
