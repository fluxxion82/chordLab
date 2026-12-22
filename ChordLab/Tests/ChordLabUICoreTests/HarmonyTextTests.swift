import XCTest
@testable import ChordLabUICore

/// Display wording of the Phase 2 harmony fields (UI/Core/HarmonyText.swift).
final class HarmonyTextTests: XCTestCase {
  // MARK: - Function words and tension

  func testFunctionWords() {
    XCTAssertEqual(HarmonyText.functionWord("T"), "Tonic")
    XCTAssertEqual(HarmonyText.functionWord("PD"), "Predominant")
    XCTAssertEqual(HarmonyText.functionWord("D"), "Dominant")
    XCTAssertEqual(HarmonyText.functionWord("O"), "Other")
  }

  func testUnknownFunctionIsOtherAndNilIsNil() {
    XCTAssertEqual(HarmonyText.functionWord("X"), "Other")
    XCTAssertNil(HarmonyText.functionWord(nil))
  }

  func testTensionFraction() {
    XCTAssertEqual(HarmonyText.tensionFraction(42), 0.42)
    XCTAssertEqual(HarmonyText.tensionFraction(0), 0)
    XCTAssertEqual(HarmonyText.tensionFraction(100), 1)
  }

  func testTensionFractionClampsAndNilIsZero() {
    XCTAssertEqual(HarmonyText.tensionFraction(-5), 0)
    XCTAssertEqual(HarmonyText.tensionFraction(250), 1)
    XCTAssertEqual(HarmonyText.tensionFraction(nil), 0)
  }

  // MARK: - "Why" headline and chips

  private let why = WhyJSON(
    commonTones: 2, commonPcs: [0, 4], commonNames: ["C", "E"], rootMotion: "down a fifth",
    voiceLeadingCost: 4, borrowedFrom: nil, borrowedFromName: nil,
    text: "G7 → C: down a fifth, resolves (D→T), 2 common tones (C, E), smooth voice leading (cost 4)")

  private let borrowed = WhyJSON(
    commonTones: 0, commonPcs: [], commonNames: [], rootMotion: "up a third", voiceLeadingCost: 6,
    borrowedFrom: KeyJSON(tonic: TonicJSON(letter: "C", alter: 0), mode: "Aeolian"),
    borrowedFromName: "C Aeolian", text: "C → Eb: up a third, borrowed from C Aeolian")

  func testWhyHeadlineIsTheEnginesSentence() {
    XCTAssertEqual(HarmonyText.whyHeadline(why), why.text)
  }

  func testWhyHeadlineOfTheFirstBlockSaysFirstChord() {
    XCTAssertEqual(HarmonyText.whyHeadline(nil), "first chord")
  }

  func testWhyChipsListCommonTonesMotionAndCost() {
    XCTAssertEqual(HarmonyText.whyChips(why), ["common C", "common E", "down a fifth", "cost 4"])
  }

  func testWhyChipsPutBorrowedFromLast() {
    XCTAssertEqual(HarmonyText.whyChips(borrowed), ["up a third", "cost 6", "borrowed from C Aeolian"])
  }

  private let flatWhy = WhyJSON(
    commonTones: 2, commonPcs: [10, 2], commonNames: ["Bb", "D"], rootMotion: "up a fifth",
    voiceLeadingCost: 3, borrowedFrom: KeyJSON(tonic: TonicJSON(letter: "E", alter: -1), mode: "Aeolian"),
    borrowedFromName: "Eb Aeolian", text: "Ebmaj7 → Bbm7: up a fifth, 2 common tones (Bb, D), borrowed from Eb Aeolian")

  func testWhyHeadlineShowsAccidentalsAsGlyphs() {
    XCTAssertEqual(HarmonyText.whyHeadline(flatWhy),
                   "E♭maj7 → B♭m7: up a fifth, 2 common tones (B♭, D), borrowed from E♭ Aeolian")
  }

