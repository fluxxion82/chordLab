import Foundation

/// Presets that follow a section (presets that follow D17–D23): what the open Presets list asks the plug-in
/// (`kMsgTagSuggestPresets`), how the answer (`kMsgTagPresetSuggestions`) is checked and accepted, the rows it draws
/// and what each row says and speaks. `ChordLabState` holds the one pending ask and the one accepted answer and passes
/// the editor's state in; the popover only draws what comes out and calls back.
///
/// Ownership (D18, D19): every row carries the exact load it was computed for (`SuggestionLoad`: Add to end, or the
/// opening's own section presentation), the request number of the answer it came from and the context it was computed
/// in. Nothing builds a suggestion's load from the picker, the remembered mode or the current target at click time; a
/// click loads only while that context is still the current one (`clickAllowed`), and nothing otherwise.
///
/// Depends on nothing but Foundation and the snapshot's types; unit-tested by the `ChordLabUICore` package
/// (Tests/ChordLabUICoreTests/PresetSuggestionsTests.swift).
enum PresetSuggestions {
  /// The plain heading: a section place, Add to end without sections, or a last section with an empty name.
  static let plainHeading = "Suggestions"

  // MARK: Asking

  /// The request number after `last`: 1 ... `Int32.max`, wrapping to 1 (D19); independent of opening serials.
  static func nextRequest(after last: Int) -> Int {
    last >= Int(Int32.max) || last < 1 ? 1 : last + 1
  }

  /// The request's own fields (D17), without `schema` and `lineage` (the state's quiet sender adds both):
  /// `request`, `place` and, for a section place, `sectionId` (left out for Add to end).
  static func requestFields(request: Int, context: SuggestionContext) -> [String: Any] {
    var fields: [String: Any] = ["request": request, "place": context.place.rawValue]
    if let sectionId = context.sectionId { fields["sectionId"] = sectionId }
    return fields
  }

  /// The context a list of opening `opening` at `place` (and section `sectionId`) is drawn in now (D19), or nil when
  /// it may not ask or draw: `opening` is not the live one, this instance follows another ChordLab
  /// (`LinkGate.allowsSuggestionQuery`), there is no snapshot, the song has no chords, or the snapshot lacks its
  /// revision or meter (an older plug-in). Add to end also needs the transport list to be that opening's presentation;
  /// a section place needs the shown section presentation to be that opening's, at that section and place, with its
  /// target still current (`SectionPresets.isCurrent`: this document, the section still there).
  static func context(opening: Int, place: SuggestionPlace, sectionId: Int?, liveOpening: Int?, snapshot: Snapshot?,
                      following: Bool, clipboardToken: String, transport: TransportPresetsShown?,
                      section: SectionPresetsShown?) -> SuggestionContext? {
    guard opening == liveOpening, LinkGate.allowsSuggestionQuery(following: following), let snapshot,
          !snapshot.events.isEmpty, let revision = snapshot.revision, let meter = snapshot.meter else { return nil }
    if place == .end {
      guard sectionId == nil, transport?.serial == opening else { return nil }
    } else {
      guard let section, section.serial == opening, let sectionId, section.target.sectionId == sectionId,
            SuggestionPlace(section.target.place) == place,
            SectionPresets.isCurrent(section.target, snapshot: snapshot, lineage: clipboardToken, following: following)
      else { return nil }
    }
    return SuggestionContext(opening: opening, place: place, sectionId: sectionId, clipboardToken: clipboardToken,
                             revision: revision, loop: snapshot.progressionLoop,
                             projectKeyName: snapshot.projectKeyName, meter: meter)
  }

  /// What the popover asks for now (D19 "One trigger"): nil when the transport list's picker is not Add to end (the
  /// picker rule, D18), when there is no current context, or when the accepted answer already has it; else that
  /// context. A section list ignores the picker (`targeted`).
  static func queryContext(current: SuggestionContext?, targeted: Bool, mode: PresetLoadMode,
                           accepted: AcceptedSuggestions?) -> SuggestionContext? {
    if !targeted && mode != .append { return nil }
    guard let current else { return nil }
    if accepted?.context == current { return nil }
    return current
  }

