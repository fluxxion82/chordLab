import Foundation

/// One pattern of the bass generator (tracks design D16, generators design G10, keep a note design K1). The menu's
/// order is `GenerateOptions.bassPatterns`, not the declaration's: the raw value is the engine's wire name
/// (`bassPatternName`, engine/include/chordlab/json_api.h), `title` what the menu shows. Every pattern takes a `variation` (its take),
/// which the engine reduces modulo the pattern's take count (generate takes design K8).
enum BassPattern: String, CaseIterable, Identifiable {
  case roots
  case rootPulse
  case rootFifth
  case rootFifthSeventh
  case octaves
  case arpeggio
  case walking
  case followFeel
  case riff
  case keepANote

  var id: String { rawValue }

  /// What the menu shows.
  var title: String {
    switch self {
    case .roots: return "Roots"
    case .rootPulse: return "Root pulse"
    case .rootFifth: return "Root–fifth"
    case .rootFifthSeventh: return "Root–fifth–seventh"
    case .octaves: return "Octaves"
    case .arpeggio: return "Arpeggio"
    case .walking: return "Walking"
    case .followFeel: return "Follow feel"
    case .riff: return "Riff"
    case .keepANote: return "Keep a note"
    }
  }
}

/// One pattern of the lead generator (tracks design D22, generators design G10, keep a note design K1). The menu's order
/// is `GenerateOptions.leadPatterns`, not the declaration's. The raw value is the engine's wire name
/// (`leadPatternName`), `title` what the menu shows. Every pattern takes a `variation` (its take), which the engine reduces modulo the pattern's take count
/// (generate takes design K8).
enum LeadPattern: String, CaseIterable, Identifiable {
  case motif
  case pentatonicRiff
  case heldTone
  case colourTone
  case guideTones
  case arpeggio
  case arpeggioDown
  case arpeggioUpDown
  case arpeggioBroken
  case stepwise
  case followFeel
  case keepANote

  var id: String { rawValue }

  /// What the menu shows at the top level, and the full, self-describing title of an entry in the Arpeggio submenu.
  var title: String {
    switch self {
    case .motif: return "Motif"
    case .pentatonicRiff: return "Pentatonic riff"
    case .heldTone: return "Held tone"
    case .colourTone: return "Colour tone"
    case .guideTones: return "Guide tones"
    case .arpeggio: return "Arpeggio, up"
    case .arpeggioDown: return "Arpeggio, down"
    case .arpeggioUpDown: return "Arpeggio, up and down"
    case .arpeggioBroken: return "Arpeggio, broken"
    case .stepwise: return "Stepwise"
    case .followFeel: return "Follow feel"
    case .keepANote: return "Keep a note"
    }
  }

  /// The short title inside the Arpeggio submenu ("Up", "Down", "Up and down", "Broken"); nil for a pattern outside
  /// it.
  var arpeggioDirection: String? {
    switch self {
    case .arpeggio: return "Up"
    case .arpeggioDown: return "Down"
    case .arpeggioUpDown: return "Up and down"
    case .arpeggioBroken: return "Broken"
    default: return nil
    }
  }
}

/// A pattern family: which generator, and so which command, an entry uses (`generateBass` or `generateLead`). The
/// menu nests each family in a submenu titled `title` when a track offers both (`GenerateMenu.nestsFamilies`).
enum GenerateFamily: String, CaseIterable {
  case lead
  case bass

  /// The submenu's title: "Lead line", "Bass line".
  var title: String {
    switch self {
    case .lead: return "Lead line"
    case .bass: return "Bass line"
    }
  }
}

/// A pattern of either family. The same wire name in two families ("followFeel") is two patterns.
enum GeneratePattern: Hashable {
  case bass(BassPattern)
  case lead(LeadPattern)

  /// The pattern's family: which generator, and so which command, it uses.
  var family: GenerateFamily {
    switch self {
    case .bass: return .bass
    case .lead: return .lead
    }
  }

  /// The engine's name for it: the command's `pattern`.
  var wireName: String {
    switch self {
    case .bass(let pattern): return pattern.rawValue
    case .lead(let pattern): return pattern.rawValue
    }
  }

  /// What the menu shows: the bass or lead pattern's own title.
  var title: String {
    switch self {
    case .bass(let pattern): return pattern.title
    case .lead(let pattern): return pattern.title
    }
  }

  /// Whether it is Keep a note, of either family (keep a note design K1).
  var keepsANote: Bool { self == .bass(.keepANote) || self == .lead(.keepANote) }

  /// The pattern a snapshot names by `family` and engine wire name (`TrackGeneratedJSON`, `TrackJSON.takes`): the
  /// same wire name in two families ("followFeel", "arpeggio") is two patterns. Nil for a family or a name this
  /// build does not know.
  init?(family: String, wireName: String) {
    switch GenerateFamily(rawValue: family) {
    case .bass?:
      guard let pattern = BassPattern(rawValue: wireName) else { return nil }
      self = .bass(pattern)
    case .lead?:
      guard let pattern = LeadPattern(rawValue: wireName) else { return nil }
      self = .lead(pattern)
    case nil:
      return nil
    }
  }
}

/// What the engine's snapshot says about one track's Generate history (generate takes design K6, K15): the pattern
/// whose record is current (`ticked`), the last take written per pattern and the last takes written on the track
/// (`recent`). Built from the track's `generated`, `takes` and `recent`; a family or pattern name this build does not
/// know gives no tick, no take and no recent take.
struct GenerateTrackTakes: Equatable {
  /// One take a Generate wrote: `pattern`'s take `take` of `takeCount`. Serves both the ticked record (the track's
  /// notes were last written by it, `ticked`) and each of the recent takes (`recent`).
  struct Ticked: Equatable {
    let pattern: GeneratePattern
    let take: Int
    let takeCount: Int
  }

  /// The pattern whose record is current, nil when there is none or this build does not know its name.
  let ticked: Ticked?
  /// The last takes written on the track, newest first, as the engine lists them (generate takes design K15: at most
  /// 8, pairwise different), entries naming a family or pattern this build does not know left out; empty when the
  /// snapshot has none.
  let recent: [Ticked]
  private let byPattern: [GeneratePattern: Int]

  /// No record and no takes: what a track the snapshot lacks reads.
  init() {
    ticked = nil
    recent = []
    byPattern = [:]
  }

  /// Reads `track`'s `generated`, `takes` and `recent`; unknown names are dropped.
  init(_ track: TrackJSON) {
    if let record = track.generated, let pattern = GeneratePattern(family: record.family, wireName: record.pattern) {
      ticked = Ticked(pattern: pattern, take: record.take, takeCount: record.takeCount)
    } else {
      ticked = nil
    }
    var taken: [GeneratePattern: Int] = [:]
    for (family, entries) in track.takes ?? [:] {
      for (name, take) in entries {
        if let pattern = GeneratePattern(family: family, wireName: name) { taken[pattern] = take }
      }
    }
    byPattern = taken
    recent = (track.recent ?? []).compactMap { entry in
      GeneratePattern(family: entry.family, wireName: entry.pattern)
        .map { Ticked(pattern: $0, take: entry.take, takeCount: entry.takeCount) }
    }
  }

  /// The last take written for `pattern`: 0 when the snapshot has none.
  func take(for pattern: GeneratePattern) -> Int { byPattern[pattern] ?? 0 }
}