  func testWhyChipsShowAccidentalsAsGlyphs() {
    XCTAssertEqual(HarmonyText.whyChips(flatWhy),
                   ["common B♭", "common D", "up a fifth", "cost 3", "borrowed from E♭ Aeolian"])
  }

  // MARK: - Sentence glyphs

  func testSentenceGlyphsSpellNoteNamesAndKeysInARelationText() {
    XCTAssertEqual(HarmonyText.sentenceGlyphs("1 common tone (G#) · down a third · cost 6 · borrowed from Eb Aeolian"),
                   "1 common tone (G♯) · down a third · cost 6 · borrowed from E♭ Aeolian")
  }

  func testSentenceGlyphsSpellChordSymbolsAndNumerals() {
    XCTAssertEqual(HarmonyText.sentenceGlyphs("F#m7b5 → G7/B: cadence (bVII→I), leading-tone chord of bII (vii°/bII)"),
                   "F♯m7♭5 → G7/B: cadence (♭VII→I), leading-tone chord of ♭II (vii°/♭II)")
  }

  func testSentenceGlyphsLeaveWordsAlone() {
    for sentence in ["borrowed from C Aeolian", "borrowed from D Dorian", "borrowed from Ab harmonic minor",
                     "resolves (D→T)", "prepares (PD→D)", "outside the key — colour chord", "no common tones",
                     "first chord", "Bass bob", ""] {
      XCTAssertEqual(HarmonyText.sentenceGlyphs(sentence),
                     sentence.replacingOccurrences(of: "Ab harmonic", with: "A♭ harmonic"), sentence)
    }
  }

  func testNoWhyChipsForTheFirstBlock() {
    XCTAssertTrue(HarmonyText.whyChips(nil).isEmpty)
  }

  // MARK: - Voicings

  func testVoicingTextWithMiddleCAsC4() {
    XCTAssertEqual(HarmonyText.voicingText([60, 64, 67]), "C4  E4  G4")
    XCTAssertEqual(HarmonyText.voicingText([59, 62, 67, 70]), "B3  D4  G4  A♯4")
    XCTAssertEqual(HarmonyText.voicingText([]), "")
  }

  func testVoicingTextPrefersTheEngineNamesAsGlyphs() {
    XCTAssertEqual(HarmonyText.voicingText([64, 68, 71, 74], names: ["E4", "G#4", "B4", "D5"]), "E4  G♯4  B4  D5")
    XCTAssertEqual(HarmonyText.voicingText([65, 68, 72], names: ["F4", "Ab4", "C5"]), "F4  A♭4  C5")
    // Names of another length cannot be trusted to line up: the MIDI names are used instead.
    XCTAssertEqual(HarmonyText.voicingText([65, 68, 72], names: ["F4"]), "F4  G♯4  C5")
    XCTAssertEqual(HarmonyText.voicingText([65, 68, 72], names: nil), "F4  G♯4  C5")
    XCTAssertEqual(HarmonyText.noteNames([68], names: ["Ab4"]), ["A♭4"])
  }

  func testOutOfKeyTextNamesNotesAsTheChordSpellsThem() {
    XCTAssertEqual(HarmonyText.outOfKeyText([], names: []), "In key")
    XCTAssertEqual(HarmonyText.outOfKeyText([], names: nil), "In key")
    XCTAssertEqual(HarmonyText.outOfKeyText([8], names: ["G#"]), "Out of key: G♯")
    XCTAssertEqual(HarmonyText.outOfKeyText([8], names: ["Ab"]), "Out of key: A♭")
    XCTAssertEqual(HarmonyText.outOfKeyText([1, 10], names: ["C#", "Bb"]), "Out of key: C♯, B♭")
    // Without names, or with a list of another length, the sharp-spelled pitch-class names.
    XCTAssertEqual(HarmonyText.outOfKeyText([8], names: nil), "Out of key: G♯")
    XCTAssertEqual(HarmonyText.outOfKeyText([1, 10], names: ["C#"]), "Out of key: C♯, A♯")
  }

