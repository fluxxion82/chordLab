#pragma once

#include "chordlab/chord_alternatives.h"

#include <cstddef>
#include <tuple>

namespace chordlab::detail {

std::string spokenNote(const Spelling& note);

enum class SameRootKind { Plain, Reserve, IfInKey, InKeyOr };

struct SameRootEntry {
    std::string_view typeId;
    SameRootKind kind = SameRootKind::Plain;
    std::string_view otherwiseId{};
};

const std::vector<SameRootEntry>& sameRootTable(std::string_view startType);

/// The Same root section of the list, in display order and after note-set deduplication.
std::vector<Chord> sameRootRows(const Chord& start, const Key& key, std::size_t limit = 3);

struct ShorterMove {
    int size;
    bool up;  // Direction is unused for unison and tritone.
};

ShorterMove shorterMove(PitchClass from, PitchClass to);
AlternativeChange changeOf(const Chord& start, const Chord& candidate);

struct AlternativeSentence {
    std::string text;
    std::string spoken;
};

/// Use with chords on the same root.
AlternativeSentence sameRootSentence(const Chord& start, const Chord& candidate, const Key& key);
/// Use when exactly one note leaves and one enters, one or two semitones apart.
AlternativeSentence oneNoteSentence(const Chord& start, const Chord& candidate, const Key& key);
/// Use with chords that share at least one note.
AlternativeSentence bolderSentence(const Chord& start, const Chord& candidate, const Key& key);

struct OneNoteSortKey {
    bool outsideKey;
    int tier;
    int moveSize;
    int rootDistance;
    int clockwiseDistance;
    std::size_t typeIndex;

    auto order() const {
        return std::tie(outsideKey, tier, moveSize, rootDistance, clockwiseDistance, typeIndex);
    }
};

struct OneNoteCandidate {
    Chord chord;
    OneNoteSortKey sortKey;
};

/// Eligible destinations in T4 sort order, before the shared-set and per-root skips.
std::vector<OneNoteCandidate> oneNoteCandidates(const Chord& start, const Key& key);

}  // namespace chordlab::detail
