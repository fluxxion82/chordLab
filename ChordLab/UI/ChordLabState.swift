import SwiftUI

/// UI-side state. Logic lives in C++; this object only mirrors what the plugin
/// pushes (snapshot, error, status, transport, export-ready, heard and link-state JSON) and forwards user intent
/// (commands, previews, export requests, forgetting what was heard, following another ChordLab's lane) back.
class ChordLabState: NSObject, ObservableObject {
  var params: [Param] = []
  @Published var bundleID = String("")
  /// The last snapshot the plugin pushed; nil until the first one arrives.
  @Published var snapshot: Snapshot? {
    didSet { rollTiming = snapshot.map(RollTiming.init(snapshot:)) }
  }
  /// The roll's timing of `snapshot` (`RollTiming`), computed once per snapshot: its `contentEndTick` walks every
  /// track's notes, and the roll's setters and canvases read it at display rate.
  private(set) var rollTiming: RollTiming?
  /// The last command the plugin rejected, or a decode failure; cleared by the next good snapshot.
  @Published var lastError: String?
  /// Counts every error reported into `lastError`, so a watcher can tell a repeated identical error
  /// (the same refusal twice) from no answer at all; `lastError` alone cannot.
  @Published var errorSerial = 0
  /// Audio blocks the scheduler could not complete (debug aid from `kMsgTagStatus`).
  @Published var incompleteBlocks: Int = 0
  /// The playhead (`kMsgTagTransport`); nil until the plug-in pushes one. It lives in `playhead`, a separate observable
  /// object, not in a `@Published` property here: the plug-in pushes it about 15 times a second while the host plays,
  /// and a change published by this object re-runs the body of every view that observes it. SwiftUI then builds the
  /// items of an open menu anew on each push, and no submenu of it ever opens (a look in Live, 2026-12-24). What reads
  /// it at the moment of an action (Record's beats, `bpm`) reads it here.
  var transport: TransportJSON? { playhead.transport }
  /// The playhead's store: only the views that draw the playhead observe it (`StripPlayhead`, `StripSoundingFill`,
  /// `RollPlayheadOverlay`).
  let playhead = PlayheadStore()
  /// The host tempo from the last transport push (`TransportJSON.tempo`), 120 until the first one (design D4):
  /// what Record turns a held time into beats with.
  var bpm: Double { transport?.tempo ?? 120 }
  /// The MIDI file of the last export request (`kMsgTagExportReady`), or nil while none is ready.
  @Published var exportPath: String?
  /// The drag-outs' round trip (`ClipExportExchange`): each request's outcome, and which errors answer an export.
  private let exports = ClipExportExchange()
  /// What the plug-in hears on its MIDI input (`kMsgTagHeard`, design D14); nil until the first push. The
  /// Heard group (`HeardView`) shows only while `active` is true.
  @Published var heard: HeardJSON?
  /// Who this instance is among the ChordLabs of the set, what it follows and which of its lanes others play
  /// (`kMsgTagLinkState`, per-track instruments plan I12); nil until the first push, which can come before the first
  /// snapshot. While `following` is set the window is the follower's panel (`ContentView`) and no key command reaches
  /// the hidden editor (`LinkKeys`).
  @Published private(set) var linkState: LinkStateJSON?
  /// The last follow request and the sentence its refusal leaves (`FollowAttempt`): the shell answers a refused follow
  /// with a fresh link state and no error, inside the send.
  private let followAttempt = FollowAttempt()
  /// `followAttempt.notice`, published for the banner, the picker's first entry and the follower's panel; nil when
  /// there is none.
  @Published private(set) var followNotice: String?
  /// The own document lineage a follow or unfollow request was stamped with, while its send is in flight: when the
  /// state's token differs from it as the answer arrives, the shell answered a stale own lineage (it pushed the current
  /// document's token and snapshot first, or the entry was drawn before a load). Nil outside such a send.
  private var followSendToken: String?
  /// The documents the user dismissed the Follow banner in (`FollowOffer`; only Not now records one, Stop following does not), for
  /// the life of the process: `FollowDismissals.shared` unless a harness passes its own. A new document may offer again.
  let followDismissals: FollowDismissals
  /// Whether a text field (a section rename) is being edited: the key routes (`EditorKeyRouter`) stand
  /// down meanwhile, so typing a name never appends or removes chords; only the editing shortcuts are theirs, for the
  /// field (`TextEditKeys`).
  @Published var editingText = false
  /// What the keyboard edits (tracks design D15 "Keyboard", `KeyTarget`): the chords, or one track's notes; the key
  /// routes ask the map with it (`EditorKeyRouter`) and `perform` dispatches by it (`KeyCommand.route`). Set by the
  /// last press: the roll's mouse-down and its context-menu click target that track's notes (`handleRollPointer`,
  /// `rollContextMenu`); a press on the strip, a palette or home-row cell or a suggestion chip targets the chords
  /// (`targetChords`). Every applied snapshot resolves it (`KeyTarget.resolved`: a removed track's notes fall back to
  /// the chords), and every open-lane change resets it (`KeyTarget.afterOpenLaneChange`, in `openLane`'s observer).
  @Published var keyTarget: KeyTarget = .chords
  /// The lane the editor shows (tracks design D13): Chords (suggestions, palette, home row) or one track's roll.
  /// UI state, never saved; every applied snapshot resolves it (`Lane.resolved`: a removed track falls back to
  /// Chords). Changing it resets the key target, so a key never acts on a lane that has just been hidden, and closes
  /// Fit (`closeFit`, fit design F10: a change of track tab, or the roll closing, closes the list).
  @Published var openLane: Lane = .chords {
    didSet {
      guard openLane != oldValue else { return }
      // Fit belongs to the roll being left. Lane changes come from the main thread (the editor's views and the
      // snapshot's fallback; inside a snapshot `closeFit` sends nothing, and the handler queues the clear).
      MainActor.assumeIsolated { closeFit() }
      // The roll being left drops its gesture now (its held preview stops), not at its next event.
      if case .track(let left) = oldValue { MainActor.assumeIsolated { cancelRollGesture(trackId: left) } }
      let target = keyTarget.afterOpenLaneChange(from: oldValue, to: openLane)
      if target != keyTarget { keyTarget = target }
    }
  }
  /// The pending `addTrack`, until its answer: the next snapshot opens the one new track (`LaneOpener`,
  /// `LaneTabs.laneAfterSnapshot`); a refusal (`applyError`) forgets it.
  private var laneOpener = LaneOpener()
  /// The lineage of the action in progress (`action`, `ActionLineage`): every command and export request it sends
  /// carries the token read once at its start, so a stale answer to its first command (which renews the token inline)
  /// cannot let its later commands, computed from the old document, through.
  private var actionLineage = ActionLineage()
  /// Every track's piano roll view state (scroll, zoom, grid, snap, mode, other tracks, the gesture state) and the
  /// roll's viewport, by track id (tracks design D14; UI-only, never saved). A separate observable object, not a
  /// `@Published` property here: the roll scrolls at display rate, and a change published by this object would
  /// re-run the body of every view that observes it (the key bar, the transport row, the strip, the tabs). Only the
  /// roll observes `rolls`; it changes through the `Roll` methods below.
  let rolls = RollViewStore()
  /// What the rolls' harmonic guides draw (the roll toolbar's View menu, `GuideDisplay`): an editor-wide preference,
  /// the same on every track, read from `defaults` when the state is made and written back by `setGuideDisplay`;
  /// another editor of this process changing it (a second plug-in instance) updates it too. Never sent to the engine.
  @Published private(set) var guideDisplay: GuideDisplay
  /// The Generate menu's Add sevenths switch (`GenerateSevenths`, generators design G11): an editor-wide preference,
  /// read from `defaults` when the state is made and written back by `setGenerateSevenths`; another editor of this
  /// process changing it updates it too. It reaches the engine only on the generate commands it rides on.
  @Published private(set) var generateSevenths: Bool
  /// Where editor-wide preferences are remembered (`guideDisplay`, `generateSevenths`): `UserDefaults.standard`, the
  /// store `@AppStorage` uses for the palette's label mode; a harness passes a store of its own so it never writes the
  /// user's.
  let defaults: UserDefaults
  /// Sees `defaults` change (`UserDefaults.didChangeNotification`), so another editor's View menu choice or Add
  /// sevenths switch shows here.
  private var defaultsObserver: NSObjectProtocol?
  /// The row under the key bar (`KeyTransposeRow`): the one-time "chords kept their notes" hint after a tonic
  /// change with Transpose with key off, or the four-second "moved" note after one with it on (D8, D9).
  /// Either closes as soon as a snapshot browses a key other than the project key.
  enum KeyRow: Equatable {
    /// Switch off: offer to move the chords from `fromPc`; `basis` is what the key change's own snapshot
    /// showed, and the hint lives only while snapshots still match it (`KeyTransposeHint.stillValid`).
    case hint(fromPc: Int, basis: KeyTransposeHint.Basis)
    /// Switch on: `count` chords moved to `tonic` (display form).
    case moved(count: Int, tonic: String)
  }
  @Published private(set) var keyRow: KeyRow?
  /// A key change sent from the Key pickers whose snapshot (the first with its new tonic and the project key
  /// browsed) has not arrived yet.
  private var pendingKeyChange: (fromPc: Int, toPc: Int, showHint: Bool, transposing: Bool, count: Int)?
  /// How long the moved note shows.
  static let movedNoteDuration: TimeInterval = 4.0
  /// Counts moved notes, so a note's timer clears that note only, never a later one.
  private var movedNoteSerial = 0

  /// Id of the palette cell whose voicing is sounding (pressed), or nil (`PreviewBook.heldCellId`, published here so
  /// the cell draws pressed).
  @Published private(set) var heldCellId: String?
  /// The note previews' bookkeeping (`PreviewBook`): the one held preview (a palette cell, the roll's note press, a
  /// keyboard key), the roll's one-shots, the id counter. Start and Stop pair up by id in the scheduler.
  private var previews = PreviewBook()
  /// The transport row's Record switch (strip editing design D9): while on, releasing a palette or home-row cell
  /// inserts its chord after the anchor (else at the end), as long as the cell was held. UI state: off whenever
  /// the window opens, never saved.
  @Published var recording = false
  /// The ⌥ intent of the held cell press (swap plan R2): set when a palette or home-row press goes down with ⌥, tied to
  /// that press's preview hold (`SwapPress.token`), with the anchor taken at its down when one was selected. Its own
  /// button-up replaces that anchor; it never records; `syncHold` forgets it as soon as that hold ends any other way (a
  /// newer press, Panic, the keep-alive's lost release), so a late release of it does nothing.
  private var swapPress: SwapPress?
  /// What was taken at the latest left-button down in the editor's window, from the down event itself
  /// (`noteMouseDown`, swap plan review finding 1): its press count and the chord a cell would replace then. A cell's
  /// press, which SwiftUI delivers later, reads its target from here (`ChordSwap.downTarget`), so a selection that
  /// changes in between is not the one replaced.
  private var swapDown: SwapDown?
  /// While a preview is held (a cell, the roll's note press, a keyboard key), an `extend` for it every
  /// `keepAliveInterval` from a main-run-loop timer in the common modes (so it fires during mouse tracking). The
  /// scheduler ends a preview four seconds of processed audio after its Start or its last applied Extend, so it ends a
  /// held one only when the extends stop reaching it: a main thread stalled for several seconds (the cell then shows
  /// pressed until released and pressed again). It also ends a preview whose release never arrived;
  /// while the host processes no audio nothing expires. Each tick also stands in for a release the view
  /// never reported (`PreviewKeepAlive`): a hold that began with a mouse button down is released once no
  /// button is down; one that began without (touch input is outside the button mask) is renewed for at
  /// most `PreviewKeepAlive.maxTicksWithoutButton` ticks; a roll hold is released by cancelling its gesture
  /// (`releaseHeld`). Invalidated on release, panic and deinit, always on the main thread.
  static let keepAliveInterval: TimeInterval = 1.0
  private var keepAlive: Timer?
  /// Whether a mouse button was down when the held preview began, and the keep-alive ticks since.
  private var holdHasButton = false
  private var keepAliveTicks = 0
  /// The physical button state (`NSEvent.pressedMouseButtons`); a harness that synthesizes events
  /// passes its own. Read by the preview keep-alive and by the roll's input view (`RollInputHandlers.mouseButtonsDown`:
  /// a gesture with no button down lost its mouse-up).
  let mouseButtonsDown: () -> Bool

  let beginEdit: @MainActor (Int) -> Void
  let doEdit: @MainActor (Int, Double) -> Void
  let endEdit: @MainActor (Int) -> Void
  let sendCommand: @MainActor (Int, Data?) -> Void

  public override init() {
    self.beginEdit = { _ in }
    self.doEdit = { _, _ in }
    self.endEdit = { _ in }
    self.sendCommand = { _, _ in }
    self.mouseButtonsDown = { NSEvent.pressedMouseButtons != 0 }
    self.resolvedClipboardToken = ClipboardToken.resolve(nil)
    self.defaults = .standard
    self.followDismissals = .shared
    self.guideDisplay = GuideDisplay(rawValue: UserDefaults.standard.string(forKey: GuideDisplay.storageKey))
    self.generateSevenths = UserDefaults.standard.bool(forKey: GenerateSevenths.storageKey)
    super.init()
    observeDefaults()
  }

  /// `clipboardToken` is the plug-in instance's (`ClipboardToken`: the view controller passes the one the C++ shell
  /// made); nil makes one for this state alone. `defaults` is where editor-wide preferences are remembered
  /// (`UserDefaults.standard` unless a harness passes its own), `followDismissals` where the Follow banner's
  /// dismissals are (the process's, `FollowDismissals.shared`, unless a harness passes its own).
  public init(beginEdit: @MainActor @escaping (Int) -> Void = { _ in },
              doEdit: @MainActor @escaping (Int, Double) -> Void = { _, _ in },
              endEdit: @MainActor @escaping (Int) -> Void = { _ in },
              sendCommand: @MainActor @escaping (Int, Data?) -> Void = { _, _ in },
              mouseButtonsDown: @escaping () -> Bool = { NSEvent.pressedMouseButtons != 0 },
              clipboardToken: String? = nil,
              defaults: UserDefaults = .standard,
              followDismissals: FollowDismissals = .shared) {
    self.beginEdit = beginEdit
    self.doEdit = doEdit
    self.endEdit = endEdit
    self.sendCommand = sendCommand
    self.mouseButtonsDown = mouseButtonsDown
    self.resolvedClipboardToken = ClipboardToken.resolve(clipboardToken)
    self.defaults = defaults
    self.followDismissals = followDismissals
    self.guideDisplay = GuideDisplay(rawValue: defaults.string(forKey: GuideDisplay.storageKey))
    self.generateSevenths = defaults.bool(forKey: GenerateSevenths.storageKey)
    super.init()
    observeDefaults()
  }

  deinit {
    if let defaultsObserver { NotificationCenter.default.removeObserver(defaultsObserver) }
    // The timer holds `self` weakly (`KeepAliveTarget`), so the last release can come from any thread; a run-loop timer must
    // be invalidated on the thread it was scheduled on, the main thread here.
    guard let timer = keepAlive else { return }
    if Thread.isMainThread { timer.invalidate() } else { DispatchQueue.main.async { timer.invalidate() } }
  }

  convenience init(numParams: Int) {
    self.init()
    for paramIdx in 0..<numParams {
      params.append(Param(id: paramIdx))
    }
  }

