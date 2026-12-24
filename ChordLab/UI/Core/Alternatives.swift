import Foundation

/// Try another chord (try another chord design T1–T15; plan D14–D19, D31): what the block menu offers, the opening
/// it starts and the request it sends (`kMsgTagChordAlternatives`), how the answer (`kMsgTagAlternatives`) is decoded,
/// checked and frozen, which row is the chord now in the block, when a quick click or Use swaps it, and what each row
/// shows and speaks. The engine makes every row and every sentence; nothing here computes one. `ChordLabState` holds
/// the one opening and its one press and passes the editor's state in; the popover only draws what comes out and calls
/// back. The two lines about keeping a note (keep a note design K11, K12) are the one thing read from the live snapshot
/// while a list is open.
///
/// Depends on nothing but Foundation and the snapshot's types; unit-tested by the `ChordLabUICore` package
/// (Tests/ChordLabUICoreTests/AlternativesTests.swift).
enum AlternativesModel {
  /// The block menu's item (design T13), enabled.
  static let menuTitle = "Try another chord…"
  /// The block menu's item with more than one chord selected (T1), disabled.
  static let selectOneTitle = "Try another chord (select one chord)"
  /// The list's defensive line when the answer holds only the start row (T9, plan D20: unreachable by the engine's
  /// rules).
  static let emptyText = "Nothing close."
  /// The list's title, as spoken.
  static let title = "Try another chord"

  // MARK: The menu item and the target (D14, D15)

  /// The block menu's item for a block, given the selection now (T1, D14): disabled "(select one chord)" whenever more
  /// than one chord is selected, also on a block outside the selection; otherwise enabled.
  static func menuItem(selection: [Int]) -> (title: String, enabled: Bool) {
    selection.count > 1 ? (selectOneTitle, false) : (menuTitle, true)
  }

  /// The chord event `eventId` holds in `snapshot`, nil when it is not there.
  static func chord(of eventId: Int, in snapshot: Snapshot?) -> AlternativeChord? {
    snapshot?.events.first { $0.id == eventId }.map { AlternativeChord(root: $0.root, type: $0.type) }
  }

  /// What the menu of block `eventId` captures while it is built (D15): the event, its chord, the project key, the
  /// document lineage and the progression octave; nil while following, without that event, or with more than one
  /// chord selected (T1).
  static func target(eventId: Int, snapshot: Snapshot?, lineage: String, following: Bool) -> AlternativesTarget? {
    guard !following, let snapshot, menuItem(selection: snapshot.selection).enabled,
          let chord = chord(of: eventId, in: snapshot) else { return nil }
    return AlternativesTarget(eventId: eventId, chord: chord, projectKey: snapshot.projectKey, clipboardToken: lineage,
                              progressionOctave: ProgressionOctaveMenu.value(in: snapshot))
  }

  /// Whether `target` still holds (D15): not following, the same document lineage, the same project key, the same
  /// progression octave (progression octave design O14), the event there with the chord it was captured with.
  static func isCurrent(_ target: AlternativesTarget, snapshot: Snapshot?, lineage: String, following: Bool) -> Bool {
    guard !following, lineage == target.clipboardToken, let snapshot, snapshot.projectKey == target.projectKey,
          ProgressionOctaveMenu.value(in: snapshot) == target.progressionOctave else { return false }
    return chord(of: target.eventId, in: snapshot) == target.chord
  }

  /// Whether event `eventId` is the one selected chord of `snapshot` (D17: the list lives only while it is).
  static func isSoleSelection(_ eventId: Int, in snapshot: Snapshot?) -> Bool {
    snapshot?.selection == [eventId]
  }

  /// The request number after `last`: 1 ... `Int32.max`, wrapping to 1 (D15); its own counter, separate from the
  /// opening serials.
  static func nextRequest(after last: Int) -> Int {
    last >= Int(Int32.max) || last < 1 ? 1 : last + 1
  }

  /// The request's own fields (D10), without `schema` and `lineage` (the state's quiet sender adds both).
  static func requestFields(request: Int, eventId: Int) -> [String: Any] {
    ["request": request, "eventId": eventId]
  }

