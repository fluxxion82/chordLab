import Foundation
import XCTest
@testable import ChordLabUICore

final class VoiceLeadingOptionsTests: XCTestCase {
  private func snapshot(mode: String? = nil, legacy: Bool? = nil) throws -> Snapshot {
    var object = try XCTUnwrap(JSONSerialization.jsonObject(with: Data(SnapshotTests.phase1.utf8)) as? [String: Any])
    object["voiceLeading"] = mode
    object["autoVoiceLead"] = legacy
    return try JSONDecoder().decode(Snapshot.self, from: JSONSerialization.data(withJSONObject: object))
  }

  func testKnownModeWinsOverTheLegacyFlag() throws {
    XCTAssertEqual(VoiceLeadingOptions.current(in: try snapshot(mode: "off", legacy: true)), .off)
    XCTAssertEqual(VoiceLeadingOptions.current(in: try snapshot(mode: "smooth", legacy: false)), .smooth)
    XCTAssertEqual(VoiceLeadingOptions.current(in: try snapshot(mode: "contrary", legacy: false)), .contrary)
    XCTAssertEqual(VoiceLeadingOptions.current(in: try snapshot(mode: "contrary")), .contrary)
  }

  func testMissingOrUnknownModeFallsBackToTheLegacyFlag() throws {
    for name in [nil, "future", "Contrary"] {
      XCTAssertEqual(VoiceLeadingOptions.current(in: try snapshot(mode: name, legacy: true)), .smooth)
      XCTAssertEqual(VoiceLeadingOptions.current(in: try snapshot(mode: name, legacy: false)), .off)
      XCTAssertEqual(VoiceLeadingOptions.current(in: try snapshot(mode: name)), .off)
    }
    XCTAssertEqual(VoiceLeadingOptions.current(in: nil), .off)
  }

  func testMenuTitlesExplanationsAndAccessibilityValues() {
    let choices = VoiceLeadingOptions.allCases
    XCTAssertEqual(choices.map(\.title), ["Off", "Smooth", "Contrary"])
    XCTAssertEqual(choices.map(\.explanation), ["Each chord keeps its own inversion and octave",
                                                "Each chord moves as little as possible from the one before",
                                                "Chords move against the bass where they can"])
    XCTAssertEqual(choices.map(\.menuTitle), ["Voices: Off", "Voices: Smooth", "Voices: Contrary"])
    XCTAssertEqual(choices.map(\.accessibilityValue), ["Off", "Smooth", "Contrary"])
  }

  func testChoosingADifferentModeSendsItsWireName() {
    XCTAssertEqual(VoiceLeadingOptions.command(choosing: .off, current: .contrary), ["cmd": "setVoiceLeading", "mode": "off"])
    XCTAssertEqual(VoiceLeadingOptions.command(choosing: .smooth, current: .off), ["cmd": "setVoiceLeading", "mode": "smooth"])
    XCTAssertEqual(VoiceLeadingOptions.command(choosing: .contrary, current: .smooth), ["cmd": "setVoiceLeading", "mode": "contrary"])
  }

  func testChoosingTheCurrentModeSendsNothing() {
    for mode in VoiceLeadingOptions.allCases {
      XCTAssertNil(VoiceLeadingOptions.command(choosing: mode, current: mode))
    }
  }
}
