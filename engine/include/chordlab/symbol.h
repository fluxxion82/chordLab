#pragma once

#include "chordlab/chord.h"
#include "chordlab/pitch.h"

#include <string>

namespace chordlab {

/// How chord qualities are written.
/// Standard uses the conventional glyphs for diminished and half-diminished qualities (`B°`, `Bø7`,
/// `B°7`, `vii°`); Klimper writes them the way the Klimper app does (`Bmb5`, `Bm7b5`, `Bdim7`,
/// `viib5`). Everything else is shared: `C+`, `CΔ7`, `C+Δ7`, `C6/9`. Accidentals are ASCII `b`/`#`
/// (the UI maps them to glyphs); `Δ`, `°` and `ø` are literal UTF-8 characters.
enum class SymbolStyle { Standard, Klimper };

/// The chord's symbol: the root spelled in `spellingKey` (`spell(root, spellingKey).text()`) followed
/// by the type's suffix in the given style, e.g. `Bm7b5` / `Bø7`, `Eb`, `CmΔ7`.
std::string chordSymbol(const Chord& chord, const Key& spellingKey, SymbolStyle style = SymbolStyle::Klimper);

/// Letter steps (0..6) above the root of the tone `semitones` above it in a chord of `type`: the interval's
/// major degree (`majorDegreeOfInterval`, pitch.h), except where the chord's structure writes it otherwise, by
/// the rule `chordToneSpelling` spells with: a tritone is a diminished fifth (4), not a sharp fourth, when the
/// type has no perfect fifth (`dim`, `dim7`, `m7b5`); eight semitones an augmented fifth (4), not a flat sixth,
/// when it has none (`aug`, `augMaj7`); and nine semitones a diminished seventh (6), not a sixth, when it has that
/// diminished fifth (`dim7`); and three semitones a sharp ninth (1), not a third, when the type has a major third
/// (`7#9`, `7#5#9`). `semitones` is reduced modulo 12 (a ninth, 14, is 1); any value is accepted, in
/// or out of the type. The harmonic guides (guide.h) letter a chord's tones with it.
int chordToneDegree(const ChordType& type, int semitones);

/// The spelling of pitch class `pc` as a tone of `chord`, whose root is spelled in `spellingKey` as
/// `chordSymbol` spells it: the letter the tone's interval above the root lands on (a third on the third
/// letter from the root, a seventh on the seventh, a ninth on the second), with the accidental that
/// reaches the tone from that letter (`spellOnLetter`, pitch.h: a single one, except where the key's own
/// degree spelling, kept below, carries a double: Cx, the third of A#7 in D# harmonic minor). The letter is
/// the interval's major degree (`majorDegreeOfInterval`), except where the chord's structure writes it
/// otherwise: a tritone is a diminished fifth, not a sharp fourth, when the chord has no perfect fifth
/// (`dim`, `dim7`, `m7b5`; `7#11` keeps its fifth and its #11), eight semitones an augmented fifth, not
/// a flat sixth, when it has none (`aug`, `augMaj7`), and nine semitones a diminished seventh, not a
/// sixth, when the chord has that diminished fifth (`dim7`), and three semitones a sharp ninth, not a minor
/// third, beside a major third (`7#9`). So E7 in C major spells G#, where `spell`
/// reads pc 8 as the key's Ab; Bdim7 spells Ab and C+ G#. A scale member of `spellingKey` that the key
/// writes on the same letter keeps the key's spelling (E#, the seventh of F# major, which the fold would
/// write F). When no letter-true spelling lies within a double accidental of the tone (the F### of B#+)
/// it falls back to `spell`. Any `pc` is accepted, in or out of the chord, read by the same rule.
Spelling chordToneSpelling(const Chord& chord, PitchClass pc, const Key& spellingKey);

/// The key-relative position of a chord's root, as `romanNumeral` writes it: `degree` is the degree
/// (0..6) of the parallel major of the project tonic that the root is or alters, and `alter` the single
/// accidental the numeral carries (-1 for `b`, 0 for none, +1 for `#`). Numerals, function labels and
/// applied chords all read this one derivation; see `romanNumeral` for the rules.
struct NumeralDegree {
    int degree;
    int alter;
};

constexpr bool operator==(const NumeralDegree& a, const NumeralDegree& b) noexcept {
    return a.degree == b.degree && a.alter == b.alter;
}

constexpr bool operator!=(const NumeralDegree& a, const NumeralDegree& b) noexcept {
    return !(a == b);
}

/// The degree and alteration of `chord`'s root relative to `projectKey`, exactly as `romanNumeral`
/// derives them (so `romanNumeral` is `b`/`#`/nothing for `alter`, then the numeral of `degree`).
NumeralDegree numeralDegree(const Chord& chord, const Key& projectKey);

/// The chord's roman numeral relative to `projectKey`, e.g. `vii°`, `V7`, `bVI`, `#iv°`, `IΔ7`.
///
/// Numerals are relative to the parallel major of the project tonic (pop/Klimper/Hooktheory
/// convention), not to the mode's own scale: `projectKey.mode` does not affect the result.
/// Degree: a root in the major scale on the tonic is that degree (I..VII) with no accidental, whatever
/// the quality (D major in C Ionian is `II`; B dim in C Aeolian is `vii°`). Any other root takes the
/// degree it holds in a parallel mode (b2, b3, #4, b6, b7; the tritone is always #4 rather than b5) and
/// is prefixed with a single `b` or `#`: in C Aeolian `Eb` is `bIII` and `Bb` is `bVII`, in A Aeolian
/// `G` is `bVII` and `G#` diminished is `vii°`, in C Lydian `F#` is `#IV`. The degree comes from
/// `majorDegreeOfInterval` (pitch.h), the same selection `spell` uses for a chromatic root, but the two
/// accidentals measure different things and are not always equal: the numeral's is key-relative (how
/// far the root sits from the key's own degree), the symbol's is letter-relative and subject to
/// white-key folding. They coincide only when the key's degree is natural: in C major `Db` is `bII` and
/// `F#°` is `#iv°`, but in E major `G` is `bIII` (a semitone under G#) and in Ab major `B` is `bIII`
/// (Cb folded to B).
/// Case: lowercase when the type has a minor third and no major third; uppercase otherwise,
/// including power chords and suspended chords (`I5`, `Isus4`).
/// Suffix: as `chordSymbol`, except that a minor quality is carried by the lowercase numeral
/// (`ii`, `ii7`, `iΔ7`, `iadd9`, `i6`).
std::string romanNumeral(const Chord& chord, const Key& projectKey, SymbolStyle style = SymbolStyle::Standard);

}  // namespace chordlab
