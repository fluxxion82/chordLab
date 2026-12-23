#pragma once

#include "chordlab/document.h"
#include "chordlab/keep_note_detail.h"
#include "chordlab/presets.h"

#include <array>
#include <vector>

namespace chordlab::keep_note_cases {

inline constexpr Key cMajor{{'C', 0}, Mode::Ionian};
inline constexpr Key aMinor{{'A', 0}, Mode::Aeolian};

inline Chord chord(PitchClass root, const char* type = "maj") {
    return {root, &chordType(type)};
}

inline Document progression(const std::vector<Chord>& chords, Key key = cMajor, Meter meter = {4, 4}) {
    Document doc;
    doc.projectKey = doc.browsedKey = key;
    doc.meter = meter;
    for (const Chord& value : chords) {
        doc.events.push_back({static_cast<int>(doc.events.size()) + 1, value, doc.newChordLength(), 100});
    }
    return doc;
}

inline Document presetDocument(const Preset& preset) {
    Document doc;
    doc.projectKey = doc.browsedKey = preset.tonality == Tonality::Minor ? aMinor : cMajor;
    for (const auto& [value, length] : resolvePreset(preset, doc.projectKey, doc.meter)) {
        doc.events.push_back({static_cast<int>(doc.events.size()) + 1, value, length, 100});
    }
    doc.sections = {{1, "Section", 0, 0}};
    return doc;
}

inline std::vector<Chord> axis() {
    return {chord(0), chord(7), chord(9, "min"), chord(5)};
}

inline std::vector<Chord> filterHouse() {
    return {chord(5, "maj7"), chord(4, "m7"), chord(9, "m7"), chord(0, "maj7")};
}

struct Example {
    const char* name;
    std::vector<Chord> chords;
    Key key;
    std::array<int, 4> bass;
    std::array<int, 4> lead;
};

inline std::array<Example, 5> examples() {
    return {{
        {"Axis", axis(), cMajor, {36, -1, 36, 36}, {84, -1, 84, 84}},
        {"Filter house", filterHouse(), cMajor, {28, 28, 28, 28}, {76, 76, 76, 76}},
        {"Dark mediants", {chord(9, "min"), chord(0, "min"), chord(9, "min"), chord(5, "min")},
         aMinor, {36, 36, 36, 36}, {84, 84, 84, 84}},
        {"Warehouse", {chord(9, "5"), chord(10, "5"), chord(9, "5"), chord(7, "5")},
         aMinor, {33, -1, 33, 33}, {81, -1, 81, 81}},
        {"Axis with Gsus4", {chord(0), chord(7, "sus4"), chord(9, "min"), chord(5)},
         cMajor, {36, 36, 36, 36}, {84, 84, 84, 84}},
    }};
}

struct ExpectedSwap {
    std::size_t position;
    Chord to;
    PitchClass note;
};

struct GuardCase {
    const char* name;
    bool detail::HintGuards::* guard;
    std::vector<Chord> chords;
    ExpectedSwap winner;
    Key key = cMajor;
    std::vector<int> sectionStarts{0};
    std::size_t section = 0;
    std::optional<TrackNote> note{};
    const char* shared = nullptr;
};

inline std::vector<GuardCase> guardCases() {
    using G = detail::HintGuards;
    return {
        {"three chords", &G::threeChords, {chord(5), chord(7)}, {2, chord(7, "sus4"), 0}},
        {"no common note", &G::noCommonNote, {chord(0), chord(0), chord(7)}, {3, chord(7, "sus4"), 0},
         cMajor, {0}, 0, {}, "Every chord has G."},
        {"missing from exactly one", &G::missingFromExactlyOne,
         {chord(0), chord(2, "min"), chord(5), chord(7)}, {1, chord(0, "maj7"), 11}},
        {"target in key", &G::targetInKey, {chord(0), chord(7), chord(2)}, {3, chord(2, "sus4"), 7}},
        {"row in key", &G::rowInKey, {chord(0), chord(3), chord(11, "7")}, {1, chord(0, "min"), 3}},
        {"row cap", &G::rowCap, {chord(0), chord(2, "5"), chord(2, "5")}, {1, chord(0, "sus2"), 2}},
        {"drops at most one", &G::dropsAtMostOne, {chord(7, "7#5b9"), chord(7, "7b9"), chord(2)},
         {1, chord(7, "7"), 2}, Key{{'C', 0}, Mode::HarmonicMinor}},
        {"strip neighbour before", &G::stripNeighbours,
         {chord(0), chord(7, "sus2"), chord(2, "min"), chord(7)}, {3, chord(2, "sus4"), 7}},
        {"strip neighbour after", &G::stripNeighbours,
         {chord(0), chord(2, "min"), chord(7, "sus2"), chord(7)}, {2, chord(2, "sus4"), 7}},
        {"strip neighbour across section edge", &G::stripNeighbours,
         {chord(7), chord(5, "sus2"), chord(0), chord(5), chord(10)}, {3, chord(0, "sus4"), 5},
         cMajor, {0, 2}, 1},
        {"strip wrap", &G::stripWrap, {chord(0), chord(5), chord(10), chord(5), chord(9, "min"), chord(5, "sus2")},
         {1, chord(0, "sus4"), 5}, cMajor, {0, 4}, 0},
        {"strip wrap from last chord", &G::stripWrap,
         {chord(5, "sus2"), chord(9, "min"), chord(5), chord(10), chord(5), chord(0)},
         {6, chord(0, "sus4"), 5}, cMajor, {0, 2}, 1},
        {"section ends", &G::sectionEnds,
         {chord(9, "min"), chord(0), chord(5), chord(10), chord(5, "sus2"), chord(7)}, {2, chord(0, "sus4"), 5},
         cMajor, {0, 1, 5}, 1},
        {"section ends from last chord", &G::sectionEnds,
         {chord(7), chord(5, "sus2"), chord(10), chord(5), chord(0), chord(9, "min")},
         {5, chord(0, "sus4"), 5}, cMajor, {0, 1, 5}, 1},
        {"section ends with D11", &G::sectionEnds,
         {chord(0), chord(2, "m9"), chord(7, "7#5#9"), chord(0, "69"), chord(0, "69")}, {2, chord(2, "11"), 7},
         cMajor, {0, 1}, 1},
        {"dropped note", &G::droppedNote, {chord(5), chord(7), chord(9, "min"), chord(9, "min")},
         {2, chord(7, "sus2"), 9}, cMajor, {0}, 0, TrackNote{1, 71, 2, 0, 480, 100}},
        {"semitone", &G::semitone, axis(), {2, chord(7, "sus4"), 0}, cMajor, {0}, 0,
         TrackNote{1, 61, 2, 0, 480, 100}},
    };
}

inline Document guardDocument(const GuardCase& entry) {
    auto doc = progression(entry.chords, entry.key);
    doc.progressionLoop = false;
    for (int first : entry.sectionStarts) {
        const int index = static_cast<int>(doc.sections.size());
        doc.sections.push_back({index + 1, "Section", index, first});
    }
    if (entry.note) doc.tracks.push_back({1, "Bass", TrackRole::Bass, false, false, {*entry.note}});
    return doc;
}

struct OrderingCase {
    const char* name;
    std::vector<Chord> chords;
    ExpectedSwap winner;
    ExpectedSwap runnerUp;
};

inline std::array<OrderingCase, 4> orderingCases() {
    return {{
        {"fewest dropped", {chord(9, "min"), chord(4, "m7"), chord(5)},
         {3, chord(5, "maj7"), 4}, {2, chord(4, "7sus4"), 9}},
        {"K2's note", {chord(0), chord(7), chord(5)},
         {3, chord(5, "sus2"), 7}, {2, chord(7, "sus4"), 0}},
        {"row order", {chord(0), chord(7), chord(2, "m7")},
         {3, chord(2, "7sus4"), 7}, {2, chord(7, "sus4"), 0}},
        {"earlier chord", {chord(0), chord(2, "min"), chord(7, "7")},
         {1, chord(0, "sus4"), 5}, {2, chord(2, "sus4"), 7}},
    }};
}

}  // namespace chordlab::keep_note_cases
