import Foundation

/// A press on a fit row, as it was when the button went down (fit design F11): which list it was made on, what it
/// sounds and which press it is. Compared with the list showing at the release.
struct FitPress: Equatable {
  /// The preview owner's id: "fit-<eventId>-<root>/<type>", so the same chord on another target is another press.
  let previewId: String
  let trackId: Int
  let eventId: Int
  let rowId: String
  /// The document lineage (`clipboardToken`) the list belonged to.
  let lineage: String
  /// The press's token (fit design F11): the preview book's id of the hold this press started, unique per press and
  /// never reused (pressing the same row twice gives two tokens). The row's mouse view keeps it and hands it back
  /// with the release or cancel it reports, so a late release from one press never ends or commits another.
  let token: Int
}

/// The list a fit row was drawn for (fit design F11): its track, its target and the document lineage at the render.
/// A row's mouse view carries it into the press call, because an AppKit view can still hold the callback of an
/// earlier render after a step has changed the list inline; `FitModel.pressStarts` refuses such a press.
struct FitRenderedList: Equatable {
  let trackId: Int
  let eventId: Int
  /// The document lineage (`clipboardToken`) when the row was drawn.
  let lineage: String
}

/// What a press on a fit row does when it ends (fit design F11).
enum FitPressOutcome: Equatable { case replace, none }

/// Everything the fit popover decides that is not drawing (fit design F1, F6, F10, F11, F12): the title and
/// counts, the tap rule that replaces a chord, the stale-list check and the reason text.
///
/// Depends on nothing but Foundation; unit-tested by the `ChordLabUICore` package
/// (Tests/ChordLabUICoreTests/FitModelTests.swift).
enum FitModel {
  /// A release sooner than this after the press is a click: the shared rule's limit (`PressRelease.quickClickSeconds`).
  static let clickSeconds = PressRelease.quickClickSeconds

  /// The meter's lit steps for a fit score (F6): 0 for a fit of 0 or less, else one step per 20 rounded up, 1...5.
  static func meterSteps(fit: Int) -> Int {
    guard fit > 0 else { return 0 }
    return min(5, (fit + 19) / 20)
  }

  /// Whether Fit can open on `track` (F1): it has at least one active note.
  static func isAvailable(track: TrackJSON?) -> Bool {
    guard let notes = track?.notes else { return false }
    return notes.active.prefix(notes.count).contains(true)
  }

  /// "Draw notes first" when Fit cannot open on `track`, nil when it can.
  static func help(track: TrackJSON?) -> String? {
    isAvailable(track: track) ? nil : "Draw notes first"
  }

  /// "Fit chords · Lead · Am in bar 3": the track's name, the target chord's symbol (glyphs) and the bar its start
  /// tick lies in. The tick is the chord's playback boundary (`EventJSON.playTicks`, as the roll's ribbon reads
  /// it), else its start beat in ticks; the bar is that tick over `barTicksOrDefault`, plus 1. A target that is not
  /// among the events leaves out the chord part.
  static func title(_ fit: FitJSON, in snapshot: Snapshot) -> String {
    var parts = ["Fit chords", snapshot.track(id: fit.trackId)?.name ?? "Track"]
    if let event = snapshot.events.first(where: { $0.id == fit.eventId }) {
      let start = startTick(of: event, ticksPerBeat: snapshot.ticksPerBeatOrDefault)
      let bar = max(0, start) / max(1, snapshot.barTicksOrDefault) + 1
      parts.append("\(ChordSymbol.glyphs(event.symbol)) in bar \(bar)")
    }
    return parts.joined(separator: " · ")
  }

  /// The tick a fit target starts at (fit design F10), the one source the title's bar and the roll's sideways reveal
  /// both read: the chord's playback boundary (`EventJSON.playTicks`' lower bound, as the roll's ribbon draws it),
  /// else its start beat in ticks, rounded.
  static func startTick(of event: EventJSON, ticksPerBeat: Int) -> Int {
    event.playTicks(ticksPerBeat: ticksPerBeat)?.lowerBound
      ?? Int((event.startBeat * Double(max(1, ticksPerBeat))).rounded())
  }

  /// "2 of 4": the target's place among `targets`, the chords that have notes. Empty when it is not among them.
  static func position(_ fit: FitJSON) -> String {
    guard let index = fit.targets.firstIndex(of: fit.eventId) else { return "" }
    return "\(index + 1) of \(fit.targets.count)"
  }

