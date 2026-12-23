import Foundation
import XCTest
@testable import ChordLabUICore

/// The section menu's variation items (UI/Core/SectionVariations.swift; section variations plan D18, D21, D22): what the
/// snapshot says, the titles, the targets, the two commands.
///
/// snapshot-tracks: chords 1 (C), 2 (Am), 3 (F), 4 (G7); sections Verse (id 1, chords 1–2) and Chorus (id 2, chords
/// 3–4), both plain, every kind free. A variation is patched in where a test needs one.
final class SectionVariationsTests: XCTestCase {
  private let lineage = "doc-1"

  private let kinds: [(kind: String, label: String)] = [
    ("ending", "Different ending"), ("turnaround", "Turnaround"), ("secondHalf", "New second half"),
    ("colour", "New colour"), ("halfTime", "Half time"), ("doubleTime", "Double time"),
  ]

  /// The six items as the engine writes them, with `blocked` kinds carrying their reason.
  private func items(blocked: [String: String] = [:]) -> [[String: Any]] {
    kinds.map { entry in
      ["kind": entry.kind, "label": entry.label, "reason": blocked[entry.kind].map { $0 as Any } ?? NSNull()]
    }
  }

  /// A `variation` member as the engine writes it.
  private func record(kind: String = "ending", take: Int = 0, takeCount: Int? = 6, next: Int? = 2, source: Int = 1,
                      reason: String? = nil) -> [String: Any] {
    let label = kinds.first { $0.kind == kind }!.label
    return ["kind": kind, "label": label, "take": take, "takeCount": takeCount ?? NSNull(),
            "next": next.map { $0 as Any } ?? NSNull(), "source": source, "reason": reason.map { $0 as Any } ?? NSNull()]
  }

  /// snapshot-tracks with section `index`'s members replaced.
  private func snapshot(section index: Int = 1, variations: [[String: Any]]? = nil, variation: [String: Any]? = nil,
                        patch: (inout [String: Any]) -> Void = { _ in }) throws -> Snapshot {
    let url = try SnapshotTests.fixturesDirectory().appendingPathComponent("snapshot-tracks.json")
    var object = try XCTUnwrap(try JSONSerialization.jsonObject(with: Data(contentsOf: url)) as? [String: Any])
    var sections = object["sections"] as! [[String: Any]]
    sections[index]["variations"] = variations ?? items()
    sections[index]["variation"] = variation ?? NSNull()
    object["sections"] = sections
    patch(&object)
    return try JSONDecoder().decode(Snapshot.self, from: JSONSerialization.data(withJSONObject: object))
  }

  private func chorus(_ snapshot: Snapshot) -> SectionJSON { snapshot.sections!.first { $0.id == 2 }! }

  // MARK: - Decoding

  func testTheFixtureDecodesItsSixItemsAndNoRecord() throws {
    let section = chorus(try snapshot())
    XCTAssertEqual(section.variations?.map(\.kind), kinds.map(\.kind))
    XCTAssertEqual(section.variations?.map(\.label), kinds.map(\.label))
    XCTAssertEqual(section.variations?.compactMap(\.reason), [])
    XCTAssertNil(section.variation)
  }

  func testARecordDecodesEveryMember() throws {
    let section = chorus(try snapshot(variation: record(kind: "secondHalf", take: 2, takeCount: 5, next: 4, source: 1)))
    XCTAssertEqual(section.variation, SectionVariationJSON(kind: "secondHalf", label: "New second half", take: 2,
                                                          takeCount: 5, next: 4, source: 1, reason: nil))
  }

  func testNullNextAndAReasonDecode() throws {
    let section = chorus(try snapshot(variation: record(kind: "colour", takeCount: 0, next: nil,
                                                         reason: "no take fits")))
    XCTAssertNil(section.variation?.next)
    XCTAssertEqual(section.variation?.reason, "no take fits")
    XCTAssertEqual(section.variation?.takeCount, 0)
  }

  func testAnOlderSnapshotDecodesWithNeither() throws {
    let section = chorus(try snapshot { object in
      var sections = object["sections"] as! [[String: Any]]
      for i in sections.indices {
        sections[i].removeValue(forKey: "variations")
        sections[i].removeValue(forKey: "variation")
        sections[i].removeValue(forKey: "hint")   // keep a note plan D17: older than that member too
      }
      object["sections"] = sections
    })
    XCTAssertNil(section.variations)
    XCTAssertNil(section.variation)
    // The memberwise initialiser existing code calls still works without them.
    XCTAssertEqual(SectionJSON(id: 2, name: "Chorus", colourIndex: 3, firstEventIndex: 2), section)
  }

