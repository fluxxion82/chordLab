#pragma once

#include "chordlab/chord.h"

#include <string>

namespace chordlab {

enum class AlternativeGroup { Start, SameRoot, OneNoteDifferent, Bolder };

/// What changes between chords, as pitch classes in their respective dictionary interval order.
struct AlternativeChange {
    std::vector<PitchClass> kept;
    std::vector<PitchClass> lost;
    std::vector<PitchClass> gained;
};

struct AlternativeRow {
    Chord chord;
    AlternativeGroup group;
    AlternativeChange change;
    std::string sentence;
    std::string spoken;
    bool outsideKey;
};

/// Pure and deterministic. The start row is followed by up to three rows from each of the three groups.
std::vector<AlternativeRow> chordAlternatives(const Chord& start, const Key& key);

struct OutsideTag {
    std::string text;
    std::string spoken;
};

/// The quiet tag for a chord outside the project key.
OutsideTag outsideTag(const Key& key);

}  // namespace chordlab
