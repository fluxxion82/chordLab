#include "alternatives_cases.h"

#include "chordlab/chord_alternatives_detail.h"

#include <iostream>

using namespace chordlab;

namespace {

namespace cases = chordlab::alternatives_cases;

Chord chord(PitchClass root, std::string_view type) {
    return {root, &chordType(type)};
}

void writePair(const Chord& start, const Chord& candidate, const Key& key, AlternativeGroup group,
               const detail::AlternativeSentence& sentence) {
    std::cout << chordSymbol(start, key) << " {" << start.root << ':' << start.type->id << "} -> ";
    cases::writeRow(std::cout, {candidate, group, {}, sentence.text, sentence.spoken, !fullyInKey(candidate, key)}, key);
    std::cout << "Spoken | " << sentence.spoken << '\n';
}

void writeSweep(const cases::SweepCounts& counts, std::size_t workedTotal) {
    std::cout << "\n# Sweep | C Ionian and A Aeolian\n"
              << "Selections | " << counts.selections << '\n'
              << "Alternatives | " << counts.alternatives << '\n'
              << "Same root | " << counts.groups[0] << '\n'
              << "One note different | " << counts.groups[1] << '\n'
              << "Bolder | " << counts.groups[2] << '\n';
    for (std::size_t i = 0; i < counts.sameRootRules.size(); ++i) {
        std::cout << "T3 rule " << i + 1 << " | " << counts.sameRootRules[i] << '\n';
    }
    std::cout << "Minimum alternatives | " << counts.minimum << '\n'
              << "Maximum alternatives | " << counts.maximum << '\n'
              << "Empty lists | " << counts.empty << '\n'
              << "All-outside lists | " << counts.allOutside << '\n'
              << "Alternatives in the 28 worked lists | " << workedTotal << '\n';
    for (const auto& [size, lists] : counts.listSizes) {
        std::cout << "Lists of size " << size << " | " << lists << '\n';
    }
    std::cout << "Distinct T3 type pairs | " << counts.sameRootPairs.size() << '\n'
              << "Duplicate sets | " << counts.duplicateSets << '\n'
              << "Over-cap groups | " << counts.overCapGroups << '\n'
              << "Failed sentences | " << counts.failedSentences << '\n'
              << "Repeated T4 roots for n >= 4 | " << counts.repeatedT4Roots << '\n';
}

}  // namespace

int main() {
    const auto& key = cases::cMajor;
    std::cout << "# Worked lists | group | symbol {root:type} | sentence | outsideKey | roman\n\n";
    std::size_t workedTotal = 0;
    for (const auto& item : cases::workedCases()) {
        const auto rows = chordAlternatives(chord(item.selected.root, item.selected.type), item.key);
        std::cout << cases::formatCase(item.id, item.key, rows) << '\n';
        workedTotal += rows.size() - 1;
    }

    std::cout << "# Same root edge pairs on C | C Ionian\n";
    for (const auto& pair : cases::edgePairs) {
        const auto start = chord(0, pair.start);
        const auto candidate = chord(0, pair.candidate);
        writePair(start, candidate, key, AlternativeGroup::SameRoot, detail::sameRootSentence(start, candidate, key));
    }

    std::cout << "\n# Extra lists | C Ionian\n\n";
    const std::pair<std::string_view, Chord> extras[] = {
        {"g6-in-c", chord(7, "6")}, {"gadd9-in-c", chord(7, "add9")}, {"cm7-in-c", chord(0, "m7")},
        {"db7b9-in-c", chord(1, "7b9")}, {"dbsus4-in-c", chord(1, "sus4")}, {"c7sharp11-in-c", chord(0, "7#11")},
        {"c7b5-in-c", chord(0, "7b5")},
    };
    for (const auto& [id, start] : extras) {
        std::cout << cases::formatCase(id, key, chordAlternatives(start, key)) << '\n';
    }
    std::cout << "E7 in C Ionian is in the worked lists above.\n\n";

    std::cout << "# Long captions\n";
    const auto db11 = chord(1, "11");
    const auto ebm11 = chord(3, "m11");
    std::cout << "# C Ionian\n";
    writePair(db11, ebm11, key, AlternativeGroup::OneNoteDifferent, detail::oneNoteSentence(db11, ebm11, key));
    const auto c11 = chord(0, "11");
    const auto dm11 = chord(2, "m11");
    std::cout << "# Fb Locrian\n";
    writePair(c11, dm11, cases::fFlatLocrian, AlternativeGroup::OneNoteDifferent,
              detail::oneNoteSentence(c11, dm11, cases::fFlatLocrian));

    cases::SweepCounts counts;
    for (const auto& sweepKey : {cases::cMajor, cases::aMinor}) {
        for (const auto& type : allChordTypes()) {
            for (PitchClass root = 0; root < 12; ++root) {
                const Chord start{root, &type};
                cases::countSelection(counts, start, sweepKey, chordAlternatives(start, sweepKey));
            }
        }
    }
    writeSweep(counts, workedTotal);
}
