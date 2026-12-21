import Foundation

/// What may leave the editor while this instance follows another ChordLab's lane (per-track instruments plan section
/// 5). The editor's document is hidden behind the follower's panel, kept but not played; a callback the editor left
/// outstanding when the panel appeared (a context-menu choice, a rename field losing focus, a deferred send) must not
/// edit it or sound it. So `ChordLabState`'s one sender asks this before every editor command (`kMsgTagCommand`) and
/// every preview message (`kMsgTagPreview`):
/// - commands: only `commandsWhileFollowing` pass, the panel's own: `setMidiThru` (its Thru switch), and the
///   clearing form of `setFitTarget` (its `trackId` is JSON null: an editor that enters follower mode with a fit list
///   open must still be able to close it, fit design F12); every other command, edits, selections, the transport switches and the key hint's flag among them, stays in the editor;
/// - previews: no start (`"on": true`) passes; stops (`"on": false`) and extends pass, so a hold that was sounding
///   when the panel appeared still ends.
/// - holds: no new one starts (`allowsHold`): the state asks before the preview book changes, so a press the editor
///   left outstanding records nothing (no held cell, no keep-alive, nothing for its release or Record to act on); a
///   hold begun before following still ends with its stop.
/// - preset suggestions: no query is asked or drawn (`allowsSuggestionQuery`).
/// Not gated, because the panel needs them or they do not touch the document: Panic, the snapshot request, the link
/// messages, the heard group's clear, and an export request (it only reads the document).
///
/// Keys are `LinkKeys`' (while following, every key goes to the host).
///
/// Depends on nothing but Foundation; unit-tested by the `ChordLabUICore` package
/// (Tests/ChordLabUICoreTests/LinkGateTests.swift).
enum LinkGate {
  /// The commands that pass while following, by their `cmd`.
  static let commandsWhileFollowing: Set<String> = ["setMidiThru"]

  /// Whether the command `fields` (with its `cmd`) may be sent.
  static func allowsCommand(_ fields: [String: Any], following: Bool) -> Bool {
    guard following else { return true }
    guard let name = fields["cmd"] as? String else { return false }
    if name == "setFitTarget" { return fields["trackId"] is NSNull }
    return commandsWhileFollowing.contains(name)
  }

  /// Whether the preview message `fields` may be sent: anything but a start while following.
  static func allowsPreview(_ fields: [String: Any], following: Bool) -> Bool {
    guard following else { return true }
    return (fields["on"] as? Bool) != true
  }

  /// Whether a new hold (a palette cell, a key of the roll's keyboard, a roll note, a one-shot) may start.
  static func allowsHold(following: Bool) -> Bool {
    !following
  }

  /// Whether the open Presets list may ask which presets follow its place (presets that follow D19): not while
  /// following (the list belongs to the hidden editor; the query only reads the document, but nothing it answers could
  /// be loaded).
  static func allowsSuggestionQuery(following: Bool) -> Bool {
    !following
  }
}
