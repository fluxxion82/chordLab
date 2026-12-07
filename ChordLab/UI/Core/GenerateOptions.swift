import Foundation

/// One pattern of the bass generator (tracks design D16, generators design G10), in the Generate menu's order (the
/// editor's own, not the engine's table order): the raw value is the engine's wire name (`bassPatternName`,
/// engine/include/chordlab/json_api.h), `title` what the menu shows. Only Riff takes a `variation` (its take).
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
    }
  }
}

/// One pattern of the lead generator (tracks design D22, generators design G10), in the Generate menu's order: Motif
/// first, the suggested starting point (D22: the default lead pattern), then the others in G10's order (the editor's
/// own, not the engine's table order). The raw value is the engine's wire name (`leadPatternName`), `title` what the
/// menu shows. Only Motif and Pentatonic riff take a `variation` (their take).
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

  var title: String {
    switch self {
    case .bass(let pattern): return pattern.title
    case .lead(let pattern): return pattern.title
    }
  }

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

  /// Whether the pattern has takes (a `variation` the track keeps, `GenerateTakes`): Riff, Motif and Pentatonic riff
  /// (generators design G11), the patterns the engine accepts a non-zero `variation` for.
  var hasTakes: Bool {
    switch self {
    case .bass(.riff), .lead(.motif), .lead(.pentatonicRiff): return true
    default: return false
    }
  }

  /// Whether the menu lists the pattern in a submenu: a take pattern in its own (the next take, then the current
  /// take), a lead arpeggio in the Arpeggio submenu.
  var isInSubmenu: Bool {
    switch self {
    case .bass: return hasTakes
    case .lead(let pattern): return hasTakes || pattern.arpeggioDirection != nil
    }
  }
}

/// What the engine's snapshot says about one track's Generate history (generate takes design K6): the pattern whose
/// record is current (`ticked`) and the last take written per pattern. Built from the track's `generated` and `takes`;
/// a family or pattern name this build does not know gives no tick and no take.
struct GenerateTrackTakes: Equatable {
  /// The ticked pattern: the track's notes were last written by `pattern`'s take `take` of `takeCount`.
  struct Ticked: Equatable {
    let pattern: GeneratePattern
    let take: Int
    let takeCount: Int
  }

  /// The pattern whose record is current, nil when there is none or this build does not know its name.
  let ticked: Ticked?
  private let byPattern: [GeneratePattern: Int]

  /// Reads `track`'s `generated` and `takes`; unknown names are dropped.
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
  }

  /// The last take written for `pattern`: 0 when the snapshot has none.
  func take(for pattern: GeneratePattern) -> Int { byPattern[pattern] ?? 0 }
}

/// One take number per take pattern (`GeneratePattern.hasTakes`) of one track, 0…63, all 0 at first. Stored sparsely
/// (a take of 0 is no entry, so equal takes are equal values) and keyed by pattern, so a new take pattern needs only
/// `hasTakes` to say yes: no caller changes.
struct GenerateTakes: Equatable {
  private var byPattern: [GeneratePattern: Int] = [:]

  /// The take of `pattern`: 0 for a pattern that has none.
  func take(for pattern: GeneratePattern) -> Int { byPattern[pattern] ?? 0 }

  /// Makes `take` (reduced into 0…63 with `GenerateOptions.take`) the take of `pattern`; nothing for a pattern
  /// without takes.
  mutating func set(_ take: Int, for pattern: GeneratePattern) {
    guard pattern.hasTakes else { return }
    let reduced = GenerateOptions.take(take)
    byPattern[pattern] = reduced == 0 ? nil : reduced
  }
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

/// Which chords a generate command writes: every chord of the progression, or the given chord ids in strip order.
enum GenerateScope: Equatable {
  case everyChord
  case chords([Int])

