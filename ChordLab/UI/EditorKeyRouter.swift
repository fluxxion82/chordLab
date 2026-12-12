import AppKit

/// Both keyboard routes for one editor view, ending in `ChordLabState.perform`.
///
/// Route A (`install`): a local key-down monitor sees every key the application dispatches, before any
/// window does. It acts only when the event is for the editor's own window, the editor owns the keyboard
/// in that window, and the key maps for the current target (while text is edited, see below). Ownership: true when
/// the editor appears, then follows the last mouse-down in that window's content view — inside the
/// editor's view it is ours, elsewhere in the content view it is the host's (a host that puts its own
/// controls, or a second editor, in the same window keeps its keys); a mouse-down outside the content view
/// (a title-bar drag, a traffic-light click, a resize-edge grab) chooses neither and changes nothing.
/// Route B (`handle(characters:…)`): the host delivered the key through the plug-in API
/// (VST3 `onKeyDown` → `ChordLab::OnKeyDown`); the host already chose the plug-in, so only the text gate
/// applies; its key-ups (`keyUp(characters:…)`, VST3 `onKeyUp` → `ChordLab::OnKeyUp`) end a held key,
/// since that route has no repeat flag. Live 12 delivers every key, arrows included, through route A only
/// (tracks design S0); route B serves hosts that use the plug-in API. Both routes read arrows from the key
/// (route A's key codes 123–126, route B's virtual keys `kVK_LEFT`…`kVK_DOWN`), never from the text.
/// `KeyCommandMap.command(for:target:)` is asked with `ChordLabState.keyTarget` before a key is consumed, so
/// an arrow with the chords targeted is not ours on either route and goes back to the host; with a track's
/// notes targeted it nudges them. `KeyRepeatFilter` makes one physical press one command on either route, or
/// on both when a host uses both, and keeps a held key from repeating (arrows too: one step per press). A key
/// mapped for the current target is consumed either way; everything else goes on to the host. While the instance
/// follows another ChordLab's lane nothing is mapped (`LinkKeys`), on either route, key-ups included.
/// While text is edited the only keys that are ours are the editing shortcuts (`TextEditKeys`: ⌘A ⌘X ⌘C ⌘V ⌘Z
/// ⇧⌘Z): they act on the field and are consumed on both routes, since the host's menu would otherwise run them on
/// the host's document. That holds for a field in a popover too, whose window is a child of the editor's.
final class EditorKeyRouter {
  private unowned let view: NSView
  private unowned let state: ChordLabState
  private var keyMonitor: Any?
  private var mouseMonitor: Any?
  private var focusObservers: [NSObjectProtocol] = []
  private(set) var ownsKeyboard = false
  private var filter = KeyRepeatFilter()

  init(view: NSView, state: ChordLabState) {
    self.view = view
    self.state = state
  }

  deinit { remove() }

  func install() {
    guard keyMonitor == nil else { return }
    ownsKeyboard = true
    filter = KeyRepeatFilter()
    keyMonitor = NSEvent.addLocalMonitorForEvents(matching: .keyDown) { [weak self] event in
      guard let self else { return event }
      return MainActor.assumeIsolated { self.handle(event) } ? nil : event
    }
    mouseMonitor = NSEvent.addLocalMonitorForEvents(matching: [.leftMouseDown, .rightMouseDown, .otherMouseDown]) { [weak self] event in
      self?.noteMouseDown(event)
      return event
    }
    // Focus loss: the releases of keys held now may go to another window or app, so their holds and
    // recorded key-down answers go (click ownership stays as it is).
    let center = NotificationCenter.default
    focusObservers = [
      center.addObserver(forName: NSWindow.didResignKeyNotification, object: nil, queue: .main) { [weak self] note in
        MainActor.assumeIsolated { self?.windowDidResignKey(note.object as? NSWindow) }
      },
      center.addObserver(forName: NSApplication.didResignActiveNotification, object: nil, queue: .main) { [weak self] _ in
        self?.filter.clearHolds()
      },
    ]
  }

  func remove() {
    if let monitor = keyMonitor { NSEvent.removeMonitor(monitor) }
    if let monitor = mouseMonitor { NSEvent.removeMonitor(monitor) }
    keyMonitor = nil
    mouseMonitor = nil
    focusObservers.forEach { NotificationCenter.default.removeObserver($0) }
    focusObservers = []
    ownsKeyboard = false
    filter = KeyRepeatFilter()   // no hold or duplicate history survives the editor going away
  }

