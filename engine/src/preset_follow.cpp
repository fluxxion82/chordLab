#include "chordlab/preset_follow.h"

#include "chordlab/applied.h"
#include "chordlab/document.h"
#include "chordlab/harmony.h"
#include "chordlab/suggest.h"
#include "chordlab/variations.h"

#include <algorithm>
#include <bitset>
#include <cmath>
#include <stdexcept>
#include <string_view>
#include <tuple>

namespace chordlab {
namespace {

using Notes = std::bitset<12>;

struct Candidate {
    std::size_t libraryIndex;
    FollowSteps steps;
    double beats;
    std::size_t matchingSteps;
    std::size_t shared;
    FollowReason closeReason;
    bool inKey;
    bool sameGenre = false;
    bool similarColour;
    int seam = 0;

    const Chord& first() const { return steps.front().first; }
    const Chord& last() const { return steps.back().first; }
};

bool hasKnownTypes(const Preset& preset) {
    if (preset.steps.empty()) return false;
    for (const auto& step : preset.steps) {
        if (!step.typeId) return false;
        try {
            chordType(step.typeId);
        } catch (const std::out_of_range&) {
            return false;
        }
    }
    return true;
}

double totalBeats(const FollowSteps& steps) {
    // Neumaier summation keeps fractional beats at the inclusive half and twice limits.
    double sum = 0;
    double correction = 0;
    for (const auto& step : steps) {
        const double beats = step.second;
        const double next = sum + beats;
        correction += std::abs(sum) >= std::abs(beats) ? (sum - next) + beats : (beats - next) + sum;
        sum = next;
    }
    return sum + correction;
}

double medianColour(const FollowSteps& steps) {
    std::vector<int> colours;
    colours.reserve(steps.size());
    for (const auto& [chord, beats] : steps) {
        colours.push_back(static_cast<int>(colourLevel(*chord.type)));
    }
    std::sort(colours.begin(), colours.end());
    return (colours[(colours.size() - 1) / 2] + colours[colours.size() / 2]) / 2.0;
}

Notes chordNotes(const Chord& chord) {
    Notes notes;
    for (const auto pc : pitchClasses(chord)) notes.set(pc);
    return notes;
}

Notes commonNotes(const FollowSteps& steps) {
    Notes notes;
    notes.set();
    for (const auto& step : steps) {
        notes &= chordNotes(step.first);
        if (notes.none()) break;
    }
    return notes;
}

std::optional<PitchClass> firstNote(Notes notes, PitchClass tonic) {
    for (int offset = 0; offset < 12; ++offset) {
        const auto pc = pitchClassOf(tonic + offset);
        if (notes.test(pc)) return pc;
    }
    return std::nullopt;
}

std::vector<Chord> chordRuns(const FollowSteps& steps) {
    std::vector<Chord> runs;
    for (const auto& step : steps) {
        if (runs.empty() || runs.back() != step.first) runs.push_back(step.first);
    }
    return runs;
}

// Both inputs are nonempty and already collapsed. Equal ends merge at each join,
// so each additional copy of C G C contributes only G C.
bool samePattern(const std::vector<Chord>& a, const std::vector<Chord>& b) {
    const auto& pattern = a.size() <= b.size() ? a : b;
    const auto& sequence = a.size() <= b.size() ? b : a;
    if (!std::equal(pattern.begin(), pattern.end(), sequence.begin())) return false;
    if (pattern.size() == sequence.size()) return true;
    if (pattern.size() == 1) return false;

    const auto tail = pattern.begin() + (pattern.front() == pattern.back() ? 1 : 0);
    const auto stride = pattern.end() - tail;
    if ((sequence.size() - pattern.size()) % stride != 0) return false;
    for (auto next = sequence.begin() + pattern.size(); next != sequence.end(); next += stride) {
        if (!std::equal(tail, pattern.end(), next)) return false;
    }
    return true;
}

bool containsChord(const FollowSteps& steps, const Chord& chord) {
    return std::any_of(steps.begin(), steps.end(), [&](const auto& step) { return step.first == chord; });
}

bool startChordFits(const Chord& chord, const Key& key, const std::vector<AppliedChord>& applied) {
    return fullyInKey(chord, key) || borrowedFrom(chord, key).has_value() ||
           std::any_of(applied.begin(), applied.end(), [&](const auto& entry) { return entry.chord == chord; });
}

FollowReason closeReason(const FollowSteps& reference, const FollowSteps& steps, bool sameSet) {
    if (!sameSet) return FollowReason::Keeps;
    const bool sameMultiset = steps.size() == reference.size() &&
        std::is_permutation(steps.begin(), steps.end(), reference.begin(),
                            [](const auto& a, const auto& b) { return a.first == b.first; });
    return sameMultiset ? FollowReason::Reorder : FollowReason::SameSet;
}

std::vector<Candidate> makePool(const FollowInput& input, const std::vector<Preset>& library,
                                const std::vector<Chord>& distinct, double referenceBeats) {
    const auto runs = chordRuns(input.reference);
    const auto colour = medianColour(input.reference);
    std::vector<Candidate> pool;
    pool.reserve(library.size());
    std::optional<std::string_view> referenceGenre;
    bool genresDisagree = false;
    for (std::size_t i = 0; i < library.size(); ++i) {
        const auto& preset = library[i];
        if (!hasKnownTypes(preset)) continue;
        auto steps = resolvePreset(preset, input.key, input.meter);
        if (steps == input.reference) {
            if (!referenceGenre) referenceGenre = preset.genre;
            else if (*referenceGenre != preset.genre) genresDisagree = true;
        }
        if (!presetFits(preset, input.key)) continue;
        if (input.hasRoom && !input.hasRoom(steps)) continue;
        if (samePattern(chordRuns(steps), runs)) continue;
        const double beats = totalBeats(steps);
        if (beats > 2 * referenceBeats) continue;
        if (input.before == steps.front().first && input.after == steps.back().first) continue;

        const auto matchingSteps = std::count_if(steps.begin(), steps.end(), [&](const auto& step) {
            return std::find(distinct.begin(), distinct.end(), step.first) != distinct.end();
        });
        const auto shared = std::count_if(distinct.begin(), distinct.end(), [&](const auto& chord) {
            return containsChord(steps, chord);
        });
        const auto reason = closeReason(input.reference, steps,
            static_cast<std::size_t>(shared) == distinct.size() &&
            static_cast<std::size_t>(matchingSteps) == steps.size());
        const bool inKey = std::all_of(steps.begin(), steps.end(), [&](const auto& step) {
            return fullyInKey(step.first, input.key);
        });
        const bool similarColour = std::abs(medianColour(steps) - colour) <= 1;
        pool.push_back({i, std::move(steps), beats, static_cast<std::size_t>(matchingSteps),
                        static_cast<std::size_t>(shared), reason, inKey, false, similarColour});
    }
    if (referenceGenre && !genresDisagree) {
        for (auto& candidate : pool) candidate.sameGenre = *referenceGenre == library[candidate.libraryIndex].genre;
    }
    return pool;
}

void scoreSeams(const FollowInput& input, std::vector<Candidate>& pool) {
    std::vector<Chord> firsts, lasts;
    firsts.reserve(pool.size());
    lasts.reserve(pool.size());
    for (const auto& candidate : pool) {
        firsts.push_back(candidate.first());
        if (input.after) lasts.push_back(candidate.last());
    }
    const auto entry = suggestionHundredths(input.before ? &*input.before : nullptr, firsts, input.key, input.key);
    for (std::size_t i = 0; i < pool.size(); ++i) pool[i].seam = entry[i];
    if (input.after) {
        const auto exit = leadHundredths(lasts, *input.after, input.key, input.key);
        for (std::size_t i = 0; i < pool.size(); ++i) pool[i].seam += exit[i];
    }
}

// The pool keeps library order. A complete tie leaves the first candidate in place.
template <typename Rank>
const Candidate* bestRemaining(const std::vector<Candidate>& pool, const std::vector<FollowRow>& rows, Rank rank) {
    const Candidate* best = nullptr;
    using Score = std::tuple<std::size_t, int, bool, bool, bool, int>;
    Score bestScore{};
    for (const auto& candidate : pool) {
        if (std::any_of(rows.begin(), rows.end(), [&](const auto& row) {
                return row.libraryIndex == candidate.libraryIndex ||
                       (row.steps.front().first == candidate.first() && row.steps.back().first == candidate.last());
            })) continue;
        const auto keys = rank(candidate);
        if (!keys) continue;
        const Score score = std::tuple_cat(*keys, std::tie(candidate.inKey, candidate.sameGenre,
                                                          candidate.similarColour, candidate.seam));
        if (!best || score > bestScore) {
            best = &candidate;
            bestScore = score;
        }
    }
    return best;
}

using KindRank = std::optional<std::pair<std::size_t, int>>;

std::vector<Chord> keptNames(const std::vector<Chord>& distinct, const FollowSteps& steps) {
    std::vector<Chord> named;
    for (const auto& chord : distinct) {
        if (containsChord(steps, chord)) named.push_back(chord);
        if (named.size() == 2) break;
    }
    return named;
}

std::optional<std::size_t> firstTypeChange(const FollowSteps& reference, const FollowSteps& steps) {
    if (reference.size() != steps.size()) return std::nullopt;
    std::optional<std::size_t> changed;
    for (std::size_t i = 0; i < steps.size(); ++i) {
        if (reference[i].first.root != steps[i].first.root) return std::nullopt;
        if (!changed && reference[i].first.type != steps[i].first.type) changed = i;
    }
    return changed;
}

FollowSteps eventSteps(const std::vector<ChordEvent>& events) {
    FollowSteps steps;
    steps.reserve(events.size());
    for (const auto& event : events) steps.emplace_back(event.chord, event.lengthBeats);
    return steps;
}

}  // namespace

std::vector<FollowRow> followingPresets(const FollowInput& input, const std::vector<Preset>& library) {
    if (input.reference.empty()) return {};
    const double referenceBeats = totalBeats(input.reference);
    std::vector<Chord> distinct;
    for (const auto& step : input.reference) {
        if (std::find(distinct.begin(), distinct.end(), step.first) == distinct.end()) distinct.push_back(step.first);
    }
    auto pool = makePool(input, library, distinct, referenceBeats);
    if (pool.empty()) return {};
    scoreSeams(input, pool);

    std::vector<FollowRow> rows;
    rows.reserve(3);
    auto addRow = [&](const Candidate& candidate, FollowKind kind, FollowReason reason,
                      std::vector<Chord> named = {}, std::optional<PitchClass> note = std::nullopt) {
        const auto& preset = library[candidate.libraryIndex];
        rows.push_back({candidate.libraryIndex, preset.id, preset.name, preset.genre, kind, reason,
                        candidate.steps, std::move(named), note});
    };

    const auto* close = bestRemaining(pool, rows, [](const Candidate& c) -> KindRank {
        if (c.shared < 2) return std::nullopt;
        const int priority = c.closeReason == FollowReason::Reorder ? 2 : c.closeReason == FollowReason::SameSet ? 1 : 0;
        return {{c.shared, priority}};
    });
    if (close) {
        addRow(*close, FollowKind::Close, close->closeReason,
               close->closeReason == FollowReason::Keeps ? keptNames(distinct, close->steps) : std::vector<Chord>{});
    }

    const auto tonic = input.key.tonicPc();
    if (input.before || input.after) {
        const auto& neighbour = input.before ? *input.before : *input.after;
        const auto neighbourNotes = chordNotes(neighbour);
        const auto applied = appliedChords(input.key);
        auto seamChord = [&](const Candidate& c) -> const Chord& { return input.before ? c.first() : c.last(); };
        const auto* start = bestRemaining(pool, rows, [&](const Candidate& c) -> KindRank {
            if (c.first().root == input.reference.front().first.root ||
                (close && c.first().root == close->first().root) ||
                c.matchingSteps > c.steps.size() / 2 || c.beats < referenceBeats / 2 ||
                (chordNotes(seamChord(c)) & neighbourNotes).none()) return std::nullopt;
            if (!c.inKey && !std::all_of(c.steps.begin(), c.steps.end(), [&](const auto& step) {
                    return startChordFits(step.first, input.key, applied);
                })) return std::nullopt;
            return {{0, 0}};
        });
        if (start) {
            const auto& edge = seamChord(*start);
            addRow(*start, FollowKind::Start, input.before ? FollowReason::StartsOn : FollowReason::EndsOn,
                   {edge, neighbour}, firstNote(chordNotes(edge) & neighbourNotes, tonic));
        }
    }

    const auto referenceNotes = commonNotes(input.reference);
    if (referenceNotes.any()) {
        const auto* shared = bestRemaining(pool, rows, [&](const Candidate& c) -> KindRank {
            if ((commonNotes(c.steps) & referenceNotes).none()) return std::nullopt;
            return {{0, 0}};
        });
        if (shared) {
            addRow(*shared, FollowKind::SharedNote, FollowReason::SharedNote, {},
                   firstNote(commonNotes(shared->steps) & referenceNotes, tonic));
        }
    }
    if (rows.size() == 3) return rows;

    const auto* sameRoots = bestRemaining(pool, rows, [&](const Candidate& c) -> KindRank {
        if (!firstTypeChange(input.reference, c.steps)) return std::nullopt;
        return {{0, 0}};
    });
    if (sameRoots) {
        const auto index = *firstTypeChange(input.reference, sameRoots->steps);
        addRow(*sameRoots, FollowKind::SameRoots, FollowReason::SameRoots,
               {input.reference[index].first, sameRoots->steps[index].first});
    }

    if (rows.size() < 3 && close && close->closeReason != FollowReason::Keeps) {
        const auto* second = bestRemaining(pool, rows, [](const Candidate& c) -> KindRank {
            if (c.shared < 2 || c.matchingSteps == c.steps.size()) return std::nullopt;
            return {{c.shared, 0}};
        });
        if (second) {
            addRow(*second, FollowKind::SecondClose, FollowReason::Keeps, keptNames(distinct, second->steps));
        }
    }
    return rows;
}

std::optional<FollowInput> followInput(const DocumentStore& store, FollowAt at) {
    const auto& doc = store.doc();
    if (doc.events.empty()) return std::nullopt;

    FollowInput input{{}, {}, {}, doc.projectKey, doc.meter, {}};
    if (at.place == FollowPlace::End) {
        input.reference = doc.sections.empty() ? eventSteps(doc.events)
                                               : eventSteps(sectionChords(doc, doc.sections.back().id));
        input.before = doc.events.back().chord;
        if (doc.progressionLoop) input.after = doc.events.front().chord;
        input.hasRoom = [&store](const FollowSteps& steps) {
            return store.progressionRefusal(steps, ProgressionLoad::Append) == ProgressionRefusal::None;
        };
        return input;
    }

    const int index = store.findSectionIndex(at.sectionId);
    if (index < 0) return std::nullopt;
    const auto section = static_cast<std::size_t>(index);
    const auto count = doc.sections.size();
    input.reference = eventSteps(sectionChords(doc, at.sectionId));
    const auto start = doc.sections[section].firstEventIndex;
    const bool hasNext = section + 1 < count;
    const bool wrap = doc.progressionLoop && (at.place != FollowPlace::Replace || count > 1);

    if (start > 0) input.before = doc.events[start - 1].chord;
    else if (wrap) input.before = doc.events.back().chord;

    if (hasNext) input.after = doc.events[doc.sections[section + 1].firstEventIndex].chord;
    else if (wrap) input.after = doc.events.front().chord;

    SectionPlace place = SectionPlace::Replace;
    if (at.place == FollowPlace::Before) {
        place = SectionPlace::Before;
        input.after = input.reference.front().first;
    } else if (at.place == FollowPlace::After) {
        place = SectionPlace::After;
        input.before = input.reference.back().first;
    }
    input.hasRoom = [&store, at, place](const FollowSteps& steps) {
        return store.progressionRefusal(steps, at.sectionId, place) == ProgressionRefusal::None;
    };
    return input;
}

std::vector<FollowRow> followingPresets(const DocumentStore& store, FollowAt at) {
    const auto input = followInput(store, at);
    return input ? followingPresets(*input, allPresets()) : std::vector<FollowRow>{};
}

}  // namespace chordlab