  // MARK: The answer

  /// The answer's request number alone, for telling a reply to the pending ask from any other; nil when the text has
  /// no integer `request` (then it can answer nothing).
  static func requestNumber(of data: Data) -> Int? {
    (try? JSONDecoder().decode(SuggestionReplyHeader.self, from: data))?.request
  }

  /// `data` decoded and shape-checked (D17), or nil: a result that fails is no answer at all.
  static func answer(from data: Data) -> SuggestionAnswer? {
    guard let decoded = try? JSONDecoder().decode(PresetSuggestionsJSON.self, from: data) else { return nil }
    return validate(decoded)
  }

  /// The D17 validation, before anything indexes or formats: `schema` 1; a request in 1 ... `Int32.max`; either the
  /// stale shape (`stale` true, no rows) or the normal shape with every echoed field present (`revision`, `loop`,
  /// `key`, `meter`, a known `place`, `sectionId` null for Add to end and an id otherwise, `reference` present, every
  /// nullable nested member present); `reference` one of D17's variants (`referenceFits`); at most three rows, each
  /// preset once; known `kind` and `form`; each form's number of named chords and its note (reorder and sameSet: none
  /// and no note; keeps and sameRoots: two and no note; startsOn and endsOn: two and a note; sharedNote: none and a
  /// note).
  static func validate(_ json: PresetSuggestionsJSON) -> SuggestionAnswer? {
    guard json.schema == 1, (1...Int(Int32.max)).contains(json.request) else { return nil }
    if let stale = json.stale {
      guard stale, json.rows.isEmpty else { return nil }
      return .stale(request: json.request)
    }
    guard let revision = json.revision, let loop = json.loop, let key = json.key, let meter = json.meter,
          let placeName = json.place, let place = SuggestionPlace(rawValue: placeName), json.hasSectionId,
          json.hasReference, json.rows.count <= 3 else { return nil }
    if place == .end {
      guard json.sectionId == nil else { return nil }
    } else {
      guard let sectionId = json.sectionId, (1...Int(Int32.max)).contains(sectionId) else { return nil }
    }
    guard referenceFits(json.reference, place: place, sectionId: json.sectionId, rowCount: json.rows.count) else {
      return nil
    }
    var rows: [SuggestedPreset] = []
    for row in json.rows {
      guard let kind = SuggestionKind(rawValue: row.kind), let form = SuggestionForm(rawValue: row.reason.form),
            row.reason.chords.count == form.namedChords, (row.reason.note != nil) == form.hasNote,
            !rows.contains(where: { $0.presetId == row.presetId }) else { return nil }
      rows.append(SuggestedPreset(presetId: row.presetId, name: row.name, genre: row.genre, kind: kind,
                                  chords: row.chords, form: form, named: row.reason.chords, note: row.reason.note))
    }
    return .result(SuggestionResult(request: json.request, revision: revision, loop: loop, key: key, meter: meter,
                                    place: place, sectionId: json.sectionId, reference: json.reference, rows: rows))
  }

  /// D17's `reference` variants: null only with no rows (an empty song, a missing section); for a section place the
  /// section itself, `{"sectionId": <the echoed id>, "name": text}`; for Add to end the last section, `{"sectionId": id,
  /// "name": text}`, or `{"sectionId": null, "name": null}` without sections. Anything else is malformed.
  static func referenceFits(_ reference: SuggestionReferenceJSON?, place: SuggestionPlace, sectionId: Int?,
                            rowCount: Int) -> Bool {
    guard let reference else { return rowCount == 0 }
    switch (reference.sectionId, reference.name) {
    case (let id?, _?):
      guard (1...Int(Int32.max)).contains(id) else { return false }
      return place == .end || id == sectionId
    case (nil, nil):
      return place == .end
    default:
      return false
    }
  }

