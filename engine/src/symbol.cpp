#include "chordlab/symbol.h"

#include "chordlab/scale.h"

#include <algorithm>
#include <array>
#include <cassert>
#include <cstddef>
#include <string_view>

namespace chordlab {

namespace {

constexpr std::array<std::string_view, 7> kUpperNumerals{"I", "II", "III", "IV", "V", "VI", "VII"};
constexpr std::array<std::string_view, 7> kLowerNumerals{"i", "ii", "iii", "iv", "v", "vi", "vii"};

/// Suffixes of the three qualities whose spelling differs between styles. Every other type uses its
/// dictionary `symbol` in both styles.
struct StyledSuffix {
    std::string_view id;
    std::string_view standard;
    std::string_view klimper;
};

constexpr std::array<StyledSuffix, 3> kSymbolOverrides{{
    {"dim", "°", "mb5"},
    {"m7b5", "ø7", "m7b5"},
    {"dim7", "°7", "dim7"},
}};

/// Numeral suffixes: the minor quality moves into the numeral's case, so `m`, `m6`, `m7`, `mΔ7`,
/// `madd9`, `m9` and `mΔ9` drop their `m`; the diminished qualities follow the style.
constexpr std::array<StyledSuffix, 39> kNumeralSuffixes{{
    {"5", "5", "5"},
    {"maj", "", ""},
    {"min", "", ""},
    {"dim", "°", "b5"},
    {"aug", "+", "+"},
    {"sus2", "sus2", "sus2"},
    {"sus4", "sus4", "sus4"},
    {"6", "6", "6"},
    {"m6", "6", "6"},
    {"maj7", "Δ7", "Δ7"},
    {"7", "7", "7"},
    {"m7", "7", "7"},
    {"m7b5", "ø7", "7b5"},
    {"dim7", "°7", "dim7"},
    {"mMaj7", "Δ7", "Δ7"},
    {"augMaj7", "+Δ7", "+Δ7"},
    {"add9", "add9", "add9"},
    {"madd9", "add9", "add9"},
    {"9", "9", "9"},
    {"maj9", "Δ9", "Δ9"},
    {"m9", "9", "9"},
    {"69", "6/9", "6/9"},
    {"7sus4", "7sus4", "7sus4"},
    {"maj7#11", "Δ7#11", "Δ7#11"},
    {"mMaj9", "Δ9", "Δ9"},
    {"7#11", "7#11", "7#11"},
    {"11", "11", "11"},
    {"m11", "11", "11"},
    {"13", "13", "13"},
    {"maj13", "Δ13", "Δ13"},
    {"m13", "13", "13"},
    {"13sus4", "13sus4", "13sus4"},
    {"7b5", "7b5", "7b5"},
    {"7#5", "7#5", "7#5"},
    {"7b9", "7b9", "7b9"},
    {"7#9", "7#9", "7#9"},
    {"7b13", "7b13", "7b13"},
    {"7#5b9", "7#5b9", "7#5b9"},
    {"7#5#9", "7#5#9", "7#5#9"},
}};

std::string_view pick(const StyledSuffix& suffix, SymbolStyle style) {
    return style == SymbolStyle::Klimper ? suffix.klimper : suffix.standard;
}

std::string_view symbolSuffix(const ChordType& type, SymbolStyle style) {
    const std::string_view id = type.id;
    for (const StyledSuffix& s : kSymbolOverrides) {
        if (s.id == id) {
            return pick(s, style);
        }
    }
    return type.symbol;
}

std::string_view numeralSuffix(const ChordType& type, SymbolStyle style) {
    const std::string_view id = type.id;
    for (const StyledSuffix& s : kNumeralSuffixes) {
        if (s.id == id) {
            return pick(s, style);
        }
    }
    assert(false && "chordlab: chord type has no numeral suffix");
    return type.symbol;
}

bool hasInterval(const ChordType& type, int semitones) {
    return std::find(type.intervals.begin(), type.intervals.end(), semitones) != type.intervals.end();
}

/// Whether the type holds `semitones` above the root in any octave (a #11 is 18, a ninth 14).
bool hasIntervalClass(const ChordType& type, int semitones) {
    return std::any_of(type.intervals.begin(), type.intervals.end(),
                       [semitones](int i) { return pitchClassOf(i) == pitchClassOf(semitones); });
}

/// Lowercase numerals carry a minor third; anything else (major third, no third) is uppercase.
bool isMinorQuality(const ChordType& type) {
    return hasInterval(type, 3) && !hasInterval(type, 4);
}

/// Semitones from `from` up to `to`, as the representative of the difference mod 12 in -6..5.
int signedSemitones(PitchClass from, PitchClass to) {
    return ((to - from) % 12 + 12 + 6) % 12 - 6;
}

/// Checks the `Chord` preconditions documented in chord.h.
void assertValidChord([[maybe_unused]] const Chord& chord) {
    assert(chord.type != nullptr);
    assert(chord.root >= 0 && chord.root < 12);
}

}  // namespace

int chordToneDegree(const ChordType& type, int semitones) {
    const int interval = pitchClassOf(semitones);
    const bool perfectFifth = hasIntervalClass(type, 7);
    if (interval == 6 && !perfectFifth) {
        return 4;  // the diminished fifth of dim, dim7 and m7b5
    }
    if (interval == 8 && !perfectFifth) {
        return 4;  // the augmented fifth of aug and augMaj7
    }
    if (interval == 9 && !perfectFifth && hasIntervalClass(type, 6)) {
        return 6;  // the diminished seventh of dim7
    }
    if (interval == 3 && hasIntervalClass(type, 4)) {
        return 1;  // the sharp ninth of 7#9 and 7#5#9: the major third is there
    }
    return majorDegreeOfInterval(interval);
}

std::string chordSymbol(const Chord& chord, const Key& spellingKey, SymbolStyle style) {
    assertValidChord(chord);
    std::string out = spell(chord.root, spellingKey).text();
    out += symbolSuffix(*chord.type, style);
    return out;
}

Spelling chordToneSpelling(const Chord& chord, PitchClass pc, const Key& spellingKey) {
    assertValidChord(chord);
    const PitchClass target = pitchClassOf(pc);
    const Spelling root = spell(chord.root, spellingKey);
    const int degree = chordToneDegree(*chord.type, target - chord.root);
    const char letter = static_cast<char>('A' + (root.letter - 'A' + degree) % 7);
    // A scale member the key writes on that letter keeps the key's spelling: E# in F# major, where
    // `spellOnLetter` would fold it to F.
    const int keyDegree = degreeOf(target, spellingKey.tonicPc(), spellingKey.mode);
    if (keyDegree >= 0) {
        const Spelling inKey = spellDegree(spellingKey, keyDegree);
        if (inKey.letter == letter) {
            return inKey;
        }
    }
    const int distance = signedSemitones(Spelling{letter, 0}.pitchClass(), target);
    if (distance < -2 || distance > 2) {
        return spell(target, spellingKey);  // no letter-true spelling within a double accidental (B#+)
    }
    return spellOnLetter(letter, target);
}

NumeralDegree numeralDegree(const Chord& chord, const Key& projectKey) {
    assertValidChord(chord);
    // Numerals are read against the parallel major of the project tonic, whatever the project mode, with
    // the same degree selection as `spell` (pitch.h). The alteration is key-relative, unlike the
    // symbol's letter-relative accidental, so the two need not be equal (see symbol.h).
    const PitchClass tonic = projectKey.tonicPc();
    const int degree = majorDegreeOfInterval(chord.root - tonic);
    const PitchClass degreePc = scalePitchClasses(tonic, Mode::Ionian)[static_cast<std::size_t>(degree)];
    // Zero for a major-scale member; otherwise +1 (#4) or -1 (b2, b3, b6, b7).
    const int alteration = signedSemitones(degreePc, chord.root);
    assert(alteration >= -1 && alteration <= 1);
    return NumeralDegree{degree, alteration};
}

std::string romanNumeral(const Chord& chord, const Key& projectKey, SymbolStyle style) {
    const NumeralDegree position = numeralDegree(chord, projectKey);
    std::string out;
    if (position.alter > 0) {
        out += '#';
    } else if (position.alter < 0) {
        out += 'b';
    }
    const auto& numerals = isMinorQuality(*chord.type) ? kLowerNumerals : kUpperNumerals;
    out += numerals[static_cast<std::size_t>(position.degree)];
    out += numeralSuffix(*chord.type, style);
    return out;
}

}  // namespace chordlab
