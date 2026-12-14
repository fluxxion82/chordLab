#pragma once

#include "chordlab/chord.h"
#include "chordlab/pitch.h"

#include <string>
#include <vector>

namespace chordlab {

/// Number of rows in a palette grid: tier 0 is the power chord, 1 the triad, 2 the sixth/seventh,
/// 3 the seventh/add9, 4 the colour row (ninths, #11 chords, 6/9, suspended chords) and 5 the extended row
/// (elevenths, thirteenths, altered dominants).
constexpr int kPaletteTiers = 6;

/// The extended row (tier 5). Its cells can be played and dropped like any other, but are no suggestions and no
/// Fit candidates (suggest.h): their five spread notes fit almost any melody, so they would crowd the list.
constexpr int kPaletteExtendedTier = 5;

/// The row of the diatonic triads (tier 1): the tier the snapshot's `homeTriads` entries carry.
constexpr int kPaletteTriadTier = 1;

/// One chord of the palette grid: the chord built on scale degree `degree` (0..6) of the browsed key, in
/// row `tier` (0..kPaletteTiers-1).
/// `filled` is whether every note is in the project key (hollow cells are borrowed); `symbol` is the
/// Klimper-style chord symbol spelled in the browsed key; `roman` is the Standard-style numeral relative
/// to the project key.
struct PaletteCell {
    int degree;
    int tier;
    Chord chord;
    bool filled;
    std::string symbol;
    std::string roman;
};

/// The grid of chords for a browsed key, laid out as Klimper does. `cells` holds only the cells that
/// exist (a column may have gaps), ordered by tier then degree; `tiers` is one more than the highest
/// tier present (always >= 2, since every degree has a triad; kPaletteTiers when every row has a cell).
struct Palette {
    std::vector<PaletteCell> cells;
    int tiers;
};

/// Builds the palette of `browsedKey`, annotated against `projectKey`.
///
/// Per degree d of the browsed scale, with that degree as the root:
/// - Tier 1 is the stacked-third triad on degrees d, d+2, d+4 of the browsed scale, typed as whichever of
///   maj/min/dim/aug has exactly those intervals (every supported mode yields one of the four).
/// - Tier 0 is the power chord, present when the perfect fifth is in the browsed scale.
/// - Tier 2 is the first of [6, m6, m7, m7b5, 7, maj7, mMaj7, dim7, augMaj7] fully in the browsed key.
/// - Tier 3 is the first of [maj7, 7, m7, mMaj7, dim7, augMaj7, add9, madd9, m7b5] fully in the browsed
///   key and not already used in the column.
/// - Tier 4 is the first of [9, maj9, m9, mMaj9, maj7#11, 7#11, 69, 7sus4, sus4, sus2] fully in the browsed
///   key and not already used in the column.
/// - Tier 5 is the first of [13, maj13, m13, m11, 7b9, 7b13, 7#9, 11, 13sus4] fully in the browsed key.
/// The tonic column (degree 0) leads with the browsed mode's characteristic chord in the tier that chord
/// belongs to, ahead of that tier's list: Mixolydian `7` in tier 2 (so C Mixolydian shows C7 over C6) and
/// Lydian `maj7#11` in tier 4 (CΔ7#11 over CΔ9). Dorian's m6, harmonic minor's mMaj7 and melodic minor's
/// mMaj9 already win on the general order, and the Ionian column is unchanged. Tiers with no candidate are
/// left out. Every cell is fully in the browsed key, and no chord type repeats within a column.
Palette buildPalette(const Key& browsedKey, const Key& projectKey);

}  // namespace chordlab
