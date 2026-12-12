import XCTest
@testable import ChordLabUICore

/// Which keys act on the text being edited (UI/Core/TextEditKeys.swift).
final class TextEditKeysTests: XCTestCase {
  private func key(_ k: KeyInput.Key, command: Bool = false, shift: Bool = false, option: Bool = false,
                   control: Bool = false) -> KeyInput {
    KeyInput(key: k, command: command, shift: shift, option: option, control: control)
  }

  private func editing(_ input: KeyInput) -> TextEditAction? {
    TextEditKeys.action(for: input, editing: true, following: false)
  }

  private let shortcuts: [(KeyInput, TextEditAction)] = [
    (KeyInput(key: .character("a"), command: true), .selectAll),
    (KeyInput(key: .character("x"), command: true), .cut),
    (KeyInput(key: .character("c"), command: true), .copy),
    (KeyInput(key: .character("v"), command: true), .paste),
    (KeyInput(key: .character("z"), command: true), .undo),
    (KeyInput(key: .character("z"), command: true, shift: true), .redo),
  ]

  func testTheEditingShortcutsActOnTheTextBeingEdited() {
    for (input, action) in shortcuts { XCTAssertEqual(editing(input), action, "\(input)") }
  }

  /// Caps Lock, or Shift on one route, gives the capital letter.
  func testCapitalLettersAreTheSameShortcuts() {
    XCTAssertEqual(editing(key(.character("A"), command: true)), .selectAll)
    XCTAssertEqual(editing(key(.character("Z"), command: true)), .undo)
    XCTAssertEqual(editing(key(.character("Z"), command: true, shift: true)), .redo)
  }

  /// Both routes' key-downs read as the same shortcut.
  func testBothRoutesGiveTheShortcut() {
    XCTAssertEqual(editing(KeyInput(key: .init(macKeyCode: 7, charactersIgnoringModifiers: "x"), command: true)), .cut)
    XCTAssertEqual(editing(KeyInput(characters: "x", virtualKey: 0x58, shift: false, command: true, option: false,
                                    control: false)), .cut)
  }

  func testNothingIsATextActionWhileNoTextIsEdited() {
    for (input, _) in shortcuts {
      XCTAssertNil(TextEditKeys.action(for: input, editing: false, following: false), "\(input)")
    }
  }

  /// The follower's panel takes no key (`LinkKeys`): the host keeps these too.
  func testNothingIsATextActionWhileFollowing() {
    for (input, _) in shortcuts {
      XCTAssertNil(TextEditKeys.action(for: input, editing: true, following: true), "\(input)")
    }
  }

  /// The field takes these from AppKit as before: typing (digits included), Space, the deletes, Return, Escape, Tab
  /// and the arrows.
  func testPlainKeysAreNotTextActions() {
    let plain: [KeyInput.Key] = [.character("a"), .character("x"), .character("z"), .character("3"), .character(" "),
                                 .character("\r"), .character("\u{1B}"), .character("\t"), .delete, .forwardDelete,
                                 .arrow(.left), .arrow(.right), .arrow(.up), .arrow(.down), .other]
    for k in plain {
      XCTAssertNil(editing(key(k)), "\(k)")
      XCTAssertNil(editing(key(k, shift: true)), "⇧ \(k)")
    }
  }

  /// Anything but the six exact shortcuts: ⇧, ⌥ or ⌃ added, ⌘D (a chord and note command, no text action), other ⌘
  /// keys, ⌘ with a delete key or an arrow.
  func testOtherCommandKeysAreNotTextActions() {
    for c in "axcv" as String { XCTAssertNil(editing(key(.character(c), command: true, shift: true)), "⇧⌘\(c)") }
    for c in "axcvz" as String {
      XCTAssertNil(editing(key(.character(c), command: true, option: true)), "⌥⌘\(c)")
      XCTAssertNil(editing(key(.character(c), command: true, control: true)), "⌃⌘\(c)")
      XCTAssertNil(editing(key(.character(c), control: true)), "⌃\(c)")
      XCTAssertNil(editing(key(.character(c), option: true)), "⌥\(c)")
    }
    for c in "ds1q" as String { XCTAssertNil(editing(key(.character(c), command: true)), "⌘\(c)") }
    for k in [KeyInput.Key.delete, .forwardDelete, .arrow(.left), .arrow(.up)] {
      XCTAssertNil(editing(key(k, command: true)), "⌘ \(k)")
    }
  }
}
