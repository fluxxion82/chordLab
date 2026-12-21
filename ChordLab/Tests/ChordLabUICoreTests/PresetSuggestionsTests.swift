import XCTest
@testable import ChordLabUICore

/// Presets that follow a section, the editor's side (UI/Core/PresetSuggestions.swift; presets that follow D17–D23):
/// the shared result fixtures, the shape check, the acceptance rule, the rows and their loads, the wording and speech.
final class PresetSuggestionsTests: XCTestCase {
  /// The nine result fixtures the engine writes (presets that follow D17, Task 5).
  static let fixtureNames = [
    "suggestions-after-axis.json", "suggestions-before-first-noloop.json", "suggestions-empty-song.json",
    "suggestions-end-blues.json", "suggestions-end-transport.json", "suggestions-end-unsectioned.json",
    "suggestions-missing-section.json", "suggestions-replace-sole.json", "suggestions-stale.json",
  ]

  private func fixtureData(_ name: String) throws -> Data {
    try Data(contentsOf: SnapshotTests.fixturesDirectory().appendingPathComponent(name))
  }

  private func fixtureObject(_ name: String) throws -> [String: Any] {
    try XCTUnwrap(JSONSerialization.jsonObject(with: fixtureData(name)) as? [String: Any])
  }

  private func data(_ object: [String: Any]) throws -> Data {
    try JSONSerialization.data(withJSONObject: object)
  }

  private func result(_ name: String) throws -> SuggestionResult {
    guard case .result(let result)? = PresetSuggestions.answer(from: try fixtureData(name)) else {
      throw XCTSkip("unreachable: \(name) is not a result")   // testDecodesEverySuggestionsFixture fails first
    }
    return result
  }

  /// The context `suggestions-after-axis.json` was computed in: revision 2, Loop on, C Ionian, 4/4, after section 1.
  private func axisContext(opening: Int = 3, token: String = "doc-1") -> SuggestionContext {
    SuggestionContext(opening: opening, place: .after, sectionId: 1, clipboardToken: token, revision: 2, loop: true,
                      projectKeyName: "C Ionian", meter: MeterJSON(num: 4, den: 4))
  }

  private func endContext(opening: Int = 4) -> SuggestionContext {
    SuggestionContext(opening: opening, place: .end, sectionId: nil, clipboardToken: "doc-1", revision: 2, loop: true,
                      projectKeyName: "C Ionian", meter: MeterJSON(num: 4, den: 4))
  }

  private func chord(_ root: Int, _ type: String, _ symbol: String) -> SuggestionChordJSON {
    SuggestionChordJSON(root: root, type: type, symbol: symbol)
  }

  private func row(_ form: SuggestionForm, named: [SuggestionChordJSON] = [], note: SuggestionNoteJSON? = nil,
                   chords: [SuggestionChordJSON]? = nil, name: String = "Axis", genre: String = "Pop") -> SuggestedPreset {
    SuggestedPreset(presetId: "p", name: name, genre: genre, kind: .close,
                    chords: chords ?? [chord(0, "maj", "C")], form: form, named: named, note: note)
  }

  // MARK: Fixtures

  func testFixtureNamesAreTheNine() throws {
    let names = try FileManager.default.contentsOfDirectory(at: SnapshotTests.fixturesDirectory(),
                                                            includingPropertiesForKeys: nil)
      .map(\.lastPathComponent)
      .filter { $0.hasPrefix("suggestions-") && $0.hasSuffix(".json") }
      .sorted()
    XCTAssertEqual(names, Self.fixtureNames)
  }