  func testBassLabelsTakeTheEngineName() {
    XCTAssertEqual(HarmonyText.inversionLabel(1, bass: 68, bassName: "Ab4"), "Inversion 1 · bass A♭4")
    XCTAssertEqual(HarmonyText.inversionLabel(1, bass: 68), "Inversion 1 · bass G♯4")
    XCTAssertEqual(HarmonyText.inversionLabel(0, bass: nil, bassName: "E4"), "Inversion 0 · bass E4")
    XCTAssertEqual(HarmonyText.voicingStatus(inversion: 0, octave: 0, manual: false, isFirst: false,
                                             voiceLeading: .smooth, bass: 68,
                                             bassName: "Ab4"),
                   "Automatic voicing · bass A♭4")
    XCTAssertEqual(HarmonyText.voicingStatus(inversion: 1, octave: 0, manual: true, isFirst: false,
                                             voiceLeading: .smooth, bass: 68,
                                             bassName: "Ab4"),
                   "Manual voicing · Inversion 1 · bass A♭4 · Octave 0")
  }

  func testInversionAndOctaveLabels() {
    XCTAssertEqual(HarmonyText.inversionLabel(1, bass: 64), "Inversion 1 · bass E4")
    XCTAssertEqual(HarmonyText.inversionLabel(0, bass: nil), "Inversion 0")
    XCTAssertEqual(HarmonyText.octaveLabel(-1), "Octave −1")
    XCTAssertEqual(HarmonyText.octaveLabel(0), "Octave 0")
    XCTAssertEqual(HarmonyText.octaveLabel(1), "Octave +1")
  }

  func testStoredVoicingSoundsWhenManualFirstOrOff() {
    for mode in VoiceLeadingOptions.allCases {
      XCTAssertTrue(HarmonyText.storedVoicingSounds(manual: true, isFirst: false, voiceLeading: mode))
      XCTAssertTrue(HarmonyText.storedVoicingSounds(manual: false, isFirst: true, voiceLeading: mode))
      XCTAssertEqual(HarmonyText.storedVoicingSounds(manual: false, isFirst: false, voiceLeading: mode), mode == .off)
    }
  }

  /// Smooth and Contrary can choose an inversion and octave different from the ones stored.
  func testVoicingStatusUnderSmoothAndContraryOmitsTheStoredFields() {
    for mode in [VoiceLeadingOptions.smooth, .contrary] {
      XCTAssertEqual(HarmonyText.voicingStatus(inversion: 0, octave: 0, manual: false, isFirst: false,
                                               voiceLeading: mode, bass: 60),
                     "Automatic voicing · bass C4")
    }
  }

  func testVoicingStatusOfAManualChordShowsTheStoredFields() {
    for mode in VoiceLeadingOptions.allCases {
      XCTAssertEqual(HarmonyText.voicingStatus(inversion: 2, octave: -1, manual: true, isFirst: false,
                                               voiceLeading: mode, bass: 53),
                     "Manual voicing · Inversion 2 · bass F3 · Octave −1")
    }
  }

  func testVoicingStatusWithVoiceLeadOffShowsTheStoredFields() {
    XCTAssertEqual(HarmonyText.voicingStatus(inversion: 1, octave: 1, manual: false, isFirst: false,
                                             voiceLeading: .off, bass: 76),
                   "Default voicing · Inversion 1 · bass E5 · Octave +1")
  }

  func testFirstChordShowsItsStoredDefaultVoicingInEveryMode() {
    for mode in VoiceLeadingOptions.allCases {
      XCTAssertEqual(HarmonyText.voicingStatus(inversion: 1, octave: 1, manual: false, isFirst: true,
                                               voiceLeading: mode, bass: 76),
                     "Default voicing · Inversion 1 · bass E5 · Octave +1")
      XCTAssertEqual(HarmonyText.voicingStatus(manual: false, isFirst: true, voiceLeading: mode), "Default voicing")
      XCTAssertEqual(HarmonyText.voicingStatus(manual: true, isFirst: true, voiceLeading: mode), "Manual voicing")
    }
  }

