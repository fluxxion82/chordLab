import AppKit
import SwiftUI

// MARK: - The editing shortcuts while text is edited

/// A field editor that records cut, copy and paste instead of running them (the real ones use the user's pasteboard);
/// select all, undo and redo are AppKit's own. Like SwiftUI's field editor it has an undo manager of its own.
@MainActor final class RecordingFieldEditor: NSTextView, NSTextViewDelegate {
  private(set) var ran: [String] = []
  private let ownUndoManager = UndoManager()
  var sharesWindowUndoManager = false

  static func make(_ text: String) -> RecordingFieldEditor {
    let editor = RecordingFieldEditor(frame: CGRect(x: 0, y: 0, width: 120, height: 20))
    editor.string = text
    editor.allowsUndo = true
    editor.delegate = editor
    return editor
  }

  override func cut(_ sender: Any?) { ran.append("cut") }
  override func copy(_ sender: Any?) { ran.append("copy") }
  override func paste(_ sender: Any?) { ran.append("paste") }
  func undoManager(for view: NSTextView) -> UndoManager? {
    sharesWindowUndoManager ? window?.undoManager : ownUndoManager
  }

  func takeRan() -> [String] {
    defer { ran = [] }
    return ran
  }
}

extension Harness {
  /// A key-down as AppKit delivers it to route A in `window`.
  private func keyDown(_ characters: String, code: UInt16, _ flags: NSEvent.ModifierFlags, in window: NSWindow,
                       isRepeat: Bool = false) -> NSEvent {
    NSEvent.keyEvent(with: .keyDown, location: .zero, modifierFlags: flags, timestamp: 0,
                     windowNumber: window.windowNumber, context: nil, characters: characters,
                     charactersIgnoringModifiers: characters, isARepeat: isRepeat, keyCode: code)!
  }

