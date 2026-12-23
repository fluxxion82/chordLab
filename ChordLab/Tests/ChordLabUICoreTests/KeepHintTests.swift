import Foundation
import XCTest
@testable import ChordLabUICore

/// The hints about keeping a note (UI/Core/KeepHint.swift; keep a note design K10–K14, plan D16, D20): which hint a
/// section or an unsectioned progression has, what it says and how it is spoken, and when a clicked one still holds.
///
/// snapshot-keep-a-note.json: C G Am F in Verse (section 1: change G, event 2, to Gsus4 for C) and FΔ7 Em7 Am7 CΔ7 in
/// Chorus (section 2: every chord has E).
final class KeepHintTests: XCTestCase {
  private let lineage = "doc-1"
  private typealias Object = [String: Any]

  private func snapshot(_ patch: (inout Object) -> Void = { _ in }) throws -> Snapshot {
    let url = try SnapshotTests.fixturesDirectory().appendingPathComponent("snapshot-keep-a-note.json")
    var object = try XCTUnwrap(try JSONSerialization.jsonObject(with: Data(contentsOf: url)) as? Object)
    patch(&object)
    return try JSONDecoder().decode(Snapshot.self, from: JSONSerialization.data(withJSONObject: object))
  }

  /// Section `id`'s hint edited (a patch for `snapshot`).
  private func hint(of id: Int, _ change: @escaping (inout Object) -> Void) -> (inout Object) -> Void {
    { object in
      var sections = object["sections"] as! [Object]
      let i = sections.firstIndex { $0["id"] as? Int == id }!
      var hint = sections[i]["hint"] as! Object
      change(&hint)
      sections[i]["hint"] = hint
      object["sections"] = sections
    }
  }

  /// The sections gone and the Verse's hint at the top level, as the engine writes a progression without sections.
  private func unsectioned(_ object: inout Object) {
    object["hint"] = (object["sections"] as! [Object])[0]["hint"]
    object["sections"] = [Any]()
  }

  private let c = HintNoteJSON(pc: 0, name: "C", spoken: "C")
  private let bFlat = HintNoteJSON(pc: 10, name: "Bb", spoken: "B flat")

  // MARK: What a hint says

  func testTheSharedSentence() throws {
    let hint = try XCTUnwrap(KeepHint.forSection(2, in: try snapshot(), following: false))
    XCTAssertEqual(hint, .shared(note: HintNoteJSON(pc: 4, name: "E", spoken: "E"), text: "Every chord has E."))
    XCTAssertEqual(hint.sentence, "Every chord has E.")
    XCTAssertEqual(hint.spoken, "Every chord has E.")
    XCTAssertEqual(hint.menuTitle, "Every chord has E.", "nothing to open: the stop stays")
    XCTAssertNil(hint.rowSentence)
    XCTAssertNil(hint.rowSpoken)
  }

  func testTheSwapSentenceAndItsMenuTitle() throws {
    let hint = try XCTUnwrap(KeepHint.forSection(1, in: try snapshot(), following: false))
    XCTAssertEqual(hint, .swap(KeepHint.Swap(eventId: 2, note: c, from: HintChordJSON(root: 7, type: "maj", symbol: "G"),
                                             to: HintChordJSON(root: 7, type: "sus4", symbol: "Gsus4"),
                                             text: "Change G to Gsus4 to keep C in every chord.",
                                             rowText: "Keeps C in every chord.")))
    XCTAssertEqual(hint.sentence, "Change G to Gsus4 to keep C in every chord.")
    XCTAssertEqual(hint.menuTitle, "Change G to Gsus4 to keep C in every chord…", "opens a list: an ellipsis, no stop")
    XCTAssertEqual(hint.spoken, "Change G major to G suspended fourth to keep C in every chord.")
    XCTAssertEqual(hint.rowSentence, "Keeps C in every chord.")
    XCTAssertEqual(hint.rowSpoken, "Keeps C in every chord.")
  }

  func testGlyphsAndSpokenForms() throws {
    let shared = try XCTUnwrap(KeepHint.value(HintJSON(kind: "shared", note: bFlat, text: "Every chord has Bb.")))
    XCTAssertEqual(shared.sentence, "Every chord has B♭.")
    XCTAssertEqual(shared.spoken, "Every chord has B flat.")
    let swap = try XCTUnwrap(KeepHint.value(HintJSON(
      kind: "swap", note: bFlat, text: "Change Abm7 to Ab9 to keep Bb in every chord.", eventId: 5,
      from: HintChordJSON(root: 8, type: "m7", symbol: "Abm7"), to: HintChordJSON(root: 8, type: "9", symbol: "Ab9"),
      rowText: "Keeps Bb in every chord.")))
    XCTAssertEqual(swap.sentence, "Change A♭m7 to A♭9 to keep B♭ in every chord.")
    XCTAssertEqual(swap.menuTitle, "Change A♭m7 to A♭9 to keep B♭ in every chord…")
    XCTAssertEqual(swap.spoken, "Change A flat minor seventh to A flat ninth to keep B flat in every chord.")
    XCTAssertEqual(swap.rowSentence, "Keeps B♭ in every chord.")
    XCTAssertEqual(swap.rowSpoken, "Keeps B flat in every chord.")
  }

  func testAnUnknownKindSaysNothing() throws {
    XCTAssertNil(KeepHint.value(HintJSON(kind: "pedal", note: c, text: "Hold C.")))
    XCTAssertNil(KeepHint.value(nil))
    let newer = try snapshot(hint(of: 2) { $0["kind"] = "pedal" })
    XCTAssertNil(KeepHint.forSection(2, in: newer, following: false), "a newer engine's kind draws nothing")
    XCTAssertNotNil(KeepHint.forSection(1, in: newer, following: false))
  }

