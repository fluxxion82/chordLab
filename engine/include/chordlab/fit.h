#pragma once

#include "chordlab/document.h"
#include "chordlab/guide.h"
#include "chordlab/suggest.h"

#include <cstdint>
#include <vector>

namespace chordlab {

/// One note that counts toward a fit (fit design F2): its MIDI pitch (0..127) and its weight (positive), the ticks
/// it sounds inside the target chord times 3 when it starts in that chord on a beat, times 2 otherwise.
struct FitNote {
    int pitch;
    std::int64_t weight;
};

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

/// How well `notes` sit over the chord `guide` describes (fit design F4), -100..100: the weighted average of each
/// note's role value (Root and ChordTone 100, on a Bass track ChordTone 50; Tension 40; Avoid -60; Outside -100),
/// rounded half away from zero. 0 for no notes. Every pitch must be 0..127 and every weight positive (asserted).
int fitHundredths(const std::vector<FitNote>& notes, const Guide& guide, TrackRole role);

}  // namespace chordlab