/// The Add sevenths switch of the Generate menu (generators design G9, G10, G11): with it on, a generate command
/// carries `"sevenths": true`, and the patterns that read it give a triad its seventh (from the key) or let a pattern
/// use a chord's colour note; with it off a command is today's.
///
/// An editor-wide preference (the same on every track and in every open ChordLab), UI-only, remembered across sessions
/// in UserDefaults under `storageKey` as a Bool, false when missing; never saved in a project or a preset. Its only
/// way to the engine is the generate command it rides on: changing it sends nothing and rewrites no note.
///
/// Depends on nothing but Foundation; unit-tested by the `ChordLabUICore` package
/// (Tests/ChordLabUICoreTests/GenerateOptionsTests.swift).
enum GenerateSevenths {
  /// The UserDefaults key the switch is stored under.
  static let storageKey = "chordlab.generateSevenths"
}

/// Which chords a generate command writes: every chord of the progression, the given chord ids in strip order, or
/// the chords empty on the track when the engine applies it (Fill, fill the empty chords design F9), `count` of them
/// when the menu was drawn (what its heading says; part of an entry's equality, never sent).
enum GenerateScope: Equatable {
  case everyChord
  case chords([Int])
  case emptyChords(Int)

  /// The chords whose notes a choice writes, as the anchors the roll reveals afterwards: the given ids, or nil for
  /// every chord. Nil for Fill too, whose chords the scope does not know: the roll reveals
  /// `GenerateOptions.revealAnchors(for:before:)`, which reads them from the snapshot before the send.
  var chordIds: Set<Int>? {
    switch self {
    case .everyChord, .emptyChords: return nil
    case .chords(let ids): return Set(ids)
    }
  }
}

/// One entry of the Generate menu (generate takes design K1-K5, K14, K15): a pattern for a scope on one track, "again"
/// or "Back to" for the ticked pattern, or one of the track's recent takes, and the command choosing it sends. What
/// identifies it, so the click-time check (`GenerateOptions.command(for:in:refused:sevenths:lineage:)`) can tell
/// whether the menu current at the click still offers it (its equality): the pattern (and so the family), the scope,
/// `kind`, `take` (the variation it sends), `shownTake`, `isTicked` and `takeCount` (what its title says), `sevenths`
/// (the Add sevenths switch it was drawn with), `chordIds` (the chords it writes, as drawn: "every chord" over four
/// chords is not "every chord" over five), the track and `lineage`, the document it was offered for (the state's
/// clipboard token, which a state load renews: "every chord" and reused chord ids look the same in any document).
/// A Fill entry also carries the track's `role` and the `fill.as` it was built from (`asBefore`), which no other
/// entry has: a role change or another "as before" can leave its id, take and chords as they were.
struct GenerateEntry: Equatable, Identifiable {
  /// What a click writes: the pattern's take `take` (`.pattern`), the ticked pattern's recorded take again over
  /// the entry's chords (`.again`, generate takes design K5), the take before the recorded one (`.previous`, "Back
  /// to", K14), or a take written on the track earlier (`.recent`, an item of Recent takes, K15). Each writes its
  /// pattern's take `take` over its group's chords. Inside the Fill submenu (fill the empty chords design F1, F5):
  /// a pattern's stored take into the empty chords (`.fill`, never ticked, never the next take), or the take the
  /// engine names "as before" (`.fillAsBefore`, "Riff, take 3, as before").
  enum Kind: Equatable {
    case pattern
    case again
    case previous
    case recent
    case fill
    case fillAsBefore
  }

  let pattern: GeneratePattern
  let scope: GenerateScope
  let trackId: Int
  /// The take this entry writes, counting from 0: the command's `variation` (plan clarification 7). The ticked entry:
  /// the pattern's last take on the track + 1; another pattern: its last take (0 the first time); either, after the
  /// engine refused a take of the pattern: the refused take + 1 (clarification 4); "again": the record's take, always
  /// (a refused "again" is not remembered, `GenerateOutcome.refusedTake(for:)`, so it never moves what an entry
  /// sends). Sent as it is: the engine reduces it modulo the pattern's take count, the editor never wraps or counts
  /// takes, except for "Back to" (generate takes design K14): the record's take - 1, before take 0 the record's last
  /// take, computed from the record's take and count. A Recent takes item (K15): the entry's own take. Neither of
  /// those two moves after a refusal (going-back plan Made exact 10). Never shown for a pattern entry (clarification
  /// 9: after an undo or a refusal it differs from `shownTake` by more than one). A Fill row (fill the empty chords
  /// design F5): the pattern's last take on the track (0 the first time), whatever is ticked or refused; Fill's "as
  /// before" row: the take `fill.as` names. Neither moves after a refusal.
  let take: Int
  /// The take the title shows, counting from 0: the ticked record's take, for the ticked entry and "again"; `take`
  /// for "Back to", a Recent takes item and Fill's "as before" row; nil otherwise (a Fill row included).
  let shownTake: Int?
  let kind: Kind
  /// Whether the track's current notes were written by this entry's pattern (generate takes design K2, K7: the
  /// snapshot carries a current `generated` record naming it); for a Recent takes item, by its pattern's take `take`
  /// (K15: the record names both). Always false for "again", "Back to" and every Fill entry.
  let isTicked: Bool
  /// The pattern's take count: as the record says, for the ticked entry, "again" and "Back to"; as the recent take
  /// says, for a Recent takes item; as `fill.as` says, for Fill's "as before" row; 1 otherwise (no number shown).
  let takeCount: Int
  /// The Add sevenths switch the entry was drawn with (generators design G11): its command carries `"sevenths": true`
  /// when on. Part of the equality, not of `id`.
  let sevenths: Bool
  /// The chords the entry writes, as the menu it was drawn in saw them, ascending: the selection's ids for a
  /// selection, every chord id of the progression then for every chord. Part of the equality only, so a click on an
  /// every-chord entry drawn over other chords than the progression holds now (a chord added or removed while the
  /// menu was open: a follower receiving its leader's change, a listening Add) is dropped, while a reorder of the
  /// same chords is not. Never sent: an every-chord command still carries no `scope`, and `id` and the titles do not
  /// name the chords.
  let chordIds: [Int]
  let lineage: String
  /// A Fill entry's track role when drawn (part of the equality only): Bass to Other keeps a bass Fill row's id,
  /// take and chords, yet the menu it was drawn in is gone. Nil for every other entry.
  let role: TrackRole?
  /// The track's `fill.as` a Fill entry was built from (part of the equality only): another "as before" with the same
  /// count leaves a pattern row's own take alone, yet the submenu it was drawn in is gone. Nil for every other entry,
  /// and for a Fill entry of a track with no `as`.
  let asBefore: TrackGeneratedJSON?