  func testDecodesEverySuggestionsFixture() throws {
    for name in Self.fixtureNames {
      let answer = PresetSuggestions.answer(from: try fixtureData(name))
      XCTAssertNotNil(answer, "\(name) decodes and validates")
      XCTAssertEqual(PresetSuggestions.requestNumber(of: try fixtureData(name)), 7, name)
      if name == "suggestions-stale.json" {
        XCTAssertEqual(answer, .stale(request: 7))
        continue
      }
      guard case .result(let result)? = answer else { return XCTFail("\(name) is a result") }
      XCTAssertEqual(result.request, 7, name)
      XCTAssertEqual(result.key, "C Ionian", name)
      XCTAssertEqual(result.meter, MeterJSON(num: 4, den: 4), name)
      XCTAssertLessThanOrEqual(result.rows.count, 3, name)
      for row in result.rows {
        XCTAssertFalse(PresetSuggestions.reason(row).isEmpty, "\(name) \(row.presetId)")
      }
    }
    let axis = try result("suggestions-after-axis.json")
    XCTAssertEqual(axis.place, .after)
    XCTAssertEqual(axis.sectionId, 1)
    XCTAssertEqual(axis.reference, SuggestionReferenceJSON(sectionId: 1, name: "Axis"))
    XCTAssertEqual(axis.rows.map(\.presetId), ["sensitive", "royal-road", "open-add9"])
    XCTAssertEqual(axis.rows.map(\.kind), [.close, .start, .sameRoots])
    XCTAssertEqual(axis.rows.map(PresetSuggestions.reason),
                   ["Same chords, in another order.", "Starts on FΔ7, which shares C with F.",
                    "Same roots: C becomes Cadd9."])
    let end = try result("suggestions-end-transport.json")
    XCTAssertEqual(end.place, .end)
    XCTAssertNil(end.sectionId)
    XCTAssertEqual(PresetSuggestions.heading(end), "Suggestions after Section 3")
    XCTAssertEqual(PresetSuggestions.heading(try result("suggestions-end-unsectioned.json")), "Suggestions")
    XCTAssertEqual(PresetSuggestions.heading(axis), "Suggestions")
    let blues = try result("suggestions-end-blues.json")
    XCTAssertEqual(blues.rows.map(\.form), [.sameSet, .keeps])
    XCTAssertEqual(blues.rows[1].chords.count, 12)
    XCTAssertEqual(PresetSuggestions.reason(blues.rows[1]), "Keeps C7 and F7.")
    let empty = try result("suggestions-empty-song.json")
    XCTAssertNil(empty.reference)
    XCTAssertTrue(empty.rows.isEmpty)
    let noloop = try result("suggestions-before-first-noloop.json")
    XCTAssertEqual(PresetSuggestions.reason(noloop.rows[1]), "Ends on Am7, which shares C with C.")
  }

  func testRejectsMalformedShapes() throws {
    let base = try fixtureObject("suggestions-after-axis.json")
    func rowsEdited(_ edit: (inout [[String: Any]]) -> Void) -> [String: Any] {
      var object = base
      var rows = object["rows"] as! [[String: Any]]
      edit(&rows)
      object["rows"] = rows
      return object
    }
    func reasonEdited(_ index: Int, _ edit: (inout [String: Any]) -> Void) -> [String: Any] {
      rowsEdited { rows in
        var reason = rows[index]["reason"] as! [String: Any]
        edit(&reason)
        rows[index]["reason"] = reason
      }
    }
    var cases: [(String, [String: Any])] = [
      ("keeps with one chord", reasonEdited(0) { reason in
        reason["form"] = "keeps"
        reason["chords"] = [["root": 0, "type": "maj", "symbol": "C"]]
      }),
      ("startsOn without a note", reasonEdited(1) { $0["note"] = NSNull() }),
      ("an unknown form", reasonEdited(0) { $0["form"] = "closest" }),
      ("an unknown kind", rowsEdited { $0[0]["kind"] = "best" }),
      ("sharedNote without a note", reasonEdited(0) { $0["form"] = "sharedNote" }),
      ("reorder with a chord", reasonEdited(0) { $0["chords"] = [["root": 0, "type": "maj", "symbol": "C"]] }),
      ("four rows", rowsEdited { rows in
        var fourth = rows[0]
        fourth["presetId"] = "fourth"                          // distinct: only the three-row limit rejects it
        rows.append(fourth)
      }),
      ("a preset twice", rowsEdited { $0[1]["presetId"] = $0[0]["presetId"] }),
      ("a row without its chords", rowsEdited { $0[0]["chords"] = nil }),
      ("schema 2", { var o = base; o["schema"] = 2; return o }()),
      ("request 0", { var o = base; o["request"] = 0; return o }()),
      ("an unknown place", { var o = base; o["place"] = "middle"; return o }()),
      ("a section place with a null sectionId", { var o = base; o["sectionId"] = NSNull(); return o }()),
      ("stale with rows", { var o = base; o["stale"] = true; return o }()),
      ("stale false", { var o = try! fixtureObject("suggestions-stale.json"); o["stale"] = false; return o }()),
    ]
    // A normal result without each of its echoed fields.
    for field in ["revision", "loop", "key", "meter", "place", "sectionId", "reference"] {
      var object = base
      object[field] = nil
      cases.append(("without its echoed \(field)", object))
    }
    var end = try fixtureObject("suggestions-end-transport.json")
    end["sectionId"] = 3
    cases.append(("Add to end with a sectionId", end))
    for (what, object) in cases {
      XCTAssertNil(PresetSuggestions.answer(from: try data(object)), what)
    }
    XCTAssertNil(PresetSuggestions.answer(from: Data("{".utf8)))
    XCTAssertNotNil(PresetSuggestions.answer(from: try data(base)), "the unedited fixture is accepted")
  }

  // MARK: Reference and nested members (D17): one malformed result per case