  /// "3 notes", "1 note" or "3 selected notes"; nil when no note counts (the list then shows its empty text).
  static func countLine(_ fit: FitJSON) -> String? {
    guard fit.noteCount > 0 else { return nil }
    let noun = fit.noteCount == 1 ? "note" : "notes"
    return fit.selectedOnly ? "\(fit.noteCount) selected \(noun)" : "\(fit.noteCount) \(noun)"
  }

  /// The target `delta` steps along `targets`, nil past either end or when the target is not in `targets`.
  static func step(_ fit: FitJSON, by delta: Int) -> Int? {
    guard let index = fit.targets.firstIndex(of: fit.eventId) else { return nil }
    let (next, overflow) = index.addingReportingOverflow(delta)
    guard !overflow, fit.targets.indices.contains(next) else { return nil }
    return fit.targets[next]
  }

  /// The preview owner's id of `row` on `fit`'s target: "fit-<eventId>-<rowId>" (the row draws pressed while it holds).
  static func previewId(row: FitRowJSON, in fit: FitJSON) -> String {
    "fit-\(fit.eventId)-\(row.id)"
  }

  /// The press for `row` of `fit` under `lineage`, whose preview is the hold `token` (fit design F11: the token is
  /// that hold's id, unique per press).
  static func press(row: FitRowJSON, in fit: FitJSON, lineage: String, token: Int) -> FitPress {
    FitPress(previewId: previewId(row: row, in: fit), trackId: fit.trackId, eventId: fit.eventId, rowId: row.id,
             lineage: lineage, token: token)
  }

  /// Whether a press on row `rowId`, drawn for the list `rendered`, may start on the list showing now (fit design
  /// F11): only when the list is wanted, `fit` is the list the row was drawn for (same track and target), the
  /// document lineage is unchanged, and `fit` still holds a row with that id. A row view still holding an earlier
  /// render's callback after a step (or a document switch) therefore starts nothing, so a candidate present in both
  /// lists can never replace the new target's chord.
  static func pressStarts(rowId: String, rendered: FitRenderedList, on fit: FitJSON?, lineage: String,
                          wanted: Bool) -> Bool {
    guard wanted, let fit, lineage == rendered.lineage, fit.trackId == rendered.trackId,
          fit.eventId == rendered.eventId else { return false }
    return fit.rows.contains { $0.id == rowId }
  }

  /// `.replace` only for a button-up sooner than `clickSeconds`, on a press whose list is still the one showing
  /// (`fit` has its track and target and still holds its row, and `lineage` is unchanged), for a row that is not
  /// the current chord. Everything else, a drag off the row included, is `.none`.
  static func outcome(of release: PressRelease, press: FitPress, fit: FitJSON?, lineage: String) -> FitPressOutcome {
    guard release.isQuickClick, lineage == press.lineage,
          let fit, fit.trackId == press.trackId, fit.eventId == press.eventId,
          let row = fit.rows.first(where: { $0.id == press.rowId }), !row.now else { return .none }
    return .replace
  }

  /// Whether a snapshot's fit list is one this editor did not ask for (F12): it carries a list while the editor
  /// neither shows nor awaits one. The editor then clears the engine's target.
  static func isStale(snapshotHasFit: Bool, wanted: Bool) -> Bool {
    snapshotHasFit && !wanted
  }

  /// A reason sentence for display: `HarmonyText.sentenceGlyphs`, then every whole token that is one or two of b
  /// and # followed by one or two digits ("b6", "#11", "bb7") through `ChordSymbol.glyphs`. A token runs between
  /// characters that are not letters, digits, b or #.
  static func display(_ sentence: String) -> String {
    var out = ""
    var token = ""
    func flush() {
      out += isDegreeToken(token) ? ChordSymbol.glyphs(token) : token
      token = ""
    }
    for character in HarmonyText.sentenceGlyphs(sentence) {
      if character.isLetter || character.isNumber || character == "#" { token.append(character) } else {
        flush()
        out.append(character)
      }
    }
    flush()
    return out
  }

  /// Whether `token` is one or two of b and # then one or two ASCII digits, and nothing else.
  private static func isDegreeToken(_ token: String) -> Bool {
    let marks = token.prefix { $0 == "b" || $0 == "#" }
    let digits = token.dropFirst(marks.count)
    return (1...2).contains(marks.count) && (1...2).contains(digits.count)
      && digits.allSatisfy { ("0"..."9").contains($0) }
  }
}
