import AppKit
import SwiftUI

// MARK: - Swapping the selected chord for a cell's (swap plan D3, R2–R4, and the Codex review's findings 1–4)

extension Harness {
  /// Whether the mouse button reads down, for a state's keep-alive (`mouseButtonsDown`).
  final class ButtonBox { var down = false }

  /// A state on `fixture` with the lineage "doc-1", whose stub shell only records; `button` is what its keep-alive reads.
  func swapState(_ fixture: String = "snapshot-browsing-progression",
                 button: ButtonBox = ButtonBox()) -> (ChordLabState, ShellStub) {
    let shell = ShellStub()
    let state = ChordLabState(sendCommand: { tag, data in shell.receive(tag: tag, data: data) },
                              mouseButtonsDown: { button.down }, clipboardToken: "doc-1", defaults: MemoryDefaults(),
                              followDismissals: FollowDismissals())
    state.applySnapshot(json: data(fixture + ".json"))
    return (state, shell)
  }

  /// The commands `shell` received while `body` ran, as their JSON.
  func commands(_ shell: ShellStub, _ body: () -> Void) -> [[String: Any]] {
    let before = shell.sent.count
    body()
    return shell.sent.dropFirst(before).filter { $0.tag == kMsgTagCommand }.compactMap(\.json)
  }

  /// Whether `commands` is exactly one `replaceChord` of event `id` with `root` / `type`, stamped with `lineage`.
  func isOneReplace(_ commands: [[String: Any]], id: Int, root: Int, type: String, lineage: String = "doc-1") -> Bool {
    guard commands.count == 1, let command = commands.first else { return false }
    return command["cmd"] as? String == "replaceChord" && command["id"] as? Int == id && command["root"] as? Int == root
      && command["type"] as? String == type && command["lineage"] as? String == lineage
  }

  func commandNames(_ commands: [[String: Any]]) -> [String] { commands.compactMap { $0["cmd"] as? String } }

  /// The palette cell with grid id `id` of the state's snapshot.
  func paletteCell(_ state: ChordLabState, _ id: String) -> CellJSON? {
    state.snapshot?.palette.cells.first { $0.id == id }
  }

  /// A press of `cell` with `modifiers` as the cell hands it on, its down taken by the root's monitor first
  /// (`noteMouseDown`) under `serial`; returns the press's token.
  @discardableResult
  func press(_ state: ChordLabState, _ cell: CellJSON, _ modifiers: PressModifiers = [], serial: Int) -> Int? {
    state.noteMouseDown(serial: serial)
    return state.pressCell(cell, start: PressStart(modifiers: modifiers, serial: serial))
  }

