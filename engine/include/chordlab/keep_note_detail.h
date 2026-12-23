#pragma once

#include "chordlab/keep_note.h"

#include <bitset>
#include <tuple>

namespace chordlab::detail {

struct HintGuards {
    bool threeChords = true;
    bool noCommonNote = true;
    bool missingFromExactlyOne = true;
    bool targetInKey = true;
    bool rowInKey = true;
    bool rowCap = true;
    bool dropsAtMostOne = true;
    bool addsExactlyOne = true;
    bool stripNeighbours = true;
    bool stripWrap = true;
    bool sectionEnds = true;
    bool droppedNote = true;
    bool semitone = true;
};

using HintNoteSet = std::bitset<12>;

struct SwapCandidate {
    std::size_t target;
    Chord to;
    PitchClass note;
    HintNoteSet dropped;
    HintNoteSet added;
    bool prefersAnotherNote;  // The candidate's note differs from keptNote.
    std::size_t row;           // Zero-based among Same root rows.

    auto order() const { return std::tuple{dropped.count(), prefersAnotherNote, row, target}; }
};

bool addsExactlyOne(const HintNoteSet& before, const HintNoteSet& after);
std::vector<SwapCandidate> swapCandidates(const Document& doc, const SectionRange& range, const HintGuards& guards = {});

}  // namespace chordlab::detail
