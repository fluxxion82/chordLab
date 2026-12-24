import XCTest
@testable import ChordLabUICore

/// The clipboard's payload and text (UI/Core/ClipboardChords.swift, strip editing design D5).
final class ClipboardChordsTests: XCTestCase {
  /// A snapshot event with the fields the clipboard reads; the rest are placeholders.
  private func event(_ id: Int, _ root: Int, _ type: String, _ symbol: String, length: Double = 4,
                     velocity: Int = 100, inversion: Int? = 0, octave: Int? = 0, manual: Bool? = false) -> EventJSON {
    EventJSON(id: id, root: root, type: type, symbol: symbol, roman: "I", family: "Major", startBeat: 0,
              lengthBeats: length, velocity: velocity, voicing: [60], voicingNames: nil, outOfKey: nil,
              outOfKeyNames: nil, function: nil, tension: nil, inversion: inversion, octave: octave,
              manualVoicing: manual, why: nil)
  }

  private var events: [EventJSON] {
    [event(1, 0, "maj", "C"), event(2, 9, "min", "Am", length: 2.5, inversion: 1, manual: true),
     event(3, 10, "maj", "Bb", length: 0.5, velocity: 80, octave: -1, manual: true), event(4, 7, "7", "G7")]
  }

  func testChordsComeInStripOrderWithEveryField() {
    XCTAssertEqual(ClipboardChords.chords(of: events, ids: [3, 2]), [
      ClipChord(root: 9, type: "min", lengthBeats: 2.5, velocity: 100, inversion: 1, octave: 0, manualVoicing: true),
      ClipChord(root: 10, type: "maj", lengthBeats: 0.5, velocity: 80, inversion: 0, octave: -1, manualVoicing: true),
    ])
    XCTAssertEqual(ClipboardChords.chords(of: events, ids: [99]), [])
  }

  func testTheCustomTypeRoundTrips() throws {
    let chords = ClipboardChords.chords(of: events, ids: [1, 2, 3, 4])
    let data = try XCTUnwrap(ClipboardChords.encode(chords))
    XCTAssertEqual(ClipboardChords.decode(data), chords)
    let object = try XCTUnwrap(JSONSerialization.jsonObject(with: data) as? [String: Any])
    XCTAssertEqual(object["schema"] as? Int, 1)
    XCTAssertEqual((object["chords"] as? [Any])?.count, 4)
    XCTAssertNil(ClipboardChords.encode([]))
  }

  func testAnEventWithoutVoicingFieldsCopiesWithoutThem() throws {
    let older = [event(5, 2, "min", "Dm", length: 1.5, inversion: nil, octave: nil, manual: nil)]
    let chords = ClipboardChords.chords(of: older, ids: [5])
    XCTAssertEqual(chords, [ClipChord(root: 2, type: "min", lengthBeats: 1.5, velocity: 100)])
    let data = try XCTUnwrap(ClipboardChords.encode(chords))
    XCTAssertEqual(String(data: data, encoding: .utf8)?.contains("inversion"), false)
    XCTAssertEqual(ClipboardChords.decode(data), chords)
  }