  /// The acceptance rule (D19 "Receipt"), for a reply already known to answer `pending`: accepted only when it is a
  /// valid normal result (not stale, not malformed) for `pending`'s request, its echo (`revision`, `loop`, `key`,
  /// `meter`, `place`, `sectionId`) equals the context the ask was sent in, and that context is still `current`.
  static func accept(_ answer: SuggestionAnswer?, pending: SuggestionAsk,
                     current: SuggestionContext?) -> AcceptedSuggestions? {
    guard case .result(let result)? = answer, result.request == pending.request,
          echoes(result, pending.context), pending.context == current else { return nil }
    return AcceptedSuggestions(request: pending.request, context: pending.context, result: result)
  }

  /// Whether `result`'s echo is `context`'s stamp.
  static func echoes(_ result: SuggestionResult, _ context: SuggestionContext) -> Bool {
    result.revision == context.revision && result.loop == context.loop && result.key == context.projectKeyName
      && result.meter == context.meter && result.place == context.place && result.sectionId == context.sectionId
  }

  // MARK: Rows

  /// The group a list draws (D18, D19 "Draw and click"), or nil: no accepted answer; the answer is not for the live
  /// opening or its context is no longer `current`; `load` is not this answer's kind of load (Add to end for the
  /// transport list, the opening's own section presentation for a section list); for Add to end, the picker as drawn
  /// (`pickerMode`) is not Add to end; or there are no rows (an accepted empty answer draws neither heading nor group).
  /// `action` is what a click does, for the spoken labels ("Add to end", "Insert after Verse", …: `action(place:
  /// sectionHeading:)`).
  static func group(accepted: AcceptedSuggestions?, current: SuggestionContext?, liveOpening: Int?,
                    load: SuggestionLoad, action: String, pickerMode: PresetLoadMode?) -> PresetSuggestionGroup? {
    guard let accepted, accepted.context == current, accepted.context.opening == liveOpening,
          !accepted.result.rows.isEmpty, loadFits(load, accepted.context) else { return nil }
    if load == .append, pickerMode != .append { return nil }
    let rows = accepted.result.rows.map { row in
      PresetSuggestionRow(presetId: row.presetId, name: row.name, genre: row.genre,
                          chordTokens: row.chords.map { ChordSymbol.glyphs($0.symbol) }, reason: reason(row),
                          label: label(action: action, row: row), request: accepted.request,
                          context: accepted.context, load: load)
    }
    return PresetSuggestionGroup(heading: heading(accepted.result), rows: rows)
  }

  /// Whether `load` is the load an answer in `context` was computed for: Add to end for the end place, the section
  /// presentation of that very opening, at that section and place, for a section place.
  static func loadFits(_ load: SuggestionLoad, _ context: SuggestionContext) -> Bool {
    switch load {
    case .append:
      return context.place == .end
    case .section(let shown):
      return context.place != .end && shown.serial == context.opening
        && shown.target.sectionId == context.sectionId && SuggestionPlace(shown.target.place) == context.place
    }
  }

  /// Whether a click on `row` may load (D18, D19, D20): its opening is the live one, its answer is the accepted one
  /// (same request and context) and still holds its preset, its context is the `current` one, and, for Add to end, the
  /// picker read live at the click (`pickerMode`) is Add to end. Otherwise the click sends nothing.
  static func clickAllowed(_ row: PresetSuggestionRow, accepted: AcceptedSuggestions?, current: SuggestionContext?,
                           liveOpening: Int?, pickerMode: PresetLoadMode?) -> Bool {
    guard row.context.opening == liveOpening, let accepted, accepted.request == row.request,
          accepted.context == row.context, accepted.result.rows.contains(where: { $0.presetId == row.presetId }),
          row.context == current, loadFits(row.load, row.context) else { return false }
    if row.load == .append { return pickerMode == .append }
    return true
  }

  // MARK: Wording (D22)