  /// An entry for `pattern` over `scope` on track `trackId` sending `take`, titled from `shownTake`, `kind`,
  /// `isTicked` and `takeCount`, drawn with the switch `sevenths` for the document `lineage`. `chordIds` are the
  /// chords it writes (sorted here): nil takes a selection's ids from `scope`, and for every chord (and Fill) the menu
  /// passes every chord id of the progression it was drawn for (none, the default, matches no progression that offers
  /// an entry). `role` and `asBefore` only for a Fill entry.
  init(pattern: GeneratePattern, scope: GenerateScope, chordIds: [Int]? = nil, trackId: Int, take: Int = 0,
       shownTake: Int? = nil, kind: Kind = .pattern, isTicked: Bool = false, takeCount: Int = 1,
       sevenths: Bool = false, lineage: String = "", role: TrackRole? = nil, asBefore: TrackGeneratedJSON? = nil) {
    self.pattern = pattern
    self.scope = scope
    if let chordIds {
      self.chordIds = chordIds.sorted()
    } else if case .chords(let ids) = scope {
      self.chordIds = ids.sorted()
    } else {
      self.chordIds = []
    }
    self.trackId = trackId
    self.take = take
    self.shownTake = shownTake
    self.kind = kind
    self.isTicked = isTicked
    self.takeCount = takeCount
    self.sevenths = sevenths
    self.lineage = lineage
    self.role = role
    self.asBefore = asBefore
  }

  /// The pattern's family: which command the entry sends.
  var family: GenerateFamily { pattern.family }

  /// Unique within one menu, across its groups and families (the same pattern appears for the selection and for the
  /// whole progression; Follow feel and Arpeggio in both families; the ticked pattern again as "again", whose id ends
  /// in "/again", and as "Back to", ending in "/previous"; a recent take as
  /// "<chords>/recent/<family>/<pattern>/<take>", the engine's list holding each (family, pattern, take) once; inside
  /// Fill "fill/<family>/<pattern>" and "fill/asBefore/<family>/<pattern>/<take>", whatever the count). Not what the
  /// click-time check compares (that is the whole entry), and the same with the switch on or off.
  var id: String {
    let chords: String
    switch scope {
    case .everyChord: chords = "all"
    case .chords(let ids): chords = ids.map(String.init).joined(separator: ",")
    case .emptyChords: chords = "empty"
    }
    let named = "\(family.rawValue)/\(pattern.wireName)"
    switch kind {
    case .pattern: return "\(chords)/\(named)"
    case .again: return "\(chords)/\(named)/again"
    case .previous: return "\(chords)/\(named)/previous"
    case .recent: return "\(chords)/recent/\(named)/\(take)"
    case .fill: return "fill/\(named)"
    case .fillAsBefore: return "fill/asBefore/\(named)/\(take)"
    }
  }

  /// Whether the entry is a pattern's own row, in a Replace group or in Fill: named by its direction inside the
  /// Arpeggio submenu.
  private var isPatternRow: Bool { kind == .pattern || kind == .fill }

  /// " · take 3 of 16" for a shown take (counting from 1) of a pattern with more than one take, after its name when it
  /// has one (" · Held · take 1 of 2", keep a note plan D24); empty otherwise, so a one-take pattern shows no number
  /// (generate takes design K2).
  private var takeSuffix: String {
    guard let shownTake, takeCount > 1 else { return "" }
    let name = GenerateOptions.takeName(pattern, take: shownTake).map { " · \($0)" } ?? ""
    return "\(name) · take \(shownTake + 1) of \(takeCount)"
  }

  /// What names the pattern in its menu item: inside the Arpeggio submenu (a Replace group's or Fill's) a lead
  /// arpeggio's direction ("Up", "Down", "Up and down", "Broken"), else the pattern's title.
  private var itemName: String {
    if isPatternRow, case .lead(let lead) = pattern, let direction = lead.arpeggioDirection { return direction }
    return pattern.title
  }

  /// The pattern's title as "again" and "Back to" name it inside their sentence: a title that holds a comma (the lead
  /// arpeggios, "Arpeggio, down") is closed by one, so the name reads as one ("Write Arpeggio, down, take 3 again",
  /// "Back to Arpeggio, down, take 3"); any other title as it is ("Write Stepwise take 3 again").
  private var againName: String {
    pattern.title.contains(", ") ? pattern.title + "," : pattern.title
  }

  /// The full, self-describing text of the entry, from `shownTake`, never from `take` (plan clarification 9): the
  /// pattern's title ("Arpeggio, down"); ticked "Stepwise · take 3 of 16" (just the title for a one-take pattern; "Keep
  /// a note · Held · take 1 of 2", its takes having names, keep a note plan D24, which no other form below shows);
  /// "again" "Write Stepwise take 3 again" ("Write Stepwise again" for a one-take pattern; a lead arpeggio's title
  /// closed by a comma, `againName`: "Write Arpeggio, down, take 3 again", "Write Arpeggio, down, again"); "Back to"
  /// "Back to Riff take 11" (generate takes design K14; "Back to Arpeggio, down, take 3"; only offered for a pattern
  /// with more than one take); a Recent takes item "Riff · take 12" (K15: no "of", the submenu lists several
  /// patterns), just the title for a one-take pattern ("Stepwise"), a lead arpeggio by its full title. Inside Fill:
  /// a pattern row its title alone (never ticked, `shownTake` nil); the "as before" row "Riff, take 3, as before"
  /// (fill the empty chords design F1 as amended: "Walking, take 1, as before"), "Stepwise, as before" for a one-take
  /// pattern, a lead arpeggio by its full title ("Arpeggio, down, as before").
  var title: String {
    switch kind {
    case .pattern, .fill:
      return pattern.title + takeSuffix
    case .fillAsBefore:
      guard let shownTake, takeCount > 1 else { return "\(pattern.title), as before" }
      return "\(pattern.title), take \(shownTake + 1), as before"
    case .again:
      guard let shownTake, takeCount > 1 else { return "Write \(againName) again" }
      return "Write \(againName) take \(shownTake + 1) again"
    case .previous:
      return "Back to \(againName) take \((shownTake ?? take) + 1)"
    case .recent:
      guard takeCount > 1 else { return pattern.title }
      return "\(pattern.title) · take \((shownTake ?? take) + 1)"
    }
  }

  /// What the menu item shows: inside the Arpeggio submenu (whose title names the pattern) the direction, with the
  /// shown take when ticked ("Down · take 3 of 8"), Fill's included; everywhere else, "again", "Back to", Recent takes
  /// and Fill's "as before" included, `title`.
  var menuTitle: String { isPatternRow ? itemName + takeSuffix : title }

  /// What VoiceOver reads for the item (generate takes design K2): for the ticked entry "Stepwise, take 3 of 16,
  /// wrote the current notes" ("Stepwise, wrote the current notes" for a one-take pattern; inside the Arpeggio
  /// submenu the direction names it; a named take after the pattern, "Keep a note, Held, take 1 of 2, wrote the current
  /// notes", keep a note plan D24); for the ticked Recent takes item its title, then ", wrote the current notes"
  /// ("Riff · take 12, wrote the current notes", K15); otherwise `menuTitle`.
  var accessibilityLabel: String {
    guard isTicked else { return menuTitle }
    if kind == .recent { return "\(title), wrote the current notes" }
    guard let shownTake, takeCount > 1 else { return "\(itemName), wrote the current notes" }
    let name = GenerateOptions.takeName(pattern, take: shownTake).map { ", \($0)" } ?? ""
    return "\(itemName)\(name), take \(shownTake + 1) of \(takeCount), wrote the current notes"
  }

  /// The command: `generateBass` for a bass pattern, `generateLead` for a lead one, with `variation` `take` (always:
  /// every pattern accepts it) and `"sevenths": true` only when `sevenths` is on.
  var command: [String: Any] {
    switch pattern {
    case .bass(let bass):
      return GenerateOptions.command(trackId: trackId, pattern: bass, scope: scope, take: take, sevenths: sevenths)
    case .lead(let lead):
      return GenerateOptions.command(trackId: trackId, pattern: lead, scope: scope, take: take, sevenths: sevenths)
    }
  }
}