  /// The chords whose notes a choice writes, as the anchors the roll reveals afterwards: the given ids, or nil for
  /// every chord.
  var chordIds: Set<Int>? {
    switch self {
    case .everyChord: return nil
    case .chords(let ids): return Set(ids)
    }
  }
}

/// One entry of the Generate menu: a pattern for a scope on one track, and the command choosing it sends. What
/// identifies it, so the click-time check (`GenerateOptions.command(for:in:takes:sevenths:lineage:)`) can tell whether
/// the menu current at the click still offers it (its equality): the pattern (and so the family), the scope, `take`
/// (the take it writes, nil for a pattern without takes, `GeneratePattern.hasTakes`), whether it is a "next take"
/// entry, `sevenths` (the Add sevenths switch it was drawn with), the track and `lineage`, the document it was offered
/// for (the state's clipboard token, which a state load renews: "every chord" and reused chord ids look the same in
/// any document).
struct GenerateEntry: Equatable, Identifiable {
  let pattern: GeneratePattern
  let scope: GenerateScope
  let trackId: Int
  /// The take this entry writes (the command's `variation`), 0…63; nil for a pattern without takes
  /// (`GeneratePattern.hasTakes`).
  let take: Int?
  /// "Next take" of a take pattern: writes the take after the track's current one and makes it the track's take
  /// (`GenerateOutcome.takeToStore(for:)`).
  let isAnotherTake: Bool
  /// The Add sevenths switch the entry was drawn with (generators design G11): its command carries `"sevenths": true`
  /// when on. Part of the equality, not of `id`.
  let sevenths: Bool
  let lineage: String

  init(pattern: GeneratePattern, scope: GenerateScope, trackId: Int, take: Int? = nil, isAnotherTake: Bool = false,
       sevenths: Bool = false, lineage: String = "") {
    self.pattern = pattern
    self.scope = scope
    self.trackId = trackId
    self.take = take
    self.isAnotherTake = isAnotherTake
    self.sevenths = sevenths
    self.lineage = lineage
  }

  var family: GenerateFamily { pattern.family }

  /// Unique within one menu, across its groups and families (the same pattern appears for the selection and for the
  /// whole progression; Follow feel and Arpeggio in both families; each take pattern twice). Not what the click-time
  /// check compares (that is the whole entry), and the same with the switch on or off.
  var id: String {
    let chords: String
    switch scope {
    case .everyChord: chords = "all"
    case .chords(let ids): chords = ids.map(String.init).joined(separator: ",")
    }
    return "\(chords)/\(family.rawValue)/\(pattern.wireName)" + (isAnotherTake ? "/another" : "")
  }

  /// The full, self-describing text of what the entry writes, so it cannot be misread as "you are on take N" (after
  /// an undo, say): the pattern's title ("Arpeggio, down"); for a take pattern's current take "Riff, take 3 of 64"
  /// (counting from 1), for its next take "Pentatonic riff, next take (4 of 64)" (after 64 comes 1).
  var title: String {
    guard let take else { return pattern.title }
    let count = GenerateOptions.takeCount
    return isAnotherTake ? "\(pattern.title), next take (\(take + 1) of \(count))"
      : "\(pattern.title), take \(take + 1) of \(count)"
  }

  /// What the menu item shows: inside a submenu (`GeneratePattern.isInSubmenu`, whose title names the pattern) the
  /// short form, "Take 3 of 64", "Next take (4 of 64)", or an arpeggio's direction ("Up", "Down", "Up and down",
  /// "Broken"); at the top level `title`.
  var menuTitle: String {
    guard pattern.isInSubmenu else { return title }
    if let take {
      let count = GenerateOptions.takeCount
      return isAnotherTake ? "Next take (\(take + 1) of \(count))" : "Take \(take + 1) of \(count)"
    }
    if case .lead(let lead) = pattern, let direction = lead.arpeggioDirection { return direction }
    return title
  }

  /// The take this entry makes the track's take once its command was SENT and answered by the same document, applied
  /// or refused (`GenerateOutcome.takeToStore(for:)`): the take a "next take" entry wrote. A refused take is stored
  /// too: a take pattern's note count depends on the take, so one take can hit a track limit while the next fits, and
  /// keeping the old take would re-send the refused one forever. Nil (the take stays) for every other entry, a current
  /// take included.
  var takeAfterSending: Int? { isAnotherTake ? take : nil }