  /// The state side of the swap: an ⌥-press previews at once, never records, and replaces the anchor taken at its own
  /// down at its own button-up, with the chord taken then; a drag, Panic, a newer press, a stale release, a removed
  /// anchor or a lane switch send nothing; a ⌃-press presses nothing; the menu's Replace checks its target.
  func checkSwapChords() {
    let up = PressRelease(reason: .buttonUp, heldSeconds: 0.6)

    // 1. ⌥-press A5 (A Aeolian browsed, anchor 3 "F", blocks 2 and 3 selected) with Record on: one preview start at
    // the down, nothing sent; at the up one replaceChord of the anchor and no insertChords.
    do {
      let (state, shell) = swapState()
      state.recording = true
      guard let cell = paletteCell(state, "0/0") else { return check(false, "swap 1: the browsed palette has 0/0") }
      var token: Int?
      let atDown = commands(shell) { token = press(state, cell, [.option], serial: 1) }
      let started = previewIds(shell).starts
      check(atDown.isEmpty && started.count == 1 && token == started.first && state.heldCellId == cell.id,
            "swap 1: the ⌥-press previews at once, returns its preview's id as its token and sends no command "
              + "(\(commandNames(atDown)), starts \(started), token \(token ?? -1))")
      let atUp = commands(shell) { state.releaseCell(cell, up, token: token ?? 0) }
      check(isOneReplace(atUp, id: 3, root: 9, type: "5"),
            "swap 1: its button-up sends one replaceChord of anchor 3 with A5 and records nothing (\(atUp))")
      check(state.heldCellId == nil && previewIds(shell).stops == started, "swap 1: its preview stopped once")

      // 2. The next ordinary press records as before.
      let ordinary = commands(shell) {
        let token = press(state, cell, serial: 2)
        state.releaseCell(cell, up, token: token ?? 0)
      }
      check(commandNames(ordinary) == ["insertChords"], "swap 2: the next ordinary Record press records (\(commandNames(ordinary)))")
    }

    // 3. Record on, the cell the anchor's own chord (F): the replace changes nothing, and still nothing is recorded.
    do {
      let (state, shell) = swapState("snapshot-home-progression")
      state.recording = true
      guard let same = state.snapshot?.palette.cells.first(where: { $0.root == 5 && $0.type == "maj" }) else {
        return check(false, "swap 3: the home palette has F")
      }
      let sent = commands(shell) {
        let token = press(state, same, [.option], serial: 1)
        state.releaseCell(same, PressRelease(reason: .buttonUp, heldSeconds: 3), token: token ?? 0)
      }
      check(isOneReplace(sent, id: 3, root: 5, type: "maj"),
            "swap 3: an ⌥-hold of the same chord sends only its replaceChord, never insertChords (\(commandNames(sent)))")
    }

    // 4. Ends that send nothing: a drag (its drop appends by itself), Panic before the up, a newer ordinary press (which
    // records itself with Record on), the anchor removed (block 2 promoted), the lane switched to a track.
    do {
      let (state, shell) = swapState()
      state.recording = true
      guard let cell = paletteCell(state, "0/0"), let other = paletteCell(state, "1/1") else {
        return check(false, "swap 4: the browsed palette has 0/0 and 1/1")
      }
      let dragged = commands(shell) {
        let token = press(state, cell, [.option], serial: 1)
        state.releaseCell(cell, PressRelease(reason: .dragged), token: token ?? 0)
      }
      check(dragged.isEmpty, "swap 4: an ⌥-drag neither replaces nor records (\(commandNames(dragged)))")
      let panicked = commands(shell) {
        let token = press(state, cell, [.option], serial: 2)
        state.panic()
        state.releaseCell(cell, up, token: token ?? 0)
      }
      check(panicked.isEmpty, "swap 4: Panic before the up leaves nothing to send (\(commandNames(panicked)))")
      let superseded = commands(shell) {
        let first = press(state, cell, [.option], serial: 3)
        let second = press(state, other, serial: 4)                  // the first press's up was missed
        state.releaseCell(cell, PressRelease(reason: .superseded), token: first ?? 0)
        state.releaseCell(other, up, token: second ?? 0)
      }
      check(commandNames(superseded) == ["insertChords"],
            "swap 4: a superseded ⌥-press sends nothing; the newer ordinary press records (\(commandNames(superseded)))")
      let removed = commands(shell) {
        let token = press(state, cell, [.option], serial: 5)
        state.applySnapshot(json: json("snapshot-browsing-progression.json") { object in
          object["events"] = (object["events"] as? [[String: Any]] ?? []).filter { $0["id"] as? Int != 3 }
          object["selectedEventIds"] = [2]
          object["selectedEventId"] = 2
        })
        state.releaseCell(cell, up, token: token ?? 0)
      }
      check(removed.isEmpty, "swap 4: the anchor removed before the up: nothing, not block 2 (\(commandNames(removed)))")
    }
    do {
      let (state, shell) = swapState("snapshot-tracks")
      guard let cell = paletteCell(state, "0/0") else { return check(false, "swap 4: the tracks palette has 0/0") }
      let switched = commands(shell) {
        let token = press(state, cell, [.option], serial: 1)
        state.openLane = .track(1)
        state.releaseCell(cell, up, token: token ?? 0)
      }
      check(switched.isEmpty, "swap 4: the lane switched to a track before the up: nothing (\(commandNames(switched)))")
    }

    // 5. The chord is the one taken at the down: the browse comes home (slot 0/0 now holds C5) before the up, and the
    // replace still sends A5; an applied cell and a Home cell send their own root and type.
    do {
      let (state, shell) = swapState()
      guard let cell = paletteCell(state, "0/0"), let applied = state.snapshot?.applied?.first,
            let home = state.snapshot?.homeRow.first else {
        return check(false, "swap 5: the browsing fixture has a palette, applied cells and a home row")
      }
      let homecoming = commands(shell) {
        let token = press(state, cell, [.option], serial: 1)
        state.applySnapshot(json: data("snapshot-home-progression.json"))
        state.releaseCell(cell, up, token: token ?? 0)
      }
      check(paletteCell(state, "0/0")?.root == 0 && isOneReplace(homecoming, id: 3, root: 9, type: "5"),
            "swap 5: the browse came home mid-press; the replace sends A5 as taken (\(homecoming))")
      state.applySnapshot(json: data("snapshot-browsing-progression.json"))
      for (serial, shown) in [applied, home].enumerated() {
        let sent = commands(shell) {
          let token = press(state, shown, [.option], serial: 10 + serial)
          state.releaseCell(shown, up, token: token ?? 0)
        }
        check(isOneReplace(sent, id: 3, root: shown.root, type: shown.type),
              "swap 5: the \(shown.id) cell \(shown.symbol) replaces with its own chord (\(sent))")
      }
    }

    // 6. No chord selected: an ⌥-press previews only, never records (review finding 1b). A ⌃-press opens the menu: no
    // preview.
    do {
      let (state, shell) = swapState("snapshot-home-empty")
      state.recording = true
      guard let cell = paletteCell(state, "0/0") else { return check(false, "swap 6: the empty palette has 0/0") }
      let plain = commands(shell) {
        let token = press(state, cell, [.option], serial: 1)
        state.releaseCell(cell, up, token: token ?? 0)
      }
      check(plain.isEmpty && previewIds(shell).starts.count == 1,
            "swap 6: with nothing selected an ⌥-press previews and records nothing (\(commandNames(plain)))")
      shell.clear()
      var token: Int?
      let control = commands(shell) {
        token = press(state, cell, [.control], serial: 2)
        state.releaseCell(cell, up, token: token ?? 0)
      }
      check(control.isEmpty && token == nil && previewIds(shell).starts.isEmpty && state.heldCellId == nil,
            "swap 6: a ⌃-press sounds nothing, returns no token and records nothing (\(commandNames(control)))")
    }

    // 7. The target is the one taken at the down event (review finding 1): the anchor moves, or a load clears the
    // selection, between the down and the press SwiftUI delivers; nothing is replaced and nothing recorded. A press
    // whose down was not the one taken has no target either.
    do {
      let (state, shell) = swapState()
      state.recording = true
      guard let cell = paletteCell(state, "0/0") else { return check(false, "swap 7: the browsed palette has 0/0") }
      let moved = commands(shell) {
        state.noteMouseDown(serial: 1)                              // anchor 3 at the down
        state.applySnapshot(json: json("snapshot-browsing-progression.json") {
          $0["selectedEventIds"] = [2, 3]
          $0["selectedEventId"] = 2
        })
        let token = state.pressCell(cell, start: PressStart(modifiers: [.option], serial: 1))
        state.releaseCell(cell, up, token: token ?? 0)
      }
      check(moved.isEmpty, "swap 7: the anchor moved to 2 before the press arrived: neither 2 nor 3 replaced (\(moved))")
      state.applySnapshot(json: data("snapshot-browsing-progression.json"))
      let cleared = commands(shell) {
        state.noteMouseDown(serial: 2)
        state.clipboardToken = "doc-2"                              // a load: another document, nothing selected
        state.applySnapshot(json: json("snapshot-browsing-progression.json") {
          $0["selectedEventIds"] = [Int]()
          $0["selectedEventId"] = NSNull()
        })
        let token = state.pressCell(cell, start: PressStart(modifiers: [.option], serial: 2))
        state.releaseCell(cell, up, token: token ?? 0)
      }
      check(cleared.isEmpty, "swap 7: a load cleared the selection before the press arrived: no insertChords, no "
              + "replace (\(commandNames(cleared)))")
      state.clipboardToken = "doc-1"
      state.applySnapshot(json: data("snapshot-browsing-progression.json"))
      let untaken = commands(shell) {
        state.noteMouseDown(serial: 3)
        let token = state.pressCell(cell, start: PressStart(modifiers: [.option], serial: 4))
        state.releaseCell(cell, up, token: token ?? 0)
      }
      check(untaken.isEmpty, "swap 7: a press whose down was not taken replaces nothing (\(untaken))")
      // The browse comes home after the down and before the press arrives (review round 2, finding 1): the same slot
      // 0/0 now shows C5, not the A5 clicked; the press previews only, replacing and recording nothing.
      state.applySnapshot(json: data("snapshot-browsing-progression.json"))
      let homecoming = commands(shell) {
        state.noteMouseDown(serial: 5)                              // A5 under the pointer
        state.applySnapshot(json: data("snapshot-home-progression.json"))
        guard let now = paletteCell(state, "0/0") else { return }   // C5, as the cell would hand it on
        let token = state.pressCell(now, start: PressStart(modifiers: [.option], serial: 5))
        state.releaseCell(now, up, token: token ?? 0)
      }
      check(paletteCell(state, "0/0")?.symbol == "C5" && homecoming.isEmpty,
            "swap 7: the key changed between the down and the press: no replace with C5, no record "
              + "(\(commandNames(homecoming)))")
    }

    // 8. The release names its own press (review finding 3): two presses on the same slot, the first's up missed; the
    // first's late button-up ends nothing and commits nothing, the second still sounds, and its own up acts.
    do {
      let (state, shell) = swapState()
      state.recording = true
      guard let cell = paletteCell(state, "0/0") else { return check(false, "swap 8: the browsed palette has 0/0") }
      let first = press(state, cell, [.option], serial: 1)
      let second = press(state, cell, serial: 2)
      let late = commands(shell) { state.releaseCell(cell, up, token: first ?? 0) }
      check(first != nil && second != nil && first != second && late.isEmpty && state.heldCellId == cell.id
              && !previewIds(shell).stops.contains(second ?? 0),
            "swap 8: the first press's late up on the same slot ends nothing and sends nothing (\(commandNames(late)))")
      let own = commands(shell) { state.releaseCell(cell, up, token: second ?? 0) }
      check(commandNames(own) == ["insertChords"] && state.heldCellId == nil,
            "swap 8: the second press's own up records it (\(commandNames(own)))")
    }

    // 9. The menu's Replace: sends for its target, after targeting the chords; refuses a target that is no longer
    // current (another anchor, another document, another lane).
    do {
      let (state, shell) = swapState("snapshot-tracks")
      guard let target = state.swapTarget, let cell = paletteCell(state, "0/0") else {
        return check(false, "swap 9: the tracks fixture has an anchor and a palette")
      }
      check(ChordSwap.menuTitle(target) == "Replace F" && ChordSwap.tipLine(target) == "⌥-click or right-click: replace F",
            "swap 9: the menu and tip name the anchor F (\(ChordSwap.menuTitle(target)))")
      state.keyTarget = .notes(trackId: 1)
      let chosen = commands(shell) { state.replaceChord(target, root: cell.root, type: cell.type) }
      check(isOneReplace(chosen, id: 3, root: cell.root, type: cell.type) && state.keyTarget == .chords,
            "swap 9: the menu's Replace sends one replaceChord and targets the chords (\(chosen))")
      state.applySnapshot(json: json("snapshot-tracks.json") {
        $0["selectedEventIds"] = [2, 3]
        $0["selectedEventId"] = 2
      })
      let moved = commands(shell) { state.replaceChord(target, root: cell.root, type: cell.type) }
      state.applySnapshot(json: data("snapshot-tracks.json"))
      state.openLane = .track(1)
      let laneSwitched = commands(shell) { state.replaceChord(target, root: cell.root, type: cell.type) }
      state.openLane = .chords
      state.clipboardToken = "doc-2"
      let loaded = commands(shell) { state.replaceChord(target, root: cell.root, type: cell.type) }
      check(moved.isEmpty && laneSwitched.isEmpty && loaded.isEmpty,
            "swap 9: a stale menu target sends nothing (another anchor \(moved.count), a track lane "
              + "\(laneSwitched.count), another document \(loaded.count))")
    }
  }