/// What the roll toolbar's Generate menu shows for one track (`GenerateOptions.menu`), so the view decides nothing:
/// the Add sevenths switch, whether it is enabled, the families it offers and whether it nests them, its groups (a
/// header, then a section per family, each a list of entries and submenus, then "again" and "Back to" for the ticked
/// pattern, then the recent takes), the tick (generate takes design K2), the Walking note, its accessibility value
/// and its tooltip. `Equatable` over plain values: the toolbar compares it to decide whether to re-render, so
/// everything the tick needs lives in it.
struct GenerateMenu: Equatable {
  /// One item of a section (generators design G10, generate takes design K1): an entry, which the roll draws as a
  /// `Toggle` showing its `menuTitle`, on while the entry is ticked (plan clarification 6; a group's "again" is not an
  /// item but `Group.again`, drawn as a `Button`); or a submenu titled `title` holding entries (the four lead
  /// arpeggios).
  enum Item: Equatable, Identifiable {
    case entry(GenerateEntry)
    case submenu(title: String, entries: [GenerateEntry])

    /// The entries the item holds, in order: the entry itself, or the submenu's.
    var entries: [GenerateEntry] {
      switch self {
      case .entry(let entry): return [entry]
      case .submenu(_, let entries): return entries
      }
    }

    /// Whether the item holds the ticked entry: the entry is ticked, or the submenu holds it (generate takes design
    /// K2: the tick is visible from the level above). Computed from the entries, as `Section.isTicked` is, so the two
    /// cannot disagree.
    var isTicked: Bool { entries.contains(where: \.isTicked) }

    /// Unique within one menu: the entry's id, or the submenu's title with its first entry's id.
    var id: String {
      switch self {
      case .entry(let entry): return entry.id
      case .submenu(let title, let entries): return "\(title)>" + (entries.first?.id ?? "")
      }
    }
  }

  /// One family's items inside a group: listed flat under the group's header with one family, in a submenu titled
  /// `title` with two (`nestsFamilies`).
  struct Section: Equatable, Identifiable {
    let family: GenerateFamily
    let items: [Item]
    /// The last item inside the section's submenu: the Walking note in a nested Bass line submenu; nil otherwise
    /// (a flat menu shows the note at its end, `GenerateMenu.walkingNote`).
    let note: String?
    var title: String { family.title }
    var id: String { family.rawValue }
    /// Every entry of the section's items, in order (what the click-time check searches).
    var entries: [GenerateEntry] { items.flatMap(\.entries) }
    /// Whether the section holds the ticked entry: a nested "Lead line" or "Bass line" submenu then shows the tick on
    /// its own item (generate takes design K2).
    var isTicked: Bool { entries.contains(where: \.isTicked) }
  }

  /// One scope's part of the menu (generate takes design K4): a header, a section per family, then "again", "Back to"
  /// and the recent takes (K5, K14, K15).
  struct Group: Equatable, Identifiable {
    /// The group's header: what its entries replace ("Replace notes in the 2 selected chords", "Replace notes in all
    /// 4 chords").
    let title: String
    /// One per family the track offers, in `GenerateMenu.families`' order.
    let sections: [Section]
    /// "Write Stepwise take 3 again" over the group's own chords (generate takes design K5): drawn after the
    /// sections (outside any family submenu), followed by `previous` ("Back to") and the Recent takes submenu when
    /// present; present when the track has a current record whose family the track's role offers, nil otherwise.
    let again: GenerateEntry?
    /// "Back to Riff take 11" over the group's own chords (generate takes design K14): the take before the record's,
    /// drawn after `again`, outside any family submenu; present when `again` is and the record's pattern has more
    /// than one take, nil otherwise (`GenerateOptions.previous`).
    let previous: GenerateEntry?
    /// The track's recent takes over the group's own chords (generate takes design K15), newest first, those of a
    /// family the track's role does not offer left out: the items of the "Recent takes" submenu after `previous`,
    /// outside any family submenu; empty when none is left (the submenu is then not drawn;
    /// `GenerateOptions.recent`).
    let recent: [GenerateEntry]
    var id: String { title }
    /// Every entry of the group, family by family, then `again`, `previous` and `recent` (what the click-time check
    /// searches).
    var entries: [GenerateEntry] {
      sections.flatMap(\.entries) + (again.map { [$0] } ?? []) + (previous.map { [$0] } ?? []) + recent
    }
  }

  /// The Fill submenu (fill the empty chords design F1, F2, F4, F5), drawn under Add sevenths and above the groups:
  /// titled by the count of empty chords ("Fill both empty chords"), its "as before" row first (then a divider), then
  /// a section per family the role offers, as in a group (an Other track nests "Lead line" then "Bass line", the
  /// Walking note last in Bass line). No tick, no "again", no Recent takes.
  struct Fill: Equatable {
    /// "Fill the empty chord", "Fill both empty chords", "Fill the 4 empty chords" (`GenerateOptions.fillTitle`).
    let title: String
    /// The take the engine names "as before" (`TrackFillJSON.asBefore`), whatever family the role offers; nil when it
    /// names none, or a pattern this build does not know.
    let asBefore: GenerateEntry?
    /// One per family the track offers, in `GenerateMenu.families`' order; each pattern row writes its stored take.
    let sections: [Section]
    /// Every entry: "as before", then the sections' (what the click-time check searches).
    var entries: [GenerateEntry] { (asBefore.map { [$0] } ?? []) + sections.flatMap(\.entries) }
  }

  /// What the Add sevenths item on top shows (generators design G10, G11): the editor-wide switch the entries were
  /// drawn with.
  let sevenths: Bool
  let isEnabled: Bool
  /// The families the track's role offers (`GenerateOptions.families(for:)`).
  let families: [GenerateFamily]
  /// The Fill submenu: present exactly when the menu is enabled and the snapshot's track carries `fill` (it has notes
  /// and an empty chord, F2); kept out of `groups`, so the first group stays the first Replace group.
  let fill: Fill?
  /// The selection's (or every chord's) group, then every chord's only when some, not all, chords are selected;
  /// empty when the menu is disabled.
  let groups: [Group]
  /// The one-line note on Walking and Loop (`GenerateOptions.walkingNote`) at the end of the menu, for a flat menu of
  /// bass patterns; nil when the menu offers no bass pattern, nests its families (the note is then the last item of
  /// each Bass line submenu, `Section.note`) or is disabled.
  let walkingNote: String?
  /// The accessibility value: the first group's header, or the reason the menu is disabled.
  let value: String
  /// The tooltip: what generating writes on this track, or the reason the menu is disabled.
  let help: String

  /// Whether each family's patterns sit in their own submenu ("Lead line", "Bass line"): when the track offers two
  /// families (an Other track); with one they are listed flat under the group's header.
  var nestsFamilies: Bool { families.count > 1 }
}