  // MARK: The answer (D16)

  /// What an answer does to the opening waiting for it (D16).
  enum Reply: Equatable {
    /// Not the pending request's (an older one, a stale one included), or no opening waits: nothing changes.
    case ignore
    /// The pending request's, but stale, for a missing event, malformed, or for another event, chord, key or document:
    /// the opening ends.
    case end
    /// The pending request's normal answer for the target: frozen as the opening's list.
    case freeze(AlternativesResult)
  }

  /// D16's rule for `data` arriving while `opening` is the opening: only the pending request's answer counts, and only
  /// a normal answer whose `eventId`, `start` and `projectKey` equal the target's, while the document lineage is still
  /// the target's, is frozen. An opening that already has its list waits for nothing (the first answer is frozen once).
  static func reply(_ data: Data, to opening: AlternativesOpening?, lineage: String) -> Reply {
    guard let opening, opening.answer == nil, let pending = opening.request,
          AlternativesJSON.requestNumber(of: data) == pending else { return .ignore }
    guard case .result(let result)? = AlternativesJSON.decode(data), let start = result.start,
          result.eventId == opening.target.eventId, start == opening.target.chord,
          result.projectKey == opening.target.projectKey, lineage == opening.target.clipboardToken else { return .end }
    return .freeze(result)
  }

  // MARK: The current row and the opening's life (D17)

  /// The row of `result` whose chord is `chord`, the chord now in the block (T11, D17); nil when it equals no row
  /// (an edit of the same block from elsewhere).
  static func currentRow(in result: AlternativesResult, chord: AlternativeChord?) -> Int? {
    guard let chord else { return nil }
    return result.rows.firstIndex { $0.chord == chord }
  }

  /// Whether `opening` survives `snapshot` (D17): the event still there, still the one selected chord, the project key
  /// still the frozen one (the target's before the answer), the document lineage and the progression octave the
  /// target's (at another octave the rows would play where the chords no longer are), and not following. A changed chord of
  /// the event (a swap, an undo, an edit elsewhere) only moves the marker.
  static func survives(_ opening: AlternativesOpening, snapshot: Snapshot?, lineage: String, following: Bool) -> Bool {
    guard !following, lineage == opening.target.clipboardToken, let snapshot,
          chord(of: opening.target.eventId, in: snapshot) != nil,
          isSoleSelection(opening.target.eventId, in: snapshot),
          ProgressionOctaveMenu.value(in: snapshot) == opening.target.progressionOctave else { return false }
    return snapshot.projectKey == (opening.answer?.projectKey ?? opening.target.projectKey)
  }

  // MARK: Swapping (D18)

  /// The `replaceChord` a quick click or Use on row `index` of the opening `serial` sends (T11, D18), or nil: `opening`
  /// is not that opening or has no list, the index is out of range, the document lineage or the project key changed,
  /// the event is gone or no longer holds `pressedOn` (the chord taken at the press: a chord changed from elsewhere
  /// during the press does not swap), or the row is the chord now in the block (the current row does nothing).
  ///
  /// `requiredRevision` is the revision a row's keep line was drawn at (keep a note plan D26a): when it is given and the
  /// document has moved on, nil, since "Keeps C in every chord." may no longer be true.
  static func swapCommand(index: Int, serial: Int, opening: AlternativesOpening?, pressedOn: AlternativeChord?,
                          snapshot: Snapshot?, lineage: String, requiredRevision: UInt64? = nil) -> [String: Any]? {
    guard let opening, opening.serial == serial, let result = opening.answer, result.rows.indices.contains(index),
          lineage == opening.target.clipboardToken, let snapshot, snapshot.projectKey == result.projectKey,
          let now = chord(of: opening.target.eventId, in: snapshot), let pressedOn, now == pressedOn,
          requiredRevision == nil || requiredRevision == snapshot.revision else { return nil }
    let row = result.rows[index]
    guard row.chord != now else { return nil }
    return FitCommands.replaceChord(id: opening.target.eventId, root: row.root, type: row.type)
  }