  func testDecodeRefusesAnythingButChordLabsPayload() {
    let entry = #"{"root":0,"type":"maj","lengthBeats":4,"velocity":100}"#
    XCTAssertNotNil(ClipboardChords.decode(Data(#"{"schema":1,"chords":[\#(entry)]}"#.utf8)))
    XCTAssertNil(ClipboardChords.decode(Data(#"{"schema":2,"chords":[\#(entry)]}"#.utf8)), "another schema")
    XCTAssertNil(ClipboardChords.decode(Data(#"{"chords":[\#(entry)]}"#.utf8)), "no schema")
    XCTAssertNil(ClipboardChords.decode(Data(#"{"schema":1,"chords":[]}"#.utf8)), "no chords")
    XCTAssertNil(ClipboardChords.decode(Data(#"{"schema":1,"chords":[{"root":0,"lengthBeats":4,"velocity":100}]}"#.utf8)),
                 "no type")
    XCTAssertNil(ClipboardChords.decode(Data(#"{"schema":1,"chords":[{"root":"0","type":"maj","lengthBeats":4,"velocity":100}]}"#.utf8)),
                 "a mistyped root")
    XCTAssertNil(ClipboardChords.decode(Data("C – Am".utf8)), "plain text")
  }

  func testTheSymbolLineUsesTheStripsGlyphsInStripOrder() {
    XCTAssertEqual(ClipboardChords.symbolLine(of: events, ids: [4, 1, 3, 2]), "C – Am – B♭ – G7")
    XCTAssertEqual(ClipboardChords.symbolLine(of: events, ids: [2]), "Am")
  }

  func testTheInsertCommandCarriesEachEntryAsTheEngineTakesIt() throws {
    let chords = [ClipChord(root: 9, type: "min", lengthBeats: 2.5, velocity: 100, inversion: 1, octave: 0, manualVoicing: true),
                  ClipChord(root: 2, type: "min", lengthBeats: 1.5, velocity: 90)]
    let data = try JSONSerialization.data(withJSONObject: ClipboardChords.insertCommand(chords, at: 3), options: [.sortedKeys])
    XCTAssertEqual(String(data: data, encoding: .utf8),
                   #"{"chords":[{"inversion":1,"lengthBeats":2.5,"manualVoicing":true,"octave":0,"root":9,"type":"min","velocity":100},{"lengthBeats":1.5,"root":2,"type":"min","velocity":90}],"cmd":"insertChords","index":3}"#)
  }

  func testTheRemoveCommand() throws {
    let data = try JSONSerialization.data(withJSONObject: ClipboardChords.removeCommand([3, 1]), options: [.sortedKeys])
    XCTAssertEqual(String(data: data, encoding: .utf8), #"{"cmd":"removeChords","ids":[3,1]}"#)
  }

  // MARK: - Moved notes (move a note design M6, M8)

  /// The snapshot-moved-notes events: C with its root up, Am7 with its seventh down, G9 untouched, D5 with its fifth up,
  /// C with its third down.
  private func movedEvents() throws -> [EventJSON] {
    let url = try SnapshotTests.fixturesDirectory().appendingPathComponent("snapshot-moved-notes.json")
    return try JSONDecoder().decode(Snapshot.self, from: Data(contentsOf: url)).events
  }

  private func json(_ command: [String: Any]?) throws -> String {
    String(decoding: try JSONSerialization.data(withJSONObject: XCTUnwrap(command), options: [.sortedKeys]), as: UTF8.self)
  }

  func testAMovedChordCopiesItsMovesAndAnUnmovedOneHasNoSuchKey() throws {
    let events = try movedEvents()
    let chords = ClipboardChords.chords(of: events, ids: [1, 2, 3, 4, 5])
    XCTAssertEqual(chords.map(\.toneMoves), [[1, 0, 0], [0, 0, 0, -1], nil, [0, 1], [0, -1, 0]])
    let data = try XCTUnwrap(ClipboardChords.encode(chords))
    XCTAssertEqual(ClipboardChords.decode(data), chords)
    let object = try XCTUnwrap(JSONSerialization.jsonObject(with: data) as? [String: Any])
    let entries = try XCTUnwrap(object["chords"] as? [[String: Any]])
    XCTAssertEqual(entries.map { $0["toneMoves"] as? [Int] }, [[1, 0, 0], [0, 0, 0, -1], nil, [0, 1], [0, -1, 0]])
    XCTAssertFalse(entries[2].keys.contains("toneMoves"), "no key, not a null")
  }

  func testTheInsertCommandCarriesTheMoves() throws {
    let chords = ClipboardChords.chords(of: try movedEvents(), ids: [2, 3])
    XCTAssertEqual(try json(ClipboardChords.insertCommand(chords, at: 5)),
                   #"{"chords":[{"inversion":1,"lengthBeats":4,"manualVoicing":true,"octave":0,"root":9,"toneMoves":[0,0,0,-1],"type":"m7","velocity":100},{"inversion":0,"lengthBeats":4,"manualVoicing":false,"octave":0,"root":7,"type":"9","velocity":100}],"cmd":"insertChords","index":5}"#)
  }

  func testDuplicateKeepsTheMoves() throws {
    XCTAssertEqual(try json(ClipboardChords.duplicateCommand([5], events: movedEvents(), tracks: nil)),
                   #"{"chords":[{"inversion":0,"lengthBeats":4,"manualVoicing":true,"octave":0,"root":0,"toneMoves":[0,-1,0],"type":"maj","velocity":100}],"cmd":"insertChords","index":5}"#)
  }

  /// A chord of a paste from another instance loses its notes' track ids (D21), never its moves.
  func testAPasteFromAnotherInstanceKeepsTheMoves() throws {
    let bass = TrackJSON(id: 1, name: "Bass", role: .bass, mute: false, solo: false, audible: true,
                         notes: TrackNotesJSON(id: [10], pitch: [36], start: [0], length: [960], velocity: [90],
                                               anchor: [1], offset: [0], active: [true]))
    let board = FakePasteboard()
    XCTAssertTrue(ClipboardChords.copy([1], from: try movedEvents(), tracks: [bass], token: "A", to: board))
    let foreign = try XCTUnwrap(ClipboardChords.paste(from: board, ownToken: "B"))
    XCTAssertEqual(foreign.map(\.toneMoves), [[1, 0, 0]])
    XCTAssertEqual(foreign.first?.notes?.map(\.lane.trackId), [nil], "the track id is dropped")
    XCTAssertEqual(try XCTUnwrap(ClipboardChords.paste(from: board, ownToken: "A")).map(\.toneMoves), [[1, 0, 0]])
  }

  func testAnItemFromBeforeMovesStillDecodes() throws {
    let older = Data(#"{"schema":1,"token":"A","chords":[{"root":9,"type":"min","lengthBeats":2.5,"velocity":100,"inversion":1,"octave":0,"manualVoicing":true}]}"#.utf8)
    XCTAssertEqual(ClipboardChords.decode(older), [ClipChord(root: 9, type: "min", lengthBeats: 2.5, velocity: 100,
                                                             inversion: 1, octave: 0, manualVoicing: true)])
  }

  /// The released 1.1.0 reads a new item: this is its payload, field for field (ClipboardChords.swift at v1.1.0).
  func testANewItemDecodesInTheShapeOf110() throws {
    struct Chord110: Codable, Equatable {
      let root: Int
      let type: String
      let lengthBeats: Double
      let velocity: Int
      var inversion: Int?
      var octave: Int?
      var manualVoicing: Bool?
      var notes: [ClipChordNote]?
    }
    struct Payload110: Codable {
      let schema: Int
      let chords: [Chord110]
      var token: String?
    }
    let data = try XCTUnwrap(ClipboardChords.encode(ClipboardChords.chords(of: movedEvents(), ids: [1, 2]), token: "A"))
    XCTAssertTrue(String(decoding: data, as: UTF8.self).contains("toneMoves"))
    let payload = try JSONDecoder().decode(Payload110.self, from: data)
    XCTAssertEqual(payload.schema, 1)
    XCTAssertEqual(payload.token, "A")
    XCTAssertEqual(payload.chords, [
      Chord110(root: 0, type: "maj", lengthBeats: 4, velocity: 100, inversion: 0, octave: 0, manualVoicing: true),
      Chord110(root: 9, type: "m7", lengthBeats: 4, velocity: 100, inversion: 1, octave: 0, manualVoicing: true)])
  }

  // MARK: - A cut that could not be pasted back

  /// 256 five-tone chords, every note moved (or none), and 6400 notes on them, plus one note on a lane whose name is
  /// `pad` bytes long, to set the size of the paste to the byte.
  private func largeSelection(pad: Int, moved: Bool = true) -> (events: [EventJSON], tracks: [TrackJSON]) {
    let ids = Array(1...256)
    let events = ids.map { id -> EventJSON in
      var event = event(id, 11, "maj7#11", "Bmaj7#11", length: 2.5, inversion: 4, octave: -1, manual: true)
      event.toneMoves = moved ? [-1, -1, -1, -1, -1] : [0, 0, 0, 0, 0]
      return event
    }
    let anchors = ids.flatMap { Array(repeating: $0, count: 25) }
    let count = anchors.count
    func notes(_ anchors: [Int]) -> TrackNotesJSON {
      let n = anchors.count
      return TrackNotesJSON(id: Array(1...n), pitch: Array(repeating: 100, count: n), start: Array(repeating: 0, count: n),
                            length: Array(repeating: 1200, count: n), velocity: Array(repeating: 127, count: n),
                            anchor: anchors, offset: Array(repeating: 1000, count: n), active: Array(repeating: true, count: n))
    }
    XCTAssertEqual(count, 6400)
    return (events, [
      TrackJSON(id: 1, name: String(repeating: "n", count: 40), role: .lead, mute: false, solo: false, audible: true,
                notes: notes(anchors)),
      TrackJSON(id: 2, name: String(repeating: "p", count: pad), role: .bass, mute: false, solo: false, audible: true,
                notes: notes([1])),
    ])
  }

  /// The bytes `ChordLabState.send` hands the plug-in for a paste of `selection` at the strip's end: the command with the
  /// lineage and `"schema": 1`, JSON-encoded.
  private func pasteBytes(_ selection: (events: [EventJSON], tracks: [TrackJSON]), token: String) throws -> Int {
    let chords = ClipboardChords.chords(of: selection.events, ids: selection.events.map(\.id), tracks: selection.tracks)
    var message = CommandLineage.stamp(ClipboardChords.insertCommand(chords, at: 256), token: token)
    message["schema"] = 1
    return try JSONSerialization.data(withJSONObject: message).count
  }

  func testACutWhosePasteTheEngineWouldRefuseRemovesNothingAndTouchesNothing() throws {
    let limit = 1_048_576   // kMaxJsonBytes (json_api.h): the engine refuses a longer message
    let token = "6F1C0B1E-6A53-4B0C-9A53-0D0B6A0F7C11"
    let ids = Array(1...256)
    let base = try pasteBytes(largeSelection(pad: 0), token: token)
    XCTAssertLessThan(base, limit)
    let pad = limit - base

    let under = largeSelection(pad: pad)
    XCTAssertEqual(try pasteBytes(under, token: token), limit)
    let taken = FakePasteboard()
    XCTAssertEqual(ClipboardChords.cut(ids, from: under.events, tracks: under.tracks, token: token, to: taken) as NSDictionary?,
                   ["cmd": "removeChords", "ids": ids] as NSDictionary, "exactly the limit pastes back")
    XCTAssertEqual(ClipboardChords.paste(from: taken)?.count, 256)

    let over = largeSelection(pad: pad + 1)
    XCTAssertEqual(try pasteBytes(over, token: token), limit + 1)
    let board = FakePasteboard()
    XCTAssertTrue(ClipboardChords.copy([1], from: events, to: board))
    let before = board.items
    XCTAssertNil(ClipboardChords.cut(ids, from: over.events, tracks: over.tracks, token: token, to: board),
                 "one byte more: nothing is removed")
    XCTAssertEqual(board.items, before, "the pasteboard keeps what it held")
    XCTAssertEqual(board.cleared, 1, "cleared by the first copy only")

    let unmoved = largeSelection(pad: pad + 1, moved: false)
    XCTAssertNotNil(ClipboardChords.cut(ids, from: unmoved.events, tracks: unmoved.tracks, token: token, to: FakePasteboard()),
                    "the same selection without its moves is under the limit: the moves are counted")
  }

  // MARK: - Through a pasteboard

  func testACopyClearsAndWritesOneItemWithBothForms() {
    let board = FakePasteboard()
    XCTAssertTrue(ClipboardChords.copy([2, 1], from: events, to: board))
    XCTAssertEqual(board.cleared, 1)
    XCTAssertEqual(board.items.count, 1, "both forms on one item: published together or not at all")
    XCTAssertEqual(board.items.first?.text, "C – Am")
    XCTAssertEqual(board.items.first?.type, ClipboardChords.pasteboardType)
    XCTAssertEqual(ClipboardChords.paste(from: board), ClipboardChords.chords(of: events, ids: [1, 2]))
  }

  func testACopyOfNothingLeavesThePasteboardAlone() {
    let board = FakePasteboard()
    XCTAssertFalse(ClipboardChords.copy([99], from: events, to: board))
    XCTAssertEqual(board.cleared, 0)
    XCTAssertTrue(board.items.isEmpty)
  }

  func testACutRemovesOnlyAfterAPublishedCopy() throws {
    let failing = FakePasteboard()
    failing.accepts = false
    XCTAssertFalse(ClipboardChords.copy([1, 3], from: events, to: failing))
    XCTAssertNil(ClipboardChords.cut([1, 3], from: events, to: failing), "the write failed: no removal is sent")
    let board = FakePasteboard()
    let command = try XCTUnwrap(ClipboardChords.cut([1, 3], from: events, to: board))
    let data = try JSONSerialization.data(withJSONObject: command, options: [.sortedKeys])
    XCTAssertEqual(String(data: data, encoding: .utf8), #"{"cmd":"removeChords","ids":[1,3]}"#)
    XCTAssertEqual(ClipboardChords.paste(from: board), ClipboardChords.chords(of: events, ids: [1, 3]))
    XCTAssertNil(ClipboardChords.cut([99], from: events, to: board), "nothing to copy: nothing removed")
  }

  func testPasteReadsOnlyChordLabsChords() {
    let board = FakePasteboard()
    XCTAssertNil(ClipboardChords.paste(from: board), "an empty pasteboard")
    board.raw = Data("C – Am".utf8)
    XCTAssertNil(ClipboardChords.paste(from: board), "text under our type is not a payload")
  }
}

/// A pasteboard that keeps what it is given; `accepts` false makes every write fail, as a refused
/// `writeObjects` would. `raw` stands in for bytes another app left under ChordLab's type.
private final class FakePasteboard: ChordPasteboard {
  var accepts = true
  var raw: Data?
  private(set) var cleared = 0
  private(set) var items: [ClipboardItem] = []

  func clear() {
    cleared += 1
    items = []
    raw = nil
  }

  func write(_ item: ClipboardItem) -> Bool {
    guard accepts else { return false }
    items.append(item)
    return true
  }

  func data(forType type: String) -> Data? {
    guard type == ClipboardChords.pasteboardType else { return nil }
    return raw ?? items.last { $0.type == type }?.data
  }
}
