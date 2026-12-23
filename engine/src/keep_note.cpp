#include "chordlab/keep_note.h"
#include "chordlab/keep_note_detail.h"

#include "chordlab/chord_alternatives_detail.h"
#include "chordlab/symbol.h"

#include <algorithm>
#include <limits>
#include <tuple>

namespace chordlab {
namespace {

using NoteSet = detail::HintNoteSet;

NoteSet noteSet(const Chord& chord) {
    NoteSet set;
    for (PitchClass pitch : pitchClasses(chord)) set.set(pitch);
    return set;
}

bool grindsAgainst(PitchClass note, const NoteSet& tones) {
    return !tones.test(note) && (tones.test((note + 1) % 12) || tones.test((note + 11) % 12));
}

std::vector<Chord> sectionChords(const Document& doc, const SectionRange& range) {
    std::vector<Chord> chords;
    chords.reserve(range.count);
    for (std::size_t i = range.first; i < range.first + range.count; ++i) chords.push_back(doc.events[i].chord);
    return chords;
}

}  // namespace

std::vector<SectionRange> sectionRanges(const Document& doc) {
    if (doc.events.empty()) return {};
    if (doc.sections.empty()) return {{kNoSectionId, 0, doc.events.size()}};

    std::vector<SectionRange> ranges;
    ranges.reserve(doc.sections.size());
    for (std::size_t i = 0; i < doc.sections.size(); ++i) {
        const auto& section = doc.sections[i];
        const auto first = static_cast<std::size_t>(section.firstEventIndex);
        const auto end = i + 1 == doc.sections.size() ? doc.events.size()
                                                     : static_cast<std::size_t>(doc.sections[i + 1].firstEventIndex);
        ranges.push_back({section.id, first, end - first});
    }
    return ranges;
}

bool grindsAgainst(PitchClass note, const Chord& chord) {
    return grindsAgainst(note, noteSet(chord));
}

std::optional<PitchClass> keptNote(const std::vector<Chord>& chords, const Key& key) {
    if (chords.empty()) return std::nullopt;

    std::vector<NoteSet> sets;
    sets.reserve(chords.size());
    NoteSet common;
    common.set();
    NoteSet all;
    for (const Chord& chord : chords) {
        const auto tones = noteSet(chord);
        sets.push_back(tones);
        common &= tones;
        all |= tones;
    }
    if (all == common) return chords.front().root;

    const auto tonic = key.tonicPc();
    if (common.any()) {
        for (int offset = 0; offset < 12; ++offset) {
            const auto pitch = (tonic + offset) % 12;
            if (common.test(pitch)) return pitch;
        }
    }

    const auto score = [&](PitchClass note) {
        int containing = 0;
        int grinding = 0;
        for (const auto& tones : sets) {
            containing += tones.test(note);
            grinding += grindsAgainst(note, tones);
        }
        return std::tuple{-containing, grinding, !inScale(note, tonic, key.mode), (note - tonic + 12) % 12};
    };
    PitchClass best = 0;
    auto bestScore = score(best);
    for (PitchClass note = 1; note < 12; ++note) {
        const auto nextScore = score(note);
        if (nextScore < bestScore) {
            best = note;
            bestScore = nextScore;
        }
    }
    return best;
}

std::vector<PitchClass> detail::keptNotesByEvent(const Document& doc, const KeptNotes& overrides) {
    std::vector<PitchClass> result(doc.events.size());
    const auto ranges = sectionRanges(doc);
    for (std::size_t i = 0; i < ranges.size(); ++i) {
        const auto& range = ranges[i];
        const auto note = i < overrides.size() && overrides[i]
                              ? overrides[i]
                              : keptNote(sectionChords(doc, range), doc.projectKey);
        std::fill_n(result.begin() + static_cast<std::ptrdiff_t>(range.first), range.count, note.value());
    }
    return result;
}

bool detail::isKeepANote(GenerateFamily family, int pattern) noexcept {
    switch (family) {
        case GenerateFamily::Bass: return pattern == static_cast<int>(BassPattern::KeepANote);
        case GenerateFamily::Lead: return pattern == static_cast<int>(LeadPattern::KeepANote);
    }
    return false;
}

bool detail::currentKeepNoteRecord(const Document& doc, const Track& track) {
    return track.generated && isKeepANote(track.generated->family, track.generated->pattern) &&
           generatedIsCurrent(doc, track);
}

namespace {

KeptNotes carriedNotes(const Document& doc, const Track& track, const ChordTimeline& timeline) {
    const auto& chordIds = track.generated->chordIds;
    std::vector<NoteSet> bySection(sectionRanges(doc).size());
    for (const auto& note : track.notes) {
        if (!std::binary_search(chordIds.begin(), chordIds.end(), note.anchorEventId) || !noteActive(timeline, note)) {
            continue;
        }
        const int section = doc.sections.empty() ? 0 : doc.sectionIndexOf(timeline.indexOf(note.anchorEventId));
        bySection[static_cast<std::size_t>(section)].set(pitchClassOf(note.pitch));
    }
    KeptNotes result(bySection.size());
    for (std::size_t i = 0; i < bySection.size(); ++i) {
        if (bySection[i].count() != 1) continue;
        for (PitchClass note = 0; note < 12; ++note) {
            if (bySection[i].test(note)) result[i] = note;
        }
    }
    return result;
}

}  // namespace

KeptNotes carriedNotes(const Document& doc, const Track& track) {
    return detail::currentKeepNoteRecord(doc, track) ? carriedNotes(doc, track, chordTimeline(doc)) : KeptNotes{};
}

bool keepNoteFillWrites(const Document& doc, const Track& track, const ChordTimeline& timeline) {
    const auto empty = emptyChordIds(track, timeline);
    if (empty.empty()) return false;
    const auto kept = detail::currentKeepNoteRecord(doc, track) ? carriedNotes(doc, track, timeline) : KeptNotes{};
    const auto sectionNotes = detail::keptNotesByEvent(doc, kept);
    return std::any_of(empty.begin(), empty.end(), [&](int id) {
        const auto index = static_cast<std::size_t>(timeline.indexOf(id));
        return !grindsAgainst(sectionNotes[index], doc.events[index].chord);
    });
}

bool detail::addsExactlyOne(const HintNoteSet& before, const HintNoteSet& after) {
    return (after & ~before).count() == 1;
}

namespace {

/// Compute the active pitches overlapping each chord once, including notes held across a boundary.
std::vector<NoteSet> overlappingNotes(const Document& doc) {
    const auto timeline = chordTimeline(doc);
    std::vector<NoteSet> sounding(doc.events.size());
    for (const auto& track : doc.tracks) {
        for (const auto& note : track.notes) {
            if (!noteActive(timeline, note)) continue;
            const auto end = noteStart(timeline, note) + note.lengthTicks;
            const auto anchor = static_cast<std::size_t>(timeline.indexOf(note.anchorEventId));
            // An active note starts inside its anchor. Later chords overlap only up to the exclusive end.
            for (std::size_t i = anchor; i < sounding.size() && timeline.boundaries[i] < end; ++i) {
                sounding[i].set(pitchClassOf(note.pitch));
            }
        }
    }
    return sounding;
}

struct SectionNotes {
    NoteSet common;
    NoteSet all;
    NoteSet missingOnce;
    PitchClass choice;
};

SectionNotes sectionNotes(const Document& doc, const SectionRange& range) {
    const auto chords = sectionChords(doc, range);
    SectionNotes notes{};
    notes.choice = keptNote(chords, doc.projectKey).value();
    notes.common.set();
    for (const auto& chord : chords) {
        const auto tones = noteSet(chord);
        // Keep earlier single omissions still present, plus the first omissions at this chord.
        notes.missingOnce = (notes.missingOnce & tones) | (notes.common & ~tones);
        notes.common &= tones;
        notes.all |= tones;
    }
    return notes;
}

bool repeatsNeighbour(const Document& doc, const SectionRange& range, std::size_t target, const NoteSet& row,
                      const detail::HintGuards& guards) {
    const auto matches = [&](std::size_t i) { return row == noteSet(doc.events[i].chord); };
    const auto last = doc.events.size() - 1;
    const auto sectionLast = range.first + range.count - 1;
    if (guards.stripNeighbours && ((target > 0 && matches(target - 1)) || (target < last && matches(target + 1)))) {
        return true;
    }
    if (guards.stripWrap && ((target == 0 && matches(last)) || (target == last && matches(0)))) return true;
    return guards.sectionEnds && ((target == range.first && matches(sectionLast)) ||
                                  (target == sectionLast && matches(range.first)));
}

std::vector<detail::SwapCandidate> candidatesForSection(const Document& doc, const SectionRange& range,
                                                        const SectionNotes& notes, const std::vector<NoteSet>& sounding,
                                                        const detail::HintGuards& guards) {
    if (guards.threeChords && range.count < 3) return {};
    if (guards.noCommonNote && notes.common.any()) return {};
    const auto eligible = guards.missingFromExactlyOne ? notes.missingOnce : ~notes.common;
    if (eligible.none()) return {};

    const auto& key = doc.projectKey;
    std::vector<detail::SwapCandidate> candidates;
    for (std::size_t i = range.first; i < range.first + range.count; ++i) {
        const Chord& target = doc.events[i].chord;
        const auto before = noteSet(target);
        if ((eligible & ~before).none() || (guards.targetInKey && !fullyInKey(target, key))) continue;
        const auto rows = guards.rowCap ? detail::sameRootRows(target, key)
                                        : detail::sameRootRows(target, key, std::numeric_limits<std::size_t>::max());
        for (std::size_t row = 0; row < rows.size(); ++row) {
            const auto& to = rows[row];
            if (guards.rowInKey && !fullyInKey(to, key)) continue;
            const auto after = noteSet(to);
            const auto dropped = before & ~after;
            const auto added = after & ~before;
            if ((added & eligible).none()) continue;
            if (guards.dropsAtMostOne && dropped.count() > 1) continue;
            if (guards.addsExactlyOne && !detail::addsExactlyOne(before, after)) continue;
            if (repeatsNeighbour(doc, range, i, after, guards)) continue;
            if (guards.droppedNote && (sounding[i] & dropped).any()) continue;
            for (PitchClass pc = 0; pc < 12; ++pc) {
                if (!added.test(pc) || !eligible.test(pc)) continue;
                if (guards.semitone && (sounding[i].test((pc + 1) % 12) || sounding[i].test((pc + 11) % 12))) continue;
                candidates.push_back({i, to, pc, dropped, added, pc != notes.choice, row});
            }
        }
    }
    std::sort(candidates.begin(), candidates.end(), [](const auto& a, const auto& b) {
        return a.order() < b.order();
    });
    return candidates;
}

KeepHint::Note hintNote(PitchClass pc, const Chord& first, const Key& key) {
    const auto spelling = inScale(pc, key.tonicPc(), key.mode) ? spell(pc, key) : chordToneSpelling(first, pc, key);
    return {pc, spelling.text(), detail::spokenNote(spelling)};
}

std::optional<KeepHint> sectionHint(const Document& doc, const SectionRange& range, const std::vector<NoteSet>& sounding) {
    if (range.count < 2) return std::nullopt;
    const auto notes = sectionNotes(doc, range);
    if (notes.all == notes.common) return std::nullopt;
    const auto& key = doc.projectKey;
    const auto& first = doc.events[range.first].chord;
    if (notes.common.any()) {
        const auto note = hintNote(notes.choice, first, key);
        return KeepHint{KeepHint::Kind::Shared, note, "Every chord has " + note.name + ".", std::nullopt};
    }

    const auto candidates = candidatesForSection(doc, range, notes, sounding, {});
    if (candidates.empty()) return std::nullopt;
    const auto& winner = candidates.front();
    const auto& target = doc.events[winner.target];
    const auto note = hintNote(winner.note, first, key);
    const auto text = "Change " + chordSymbol(target.chord, key) + " to " + chordSymbol(winner.to, key) +
                      " to keep " + note.name + " in every chord.";
    return KeepHint{KeepHint::Kind::Swap, note, text,
                    KeepHint::Swap{target.id, target.chord, winner.to, "Keeps " + note.name + " in every chord."}};
}

}  // namespace

std::vector<detail::SwapCandidate> detail::swapCandidates(const Document& doc, const SectionRange& range,
                                                          const HintGuards& guards) {
    if (range.count == 0) return {};
    return candidatesForSection(doc, range, sectionNotes(doc, range), overlappingNotes(doc), guards);
}

std::vector<std::optional<KeepHint>> keepHints(const Document& doc) {
    const auto sounding = overlappingNotes(doc);
    std::vector<std::optional<KeepHint>> hints;
    for (const auto& range : sectionRanges(doc)) hints.push_back(sectionHint(doc, range, sounding));
    return hints;
}

}  // namespace chordlab