  /// The chord a held press keeps after `snapshot` (review round 1, finding 2): `pressedOn` while the snapshot shows
  /// event `eventId` holding it, nil from the first snapshot that shows anything else, for good (an undo back to it does
  /// not bring it back). A press without its chord never swaps (`swapCommand`).
  static func pressedChord(_ pressedOn: AlternativeChord?, eventId: Int, after snapshot: Snapshot?) -> AlternativeChord? {
    guard let pressedOn, chord(of: eventId, in: snapshot) == pressedOn else { return nil }
    return pressedOn
  }

  /// Whether a release ends in a swap (D18): only a quick click (`PressRelease.isQuickClick`, the Fit rule).
  static func releaseSwaps(_ release: PressRelease) -> Bool {
    release.isQuickClick
  }

  /// The preview owner's id of row `index` of the opening `serial`: "alt-<serial>-<index>".
  static func previewId(serial: Int, index: Int) -> String {
    "alt-\(serial)-\(index)"
  }

  /// The pitches a row's press holds (T10): its voicing, in MIDI range, at most eight.
  static func pitches(_ row: AlternativeRowJSON) -> [Int] {
    Array(row.voicing.filter { (0...127).contains($0) }.prefix(8))
  }

  // MARK: Keeping a note (keep a note design K11, K12; plan D26)

  /// The hint drawn once above the rows of a list on event `eventId`: that every chord of its section, or of a
  /// progression without sections, has a note; nil otherwise. Read from the live snapshot, never from the answer.
  static func sharedLine(eventId: Int, snapshot: Snapshot?, following: Bool) -> KeepHint? {
    guard let hint = KeepHint.covering(eventId: eventId, in: snapshot, following: following),
          case .shared = hint else { return nil }
    return hint
  }

  /// The hint drawn under `row` of a list on event `eventId`: the swap the live snapshot offers, when it is of this
  /// event to this row's chord; nil otherwise.
  static func keepLine(row: AlternativeRowJSON, eventId: Int, snapshot: Snapshot?, following: Bool) -> KeepHint? {
    guard let hint = KeepHint.covering(eventId: eventId, in: snapshot, following: following),
          case .swap(let swap) = hint, swap.eventId == eventId,
          row.chord == AlternativeChord(root: swap.to.root, type: swap.to.type) else { return nil }
    return hint
  }

  // MARK: Display (D19)

  /// The list as drawn (D19): the start row first, without a heading, then one section per group that has rows, in
  /// group order, headed "Same root", "One note different", "Bolder". `current` is the current row's index. The rows are
  /// the frozen answer's; only their keep line comes from `snapshot`, the live one, on every draw (keep a note K12).
  static func sections(_ result: AlternativesResult, current: Int?, snapshot: Snapshot? = nil,
                       following: Bool = false) -> [AlternativeSection] {
    var sections: [AlternativeSection] = []
    for group in AlternativeGroup.allCases {
      let rows = result.rows.indices.filter { result.rows[$0].group == group }.map { index in
        let row = result.rows[index]
        return displayRow(row, index: index, outside: result.outside, current: index == current,
                          keeps: keepLine(row: row, eventId: result.eventId, snapshot: snapshot, following: following),
                          revision: snapshot?.revision)
      }
      if !rows.isEmpty { sections.append(AlternativeSection(group: group, heading: group.heading, rows: rows)) }
    }
    return sections
  }

  /// Whether the list holds nothing but its start row (T9's defensive line).
  static func isEmpty(_ result: AlternativesResult) -> Bool {
    !result.rows.contains { $0.group != .start }
  }

  /// One row as drawn: the symbol and the numeral with glyph accidentals, the sentence through
  /// `HarmonyText.sentenceGlyphs`, the outside tag as a caption on an outside row, the current mark, the label, and
  /// `keeps`' line with the `revision` it was read at (without a revision no line: nothing could hold a swap to it).
  static func displayRow(_ row: AlternativeRowJSON, index: Int, outside: AlternativesOutsideTag, current: Bool,
                         keeps: KeepHint? = nil, revision: UInt64? = nil) -> AlternativeDisplayRow {
    let keeps = revision == nil ? nil : keeps
    return AlternativeDisplayRow(index: index, group: row.group, symbol: ChordSymbol.glyphs(row.symbol),
                          roman: ChordSymbol.glyphs(row.roman), sentence: HarmonyText.sentenceGlyphs(row.sentence),
                          outside: row.outsideKey ? HarmonyText.sentenceGlyphs(outside.text) : nil, current: current,
                          label: label(row, outside: outside, current: current, keeps: keeps?.rowSpoken),
                          keeps: keeps?.rowSentence, keepsRevision: keeps == nil ? nil : revision)
  }