  // MARK: - Titles

  func testTheSubmenuTitle() {
    XCTAssertEqual(SectionVariations.submenuTitle(name: "Chorus"), "Variation of “Chorus”")
    XCTAssertEqual(SectionVariations.submenuTitle(name: "Section 3"), "Variation of “Section 3”")
  }

  func testItemTitlesAreTheLabelAndAGreyedOnesReason() throws {
    let section = chorus(try snapshot(variations: items(blocked: ["turnaround": "needs two chords",
                                                                   "doubleTime": "a chord would be shorter than a quarter beat"])))
    let titles = SectionVariations.items(of: section).map(\.title)
    XCTAssertEqual(titles, ["Different ending", "Turnaround (needs two chords)", "New second half", "New colour",
                            "Half time", "Double time (a chord would be shorter than a quarter beat)"])
    XCTAssertEqual(SectionVariations.items(of: section).map(\.enabled), [true, false, true, true, true, false])
  }

  func testSixItemsInKindOrder() throws {
    let section = chorus(try snapshot())
    XCTAssertEqual(SectionVariations.items(of: section).map(\.kind),
                   ["ending", "turnaround", "secondHalf", "colour", "halfTime", "doubleTime"])
  }

  func testAnOlderSnapshotsSectionOffersNoItems() throws {
    let older = chorus(try snapshot { object in
      var sections = object["sections"] as! [[String: Any]]
      for i in sections.indices { sections[i].removeValue(forKey: "variations") }
      object["sections"] = sections
    })
    XCTAssertEqual(SectionVariations.items(of: older).count, 0)
    XCTAssertNil(SectionVariations.retake(of: older))
  }

  func testAnotherTakeTitles() throws {
    func title(_ variation: [String: Any]?) throws -> SectionRetake? {
      SectionVariations.retake(of: chorus(try snapshot(variation: variation)))
    }
    let ready = try XCTUnwrap(try title(record(take: 0, takeCount: 6, next: 2)))
    XCTAssertEqual(ready.title, "Another take (2 of 6)")
    XCTAssertTrue(ready.enabled)
    XCTAssertEqual(try XCTUnwrap(try title(record(take: 5, takeCount: 6, next: 1))).title, "Another take (1 of 6)",
                   "the last take wraps to the first")
    let single = try XCTUnwrap(try title(record(kind: "colour", take: 0, takeCount: 1, next: 1)))
    XCTAssertEqual(single.title, "Another take (1 of 1)", "Q3: a single take reapplies itself")
    XCTAssertTrue(single.enabled)
    let gone = try XCTUnwrap(try title(record(takeCount: 0, next: nil, reason: "the section it came from is gone")))
    XCTAssertEqual(gone.title, "Another take (the section it came from is gone)")
    XCTAssertFalse(gone.enabled)
    let blocked = try XCTUnwrap(try title(record(takeCount: 0, next: nil, reason: "needs two chords")))
    XCTAssertEqual(blocked.title, "Another take (needs two chords)")
    XCTAssertFalse(blocked.enabled)
    XCTAssertNil(try title(nil), "a plain section has none")
  }

  func testPaceKindsDrawNoAnotherTakeItem() throws {
    for kind in ["halfTime", "doubleTime"] {
      let section = chorus(try snapshot(variation: record(kind: kind, takeCount: 1, next: nil, reason: nil)))
      XCTAssertNil(SectionVariations.retake(of: section), kind)
    }
    // Even with the source gone, the engine writes takeCount 1, next and reason null: still no item.
    let section = chorus(try snapshot(variation: record(kind: "halfTime", takeCount: 1, next: nil, source: 77)))
    XCTAssertNil(SectionVariations.retake(of: section))
  }

  // MARK: - The commands

  func testTheCommandDictionaries() {
    XCTAssertEqual(SectionVariations.insertCommand(sectionId: 2, kind: "ending") as NSDictionary,
                   ["cmd": "insertVariation", "sectionId": 2, "kind": "ending"] as NSDictionary)
    XCTAssertEqual(SectionVariations.retakeCommand(sectionId: 3) as NSDictionary,
                   ["cmd": "retakeVariation", "sectionId": 3] as NSDictionary)
  }

