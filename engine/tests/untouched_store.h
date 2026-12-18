// What a refused change must leave as it was (section variations plan, Tasks 5 and 6a): the document, the counters,
// the revision, both selections, the fit target, and the undo and redo history, walked on copies.
#pragma once

#include "doctest.h"

#include "chordlab/document.h"
#include "chordlab/tracks.h"

#include <cstddef>
#include <optional>
#include <vector>

namespace chordlab::testing {

/// Every observable of `a` equals `b`'s.
inline void checkSameState(const DocumentStore& a, const DocumentStore& b) {
    CHECK(a.doc() == b.doc());
    CHECK(a.nextId() == b.nextId());
    CHECK(a.nextSectionId() == b.nextSectionId());
    CHECK(a.nextTrackId() == b.nextTrackId());
    CHECK(a.nextNoteId() == b.nextNoteId());
    CHECK(a.revision() == b.revision());
    CHECK(a.selectedEventIds() == b.selectedEventIds());
    CHECK(a.selectedEventId() == b.selectedEventId());
    CHECK(a.noteSelection() == b.noteSelection());
    CHECK(a.fitTarget() == b.fitTarget());
}

/// The store as it was, to compare a refused change against.
struct Untouched {
    DocumentStore was;

    explicit Untouched(const DocumentStore& s) : was(s) {}

    /// `s` matches the store as it was, now and at every step of its history: copies of both are undone to the
    /// bottom and then redone to the top (past the original position, through the redo stack), step by step.
    void check(const DocumentStore& s) const {
        checkSameState(s, was);
        DocumentStore a = s;
        DocumentStore b = was;
        std::size_t undone = 0;
        for (;;) {
            const bool ua = a.undo();
            const bool ub = b.undo();
            CHECK(ua == ub);
            if (!ua || !ub) {
                break;
            }
            ++undone;
            checkSameState(a, b);
            REQUIRE(undone <= DocumentStore::kMaxUndoDepth);
        }
        for (;;) {
            const bool ra = a.redo();
            const bool rb = b.redo();
            CHECK(ra == rb);
            if (!ra || !rb) {
                break;
            }
            checkSameState(a, b);
        }
    }
};

/// Gives `store` an undo and a redo step, a chord selection (`chordIds`, the last the anchor), a note selection and
/// a fit target, through changes that add nothing: two velocity edits on note `noteId` of track `trackId`, the second
/// undone.
inline void populate(DocumentStore& store, int trackId, int noteId, const std::vector<int>& chordIds) {
    const int track = store.findTrackIndex(trackId);
    REQUIRE(track >= 0);
    int velocity = 0;
    for (const TrackNote& n : store.doc().tracks[static_cast<std::size_t>(track)].notes) {
        velocity = n.id == noteId ? n.velocity : velocity;
    }
    REQUIRE(velocity > 0);
    const int first = velocity % 100 + 1;  // 1..100, never the note's own
    REQUIRE(store.updateNotes(trackId, {NoteEdit{noteId, std::nullopt, std::nullopt, std::nullopt, first}}));
    REQUIRE(store.updateNotes(trackId, {NoteEdit{noteId, std::nullopt, std::nullopt, std::nullopt, first + 1}}));
    REQUIRE(store.undo());
    store.setSelectedEvents(chordIds, chordIds.back());
    store.setNoteSelection(trackId, {noteId});
    store.setFitTarget(trackId, chordIds.front());
    REQUIRE(store.selectedEventIds().size() == chordIds.size());
    REQUIRE(store.noteSelection().ids == std::vector<int>{noteId});
    REQUIRE(store.fitTarget().trackId == trackId);
}

}  // namespace chordlab::testing