  /// A row's one spoken label (D19): the chord's spoken name, its numeral, the spoken sentence, the spoken keep line
  /// `keeps` on the row that has one (keep a note plan D26), the spoken outside tag on an outside row, and ", current" on
  /// the current one: "E minor, iii, Keeps G and B. D moves up to E.".
  static func label(_ row: AlternativeRowJSON, outside: AlternativesOutsideTag, current: Bool,
                    keeps: String? = nil) -> String {
    ChordSymbol.spokenName(symbol: row.symbol, type: row.type) + ", " + ChordSymbol.glyphs(row.roman) + ", "
      + row.spoken + (keeps.map { " " + $0 } ?? "") + (row.outsideKey ? " " + outside.spoken : "") + (current ? ", current" : "")
  }
}

// MARK: - Values

/// A chord by root and dictionary type, as an event or a row holds it.
struct AlternativeChord: Equatable {
  let root: Int
  let type: String
}

/// The groups of the list, in their order (T2–T5), by their wire names.
enum AlternativeGroup: String, CaseIterable, Equatable {
  case start, sameRoot, oneNoteDifferent, bolder

  /// The heading drawn above the group's rows; none for the start row.
  var heading: String? {
    switch self {
    case .start: return nil
    case .sameRoot: return "Same root"
    case .oneNoteDifferent: return "One note different"
    case .bolder: return "Bolder"
    }
  }

  /// The group's place in the list.
  var order: Int { Self.allCases.firstIndex(of: self) ?? 0 }
}

/// One row of an answer (D10, D11): the chord, its symbol and numeral in the project key, the engine's sentence and
/// its spoken form, whether it is outside the project key, and the close voicing a press sounds.
struct AlternativeRowJSON: Equatable {
  let group: AlternativeGroup
  let root: Int
  let type: String
  let symbol: String
  let roman: String
  let sentence: String
  let spoken: String
  let outsideKey: Bool
  let voicing: [Int]

  var chord: AlternativeChord { AlternativeChord(root: root, type: type) }
}

/// The quiet tag an outside row carries (T7, D8): "outside C major", and how it is spoken.
struct AlternativesOutsideTag: Equatable {
  let text: String
  let spoken: String
}

/// A normal answer (D10): the echoes, the project key it was read in, the outside tag, the start chord (nil when the
/// event is not in the document, with no rows) and the rows, the start row first.
struct AlternativesResult: Equatable {
  let request: Int
  let revision: UInt64
  let eventId: Int
  let projectKey: KeyJSON
  let outside: AlternativesOutsideTag
  let start: AlternativeChord?
  let rows: [AlternativeRowJSON]
}

/// The menu's capture (D15): the event, its chord, the project key, the document lineage and the progression octave.
struct AlternativesTarget: Equatable {
  let eventId: Int
  let chord: AlternativeChord
  let projectKey: KeyJSON
  let clipboardToken: String
  /// The setting the target was taken at, 0 when the snapshot had none (progression octave design O14).
  var progressionOctave: Int = 0
}

/// One opening of the list (D15–D17): its own serial, the target, the request waiting for its answer (nil once the
/// answer is frozen), the frozen answer, and whether the popover presents it. `Identifiable` by the serial: the
/// presenter's popover presents one opening and keys its content by it.
struct AlternativesOpening: Equatable, Identifiable {
  let serial: Int
  let target: AlternativesTarget
  var request: Int?
  var answer: AlternativesResult?
  var presented = false

  var id: Int { serial }
}

