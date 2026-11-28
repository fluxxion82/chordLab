#include "chordlab/fit.h"

#include "chordlab/identify.h"
#include "chordlab/meter.h"

#include <algorithm>
#include <array>
#include <cassert>
#include <cstddef>
#include <numeric>
#include <unordered_set>
#include <utility>

namespace chordlab {

static_assert(kNoEventId == -1, "FitTarget (tracks.h) spells the unset event id as -1");

namespace {

// --- Role values, weight factors, context and rows (fit design F2, F4, F5, F6) ----------------------------

constexpr int kFitChordTone = 100;     // Root and ChordTone on Lead and Other tracks
constexpr int kFitBassChordTone = 50;  // ChordTone on a Bass track (its Root stays 100)
constexpr int kFitTension = 40;
constexpr int kFitAvoid = -60;
constexpr int kFitOutside = -100;
constexpr int kFitOnBeat = 3;   // weight factor of a note that starts in the chord on a beat
constexpr int kFitOffBeat = 2;  // every other counting note
constexpr int kFitContextPercent = 20;
constexpr int kFitContextCap = 20;
constexpr std::size_t kFitRows = 8;  // ordinary rows; a pinned row and an appended current chord come on top
constexpr int kFitRowsPerRoot = 2;
constexpr std::size_t kFitReasons = 3;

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

/// `fitNotes` for the chord at `index` of `timeline`, which must be a position of it (F2).
FitNotes countingNotes(const Document& doc, const Track& track, const ChordTimeline& timeline, int index,
                       const NoteSelection& selection) {
    FitNotes result;
    const std::int64_t from = timeline.boundaries[static_cast<std::size_t>(index)];
    const std::int64_t to = timeline.boundaries[static_cast<std::size_t>(index) + 1];
    const std::int64_t pulse = pulseTicks(doc.meter);

    std::vector<int> ids;  // the id of each counting note, parallel to result.notes
    for (const TrackNote& note : track.notes) {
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

    if (selection.trackId == track.id) {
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

/// `chordsWithNotes` on a timeline already built. An active note starts inside its anchor chord, so each note is
/// walked forward from there while the next boundary lies below its end: every note costs the chords it reaches.
std::vector<int> chordIdsWithNotes(const Track& track, const ChordTimeline& timeline) {
    const std::size_t chords = timeline.eventIds.size();
    std::vector<bool> has(chords, false);
    for (const TrackNote& note : track.notes) {
        if (!noteActive(timeline, note)) continue;
        const std::int64_t start = noteStart(timeline, note);
        const std::int64_t end = start + note.lengthTicks;
        std::size_t i = static_cast<std::size_t>(timeline.indexOf(note.anchorEventId));
        // The anchor chord: an active note starts in it, so it overlaps it whenever it has a length.
        if (std::min<std::int64_t>(end, timeline.boundaries[i + 1]) - start >= 1) has[i] = true;
        while (i + 1 < chords && timeline.boundaries[i + 1] < end) {
            ++i;
            has[i] = true;
        }
    }
    std::vector<int> out;
    for (std::size_t i = 0; i < chords; ++i) {
        if (has[i]) out.push_back(timeline.eventIds[i]);
    }
    return out;
}

/// A pitch class of the counting notes and its summed weight.
struct ClassWeight {
    int pc;
    std::int64_t weight;
};

/// The pitch classes among `weights` (indexed by class, 0 = absent) that `guide` gives `role`, heaviest first, then
/// the lower class.
std::vector<ClassWeight> classesWithRole(const std::array<std::int64_t, 12>& weights, const Guide& guide,
                                         GuideRole role) {
    std::vector<ClassWeight> out;
    for (int pc = 0; pc < 12; ++pc) {
        const std::size_t i = static_cast<std::size_t>(pc);
        if (weights[i] > 0 && guide.role[i] == role) out.push_back(ClassWeight{pc, weights[i]});
    }
    std::sort(out.begin(), out.end(), [](const ClassWeight& a, const ClassWeight& b) {
        if (a.weight != b.weight) return a.weight > b.weight;
        return a.pc < b.pc;
    });
    return out;
}

/// " (+N more)" for the classes beyond the two a sentence names, else empty.
std::string moreText(const std::vector<ClassWeight>& classes) {
    if (classes.size() <= 2) return std::string();
    return " (+" + std::to_string(classes.size() - 2) + " more)";
}

/// The reason sentences of one row (F6), at most three, in order: outside notes, avoid notes, tensions (or the
/// chord-tone sentence when none of the three applies), then the context sentence of `followed` when the target
/// has a previous chord.
std::vector<std::string> reasonsFor(const std::array<std::int64_t, 12>& weights, int noteCount, const Guide& guide,
                                    const Suggestion& followed, bool hasPrevious) {
    std::vector<std::string> out;
    const auto name = [&](const ClassWeight& c) { return guide.name[static_cast<std::size_t>(c.pc)]; };
    const auto degree = [&](const ClassWeight& c) { return guide.degree[static_cast<std::size_t>(c.pc)]; };

    const std::vector<ClassWeight> outside = classesWithRole(weights, guide, GuideRole::Outside);
    if (outside.size() == 1) {
        out.push_back(name(outside[0]) + " is outside the scale");
    } else if (outside.size() >= 2) {
        out.push_back(name(outside[0]) + " and " + name(outside[1]) + moreText(outside) + " are outside the scale");
    }
    const std::vector<ClassWeight> avoid = classesWithRole(weights, guide, GuideRole::Avoid);
    if (avoid.size() == 1) {
        out.push_back(name(avoid[0]) + " is an avoid note (" + degree(avoid[0]) + ")");
    } else if (avoid.size() >= 2) {
        out.push_back(name(avoid[0]) + " and " + name(avoid[1]) + moreText(avoid) + " are avoid notes (" +
                      degree(avoid[0]) + ", " + degree(avoid[1]) + ")");
    }
    const std::vector<ClassWeight> tension = classesWithRole(weights, guide, GuideRole::Tension);
    if (tension.size() == 1) {
        out.push_back(name(tension[0]) + " is the " + degree(tension[0]));
    } else if (tension.size() >= 2) {
        out.push_back(name(tension[0]) + " is the " + degree(tension[0]) + ", " + name(tension[1]) + " the " +
                      degree(tension[1]) + moreText(tension));
    }
    if (outside.empty() && avoid.empty() && tension.empty()) {
        out.push_back(noteCount == 1 ? std::string("the note is a chord tone")
                                     : "all " + std::to_string(noteCount) + " notes are chord tones");
    }
    if (hasPrevious) {
        for (Reason wanted : {Reason::Cadence, Reason::Resolves, Reason::Prepares}) {
            const auto it = std::find(followed.reasons.begin(), followed.reasons.end(), wanted);
            if (it == followed.reasons.end()) continue;
            out.push_back(followed.reasonTexts[static_cast<std::size_t>(it - followed.reasons.begin())]);
            break;
        }
    }
    if (out.size() > kFitReasons) out.resize(kFitReasons);
    return out;
}

}  // namespace

FitNotes fitNotes(const Document& doc, int trackId, int eventId, const NoteSelection& selection) {
    const Track* track = findTrack(doc, trackId);
    if (track == nullptr) return FitNotes{};
    const ChordTimeline timeline = chordTimeline(doc);
    const int index = timeline.indexOf(eventId);
    if (index < 0) return FitNotes{};
    return countingNotes(doc, *track, timeline, index, selection);
}

std::vector<int> chordsWithNotes(const Document& doc, int trackId) {
    const Track* track = findTrack(doc, trackId);
    if (track == nullptr) return {};
    return chordIdsWithNotes(*track, chordTimeline(doc));
}

int fitOpening(const Document& doc, int trackId, const NoteSelection& selection, int anchorEventId) {
    const Track* track = findTrack(doc, trackId);
    if (track == nullptr) return kNoEventId;
    const ChordTimeline timeline = chordTimeline(doc);
    if (selection.trackId == trackId) {
        // The track's notes are in note order, so the first selected active one is the earliest.
        for (const TrackNote& note : track->notes) {
            if (!noteActive(timeline, note)) continue;
            if (std::find(selection.ids.begin(), selection.ids.end(), note.id) != selection.ids.end()) {
                return note.anchorEventId;
            }
        }
    }
    const std::vector<int> withNotes = chordIdsWithNotes(*track, timeline);
    if (withNotes.empty()) return kNoEventId;
    if (std::find(withNotes.begin(), withNotes.end(), anchorEventId) != withNotes.end()) return anchorEventId;
    return withNotes.front();
}

int fitHundredths(const std::vector<FitNote>& notes, const Guide& guide, TrackRole role) {
    std::int64_t sum = 0;
    std::int64_t total = 0;
    for (const FitNote& note : notes) {
        assert(note.pitch >= 0 && note.pitch <= 127);
        assert(note.weight > 0);
        assert(note.weight <= kMaxFitWeightSum && total <= kMaxFitWeightSum - note.weight);
        sum += note.weight * roleValue(guide.role[static_cast<std::size_t>(note.pitch % 12)], role);
        total += note.weight;
    }
    if (total == 0) return 0;
    const std::int64_t sign = sum < 0 ? -1 : 1;
    return static_cast<int>((2 * sum + sign * total) / (2 * total));
}

namespace detail {

bool fitOrderBefore(const FitOrderKey& a, const FitOrderKey& b) {
    if (a.rank != b.rank) return a.rank > b.rank;
    if (a.fit != b.fit) return a.fit > b.fit;
    if (a.raw != b.raw) return a.raw > b.raw;
    if (a.chord.root != b.chord.root) return a.chord.root < b.chord.root;
    const ChordType* types = allChordTypes().data();
    return (a.chord.type - types) < (b.chord.type - types);
}

int fitContext(int raw) {
    return std::max(-kFitContextCap, raw * kFitContextPercent / 100);
}

}  // namespace detail

std::optional<FitList> fitChords(const Document& doc, const FitTarget& target, const NoteSelection& selection,
                                 Style style) {
    if (target.trackId == kNoTrackId) return std::nullopt;
    const Track* track = findTrack(doc, target.trackId);
    if (track == nullptr) return std::nullopt;
    const ChordTimeline timeline = chordTimeline(doc);
    const int index = timeline.indexOf(target.eventId);
    if (index < 0) return std::nullopt;
    const std::size_t at = static_cast<std::size_t>(index);

    FitList list{target.trackId, target.eventId, chordIdsWithNotes(*track, timeline), 0, false, {}};
    if (std::find(list.targets.begin(), list.targets.end(), target.eventId) == list.targets.end()) {
        const auto later = std::find_if(list.targets.begin(), list.targets.end(),
                                        [&](int id) { return timeline.indexOf(id) > index; });
        list.targets.insert(later, target.eventId);
    }

    // 1. The counting notes.
    const FitNotes counted = countingNotes(doc, *track, timeline, index, selection);
    list.noteCount = static_cast<int>(counted.notes.size());
    list.selectedOnly = counted.selectedOnly;
    if (counted.notes.empty()) return list;

    // 2. Candidates, each once; the marks are decided against the pool alone.
    const Key& projectKey = doc.projectKey;
    const Key& browsedKey = doc.browsedKey;
    const Chord& current = doc.events[at].chord;
    std::vector<Chord> candidates = suggestionPool(projectKey, browsedKey);
    const std::size_t poolSize = candidates.size();
    const auto listedIn = [&](std::size_t count, const Chord& chord) {
        return std::find(candidates.begin(), candidates.begin() + static_cast<std::ptrdiff_t>(count), chord) !=
               candidates.begin() + static_cast<std::ptrdiff_t>(count);
    };
    if (!listedIn(poolSize, current)) candidates.push_back(current);
    std::vector<int> pitches;
    pitches.reserve(counted.notes.size());
    for (const FitNote& note : counted.notes) pitches.push_back(note.pitch);
    const std::optional<HeardChord> heard = identifyChord(pitches);
    if (heard && !listedIn(candidates.size(), heard->chord)) candidates.push_back(heard->chord);
    const bool spelledOutsidePool = heard && !listedIn(poolSize, heard->chord);
    const std::size_t count = candidates.size();

    // 3. Fit: one guide per candidate.
    std::vector<Guide> guides;
    std::vector<int> fits;
    guides.reserve(count);
    fits.reserve(count);
    for (const Chord& candidate : candidates) {
        guides.push_back(harmonicGuide(candidate, projectKey));
        fits.push_back(fitHundredths(counted.notes, guides.back(), track->role));
    }

    // 4. Context against the best combined placement.
    const Chord* previous = at > 0 ? &doc.events[at - 1].chord : nullptr;
    const std::vector<int> follow = suggestionHundredths(previous, candidates, projectKey, browsedKey, style);
    const std::vector<int> lead = at + 1 < doc.events.size()
                                      ? leadHundredths(candidates, doc.events[at + 1].chord, projectKey, browsedKey,
                                                       style)
                                      : std::vector<int>(count, 0);
    int best = follow[0] + lead[0];
    for (std::size_t i = 1; i < count; ++i) best = std::max(best, follow[i] + lead[i]);
    std::vector<detail::FitOrderKey> keys;
    keys.reserve(count);
    for (std::size_t i = 0; i < count; ++i) {
        const int raw = (follow[i] + lead[i]) - best;
        keys.push_back(detail::FitOrderKey{fits[i] + detail::fitContext(raw), fits[i], raw, candidates[i]});
    }

    // 5. The order.
    std::vector<std::size_t> order(count);
    std::iota(order.begin(), order.end(), std::size_t{0});
    std::sort(order.begin(), order.end(),
              [&](std::size_t a, std::size_t b) { return detail::fitOrderBefore(keys[a], keys[b]); });

    // 6. The rows: the pinned candidate, the walk with its root limit, then the target's chord.
    std::vector<std::size_t> chosen;
    std::array<int, 12> perRoot{};
    const auto rootSlot = [&](std::size_t i) { return static_cast<std::size_t>(pitchClassOf(candidates[i].root)); };
    std::size_t pinned = count;
    if (spelledOutsidePool) {
        pinned = static_cast<std::size_t>(std::find(candidates.begin(), candidates.end(), heard->chord) -
                                          candidates.begin());
        chosen.push_back(pinned);
        ++perRoot[rootSlot(pinned)];
    }
    std::size_t walked = 0;
    for (std::size_t i : order) {
        if (walked == kFitRows) break;
        if (i == pinned || perRoot[rootSlot(i)] >= kFitRowsPerRoot) continue;
        chosen.push_back(i);
        ++perRoot[rootSlot(i)];
        ++walked;
    }
    if (std::none_of(chosen.begin(), chosen.end(), [&](std::size_t i) { return candidates[i] == current; })) {
        chosen.push_back(static_cast<std::size_t>(std::find(candidates.begin(), candidates.end(), current) -
                                                  candidates.begin()));
    }

    // 7. Labels and reasons for the listed rows only.
    std::vector<Chord> rowChords;
    rowChords.reserve(chosen.size());
    for (std::size_t i : chosen) rowChords.push_back(candidates[i]);
    const std::vector<ScoredSuggestion> scored =
        scoredSuggestions(previous, rowChords, projectKey, browsedKey, style);
    std::array<std::int64_t, 12> weights{};
    for (const FitNote& note : counted.notes) {
        weights[static_cast<std::size_t>(pitchClassOf(note.pitch))] += note.weight;
    }

    list.rows.reserve(chosen.size());
    for (std::size_t r = 0; r < chosen.size(); ++r) {
        const std::size_t i = chosen[r];
        const Suggestion& suggestion = scored[r].suggestion;
        list.rows.push_back(FitRow{candidates[i], suggestion.label, suggestion.roman, fits[i], keys[i].rank,
                                   candidates[i] == current, i == pinned,
                                   reasonsFor(weights, list.noteCount, guides[i], suggestion, previous != nullptr)});
    }
    return list;
}

}  // namespace chordlab
