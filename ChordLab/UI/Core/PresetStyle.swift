import Foundation

/// How a clicked preset is loaded (plan P4, P7): appended after the last chord, or replacing the chords and
/// sections. The raw values are the wire names of `loadPreset {id, mode}`. UI-only choice, remembered across
/// sessions: every view that reads it declares
/// `@AppStorage(PresetLoadMode.storageKey) private var mode = PresetLoadMode.defaultMode`.
enum PresetLoadMode: String, CaseIterable, Identifiable {
  case append, replace
  static let storageKey = "chordlab.presetLoadMode"
  /// What a fresh install does: add to the end, which never loses work.
  static let defaultMode: PresetLoadMode = .append
  var id: String { rawValue }
  var title: String {
    switch self {
    case .append: return "Add to end"
    case .replace: return "Replace progression"
    }
  }

  /// The segmented control's title (plan Task 20): Replace reads "Replace progression and notes" while any track has
  /// notes (`PresetStyle.tracksHaveNotes`), since replacing the progression also drops the notes anchored to it;
  /// otherwise `title`.
  func title(tracksHaveNotes: Bool) -> String {
    self == .replace && tracksHaveNotes ? "Replace progression and notes" : title
  }
}

/// One genre heading of the Presets popover and its presets, in the snapshot's (the engine table's) order.
struct PresetGroup: Equatable, Identifiable {
  let genre: String
  let presets: [PresetJSON]
  var id: String { genre }
}

/// One section of the Presets popover: an optional title (nil for the plain grouping before a project key is known),
/// an optional caption line under it, and the genre groups in table order.
struct PresetSection: Equatable, Identifiable {
  let id: String
  let title: String?
  let caption: String?
  let groups: [PresetGroup]
}

/// The Presets popover's text and grouping (plan P7). Nothing here computes theory: the numerals, the
/// tonality and `fits` are the snapshot's.
enum PresetStyle {
  /// The presets grouped by `genre` (compared exactly), groups in order of each genre's first appearance,
  /// presets within a group in their original order.
  static func groups(_ presets: [PresetJSON]) -> [PresetGroup] {
    var order: [String] = []
    var byGenre: [String: [PresetJSON]] = [:]
    for preset in presets {
      if byGenre[preset.genre] == nil { order.append(preset.genre) }
      byGenre[preset.genre, default: []].append(preset)
    }
    return order.map { PresetGroup(genre: $0, presets: byGenre[$0] ?? []) }
  }

  /// The popover's sections. Without `keyName` (no project key yet) one untitled section with today's genre
  /// grouping. With it: first the presets that fit (`fits`, `Any` included), titled "For major keys like C Major" /
  /// "For minor keys like D♯ Phrygian" (the kind is the Major or Minor tonality the fitting presets share; "For this
  /// key" when none is Major or Minor, or they disagree); then one section per tonality among the presets that do not
  /// fit, in order of first appearance ("Written for major keys" / "minor keys" / "other keys"), each with a caption (they load on the project tonic, `tonicName`, with their own chord qualities). A tonality the UI does not know is titled by its own lowercased name ("Written for modal keys"; "other" when empty), one section per distinct value.
  /// Empty sections are left out; genre groups inside follow `groups`.
  static func sections(_ presets: [PresetJSON], keyName: String?, tonicName: String = "") -> [PresetSection] {
    guard let keyName else {
      return presets.isEmpty ? [] : [PresetSection(id: "all", title: nil, caption: nil, groups: groups(presets))]
    }
    var result: [PresetSection] = []
    let fitting = presets.filter(\.fits)
    if !fitting.isEmpty {
      let kinds = Set(fitting.compactMap { keyKind($0.tonality) })
      let title = kinds.count == 1 ? "For \(kinds.first!) keys like \(keyName)" : "For this key"
      result.append(PresetSection(id: "fits", title: title, caption: nil, groups: groups(fitting)))
    }
    let others = presets.filter { !$0.fits }
    var order: [String] = []
    for preset in others where !order.contains(preset.tonality.lowercased()) { order.append(preset.tonality.lowercased()) }
    for tonality in order {
      let kind = tonality == "major" || tonality == "minor" ? tonality : (tonality.isEmpty ? "other" : tonality)
      result.append(PresetSection(id: "other-\(tonality)", title: "Written for \(kind) keys",
                                  caption: "They still load transposed to \(tonicName). Some chords may fall outside \(keyName).",
                                  groups: groups(others.filter { $0.tonality.lowercased() == tonality })))
    }
    return result
  }

  /// The row's numerals text: the engine's spelling with its ASCII accidentals as glyphs ("i – ♭VII – ♭VI
  /// – V7"), as every other numeral in the editor is shown.
  static func numerals(_ preset: PresetJSON) -> String { ChordSymbol.glyphs(preset.numerals) }

  /// VoiceOver's label for a row: "Axis, Pop, I – V – vi – IV, written for a major key", with ", does not fit the project key" when it does not fit; "fits any key" for `Any`.
  static func accessibilityLabel(_ preset: PresetJSON) -> String {
    var parts = [preset.name, preset.genre, numerals(preset)]
    if let kind = keyKind(preset.tonality) {
      parts.append("written for a \(kind) key")
    } else if preset.tonality == "Any" {
      parts.append("fits any key")
    }
    if !preset.fits && preset.tonality != "Any" { parts.append("does not fit the project key") }
    return parts.joined(separator: ", ")
  }

  /// Whether any of the snapshot's `tracks` has a note (inactive ones count); false without tracks.
  static func tracksHaveNotes(_ tracks: [TrackJSON]?) -> Bool {
    tracks?.contains { !$0.notes.isEmpty } ?? false
  }

  /// The Presets popover's width (plan Task 20): 360 pt, or 450 while Replace reads "Replace progression and notes"
  /// (`tracksHaveNotes`), because the segmented control gives both segments the longer title's width (two 211-pt
  /// segments measured offscreen) and would overflow 360 pt with its 12-pt padding.
  static func popoverWidth(tracksHaveNotes: Bool) -> CGFloat {
    tracksHaveNotes ? 450 : 360
  }

  /// The command a click sends (`json_api.h`, plan P4).
  static func loadCommand(id: String, mode: PresetLoadMode) -> [String: Any] {
    ["cmd": "loadPreset", "id": id, "mode": mode.rawValue]
  }

  private static func keyKind(_ tonality: String) -> String? {
    switch tonality {
    case "Major": return "major"
    case "Minor": return "minor"
    default: return nil
    }
  }
}

/// What became of a `loadPreset` the popover sent.
enum PresetLoadOutcome: Equatable {
  /// No answer yet.
  case pending
  /// A new snapshot arrived: the popover closes.
  case loaded
  /// The engine answered with an error instead: the popover stays open (the status line shows it).
  case refused
}

/// The snapshot and the error serial (`ChordLabState.errorSerial`, bumped on every reported error) the
/// popover saw just before it sent `loadPreset`, compared with what the state holds afterwards (plan P7).
/// A changed snapshot is a load (a good snapshot also clears the error); a bumped serial while the
/// snapshot did not change is a refusal, even when the error text is the same as before, so a watch never
/// stays armed past its answer and a later unrelated snapshot cannot close the popover.
struct PresetLoadWatch<Value: Equatable> {
  let snapshot: Value?
  let errorSerial: Int

  func outcome(snapshot now: Value?, errorSerial nowSerial: Int) -> PresetLoadOutcome {
    if now != snapshot { return .loaded }
    if nowSerial != errorSerial { return .refused }
    return .pending
  }
}
