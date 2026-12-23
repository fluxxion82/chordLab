import Foundation

/// What the chords of a section, or of a progression without sections, say about keeping a note (keep a note design
/// K10–K14; plan D16, D20): every chord already has it (`shared`), or one swap would give it to every chord (`swap`).
/// Read off the snapshot's `hint` members, which the engine works out and words; nothing here computes one. The
/// section menu, the standing line and Try another chord's two lines all read it here.
///
/// A clicked swap is held to what was drawn by a `HintTarget`: the document, its revision, where the hint stood and
/// the whole hint (`isCurrent`).
///
/// Depends on nothing but Foundation and the snapshot's types; unit-tested by the `ChordLabUICore` package
/// (Tests/ChordLabUICoreTests/KeepHintTests.swift).
enum KeepHint: Equatable {
  /// The one swap a hint offers, with every member it needs.
  struct Swap: Equatable {
    /// The event to change, the chord it holds and the chord to put there.
    let eventId: Int
    let note: HintNoteJSON
    let from: HintChordJSON
    let to: HintChordJSON
    /// "Change G to Gsus4 to keep C in every chord.", and "Keeps C in every chord." for that row of the list.
    let text: String
    let rowText: String
  }

  case shared(note: HintNoteJSON, text: String)
  case swap(Swap)

  // MARK: From the snapshot

  /// `json` as a hint; nil for none, for a kind this build does not know and for a swap with a member missing.
  static func value(_ json: HintJSON?) -> KeepHint? {
    guard let json else { return nil }
    switch json.kind {
    case "shared":
      return .shared(note: json.note, text: json.text)
    case "swap":
      guard let eventId = json.eventId, let from = json.from, let to = json.to, let rowText = json.rowText else {
        return nil
      }
      return .swap(Swap(eventId: eventId, note: json.note, from: from, to: to, text: json.text, rowText: rowText))
    default:
      return nil
    }
  }

  /// Section `id`'s hint; nil while following, without that section or with nothing to say.
  static func forSection(_ id: Int, in snapshot: Snapshot?, following: Bool) -> KeepHint? {
    following ? nil : value(json(sectionId: id, in: snapshot))
  }

  /// The whole progression's hint, which stands above the strip only while there are no sections (K13); nil while
  /// following.
  static func standing(in snapshot: Snapshot?, following: Bool) -> KeepHint? {
    following ? nil : value(json(sectionId: nil, in: snapshot))
  }

  /// The hint that covers event `eventId`: its section's, or the standing one without sections (K12).
  static func covering(eventId: Int, in snapshot: Snapshot?, following: Bool) -> KeepHint? {
    guard let snapshot, let index = snapshot.events.firstIndex(where: { $0.id == eventId }) else { return nil }
    guard let sections = snapshot.sections, !sections.isEmpty else {
      return standing(in: snapshot, following: following)
    }
    let holder = sections.filter { $0.firstEventIndex <= index }.max { $0.firstEventIndex < $1.firstEventIndex }
    return holder.flatMap { forSection($0.id, in: snapshot, following: following) }
  }

  /// The `hint` member of section `sectionId`, or for nil the snapshot's own, which counts only without sections.
  private static func json(sectionId: Int?, in snapshot: Snapshot?) -> HintJSON? {
    guard let snapshot else { return nil }
    let sections = snapshot.sections ?? []
    guard let sectionId else { return sections.isEmpty ? snapshot.hint : nil }
    return sections.first { $0.id == sectionId }?.hint
  }

  // MARK: What it says (D16, D27)

  /// The sentence as drawn: the engine's, its accidentals as glyphs.
  var sentence: String {
    switch self {
    case .shared(_, let text): return HarmonyText.sentenceGlyphs(text)
    case .swap(let swap): return HarmonyText.sentenceGlyphs(swap.text)
    }
  }

  /// The section menu's item: a swap opens a list, so its stop becomes "…"; a shared note opens nothing and keeps it.
  var menuTitle: String {
    guard case .swap = self else { return sentence }
    return (sentence.hasSuffix(".") ? String(sentence.dropLast()) : sentence) + "…"
  }

  /// The sentence in words: "Change G major to G suspended fourth to keep C in every chord.".
  var spoken: String {
    switch self {
    case .shared(let note, _):
      return "Every chord has \(note.spoken)."
    case .swap(let swap):
      return "Change \(ChordSymbol.spokenName(symbol: swap.from.symbol, type: swap.from.type)) to "
        + "\(ChordSymbol.spokenName(symbol: swap.to.symbol, type: swap.to.type)) to keep \(swap.note.spoken) "
        + "in every chord."
    }
  }

  /// The line under the swap's row in Try another chord ("Keeps C in every chord."); nil for a shared note.
  var rowSentence: String? {
    guard case .swap(let swap) = self else { return nil }
    return HarmonyText.sentenceGlyphs(swap.rowText)
  }

  /// `rowSentence` in words.
  var rowSpoken: String? {
    guard case .swap(let swap) = self else { return nil }
    return "Keeps \(swap.note.spoken) in every chord."
  }

  // MARK: The target (D20)

  /// What a click on the swap of section `sectionId` (nil: the standing one) captures as it is drawn; nil when there
  /// is no swap there or the snapshot has no revision to hold it to.
  static func target(sectionId: Int?, snapshot: Snapshot?, lineage: String, following: Bool) -> HintTarget? {
    guard !following, let revision = snapshot?.revision, let hint = json(sectionId: sectionId, in: snapshot),
          case .swap? = value(hint) else { return nil }
    return HintTarget(clipboardToken: lineage, revision: revision, sectionId: sectionId, hint: hint)
  }

  /// Whether `target` still holds: not following, the same document at the same revision, the same hint in the same
  /// place (for a standing one still no sections), and its event there with the chord the hint names. A selection does
  /// not move the revision, so opening from a hint can select the chord and still find its target current.
  static func isCurrent(_ target: HintTarget, snapshot: Snapshot?, lineage: String, following: Bool) -> Bool {
    guard !following, lineage == target.clipboardToken, let snapshot, snapshot.revision == target.revision,
          json(sectionId: target.sectionId, in: snapshot) == target.hint,
          case .swap(let swap)? = value(target.hint) else { return false }
    return AlternativesModel.chord(of: swap.eventId, in: snapshot)
      == AlternativeChord(root: swap.from.root, type: swap.from.type)
  }
}

/// A swap hint as it was drawn (keep a note plan D20): the document lineage, the content revision, the section it
/// stood in (nil for the standing line) and the whole hint.
struct HintTarget: Equatable {
  let clipboardToken: String
  let revision: UInt64
  let sectionId: Int?
  let hint: HintJSON
}