/// The roll toolbar's Generate menu (tracks design D14, D16, D22, plan Tasks 23 and 27; generators design G10, G11,
/// G12; generate takes design K1-K8): the families a track's role offers (Bass → bass lines, Lead → lead lines,
/// Other → both, lead first), the ten bass and twelve lead patterns, one entry each, the tick, the takes, "again",
/// the Add sevenths switch, the scope a choice writes (the chord
/// selection, else every chord), the `generateBass` and `generateLead` commands in the shape
/// engine/include/chordlab/json_api.h documents, the menu model and the click-time check. Pure; the engine does all
/// the music. The role limits only what the menu offers: every command still takes any track (D2, D22).
///
/// **The tick and the takes come from the engine** (generate takes design K2-K8): the snapshot's track carries
/// `generated` (the pattern, take and take count of the last Generate, only while its notes are still there) and
/// `takes` (the last take written per pattern), read through `GenerateTrackTakes`. The recorded pattern's entry is
/// ticked and titled with the record's take ("Riff · take 3 of 64"; no number for a one-take pattern) and sends the
/// pattern's last take + 1; every other entry sends its pattern's last take (0 the first time); after the sections
/// each group has "Write Riff take 3 again", which sends the record's take, then "Back to Riff take 2" (K14, for a
/// pattern with more than one take), which sends the take before it, then the track's recent takes
/// (`recent`, K15: "Riff · take 12", the one the record names ticked), each sending its own take. The editor never
/// wraps or counts a take, but for "Back to" (the record's take - 1, before take 0 its last): the engine reduces
/// `variation` modulo the pattern's take count. The one thing the editor remembers is a take the engine refused, per
/// track and pattern (`RollViewState.refusedTakes`, UI-only, plan clarification 4): the next click on that pattern's
/// entry, ticked or not, sends the refused take + 1, so a take over a track limit is never re-sent forever. "Again",
/// "Back to" and a recent take send their own take whatever was refused, and their refusal is not remembered
/// (`GenerateOutcome.refusedTake(for:)`). An applied generate of the pattern, "again", "Back to" and a recent take
/// included, forgets it (`ChordLabState.generate`; one the engine accepted without changing the notes does not,
/// `GenerateOutcome.unchanged`), and so does a loaded document (`RollViewStates.resetRefusedTakes`).
///
/// **Add sevenths:** one editor-wide switch (`GenerateSevenths`), drawn on top of the menu; every entry carries it,
/// and its command carries `"sevenths": true` when it is on (no key when off, so a command is then today's).
///
/// One command per choice, ONE undo step, no confirmation: the engine replaces the notes the scope's chords own in
/// the track and leaves every other note alone; a refusal ("Add chords first", the track limits) comes back as any
/// refused command does. The output is baked: Walking reads Loop when it runs, and a later chord, Loop or role change
/// does not regenerate anything.
///
/// Depends on nothing but Foundation and Core's snapshot and tracks; unit-tested by the `ChordLabUICore` package
/// (Tests/ChordLabUICoreTests/GenerateOptionsTests.swift).
enum GenerateOptions {
  /// The bass family's patterns, in menu order (generators design G10; Keep a note right after Root pulse, keep a note
  /// design K3): the editor's own order, neither the engine's table order nor the declaration's. A test holds it to
  /// `BassPattern.allCases`.
  static let bassPatterns: [BassPattern] = [
    .roots, .rootPulse, .keepANote, .rootFifth, .rootFifthSeventh, .octaves, .arpeggio, .walking, .followFeel, .riff,
  ]

  /// The lead family's patterns, in menu order: Motif first, the suggested starting point (D22: the default lead
  /// pattern), then the others in G10's order, Keep a note right after Held tone (keep a note design K3). A test holds
  /// it to `LeadPattern.allCases`.
  static let leadPatterns: [LeadPattern] = [
    .motif, .pentatonicRiff, .heldTone, .keepANote, .colourTone, .guideTones, .arpeggio, .arpeggioDown,
    .arpeggioUpDown, .arpeggioBroken, .stepwise, .followFeel,
  ]

  /// What take `take` (from 0) of `pattern` is called: Keep a note's two are "Held" and "Pulses" (keep a note design K5,
  /// plan D24); nil for every other pattern, whose takes are only numbered. Shown on the ticked pattern row alone.
  static func takeName(_ pattern: GeneratePattern, take: Int) -> String? {
    guard pattern.keepsANote else { return nil }
    switch take {
    case 0: return "Held"
    case 1: return "Pulses"
    default: return nil
    }
  }

  /// Why nothing can be generated on an empty progression: the engine's own refusal text.
  static let unavailableReason = "Add chords first"

  /// The families a track of `role` offers: Bass → bass; Lead → lead; Other → both, lead first.
  static func families(for role: TrackRole) -> [GenerateFamily] {
    switch role {
    case .bass: return [.bass]
    case .lead: return [.lead]
    case .other: return [.lead, .bass]
    }
  }

  /// The enabled menu's tooltip for `families`: which kind of line it writes.
  static func help(for families: [GenerateFamily]) -> String {
    let line: String
    switch (families.contains(.bass), families.contains(.lead)) {
    case (true, true): line = "a bass or lead line"
    case (false, true): line = "a lead line"
    default: line = "a bass line"
    }
    return "Generate \(line) on this track, replacing its notes in the chosen chords (one undo step)"
  }

  /// What a choice writes: the selected chords (`Snapshot.selection`) in strip order, ids no chord has dropped (the
  /// engine would refuse them), or every chord when none remains or when all of them are selected (the same notes
  /// either way, so the menu shows one group and the command carries no `scope`).
  static func scope(_ snapshot: Snapshot) -> GenerateScope {
    let selected = Set(snapshot.selection)
    guard !selected.isEmpty else { return .everyChord }
    let ids = snapshot.events.map(\.id).filter { selected.contains($0) }
    return ids.isEmpty || ids.count == snapshot.events.count ? .everyChord : .chords(ids)
  }

  /// A group's header for `scope` in a progression of `chordCount` chords: that the track's notes there are replaced,
  /// whether in the selection or in every chord, and in how many chords. One wording for every chord, whether or not
  /// chords are selected.
  static func scopeTitle(_ scope: GenerateScope, chordCount: Int) -> String {
    switch scope {
    case .everyChord where chordCount == 1: return "Replace notes in the only chord"
    case .everyChord where chordCount == 2: return "Replace notes in both chords"
    case .everyChord: return "Replace notes in all \(chordCount) chords"
    case .chords(let ids) where ids.count == 1: return "Replace notes in the selected chord"
    case .chords(let ids): return "Replace notes in the \(ids.count) selected chords"
    case .emptyChords(let count): return fillTitle(count)
    }
  }

  /// The Fill submenu's title for `count` empty chords, worded as `scopeTitle` words every chord: "Fill the empty
  /// chord", "Fill both empty chords", "Fill the 4 empty chords".
  static func fillTitle(_ count: Int) -> String {
    switch count {
    case 1: return "Fill the empty chord"
    case 2: return "Fill both empty chords"
    default: return "Fill the \(count) empty chords"
    }
  }

  /// `generateBass {trackId, pattern, scope?, fill?, variation, sevenths?}` (generators design G12, generate takes
  /// design K8, fill the empty chords design F9): `scope` holds the chord ids for a selection and is left out for
  /// every chord (the engine reads absent as every chord); for Fill `"fill": true` and no `scope` (the engine fills
  /// what is empty when it applies it); `variation` is `take`, always sent and never reduced (the engine reduces it
  /// modulo the pattern's take count); `sevenths` is `true` when on and left out when off. No `baseRevision`.
  static func command(trackId: Int, pattern: BassPattern, scope: GenerateScope, take: Int = 0,
                      sevenths: Bool = false) -> [String: Any] {
    command("generateBass", trackId: trackId, pattern: .bass(pattern), scope: scope, take: take, sevenths: sevenths)
  }