  // MARK: - A real cell in the real editor, driven by window events (review finding 4)

  /// The context menu a right-click at `point` (the window's top-left coordinates) asks for: `NSView.menu(for:)` of the
  /// view `host` hit-tests there, else of its nearest ancestor that answers. `hitTest` takes a point in the superview's
  /// coordinates (unflipped for a window's content view), not the host's own flipped ones, so the window point is
  /// converted to the superview's.
  func contextMenu(at point: CGPoint, in window: NSWindow, host: NSView) -> NSMenu? {
    let rightDown = mouseEvent(.rightMouseDown, at: point, in: window)
    var candidate = host.hitTest(host.superview?.convert(rightDown.locationInWindow, from: nil)
                                 ?? rightDown.locationInWindow)
    while let current = candidate {
      if let menu = current.menu(for: rightDown) { return menu }
      candidate = current.superview
    }
    return nil
  }

  /// A mouse event at `point` (the window's top-left coordinates) for `window`, stamped now.
  /// `timestamp` nil: now.
  func mouseEvent(_ type: NSEvent.EventType, at point: CGPoint, in window: NSWindow,
                  flags: NSEvent.ModifierFlags = [], timestamp: TimeInterval? = nil, clickCount: Int = 1) -> NSEvent {
    let height = window.contentView?.bounds.height ?? 0
    return NSEvent.mouseEvent(with: type, location: CGPoint(x: point.x, y: height - point.y), modifierFlags: flags,
                              timestamp: timestamp ?? ProcessInfo.processInfo.systemUptime,
                              windowNumber: window.windowNumber,
                              context: nil, eventNumber: 0, clickCount: clickCount,
                              pressure: type == .leftMouseUp || type == .rightMouseUp ? 0 : 1)!
  }