  func testEveryKindsWireNameIsTheSnapshots() throws {
    let section = chorus(try snapshot())
    for item in SectionVariations.items(of: section) {
      XCTAssertEqual(SectionVariations.insertCommand(sectionId: 2, kind: item.kind)["kind"] as? String, item.kind)
    }
  }

  // MARK: - Targets

  func testAnInsertTargetNamesTheSectionKindAndLineage() throws {
    let target = SectionVariations.insertTarget(sectionId: 2, kind: "turnaround", snapshot: try snapshot(),
                                                lineage: lineage, following: false)
    XCTAssertEqual(target, SectionVariationTarget(sectionId: 2, kind: "turnaround", lineage: "doc-1"))
  }

  func testARetakeTargetHasNoKindAndNeedsAVariation() throws {
    let plain = try snapshot()
    XCTAssertNil(SectionVariations.retakeTarget(sectionId: 2, snapshot: plain, lineage: lineage, following: false),
                 "a plain section has nothing to retake")
    let varied = try snapshot(variation: record())
    XCTAssertEqual(SectionVariations.retakeTarget(sectionId: 2, snapshot: varied, lineage: lineage, following: false),
                   SectionVariationTarget(sectionId: 2, kind: nil, lineage: "doc-1"))
  }

  func testNoTargetWhileFollowingOrWithoutTheSectionOrASnapshot() throws {
    let varied = try snapshot(variation: record())
    XCTAssertNil(SectionVariations.insertTarget(sectionId: 2, kind: "ending", snapshot: varied, lineage: lineage,
                                                following: true))
    XCTAssertNil(SectionVariations.retakeTarget(sectionId: 2, snapshot: varied, lineage: lineage, following: true))
    XCTAssertNil(SectionVariations.insertTarget(sectionId: 9, kind: "ending", snapshot: varied, lineage: lineage,
                                                following: false))
    XCTAssertNil(SectionVariations.insertTarget(sectionId: 2, kind: "ending", snapshot: nil, lineage: lineage,
                                                following: false))
    XCTAssertNil(SectionVariations.retakeTarget(sectionId: 2, snapshot: nil, lineage: lineage, following: false))
  }

  func testATargetIsStaleOnLineageSectionFollowingOrAChangedRecord() throws {
    let varied = try snapshot(variation: record())
    let insert = SectionVariationTarget(sectionId: 2, kind: "ending", lineage: "doc-1")
    let retake = SectionVariationTarget(sectionId: 2, kind: nil, lineage: "doc-1")
    func current(_ target: SectionVariationTarget, _ snapshot: Snapshot?, lineage: String = "doc-1",
                 following: Bool = false) -> Bool {
      SectionVariations.isCurrent(target, snapshot: snapshot, lineage: lineage, following: following)
    }
    XCTAssertTrue(current(insert, varied))
    XCTAssertTrue(current(retake, varied))
    // Another document, and a load in between.
    XCTAssertFalse(current(insert, varied, lineage: "doc-2"))
    XCTAssertFalse(current(retake, varied, lineage: "doc-2"))
    // Following.
    XCTAssertFalse(current(insert, varied, following: true))
    XCTAssertFalse(current(retake, varied, following: true))
    // No snapshot, and a snapshot without the section.
    XCTAssertFalse(current(insert, nil))
    XCTAssertFalse(current(retake, nil))
    let removed = try snapshot { object in object["sections"] = [(object["sections"] as! [[String: Any]])[0]] }
    XCTAssertFalse(current(insert, removed))
    XCTAssertFalse(current(retake, removed))
    // A retake whose section stopped being a variation (a preset replaced it) sends nothing.
    XCTAssertFalse(current(retake, try snapshot()))
  }

