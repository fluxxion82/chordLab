import Foundation

/// The status line's text for an error the engine sent (keep a note design K6, plan D7a). The engine wraps every
/// refusal in the command's name ("\"generateBass\" refused: At most 1024 notes per track"), and the line shows that
/// after "Error: ". Keep a note's refusal is read alone, and so is every refusal of a progression octave
/// step (progression octave design O12).
///
/// Depends on nothing but Foundation; unit-tested by the `ChordLabUICore` package
/// (Tests/ChordLabUICoreTests/StatusTextTests.swift).
enum StatusText {
  /// Keep a note's refusal: the note it would play rests under every chord asked for, so the line would be empty (keep a
  /// note design K4, K6).
  static let nothingToPlay = "Keep a note has nothing to play here."

  /// How every refusal of a progression octave step starts; its reason follows.
  private static let octaveRefusal = "\"shiftProgressionOctave\" refused: "

  /// The line for `lastError`: `nothingToPlay` alone when it is exactly that refusal of either generate command, the
  /// reason alone for a refused progression octave step, otherwise "Error: " and the engine's text. The whole string is
  /// compared for the first and its start for the second, so an error that only quotes a refusal keeps its form.
  static func error(_ lastError: String) -> String {
    if lastError.hasPrefix(octaveRefusal) { return String(lastError.dropFirst(octaveRefusal.count)) }
    let refusals = ["generateBass", "generateLead"].map { "\"\($0)\" refused: \(nothingToPlay)" }
    return refusals.contains(lastError) ? nothingToPlay : "Error: \(lastError)"
  }
}