  // MARK: - Preview (through the engine scheduler: kMsgTagPreview Start/Stop paired by id, Extend while held)

  /// Sounds `cell`'s voicing. At most one preview is held (`PreviewBook`): pressing a cell first ends the held one
  /// (a roll's with its gesture's cancel), so every Start this object sends is matched by exactly one Stop with the
  /// same id (and the scheduler's 4 s watchdog ends a preview whose Stop never arrived; `extend`s every second keep a
  /// held one alive). While this instance follows another ChordLab nothing happens (`LinkGate.allowsHold`): a press the
  /// editor left outstanding holds no cell, runs no keep-alive and leaves nothing for its release or Record.
  ///
  /// `start` is how the press began (`PressStart`, swap plan R2; `ChordSwap.pressKind`): the keys its own down went
  /// with and the serial naming that down. ⌃ makes it a secondary click, which opens the cell's menu and presses
  /// nothing; ⌥ previews as any press, never records, and remembers an intent for this hold (`swapPress`) with the
  /// anchor taken at the down (`swapDown`, `ChordSwap.downTarget`: none when any cell's chord changed since the down,
  /// so the cell's root and type, read now, are the ones the user clicked whenever there is a target).
  ///
  /// Returns the press's token, the id of the preview hold it started (unique per press, never reused), or nil when
  /// it started nothing; the cell hands the token back with the release (`releaseCell`), so a late release of an
  /// earlier press on the same cell never ends or commits this one (swap plan review finding 3).
  @MainActor @discardableResult func pressCell(_ cell: CellJSON, start: PressStart = PressStart()) -> Int? {
    guard LinkGate.allowsHold(following: LinkKeys.isFollowing(linkState)) else { return nil }
    let kind = ChordSwap.pressKind(modifiers: start.modifiers,
                                   target: ChordSwap.downTarget(start, taken: swapDown, now: swapTarget,
                                                                shownNow: ChordSwap.shownChords(snapshot)))
    if kind == .menu { return nil }
    targetChords()
    let held = previews.hold(.cell(cell.id), pitches: Array(cell.voicing.filter { (0...127).contains($0) }.prefix(8)),
                             velocity: 100)
    route(held.outputs)   // a newer hold: `syncHold` has forgotten any earlier press's intent
    guard previews.held?.id == held.id else { return nil }
    if case .optionPreview(let target) = kind {
      swapPress = SwapPress(token: held.id, root: cell.root, type: cell.type, target: target)
    }
    return held.id
  }

  /// A left-button down in the editor's window, reported by the root's event monitor from the down event itself,
  /// before any view sees the press (`TipHost`, swap plan review finding 1): takes the chord a cell would replace now
  /// and every cell's chord now (`ChordSwap.shownChords`), under the down's press count (`MouseButton.presses`).
  @MainActor func noteMouseDown(serial: Int) {
    swapDown = SwapDown(serial: serial, target: swapTarget, shown: ChordSwap.shownChords(snapshot))
  }

  /// Releases `cell`'s press `token` if it is the held one (its own hold, not a later press of the same cell: swap plan
  /// review finding 3); a cell that was already released (by a press elsewhere, a cancelled
  /// gesture or disappearance) is ignored, never released twice. `release` says why the press ended and how long
  /// it was held, from the window's event timestamps (`PressRelease`); with Record on, a press that ended with its
  /// own button-up also inserts its chord for that long (`RecordLength`), and a press that became a drag (the drop
  /// appends by itself), was superseded or disappeared records nothing.
  ///
  /// An ⌥-press (`swapPress`, swap plan R2; `ChordSwap.releaseAction`) never records: its own button-up replaces the
  /// anchor taken at its down with the chord taken then, when that anchor is still current (swap plan R3: the same
  /// event is the anchor of the same document, the chords lane is open), after targeting the chords as the block menu
  /// does; any other end, or an ⌥-press made with nothing selected, sends nothing.
  @MainActor func releaseCell(_ cell: CellJSON, _ release: PressRelease, token: Int) {
    guard heldCellId == cell.id, previews.held?.id == token else { return }
    let outcome = ChordSwap.releaseAction(release, press: swapPress, heldToken: token, now: swapTarget)
    swapPress = nil
    action {
      releaseHeld()
      switch outcome {
      case .record:
        record(cell, release)
      case .replace(let target, let root, let type):
        targetChords()
        send(command: ChordSwap.command(target, root: root, type: type), lineage: target.lineage)
      case .nothing:
        break
      }
    }
  }

  /// The chord a palette or home-row cell would replace now (`ChordSwap.target`, swap plan D3, R3): the anchor, while
  /// the chords lane is open and this instance follows no other ChordLab; nil otherwise. The cells read it for their
  /// menu and tip; a press reads it at its down.
  var swapTarget: SwapTarget? {
    ChordSwap.target(snapshot: snapshot, lineage: clipboardToken, openLane: openLane,
                     following: LinkKeys.isFollowing(linkState))
  }

  /// The cell menu's Replace (swap plan D3, R3, R4): replaces `target`, taken when the menu was built, with `root` /
  /// `type`, the cell's chord at that time; nothing when `target` is no longer current (`ChordSwap.isCurrent`: removed,
  /// no longer the anchor, another document, another lane). Targets the chords first, as the block menu does.
  @MainActor func replaceChord(_ target: SwapTarget, root: Int, type: String) {
    guard ChordSwap.isCurrent(target, now: swapTarget) else { return }
    targetChords()
    send(command: ChordSwap.command(target, root: root, type: type), lineage: target.lineage)
  }

  // MARK: - Section variations (section variations plan D21, D22)

  /// What section `sectionId`'s menu offers for the variation kind `kind` now (`SectionVariations.insertTarget`): taken when
  /// the menu is built, nil while following, without that section, or for a kind the snapshot greys.
  func sectionVariationTarget(_ sectionId: Int, kind: String) -> SectionVariationTarget? {
    SectionVariations.insertTarget(sectionId: sectionId, kind: kind, snapshot: snapshot, lineage: clipboardToken,
                                   following: LinkKeys.isFollowing(linkState))
  }

  /// What section `sectionId`'s Another take item offers now (`SectionVariations.retakeTarget`): nil for a plain section,
  /// a greyed item, and while following.
  func sectionRetakeTarget(_ sectionId: Int) -> SectionVariationTarget? {
    SectionVariations.retakeTarget(sectionId: sectionId, snapshot: snapshot, lineage: clipboardToken,
                                   following: LinkKeys.isFollowing(linkState))
  }

  /// A variation item of a section menu (a kind of the submenu, or Another take) with the target the menu was built
  /// with: sends `insertVariation` or `retakeVariation` with that target's lineage, after the keys have been aimed at the
  /// chords (the changed chords are the selection afterwards, as for a strip's menu). Nothing is sent when the target is
  /// no longer current (another document, the section removed or no longer a variation, following). A refusal shows as
  /// `lastError`; there is no success notice, the new span and the selection show it.
  @MainActor func chooseSectionVariation(_ target: SectionVariationTarget) {
    guard let command = SectionVariations.command(target, snapshot: snapshot, lineage: clipboardToken,
                                                  following: LinkKeys.isFollowing(linkState)) else { return }
    targetChords()
    send(command: command, lineage: target.lineage)
  }

  // MARK: - Section presets (section presets D8, D9, R3, R11–R13)

  /// The section whose Presets list is open, with the place and the presentation (`SectionPresetsShown`); nil while
  /// none is. Set on the main-queue turn after a section menu's choice (`openSectionPresets`), cleared by the list's
  /// dismissal, a load (`lineageChanged`), a snapshot without that section (`applySnapshot`) and a follower
  /// transition (`applyLinkState`). The span of that section presents the list.
  @Published private(set) var sectionPresets: SectionPresetsShown?
  /// The serial of the opening waiting for its main-queue turn (`openSectionPresets`); 0 for none. A load or a
  /// follower transition clears it, so the deferred open then shows nothing.
  private var pendingSectionPresets = 0
  /// Counts openings: every one has its own serial, never reused.
  private var sectionPresetsSerial = 0

  /// What section `sectionId`'s menu offers for `place` now (`SectionPresets.target`): taken when the menu is built
  /// (R3), nil while following or when the snapshot has no such section.
  func sectionPresetTarget(_ sectionId: Int, place: SectionPlace) -> SectionPresetTarget? {
    SectionPresets.target(sectionId: sectionId, place: place, snapshot: snapshot, lineage: clipboardToken,
                          following: LinkKeys.isFollowing(linkState))
  }

  /// Whether `target` may still be loaded into (`SectionPresets.isCurrent`): this document, not following, the
  /// section still there.
  func isCurrent(_ target: SectionPresetTarget) -> Bool {
    SectionPresets.isCurrent(target, snapshot: snapshot, lineage: clipboardToken,
                             following: LinkKeys.isFollowing(linkState))
  }

  /// A section menu's preset item, with the target the menu was built with: the keys act on the chords from now on
  /// (R13, as the strip's menu), and the list opens on the next main-queue turn, after the menu has closed (a popover
  /// shown while a menu still tracks can fail to appear), provided the target is still current then and nothing
  /// (a load, a follower transition, a newer choice) cancelled the opening meanwhile. A stale target opens nothing.
  @MainActor func openSectionPresets(_ target: SectionPresetTarget) {
    guard isCurrent(target) else { return }
    targetChords()
    sectionPresetsSerial += 1
    let serial = sectionPresetsSerial
    pendingSectionPresets = serial
    DispatchQueue.main.async { [weak self] in
      MainActor.assumeIsolated { self?.presentSectionPresets(target, serial: serial) }
    }
  }

  @MainActor private func presentSectionPresets(_ target: SectionPresetTarget, serial: Int) {
    guard pendingSectionPresets == serial else { return }
    pendingSectionPresets = 0
    guard isCurrent(target) else { return }
    // A newer opening of either list ends the older presentations and their suggestions (presets that follow D19).
    if let transport = transportPresets { endOpening(transport.serial) }
    if let older = sectionPresets { endOpening(older.serial) }
    sectionPresets = SectionPresetsShown(target: target, serial: serial)
    liveOpening = serial
  }

  /// The targeted list's row click: preset `presetId` into `shown`'s section, provided `shown` is the presentation
  /// still open and its target is current (R3, R11). Targets the chords first (R13), then sends `loadPresetAtSection`
  /// with the target's lineage. Returns whether it was sent; a stale presentation sends nothing, and a stale target
  /// also closes the list.
  @MainActor @discardableResult func loadPresetAtSection(presetId: String, shown: SectionPresetsShown) -> Bool {
    guard sectionPresets == shown else { return false }
    guard isCurrent(shown.target) else {
      endOpening(shown.serial)
      return false
    }
    targetChords()
    send(command: SectionPresets.command(shown.target, presetId: presetId), lineage: shown.target.lineage)
    return true
  }

  /// Closes `shown` (Escape, a click outside, a load): only that presentation, never a later one (R11).
  @MainActor func dismissSectionPresets(_ shown: SectionPresetsShown) {
    if sectionPresets == shown { endOpening(shown.serial) }
  }

  /// Forgets the open list and any opening still waiting for its turn.
  private func clearSectionPresets() {
    pendingSectionPresets = 0
    if let shown = sectionPresets { endOpening(shown.serial) }
  }

  // MARK: - Preset suggestions (presets that follow D18–D20)

  /// The opening whose list may ask for and draw suggestions: the serial of the transport row's list or of a section's
  /// list, whichever was presented last; nil when neither is open. Set only by `openTransportPresets` and
  /// `presentSectionPresets`, cleared only by `endOpening` of that serial, so a late dismissal of an older list never
  /// touches a newer one.
  @Published private(set) var liveOpening: Int?
  /// The transport row's Presets list, presented (`TransportBarView`'s popover binds it) while non-nil.
  @Published private(set) var transportPresets: TransportPresetsShown?
  /// The answer accepted for the live opening (`PresetSuggestions.accept`), kept while its context is current, also
  /// when it has no rows; the lists draw from it. Never the snapshot's: a suggestion reply touches no `snapshot`,
  /// `snapshotSerial` or `errorSerial`.
  @Published private(set) var acceptedSuggestions: AcceptedSuggestions?
  /// The ask in flight, set before its send and gone once the send returns (the shell answers inside it).
  private(set) var pendingSuggestion: SuggestionAsk?
  /// The last request number used (`PresetSuggestions.nextRequest`: 1 ... Int32.max, wrapping to 1); the render
  /// harness sets it near the top to see the wrap.
  var lastSuggestionRequest = 0
  /// How the quiet sender encodes a suggestion request: JSONSerialization; the render harness puts a failing one here
  /// to see a failed send.
  var encodeSuggestionRequest: ([String: Any]) -> Data? = { message in
    guard JSONSerialization.isValidJSONObject(message) else { return nil }
    return try? JSONSerialization.data(withJSONObject: message)
  }

  /// The transport row's Presets button: opens its list as a new opening (a serial from the section openings' counter),
  /// cancelling a section opening still waiting for its turn and ending any section list shown.
  @MainActor func openTransportPresets() {
    sectionPresetsSerial += 1
    let serial = sectionPresetsSerial
    pendingSectionPresets = 0
    if let shown = sectionPresets { endOpening(shown.serial) }
    if let older = transportPresets { endOpening(older.serial) }
    transportPresets = TransportPresetsShown(serial: serial)
    liveOpening = serial
  }

  /// The one cleanup of an opening (D19): its presentation (transport or section), its pending ask, its accepted
  /// answer and the live opening, each only while it still belongs to `serial`. Every dismissal and presentation
  /// invalidation goes through here; an older serial changes nothing of a newer opening.
  func endOpening(_ serial: Int) {
    if transportPresets?.serial == serial { transportPresets = nil }
    if sectionPresets?.serial == serial { sectionPresets = nil }
    if pendingSuggestion?.context.opening == serial { pendingSuggestion = nil }
    if acceptedSuggestions?.context.opening == serial { acceptedSuggestions = nil }
    if liveOpening == serial { liveOpening = nil }
  }

  /// A context-only invalidation: the pending ask and the accepted answer go (of `opening` only, when given), the
  /// presentation and the live opening stay, so the open list asks again for its new context.
  func invalidateSuggestions(opening: Int? = nil) {
    if let pending = pendingSuggestion, opening == nil || pending.context.opening == opening { pendingSuggestion = nil }
    if let accepted = acceptedSuggestions, opening == nil || accepted.context.opening == opening {
      acceptedSuggestions = nil
    }
  }

  /// The transport list's picker set to Replace progression (by this list's own picker): its suggestions go at once.
  func choseReplaceProgression(opening: Int) {
    invalidateSuggestions(opening: opening)
  }

  /// The editor closing (the view controller's teardown): every opening ends, with its suggestions; a section
  /// opening still waiting for its turn is cancelled.
  func tearDownSuggestions() {
    pendingSectionPresets = 0
    if let transport = transportPresets { endOpening(transport.serial) }
    if let shown = sectionPresets { endOpening(shown.serial) }
    if let live = liveOpening { endOpening(live) }
    invalidateSuggestions()
  }

  /// The context the list of `opening` at `place` (and section `sectionId`) is drawn in now
  /// (`PresetSuggestions.context`), or nil when it may neither ask nor draw.
  func suggestionContext(opening: Int, place: SuggestionPlace, sectionId: Int?) -> SuggestionContext? {
    PresetSuggestions.context(opening: opening, place: place, sectionId: sectionId, liveOpening: liveOpening,
                              snapshot: snapshot, following: LinkKeys.isFollowing(linkState),
                              clipboardToken: resolvedClipboardToken, transport: transportPresets,
                              section: sectionPresets)
  }