  /// The editor's own window lost key status; another window's resignation changes nothing.
  @MainActor private func windowDidResignKey(_ window: NSWindow?) {
    guard let window, window === view.window else { return }
    filter.clearHolds()
  }

  /// A click in the editor's window decides who has the keyboard there; clicks in other windows, and on
  /// the window's frame outside its content view, change nothing. A left click there also ends text
  /// editing when it lands outside the field being edited (`endTextEditing`).
  func noteMouseDown(_ event: NSEvent) {
    guard let window = view.window, event.window === window, let content = window.contentView else { return }
    guard content.bounds.contains(content.convert(event.locationInWindow, from: nil)) else { return }
    if event.type == .leftMouseDown { endTextEditing(for: event, in: window, content: content) }
    let owns = view.bounds.contains(view.convert(event.locationInWindow, from: nil))
    if ownsKeyboard && !owns { filter.clearHolds() }   // the releases of keys held now may go elsewhere
    ownsKeyboard = owns
  }

  /// The macOS rule "a click outside a text field ends editing", which SwiftUI does not apply for a click
  /// on a view that cannot take focus (a sequence block, the empty strip, a palette cell): with a field
  /// editor first responder and the click neither on it nor on the field it edits (its delegate), the
  /// window's first responder is resigned before the click goes on. A section rename then commits through
  /// its focus change (`SectionsHeaderView`), and the click does what it does anyway (select a block).
  private func endTextEditing(for event: NSEvent, in window: NSWindow, content: NSView) {
    guard let editor = window.firstResponder as? NSTextView else { return }
    let point = content.superview.map { $0.convert(event.locationInWindow, from: nil) } ?? event.locationInWindow
    guard let hit = content.hitTest(point) else { return }
    let field = (editor.delegate as? NSView) ?? editor
    if hit === editor || hit.isDescendant(of: editor) || hit === field || hit.isDescendant(of: field) { return }
    window.makeFirstResponder(nil)
  }

  /// Route A. Whether the event was consumed. A key for a popover of ours with a field being edited (the custom
  /// length) can only be an editing shortcut: the popover keeps every other key.
  @MainActor func handle(_ event: NSEvent) -> Bool {
    guard let window = view.window else { return false }
    let input = KeyInput(event: event)
    let source = KeySource.appKit(isRepeat: event.isARepeat)
    if event.window === window { return ownsKeyboard && deliver(input, source: source) }
    guard state.editingText, let popover = event.window, popover.isDescendant(of: window),
          let field = popover.firstResponder as? NSTextView else { return false }
    return deliverToText(input, field: field, source: source)
  }

  /// Route B. Whether the key was consumed.
  @MainActor func handle(characters: String, virtualKey: Int, shift: Bool, command: Bool, option: Bool) -> Bool {
    let input = Self.hostInput(characters: characters, virtualKey: virtualKey, shift: shift, command: command,
                               option: option)
    let consumed = deliver(input, source: .host)
    filter.noteHostKeyDown(input, consumed: consumed)
    return consumed
  }

  /// Route B's key-up: the key is no longer held (`KeyRepeatFilter.keyUp`). Answers what the key's last
  /// route-B key-down answered, recorded then — not recomputed, since a modifier may have been released
  /// or the text gate changed since — so the host sees the press and the release go to the same place.
  @MainActor func keyUp(characters: String, virtualKey: Int, shift: Bool, command: Bool, option: Bool) -> Bool {
    let input = Self.hostInput(characters: characters, virtualKey: virtualKey, shift: shift, command: command,
                               option: option)
    return filter.keyUp(input, at: ProcessInfo.processInfo.systemUptime)
  }

  /// Route B's key: Control is read from the live modifier flags because iPlug2's translation does not
  /// carry it.
  private static func hostInput(characters: String, virtualKey: Int, shift: Bool, command: Bool,
                                option: Bool) -> KeyInput {
    let control = NSEvent.modifierFlags.intersection(.deviceIndependentFlagsMask).contains(.control)
    return KeyInput(characters: characters, virtualKey: virtualKey, shift: shift, command: command,
                    option: option, control: control)
  }

  /// A section name, or any other text, is being typed: no key but the editing shortcuts is ours.
  @MainActor private var editingText: Bool {
    state.editingText || view.window?.firstResponder is NSTextView
  }

