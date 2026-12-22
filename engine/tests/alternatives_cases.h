#pragma once

#include "chordlab/chord_alternatives.h"
#include "chordlab/json_api.h"  // keyName
#include "chordlab/symbol.h"

#include <algorithm>

#include <array>
#include <cstdlib>
#include <locale>
#include <map>
#include <set>
#include <sstream>
#include <utility>

namespace chordlab::alternatives_cases {

inline constexpr Key cMajor{{'C', 0}, Mode::Ionian};
inline constexpr Key aMinor{{'A', 0}, Mode::Aeolian};
inline constexpr Key fFlatLocrian{{'F', -1}, Mode::Locrian};

struct ExpectedChord {
    PitchClass root;
    std::string_view type;
    bool outside = false;
};

struct WorkedCase {
    std::string_view id;
    ExpectedChord selected;
    Key key;
    std::vector<ExpectedChord> sameRoot;
    std::vector<ExpectedChord> oneNote;
    std::vector<ExpectedChord> bolder;
};

// Transcribed from design-critique-round-2.md §1. Numbers are pitch classes, with C = 0.
inline const std::array<WorkedCase, 28>& workedCases() {
    static const std::array<WorkedCase, 28> cases{{
        {"g-in-c", {7, "maj"}, cMajor,
         {{7, "min", true}, {7, "sus4"}, {7, "sus2"}}, {{4, "min"}, {11, "min", true}},
         {{3, "maj", true}, {11, "maj", true}}},
        {"c-in-c", {0, "maj"}, cMajor,
         {{0, "min", true}, {0, "maj7"}, {0, "sus4"}}, {{4, "min"}, {9, "min"}},
         {{8, "maj", true}, {4, "maj", true}}},
        {"am-in-c", {9, "min"}, cMajor,
         {{9, "maj", true}, {9, "m7"}, {9, "sus4"}}, {{5, "maj"}, {0, "maj"}},
         {{5, "min", true}, {1, "min", true}}},
        {"dm-in-c", {2, "min"}, cMajor,
         {{2, "maj", true}, {2, "m7"}, {2, "sus4"}}, {{5, "maj"}, {10, "maj", true}},
         {{10, "min", true}, {6, "min", true}}},
        {"f-in-c", {5, "maj"}, cMajor,
         {{5, "min", true}, {5, "maj7"}, {5, "sus2"}}, {{9, "min"}, {2, "min"}},
         {{1, "maj", true}, {9, "maj", true}}},
        {"em-in-c", {4, "min"}, cMajor,
         {{4, "maj", true}, {4, "m7"}, {4, "sus4"}}, {{0, "maj"}, {7, "maj"}},
         {{0, "min", true}, {8, "min", true}}},
        {"bdim-in-c", {11, "dim"}, cMajor,
         {{11, "m7b5"}, {11, "min", true}, {11, "dim7", true}}, {{2, "min"}, {7, "maj"}, {10, "maj", true}}, {}},
        {"g7-in-c", {7, "7"}, cMajor,
         {{7, "m7", true}, {7, "7sus4"}, {7, "maj"}}, {{4, "m7"}, {2, "m6"}},
         {{1, "7", true}, {3, "7", true}, {11, "7", true}}},
        {"cmaj7-in-c", {0, "maj7"}, cMajor,
         {{0, "7", true}, {0, "maj"}, {0, "mMaj7", true}}, {{9, "m7"}, {4, "m7"}},
         {{8, "maj7", true}, {4, "maj7", true}}},
        {"am7-in-c", {9, "m7"}, cMajor,
         {{9, "7sus4"}, {9, "min"}, {9, "7", true}}, {{0, "maj7"}, {5, "maj7"}, {2, "7sus4"}},
         {{5, "m7", true}, {1, "m7", true}}},
        {"dm7-in-c", {2, "m7"}, cMajor,
         {{2, "7sus4"}, {2, "min"}, {2, "7", true}}, {{5, "maj7"}, {7, "7sus4"}, {10, "maj7", true}},
         {{10, "m7", true}, {6, "m7", true}}},
        {"em7-in-c", {4, "m7"}, cMajor,
         {{4, "7sus4"}, {4, "min"}, {4, "7", true}}, {{7, "7"}, {0, "maj7"}, {9, "7sus4"}},
         {{0, "m7", true}, {8, "m7", true}}},
        {"fmaj7-in-c", {5, "maj7"}, cMajor,
         {{5, "7", true}, {5, "maj"}, {5, "mMaj7", true}}, {{2, "m7"}, {9, "m7"}},
         {{1, "maj7", true}, {9, "maj7", true}}},
        {"bm7b5-in-c", {11, "m7b5"}, cMajor,
         {{11, "dim"}, {11, "m7", true}, {11, "dim7", true}}, {{2, "m7"}, {7, "7"}, {4, "7sus4"}}, {}},
        {"gsus4-in-c", {7, "sus4"}, cMajor,
         {{7, "maj"}, {7, "sus2"}, {7, "min", true}}, {{0, "maj"}, {0, "min", true}}, {}},
        {"c5-in-c", {0, "5"}, cMajor,
         {{0, "maj"}, {0, "min", true}, {0, "sus4"}}, {{5, "5"}, {7, "5"}}, {}},
        {"cadd9-in-c", {0, "add9"}, cMajor,
         {{0, "maj"}, {0, "maj9"}, {0, "madd9", true}}, {{4, "m7"}, {7, "7sus4"}},
         {{8, "add9", true}, {4, "add9", true}}},
        {"c6-in-c", {0, "6"}, cMajor,
         {{0, "maj"}, {0, "maj7"}, {0, "m6", true}}, {{5, "maj7"}, {2, "7sus4"}, {9, "7sus4"}},
         {{8, "6", true}, {4, "6", true}}},
        {"g9-in-c", {7, "9"}, cMajor,
         {{7, "7"}, {7, "11"}, {7, "m9", true}}, {{4, "m11"}},
         {{1, "7", true}, {3, "9", true}, {11, "9", true}}},
        {"caug-in-c", {0, "aug", true}, cMajor,
         {{0, "maj"}, {0, "augMaj7", true}, {0, "7#5", true}}, {{9, "min"}, {1, "min", true}, {4, "maj", true}}, {}},
        {"e7-in-c", {4, "7", true}, cMajor,
         {{4, "m7"}, {4, "7sus4"}, {4, "maj7", true}}, {{1, "m7", true}, {11, "m6", true}},
         {{10, "7", true}, {0, "7", true}, {8, "7", true}}},
        {"ab-in-c", {8, "maj", true}, cMajor,
         {{8, "min", true}, {8, "sus4", true}, {8, "sus2", true}}, {{0, "min", true}, {5, "min", true}},
         {{4, "maj", true}}},
        {"am-in-a", {9, "min"}, aMinor,
         {{9, "maj", true}, {9, "m7"}, {9, "sus4"}}, {{5, "maj"}, {0, "maj"}},
         {{5, "min", true}, {1, "min", true}}},
        {"dm-in-a", {2, "min"}, aMinor,
         {{2, "maj", true}, {2, "m7"}, {2, "sus4"}}, {{5, "maj"}, {10, "maj", true}},
         {{10, "min", true}, {6, "min", true}}},
        {"e7-in-a", {4, "7", true}, aMinor,
         {{4, "m7"}, {4, "7sus4"}, {4, "maj7", true}}, {{1, "m7", true}, {11, "m6", true}},
         {{10, "7", true}, {0, "7", true}, {8, "7", true}}},
        {"f-in-a", {5, "maj"}, aMinor,
         {{5, "min", true}, {5, "maj7"}, {5, "sus2"}}, {{9, "min"}, {2, "min"}},
         {{1, "maj", true}, {9, "maj", true}}},
        {"g-in-a", {7, "maj"}, aMinor,
         {{7, "min", true}, {7, "sus4"}, {7, "sus2"}}, {{4, "min"}, {11, "min", true}},
         {{3, "maj", true}, {11, "maj", true}}},
        {"bdim-in-a", {11, "dim"}, aMinor,
         {{11, "m7b5"}, {11, "min", true}, {11, "dim7", true}}, {{2, "min"}, {7, "maj"}, {10, "maj", true}}, {}},
    }};
    return cases;
}

struct EdgePair {
    std::string_view start;
    std::string_view candidate;
    std::string_view sentence;
};

// Round 2 §3, with the seven D21 wording changes and the new m7 conditional.
inline constexpr EdgePair edgePairs[] = {
    {"9", "11", "Same root, no third."},
    {"11", "9", "F moves down to E."},
    {"m9", "11", "Same root, no third."},
    {"m11", "11", "Same root, no third."},
    {"11", "m11", "D moves up to Eb."},
    {"m11", "m7", "Leaves out F."},
    {"69", "6", "Leaves out D."},
    {"69", "add9", "Leaves out A."},
    {"69", "maj9", "A moves up to B."},
    {"13", "7", "Leaves out A."},
    {"13", "13sus4", "Same root, no third."},
    {"7b9", "9", "Db moves up to D."},
    {"7#9", "9", "D# moves down to D."},
    {"7b13", "13", "Ab moves up to A."},
    {"dim", "min", "Gb moves up to G."},
    {"aug", "maj", "G# moves down to G."},
    {"sus4", "sus2", "F becomes D."},
    {"sus2", "sus4", "D becomes F."},
    {"5", "sus4", "Adds F."},
    {"5", "sus2", "Adds D."},
    {"5", "maj", "Same root, major."},
    {"5", "min", "Same root, minor."},
    {"6", "maj7", "A moves up to B."},
    {"m6", "m7", "A moves up to Bb."},
    {"7b5", "m7b5", "E moves down to Eb."},
    {"maj13", "m13", "Keeps C, G and A."},
    {"7#11", "9", "F# becomes D."},
    {"m11", "m9", "F becomes D."},
    {"7#5b9", "7", "Keeps C, E and Bb."},
    {"7#5#9", "7", "Keeps C, E and Bb."},
    {"m7", "maj7", "Keeps C and G."},
};

inline std::vector<PitchClass> orderedNotes(const Chord& chord) {
    std::vector<PitchClass> ordered;
    for (const auto pc : pitchClasses(chord)) {
        if (std::find(ordered.begin(), ordered.end(), pc) == ordered.end()) ordered.push_back(pc);
    }
    return ordered;
}

// Independent of the engine's bitset change calculation.
inline AlternativeChange compareNotes(const Chord& selected, const Chord& candidate) {
    const auto before = orderedNotes(selected);
    const auto after = orderedNotes(candidate);
    AlternativeChange change;
    for (const auto pc : before) {
        auto& destination = std::find(after.begin(), after.end(), pc) == after.end() ? change.lost : change.kept;
        destination.push_back(pc);
    }
    for (const auto pc : after) {
        if (std::find(before.begin(), before.end(), pc) == before.end()) change.gained.push_back(pc);
    }
    return change;
}

inline int signedMove(PitchClass from, PitchClass to) {
    int distance = to - from;
    if (distance < -6) distance += 12;
    if (distance > 6) distance -= 12;
    return distance;
}

inline int firstSameRootRule(const Chord& start, const Chord& candidate, const AlternativeChange& change) {
    const auto before = orderedNotes(start);
    const auto after = orderedNotes(candidate);
    const auto majorThird = (start.root + 4) % 12;
    const auto minorThird = (start.root + 3) % 12;
    const auto fifth = (start.root + 7) % 12;
    const auto contains = [](const auto& pitches, PitchClass pc) {
        return std::find(pitches.begin(), pitches.end(), pc) != pitches.end();
    };
    const bool oneIn = change.gained.size() == 1;
    const bool oneOut = change.lost.size() == 1;
    const bool gainedThird = oneIn && (change.gained[0] == majorThird || change.gained[0] == minorThird);
    const bool lostThird = oneOut && (change.lost[0] == majorThird || change.lost[0] == minorThird);
    if (contains(before, fifth) && contains(after, fifth) && gainedThird &&
        (lostThird || (before.size() == 2 && change.lost.empty()))) return 1;
    if (lostThird && oneIn && !contains(after, majorThird) && !contains(after, minorThird) &&
        (change.gained[0] == (start.root + 2) % 12 || change.gained[0] == (start.root + 5) % 12)) return 2;
    if (change.lost.empty() && oneIn) return 3;
    if (oneOut && change.gained.empty()) return 4;
    if (oneOut && oneIn) return std::abs(signedMove(change.lost[0], change.gained[0])) <= 2 ? 5 : 6;
    return 7;
}

inline bool startsWith(std::string_view text, std::string_view prefix) {
    return text.substr(0, prefix.size()) == prefix;
}

// Classify the emitted text without consulting the engine's rule selector.
inline int emittedSameRootRule(std::string_view text) {
    if (text == "Same root, minor." || text == "Same root, major.") return 1;
    if (text == "Same root, no third.") return 2;
    if (startsWith(text, "Adds ")) return 3;
    if (startsWith(text, "Leaves out ")) return 4;
    if (text.find(" moves ") != std::string_view::npos) return 5;
    if (text.find(" becomes ") != std::string_view::npos) return 6;
    if (startsWith(text, "Keeps ")) return 7;
    return 0;
}

inline std::string expectedNote(const Chord& owner, PitchClass pc, const Key& key, bool spoken) {
    const auto spelling = inScale(pc, key.tonicPc(), key.mode) ? spell(pc, key) : chordToneSpelling(owner, pc, key);
    if (!spoken) return spelling.text();
    constexpr std::array suffix{" double flat", " flat", "", " sharp", " double sharp"};
    return spelling.letter + std::string(suffix.at(spelling.alter + 2));
}

// Parse the sentence into literals and note slots and check each slot against the actual notes.
inline bool validSentence(const Chord& start, const AlternativeRow& row, const Key& key, bool spoken = false) {
    std::string_view remaining = spoken ? row.spoken : row.sentence;
    if (row.group == AlternativeGroup::Start) {
        return remaining == (spoken ? "Where you started." : chordSymbol(start, key) + ", where you started.");
    }
    const auto change = compareNotes(start, row.chord);
    auto consume = [&](std::string_view prefix) {
        if (!startsWith(remaining, prefix)) return false;
        remaining.remove_prefix(prefix.size());
        return true;
    };
    auto note = [&](const Chord& owner, PitchClass pc) { return consume(expectedNote(owner, pc, key, spoken)); };
    auto kept = [&] {
        if (change.kept.empty() || !consume("Keeps ")) return false;
        for (std::size_t i = 0; i < change.kept.size(); ++i) {
            if (i > 0 && !consume(i + 1 == change.kept.size() ? " and " : ", ")) return false;
            if (!note(start, change.kept[i])) return false;
        }
        return consume(".");
    };
    auto changed = [&](bool directional) {
        if (change.lost.size() != 1 || change.gained.size() != 1) return false;
        const int distance = signedMove(change.lost[0], change.gained[0]);
        if (directional != (distance != 0 && std::abs(distance) <= 2)) return false;
        const auto verb = directional ? (distance > 0 ? " moves up to " : " moves down to ") : " becomes ";
        return note(start, change.lost[0]) && consume(verb) && note(row.chord, change.gained[0]) && consume(".");
    };
    if (row.group == AlternativeGroup::Bolder) return kept() && remaining.empty();
    if (row.group == AlternativeGroup::OneNoteDifferent) {
        return kept() && consume(" ") && changed(true) && remaining.empty();
    }
    switch (firstSameRootRule(start, row.chord, change)) {
        case 1:
            return remaining == (change.gained[0] == (start.root + 3) % 12 ? "Same root, minor." : "Same root, major.");
        case 2: return remaining == "Same root, no third.";
        case 3: return consume("Adds ") && note(row.chord, change.gained[0]) && remaining == ".";
        case 4: return consume("Leaves out ") && note(start, change.lost[0]) && remaining == ".";
        case 5: return changed(true) && remaining.empty();
        case 6: return changed(false) && remaining.empty();
        case 7: return kept() && remaining.empty();
    }
    return false;
}

struct SweepCounts {
    std::size_t selections = 0;
    std::size_t alternatives = 0;
    std::array<std::size_t, 3> groups{};
    std::array<std::size_t, 7> sameRootRules{};
    std::size_t minimum = 0;
    std::size_t maximum = 0;
    std::size_t empty = 0;
    std::size_t allOutside = 0;
    std::size_t duplicateSets = 0;
    std::size_t overCapGroups = 0;
    std::size_t failedSentences = 0;
    std::size_t repeatedT4Roots = 0;
    std::map<std::size_t, std::size_t> listSizes;
    std::set<std::pair<std::string_view, std::string_view>> sameRootPairs;
};

inline void writeRow(std::ostream& out, const AlternativeRow& row, const Key& key) {
    constexpr std::array groups{"Start", "Same root", "One note different", "Bolder"};
    out << groups.at(static_cast<std::size_t>(row.group)) << " | " << chordSymbol(row.chord, key)
        << " {" << row.chord.root << ':' << row.chord.type->id << "} | " << row.sentence
        << " | " << (row.outsideKey ? "true" : "false") << " | " << romanNumeral(row.chord, key) << '\n';
}

inline std::string formatCase(std::string_view id, const Key& key, const std::vector<AlternativeRow>& rows) {
    std::ostringstream out;
    out.imbue(std::locale::classic());
    const auto count = std::count_if(rows.begin(), rows.end(), [](const AlternativeRow& row) {
        return row.group != AlternativeGroup::Start;
    });
    out << "# " << id << " | " << keyName(key) << " | " << count << " alternatives\n";
    for (const auto& row : rows) writeRow(out, row, key);
    return out.str();
}

inline void countSelection(SweepCounts& counts, const Chord& start, const Key& key,
                           const std::vector<AlternativeRow>& rows) {
    std::array<std::size_t, 3> groupCounts{};
    std::set<std::vector<PitchClass>> used;
    std::set<PitchClass> oneNoteRoots;
    const bool distinctRoots = orderedNotes(start).size() >= 4;
    std::size_t alternatives = 0;
    bool allOutside = true;
    for (const auto& row : rows) {
        auto pitches = orderedNotes(row.chord);
        std::sort(pitches.begin(), pitches.end());
        if (!used.insert(std::move(pitches)).second) ++counts.duplicateSets;
        if (!validSentence(start, row, key) || !validSentence(start, row, key, true)) ++counts.failedSentences;

        if (row.group == AlternativeGroup::Start) continue;
        ++alternatives;
        ++groupCounts.at(static_cast<std::size_t>(row.group) - 1);
        allOutside = allOutside && row.outsideKey;
        if (row.group == AlternativeGroup::SameRoot) {
            counts.sameRootPairs.emplace(start.type->id, row.chord.type->id);
            const int rule = emittedSameRootRule(row.sentence);
            if (rule != 0) ++counts.sameRootRules.at(rule - 1);
        }
        if (row.group == AlternativeGroup::OneNoteDifferent && distinctRoots &&
            !oneNoteRoots.insert(row.chord.root).second) ++counts.repeatedT4Roots;
    }

    for (std::size_t group = 0; group < groupCounts.size(); ++group) {
        counts.groups[group] += groupCounts[group];
        if (groupCounts[group] > 3) ++counts.overCapGroups;
    }
    counts.minimum = counts.selections == 0 ? alternatives : std::min(counts.minimum, alternatives);
    counts.maximum = std::max(counts.maximum, alternatives);
    ++counts.selections;
    counts.alternatives += alternatives;
    ++counts.listSizes[alternatives];
    if (alternatives == 0) ++counts.empty;
    else if (allOutside) ++counts.allOutside;
}

}  // namespace chordlab::alternatives_cases