  /// `suggestions-after-axis.json` (after section 1, reference {1, "Axis"}, three rows) with `edit` applied, decoded.
  private func axisEdited(_ edit: (inout [String: Any]) -> Void) throws -> SuggestionAnswer? {
    var object = try fixtureObject("suggestions-after-axis.json")
    edit(&object)
    return PresetSuggestions.answer(from: try data(object))
  }

  /// `suggestions-end-transport.json` (sectioned End, reference {3, "Section 3"}) with `edit` applied, decoded.
  private func endEdited(_ edit: (inout [String: Any]) -> Void) throws -> SuggestionAnswer? {
    var object = try fixtureObject("suggestions-end-transport.json")
    edit(&object)
    return PresetSuggestions.answer(from: try data(object))
  }

  func testRejectsReasonWithoutItsNoteMember() throws {
    XCTAssertNil(try axisEdited { object in
      var rows = object["rows"] as! [[String: Any]]
      var reason = rows[0]["reason"] as! [String: Any]
      reason["note"] = nil                                   // the reorder reason's "note": null left out
      rows[0]["reason"] = reason
      object["rows"] = rows
    })
  }

  func testRejectsNullReferenceWithRows() throws {
    XCTAssertNil(try axisEdited { $0["reference"] = NSNull() })
  }

  func testRejectsEmptyReferenceObject() throws {
    XCTAssertNil(try axisEdited { $0["reference"] = [String: Any]() })
  }

  func testRejectsEmptyEndReferenceObject() throws {
    // At End, `{}` would read as the valid unsectioned `{null, null}` were the members not required.
    XCTAssertNil(try endEdited { $0["reference"] = [String: Any]() })
  }

  func testRejectsEndReferenceWithoutItsName() throws {
    XCTAssertNil(try endEdited { $0["reference"] = ["sectionId": NSNull()] })
  }

  func testRejectsReferenceWithoutItsName() throws {
    XCTAssertNil(try axisEdited { $0["reference"] = ["sectionId": 1] })
  }

  func testRejectsReferenceNamingAnotherSection() throws {
    XCTAssertNil(try axisEdited { $0["reference"] = ["sectionId": 42, "name": "Axis"] })
  }

  func testRejectsUnsectionedReferenceAtASectionPlace() throws {
    XCTAssertNil(try axisEdited { $0["reference"] = ["sectionId": NSNull(), "name": NSNull()] })
  }

  func testRejectsHalfNullEndReference() throws {
    XCTAssertNil(try endEdited { $0["reference"] = ["sectionId": 3, "name": NSNull()] })
    XCTAssertNil(try endEdited { $0["reference"] = ["sectionId": NSNull(), "name": "Section 3"] })
  }

  func testAcceptsEveryReferenceVariantD17Names() throws {
    XCTAssertNotNil(try endEdited { _ in }, "sectioned End")
    XCTAssertNotNil(try endEdited { $0["reference"] = ["sectionId": 3, "name": ""] }, "an empty last-section name")
    XCTAssertNotNil(PresetSuggestions.answer(from: try fixtureData("suggestions-end-unsectioned.json")), "unsectioned End")
    XCTAssertNotNil(PresetSuggestions.answer(from: try fixtureData("suggestions-empty-song.json")), "an empty song")
    XCTAssertNotNil(PresetSuggestions.answer(from: try fixtureData("suggestions-missing-section.json")), "a missing section")
  }

  // MARK: Acceptance