  /// The group's heading: "Suggestions after Verse" for Add to end with sections (the last section's name exactly as
  /// typed), else "Suggestions" (a section place, Add to end without sections, an empty last-section name).
  static func heading(_ result: SuggestionResult) -> String {
    guard result.place == .end, let reference = result.reference, reference.sectionId != nil,
          let name = reference.name, !name.isEmpty else { return plainHeading }
    return "Suggestions after \(name)"
  }

  /// What a click does, the first part of a row's spoken label: "Add to end", or the section list's heading
  /// (`sectionHeading`: "Insert before Verse", "Insert after Verse", "Replace Verse", "Replace Verse and its notes").
  static func action(place: SuggestionPlace, sectionHeading: String?) -> String {
    place == .end ? PresetLoadMode.append.title : (sectionHeading ?? "")
  }

  /// The row's reason as shown: the engine's chord and note spellings with glyph accidentals (`ChordSymbol.glyphs`),
  /// nothing else converted.
  static func reason(_ row: SuggestedPreset) -> String {
    sentence(row, chord: { ChordSymbol.glyphs($0.symbol) }, note: { ChordSymbol.glyphs($0.name) })
  }

  /// The row's reason as spoken: chords by `ChordSymbol.spokenName`, notes by `ChordSymbol.spokenNote`, both read off
  /// the engine's ASCII spellings.
  static func spokenReason(_ row: SuggestedPreset) -> String {
    sentence(row, chord: { ChordSymbol.spokenName(symbol: $0.symbol, type: $0.type) },
             note: { ChordSymbol.spokenNote($0.name) })
  }

  /// The one merged spoken label of a row: "<action>: <name>, <genre>, <spoken chords>. <spoken reason>".
  static func label(action: String, row: SuggestedPreset) -> String {
    let chords = row.chords.map { ChordSymbol.spokenName(symbol: $0.symbol, type: $0.type) }.joined(separator: ", ")
    return "\(action): \(row.name), \(row.genre), \(chords). \(spokenReason(row))"
  }

  /// The reason sentence of `row`, its named chords and note written by `chord` and `note`. A startsOn or endsOn that
  /// names the same chord twice (the same symbol: the preset starts on the chord just before it, or ends on the one
  /// just after it) says so instead of naming a shared note.
  static func sentence(_ row: SuggestedPreset, chord: (SuggestionChordJSON) -> String,
                       note: (SuggestionNoteJSON) -> String) -> String {
    let named = row.named
    let c0 = named.count > 0 ? chord(named[0]) : ""
    let c1 = named.count > 1 ? chord(named[1]) : ""
    let n = row.note.map(note) ?? ""
    let same = named.count == 2 && named[0].symbol == named[1].symbol
    switch row.form {
    case .reorder: return "Same chords, in another order."
    case .sameSet: return "Same chords, in a new pattern."
    case .keeps: return "Keeps \(c0) and \(c1)."
    case .startsOn:
      return same ? "Starts on \(c0), the chord just before it." : "Starts on \(c0), which shares \(n) with \(c1)."
    case .endsOn:
      return same ? "Ends on \(c0), the chord just after it." : "Ends on \(c0), which shares \(n) with \(c1)."
    case .sharedNote: return "Every chord in both has \(n)."
    case .sameRoots: return "Same roots: \(c0) becomes \(c1)."
    }
  }
}

// MARK: - Places, presentations, contexts

/// Where the suggestions are for (D17), by the request's wire names.
enum SuggestionPlace: String, CaseIterable, Equatable {
  case end, before, after, replace

  /// A section list's place.
  init(_ place: SectionPlace) {
    switch place {
    case .replace: self = .replace
    case .before: self = .before
    case .after: self = .after
    }
  }
}

/// One presentation of the transport row's Presets list (D19): its serial, from the same counter as the section
/// openings (`ChordLabState.sectionPresetsSerial`), so every opening of either kind has its own. `Identifiable` by the
/// serial: the button's popover presents one opening and keys its content by it.
struct TransportPresetsShown: Equatable, Identifiable {
  let serial: Int
  var id: Int { serial }
}

