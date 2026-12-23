#pragma once

#include "chordlab/document.h"

#include <cstddef>

namespace chordlab {

/// One section's chords: events [first, first + count) in strip order.
/// The range of a document without sections has id kNoSectionId.
struct SectionRange {
    int id = kNoSectionId;
    std::size_t first = 0;
    std::size_t count = 0;
};

std::vector<SectionRange> sectionRanges(const Document& doc);

/// True when the note is absent from the chord and one semitone from any of its notes.
bool grindsAgainst(PitchClass note, const Chord& chord);

/// The note chosen for a section. Empty only when there are no chords.
std::optional<PitchClass> keptNote(const std::vector<Chord>& chords, const Key& key);

/// One optional carried pitch class per section, from active notes in a current Keep a note record.
KeptNotes carriedNotes(const Document& doc, const Track& track);

/// Whether a Keep a note Fill has a note to write on any empty chord.
bool keepNoteFillWrites(const Document& doc, const Track& track, const ChordTimeline& timeline);

struct KeepHint {
    enum class Kind { Shared, Swap };
    struct Note {
        PitchClass pc;
        std::string name;
        std::string spoken;
    };
    struct Swap {
        int eventId;
        Chord from;
        Chord to;
        std::string rowText;
    };

    Kind kind;
    Note note;
    std::string text;
    std::optional<Swap> swap;
};

/// One entry per section range, empty wherever that section has no hint.
std::vector<std::optional<KeepHint>> keepHints(const Document& doc);

namespace detail {

bool isKeepANote(GenerateFamily family, int pattern) noexcept;
bool currentKeepNoteRecord(const Document& doc, const Track& track);

/// Select the note once per section, then index it by event position for generation and the Fill report.
std::vector<PitchClass> keptNotesByEvent(const Document& doc, const KeptNotes& overrides);

}  // namespace detail

}  // namespace chordlab