  /// The editor (`ContentView`, its root's `TipHost` and event monitor) rendered at 900 x 800 on the browsing fixture
  /// (anchor 3 "F"; the Home row shows C's triads, `HomeRowView`), and Home cell `degree`'s centre in the window.
  /// Events go through `NSApp.sendEvent`, which runs the local monitors, then the window: the monitor, `MouseButton`,
  /// `PressLogic`, `PressAction` and `PaletteCellControl` all run as in the plug-in.
  ///
  /// Not driven here: a native drag session (an ⌥-drag appending once by its drop), which the window server runs from
  /// its own mouse events (synthetic events sent to the application never move it), and a context menu popping up (a
  /// right-click; a ⌃-click is sent and must press nothing, but its menu does not open offscreen). Both are hand checks
  /// in Live. The menu's content is read instead from the view under the cell (`NSView.menu(for:)`), a required check,
  /// and its item is performed.
  func checkSwapHostedCell() {
    let button = ButtonBox()
    let (state, shell) = swapState(button: button)
    let probe = FrameProbe()
    let size = CGSize(width: 900, height: 800)
    let (host, window) = render(editorRoot(state, defaults: MemoryDefaults(), probe: probe, size: size), size: size,
                                probe: probe)
    defer { window.close() }
    guard let frame = probe.frames["home.cell.0"], let home = state.snapshot?.homeRow.first else {
      return check(false, "hosted: the Home row's first cell was laid out")
    }
    let point = CGPoint(x: frame.midX, y: frame.midY)
    func send(_ type: NSEvent.EventType, _ flags: NSEvent.ModifierFlags = [], at time: TimeInterval? = nil,
              settles: Bool = true) {
      button.down = type == .leftMouseDown
      NSApp.sendEvent(mouseEvent(type, at: point, in: window, flags: flags, timestamp: time))
      if settles { settle(host, probe: probe) }
    }
    func click(_ flags: NSEvent.ModifierFlags = []) -> (starts: Int, commands: [[String: Any]]) {
      let before = previewIds(shell).starts.count
      let sent = commands(shell) {
        send(.leftMouseDown, flags)
        send(.leftMouseUp)                                          // ⌥ let go before the up: the up has no flags
      }
      return (previewIds(shell).starts.count - before, sent)
    }

    // A plain click previews once and, Record off, sends nothing.
    let plain = click()
    check(plain.starts == 1 && plain.commands.isEmpty && state.heldCellId == nil,
          "hosted: a plain click on Home C previews once and sends nothing (starts \(plain.starts), "
            + "\(commandNames(plain.commands)))")
    // An ⌥-click previews once and replaces anchor 3 with Home C at its up.
    state.recording = true
    let option = click(.option)
    check(option.starts == 1 && isOneReplace(option.commands, id: 3, root: home.root, type: home.type),
          "hosted: an ⌥-click previews once and replaces anchor 3 with \(home.symbol), recording nothing (starts "
            + "\(option.starts), \(option.commands))")
    // The next plain click with Record on records.
    let recorded = click()
    check(recorded.starts == 1 && commandNames(recorded.commands) == ["insertChords"],
          "hosted: the next plain click with Record on records (\(commandNames(recorded.commands)))")
    state.recording = false
    // A focus loss mid ⌥-press ends it; a late up sends nothing (review finding 2).
    let resigned = commands(shell) {
      send(.leftMouseDown, .option)
      NotificationCenter.default.post(name: NSWindow.didResignKeyNotification, object: window)
      settle(host, probe: probe)
      check(state.heldCellId == nil, "hosted: the window resigning key ends the held ⌥-press")
      send(.leftMouseUp)
    }
    check(resigned.isEmpty, "hosted: the late up after the window resigned key sends nothing (\(commandNames(resigned)))")

    // The anchor moves right after the ⌥-down event, before the press is delivered to the cell (review finding 1): the
    // down's anchor 3 is no longer the anchor at the up, so nothing is replaced (and block 2 never is).
    let movedEarly = commands(shell) {
      send(.leftMouseDown, .option, settles: false)
      state.applySnapshot(json: json("snapshot-browsing-progression.json") {
        $0["selectedEventIds"] = [2, 3]
        $0["selectedEventId"] = 2
      })
      settle(host, probe: probe)
      send(.leftMouseUp)
    }
    check(movedEarly.isEmpty, "hosted: the anchor moved between the ⌥-down event and its delivery: nothing replaced "
            + "(\(movedEarly))")
    state.applySnapshot(json: data("snapshot-browsing-progression.json"))
    settle(host, probe: probe)

    // The chord under the pointer changes after the ⌥-down event, before the press is delivered (review round 2,
    // finding 1): Home C's slot now holds Dm. The press only previews: no replace with the Dm never clicked, and, Record
    // on, no record either.
    state.recording = true
    let changedEarly = commands(shell) {
      send(.leftMouseDown, .option, settles: false)
      state.applySnapshot(json: json("snapshot-browsing-progression.json") { object in
        var row = object["homeTriads"] as? [[String: Any]] ?? []
        row[0]["root"] = 2
        row[0]["type"] = "min"
        row[0]["symbol"] = "Dm"
        object["homeTriads"] = row
      })
      settle(host, probe: probe)
      send(.leftMouseUp)
    }
    check(state.snapshot?.homeRow.first?.symbol == "Dm" && changedEarly.isEmpty,
          "hosted: the cell's chord changed between the ⌥-down event and its delivery: nothing replaced, nothing "
            + "recorded (\(changedEarly))")
    state.applySnapshot(json: data("snapshot-browsing-progression.json"))
    settle(host, probe: probe)

    // Two presses on the same cell, the first's up missed (review round 2, finding 2): the ⌥-press is superseded by the
    // plain one; the first's up, delivered late with its own older timestamp, ends nothing and sends nothing; the second
    // press's own up records it (Record on), and nothing is replaced.
    let downTime = ProcessInfo.processInfo.systemUptime
    let superseded = commands(shell) {
      send(.leftMouseDown, .option, at: downTime)
      send(.leftMouseDown, at: downTime + 0.5)
      let heldBefore = state.heldCellId
      send(.leftMouseUp, at: downTime + 0.2)                        // the first press's up, delivered late
      check(heldBefore == home.id && state.heldCellId == home.id,
            "hosted: a late up older than the newer down leaves the newer press held (\(state.heldCellId ?? "nothing"))")
      send(.leftMouseUp, at: downTime + 0.8)
    }
    check(commandNames(superseded) == ["insertChords"] && state.heldCellId == nil,
          "hosted: same-slot supersession through events: the superseded ⌥-press replaces nothing, the newer press's "
            + "own up records it (\(commandNames(superseded)))")
    state.recording = false

    // A ⌃-click goes through the monitor with ⌃ and presses nothing: no preview, nothing sent. AppKit then opens the
    // cell's context menu in its own tracking loop; it is closed as soon as it begins tracking, and its items noted.
    var opened: [String]?
    let observer = NotificationCenter.default.addObserver(forName: NSMenu.didBeginTrackingNotification, object: nil,
                                                          queue: nil) { note in
      guard let menu = note.object as? NSMenu else { return }
      MainActor.assumeIsolated {
        opened = menu.items.map(\.title)
        menu.cancelTrackingWithoutAnimation()
      }
    }
    let controlStarts = previewIds(shell).starts.count
    let control = commands(shell) {
      send(.leftMouseDown, .control)
      send(.leftMouseUp)
    }
    NotificationCenter.default.removeObserver(observer)
    check(previewIds(shell).starts.count == controlStarts && control.isEmpty && state.heldCellId == nil,
          "hosted: a ⌃-click previews nothing and sends nothing (\(commandNames(control)))")
    print("  NOTE  hosted: the ⌃-click's context menu \(opened.map { "opened with \($0)" } ?? "did not open headlessly")")

    // The menu under the cell, as a right-click asks for it (required, review round 2 finding 3): one item naming the
    // anchor, enabled; performed, it replaces; with nothing selected, one disabled "Replace selected chord".
    func cellMenu() -> NSMenu? { contextMenu(at: point, in: window, host: host) }
    guard let menu = cellMenu() else {
      return check(false, "hosted: a view under Home C answers menu(for:) with the cell's context menu")
    }
    let titles = menu.items.map(\.title)
    check(titles == ["Replace F"] && menu.items.first?.isEnabled == true,
          "hosted: the cell's menu has exactly one enabled item, Replace F (\(titles))")
    let chosen = commands(shell) {
      if !menu.items.isEmpty { menu.performActionForItem(at: 0) }
      settle(host, probe: probe)
    }
    check(isOneReplace(chosen, id: 3, root: home.root, type: home.type),
          "hosted: choosing it replaces anchor 3 with \(home.symbol) (\(chosen))")
    state.applySnapshot(json: json("snapshot-browsing-progression.json") {
      $0["selectedEventIds"] = [Int]()
      $0["selectedEventId"] = NSNull()
    })
    settle(host, probe: probe)
    let empty = cellMenu()
    let emptyTitles = empty?.items.map(\.title) ?? []
    empty?.update()
    check(emptyTitles == ["Replace selected chord"] && empty?.items.first?.isEnabled == false,
          "hosted: with nothing selected the menu has one disabled item, Replace selected chord (\(emptyTitles), "
            + "enabled \(empty?.items.first?.isEnabled.description ?? "-"))")
    let disabled = commands(shell) {
      if let empty, !empty.items.isEmpty { empty.performActionForItem(at: 0) }
      settle(host, probe: probe)
    }
    check(disabled.isEmpty, "hosted: performing the disabled item sends nothing (\(commandNames(disabled)))")
  }
}