/// The held press on a row (D18): the token of its preview hold (unique per press; the row's mouse view hands it back
/// with the release), the opening and row it was made on, and the chord the block held when it went down.
struct AlternativesPress: Equatable {
  let token: Int
  let serial: Int
  let index: Int
  /// Nil once any snapshot during the press showed the block holding another chord (`AlternativesModel.pressedChord`).
  var pressedOn: AlternativeChord?
  /// The revision the row's keep line was drawn at, nil for a row without one: the release swaps only at it (keep a note
  /// plan D26a).
  let requiredRevision: UInt64?
}

/// One group as drawn: its heading (none for the start row) and its rows.
struct AlternativeSection: Equatable {
  let group: AlternativeGroup
  let heading: String?
  let rows: [AlternativeDisplayRow]
}

/// One row as drawn (D19).
struct AlternativeDisplayRow: Equatable {
  /// The row's index in the answer: what a press and Use name.
  let index: Int
  let group: AlternativeGroup
  let symbol: String
  let roman: String
  let sentence: String
  /// The outside tag, on an outside row only.
  let outside: String?
  let current: Bool
  let label: String
  /// The keep line under the sentence, on the row the live hint names, and the content revision it was read at, which a
  /// swap by this row then asks for (keep a note plan D26, D26a): both or neither.
  let keeps: String?
  let keepsRevision: UInt64?
}

// MARK: - Decoding (D31)

/// An answer, decoded and shape-checked before anything indexes or formats it (D31): the stale shape, or a normal
/// answer (the missing-event shape has a nil `start` and no rows).
enum AlternativesJSON: Equatable {
  case stale(request: Int)
  case result(AlternativesResult)

  /// The answer's request number alone, for telling the pending request's answer from any other; nil when there is no
  /// integer `request`.
  static func requestNumber(of data: Data) -> Int? {
    guard let object = try? JSONSerialization.jsonObject(with: data) as? [String: Any] else { return nil }
    return integer(object["request"])
  }

  /// `data` decoded under D31's three disjoint shapes, or nil:
  /// - stale: exactly `schema`, `request`, `stale` true and an empty `rows`;
  /// - missing: `request`, `eventId`, `revision`, `projectKey`, `outside`, an explicit null `start`, an empty `rows`;
  /// - present: a non-null `start`; exactly one start row, first, equal to `start`; then rows of known groups in group
  ///   order, at most three per group; no two rows with one chord identity; every Same root row on the start's root.
  /// Every field required and typed; `schema` 1; `request` and `eventId` in 1 ... `Int32.max`; `revision` an unsigned
  /// 64-bit integer; roots 0 ... 11; types from the chord dictionary; every voicing one to eight values, each 0 ... 127.
  static func decode(_ data: Data) -> AlternativesJSON? {
    guard let object = try? JSONSerialization.jsonObject(with: data) as? [String: Any],
          integer(object["schema"]) == 1, let request = integer(object["request"]), inId(request) else { return nil }
    if object.keys.contains("stale") {
      guard Set(object.keys) == ["schema", "request", "stale", "rows"], boolean(object["stale"]) == true,
            let rows = object["rows"] as? [Any], rows.isEmpty else { return nil }
      return .stale(request: request)
    }
    guard let eventId = integer(object["eventId"]), inId(eventId),
          let revision = unsigned64(object["revision"]),
          let projectKey = key(object["projectKey"]), let outside = outsideTag(object["outside"]),
          object.keys.contains("start"), let rowValues = object["rows"] as? [Any] else { return nil }
    if object["start"] is NSNull {
      guard rowValues.isEmpty else { return nil }
      return .result(AlternativesResult(request: request, revision: revision, eventId: eventId,
                                        projectKey: projectKey, outside: outside, start: nil, rows: []))
    }
    guard let start = chord(object["start"]) else { return nil }
    var rows: [AlternativeRowJSON] = []
    for value in rowValues {
      guard let row = row(value) else { return nil }
      rows.append(row)
    }
    guard let first = rows.first, first.group == .start, first.chord == start,
          !rows.dropFirst().contains(where: { $0.group == .start }) else { return nil }
    for (previous, next) in zip(rows, rows.dropFirst()) where next.group.order < previous.group.order { return nil }
    for group in AlternativeGroup.allCases where group != .start {
      guard rows.filter({ $0.group == group }).count <= 3 else { return nil }
    }
    // Review round 1, finding 7: one row per chord identity (no repeated alternative, the start chord only in the
    // start row), and every Same root row on the start's root.
    guard Set(rows.map { "\($0.root)/\($0.type)" }).count == rows.count,
          !rows.contains(where: { $0.group == .sameRoot && $0.root != start.root }) else { return nil }
    return .result(AlternativesResult(request: request, revision: revision, eventId: eventId,
                                      projectKey: projectKey, outside: outside, start: start, rows: rows))
  }