  func testAcceptanceRejectsEachChangedField() throws {
    let answer = PresetSuggestions.answer(from: try fixtureData("suggestions-after-axis.json"))
    let context = axisContext()
    let pending = SuggestionAsk(request: 7, context: context)
    let accepted = PresetSuggestions.accept(answer, pending: pending, current: context)
    XCTAssertEqual(accepted?.request, 7)
    XCTAssertEqual(accepted?.context, context)
    XCTAssertEqual(accepted?.result.rows.count, 3)
    // The context the ask was sent in, changed one field at a time: the echo no longer matches (revision, Loop, key,
    // meter, place, section) or the document and opening are no longer the current ones.
    let c = context
    let changed: [(String, SuggestionContext)] = [
      ("revision", SuggestionContext(opening: c.opening, place: c.place, sectionId: c.sectionId,
                                     clipboardToken: c.clipboardToken, revision: 3, loop: c.loop,
                                     projectKeyName: c.projectKeyName, meter: c.meter)),
      ("loop", SuggestionContext(opening: c.opening, place: c.place, sectionId: c.sectionId,
                                 clipboardToken: c.clipboardToken, revision: c.revision, loop: false,
                                 projectKeyName: c.projectKeyName, meter: c.meter)),
      ("key", SuggestionContext(opening: c.opening, place: c.place, sectionId: c.sectionId,
                                clipboardToken: c.clipboardToken, revision: c.revision, loop: c.loop,
                                projectKeyName: "D Ionian", meter: c.meter)),
      ("meter", SuggestionContext(opening: c.opening, place: c.place, sectionId: c.sectionId,
                                  clipboardToken: c.clipboardToken, revision: c.revision, loop: c.loop,
                                  projectKeyName: c.projectKeyName, meter: MeterJSON(num: 3, den: 4))),
      ("place", SuggestionContext(opening: c.opening, place: .before, sectionId: c.sectionId,
                                  clipboardToken: c.clipboardToken, revision: c.revision, loop: c.loop,
                                  projectKeyName: c.projectKeyName, meter: c.meter)),
      ("section", SuggestionContext(opening: c.opening, place: c.place, sectionId: 2,
                                    clipboardToken: c.clipboardToken, revision: c.revision, loop: c.loop,
                                    projectKeyName: c.projectKeyName, meter: c.meter)),
    ]
    for (field, sentIn) in changed {
      XCTAssertNil(PresetSuggestions.accept(answer, pending: SuggestionAsk(request: 7, context: sentIn), current: sentIn),
                   "an echo that differs in \(field) is not accepted")
      XCTAssertNil(PresetSuggestions.accept(answer, pending: pending, current: sentIn),
                   "the current context changed in \(field) since the ask: not accepted")
    }
    for current in [axisContext(opening: 4), axisContext(token: "doc-2")] {
      XCTAssertNil(PresetSuggestions.accept(answer, pending: pending, current: current),
                   "another opening or document now: not accepted")
    }
    XCTAssertNil(PresetSuggestions.accept(answer, pending: pending, current: nil), "no current context: not accepted")
  }