  func testACommandForATargetIsNilWhenItIsNotCurrent() throws {
    let varied = try snapshot(variation: record())
    let insert = SectionVariationTarget(sectionId: 2, kind: "ending", lineage: "doc-1")
    let retake = SectionVariationTarget(sectionId: 2, kind: nil, lineage: "doc-1")
    XCTAssertEqual(SectionVariations.command(insert, snapshot: varied, lineage: "doc-1", following: false) as NSDictionary?,
                   ["cmd": "insertVariation", "sectionId": 2, "kind": "ending"] as NSDictionary)
    XCTAssertEqual(SectionVariations.command(retake, snapshot: varied, lineage: "doc-1", following: false) as NSDictionary?,
                   ["cmd": "retakeVariation", "sectionId": 2] as NSDictionary)
    XCTAssertNil(SectionVariations.command(insert, snapshot: varied, lineage: "doc-2", following: false))
    XCTAssertNil(SectionVariations.command(retake, snapshot: varied, lineage: "doc-1", following: true))
    XCTAssertNil(SectionVariations.command(retake, snapshot: try snapshot(), lineage: "doc-1", following: false))
  }

  func testADisabledItemOrRetakeHasNoTarget() throws {
    let blocked = try snapshot(variations: items(blocked: ["turnaround": "needs two chords"]),
                               variation: record(takeCount: 0, next: nil, reason: "needs two chords"))
    XCTAssertNil(SectionVariations.insertTarget(sectionId: 2, kind: "turnaround", snapshot: blocked, lineage: lineage,
                                                following: false), "a greyed kind offers nothing to send")
    XCTAssertNotNil(SectionVariations.insertTarget(sectionId: 2, kind: "ending", snapshot: blocked, lineage: lineage,
                                                   following: false))
    XCTAssertNil(SectionVariations.retakeTarget(sectionId: 2, snapshot: blocked, lineage: lineage, following: false),
                 "a greyed Another take offers nothing to send")
  }

  /// Both commands are editor commands, so the follower's gate stops them (`LinkGate.commandsWhileFollowing` is only the
  /// panel's own), and only while following.
  func testBothCommandsStandDownWhileFollowing() {
    let insert = SectionVariations.insertCommand(sectionId: 2, kind: "ending")
    let retake = SectionVariations.retakeCommand(sectionId: 2)
    for command in [insert, retake] {
      XCTAssertFalse(LinkGate.allowsCommand(command, following: true), "\(command["cmd"] ?? "")")
      XCTAssertTrue(LinkGate.allowsCommand(command, following: false))
    }
  }

  // MARK: - Generate after a variation

  /// snapshot-tracks with a variation as the engine leaves it: Verse is chord 1 alone; the variation, section 3, is chords
  /// 2–4 (three chords, a New colour of a three-chord source, say) with the non-contiguous changed chords 2 and 4 selected,
  /// 4 the anchor (the last changed chord).
  private func afterAVariation(take: Int = 0, selected: [Int] = [2, 4]) throws -> Snapshot {
    try snapshot(section: 1, variations: items(), variation: record(kind: "colour", take: take, takeCount: 4,
                                                                      next: (take + 1) % 4 + 1, source: 1)) { object in
      object["sections"] = [
        ["id": 1, "name": "Verse", "colourIndex": 0, "firstEventIndex": 0, "variations": self.items(),
         "variation": NSNull()],
        ["id": 3, "name": "Verse 2", "colourIndex": 0, "firstEventIndex": 1, "variations": self.items(),
         "variation": self.record(kind: "colour", take: take, takeCount: 4, next: (take + 1) % 4 + 1, source: 1)],
      ]
      object["selectedEventIds"] = selected
      object["selectedEventId"] = selected.last!
    }
  }

  /// Q1's plug-in half: a variation's changed chords stay selected, and Generate offers them as its scope, in strip order,
  /// as it does for any selection (GenerateOptionsTests), even when they are not next to each other. The selection is one
  /// a successful variation leaves: inside the variation's own chords, the anchor the last changed one.
  func testGenerateAfterAVariationScopesToItsNonContiguousChangedChords() throws {
    for take in [0, 1] {                                            // after an insert, and after a retake
      let after = try afterAVariation(take: take)
      let own = try XCTUnwrap(SectionPresets.eventIds(ofSection: 3, in: after))
      XCTAssertEqual(own, [2, 3, 4], "the variation covers three chords")
      XCTAssertTrue(Set(after.selection).isSubset(of: own), "the selection is inside the variation")
      XCTAssertEqual(after.selection, [2, 4], "chords 2 and 4, with chord 3 between them left out")
      XCTAssertEqual(after.selectedEventId, 4, "the anchor is the last changed chord")
      XCTAssertEqual(GenerateOptions.scope(after), .chords([2, 4]), "take \(take)")
    }
  }
}