  /// The field editor of the text being edited in this editor: the window's first responder when it is in the
  /// editor's view, else, with `state.editingText` set, that of one of the window's popovers (the custom length).
  /// Nil for the host's own text field in the same window, and while a field that has just opened has no focus yet.
  @MainActor private var fieldEditor: NSTextView? {
    guard let window = view.window else { return nil }
    if let editor = window.firstResponder as? NSTextView, editor.isDescendant(of: view) { return editor }
    guard state.editingText else { return nil }
    return window.descendantWindows.lazy.compactMap { $0.firstResponder as? NSTextView }.first
  }

  /// An editing shortcut while text is edited: acts on `field` and is consumed, also when there is nothing to act on
  /// (no field yet, nothing selected, nothing to undo), so it never reaches the host. Any other key is not ours.
  @MainActor private func deliverToText(_ input: KeyInput, field: NSTextView?, source: KeySource) -> Bool {
    guard let action = TextEditKeys.action(for: input, editing: state.editingText || field != nil,
                                           following: LinkKeys.isFollowing(state.linkState)) else { return false }
    if filter.shouldAct(input, at: ProcessInfo.processInfo.systemUptime, source: source), let field {
      Self.perform(action, on: field)
    }
    return true
  }

  /// What the Edit menu's item would do to `field`. Cut and copy need a selection, as the menu's items do. Undo and
  /// redo use the field editor's own undo manager; one shared with the window may hold the host's actions, so it is
  /// left alone.
  @MainActor private static func perform(_ action: TextEditAction, on field: NSTextView) {
    let undoManager = field.undoManager === field.window?.undoManager ? nil : field.undoManager
    switch action {
    case .selectAll: field.selectAll(nil)
    case .cut: if field.selectedRange().length > 0 { field.cut(nil) }
    case .copy: if field.selectedRange().length > 0 { field.copy(nil) }
    case .paste: field.paste(nil)
    case .undo:
      field.breakUndoCoalescing()
      if undoManager?.canUndo == true { undoManager?.undo() }
    case .redo: if undoManager?.canRedo == true { undoManager?.redo() }
    }
  }

  /// Both routes' key-down, and so (through the answer `keyUp` replays) route B's key-up too. While this ChordLab
  /// follows another one's lane the editor is hidden behind the follower's panel and no command is ours
  /// (`LinkKeys.command(for:target:following:)` gives nil): the key goes to the host, as an unmapped key does, and
  /// its release follows it there, since `keyUp` answers what the key-down answered. A key pressed before the panel
  /// appeared still releases to the editor, where its press went. While text is edited only the editing shortcuts are
  /// ours, and they go to the field (`deliverToText`).
  @MainActor private func deliver(_ input: KeyInput, source: KeySource) -> Bool {
    if editingText { return deliverToText(input, field: fieldEditor, source: source) }
    guard let command = LinkKeys.command(for: input, target: state.keyTarget,
                                         following: LinkKeys.isFollowing(state.linkState)) else { return false }
    if filter.shouldAct(input, at: ProcessInfo.processInfo.systemUptime, source: source) {
      state.perform(command)
    }
    return true
  }
}

private extension NSWindow {
  /// The windows attached to this one, and theirs: its popovers among them.
  var descendantWindows: [NSWindow] {
    (childWindows ?? []).flatMap { [$0] + $0.descendantWindows }
  }

  /// Whether this window is attached to `window`, directly or through another.
  func isDescendant(of window: NSWindow) -> Bool {
    guard let parent else { return false }
    return parent === window || parent.isDescendant(of: window)
  }
}

extension KeyInput {
  /// Route A: the key from the event's key code and unmodified text
  /// (`Key(macKeyCode:charactersIgnoringModifiers:)`, in Core and unit-tested). Only ⌘ ⇧ ⌥ ⌃ are read from
  /// the flags: the function-key and numeric-pad bits AppKit sets on arrows (S0: 0xA00100) are not
  /// modifiers here.
  init(event: NSEvent) {
    let flags = event.modifierFlags.intersection(.deviceIndependentFlagsMask)
    let key = Key(macKeyCode: event.keyCode, charactersIgnoringModifiers: event.charactersIgnoringModifiers)
    self.init(key: key, command: flags.contains(.command), shift: flags.contains(.shift),
              option: flags.contains(.option), control: flags.contains(.control))
  }
}