  /// With a field editor first responder, ⌘A ⌘X ⌘C ⌘V ⌘Z ⇧⌘Z act on it and are consumed on both routes, and no
  /// command reaches the document; every other key goes on. The same with the field in a popover's window, a child of
  /// the editor's (the Length menu's Custom…). Each check uses a router of its own: the repeat filter reads the clock.
  func checkTextKeys() {
    let shell = ShellStub()
    let state = ChordLabState(sendCommand: { tag, data in shell.receive(tag: tag, data: data) },
                              mouseButtonsDown: { false }, clipboardToken: "doc-1", defaults: MemoryDefaults(),
                              followDismissals: FollowDismissals())
    state.applySnapshot(json: data("snapshot-tracks.json"))
    shell.clear()

    func offscreenWindow() -> NSWindow {
      let window = NSWindow(contentRect: CGRect(x: -30000, y: -30000, width: 300, height: 100),
                            styleMask: [.borderless], backing: .buffered, defer: false)
      window.isReleasedWhenClosed = false
      window.contentView = NSView(frame: CGRect(x: 0, y: 0, width: 300, height: 100))
      return window
    }
    let window = offscreenWindow()
    let view = NSView(frame: CGRect(x: 0, y: 0, width: 200, height: 100))   // the editor's; the host's is the rest
    window.contentView!.addSubview(view)
    check(keyDown("a", code: 0, .command, in: window).window === window, "route A's events name their window")

    /// The same press on either route, on a fresh router that owns the keyboard.
    typealias Press = (String, (EditorKeyRouter) -> Bool)
    func presses(_ c: String, code: UInt16, vk: Int, _ flags: NSEvent.ModifierFlags, in target: NSWindow) -> [Press] {
      [("route A", { $0.handle(self.keyDown(c, code: code, flags, in: target)) }),
       ("route B", { $0.handle(characters: c, virtualKey: vk, shift: flags.contains(.shift),
                               command: flags.contains(.command), option: flags.contains(.option)) })]
    }
    func withRouter<T>(_ body: (EditorKeyRouter) -> T) -> T {
      let router = EditorKeyRouter(view: view, state: state)
      router.install()
      defer { router.remove() }
      return body(router)
    }

    /// The shortcuts on `editor`, whose events come from `target`.
    func checkShortcuts(_ editor: RecordingFieldEditor, in target: NSWindow, _ place: String) {
      for (route, press) in presses("a", code: 0, vk: 0x41, .command, in: target) {
        editor.setSelectedRange(NSRange(location: 2, length: 0))
        let consumed = withRouter(press)
        check(consumed && editor.selectedRange() == NSRange(location: 0, length: 5),
              "\(place), \(route): ⌘A is consumed and selects the field's text (\(consumed), \(editor.selectedRange()))")
      }
      for (c, code, vk, name) in [("x", UInt16(7), 0x58, "cut"), ("c", 8, 0x43, "copy"), ("v", 9, 0x56, "paste")] {
        for (route, press) in presses(c, code: code, vk: vk, .command, in: target) {
          editor.selectAll(nil)
          let consumed = withRouter(press)
          let ran = editor.takeRan()
          check(consumed && ran == [name], "\(place), \(route): ⌘\(c) is consumed and runs \(name) (\(consumed), \(ran))")
        }
      }
      for (c, code, vk) in [("x", UInt16(7), 0x58), ("c", 8, 0x43)] {
        for (route, press) in presses(c, code: code, vk: vk, .command, in: target) {
          editor.setSelectedRange(NSRange(location: 2, length: 0))
          let consumed = withRouter(press)
          let ran = editor.takeRan()
          check(consumed && ran.isEmpty,
                "\(place), \(route): ⌘\(c) with no text selected is consumed and leaves the clipboard (\(consumed), \(ran))")
        }
      }
      let undos = presses("z", code: 6, vk: 0x5A, .command, in: target)
      let redos = presses("z", code: 6, vk: 0x5A, [.command, .shift], in: target)
      for (undo, redo) in zip(undos, redos) {
        editor.setSelectedRange(NSRange(location: 5, length: 0))
        editor.insertText("!", replacementRange: editor.selectedRange())
        editor.breakUndoCoalescing()
        let undone = withRouter(undo.1)
        let afterUndo = editor.string
        let redone = withRouter(redo.1)
        check(undone && afterUndo == "Verse", "\(place), \(undo.0): ⌘Z undoes the typing (\(undone), \(afterUndo))")
        check(redone && editor.string == "Verse!", "\(place), \(undo.0): ⇧⌘Z redoes it (\(redone), \(editor.string))")
        editor.string = "Verse"
        editor.undoManager?.removeAllActions()
      }
      // Nothing left to undo: still ours.
      for (route, press) in undos {
        let consumed = withRouter(press)
        check(consumed && editor.string == "Verse", "\(place), \(route): ⌘Z with nothing to undo is consumed")
      }
      // Every other key goes on: typing, a digit, Return, Escape, an arrow, Delete, ⌘D, ⇧⌘A.
      let others: [(String, String, UInt16, Int, NSEvent.ModifierFlags)] = [
        ("k", "k", 40, 0x4B, []), ("3", "3", 20, 0x33, []), ("Return", "\r", 36, 0x0D, []),
        ("Escape", "\u{1B}", 53, 0x1B, []), ("←", "\u{F702}", 123, 0x25, []), ("Delete", "\u{7F}", 51, 0x08, []),
        ("⌘D", "d", 2, 0x44, .command), ("⇧⌘A", "a", 0, 0x41, [.command, .shift]),
      ]
      for (name, c, code, vk, flags) in others {
        for (route, press) in presses(c, code: code, vk: vk, flags, in: target) {
          let consumed = withRouter(press)
          check(!consumed && editor.string == "Verse" && editor.takeRan().isEmpty, "\(place), \(route): \(name) goes on")
        }
      }
      check(shell.sent.isEmpty, "\(place): no command reached the document (\(shell.sent.count) sent)")
    }

    // 1. A rename: the field is in the editor's view.
    let name = RecordingFieldEditor.make("Verse")
    view.addSubview(name)
    state.editingText = true
    check(window.makeFirstResponder(name), "the name's field editor is first responder")
    checkShortcuts(name, in: window, "rename")

    // 2. One press through both routes, and its autorepeat, paste once; the release is answered as the press was.
    name.selectAll(nil)
    let press = presses("v", code: 9, vk: 0x56, .command, in: window)
    let (both, up) = withRouter { router -> ([Bool], Bool) in
      let repeated = self.keyDown("v", code: 9, .command, in: window, isRepeat: true)
      return ([press[0].1(router), press[1].1(router), router.handle(repeated)],
              router.keyUp(characters: "v", virtualKey: 0x56, shift: false, command: true, option: false))
    }
    let pasted = name.takeRan()
    check(both == [true, true, true] && up && pasted == ["paste"],
          "⌘V through both routes and repeated is consumed each time and pastes once (\(both), \(up), \(pasted))")

    // An undo manager shared with the window may hold the host's actions: ⌘Z leaves it alone.
    final class HostDocument { var undone = false }
    let hostDocument = HostDocument()
    name.sharesWindowUndoManager = true
    window.undoManager?.registerUndo(withTarget: hostDocument) { $0.undone = true }
    let undo = presses("z", code: 6, vk: 0x5A, .command, in: window)
    let undoConsumed = undo.map { withRouter($0.1) }
    check(window.undoManager?.canUndo == true && undoConsumed == [true, true] && !hostDocument.undone,
          "⌘Z is consumed and never runs an undo registered with the window (\(undoConsumed), \(hostDocument.undone))")
    window.undoManager?.removeAllActions()
    name.sharesWindowUndoManager = false

    // 3. Following: the host keeps every key, as `LinkKeys` says.
    state.applyLinkState(json: followingChordsOfA())
    shell.clear()
    for (route, press) in presses("x", code: 7, vk: 0x58, .command, in: window) {
      state.editingText = true
      name.selectAll(nil)
      let consumed = withRouter(press)
      check(!consumed && name.takeRan().isEmpty, "following, \(route): ⌘X goes to the host")
    }
    state.applyLinkState(json: json("link-state-follower.json") { $0["following"] = NSNull() })
    shell.clear()

    // 4. The field is not there yet (the rename has just opened): consumed all the same, and nothing is cut.
    window.makeFirstResponder(nil)
    state.editingText = true
    for (route, press) in presses("x", code: 7, vk: 0x58, .command, in: window) {
      let consumed = withRouter(press)
      check(consumed && name.takeRan().isEmpty && shell.sent.isEmpty, "no field yet, \(route): ⌘X is consumed, nothing cut")
    }
    state.editingText = false
    name.removeFromSuperview()

    // 5. The host's own text field beside the editor, in the same window: its keys stay the host's.
    let hosts = RecordingFieldEditor.make("Verse")
    window.contentView!.addSubview(hosts)
    window.makeFirstResponder(hosts)
    for (route, press) in presses("x", code: 7, vk: 0x58, .command, in: window) {
      hosts.selectAll(nil)
      let consumed = withRouter(press)
      check(!consumed && hosts.takeRan().isEmpty && shell.sent.isEmpty, "the host's field, \(route): ⌘X goes to the host")
    }
    window.makeFirstResponder(nil)
    hosts.removeFromSuperview()

    // 6. The Custom length popover: the field is in a child window, which AppKit names in the events when it is key.
    let popover = offscreenWindow()
    let length = RecordingFieldEditor.make("Verse")
    popover.contentView!.addSubview(length)
    window.addChildWindow(popover, ordered: .above)
    popover.makeFirstResponder(length)
    state.editingText = true
    checkShortcuts(length, in: popover, "popover")
    // The popover is not key, as in a host whose plug-in window keeps the keys: the events name the editor's window.
    length.selectAll(nil)
    for (route, press) in presses("x", code: 7, vk: 0x58, .command, in: window) {
      let consumed = withRouter(press)
      let ran = length.takeRan()
      check(consumed && ran == ["cut"], "popover, keys to the editor's window, \(route): ⌘X cuts in the field (\(consumed), \(ran))")
    }
    // Another window's keys are never ours, whatever is edited here.
    let stranger = offscreenWindow()
    let strangers = withRouter { $0.handle(self.keyDown("x", code: 7, .command, in: stranger)) }
    check(!strangers && length.takeRan().isEmpty, "another window's ⌘X goes on")
    state.editingText = false
    window.removeChildWindow(popover)

    // The popover's real content, SwiftUI's own field and field editor (⌘X, ⌘C and ⌘V would use the pasteboard).
    length.removeFromSuperview()
    let host = NSHostingView(rootView: CustomLengthView(initial: 2.5) { _ in }.environmentObject(state))
    host.frame = popover.contentView!.bounds
    popover.contentView!.addSubview(host)
    window.addChildWindow(popover, ordered: .above)
    let deadline = Date().addingTimeInterval(10)
    func textField(in view: NSView) -> NSTextField? {
      (view as? NSTextField).flatMap { $0.isEditable ? $0 : nil }
        ?? view.subviews.lazy.compactMap { textField(in: $0) }.first
    }
    while !(popover.firstResponder is NSTextView) && Date() < deadline {
      host.layoutSubtreeIfNeeded()
      RunLoop.main.run(until: Date().addingTimeInterval(0.03))
      if let field = textField(in: host), field.stringValue == "2.5" { popover.makeFirstResponder(field) }
    }
    if let real = popover.firstResponder as? NSTextView {
      for (route, press) in presses("a", code: 0, vk: 0x41, .command, in: popover) {
        real.setSelectedRange(NSRange(location: 1, length: 0))
        let consumed = withRouter(press)
        check(consumed && real.selectedRange() == NSRange(location: 0, length: 3),
              "SwiftUI's field, \(route): ⌘A selects its text (\(consumed), \(real.selectedRange()))")
      }
      for (route, press) in presses("z", code: 6, vk: 0x5A, .command, in: popover) {
        real.selectAll(nil)
        real.insertText("3", replacementRange: real.selectedRange())
        let typed = real.string
        let consumed = withRouter(press)
        check(consumed && typed == "3" && real.string == "2.5",
              "SwiftUI's field, \(route): ⌘Z undoes the typing (\(consumed), \(typed), \(real.string))")
      }
    } else {
      check(false, "the custom length's field took the focus")
    }
    window.removeChildWindow(popover)
    host.removeFromSuperview()
    drainMainQueue("the custom length closed")
    state.editingText = false
    shell.clear()

    // 7. Nothing edited: ⌘A is the strip's again.
    let selects = withRouter { $0.handle(self.keyDown("a", code: 0, .command, in: window)) }
    check(selects && !shell.sent.isEmpty, "with no text edited ⌘A selects the chords (\(selects), \(shell.sent.count) sent)")
    for w in [popover, window, stranger] { w.close() }
  }
}