  /// The command: `generateBass` for a bass pattern, `generateLead` for a lead one, with `variation` only for a take
  /// pattern and `"sevenths": true` only when `sevenths` is on (with the switch off, today's command).
  var command: [String: Any] {
    switch pattern {
    case .bass(let bass):
      return GenerateOptions.command(trackId: trackId, pattern: bass, scope: scope, take: take ?? 0, sevenths: sevenths)
    case .lead(let lead):
      return GenerateOptions.command(trackId: trackId, pattern: lead, scope: scope, take: take ?? 0, sevenths: sevenths)
    }
  }
}

/// What the roll toolbar's Generate menu shows for one track (`GenerateOptions.menu`), so the view decides nothing:
/// the Add sevenths switch, whether it is enabled, the families it offers and whether it nests them, its groups (a
/// header, then a section per family, each a list of entries and submenus), the Walking note, its accessibility value
/// and its tooltip. `Equatable` over plain values: the toolbar compares it to decide whether to re-render.
struct GenerateMenu: Equatable {
  /// One item of a section (generators design G10): an entry, a button showing its `menuTitle`; or a submenu titled
  /// `title` holding entries (a take pattern's next take, then its current take; the four lead arpeggios).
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
  }

  struct Group: Equatable, Identifiable {
    /// The group's header: what its entries replace ("Replace notes in the 2 selected chords", "Replace notes in all
    /// 4 chords").
    let title: String
    /// One per family the track offers, in `GenerateMenu.families`' order.
    let sections: [Section]
    var id: String { title }
    /// Every entry of the group, family by family.
    var entries: [GenerateEntry] { sections.flatMap(\.entries) }
  }

  /// What the Add sevenths item on top shows (generators design G10, G11): the editor-wide switch the entries were
  /// drawn with.
  let sevenths: Bool
  let isEnabled: Bool
  /// The families the track's role offers (`GenerateOptions.families(for:)`).
  let families: [GenerateFamily]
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
/// G12): the families a track's role offers (Bass → bass lines, Lead → lead lines, Other → both, lead first), the
/// nine bass and eleven lead patterns, the takes, the Add sevenths switch, the scope a choice writes (the chord
/// selection, else every chord), the `generateBass` and `generateLead` commands in the shape
/// engine/include/chordlab/json_api.h documents, the menu model and the click-time check. Pure; the engine does all
/// the music. The role limits only what the menu offers: every command still takes any track (D2, D22).
///
/// **Takes:** each track has a take number 0…63 per take pattern, Riff, Motif and Pentatonic riff
/// (`RollViewState.takes`, UI-only, default 0). Each has a submenu of two entries: "Next take (N+1 of 64)", which
/// writes the next take (63 wraps to 0) and, once sent and answered by the same document (applied or refused), makes
/// it the track's take (`GenerateOutcome`), then "Take N of 64", which rewrites the current one. A loaded document
/// starts every track at take 0 (`RollViewStates.resetTakes`).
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
  /// The bass family's patterns, in menu order.
  static let bassPatterns: [BassPattern] = BassPattern.allCases

  /// The lead family's patterns, in menu order (Motif first).
  static let leadPatterns: [LeadPattern] = LeadPattern.allCases

  /// How many takes a pattern has (the engine reduces `variation` modulo 64).
  static let takeCount = 64

  /// Why nothing can be generated on an empty progression: the engine's own refusal text.
  static let unavailableReason = "Add chords first"

  /// `take` in 0…63 (modulo `takeCount`, negatives wrapping up).
  static func take(_ take: Int) -> Int {
    let reduced = take % takeCount
    return reduced < 0 ? reduced + takeCount : reduced
  }

