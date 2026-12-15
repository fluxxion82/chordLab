import Foundation

/// The chord a palette or home-row cell would replace (swap plan D3, R3): the anchor (the brighter-ringed block, the
/// snapshot's `selectedEventId`) as the editor showed it. Taken when the cell's menu is built or its press goes down,
/// and compared with the editor's state again before anything is sent (`ChordSwap.isCurrent`).
struct SwapTarget: Equatable {
  /// The anchor's event id: the `id` of the `replaceChord` sent.
  let eventId: Int
  /// The anchor's symbol as the snapshot spells it ("Fm7"), for the menu title and the tip line.
  let symbol: String
  /// The document lineage (`clipboardToken`) the anchor belonged to: a load in between makes it another document,
  /// whose event of the same id is not the chord the user saw.
  let lineage: String
}

/// A cell press that went down with ⌥ (swap plan R2): it previews as any press and never records; when a chord was
/// selected at its down (`target`), its own button-up replaces that chord with the one the cell showed at the down
/// (`root`, `type`: a cell's id survives a key change, its chord does not).
struct SwapPress: Equatable {
  /// The preview hold this press started (`PreviewBook`'s id, unique per press): the intent belongs to that hold, so
  /// it ends with it (a newer press, Panic, the keep-alive's lost release).
  let token: Int
  let root: Int
  let type: String
  /// The anchor at the press's down; nil when none was selected (the press then only previews).
  let target: SwapTarget?
}

/// One cell's chord under its id (`CellJSON.id`: a grid slot "tier/degree", "home-<degree>", "applied-<degree>-<tier>"),
/// as the palette, the applied grid and the Home row show it.
struct ShownChord: Equatable {
  let id: String
  let root: Int
  let type: String
}

/// What the editor took at the latest mouse-down in its window, from the down event itself (swap plan review finding
/// 1): the press count naming that down (`MouseButton.presses`), the chord a cell would replace then, and every cell's
/// chord then (`shown`, review round 2 finding 1: a cell keeps its id when the browsed key changes, not its chord, so a
/// press SwiftUI delivers after such a change would carry another chord than the one under the pointer at the down).
struct SwapDown: Equatable {
  let serial: Int
  let target: SwapTarget?
  let shown: [ShownChord]
}

/// What a press on a palette or home-row cell does when it goes down (swap plan D3, R2).
enum CellPressKind: Equatable {
  /// A ⌃-click: a secondary click, which opens the cell's menu; the press sounds nothing and records nothing.
  case menu
  /// An ordinary press: it previews, and with Record on its button-up records (strip editing design D9).
  case preview
  /// An ⌥-press: it previews as an ordinary press and never records; with a `target` (a chord was selected at the
  /// down) its own button-up replaces it.
  case optionPreview(SwapTarget?)
}

/// What the end of a cell press does (swap plan R2).
enum CellReleaseAction: Equatable {
  /// An ordinary press: Record decides (`RecordLength.recordedBeats`).
  case record
  /// An ⌥-press released by its own button-up while its target is current: send `ChordSwap.command(target, root:,
  /// type:)`, the chord taken at the down.
  case replace(target: SwapTarget, root: Int, type: String)
  /// An ⌥-press that ended otherwise (a drag, a newer press, disappearance, a cancel), had no target, or whose target is
  /// gone: nothing, and never a record.
  case nothing
}

/// The swap's decisions, kept out of the views (swap plan D3, R2–R4): which chord a cell replaces, the menu's title and
/// whether it is enabled, the tip's last line, what a press and its release do. `ChordLabState` passes the editor's
/// state in and sends what comes out; the shared `PaletteCellControl` (palette grids and Home) is the one place it is
/// wired.
///
/// Depends on nothing but Foundation, the snapshot's types and the press types (`PressStart`, `PressRelease`); unit-tested by the `ChordLabUICore` package
/// (Tests/ChordLabUICoreTests/ChordSwapTests.swift).
enum ChordSwap {
  /// The menu item's title with no chord selected (shown disabled).
  static let noSelectionTitle = "Replace selected chord"

  /// The chord a cell would replace now: the anchor, while the strip holds it, the chords lane is open (the palette is
  /// shown only then) and this instance follows no other ChordLab (its editor is hidden behind the follower's panel).
  /// Nil otherwise. With several blocks selected it is still the anchor alone.
  static func target(snapshot: Snapshot?, lineage: String, openLane: Lane, following: Bool) -> SwapTarget? {
    guard openLane == .chords, !following, let snapshot, let anchor = snapshot.selectedEventId,
          let event = snapshot.events.first(where: { $0.id == anchor }) else { return nil }
    return SwapTarget(eventId: event.id, symbol: event.symbol, lineage: lineage)
  }

