import XCTest
@testable import ChordLabUICore

/// The status line's error (UI/Core/StatusText.swift; keep a note plan D7a): the one refusal that is read alone, and
/// every other error as before.
final class StatusTextTests: XCTestCase {
  private let sentence = "Keep a note has nothing to play here."

  func testKeepANotesRefusalIsReadAlone() {
    XCTAssertEqual(StatusText.error(#""generateBass" refused: Keep a note has nothing to play here."#), sentence)
    XCTAssertEqual(StatusText.error(#""generateLead" refused: Keep a note has nothing to play here."#), sentence)
  }

  func testEveryOtherErrorKeepsItsForm() {
    for error in [#""generateBass" refused: At most 1024 notes per track"#,
                  #""generateLead" refused: At most 1024 notes per track"#,
                  sentence,
                  #""generateBass" refused: Keep a note has nothing to play here. Try another chord."#,
                  #"The host said: "generateBass" refused: Keep a note has nothing to play here."#,
                  #""generateChords" refused: Keep a note has nothing to play here."#, ""] {
      XCTAssertEqual(StatusText.error(error), "Error: \(error)", "only the two whole strings are taken for the refusal")
    }
  }
}