  /// `generateLead {trackId, pattern, scope?, variation, sevenths?}`: as `generateBass`.
  static func command(trackId: Int, pattern: LeadPattern, scope: GenerateScope, take: Int = 0,
                      sevenths: Bool = false) -> [String: Any] {
    command("generateLead", trackId: trackId, pattern: .lead(pattern), scope: scope, take: take, sevenths: sevenths)
  }

  /// Both commands' shape: `variation` always, `scope` for a selection, `fill` for Fill, `sevenths` only when on.
  private static func command(_ name: String, trackId: Int, pattern: GeneratePattern, scope: GenerateScope, take: Int,
                              sevenths: Bool) -> [String: Any] {
    var command: [String: Any] = ["cmd": name, "trackId": trackId, "pattern": pattern.wireName, "variation": take]
    switch scope {
    case .everyChord: break
    case .chords(let ids): command["scope"] = ids
    case .emptyChords: command["fill"] = true
    }
    if sevenths { command["sevenths"] = true }
    return command
  }

  /// Whether anything can be generated: the progression has a chord.
  static func isAvailable(_ snapshot: Snapshot) -> Bool { !snapshot.events.isEmpty }

  /// The Walking note for the snapshot's Loop (`progressionLoop`, read when Walking runs): with Loop on the last chord
  /// approaches the first, with it off the walk simply continues.
  static func walkingNote(loop: Bool) -> String {
    loop ? "Loop is on now, so Walking leads the last chord back into the first"
      : "Loop is off now, so Walking lets the last chord walk on"
  }

  /// The Arpeggio submenu's title (the four lead arpeggios, generators design G10).
  static let arpeggioTitle = "Arpeggio"

  /// The take a click on `pattern`'s entry sends (plan clarification 7, generate takes design K8): after the engine
  /// refused a take of the pattern (`refused`), that take + 1, ticked or not (clarification 4); else, for the ticked
  /// entry, the pattern's last take on the track + 1; else the pattern's last take (0 the first time). Never wrapped:
  /// the engine reduces it.
  static func sentTake(_ pattern: GeneratePattern, isTicked: Bool, takes: GenerateTrackTakes,
                       refused: [GeneratePattern: Int]) -> Int {
    if let refusedTake = refused[pattern] { return refusedTake + 1 }
    return takes.take(for: pattern) + (isTicked ? 1 : 0)
  }

  /// The items of `family` for `scope` (writing the chords `chordIds`, `GenerateEntry.chordIds`) on track `trackId`,
  /// whose record and takes are `takes` and whose refused takes are `refused`, drawn with the switch `sevenths`, in
  /// the pattern order (G10; generate takes design K1): one entry per pattern, ticked when the record names it (titled
  /// with the record's take, sending the next one); the four lead arpeggios are one Arpeggio submenu at the place of
  /// the first (ticked when it holds the ticked entry, `GenerateMenu.Item.isTicked`).
  ///
  /// With `fill` (the Fill submenu, fill the empty chords design F1, F5; `scope` is then `.emptyChords`): every entry
  /// is a `.fill` row, never ticked and titled by its pattern alone, sending the pattern's stored take
  /// (`GenerateTrackTakes.take(for:)`), never the next one and whatever was refused, and carrying `fill`'s role and
  /// `as` (`GenerateEntry.role`, `asBefore`). Without `offersKeepANote` the Keep a note row is left out (keep a note
  /// plan D25: Fill, when it would write nothing).
  static func items(_ family: GenerateFamily, scope: GenerateScope, chordIds: [Int], trackId: Int,
                    takes: GenerateTrackTakes, refused: [GeneratePattern: Int], sevenths: Bool,
                    lineage: String,
                    fill: (role: TrackRole, asBefore: TrackGeneratedJSON?)? = nil,
                    offersKeepANote: Bool = true) -> [GenerateMenu.Item] {
    var patterns: [GeneratePattern]
    switch family {
    case .bass: patterns = bassPatterns.map(GeneratePattern.bass)
    case .lead: patterns = leadPatterns.map(GeneratePattern.lead)
    }
    if !offersKeepANote { patterns.removeAll(where: \.keepsANote) }
    /// `pattern`'s one entry: ticked, titled with the record's take, when the record names it; a Fill row otherwise.
    func entry(_ pattern: GeneratePattern) -> GenerateEntry {
      if let fill {
        return GenerateEntry(pattern: pattern, scope: scope, chordIds: chordIds, trackId: trackId,
                             take: takes.take(for: pattern), kind: .fill, sevenths: sevenths, lineage: lineage,
                             role: fill.role, asBefore: fill.asBefore)
      }
      let ticked = takes.ticked.flatMap { $0.pattern == pattern ? $0 : nil }
      return GenerateEntry(pattern: pattern, scope: scope, chordIds: chordIds, trackId: trackId,
                           take: sentTake(pattern, isTicked: ticked != nil, takes: takes, refused: refused),
                           shownTake: ticked?.take, kind: .pattern, isTicked: ticked != nil,
                           takeCount: ticked?.takeCount ?? 1, sevenths: sevenths, lineage: lineage)
    }
    var items: [GenerateMenu.Item] = []
    var arpeggios: [GenerateEntry] = []
    var arpeggioIndex: Int?
    for pattern in patterns {
      if case .lead(let lead) = pattern, lead.arpeggioDirection != nil {
        if arpeggioIndex == nil { arpeggioIndex = items.count }
        arpeggios.append(entry(pattern))
      } else {
        items.append(.entry(entry(pattern)))
      }
    }
    if let arpeggioIndex {
      items.insert(.submenu(title: arpeggioTitle, entries: arpeggios), at: arpeggioIndex)
    }
    return items
  }

  /// "Again" for `scope` (writing the chords `chordIds`, `GenerateEntry.chordIds`; generate takes design K5): the
  /// recorded pattern's recorded take, titled "Write Stepwise take 3 again"; nil when the track has no current record
  /// or its family is not among `families` (a bass record on a track made Lead since).
  static func again(scope: GenerateScope, chordIds: [Int], trackId: Int, takes: GenerateTrackTakes,
                    families: [GenerateFamily], sevenths: Bool, lineage: String) -> GenerateEntry? {
    guard let ticked = takes.ticked, families.contains(ticked.pattern.family) else { return nil }
    return GenerateEntry(pattern: ticked.pattern, scope: scope, chordIds: chordIds, trackId: trackId,
                         take: ticked.take,
                         shownTake: ticked.take, kind: .again, isTicked: false, takeCount: ticked.takeCount,
                         sevenths: sevenths, lineage: lineage)
  }

  /// "Back to" for `scope` (writing the chords `chordIds`, `GenerateEntry.chordIds`; generate takes design K14): the
  /// recorded pattern's take before the recorded one, `(take + takeCount - 1) % takeCount` (before take 0 the last),
  /// titled "Back to Riff take 11"; nil when "again" is (no current record, or its family is not among `families`) or
  /// the record's pattern has one take. Sends its take whatever was refused (going-back plan Made exact 10).
  static func previous(scope: GenerateScope, chordIds: [Int], trackId: Int, takes: GenerateTrackTakes,
                       families: [GenerateFamily], sevenths: Bool, lineage: String) -> GenerateEntry? {
    guard let ticked = takes.ticked, families.contains(ticked.pattern.family), ticked.takeCount > 1 else { return nil }
    let take = (ticked.take + ticked.takeCount - 1) % ticked.takeCount
    return GenerateEntry(pattern: ticked.pattern, scope: scope, chordIds: chordIds, trackId: trackId, take: take,
                         shownTake: take, kind: .previous, isTicked: false, takeCount: ticked.takeCount,
                         sevenths: sevenths, lineage: lineage)
  }