  /// The current context of the opening and place `context` names.
  private func currentSuggestionContext(like context: SuggestionContext) -> SuggestionContext? {
    suggestionContext(opening: context.opening, place: context.place, sectionId: context.sectionId)
  }

  /// Asks for the suggestions of `context` (the popover's one trigger, D19): nothing when that exact ask is already
  /// pending or `context` is not the current one; otherwise the accepted answer goes and one request is sent with the
  /// context's lineage. The shell answers inside the send (`applyPresetSuggestions`); whatever is still pending when
  /// the send returns (silence, or a failed send) is forgotten, so a failed ask is not retried in the same context.
  @MainActor func askSuggestions(_ context: SuggestionContext) {
    if pendingSuggestion?.context == context { return }
    guard currentSuggestionContext(like: context) == context else { return }
    if acceptedSuggestions != nil { acceptedSuggestions = nil }
    lastSuggestionRequest = PresetSuggestions.nextRequest(after: lastSuggestionRequest)
    let request = lastSuggestionRequest
    pendingSuggestion = SuggestionAsk(request: request, context: context)
    let sent = sendQuiet(PresetSuggestions.requestFields(request: request, context: context),
                         tag: kMsgTagSuggestPresets, lineage: context.clipboardToken)
    if !sent || pendingSuggestion?.request == request { pendingSuggestion = nil }
  }

  /// Whether a click on suggestion `row` may load now (`PresetSuggestions.clickAllowed`); `pickerMode` is the transport
  /// picker read live at the click (nil for a section list).
  func suggestionClickAllowed(_ row: PresetSuggestionRow, pickerMode: PresetLoadMode?) -> Bool {
    PresetSuggestions.clickAllowed(row, accepted: acceptedSuggestions, current: currentSuggestionContext(like: row.context),
                                   liveOpening: liveOpening, pickerMode: pickerMode)
  }

  /// The group the list of `opening` draws (`PresetSuggestions.group`): the transport list (`target` nil, loading at
  /// the end, `pickerMode` its picker as drawn) or a section's (`target` its own presentation); nil when there is
  /// nothing to draw.
  func suggestionGroup(opening: Int?, target: SectionPresetsShown?, pickerMode: PresetLoadMode) -> PresetSuggestionGroup? {
    guard let opening else { return nil }
    let place = target.map { SuggestionPlace($0.target.place) } ?? .end
    let current = suggestionContext(opening: opening, place: place, sectionId: target?.target.sectionId)
    let action = PresetSuggestions.action(place: place,
                                          sectionHeading: target.flatMap { SectionPresets.heading(for: $0.target, in: snapshot) })
    return PresetSuggestions.group(accepted: acceptedSuggestions, current: current, liveOpening: liveOpening,
                                   load: target.map { .section($0) } ?? .append, action: action,
                                   pickerMode: target == nil ? pickerMode : nil)
  }

  /// Record's insert for a released cell (D9), or nothing (`RecordLength.recordedBeats`): the chord's root and
  /// type, the held time at the host tempo (`bpm`), after the anchor or at the end; the insert selects it, so
  /// presses chain.
  @MainActor private func record(_ cell: CellJSON, _ release: PressRelease) {
    guard let snapshot,
          let beats = RecordLength.recordedBeats(
            recording: recording, release: release, bpm: bpm,
            defaultBeats: LengthOptions.newChordBeats(snapshot.newChordBeats, meter: snapshot.meter))
    else { return }
    let index = SelectionLogic.insertionIndex(ids: snapshot.events.map(\.id), anchor: snapshot.selectedEventId)
    send(command: RecordLength.command(root: cell.root, type: cell.type, beats: beats, index: index))
  }

  /// A press on track `trackId`'s roll keyboard column (tracks design D14: clicking a key previews it): holds `pitch`
  /// until `releaseKey(id:)` with the id returned (or a lost release, which the keep-alive ends), ending any other hold
  /// first; its start belongs to that track (`PreviewOwner.lane`). Nil for a pitch outside 0...127, and while this
  /// instance follows another ChordLab (`LinkGate.allowsHold`).
  @MainActor func pressKey(pitch: Int, trackId: Int) -> Int? {
    guard (0...127).contains(pitch), LinkGate.allowsHold(following: LinkKeys.isFollowing(linkState)) else { return nil }
    let held = previews.hold(.key(pitch: pitch, trackId: trackId), pitches: [pitch], velocity: PianoKeys.velocity)
    route(held.outputs)
    return held.id
  }

  /// The keyboard press `id` ended (its up, a cancel): stops that hold only; nothing when it no longer holds (another
  /// press, the keep-alive or panic already ended it), so a key never stops twice or stops another press.
  @MainActor func releaseKey(id: Int) {
    route(previews.endHold(id: id))
  }

  /// Ends whatever is held (the editor closing, the keep-alive's lost release, panic): its Stop, and for a roll hold
  /// that gesture's cancel (`PreviewBook.endHold`), so the gesture machine never believes it holds a stopped pitch.
  @MainActor func releaseHeld() {
    route(previews.endHold())
  }

  /// Ends every sounding preview with its own Stop (the held one as `releaseHeld` does; a one-shot keeps its pending
  /// stop), then silences everything the scheduler is sounding (next audio block).
  @MainActor func panic() {
    releaseHeld()
    sendCommand(kMsgTagPanic, Data())
  }

  /// Carries out the book's outputs (`PreviewOutput`), the only thing this object does for the previews: commands and
  /// preview messages are sent, a one-shot's end is scheduled, a `.cancelRoll` cancels that track's gesture (its held
  /// preview is already stopped, so the stop it hands back sends nothing); then the keep-alive follows the hold.
  @MainActor private func route(_ outputs: [PreviewOutput]) {
    action {
      for output in outputs {
        switch output {
        case .command(let command):
          send(command: command.json)
        case .preview(let message):
          send(message.json, tag: kMsgTagPreview)
        case .scheduleOneShotEnd(let id):
          let lineage = actionLineage.lineage(current: clipboardToken)   // deferred: the lineage it was queued under
          DispatchQueue.main.asyncAfter(deadline: .now() + PreviewBook.oneShotSeconds) { [weak self] in
            guard let self else { return }
            self.action(lineage: lineage) { self.route(self.previews.oneShotEnded(id: id)) }
          }
        case .cancelRoll(let trackId):
          cancelRollGesture(trackId: trackId)
        }
      }
    }
    syncHold()
  }

  /// After any change to the book: publishes the held cell, forgets a cell's replace intent and a held fit row whose
  /// hold (its token, swap plan R2, fit design F11) is no longer the one held (another press, the same row pressed
  /// again, the keep-alive's lost release, the editor closing, panic ended it, so its release does nothing), and runs
  /// the keep-alive for the held id (a new hold samples the mouse button now) or stops it when nothing is held.
  @MainActor private func syncHold() {
    let cell = previews.heldCellId
    if cell != heldCellId { heldCellId = cell }
    if let press = fitPress, press.token != previews.held?.id { fitPress = nil }
    if let press = swapPress, press.token != previews.held?.id { swapPress = nil }   // swap plan R2
    if let press = alternativesPress, press.token != previews.held?.id { alternativesPress = nil }   // D18
    guard let held = previews.held else {
      stopKeepAlive()
      return
    }
    guard keepAliveId != held.id else { return }
    holdHasButton = mouseButtonsDown()
    startKeepAlive(id: held.id)
  }

  /// The keep-alive timer's target. The timer retains it and it holds the state weakly, so a running
  /// timer never keeps the state alive. (A target rather than a block: the SDK's block is `@Sendable`,
  /// and this class is not.)
  private final class KeepAliveTarget: NSObject {
    weak var state: ChordLabState?
    let id: Int
    init(state: ChordLabState, id: Int) {
      self.state = state
      self.id = id
    }
    @objc func tick(_ timer: Timer) {
      MainActor.assumeIsolated { state?.keepAliveTick(id: id) }   // scheduled on the main run loop
    }
  }

  /// The held id the keep-alive timer renews, nil while it is stopped.
  private var keepAliveId: Int?