  func testVoicingStatusWithoutNotesHasNoBass() {
    XCTAssertEqual(HarmonyText.voicingStatus(inversion: 0, octave: 0, manual: false, isFirst: false,
                                             voiceLeading: .smooth, bass: nil),
                   "Automatic voicing")
  }

  // MARK: - Suggestion reasons

  func testReasonsLineJoinsWithMiddleDots() {
    XCTAssertEqual(HarmonyText.reasonsLine(["resolves (D→T)", "1 common tone (G)"]),
                   "resolves (D→T) · 1 common tone (G)")
    XCTAssertEqual(HarmonyText.reasonsLine([]), "")
    XCTAssertEqual(HarmonyText.reasonsLine(["1 common tone (G#)", "cadence (bVII→I)"]),
                   "1 common tone (G♯) · cadence (♭VII→I)")
  }

  // MARK: - Section names: the engine's 64-byte bound at a character boundary

  func testSectionNameBoundMatchesTheEngine() {
    XCTAssertEqual(HarmonyText.maxSectionNameBytes, 64, "kMaxSectionNameBytes in engine/include/chordlab/document.h")
  }

  func testShortSectionNameIsUntouched() {
    XCTAssertEqual(HarmonyText.boundedSectionName("Verse"), "Verse")
  }

  func testSixtyFourAsciiBytesPass() {
    let name = String(repeating: "a", count: 64)
    XCTAssertEqual(HarmonyText.boundedSectionName(name), name)
  }

  func testSixtyFiveAsciiBytesAreCutToSixtyFour() {
    XCTAssertEqual(HarmonyText.boundedSectionName(String(repeating: "a", count: 65)), String(repeating: "a", count: 64))
  }

  func testTwoByteCharactersAreCutWithinTheBound() {
    let name = String(repeating: "é", count: 33)   // 66 bytes
    XCTAssertEqual(HarmonyText.boundedSectionName(name), String(repeating: "é", count: 32))
  }

  func testCharacterStraddlingTheBoundIsDroppedWhole() {
    XCTAssertEqual(HarmonyText.boundedSectionName(String(repeating: "a", count: 63) + "é"),
                   String(repeating: "a", count: 63))
  }

  func testEmptySectionNameStaysEmpty() {
    XCTAssertEqual(HarmonyText.boundedSectionName(""), "")
  }

  /// Try another chord's sentences and captions (try another chord D19): note names with accidentals become glyphs,
  /// words stay.
  func testSentenceGlyphsOnEveryForm() {
    XCTAssertEqual(HarmonyText.sentenceGlyphs("Keeps Db, Ab, Eb and Gb. B moves down to Bb."),
                   "Keeps D♭, A♭, E♭ and G♭. B moves down to B♭.")
    XCTAssertEqual(HarmonyText.sentenceGlyphs("D becomes F."), "D becomes F.")
    XCTAssertEqual(HarmonyText.sentenceGlyphs("Adds F."), "Adds F.")
    XCTAssertEqual(HarmonyText.sentenceGlyphs("Keeps B and D. G moves down to F#."), "Keeps B and D. G moves down to F♯.")
    XCTAssertEqual(HarmonyText.sentenceGlyphs("G, where you started."), "G, where you started.")
    XCTAssertEqual(HarmonyText.sentenceGlyphs("CΔ7, where you started."), "CΔ7, where you started.")
    XCTAssertEqual(HarmonyText.sentenceGlyphs("Same root, no third."), "Same root, no third.")
    XCTAssertEqual(HarmonyText.sentenceGlyphs("Leaves out B."), "Leaves out B.")
    XCTAssertEqual(HarmonyText.sentenceGlyphs("outside F# minor"), "outside F♯ minor")
    XCTAssertEqual(HarmonyText.sentenceGlyphs("outside Fb Locrian"), "outside F♭ Locrian")
  }
}