/// The context an ask is sent in and an answer is drawn in (D19): the opening, the place and section, the document
/// (`clipboardToken`), its content revision, Loop, the project key's name and the meter. Any change makes earlier rows
/// stale.
struct SuggestionContext: Equatable {
  let opening: Int
  let place: SuggestionPlace
  let sectionId: Int?
  let clipboardToken: String
  let revision: UInt64
  let loop: Bool
  let projectKeyName: String
  let meter: MeterJSON
}

/// The one ask in flight: its request number and the context it was sent in.
struct SuggestionAsk: Equatable {
  let request: Int
  let context: SuggestionContext
}

/// An accepted answer: the request it answered, the context it was asked in (which was current when it arrived) and
/// the checked result. Kept while that context stays current, also when it has no rows (for deduplication).
struct AcceptedSuggestions: Equatable {
  let request: Int
  let context: SuggestionContext
  let result: SuggestionResult
}

/// What a suggestion row loads (D18): Add to end (always `loadPreset` with mode `append`), or into the section of the
/// opening's own presentation (`loadPresetAtSection` through `ChordLabState.loadPresetAtSection`).
enum SuggestionLoad: Equatable {
  case append
  case section(SectionPresetsShown)
}

/// One drawn suggestion (D23): the preset, its chords as shown, the reason as shown, the merged spoken label, and what
/// it was computed for: the accepted request, the context and the load.
struct PresetSuggestionRow: Equatable, Identifiable {
  let presetId: String
  let name: String
  let genre: String
  let chordTokens: [String]
  let reason: String
  let label: String
  let request: Int
  let context: SuggestionContext
  let load: SuggestionLoad
  var id: String { presetId }
}

/// The group above the list: its heading and one to three rows.
struct PresetSuggestionGroup: Equatable {
  let heading: String
  let rows: [PresetSuggestionRow]
}

// MARK: - The answer's shape (D17)

/// A row's kind, by its wire name.
enum SuggestionKind: String, Equatable {
  case close, start, sharedNote, sameRoots, secondClose
}

/// A reason's form, by its wire name, with the number of chords it names and whether it names a note.
enum SuggestionForm: String, Equatable {
  case reorder, sameSet, keeps, startsOn, endsOn, sharedNote, sameRoots

  var namedChords: Int {
    switch self {
    case .reorder, .sameSet, .sharedNote: return 0
    case .keeps, .startsOn, .endsOn, .sameRoots: return 2
    }
  }

  var hasNote: Bool {
    switch self {
    case .startsOn, .endsOn, .sharedNote: return true
    case .reorder, .sameSet, .keeps, .sameRoots: return false
    }
  }
}

/// A chord of the answer: root, type id and the engine's ASCII-accidental symbol in the project key.
struct SuggestionChordJSON: Codable, Equatable {
  let root: Int
  let type: String
  let symbol: String
}

/// A note of a reason: pitch class and the engine's ASCII spelling in the project key.
struct SuggestionNoteJSON: Codable, Equatable {
  let pc: Int
  let name: String
}

/// A row's reason. `note` must be sent, as null when the form has none (D17): a reason without it fails to decode.
struct SuggestionReasonJSON: Codable, Equatable {
  let form: String
  let chords: [SuggestionChordJSON]
  let note: SuggestionNoteJSON?

  init(form: String, chords: [SuggestionChordJSON], note: SuggestionNoteJSON?) {
    self.form = form
    self.chords = chords
    self.note = note
  }

  init(from decoder: Decoder) throws {
    let c = try decoder.container(keyedBy: CodingKeys.self)
    form = try c.decode(String.self, forKey: .form)
    chords = try c.decode([SuggestionChordJSON].self, forKey: .chords)
    guard c.contains(.note) else {
      throw DecodingError.keyNotFound(CodingKeys.note, .init(codingPath: c.codingPath, debugDescription: "no note"))
    }
    note = try c.decodeIfPresent(SuggestionNoteJSON.self, forKey: .note)
  }
}