  /// Whether `target`, taken earlier, may still be replaced (swap plan R3): the current target (`target(...)` now) is
  /// the same event in the same document. Its chord may have changed meanwhile (an undo); the block is what the user
  /// picked. A removed anchor, another anchor (removing one can promote another selected block), a load, a lane switch
  /// or following all say no.
  static func isCurrent(_ target: SwapTarget, now: SwapTarget?) -> Bool {
    guard let now else { return false }
    return now.eventId == target.eventId && now.lineage == target.lineage
  }

  /// The cell menu's one item: "Replace Fm7" (glyphs applied), or `noSelectionTitle` with nothing to replace.
  static func menuTitle(_ target: SwapTarget?) -> String {
    target.map { "Replace " + ChordSymbol.glyphs($0.symbol) } ?? noSelectionTitle
  }

  /// Whether the menu item can be chosen.
  static func menuEnabled(_ target: SwapTarget?) -> Bool { target != nil }

  /// The cell tip's last line while a chord is selected: "⌥-click or right-click: replace Fm7"; nil otherwise.
  static func tipLine(_ target: SwapTarget?) -> String? {
    target.map { "⌥-click or right-click: replace " + ChordSymbol.glyphs($0.symbol) }
  }

  /// Every cell's chord the snapshot shows, by id: the palette's, the applied grid's and the Home row's (both grids,
  /// whichever view is shown: a view switch rebuilds the grid, and a cell made after a down never receives that press).
  static func shownChords(_ snapshot: Snapshot?) -> [ShownChord] {
    guard let snapshot else { return [] }
    return (snapshot.palette.cells + (snapshot.applied ?? []) + snapshot.homeRow)
      .map { ShownChord(id: $0.id, root: $0.root, type: $0.type) }
  }

  /// The chord the press `start` would replace, as it was at its down (swap plan review finding 1): what the editor
  /// took at that very down event (`taken`, when its serial is the press's), never what is selected by the time SwiftUI
  /// delivers the press. None when the down was not taken (another down came in between), or when any cell's chord
  /// changed since that down (`shownNow` differs from `taken.shown`: a key browsed, a mode changed; review round 2
  /// finding 1), so the press only previews and never replaces with a chord the user did not click. A start without a
  /// serial (a direct call, no window down) takes `now`.
  static func downTarget(_ start: PressStart, taken: SwapDown?, now: SwapTarget?, shownNow: [ShownChord]) -> SwapTarget? {
    guard let serial = start.serial else { return now }
    guard let taken, taken.serial == serial, taken.shown == shownNow else { return nil }
    return taken.target
  }

  /// What a press that went down with `modifiers` does, `target` being the chord a cell would replace at that down. ⌃
  /// wins (the click opens the menu, as a right-click does); ⌥ previews and never records, and replaces only with a
  /// target (swap plan review: an ⌥-press never records, so a selection cleared before the press arrives never turns
  /// it into a Record insert).
  static func pressKind(modifiers: PressModifiers, target: SwapTarget?) -> CellPressKind {
    if modifiers.contains(.control) { return .menu }
    guard modifiers.contains(.option) else { return .preview }
    return .optionPreview(target)
  }

  /// What the end of the press holding the preview `heldToken` does. `press` is the ⌥ intent the editor keeps (nil for
  /// none); one for another hold is stale and counts as none. An ⌥-press replaces only on its own button-up, however
  /// long it was held and whether or not ⌥ is still down (the intent was taken at the down), only with a target and
  /// only while that target is current (`now`); it never records, even when the chord is the same.
  static func releaseAction(_ release: PressRelease, press: SwapPress?, heldToken: Int?,
                            now: SwapTarget?) -> CellReleaseAction {
    guard let press, press.token == heldToken else { return .record }
    guard release.reason == .buttonUp, let target = press.target, isCurrent(target, now: now) else { return .nothing }
    return .replace(target: target, root: press.root, type: press.type)
  }

  /// The `replaceChord` for `target` with `root`/`type` (`FitCommands.replaceChord`: the event keeps its id, length,
  /// sections and notes, its voicing returns to automatic; one undo step; the same chord changes nothing).
  static func command(_ target: SwapTarget, root: Int, type: String) -> [String: Any] {
    FitCommands.replaceChord(id: target.eventId, root: root, type: type)
  }
}
