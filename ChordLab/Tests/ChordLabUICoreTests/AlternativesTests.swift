import Foundation
import XCTest
@testable import ChordLabUICore

/// Try another chord, the editor's side (UI/Core/Alternatives.swift; plan D14–D19, D31): the engine's five answer
/// fixtures, the shape check and its mutations, the rule that freezes the first answer, the current row, the swap's
/// checks, and what the rows show and speak.
final class AlternativesTests: XCTestCase {
  /// The five answer fixtures the engine writes (plan Task 5).
  static let fixtureNames = [
    "alternatives-cmaj7-c-major.json", "alternatives-e7-a-minor.json", "alternatives-g-c-major.json",
    "alternatives-missing-event.json", "alternatives-stale.json",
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

  /// The G list (event 7 in C major), decoded.
  private func gResult(request: Int? = nil, eventId: Int? = nil) throws -> AlternativesResult {
    var object = try fixtureObject("alternatives-g-c-major.json")
    if let request { object["request"] = request }
    if let eventId { object["eventId"] = eventId }
    guard case .result(let result)? = AlternativesJSON.decode(try data(object)) else {
      throw XCTSkip("unreachable: the G fixture does not decode")   // testDecodesEveryAlternativesFixture fails first
    }
    return result
  }

  private let cMajor = KeyJSON(tonic: TonicJSON(letter: "C", alter: 0), mode: "Ionian")
  private let g = AlternativeChord(root: 7, type: "maj")
  private let em = AlternativeChord(root: 4, type: "min")

  private func target(eventId: Int = 7, chord: AlternativeChord? = nil, key: KeyJSON? = nil,
                      token: String = "doc-1", octave: Int = 0) -> AlternativesTarget {
    AlternativesTarget(eventId: eventId, chord: chord ?? g, projectKey: key ?? cMajor, clipboardToken: token,
                       progressionOctave: octave)
  }

  private func pending(request: Int = 41, target: AlternativesTarget? = nil) -> AlternativesOpening {
    AlternativesOpening(serial: 3, target: target ?? self.target(), request: request, answer: nil)
  }

  /// The home progression with event 4 holding `chord` (G, the fixture's start, unless told), `symbol`, alone selected
  /// unless `selection` says otherwise, in `key` (C major unless told), at the progression octave `octave`.
  private func snapshot(chord: AlternativeChord? = nil, symbol: String = "G", selection: [Int] = [4],
                        key: [String: Any]? = nil, removeEvent: Bool = false, octave: Int = 0) throws -> Snapshot {
    let chord = chord ?? g
    let url = try SnapshotTests.fixturesDirectory().appendingPathComponent("snapshot-home-progression.json")
    var object = try XCTUnwrap(JSONSerialization.jsonObject(with: Data(contentsOf: url)) as? [String: Any])
    var events = try XCTUnwrap(object["events"] as? [[String: Any]])
    for i in events.indices where events[i]["id"] as? Int == 4 {
      events[i]["root"] = chord.root
      events[i]["type"] = chord.type
      events[i]["symbol"] = symbol
    }
    if removeEvent { events.removeAll { $0["id"] as? Int == 4 } }
    object["events"] = events
    object["selectedEventIds"] = selection
    object["selectedEventId"] = selection.last.map { $0 as Any } ?? NSNull()
    if let key { object["projectKey"] = key }
    object["progressionOctave"] = ["value": octave, "min": -3, "max": 2]
    return try JSONDecoder().decode(Snapshot.self, from: JSONSerialization.data(withJSONObject: object))
  }

  /// An opening on event 4 holding the G list, frozen.
  private func frozen(serial: Int = 3) throws -> AlternativesOpening {
    AlternativesOpening(serial: serial, target: target(eventId: 4), request: nil, answer: try gResult(eventId: 4),
                        presented: true)
  }

  // MARK: Fixtures

  func testFixtureNamesAreTheFive() throws {
    let names = try FileManager.default.contentsOfDirectory(at: SnapshotTests.fixturesDirectory(),
                                                            includingPropertiesForKeys: nil)
      .map(\.lastPathComponent)
      .filter { $0.hasPrefix("alternatives-") && $0.hasSuffix(".json") }
      .sorted()
    XCTAssertEqual(names, Self.fixtureNames)
  }

  func testDecodesEveryAlternativesFixture() throws {
    for name in Self.fixtureNames {
      let decoded = AlternativesJSON.decode(try fixtureData(name))
      XCTAssertNotNil(decoded, "\(name) decodes and validates")
      XCTAssertEqual(AlternativesJSON.requestNumber(of: try fixtureData(name)), 41, name)
    }
    XCTAssertEqual(AlternativesJSON.decode(try fixtureData("alternatives-stale.json")), .stale(request: 41))
    guard case .result(let missing)? = AlternativesJSON.decode(try fixtureData("alternatives-missing-event.json")) else {
      return XCTFail("the missing-event fixture is a result")
    }
    XCTAssertEqual(missing.eventId, 99)
    XCTAssertNil(missing.start)
    XCTAssertTrue(missing.rows.isEmpty)
    XCTAssertEqual(missing.outside, AlternativesOutsideTag(text: "outside C major", spoken: "outside C major"))

    let gList = try gResult()
    XCTAssertEqual(gList.request, 41)
    XCTAssertEqual(gList.revision, 2)
    XCTAssertEqual(gList.eventId, 7)
    XCTAssertEqual(gList.projectKey, cMajor)
    XCTAssertEqual(gList.start, g)
    XCTAssertEqual(gList.rows.map(\.group), [.start, .sameRoot, .sameRoot, .sameRoot, .oneNoteDifferent,
                                             .oneNoteDifferent, .bolder, .bolder])
    XCTAssertEqual(gList.rows.map(\.symbol), ["G", "Gm", "Gsus4", "Gsus2", "Em", "Bm", "Eb", "B"])
    XCTAssertEqual(gList.rows.map(\.outsideKey), [false, true, false, false, false, true, true, true])
    XCTAssertEqual(gList.rows[0].sentence, "G, where you started.")
    XCTAssertEqual(gList.rows[0].spoken, "Where you started.")
    XCTAssertEqual(gList.rows[4], AlternativeRowJSON(group: .oneNoteDifferent, root: 4, type: "min", symbol: "Em",
                                                     roman: "iii", sentence: "Keeps G and B. D moves up to E.",
                                                     spoken: "Keeps G and B. D moves up to E.", outsideKey: false,
                                                     voicing: [64, 67, 71]))
    XCTAssertEqual(gList.rows[5].spoken, "Keeps B and D. G moves down to F sharp.")
    XCTAssertEqual(gList.rows[0].voicing, [67, 71, 74])

    guard case .result(let e7)? = AlternativesJSON.decode(try fixtureData("alternatives-e7-a-minor.json")),
          case .result(let cmaj7)? = AlternativesJSON.decode(try fixtureData("alternatives-cmaj7-c-major.json")) else {
      return XCTFail("the E7 and CΔ7 fixtures are results")
    }
    XCTAssertEqual(e7.start, AlternativeChord(root: 4, type: "7"))
    XCTAssertEqual(e7.outside.text, "outside A minor")
    XCTAssertEqual(e7.projectKey, KeyJSON(tonic: TonicJSON(letter: "A", alter: 0), mode: "Aeolian"))
    XCTAssertEqual(cmaj7.start, AlternativeChord(root: 0, type: "maj7"))
    XCTAssertEqual(cmaj7.rows.first?.group, .start)
  }

  // MARK: D31 mutations, one test per rule

  private func mutated(_ name: String, _ edit: (inout [String: Any]) -> Void) throws -> [String: Any] {
    var object = try fixtureObject(name)
    edit(&object)
    return object
  }

  /// The G fixture with its rows edited.
  private func rows(_ edit: (inout [[String: Any]]) -> Void) throws -> [String: Any] {
    try mutated("alternatives-g-c-major.json") { object in
      var rows = object["rows"] as? [[String: Any]] ?? []
      edit(&rows)
      object["rows"] = rows
    }
  }

  private func assertRejected(_ cases: [(String, [String: Any])], file: StaticString = #filePath,
                              line: UInt = #line) throws {
    for (name, object) in cases {
      XCTAssertNil(AlternativesJSON.decode(try data(object)), "\(name) is rejected", file: file, line: line)
    }
  }

  private let present = "alternatives-g-c-major.json"
  private let missing = "alternatives-missing-event.json"
  private let stale = "alternatives-stale.json"

  func testRejectsStaleThatIsNotExactlyTheStaleShape() throws {
    try assertRejected([
      ("stale with an extra member", try mutated(stale) { $0["eventId"] = 7 }),
      ("stale false", try mutated(stale) { $0["stale"] = false }),
      ("stale 1", try mutated(stale) { $0["stale"] = 1 }),
      ("stale with a row", try mutated(stale) { $0["rows"] = [["group": "start"]] }),
      ("stale without rows", try mutated(stale) { $0["rows"] = nil }),
      ("stale on a normal answer", try mutated(present) { $0["stale"] = true }),
      ("stale on a missing-event answer", try mutated(missing) { $0["stale"] = false }),
    ])
  }

  func testRejectsMissingEventThatIsNotExactlyTheMissingShape() throws {
    let gRows = try fixtureObject(present)["rows"] as Any
    try assertRejected([
      ("no start member", try mutated(missing) { $0["start"] = nil }),
      ("null start with rows", try mutated(missing) { $0["rows"] = gRows }),
      ("missing without revision", try mutated(missing) { $0["revision"] = nil }),
      ("missing without projectKey", try mutated(missing) { $0["projectKey"] = nil }),
      ("missing without outside", try mutated(missing) { $0["outside"] = nil }),
      ("missing without eventId", try mutated(missing) { $0["eventId"] = nil }),
      ("missing without rows", try mutated(missing) { $0["rows"] = nil }),
    ])
  }

  func testRejectsSchemaOtherThanOne() throws {
    try assertRejected([
      ("schema 2", try mutated(present) { $0["schema"] = 2 }),
      ("schema 0", try mutated(missing) { $0["schema"] = 0 }),
      ("no schema", try mutated(present) { $0["schema"] = nil }),
      ("schema a string", try mutated(stale) { $0["schema"] = "1" }),
      ("schema true", try mutated(present) { $0["schema"] = true }),
    ])
  }

  func testRejectsIntegersOutOfBounds() throws {
    try assertRejected([
      ("request 0", try mutated(present) { $0["request"] = 0 }),
      ("request above INT_MAX", try mutated(present) { $0["request"] = Int(Int32.max) + 1 }),
      ("stale request 0", try mutated(stale) { $0["request"] = 0 }),
      ("stale request negative", try mutated(stale) { $0["request"] = -41 }),
      ("eventId 0", try mutated(present) { $0["eventId"] = 0 }),
      ("eventId above INT_MAX", try mutated(missing) { $0["eventId"] = Int(Int32.max) + 1 }),
      ("negative revision", try mutated(present) { $0["revision"] = -1 }),
      ("start root 12", try mutated(present) { $0["start"] = ["root": 12, "type": "maj"] }),
      ("row root 12", try rows { $0[2]["root"] = 12 }),
      ("row root negative", try rows { $0[2]["root"] = -1 }),
    ])
  }

  func testRejectsMissingOrMistypedFields() throws {
    try assertRejected([
      ("request a string", try mutated(present) { $0["request"] = "41" }),
      ("request a fraction", try mutated(present) { $0["request"] = 41.5 }),
      ("request true", try mutated(present) { $0["request"] = true }),
      ("no eventId", try mutated(present) { $0["eventId"] = nil }),
      ("no revision", try mutated(present) { $0["revision"] = nil }),
      ("no projectKey", try mutated(present) { $0["projectKey"] = nil }),
      ("projectKey without a mode", try mutated(present) { $0["projectKey"] = ["tonic": ["letter": "C", "alter": 0]] }),
      ("no outside", try mutated(present) { $0["outside"] = nil }),
      ("outside without spoken", try mutated(present) { $0["outside"] = ["text": "outside C major"] }),
      ("start without a type", try mutated(present) { $0["start"] = ["root": 7] }),
      ("no rows", try mutated(present) { $0["rows"] = nil }),
      ("rows an object", try mutated(present) { $0["rows"] = ["group": "start"] }),
      ("row without a type", try rows { $0[2]["type"] = nil }),
      ("row symbol a number", try rows { $0[2]["symbol"] = 5 }),
      ("row without roman", try rows { $0[2]["roman"] = nil }),
      ("row without sentence", try rows { $0[2]["sentence"] = nil }),
      ("row without spoken", try rows { $0[2]["spoken"] = nil }),
      ("row outsideKey 0", try rows { $0[2]["outsideKey"] = 0 }),
      ("row without outsideKey", try rows { $0[2]["outsideKey"] = nil }),
      ("row without voicing", try rows { $0[2]["voicing"] = nil }),
    ])
    XCTAssertNil(AlternativesJSON.decode(Data("[]".utf8)), "an array")
    XCTAssertNil(AlternativesJSON.decode(Data("{\"schema\":1,".utf8)), "not JSON")
  }

  func testRejectsStartRowThatIsNotFirstOnceAndEqual() throws {
    try assertRejected([
      ("start other than the start row", try mutated(present) { $0["start"] = ["root": 0, "type": "maj"] }),
      ("start of another type", try mutated(present) { $0["start"] = ["root": 7, "type": "min"] }),
      ("non-null start, no rows", try mutated(present) { $0["rows"] = [Any]() }),
      ("start row not first", try rows { $0.swapAt(0, 1) }),
      ("no start row", try rows { $0.removeFirst() }),
      ("a second start row", try rows { $0.append($0[0]) }),
    ])
  }

  func testRejectsGroupsUnknownOutOfOrderOrOverThree() throws {
    try assertRejected([
      ("an unknown group", try rows { $0[1]["group"] = "fancy" }),
      ("groups out of order", try rows { $0.swapAt(3, 4) }),
      ("Bolder before Same root", try rows { $0.swapAt(1, 7) }),
      ("four Same root rows", try rows { $0.insert($0[1], at: 1) }),
      ("four Bolder rows", try rows { $0.append(contentsOf: [$0[6], $0[7]]) }),
    ])
    XCTAssertNotNil(AlternativesJSON.decode(try data(try rows { $0.removeSubrange(1...5) })),
                    "a group may be absent")
  }

  func testRejectsVoicingOutOfBounds() throws {
    try assertRejected([
      ("empty voicing", try rows { $0[2]["voicing"] = [Int]() }),
      ("nine voices", try rows { $0[2]["voicing"] = Array(60...68) }),
      ("a voice of 128", try rows { $0[2]["voicing"] = [60, 128] }),
      ("a negative voice", try rows { $0[2]["voicing"] = [-1, 60] }),
      ("a voice as a string", try rows { $0[2]["voicing"] = ["60"] }),
      ("a fractional voice", try rows { $0[2]["voicing"] = [60.5] }),
    ])
    XCTAssertNotNil(AlternativesJSON.decode(try data(try rows { $0[2]["voicing"] = Array(60...67) })), "eight voices")
    XCTAssertNotNil(AlternativesJSON.decode(try data(try rows { $0[2]["voicing"] = [0, 127] })), "the bounds")
    XCTAssertNotNil(AlternativesJSON.decode(try fixtureData(present)), "the unedited fixture")
  }

  /// Review round 1, finding 7: two rows with one chord identity (a repeated alternative, the start chord again in a
  /// group) are malformed, so no list can mark one of two equal rows current; and such an answer ends the opening.
  func testRejectsDuplicateChordIdentities() throws {
    try assertRejected([
      ("a repeated alternative", try rows { $0.insert($0[4], at: 5) }),
      ("the start chord under Same root", try rows { rows in
        rows[1]["type"] = "maj"
        rows[1]["symbol"] = "G"
      }),
      ("the start chord under Bolder", try rows { rows in
        rows[7]["root"] = 7
        rows[7]["type"] = "maj"
      }),
      ("two equal rows in two groups", try rows { rows in
        rows[6]["root"] = 4
        rows[6]["type"] = "min"
      }),
    ])
    var duplicate = try fixtureObject(present)
    var list = duplicate["rows"] as! [[String: Any]]
    list.insert(list[4], at: 5)
    duplicate["rows"] = list
    XCTAssertEqual(AlternativesModel.reply(try data(duplicate), to: pending(), lineage: "doc-1"), .end,
                   "a rejected answer ends the opening")
  }

  /// Review round 1, finding 7: a type outside the chord dictionary the editor knows (`ChordSymbol.spokenQualities`, the
  /// engine's 39 types) is malformed, in a row or in `start`: an empty type would make an invalid replacement.
  func testRejectsTypesOutsideTheDictionary() throws {
    try assertRejected([
      ("an empty row type", try rows { $0[3]["type"] = "" }),
      ("an unknown row type", try rows { $0[3]["type"] = "fancy" }),
      ("a type of another case", try rows { $0[3]["type"] = "MAJ" }),
      ("an empty start type", try mutated(present) { object in
        object["start"] = ["root": 7, "type": ""]
        var rows = object["rows"] as! [[String: Any]]
        rows[0]["type"] = ""
        object["rows"] = rows
      }),
    ])
    XCTAssertEqual(ChordSymbol.spokenQualities.count, 39)
    for name in Self.fixtureNames { XCTAssertNotNil(AlternativesJSON.decode(try fixtureData(name)), name) }
  }

  /// Review round 1, finding 7: a Same root row on another root than the start's is malformed.
  func testRejectsSameRootRowOnAnotherRoot() throws {
    try assertRejected([("Gm moved to A", try rows { $0[1]["root"] = 9 })])
    XCTAssertNotNil(AlternativesJSON.decode(try data(try rows { $0[4]["root"] = 9 })),
                    "another group may hold any root")
  }

  /// Review round 1, finding 8: `revision` is the engine's unsigned 64-bit value, decoded exactly; a boolean, a
  /// fraction, a negative value or one past UInt64.max is not.
  func testDecodesRevisionAsUnsigned64() throws {
    for value in ["9223372036854775808", "18446744073709551615", "0"] {
      let text = String(decoding: try fixtureData(present), as: UTF8.self)
        .replacingOccurrences(of: "\"revision\":2", with: "\"revision\":\(value)")
      XCTAssertNotEqual(text, String(decoding: try fixtureData(present), as: UTF8.self), "the fixture has revision 2")
      guard case .result(let result)? = AlternativesJSON.decode(Data(text.utf8)) else {
        XCTFail("revision \(value) decodes"); continue
      }
      XCTAssertEqual(result.revision, UInt64(value), "revision \(value) exact")
    }
    for value in ["18446744073709551616", "-1", "2.5", "1e3", "true", "\"2\""] {
      let text = String(decoding: try fixtureData(present), as: UTF8.self)
        .replacingOccurrences(of: "\"revision\":2", with: "\"revision\":\(value)")
      XCTAssertNil(AlternativesJSON.decode(Data(text.utf8)), "revision \(value) is rejected")
    }
  }

  /// Review round 1, finding 2: a press keeps the chord it was made on only while every snapshot since shows that chord;
  /// the first that shows another loses it for good, even if a later one (an undo) shows it again.
  func testPressLosesItsChordOnAnyDifferentSnapshot() throws {
    let f = AlternativeChord(root: 5, type: "maj")
    XCTAssertEqual(AlternativesModel.pressedChord(g, eventId: 4, after: try snapshot()), g, "unchanged")
    let edited = AlternativesModel.pressedChord(g, eventId: 4, after: try snapshot(chord: f, symbol: "F"))
    XCTAssertNil(edited, "changed elsewhere: lost")
    XCTAssertNil(AlternativesModel.pressedChord(edited, eventId: 4, after: try snapshot()), "undone: still lost")
    XCTAssertNil(AlternativesModel.pressedChord(g, eventId: 4, after: try snapshot(removeEvent: true)), "gone: lost")
    let opening = try frozen()
    XCTAssertNil(AlternativesModel.swapCommand(index: 4, serial: 3, opening: opening, pressedOn: edited,
                                               snapshot: try snapshot(), lineage: "doc-1"),
                 "after the edit and the undo nothing swaps")
  }

  // MARK: The answer and the opening (D16)

  func testIgnoresOtherRequestEvenStale() throws {
    let opening = pending(request: 42)
    XCTAssertEqual(AlternativesModel.reply(try fixtureData("alternatives-stale.json"), to: opening, lineage: "doc-1"),
                   .ignore, "an older stale reply")
    XCTAssertEqual(AlternativesModel.reply(try fixtureData("alternatives-g-c-major.json"), to: opening,
                                           lineage: "doc-1"), .ignore, "an older normal reply")
    XCTAssertEqual(AlternativesModel.reply(Data("{".utf8), to: opening, lineage: "doc-1"), .ignore,
                   "a payload without a request")
    XCTAssertEqual(AlternativesModel.reply(try fixtureData("alternatives-g-c-major.json"), to: nil, lineage: "doc-1"),
                   .ignore, "no opening")
  }

  func testPendingStaleEndsOpening() throws {
    XCTAssertEqual(AlternativesModel.reply(try fixtureData("alternatives-stale.json"), to: pending(), lineage: "doc-1"),
                   .end)
    XCTAssertEqual(AlternativesModel.reply(try fixtureData("alternatives-missing-event.json"),
                                           to: pending(target: target(eventId: 99)), lineage: "doc-1"),
                   .end, "the event is missing")
    var malformed = try fixtureObject("alternatives-g-c-major.json")
    malformed["schema"] = 2
    XCTAssertEqual(AlternativesModel.reply(try data(malformed), to: pending(), lineage: "doc-1"), .end, "malformed")
  }

  func testRejectsWrongStartOrKey() throws {
    let answer = try fixtureData("alternatives-g-c-major.json")
    XCTAssertEqual(AlternativesModel.reply(answer, to: pending(), lineage: "doc-1"), .freeze(try gResult()),
                   "the target's answer")
    XCTAssertEqual(AlternativesModel.reply(answer, to: pending(target: target(eventId: 8)), lineage: "doc-1"), .end,
                   "another event")
    XCTAssertEqual(AlternativesModel.reply(answer, to: pending(target: target(chord: em)), lineage: "doc-1"), .end,
                   "another start chord")
    let aMinor = KeyJSON(tonic: TonicJSON(letter: "A", alter: 0), mode: "Aeolian")
    XCTAssertEqual(AlternativesModel.reply(answer, to: pending(target: target(key: aMinor)), lineage: "doc-1"), .end,
                   "another project key")
    XCTAssertEqual(AlternativesModel.reply(answer, to: pending(), lineage: "doc-2"), .end, "another document")
  }

  func testFirstAnswerFrozen() throws {
    var opening = pending()
    guard case .freeze(let first) = AlternativesModel.reply(try fixtureData("alternatives-g-c-major.json"),
                                                            to: opening, lineage: "doc-1") else {
      return XCTFail("the first answer is frozen")
    }
    opening.answer = first
    opening.request = nil
    var other = try fixtureObject("alternatives-g-c-major.json")
    other["revision"] = 3
    XCTAssertEqual(AlternativesModel.reply(try data(other), to: opening, lineage: "doc-1"), .ignore,
                   "a later answer to the same request")
    opening.request = 41   // even with the request still named, an opening with a list waits for nothing
    XCTAssertEqual(AlternativesModel.reply(try data(other), to: opening, lineage: "doc-1"), .ignore)
  }

  func testRequestCounterWraps() {
    XCTAssertEqual(AlternativesModel.nextRequest(after: 0), 1)
    XCTAssertEqual(AlternativesModel.nextRequest(after: 1), 2)
    XCTAssertEqual(AlternativesModel.nextRequest(after: Int(Int32.max) - 1), Int(Int32.max))
    XCTAssertEqual(AlternativesModel.nextRequest(after: Int(Int32.max)), 1)
    XCTAssertEqual(AlternativesModel.nextRequest(after: -5), 1)
    XCTAssertEqual(AlternativesModel.requestFields(request: 41, eventId: 7) as NSDictionary,
                   ["request": 41, "eventId": 7] as NSDictionary)
  }

  // MARK: The menu, the target and the opening's life (D14, D15, D17)

  func testMenuItemAndTarget() throws {
    XCTAssertEqual(AlternativesModel.menuItem(selection: [4]).title, "Try another chord…")
    XCTAssertTrue(AlternativesModel.menuItem(selection: []).enabled)
    XCTAssertEqual(AlternativesModel.menuItem(selection: [2, 3]).title, "Try another chord (select one chord)")
    XCTAssertFalse(AlternativesModel.menuItem(selection: [2, 3]).enabled)
    let one = try snapshot()
    XCTAssertEqual(AlternativesModel.target(eventId: 4, snapshot: one, lineage: "doc-1", following: false),
                   target(eventId: 4))
    XCTAssertEqual(AlternativesModel.target(eventId: 1, snapshot: one, lineage: "doc-1", following: false)?.chord,
                   AlternativeChord(root: 0, type: "maj"), "an unselected block")
    XCTAssertNil(AlternativesModel.target(eventId: 4, snapshot: one, lineage: "doc-1", following: true), "following")
    XCTAssertNil(AlternativesModel.target(eventId: 9, snapshot: one, lineage: "doc-1", following: false), "no event")
    XCTAssertNil(AlternativesModel.target(eventId: 1, snapshot: try snapshot(selection: [2, 3]), lineage: "doc-1",
                                          following: false), "a block outside a multi-selection")
    let t = target(eventId: 4)
    XCTAssertTrue(AlternativesModel.isCurrent(t, snapshot: one, lineage: "doc-1", following: false))
    XCTAssertFalse(AlternativesModel.isCurrent(t, snapshot: one, lineage: "doc-2", following: false), "another document")
    XCTAssertFalse(AlternativesModel.isCurrent(t, snapshot: try snapshot(chord: em, symbol: "Em"), lineage: "doc-1",
                                               following: false), "another chord")
    XCTAssertFalse(AlternativesModel.isCurrent(t, snapshot: try snapshot(removeEvent: true), lineage: "doc-1",
                                               following: false), "the event gone")
  }

  func testOpeningLifetime() throws {
    let opening = try frozen()
    XCTAssertTrue(AlternativesModel.survives(opening, snapshot: try snapshot(), lineage: "doc-1", following: false))
    XCTAssertTrue(AlternativesModel.survives(opening, snapshot: try snapshot(chord: em, symbol: "Em"), lineage: "doc-1",
                                             following: false), "a swap only moves the marker")
    XCTAssertFalse(AlternativesModel.survives(opening, snapshot: try snapshot(removeEvent: true), lineage: "doc-1",
                                              following: false), "the event removed")
    XCTAssertFalse(AlternativesModel.survives(opening, snapshot: try snapshot(selection: [3]), lineage: "doc-1",
                                              following: false), "another block selected")
    XCTAssertFalse(AlternativesModel.survives(opening, snapshot: try snapshot(selection: [3, 4]), lineage: "doc-1",
                                              following: false), "no longer the sole selection")
    XCTAssertFalse(AlternativesModel.survives(opening, snapshot: try snapshot(selection: []), lineage: "doc-1",
                                              following: false), "nothing selected")
    XCTAssertFalse(AlternativesModel.survives(opening, snapshot: try snapshot(key: ["mode": "Aeolian",
                                                                                     "tonic": ["letter": "A", "alter": 0]]),
                                              lineage: "doc-1", following: false), "the project key changed")
    XCTAssertFalse(AlternativesModel.survives(opening, snapshot: try snapshot(), lineage: "doc-2", following: false),
                   "another document")
    XCTAssertFalse(AlternativesModel.survives(opening, snapshot: try snapshot(), lineage: "doc-1", following: true),
                   "following")
  }

  /// Rows never play at an old octave (progression octave design O14): a target asks only at the setting it was taken
  /// at, and an open list, answered or not, closes when the setting changes.
  func testAChangedProgressionOctaveEndsTheTargetAndTheOpening() throws {
    let same = try snapshot(octave: -2)
    let changed = try snapshot(octave: -1)
    let t = try XCTUnwrap(AlternativesModel.target(eventId: 4, snapshot: same, lineage: "doc-1", following: false))
    XCTAssertEqual(t, target(eventId: 4, octave: -2), "the target records the snapshot's setting")
    XCTAssertTrue(AlternativesModel.isCurrent(t, snapshot: same, lineage: "doc-1", following: false))
    XCTAssertFalse(AlternativesModel.isCurrent(t, snapshot: changed, lineage: "doc-1", following: false))
    let answered = AlternativesOpening(serial: 3, target: t, request: nil, answer: try gResult(eventId: 4), presented: true)
    for opening in [pending(target: t), answered] {
      XCTAssertTrue(AlternativesModel.survives(opening, snapshot: same, lineage: "doc-1", following: false))
      XCTAssertFalse(AlternativesModel.survives(opening, snapshot: changed, lineage: "doc-1", following: false))
    }
  }

  // MARK: The current row (D17)

  func testCurrentRowFollowsSnapshot() throws {
    let result = try gResult(eventId: 4)
    func current(_ snapshot: Snapshot) -> Int? {
      AlternativesModel.currentRow(in: result, chord: AlternativesModel.chord(of: 4, in: snapshot))
    }
    XCTAssertEqual(current(try snapshot()), 0, "the start row at the opening")
    XCTAssertEqual(current(try snapshot(chord: em, symbol: "Em")), 4, "after the swap to Em")
    XCTAssertEqual(current(try snapshot()), 0, "after undo")
    XCTAssertEqual(current(try snapshot(chord: em, symbol: "Em")), 4, "after redo")
    XCTAssertNil(current(try snapshot(chord: AlternativeChord(root: 9, type: "min"), symbol: "Am")),
                 "an unrelated edit of the same event marks none")
    XCTAssertEqual(current(try snapshot(chord: g)), 0, "a swap back to the start row")
    XCTAssertNil(current(try snapshot(removeEvent: true)), "no event, no current row")
  }

  // MARK: Swapping (D18)

  func testQuickClickSwapsAndTheRuleIsShared() {
    XCTAssertTrue(AlternativesModel.releaseSwaps(PressRelease(reason: .buttonUp, heldSeconds: 0.1)))
    XCTAssertFalse(AlternativesModel.releaseSwaps(PressRelease(reason: .buttonUp, heldSeconds: 0.35)))
    XCTAssertFalse(AlternativesModel.releaseSwaps(PressRelease(reason: .dragged)))
    XCTAssertFalse(AlternativesModel.releaseSwaps(PressRelease(reason: .disappeared)))
    XCTAssertFalse(AlternativesModel.releaseSwaps(PressRelease(reason: .superseded)))
  }

  func testCommitNeedsChordCapturedAtPress() throws {
    let opening = try frozen()
    let now = try snapshot()
    let command = AlternativesModel.swapCommand(index: 4, serial: 3, opening: opening, pressedOn: g, snapshot: now,
                                                lineage: "doc-1")
    XCTAssertEqual(command as NSDictionary?, ["cmd": "replaceChord", "id": 4, "root": 4, "type": "min"] as NSDictionary)
    let f = AlternativeChord(root: 5, type: "maj")
    XCTAssertNil(AlternativesModel.swapCommand(index: 4, serial: 3, opening: opening, pressedOn: g,
                                               snapshot: try snapshot(chord: f, symbol: "F"), lineage: "doc-1"),
                 "the chord changed from elsewhere during the press")
    XCTAssertNil(AlternativesModel.swapCommand(index: 4, serial: 3, opening: opening, pressedOn: f,
                                               snapshot: now, lineage: "doc-1"), "pressed on another chord")
    XCTAssertNil(AlternativesModel.swapCommand(index: 4, serial: 3, opening: opening, pressedOn: nil,
                                               snapshot: now, lineage: "doc-1"), "nothing captured")
    XCTAssertNil(AlternativesModel.swapCommand(index: 0, serial: 3, opening: opening, pressedOn: g, snapshot: now,
                                               lineage: "doc-1"), "the current row does nothing")
    XCTAssertEqual(AlternativesModel.swapCommand(index: 0, serial: 3, opening: opening, pressedOn: em,
                                                 snapshot: try snapshot(chord: em, symbol: "Em"),
                                                 lineage: "doc-1")?["root"] as? Int, 7, "the start row swaps back")
    XCTAssertNil(AlternativesModel.swapCommand(index: 4, serial: 4, opening: opening, pressedOn: g, snapshot: now,
                                               lineage: "doc-1"), "another opening")
    XCTAssertNil(AlternativesModel.swapCommand(index: 8, serial: 3, opening: opening, pressedOn: g, snapshot: now,
                                               lineage: "doc-1"), "out of range")
    XCTAssertNil(AlternativesModel.swapCommand(index: 4, serial: 3, opening: opening, pressedOn: g, snapshot: now,
                                               lineage: "doc-2"), "another document")
    XCTAssertNil(AlternativesModel.swapCommand(index: 4, serial: 3, opening: opening, pressedOn: g,
                                               snapshot: try snapshot(key: ["mode": "Aeolian",
                                                                            "tonic": ["letter": "A", "alter": 0]]),
                                               lineage: "doc-1"), "another key")
    XCTAssertNil(AlternativesModel.swapCommand(index: 4, serial: 3, opening: opening, pressedOn: g,
                                               snapshot: try snapshot(removeEvent: true), lineage: "doc-1"),
                 "the event gone")
    var unanswered = opening
    unanswered.answer = nil
    XCTAssertNil(AlternativesModel.swapCommand(index: 4, serial: 3, opening: unanswered, pressedOn: g, snapshot: now,
                                               lineage: "doc-1"), "no list")
    XCTAssertNil(AlternativesModel.swapCommand(index: 4, serial: 3, opening: nil, pressedOn: g, snapshot: now,
                                               lineage: "doc-1"), "no opening")
  }

  /// A block with a moved note (move a note design M7): a row sends the plain `replaceChord`, which puts the notes home;
  /// the rows sound their own notes; and the row of the chord the block already has is still the current one, which
  /// sends nothing.
  func testAMovedBlockChangesNothingInTheList() throws {
    let url = try SnapshotTests.fixturesDirectory().appendingPathComponent("snapshot-home-progression.json")
    var object = try XCTUnwrap(JSONSerialization.jsonObject(with: Data(contentsOf: url)) as? [String: Any])
    var events = try XCTUnwrap(object["events"] as? [[String: Any]])
    for i in events.indices where events[i]["id"] as? Int == 4 {   // G with its root up
      events[i]["root"] = 7
      events[i]["type"] = "maj"
      events[i]["symbol"] = "G"
      events[i]["voicing"] = [71, 74, 79]
      events[i]["voicingNames"] = ["B4", "D5", "G5"]
      events[i]["voicingTones"] = [1, 2, 0]
      events[i]["toneMoves"] = [1, 0, 0]
      events[i]["manualVoicing"] = true
    }
    object["events"] = events
    object["selectedEventIds"] = [4]
    object["selectedEventId"] = 4
    let moved = try JSONDecoder().decode(Snapshot.self, from: JSONSerialization.data(withJSONObject: object))
    XCTAssertEqual(moved.events[3].toneMoves, [1, 0, 0])
    let opening = try frozen()
    let rows = try XCTUnwrap(opening.answer).rows
    XCTAssertEqual(AlternativesModel.swapCommand(index: 4, serial: 3, opening: opening, pressedOn: g, snapshot: moved,
                                                 lineage: "doc-1") as NSDictionary?,
                   ["cmd": "replaceChord", "id": 4, "root": 4, "type": "min"] as NSDictionary)
    XCTAssertEqual(AlternativesModel.pitches(rows[4]), [64, 67, 71], "Em's own notes")
    XCTAssertEqual(AlternativesModel.pitches(rows[0]), [67, 71, 74], "G's own notes, not the moved 71 74 79")
    XCTAssertEqual(AlternativesModel.currentRow(in: try XCTUnwrap(opening.answer),
                                                chord: AlternativesModel.chord(of: 4, in: moved)), 0)
    XCTAssertNil(AlternativesModel.swapCommand(index: 0, serial: 3, opening: opening, pressedOn: g, snapshot: moved,
                                               lineage: "doc-1"), "the chord it already has sends nothing, moved or not")
  }

  func testPreviewIdAndPitches() throws {
    XCTAssertEqual(AlternativesModel.previewId(serial: 3, index: 4), "alt-3-4")
    let row = AlternativeRowJSON(group: .bolder, root: 0, type: "maj", symbol: "C", roman: "I", sentence: "",
                                 spoken: "", outsideKey: false, voicing: [-1, 60, 64, 67, 128, 70, 72, 74, 76, 77, 79])
    XCTAssertEqual(AlternativesModel.pitches(row), [60, 64, 67, 70, 72, 74, 76, 77])
  }

  // MARK: Display (D19)

  func testSectionsAndEmptyLine() throws {
    let result = try gResult()
    let sections = AlternativesModel.sections(result, current: 4)
    XCTAssertEqual(sections.map(\.heading), [nil, "Same root", "One note different", "Bolder"])
    XCTAssertEqual(sections.map { $0.rows.map(\.index) }, [[0], [1, 2, 3], [4, 5], [6, 7]])
    XCTAssertEqual(sections.flatMap(\.rows).filter(\.current).map(\.index), [4])
    XCTAssertEqual(sections[0].rows[0].sentence, "G, where you started.")
    XCTAssertEqual(sections[2].rows[1].sentence, "Keeps B and D. G moves down to F♯.")
    XCTAssertEqual(sections[3].rows[0].symbol, "E♭")
    XCTAssertEqual(sections[3].rows[0].roman, "♭III")
    XCTAssertEqual(sections.flatMap(\.rows).compactMap(\.outside), Array(repeating: "outside C major", count: 4),
                   "the outside caption on the four outside rows")
    XCTAssertFalse(AlternativesModel.isEmpty(result))
    let onlyStart = AlternativesResult(request: 1, revision: 1, eventId: 7, projectKey: cMajor, outside: result.outside,
                                       start: g, rows: [result.rows[0]])
    XCTAssertTrue(AlternativesModel.isEmpty(onlyStart))
    XCTAssertEqual(AlternativesModel.sections(onlyStart, current: 0).count, 1)
  }

  func testRowLabels() throws {
    let result = try gResult()
    let outside = result.outside
    XCTAssertEqual(AlternativesModel.label(result.rows[4], outside: outside, current: false),
                   "E minor, iii, Keeps G and B. D moves up to E.")
    XCTAssertEqual(AlternativesModel.label(result.rows[5], outside: outside, current: false),
                   "B minor, vii, Keeps B and D. G moves down to F sharp. outside C major")
    XCTAssertEqual(AlternativesModel.label(result.rows[4], outside: outside, current: true),
                   "E minor, iii, Keeps G and B. D moves up to E., current")
    XCTAssertEqual(AlternativesModel.label(result.rows[0], outside: outside, current: true),
                   "G major, V, Where you started., current")
    XCTAssertEqual(AlternativesModel.label(result.rows[6], outside: outside, current: false),
                   "E flat major, ♭III, Keeps G. outside C major")
  }

  // MARK: The two lines about keeping a note (keep a note design K11, K12; plan D26, D26a)

  /// snapshot-keep-a-note.json (C G Am F in Verse, FΔ7 Em7 Am7 CΔ7 in Chorus), chord 2 (G) alone selected.
  private func keepSnapshot(_ patch: (inout [String: Any]) -> Void = { _ in }) throws -> Snapshot {
    let url = try SnapshotTests.fixturesDirectory().appendingPathComponent("snapshot-keep-a-note.json")
    var object = try XCTUnwrap(JSONSerialization.jsonObject(with: Data(contentsOf: url)) as? [String: Any])
    object["selectedEventIds"] = [2]
    object["selectedEventId"] = 2
    patch(&object)
    return try JSONDecoder().decode(Snapshot.self, from: JSONSerialization.data(withJSONObject: object))
  }

  /// Event `id` of `object` made `root` `type`, `symbol`.
  private func set(event id: Int, _ root: Int, _ type: String, _ symbol: String, in object: inout [String: Any]) {
    var events = object["events"] as! [[String: Any]]
    let i = events.firstIndex { $0["id"] as? Int == id }!
    events[i]["root"] = root
    events[i]["type"] = type
    events[i]["symbol"] = symbol
    object["events"] = events
  }

  /// The Verse's hint made the swap of event 2 from `from` to `to` for `note` (nil: none), the revision moved on.
  private func setVerseHint(_ hint: (from: (String, String), to: (String, String), note: (Int, String))?,
                            in object: inout [String: Any]) {
    var sections = object["sections"] as! [[String: Any]]
    if let hint {
      sections[0]["hint"] = [
        "kind": "swap", "note": ["pc": hint.note.0, "name": hint.note.1, "spoken": hint.note.1], "eventId": 2,
        "from": ["root": 7, "type": hint.from.0, "symbol": hint.from.1],
        "to": ["root": 7, "type": hint.to.0, "symbol": hint.to.1],
        "text": "Change \(hint.from.1) to \(hint.to.1) to keep \(hint.note.1) in every chord.",
        "rowText": "Keeps \(hint.note.1) in every chord.",
      ] as [String: Any]
    } else {
      sections[0]["hint"] = NSNull()
    }
    object["sections"] = sections
    object["revision"] = (object["revision"] as! Int) + 1
  }

  /// The keep line of every row of `result` in `snapshot`, by symbol.
  private func keeps(_ result: AlternativesResult, _ snapshot: Snapshot, following: Bool = false) -> [String: String] {
    var lines: [String: String] = [:]
    let rows = AlternativesModel.sections(result, current: nil, snapshot: snapshot, following: following).flatMap(\.rows)
    for row in rows {
      XCTAssertEqual(row.keeps == nil, row.keepsRevision == nil, "\(row.symbol): the line and its revision go together")
      if let line = row.keeps { lines[row.symbol] = line }
      if row.keeps != nil { XCTAssertEqual(row.keepsRevision, snapshot.revision, row.symbol) }
    }
    return lines
  }

  func testTheSharedLineForAnyChordOfTheSection() throws {
    let snapshot = try keepSnapshot()
    for id in 5...8 {
      XCTAssertEqual(AlternativesModel.sharedLine(eventId: id, snapshot: snapshot, following: false)?.sentence,
                     "Every chord has E.", "chord \(id) of Chorus")
    }
    for id in 1...4 {
      XCTAssertNil(AlternativesModel.sharedLine(eventId: id, snapshot: snapshot, following: false),
                   "chord \(id) of Verse: its hint is a swap")
    }
    XCTAssertNil(AlternativesModel.sharedLine(eventId: 5, snapshot: snapshot, following: true))
    XCTAssertNil(AlternativesModel.sharedLine(eventId: 99, snapshot: snapshot, following: false), "no such chord")
    let plain = try keepSnapshot { object in
      object["hint"] = (object["sections"] as! [[String: Any]])[1]["hint"]
      object["sections"] = [Any]()
    }
    XCTAssertEqual(AlternativesModel.sharedLine(eventId: 1, snapshot: plain, following: false)?.sentence,
                   "Every chord has E.", "without sections, the standing hint")
  }

  func testTheKeepLineOnTheOneRow() throws {
    let snapshot = try keepSnapshot()
    let result = try gResult(eventId: 2)
    XCTAssertEqual(keeps(result, snapshot), ["Gsus4": "Keeps C in every chord."])
    XCTAssertEqual(keeps(result, snapshot, following: true), [:])
    for id in [1, 3, 5] {
      XCTAssertEqual(keeps(try gResult(eventId: id), snapshot), [:], "the same rows on chord \(id)")
    }
    // Another chord of the Verse with the same symbol: the hint names event 2.
    let twice = try keepSnapshot { self.set(event: 4, 7, "maj", "G", in: &$0) }
    XCTAssertEqual(keeps(try gResult(eventId: 4), twice), [:])
    XCTAssertEqual(keeps(result, twice), ["Gsus4": "Keeps C in every chord."])
    let unrevised = try keepSnapshot { $0.removeValue(forKey: "revision") }
    XCTAssertEqual(keeps(result, unrevised), [:], "no revision to hold a swap to: no line")
  }

  func testTheKeepLineGoesWhenTheHintGoes() throws {
    let result = try gResult(eventId: 2)
    XCTAssertEqual(keeps(result, try keepSnapshot()), ["Gsus4": "Keeps C in every chord."])
    let after = try keepSnapshot { self.setVerseHint(nil, in: &$0) }
    XCTAssertEqual(keeps(result, after), [:])
    XCTAssertEqual(result, try gResult(eventId: 2), "the frozen rows are as they were")
  }

  func testTheKeepLineMovesWithTheLiveAnswer() throws {
    let result = try gResult(eventId: 2)
    let before = AlternativesModel.sections(result, current: 0, snapshot: try keepSnapshot())
    XCTAssertEqual(keeps(result, try keepSnapshot()), ["Gsus4": "Keeps C in every chord."])
    // C G Am F becomes F G Am F: now G to Gsus2 would keep A.
    let moved = try keepSnapshot { object in
      self.set(event: 1, 5, "maj", "F", in: &object)
      self.setVerseHint((("maj", "G"), ("sus2", "Gsus2"), (9, "A")), in: &object)
    }
    XCTAssertEqual(keeps(result, moved), ["Gsus2": "Keeps A in every chord."])
    let after = AlternativesModel.sections(result, current: 0, snapshot: moved)
    XCTAssertEqual(before.flatMap(\.rows).map(\.symbol), after.flatMap(\.rows).map(\.symbol))
    XCTAssertEqual(before.flatMap(\.rows).map(\.sentence), after.flatMap(\.rows).map(\.sentence))
    XCTAssertEqual(result, try gResult(eventId: 2))
  }

  func testAHintTheFrozenRowsDoNotHoldMarksNoRow() throws {
    let result = try gResult(eventId: 2)
    let snapshot = try keepSnapshot { object in
      self.set(event: 2, 7, "7", "G7", in: &object)
      self.setVerseHint((("7", "G7"), ("7sus4", "G7sus4"), (0, "C")), in: &object)
    }
    XCTAssertEqual(KeepHint.forSection(1, in: snapshot, following: false)?.sentence,
                   "Change G7 to G7sus4 to keep C in every chord.", "there is a hint")
    XCTAssertEqual(keeps(result, snapshot), [:], "its chord is in no frozen row")
  }

  func testTheLabelSpeaksTheKeepLine() throws {
    let result = try gResult(eventId: 2)
    let rows = AlternativesModel.sections(result, current: 2, snapshot: try keepSnapshot()).flatMap(\.rows)
    XCTAssertEqual(rows[2].label, "G suspended fourth, Vsus4, Same root, no third. Keeps C in every chord., current")
    let notCurrent = AlternativesModel.sections(result, current: 0, snapshot: try keepSnapshot()).flatMap(\.rows)
    XCTAssertEqual(notCurrent[2].label, "G suspended fourth, Vsus4, Same root, no third. Keeps C in every chord.")
    XCTAssertEqual(notCurrent[3].label, "G suspended second, Vsus2, Same root, no third.", "an unmarked row")
    // An outside row with both: the sentence, the keep line, then the outside tag.
    XCTAssertEqual(AlternativesModel.label(result.rows[6], outside: result.outside, current: true,
                                           keeps: "Keeps B flat in every chord."),
                   "E flat major, ♭III, Keeps G. Keeps B flat in every chord. outside C major, current")
  }

  func testSwapCommandWithARequiredRevision() throws {
    let opening = AlternativesOpening(serial: 3, target: target(eventId: 2), request: nil,
                                      answer: try gResult(eventId: 2), presented: true)
    let now = try keepSnapshot()   // revision 16
    func command(_ required: UInt64?, _ snapshot: Snapshot) -> NSDictionary? {
      AlternativesModel.swapCommand(index: 2, serial: 3, opening: opening, pressedOn: g, snapshot: snapshot,
                                    lineage: "doc-1", requiredRevision: required) as NSDictionary?
    }
    let swap: NSDictionary = ["cmd": "replaceChord", "id": 2, "root": 7, "type": "sus4"]
    XCTAssertEqual(command(16, now), swap)
    XCTAssertEqual(command(nil, now), swap, "an unmarked row")
    let later = try keepSnapshot { $0["revision"] = 17 }
    XCTAssertNil(command(16, later), "the line's promise was made at another revision")
    XCTAssertEqual(command(nil, later), swap, "as before")
    XCTAssertNil(command(16, try keepSnapshot { $0.removeValue(forKey: "revision") }))
  }
}