  @MainActor private func startKeepAlive(id: Int) {
    stopKeepAlive()
    keepAliveTicks = 0
    let timer = Timer(timeInterval: Self.keepAliveInterval, target: KeepAliveTarget(state: self, id: id),
                      selector: #selector(KeepAliveTarget.tick(_:)), userInfo: nil, repeats: true)
    RunLoop.main.add(timer, forMode: .common)
    keepAlive = timer
    keepAliveId = id
  }

  /// Whether the keep-alive timer runs (a preview is held): for the render harness, which checks that a refused hold
  /// leaves none.
  var isKeepingPreviewAlive: Bool { keepAlive != nil }

  @MainActor private func stopKeepAlive() {
    keepAlive?.invalidate()
    keepAlive = nil
    keepAliveId = nil
  }

  /// One tick: the timer is done when `id` is no longer held; otherwise `PreviewKeepAlive` decides
  /// between an `extend` and a release (`releaseHeld`: a roll hold through its gesture's cancel).
  @MainActor private func keepAliveTick(id: Int) {
    guard previews.held?.id == id else { stopKeepAlive(); return }
    keepAliveTicks += 1
    switch PreviewKeepAlive.action(tick: keepAliveTicks, holdHasButton: holdHasButton, buttonDown: mouseButtonsDown()) {
    case .extend: send(PreviewMessage.extend(id: id).json, tag: kMsgTagPreview)
    case .release: releaseHeld()
    }
  }

  // MARK: - Commands (engine wire format, json_api.h)

  /// Sends one command, e.g. `["cmd": "appendChord", "root": 0, "type": "maj"]`; `"schema": 1` is added
  /// here, and `"lineage"`: the document lineage it was computed for (`clipboardToken`, `CommandLineage`, plan Task
  /// 24a). The plugin answers with a snapshot (`kMsgTagSnapshot`) or an error (`kMsgTagError`); a command whose
  /// lineage a state load has since replaced applies nothing and is answered with the loaded document's snapshot.
  /// Every `kMsgTagCommand` goes through here; export requests carry the lineage too (`exportDrag`); previews, panic,
  /// snapshot requests and the heard group's clear carry none.
  @MainActor func send(command: [String: Any]) {
    send(command: command, lineage: actionLineage.lineage(current: clipboardToken))
  }

  /// `send(command:)` with an explicit lineage: deferred work sends with the lineage captured when it was queued.
  @MainActor func send(command: [String: Any], lineage: String) {
    send(CommandLineage.stamp(command, token: lineage), tag: kMsgTagCommand)
  }

  /// Runs one user action (`ActionLineage`): every command and export request it sends, through any helper, carries
  /// the token current at its start (or `lineage`, for deferred work); inside another action it keeps the outer one's.
  @MainActor @discardableResult private func action<T>(lineage: String? = nil, _ body: () -> T) -> T {
    let opened = actionLineage.begin(token: lineage ?? clipboardToken)
    defer { if opened { actionLineage.end() } }
    return body()
  }

  /// Runs a keyboard command, dispatched by the key target (`KeyCommand.route`, tracks design D15 "Keyboard"): undo and
  /// redo are the key bar's commands (one history for chords and notes); with the chords targeted the rest acts on
  /// them (`performOnChords`); with a track's notes targeted on those notes (`NoteKeys`: Delete, ⌘C ⌘X ⌘V ⌘D ⌘A and
  /// the arrows, each at most one command, one undo step). Each does nothing when it has nothing to act on, and the
  /// router consumes every mapped key whether or not it did anything, so the host never acts on it (see
  /// `KeyCommandMap`, `EditorKeyRouter`).
  /// While this instance follows another ChordLab's lane nothing is performed (`LinkKeys.delivers`): the editor's
  /// document is hidden behind the follower's panel, kept but not played.
  @MainActor func perform(_ command: KeyCommand) {
    guard LinkKeys.delivers(command, following: LinkKeys.isFollowing(linkState)) else { return }
    action { performAction(command) }
  }

  @MainActor private func performAction(_ command: KeyCommand) {
    switch command.route(target: keyTarget, openLane: openLane) {
    case .shared:
      send(command: ["cmd": command == .redo ? "redo" : "undo"])
    case .chords:
      performOnChords(command)
    case .notes(let trackId):
      guard let snapshot, let timing = rollTiming else { return }
      let view = rolls.states[trackId]
      for note in NoteKeys.commands(for: command, trackId: trackId, snapshot: snapshot, timing: timing, grid: view.grid,
                                    insertMarker: view.editState.insertMarker, pasteboard: pasteboard) {
        send(command: note.json)
      }
    case .ignored:
      return   // nothing acts on a hidden track, or on the suggestion chips a track's roll hides
    }
  }

  /// A key with the chords targeted: digits append the suggestion chip of that number (nothing when there is no such
  /// chip); Delete removes every selected chord in one step; ⌘C copies the selection, ⌘X cuts it, ⌘V pastes after the
  /// anchor (else at the end), ⌘D duplicates the selection after its last block, ⌘A selects every block (strip editing
  /// design D5, D6; the chords carry their notes, tracks design D21); an arrow is never mapped with the chords
  /// targeted (the host keeps it).
  @MainActor private func performOnChords(_ command: KeyCommand) {
    let selection = snapshot?.selection ?? []
    switch command {
    case .appendSuggestion(let n):
      guard let suggestions = snapshot?.suggestions, suggestions.indices.contains(n - 1) else { return }
      let suggestion = suggestions[n - 1]
      send(command: ["cmd": "appendChord", "root": suggestion.root, "type": suggestion.type])
    case .deleteSelection:
      guard !selection.isEmpty else { return }
      send(command: ClipboardChords.removeCommand(selection))
    case .copy:
      copyChords(selection)
    case .cut:
      cutChords(selection)
    case .paste:
      pasteChords(at: SelectionLogic.insertionIndex(ids: eventIds, anchor: snapshot?.selectedEventId))
    case .duplicate:
      duplicateChords(selection)
    case .selectAll:
      select(SelectionLogic.all(eventIds))
    case .undo, .redo, .nudge:
      break   // undo and redo are routed as shared; arrows are mapped only with notes targeted
    }
  }

  /// A press on the strip, a palette or home-row cell or a suggestion chip (tracks design D15 "Keyboard"): the keys
  /// act on the chords from now on.
  @MainActor func targetChords() {
    if keyTarget != .chords { keyTarget = .chords }
  }

  // MARK: - Strip editing (the clipboard and the selection, strip editing design D5–D7)

  /// Where the clipboard is written and read (`ChordPasteboard`): the general pasteboard; a harness may put a fake
  /// here.
  var pasteboard: any ChordPasteboard = NSPasteboard.general { didSet { pasteSeen = nil } }

  /// The clipboard token of the plug-in instance's document lineage (tracks design D21, `ClipboardToken`): made by
  /// the C++ shell and passed in by the view controller, so it outlives this state (an editor window closed and
  /// reopened keeps it), and set again by the view controller when loaded state replaced the document (the shell
  /// renews it then, before the loaded snapshot arrives). A chord copy carries it, and a paste whose payload carries
  /// another (another instance, or this one before the load: track ids that mean nothing here) drops the notes'
  /// track ids so the engine matches lanes by name and role or creates tracks. A blank value resolves to a fresh one
  /// (`ClipboardToken.resolve`).
  ///
  /// It is also the document lineage every command and export request carries (`CommandLineage`, plan Task 24a). A
  /// change means another document (the shell renews it before the loaded snapshot): what was waiting for a reply to
  /// a command sent for the old one is dropped (`lineageChanged`).
  var clipboardToken: String {
    get { resolvedClipboardToken }
    set {
      let change = ClipboardToken.change(from: resolvedClipboardToken, to: newValue)
      resolvedClipboardToken = change.token
      if change.changed { lineageChanged() }
    }
  }
  private var resolvedClipboardToken: String

  /// The document was replaced (Task 24a review): a stale command's answer is the loaded document's snapshot, not an
  /// error, so nothing else would forget what its command left waiting. The pending track add (the loaded document's
  /// tracks are not its answer), the pending key change (a stale `setKey`; a loaded document already in the target key
  /// would otherwise show a hint built from the old tonic and write `setKeyHintSeen` into it) and the row under the key
  /// bar (the hint and the moved note belong to the old document) go now, before the loaded snapshot is applied.
  /// Every track's refused takes are forgotten (`RollViewStates.resetRefusedTakes`): they were the old document's
  /// refusals (the loaded document's own takes and tick arrive in its snapshot). The Add sevenths switch is the
  /// editor's, not the document's: it stays. A section's Presets list, open or about to open, belonged to the old
  /// document: it closes (section presets D8).
  private func lineageChanged() {
    clearSectionPresets()
    MainActor.assumeIsolated { if let opening = alternatives { endAlternatives(opening.serial) } }   // D17
    invalidateSuggestions()                                          // another document: no answer of the old one stays
    laneOpener.refused()
    pendingKeyChange = nil
    if keyRow != nil { keyRow = nil }
    var states = rolls.states
    states.resetRefusedTakes()
    publishRolls(states)
  }

  /// The ids of the strip's blocks in order; empty before the first snapshot.
  private var eventIds: [Int] { snapshot?.events.map(\.id) ?? [] }

  /// ⌘C and the block menu's Copy: the chords `ids` (in strip order, whatever the order given) on the pasteboard
  /// as one item in both forms (`ClipboardChords.copy`). Returns whether the pasteboard took it; false, the
  /// pasteboard untouched, when none of them is on the strip.
  @MainActor @discardableResult func copyChords(_ ids: [Int]) -> Bool {
    guard let events = snapshot?.events else { return false }
    let copied = ClipboardChords.copy(ids, from: events, tracks: snapshot?.tracks, token: clipboardToken, to: pasteboard)
    notePasteboardChange()
    return copied
  }

  /// Whether the pasteboard held chords at the `changeCount` it was last read at (`canPaste`).
  private var pasteSeen: (count: Int, canPaste: Bool)?

  /// Announces a change of the pasteboard's contents since the last look, if it changed whether chords can be pasted.
  /// The pasteboard is not published, and the block menu's Paste after is drawn with the strip (`canPaste`), so
  /// without this it keeps the state it was drawn with: disabled after a copy, here or in another ChordLab, enabled
  /// after another app or a copy of notes replaced the chords. Called after a copy of chords and by the editor's
  /// timer while it is on screen (`ChordLabViewController`); one integer read when nothing changed.
  @MainActor func notePasteboardChange() {
    guard let before = pasteSeen, before.count != pasteboard.changeCount else { return }
    if canPaste != before.canPaste { objectWillChange.send() }
  }

  /// ⌘X and the block menu's Cut: the copy, then `removeChords` (one undo step), sent only once the copy is
  /// published (`ClipboardChords.cut`). Nothing is removed, and nothing said, when the copy failed, or when it could not
  /// be pasted back: the selection's paste would be longer than the longest command the engine reads
  /// (`ClipboardChords.maxCommandBytes`); the pasteboard then keeps what it held.
  @MainActor func cutChords(_ ids: [Int]) {
    guard let events = snapshot?.events,
          let removal = ClipboardChords.cut(ids, from: events, tracks: snapshot?.tracks, token: clipboardToken,
                                            to: pasteboard) else { return }
    send(command: removal)
  }

  /// Whether the pasteboard holds ChordLab's chords (Paste after is disabled otherwise).
  /// Read and decoded once per change of the pasteboard (`ChordPasteboard.changeCount`), not once per block drawn.
  @MainActor var canPaste: Bool {
    let count = pasteboard.changeCount
    if let pasteSeen, pasteSeen.count == count { return pasteSeen.canPaste }
    let now = ClipboardChords.paste(from: pasteboard) != nil
    pasteSeen = (count, now)
    return now
  }

  /// ⌘V and Paste after: inserts the pasteboard's chords with their notes at `index` (one undo step; they become the
  /// selection). A payload another instance copied loses its notes' track ids (`ClipboardChords.paste(from:ownToken:)`,
  /// D21). A pasteboard without ChordLab's chords (text only, or nothing) pastes nothing; a paste past 256 chords, an
  /// ambiguous lane or no room for a new track is the engine's refusal, shown like any other (`lastError`), and the
  /// pasteboard keeps its content.
  @MainActor func pasteChords(at index: Int) {
    guard let chords = ClipboardChords.paste(from: pasteboard, ownToken: clipboardToken) else { return }
    send(command: ClipboardChords.insertCommand(chords, at: index))
  }

  /// ⌘D and the block menu's Duplicate: the chords `ids` again with their notes (each to its own track, D21), right
  /// after the last of them, without touching the pasteboard.
  @MainActor func duplicateChords(_ ids: [Int]) {
    guard let events = snapshot?.events,
          let command = ClipboardChords.duplicateCommand(ids, events: events, tracks: snapshot?.tracks) else { return }
    send(command: command)
  }

  /// Makes `selection` the store's (one `selectEvent` or `selectEvents`), unless it already is.
  @MainActor func select(_ selection: StripSelection) {
    guard selection.ids != snapshot?.selection || selection.anchor != snapshot?.selectedEventId else { return }
    send(command: SelectionLogic.command(selection))
  }

  // MARK: - Lanes and tracks (the lane tab row, tracks design D13)

  /// A tab click: shows `lane`, resolved against the snapshot's tracks (a lane the snapshot lacks opens Chords).
  @MainActor func open(_ lane: Lane) {
    let resolved = lane.resolved(in: snapshot?.tracks)
    if resolved != openLane { openLane = resolved }
  }

  /// The + menu: `addTrack {role}` (the engine names the track, D2); its answering snapshot opens the new track.
  /// Nothing at the track limit or for an engine without tracks.
  @MainActor func addTrack(role: TrackRole) {
    guard LaneTabs.canAddTrack(snapshot), let tracks = snapshot?.tracks else { return }
    laneOpener.addSent(trackIds: tracks.map(\.id))
    send(command: LaneTabs.addCommand(role: role))
  }

  /// The track menu's Remove: `removeTrack {id}`, no confirmation (undoable); an open track falls back to Chords
  /// with the answering snapshot.
  @MainActor func removeTrack(id: Int) {
    send(command: LaneTabs.removeCommand(trackId: id))
  }

  /// The inline rename's commit: `patchTrack {id, name}` under the section rename's rule
  /// (`LaneTabs.renameCommand`); a blank or unchanged draft sends nothing.
  @MainActor func renameTrack(id: Int, draft: String) {
    guard let current = snapshot?.track(id: id),
          let command = LaneTabs.renameCommand(trackId: id, draft: draft, current: current.name) else { return }
    send(command: command)
  }

  /// The Role submenu: `patchTrack {id, role}`; the checked role sends nothing.
  @MainActor func setTrackRole(id: Int, role: TrackRole) {
    guard let current = snapshot?.track(id: id),
          let command = LaneTabs.roleCommand(trackId: id, role: role, current: current.role) else { return }
    send(command: command)
  }

  /// Move left / Move right: `moveTrack {id, index}`, `index` the track's place after the move.
  @MainActor func moveTrack(id: Int, to index: Int) {
    send(command: LaneTabs.moveCommand(trackId: id, index: index))
  }

  /// A tab's M toggle: `setChordsMute {on}` or `setTrackMute {id, on}`; the answering snapshot flips it.
  @MainActor func setMute(_ lane: Lane, on: Bool) {
    send(command: LaneTabs.muteCommand(lane: lane, on: on))
  }

  /// A tab's S toggle: `setChordsSolo {on}` or `setTrackSolo {id, on}`; the answering snapshot flips it.
  @MainActor func setSolo(_ lane: Lane, on: Bool) {
    send(command: LaneTabs.soloCommand(lane: lane, on: on))
  }

  /// After a snapshot is decoded: the lane `LaneOpener` gives (the track a pending add created, else the open lane
  /// while its track exists, else Chords); a change resets the key target in `openLane`'s observer.
  private func updateOpenLane(for snapshot: Snapshot) {
    let lane = laneOpener.lane(afterSnapshotWith: snapshot.tracks, open: openLane)
    if lane != openLane { openLane = lane }
  }

  // MARK: - Piano roll view state (tracks design D14; UI-only, nothing is sent)

  /// Track `trackId`'s roll view state; the defaults before its roll first appears.
  func rollState(trackId: Int) -> RollViewState { rolls.states[trackId] }

  /// The roll of track `trackId` measured its grid (`PianoRollView`'s `onGeometryChange`): stores the viewport and
  /// fits the track's scroll to it; the first measurement with a real size is the track's first open, which
  /// scrolls to bar 1 and the track's active notes, or its role's register when it has none (`RollViewState.fit`).
  /// Nothing for a track the snapshot lacks.
  @MainActor func setRollViewport(trackId: Int, _ size: CGSize) {
    guard let snapshot, let timing = rollTiming, let track = snapshot.track(id: trackId) else { return }
    var states = rolls.states
    states.setViewport(size, trackId: trackId, role: track.role, timing: timing, notes: RollNoteSpan(notes: track.notes))
    publishRolls(states)
  }

  /// Changes track `trackId`'s roll view state with the current viewport and the snapshot's timing; the one path
  /// every roll setter takes (and the input view's, plan Task 18). Nothing before the first snapshot, and nothing
  /// for a track the snapshot lacks (no entry is made for it).
  @MainActor func editRoll(trackId: Int, _ change: (inout RollViewState, CGSize, RollTiming) -> Void) {
    guard let snapshot, let timing = rollTiming, snapshot.track(id: trackId) != nil else { return }
    var states = rolls.states
    states.edit(trackId: trackId, timing: timing, change)
    publishRolls(states)
  }

  /// Scrolls track `trackId`'s roll to `scroll` (content coordinates of the grid's top-left), clamped.
  @MainActor func setRollScroll(trackId: Int, _ scroll: CGPoint) {
    editRoll(trackId: trackId) { $0.setScroll(scroll, viewport: $1, timing: $2) }
  }

  /// Scrolls track `trackId`'s roll by `delta` points, clamped (the scroll wheel, plan Task 18).
  @MainActor func scrollRoll(trackId: Int, by delta: CGSize) {
    editRoll(trackId: trackId) { $0.scroll(by: delta, viewport: $1, timing: $2) }
  }

  /// Time zoom by `factor` about the grid's view x `aboutViewX` (⇧⌥-scroll, pinch; plan Task 18).
  @MainActor func zoomRoll(trackId: Int, horizontally factor: CGFloat, aboutViewX: CGFloat) {
    editRoll(trackId: trackId) { $0.zoom(horizontally: factor, aboutViewX: aboutViewX, viewport: $1, timing: $2) }
  }

  /// Row zoom by `factor` about the grid's view y `aboutViewY` (⌥-scroll; plan Task 18).
  @MainActor func zoomRoll(trackId: Int, vertically factor: CGFloat, aboutViewY: CGFloat) {
    editRoll(trackId: trackId) { $0.zoom(vertically: factor, aboutViewY: aboutViewY, viewport: $1, timing: $2) }
  }

  /// The toolbar's zoom + and −: time ×2 or ÷2 about the grid's centre.
  @MainActor func zoomRollIn(trackId: Int) {
    editRoll(trackId: trackId) { $0.zoomIn(viewport: $1, timing: $2) }
  }

  @MainActor func zoomRollOut(trackId: Int) {
    editRoll(trackId: trackId) { $0.zoomOut(viewport: $1, timing: $2) }
  }

  /// The toolbar's Grid, Snap pitch, Mode and Other tracks.
  @MainActor func setRollGrid(trackId: Int, _ grid: RollGrid) {
    editRoll(trackId: trackId) { state, _, _ in state.grid = grid }
  }

  @MainActor func setRollSnap(trackId: Int, _ snap: PitchSnap) {
    editRoll(trackId: trackId) { state, _, _ in state.snap = snap }
  }

  @MainActor func setRollMode(trackId: Int, _ mode: RollMode) {
    editRoll(trackId: trackId) { state, _, _ in state.mode = mode }
  }

  @MainActor func setRollShowsOtherTracks(trackId: Int, _ on: Bool) {
    editRoll(trackId: trackId) { state, _, _ in state.showsOtherTracks = on }
  }

  /// The View menu's guide choice (`GuideDisplay`): stores it in `defaults` under `GuideDisplay.storageKey` and
  /// publishes it, so every roll draws it; nothing is sent.
  @MainActor func setGuideDisplay(_ display: GuideDisplay) {
    defaults.set(display.rawValue, forKey: GuideDisplay.storageKey)
    if display != guideDisplay { guideDisplay = display }
  }

  /// The Generate menu's Add sevenths switch (`GenerateSevenths`): stores it in `defaults` under
  /// `GenerateSevenths.storageKey` and publishes a change, so every roll's menu draws it; nothing is sent and no note
  /// changes (it acts on the next generate).
  @MainActor func setGenerateSevenths(_ on: Bool) {
    defaults.set(on, forKey: GenerateSevenths.storageKey)
    if on != generateSevenths { generateSevenths = on }
  }

  /// Re-reads `guideDisplay` and `generateSevenths`, each on its own, whenever `defaults` changes (another editor's
  /// choice); publishes only a change. A remembered Presets mode of Replace progression drops the transport list's
  /// suggestions.
  private func observeDefaults() {
    defaultsObserver = NotificationCenter.default.addObserver(forName: UserDefaults.didChangeNotification,
                                                              object: defaults, queue: .main) { [weak self] _ in
      guard let self else { return }
      let stored = GuideDisplay(rawValue: self.defaults.string(forKey: GuideDisplay.storageKey))
      if stored != self.guideDisplay { self.guideDisplay = stored }
      let sevenths = self.defaults.bool(forKey: GenerateSevenths.storageKey)
      if sevenths != self.generateSevenths { self.generateSevenths = sevenths }
      // Replace progression chosen in another editor (it does not pass through this list's picker): the transport
      // list's suggestions go; a section list's stay (presets that follow D19, R5-4).
      if self.defaults.string(forKey: PresetLoadMode.storageKey) == PresetLoadMode.replace.rawValue,
         let transport = self.transportPresets {
        self.invalidateSuggestions(opening: transport.serial)
      }
    }
  }

  /// Publishes `states` only when it changed, so an unchanged fit redraws nothing.
  private func publishRolls(_ states: RollViewStates) {
    if states != rolls.states { rolls.states = states }
  }

  // MARK: - Piano roll input (plan Task 18: RollInputView → the gesture machine → one effects seam)

  /// Track `trackId`'s grid view point (the input view's coordinates, top-left origin) in content coordinates, at
  /// the track's current zoom and scroll.
  func rollContentPoint(trackId: Int, viewPoint: CGPoint) -> CGPoint {
    rolls.states.contentPoint(viewPoint: viewPoint, trackId: trackId, ticksPerBeat: rollTiming?.ticksPerBeat ?? 960)
  }

  /// The cursor over track `trackId`'s grid view point (`RollCursor`: resize over a note's edge in Notes mode).
  func rollCursor(trackId: Int, viewPoint: CGPoint) -> RollCursor {
    guard let snapshot, let timing = rollTiming else { return .arrow }
    return rolls.states.cursor(atView: viewPoint, trackId: trackId, snapshot: snapshot, timing: timing)
  }

  /// One pointer event of track `trackId`'s roll (`RollInputView`, location already in content coordinates): runs
  /// the gesture machine with the current snapshot and the track's view state (`RollViewStates.handle`), stores the
  /// next edit state through the roll store (so the drag preview, hidden notes, rubber band and insert marker draw)
  /// and hands the effects to `performRollEffects`, the one place they go.
  @MainActor func handleRollPointer(_ event: RollPointerEvent, trackId: Int) {
    guard let snapshot, let timing = rollTiming else { return }
    // Design D15 "Keyboard": the roll's mouse-down targets its notes.
    if event.phase == .down, keyTarget != .notes(trackId: trackId) { keyTarget = .notes(trackId: trackId) }
    // A press here ends a key's or a cell's held preview (and another track's roll hold) before the machine runs, so
    // a press that starts no preview of its own never leaves one sounding (`PreviewBook.rollPressed`).
    action {
      if event.phase == .down { route(previews.rollPressed(trackId: trackId)) }
      var states = rolls.states
      let effects = states.handle(event, trackId: trackId, snapshot: snapshot, timing: timing)
      publishRolls(states)
      performRollEffects(effects, trackId: trackId)
    }
  }

  /// Cancels track `trackId`'s gesture: the open lane left it, or the preview book ended its hold (`.cancelRoll`:
  /// another owner took the held preview, the keep-alive found no button down, the editor closed, panic; the book has
  /// already stopped that hold, so the stop handed back sends nothing). Its drag preview drops and a held preview's
  /// stop goes through `performRollEffects`, the one place that stops it. Nothing when it is idle.
  @MainActor func cancelRollGesture(trackId: Int) {
    var states = rolls.states
    let effects = states.cancelGesture(trackId: trackId)
    publishRolls(states)
    performRollEffects(effects, trackId: trackId)
  }

  /// THE seam every effect of the roll's gesture machine goes through (`RollEffect`: from `handleRollPointer`, a
  /// cancel and a snapshot's revision cancel), and the only one (tracks design D15 "Commit" and "Preview"): `send`
  /// effects go out as `send(command:)` (each content command carries its `baseRevision`); `previewStart` holds the
  /// note's pitch through the existing preview path (`kMsgTagPreview`, one pitch, paired Start and Stop, keep-alive)
  /// after ending any other owner's hold; `previewStop` stops this track's hold, never a second time;
  /// `previewOneShot` sounds for `PreviewBook.oneShotSeconds` under its own id. Every decision is `PreviewBook.perform`'s;
  /// this only routes its outputs.
  ///
  /// The plug-in answers a command inline, inside `send` (the next snapshot is applied before `send` returns), so a
  /// selection echo or a commit's new revision reaches the roll here, after the effects' state was published.
  ///
  /// `rollEffectsObserver` (nil in production) sees every call first, so a test or the harness can check what reaches
  /// the seam. While this instance follows another ChordLab no roll preview starts (`LinkGate.allowsHold`, passed to
  /// `PreviewBook.perform`); the stop of a hold begun before still goes out.
  @MainActor func performRollEffects(_ effects: [RollEffect], trackId: Int) {
    rollEffectsObserver?(effects, trackId)
    route(previews.perform(effects, trackId: trackId,
                           startsAllowed: LinkGate.allowsHold(following: LinkKeys.isFollowing(linkState))))
  }

  /// The toolbar's nudge ◀ ▶ ▲ ▼ for track `trackId` (`RollNudge.command`): one `updateNotes` of the selected notes
  /// by one grid step or semitone with the snapshot's revision (one undo step); nothing without a selection on that
  /// track or when the clamp leaves nothing to move (the button is disabled then).
  @MainActor func nudgeRoll(trackId: Int, _ direction: ArrowDirection) {
    guard let snapshot, let timing = rollTiming,
          let command = RollNudge.command(direction, trackId: trackId, snapshot: snapshot, timing: timing,
                                          grid: rolls.states[trackId].grid) else { return }
    send(command: command.json)
  }

  /// The toolbar's Generate menu (`GenerateOptions`): the chosen entry's one command for its track, `generateBass`
  /// or `generateLead` (its pattern, the chord ids it was offered for or none for every chord, its take as
  /// `variation`, and `"sevenths": true` when the entry was drawn with Add sevenths on): one undo step, no
  /// confirmation. Nothing when the menu current now no longer offers the entry
  /// (`GenerateOptions.command(for:in:refused:sevenths:lineage:)`, rebuilt from the snapshot (the track's role,
  /// record, takes and recent takes), the track's refused takes, `generateSevenths` and the document lineage
  /// `clipboardToken` current now): the menu was drawn for another selection, set of chords (an every-chord entry),
  /// tick, take of the entry's pattern or switch, for a role that no longer offers the entry's family (a Lead track
  /// made Bass; Lead to Other keeps the lead entries), or for the document a state load has since replaced. "Back to"
  /// (generate takes design K14) sends the take before the record's, wrapping from the first to the last, and is
  /// dropped once the record's pattern, take or count changed; a Recent takes item (K15) sends its listed take and is
  /// dropped once it left the list or its tick changed, not when it merely moved to another row; both send their own
  /// take whatever was refused. A refusal ("Add chords first", the track limits) comes back as any refused command
  /// does (`applyError`, `lastError`).
  ///
  /// The engine answers inline, inside the send (its new snapshot, carrying the track's new record, takes and recent
  /// takes (K16), or an error); what happened is `GenerateOutcome`'s reading of the error serial, the snapshot
  /// serial, the snapshot's content revision and the lineage around the send. A refusal of a pattern entry by the
  /// same document remembers the take the entry sent as the pattern's refused take
  /// (`GenerateOutcome.refusedTake(for:)`, generate takes plan clarification 4); a refused "again", "Back to" or
  /// Recent takes item remembers nothing; an applied generate, these three included, forgets the pattern's refused
  /// take (`GenerateOutcome.forgetsRefusedTake`); an accepted generate that changed nothing (the revision did not
  /// move, clarification 8) neither remembers nor forgets. Only an applied generate reveals what was written: the
  /// track's active notes in the entry's chords (every chord's for a whole-progression entry; for Fill, the chords
  /// that had no note of the track before the send, `GenerateOptions.revealAnchors(for:before:)`, so only the new
  /// notes), from the snapshot current now (`RollViewState.reveal`); nothing scrolls when those chords hold no active
  /// note. A Fill entry (fill the empty chords design F5) sends `"fill": true` and no scope; a refused one remembers
  /// no take.
  @MainActor func generate(_ entry: GenerateEntry) {
    let trackId = entry.trackId
    guard let snapshot,
          let command = GenerateOptions.command(for: entry, in: snapshot, refused: rolls.states[trackId].refusedTakes,
                                                sevenths: generateSevenths, lineage: clipboardToken) else { return }
    let anchors = GenerateOptions.revealAnchors(for: entry, before: snapshot)
    let outcome = self.outcome { send(command: command) }
    if let take = outcome.refusedTake(for: entry) {
      editRoll(trackId: trackId) { state, _, _ in state.refusedTakes[entry.pattern] = take }
    } else if outcome.forgetsRefusedTake, rolls.states[trackId].refusedTakes[entry.pattern] != nil {
      editRoll(trackId: trackId) { state, _, _ in state.refusedTakes[entry.pattern] = nil }
    }
    guard outcome.reveals, let written = self.snapshot?.track(id: trackId),
          let span = RollNoteSpan(notes: written.notes, anchors: anchors) else { return }
    editRoll(trackId: trackId) { $0.reveal(span, viewport: $1, timing: $2) }
  }

  /// What happened to the command `send` sends (`GenerateOutcome`): the error serial, the snapshot serial, the
  /// snapshot's content revision and the lineage read before and after it. The engine answers inline, inside the send.
  @MainActor private func outcome(of send: () -> Void) -> GenerateOutcome {
    let errors = errorSerial
    let snapshots = snapshotSerial
    let revision = snapshot?.revision
    let lineage = clipboardToken
    send()
    return GenerateOutcome(errorsBefore: errors, errorsAfter: errorSerial, snapshotsBefore: snapshots,
                           snapshotsAfter: snapshotSerial, revisionBefore: revision,
                           revisionAfter: snapshot?.revision, lineageBefore: lineage, lineageAfter: clipboardToken)
  }

  /// Sends a voicing command (`VoicingActions`: a note moved, an inversion or octave step, Auto) and, when it was
  /// applied, plays event `eventId`'s chord once (move a note design M12): a hold on the chords lane with the notes and
  /// velocity of the snapshot that answered it, released after `VoicingRows.hearSeconds`, as `hearAlternativeRow` does.
  /// The engine answers inline, inside the send; what happened is read as `generate` reads its own (`GenerateOutcome`),
  /// so a command that changed nothing, was refused or met another document sounds nothing
  /// (`VoicingRows.heard`). While this instance follows another ChordLab the command does not leave (`LinkGate`) and no
  /// hold starts. A newer hold ends this one; its late end then does nothing.
  @MainActor func sendVoicing(_ command: [String: Any], eventId: Int) {
    let outcome = self.outcome { send(command: command) }
    guard LinkGate.allowsHold(following: LinkKeys.isFollowing(linkState)),
          let heard = VoicingRows.heard(after: outcome, eventId: eventId, in: snapshot) else { return }
    let held = previews.hold(.cell("voicing-\(eventId)"), pitches: heard.pitches, velocity: heard.velocity)
    route(held.outputs)
    DispatchQueue.main.asyncAfter(deadline: .now() + VoicingRows.hearSeconds) { [weak self] in
      MainActor.assumeIsolated {
        guard let self else { return }
        self.route(self.previews.endHold(id: held.id))
      }
    }
  }

  /// Whether the pasteboard holds ChordLab notes (the roll menu's Paste here is disabled otherwise).
  @MainActor var canPasteNotes: Bool {
    NoteClipboard.paste(from: pasteboard) != nil
  }

  /// The roll's context menu for a right-click or ⌃-click at content `point` of track `trackId` (`RollContextMenu`):
  /// targets that track's notes (like the roll's mouse-down), sends the right-clicked note's selection when it was
  /// not selected (clearing the insert marker, as a note press does: `RollContextMenu.editState(afterOpening:)`), and
  /// returns the model the view turns into an `NSMenu`; nil for a track the snapshot lacks. Fit chords… is enabled
  /// when Fit can open on that track, the open one (`FitModel.isAvailable`, fit design F1).
  @MainActor func rollContextMenu(trackId: Int, at point: CGPoint) -> RollContextMenu? {
    guard let snapshot, let timing = rollTiming else { return nil }
    let view = rolls.states[trackId]
    guard let menu = RollContextMenu.make(at: point, trackId: trackId, snapshot: snapshot, timing: timing,
                                          geometry: view.geometry(ticksPerBeat: timing.ticksPerBeat), grid: view.grid,
                                          notesOnPasteboard: canPasteNotes,
                                          fitAvailable: FitModel.isAvailable(track: snapshot.track(id: trackId)))
    else { return nil }
    if keyTarget != .notes(trackId: trackId) { keyTarget = .notes(trackId: trackId) }
    editRoll(trackId: trackId) { state, _, _ in state.editState = menu.editState(afterOpening: state.editState) }
    if let select = menu.select { send(command: select.json) }
    return menu
  }

  /// A roll context-menu item chosen: what it sends against the snapshot current now (`RollContextMenu.commands`);
  /// Fit chords… opens Fit on the menu's track, exactly as the toolbar's Fit button does (`openFit`, fit design F1).
  @MainActor func performRollMenu(_ item: RollContextMenu.Item, _ menu: RollContextMenu) {
    if item == .fitChords {
      openFit(trackId: menu.trackId)
      return
    }
    guard let snapshot, let timing = rollTiming else { return }
    action {
      for command in menu.commands(for: item, snapshot: snapshot, timing: timing, pasteboard: pasteboard) {
        send(command: command.json)
      }
    }
  }

  /// Sees every call of `performRollEffects` (the effects, in order, and the track); nil in production. Tests and the
  /// harness set it; it never sends anything itself.
  var rollEffectsObserver: (@MainActor ([RollEffect], Int) -> Void)?

  /// A snapshot arrived: every track's stored gesture checks its revision (`RollViewStates.snapshotChanged`: a
  /// different revision cancels, a selection echo does not), the open roll's and every parked one's.
  @MainActor private func cancelStaleRollGestures(revision: UInt64) {
    var states = rolls.states
    let cancelled = states.snapshotChanged(revision: revision)
    publishRolls(states)
    for (trackId, effects) in cancelled { performRollEffects(effects, trackId: trackId) }
  }

  /// After a snapshot: drops removed tracks' roll states and fits the open track's to the new content.
  private func updateRolls(for snapshot: Snapshot) {
    var openTrackId: Int?
    if case .track(let id) = openLane { openTrackId = id }
    var states = rolls.states
    states.snapshotApplied(tracks: snapshot.tracks ?? [], timing: rollTiming ?? RollTiming(snapshot: snapshot),
                           openTrackId: openTrackId)
    publishRolls(states)
  }

  // MARK: - Fit chords (fit design F1, F10, F11, F12)

  /// Whether this editor wants a fit list (fit design F10, F12): set before `openFit` asks the engine, cleared by
  /// `closeFit` and whenever a snapshot arrives without a list. The popover shows while it is true and the snapshot
  /// carries a list.
  @Published private(set) var fitWanted = false
  /// The press on a fit row that is held (fit design F11), nil when none: kept by `pressFitRow`, taken by
  /// `releaseFitRow` for its own token only, and forgotten when the list goes away (`endFitPress`) or its preview
  /// stops for another reason (`syncHold`), so its release then does nothing. Its token is its hold's id in the
  /// preview book; the row's mouse view keeps the same token on its side.
  private var fitPress: FitPress?
  /// Whether the clear of a list nobody asked for is queued for the next main-queue turn (F12), so a burst of
  /// snapshots queues one.
  private var fitClearQueued = false
  /// Whether `applySnapshot` is running: nothing is sent from inside the snapshot handler (the plug-in would answer
  /// inline, re-entering it), so `closeFit` leaves the clear to the stale check at the handler's end (F12).
  private var applyingSnapshot = false

  /// Asks the engine to open the fit list of `trackId` (F1) and scrolls the roll to the target chord.
  ///
  /// The plug-in answers inside the send, so `fitWanted` is set first: the snapshot handler must see the answering
  /// list as wanted, not as stale (the critique's finding 1). A current snapshot without a list afterwards (no chord
  /// has notes, or the command was refused) makes it unwanted again. Nothing while this instance follows another
  /// ChordLab (a follower has no roll; `LinkGate` would drop the command).
  @MainActor func openFit(trackId: Int) {
    guard !LinkKeys.isFollowing(linkState) else { return }
    action {
      fitWanted = true
      send(command: FitCommands.setFitTarget(trackId: trackId))
      guard let fit = snapshot?.fit else {
        fitWanted = false
        return
      }
      revealFitTarget(fit)
    }
  }

  /// Moves the target `delta` chords along `targets` (F1) and scrolls the roll to it. Nothing while no list is wanted
  /// or shown, or past either end (`FitModel.step`).
  @MainActor func stepFit(by delta: Int) {
    guard fitWanted, let fit = snapshot?.fit, let eventId = FitModel.step(fit, by: delta) else { return }
    action {
      send(command: FitCommands.setFitTarget(trackId: fit.trackId, eventId: eventId))
      if let moved = snapshot?.fit { revealFitTarget(moved) }
    }
  }

  /// Hides the popover, ends a held row and clears the engine's target (F10, F12): the clearing form goes out when
  /// the snapshot carries a list (it passes `LinkGate` while following). Called when the open lane changes (a change
  /// of track tab, or the roll closing when its track goes) and when this editor becomes a follower
  /// (`applyLinkState`). Inside the snapshot handler it sends nothing: the handler's stale check queues the clear.
  @MainActor func closeFit() {
    if fitWanted { fitWanted = false }
    endFitPress()
    guard snapshot?.fit != nil, !applyingSnapshot else { return }
    send(command: FitCommands.setFitTarget(trackId: nil))
  }

  /// Starts a press on the row `drawn`, drawn for the list `rendered` (F11): sounds its voicing on the chords lane,
  /// remembers the press and returns its token; nil when it started nothing.
  ///
  /// A press starts only on the list it was drawn for (`FitModel.pressStarts`, fit design F11): the list is wanted,
  /// the snapshot's list has `rendered`'s track and target, the lineage is unchanged and the list still holds the row.
  /// An AppKit row view can hold an earlier render's callback for a moment after a step changed the list inline;
  /// its press starts nothing, so it can never stamp an old row with the new target. The row sounded and recorded is
  /// the current list's row with that id. The press (`FitModel.press`) carries the list it was made on (track, target,
  /// row, lineage), so a release that arrives after the list moved on replaces nothing (the critique's finding 7),
  /// and its token: the id of the preview hold it started, unique per press, which the row's mouse view hands back
  /// with its release so a late release of an earlier press never ends or commits this one. Its preview is a `.cell`
  /// hold under the press's preview id, as a palette cell's (one held preview, keep-alive, ended by any other press
  /// or by panic), with `pressCell`'s guard: nothing while this instance follows another ChordLab. Never through
  /// `pressCell` or `releaseCell`: a release there records a chord when Record is on.
  @MainActor @discardableResult func pressFitRow(_ drawn: FitRowJSON, rendered: FitRenderedList) -> Int? {
    guard LinkGate.allowsHold(following: LinkKeys.isFollowing(linkState)),
          FitModel.pressStarts(rowId: drawn.id, rendered: rendered, on: snapshot?.fit, lineage: clipboardToken,
                               wanted: fitWanted),
          let fit = snapshot?.fit, let row = fit.rows.first(where: { $0.id == drawn.id }) else { return nil }
    let pitches = Array(row.voicing.filter { (0...127).contains($0) }.prefix(8))
    let held = previews.hold(.cell(FitModel.previewId(row: row, in: fit)), pitches: pitches, velocity: 100)
    route(held.outputs)
    fitPress = FitModel.press(row: row, in: fit, lineage: clipboardToken, token: held.id)
    return held.id
  }

  /// Ends the press whose token is `token`, exactly once; a click (`FitModel.outcome`) replaces the target's chord.
  ///
  /// Nothing unless `token` is the held press's (fit design F11): a release or cancel reported for an earlier press
  /// (its button-up missed, another row pressed since) ends nothing and commits nothing. Nothing either when no press
  /// is held (never pressed, already released, or ended by the list going away or another hold). Otherwise the press
  /// is taken, so a second release does nothing; its preview stops as `releaseCell` stops a hold, without Record;
  /// and only `.replace` (a button-up sooner than `FitModel.clickSeconds`, on the list the press was made on, for a
  /// row that is not the current chord) sends `replaceChord` of the press's target with the root and type of the row
  /// the press names, looked up in the current list.
  @MainActor func releaseFitRow(_ release: PressRelease, token: Int) {
    guard let press = fitPress, press.token == token else { return }
    fitPress = nil
    action {
      route(previews.endHold(id: press.token))
      guard FitModel.outcome(of: release, press: press, fit: snapshot?.fit, lineage: clipboardToken) == .replace,
            let row = snapshot?.fit?.rows.first(where: { $0.id == press.rowId }) else { return }
      send(command: FitCommands.replaceChord(id: press.eventId, root: row.root, type: row.type))
    }
  }

  /// Ends the held fit row, if any, with its preview's stop (the list went away: F10, F11): the hold of its token only.
  @MainActor private func endFitPress() {
    guard let press = fitPress else { return }
    fitPress = nil
    route(previews.endHold(id: press.token))
  }

  /// Scrolls the roll of `fit`'s track sideways to its target chord's start tick (F10), keeping the rows: the tick
  /// `FitModel.title` reads (`FitModel.startTick`: the chord's playback boundary, else its start beat), revealed
  /// through `editRoll` like Generate's reveal (`RollViewState.revealTick`; a target may hold no note of its own, so
  /// Generate's note reveal does not fit: the critique's finding 10). Nothing for a target the strip lacks.
  @MainActor private func revealFitTarget(_ fit: FitJSON) {
    guard let snapshot, let event = snapshot.events.first(where: { $0.id == fit.eventId }) else { return }
    let tick = FitModel.startTick(of: event, ticksPerBeat: snapshot.ticksPerBeatOrDefault)
    editRoll(trackId: fit.trackId) { $0.revealTick(tick, viewport: $1, timing: $2) }
  }

  /// After a snapshot is applied, last in the handler (F12): a snapshot without a list makes it unwanted and ends a
  /// held row; a list nobody wants (`FitModel.isStale`: a reopened window, a lane change inside this snapshot) queues
  /// one clear for the next main-queue turn. Sends nothing itself.
  @MainActor private func updateFit(for snapshot: Snapshot) {
    if snapshot.fit == nil {
      if fitWanted { fitWanted = false }
      endFitPress()
    }
    if FitModel.isStale(snapshotHasFit: snapshot.fit != nil, wanted: fitWanted) { queueFitClear() }
  }

  /// Queues the clear of a stale list for the next main-queue turn, once. When it runs it asks `FitModel.isStale`
  /// again against the state then: a Fit opened in between (wanted again), a close that already cleared, or a
  /// snapshot without a list sends nothing, so it never undoes a Fit the user opened meanwhile. It goes out under
  /// the lineage current then: it is about the document showing then.
  @MainActor private func queueFitClear() {
    guard !fitClearQueued else { return }
    fitClearQueued = true
    DispatchQueue.main.async { [weak self] in
      guard let self else { return }
      self.fitClearQueued = false
      guard FitModel.isStale(snapshotHasFit: self.snapshot?.fit != nil, wanted: self.fitWanted) else { return }
      self.send(command: FitCommands.setFitTarget(trackId: nil))
    }
  }

  // MARK: - Try another chord (try another chord D14–D18)

  /// The one opening of the block's alternatives list (`AlternativesOpening`): stored before its request goes, holding
  /// its frozen answer once the inline reply was accepted, presented one main-queue turn later. The presenter's popover
  /// binds it (`alternativesPresentation`); nil when no list is open or about to open.
  @Published private(set) var alternatives: AlternativesOpening?
  /// The openings' own serial counter, so a deferred presentation or a dismissal of an older opening never touches a
  /// newer one (D15).
  private var alternativesSerial = 0
  /// The last request number used (`AlternativesModel.nextRequest`: 1 ... Int32.max, wrapping to 1), separate from the
  /// serials; the render harness sets it near the top to see the wrap.
  var lastAlternativesRequest = 0
  /// The held press on a row of the open list (D18): its hold's token, the opening and row it was made on, the chord
  /// the block held at its down. `syncHold` forgets it once that hold ends any other way.
  private var alternativesPress: AlternativesPress?
  /// Counts the snapshots that showed the open list's block holding another chord than the snapshot before (review
  /// round 1, findings 2 and 3): an accessibility Use carries the count it was built at, so a retained Use does nothing
  /// once the chord has changed, even back again.
  private(set) var alternativesChordEpoch = 0
  /// The open list's block's chord in the latest snapshot, for `alternativesChordEpoch`.
  private var alternativesSeenChord: AlternativeChord?
  /// What a hint's opening was asked for, until it is presented or ends (keep a note plan D23), never after: an edit then
  /// takes the line away and leaves the list open (keep a note design K12).
  private var hintOpening: (serial: Int, target: HintTarget)?
  /// The block the strip must bring into view for a hint's opening (`SequenceBarView`), until the opening is presented
  /// or ends; nil for the block menu's, whose block was just clicked.
  @Published private(set) var alternativesScroll: AlternativesScroll?
  /// Where the strip's blocks are now, written by `SequenceBarView` and read once, when a hint's opening is presented
  /// (`presentHint`). Not published: scrolling redraws nothing.
  let stripFrames = StripFrames()
  /// How long a hint's opening waits before its one look (`presentHint`): the turn SwiftUI needs to scroll the block
  /// into view and lay it out. The render harness sets it long and makes the look itself.
  var hintPresentationDelay: TimeInterval = 0.1

  /// The block menu's item for any block (D14, T1): disabled with "(select one chord)" while more than one chord is
  /// selected, the clicked block inside the selection or not.
  var alternativesMenuItem: (title: String, enabled: Bool) {
    AlternativesModel.menuItem(selection: snapshot?.selection ?? [])
  }

  /// What block `eventId`'s menu captures while it is built (D15): nil when the item is disabled, while following, or
  /// for a block the snapshot lacks.
  func alternativesTarget(eventId: Int) -> AlternativesTarget? {
    AlternativesModel.target(eventId: eventId, snapshot: snapshot, lineage: clipboardToken,
                             following: LinkKeys.isFollowing(linkState))
  }

  /// Whether `target` still holds now (`AlternativesModel.isCurrent`).
  private func isCurrent(_ target: AlternativesTarget) -> Bool {
    AlternativesModel.isCurrent(target, snapshot: snapshot, lineage: clipboardToken,
                                following: LinkKeys.isFollowing(linkState))
  }

  /// The menu item's action (D14, D15): with the target still current, the keys act on the chords, the block is
  /// selected alone if it is not already the sole selection (its inline snapshot ends an older opening on another
  /// block), and, the target and the sole selection checked again, any held press and older opening end, the new
  /// opening is stored, and one request goes under the target's lineage (`startAlternatives`). A send that fails, or
  /// returns without an accepted answer (silence, stale, a missing event, a mismatch), ends the opening; an accepted one
  /// is presented on the next main-queue turn, after the menu has closed.
  @MainActor func openAlternatives(_ target: AlternativesTarget) {
    // The item may have been built while one chord was selected (review round 1, finding 5): the rule holds now.
    guard alternativesMenuItem.enabled, isCurrent(target) else { return }
    targetChords()
    if !AlternativesModel.isSoleSelection(target.eventId, in: snapshot) {
      action(lineage: target.clipboardToken) {
        select(StripSelection(ids: [target.eventId], anchor: target.eventId))
      }
    }
    guard isCurrent(target), AlternativesModel.isSoleSelection(target.eventId, in: snapshot) else { return }
    startAlternatives(target, hint: nil)
  }

  /// Whether `target` still holds now (`KeepHint.isCurrent`).
  private func isCurrent(_ target: HintTarget) -> Bool {
    KeepHint.isCurrent(target, snapshot: snapshot, lineage: clipboardToken, following: LinkKeys.isFollowing(linkState))
  }

  /// A click on a swap hint, in the section menu or on the standing line (keep a note design K11, K13; plan D23): Try
  /// another chord on the chord the hint would change, which is selected alone first if it is not, whatever else was
  /// selected. The hint as drawn (`target`) is compared with the live one four times, since the document can change
  /// inside each send and before the list shows: here at the click, after the selection came back, after the accepted
  /// answer (`startAlternatives`) and in the turn that presents (`presentHint`). Any difference opens nothing and says
  /// nothing.
  @MainActor func openHint(_ target: HintTarget) {
    guard isCurrent(target), let snapshot, case .swap(let swap)? = KeepHint.value(target.hint) else { return }
    let aim = AlternativesTarget(eventId: swap.eventId,
                                 chord: AlternativeChord(root: swap.from.root, type: swap.from.type),
                                 projectKey: snapshot.projectKey, clipboardToken: target.clipboardToken,
                                 progressionOctave: ProgressionOctaveMenu.value(in: snapshot))
    targetChords()
    if !AlternativesModel.isSoleSelection(aim.eventId, in: snapshot) {
      action(lineage: aim.clipboardToken) {
        select(StripSelection(ids: [aim.eventId], anchor: aim.eventId))
      }
    }
    guard isCurrent(target), isCurrent(aim), AlternativesModel.isSoleSelection(aim.eventId, in: self.snapshot) else {
      return
    }
    startAlternatives(aim, hint: target)
  }

  /// The second half of every opening (D15; split off for keep a note plan D23): any held press and older opening end,
  /// the new opening on `target` is stored and its one request goes under the target's lineage. A send that fails, or
  /// returns without an accepted answer, ends it. The block menu's opening (`hint` nil) is presented on the next
  /// main-queue turn. A hint's is compared with the hint again, since a snapshot can come back inside the send too; then
  /// its block is scrolled into view and it is presented `hintPresentationDelay` later, after one look (`presentHint`).
  @MainActor private func startAlternatives(_ target: AlternativesTarget, hint: HintTarget?) {
    if let older = alternatives { endAlternatives(older.serial) }
    endAlternativesPress()
    alternativesSerial += 1
    let serial = alternativesSerial
    lastAlternativesRequest = AlternativesModel.nextRequest(after: lastAlternativesRequest)
    let request = lastAlternativesRequest
    alternatives = AlternativesOpening(serial: serial, target: target, request: request, answer: nil)
    alternativesSeenChord = target.chord
    let sent = sendQuiet(AlternativesModel.requestFields(request: request, eventId: target.eventId),
                         tag: kMsgTagChordAlternatives, lineage: target.clipboardToken)
    guard sent, let opening = alternatives, opening.serial == serial, opening.answer != nil else {
      endAlternatives(serial)
      return
    }
    guard let hint else {
      DispatchQueue.main.async { [weak self] in
        MainActor.assumeIsolated { self?.presentAlternatives(serial: serial) }
      }
      return
    }
    guard isCurrent(hint) else {
      endAlternatives(serial)
      return
    }
    hintOpening = (serial, hint)
    alternativesScroll = AlternativesScroll(serial: serial, eventId: target.eventId)
    DispatchQueue.main.asyncAfter(deadline: .now() + hintPresentationDelay) { [weak self] in
      MainActor.assumeIsolated { self?.presentHint(serial: serial) }
    }
  }

  /// The one look before a hint's opening `serial` is presented (keep a note plan D23), all in the turn that presents:
  /// the opening is still the hint's and not shown, the hint still stands as it was clicked, and the block shows in the
  /// strip now (`StripFrames`). Then `presentAlternatives`, whose own checks stay. Any failure ends the opening without a
  /// word; the chord stays selected, and a second click tries again. A look for an opening that has ended finds another
  /// serial and does nothing.
  @MainActor func presentHint(serial: Int) {
    guard let opening = alternatives, opening.serial == serial, !opening.presented, let asked = hintOpening,
          asked.serial == serial else { return }
    guard isCurrent(asked.target), stripFrames.shows(eventId: opening.target.eventId) else {
      endAlternatives(serial)
      return
    }
    presentAlternatives(serial: serial)
    if alternatives?.serial == serial { endHintOpening(serial) }
  }

  /// Forgets what opening `serial` was asked for by a hint, and its scroll; nothing of another opening.
  @MainActor private func endHintOpening(_ serial: Int) {
    if hintOpening?.serial == serial { hintOpening = nil }
    if alternativesScroll?.serial == serial { alternativesScroll = nil }
  }

  /// The deferred presentation of opening `serial` (D15): nothing unless it is still the opening and not yet shown;
  /// a target no longer current, or a block no longer the sole selection, ends it instead.
  @MainActor private func presentAlternatives(serial: Int) {
    guard var opening = alternatives, opening.serial == serial, !opening.presented else { return }
    guard opening.answer != nil, isCurrent(opening.target),
          AlternativesModel.survives(opening, snapshot: snapshot, lineage: clipboardToken,
                                     following: LinkKeys.isFollowing(linkState)) else {
      endAlternatives(serial)
      return
    }
    opening.presented = true
    alternatives = opening
  }

  /// `kMsgTagAlternatives` payload (D16): only the pending request's reply counts; for it a normal answer for the
  /// target is frozen, anything else (stale, a missing event, malformed, another chord, key or document) ends the
  /// opening. Never reports an error and never touches `snapshot`.
  func applyChordAlternatives(json: Data) {
    MainActor.assumeIsolated {
      switch AlternativesModel.reply(json, to: alternatives, lineage: clipboardToken) {
      case .ignore:
        break
      case .end:
        if let opening = alternatives { endAlternatives(opening.serial) }
      case .freeze(let result):
        alternatives?.answer = result
        alternatives?.request = nil
      }
    }
  }

  /// Closes opening `serial` (a click outside, Escape, the presenter going away): only that opening, never a newer
  /// one (D15).
  @MainActor func dismissAlternatives(serial: Int) {
    if alternatives?.serial == serial { endAlternatives(serial) }
  }

  /// The editor closing (the view controller's teardown): the opening and its held press end.
  @MainActor func tearDownAlternatives() {
    if let opening = alternatives { endAlternatives(opening.serial) }
    endAlternativesPress()
  }

  /// The one cleanup of opening `serial` (D17): its held press ends with its preview's stop, then the opening goes, with
  /// what a hint asked it for (keep a note plan D23); nothing of a newer opening is touched.
  @MainActor private func endAlternatives(_ serial: Int) {
    if let press = alternativesPress, press.serial == serial { endAlternativesPress() }
    endHintOpening(serial)
    if alternatives?.serial == serial { alternatives = nil }
  }

  /// Ends the held row's press, if any, with its preview's stop: the hold of its token only.
  @MainActor private func endAlternativesPress() {
    guard let press = alternativesPress else { return }
    alternativesPress = nil
    route(previews.endHold(id: press.token))
  }

  /// After a snapshot (D17): the opening ends when its event is gone or no longer the sole selected chord, the
  /// project key is no longer the frozen one, the progression octave or the lineage changed, or this editor follows. A
  /// changed chord of the event only moves the current row.
  /// A held press loses its chord at the first snapshot that shows the block holding another (review round 1,
  /// finding 2), and the chord epoch counts the change.
  @MainActor private func updateAlternatives(for snapshot: Snapshot) {
    guard let opening = alternatives else { return }
    let now = AlternativesModel.chord(of: opening.target.eventId, in: snapshot)
    if now != alternativesSeenChord {
      alternativesSeenChord = now
      alternativesChordEpoch += 1
    }
    if var press = alternativesPress, press.serial == opening.serial {
      press.pressedOn = AlternativesModel.pressedChord(press.pressedOn, eventId: opening.target.eventId, after: snapshot)
      if press != alternativesPress { alternativesPress = press }
    }
    guard !AlternativesModel.survives(opening, snapshot: snapshot, lineage: clipboardToken,
                                      following: LinkKeys.isFollowing(linkState)) else { return }
    endAlternatives(opening.serial)
  }

  /// The opening shown now, nil before its presentation turn.
  var presentedAlternatives: AlternativesOpening? {
    alternatives?.presented == true ? alternatives : nil
  }

  /// The index of the row of `opening`'s list that is the chord now in its block (D17), nil when none is.
  func alternativesCurrentRow(_ opening: AlternativesOpening) -> Int? {
    guard let result = opening.answer else { return nil }
    return AlternativesModel.currentRow(in: result,
                                        chord: AlternativesModel.chord(of: opening.target.eventId, in: snapshot))
  }

  /// The list of `opening` as drawn (D19): its sections, the current row marked, and the keep line on the row the live
  /// hint names (keep a note design K12: read again on every draw, the frozen rows never); empty before its answer.
  func alternativesSections(_ opening: AlternativesOpening) -> [AlternativeSection] {
    guard let result = opening.answer else { return [] }
    return AlternativesModel.sections(result, current: alternativesCurrentRow(opening), snapshot: snapshot,
                                      following: LinkKeys.isFollowing(linkState))
  }

  /// The line drawn once above the rows of `opening`'s list while every chord of its section has a note (keep a note
  /// design K11), from the live snapshot; nil otherwise.
  func alternativesSharedLine(_ opening: AlternativesOpening) -> KeepHint? {
    AlternativesModel.sharedLine(eventId: opening.target.eventId, snapshot: snapshot,
                                 following: LinkKeys.isFollowing(linkState))
  }

  /// Starts a press on row `index` of opening `serial` (D18): sounds the row's voicing on the chords lane under the
  /// preview id "alt-<serial>-<index>", takes the block's chord as it is now, and returns the press's token (the id of
  /// its hold, which the row's mouse view hands back with its release); nil when it started nothing (following, not
  /// the opening, no answer, another document, an index out of range). Never through `pressCell` or `releaseCell`:
  /// Record must not record it. `requiredRevision` is the revision the row's keep line was drawn at
  /// (`AlternativeDisplayRow.keepsRevision`; nil for a row without one): its release swaps only at that revision (keep
  /// a note plan D26a). It has no default, so that no caller forgets it.
  @MainActor @discardableResult func pressAlternativeRow(index: Int, serial: Int, requiredRevision: UInt64?) -> Int? {
    guard LinkGate.allowsHold(following: LinkKeys.isFollowing(linkState)), let opening = alternatives,
          opening.serial == serial, let result = opening.answer, result.rows.indices.contains(index),
          clipboardToken == opening.target.clipboardToken else { return nil }
    let held = previews.hold(.cell(AlternativesModel.previewId(serial: serial, index: index)),
                             pitches: AlternativesModel.pitches(result.rows[index]), velocity: 100)
    route(held.outputs)
    alternativesPress = AlternativesPress(token: held.id, serial: serial, index: index,
                                          pressedOn: AlternativesModel.chord(of: opening.target.eventId, in: snapshot),
                                          requiredRevision: requiredRevision)
    return held.id
  }

  /// Ends the press whose token is `token`, exactly once (D18): its preview stops; a quick click
  /// (`PressRelease.isQuickClick`, Fit's rule) then sends `replaceChord` of the block with the row's chord under the
  /// target's lineage, only through `AlternativesModel.swapCommand`'s checks (the opening still the press's, the
  /// block still holding the chord taken at the press, the key and lineage unchanged, the row not current, the
  /// revision the press's when its row had a keep line). A release
  /// of an earlier press, or of one already ended, does nothing. The list stays open.
  @MainActor func releaseAlternativeRow(_ release: PressRelease, token: Int) {
    guard let press = alternativesPress, press.token == token else { return }
    alternativesPress = nil
    let lineage = alternatives?.target.clipboardToken ?? clipboardToken
    action(lineage: lineage) {
      route(previews.endHold(id: press.token))
      guard AlternativesModel.releaseSwaps(release),
            let command = AlternativesModel.swapCommand(index: press.index, serial: press.serial, opening: alternatives,
                                                        pressedOn: press.pressedOn, snapshot: snapshot,
                                                        lineage: clipboardToken,
                                                        requiredRevision: press.requiredRevision) else { return }
      send(command: command)
    }
  }

  /// How long the accessibility action Hear sounds a row (D19).
  static let alternativesHearSeconds: TimeInterval = 0.6

  /// The accessibility action Hear (D19): a short press through the same checks, ended after
  /// `alternativesHearSeconds` (or earlier by any other press, after which its late end does nothing). Never swaps.
  @MainActor func hearAlternativeRow(index: Int, serial: Int) {
    guard let token = pressAlternativeRow(index: index, serial: serial, requiredRevision: nil) else { return }
    DispatchQueue.main.asyncAfter(deadline: .now() + Self.alternativesHearSeconds) { [weak self] in
      MainActor.assumeIsolated { self?.releaseAlternativeRow(PressRelease(reason: .disappeared), token: token) }
    }
  }

  /// What an accessibility Use captures when it is built (review round 1, finding 3): the block's chord as drawn and
  /// the chord epoch then.
  var alternativesUseCapture: (chord: AlternativeChord?, epoch: Int) {
    (alternatives.flatMap { AlternativesModel.chord(of: $0.target.eventId, in: snapshot) }, alternativesChordEpoch)
  }

  /// The accessibility action Use (D19): the swap a quick click makes, through the same checks, with the chord drawn
  /// when the action was built (`drawnOn`, at chord epoch `epoch`): nothing once any snapshot since showed the block
  /// holding another chord (review round 1, finding 3, the press's rule), on the current row, while following, or at
  /// another revision than `requiredRevision`, the one its row's keep line was drawn at (as `pressAlternativeRow`'s).
  @MainActor func useAlternativeRow(index: Int, serial: Int, drawnOn: AlternativeChord?, epoch: Int,
                                    requiredRevision: UInt64?) {
    guard !LinkKeys.isFollowing(linkState), epoch == alternativesChordEpoch, let opening = alternatives else { return }
    action(lineage: opening.target.clipboardToken) {
      guard let command = AlternativesModel.swapCommand(index: index, serial: serial, opening: opening,
                                                        pressedOn: drawnOn, snapshot: snapshot,
                                                        lineage: clipboardToken,
                                                        requiredRevision: requiredRevision) else { return }
      send(command: command)
    }
  }

  /// Whether row `index` of `opening` offers Use (D19): it has an answer and the row is not the current chord.
  func alternativesOffersUse(index: Int, of opening: AlternativesOpening) -> Bool {
    guard let result = opening.answer, result.rows.indices.contains(index) else { return false }
    return index != alternativesCurrentRow(opening)
  }

  // MARK: - Project key (the Key pickers) and the transpose row

  /// Picking a tonic or a mode: sets the project key, spelled as the snapshot's table spells that pitch
  /// class in that mode, and brings the browsed key home, so the palette follows (the plug-in keeps a home
  /// browse home by itself, document.h; the `browseKey {home}` is for a palette browsing elsewhere). Any
  /// shown row closes.
  /// The hint (or the moved note) is decided now, from the snapshot before the change, and shown once the
  /// change's own snapshot arrives (`applySnapshot`: the first with the new tonic that is home, i.e. the
  /// `setKey` reply when the palette was home, else the `browseKey {home}` reply), never here: the plug-in
  /// answers each command inline, inside `send`, but this works as well when a reply comes later.
  @MainActor func changeProjectKey(pc: Int, mode: String) {
    guard let snapshot, let tonic = snapshot.tonics(for: mode)?[pc] else { return }
    let fromPc = KeyNames.pitchClass(of: snapshot.projectKey.tonic)
    let switchOn = snapshot.transposeWithKey ?? false
    let count = snapshot.events.count
    keyRow = nil
    pendingKeyChange = (fromPc: fromPc, toPc: pc,
                        showHint: KeyTransposeHint.shows(fromPc: fromPc, toPc: pc, transposeWithKey: switchOn,
                                                         eventCount: count, hintSeen: snapshot.keyHintSeen ?? false),
                        transposing: switchOn && fromPc != pc, count: count)
    action {   // one lineage: a stale setKey's answer must not let the browseKey through into the loaded document
      send(command: ["cmd": "setKey", "letter": tonic.letter, "alter": tonic.alter, "mode": mode])
      send(command: ["cmd": "browseKey", "home": true])
    }
  }

  // MARK: - What the plug-in heard (the Heard group, design D11–D13)

  /// The group's Use: makes the heard key the project key through the Key pickers' own entry
  /// (`changeProjectKey`), so the browse comes home and Transpose with key, its hint and the moved note
  /// behave exactly as after a pick. Nothing without a heard key.
  @MainActor func useHeardKey() {
    guard let key = HeardCommands.use(heard) else { return }
    changeProjectKey(pc: key.pc, mode: key.mode)
  }

  /// The group's Add: appends the heard chord as it was played (`appendChord` with its inversion, which the
  /// engine marks manual, D11), held or already released (D10; `HeardCommands.add`). Nothing without a chord.
  @MainActor func addHeardChord() {
    guard let append = HeardCommands.add(heard) else { return }
    send(command: append.command)
  }

  /// The group's ×: the listener forgets everything (`kMsgTagClearHeard`, no payload, D13); the plug-in
  /// answers with an inactive heard push, which hides the group.
  @MainActor func clearHeard() {
    sendCommand(kMsgTagClearHeard, Data())
  }

  // MARK: - Following another ChordLab's lane (per-track instruments plan section 5)

  /// The banner (`FollowOffer`) for the current link state, snapshot and document, nil when it does not show.
  var followOffer: FollowOffer? {
    FollowOffer.make(link: linkState, snapshot: snapshot, lineage: clipboardToken, dismissals: followDismissals)
  }

  /// A click on a picker entry, a banner button or the follower panel's switch: `kMsgTagLink` with the entry's
  /// follow stamped with the own lineage the entry was drawn under (`FollowOption.stampedCommand`), so an entry drawn
  /// before a state load is answered as stale rather than applied over the follow the load brought. The shell answers
  /// inside the send with a link state (and, for a stale own lineage, the current snapshot first), never an error for a
  /// refusal: `FollowAttempt` judges that answer. The sequence: `sent`, the send, `sendReturned`; `applyLinkState` and
  /// `applyError` report what arrives in between.
  @MainActor func follow(_ option: FollowOption) {
    followAttempt.sent(FollowRequest(option))
    syncFollowNotice()
    followSendToken = option.ownLineage
    send(option.stampedCommand, tag: kMsgTagLink)
    followSendToken = nil
    followAttempt.sendReturned()
    syncFollowNotice()
  }

  /// The panel's Stop following: `kMsgTagLink` `unfollow`, stamped with the own lineage, judged like a follow
  /// (`FollowAttempt.sentUnfollow`: a stale own lineage leaves the panel with the sentence that this ChordLab changed;
  /// an error inside the send is the request's, never a refused editor command's). It does not dismiss the banner: the
  /// editor that comes back offers it again at once, when its own conditions hold.
  @MainActor func unfollow() {
    let token = actionLineage.lineage(current: clipboardToken)
    followAttempt.sentUnfollow()
    syncFollowNotice()
    followSendToken = token
    send(CommandLineage.stamp(LinkCommands.unfollow(), token: token), tag: kMsgTagLink)
    followSendToken = nil
    followAttempt.sendReturned()
    syncFollowNotice()
  }

  /// The banner's Not now: it does not show again in this document, for the life of the process; its refusal sentence
  /// goes with it.
  @MainActor func dismissFollowBanner() {
    dismissFollowBanner(in: clipboardToken)
    followAttempt.dismiss()
    syncFollowNotice()
  }

  /// Records the dismissal in the shared store and redraws (the store is not observed).
  private func dismissFollowBanner(in lineage: String) {
    objectWillChange.send()
    followDismissals.dismiss(lineage)
  }

  /// Publishes `followAttempt.notice` when it changed.
  private func syncFollowNotice() {
    if followAttempt.notice != followNotice { followNotice = followAttempt.notice }
  }

  /// The transport row's Thru switch: the snapshot's `midiThru` (off when an older plug-in sends none; the
  /// switch is hidden then), set with `setMidiThru`. The answering snapshot is what flips it.
  @MainActor var thru: Binding<Bool> {
    Binding(get: { self.snapshot?.midiThru ?? false },
            set: { self.send(command: ["cmd": "setMidiThru", "on": $0]) })
  }

  /// The hint's Move once (`always` false) and Move and always transpose (`always` true): moves the chords
  /// from the hint's old tonic, provided the sequence is still the one the hint was shown for and the
  /// project key is still the one browsed (`KeyTransposeHint.stillValid`).
  @MainActor func moveChordsWithKey(always: Bool) {
    guard case .hint(let fromPc, let basis)? = keyRow else { return }
    guard let snapshot, KeyTransposeHint.stillValid(basis, in: snapshot) else {
      keyRow = nil
      return
    }
    keyRow = nil
    action {   // one lineage: fromPc is the old document's tonic
      if always { send(command: ["cmd": "setTransposeWithKey", "on": true]) }
      send(command: ["cmd": "transposeFromKey", "fromTonicPc": fromPc])
    }
  }

  /// The hint's Keep chords: closes it; the chords stay as they are.
  @MainActor func keepChords() {
    keyRow = nil
  }

  /// After a snapshot is decoded: resolves a pending key change by its own snapshot (the first whose
  /// project tonic is the new one and whose browsed key is the project key: the plug-in's `setKey` reply
  /// when the palette was home, else the `browseKey {home}` reply that follows, so a row is never published
  /// only to be dropped by the next snapshot), else drops a hint the snapshot no
  /// longer matches. The row belongs to the moment of the key change: any snapshot browsing another key
  /// closes it, the hint (`KeyTransposeHint.stillValid`) and the moved note alike, and the moved note also
  /// closes when the project tonic is no longer the one it names (⌘Z of the key change, after which the
  /// plug-in keeps the browse home: document.h).
  private func updateKeyRow(for snapshot: Snapshot) {
    if let pending = pendingKeyChange, KeyNames.pitchClass(of: snapshot.projectKey.tonic) == pending.toPc,
       KeyTransposeHint.isHome(snapshot) {
      pendingKeyChange = nil
      if pending.showHint {
        keyRow = .hint(fromPc: pending.fromPc, basis: KeyTransposeHint.basis(of: snapshot))
        // Once per project, even if closed at once. On a later main-queue turn: this runs inside a
        // command's reply (setKey, or the browseKey {home} after it), and the plug-in would answer
        // setKeyHintSeen inline, re-entering here.
        // The lineage of the snapshot that resolved the key change (its token always arrives first).
        let lineage = clipboardToken
        DispatchQueue.main.async { [weak self] in
          self?.send(command: ["cmd": "setKeyHintSeen", "on": true], lineage: lineage)
        }
      } else if pending.transposing && pending.count > 0 {
        showMovedNote(count: pending.count, tonic: KeyNames.tonicName(snapshot.projectKey.tonic))
      }
      return
    }
    switch keyRow {
    case .hint(_, let basis)? where !KeyTransposeHint.stillValid(basis, in: snapshot):
      keyRow = nil
    case .moved(_, let tonic)? where !KeyTransposeHint.isHome(snapshot)
      || KeyNames.tonicName(snapshot.projectKey.tonic) != tonic:
      keyRow = nil
    default:
      break
    }
  }

  /// Shows the moved note for `movedNoteDuration`; its timer clears that note only.
  private func showMovedNote(count: Int, tonic: String) {
    movedNoteSerial += 1
    let serial = movedNoteSerial
    let note = KeyRow.moved(count: count, tonic: tonic)
    keyRow = note
    DispatchQueue.main.asyncAfter(deadline: .now() + Self.movedNoteDuration) { [weak self] in
      guard let self, self.movedNoteSerial == serial, self.keyRow == note else { return }
      self.keyRow = nil
    }
  }

  /// JSON-encodes `fields` plus `"schema": 1` (`EditorMessage.data`) and sends it under `tag`; false (and an error
  /// shown) when it is not valid JSON. Every command and preview message goes through here, so this is the one place
  /// `LinkGate` is asked: while this instance follows another ChordLab's lane no editor command but the panel's own
  /// and no preview start leaves (false, nothing shown), whichever callback the editor left outstanding sends it.
  @MainActor @discardableResult private func send(_ fields: [String: Any], tag: Int) -> Bool {
    let following = LinkKeys.isFollowing(linkState)
    if tag == kMsgTagCommand, !LinkGate.allowsCommand(fields, following: following) { return false }
    if tag == kMsgTagPreview, !LinkGate.allowsPreview(fields, following: following) { return false }
    guard let data = EditorMessage.data(fields) else {
      reportError("message is not valid JSON: \(fields)")
      return false
    }
    sendCommand(tag, data)
    return true
  }

  /// The quiet sender of the suggestion query (presets that follow D19): `fields` with `"schema": 1`, stamped with
  /// `lineage` (`CommandLineage.stamp`), JSON-encoded and sent under `tag`; false when it is not valid JSON. Never
  /// reports an error (`send` does, and an error would read as a refused load to an armed load watch).
  @MainActor @discardableResult private func sendQuiet(_ fields: [String: Any], tag: Int, lineage: String) -> Bool {
    var message = fields
    message["schema"] = 1
    message = CommandLineage.stamp(message, token: lineage)
    guard let data = encodeSuggestionRequest(message) else { return false }
    sendCommand(tag, data)
    return true
  }

  /// Asks the plugin to push its current snapshot.
  @MainActor func requestSnapshot() {
    sendCommand(kMsgTagRequestSnapshot, Data())
  }

  /// Asks the plugin to write a clip (`kMsgTagExportClip`, tracks design D12): `request`'s lanes over the whole
  /// progression or its section, and returns what it came to (`ClipExportExchange`): the shell answers inline inside
  /// the send (`OnMessage` runs synchronously on the main thread), so the outcome is `.ready` with the new file or
  /// `.failed` after a `kMsgTagError`, and `.pending` only if no answer arrived. `exportPath` is cleared first and holds
  /// the file once it arrives. The legacy `kMsgTagExport` / `kMsgTagExportSection` messages stay in the shell (D12) but
  /// the UI no longer sends them: the chords lane through this path is byte-identical to them.
  @MainActor @discardableResult func requestExportClip(_ request: ClipExportRequest) -> ExportOutcome {
    exportDrag(request).outcome
  }

  /// The body of every drag-out's `.onDrag` (the lane grips, All, the bottom drag-out, the section handles): the
  /// request `grip` makes against the current snapshot and open lane (`ClipExport.request`), its outcome and the item
  /// provider for the file this request produced (`ClipExportExchange.drag`). With nothing to export nothing is sent;
  /// on a failure or with no answer the provider is empty. The round trip and its decisions are Core's, tested there
  /// (ClipExportExchangeTests); this only wires the sender.
  @MainActor func dragExport(_ grip: ExportGrip) -> ExportDrag {
    exportDrag(ClipExport.request(for: grip, in: snapshot, open: openLane))
  }

  @MainActor private func exportDrag(_ request: ClipExportRequest?) -> ExportDrag {
    exports.drag(request) { request in
      exportPath = nil
      // The export reads the document: it carries the lineage too, and the shell writes nothing for a stale one (it
      // answers with the current snapshot and then an error, which fails this exchange: no file is offered).
      return send(CommandLineage.stamp(request.fields, token: actionLineage.lineage(current: clipboardToken)),
                  tag: kMsgTagExportClip)
    }
  }

  // MARK: - Messages from the plugin

  /// Counts the snapshots applied, so an action can tell whether its command was answered with one (`generate`).
  private var snapshotSerial = 0
  /// `snapshotSerial`, read-only, for the render harness (a suggestion reply must leave it alone).
  var appliedSnapshotCount: Int { snapshotSerial }

  /// `kMsgTagSnapshot` payload. Nothing here sends a command (`applyingSnapshot`): the plug-in would answer it inline,
  /// inside this handler.
  func applySnapshot(json: Data) {
    let wasApplying = applyingSnapshot
    applyingSnapshot = true
    defer { applyingSnapshot = wasApplying }
    do {
      let decoded = try JSONDecoder().decode(Snapshot.self, from: json)
      snapshotSerial += 1
      snapshot = decoded
      lastError = nil
      // Snapshots are applied on the main thread (the controller's message handler, the harness).
      MainActor.assumeIsolated { cancelStaleRollGestures(revision: decoded.revision ?? 0) }
      let target = keyTarget.resolved(in: decoded.tracks)
      if target != keyTarget { keyTarget = target }
      updateOpenLane(for: decoded)
      updateRolls(for: decoded)
      updateKeyRow(for: decoded)
      // A section's Presets list closes once its section has gone (section presets D8), through the one cleanup of
      // its opening (presets that follow D19).
      if let shown = sectionPresets, SectionPresets.section(shown.target.sectionId, in: decoded) == nil {
        endOpening(shown.serial)
      }
      // Suggestions drawn for another revision, key, meter or Loop go (presets that follow D19).
      if let pending = pendingSuggestion, currentSuggestionContext(like: pending.context) != pending.context {
        pendingSuggestion = nil
      }
      if let accepted = acceptedSuggestions, currentSuggestionContext(like: accepted.context) != accepted.context {
        acceptedSuggestions = nil
      }
      MainActor.assumeIsolated { updateAlternatives(for: decoded) }   // try another chord D17
      MainActor.assumeIsolated { updateFit(for: decoded) }   // last: after a lane change has closed Fit
    } catch {
      reportError("snapshot decode failed: \(error)")
    }
  }

  /// `kMsgTagStatus` payload.
  func applyStatus(json: Data) {
    if let status = try? JSONDecoder().decode(StatusJSON.self, from: json) {
      incompleteBlocks = status.incompleteBlocks
    }
  }

  /// `kMsgTagTransport` payload.
  func applyTransport(json: Data) {
    if let transport = try? JSONDecoder().decode(TransportJSON.self, from: json), transport != playhead.transport {
      playhead.transport = transport
    }
  }

  /// `kMsgTagHeard` payload. A payload that does not decode is reported and leaves the last one shown.
  func applyHeard(json: Data) {
    do {
      // Only a changed value is published: an equal push is not republished and the views do not redraw.
      let decoded = try JSONDecoder().decode(HeardJSON.self, from: json)
      if decoded != heard { heard = decoded }
    } catch {
      reportError("heard decode failed: \(error)")
    }
  }

  /// `kMsgTagLinkState` payload. Independent of `snapshot` (the first push can come before the first snapshot). Inside
  /// a follow's send it is that request's answer (`FollowAttempt.received`; `ownDocumentChanged` when the shell pushed
  /// another document's token in the same send, its answer to a stale own lineage); outside one it only clears a
  /// notice that no longer applies. The first state that follows closes Fit before the panel replaces the editor and
  /// its roll (`closeFit`, fit design F12: the clearing command is the one fit command a follower may send), then
  /// releases what the editor held (`releaseHeld`). Only a changed value is published (the shell pushes on every
  /// registry change, often the same state). A payload that does not decode is reported and leaves the last one shown.
  func applyLinkState(json: Data) {
    do {
      let decoded = try JSONDecoder().decode(LinkStateJSON.self, from: json)
      let ownDocumentChanged = followSendToken.map { $0 != clipboardToken } ?? false
      followAttempt.received(decoded, ownDocumentChanged: ownDocumentChanged)
      syncFollowNotice()
      let startsFollowing = decoded.isFollowing && !LinkKeys.isFollowing(linkState)
      if startsFollowing { MainActor.assumeIsolated { closeFit() } }
      // Following starting or stopping swaps the editor and the panel: a section's Presets list, open or about to
      // open, closes (section presets R11).
      if decoded.isFollowing != LinkKeys.isFollowing(linkState) {
        clearSectionPresets()
        invalidateSuggestions()                                      // presets that follow D19
        MainActor.assumeIsolated { if let opening = alternatives { endAlternatives(opening.serial) } }   // D17
      }
      if decoded != linkState { linkState = decoded }
      // The panel replaces the editor: whatever the editor held (a cell, a key, a roll press) stops now, not when its
      // release would have come.
      if startsFollowing { MainActor.assumeIsolated { releaseHeld() } }
    } catch {
      reportError("link state decode failed: \(error)")
    }
  }

  /// `kMsgTagPresetSuggestions` payload (presets that follow D19 "Receipt"): a reply whose request is not the pending
  /// one changes nothing (it cannot clear a newer ask or answer). For the pending one the ask is cleared, then the
  /// answer is accepted only when its shape is valid, it is not stale, its echo equals the context the ask was sent in
  /// and that context is still the current one (`PresetSuggestions.accept`). Never reports an error and never touches
  /// `snapshot`, `snapshotSerial` or `errorSerial`.
  func applyPresetSuggestions(json: Data) {
    guard let pending = pendingSuggestion, PresetSuggestions.requestNumber(of: json) == pending.request else { return }
    pendingSuggestion = nil
    let accepted = PresetSuggestions.accept(PresetSuggestions.answer(from: json), pending: pending,
                                            current: currentSuggestionContext(like: pending.context))
    if let accepted, accepted != acceptedSuggestions { acceptedSuggestions = accepted }
  }

  /// `kMsgTagExportReady` payload: the export request in flight gets it as its answer (`ClipExportExchange`).
  func applyExportReady(json: Data) {
    if let ready = try? JSONDecoder().decode(ExportReadyJSON.self, from: json) {
      exportPath = ready.path
      exports.receivedPath(ready.path)
    }
  }

  /// `kMsgTagError` payload. An error answering the export request in flight is that export's failure
  /// (`ClipExportExchange.receivedError`), one answering a follow request in flight is that request's answer
  /// (`FollowAttempt.receivedError`: no refusal sentence follows); only its text shows. Otherwise it is a refused
  /// command: a key change still waiting for its snapshot was most likely it, so it is dropped (a later snapshot with
  /// that tonic, an undo or a redo, shows nothing), and so is a pending track add (a refused add opens nothing).
  func applyError(json: Data) {
    let message = (try? JSONDecoder().decode(ErrorJSON.self, from: json))?.error ?? String(decoding: json, as: UTF8.self)
    if !exports.receivedError(message) && !followAttempt.receivedError() {
      pendingKeyChange = nil
      laneOpener.refused()
    }
    reportError(message)
  }

  private func reportError(_ message: String) {
    lastError = message
    errorSerial += 1
  }
}

/// A hint's opening whose block the strip scrolls into view (keep a note plan D23): the opening's serial, so that the
/// same block asked for again scrolls again, and the event.
struct AlternativesScroll: Equatable {
  let serial: Int
  let eventId: Int
}

/// The playhead (`ChordLabState.playhead`): the last transport push, published on its own so that a push redraws the
/// playhead's views and nothing else (see `ChordLabState.transport`).
final class PlayheadStore: ObservableObject {
  @Published var transport: TransportJSON?
}

/// The piano rolls' UI state (`ChordLabState.rolls`, tracks design D14): every track's `RollViewState` and the roll's
/// viewport, published on their own so a scroll redraws the roll alone, plus the guide band layout cache the roll
/// reads in its body (rebuilt per snapshot revision, zoom and track role; never published).
final class RollViewStore: ObservableObject {
  @Published var states = RollViewStates()
  let bands = GuideBandsCache()
}