  /// The Recent takes items for `scope` (writing the chords `chordIds`; generate takes design K15): one per entry of
  /// the track's recent takes whose family is among `families`, in the list's order (newest first), each sending its
  /// own take whatever was refused (going-back plan Made exact 10), titled "Riff · take 12", ticked when the track's
  /// current record names its pattern and take; empty when none is left.
  static func recent(scope: GenerateScope, chordIds: [Int], trackId: Int, takes: GenerateTrackTakes,
                     families: [GenerateFamily], sevenths: Bool, lineage: String) -> [GenerateEntry] {
    takes.recent.filter { families.contains($0.pattern.family) }.map { written in
      let isTicked = takes.ticked.map { $0.pattern == written.pattern && $0.take == written.take } ?? false
      return GenerateEntry(pattern: written.pattern, scope: scope, chordIds: chordIds, trackId: trackId,
                           take: written.take, shownTake: written.take, kind: .recent, isTicked: isTicked,
                           takeCount: written.takeCount, sevenths: sevenths, lineage: lineage)
    }
  }

  /// The Fill submenu of track `trackId` (whose role is `role`) for `snapshot` (fill the empty chords design F1, F2,
  /// F4, F5), drawn with the switch `sevenths` for the document `lineage`: nil unless the track carries `fill` with at
  /// least one empty chord. Its entries write over `.emptyChords(fill.chords)`, carry every chord id now as their
  /// chords (`GenerateEntry.chordIds`), the role and `fill.as`; the "as before" row from `fill.as` (no role check:
  /// the engine names either family on any role, F4 as amended; none for a take outside 0..<takeCount), the take it
  /// names; the pattern rows from `items` with `fill`, a section per family `role` offers, nested on an Other track
  /// with the Walking note last in Bass line. When the engine says Keep a note would write nothing into the empty chords
  /// (`fill.keepANote` false; absent reads as true) its row is left out, and an "as before" row naming it (keep a note
  /// design K7, plan D25); nothing else moves.
  static func fillSubmenu(_ snapshot: Snapshot, trackId: Int, role: TrackRole, takes: GenerateTrackTakes,
                          sevenths: Bool, lineage: String) -> GenerateMenu.Fill? {
    guard let track = snapshot.track(id: trackId), let fill = track.fill, fill.chords > 0 else { return nil }
    let scope = GenerateScope.emptyChords(fill.chords)
    let chordIds = snapshot.events.map(\.id)
    let families = families(for: role)
    let nests = families.count > 1
    let offersKeepANote = fill.keepANote != false
    // No row for a take outside 0..<takeCount (the engine never sends one): it would misstate, or overflow, its title.
    let asBefore = fill.asBefore.flatMap { written -> GenerateEntry? in
      guard written.take >= 0, written.take < written.takeCount else { return nil }
      return GeneratePattern(family: written.family, wireName: written.pattern).flatMap { pattern in
        guard offersKeepANote || !pattern.keepsANote else { return nil }
        return GenerateEntry(pattern: pattern, scope: scope, chordIds: chordIds, trackId: trackId, take: written.take,
                             shownTake: written.take, kind: .fillAsBefore, takeCount: written.takeCount,
                             sevenths: sevenths, lineage: lineage, role: role, asBefore: written)
      }
    }
    let sections = families.map {
      GenerateMenu.Section(family: $0, items: items($0, scope: scope, chordIds: chordIds, trackId: trackId,
                                                    takes: takes, refused: [:], sevenths: sevenths, lineage: lineage,
                                                    fill: (role, fill.asBefore), offersKeepANote: offersKeepANote),
                           note: nests && $0 == .bass ? walkingNote(loop: snapshot.progressionLoop) : nil)
    }
    return GenerateMenu.Fill(title: fillTitle(fill.chords), asBefore: asBefore, sections: sections)
  }

  /// The chords whose notes the roll reveals after `entry` was applied, from `snapshot`, the one current before the
  /// send: for Fill, the chords that had no note of the entry's track anchored to them (dashed notes included). Exact,
  /// not the engine's empty rule: a fill writes only into chords with no anchored note, and one it did not fill (a
  /// note rings into it) still has none afterwards, so the notes anchored to them are exactly the new ones.
  /// Otherwise the entry's own chords (`GenerateScope.chordIds`: the selection's, nil for every chord).
  static func revealAnchors(for entry: GenerateEntry, before snapshot: Snapshot) -> Set<Int>? {
    guard case .emptyChords = entry.scope else { return entry.scope.chordIds }
    let anchored = snapshot.track(id: entry.trackId).map { Set($0.notes.anchor.prefix($0.notes.count)) } ?? []
    return Set(snapshot.events.map(\.id)).subtracting(anchored)
  }

  /// The menu of track `trackId`, whose role is `role`, for `snapshot`, with the Add sevenths switch `sevenths` on
  /// top: disabled with `unavailableReason` on an empty progression; otherwise the scope's group, plus every chord's
  /// when the scope is a selection (a click on the strip usually leaves a chord selected, so the whole progression
  /// stays one choice away without deselecting first), each with a section per family the role offers (`items`) and
  /// then `again`, `previous` and `recent` over its own chords; the tick, the takes and the recent takes from the
  /// track's `generated`, `takes` and `recent` in `snapshot` (`GenerateTrackTakes`; the tick in both groups, generate
  /// takes design K4), `refused` the editor's refused takes of the track (`RollViewState.refusedTakes`); the Walking
  /// note when bass patterns are offered (at the end of a flat menu, as the last item of each Bass line submenu of a
  /// nested one); the tooltip naming the kind of line; above the groups the Fill submenu when the track carries
  /// `fill` (`fillSubmenu`; fill the empty chords design F1, F2), which changes neither the groups nor the value.
  /// Every entry carries the track, the switch and `lineage`, the document it is offered for
  /// (`ChordLabState.clipboardToken`; the default is for tests that load no second document).
  static func menu(_ snapshot: Snapshot, trackId: Int, role: TrackRole, refused: [GeneratePattern: Int],
                   sevenths: Bool, lineage: String = "") -> GenerateMenu {
    let families = families(for: role)
    guard isAvailable(snapshot) else {
      return GenerateMenu(sevenths: sevenths, isEnabled: false, families: families, fill: nil, groups: [],
                          walkingNote: nil, value: unavailableReason, help: unavailableReason)
    }
    let takes = snapshot.track(id: trackId).map(GenerateTrackTakes.init) ?? GenerateTrackTakes()
    let scope = scope(snapshot)
    let note = walkingNote(loop: snapshot.progressionLoop)
    let nests = families.count > 1
    /// The group for `scope`: its header, a section per family, then "again", "Back to" and the recent takes; every
    /// entry carries the chords it writes, the selection's or every chord id now (`GenerateEntry.chordIds`).
    func group(_ scope: GenerateScope) -> GenerateMenu.Group {
      let chordIds: [Int]
      switch scope {
      case .everyChord, .emptyChords: chordIds = snapshot.events.map(\.id)
      case .chords(let ids): chordIds = ids
      }
      return GenerateMenu.Group(title: scopeTitle(scope, chordCount: snapshot.events.count), sections: families.map {
        GenerateMenu.Section(family: $0, items: items($0, scope: scope, chordIds: chordIds, trackId: trackId,
                                                      takes: takes, refused: refused, sevenths: sevenths,
                                                      lineage: lineage),
                             note: nests && $0 == .bass ? note : nil)
      }, again: again(scope: scope, chordIds: chordIds, trackId: trackId, takes: takes, families: families,
                      sevenths: sevenths, lineage: lineage),
         previous: previous(scope: scope, chordIds: chordIds, trackId: trackId, takes: takes, families: families,
                            sevenths: sevenths, lineage: lineage),
         recent: recent(scope: scope, chordIds: chordIds, trackId: trackId, takes: takes, families: families,
                        sevenths: sevenths, lineage: lineage))
    }
    var groups = [group(scope)]
    if scope != .everyChord { groups.append(group(.everyChord)) }
    return GenerateMenu(sevenths: sevenths, isEnabled: true, families: families,
                        fill: fillSubmenu(snapshot, trackId: trackId, role: role, takes: takes, sevenths: sevenths,
                                          lineage: lineage),
                        groups: groups, walkingNote: families.contains(.bass) && !nests ? note : nil,
                        value: groups[0].title, help: help(for: families))
  }

