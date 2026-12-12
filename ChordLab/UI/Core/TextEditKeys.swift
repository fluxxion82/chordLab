import Foundation

/// What an editing shortcut does to the text field being edited (`EditorKeyRouter` applies it to the field editor).
enum TextEditAction: Equatable {
  case selectAll, cut, copy, paste, undo, redo
}

/// The editing shortcuts while text is edited (a section or track name, a custom length): ⌘A, ⌘X, ⌘C, ⌘V, ⌘Z and
/// ⇧⌘Z act on that field. An AppKit text view does nothing with them on its own: it relies on the application's Edit
/// menu to send it `selectAll:`, `cut:` and so on. In a plug-in that menu is the host's and acts on the host's document
/// (Live 12: ⌘A while a section was renamed selected every Session clip slot), or there is none (the app). So the
/// editor takes these keys itself. Every other key (typing, Return, Escape, the arrows, ⌘D) is nil: not ours while
/// text is edited, it goes on as it always did. The keys are `KeyCommandMap`'s, so a shortcut is spelled in one place.
/// While the instance follows another ChordLab's lane the panel takes no key and these are nil too (`LinkKeys`).
enum TextEditKeys {
  static func action(for input: KeyInput, editing: Bool, following: Bool) -> TextEditAction? {
    guard editing, let command = LinkKeys.command(for: input, target: .chords, following: following) else { return nil }
    switch command {
    case .selectAll: return .selectAll
    case .cut: return .cut
    case .copy: return .copy
    case .paste: return .paste
    case .undo: return .undo
    case .redo: return .redo
    case .duplicate, .deleteSelection, .appendSuggestion, .nudge: return nil   // no text action
    }
  }
}
