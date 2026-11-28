import Foundation
import XCTest
@testable import ChordLabUICore

/// The two fit commands as the engine's dictionaries (UI/Core/FitCommands.swift, fit design F7, F8).
final class FitCommandsTests: XCTestCase {
  /// `command` as sorted-key JSON text.
  private func json(_ command: [String: Any]) throws -> String {
    let data = try JSONSerialization.data(withJSONObject: command, options: [.sortedKeys])
    return try XCTUnwrap(String(data: data, encoding: .utf8))
  }

  func testReplaceChord() throws {
    XCTAssertEqual(try json(FitCommands.replaceChord(id: 7, root: 5, type: "maj7")),
                   #"{"cmd":"replaceChord","id":7,"root":5,"type":"maj7"}"#)
  }

  func testTheOpenFormHasNoEventId() throws {
    XCTAssertEqual(try json(FitCommands.setFitTarget(trackId: 3)), #"{"cmd":"setFitTarget","trackId":3}"#)
  }

  func testTheStepFormNamesTheEvent() throws {
    XCTAssertEqual(try json(FitCommands.setFitTarget(trackId: 3, eventId: 9)),
                   #"{"cmd":"setFitTarget","eventId":9,"trackId":3}"#)
  }

  func testTheClearFormHoldsJSONNullAndNoEventId() throws {
    let command = FitCommands.setFitTarget(trackId: nil)
    XCTAssertEqual(try json(command), #"{"cmd":"setFitTarget","trackId":null}"#)
    XCTAssertTrue(command["trackId"] is NSNull)
    XCTAssertNil(command["eventId"])
    XCTAssertEqual(try json(FitCommands.setFitTarget(trackId: nil, eventId: 4)), #"{"cmd":"setFitTarget","trackId":null}"#,
                   "an event beside null is never sent: the engine does not read it")
  }
}