  /// The click-time check: the command choosing `entry` sends, or nil when the menu CURRENT now no longer offers it.
  /// That menu is rebuilt for the entry's track from `snapshot` (the track's role there, its chords and selection,
  /// its record and takes), `refused` (the track's refused takes now), `sevenths` (the switch now) and `lineage` (the
  /// document now), and searched for the whole entry. An open menu keeps the entries it was drawn with, so a click is
  /// dropped when meanwhile the track changed role so its family is no longer offered (a Lead track became Bass), the
  /// tick or the take of the entry's own pattern changed (the entry would no longer write, or show, what it said;
  /// another pattern's take leaves it alone; "Back to": the record's pattern, take or count; a recent take: it left
  /// the list, its tick changed, or its family is no longer offered, while the same take on another row of the list
  /// still sends), the switch changed (generators design G11), the selection changed, a
  /// chord was added or removed under an every-chord entry (it said "all 4 chords"; `GenerateEntry.chordIds`), a
  /// host state load replaced the document (another lineage: not even "every chord", which any progression offers,
  /// or chord ids the new document happens to reuse, is sent), or the track was removed. A dropped click does
  /// nothing: the reopened menu shows the current choices. Nothing is resolved again at the click: that would write
  /// something the entry the user just read did not describe. A Fill entry (fill the empty chords design F5) is
  /// searched in the Fill submenu: dropped when the count of empty chords, the `as`, the chords, the switch, the role
  /// or the document changed, or no chord is empty any more; a changed selection or refused take leaves it alone
  /// (Fill reads neither). Which chords it fills the engine reads when it applies it.
  static func command(for entry: GenerateEntry, in snapshot: Snapshot, refused: [GeneratePattern: Int],
                      sevenths: Bool, lineage: String) -> [String: Any]? {
    guard let track = snapshot.track(id: entry.trackId) else { return nil }
    let current = menu(snapshot, trackId: track.id, role: track.role, refused: refused, sevenths: sevenths,
                       lineage: lineage)
    let offered = current.groups.contains { $0.entries.contains(entry) }
      || current.fill?.entries.contains(entry) == true
    return offered ? entry.command : nil
  }
}

/// What happened to a generate command the state sent (`ChordLabState.generate`), read from the state's counters
/// and the snapshot's content revision around the send (the engine answers inline, inside it), in the style of
/// `PresetLoadOutcome`. Pure; unit-tested by the `ChordLabUICore` package
/// (Tests/ChordLabUICoreTests/GenerateOptionsTests.swift).
enum GenerateOutcome: Equatable {
  /// A new snapshot and no error, in the same document, and the content revision moved: the generate changed the
  /// track's notes.
  case applied
  /// A new snapshot and no error, in the same document, but the content revision did not move: the engine accepted
  /// the generate and changed nothing (its result equals the current notes, plan clarification 8: a no-op that
  /// records nothing). Not an applied generate (clarification 4): no refused take is stored or forgotten, nothing is
  /// revealed.
  case unchanged
  /// An error arrived (`errorSerial` bumped) in the same document, whether or not a snapshot came with it.
  case refused
  /// The document lineage changed during the send: a stale command answered with the loaded document's snapshot (and
  /// perhaps an error). Nothing that belonged to the old document applies.
  case otherDocument
  /// Nothing arrived (no plug-in answering).
  case noReply

  /// The outcome from the error serial, the snapshot serial, the snapshot's content revision (`Snapshot.revision`)
  /// and the document lineage before and after the send. A changed lineage wins, then an error, then a snapshot:
  /// `unchanged` when both revisions are known and equal, `applied` otherwise. The revision is the engine's
  /// (`DocumentStore::revision`, engine/include/chordlab/document.h): it moves after every commit that changed the
  /// document and stays on a no-op call, and the plug-in pushes a snapshot after every accepted command, no-op or
  /// not. A snapshot without a revision (a build before tracks, which has no generate) reads as before, `applied`.
  init(errorsBefore: Int, errorsAfter: Int, snapshotsBefore: Int, snapshotsAfter: Int, revisionBefore: UInt64?,
       revisionAfter: UInt64?, lineageBefore: String, lineageAfter: String) {
    if lineageAfter != lineageBefore {
      self = .otherDocument
    } else if errorsAfter != errorsBefore {
      self = .refused
    } else if snapshotsAfter != snapshotsBefore {
      if let revisionBefore, let revisionAfter, revisionAfter == revisionBefore {
        self = .unchanged
      } else {
        self = .applied
      }
    } else {
      self = .noReply
    }
  }

  /// Whether the roll reveals what was written: only an applied generate.
  var reveals: Bool { self == .applied }

  /// Whether the editor forgets the refused take of the entry's pattern on its track (plan clarification 4,
  /// `RollViewState.refusedTakes`): only after an applied generate of the pattern, "again", "Back to" and a recent
  /// take included (going-back plan Made exact 10). A generate that changed nothing (`unchanged`) keeps it, so the
  /// next click still sends the refused take + 1.
  var forgetsRefusedTake: Bool { self == .applied }

  /// The take the editor remembers as refused for `entry`'s pattern on its track after this outcome (plan
  /// clarification 4, `RollViewState.refusedTakes`): for a pattern entry, the take it sent when the same document
  /// refused it, so the next click on the pattern sends the one after; nil for a refused "again" (it rewrote the
  /// record's take, not a new one, so nothing is remembered and every entry sends what it sent before), a refused
  /// "Back to" or recent take (they chose a take already heard, going-back plan Made exact 10: nothing is remembered,
  /// as for "again"), a refused Fill entry (Fill rows never read a refused take: "No empty chords to fill" or a track
  /// limit says nothing about the pattern's next take) and for every other outcome (an applied generate, any kind,
  /// forgets the pattern's refused take instead, `forgetsRefusedTake`; one that changed nothing neither remembers nor
  /// forgets).
  func refusedTake(for entry: GenerateEntry) -> Int? {
    self == .refused && entry.kind == .pattern ? entry.take : nil
  }
}
