import XCTest
@testable import ChordLabUICore

/// The status line's error (UI/Core/StatusText.swift; keep a note plan D7a, progression octave design O12): the
/// refusals that are read alone, and every other error as before.
final class StatusTextTests: XCTestCase {
  private let sentence = "Keep a note has nothing to play here."

  func testKeepANotesRefusalIsReadAlone() {
    XCTAssertEqual(StatusText.error(#""generateBass" refused: Keep a note has nothing to play here."#), sentence)
    XCTAssertEqual(StatusText.error(#""generateLead" refused: Keep a note has nothing to play here."#), sentence)
  }

  func testAProgressionOctaveRefusalIsItsReasonAlone() {
    XCTAssertEqual(StatusText.error("\"shiftProgressionOctave\" refused: That would move a chord past the top of the MIDI range"),
                   "That would move a chord past the top of the MIDI range")
    XCTAssertEqual(StatusText.error("\"shiftProgressionOctave\" refused: The chords are already 3 octaves down"),
                   "The chords are already 3 octaves down")
    XCTAssertEqual(StatusText.error("\"setLength\" refused: x"), "Error: \"setLength\" refused: x")
    let quoted = "The host said: \"shiftProgressionOctave\" refused: The chords are already 3 octaves down"
    XCTAssertEqual(StatusText.error(quoted), "Error: \(quoted)", "only at the start of the text")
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