struct SuggestionRowJSON: Codable, Equatable {
  let presetId: String
  let name: String
  let genre: String
  let kind: String
  let chords: [SuggestionChordJSON]
  let reason: SuggestionReasonJSON
}

/// The answer's `reference`: the section the rows follow (`sectionId` and `name` null for Add to end without
/// sections).
struct SuggestionReferenceJSON: Codable, Equatable {
  let sectionId: Int?
  let name: String?

  init(sectionId: Int?, name: String?) {
    self.sectionId = sectionId
    self.name = name
  }

  /// Both members must be sent, as null when absent (D17): `{}` or a reference missing one fails to decode.
  init(from decoder: Decoder) throws {
    let c = try decoder.container(keyedBy: CodingKeys.self)
    for key in [CodingKeys.sectionId, .name] where !c.contains(key) {
      throw DecodingError.keyNotFound(key, .init(codingPath: c.codingPath, debugDescription: "no \(key.stringValue)"))
    }
    sectionId = try c.decodeIfPresent(Int.self, forKey: .sectionId)
    name = try c.decodeIfPresent(String.self, forKey: .name)
  }
}

/// Just the request number of a reply.
struct SuggestionReplyHeader: Decodable {
  let request: Int
}

/// The answer as sent, before validation. `hasSectionId` and `hasReference` tell a field sent as null from one left
/// out: Add to end echoes `"sectionId":null`, and a normal answer always carries `reference`.
struct PresetSuggestionsJSON: Decodable, Equatable {
  let schema: Int
  let request: Int
  let stale: Bool?
  let revision: UInt64?
  let loop: Bool?
  let key: String?
  let meter: MeterJSON?
  let place: String?
  let sectionId: Int?
  let hasSectionId: Bool
  let reference: SuggestionReferenceJSON?
  let hasReference: Bool
  let rows: [SuggestionRowJSON]

  private enum CodingKeys: String, CodingKey {
    case schema, request, stale, revision, loop, key, meter, place, sectionId, reference, rows
  }

  init(from decoder: Decoder) throws {
    let c = try decoder.container(keyedBy: CodingKeys.self)
    schema = try c.decode(Int.self, forKey: .schema)
    request = try c.decode(Int.self, forKey: .request)
    stale = try c.decodeIfPresent(Bool.self, forKey: .stale)
    revision = try c.decodeIfPresent(UInt64.self, forKey: .revision)
    loop = try c.decodeIfPresent(Bool.self, forKey: .loop)
    key = try c.decodeIfPresent(String.self, forKey: .key)
    meter = try c.decodeIfPresent(MeterJSON.self, forKey: .meter)
    place = try c.decodeIfPresent(String.self, forKey: .place)
    hasSectionId = c.contains(.sectionId)
    sectionId = try c.decodeIfPresent(Int.self, forKey: .sectionId)
    hasReference = c.contains(.reference)
    reference = try c.decodeIfPresent(SuggestionReferenceJSON.self, forKey: .reference)
    rows = try c.decode([SuggestionRowJSON].self, forKey: .rows)
  }
}

/// A checked row.
struct SuggestedPreset: Equatable {
  let presetId: String
  let name: String
  let genre: String
  let kind: SuggestionKind
  let chords: [SuggestionChordJSON]
  let form: SuggestionForm
  let named: [SuggestionChordJSON]
  let note: SuggestionNoteJSON?
}

/// A checked normal answer.
struct SuggestionResult: Equatable {
  let request: Int
  let revision: UInt64
  let loop: Bool
  let key: String
  let meter: MeterJSON
  let place: SuggestionPlace
  let sectionId: Int?
  let reference: SuggestionReferenceJSON?
  let rows: [SuggestedPreset]
}

/// A checked answer: the stale shape (another document: nothing to draw), or a result.
enum SuggestionAnswer: Equatable {
  case stale(request: Int)
  case result(SuggestionResult)
}
