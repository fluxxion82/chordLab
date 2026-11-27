#include "chordlab/fit.h"

#include "chordlab/meter.h"

#include <algorithm>
#include <cassert>
#include <cstddef>
#include <unordered_set>
#include <utility>

namespace chordlab {

namespace {

// --- Role values and weight factors (fit design F2, F4) ---------------------------------------------

constexpr int kFitChordTone = 100;     // Root and ChordTone on Lead and Other tracks
constexpr int kFitBassChordTone = 50;  // ChordTone on a Bass track (its Root stays 100)
constexpr int kFitTension = 40;
constexpr int kFitAvoid = -60;
constexpr int kFitOutside = -100;
constexpr int kFitOnBeat = 3;   // weight factor of a note that starts in the chord on a beat
constexpr int kFitOffBeat = 2;  // every other counting note

/// The value of `role` for a track of `trackRole` (F4).
int roleValue(GuideRole role, TrackRole trackRole) {
    switch (role) {
        case GuideRole::Root:
            return kFitChordTone;
        case GuideRole::ChordTone:
            return trackRole == TrackRole::Bass ? kFitBassChordTone : kFitChordTone;
        case GuideRole::Tension:
            return kFitTension;
        case GuideRole::Avoid:
            return kFitAvoid;
        case GuideRole::Outside:
            return kFitOutside;
    }
    return kFitOutside;
}

const Track* findTrack(const Document& doc, int trackId) {
    for (const Track& track : doc.tracks) {
        if (track.id == trackId) return &track;
    }
    return nullptr;
}

}  // namespace

FitNotes fitNotes(const Document& doc, int trackId, int eventId, const NoteSelection& selection) {
    FitNotes result;
    const Track* track = findTrack(doc, trackId);
    if (track == nullptr) return result;
    const ChordTimeline timeline = chordTimeline(doc);
    const int index = timeline.indexOf(eventId);
    if (index < 0) return result;

    const std::int64_t from = timeline.boundaries[static_cast<std::size_t>(index)];
    const std::int64_t to = timeline.boundaries[static_cast<std::size_t>(index) + 1];
    const std::int64_t pulse = pulseTicks(doc.meter);

    std::vector<int> ids;  // the id of each counting note, parallel to result.notes
    for (const TrackNote& note : track->notes) {
        if (!noteActive(timeline, note)) continue;
        const std::int64_t start = noteStart(timeline, note);
        const std::int64_t end = start + note.lengthTicks;
        const std::int64_t overlap = std::min(end, to) - std::max(start, from);
        if (overlap < 1) continue;
        const bool startsInside = start >= from && start < to;
        const bool onBeat = startsInside && (start == from || start % pulse == 0);
        result.notes.push_back(FitNote{note.pitch, overlap * (onBeat ? kFitOnBeat : kFitOffBeat)});
        ids.push_back(note.id);
    }

    if (selection.trackId == trackId) {
        const std::unordered_set<int> selected(selection.ids.begin(), selection.ids.end());
        std::size_t count = 0;
        for (int id : ids) count += selected.count(id);
        if (count >= 2) {
            std::vector<FitNote> only;
            for (std::size_t i = 0; i < ids.size(); ++i) {
                if (selected.count(ids[i]) != 0) only.push_back(result.notes[i]);
            }
            result.notes = std::move(only);
            result.selectedOnly = true;
        }
    }
    return result;
}

std::vector<int> chordsWithNotes(const Document& doc, int trackId) {
    std::vector<int> out;
    const Track* track = findTrack(doc, trackId);
    if (track == nullptr) return out;
    const ChordTimeline timeline = chordTimeline(doc);
    const std::size_t chords = timeline.eventIds.size();
    std::vector<bool> has(chords, false);
    for (const TrackNote& note : track->notes) {
        if (!noteActive(timeline, note)) continue;
        const std::int64_t start = noteStart(timeline, note);
        const std::int64_t end = start + note.lengthTicks;
        for (std::size_t i = 0; i < chords; ++i) {
            const std::int64_t overlap = std::min<std::int64_t>(end, timeline.boundaries[i + 1]) -
                                         std::max<std::int64_t>(start, timeline.boundaries[i]);
            if (overlap >= 1) has[i] = true;
        }
    }
    for (std::size_t i = 0; i < chords; ++i) {
        if (has[i]) out.push_back(timeline.eventIds[i]);
    }
    return out;
}

int fitHundredths(const std::vector<FitNote>& notes, const Guide& guide, TrackRole role) {
    std::int64_t sum = 0;
    std::int64_t total = 0;
    for (const FitNote& note : notes) {
        assert(note.pitch >= 0 && note.pitch <= 127);
        assert(note.weight > 0);
        sum += note.weight * roleValue(guide.role[static_cast<std::size_t>(note.pitch % 12)], role);
        total += note.weight;
    }
    if (total == 0) return 0;
    const std::int64_t sign = sum < 0 ? -1 : 1;
    return static_cast<int>((2 * sum + sign * total) / (2 * total));
}

}  // namespace chordlab