  /// The take a "next take" entry writes after `take`: the next, 63 wrapping to 0.
  static func nextTake(after take: Int) -> Int { self.take(take + 1) }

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
    }
  }

  /// `generateBass {trackId, pattern, scope?, variation?, sevenths?}` (generators design G12): `scope` holds the
  /// chord ids for a selection and is left out for every chord (the engine reads absent as every chord); `variation`
  /// is `take` (0…63) for Riff and left out for every other pattern, which the engine refuses with a non-zero one;
  /// `sevenths` is `true` when on and left out when off. No `baseRevision`.
  static func command(trackId: Int, pattern: BassPattern, scope: GenerateScope, take: Int = 0,
                      sevenths: Bool = false) -> [String: Any] {
    command("generateBass", trackId: trackId, pattern: .bass(pattern), scope: scope, take: take, sevenths: sevenths)
  }

  /// `generateLead {trackId, pattern, scope?, variation?, sevenths?}`: as `generateBass`, with `variation` for Motif
  /// and Pentatonic riff only.
  static func command(trackId: Int, pattern: LeadPattern, scope: GenerateScope, take: Int = 0,
                      sevenths: Bool = false) -> [String: Any] {
    command("generateLead", trackId: trackId, pattern: .lead(pattern), scope: scope, take: take, sevenths: sevenths)
  }

  /// Both commands' shape: `variation` only for a take pattern (`GeneratePattern.hasTakes`), `sevenths` only when on.
  private static func command(_ name: String, trackId: Int, pattern: GeneratePattern, scope: GenerateScope, take: Int,
                              sevenths: Bool) -> [String: Any] {
    var command: [String: Any] = ["cmd": name, "trackId": trackId, "pattern": pattern.wireName]
    if case .chords(let ids) = scope { command["scope"] = ids }
    if pattern.hasTakes { command["variation"] = self.take(take) }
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

  /// The items of `family` for `scope` on track `trackId` whose takes are `takes`, drawn with the switch `sevenths`,
  /// in the pattern order (G10): a pattern without a submenu is one entry; a take pattern is a submenu titled with
  /// its name holding "Next take (N+1 of 64)" then "Take N of 64" (the current take); the four lead arpeggios are one
  /// Arpeggio submenu at the place of the first.
  static func items(_ family: GenerateFamily, scope: GenerateScope, trackId: Int, takes: GenerateTakes,
                    sevenths: Bool, lineage: String) -> [GenerateMenu.Item] {
    let patterns: [GeneratePattern]
    switch family {
    case .bass: patterns = bassPatterns.map(GeneratePattern.bass)
    case .lead: patterns = leadPatterns.map(GeneratePattern.lead)
    }
    func entry(_ pattern: GeneratePattern, take: Int? = nil, another: Bool = false) -> GenerateEntry {
      GenerateEntry(pattern: pattern, scope: scope, trackId: trackId, take: take, isAnotherTake: another,
                    sevenths: sevenths, lineage: lineage)
    }
    var items: [GenerateMenu.Item] = []
    var arpeggios: [GenerateEntry] = []
    var arpeggioIndex: Int?
    for pattern in patterns {
      if pattern.hasTakes {
        let take = takes.take(for: pattern)
        let next = entry(pattern, take: nextTake(after: take), another: true)
        items.append(.submenu(title: pattern.title, entries: [next, entry(pattern, take: take)]))
      } else if case .lead(let lead) = pattern, lead.arpeggioDirection != nil {
        if arpeggioIndex == nil { arpeggioIndex = items.count }
        arpeggios.append(entry(pattern))
      } else {
        items.append(.entry(entry(pattern)))
      }
    }
    if let arpeggioIndex { items.insert(.submenu(title: arpeggioTitle, entries: arpeggios), at: arpeggioIndex) }
    return items
  }

  /// The menu of track `trackId`, whose role is `role` and takes `takes`, for `snapshot`, with the Add sevenths
  /// switch `sevenths` on top: disabled with `unavailableReason` on an empty progression; otherwise the scope's group,
  /// plus every chord's when the scope is a selection (a click on the strip usually leaves a chord selected, so the
  /// whole progression stays one choice away without deselecting first), each with a section per family the role
  /// offers (`items`); the Walking note when bass patterns are offered (at the end of a flat menu, as the last item of
  /// each Bass line submenu of a nested one); the tooltip naming the kind of line. Every entry carries the track, the
  /// switch and `lineage`, the document it is offered for (`ChordLabState.clipboardToken`; the default is for tests
  /// that load no second document).
  static func menu(_ snapshot: Snapshot, trackId: Int, role: TrackRole, takes: GenerateTakes, sevenths: Bool,
                   lineage: String = "") -> GenerateMenu {
    let families = families(for: role)
    guard isAvailable(snapshot) else {
      return GenerateMenu(sevenths: sevenths, isEnabled: false, families: families, groups: [], walkingNote: nil,
                          value: unavailableReason, help: unavailableReason)
    }
    let scope = scope(snapshot)
    let note = walkingNote(loop: snapshot.progressionLoop)
    let nests = families.count > 1
    func group(_ scope: GenerateScope) -> GenerateMenu.Group {
      GenerateMenu.Group(title: scopeTitle(scope, chordCount: snapshot.events.count), sections: families.map {
        GenerateMenu.Section(family: $0, items: items($0, scope: scope, trackId: trackId, takes: takes,
                                                      sevenths: sevenths, lineage: lineage),
                             note: nests && $0 == .bass ? note : nil)
      })
    }
    var groups = [group(scope)]
    if scope != .everyChord { groups.append(group(.everyChord)) }
    return GenerateMenu(sevenths: sevenths, isEnabled: true, families: families, groups: groups,
                        walkingNote: families.contains(.bass) && !nests ? note : nil,
                        value: groups[0].title, help: help(for: families))
  }

  /// The click-time check: the command choosing `entry` sends, or nil when the menu CURRENT now no longer offers it.
  /// That menu is rebuilt for the entry's track from `snapshot` (the track's role there, its chords and selection),
  /// `takes` (the track's takes now), `sevenths` (the switch now) and `lineage` (the document now), and searched for
  /// the whole entry. An open menu keeps the entries it was drawn with, so a click is dropped when meanwhile the track
  /// changed role so its family is no longer offered (a Lead track became Bass), the take of the entry's own pattern
  /// changed (the entry would no longer write the take its title named; another pattern's take leaves it alone), the
  /// switch changed (generators design G11), the selection changed, a host state load replaced the document (another
  /// lineage: not even "every chord", which any progression offers, or chord ids the new document happens to reuse,
  /// is sent), or the track was removed. A dropped click does nothing: the reopened menu shows the current choices.
  /// Nothing is resolved again at the click: that would write something the entry the user just read did not describe.
  static func command(for entry: GenerateEntry, in snapshot: Snapshot, takes: GenerateTakes, sevenths: Bool,
                      lineage: String) -> [String: Any]? {
    guard let track = snapshot.track(id: entry.trackId) else { return nil }
    let current = menu(snapshot, trackId: track.id, role: track.role, takes: takes, sevenths: sevenths,
                       lineage: lineage)
    return current.groups.contains { $0.entries.contains(entry) } ? entry.command : nil
  }
}