  func testAcceptanceRejectsStaleMalformedAndOtherRequest() throws {
    let context = axisContext()
    let pending = SuggestionAsk(request: 7, context: context)
    XCTAssertNil(PresetSuggestions.accept(PresetSuggestions.answer(from: try fixtureData("suggestions-stale.json")),
                                          pending: pending, current: context), "stale")
    XCTAssertNil(PresetSuggestions.accept(nil, pending: pending, current: context), "malformed")
    let answer = PresetSuggestions.answer(from: try fixtureData("suggestions-after-axis.json"))
    XCTAssertNil(PresetSuggestions.accept(answer, pending: SuggestionAsk(request: 8, context: context), current: context),
                 "an answer to another request")
    XCTAssertNil(PresetSuggestions.requestNumber(of: Data(#"{"request":"7"}"#.utf8)))
    XCTAssertEqual(PresetSuggestions.requestNumber(of: Data(#"{"request":8,"rows":"x"}"#.utf8)), 8)
  }

  func testRequestFieldsAndWrap() {
    let end = PresetSuggestions.requestFields(request: 5, context: endContext())
    XCTAssertEqual(end["request"] as? Int, 5)
    XCTAssertEqual(end["place"] as? String, "end")
    XCTAssertNil(end["sectionId"], "Add to end leaves sectionId out")
    let after = PresetSuggestions.requestFields(request: 6, context: axisContext())
    XCTAssertEqual(after["place"] as? String, "after")
    XCTAssertEqual(after["sectionId"] as? Int, 1)
    XCTAssertEqual(PresetSuggestions.nextRequest(after: 0), 1)
    XCTAssertEqual(PresetSuggestions.nextRequest(after: 41), 42)
    XCTAssertEqual(PresetSuggestions.nextRequest(after: Int(Int32.max) - 1), Int(Int32.max))
    XCTAssertEqual(PresetSuggestions.nextRequest(after: Int(Int32.max)), 1)
  }

  func testContextNeedsTheLiveOpeningAndItsPresentation() throws {
    let snapshot = try JSONDecoder().decode(Snapshot.self, from: fixtureData("snapshot-home-progression.json"))
    let transport = TransportPresetsShown(serial: 4)
    let end = PresetSuggestions.context(opening: 4, place: .end, sectionId: nil, liveOpening: 4, snapshot: snapshot,
                                        following: false, clipboardToken: "doc-1", transport: transport, section: nil)
    XCTAssertEqual(end, SuggestionContext(opening: 4, place: .end, sectionId: nil, clipboardToken: "doc-1",
                                          revision: 10, loop: true, projectKeyName: "C Ionian",
                                          meter: MeterJSON(num: 4, den: 4)))
    XCTAssertNil(PresetSuggestions.context(opening: 3, place: .end, sectionId: nil, liveOpening: 4, snapshot: snapshot,
                                           following: false, clipboardToken: "doc-1", transport: transport,
                                           section: nil), "not the live opening")
    XCTAssertNil(PresetSuggestions.context(opening: 4, place: .end, sectionId: nil, liveOpening: 4, snapshot: snapshot,
                                           following: false, clipboardToken: "doc-1", transport: nil, section: nil),
                 "no transport presentation of that opening")
    let empty = try JSONDecoder().decode(Snapshot.self, from: fixtureData("snapshot-home-empty.json"))
    XCTAssertNil(PresetSuggestions.context(opening: 4, place: .end, sectionId: nil, liveOpening: 4, snapshot: empty,
                                           following: false, clipboardToken: "doc-1", transport: transport,
                                           section: nil), "an empty song")
    var old = snapshot
    old.revision = nil
    XCTAssertNil(PresetSuggestions.context(opening: 4, place: .end, sectionId: nil, liveOpening: 4, snapshot: old,
                                           following: false, clipboardToken: "doc-1", transport: transport,
                                           section: nil), "no revision")
    let target = SectionPresetTarget(sectionId: 2, place: .after, name: "Chorus", lineage: "doc-1")
    let shown = SectionPresetsShown(target: target, serial: 5)
    let after = PresetSuggestions.context(opening: 5, place: .after, sectionId: 2, liveOpening: 5, snapshot: snapshot,
                                          following: false, clipboardToken: "doc-1", transport: nil, section: shown)
    XCTAssertEqual(after?.place, .after)
    XCTAssertEqual(after?.sectionId, 2)
    for (what, place, sectionId, token) in [("another place", SuggestionPlace.before, 2, "doc-1"),
                                            ("another section", .after, 1, "doc-1"),
                                            ("another document", .after, 2, "doc-2")] {
      XCTAssertNil(PresetSuggestions.context(opening: 5, place: place, sectionId: sectionId, liveOpening: 5,
                                             snapshot: snapshot, following: false, clipboardToken: token,
                                             transport: nil, section: shown), what)
    }
    XCTAssertNil(PresetSuggestions.context(opening: 5, place: .after, sectionId: 2, liveOpening: 5, snapshot: snapshot,
                                           following: false, clipboardToken: "doc-1", transport: nil,
                                           section: SectionPresetsShown(target: target, serial: 6)),
                 "the shown presentation is another opening's")
  }

  func testQueryContext() {
    let context = endContext()
    XCTAssertEqual(PresetSuggestions.queryContext(current: context, targeted: false, mode: .append, accepted: nil), context)
    XCTAssertNil(PresetSuggestions.queryContext(current: context, targeted: false, mode: .replace, accepted: nil),
                 "the transport list in Replace progression asks nothing")
    XCTAssertEqual(PresetSuggestions.queryContext(current: context, targeted: true, mode: .replace, accepted: nil), context,
                   "a section list ignores the picker")
    XCTAssertNil(PresetSuggestions.queryContext(current: nil, targeted: false, mode: .append, accepted: nil))
  }

  // MARK: Rows and loads

  func testAddRowLoadIsAppendWhateverMode() throws {
    let context = endContext()
    let answer = PresetSuggestions.answer(from: try fixtureData("suggestions-end-transport.json"))
    guard case .result(let base)? = answer else { return XCTFail("the transport fixture is a result") }
    let accepted = AcceptedSuggestions(request: 7, context: context, result: base)
    let group = PresetSuggestions.group(accepted: accepted, current: context, liveOpening: 4, load: .append,
                                        action: "Add to end", pickerMode: .append)
    XCTAssertEqual(group?.heading, "Suggestions after Section 3")
    XCTAssertEqual(group?.rows.map(\.presetId), ["circle", "piano-house"])
    for row in group?.rows ?? [] {
      XCTAssertEqual(row.load, .append)
      XCTAssertEqual(row.request, 7)
      XCTAssertEqual(row.context, context)
      for mode in PresetLoadMode.allCases {
        XCTAssertEqual(PresetSuggestions.clickAllowed(row, accepted: accepted, current: context, liveOpening: 4,
                                                      pickerMode: mode), mode == .append,
                       "a click in \(mode.title) loads only while the picker is Add to end")
      }
    }
    XCTAssertNil(PresetSuggestions.group(accepted: accepted, current: context, liveOpening: 4, load: .append,
                                         action: "Add to end", pickerMode: .replace),
                 "no group is drawn while the picker is Replace progression")
    // A section answer never draws as Add to end, and an Add to end answer never as a section's.
    let target = SectionPresetsShown(target: SectionPresetTarget(sectionId: 1, place: .after, name: "Axis",
                                                                 lineage: "doc-1"), serial: 4)
    XCTAssertNil(PresetSuggestions.group(accepted: accepted, current: context, liveOpening: 4, load: .section(target),
                                         action: "Insert after Axis", pickerMode: nil))
    let sectionContext = axisContext(opening: 4)
    let sectionAnswer = PresetSuggestions.answer(from: try fixtureData("suggestions-after-axis.json"))
    guard case .result(let sectionResult)? = sectionAnswer else { return XCTFail("after-axis is a result") }
    let sectionAccepted = AcceptedSuggestions(request: 7, context: sectionContext, result: sectionResult)
    XCTAssertNil(PresetSuggestions.group(accepted: sectionAccepted, current: sectionContext, liveOpening: 4,
                                         load: .append, action: "Add to end", pickerMode: .append))
    let sectionGroup = PresetSuggestions.group(accepted: sectionAccepted, current: sectionContext, liveOpening: 4,
                                               load: .section(target), action: "Insert after Axis", pickerMode: nil)
    XCTAssertEqual(sectionGroup?.rows.map(\.load), Array(repeating: .section(target), count: 3))
    XCTAssertEqual(sectionGroup?.heading, "Suggestions")
    if let first = sectionGroup?.rows.first {
      for mode in PresetLoadMode.allCases {
        XCTAssertTrue(PresetSuggestions.clickAllowed(first, accepted: sectionAccepted, current: sectionContext,
                                                     liveOpening: 4, pickerMode: mode),
                      "a section row ignores the transport picker (\(mode.title))")
      }
    }
  }

  func testClickNeedsTheAcceptedAnswerAndTheCurrentContext() throws {
    let context = endContext()
    guard case .result(let result)? = PresetSuggestions.answer(from: try fixtureData("suggestions-end-transport.json"))
    else { return XCTFail("a result") }
    let accepted = AcceptedSuggestions(request: 7, context: context, result: result)
    let row = try XCTUnwrap(PresetSuggestions.group(accepted: accepted, current: context, liveOpening: 4, load: .append,
                                                    action: "Add to end", pickerMode: .append)?.rows.first)
    XCTAssertTrue(PresetSuggestions.clickAllowed(row, accepted: accepted, current: context, liveOpening: 4,
                                                 pickerMode: .append))
    XCTAssertFalse(PresetSuggestions.clickAllowed(row, accepted: accepted, current: context, liveOpening: 5,
                                                  pickerMode: .append), "another opening is live")
    XCTAssertFalse(PresetSuggestions.clickAllowed(row, accepted: nil, current: context, liveOpening: 4,
                                                  pickerMode: .append), "no accepted answer")
    let newer = AcceptedSuggestions(request: 8, context: context, result: result)
    XCTAssertFalse(PresetSuggestions.clickAllowed(row, accepted: newer, current: context, liveOpening: 4,
                                                  pickerMode: .append), "a newer answer was accepted since")
    let moved = SuggestionContext(opening: 4, place: .end, sectionId: nil, clipboardToken: "doc-1", revision: 3,
                                  loop: true, projectKeyName: "C Ionian", meter: MeterJSON(num: 4, den: 4))
    XCTAssertFalse(PresetSuggestions.clickAllowed(row, accepted: accepted, current: moved, liveOpening: 4,
                                                  pickerMode: .append), "the context moved on")
    XCTAssertFalse(PresetSuggestions.clickAllowed(row, accepted: accepted, current: nil, liveOpening: 4,
                                                  pickerMode: .append), "no current context")
    let empty = AcceptedSuggestions(request: 7, context: context, result: SuggestionResult(
      request: 7, revision: 2, loop: true, key: "C Ionian", meter: MeterJSON(num: 4, den: 4), place: .end,
      sectionId: nil, reference: nil, rows: []))
    XCTAssertFalse(PresetSuggestions.clickAllowed(row, accepted: empty, current: context, liveOpening: 4,
                                                  pickerMode: .append), "the preset is not among the accepted rows")
    XCTAssertNil(PresetSuggestions.group(accepted: empty, current: context, liveOpening: 4, load: .append,
                                         action: "Add to end", pickerMode: .append),
                 "an accepted empty answer draws neither heading nor group")
  }

  // MARK: Wording and speech

  func testWordingTable() {
    let fd7 = chord(5, "maj7", "FΔ7"), em7 = chord(4, "m7", "Em7"), f = chord(5, "maj", "F")
    let g7 = chord(7, "7", "G7"), c = chord(0, "maj", "C"), cadd9 = chord(0, "add9", "Cadd9")
    let am7 = chord(9, "m7", "Am7")
    let bb = chord(10, "maj", "Bb"), fsharp7 = chord(6, "7#9", "F#7#9"), fx = chord(7, "dim7", "Fxdim7")
    let c69 = chord(0, "69", "C6/9"), g7s = chord(7, "7#5#9", "G7#5#9"), a7b9 = chord(9, "7b9", "A7b9")
    let note = { (pc: Int, name: String) in SuggestionNoteJSON(pc: pc, name: name) }
    // (row, shown, spoken)
    let table: [(SuggestedPreset, String, String)] = [
      (row(.reorder), "Same chords, in another order.", "Same chords, in another order."),
      (row(.sameSet), "Same chords, in a new pattern.", "Same chords, in a new pattern."),
      (row(.keeps, named: [fd7, em7]), "Keeps FΔ7 and Em7.", "Keeps F major seventh and E minor seventh."),
      (row(.startsOn, named: [fd7, f], note: note(0, "C")), "Starts on FΔ7, which shares C with F.",
       "Starts on F major seventh, which shares C with F major."),
      (row(.endsOn, named: [g7, c], note: note(7, "G")), "Ends on G7, which shares G with C.",
       "Ends on G dominant seventh, which shares G with C major."),
      (row(.startsOn, named: [am7, am7], note: note(0, "C")), "Starts on Am7, the chord just before it.",
       "Starts on A minor seventh, the chord just before it."),
      (row(.endsOn, named: [c, c], note: note(0, "C")), "Ends on C, the chord just after it.",
       "Ends on C major, the chord just after it."),
      (row(.sharedNote, note: note(4, "E")), "Every chord in both has E.", "Every chord in both has E."),
      (row(.sameRoots, named: [c, cadd9]), "Same roots: C becomes Cadd9.", "Same roots: C major becomes C add nine."),
      (row(.sharedNote, note: note(10, "Bb")), "Every chord in both has B♭.", "Every chord in both has B flat."),
      (row(.startsOn, named: [fsharp7, bb], note: note(6, "F#")), "Starts on F♯7♯9, which shares F♯ with B♭.",
       "Starts on F sharp seventh sharp nine, which shares F sharp with B flat major."),
      (row(.endsOn, named: [fx, a7b9], note: note(7, "Fx")), "Ends on Fxdim7, which shares Fx with A7♭9.",
       "Ends on F double sharp diminished seventh, which shares F double sharp with A seventh flat nine."),
      (row(.sharedNote, note: note(9, "Bbb")), "Every chord in both has B♭♭.", "Every chord in both has B double flat."),
      (row(.sameRoots, named: [c, c69]), "Same roots: C becomes C6/9.", "Same roots: C major becomes C six nine."),
      (row(.keeps, named: [g7s, a7b9]), "Keeps G7♯5♯9 and A7♭9.",
       "Keeps G seventh sharp five sharp nine and A seventh flat nine."),
    ]
    for (row, shown, spoken) in table {
      XCTAssertEqual(PresetSuggestions.reason(row), shown)
      XCTAssertEqual(PresetSuggestions.spokenReason(row), spoken)
    }
  }

  func testHeadings() throws {
    let base = try result("suggestions-end-transport.json")
    func with(_ reference: SuggestionReferenceJSON?, place: SuggestionPlace = .end) -> SuggestionResult {
      SuggestionResult(request: 7, revision: 2, loop: true, key: "C Ionian", meter: base.meter, place: place,
                       sectionId: place == .end ? nil : 1, reference: reference, rows: base.rows)
    }
    XCTAssertEqual(PresetSuggestions.heading(with(SuggestionReferenceJSON(sectionId: 3, name: "Verse"))),
                   "Suggestions after Verse")
    XCTAssertEqual(PresetSuggestions.heading(with(SuggestionReferenceJSON(sectionId: 3, name: "Bob #2"))),
                   "Suggestions after Bob #2", "a name is never converted to glyphs")
    XCTAssertEqual(PresetSuggestions.heading(with(SuggestionReferenceJSON(sectionId: 3, name: "12-bar blues"))),
                   "Suggestions after 12-bar blues")
    XCTAssertEqual(PresetSuggestions.heading(with(SuggestionReferenceJSON(sectionId: 3, name: ""))), "Suggestions",
                   "an empty last-section name")
    XCTAssertEqual(PresetSuggestions.heading(with(SuggestionReferenceJSON(sectionId: nil, name: nil))), "Suggestions",
                   "Add to end without sections")
    XCTAssertEqual(PresetSuggestions.heading(with(SuggestionReferenceJSON(sectionId: 1, name: "Verse"), place: .after)),
                   "Suggestions", "a section place")
  }

  func testLabelsSayAndItsNotes() throws {
    let sensitive = SuggestedPreset(presetId: "sensitive", name: "Bob #2", genre: "Pop", kind: .close,
                                    chords: [chord(9, "min", "Am"), chord(5, "maj", "F"), chord(0, "maj", "C"),
                                             chord(7, "maj", "G")], form: .reorder, named: [], note: nil)
    XCTAssertEqual(PresetSuggestions.label(action: PresetSuggestions.action(place: .end, sectionHeading: nil),
                                           row: sensitive),
                   "Add to end: Bob #2, Pop, A minor, F major, C major, G major. Same chords, in another order.")
    // The section's heading, as the list shows it: a replace of Chorus, whose chords own notes, says so.
    let tracks = try JSONDecoder().decode(Snapshot.self, from: fixtureData("snapshot-tracks.json"))
    let progression = try JSONDecoder().decode(Snapshot.self, from: fixtureData("snapshot-home-progression.json"))
    let cases: [(Snapshot, SectionPlace, String)] = [
      (tracks, .replace, "Replace Chorus and its notes"), (progression, .replace, "Replace Chorus"),
      (tracks, .before, "Insert before Chorus"), (tracks, .after, "Insert after Chorus"),
    ]
    for (snapshot, place, action) in cases {
      let target = SectionPresetTarget(sectionId: 2, place: place, name: "Chorus", lineage: "doc-1")
      let heading = SectionPresets.heading(for: target, in: snapshot)
      XCTAssertEqual(PresetSuggestions.action(place: SuggestionPlace(place), sectionHeading: heading), action)
      XCTAssertTrue(PresetSuggestions.label(action: PresetSuggestions.action(place: SuggestionPlace(place),
                                                                             sectionHeading: heading),
                                            row: sensitive).hasPrefix("\(action): Bob #2, Pop, A minor"))
    }
    let jazz = SuggestedPreset(presetId: "jazz", name: "12-bar blues", genre: "Blues", kind: .secondClose,
                               chords: [chord(6, "dim7", "F#dim7"), chord(0, "69", "C6/9")], form: .keeps,
                               named: [chord(0, "7", "C7"), chord(5, "7", "F7")], note: nil)
    XCTAssertEqual(PresetSuggestions.label(action: "Replace Verse and its notes", row: jazz),
                   "Replace Verse and its notes: 12-bar blues, Blues, F sharp diminished seventh, C six nine. "
                     + "Keeps C dominant seventh and F dominant seventh.")
  }

  func testDoubleAccidentals() {
    XCTAssertEqual(ChordSymbol.spokenName(symbol: "Fxdim7", type: "dim7"), "F double sharp diminished seventh")
    XCTAssertEqual(ChordSymbol.spokenName(symbol: "Bbbmaj7", type: "maj7"), "B double flat major seventh")
    XCTAssertEqual(ChordSymbol.spokenName(symbol: "Ebbm", type: "min"), "E double flat minor")
    // The single-accidental outputs are unchanged.
    XCTAssertEqual(ChordSymbol.spokenName(symbol: "F#m7b5", type: "m7b5"), "F sharp half-diminished seventh")
    XCTAssertEqual(ChordSymbol.spokenName(symbol: "Bbmaj7", type: "maj7"), "B flat major seventh")
    XCTAssertEqual(ChordSymbol.spokenName(symbol: "Ebx", type: "x"), "E flat x")
    XCTAssertEqual(ChordSymbol.spokenName(symbol: "C", type: "maj"), "C major")
    XCTAssertEqual(ChordSymbol.spokenName(symbol: "Bmb5", type: "dim"), "B diminished")
    XCTAssertEqual(ChordSymbol.spokenNote("Bb"), "B flat")
    XCTAssertEqual(ChordSymbol.spokenNote("Fx"), "F double sharp")
    XCTAssertEqual(ChordSymbol.spokenNote("Ebb"), "E double flat")
    XCTAssertEqual(ChordSymbol.spokenNote("F#"), "F sharp")
    XCTAssertEqual(ChordSymbol.spokenNote("C"), "C")
    // Shown with the existing glyph conversion only: x stays, each b becomes ♭.
    XCTAssertEqual(ChordSymbol.glyphs("Fxdim7"), "Fxdim7")
    XCTAssertEqual(ChordSymbol.glyphs("Bbb"), "B♭♭")
  }

  func testFollowingBlocksQueries() throws {
    XCTAssertTrue(LinkGate.allowsSuggestionQuery(following: false))
    XCTAssertFalse(LinkGate.allowsSuggestionQuery(following: true))
    let snapshot = try JSONDecoder().decode(Snapshot.self, from: fixtureData("snapshot-home-progression.json"))
    XCTAssertNil(PresetSuggestions.context(opening: 4, place: .end, sectionId: nil, liveOpening: 4, snapshot: snapshot,
                                           following: true, clipboardToken: "doc-1",
                                           transport: TransportPresetsShown(serial: 4), section: nil),
                 "no context, so no query, while this instance follows another ChordLab")
  }
}
