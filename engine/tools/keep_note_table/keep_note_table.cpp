#include "keep_note_cases.h"

#include "chordlab/symbol.h"

#include <algorithm>
#include <array>
#include <iostream>
#include <map>
#include <sstream>

namespace {

using namespace chordlab;
using namespace chordlab::keep_note_cases;
using detail::HintNoteSet;
using detail::SwapCandidate;

HintNoteSet tones(const Chord& chord) {
    HintNoteSet result;
    for (auto pc : pitchClasses(chord)) result.set(pc);
    return result;
}

std::string names(const HintNoteSet& pitches, const Key& key) {
    std::string result;
    for (int pc = 0; pc < 12; ++pc) {
        if (!pitches.test(pc)) continue;
        if (!result.empty()) result += " ";
        result += spell(pc, key).text();
    }
    return result;
}

std::string symbols(const Document& doc) {
    std::string result;
    for (const auto& event : doc.events) {
        if (!result.empty()) result += " ";
        result += chordSymbol(event.chord, doc.projectKey);
    }
    return result;
}

template <typename Pitches>
std::string midi(const Pitches& pitches) {
    std::string result;
    for (int pitch : pitches) {
        if (!result.empty()) result += " ";
        result += pitch < 0 ? "-" : std::to_string(pitch);
    }
    return result;
}

std::string heldLine(const Document& doc, const std::vector<GeneratedNote>& notes) {
    const auto timeline = chordTimeline(doc);
    std::vector<int> pitches(doc.events.size(), -1);
    for (const auto& note : notes) {
        pitches.at(timeline.indexOf(note.anchorEventId)) = note.pitch;
    }
    return midi(pitches);
}

std::string bass(const Document& doc) {
    return heldLine(doc, generateBass(doc, BassPattern::KeepANote, {}));
}

std::string lead(const Document& doc) {
    return heldLine(doc, generateLead(doc, LeadPattern::KeepANote, {}));
}

std::string decidingValue(const SwapCandidate& winner, const SwapCandidate& other) {
    if (winner.dropped.count() != other.dropped.count()) return "fewest dropped";
    if (winner.prefersAnotherNote != other.prefersAnotherNote) return "K2 preference";
    if (winner.row != other.row) return "Same root order";
    return "earlier chord";
}

std::string describe(const Document& doc, const SwapCandidate& swap) {
    const auto& key = doc.projectKey;
    return std::to_string(swap.target + 1) + ". " + chordSymbol(doc.events[swap.target].chord, key) +
           " → " + chordSymbol(swap.to, key) + " for " + spell(swap.note, key).text();
}

struct Sweep {
    std::array<int, 3> coverage{};
    std::array<int, 3> steps{};
    int shared = 0;
    int swap = 0;
    int none = 0;
    int closed = 0;
    std::size_t qualifying = 0;
    std::map<std::size_t, int> byCount;
    std::ostringstream losers;
    std::ostringstream intersections;

    void recordSwaps(const Preset& preset, const Document& doc, const std::vector<SwapCandidate>& candidates) {
        qualifying += candidates.size();
        ++byCount[candidates.size()];
        const auto& key = doc.projectKey;
        for (std::size_t i = 0; i < candidates.size(); ++i) {
            const auto& candidate = candidates[i];
            if (i > 0) {
                const auto& winner = candidates.front();
                losers << preset.name << " | " << i + 1 << " | " << candidate.target + 1 << " | "
                       << chordSymbol(doc.events[candidate.target].chord, key) << " | "
                       << chordSymbol(candidate.to, key) << " | " << spell(candidate.note, key).text() << " | "
                       << names(candidate.dropped, key) << " | " << names(candidate.added, key) << " | "
                       << candidate.row + 1 << " | " << decidingValue(winner, candidate) << " | "
                       << spell(winner.note, key).text() << " | " << decidingValue(candidates[i - 1], candidate) << '\n';
            }
            HintNoteSet common;
            common.set();
            for (std::size_t j = 0; j < doc.events.size(); ++j) {
                common &= tones(j == candidate.target ? candidate.to : doc.events[j].chord);
            }
            intersections << preset.name << " | " << i + 1 << " | " << describe(doc, candidate) << " | "
                          << names(common, key) << '\n';
        }
    }