/// What happened to a generate command the state sent (`ChordLabState.generate`), read from the state's counters
/// around the send (the engine answers inline, inside it), in the style of `PresetLoadOutcome`. Pure; unit-tested by
/// the `ChordLabUICore` package (Tests/ChordLabUICoreTests/GenerateOptionsTests.swift).
enum GenerateOutcome: Equatable {
  /// A new snapshot and no error, in the same document.
  case applied
  /// An error arrived (`errorSerial` bumped) in the same document, whether or not a snapshot came with it.
  case refused
  /// The document lineage changed during the send: a stale command answered with the loaded document's snapshot (and
  /// perhaps an error). Nothing that belonged to the old document applies.
  case otherDocument
  /// Nothing arrived (no plug-in answering).
  case noReply

  /// The outcome from the error serial, the snapshot serial and the document lineage before and after the send. A
  /// changed lineage wins, then an error, then a snapshot.
  init(errorsBefore: Int, errorsAfter: Int, snapshotsBefore: Int, snapshotsAfter: Int, lineageBefore: String,
       lineageAfter: String) {
    if lineageAfter != lineageBefore {
      self = .otherDocument
    } else if errorsAfter != errorsBefore {
      self = .refused
    } else if snapshotsAfter != snapshotsBefore {
      self = .applied
    } else {
      self = .noReply
    }
  }

  /// Whether the roll reveals what was written: only an applied generate.
  var reveals: Bool { self == .applied }

  /// The take the track keeps after `entry` had this outcome: `entry.takeAfterSending` (a "next take" entry: the take
  /// it carried) when the same document answered, applied or refused; nil (the take stays) for another document's
  /// answer, no answer, and every other entry.
  func takeToStore(for entry: GenerateEntry) -> Int? {
    switch self {
    case .applied, .refused: return entry.takeAfterSending
    case .otherDocument, .noReply: return nil
    }
  }
}
