#pragma once

#include "chordlab/chord.h"

#include <array>
#include <cstdint>
#include <utility>
#include <vector>

namespace chordlab {

/// Root-position close voicing of `chord` as MIDI note numbers in `lowest`..`highest` (default 60..96).
/// The default register puts the root in the middle-C octave (60–71), matching Klimper's preview
/// register; C3-rooted close voicings of 7ths/9ths are muddy.
/// The root is the first note at or above `lowest` with the chord's root pitch class; every interval is
/// stacked above it, and any note above `highest` drops by octaves until it fits. The result is sorted
/// ascending with duplicates removed, so a folded extension (a ninth landing a whole tone above the root)
/// sits inside the chord rather than on top of it.
/// A range narrower than two octaves, or outside 0..127, is a programmer error: it is ignored and the
/// defaults are used. Two octaves guarantee that every folded note still lands at or above `lowest`.
std::vector<int> closeVoicing(const Chord& chord, int lowest = 60, int highest = 96);

/// The octave offsets `voicing` accepts: an octave below the register, the register itself, an octave above.
constexpr int kMinVoicingOctave = -1;
constexpr int kMaxVoicingOctave = 1;

/// Number of inversions of `chord`: its number of distinct pitch classes (two for a power chord, three
/// for a triad, four for a seventh, five for a ninth or a thirteenth). Inversion 0 is root position and inversion
/// `inversionCount(chord) - 1` has the last chord tone in the bass. `chord.type` must be non-null.
int inversionCount(const Chord& chord);

/// `chord` in the given inversion and octave, as sorted, duplicate-free MIDI note numbers.
/// Starts from `closeVoicing(chord, lowest, highest)`, so `voicing(chord, 0, 0)` is `closeVoicing(chord)`;
/// lifts the lowest `inversion` notes of it by an octave, and by a second octave where one leaves them
/// under the new bass (the root under a ninth or a sharp eleventh), so that chord tone `inversion`
/// (counted up the close voicing) is the bass with the other tones close above it; then shifts
/// everything by `12 * octave`. `inversion` is clamped to 0..`inversionCount(chord) - 1` and `octave` to
/// `kMinVoicingOctave`..`kMaxVoicingOctave`.
/// Register: every note is at least `lowest + 12 * octave`. A lifted note is never folded back into the
/// range (the only place it could fold to is under the bass, which would change the inversion) nor
/// clamped (which would lose a note), so the top may exceed `highest + 12 * octave`, by this much: a
/// lifted note ends less than an octave above the bass, and the bass is at most the root plus the type's
/// largest interval `span`, the root below `lowest + 12`, so every note is at most
/// `min(highest + 11, lowest + span + 22) + 12 * octave`. At the default range that is `span + 82`: a
/// type spanning at most 14 semitones (every type up to the ninths) stays inside
/// `60 + 12 * octave`..`96 + 12 * octave`; the sharp-eleventh types (span 18) reach at most
/// `100 + 12 * octave` (`7#11` and `maj7#11` on B in fourth inversion top out at 99, 111 at octave +1);
/// the thirteenths (span 21) are the widest and reach at most `103 + 12 * octave`, so nothing exceeds 115
/// (114 is the highest reached; `movedVoicing` reaches 126). A range narrower than the default may see the
/// top note up to eleven semitones above the register for any type.
/// The range must satisfy `closeVoicing`'s conditions and, so that every octave and inversion stays
/// inside 0..127 (`highest + 11 + 12 <= 126`), leave an octave below `lowest` and two above `highest`
/// (`lowest >= 12`, `highest <= 103`). Anything else is a programmer error: it is ignored and the
/// defaults are used.
std::vector<int> voicing(const Chord& chord, int inversion, int octave, int lowest = 60, int highest = 96);

/// The most tones a chord type has.
constexpr int kMaxChordTones = 5;

/// The moves one chord tone takes: an octave down, none, an octave up.
constexpr int kMinToneMove = -1;
constexpr int kMaxToneMove = 1;

/// One octave move per chord tone, in the order of the type's intervals; entries past the chord's tone count are 0.
using ToneMoves = std::array<std::int8_t, kMaxChordTones>;

/// True if any tone is moved.
constexpr bool anyToneMove(const ToneMoves& moves) noexcept {
    for (const std::int8_t move : moves) {
        if (move != 0) {
            return true;
        }
    }
    return false;
}

/// The index, among the chord type's intervals, of the tone with `pitch`'s pitch class; -1 when the chord has none.
/// `chord.type` must be non-null.
int chordToneOf(const Chord& chord, int pitch);

/// True if every move is within `kMinToneMove`..`kMaxToneMove` and those past the tones of `chord` are 0.
/// `chord.type` must be non-null.
bool validToneMoves(const Chord& chord, const ToneMoves& moves);

/// `notes` (a voicing of `chord`) with each note shifted by 12 x the move of its tone, sorted ascending.
/// A note that is no tone of `chord`, or a tone past the first `kMaxChordTones` (no dictionary type has one), stays
/// where it is. Each move is in `kMinToneMove`..`kMaxToneMove`, so a `voicing` at the default range stays inside
/// 0..127, and its notes, of distinct pitch classes, stay apart.
/// `chord.type` must be non-null.
std::vector<int> movedVoicing(const Chord& chord, std::vector<int> notes, const ToneMoves& moves);

/// The range of the progression octave (`Document::progressionOctave`): the whole octaves every chord is moved
/// by after voicing.
constexpr int kMinProgressionOctave = -3;
constexpr int kMaxProgressionOctave = 2;

/// How many of `octaves` (either sign) `notes` can move by with every note still in 0..127: `octaves` when that
/// fits, else the value nearest to it, toward 0, that does. `notes` must lie in 0..127, so 0 always fits. For no
/// notes, `octaves`.
int fittingOctaves(const std::vector<int>& notes, int octaves) noexcept;

/// `notes` moved by `12 * fittingOctaves(notes, octaves)`. The whole chord moves together, so its order, spacing
/// and bass stay. No notes come back as no notes, whatever `octaves` is.
std::vector<int> shiftedVoicing(std::vector<int> notes, int octaves);

/// Upper bound on the number of notes `voicePairs`, `voiceLeadingCost`, and `pcVoiceLeadingCost`
/// (harmony.h) accept per side. A voicing has one note per chord tone, at most five today; six leaves
/// headroom and keeps the pitch-class cost's search over every bijection (n!) trivial.
constexpr int kMaxVoiceLeadingNotes = 6;

/// Pairs of MIDI pitches from `from` and `to`, each sorted ascending. The shorter voicing is padded
/// with its lowest pitch an octave up, repeated as needed and inserted in order. That doubled pitch
/// may exceed 127. Each input must hold 1..`kMaxVoiceLeadingNotes` MIDI notes (0..127), in any order.
std::vector<std::pair<int, int>> voicePairs(const std::vector<int>& from, const std::vector<int>& to);

/// Symmetric cost of moving one concrete voicing onto another: the total displacement in semitones
/// over `voicePairs`, with the same preconditions. Pairing in ascending order minimises displacement
/// because crossing voices never lowers it. For a cost independent of register, see
/// `pcVoiceLeadingCost` in harmony.h.
int voiceLeadingCost(const std::vector<int>& from, const std::vector<int>& to);

}  // namespace chordlab
