import Foundation

/// The two fit commands as the engine's dictionaries (json_api.h; fit design F7, F8). Pure: `ChordLabState` sends
/// them through its one sender, which adds the lineage.
///
/// Depends on nothing but Foundation; unit-tested by the `ChordLabUICore` package
/// (Tests/ChordLabUICoreTests/FitCommandsTests.swift).
enum FitCommands {
  /// `replaceChord`: event `id` takes the chord `root`/`type` (its voicing returns to automatic; one undo step).
  static func replaceChord(id: Int, root: Int, type: String) -> [String: Any] {
    ["cmd": "replaceChord", "id": id, "root": root, "type": type]
  }

  /// `setFitTarget`: `trackId` nil clears (JSON null, and no `eventId`, which the engine does not read beside
  /// null); `eventId` nil opens by the engine's rule, a value steps to that chord.
  static func setFitTarget(trackId: Int?, eventId: Int? = nil) -> [String: Any] {
    guard let trackId else { return ["cmd": "setFitTarget", "trackId": NSNull()] }
    var command: [String: Any] = ["cmd": "setFitTarget", "trackId": trackId]
    if let eventId { command["eventId"] = eventId }
    return command
  }
}
