import Foundation

/// One of the six variation kinds as a section's snapshot offers it (section variations plan D18): the wire name `kind`
/// (what `insertVariation` takes), the menu `label` the engine owns, and the `reason` the kind cannot apply to the
/// section now (nil when it can). Every section carries all six, in kind order.
struct SectionVariationItemJSON: Codable, Equatable {
  let kind: String
  let label: String
  let reason: String?
}

/// A variation section's record as the snapshot decodes it (plan D18): its `kind` and `label`, its 0-based `take`, the
/// source section's id, and what Another take would do. `takeCount` is the number of takes of the source as it is now
/// (1 for Half time and Double time, 0 when the source is gone or the kind cannot apply to it); `next` is the take
/// Another take would give, 1-based (nil when there is none); `reason` says why there is none.
struct SectionVariationJSON: Codable, Equatable {
  let kind: String
  let label: String
  let take: Int
  let takeCount: Int
  let next: Int?
  let source: Int
  let reason: String?
}

/// The section a variation menu item acts on, taken when the menu was built (plan D21): the section's id, the kind for an
/// insert (nil for Another take) and the document lineage (`clipboardToken`) it belonged to. A load in between makes
/// it another document, whose section of the same id is not the one the user picked. The sibling of
/// `SectionPresetTarget`.
struct SectionVariationTarget: Equatable {
  let sectionId: Int
  let kind: String?
  let lineage: String
}

/// A menu entry the section's snapshot draws: `title` as it reads, whether it can be chosen.
struct SectionVariationEntry: Equatable {
  /// The kind's wire name (what `insertVariation` takes).
  let kind: String
  let title: String
  let enabled: Bool
}

/// The section menu's Another take item (plan D21, D22).
struct SectionRetake: Equatable {
  /// "Another take (2 of 6)", or "Another take (the section it came from is gone)" when it cannot be chosen.
  let title: String
  let enabled: Bool
}

/// The section menu's variation items (section variations plan D18, D21, D22): the titles, the targets and the two
/// commands. Everything is read from the snapshot (the UI never computes theory); `ChordLabState` passes the editor's
/// state in and sends what comes out, the views only show it.
///
/// Depends on nothing but Foundation and the snapshot's types; unit-tested by the `ChordLabUICore` package
/// (Tests/ChordLabUICoreTests/SectionVariationsTests.swift).
enum SectionVariations {
  /// The submenu's title with the name in curly quotes (the macOS convention, as the preset items): "Variation of “Chorus”".
  static func submenuTitle(name: String) -> String { "Variation of “\(name)”" }

  /// "Different ending", or "Turnaround (needs two chords)" for a kind the section cannot take.
  static func itemTitle(_ item: SectionVariationItemJSON) -> String {
    item.reason.map { "\(item.label) (\($0))" } ?? item.label
  }

  /// The submenu's items for `section`, six in kind order; none for a section of an older snapshot, which has no
  /// `variations`.
  static func items(of section: SectionJSON) -> [SectionVariationEntry] {
    (section.variations ?? []).map {
      SectionVariationEntry(kind: $0.kind, title: itemTitle($0), enabled: $0.reason == nil)
    }
  }

  /// The Another take item of `section`: nil for a plain section, for an older snapshot, and for Half time and Double
  /// time, which have one take and draw no item (D18 pace, even with the source gone). "Another take (2 of 6)" reads
  /// `next` (the 1-based take it would give) of `takeCount`; with no take to give it names the reason, greyed.
  static func retake(of section: SectionJSON) -> SectionRetake? {
    guard let variation = section.variation, variation.kind != "halfTime", variation.kind != "doubleTime" else { return nil }
    if let next = variation.next, variation.reason == nil, variation.takeCount > 0 {
      return SectionRetake(title: "Another take (\(next) of \(variation.takeCount))", enabled: true)
    }
    return SectionRetake(title: "Another take (\(variation.reason ?? "no take fits"))", enabled: false)
  }

  /// `insertVariation {sectionId, kind}`.
  static func insertCommand(sectionId: Int, kind: String) -> [String: Any] {
    ["cmd": "insertVariation", "sectionId": sectionId, "kind": kind]
  }

  /// `retakeVariation {sectionId}`.
  static func retakeCommand(sectionId: Int) -> [String: Any] {
    ["cmd": "retakeVariation", "sectionId": sectionId]
  }

  /// The target the menu of section `sectionId` offers for the kind `kind` now: nil while following (the editor is
  /// hidden behind the follower's panel), without a snapshot or that section, and for a kind that is greyed (or that
  /// the snapshot does not list), so a disabled item has nothing to send.
  static func insertTarget(sectionId: Int, kind: String, snapshot: Snapshot?, lineage: String,
                           following: Bool) -> SectionVariationTarget? {
    guard !following, let section = section(sectionId, in: snapshot),
          items(of: section).contains(where: { $0.kind == kind && $0.enabled }) else { return nil }
    return SectionVariationTarget(sectionId: sectionId, kind: kind, lineage: lineage)
  }

  /// The target of the Another take item of section `sectionId` now: nil while following, without that section, when it
  /// is not a variation, and when its Another take is greyed or absent (Half time and Double time).
  static func retakeTarget(sectionId: Int, snapshot: Snapshot?, lineage: String, following: Bool) -> SectionVariationTarget? {
    guard !following, let section = section(sectionId, in: snapshot), retake(of: section)?.enabled == true else { return nil }
    return SectionVariationTarget(sectionId: sectionId, kind: nil, lineage: lineage)
  }

  /// Whether `target`, taken earlier, may still be sent (D21): the same document (`lineage`), not following, the snapshot
  /// still has the section, and for Another take the section is still a variation (a preset load turns it into a plain
  /// section, which the engine would refuse). The section may have been renamed, edited or taken another kind's record
  /// by now; it is still the one the user picked, and the engine refuses what no longer applies.
  static func isCurrent(_ target: SectionVariationTarget, snapshot: Snapshot?, lineage: String, following: Bool) -> Bool {
    guard !following, target.lineage == lineage, let section = section(target.sectionId, in: snapshot) else { return false }
    return target.kind != nil || section.variation != nil
  }

  /// The command `target` sends: nil when it is not current (`isCurrent`). The lineage is stamped by the sender.
  static func command(_ target: SectionVariationTarget, snapshot: Snapshot?, lineage: String, following: Bool) -> [String: Any]? {
    guard isCurrent(target, snapshot: snapshot, lineage: lineage, following: following) else { return nil }
    if let kind = target.kind { return insertCommand(sectionId: target.sectionId, kind: kind) }
    return retakeCommand(sectionId: target.sectionId)
  }

  private static func section(_ id: Int, in snapshot: Snapshot?) -> SectionJSON? {
    snapshot?.sections?.first { $0.id == id }
  }
}
