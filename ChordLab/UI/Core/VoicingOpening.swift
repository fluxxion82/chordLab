import Foundation

/// An opening of the voicing popover (move a note design M10): the chord, and the document lineage the control that
/// opened it was drawn for, which the popover's own controls then carry (`VoicingActions`' `drawn`).
///
/// Depends on nothing; unit-tested by the `ChordLabUICore` package (Tests/ChordLabUICoreTests/VoicingOpeningTests.swift).
struct VoicingOpening: Equatable {
  let eventId: Int
  let lineage: String

  /// The opening on chord `eventId` from a control drawn for the lineage `drawn`, after `select` has selected the chord;
  /// nil when that is not the document's lineage (`current`): before selecting, then nothing is selected, or after it,
  /// since the selection's answer can itself bring another document whose chords reuse the ids.
  static func make(eventId: Int, drawn: String, current: () -> String, select: () -> Void) -> VoicingOpening? {
    guard drawn == current() else { return nil }
    select()
    guard drawn == current() else { return nil }
    return VoicingOpening(eventId: eventId, lineage: drawn)
  }
}