  private static func inId(_ value: Int) -> Bool { (1...Int(Int32.max)).contains(value) }

  /// An integer: a JSON number that is neither a boolean nor written with a fraction or exponent.
  private static func integer(_ value: Any?) -> Int? {
    guard let number = value as? NSNumber, CFGetTypeID(number) != CFBooleanGetTypeID(),
          !CFNumberIsFloatType(number) else { return nil }
    return number.intValue
  }

  /// An unsigned 64-bit integer, exactly (review round 1, finding 8: the engine's `revision`): a JSON number that is
  /// neither a boolean nor written with a fraction or exponent, read from its digits so a value past Int64.max survives;
  /// nil for a negative value or one past UInt64.max.
  private static func unsigned64(_ value: Any?) -> UInt64? {
    guard let number = value as? NSNumber, CFGetTypeID(number) != CFBooleanGetTypeID(),
          !CFNumberIsFloatType(number) else { return nil }
    return UInt64(number.stringValue)
  }

  /// A JSON boolean, never a number.
  private static func boolean(_ value: Any?) -> Bool? {
    guard let number = value as? NSNumber, CFGetTypeID(number) == CFBooleanGetTypeID() else { return nil }
    return number.boolValue
  }

  private static func key(_ value: Any?) -> KeyJSON? {
    guard let object = value as? [String: Any], let mode = object["mode"] as? String,
          let tonic = object["tonic"] as? [String: Any], let letter = tonic["letter"] as? String,
          let alter = integer(tonic["alter"]) else { return nil }
    return KeyJSON(tonic: TonicJSON(letter: letter, alter: alter), mode: mode)
  }

  private static func outsideTag(_ value: Any?) -> AlternativesOutsideTag? {
    guard let object = value as? [String: Any], let text = object["text"] as? String,
          let spoken = object["spoken"] as? String else { return nil }
    return AlternativesOutsideTag(text: text, spoken: spoken)
  }

  private static func chord(_ value: Any?) -> AlternativeChord? {
    // A type the editor's chord dictionary knows (`ChordSymbol.spokenQualities`, the engine's 39 types; review round 1,
    // finding 7): an empty or unknown one would make an invalid replacement.
    guard let object = value as? [String: Any], let root = integer(object["root"]), (0...11).contains(root),
          let type = object["type"] as? String, ChordSymbol.spokenQualities[type] != nil else { return nil }
    return AlternativeChord(root: root, type: type)
  }

  private static func row(_ value: Any) -> AlternativeRowJSON? {
    guard let object = value as? [String: Any], let groupName = object["group"] as? String,
          let group = AlternativeGroup(rawValue: groupName), let chord = chord(object),
          let symbol = object["symbol"] as? String, let roman = object["roman"] as? String,
          let sentence = object["sentence"] as? String, let spoken = object["spoken"] as? String,
          let outsideKey = boolean(object["outsideKey"]), let values = object["voicing"] as? [Any],
          (1...8).contains(values.count) else { return nil }
    var voicing: [Int] = []
    for value in values {
      guard let pitch = integer(value), (0...127).contains(pitch) else { return nil }
      voicing.append(pitch)
    }
    return AlternativeRowJSON(group: group, root: chord.root, type: chord.type, symbol: symbol, roman: roman,
                              sentence: sentence, spoken: spoken, outsideKey: outsideKey, voicing: voicing)
  }
}