  func testAnIncompleteSwapSaysNothing() throws {
    for member in ["eventId", "from", "to", "rowText"] {
      let snapshot = try snapshot(hint(of: 1) { $0.removeValue(forKey: member) })
      XCTAssertNotNil(snapshot.sections?[0].hint, "\(member): the snapshot still decodes")
      XCTAssertNil(KeepHint.forSection(1, in: snapshot, following: false), "a swap without \(member)")
    }
  }

  // MARK: Where a hint is found

  func testNoHintWhileFollowing() throws {
    let snapshot = try snapshot()
    XCTAssertNotNil(KeepHint.forSection(1, in: snapshot, following: false))
    XCTAssertNil(KeepHint.forSection(1, in: snapshot, following: true))
    XCTAssertNil(KeepHint.forSection(2, in: snapshot, following: true))
    XCTAssertNil(KeepHint.forSection(9, in: snapshot, following: false), "no such section")
    XCTAssertNil(KeepHint.forSection(1, in: nil, following: false))
    let plain = try self.snapshot(unsectioned)
    XCTAssertNotNil(KeepHint.standing(in: plain, following: false))
    XCTAssertNil(KeepHint.standing(in: plain, following: true))
  }

  func testTheStandingHintOnlyWithoutSections() throws {
    XCTAssertEqual(KeepHint.standing(in: try snapshot(unsectioned), following: false)?.sentence,
                   "Change G to Gsus4 to keep C in every chord.")
    let absent = try snapshot { self.unsectioned(&$0); $0.removeValue(forKey: "sections") }
    XCTAssertNotNil(KeepHint.standing(in: absent, following: false), "no sections member is no sections")
    let both = try snapshot { $0["hint"] = ($0["sections"] as! [Object])[0]["hint"] }
    XCTAssertNil(KeepHint.standing(in: both, following: false), "with sections none stands, whatever the engine sent")
    XCTAssertNil(KeepHint.standing(in: try snapshot(), following: false))
  }

  // MARK: The target

  func testATargetIsCurrentOnlyWhileNothingChanged() throws {
    let drawn = try snapshot()
    let target = try XCTUnwrap(KeepHint.target(sectionId: 1, snapshot: drawn, lineage: lineage, following: false))
    XCTAssertEqual(target, HintTarget(clipboardToken: lineage, revision: 16, sectionId: 1,
                                      hint: try XCTUnwrap(drawn.sections?[0].hint)))
    func isCurrent(_ snapshot: Snapshot?, lineage: String = "doc-1", following: Bool = false) -> Bool {
      KeepHint.isCurrent(target, snapshot: snapshot, lineage: lineage, following: following)
    }
    XCTAssertTrue(isCurrent(drawn))
    XCTAssertTrue(isCurrent(try snapshot { $0["selectedEventIds"] = [2]; $0["selectedEventId"] = 2 }),
                  "a selection does not move the revision")
    XCTAssertFalse(isCurrent(drawn, lineage: "doc-2"), "another document")
    XCTAssertFalse(isCurrent(try snapshot { $0["revision"] = 17 }), "an edit, with the same hint")
    XCTAssertFalse(isCurrent(try snapshot(hint(of: 1) { $0["rowText"] = "Keeps G in every chord." })),
                   "another hint at the same revision")
    XCTAssertFalse(isCurrent(try snapshot { object in
      var sections = object["sections"] as! [Object]
      sections[0]["hint"] = NSNull()
      object["sections"] = sections
    }), "no hint any more")
    XCTAssertFalse(isCurrent(try snapshot { object in
      var sections = object["sections"] as! [Object]
      sections.removeFirst()
      object["sections"] = sections
    }), "the section gone")
    XCTAssertFalse(isCurrent(try snapshot { object in
      var events = object["events"] as! [Object]
      events[1]["type"] = "7"
      object["events"] = events
    }), "the event holds another chord")
    XCTAssertFalse(isCurrent(try snapshot { object in
      object["events"] = (object["events"] as! [Object]).filter { $0["id"] as? Int != 2 }
    }), "the event gone")
    XCTAssertFalse(isCurrent(drawn, following: true), "following")
    XCTAssertFalse(isCurrent(try snapshot { $0.removeValue(forKey: "revision") }), "a snapshot without a revision")
    XCTAssertFalse(isCurrent(nil))
  }

  func testTheStandingTargetGoesWhenSectionsAreAdded() throws {
    let plain = try snapshot(unsectioned)
    let target = try XCTUnwrap(KeepHint.target(sectionId: nil, snapshot: plain, lineage: lineage, following: false))
    XCTAssertNil(target.sectionId)
    XCTAssertTrue(KeepHint.isCurrent(target, snapshot: plain, lineage: lineage, following: false))
    // Sections added, the hint left at the top level (the engine never does): still not current.
    let sectioned = try snapshot { $0["hint"] = ($0["sections"] as! [Object])[0]["hint"] }
    XCTAssertFalse(KeepHint.isCurrent(target, snapshot: sectioned, lineage: lineage, following: false))
  }

  func testATargetIsMadeOnlyForASwapOfASnapshotWithARevision() throws {
    func target(_ id: Int?, _ snapshot: Snapshot, following: Bool = false) -> HintTarget? {
      KeepHint.target(sectionId: id, snapshot: snapshot, lineage: lineage, following: following)
    }
    XCTAssertNotNil(target(1, try snapshot()))
    XCTAssertNil(target(2, try snapshot()), "a shared note opens nothing")
    XCTAssertNil(target(1, try snapshot { $0.removeValue(forKey: "revision") }))
    XCTAssertNil(target(1, try snapshot(), following: true))
    XCTAssertNil(target(nil, try snapshot()), "with sections nothing stands")
  }
}