    void printPreset(const Preset& preset) {
        const auto doc = presetDocument(preset);
        const auto& key = doc.projectKey;
        std::vector<Chord> chords;
        for (const auto& event : doc.events) chords.push_back(event.chord);
        const auto note = keptNote(chords, key).value();
        std::size_t missing = 0;
        bool same = true;
        const auto first = tones(chords.front());
        for (const auto& chord : chords) {
            const auto set = tones(chord);
            if (set != first) same = false;
            if (!set.test(note)) ++missing;
        }
        ++coverage[std::min(missing, std::size_t{2})];
        const int step = same ? 1 : (missing == 0 ? 2 : 3);
        ++steps[step - 1];

        const auto candidates = detail::swapCandidates(doc, sectionRanges(doc).front());
        recordSwaps(preset, doc, candidates);
        const auto hint = keepHints(doc).at(0);
        std::array<std::string, 17> cells{preset.name, key == aMinor ? "Am" : "C", symbols(doc),
                                         spell(note, key).text(), std::to_string(step), bass(doc), lead(doc)};
        if (!hint) {
            ++none;
            cells[7] = "none";
        } else if (hint->kind == KeepHint::Kind::Shared) {
            ++shared;
            cells[7] = "shared";
        } else {
            ++swap;
            cells[7] = "swap";
            const auto& change = hint->swap.value();
            cells[9] = std::to_string(chordTimeline(doc).indexOf(change.eventId) + 1);
            cells[10] = chordSymbol(change.from, key);
            cells[11] = chordSymbol(change.to, key);
            cells[12] = hint->note.name;
            cells[13] = names(tones(change.from) & ~tones(change.to), key);
            cells[14] = names(tones(change.to) & ~tones(change.from), key);
            const bool rest = grindsAgainst(note, change.from);
            cells[15] = rest ? "yes" : "no";
            if (rest) ++closed;
        }
        if (hint) cells[8] = hint->text;
        cells[16] = std::to_string(candidates.size());
        for (const auto& cell : cells) {
            std::cout << "| ";
            if (!cell.empty()) std::cout << cell << ' ';
        }
        std::cout << "|\n";
    }

    void printSummary() {
        std::cout << "\n## Totals\n\n"
                  << "Presets | " << allPresets().size() << '\n'
                  << "K2 coverage | " << coverage[0] << " / " << coverage[1] << " / " << coverage[2] << '\n'
                  << "K2 steps | " << steps[0] << " / " << steps[1] << " / " << steps[2] << '\n'
                  << "Hint kinds | " << shared << " / " << swap << " / " << none << '\n'
                  << "Qualifying swaps | " << qualifying << '\n'
                  << "Winning swaps closing a rest | " << closed << '\n'
                  << "Presets with one, two, three candidates | " << byCount[1] << " / " << byCount[2] << " / "
                  << byCount[3] << '\n'
                  << "\n## Losing candidates in order\n\n"
                  << "Preset | Rank | Target | From | To | Kept | Dropped | Added | Same root row | "
                     "Deciding value against winner | Winner keeps | Deciding value against previous rank\n"
                  << losers.str()
                  << "\n## Common notes after each swap\n\nPreset | Rank | Swap | Common notes\n"
                  << intersections.str();
    }
};

void printWorkedCases() {
    std::cout << "\n## K8\n\nExample | Expected bass | Actual bass | Expected lead | Actual lead\n";
    for (const auto& example : examples()) {
        const auto doc = progression(example.chords, example.key);
        std::cout << example.name << " | " << midi(example.bass) << " | " << bass(doc) << " | "
                  << midi(example.lead) << " | " << lead(doc) << '\n';
    }
    std::cout << "\n## Guards\n\nGuard | Chords | Section | Candidates with guards | Hint | First with guard off\n";
    for (const auto& entry : guardCases()) {
        const auto doc = guardDocument(entry);
        const auto range = sectionRanges(doc).at(entry.section);
        const auto hint = keepHints(doc).at(entry.section);
        detail::HintGuards guards;
        guards.*entry.guard = false;
        const auto relaxed = detail::swapCandidates(doc, range, guards);
        std::cout << entry.name << " | " << symbols(doc) << " | " << entry.section + 1 << " | "
                  << detail::swapCandidates(doc, range).size() << " | " << (hint ? hint->text : "none") << " | "
                  << (relaxed.empty() ? "none" : describe(doc, relaxed.front())) << '\n';
    }
    std::cout << "\n## Ordering\n\nCase | Chords | Winner | Runner-up | Deciding value\n";
    for (const auto& entry : orderingCases()) {
        const auto doc = progression(entry.chords);
        const auto candidates = detail::swapCandidates(doc, sectionRanges(doc).front());
        std::cout << entry.name << " | " << symbols(doc) << " | " << describe(doc, candidates.at(0)) << " | "
                  << describe(doc, candidates.at(1)) << " | " << decidingValue(candidates.at(0), candidates.at(1)) << '\n';
    }
}

}  // namespace

int main() {
    std::cout << "| Preset name | Key | Chords | K2 note | K2 step | Bass take-1 MIDI | Lead take-1 MIDI | Hint kind "
                 "| Hint sentence | Target | From | To | Note kept | Dropped | Added | Closes a rest | Qualifying swaps |\n"
                 "|---|---|---|---|---:|---|---|---|---|---:|---|---|---|---|---|---|---:|\n";
    Sweep sweep;
    for (const auto& preset : chordlab::allPresets()) sweep.printPreset(preset);
    sweep.printSummary();
    printWorkedCases();
}
