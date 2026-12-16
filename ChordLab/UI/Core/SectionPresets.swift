import CoreGraphics
import Foundation

/// Where a section's preset goes (section presets D2, D6): in place of the section's chords, or in a new section just
/// before or just after it. The raw values are the wire names of `loadPresetAtSection {place}` (json_api.h).
enum SectionPlace: String, CaseIterable, Equatable {
  case replace, before, after
}

/// The section a Presets list loads into, taken when the section's menu was built (section presets D8, R3): the
/// section's id, the place, the name the menu showed and the document lineage (`clipboardToken`) it belonged to. A
/// load in between makes it another document, whose section of the same id is not the one the user picked.
struct SectionPresetTarget: Equatable {
  let sectionId: Int
  let place: SectionPlace
  /// The name as the menu showed it (the heading reads the section's current name from the snapshot).
  let name: String
  let lineage: String
}

/// One presentation of the targeted Presets list (R11): its target and a serial unique to that opening, so a late
/// dismissal or row action of an earlier presentation never closes or loads through a later one. Identified by the
/// serial: the span's popover presents one opening and keys its content by it.
struct SectionPresetsShown: Equatable, Identifiable {
  let target: SectionPresetTarget
  let serial: Int
  var id: Int { serial }
}

/// The section menu's preset items and the targeted Presets list (section presets D7–D9, R3, R11–R13): the titles, the
/// heading, whether a section's chords own notes, whether a target is still current, and the command. `ChordLabState`
/// passes the editor's state in and sends what comes out; the views only show it.
///
/// Depends on nothing but Foundation, CoreGraphics and the snapshot's types; unit-tested by the `ChordLabUICore`
/// package (Tests/ChordLabUICoreTests/SectionPresetsTests.swift).
enum SectionPresets {
  /// The targeted list's width: the Presets popover's own width without the long picker title (`PresetStyle
  /// .popoverWidth(tracksHaveNotes: false)`); the heading wraps to it.
  static let popoverWidth: CGFloat = 360

  /// What the list shows once its section has gone (it closes on the same snapshot; this is never a load).
  static let goneText = "That section is no longer there."

  /// The three menu items, in menu order, with the name in curly quotes (the macOS convention):
  /// "Replace “Verse” with a preset…", "Insert a preset before “Verse”…", "Insert a preset after “Verse”…".
  static func menuTitle(_ place: SectionPlace, name: String) -> String {
    switch place {
    case .replace: return "Replace “\(name)” with a preset…"
    case .before: return "Insert a preset before “\(name)”…"
    case .after: return "Insert a preset after “\(name)”…"
    }
  }

  /// The list's heading in place of the Add to end / Replace choice: "Replace Verse", "Replace Verse and its notes"
  /// (when the section's chords own notes), "Insert before Verse", "Insert after Verse".
  static func heading(_ place: SectionPlace, name: String, hasNotes: Bool) -> String {
    switch place {
    case .replace: return hasNotes ? "Replace \(name) and its notes" : "Replace \(name)"
    case .before: return "Insert before \(name)"
    case .after: return "Insert after \(name)"
    }
  }

  /// The heading for `target` in `snapshot`: the section's current name and whether its chords own notes now; nil
  /// when the snapshot does not have that section.
  static func heading(for target: SectionPresetTarget, in snapshot: Snapshot?) -> String? {
    guard let snapshot, let section = section(target.sectionId, in: snapshot) else { return nil }
    return heading(target.place, name: section.name,
                   hasNotes: hasNotes(sectionId: target.sectionId, in: snapshot))
  }

  /// Section `id` of `snapshot`, nil when it has none of that id.
  static func section(_ id: Int, in snapshot: Snapshot) -> SectionJSON? {
    snapshot.sections?.first { $0.id == id }
  }

  /// The ids of section `id`'s chords in strip order: from its `firstEventIndex` to the next section's start, the last
  /// section to the end (document.h); nil when the snapshot has no such section.
  static func eventIds(ofSection id: Int, in snapshot: Snapshot) -> [Int]? {
    let sections = (snapshot.sections ?? []).sorted { $0.firstEventIndex < $1.firstEventIndex }
    guard let index = sections.firstIndex(where: { $0.id == id }) else { return nil }
    let count = snapshot.events.count
    let begin = min(max(sections[index].firstEventIndex, 0), count)
    let end = index + 1 < sections.count ? min(max(sections[index + 1].firstEventIndex, begin), count) : count
    return snapshot.events[begin..<end].map(\.id)
  }

  /// Whether a replace would take notes with it (D7): any track has a note whose anchor is one of the section's
  /// chords, inactive notes included (a replace removes those too). A note of an earlier chord that sounds into the
  /// section does not count: it stays.
  static func hasNotes(sectionId: Int, in snapshot: Snapshot) -> Bool {
    guard let ids = eventIds(ofSection: sectionId, in: snapshot), !ids.isEmpty else { return false }
    let owners = Set(ids)
    return (snapshot.tracks ?? []).contains { track in
      track.notes.indices.contains { owners.contains(track.notes.anchor[$0]) }
    }
  }

  /// The target the menu of section `sectionId` offers for `place` now: the section as the snapshot names it, in this
  /// document; nil without a snapshot, without that section, or while this instance follows another ChordLab (its
  /// editor is hidden behind the follower's panel, R11).
  static func target(sectionId: Int, place: SectionPlace, snapshot: Snapshot?, lineage: String,
                     following: Bool) -> SectionPresetTarget? {
    guard !following, let snapshot, let section = section(sectionId, in: snapshot) else { return nil }
    return SectionPresetTarget(sectionId: section.id, place: place, name: section.name, lineage: lineage)
  }

  /// Whether `target`, taken earlier, may still be loaded into (D8, R3, R11): the same document (`lineage`), not
  /// following, and the snapshot still has the section. The section may have been renamed or have other chords by
  /// now; it is still the one the user picked (the heading shows its current state).
  static func isCurrent(_ target: SectionPresetTarget, snapshot: Snapshot?, lineage: String, following: Bool) -> Bool {
    guard !following, target.lineage == lineage, let snapshot else { return false }
    return section(target.sectionId, in: snapshot) != nil
  }

  /// The `loadPresetAtSection` for `target` with preset `presetId` (json_api.h; the lineage is stamped by the sender).
  static func command(_ target: SectionPresetTarget, presetId: String) -> [String: Any] {
    ["cmd": "loadPresetAtSection", "id": presetId, "sectionId": target.sectionId, "place": target.place.rawValue]
  }
}
