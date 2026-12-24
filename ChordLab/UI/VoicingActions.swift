import Foundation

/// What the controls of the voicing popover (`VoicingPopoverView`) and of the block menu's Inversion, Octave and Auto
/// voicing (`SequenceBarView`) do (move a note design M11, M12); the render harness calls the same functions. Each sends
/// one command, one undo step, through `ChordLabState.sendVoicing`, which plays the chord once when it was applied.
///
/// `drawn` is the document lineage (`ChordLabState.clipboardToken`) read when the control was drawn or the menu built;
/// an action whose `drawn` is no longer the state's lineage does nothing, so a menu or popover left open over a set the
/// host has since replaced cannot edit a chord of the new set that happens to reuse the id.
enum VoicingActions {
  /// Opens the voicing popover on chord `eventId` (the block's badge, the block menu's "Voicing…"): selects the chord
  /// alone unless it is in the selection, and returns the opening to show, which keeps `drawn` for the popover's own
  /// controls; nil, and nothing to show, when `drawn` is not the state's lineage, before or after the selection
  /// (`VoicingOpening.make`).
  @MainActor static func open(eventId: Int, drawn: String, state: ChordLabState) -> VoicingOpening? {
    VoicingOpening.make(eventId: eventId, drawn: drawn, current: { state.clipboardToken }, select: {
      guard state.snapshot?.selection.contains(eventId) != true else { return }
      state.targetChords()
      state.select(StripSelection(ids: [eventId], anchor: eventId))
    })
  }

  /// The note of `row` one octave up or down. Nothing when the note, as the snapshot shows it now, is already as far
  /// that way as it goes, or is gone (its button is disabled then), or when the chord has changed since `row` was drawn
  /// so that its tone is another note (`VoicingRows.current`).
  @MainActor static func move(_ row: VoicingRow, up: Bool, eventId: Int, drawn: String, state: ChordLabState) {
    guard let event = state.snapshot?.events.first(where: { $0.id == eventId }),
          let now = VoicingRows.current(row, in: event),
          up ? now.canMoveUp : now.canMoveDown else { return }
    send(VoicingRows.command(eventId: eventId, row: row, up: up), eventId: eventId, drawn: drawn, state: state)
  }

  @MainActor static func setInversion(_ inversion: Int, eventId: Int, drawn: String, state: ChordLabState) {
    send(["cmd": "setInversion", "id": eventId, "inversion": inversion], eventId: eventId, drawn: drawn, state: state)
  }

  @MainActor static func setOctave(_ octave: Int, eventId: Int, drawn: String, state: ChordLabState) {
    send(["cmd": "setOctave", "id": eventId, "octave": octave], eventId: eventId, drawn: drawn, state: state)
  }

  /// Auto: drops the chord's manual voicing (`resetVoicing`).
  @MainActor static func auto(eventId: Int, drawn: String, state: ChordLabState) {
    send(["cmd": "resetVoicing", "id": eventId], eventId: eventId, drawn: drawn, state: state)
  }

  @MainActor private static func send(_ command: [String: Any], eventId: Int, drawn: String, state: ChordLabState) {
    guard drawn == state.clipboardToken else { return }
    state.sendVoicing(command, eventId: eventId)
  }
}
