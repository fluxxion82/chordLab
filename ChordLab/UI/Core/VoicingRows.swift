import Foundation

/// One note of a chord in the voicing popover (move a note design M10, M11): what it is called now, how far it is
/// moved from its home spot, and the two buttons' states and labels.
struct VoicingRow: Equatable, Identifiable {
  /// The chord tone the note is: `moveChordNote`'s `tone`, and the row's identity, whatever the note's pitch.
  let tone: Int
  /// The sounding MIDI pitch.
  let pitch: Int
  /// The note's current name as drawn ("E♭5").
  let name: String
  /// The note's current name as spoken ("E flat 5").
  let spokenName: String
  /// How many octaves the note is moved: -1, 0 or 1.
  let move: Int

  var id: Int { tone }
  var canMoveUp: Bool { move < 1 }
  var canMoveDown: Bool { move > -1 }
  /// The up button's tooltip and accessibility label: "Move E flat 5 up an octave".
  var upLabel: String { "Move \(spokenName) up an octave" }
  /// The down button's: "Move E flat 5 down an octave".
  var downLabel: String { "Move \(spokenName) down an octave" }
  /// Where a moved note went, as spoken; nil at home.
  var value: String? {
    if move > 0 { return "moved up an octave" }
    if move < 0 { return "moved down an octave" }
    return nil
  }
}

/// The rows of a chord's notes, the command their buttons send and what sounds after it (move a note design M9–M12).
/// The snapshot says which chord tone each sounding note is and how far it is moved; nothing here knows any theory.
///
/// Depends on nothing but Foundation, the snapshot's types and `GenerateOutcome`; unit-tested by the `ChordLabUICore`
/// package (Tests/ChordLabUICoreTests/VoicingRowsTests.swift).
enum VoicingRows {
  /// How long a chord sounds after a voicing command (M12), as a row of Try another chord does.
  static let hearSeconds = 0.6

  /// One row per sounding note of `event`, ordered by where the note sits with no moves (its pitch less 12 per octave
  /// moved), the highest first: a row keeps its place when its note moves past another. Empty when the snapshot lacks
  /// `voicingTones`, `toneMoves` or `voicingNames` (an older plug-in build), or when they do not line up with `voicing`:
  /// one name and one tone per note, every chord tone sounding exactly once.
  static func rows(of event: EventJSON) -> [VoicingRow] {
    guard let tones = event.voicingTones, let moves = event.toneMoves, let names = event.voicingNames,
          tones.count == event.voicing.count, names.count == event.voicing.count,
          tones.sorted() == Array(moves.indices) else { return [] }
    return event.voicing.indices.map { i in
      VoicingRow(tone: tones[i], pitch: event.voicing[i], name: ChordSymbol.glyphs(names[i]),
                 spokenName: ChordSymbol.spokenNote(names[i]), move: moves[tones[i]])
    }
    .sorted { $0.pitch - 12 * $0.move > $1.pitch - 12 * $1.move }
  }

  /// `moveChordNote`: the note of `row` in event `eventId` one octave up or down (one undo step; json_api.h).
  static func command(eventId: Int, row: VoicingRow, up: Bool) -> [String: Any] {
    ["cmd": "moveChordNote", "id": eventId, "tone": row.tone, "direction": up ? 1 : -1]
  }

  /// What to play once after a voicing command (M12): the notes and velocity of event `eventId` in `snapshot`, the one
  /// that answered it; nil unless the command was applied to this document and the event is still there.
  static func heard(after outcome: GenerateOutcome, eventId: Int,
                    in snapshot: Snapshot?) -> (pitches: [Int], velocity: Int)? {
    guard outcome == .applied, let event = snapshot?.events.first(where: { $0.id == eventId }) else { return nil }
    return (event.voicing, event.velocity)
  }
}
