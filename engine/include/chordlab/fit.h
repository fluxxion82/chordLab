#pragma once

#include "chordlab/document.h"
#include "chordlab/guide.h"
#include "chordlab/suggest.h"

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace chordlab {

/// One note that counts toward a fit (fit design F2): its MIDI pitch (0..127) and its weight (positive), the ticks
/// it sounds inside the target chord times 3 when it starts in that chord on a beat, times 2 otherwise.
struct FitNote {
    int pitch;
    std::int64_t weight;
};

/// The greatest permitted sum of the weights handed to `fitHundredths`. `fitHundredths` multiplies each weight by a
/// role value of up to 100 in magnitude and doubles that sum, so `2 * 100 * sum + sum` must not overflow a
/// `std::int64_t`; this bound (INT64_MAX / 256) keeps it so. Weights made by `fitNotes` stay far below it: a track
/// holds at most 1024 notes, each weighing at most `kMaxNoteTick` ticks times 3.
constexpr std::int64_t kMaxFitWeightSum = INT64_MAX / 256;

/// The notes of track `trackId` that count over chord `eventId` (F2), in the track's note order: the active notes
/// whose sounding interval [start, start + length) overlaps the chord's span [boundary, next boundary) by at least
/// one tick, a muted track's included. When `selection` is on this track and two or more of its notes (each
/// counted once) are such notes, only those count and `selectedOnly` is true. A note is on a beat when its start is
/// the chord's start or a multiple of `pulseTicks(doc.meter)` in absolute ticks. Empty for a track or a chord `doc`
/// does not have.
struct FitNotes {
    std::vector<FitNote> notes;
    bool selectedOnly = false;
};

/// Computes the `FitNotes` described above (fit design F2). One `chordTimeline(doc)` per call; never reads mute or
/// solo state.
FitNotes fitNotes(const Document& doc, int trackId, int eventId, const NoteSelection& selection);

/// The ids of the chords over which at least one active note of track `trackId` sounds, in strip order (F1, F9).
/// Empty for a track `doc` does not have.
std::vector<int> chordsWithNotes(const Document& doc, int trackId);

/// The chord a fit list opens on (fit design F1): when `selection` is on track `trackId` and holds an active note,
/// the chord the earliest such note starts in (its anchor; "earliest" is the track's note order, derived start, then
/// pitch, then id, whatever the order of the selection's ids; inactive selected notes are passed over); else
/// `anchorEventId` when it is a chord with counting notes (in `chordsWithNotes`); else the first of
/// `chordsWithNotes`; `kNoEventId` when there is none or `doc` has no such track.
int fitOpening(const Document& doc, int trackId, const NoteSelection& selection, int anchorEventId);

/// How well `notes` sit over the chord `guide` describes (fit design F4), -100..100: the weighted average of each
/// note's role value (Root and ChordTone 100, on a Bass track ChordTone 50; Tension 40; Avoid -60; Outside -100),
/// rounded half away from zero. 0 for no notes. Every pitch must be 0..127 and every weight positive, and the sum of
/// the weights at most `kMaxFitWeightSum` (all asserted).
int fitHundredths(const std::vector<FitNote>& notes, const Guide& guide, TrackRole role);

/// One row of a fit list (fit design F6).
struct FitRow {
    Chord chord;
    std::string label;                     ///< as the Next strip labels it (`scoredSuggestions`)
    std::string roman;
    int fit;                               ///< `fitHundredths`
    int rank;                              ///< fit + context (F5)
    bool now;                              ///< the chord the target has
    bool fromNotes;                        ///< the chord the notes spell, when the pool does not list it
    std::vector<std::string> reasonTexts;  ///< at most three sentences; the note sentences have ASCII accidentals, the context sentence is the suggestion's own text and may hold a non-ASCII arrow ("cadence (V7→I)")
};

/// A fit list (fit design F6, F9).
struct FitList {
    int trackId;
    int eventId;
    std::vector<int> targets;   ///< `chordsWithNotes`, plus `eventId` when it has none, in strip order
    int noteCount;              ///< the counting notes (`fitNotes`)
    bool selectedOnly;
    std::vector<FitRow> rows;   ///< empty when no note counts
};

/// The fit list of `target` (fit design F3 to F6), or nullopt when it is unset or its track or chord is not in
/// `doc`. `selection` narrows the counting notes as `fitNotes` says.
///
/// - Candidates, each once: `suggestionPool(doc.projectKey, doc.browsedKey)`, then the target's chord when the pool
///   lacks it, then `identifyChord` of the counting notes' MIDI pitches when the list lacks it (F3). A row is `now`
///   when its chord is the target's, `fromNotes` when it is the identified chord and the pool does not list it;
///   one row can carry both.
/// - Fit: `fitHundredths` over one `harmonicGuide(candidate, doc.projectKey)` with the track's role (F4).
/// - Context (F5): follow = `suggestionHundredths` after the chord before the target (null for the first chord, so
///   it is scored as an opening chord); lead = `leadHundredths` into the chord after it (0 for the last chord).
///   raw = follow + lead - the largest follow + lead of any candidate (0 for the best placed, else negative);
///   context = `detail::fitContext(raw)`; rank = fit + context, so fit - 20 <= rank <= fit.
/// - Order: `detail::fitOrderBefore` (rank, fit and raw descending, then root and type order ascending).
/// - Rows (F6): the `fromNotes` candidate first when there is one; then, walking the order and skipping it, each
///   candidate unless two rows already listed (the pinned one included) have its root, until 8 rows have come from
///   the walk; then the target's chord when no row holds it, whatever its root. So at most ten rows.
/// - Labels, numerals and context sentences from `scoredSuggestions` for the listed rows only. Reasons, at most
///   three, in this order: the outside notes, the avoid notes, the tensions (the counting notes grouped by pitch
///   class with summed weights, heaviest first, then the lower pitch class; two named, the rest counted, with the
///   guide's `name` and `degree`); "the note is a chord tone" / "all N notes are chord tones" when none of those
///   three applies; then the follow suggestion's cadence sentence, else its resolution, else its preparation (never
///   for the first chord).
///
/// Empty `rows` (and `noteCount` 0) when no note counts. Deterministic; allocates and ranks about sixty chords: the
/// UI/message thread only.
std::optional<FitList> fitChords(const Document& doc, const FitTarget& target, const NoteSelection& selection,
                                 Style style = Style::Pop);

namespace detail {

/// The keys a fit list sorts its candidates by (fit design F5): rank, fit, raw context (follow + lead minus the
/// best), and the chord.
struct FitOrderKey {
    int rank;
    int fit;
    int raw;
    Chord chord;
};

/// Whether `a` comes before `b` in a fit list: rank descending, then fit descending, then raw descending (so
/// candidates the context cap has levelled still sort by placement), then root ascending, then the type's index in
/// `allChordTypes()` ascending. A strict weak ordering, total over distinct chords. `fitChords` sorts with it;
/// declared here so that tests can order ties no real list produces.
bool fitOrderBefore(const FitOrderKey& a, const FitOrderKey& b);

/// The context of a raw placement (F5): `max(-20, raw * 20 / 100)` with C++ integer division, which truncates
/// toward zero, so a deficit of 1 to 4 costs nothing. `fitChords` takes its context from it; declared here because
/// no real list holds a deficit of 1 to 4 (every suggestion score term but one is a multiple of 5).
int fitContext(int raw);

}  // namespace detail

}  // namespace chordlab
