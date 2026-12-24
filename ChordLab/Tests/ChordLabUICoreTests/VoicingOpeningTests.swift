import XCTest
@testable import ChordLabUICore

/// Opening the voicing popover (UI/Core/VoicingOpening.swift): only over the document its control was drawn for.
final class VoicingOpeningTests: XCTestCase {
  func testAControlOfThisDocumentSelectsAndOpensOnItsLineage() {
    var selected = 0
    let opening = VoicingOpening.make(eventId: 5, drawn: "A", current: { "A" }, select: { selected += 1 })
    XCTAssertEqual(opening, VoicingOpening(eventId: 5, lineage: "A"))
    XCTAssertEqual(selected, 1)
  }

  func testAControlOfAnotherDocumentSelectsNothingAndOpensNothing() {
    var selected = 0
    XCTAssertNil(VoicingOpening.make(eventId: 5, drawn: "A", current: { "B" }, select: { selected += 1 }))
    XCTAssertEqual(selected, 0, "the other document's chord 5 is not selected")
  }

  func testASelectionThatBringsAnotherDocumentOpensNothing() {
    var lineage = "A"
    XCTAssertNil(VoicingOpening.make(eventId: 5, drawn: "A", current: { lineage }, select: { lineage = "B" }))
  }
}
