#include "doctest.h"

#include "chordlab/chord.h"
#include "chordlab/compiler.h"
#include "chordlab/document.h"
#include "chordlab/feel.h"
#include "chordlab/generate.h"
#include "chordlab/json_api.h"
#include "chordlab/keep_note.h"
#include "chordlab/meter.h"
#include "chordlab/palette.h"
#include "chordlab/tracks.h"
#include "chordlab/transpose.h"
#include "keep_note_cases.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <climits>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <optional>
#include <string>
#include <string_view>
#include <tuple>
#include <unordered_map>
#include <utility>
#include <vector>

using namespace chordlab;

namespace {

// The chord timing edits' refusals in chord terms (D17a).
const std::string kTimingPolyphony =
    "That change would leave more than " + std::to_string(kMaxTrackPolyphony) + " track notes sounding at once";
const std::string kTimingOnsets =
    "That change would leave more than " + std::to_string(kMaxTrackOnsetsPerBeat) + " track notes starting within one beat";
const std::string kTimingDomain = "That change would move a track note past the end of what ChordLab can hold";

Chord chord(PitchClass root, std::string_view typeId) {
    return Chord{root, &chordType(typeId)};
}

const Chord kC = chord(0, "maj");
const Chord kF = chord(5, "maj");
const Chord kG = chord(7, "7");

constexpr std::int32_t kBar = 4 * kFeelTicksPerBeat;  // one four-beat chord: 3840 ticks

/// A store holding C (id 1), F (id 2), G7 (id 3), four beats each: boundaries 0, 3840, 7680, 11520.
DocumentStore threeChords() {
    DocumentStore store;
    store.appendChord(kC, 4.0, 100);
    store.appendChord(kF, 4.0, 100);
    store.appendChord(kG, 4.0, 100);
    return store;
}

/// `threeChords` plus one empty Bass track (id 1).
DocumentStore threeChordsAndBass() {
    DocumentStore store = threeChords();
    REQUIRE(store.addTrack(TrackRole::Bass) == 1);
    return store;
}

/// `threeChords` plus one empty Lead track (id 1).
DocumentStore threeChordsAndLead() {
    DocumentStore store = threeChords();
    REQUIRE(store.addTrack(TrackRole::Lead) == 1);
    return store;
}

/// The longest document there can be: kMaxChords chords of kMaxLengthBeats, so it ends at kMaxNoteTick, plus
/// one empty Lead track (id 1).
DocumentStore fullDocumentAndLead() {
    DocumentStore store;
    for (int i = 0; i < kMaxChords; ++i) {
        REQUIRE(store.appendChord(kC, kMaxLengthBeats) == i + 1);
    }
    REQUIRE(store.addTrack(TrackRole::Lead) == 1);
    return store;
}

/// Whether `store`'s most recent history entry is `reference`'s: each undoes once (on copies) to the same
/// document. A refused call that wrongly pushed a snapshot would undo to the current document instead.
/// (The same helper as test_document.cpp's.)
bool sameHistoryTop(const DocumentStore& store, const DocumentStore& reference) {
    DocumentStore a = store;
    DocumentStore b = reference;
    const bool undoneA = a.undo();
    const bool undoneB = b.undo();
    return undoneA == undoneB && a.doc() == b.doc();
}

/// Whether `store`'s redo stack has `reference`'s top: each redoes once (on copies) to the same document. A
/// refused call that wrongly cleared the redo stack would no longer redo.
bool sameRedoTop(const DocumentStore& store, const DocumentStore& reference) {
    DocumentStore a = store;
    DocumentStore b = reference;
    const bool redoneA = a.redo();
    const bool redoneB = b.redo();
    return redoneA == redoneB && a.doc() == b.doc();
}

/// `doc` with every track's `takes` and `recent` list cleared: the document as undo restores it, apart from the live
/// fields it keeps.
Document withoutTakes(Document doc) {
    for (Track& t : doc.tracks) {
        t.takes = TrackTakes{};
        t.recent = TrackRecent{};
    }
    return doc;
}

/// A track's live takes: `takes` and the recent list.
struct LiveTakes {
    TrackTakes takes;
    TrackRecent recent;
};

bool operator==(const LiveTakes& a, const LiveTakes& b) {
    return a.takes == b.takes && a.recent == b.recent;
}

bool operator!=(const LiveTakes& a, const LiveTakes& b) {
    return !(a == b);
}

/// The live takes of track `id` in `doc`, or empty when `doc` holds no such track.
std::optional<LiveTakes> takesOf(const Document& doc, int id) {
    for (const Track& t : doc.tracks) {
        if (t.id == id) {
            return LiveTakes{t.takes, t.recent};
        }
    }
    return std::nullopt;
}

/// Whether every track of `restored` (a document undo brought back) holds the live takes undo keeps (`takes` and
/// `recent`): those of the same track id in `current` (the document undo started from), or, for a track `current`
/// does not hold (an undone removeTrack), those it was stored with in `stored`.
bool takesKept(const Document& restored, const Document& current, const Document& stored) {
    for (const Track& t : restored.tracks) {
        const std::optional<LiveTakes> now = takesOf(current, t.id);
        const std::optional<LiveTakes> expected = now ? now : takesOf(stored, t.id);
        if (!expected || LiveTakes{t.takes, t.recent} != *expected) {
            return false;
        }
    }
    return true;
}

/// Runs `mutate`, checks it changed the document as exactly one undo step: undo restores the document from
/// before and redo the document from after. Leaves the store in the "after" state. A track's `takes` are live state
/// (generate takes design K6): undo keeps their current values. Unless `takesMayChange` (only a generate changes
/// takes), `mutate` must leave the takes of every track it kept as they were and the comparisons are the full ones.
/// With `takesMayChange` the undo side compares the documents with the takes left out and checks separately that
/// every track holds the takes it had after `mutate`.
template <typename Mutate>
void checkOneStep(DocumentStore& store, Mutate mutate, bool takesMayChange = false) {
    const Document before = store.doc();
    DocumentStore beforeStore = store;
    mutate(store);
    const Document after = store.doc();
    REQUIRE_FALSE(after == before);
    if (!takesMayChange) {
        for (const Track& t : after.tracks) {
            if (const std::optional<LiveTakes> was = takesOf(before, t.id)) {
                CHECK(LiveTakes{t.takes, t.recent} == *was);
            }
        }
    }
    REQUIRE(store.undo());
    if (!takesMayChange) {
        // An ordinary edit leaves every track's takes alone, so the full comparison holds, as before this branch.
        CHECK(store.doc() == before);
        CHECK(sameHistoryTop(store, beforeStore));  // one step back is where the store was: nothing else was pushed
    } else {
        CHECK(withoutTakes(store.doc()) == withoutTakes(before));
        CHECK(takesKept(store.doc(), after, before));  // the takes kept their current values, by track id
        // One step back is where the store was: nothing else was pushed (each undoes once, on copies, to the same
        // document, takes left out: each copy keeps its own current takes).
        DocumentStore a = store;
        DocumentStore b = beforeStore;
        const bool undoneA = a.undo();
        const bool undoneB = b.undo();
        CHECK(undoneA == undoneB);
        CHECK(withoutTakes(a.doc()) == withoutTakes(b.doc()));
    }
    REQUIRE(store.redo());
    CHECK(store.doc() == after);
}

/// Checks that `store` refused an edit: unchanged, with the same history (undo and redo), counters and selections
/// (chords with their anchor, notes) as `reference`.
void checkRefused(const DocumentStore& store, const DocumentStore& reference) {
    CHECK(store.doc() == reference.doc());
    CHECK(sameHistoryTop(store, reference));
    CHECK(sameRedoTop(store, reference));
    CHECK(store.nextId() == reference.nextId());
    CHECK(store.nextSectionId() == reference.nextSectionId());
    CHECK(store.nextTrackId() == reference.nextTrackId());
    CHECK(store.nextNoteId() == reference.nextNoteId());
    CHECK(store.revision() == reference.revision());
    CHECK(store.selectedEventIds() == reference.selectedEventIds());
    CHECK(store.selectedEventId() == reference.selectedEventId());
    CHECK(store.noteSelection() == reference.noteSelection());
}

NoteSpec ns(int pitch, std::int64_t start, std::int64_t length, int velocity = 100) {
    return NoteSpec{pitch, start, length, velocity};
}

NoteEdit edit(int id) {
    NoteEdit e{};
    e.id = id;
    return e;
}

const Track& trackAt(const DocumentStore& store, std::size_t index) {
    return store.doc().tracks.at(index);
}

const std::vector<TrackNote>& notesOf(const DocumentStore& store, std::size_t trackIndex = 0) {
    return trackAt(store, trackIndex).notes;
}

std::vector<int> trackIdsOf(const DocumentStore& store) {
    std::vector<int> ids;
    for (const Track& t : store.doc().tracks) {
        ids.push_back(t.id);
    }
    return ids;
}

std::vector<int> noteIdsOf(const DocumentStore& store, std::size_t trackIndex = 0) {
    std::vector<int> ids;
    for (const TrackNote& n : notesOf(store, trackIndex)) {
        ids.push_back(n.id);
    }
    return ids;
}

using Ticks = std::vector<std::int32_t>;

}  // namespace

// --- model -----------------------------------------------------------------------------

TEST_CASE("tracks: the model's constants are D1's") {
    CHECK(kMaxTracks == 4);
    CHECK(kMaxNotesPerTrack == 1024);
    CHECK(kMinTrackNoteTicks == 30);
    CHECK(kMaxNoteTick == 256 * 64 * 960);
    CHECK(kMaxNoteTick == static_cast<std::int32_t>(kMaxChords * kMaxLengthBeats) * kFeelTicksPerBeat);
    CHECK(kMaxTrackNameBytes == 64);
    CHECK(kNoTrackId == -1);
}

TEST_CASE("TrackNote / Track: equality compares every field") {
    const TrackNote n{1, 60, 2, 100, 480, 90};
    CHECK(n == TrackNote{1, 60, 2, 100, 480, 90});
    CHECK(n != TrackNote{9, 60, 2, 100, 480, 90});
    CHECK(n != TrackNote{1, 61, 2, 100, 480, 90});
    CHECK(n != TrackNote{1, 60, 3, 100, 480, 90});
    CHECK(n != TrackNote{1, 60, 2, 101, 480, 90});
    CHECK(n != TrackNote{1, 60, 2, 100, 481, 90});
    CHECK(n != TrackNote{1, 60, 2, 100, 480, 91});

    const Track t{1, "Bass", TrackRole::Bass, false, false, {n}};
    Track u = t;
    CHECK(t == u);
    CHECK(Track{1, "Bass", TrackRole::Bass}.mute == false);  // the defaults
    CHECK(Track{1, "Bass", TrackRole::Bass}.solo == false);
    u.id = 2;
    CHECK(t != u);
    u = t;
    u.name = "Bass 2";
    CHECK(t != u);
    u = t;
    u.role = TrackRole::Lead;
    CHECK(t != u);
    u = t;
    u.mute = true;
    CHECK(t != u);
    u = t;
    u.solo = true;
    CHECK(t != u);
    u = t;
    u.notes.clear();
    CHECK(t != u);
}

// --- chord boundaries, ownership, derived starts -----------------------------------------

TEST_CASE("chordBoundaryTicks: size events + 1, cumulative beats rounded once; {0} for an empty progression") {
    CHECK(chordBoundaryTicks(Document{}) == Ticks{0});
    CHECK(chordBoundaryTicks(threeChords().doc()) == Ticks{0, 3840, 7680, 11520});
    // Cumulative 0.2506, 0.5012, 0.7518 beats -> 241, 481, 722 (rounding each length alone would give 723).
    Document doc;
    doc.events = {ChordEvent{1, kC, 0.2506, 100}, ChordEvent{2, kC, 0.2506, 100}, ChordEvent{3, kC, 0.2506, 100}};
    CHECK(chordBoundaryTicks(doc) == Ticks{0, 241, 481, 722});
}

TEST_CASE("chordBoundaryTicks: the feel's chordTicks, on block and performing documents alike") {
    Document fractional;
    fractional.events = {ChordEvent{1, kC, 0.2506, 100}, ChordEvent{2, kF, 0.2506, 100},
                         ChordEvent{3, kG, 0.2506, 100}, ChordEvent{4, kC, 1.3, 100},
                         ChordEvent{5, kF, 0.3, 100},    ChordEvent{6, kG, 63.999, 100}};
    Document performing = fractional;
    performing.feel.rhythm = Rhythm::Arpeggio;
    Document strummed = fractional;
    strummed.feel.strum = Strum::Down;
    for (const Document& doc : {Document{}, threeChords().doc(), fractional, performing, strummed}) {
        const std::vector<int> feelTicks = performDocument(doc).chordTicks;
        CHECK(chordBoundaryTicks(doc) == Ticks(feelTicks.begin(), feelTicks.end()));
    }
}

TEST_CASE("resolveStart: half-open ownership; a boundary tick belongs to the following chord; none at the end") {
    const DocumentStore store = threeChords();
    const Document& doc = store.doc();
    const ChordTimeline timeline = chordTimeline(doc);
    const auto expect = [&](std::int64_t tick, int index, int id, std::int32_t offset) {
        CAPTURE(tick);
        for (const std::optional<NoteAnchor>& anchor : {resolveStart(doc, tick), resolveStart(timeline, tick)}) {
            REQUIRE(anchor.has_value());
            CHECK(anchor->eventIndex == index);
            CHECK(anchor->eventId == id);
            CHECK(anchor->offsetTick == offset);
        }
    };
    expect(0, 0, 1, 0);
    expect(1, 0, 1, 1);
    expect(kBar - 1, 0, 1, kBar - 1);
    expect(kBar, 1, 2, 0);  // exactly on the boundary: the next chord
    expect(kBar + 1160, 1, 2, 1160);
    expect(2 * kBar, 2, 3, 0);
    expect(3 * kBar - 1, 2, 3, kBar - 1);
    for (const std::int64_t tick : {std::int64_t{3 * kBar}, std::int64_t{3 * kBar + 1}, std::int64_t{-1},
                                    std::numeric_limits<std::int64_t>::max(), std::numeric_limits<std::int64_t>::min()}) {
        CAPTURE(tick);
        CHECK_FALSE(resolveStart(doc, tick).has_value());  // at or after the end, or before the start: no owner
        CHECK_FALSE(resolveStart(timeline, tick).has_value());
    }
    CHECK_FALSE(resolveStart(Document{}, 0).has_value());  // an empty progression owns nothing
}

TEST_CASE("resolveStart: fractional chords own their rounded spans") {
    Document doc;
    doc.events = {ChordEvent{7, kC, 0.2506, 100}, ChordEvent{8, kC, 0.2506, 100}, ChordEvent{9, kC, 0.2506, 100}};
    REQUIRE(resolveStart(doc, 240).has_value());
    CHECK(resolveStart(doc, 240)->eventId == 7);
    CHECK(resolveStart(doc, 241)->eventId == 8);
    CHECK(resolveStart(doc, 241)->offsetTick == 0);
    CHECK(resolveStart(doc, 480)->eventId == 8);
    CHECK(resolveStart(doc, 480)->offsetTick == 239);
    CHECK(resolveStart(doc, 481)->eventId == 9);
    CHECK(resolveStart(doc, 721)->offsetTick == 240);
    CHECK_FALSE(resolveStart(doc, 722).has_value());
}

TEST_CASE("noteStart / noteActive: the anchor's boundary plus the offset; active while the offset is inside the chord") {
    Document doc;
    doc.events = {ChordEvent{1, kC, 4.0, 100}, ChordEvent{2, kF, 0.2506, 100}, ChordEvent{3, kG, 4.0, 100}};
    // Boundaries 0, 3840, 4081 (lround(4.2506 * 960) = 4081), 7921: chord 2 is 241 ticks wide.
    const ChordTimeline timeline = chordTimeline(doc);
    CHECK(timeline.boundaries == Ticks{0, 3840, 4081, 7921});
    CHECK(timeline.indexOf(2) == 1);
    CHECK(timeline.indexOf(99) == -1);
    const TrackNote first{1, 60, 1, 100, 480, 100};
    const TrackNote inside{2, 60, 2, 240, 480, 100};      // the last tick of chord 2
    const TrackNote overflow{3, 60, 2, 241, 480, 100};    // offset == chord length: past its end
    const TrackNote far{4, 60, 1, 9000, 30, 100};         // far past chord 1, even past the progression
    const TrackNote last{5, 60, 3, 3839, 30, 100};
    const auto check = [&](const TrackNote& n, std::int64_t start, bool active) {
        CAPTURE(n.id);
        CHECK(noteStart(doc, n) == start);
        CHECK(noteStart(timeline, n) == start);
        CHECK(noteActive(doc, n) == active);
        CHECK(noteActive(timeline, n) == active);
    };
    check(first, 100, true);
    check(inside, 4081 - 1, true);
    check(overflow, 4081, false);
    check(far, 9000, false);
    check(last, 4081 + 3839, true);
}

TEST_CASE("sortTrackNotes: by derived start, then pitch, then id") {
    Document doc;
    doc.events = {ChordEvent{1, kC, 4.0, 100}, ChordEvent{2, kF, 4.0, 100}};
    // Note 10 has the larger offset but the earlier chord; 11 and 12 share a start, 13 and 14 a start and a pitch;
    // 15 is an inactive note of chord 1 that lands after chord 2's notes.
    std::vector<TrackNote> notes{
        TrackNote{14, 50, 2, 0, 30, 100},    TrackNote{11, 64, 2, 0, 30, 100}, TrackNote{10, 70, 1, 3000, 30, 100},
        TrackNote{15, 40, 1, 5000, 30, 100}, TrackNote{13, 50, 2, 0, 30, 100}, TrackNote{12, 60, 1, 3840, 30, 100},
        TrackNote{16, 90, 1, 0, 30, 100}};
    sortTrackNotes(notes, chordTimeline(doc));
    std::vector<int> ids;
    for (const TrackNote& n : notes) {
        ids.push_back(n.id);
    }
    // Starts: 16 at 0; 10 at 3000; 13, 14 (50), 12 (60, chord 1 + 3840), 11 (64) at 3840; 15 at 5000.
    CHECK(ids == std::vector<int>{16, 10, 13, 14, 12, 11, 15});
}

TEST_CASE("note clamps: pitch 0..127, velocity 1..127, start first, then the length against the space left") {
    CHECK(clampNotePitch(-5) == 0);
    CHECK(clampNotePitch(64) == 64);
    CHECK(clampNotePitch(200) == 127);
    CHECK(clampNoteVelocity(0) == 1);
    CHECK(clampNoteVelocity(-40) == 1);
    CHECK(clampNoteVelocity(77) == 77);
    CHECK(clampNoteVelocity(300) == 127);
    constexpr std::int32_t lastStart = kMaxNoteTick - kMinTrackNoteTicks;
    CHECK(clampNoteStart(-1) == 0);
    CHECK(clampNoteStart(std::numeric_limits<std::int64_t>::min()) == 0);
    CHECK(clampNoteStart(12345) == 12345);
    CHECK(clampNoteStart(lastStart) == lastStart);
    CHECK(clampNoteStart(lastStart + 1) == lastStart);  // the last 30 ticks of the domain hold no start
    CHECK(clampNoteStart(kMaxNoteTick) == lastStart);
    CHECK(clampNoteStart(std::numeric_limits<std::int64_t>::max()) == lastStart);
    CHECK(clampNoteLength(5, 0) == kMinTrackNoteTicks);
    CHECK(clampNoteLength(std::numeric_limits<std::int64_t>::min(), 0) == kMinTrackNoteTicks);
    CHECK(clampNoteLength(480, 0) == 480);
    CHECK(clampNoteLength(std::numeric_limits<std::int64_t>::max(), 0) == kMaxNoteTick);
    CHECK(clampNoteLength(1000, lastStart) == kMinTrackNoteTicks);
    CHECK(clampNoteLength(1000, lastStart - 1) == kMinTrackNoteTicks + 1);
    CHECK(clampNoteLength(5, lastStart) == kMinTrackNoteTicks);
}

TEST_CASE("defaultTrackName: Bass, Lead, Track; a taken name steps on to \" 2\", \" 3\"") {
    Document doc;
    CHECK(defaultTrackName(doc, TrackRole::Bass) == "Bass");
    CHECK(defaultTrackName(doc, TrackRole::Lead) == "Lead");
    CHECK(defaultTrackName(doc, TrackRole::Other) == "Track");
    doc.tracks.push_back(Track{1, "Bass", TrackRole::Lead});  // the name is what counts, not the role
    doc.tracks.push_back(Track{2, "Bass 2", TrackRole::Bass});
    doc.tracks.push_back(Track{3, "Track 2", TrackRole::Other});
    CHECK(defaultTrackName(doc, TrackRole::Bass) == "Bass 3");
    CHECK(defaultTrackName(doc, TrackRole::Lead) == "Lead");
    CHECK(defaultTrackName(doc, TrackRole::Other) == "Track");
    doc.tracks.push_back(Track{4, "Track", TrackRole::Other});
    CHECK(defaultTrackName(doc, TrackRole::Other) == "Track 3");
}

// --- addTrack ----------------------------------------------------------------------------

TEST_CASE("addTrack: fresh ids from 1, default names, one undo step each, no notes and not muted or soloed") {
    DocumentStore store = threeChords();
    CHECK(store.nextTrackId() == 1);
    checkOneStep(store, [](DocumentStore& s) { CHECK(s.addTrack(TrackRole::Bass) == 1); });
    checkOneStep(store, [](DocumentStore& s) { CHECK(s.addTrack(TrackRole::Lead, std::string{}) == 2); });
    checkOneStep(store, [](DocumentStore& s) { CHECK(s.addTrack(TrackRole::Other, std::nullopt) == 3); });
    CHECK(store.nextTrackId() == 4);
    REQUIRE(store.doc().tracks.size() == 3);
    CHECK(trackAt(store, 0) == Track{1, "Bass", TrackRole::Bass, false, false, {}});
    CHECK(trackAt(store, 1) == Track{2, "Lead", TrackRole::Lead, false, false, {}});
    CHECK(trackAt(store, 2) == Track{3, "Track", TrackRole::Other, false, false, {}});
}

TEST_CASE("addTrack: a track needs no chords; default names step over taken ones") {
    DocumentStore store;  // an empty progression may hold tracks
    CHECK(store.addTrack(TrackRole::Bass, std::string{"Bass 2"}) == 1);
    CHECK(store.addTrack(TrackRole::Bass) == 2);
    CHECK(store.addTrack(TrackRole::Bass) == 3);
    std::vector<std::string> names;
    for (const Track& t : store.doc().tracks) {
        names.push_back(t.name);
    }
    CHECK(names == std::vector<std::string>{"Bass 2", "Bass", "Bass 3"});
}

TEST_CASE("addTrack: a long name is cut to kMaxTrackNameBytes at a UTF-8 character boundary") {
    DocumentStore store;
    const std::string ascii(80, 'x');
    REQUIRE(store.addTrack(TrackRole::Lead, ascii) == 1);
    CHECK(trackAt(store, 0).name == std::string(64, 'x'));
    // 63 ASCII bytes then a two-byte character straddling the bound: the character is dropped whole.
    const std::string straddling = std::string(63, 'a') + "\xC3\xA9" + "b";
    REQUIRE(store.addTrack(TrackRole::Lead, straddling) == 2);
    CHECK(trackAt(store, 1).name == std::string(63, 'a'));
}

TEST_CASE("addTrack: a fifth track is refused with a reason, no history, no id consumed") {
    DocumentStore store = threeChords();
    for (int i = 1; i <= kMaxTracks; ++i) {
        REQUIRE(store.addTrack(TrackRole::Other) == i);
    }
    const DocumentStore reference = store;
    std::string refusal;
    CHECK(store.addTrack(TrackRole::Bass, std::nullopt, &refusal) == kNoTrackId);
    CHECK(refusal == "At most 4 tracks");
    CHECK(store.addTrack(TrackRole::Bass) == kNoTrackId);  // no refusal string asked for: still refused
    checkRefused(store, reference);
    REQUIRE(store.removeTrack(2));
    CHECK(store.addTrack(TrackRole::Bass) == kMaxTracks + 1);  // room again; ids are never reused
}

TEST_CASE("addTrack: refused once the track id counter reaches INT_MAX") {
    DocumentStore store;
    store.replace(Document{}, 1, 0, INT_MAX - 1);
    CHECK(store.nextTrackId() == INT_MAX - 1);
    CHECK(store.addTrack(TrackRole::Bass) == INT_MAX - 1);
    CHECK(store.nextTrackId() == INT_MAX);
    const DocumentStore reference = store;
    std::string refusal;
    CHECK(store.addTrack(TrackRole::Bass, std::nullopt, &refusal) == kNoTrackId);
    CHECK_FALSE(refusal.empty());
    checkRefused(store, reference);
}

// --- removeTrack, patchTrack, moveTrack -----------------------------------------------------

TEST_CASE("removeTrack: one undo step taking its notes along; an unknown id is refused without history") {
    DocumentStore store = threeChordsAndBass();
    REQUIRE(store.addTrack(TrackRole::Lead) == 2);
    REQUIRE(store.insertNotes(1, {ns(36, 0, 480)}) == std::vector<int>{1});
    checkOneStep(store, [](DocumentStore& s) { CHECK(s.removeTrack(1)); });
    CHECK(trackIdsOf(store) == std::vector<int>{2});
    const DocumentStore reference = store;
    std::string refusal;
    CHECK_FALSE(store.removeTrack(1, &refusal));
    CHECK(refusal == "No track with id 1");
    CHECK_FALSE(store.removeTrack(kNoTrackId));
    checkRefused(store, reference);
}

TEST_CASE("patchTrack: the name, the role, or both in ONE undo step") {
    DocumentStore store = threeChordsAndBass();
    checkOneStep(store, [](DocumentStore& s) { CHECK(s.patchTrack(1, std::string{"Walking"}, std::nullopt)); });
    CHECK(trackAt(store, 0).name == "Walking");
    CHECK(trackAt(store, 0).role == TrackRole::Bass);
    checkOneStep(store, [](DocumentStore& s) { CHECK(s.patchTrack(1, std::nullopt, TrackRole::Lead)); });
    CHECK(trackAt(store, 0).role == TrackRole::Lead);
    checkOneStep(store, [](DocumentStore& s) { CHECK(s.patchTrack(1, std::string{"Tune"}, TrackRole::Other)); });
    CHECK(trackAt(store, 0).name == "Tune");
    CHECK(trackAt(store, 0).role == TrackRole::Other);
    REQUIRE(store.undo());  // both fields came back with one undo
    CHECK(trackAt(store, 0).name == "Walking");
    CHECK(trackAt(store, 0).role == TrackRole::Lead);
}

TEST_CASE("patchTrack: names are cut like addTrack's; an empty name is stored empty, as renameSection stores it") {
    DocumentStore store = threeChordsAndBass();
    CHECK(store.patchTrack(1, std::string(70, 'n'), std::nullopt));
    CHECK(trackAt(store, 0).name == std::string(64, 'n'));
    CHECK(store.patchTrack(1, std::string{}, std::nullopt));
    CHECK(trackAt(store, 0).name.empty());
}

TEST_CASE("patchTrack: no field and an unknown id are refused; nothing to change is a no-op without a reason") {
    DocumentStore store = threeChordsAndBass();
    const DocumentStore reference = store;
    std::string refusal;
    CHECK_FALSE(store.patchTrack(1, std::nullopt, std::nullopt, &refusal));
    CHECK_FALSE(refusal.empty());
    refusal.clear();
    CHECK_FALSE(store.patchTrack(9, std::string{"X"}, std::nullopt, &refusal));
    CHECK(refusal == "No track with id 9");
    refusal = "stale text";
    CHECK_FALSE(store.patchTrack(1, std::string{"Bass"}, TrackRole::Bass, &refusal));  // already so
    CHECK(refusal.empty());
    CHECK_FALSE(store.patchTrack(1, std::string{"Bass"}, std::nullopt, &refusal));
    CHECK(refusal.empty());
    checkRefused(store, reference);
}

TEST_CASE("moveTrack: to an index clamped into the list, one undo step; the current index is a no-op") {
    DocumentStore store = threeChords();
    for (int i = 1; i <= 4; ++i) {
        REQUIRE(store.addTrack(TrackRole::Other) == i);
    }
    checkOneStep(store, [](DocumentStore& s) { CHECK(s.moveTrack(1, 2)); });
    CHECK(trackIdsOf(store) == std::vector<int>{2, 3, 1, 4});
    checkOneStep(store, [](DocumentStore& s) { CHECK(s.moveTrack(4, 0)); });
    CHECK(trackIdsOf(store) == std::vector<int>{4, 2, 3, 1});
    CHECK(store.moveTrack(4, 99));
    CHECK(trackIdsOf(store) == std::vector<int>{2, 3, 1, 4});
    CHECK(store.moveTrack(1, -5));
    CHECK(trackIdsOf(store) == std::vector<int>{1, 2, 3, 4});
    const DocumentStore reference = store;
    std::string refusal = "stale text";
    CHECK_FALSE(store.moveTrack(3, 2, &refusal));  // already there
    CHECK(refusal.empty());
    CHECK_FALSE(store.moveTrack(4, 50, &refusal));  // clamps to where it is
    CHECK(refusal.empty());
    CHECK_FALSE(store.moveTrack(7, 0, &refusal));
    CHECK(refusal == "No track with id 7");
    checkRefused(store, reference);
}

// --- insertNotes -----------------------------------------------------------------------------

TEST_CASE("insertNotes: fresh increasing ids in spec order, one undo step, never reused after undo") {
    DocumentStore store = threeChordsAndBass();
    CHECK(store.nextNoteId() == 1);
    checkOneStep(store, [](DocumentStore& s) {
        CHECK(s.insertNotes(1, {ns(40, 100, 480), ns(36, 0, 480), ns(43, 200, 480)}) == std::vector<int>{1, 2, 3});
    });
    CHECK(store.nextNoteId() == 4);
    CHECK(store.insertNotes(1, {ns(38, 4000, 240)}) == std::vector<int>{4});
    REQUIRE(store.undo());
    CHECK(store.insertNotes(1, {ns(38, 4000, 240)}) == std::vector<int>{5});  // 4 is never handed out again
    CHECK(store.nextNoteId() == 6);
}

TEST_CASE("insertNotes: an absolute start resolves to its owning chord and offset; a boundary belongs to the next chord") {
    DocumentStore store = threeChordsAndBass();
    REQUIRE(store.insertNotes(1, {ns(36, 0, 480), ns(41, kBar, 480), ns(43, kBar + 1160, 480, 90),
                                  ns(31, 3 * kBar - 1, 960)}) == std::vector<int>{1, 2, 3, 4});
    CHECK(notesOf(store) == std::vector<TrackNote>{TrackNote{1, 36, 1, 0, 480, 100}, TrackNote{2, 41, 2, 0, 480, 100},
                                                   TrackNote{3, 43, 2, 1160, 480, 90},
                                                   TrackNote{4, 31, 3, kBar - 1, 960, 100}});
}

TEST_CASE("insertNotes: a start at or after the end, or any refused spec, refuses the whole insert") {
    DocumentStore store = threeChordsAndBass();
    REQUIRE(store.insertNotes(1, {ns(36, 0, 480)}) == std::vector<int>{1});
    const DocumentStore reference = store;
    std::string refusal;
    CHECK(store.insertNotes(1, {ns(36, 3 * kBar, 480)}, &refusal).empty());
    CHECK(refusal == "A note must start before the end of the progression");
    refusal.clear();
    CHECK(store.insertNotes(1, {ns(36, 480, 480), ns(38, 3 * kBar + 5, 480)}, &refusal).empty());  // no partial insert
    CHECK(refusal == "A note must start before the end of the progression");
    checkRefused(store, reference);
}

TEST_CASE("insertNotes / updateNotes: a refusal leaves the redo stack intact") {
    DocumentStore store = threeChordsAndBass();
    REQUIRE(store.insertNotes(1, {ns(36, 0, 480)}) == std::vector<int>{1});
    REQUIRE(store.insertNotes(1, {ns(38, 480, 480)}) == std::vector<int>{2});
    const Document redone = store.doc();
    REQUIRE(store.undo());  // the redo stack now holds the second insert
    const DocumentStore reference = store;
    std::string refusal;
    CHECK(store.insertNotes(1, {ns(40, 3 * kBar, 480)}, &refusal).empty());
    CHECK(refusal == "A note must start before the end of the progression");
    NoteEdit pastEnd = edit(1);
    pastEnd.startTick = 3 * kBar;
    CHECK_FALSE(store.updateNotes(1, {pastEnd}, &refusal));
    CHECK(refusal == "A note must start before the end of the progression");
    checkRefused(store, reference);
    REQUIRE(store.redo());
    CHECK(store.doc() == redone);
}

TEST_CASE("insertNotes: an empty progression refuses with \"Add chords first\"") {
    DocumentStore store;
    REQUIRE(store.addTrack(TrackRole::Bass) == 1);
    const DocumentStore reference = store;
    std::string refusal;
    CHECK(store.insertNotes(1, {ns(36, 0, 480)}, &refusal).empty());
    CHECK(refusal == "Add chords first");
    checkRefused(store, reference);
}

TEST_CASE("insertNotes: empty specs and an unknown track are refused") {
    DocumentStore store = threeChordsAndBass();
    const DocumentStore reference = store;
    std::string refusal;
    CHECK(store.insertNotes(1, {}, &refusal).empty());
    CHECK_FALSE(refusal.empty());
    refusal.clear();
    CHECK(store.insertNotes(5, {ns(36, 0, 480)}, &refusal).empty());
    CHECK(refusal == "No track with id 5");
    checkRefused(store, reference);
}

TEST_CASE("insertNotes: at most kMaxNotesPerTrack per track; exactly the limit is allowed") {
    // One note per beat, so the onset and polyphony limits stay out of it: kMaxNotesPerTrack beats of chords.
    DocumentStore store;
    for (int i = 0; i < kMaxNotesPerTrack / 64; ++i) {
        REQUIRE(store.appendChord(kC, kMaxLengthBeats) == i + 1);
    }
    REQUIRE(store.addTrack(TrackRole::Bass) == 1);
    REQUIRE(store.addTrack(TrackRole::Lead) == 2);
    std::vector<NoteSpec> specs;
    for (int i = 0; i < kMaxNotesPerTrack - 1; ++i) {
        specs.push_back(ns(40 + i % 40, std::int64_t{i} * kFeelTicksPerBeat, 30));
    }
    REQUIRE(store.insertNotes(1, specs).size() == static_cast<std::size_t>(kMaxNotesPerTrack - 1));
    const DocumentStore reference = store;
    std::string refusal;
    CHECK(store.insertNotes(1, {ns(60, 0, 30), ns(61, 0, 30)}, &refusal).empty());
    CHECK(refusal == "At most 1024 notes per track");
    checkRefused(store, reference);
    CHECK(store.insertNotes(1, {ns(60, 0, 30)}).size() == 1);  // exactly 1024
    CHECK(notesOf(store).size() == static_cast<std::size_t>(kMaxNotesPerTrack));
    CHECK(store.insertNotes(1, {ns(61, 0, 30)}).empty());
    CHECK(store.insertNotes(2, {ns(61, 0, 30)}).size() == 1);  // the limit is per track
}

TEST_CASE("insertNotes: refused when the note id counter cannot hand out one id per note below INT_MAX") {
    DocumentStore store;
    Document doc;
    doc.events.push_back(ChordEvent{1, kC, 4.0, 100});
    doc.tracks.push_back(Track{1, "Bass", TrackRole::Bass});
    store.replace(doc, 2, 0, 0, INT_MAX - 2);
    CHECK(store.nextTrackId() == 2);
    CHECK(store.nextNoteId() == INT_MAX - 2);
    const DocumentStore reference = store;
    std::string refusal;
    CHECK(store.insertNotes(1, {ns(36, 0, 30), ns(37, 0, 30), ns(38, 0, 30)}, &refusal).empty());
    CHECK_FALSE(refusal.empty());
    checkRefused(store, reference);
    CHECK(store.insertNotes(1, {ns(36, 0, 30), ns(37, 0, 30)}) == std::vector<int>{INT_MAX - 2, INT_MAX - 1});
    CHECK(store.nextNoteId() == INT_MAX);
    CHECK(store.insertNotes(1, {ns(38, 0, 30)}).empty());
}

TEST_CASE("insertNotes: the track's notes are sorted by derived start, pitch, id") {
    DocumentStore store = threeChordsAndBass();
    REQUIRE(store.insertNotes(1, {ns(50, kBar, 30), ns(40, 500, 30), ns(45, kBar, 30), ns(45, kBar, 60)}) ==
            std::vector<int>{1, 2, 3, 4});
    CHECK(noteIdsOf(store) == std::vector<int>{2, 3, 4, 1});
    REQUIRE(store.insertNotes(1, {ns(45, kBar, 90), ns(99, 0, 30)}) == std::vector<int>{5, 6});
    CHECK(noteIdsOf(store) == std::vector<int>{6, 2, 3, 4, 5, 1});
}

TEST_CASE("insertNotes: pitch, velocity, start and length clamp, the start first") {
    DocumentStore store = threeChordsAndBass();
    REQUIRE(store.insertNotes(1, {ns(-5, -100, 5, 0), ns(200, 480, 480, 300), ns(60, 960, 480)}).size() == 3);
    CHECK(notesOf(store) == std::vector<TrackNote>{TrackNote{1, 0, 1, 0, kMinTrackNoteTicks, 1},
                                                   TrackNote{2, 127, 1, 480, 480, 127},
                                                   TrackNote{3, 60, 1, 960, 480, 100}});  // velocity defaults to 100
    // Extreme 64-bit values clamp, never overflow: the start to 0, the length to the whole domain.
    REQUIRE(store.insertNotes(1, {ns(60, std::numeric_limits<std::int64_t>::min(),
                                     std::numeric_limits<std::int64_t>::max())}) == std::vector<int>{4});
    CHECK(notesOf(store).at(1) == TrackNote{4, 60, 1, 0, kMaxNoteTick, 100});
}

TEST_CASE("insertNotes: the last 30 ticks of the domain hold no start; the length clamps to the space left") {
    DocumentStore store = fullDocumentAndLead();
    constexpr std::int32_t lastStart = kMaxNoteTick - kMinTrackNoteTicks;
    constexpr std::int32_t lastChordStart = kMaxNoteTick - 64 * kFeelTicksPerBeat;
    REQUIRE(store.doc().endBeat() == kMaxChords * kMaxLengthBeats);
    REQUIRE(store.insertNotes(1, {ns(60, kMaxNoteTick - 10, 1000), ns(61, std::numeric_limits<std::int64_t>::max(), 5),
                                  ns(62, lastStart - 1, 1000), ns(63, lastStart, 1000)}) ==
            std::vector<int>{1, 2, 3, 4});
    // Every start clamps into [0, kMaxNoteTick - 30] before it is resolved, so each lands in the last chord.
    CHECK(notesOf(store) == std::vector<TrackNote>{
                                TrackNote{3, 62, kMaxChords, lastStart - 1 - lastChordStart, kMinTrackNoteTicks + 1, 100},
                                TrackNote{1, 60, kMaxChords, lastStart - lastChordStart, kMinTrackNoteTicks, 100},
                                TrackNote{2, 61, kMaxChords, lastStart - lastChordStart, kMinTrackNoteTicks, 100},
                                TrackNote{4, 63, kMaxChords, lastStart - lastChordStart, kMinTrackNoteTicks, 100}});
}

// --- removeNotes -----------------------------------------------------------------------------

TEST_CASE("removeNotes: the listed notes that exist, as one undo step; unknown ids skipped") {
    DocumentStore store = threeChordsAndBass();
    REQUIRE(store.insertNotes(1, {ns(36, 0, 480), ns(38, 480, 480), ns(40, 960, 480)}).size() == 3);
    checkOneStep(store, [](DocumentStore& s) { CHECK(s.removeNotes(1, {3, 99, 1, 3})); });
    CHECK(noteIdsOf(store) == std::vector<int>{2});
    CHECK(store.nextNoteId() == 4);
}

TEST_CASE("removeNotes: none existing is a no-op without history or reason; an unknown track is refused") {
    DocumentStore store = threeChordsAndBass();
    REQUIRE(store.addTrack(TrackRole::Lead) == 2);
    REQUIRE(store.insertNotes(1, {ns(36, 0, 480)}) == std::vector<int>{1});
    const DocumentStore reference = store;
    std::string refusal = "stale text";
    CHECK_FALSE(store.removeNotes(1, {98, 99}, &refusal));
    CHECK(refusal.empty());
    CHECK_FALSE(store.removeNotes(1, {}, &refusal));
    CHECK(refusal.empty());
    CHECK_FALSE(store.removeNotes(2, {1}, &refusal));  // note 1 is in another track
    CHECK(refusal.empty());
    CHECK_FALSE(store.removeNotes(3, {1}, &refusal));
    CHECK(refusal == "No track with id 3");
    checkRefused(store, reference);
}

// --- updateNotes -----------------------------------------------------------------------------

TEST_CASE("updateNotes: absolute values, clamped, in one undo step") {
    DocumentStore store = threeChordsAndBass();
    REQUIRE(store.insertNotes(1, {ns(36, 0, 480), ns(38, 480, 480)}).size() == 2);
    NoteEdit a = edit(1);
    a.pitch = 300;
    a.velocity = 64;
    NoteEdit b = edit(2);
    b.lengthTicks = 5;
    b.startTick = 600;
    checkOneStep(store, [&](DocumentStore& s) { CHECK(s.updateNotes(1, {a, b})); });
    CHECK(notesOf(store) == std::vector<TrackNote>{TrackNote{1, 127, 1, 0, 480, 64},
                                                   TrackNote{2, 38, 1, 600, kMinTrackNoteTicks, 100}});
    NoteEdit c = edit(1);
    c.velocity = 0;
    c.pitch = -1;
    c.lengthTicks = 960;
    CHECK(store.updateNotes(1, {c}));
    CHECK(notesOf(store).at(0) == TrackNote{1, 0, 1, 0, 960, 1});
}

TEST_CASE("updateNotes: a start moved across a boundary re-anchors; onto a boundary it belongs to the next chord") {
    DocumentStore store = threeChordsAndBass();
    REQUIRE(store.insertNotes(1, {ns(36, 100, 480), ns(38, kBar + 100, 480)}).size() == 2);
    NoteEdit later = edit(1);
    later.startTick = kBar;  // exactly chord 2's start
    NoteEdit earlier = edit(2);
    earlier.startTick = kBar - 1;  // the last tick of chord 1
    CHECK(store.updateNotes(1, {later, earlier}));
    CHECK(notesOf(store) == std::vector<TrackNote>{TrackNote{2, 38, 1, kBar - 1, 480, 100},
                                                   TrackNote{1, 36, 2, 0, 480, 100}});
    NoteEdit far = edit(2);
    far.startTick = 2 * kBar + 7;
    CHECK(store.updateNotes(1, {far}));
    CHECK(notesOf(store).at(1) == TrackNote{2, 38, 3, 7, 480, 100});  // re-sorted after the edit
    NoteEdit negative = edit(2);
    negative.startTick = -50;  // clamps to 0, which chord 1 owns
    CHECK(store.updateNotes(1, {negative}));
    CHECK(notesOf(store).at(0) == TrackNote{2, 38, 1, 0, 480, 100});
}

TEST_CASE("updateNotes: a start moved across a boundary re-anchors as one undo step that undo and redo round-trip") {
    DocumentStore store = threeChordsAndBass();
    REQUIRE(store.insertNotes(1, {ns(36, kBar - 200, 480)}) == std::vector<int>{1});
    NoteEdit across = edit(1);
    across.pitch = 38;
    across.startTick = kBar + 300;
    checkOneStep(store, [&](DocumentStore& s) { CHECK(s.updateNotes(1, {across})); });
    CHECK(notesOf(store) == std::vector<TrackNote>{TrackNote{1, 38, 2, 300, 480, 100}});
    REQUIRE(store.undo());
    CHECK(notesOf(store) == std::vector<TrackNote>{TrackNote{1, 36, 1, kBar - 200, 480, 100}});
    REQUIRE(store.redo());
    CHECK(notesOf(store) == std::vector<TrackNote>{TrackNote{1, 38, 2, 300, 480, 100}});
}

TEST_CASE("updateNotes: an unchanged start keeps an inactive note's anchor and offset (D15)") {
    DocumentStore store;
    const int first = store.appendChord(kC, 4.0, 100);
    const int second = store.appendChord(kF, 4.0, 100);
    REQUIRE(store.addTrack(TrackRole::Bass) == 1);
    REQUIRE(store.insertNotes(1, {ns(36, 3000, 480)}) == std::vector<int>{1});
    store.setLength(first, 2.0);  // boundaries 0, 1920, 5760: tick 3000 now lies in the second chord
    REQUIRE(notesOf(store) == std::vector<TrackNote>{TrackNote{1, 36, first, 3000, 480, 100}});
    REQUIRE_FALSE(noteActive(store.doc(), notesOf(store).at(0)));
    NoteEdit pitch = edit(1);
    pitch.pitch = 40;
    pitch.startTick = 3000;  // the snapshot's start, re-sent unchanged
    checkOneStep(store, [&](DocumentStore& s) { CHECK(s.updateNotes(1, {pitch})); });
    CHECK(notesOf(store) == std::vector<TrackNote>{TrackNote{1, 40, first, 3000, 480, 100}});
    CHECK_FALSE(noteActive(store.doc(), notesOf(store).at(0)));
    NoteEdit length = edit(1);
    length.startTick = 3000;
    length.lengthTicks = 960;
    CHECK(store.updateNotes(1, {length}));
    CHECK(notesOf(store) == std::vector<TrackNote>{TrackNote{1, 40, first, 3000, 960, 100}});
    NoteEdit moved = edit(1);
    moved.startTick = 3001;  // a real move re-anchors (and so reactivates)
    CHECK(store.updateNotes(1, {moved}));
    CHECK(notesOf(store) == std::vector<TrackNote>{TrackNote{1, 40, second, 3001 - 1920, 960, 100}});
    CHECK(noteActive(store.doc(), notesOf(store).at(0)));
}

TEST_CASE("updateNotes: an unchanged start at or after the end is accepted; only a moved start must have an owner") {
    DocumentStore store;
    const int only = store.appendChord(kC, 4.0, 100);
    REQUIRE(store.addTrack(TrackRole::Bass) == 1);
    REQUIRE(store.insertNotes(1, {ns(36, 3000, 480)}) == std::vector<int>{1});
    store.setLength(only, 2.0);  // the progression ends at 1920, before the note's derived start
    REQUIRE(noteStart(store.doc(), notesOf(store).at(0)) == 3000);
    NoteEdit pitch = edit(1);
    pitch.pitch = 41;
    pitch.startTick = 3000;
    checkOneStep(store, [&](DocumentStore& s) { CHECK(s.updateNotes(1, {pitch})); });
    CHECK(notesOf(store) == std::vector<TrackNote>{TrackNote{1, 41, only, 3000, 480, 100}});
    NoteEdit length = edit(1);
    length.lengthTicks = 1000;
    checkOneStep(store, [&](DocumentStore& s) { CHECK(s.updateNotes(1, {length})); });
    CHECK(notesOf(store) == std::vector<TrackNote>{TrackNote{1, 41, only, 3000, 1000, 100}});
    const DocumentStore reference = store;
    NoteEdit moved = edit(1);
    moved.startTick = 2999;
    std::string refusal;
    CHECK_FALSE(store.updateNotes(1, {moved}, &refusal));
    CHECK(refusal == "A note must start before the end of the progression");
    checkRefused(store, reference);
}

TEST_CASE("a chord edit that would push a note past the note range is refused; the note keeps its place") {
    // 256 chords, the first one beat short: the last starts 960 ticks early, so a note 5 ticks before the end of
    // its 64 beats fits the start domain. Growing the first chord would move it to kMaxNoteTick - 5, past the start
    // domain: refused with the validator's message (Task 2a; before it, this was how a store document got there, and
    // `updateNotes`' clamp of such a derived start is now a defence no store document reaches). A note whose end
    // the growth would push past kMaxNoteTick is refused the same way.
    DocumentStore store;
    const int first = store.appendChord(kC, kMaxLengthBeats - 1.0);
    int last = first;
    for (int i = 1; i < kMaxChords; ++i) {
        last = store.appendChord(kC, kMaxLengthBeats);
    }
    REQUIRE(store.addTrack(TrackRole::Lead) == 1);
    constexpr std::int32_t offset = 64 * kFeelTicksPerBeat - 5;
    REQUIRE(store.insertNotes(1, {ns(60, kMaxNoteTick - kFeelTicksPerBeat - 5, 480)}) == std::vector<int>{1});
    REQUIRE(notesOf(store) == std::vector<TrackNote>{TrackNote{1, 60, last, offset, 480, 100}});
    const DocumentStore reference = store;
    std::string refusal;
    CHECK_FALSE(store.setLength(first, kMaxLengthBeats, &refusal));
    CHECK(refusal == kTimingDomain);
    checkRefused(store, reference);
    CHECK_FALSE(store.setLengths({first}, kMaxLengthBeats, &refusal));
    CHECK(refusal == kTimingDomain);
    checkRefused(store, reference);
    // A note sounding to the very end of the range, 960 ticks earlier: the same growth would push its end past it.
    NoteEdit earlier = edit(1);
    earlier.startTick = kMaxNoteTick - 2 * kFeelTicksPerBeat;
    earlier.lengthTicks = 2 * kFeelTicksPerBeat;
    REQUIRE(store.updateNotes(1, {earlier}));
    const DocumentStore toTheEnd = store;
    CHECK_FALSE(store.setLength(first, kMaxLengthBeats, &refusal));
    CHECK(refusal == kTimingDomain);
    checkRefused(store, toTheEnd);
}

TEST_CASE("updateNotes: a start at or after the end, an unknown id or a repeated id refuses the whole edit") {
    DocumentStore store = threeChordsAndBass();
    REQUIRE(store.insertNotes(1, {ns(36, 0, 480), ns(38, 480, 480)}).size() == 2);
    const DocumentStore reference = store;
    NoteEdit pitchOnly = edit(1);
    pitchOnly.pitch = 50;
    NoteEdit pastEnd = edit(2);
    pastEnd.startTick = 3 * kBar;
    NoteEdit unknown = edit(99);
    unknown.pitch = 40;
    NoteEdit again = edit(1);
    again.pitch = 51;
    std::string refusal;
    CHECK_FALSE(store.updateNotes(1, {pitchOnly, pastEnd}, &refusal));
    CHECK(refusal == "A note must start before the end of the progression");
    refusal.clear();
    CHECK_FALSE(store.updateNotes(1, {pitchOnly, unknown}, &refusal));
    CHECK(refusal == "No note with id 99 in track 1");
    refusal.clear();
    CHECK_FALSE(store.updateNotes(1, {pitchOnly, again}, &refusal));
    CHECK_FALSE(refusal.empty());
    refusal.clear();
    CHECK_FALSE(store.updateNotes(4, {pitchOnly}, &refusal));
    CHECK(refusal == "No track with id 4");
    checkRefused(store, reference);
}

TEST_CASE("updateNotes: values equal to the current ones, or no fields, are a no-op without history or reason") {
    DocumentStore store = threeChordsAndBass();
    REQUIRE(store.insertNotes(1, {ns(36, kBar + 10, 480, 127)}).size() == 1);
    const DocumentStore reference = store;
    NoteEdit same = edit(1);
    same.pitch = 36;
    same.startTick = kBar + 10;
    same.lengthTicks = 480;
    same.velocity = 127;
    NoteEdit clampsToSame = edit(1);
    clampsToSame.velocity = 500;
    std::string refusal = "stale text";
    CHECK_FALSE(store.updateNotes(1, {same}, &refusal));
    CHECK(refusal.empty());
    CHECK_FALSE(store.updateNotes(1, {clampsToSame}, &refusal));
    CHECK(refusal.empty());
    CHECK_FALSE(store.updateNotes(1, {edit(1)}, &refusal));
    CHECK(refusal.empty());
    CHECK_FALSE(store.updateNotes(1, {}, &refusal));
    CHECK(refusal.empty());
    checkRefused(store, reference);
}

TEST_CASE("updateNotes: a length alone clamps against the note's current start; a new start re-clamps the length") {
    DocumentStore store = fullDocumentAndLead();
    constexpr std::int32_t lastChordStart = kMaxNoteTick - 64 * kFeelTicksPerBeat;
    REQUIRE(store.insertNotes(1, {ns(60, kMaxNoteTick - 100, 30), ns(62, lastChordStart, 3000)}) ==
            std::vector<int>{1, 2});
    NoteEdit longer = edit(1);
    longer.lengthTicks = 5000;
    CHECK(store.updateNotes(1, {longer}));
    CHECK(notesOf(store).at(1) == TrackNote{1, 60, kMaxChords, 64 * 960 - 100, 100, 100});
    NoteEdit moved = edit(2);
    moved.startTick = kMaxNoteTick - 40;  // its 3000-tick length no longer fits
    CHECK(store.updateNotes(1, {moved}));
    CHECK(notesOf(store).at(1) == TrackNote{2, 62, kMaxChords, 64 * 960 - 40, 40, 100});
}

// --- counters, replace --------------------------------------------------------------------

TEST_CASE("replace: derives the track and note counters one past the largest ids, or keeps explicit ones") {
    Document doc;
    doc.events.push_back(ChordEvent{1, kC, 4.0, 100});
    doc.tracks.push_back(Track{3, "Bass", TrackRole::Bass, false, false, {TrackNote{8, 36, 1, 0, 480, 100}}});
    doc.tracks.push_back(Track{2, "Lead", TrackRole::Lead, true, false, {TrackNote{11, 72, 1, 0, 480, 100}}});
    DocumentStore store = threeChordsAndBass();
    store.replace(doc, 2);
    CHECK(store.doc() == doc);
    CHECK(store.nextTrackId() == 4);
    CHECK(store.nextNoteId() == 12);
    CHECK(store.addTrack(TrackRole::Other) == 4);
    CHECK(store.insertNotes(2, {ns(74, 0, 30)}) == std::vector<int>{12});

    DocumentStore explicitCounters;
    explicitCounters.replace(doc, 2, 0, 40, 50);
    CHECK(explicitCounters.nextTrackId() == 40);
    CHECK(explicitCounters.nextNoteId() == 50);

    DocumentStore none = threeChordsAndBass();
    REQUIRE(none.insertNotes(1, {ns(36, 0, 30)}).size() == 1);
    none.replace(Document{}, 1);
    CHECK(none.doc().tracks.empty());
    CHECK(none.nextTrackId() == 1);
    CHECK(none.nextNoteId() == 1);
}

TEST_CASE("findTrackIndex: the position of a track, -1 for an unknown id") {
    DocumentStore store = threeChordsAndBass();
    REQUIRE(store.addTrack(TrackRole::Lead) == 2);
    CHECK(store.findTrackIndex(1) == 0);
    CHECK(store.findTrackIndex(2) == 1);
    CHECK(store.findTrackIndex(3) == -1);
    CHECK(store.findTrackIndex(kNoTrackId) == -1);
}

TEST_CASE("revision: every track and note edit moves it once; refusals and no-ops leave it") {
    DocumentStore store = threeChords();
    std::uint64_t r = store.revision();
    const auto bumped = [&](bool expectBump) {
        const std::uint64_t now = store.revision();
        CHECK(now == (expectBump ? r + 1 : r));
        r = now;
    };
    REQUIRE(store.addTrack(TrackRole::Bass) == 1);
    bumped(true);
    CHECK(store.patchTrack(1, std::string{"Low"}, TrackRole::Lead));
    bumped(true);
    CHECK_FALSE(store.patchTrack(1, std::string{"Low"}, std::nullopt));
    bumped(false);
    REQUIRE(store.insertNotes(1, {ns(36, 0, 480), ns(38, 480, 480)}).size() == 2);
    bumped(true);
    CHECK(store.insertNotes(1, {ns(36, 3 * kBar, 480)}).empty());
    bumped(false);
    NoteEdit e = edit(1);
    e.pitch = 40;
    CHECK(store.updateNotes(1, {e}));
    bumped(true);
    CHECK_FALSE(store.updateNotes(1, {e}));
    bumped(false);
    CHECK(store.removeNotes(1, {2}));
    bumped(true);
    CHECK_FALSE(store.removeNotes(1, {2}));
    bumped(false);
    REQUIRE(store.addTrack(TrackRole::Lead) == 2);
    bumped(true);
    CHECK(store.moveTrack(2, 0));
    bumped(true);
    CHECK(store.removeTrack(2));
    bumped(true);
    CHECK_FALSE(store.removeTrack(2));
    bumped(false);
}

// --- the track invariant (D7) and the playback limits (D10) ---------------------------------

namespace {

/// A store of `n` four-beat C chords (ids 1..n): boundaries at multiples of kBar.
DocumentStore bars(int n) {
    DocumentStore store;
    for (int i = 0; i < n; ++i) {
        REQUIRE(store.appendChord(kC, 4.0, 100) == i + 1);
    }
    return store;
}

/// `threeChords()`'s chords (ids 1..3, boundaries 0, 3840, 7680, 11520) with `tracks`: a hand-built document.
Document threeChordDoc(std::vector<Track> tracks) {
    Document doc = threeChords().doc();
    doc.tracks = std::move(tracks);
    return doc;
}

/// kMaxChords chords of kMaxLengthBeats (ids 1..kMaxChords), ending at kMaxNoteTick, with `tracks`.
Document fullDoc(std::vector<Track> tracks) {
    Document doc;
    for (int i = 0; i < kMaxChords; ++i) {
        doc.events.push_back(ChordEvent{i + 1, kC, kMaxLengthBeats, 100});
    }
    doc.tracks = std::move(tracks);
    return doc;
}

TrackNote tn(int id, int pitch, int anchor, std::int32_t offset, std::int32_t length, int velocity = 100) {
    return TrackNote{id, pitch, anchor, offset, length, velocity};
}

Track track(int id, std::vector<TrackNote> notes = {}) {
    return Track{id, "T", TrackRole::Other, false, false, std::move(notes)};
}

/// validateTracks with generous counters, returning the message ("" when valid).
std::string whyInvalid(const Document& doc, int nextTrackId = 1000, int nextNoteId = 100000) {
    std::string error = "stale";
    const bool ok = validateTracks(doc, nextTrackId, nextNoteId, error);
    CHECK(ok == error.empty());
    return error;
}

const std::string kPolyphonyMessage =
    "At most " + std::to_string(kMaxTrackPolyphony) + " track notes can sound at once";
const std::string kOnsetMessage =
    "At most " + std::to_string(kMaxTrackOnsetsPerBeat) + " notes can start within one beat across all tracks";

}  // namespace

TEST_CASE("validateTracks: a document the store built is valid with the store's counters, not with lower ones") {
    DocumentStore store = threeChordsAndBass();
    REQUIRE(store.addTrack(TrackRole::Lead) == 2);
    REQUIRE(store.insertNotes(1, {ns(36, 0, 480), ns(38, 480, 480)}) == std::vector<int>{1, 2});
    REQUIRE(store.insertNotes(2, {ns(72, 0, 480)}) == std::vector<int>{3});
    std::string error = "stale";
    CHECK(validateTracks(store.doc(), store.nextTrackId(), store.nextNoteId(), error));
    CHECK(error.empty());
    CHECK_FALSE(validateTracks(store.doc(), store.nextTrackId(), 3, error));  // note 3 at the counter
    CHECK_FALSE(error.empty());
    CHECK_FALSE(validateTracks(store.doc(), 2, store.nextNoteId(), error));  // track 2 at the counter
    CHECK_FALSE(error.empty());
    CHECK(whyInvalid(Document{}, 1, 1).empty());
    CHECK_FALSE(whyInvalid(Document{}, 0, 1).empty());  // counters start at 1
    CHECK_FALSE(whyInvalid(Document{}, 1, 0).empty());
}

TEST_CASE("addTrack / insertNotes: validate against the counters they will publish, not today's") {
    DocumentStore store = threeChords();
    const int firstTrack = store.nextTrackId();
    REQUIRE(store.addTrack(TrackRole::Bass) == firstTrack);  // id == today's counter: valid only with the next one
    CHECK(store.nextTrackId() == firstTrack + 1);
    const int firstNote = store.nextNoteId();
    REQUIRE(store.insertNotes(firstTrack, {ns(36, 0, 480), ns(38, 480, 480), ns(40, 960, 480)}) ==
            std::vector<int>{firstNote, firstNote + 1, firstNote + 2});
    CHECK(store.nextNoteId() == firstNote + 3);
    std::string error;
    CHECK(validateTracks(store.doc(), store.nextTrackId(), store.nextNoteId(), error));
    CHECK_FALSE(validateTracks(store.doc(), store.nextTrackId(), firstNote, error));  // today's counter refuses it
    CHECK_FALSE(validateTracks(store.doc(), firstTrack, store.nextNoteId(), error));
}

TEST_CASE("validateTracks: track and note ids from 1, unique (note ids across all tracks), below the counters") {
    CHECK(whyInvalid(threeChordDoc({track(1, {tn(1, 36, 1, 0, 480)}), track(2, {tn(2, 72, 1, 0, 480)})})).empty());
    CHECK_FALSE(
        whyInvalid(threeChordDoc({track(1, {tn(1, 36, 1, 0, 480)}), track(2, {tn(1, 72, 1, 0, 480)})})).empty());
    CHECK_FALSE(whyInvalid(threeChordDoc({track(1, {tn(1, 36, 1, 0, 480), tn(1, 38, 1, 0, 480)})})).empty());
    CHECK_FALSE(whyInvalid(threeChordDoc({track(1), track(1)})).empty());
    CHECK_FALSE(whyInvalid(threeChordDoc({track(0)})).empty());
    CHECK_FALSE(whyInvalid(threeChordDoc({track(-3)})).empty());
    CHECK_FALSE(whyInvalid(threeChordDoc({track(1, {tn(0, 36, 1, 0, 480)})})).empty());
    CHECK_FALSE(whyInvalid(threeChordDoc({track(1, {tn(-1, 36, 1, 0, 480)})})).empty());
    // At or past the counters.
    const Document doc = threeChordDoc({track(4, {tn(9, 36, 1, 0, 480)})});
    CHECK(whyInvalid(doc, 5, 10).empty());
    CHECK_FALSE(whyInvalid(doc, 4, 10).empty());
    CHECK_FALSE(whyInvalid(doc, 5, 9).empty());
    CHECK_FALSE(whyInvalid(doc, 5, 2).empty());
}

TEST_CASE("validateTracks: a dangling anchor is rejected without deriving a start; extreme values never overflow") {
    constexpr std::int32_t big = std::numeric_limits<std::int32_t>::max();
    CHECK_FALSE(whyInvalid(threeChordDoc({track(1, {tn(1, 36, 99, 0, 480)})})).empty());
    CHECK_FALSE(whyInvalid(threeChordDoc({track(1, {tn(1, 36, 99, big, big)})})).empty());
    CHECK_FALSE(whyInvalid(threeChordDoc({track(1, {tn(1, 36, kNoEventId, 0, 480)})})).empty());
    Document noChords;
    noChords.tracks.push_back(track(1, {tn(1, 36, 1, 0, 480)}));
    CHECK_FALSE(whyInvalid(noChords).empty());
    noChords.tracks.front().notes.clear();
    CHECK(whyInvalid(noChords).empty());  // tracks need no chords, notes do
    CHECK_FALSE(whyInvalid(threeChordDoc({track(1, {tn(1, 36, 3, big, 480)})})).empty());
    CHECK_FALSE(whyInvalid(threeChordDoc({track(1, {tn(1, 36, 3, 0, big)})})).empty());
    CHECK_FALSE(whyInvalid(threeChordDoc({track(1, {tn(1, 36, 3, big, big)})})).empty());
    CHECK_FALSE(whyInvalid(threeChordDoc({track(1, {tn(1, 36, 3, std::numeric_limits<std::int32_t>::min(), 480)})}))
                    .empty());
    CHECK_FALSE(whyInvalid(threeChordDoc({track(1, {tn(1, 36, 3, 0, std::numeric_limits<std::int32_t>::min())})}))
                    .empty());
    CHECK(trackPolyphony(threeChordDoc({track(1, {tn(1, 36, 99, 0, 480)})})) == 0);  // the helpers skip it too
    CHECK(densestOnsetWindow(threeChordDoc({track(1, {tn(1, 36, 99, 0, 480)})})) == 0);
}

TEST_CASE("validateTracks: notes outside D1's domain are rejected; its edges are accepted") {
    const auto one = [](TrackNote n) { return whyInvalid(threeChordDoc({track(1, {n})})); };
    CHECK(one(tn(1, 0, 1, 0, kMinTrackNoteTicks, 1)).empty());
    CHECK(one(tn(1, 127, 1, 0, kMinTrackNoteTicks, 127)).empty());
    CHECK_FALSE(one(tn(1, -1, 1, 0, 480)).empty());
    CHECK_FALSE(one(tn(1, 128, 1, 0, 480)).empty());
    CHECK_FALSE(one(tn(1, 60, 1, 0, 480, 0)).empty());
    CHECK_FALSE(one(tn(1, 60, 1, 0, 480, 128)).empty());
    CHECK_FALSE(one(tn(1, 60, 1, -1, 480)).empty());
    CHECK_FALSE(one(tn(1, 60, 1, 0, kMinTrackNoteTicks - 1)).empty());
    CHECK(one(tn(1, 60, 1, 0, kMaxNoteTick)).empty());  // the whole domain from 0
    CHECK_FALSE(one(tn(1, 60, 1, 0, kMaxNoteTick + 1)).empty());
    CHECK(one(tn(1, 60, 2, 3000, 480)).empty());  // an inactive note (past its chord) inside the domain is fine
    // The end of the domain, in the longest document: the last chord starts at kMaxNoteTick - 64 beats.
    constexpr std::int32_t lastChord = kMaxNoteTick - 64 * kFeelTicksPerBeat;
    const auto atEnd = [](std::int32_t offset, std::int32_t length) {
        return whyInvalid(fullDoc({track(1, {tn(1, 60, kMaxChords, offset, length)})}));
    };
    CHECK(atEnd(kMaxNoteTick - kMinTrackNoteTicks - lastChord, kMinTrackNoteTicks).empty());
    CHECK_FALSE(atEnd(kMaxNoteTick - kMinTrackNoteTicks - lastChord + 1, kMinTrackNoteTicks).empty());
    CHECK_FALSE(atEnd(kMaxNoteTick - kMinTrackNoteTicks - lastChord, kMinTrackNoteTicks + 1).empty());
    CHECK(atEnd(0, 64 * kFeelTicksPerBeat).empty());
    CHECK_FALSE(atEnd(0, 64 * kFeelTicksPerBeat + 1).empty());
}

TEST_CASE("validateTracks: at most kMaxTracks tracks, names within kMaxTrackNameBytes, notes in order") {
    std::vector<Track> tracks;
    for (int i = 1; i <= kMaxTracks; ++i) {
        tracks.push_back(track(i));
    }
    CHECK(whyInvalid(threeChordDoc(tracks)).empty());
    tracks.push_back(track(kMaxTracks + 1));
    CHECK_FALSE(whyInvalid(threeChordDoc(tracks)).empty());
    Track named = track(1);
    named.name = std::string(static_cast<std::size_t>(kMaxTrackNameBytes), 'x');
    CHECK(whyInvalid(threeChordDoc({named})).empty());
    named.name.push_back('x');
    CHECK_FALSE(whyInvalid(threeChordDoc({named})).empty());
    // Sorted by (derived start, pitch, id): a later chord with a smaller offset comes later.
    CHECK(whyInvalid(threeChordDoc({track(1, {tn(2, 40, 1, 100, 30), tn(1, 36, 2, 0, 30)})})).empty());
    CHECK_FALSE(whyInvalid(threeChordDoc({track(1, {tn(1, 36, 2, 0, 30), tn(2, 40, 1, 100, 30)})})).empty());
    CHECK(whyInvalid(threeChordDoc({track(1, {tn(2, 36, 1, 0, 30), tn(1, 40, 1, 0, 30)})})).empty());
    CHECK_FALSE(whyInvalid(threeChordDoc({track(1, {tn(1, 40, 1, 0, 30), tn(2, 36, 1, 0, 30)})})).empty());
    CHECK(whyInvalid(threeChordDoc({track(1, {tn(1, 36, 1, 0, 30), tn(2, 36, 1, 0, 30)})})).empty());
    CHECK_FALSE(whyInvalid(threeChordDoc({track(1, {tn(2, 36, 1, 0, 30), tn(1, 36, 1, 0, 30)})})).empty());
}

TEST_CASE("validateTracks: at most kMaxNotesPerTrack per track, inactive notes counted; the limits skip them") {
    // A one-bar chord and a long one; every note is anchored to the first past its end, so inactive.
    Document doc;
    doc.events.push_back(ChordEvent{1, kC, 4.0, 100});
    doc.events.push_back(ChordEvent{2, kF, kMaxLengthBeats, 100});
    std::vector<TrackNote> notes;
    for (int i = 0; i < kMaxNotesPerTrack; ++i) {
        notes.push_back(tn(i + 1, 60, 1, kBar + i, 960));  // all starting within a few beats, overlapping
    }
    doc.tracks.push_back(track(1, notes));
    CHECK(whyInvalid(doc).empty());
    CHECK(trackPolyphony(doc) == 0);
    CHECK(densestOnsetWindow(doc) == 0);
    doc.tracks.front().notes.push_back(tn(kMaxNotesPerTrack + 1, 60, 1, kBar + kMaxNotesPerTrack, 960));
    CHECK_FALSE(whyInvalid(doc).empty());

    // The store counts them too: a full track of inactive notes refuses one more.
    doc.tracks.front().notes.pop_back();
    DocumentStore store;
    store.replace(doc, 3);
    const DocumentStore reference = store;
    std::string refusal;
    CHECK(store.insertNotes(1, {ns(60, kBar, 30)}, &refusal).empty());
    CHECK(refusal == "At most " + std::to_string(kMaxNotesPerTrack) + " notes per track");
    checkRefused(store, reference);
}

TEST_CASE("polyphony: at the cap accepted, one more refused, across tracks and muted included; touching notes don't overlap") {
    // Note i starts at beat i and lasts kMaxTrackPolyphony beats: all of them sound in the last beat before the
    // first ends, at most one starts in any beat.
    constexpr int cap = kMaxTrackPolyphony;
    DocumentStore store = bars(cap / 4 + 4);
    REQUIRE(store.addTrack(TrackRole::Bass) == 1);
    REQUIRE(store.addTrack(TrackRole::Lead) == 2);
    for (int i = 0; i < cap; ++i) {
        REQUIRE(store.insertNotes(1 + i % 2, {ns(40 + i, i * kFeelTicksPerBeat, cap * kFeelTicksPerBeat)}).size() == 1);
    }
    CHECK(trackPolyphony(store.doc()) == cap);
    REQUIRE(store.setTrackMute(2, true));  // muted notes still count (un-muting must never break the limit)
    const DocumentStore reference = store;
    constexpr std::int32_t firstEnd = cap * kFeelTicksPerBeat;
    std::string refusal;
    CHECK(store.insertNotes(1, {ns(100, firstEnd - 1, 30)}, &refusal).empty());
    CHECK(refusal == kPolyphonyMessage);
    checkRefused(store, reference);
    CHECK(store.insertNotes(2, {ns(100, firstEnd - 1, 30)}, &refusal).empty());
    CHECK(refusal == kPolyphonyMessage);
    checkRefused(store, reference);
    // Starting exactly where the first note ends (end == start): no overlap, still at the cap.
    const std::vector<int> touching = store.insertNotes(1, {ns(100, firstEnd, 30)}, &refusal);
    REQUIRE(touching.size() == 1);
    CHECK(refusal.empty());
    CHECK(trackPolyphony(store.doc()) == cap);
    // updateNotes validates too: moving it one tick earlier, or the first note one tick longer, is refused.
    const DocumentStore touchingRef = store;
    NoteEdit earlier = edit(touching.front());
    earlier.startTick = firstEnd - 1;
    CHECK_FALSE(store.updateNotes(1, {earlier}, &refusal));
    CHECK(refusal == kPolyphonyMessage);
    checkRefused(store, touchingRef);
    NoteEdit longer = edit(1);
    longer.lengthTicks = firstEnd + 1;
    CHECK_FALSE(store.updateNotes(1, {longer}, &refusal));
    CHECK(refusal == kPolyphonyMessage);
    checkRefused(store, touchingRef);
}

TEST_CASE("onsets: at the cap within one beat accepted, one more refused; the window slides across a bar line") {
    constexpr int cap = kMaxTrackOnsetsPerBeat;
    constexpr std::int32_t step = kFeelTicksPerBeat / cap;
    static_assert(step >= kMinTrackNoteTicks, "the notes below must not overlap, so polyphony stays out of it");
    constexpr std::int32_t base = kBar - kFeelTicksPerBeat / 2;  // the beat straddles the first bar line
    DocumentStore store = threeChordsAndBass();
    REQUIRE(store.addTrack(TrackRole::Lead) == 2);
    for (int j = 0; j < cap; ++j) {
        REQUIRE(store.insertNotes(1 + j % 2, {ns(60 + j % 12, base + j * step, kMinTrackNoteTicks)}).size() == 1);
    }
    CHECK(densestOnsetWindow(store.doc()) == cap);
    CHECK(notesOf(store, 0).front().anchorEventId == 1);
    CHECK(notesOf(store, 0).back().anchorEventId == 2);  // both chords share the window
    REQUIRE(store.setTrackMute(2, true));
    const DocumentStore reference = store;
    std::string refusal;
    CHECK(store.insertNotes(1, {ns(90, base + kFeelTicksPerBeat - 1, 30)}, &refusal).empty());  // [base, base + 960)
    CHECK(refusal == kOnsetMessage);
    checkRefused(store, reference);
    CHECK(store.insertNotes(2, {ns(90, base - 1, 30)}, &refusal).empty());  // [base - 1, base + 959)
    CHECK(refusal == kOnsetMessage);
    checkRefused(store, reference);
    // One beat after the first start: the window [base + step, base + step + 960) holds the others and it.
    CHECK(store.insertNotes(1, {ns(90, base + kFeelTicksPerBeat, 30)}, &refusal).size() == 1);
    CHECK(refusal.empty());
    CHECK(densestOnsetWindow(store.doc()) == cap);
}

TEST_CASE("the limits count active notes only: notes a shorter chord made inactive leave room") {
    constexpr int cap = kMaxTrackPolyphony;
    DocumentStore store = threeChordsAndBass();
    std::vector<NoteSpec> chord;
    for (int i = 0; i < cap; ++i) {
        chord.push_back(ns(40 + i, 2000, 480));
    }
    REQUIRE(store.insertNotes(1, chord).size() == static_cast<std::size_t>(cap));
    std::string refusal;
    CHECK(store.insertNotes(1, {ns(90, 2000, 480)}, &refusal).empty());
    CHECK(refusal == kPolyphonyMessage);
    store.setLength(1, 2.0);  // boundaries 0, 1920, ...: offset 2000 is past the first chord now
    CHECK(trackPolyphony(store.doc()) == 0);
    CHECK(densestOnsetWindow(store.doc()) == 0);
    REQUIRE(store.insertNotes(1, chord, &refusal).size() == static_cast<std::size_t>(cap));  // tick 2000 again
    CHECK(refusal.empty());
    CHECK(trackPolyphony(store.doc()) == cap);
    std::string error;
    CHECK(validateTracks(store.doc(), store.nextTrackId(), store.nextNoteId(), error));
}

TEST_CASE("trackPolyphony / densestOnsetWindow: 0 without notes; touching notes don't stack; coincident starts do") {
    CHECK(trackPolyphony(Document{}) == 0);
    CHECK(densestOnsetWindow(Document{}) == 0);
    const Document doc = threeChordDoc({track(1, {tn(1, 36, 1, 0, 480), tn(2, 38, 1, 480, 480), tn(3, 40, 1, 480, 30)}),
                                        track(2, {tn(4, 72, 1, 470, 20), tn(5, 74, 2, 0, 30)})});
    CHECK(trackPolyphony(doc) == 3);       // at 480..489: 2, 3 and 4 (1 has ended)
    CHECK(densestOnsetWindow(doc) == 4);   // [0, 960): 0, 470, 480, 480
    CHECK(densestOnsetWindow(threeChordDoc({track(1, {tn(1, 36, 1, 0, 30), tn(2, 36, 1, 960, 30)})})) == 1);
    CHECK(densestOnsetWindow(threeChordDoc({track(1, {tn(1, 36, 1, 0, 30), tn(2, 36, 1, 959, 30)})})) == 2);
}

TEST_CASE("a lengthen that would reactivate notes past the cap is refused; at the cap, edits that add no sound commit") {
    // Before Task 2a this lengthen was the one way to put a store's document past a cap, on which every track edit
    // was then shown to refuse. Chord timing edits validate now, so a store's document is always valid; addTrack,
    // patchTrack, moveTrack, removeTrack and removeNotes cannot make any note sound, so the limits can no longer
    // refuse them, and here they commit at the cap instead.
    constexpr int cap = kMaxTrackPolyphony;
    DocumentStore store = threeChordsAndBass();
    std::vector<NoteSpec> early;
    std::vector<NoteSpec> late;
    for (int i = 0; i < cap; ++i) {
        early.push_back(ns(40 + i, 2000, 3000));
        late.push_back(ns(60 + i, 2000, 480));
    }
    REQUIRE(store.addTrack(TrackRole::Lead) == 2);
    const std::vector<int> earlyIds = store.insertNotes(1, early);
    REQUIRE(earlyIds.size() == static_cast<std::size_t>(cap));
    std::string refusal;
    REQUIRE(store.setLength(1, 2.0, &refusal));  // the early notes go inactive
    REQUIRE(store.insertNotes(1, late).size() == static_cast<std::size_t>(cap));  // offset 80 in the second chord
    REQUIRE(trackPolyphony(store.doc()) == cap);
    const DocumentStore reference = store;
    CHECK_FALSE(store.setLength(1, 4.0, &refusal));  // the early ones would sound again, 2000..5000, over 3920
    CHECK(refusal == kTimingPolyphony);
    checkRefused(store, reference);
    CHECK(store.addTrack(TrackRole::Lead, std::nullopt, &refusal) == 3);
    CHECK(refusal.empty());
    CHECK(store.patchTrack(1, std::string{"Low"}, std::nullopt, &refusal));
    CHECK(store.moveTrack(3, 0, &refusal));
    CHECK(store.removeTrack(3, &refusal));
    CHECK(store.removeNotes(1, {earlyIds.front()}, &refusal));
    CHECK(refusal.empty());
    CHECK(trackPolyphony(store.doc()) == cap);
    CHECK_FALSE(store.setLength(1, 4.0, &refusal));  // seven of them would still sound over the late ones
    CHECK(refusal == kTimingPolyphony);
    CHECK(store.removeNotes(1, earlyIds, &refusal));
    CHECK(store.setLength(1, 4.0, &refusal));
    CHECK(refusal.empty());
    CHECK(trackPolyphony(store.doc()) == cap);
}

TEST_CASE("removeChord takes its notes along: insertNotes and updateNotes on the same track then succeed") {
    // Before Task 2a a removed chord left its notes behind with a dangling anchor, and the note edits refused
    // ("Note 1 belongs to no chord"). The removal now deletes them, so no store document holds a dangling anchor;
    // the note edits keep that guard as a defence, unreachable through the store.
    DocumentStore store;
    store.appendChord(kC, 4.0, 100);
    const int second = store.appendChord(kF, 4.0, 100);
    REQUIRE(store.addTrack(TrackRole::Bass) == 1);
    REQUIRE(store.insertNotes(1, {ns(36, 0, 480), ns(38, kBar, 480)}) == std::vector<int>{1, 2});
    REQUIRE(store.removeChord(1));
    CHECK(notesOf(store) == std::vector<TrackNote>{TrackNote{2, 38, second, 0, 480, 100}});
    std::string refusal;
    CHECK(store.insertNotes(1, {ns(40, 960, 480)}, &refusal) == std::vector<int>{3});
    CHECK(refusal.empty());
    NoteEdit pitchOnly = edit(2);
    pitchOnly.pitch = 50;
    CHECK(store.updateNotes(1, {pitchOnly}, &refusal));
    CHECK(refusal.empty());
    CHECK(notesOf(store) ==
          std::vector<TrackNote>{TrackNote{2, 50, second, 0, 480, 100}, TrackNote{3, 40, second, 960, 480, 100}});
}

// --- lane mute and solo (D8, live state) ----------------------------------------------------

TEST_CASE("laneAudible: no solo anywhere, every unmuted lane; any solo, only soloed lanes, mute ignored on them") {
    CHECK(laneAudible(false, false, false));
    CHECK_FALSE(laneAudible(true, false, false));
    CHECK_FALSE(laneAudible(false, false, true));
    CHECK_FALSE(laneAudible(true, false, true));
    CHECK(laneAudible(false, true, true));
    CHECK(laneAudible(true, true, true));
}

TEST_CASE("chordsAudible / trackAudible: the audibility table over chords and tracks") {
    DocumentStore store = threeChordsAndBass();
    REQUIRE(store.addTrack(TrackRole::Lead) == 2);
    REQUIRE(store.addTrack(TrackRole::Other) == 3);
    const auto audible = [&store]() {
        std::vector<bool> lanes{chordsAudible(store.doc())};
        for (std::size_t i = 0; i < store.doc().tracks.size(); ++i) {
            lanes.push_back(trackAudible(store.doc(), i));
        }
        return lanes;
    };
    using Lanes = std::vector<bool>;
    CHECK(audible() == Lanes{true, true, true, true});  // no solo, nothing muted
    REQUIRE(store.setTrackMute(1, true));
    CHECK(audible() == Lanes{true, false, true, true});
    REQUIRE(store.setTrackSolo(2, true));  // one solo: only it
    CHECK(audible() == Lanes{false, false, true, false});
    REQUIRE(store.setTrackMute(2, true));  // muted and soloed: the solo wins
    CHECK(audible() == Lanes{false, false, true, false});
    store.setChordsSolo(true);  // chords soloed too
    CHECK(audible() == Lanes{true, false, true, false});
    REQUIRE(store.setTrackSolo(2, false));  // chords alone soloed
    CHECK(audible() == Lanes{true, false, false, false});
    REQUIRE(store.setTrackSolo(1, true));  // a muted track soloed
    CHECK(audible() == Lanes{true, true, false, false});
    REQUIRE(store.setTrackSolo(1, false));
    store.setChordsSolo(false);
    store.setChordsMute(true);
    REQUIRE(store.setTrackMute(3, true));  // everything muted, no solo
    CHECK(audible() == Lanes{false, false, false, false});
}

TEST_CASE("setTrackMute / setTrackSolo: false for an unknown id or no change; live: no history, no revision") {
    DocumentStore store = threeChordsAndBass();
    REQUIRE(store.insertNotes(1, {ns(36, 0, 480)}).size() == 1);
    const DocumentStore reference = store;
    const Document before = store.doc();
    CHECK_FALSE(store.setTrackMute(7, true));
    CHECK_FALSE(store.setTrackSolo(7, true));
    CHECK_FALSE(store.setTrackMute(1, false));
    CHECK_FALSE(store.setTrackSolo(1, false));
    CHECK(store.doc() == before);
    CHECK(store.setTrackMute(1, true));
    CHECK_FALSE(store.setTrackMute(1, true));
    CHECK(store.setTrackSolo(1, true));
    CHECK(trackAt(store, 0).mute);
    CHECK(trackAt(store, 0).solo);
    CHECK(store.doc() != before);  // live changes count for equality (they dirty the host, D17)
    CHECK(store.revision() == reference.revision());
    // Not history: the one undo step is still the insert, and it keeps the flags.
    REQUIRE(store.undo());
    CHECK(notesOf(store).empty());
    CHECK(trackAt(store, 0).mute);
    CHECK(trackAt(store, 0).solo);
    REQUIRE(store.undo());  // the addTrack
    CHECK(store.doc().tracks.empty());
    REQUIRE(store.undo());
    REQUIRE(store.undo());
    REQUIRE(store.undo());  // the three chords
    CHECK_FALSE(store.undo());
}

TEST_CASE("track mute and solo survive undo and redo by track id; a track absent now keeps its stored flags") {
    DocumentStore store = threeChordsAndBass();
    REQUIRE(store.addTrack(TrackRole::Lead) == 2);
    REQUIRE(store.insertNotes(1, {ns(36, 0, 480)}).size() == 1);
    REQUIRE(store.moveTrack(2, 0));  // order Lead, Bass: flags follow ids, not positions
    REQUIRE(store.setTrackMute(1, true));
    REQUIRE(store.setTrackSolo(2, true));
    REQUIRE(store.undo());  // the move: Bass, Lead again
    CHECK(trackIdsOf(store) == std::vector<int>{1, 2});
    CHECK(trackAt(store, 0).mute);
    CHECK_FALSE(trackAt(store, 0).solo);
    CHECK_FALSE(trackAt(store, 1).mute);
    CHECK(trackAt(store, 1).solo);
    REQUIRE(store.setTrackMute(1, false));
    REQUIRE(store.redo());
    CHECK(trackIdsOf(store) == std::vector<int>{2, 1});
    CHECK_FALSE(trackAt(store, 1).mute);
    CHECK(trackAt(store, 0).solo);
    // Removing a muted track and undoing brings it back with the flags it had.
    REQUIRE(store.setTrackMute(2, true));
    REQUIRE(store.removeTrack(2));
    REQUIRE(store.undo());
    CHECK(trackIdsOf(store) == std::vector<int>{2, 1});
    CHECK(trackAt(store, 0).mute);
    CHECK(trackAt(store, 0).solo);
}

TEST_CASE("setChordsMute / setChordsSolo: live, kept by undo and redo, no history, no revision") {
    DocumentStore store = threeChordsAndBass();
    const std::uint64_t r = store.revision();
    const Document before = store.doc();
    CHECK(store.setChordsMute(true));
    CHECK(store.setChordsSolo(true));
    CHECK_FALSE(store.setChordsMute(true));  // no change
    CHECK_FALSE(store.setChordsSolo(true));
    CHECK(store.doc().chordsMuted);
    CHECK(store.doc().chordsSolo);
    CHECK(store.doc() != before);
    CHECK(store.revision() == r);
    REQUIRE(store.undo());  // the addTrack, not a flag
    CHECK(store.doc().tracks.empty());
    CHECK(store.doc().chordsMuted);
    CHECK(store.doc().chordsSolo);
    store.setChordsMute(false);
    REQUIRE(store.redo());
    CHECK(store.doc().tracks.size() == 1);
    CHECK_FALSE(store.doc().chordsMuted);
    CHECK(store.doc().chordsSolo);
}

// --- note selection (D5, live state) --------------------------------------------------------

TEST_CASE("insertNotes selects exactly the ids it inserted, in note order, replacing any selection") {
    DocumentStore store = threeChordsAndBass();
    REQUIRE(store.addTrack(TrackRole::Lead) == 2);
    CHECK(store.noteSelection().trackId == kNoTrackId);
    CHECK(store.noteSelection().ids.empty());
    REQUIRE(store.insertNotes(1, {ns(40, 960, 30), ns(36, 0, 30), ns(38, 480, 30)}) == std::vector<int>{1, 2, 3});
    CHECK(store.noteSelection().trackId == 1);
    CHECK(store.noteSelection().ids == std::vector<int>{2, 3, 1});
    REQUIRE(store.insertNotes(1, {ns(37, 240, 30)}) == std::vector<int>{4});
    CHECK(store.noteSelection().ids == std::vector<int>{4});
    REQUIRE(store.insertNotes(2, {ns(72, 0, 30)}) == std::vector<int>{5});
    CHECK(store.noteSelection().trackId == 2);  // one track at a time
    CHECK(store.noteSelection().ids == std::vector<int>{5});
    const DocumentStore reference = store;
    CHECK(store.insertNotes(2, {ns(72, 99999, 30)}).empty());  // a refusal leaves the selection
    CHECK(store.noteSelection().trackId == 2);
    CHECK(store.noteSelection().ids == std::vector<int>{5});
}

TEST_CASE("setNoteSelection: unknown ids dropped, repeats collapsed, note order; empty or kNoTrackId clears") {
    DocumentStore store = threeChordsAndBass();
    REQUIRE(store.addTrack(TrackRole::Lead) == 2);
    REQUIRE(store.insertNotes(1, {ns(40, 960, 30), ns(36, 0, 30), ns(38, 480, 30)}) == std::vector<int>{1, 2, 3});
    REQUIRE(store.insertNotes(2, {ns(72, 0, 30)}) == std::vector<int>{4});
    const std::uint64_t r = store.revision();
    store.setNoteSelection(1, {1, 99, 3, 1, 4, 2, 3});  // 4 is in another track
    CHECK(store.noteSelection().trackId == 1);
    CHECK(store.noteSelection().ids == std::vector<int>{2, 3, 1});
    store.setNoteSelection(5, {4});  // an unknown track: no-op
    CHECK(store.noteSelection().trackId == 1);
    CHECK(store.noteSelection().ids == std::vector<int>{2, 3, 1});
    store.setNoteSelection(2, {4});
    CHECK(store.noteSelection().trackId == 2);
    CHECK(store.noteSelection().ids == std::vector<int>{4});
    store.setNoteSelection(1, {99});  // nothing left: cleared
    CHECK(store.noteSelection().trackId == kNoTrackId);
    CHECK(store.noteSelection().ids.empty());
    store.setNoteSelection(1, {1});
    store.setNoteSelection(1, {});
    CHECK(store.noteSelection().trackId == kNoTrackId);
    store.setNoteSelection(1, {1});
    store.setNoteSelection(kNoTrackId, {1});
    CHECK(store.noteSelection().trackId == kNoTrackId);
    CHECK(store.noteSelection().ids.empty());
    CHECK(store.revision() == r);  // never history, never the revision
    REQUIRE(store.undo());
    CHECK(store.doc().tracks.at(1).notes.empty());
}

TEST_CASE("note selection: stale ids dropped after removeNotes, cleared after removeTrack, re-sorted after a move") {
    DocumentStore store = threeChordsAndBass();
    REQUIRE(store.addTrack(TrackRole::Lead) == 2);
    REQUIRE(store.insertNotes(1, {ns(36, 0, 30), ns(38, 480, 30), ns(40, 960, 30)}) == std::vector<int>{1, 2, 3});
    REQUIRE(store.removeNotes(1, {2}));
    CHECK(store.noteSelection().trackId == 1);
    CHECK(store.noteSelection().ids == std::vector<int>{1, 3});
    NoteEdit move = edit(1);
    move.startTick = 2000;  // now after note 3
    REQUIRE(store.updateNotes(1, {move}));
    CHECK(store.noteSelection().ids == std::vector<int>{3, 1});
    REQUIRE(store.removeNotes(1, {1, 3}));
    CHECK(store.noteSelection().trackId == kNoTrackId);  // nothing left
    CHECK(store.noteSelection().ids.empty());
    REQUIRE(store.undo());  // the notes come back, the selection does not
    CHECK(store.noteSelection().trackId == kNoTrackId);
    store.setNoteSelection(1, {1, 3});
    REQUIRE(store.removeTrack(1));
    CHECK(store.noteSelection().trackId == kNoTrackId);
    CHECK(store.noteSelection().ids.empty());
}

TEST_CASE("note selection: an undone insert drops its ids; replace clears it; changes leave the revision alone") {
    DocumentStore store = threeChordsAndBass();
    REQUIRE(store.insertNotes(1, {ns(36, 0, 30)}) == std::vector<int>{1});
    REQUIRE(store.insertNotes(1, {ns(38, 480, 30), ns(40, 960, 30)}) == std::vector<int>{2, 3});
    store.setNoteSelection(1, {1, 2, 3});
    const std::uint64_t r = store.revision();
    REQUIRE(store.undo());
    CHECK(store.revision() == r + 1);
    CHECK(store.noteSelection().trackId == 1);
    CHECK(store.noteSelection().ids == std::vector<int>{1});
    REQUIRE(store.redo());  // the ids exist again, but the selection is not restored
    CHECK(store.noteSelection().ids == std::vector<int>{1});
    REQUIRE(store.undo());
    REQUIRE(store.undo());
    CHECK(store.noteSelection().trackId == kNoTrackId);
    CHECK(store.noteSelection().ids.empty());
    REQUIRE(store.redo());
    store.setNoteSelection(1, {1});
    const Document doc = store.doc();
    store.replace(doc, store.nextId());
    CHECK(store.noteSelection().trackId == kNoTrackId);
    CHECK(store.noteSelection().ids.empty());
}

// --- chord timing edits carry their notes (Task 2a, D3 ripple, D4, D10) -----------------------------

namespace {

/// The derived starts of track `trackIndex`'s notes, in its note order.
std::vector<std::int64_t> startsOf(const DocumentStore& store, std::size_t trackIndex = 0) {
    std::vector<std::int64_t> starts;
    for (const TrackNote& n : notesOf(store, trackIndex)) {
        starts.push_back(noteStart(store.doc(), n));
    }
    return starts;
}

/// `notes` sorted by id: what the notes are, whatever order a chord edit left them in.
std::vector<TrackNote> byId(std::vector<TrackNote> notes) {
    std::sort(notes.begin(), notes.end(), [](const TrackNote& a, const TrackNote& b) { return a.id < b.id; });
    return notes;
}

/// The note of track `trackIndex` with `id`.
const TrackNote& noteWithId(const DocumentStore& store, int id, std::size_t trackIndex = 0) {
    const std::vector<TrackNote>& notes = notesOf(store, trackIndex);
    const auto it = std::find_if(notes.begin(), notes.end(), [id](const TrackNote& n) { return n.id == id; });
    REQUIRE(it != notes.end());
    return *it;
}

/// The notes of `oneNotePerChord`: one in each chord, at offsets 100, 200, 300.
const std::vector<TrackNote> kOneNotePerChord{TrackNote{1, 36, 1, 100, 480, 100}, TrackNote{2, 38, 2, 200, 480, 100},
                                              TrackNote{3, 40, 3, 300, 480, 100}};

/// `threeChordsAndBass` with `kOneNotePerChord` in the Bass track.
DocumentStore oneNotePerChord() {
    DocumentStore store = threeChordsAndBass();
    REQUIRE(store.insertNotes(1, {ns(36, 100, 480), ns(38, kBar + 200, 480), ns(40, 2 * kBar + 300, 480)}) ==
            std::vector<int>{1, 2, 3});
    REQUIRE(notesOf(store) == kOneNotePerChord);
    return store;
}

using Starts = std::vector<std::int64_t>;

/// `threeChordsAndBass` with kMaxTrackPolyphony notes (ids 1..cap) held from tick 0 to kBar + 3000, into the
/// second chord, and one note (id cap + 1) at the start of the third chord, after they end: at the cap.
DocumentStore heldIntoTheSecondChord() {
    DocumentStore store = threeChordsAndBass();
    std::vector<NoteSpec> held;
    for (int i = 0; i < kMaxTrackPolyphony; ++i) {
        held.push_back(ns(40 + i, 0, kBar + 3000));
    }
    REQUIRE(store.insertNotes(1, held).size() == static_cast<std::size_t>(kMaxTrackPolyphony));
    REQUIRE(store.insertNotes(1, {ns(70, 2 * kBar, 480)}).size() == 1);
    REQUIRE(trackPolyphony(store.doc()) == kMaxTrackPolyphony);
    return store;
}

}  // namespace

TEST_CASE("insertChords / appendChord: notes keep their chord and offset; the later chords' notes move with them") {
    DocumentStore store = oneNotePerChord();
    std::string refusal = "stale";
    checkOneStep(store, [&](DocumentStore& s) { CHECK(s.insertChords(1, {ChordSpec{kC, 2.0}}, &refusal) == std::vector<int>{4}); });
    CHECK(refusal.empty());
    CHECK(notesOf(store) == kOneNotePerChord);  // anchor, offset, length, pitch, velocity, order
    CHECK(startsOf(store) == Starts{100, kBar + 1920 + 200, 2 * kBar + 1920 + 300});
    refusal = "stale";
    checkOneStep(store, [&](DocumentStore& s) { CHECK(s.appendChord(kF, 4.0, 100, std::nullopt, &refusal) == 5); });
    CHECK(refusal.empty());
    CHECK(notesOf(store) == kOneNotePerChord);
    CHECK(startsOf(store) == Starts{100, kBar + 1920 + 200, 2 * kBar + 1920 + 300});
}

TEST_CASE("moveChord: the moved chord's notes go with it, the others shift; every track is re-sorted by derived start") {
    DocumentStore store = oneNotePerChord();
    REQUIRE(store.addTrack(TrackRole::Lead) == 2);
    REQUIRE(store.insertNotes(2, {ns(72, 50, 480), ns(74, 2 * kBar + 10, 480)}) == std::vector<int>{4, 5});
    const std::vector<TrackNote> lead = notesOf(store, 1);
    std::string refusal = "stale";
    checkOneStep(store, [&](DocumentStore& s) { CHECK(s.moveChord(1, 2, &refusal)); });  // later: F, G7, C
    CHECK(refusal.empty());
    CHECK(noteIdsOf(store) == std::vector<int>{2, 3, 1});
    CHECK(startsOf(store) == Starts{200, kBar + 300, 2 * kBar + 100});
    CHECK(noteIdsOf(store, 1) == std::vector<int>{5, 4});
    CHECK(startsOf(store, 1) == Starts{kBar + 10, 2 * kBar + 50});
    CHECK(byId(notesOf(store)) == kOneNotePerChord);  // the notes themselves are unchanged
    CHECK(byId(notesOf(store, 1)) == lead);
    refusal = "stale";
    checkOneStep(store, [&](DocumentStore& s) { CHECK(s.moveChord(3, 0, &refusal)); });  // earlier: G7, F, C
    CHECK(refusal.empty());
    CHECK(noteIdsOf(store) == std::vector<int>{3, 2, 1});
    CHECK(startsOf(store) == Starts{300, kBar + 200, 2 * kBar + 100});
    CHECK(noteIdsOf(store, 1) == std::vector<int>{5, 4});
    CHECK(startsOf(store, 1) == Starts{10, 2 * kBar + 50});
    CHECK(byId(notesOf(store)) == kOneNotePerChord);
    std::string error;
    CHECK(validateTracks(store.doc(), store.nextTrackId(), store.nextNoteId(), error));
}

TEST_CASE("setLength / setLengths: resizing an earlier chord shifts the later chords' notes; the notes are unchanged") {
    DocumentStore store = oneNotePerChord();
    std::string refusal = "stale";
    checkOneStep(store, [&](DocumentStore& s) { CHECK(s.setLength(1, 2.0, &refusal)); });
    CHECK(refusal.empty());
    CHECK(notesOf(store) == kOneNotePerChord);
    CHECK(startsOf(store) == Starts{100, 1920 + 200, 1920 + kBar + 300});
    refusal = "stale";
    checkOneStep(store, [&](DocumentStore& s) { CHECK(s.setLengths({1, 2, 99}, 1.0, &refusal)); });
    CHECK(refusal.empty());
    CHECK(notesOf(store) == kOneNotePerChord);
    CHECK(startsOf(store) == Starts{100, 960 + 200, 1920 + 300});
}

TEST_CASE("setLength: a resize that reorders derived starts re-sorts the track, inactive notes included") {
    DocumentStore store = threeChordsAndBass();
    REQUIRE(store.insertNotes(1, {ns(36, 3000, 480), ns(38, kBar, 480)}) == std::vector<int>{1, 2});
    REQUIRE(noteIdsOf(store) == std::vector<int>{1, 2});
    std::string refusal;
    checkOneStep(store, [&](DocumentStore& s) { CHECK(s.setLength(1, 2.0, &refusal)); });
    CHECK(noteIdsOf(store) == std::vector<int>{2, 1});  // 2 at 1920, 1 (inactive) still at 3000
    CHECK(startsOf(store) == Starts{1920, 3000});
    CHECK_FALSE(noteActive(store.doc(), noteWithId(store, 1)));
    CHECK(store.setLength(1, 4.0, &refusal));
    CHECK(noteIdsOf(store) == std::vector<int>{1, 2});
    CHECK(noteActive(store.doc(), noteWithId(store, 1)));
}

TEST_CASE("shortening a chord makes its notes past the new end inactive, kept and uncounted; lengthening revalidates them") {
    // The early notes sound 3000..5000 from the first chord; the late ones sit 1200 ticks into the second chord.
    constexpr int cap = kMaxTrackPolyphony;
    DocumentStore store = threeChordsAndBass();
    std::vector<NoteSpec> early;
    std::vector<NoteSpec> late;
    for (int i = 0; i < cap; ++i) {
        early.push_back(ns(40 + i, 3000, 2000));
        late.push_back(ns(60 + i, kBar + 1200, 480));
    }
    REQUIRE(store.insertNotes(1, early).size() == static_cast<std::size_t>(cap));
    REQUIRE(store.insertNotes(1, late).size() == static_cast<std::size_t>(cap));
    REQUIRE(trackPolyphony(store.doc()) == cap);
    const auto checkEarly = [&](bool active) {
        for (const TrackNote& n : notesOf(store)) {
            const bool isEarly = n.id <= cap;
            CHECK(noteActive(store.doc(), n) == (isEarly ? active : true));
            if (isEarly) {
                CHECK(n.anchorEventId == 1);
                CHECK(n.offsetTick == 3000);
                CHECK(n.lengthTicks == 2000);
            }
        }
    };
    // Two beats: the second chord's notes come to 3120, under the early ones' 3000..5000, which are inactive now
    // and so do not count: the shorten never fails on their account.
    std::string refusal = "stale";
    checkOneStep(store, [&](DocumentStore& s) { CHECK(s.setLength(1, 2.0, &refusal)); });
    CHECK(refusal.empty());
    REQUIRE(notesOf(store).size() == static_cast<std::size_t>(2 * cap));
    checkEarly(false);
    CHECK(trackPolyphony(store.doc()) == cap);
    // Exactly to their offset (3000 ticks): ownership is half-open, so they stay inactive.
    CHECK(store.setLength(1, 3000.0 / kFeelTicksPerBeat, &refusal));
    CHECK(refusal.empty());
    checkEarly(false);
    // 3120 ticks would bring them back over the second chord's notes (now at 4320): refused whole.
    const DocumentStore reference = store;
    CHECK_FALSE(store.setLength(1, 3.25, &refusal));
    CHECK(refusal == kTimingPolyphony);
    checkRefused(store, reference);
    CHECK_FALSE(store.setLengths({1, 2}, 3.25, &refusal));
    CHECK(refusal == kTimingPolyphony);
    checkRefused(store, reference);
    // Four beats: they sound again, clear of the second chord's notes.
    CHECK(store.setLength(1, 4.0, &refusal));
    CHECK(refusal.empty());
    checkEarly(true);
    CHECK(trackPolyphony(store.doc()) == cap);
}

TEST_CASE("a lengthen that would reactivate a note past the onset cap is refused with no history") {
    constexpr int cap = kMaxTrackOnsetsPerBeat;
    constexpr std::int32_t step = kFeelTicksPerBeat / cap;
    static_assert(step >= kMinTrackNoteTicks, "the run below must not overlap, so polyphony stays out of it");
    DocumentStore store = threeChordsAndBass();
    REQUIRE(store.insertNotes(1, {ns(36, kBar - 10, kMinTrackNoteTicks)}) == std::vector<int>{1});  // chord 1
    std::string refusal;
    REQUIRE(store.setLength(1, 2.0, &refusal));  // note 1 goes inactive
    std::vector<NoteSpec> run;
    for (int j = 0; j < cap; ++j) {
        run.push_back(ns(60, 2 * kFeelTicksPerBeat + j * step, kMinTrackNoteTicks));  // the second chord, from its start
    }
    REQUIRE(store.insertNotes(1, run).size() == static_cast<std::size_t>(cap));
    REQUIRE(densestOnsetWindow(store.doc()) == cap);
    const DocumentStore reference = store;
    CHECK_FALSE(store.setLength(1, 4.0, &refusal));  // note 1 at kBar - 10 and the run from kBar share a beat
    CHECK(refusal == kTimingOnsets);
    checkRefused(store, reference);
}

TEST_CASE("removeChord / moveChord: refused when the later chord's notes move up into the beat of an earlier chord's tail") {
    // Half the cap (rounded down) of short notes ending where chord 1 ends, the rest of the cap plus one from chord
    // 3's start: removing chord 2, or moving chord 3 into its place, packs them into one beat. Polyphony stays 1
    // (back to back).
    constexpr int cap = kMaxTrackOnsetsPerBeat;
    constexpr int tail = cap / 2;
    constexpr int head = cap - tail + 1;
    constexpr std::int32_t step = kMinTrackNoteTicks;
    static_assert((cap + 1) * step < kFeelTicksPerBeat, "the packed run must fit in one beat");
    DocumentStore store = threeChordsAndBass();
    std::vector<NoteSpec> notes;
    for (int j = 0; j < tail; ++j) {
        notes.push_back(ns(60, kBar - (tail - j) * step, step));  // chord 1's tail
    }
    for (int j = 0; j < head; ++j) {
        notes.push_back(ns(62, 2 * kBar + j * step, step));  // chord 3's head
    }
    REQUIRE(store.insertNotes(1, notes).size() == notes.size());
    REQUIRE(densestOnsetWindow(store.doc()) == head);
    store.setSelectedEvents({2, 3}, 2);
    const DocumentStore reference = store;
    std::string refusal;
    CHECK_FALSE(store.removeChord(2, &refusal));
    CHECK(refusal == kTimingOnsets);
    checkRefused(store, reference);
    CHECK_FALSE(store.removeChords({2}, &refusal));
    CHECK(refusal == kTimingOnsets);
    checkRefused(store, reference);
    CHECK_FALSE(store.moveChord(3, 1, &refusal));
    CHECK(refusal == kTimingOnsets);
    checkRefused(store, reference);
    // One head note fewer fits exactly at the cap.
    REQUIRE(store.removeNotes(1, {cap + 1}));
    CHECK(store.removeChord(2, &refusal));
    CHECK(refusal.empty());
    CHECK(densestOnsetWindow(store.doc()) == cap);
}

TEST_CASE("removeChord / removeChords: the removed chord's notes go, inactive ones included; an earlier long note stays") {
    // Track 1: note 1 in chord 1, sounding on into chord 2; notes 2 and 3 in chord 2 (3 inactive once chord 2 is two
    // beats); note 4 in chord 3. Track 2: note 5 in chord 2.
    DocumentStore store = threeChordsAndBass();
    REQUIRE(store.addTrack(TrackRole::Lead) == 2);
    REQUIRE(store.insertNotes(1, {ns(36, 0, 6000), ns(38, kBar + 100, 480), ns(40, kBar + 3000, 480),
                                  ns(43, 2 * kBar, 480)}) == std::vector<int>{1, 2, 3, 4});
    REQUIRE(store.insertNotes(2, {ns(72, kBar + 10, 480)}) == std::vector<int>{5});
    std::string refusal = "stale";
    REQUIRE(store.setLength(2, 2.0, &refusal));
    REQUIRE_FALSE(noteActive(store.doc(), noteWithId(store, 3)));
    store.setNoteSelection(1, {1, 2, 3, 4});
    SUBCASE("removeChord") {
        checkOneStep(store, [&](DocumentStore& s) { CHECK(s.removeChord(2, &refusal)); });
    }
    SUBCASE("removeChords, an unknown id and a repeat skipped") {
        checkOneStep(store, [&](DocumentStore& s) { CHECK(s.removeChords({99, 2, 2}, &refusal)); });
    }
    CHECK(refusal.empty());
    CHECK(notesOf(store) == std::vector<TrackNote>{TrackNote{1, 36, 1, 0, 6000, 100}, TrackNote{4, 43, 3, 0, 480, 100}});
    CHECK(startsOf(store) == Starts{0, kBar});  // note 4 moved up with chord 3
    CHECK(notesOf(store, 1).empty());
    CHECK(store.noteSelection() == NoteSelection{1, {1, 4}});  // the removed ids dropped
    CHECK(store.undo());
    CHECK(noteIdsOf(store) == std::vector<int>{1, 2, 4, 3});  // undo restores everything (3, inactive, at 6840)
    CHECK(noteIdsOf(store, 1) == std::vector<int>{5});
}

TEST_CASE("removeChords: several chords take all their notes; removing every chord leaves the tracks empty") {
    DocumentStore store = oneNotePerChord();
    std::string refusal;
    CHECK(store.removeChords({1, 3}, &refusal));
    CHECK(notesOf(store) == std::vector<TrackNote>{TrackNote{2, 38, 2, 200, 480, 100}});
    CHECK(startsOf(store) == Starts{200});
    CHECK(store.removeChord(2, &refusal));
    CHECK(store.doc().events.empty());
    REQUIRE(store.doc().tracks.size() == 1);
    CHECK(notesOf(store).empty());
}

TEST_CASE("removeChord / removeChords / moveChord / setLength: refused when notes moved up or along would break a cap") {
    DocumentStore store = heldIntoTheSecondChord();
    const DocumentStore reference = store;
    std::string refusal;
    CHECK_FALSE(store.removeChord(2, &refusal));  // chord 3's note would start at kBar, under the held ones
    CHECK(refusal == kTimingPolyphony);
    checkRefused(store, reference);
    CHECK_FALSE(store.removeChords({2}, &refusal));
    CHECK(refusal == kTimingPolyphony);
    checkRefused(store, reference);
    CHECK_FALSE(store.moveChord(3, 1, &refusal));  // the same, by a move
    CHECK(refusal == kTimingPolyphony);
    checkRefused(store, reference);
    CHECK_FALSE(store.setLength(2, 1.0, &refusal));  // a shorten that moves chord 3's note to 4800
    CHECK(refusal == kTimingPolyphony);
    checkRefused(store, reference);
    CHECK(store.setLength(2, 3000.0 / kFeelTicksPerBeat + 0.25, &refusal));  // chord 3 at 7080, after 6840
    CHECK(refusal.empty());
}

TEST_CASE("fractional boundaries: a move that narrows a chord by one rounded tick keeps its last-offset note, inactive") {
    DocumentStore store;
    const int a = store.appendChord(kC, 0.2506);
    store.appendChord(kF, 0.2506);
    store.appendChord(kG, 0.2506);
    REQUIRE(chordBoundaryTicks(store.doc()) == Ticks{0, 241, 481, 722});
    REQUIRE(store.addTrack(TrackRole::Bass) == 1);
    REQUIRE(store.insertNotes(1, {ns(36, 240, 30)}) == std::vector<int>{1});  // the first chord's last tick
    const std::vector<TrackNote> note{TrackNote{1, 36, a, 240, 30, 100}};
    REQUIRE(notesOf(store) == note);
    REQUIRE(noteActive(store.doc(), notesOf(store).at(0)));
    std::string refusal = "stale";
    checkOneStep(store, [&](DocumentStore& s) { CHECK(s.moveChord(a, 1, &refusal)); });  // 241..481: 240 ticks wide
    CHECK(refusal.empty());
    CHECK(notesOf(store) == note);  // kept, not deleted
    CHECK_FALSE(noteActive(store.doc(), notesOf(store).at(0)));
    CHECK(startsOf(store) == Starts{481});
    CHECK(store.moveChord(a, 0, &refusal));
    CHECK(notesOf(store) == note);
    CHECK(noteActive(store.doc(), notesOf(store).at(0)));
    CHECK(startsOf(store) == Starts{240});
}

TEST_CASE("insertChords: refused when a chord pushed along gains a rounded tick and reactivates a note over the cap") {
    // X, A, B of 0.2506 beats and C of four: boundaries 0, 241, 481, 722, 4562. Note 1 sits on B's last tick
    // (offset 240 of 241); removing X narrows B to 240 ticks (note 1 inactive, at 481), where C's notes then start.
    // Inserting a 0.2506-beat chord at 0 again widens B and would make note 1 sound at 721, over C's notes at 722.
    DocumentStore store;
    const int x = store.appendChord(kC, 0.2506);
    store.appendChord(kF, 0.2506);
    const int b = store.appendChord(kG, 0.2506);
    store.appendChord(kC, 4.0);
    REQUIRE(chordBoundaryTicks(store.doc()) == Ticks{0, 241, 481, 722, 4562});
    REQUIRE(store.addTrack(TrackRole::Bass) == 1);
    REQUIRE(store.insertNotes(1, {ns(36, 721, 480)}) == std::vector<int>{1});
    REQUIRE(notesOf(store).at(0).anchorEventId == b);
    std::string refusal;
    REQUIRE(store.removeChord(x, &refusal));
    REQUIRE_FALSE(noteActive(store.doc(), notesOf(store).at(0)));
    std::vector<NoteSpec> onC;
    for (int i = 0; i < kMaxTrackPolyphony; ++i) {
        onC.push_back(ns(60 + i, 481, 480));
    }
    REQUIRE(store.insertNotes(1, onC).size() == static_cast<std::size_t>(kMaxTrackPolyphony));
    const DocumentStore reference = store;
    const int nextId = store.nextId();
    CHECK(store.insertChords(0, {ChordSpec{kC, 0.2506}}, &refusal).empty());
    CHECK(refusal == kTimingPolyphony);
    checkRefused(store, reference);
    CHECK(store.nextId() == nextId);  // no event id consumed
    CHECK(store.selectedEventIds() == reference.selectedEventIds());
    CHECK(store.insertChords(0, {ChordSpec{kC, 0.25}}, &refusal) == std::vector<int>{nextId});  // 240 ticks: no change
    CHECK(refusal.empty());
}

TEST_CASE("chord timing edits: undo and redo restore the stored documents exactly; the revision moves once each") {
    DocumentStore store = oneNotePerChord();
    std::vector<Document> docs{store.doc()};
    std::uint64_t r = store.revision();
    std::string refusal;
    REQUIRE(store.moveChord(1, 2, &refusal));
    docs.push_back(store.doc());
    CHECK(store.revision() == ++r);
    REQUIRE(store.setLength(2, 0.25, &refusal));  // note 2 (offset 200 of 240) stays active; note 1 moves up
    docs.push_back(store.doc());
    CHECK(store.revision() == ++r);
    REQUIRE(store.setLength(3, 0.25, &refusal));  // note 3 (offset 300) goes inactive
    docs.push_back(store.doc());
    CHECK(store.revision() == ++r);
    REQUIRE(store.removeChord(2, &refusal));  // note 2 goes
    docs.push_back(store.doc());
    CHECK(store.revision() == ++r);
    REQUIRE(store.insertChords(0, {ChordSpec{kF, 1.0}}, &refusal).size() == 1);
    docs.push_back(store.doc());
    CHECK(store.revision() == ++r);
    for (std::size_t i = docs.size() - 1; i-- > 0;) {
        REQUIRE(store.undo());
        CHECK(store.doc() == docs[i]);  // notes, anchors, offsets and their order exactly
        CHECK(store.revision() == ++r);
    }
    for (std::size_t i = 1; i < docs.size(); ++i) {
        REQUIRE(store.redo());
        CHECK(store.doc() == docs[i]);
        CHECK(store.revision() == ++r);
    }
}

TEST_CASE("chord timing edits: refusals and no-ops leave the revision and the history alone") {
    DocumentStore store = heldIntoTheSecondChord();
    const DocumentStore reference = store;
    std::string refusal = "stale";
    CHECK_FALSE(store.moveChord(99, 0, &refusal));
    CHECK(refusal.empty());
    CHECK_FALSE(store.moveChord(1, 0, &refusal));
    CHECK(refusal.empty());
    CHECK_FALSE(store.setLength(1, 4.0, &refusal));
    CHECK(refusal.empty());
    CHECK_FALSE(store.removeChord(99, &refusal));
    CHECK(refusal.empty());
    CHECK_FALSE(store.removeChords({99}, &refusal));
    CHECK(refusal.empty());
    CHECK_FALSE(store.setLengths({1, 2, 3}, 4.0, &refusal));
    CHECK(refusal.empty());
    checkRefused(store, reference);
    CHECK_FALSE(store.removeChord(2, &refusal));
    CHECK_FALSE(refusal.empty());
    checkRefused(store, reference);
}

TEST_CASE("appendProgression keeps every note; replaceProgression removes every note and keeps the tracks and their flags") {
    DocumentStore store = oneNotePerChord();
    REQUIRE(store.addTrack(TrackRole::Lead) == 2);
    REQUIRE(store.insertNotes(2, {ns(72, 0, 480)}) == std::vector<int>{4});
    REQUIRE(store.setTrackMute(2, true));
    REQUIRE(store.setTrackSolo(1, true));
    const std::vector<std::pair<Chord, double>> steps{{kC, 4.0}, {kG, 2.0}};
    const std::vector<Track> tracks = store.doc().tracks;
    std::string refusal = "stale";
    checkOneStep(store, [&](DocumentStore& s) { CHECK(s.appendProgression(steps, "Verse", &refusal)); });
    CHECK(refusal.empty());
    CHECK(store.doc().tracks == tracks);  // notes, names, roles, flags
    CHECK(startsOf(store) == Starts{100, kBar + 200, 2 * kBar + 300});
    CHECK(store.noteSelection() == NoteSelection{2, {4}});
    refusal = "stale";
    checkOneStep(store, [&](DocumentStore& s) { CHECK(s.replaceProgression(steps, "Chorus", &refusal)); });
    CHECK(refusal.empty());
    REQUIRE(trackIdsOf(store) == std::vector<int>{1, 2});
    CHECK(notesOf(store, 0).empty());
    CHECK(notesOf(store, 1).empty());
    CHECK(trackAt(store, 0).name == "Bass");
    CHECK(trackAt(store, 1).name == "Lead");
    CHECK(trackAt(store, 0).solo);
    CHECK(trackAt(store, 1).mute);
    CHECK(store.noteSelection() == NoteSelection{});  // its notes are gone
    REQUIRE(store.undo());
    CHECK(store.doc().tracks == tracks);  // undo brings the notes back
}

// --- loadIntoSection (section presets D3) ------------------------------------------------

namespace {

using Load = std::vector<std::pair<Chord, double>>;

/// Whether every track of `store` holds its notes in (derived start, pitch, id) order.
bool notesSorted(const DocumentStore& store) {
    const auto key = [&](const TrackNote& n) { return std::make_tuple(noteStart(store.doc(), n), n.pitch, n.id); };
    for (const Track& t : store.doc().tracks) {
        for (std::size_t i = 1; i < t.notes.size(); ++i) {
            if (key(t.notes[i]) < key(t.notes[i - 1])) {
                return false;
            }
        }
    }
    return true;
}

/// Gives each of the first three chords of `store` a section: "A" (id 1), "B" (id 2), "C" (id 3).
void sectionPerChord(DocumentStore& store) {
    REQUIRE(store.addSection(0, "A") == 1);
    REQUIRE(store.addSection(1, "B") == 2);
    REQUIRE(store.addSection(2, "C") == 3);
}

/// Leaves one step on `store`'s redo stack, which a refusal must keep.
void leaveRedoStep(DocumentStore& store) {
    store.setVelocity(store.doc().events.front().id, 50);
    REQUIRE(store.undo());
}

}  // namespace

TEST_CASE("loadIntoSection Replace: the replaced chords' notes go, inactive ones too; the others keep chord and offset") {
    DocumentStore store = threeChordsAndBass();
    sectionPerChord(store);
    REQUIRE(store.addTrack(TrackRole::Lead) == 2);
    // Bass: note 1 on C, sounding into F; notes 2 and 3 on F, 3 on its last beat; notes 4 and 5 on G7, 5 on its last
    // beat. Lead: note 6 on F, note 7 on G7.
    REQUIRE(store.insertNotes(1, {ns(36, 100, kBar + 500), ns(38, kBar + 200, 480), ns(40, kBar + 3000, 480),
                                  ns(43, 2 * kBar + 300, 480), ns(45, 2 * kBar + 3500, 200)}) ==
            std::vector<int>{1, 2, 3, 4, 5});
    REQUIRE(store.insertNotes(2, {ns(72, kBar, 480), ns(74, 2 * kBar, 480)}) == std::vector<int>{6, 7});
    std::string refusal;
    REQUIRE(store.setLength(2, 3.0, &refusal));  // note 3 (offset 3000 of 2880) goes inactive
    REQUIRE(store.setLength(3, 3.0, &refusal));  // note 5 (offset 3500) too
    REQUIRE_FALSE(noteActive(store.doc(), noteWithId(store, 3)));
    REQUIRE_FALSE(noteActive(store.doc(), noteWithId(store, 5)));
    store.setNoteSelection(1, {2, 4});
    store.setFitTarget(1, 2);
    REQUIRE(store.fitTarget() == FitTarget{1, 2});
    const TrackNote one = noteWithId(store, 1);
    const TrackNote four = noteWithId(store, 4);
    const TrackNote five = noteWithId(store, 5);
    const TrackNote seven = noteWithId(store, 7, 1);
    const std::int64_t fourStart = noteStart(store.doc(), four);
    const std::int64_t fiveStart = noteStart(store.doc(), five);
    // F (three beats) becomes C, F and G7, five beats in all: G7 and its notes move two beats later.
    const Load steps{{kC, 1.0}, {kF, 1.0}, {kG, 3.0}};
    refusal = "stale";
    checkOneStep(store, [&](DocumentStore& s) {
        CHECK(s.loadIntoSection(2, SectionPlace::Replace, steps, "Axis", &refusal));
        // Straight after the load, before checkOneStep's undo and redo drop anything themselves.
        CHECK(s.noteSelection() == NoteSelection{1, {4}});
        CHECK(s.fitTarget() == FitTarget{});
    });
    CHECK(refusal.empty());
    CHECK(trackIdsOf(store) == std::vector<int>{1, 2});  // the tracks stay
    CHECK(noteIdsOf(store, 0) == std::vector<int>{1, 4, 5});
    CHECK(noteIdsOf(store, 1) == std::vector<int>{7});
    CHECK(noteWithId(store, 1) == one);  // anchor, offset, length, pitch, velocity unchanged
    CHECK(noteWithId(store, 4) == four);
    CHECK(noteWithId(store, 5) == five);
    CHECK(noteWithId(store, 7, 1) == seven);
    CHECK(noteStart(store.doc(), noteWithId(store, 1)) == 100);  // still sounding into the new chords
    CHECK(noteStart(store.doc(), noteWithId(store, 4)) == fourStart + 2 * kFeelTicksPerBeat);
    CHECK(noteStart(store.doc(), noteWithId(store, 5)) == fiveStart + 2 * kFeelTicksPerBeat);
    CHECK_FALSE(noteActive(store.doc(), noteWithId(store, 5)));  // still inactive
    CHECK(notesSorted(store));
    CHECK(store.noteSelection() == NoteSelection{1, {4}});  // note 2 went
    CHECK(store.fitTarget() == FitTarget{});                // its chord went

    // The first section, four beats of C, becomes two of F: note 1 goes, the rest move two beats earlier; a fit
    // target on a chord that stays is kept.
    store.setFitTarget(1, 3);
    const Load shorter{{kF, 2.0}};
    checkOneStep(store, [&](DocumentStore& s) {
        CHECK(s.loadIntoSection(1, SectionPlace::Replace, shorter, "", &refusal));
        CHECK(s.noteSelection() == NoteSelection{1, {4}});
        CHECK(s.fitTarget() == FitTarget{1, 3});
    });
    CHECK(refusal.empty());
    CHECK(noteIdsOf(store, 0) == std::vector<int>{4, 5});
    CHECK(noteWithId(store, 4) == four);
    CHECK(noteStart(store.doc(), noteWithId(store, 4)) == fourStart);
    CHECK(notesSorted(store));
    CHECK(store.noteSelection() == NoteSelection{1, {4}});
    CHECK(store.fitTarget() == FitTarget{1, 3});
    CHECK(store.doc().sections.front() == Section{1, "A", 0, 0});
}

TEST_CASE("loadIntoSection Replace: when every selected note goes, the note selection is cleared at once") {
    DocumentStore store = oneNotePerChord();
    sectionPerChord(store);
    store.setNoteSelection(1, {2});
    store.setFitTarget(1, 2);
    std::string refusal = "stale";
    checkOneStep(store, [&](DocumentStore& s) {
        CHECK(s.loadIntoSection(2, SectionPlace::Replace, Load{{kF, 2.0}}, "", &refusal));
        CHECK(s.noteSelection() == NoteSelection{});
        CHECK(s.fitTarget() == FitTarget{});
    });
    CHECK(refusal.empty());
    CHECK(noteIdsOf(store) == std::vector<int>{1, 3});
    CHECK(store.noteSelection() == NoteSelection{});
    CHECK(store.fitTarget() == FitTarget{});
}

TEST_CASE("loadIntoSection Replace: a section of several chords takes all their notes, whatever the ids") {
    // Six chords of four beats, ids 1..6; sections 5 "Intro" (colour 3) on chords 1-2, 9 "Verse" (colour 6) on 3-5,
    // 12 "Outro" (colour 1) on 6: no section id is the id of a chord it holds.
    Document doc;
    for (int i = 1; i <= 6; ++i) {
        doc.events.push_back(ChordEvent{i, i % 2 == 0 ? kF : kC, 4.0, 100});
    }
    doc.sections = {Section{5, "Intro", 3, 0}, Section{9, "Verse", 6, 2}, Section{12, "Outro", 1, 5}};
    DocumentStore store;
    store.replace(doc, 7);
    REQUIRE(store.addTrack(TrackRole::Bass) == 1);
    // Note 1 on chord 1; note 2 on chord 2, sounding into the Verse; notes 3, 4 and 5 on the Verse's first, middle
    // (made inactive below) and last chords; note 6 on chord 6.
    REQUIRE(store.insertNotes(1, {ns(36, 100, 480), ns(38, kBar + 100, kBar + 500), ns(40, 2 * kBar + 100, 480),
                                  ns(41, 3 * kBar + 3000, 480), ns(43, 4 * kBar + 200, 480),
                                  ns(45, 5 * kBar + 300, 480)}) == std::vector<int>{1, 2, 3, 4, 5, 6});
    std::string refusal;
    REQUIRE(store.setLength(4, 2.0, &refusal));  // note 4 (offset 3000 of 1920) goes inactive
    REQUIRE_FALSE(noteActive(store.doc(), noteWithId(store, 4)));
    store.setNoteSelection(1, {1, 3, 4, 5, 6});
    const TrackNote one = noteWithId(store, 1);
    const TrackNote two = noteWithId(store, 2);
    const TrackNote six = noteWithId(store, 6);
    // The Verse (4 + 2 + 4 beats) becomes two one-beat chords: chord 6 moves eight beats earlier.
    const std::int64_t sixStart = noteStart(store.doc(), six);
    checkOneStep(store, [&](DocumentStore& s) {
        CHECK(s.loadIntoSection(9, SectionPlace::Replace, Load{{kC, 1.0}, {kF, 1.0}}, "", &refusal));
        CHECK(s.noteSelection() == NoteSelection{1, {1, 6}});
    });
    CHECK(refusal.empty());
    CHECK(noteIdsOf(store) == std::vector<int>{1, 2, 6});
    CHECK(noteWithId(store, 1) == one);
    CHECK(noteWithId(store, 2) == two);
    CHECK(noteWithId(store, 6) == six);
    CHECK(noteStart(store.doc(), noteWithId(store, 6)) == sixStart - 8 * kFeelTicksPerBeat);
    CHECK(store.noteSelection() == NoteSelection{1, {1, 6}});
    std::vector<int> ids;
    for (const ChordEvent& e : store.doc().events) {
        ids.push_back(e.id);
    }
    CHECK(ids == std::vector<int>{1, 2, 7, 8, 6});
    CHECK(store.doc().sections ==
          std::vector<Section>{{5, "Intro", 3, 0}, {9, "Verse", 6, 2}, {12, "Outro", 1, 4}});
}

TEST_CASE("loadIntoSection Replace: a later note that moves past an earlier inactive note is sorted after it") {
    // C (id 1), a quarter-beat F (id 2), G7 (id 3), each its own section. Note 1 on C at offset 3000; C shortened to two
    // beats leaves it inactive at tick 3000. Note 2 on G7 at offset 0, tick 2160, so before note 1 in the track.
    DocumentStore store;
    REQUIRE(store.appendChord(kC, 4.0) == 1);
    REQUIRE(store.appendChord(kF, 0.25) == 2);
    REQUIRE(store.appendChord(kG, 4.0) == 3);
    REQUIRE(store.addTrack(TrackRole::Bass) == 1);
    REQUIRE(store.insertNotes(1, {ns(40, 3000, 480), ns(50, kBar + 240, 480)}) == std::vector<int>{1, 2});
    std::string refusal;
    REQUIRE(store.setLength(1, 2.0, &refusal));
    REQUIRE_FALSE(noteActive(store.doc(), noteWithId(store, 1)));
    sectionPerChord(store);
    store.setNoteSelection(1, {1, 2});
    REQUIRE(noteIdsOf(store) == std::vector<int>{2, 1});
    REQUIRE(startsOf(store) == Starts{2160, 3000});
    REQUIRE(store.noteSelection() == NoteSelection{1, {2, 1}});
    const TrackNote one = noteWithId(store, 1);
    const TrackNote two = noteWithId(store, 2);
    // The quarter beat becomes two beats: G7 starts at 3840, past note 1.
    checkOneStep(store, [&](DocumentStore& s) {
        CHECK(s.loadIntoSection(2, SectionPlace::Replace, Load{{kF, 2.0}}, "", &refusal));
        CHECK(noteIdsOf(s) == std::vector<int>{1, 2});
        CHECK(s.noteSelection() == NoteSelection{1, {1, 2}});
    });
    CHECK(refusal.empty());
    CHECK(noteIdsOf(store) == std::vector<int>{1, 2});
    CHECK(startsOf(store) == Starts{3000, 3840});
    CHECK(noteWithId(store, 1) == one);  // anchor and offset unchanged
    CHECK(noteWithId(store, 2) == two);
    CHECK_FALSE(noteActive(store.doc(), noteWithId(store, 1)));
    CHECK(store.noteSelection() == NoteSelection{1, {1, 2}});
}

TEST_CASE("loadIntoSection Before / After: no note is removed; the notes after the insertion move with their chords") {
    struct Case {
        int sectionId;
        SectionPlace place;
        Starts starts;
    };
    const Case cases[] = {
        {1, SectionPlace::Before, {1920 + 100, kBar + 1920 + 200, 2 * kBar + 1920 + 300}},
        {2, SectionPlace::Before, {100, kBar + 1920 + 200, 2 * kBar + 1920 + 300}},
        {2, SectionPlace::After, {100, kBar + 200, 2 * kBar + 1920 + 300}},
        {3, SectionPlace::After, {100, kBar + 200, 2 * kBar + 300}},
    };
    const Load two{{kC, 2.0}};
    for (const Case& c : cases) {
        CAPTURE(c.sectionId);
        CAPTURE(static_cast<int>(c.place));
        DocumentStore store = oneNotePerChord();
        sectionPerChord(store);
        store.setNoteSelection(1, {1, 2, 3});
        std::string refusal = "stale";
        checkOneStep(store, [&](DocumentStore& s) {
            CHECK(s.loadIntoSection(c.sectionId, c.place, two, "Fill", &refusal));
            CHECK(s.noteSelection() == NoteSelection{1, {1, 2, 3}});
        });
        CHECK(refusal.empty());
        CHECK(notesOf(store) == kOneNotePerChord);
        CHECK(startsOf(store) == c.starts);
        CHECK(store.noteSelection() == NoteSelection{1, {1, 2, 3}});
    }
}

TEST_CASE("loadIntoSection: refused whole by the track invariant; history, counters, selections, fit target kept") {
    std::string refusal;
    SUBCASE("polyphony: the later chords' notes move up under an earlier chord's long notes") {
        DocumentStore store = heldIntoTheSecondChord();
        sectionPerChord(store);
        leaveRedoStep(store);
        store.setNoteSelection(1, {kMaxTrackPolyphony + 1});
        store.setSelectedEvents({2, 3}, 2);
        store.setFitTarget(1, 2);
        const DocumentStore reference = store;
        CHECK_FALSE(store.loadIntoSection(2, SectionPlace::Replace, Load{{kC, 1.0}}, "X", &refusal));
        CHECK(refusal == kTimingPolyphony);
        checkRefused(store, reference);
        CHECK(store.fitTarget() == reference.fitTarget());
        // 3120 ticks: G7's note starts after the held notes end at kBar + 3000.
        CHECK(store.loadIntoSection(2, SectionPlace::Replace, Load{{kC, 3.25}}, "X", &refusal));
        CHECK(refusal.empty());
    }
    SUBCASE("onsets: the later chord's notes move up into the beat of an earlier chord's tail") {
        constexpr int cap = kMaxTrackOnsetsPerBeat;
        constexpr int tail = cap / 2;
        constexpr int head = cap - tail + 1;
        constexpr std::int32_t step = kMinTrackNoteTicks;
        static_assert((cap + 1) * step + kFeelTicksPerBeat / 4 < kFeelTicksPerBeat,
                      "the packed run must fit in one beat");
        DocumentStore store = threeChordsAndBass();
        std::vector<NoteSpec> notes;
        for (int j = 0; j < tail; ++j) {
            notes.push_back(ns(60, kBar - (tail - j) * step, step));  // C's tail
        }
        for (int j = 0; j < head; ++j) {
            notes.push_back(ns(62, 2 * kBar + j * step, step));  // G7's head
        }
        REQUIRE(store.insertNotes(1, notes).size() == notes.size());
        sectionPerChord(store);
        leaveRedoStep(store);
        store.setNoteSelection(1, {1});
        store.setFitTarget(1, 3);
        const DocumentStore reference = store;
        CHECK_FALSE(store.loadIntoSection(2, SectionPlace::Replace, Load{{kC, 0.25}}, "X", &refusal));
        CHECK(refusal == kTimingOnsets);
        checkRefused(store, reference);
        CHECK(store.fitTarget() == reference.fitTarget());
    }
    SUBCASE("the note range: a longer section pushes a note past the end of what ChordLab can hold") {
        DocumentStore store;
        REQUIRE(store.appendChord(kC, kMaxLengthBeats - 1.0) == 1);
        for (int i = 1; i < kMaxChords; ++i) {
            REQUIRE(store.appendChord(kC, kMaxLengthBeats) != kNoEventId);
        }
        REQUIRE(store.addTrack(TrackRole::Lead) == 1);
        REQUIRE(store.insertNotes(1, {ns(60, kMaxNoteTick - kFeelTicksPerBeat - 5, 480)}) == std::vector<int>{1});
        REQUIRE(store.addSection(0, "First") == 1);
        REQUIRE(store.addSection(1, "Rest") == 2);
        leaveRedoStep(store);
        const DocumentStore reference = store;
        CHECK_FALSE(store.loadIntoSection(1, SectionPlace::Replace, Load{{kF, kMaxLengthBeats}}, "X", &refusal));
        CHECK(refusal == kTimingDomain);
        checkRefused(store, reference);
    }
    SUBCASE("a fractional chord pushed along gains a rounded tick and reactivates a note over the cap") {
        // As the insertChords case: X, A, B of 0.2506 beats and C of four; note 1 on B's last tick, inactive once X
        // is removed, with C's notes at the cap where it would sound again.
        DocumentStore store;
        const int x = store.appendChord(kC, 0.2506);
        store.appendChord(kF, 0.2506);
        const int b = store.appendChord(kG, 0.2506);
        store.appendChord(kC, 4.0);
        REQUIRE(store.addTrack(TrackRole::Bass) == 1);
        REQUIRE(store.insertNotes(1, {ns(36, 721, 480)}) == std::vector<int>{1});
        REQUIRE(notesOf(store).at(0).anchorEventId == b);
        REQUIRE(store.removeChord(x, &refusal));
        REQUIRE_FALSE(noteActive(store.doc(), notesOf(store).at(0)));
        std::vector<NoteSpec> onC;
        for (int i = 0; i < kMaxTrackPolyphony; ++i) {
            onC.push_back(ns(60 + i, 481, 480));
        }
        REQUIRE(store.insertNotes(1, onC).size() == static_cast<std::size_t>(kMaxTrackPolyphony));
        REQUIRE(store.addSection(0, "S") == 1);
        leaveRedoStep(store);
        const DocumentStore reference = store;
        CHECK_FALSE(store.loadIntoSection(1, SectionPlace::Before, Load{{kC, 0.2506}}, "X", &refusal));
        CHECK(refusal == kTimingPolyphony);
        checkRefused(store, reference);
        CHECK(store.loadIntoSection(1, SectionPlace::Before, Load{{kC, 0.25}}, "X", &refusal));  // 240 ticks: no change
        CHECK(refusal.empty());
    }
}

// --- insertChords with notes (tracks design D21) -----------------------------------------

namespace {

LaneRef laneNamed(std::string name, TrackRole role, std::optional<int> trackId = std::nullopt) {
    return LaneRef{trackId, std::move(name), role};
}

ChordNoteSpec chordNote(LaneRef lane, std::int64_t offset, std::int64_t length, int pitch, int velocity = 100) {
    return ChordNoteSpec{std::move(lane), offset, length, pitch, velocity};
}

ChordSpec chordWith(Chord c, double beats, std::vector<ChordNoteSpec> notes) {
    ChordSpec spec{c, beats};
    spec.notes = std::move(notes);
    return spec;
}

/// `oneNotePerChord` (Bass id 1, notes 1..3) plus a Lead track (id 2) with no notes.
DocumentStore bassAndLead() {
    DocumentStore store = oneNotePerChord();
    REQUIRE(store.addTrack(TrackRole::Lead) == 2);
    return store;
}

}  // namespace

TEST_CASE("insertChords with notes: a lane naming an existing track id goes to that track, whatever its name and role") {
    DocumentStore store = bassAndLead();
    const int tracksBefore = store.nextTrackId();
    std::string refusal = "stale";
    // Inserted at index 1 (before F): the new chord has id 4 and starts at kBar.
    checkOneStep(store, [&](DocumentStore& s) {
        CHECK(s.insertChords(1, {chordWith(kC, 4.0, {chordNote(laneNamed("anything", TrackRole::Bass, 2), 480, 960, 72, 90)})},
                             &refusal) == std::vector<int>{4});
    });
    CHECK(refusal.empty());
    CHECK(store.nextTrackId() == tracksBefore);  // no track was created
    CHECK(trackIdsOf(store) == std::vector<int>{1, 2});
    CHECK(notesOf(store, 0) == kOneNotePerChord);  // the Bass track is untouched
    REQUIRE(notesOf(store, 1).size() == 1);
    CHECK(notesOf(store, 1).at(0) == TrackNote{4, 72, 4, 480, 960, 90});  // id from the counter, anchor the new chord
    CHECK(noteStart(store.doc(), notesOf(store, 1).at(0)) == kBar + 480);
    CHECK(store.nextNoteId() == 5);
}

TEST_CASE("insertChords with notes: no track id (or none in this document) resolves by name and role, uniquely") {
    DocumentStore store = bassAndLead();
    std::string refusal;
    SUBCASE("name and role of an existing track") {
        CHECK(store.insertChords(0, {chordWith(kC, 4.0, {chordNote(laneNamed("Lead", TrackRole::Lead), 0, 480, 72)})},
                                 &refusal) == std::vector<int>{4});
        CHECK(trackIdsOf(store) == std::vector<int>{1, 2});
        CHECK(noteIdsOf(store, 1) == std::vector<int>{4});
    }
    SUBCASE("a track id this document does not have falls back to the name") {
        CHECK(store.insertChords(0, {chordWith(kC, 4.0, {chordNote(laneNamed("Bass", TrackRole::Bass, 77), 0, 480, 40)})},
                                 &refusal) == std::vector<int>{4});
        CHECK(trackIdsOf(store) == std::vector<int>{1, 2});
        CHECK(notesOf(store, 0).size() == 4);
    }
    SUBCASE("a name longer than the track limit is cut before it is compared") {
        REQUIRE(store.patchTrack(2, std::string(kMaxTrackNameBytes, 'x'), std::nullopt));
        CHECK(store.insertChords(0, {chordWith(kC, 4.0, {chordNote(laneNamed(std::string(kMaxTrackNameBytes + 10, 'x'),
                                                                           TrackRole::Lead), 0, 480, 72)})},
                                 &refusal) == std::vector<int>{4});
        CHECK(trackIdsOf(store) == std::vector<int>{1, 2});
        CHECK(noteIdsOf(store, 1) == std::vector<int>{4});
    }
    CHECK(refusal.empty());
}

TEST_CASE("insertChords with notes: an absent lane becomes one new track at the end, shared by every note naming it") {
    DocumentStore store = bassAndLead();
    std::string refusal = "stale";
    const std::vector<ChordSpec> chords{
        chordWith(kC, 4.0, {chordNote(laneNamed("Pad", TrackRole::Other), 0, 480, 60), chordNote(laneNamed("Pad", TrackRole::Other), 960, 480, 64)}),
        chordWith(kF, 4.0, {chordNote(laneNamed("Pad", TrackRole::Other), 0, 480, 65), chordNote(laneNamed("Bass", TrackRole::Lead), 0, 480, 77)})};
    checkOneStep(store, [&](DocumentStore& s) { CHECK(s.insertChords(3, chords, &refusal) == std::vector<int>{4, 5}); });
    CHECK(refusal.empty());
    // "Bass" with role Lead is not the Bass track: it is absent too, a second new track.
    REQUIRE(trackIdsOf(store) == std::vector<int>{1, 2, 3, 4});
    CHECK(trackAt(store, 2).name == "Pad");
    CHECK(trackAt(store, 2).role == TrackRole::Other);
    CHECK_FALSE(trackAt(store, 2).mute);
    CHECK_FALSE(trackAt(store, 2).solo);
    CHECK(trackAt(store, 3).name == "Bass");
    CHECK(trackAt(store, 3).role == TrackRole::Lead);
    CHECK(notesOf(store, 2) == std::vector<TrackNote>{TrackNote{4, 60, 4, 0, 480, 100}, TrackNote{5, 64, 4, 960, 480, 100},
                                                      TrackNote{6, 65, 5, 0, 480, 100}});
    CHECK(notesOf(store, 3) == std::vector<TrackNote>{TrackNote{7, 77, 5, 0, 480, 100}});
    CHECK(store.nextTrackId() == 5);
    CHECK(store.nextNoteId() == 8);
}

TEST_CASE("insertChords with notes: notes sort into their track beside the existing ones, anchors on the new chords") {
    DocumentStore store = oneNotePerChord();  // notes at 100, kBar + 200, 2 kBar + 300
    // Two chords at index 1: ids 4 and 5, starting at kBar and kBar + 1920; the old second and third chords move later.
    REQUIRE(store.insertChords(1, {chordWith(kC, 2.0, {chordNote(laneNamed("Bass", TrackRole::Bass, 1), 50, 480, 30)}),
                                   chordWith(kF, 2.0, {chordNote(laneNamed("Bass", TrackRole::Bass, 1), 10, 480, 31)})}) ==
            std::vector<int>{4, 5});
    CHECK(noteIdsOf(store) == std::vector<int>{1, 4, 5, 2, 3});
    CHECK(startsOf(store) == Starts{100, kBar + 50, kBar + 1920 + 10, kBar + 1920 * 2 + 200, 2 * kBar + 1920 * 2 + 300});
    CHECK(noteWithId(store, 4).anchorEventId == 4);
    CHECK(noteWithId(store, 5).anchorEventId == 5);
    CHECK(noteWithId(store, 2).anchorEventId == 2);  // the existing notes keep their chords
}

TEST_CASE("insertChords with notes: notes past their chord's end are carried, inactive") {
    DocumentStore store = threeChordsAndBass();
    // A one-beat chord (960 ticks) and a note at offset 2000: inactive, kept, as the clipboard carries them.
    REQUIRE(store.insertChords(0, {chordWith(kC, 1.0, {chordNote(laneNamed("Bass", TrackRole::Bass, 1), 2000, 480, 40),
                                                       chordNote(laneNamed("Bass", TrackRole::Bass, 1), 100, 480, 41)})}) ==
            std::vector<int>{4});
    REQUIRE(notesOf(store).size() == 2);
    const TrackNote& active = noteWithId(store, 2);
    const TrackNote& inactive = noteWithId(store, 1);
    CHECK(inactive.offsetTick == 2000);
    CHECK(inactive.anchorEventId == 4);
    CHECK_FALSE(noteActive(store.doc(), inactive));
    CHECK(noteActive(store.doc(), active));
    // Lengthening the chord brings it back.
    REQUIRE(store.setLength(4, 4.0));
    CHECK(noteActive(store.doc(), noteWithId(store, 1)));
}

TEST_CASE("insertChords with notes: pitch, velocity, offset and length are clamped as the store clamps them") {
    DocumentStore store = threeChordsAndBass();
    const LaneRef bass = laneNamed("Bass", TrackRole::Bass, 1);
    REQUIRE(store.insertChords(0, {chordWith(kC, 4.0, {chordNote(bass, -50, 1, 200, 0),
                                                       chordNote(bass, 0, 1000, -3, 500),
                                                       chordNote(bass, std::numeric_limits<std::int64_t>::max(),
                                                                 std::numeric_limits<std::int64_t>::max(), 60, 100)})}) ==
            std::vector<int>{4});
    // Sorted by derived start: the two at the chord's start, then the clamped far one.
    REQUIRE(notesOf(store).size() == 3);
    const TrackNote& a = noteWithId(store, 1);
    const TrackNote& b = noteWithId(store, 2);
    const TrackNote& far = noteWithId(store, 3);
    CHECK(a.offsetTick == 0);
    CHECK(a.lengthTicks == kMinTrackNoteTicks);
    CHECK(a.pitch == 127);
    CHECK(a.velocity == 1);
    CHECK(b.pitch == 0);
    CHECK(b.velocity == 127);
    CHECK(b.lengthTicks == 1000);
    // The derived start is clamped to kMaxNoteTick - kMinTrackNoteTicks and the length to what is left (30).
    CHECK(noteStart(store.doc(), far) == kMaxNoteTick - kMinTrackNoteTicks);
    CHECK(far.lengthTicks == kMinTrackNoteTicks);
}

TEST_CASE("insertChords with notes: an ambiguous lane refuses the whole insert, naming the lane") {
    DocumentStore store = bassAndLead();
    REQUIRE(store.addTrack(TrackRole::Lead, std::string("Lead")) == 3);  // a second "Lead" Lead
    const DocumentStore reference = store;
    std::string refusal = "stale";
    CHECK(store.insertChords(0, {chordWith(kC, 4.0, {chordNote(laneNamed("Lead", TrackRole::Lead), 0, 480, 72)})},
                             &refusal).empty());
    CHECK(refusal.find("Lead") != std::string::npos);
    CHECK(refusal.find("more than one") != std::string::npos);
    checkRefused(store, reference);
    // A track id that exists settles it: no ambiguity to resolve.
    CHECK(store.insertChords(0, {chordWith(kC, 4.0, {chordNote(laneNamed("Lead", TrackRole::Lead, 3), 0, 480, 72)})},
                             &refusal) == std::vector<int>{4});
    CHECK(noteIdsOf(store, 2) == std::vector<int>{4});
}

TEST_CASE("insertChords with notes: no room for a new track refuses the whole insert") {
    DocumentStore store = bassAndLead();
    REQUIRE(store.addTrack(TrackRole::Other) == 3);
    std::string refusal = "stale";
    SUBCASE("three tracks, one new lane fits, two do not") {
        const DocumentStore reference = store;
        CHECK(store.insertChords(0, {chordWith(kC, 4.0, {chordNote(laneNamed("A", TrackRole::Other), 0, 480, 60),
                                                         chordNote(laneNamed("B", TrackRole::Other), 0, 480, 61)})},
                                 &refusal).empty());
        CHECK(refusal == "At most " + std::to_string(kMaxTracks) + " tracks");
        checkRefused(store, reference);
        CHECK(store.insertChords(0, {chordWith(kC, 4.0, {chordNote(laneNamed("A", TrackRole::Other), 0, 480, 60),
                                                         chordNote(laneNamed("A", TrackRole::Other), 960, 480, 61)})},
                                 &refusal) == std::vector<int>{4});
        CHECK(trackIdsOf(store) == std::vector<int>{1, 2, 3, 4});
    }
    SUBCASE("four tracks") {
        REQUIRE(store.addTrack(TrackRole::Other) == 4);
        const DocumentStore reference = store;
        CHECK(store.insertChords(0, {chordWith(kC, 4.0, {chordNote(laneNamed("New", TrackRole::Bass), 0, 480, 60)})},
                                 &refusal).empty());
        CHECK(refusal == "At most " + std::to_string(kMaxTracks) + " tracks");
        checkRefused(store, reference);
        // Notes that name existing lanes still go in.
        CHECK(store.insertChords(0, {chordWith(kC, 4.0, {chordNote(laneNamed("Bass", TrackRole::Bass), 0, 480, 60)})},
                                 &refusal) == std::vector<int>{4});
    }
}

TEST_CASE("insertChords with notes: a refusal by the track limits leaves no new track, no ids consumed, no history") {
    DocumentStore store = threeChordsAndBass();
    const DocumentStore reference = store;
    std::vector<ChordNoteSpec> nine;  // one past the polyphony cap, all sounding together, in a brand-new lane
    for (int i = 0; i <= kMaxTrackPolyphony; ++i) {
        nine.push_back(chordNote(laneNamed("Stack", TrackRole::Lead), 0, 480, 40 + i));
    }
    std::string refusal = "stale";
    CHECK(store.insertChords(0, {chordWith(kC, 4.0, nine)}, &refusal).empty());
    CHECK(refusal == kTimingPolyphony);
    checkRefused(store, reference);
    CHECK(trackIdsOf(store) == std::vector<int>{1});
    CHECK(store.nextId() == reference.nextId());
    CHECK(store.selectedEventIds() == reference.selectedEventIds());
}

TEST_CASE("insertChords with notes: refused when the new notes push a track past its note limit") {
    // Chords of four beats, as many as hold 1024 notes at the onset cap's rate, kMaxTrackOnsetsPerBeat a beat; the
    // new chord goes after the last.
    constexpr int spacing = kFeelTicksPerBeat / kMaxTrackOnsetsPerBeat;
    constexpr int chordTicks = 4 * kFeelTicksPerBeat;
    constexpr int chords = ((kMaxNotesPerTrack - 1) * spacing + 30 + chordTicks - 1) / chordTicks;
    static_assert(spacing >= kMinTrackNoteTicks, "the notes must not overlap");
    DocumentStore store;
    for (int i = 0; i < chords; ++i) {
        REQUIRE(store.appendChord(kC, 4.0) == i + 1);
    }
    REQUIRE(store.addTrack(TrackRole::Bass) == 1);
    std::vector<NoteSpec> many;
    for (int i = 0; i < kMaxNotesPerTrack; ++i) {
        many.push_back(ns(60, i * spacing, 30));
    }
    REQUIRE(store.insertNotes(1, many).size() == static_cast<std::size_t>(kMaxNotesPerTrack));
    const DocumentStore reference = store;
    std::string refusal = "stale";
    CHECK(store.insertChords(chords,
                             {chordWith(kC, 4.0, {chordNote(laneNamed("Bass", TrackRole::Bass, 1), 0, 480, 60)})},
                             &refusal).empty());
    CHECK(refusal == "At most " + std::to_string(kMaxNotesPerTrack) + " notes per track");
    checkRefused(store, reference);
}

TEST_CASE("insertChords with notes: the chords become the selection, the note selection stays, a no-notes insert takes no ids") {
    DocumentStore store = oneNotePerChord();
    store.setNoteSelection(1, {2, 3});
    const int nextTrack = store.nextTrackId();
    const int nextNote = store.nextNoteId();
    REQUIRE(store.insertChords(0, {ChordSpec{kC, 2.0}}) == std::vector<int>{4});
    CHECK(store.nextTrackId() == nextTrack);
    CHECK(store.nextNoteId() == nextNote);
    CHECK(store.noteSelection() == NoteSelection{1, {2, 3}});
    REQUIRE(store.insertChords(0, {chordWith(kC, 2.0, {chordNote(laneNamed("Bass", TrackRole::Bass), 0, 480, 40)})}) ==
            std::vector<int>{5});
    CHECK(store.selectedEventIds() == std::vector<int>{5});
    CHECK(store.noteSelection() == NoteSelection{1, {2, 3}});  // untouched: the stale drop only
    CHECK(store.nextNoteId() == nextNote + 1);
}

TEST_CASE("insertChords with notes: an exhausted track or note id counter refuses; nothing is consumed") {
    DocumentStore store = threeChords();
    // A state whose counters sit at the top: replace() takes them as given.
    Document doc = store.doc();
    doc.tracks.push_back(Track{1, "Bass", TrackRole::Bass, false, false, {}});
    SUBCASE("note ids") {
        store.replace(doc, store.nextId(), store.nextSectionId(), 2, INT_MAX - 1);
        const DocumentStore reference = store;
        std::string refusal;
        CHECK(store.insertChords(0, {chordWith(kC, 4.0, {chordNote(laneNamed("Bass", TrackRole::Bass), 0, 480, 40),
                                                         chordNote(laneNamed("Bass", TrackRole::Bass), 0, 480, 41)})},
                                 &refusal).empty());
        CHECK(refusal == "No note ids are left");
        checkRefused(store, reference);
    }
    SUBCASE("track ids") {
        store.replace(doc, store.nextId(), store.nextSectionId(), INT_MAX, 1);
        const DocumentStore reference = store;
        std::string refusal;
        CHECK(store.insertChords(0, {chordWith(kC, 4.0, {chordNote(laneNamed("New", TrackRole::Lead), 0, 480, 40)})},
                                 &refusal).empty());
        CHECK(refusal == "No track ids are left");
        checkRefused(store, reference);
    }
}

// --- transpose on all three paths (tracks design D18) --------------------------------------------------

namespace {

Key keyOf(char letter, int alter, Mode mode) {
    return Key{Tonic{letter, alter}, mode};
}

/// `pitch` + `interval`, an octave off when that leaves 0..127 (D18), written out independently of the engine.
int expectedPitch(int pitch, int interval) {
    const int direct = pitch + interval;
    if (direct > 127) {
        return direct - 12;
    }
    if (direct < 0) {
        return direct + 12;
    }
    return direct;
}

/// C, F, G7 (ids 1..3, four beats) with a Bass track (id 1: notes 1..4) and a Lead track (id 2: note 5).
/// Bass: pitch 2 (id 1) and 6 (id 2) start together on C, 40 on F, 125 on G7; Lead: 60 on C. Under a move of
/// -5 the notes 2 and 6 cross (9 and 1), so the bass order changes.
DocumentStore transposeFixture() {
    DocumentStore store = threeChords();
    REQUIRE(store.addTrack(TrackRole::Bass) == 1);
    REQUIRE(store.addTrack(TrackRole::Lead) == 2);
    REQUIRE(store.insertNotes(1, {ns(2, 0, 480), ns(6, 0, 480), ns(40, kBar, 480, 90), ns(125, 2 * kBar, 480, 80)}) ==
            std::vector<int>{1, 2, 3, 4});
    REQUIRE(store.insertNotes(2, {ns(60, 0, 960, 70)}) == std::vector<int>{5});
    return store;
}

/// Every track note of `store`, id to pitch.
std::unordered_map<int, int> pitchById(const DocumentStore& store) {
    std::unordered_map<int, int> pitches;
    for (const Track& t : store.doc().tracks) {
        for (const TrackNote& n : t.notes) {
            pitches[n.id] = n.pitch;
        }
    }
    return pitches;
}

/// Checks `after` is `before` with every note pitch moved by `interval` (folded) and nothing else of a note or
/// a track changed, and that the notes of each track of `after` are in D4's order.
void checkNotesMoved(const Document& before, const Document& after, int interval) {
    REQUIRE(after.tracks.size() == before.tracks.size());
    const ChordTimeline timeline = chordTimeline(after);
    for (std::size_t t = 0; t < before.tracks.size(); ++t) {
        const Track& a = after.tracks[t];
        const Track& b = before.tracks[t];
        CHECK(a.id == b.id);
        CHECK(a.name == b.name);
        CHECK(a.role == b.role);
        CHECK(a.mute == b.mute);
        CHECK(a.solo == b.solo);
        REQUIRE(a.notes.size() == b.notes.size());
        for (const TrackNote& old : b.notes) {
            const auto it = std::find_if(a.notes.begin(), a.notes.end(), [&](const TrackNote& n) { return n.id == old.id; });
            REQUIRE(it != a.notes.end());
            CHECK(it->pitch == expectedPitch(old.pitch, interval));
            CHECK(it->anchorEventId == old.anchorEventId);
            CHECK(it->offsetTick == old.offsetTick);
            CHECK(it->lengthTicks == old.lengthTicks);
            CHECK(it->velocity == old.velocity);
        }
        std::vector<TrackNote> sorted = a.notes;
        sortTrackNotes(sorted, timeline);
        CHECK(sorted == a.notes);
    }
}

std::vector<ChordEvent> movedBy(std::vector<ChordEvent> events, int semitones) {
    transposeEvents(events, semitones);
    return events;
}

}  // namespace

TEST_CASE("setProjectKey with the switch on: the notes move by chooseKeyTranspose's interval with the chords, one undo step") {
    DocumentStore store = transposeFixture();
    store.setTransposeWithKey(true);
    const int interval = chooseKeyTranspose(store.doc().events, 7);
    REQUIRE(interval == -5);  // the direction the chords take, not +7
    const std::vector<ChordEvent> movedChords = movedBy(store.doc().events, interval);
    const Document before = store.doc();
    const std::uint64_t revision = store.revision();

    store.setProjectKey(keyOf('G', 0, Mode::Ionian));

    const Document after = store.doc();
    CHECK(after.events == movedChords);
    checkNotesMoved(before, after, interval);
    CHECK(pitchById(store) == std::unordered_map<int, int>{{1, 9}, {2, 1}, {3, 35}, {4, 120}, {5, 55}});
    CHECK(store.revision() == revision + 1);  // one successful commit
    std::string error;
    CHECK(validateTracks(after, store.nextTrackId(), store.nextNoteId(), error));

    REQUIRE(store.undo());
    CHECK(store.doc() == before);  // chords, key and notes, one step
    REQUIRE(store.redo());
    CHECK(store.doc() == after);
    CHECK_FALSE(store.redo());
}

TEST_CASE("setProjectKey with the switch on: the notes are re-sorted and the note selection names the same ids in the new order") {
    DocumentStore store = transposeFixture();
    store.setTransposeWithKey(true);
    REQUIRE(noteIdsOf(store) == std::vector<int>{1, 2, 3, 4});  // pitch 2 before pitch 6 on the first chord
    store.setNoteSelection(1, {1, 2, 4});
    REQUIRE(store.noteSelection() == NoteSelection{1, {1, 2, 4}});

    store.setProjectKey(keyOf('G', 0, Mode::Ionian));

    CHECK(noteIdsOf(store) == std::vector<int>{2, 1, 3, 4});  // pitch 1 (was 6) now before pitch 9 (was 2)
    CHECK(store.noteSelection() == NoteSelection{1, {2, 1, 4}});

    REQUIRE(store.undo());
    CHECK(noteIdsOf(store) == std::vector<int>{1, 2, 3, 4});
    CHECK(store.noteSelection() == NoteSelection{1, {1, 2, 4}});
}

TEST_CASE("setProjectKey with the switch off moves no note") {
    DocumentStore store = transposeFixture();
    const std::vector<Track> tracks = store.doc().tracks;
    const std::uint64_t revision = store.revision();
    store.setProjectKey(keyOf('G', 0, Mode::Ionian));
    CHECK(store.doc().projectKey == keyOf('G', 0, Mode::Ionian));
    CHECK(store.doc().tracks == tracks);
    CHECK(store.revision() == revision + 1);  // the key change itself
}

TEST_CASE("setProjectKey: a mode-only change and an enharmonic respelling move no note, switch on") {
    DocumentStore store = transposeFixture();
    store.setTransposeWithKey(true);
    const std::vector<Track> tracks = store.doc().tracks;
    const std::vector<ChordEvent> events = store.doc().events;
    store.setProjectKey(keyOf('C', 0, Mode::Aeolian));
    CHECK(store.doc().tracks == tracks);
    CHECK(store.doc().events == events);
    store.setProjectKey(keyOf('B', 1, Mode::Aeolian));  // B# is C again
    CHECK(store.doc().tracks == tracks);
    CHECK(store.doc().events == events);
}

TEST_CASE("setProjectKey: a tonic and mode change together moves the notes by the tonic interval") {
    DocumentStore store = transposeFixture();
    store.setTransposeWithKey(true);
    const Document before = store.doc();
    const int interval = chooseKeyTranspose(before.events, 2);
    store.setProjectKey(keyOf('D', 0, Mode::Dorian));
    checkNotesMoved(before, store.doc(), interval);
    CHECK(store.doc().events == movedBy(before.events, interval));
}

TEST_CASE("setProjectKey with no chords: the tracks are empty and stay so, only the key changes") {
    DocumentStore store;
    REQUIRE(store.addTrack(TrackRole::Bass) == 1);
    store.setTransposeWithKey(true);
    const std::vector<Track> tracks = store.doc().tracks;
    store.setProjectKey(keyOf('F', 0, Mode::Ionian));
    CHECK(store.doc().projectKey == keyOf('F', 0, Mode::Ionian));
    CHECK(store.doc().tracks == tracks);
}

TEST_CASE("transposeFromKey carries the notes by the chords' interval in the same step") {
    DocumentStore store = transposeFixture();
    store.setProjectKey(keyOf('G', 0, Mode::Ionian));  // switch off: nothing moved yet
    const int interval = chooseKeyTranspose(store.doc().events, 7);
    REQUIRE(interval == -5);
    const std::vector<ChordEvent> movedChords = movedBy(store.doc().events, interval);
    const Document before = store.doc();
    store.setNoteSelection(1, {1, 2});
    const std::uint64_t revision = store.revision();

    REQUIRE(store.transposeFromKey(0));

    CHECK(store.doc().events == movedChords);
    checkNotesMoved(before, store.doc(), interval);
    CHECK(noteIdsOf(store) == std::vector<int>{2, 1, 3, 4});
    CHECK(store.noteSelection() == NoteSelection{1, {2, 1}});
    CHECK(store.revision() == revision + 1);

    REQUIRE(store.undo());
    CHECK(store.doc() == before);
    CHECK(noteIdsOf(store) == std::vector<int>{1, 2, 3, 4});
}

TEST_CASE("transposeFromKey: the same tonic changes nothing, and neither does a document with no chords or notes") {
    DocumentStore store = transposeFixture();
    const DocumentStore reference = store;
    CHECK_FALSE(store.transposeFromKey(0));  // the project tonic is C
    checkRefused(store, reference);

    DocumentStore empty;
    empty.addTrack(TrackRole::Bass);
    empty.setProjectKey(keyOf('G', 0, Mode::Ionian));
    const DocumentStore emptyReference = empty;
    CHECK_FALSE(empty.transposeFromKey(0));
    checkRefused(empty, emptyReference);
}

TEST_CASE("transposeProgression moves chords and notes by exactly the supplied interval, +7 stays +7 and -7 stays -7") {
    for (const int semitones : {7, -7, 1, -1, 11, -11, 5}) {
        CAPTURE(semitones);
        DocumentStore store = transposeFixture();
        const Document before = store.doc();
        const std::vector<ChordEvent> movedChords = movedBy(before.events, semitones);
        const std::uint64_t revision = store.revision();

        REQUIRE(store.transposeProgression(semitones));

        CHECK(store.doc().events == movedChords);
        checkNotesMoved(before, store.doc(), semitones);
        CHECK(store.revision() == revision + 1);
    }
    // Where chooseKeyTranspose would go the other way, the supplied interval still wins.
    DocumentStore store = transposeFixture();
    REQUIRE(chooseKeyTranspose(store.doc().events, 7) == -5);
    REQUIRE(store.transposeProgression(7));
    CHECK(pitchById(store) == std::unordered_map<int, int>{{1, 9}, {2, 13}, {3, 47}, {4, 120}, {5, 67}});
}

TEST_CASE("transposeProgression: a note at 125 moved +7 lands at 120 and one at 2 moved -7 lands at 7") {
    DocumentStore up = transposeFixture();
    REQUIRE(up.transposeProgression(7));
    CHECK(pitchById(up).at(4) == 120);
    DocumentStore down = transposeFixture();
    REQUIRE(down.transposeProgression(-7));
    CHECK(pitchById(down).at(1) == 7);
    CHECK(pitchById(down).at(2) == 11);  // 6 - 7 = -1, folded up
}

TEST_CASE("transposeProgression: one undo step restores chords and notes, redo applies both, a refusal leaves everything") {
    DocumentStore store = transposeFixture();
    store.setNoteSelection(1, {1, 2});
    const Document before = store.doc();
    checkOneStep(store, [](DocumentStore& s) { REQUIRE(s.transposeProgression(-7)); });
    CHECK(store.doc().events != before.events);
    CHECK(store.doc().tracks != before.tracks);

    for (const int refused : {0, 12, -12, 100}) {
        CAPTURE(refused);
        const DocumentStore reference = store;
        CHECK_FALSE(store.transposeProgression(refused));
        checkRefused(store, reference);
    }
}

TEST_CASE("transposeProgression with no chords moves nothing and pushes no history, tracks or not") {
    DocumentStore store;
    REQUIRE(store.addTrack(TrackRole::Lead) == 1);
    const DocumentStore reference = store;
    CHECK_FALSE(store.transposeProgression(7));
    checkRefused(store, reference);
}

TEST_CASE("transpose: an inactive note (past its shortened chord) moves too, and only its pitch") {
    DocumentStore store = threeChordsAndBass();
    REQUIRE(store.insertNotes(1, {ns(50, 2000, 480)}) == std::vector<int>{1});
    REQUIRE(store.setLength(1, 1.0));  // the note now starts past its chord's end: inactive, kept (D3)
    const Document before = store.doc();
    REQUIRE(store.transposeProgression(3));
    checkNotesMoved(before, store.doc(), 3);
}

namespace {

/// C, F, G7 (ids 1..3, four beats) all at octave -1, so `chooseKeyTranspose` takes the LARGER move (+7 for a
/// fifth up, not -5, which would clamp the octaves), with a Bass track (id 1): 40 on C (id 1), 52 on F (id 2),
/// 100 on G7 (id 3). `trackOnlyInterval(7)` is -5, so a note that took the smaller move would land elsewhere.
DocumentStore lowChordsWithBass() {
    DocumentStore store;
    REQUIRE(store.insertChords(0, {ChordSpec{kC, 4.0, 100, std::nullopt, -1}, ChordSpec{kF, 4.0, 100, std::nullopt, -1},
                                   ChordSpec{kG, 4.0, 100, std::nullopt, -1}}) == std::vector<int>{1, 2, 3});
    REQUIRE(store.addTrack(TrackRole::Bass) == 1);
    REQUIRE(store.insertNotes(1, {ns(40, 0, 480), ns(52, kBar, 480), ns(100, 2 * kBar, 480)}) ==
            std::vector<int>{1, 2, 3});
    return store;
}

}  // namespace

TEST_CASE("setProjectKey with the switch on: the notes follow the chords' larger move (+7), not the smaller one (-5)") {
    DocumentStore store = lowChordsWithBass();
    store.setTransposeWithKey(true);
    REQUIRE(chooseKeyTranspose(store.doc().events, 7) == 7);
    REQUIRE(trackOnlyInterval(7) == -5);  // the two differ, so this case tells them apart
    const Document before = store.doc();
    const std::vector<ChordEvent> movedChords = movedBy(before.events, 7);

    store.setProjectKey(keyOf('G', 0, Mode::Ionian));

    CHECK(store.doc().events == movedChords);
    CHECK(pitchById(store) == std::unordered_map<int, int>{{1, 47}, {2, 59}, {3, 107}});  // +7: 40 -> 47, not 35
    checkNotesMoved(before, store.doc(), 7);
    REQUIRE(store.undo());
    CHECK(store.doc() == before);
}

TEST_CASE("transposeFromKey: the notes follow the chords' larger move (+7), not the smaller one (-5)") {
    DocumentStore store = lowChordsWithBass();
    store.setProjectKey(keyOf('G', 0, Mode::Ionian));  // switch off: nothing moves yet
    REQUIRE(pitchById(store) == std::unordered_map<int, int>{{1, 40}, {2, 52}, {3, 100}});
    REQUIRE(chooseKeyTranspose(store.doc().events, 7) == 7);
    const Document before = store.doc();
    const std::vector<ChordEvent> movedChords = movedBy(before.events, 7);

    REQUIRE(store.transposeFromKey(0));

    CHECK(store.doc().events == movedChords);
    CHECK(pitchById(store) == std::unordered_map<int, int>{{1, 47}, {2, 59}, {3, 107}});
    checkNotesMoved(before, store.doc(), 7);
    REQUIRE(store.undo());
    CHECK(store.doc() == before);
}

TEST_CASE("transposeProgression: two notes that fold onto the same pitch keep D4's order by id, and the document validates") {
    DocumentStore store = threeChordsAndBass();
    // Same start on C: 127 (id 1) then 115 (id 2). Moved +1 both land on 116 (127 + 1 folds down an octave).
    REQUIRE(store.insertNotes(1, {ns(127, 0, 480), ns(115, 0, 480)}) == std::vector<int>{1, 2});
    REQUIRE(store.doc().tracks[0].notes[0].id == 2);  // sorted by pitch first: 115 then 127
    const Document before = store.doc();

    REQUIRE(store.transposeProgression(1));

    const std::vector<TrackNote>& notes = store.doc().tracks[0].notes;
    REQUIRE(notes.size() == 2);
    CHECK(notes[0].pitch == 116);
    CHECK(notes[1].pitch == 116);
    CHECK(notes[0].id == 1);  // equal start and pitch: the id breaks the tie, so the order changed
    CHECK(notes[1].id == 2);
    checkNotesMoved(before, store.doc(), 1);
    std::string error;
    CHECK(validateTracks(store.doc(), store.nextTrackId(), store.nextNoteId(), error));
    REQUIRE(store.undo());
    CHECK(store.doc() == before);
}

TEST_CASE("validateTracks: the fault classifies the failure (D17a); a null pointer is fine") {
    const auto faultOf = [](const Document& doc, int nextTrackId = 1000, int nextNoteId = 100000) {
        std::string error;
        TrackFault fault = TrackFault::Onsets;  // overwritten whatever the outcome
        const bool ok = validateTracks(doc, nextTrackId, nextNoteId, error, &fault);
        CHECK(ok == error.empty());
        // The same call without a pointer agrees.
        std::string again;
        CHECK(validateTracks(doc, nextTrackId, nextNoteId, again) == ok);
        CHECK(again == error);
        return fault;
    };
    CHECK(faultOf(threeChordDoc({track(1, {tn(1, 36, 1, 0, 480)})})) == TrackFault::None);
    CHECK(faultOf(Document{}, 1, 1) == TrackFault::None);

    // Structure: everything that is not the domain or a playback limit.
    CHECK(faultOf(threeChordDoc({track(1, {tn(1, 36, 99, 0, 480)})})) == TrackFault::Structure);  // belongs to no chord
    CHECK(faultOf(Document{}, 0, 1) == TrackFault::Structure);                                      // a bad counter
    CHECK(faultOf(threeChordDoc({track(1, {tn(1, 36, 1, 0, kMinTrackNoteTicks - 1)})})) == TrackFault::Structure);
    CHECK(faultOf(threeChordDoc({track(1, {tn(1, 36, 1, 0, 480)})}), 1) == TrackFault::Structure);  // track id at counter

    // Domain: a derived start past the end, a length past kMaxNoteTick - start.
    CHECK(faultOf(threeChordDoc({track(1, {tn(1, 36, 1, kMaxNoteTick, 480)})})) == TrackFault::Domain);
    CHECK(faultOf(threeChordDoc({track(1, {tn(1, 36, 1, 0, kMaxNoteTick + 1)})})) == TrackFault::Domain);
    CHECK(faultOf(threeChordDoc({track(1, {tn(1, 36, 1, 100, kMaxNoteTick - 99)})})) == TrackFault::Domain);
    CHECK(faultOf(threeChordDoc({track(1, {tn(1, 36, 1, 100, kMaxNoteTick - 100)})})) == TrackFault::None);

    // Polyphony: one note more than the cap sounding at once.
    std::vector<TrackNote> stacked;
    for (int i = 0; i <= kMaxTrackPolyphony; ++i) {
        stacked.push_back(tn(i + 1, 36 + i, 1, 0, 480));
    }
    CHECK(faultOf(threeChordDoc({track(1, stacked)})) == TrackFault::Polyphony);
    stacked.pop_back();
    CHECK(faultOf(threeChordDoc({track(1, stacked)})) == TrackFault::None);

    // Onsets: one note more than the cap starting within a beat, none of them overlapping.
    std::vector<TrackNote> burst;
    for (int i = 0; i <= kMaxTrackOnsetsPerBeat; ++i) {
        burst.push_back(tn(i + 1, 36, 1, i * kMinTrackNoteTicks, kMinTrackNoteTicks));
    }
    CHECK(faultOf(threeChordDoc({track(1, burst)})) == TrackFault::Onsets);
    burst.pop_back();
    CHECK(faultOf(threeChordDoc({track(1, burst)})) == TrackFault::None);
}

// --- generateBass (D16): one validated transaction ---------------------------------------------

TEST_CASE("generateBass: replaces the notes the scope's chords own, one undo step, fresh ids, nothing selected") {
    DocumentStore store = threeChordsAndBass();
    REQUIRE(store.insertNotes(1, {ns(48, 100, 480), ns(50, kBar + 200, 480), ns(52, 2 * kBar + 300, 480)}) ==
            std::vector<int>{1, 2, 3});
    store.setNoteSelection(1, {1, 2});
    const std::uint64_t revision = store.revision();
    std::string refusal = "stale";
    CHECK(store.generateBass(1, BassPattern::Roots, {3, 1}, {}, &refusal));  // a non-contiguous scope, in any order
    CHECK(refusal.empty());
    // C and G7 now hold their Roots notes (fresh ids, in chord order); F's note is untouched.
    CHECK(notesOf(store) == std::vector<TrackNote>{TrackNote{4, 36, 1, 0, kBar, 100}, TrackNote{2, 50, 2, 200, 480, 100},
                                                   TrackNote{5, 31, 3, 0, kBar, 100}});
    CHECK(store.nextNoteId() == 6);
    CHECK(store.revision() == revision + 1);
    // The generated notes are not selected; the selection only lost the note that went.
    CHECK(store.noteSelection() == NoteSelection{1, {2}});
    // Exactly one step: undo brings the three old notes back, redo the generated ones.
    const std::vector<TrackNote> generatedNotes = notesOf(store);
    REQUIRE(store.undo());
    CHECK(noteIdsOf(store) == std::vector<int>{1, 2, 3});
    REQUIRE(store.redo());
    CHECK(notesOf(store) == generatedNotes);
    DocumentStore again = threeChordsAndBass();
    REQUIRE(again.insertNotes(1, {ns(48, 100, 480)}).size() == 1);
    checkOneStep(again, [](DocumentStore& s) { REQUIRE(s.generateBass(1, BassPattern::Walking, {})); }, true);
}

TEST_CASE("generateBass: notes of chords outside the scope stay, also when they sound over a scope chord") {
    DocumentStore store = threeChordsAndBass();
    // F's note lasts into G7; G7's own note goes.
    REQUIRE(store.insertNotes(1, {ns(41, kBar, 2 * kBar), ns(43, 2 * kBar + 960, 480)}) == std::vector<int>{1, 2});
    REQUIRE(store.generateBass(1, BassPattern::RootPulse, {3}));
    const std::vector<TrackNote>& notes = notesOf(store);
    REQUIRE(notes.size() == 5);
    CHECK(notes[0] == TrackNote{1, 41, 2, 0, 2 * kBar, 100});
    for (std::size_t i = 1; i < notes.size(); ++i) {
        CHECK(notes[i].anchorEventId == 3);
        CHECK(notes[i].pitch == 31);
        CHECK(notes[i].offsetTick == static_cast<std::int32_t>(960 * (i - 1)));
    }
}

TEST_CASE("generateBass: owned notes go, inactive ones included; the other tracks are untouched") {
    DocumentStore store = threeChordsAndBass();
    REQUIRE(store.addTrack(TrackRole::Lead) == 2);
    REQUIRE(store.insertNotes(1, {ns(48, 3000, 480)}) == std::vector<int>{1});
    REQUIRE(store.insertNotes(2, {ns(72, 100, 480)}) == std::vector<int>{2});
    REQUIRE(store.setLength(1, 2.0));  // C ends at 1920 now: note 1 (offset 3000) is inactive, kept
    REQUIRE(notesOf(store).size() == 1);
    REQUIRE_FALSE(noteActive(store.doc(), notesOf(store).front()));
    const Track lead = trackAt(store, 1);
    REQUIRE(store.generateBass(1, BassPattern::Roots, {1}));
    CHECK(notesOf(store) == std::vector<TrackNote>{TrackNote{3, 36, 1, 0, 1920, 100}});
    CHECK(trackAt(store, 1) == lead);
}

TEST_CASE("generateBass: refused for an unknown track, no chords, an unknown scope id, exhausted ids") {
    DocumentStore store = threeChordsAndBass();
    const DocumentStore reference = store;
    std::string refusal;
    CHECK_FALSE(store.generateBass(9, BassPattern::Roots, {}, {}, &refusal));
    CHECK(refusal == "No track with id 9");
    checkRefused(store, reference);
    CHECK_FALSE(store.generateBass(1, BassPattern::Roots, {1, 42, 43}, {}, &refusal));
    CHECK(refusal == "No chord with id 42");
    checkRefused(store, reference);
    DocumentStore empty;
    REQUIRE(empty.addTrack(TrackRole::Bass) == 1);
    const DocumentStore emptyReference = empty;
    CHECK_FALSE(empty.generateBass(1, BassPattern::Walking, {}, {}, &refusal));
    CHECK(refusal == "Add chords first");
    checkRefused(empty, emptyReference);
    // The note id counter: four Root pulse notes need four ids below INT_MAX, one Roots note one.
    DocumentStore late;
    Document doc;
    doc.events.push_back(ChordEvent{1, kC, 4.0, 100});
    doc.tracks.push_back(Track{1, "Bass", TrackRole::Bass});
    late.replace(doc, 2, 0, 0, INT_MAX - 2);
    const DocumentStore lateReference = late;
    CHECK_FALSE(late.generateBass(1, BassPattern::RootPulse, {}, {}, &refusal));
    CHECK(refusal == "No note ids are left");
    checkRefused(late, lateReference);
    CHECK(late.generateBass(1, BassPattern::Roots, {}, {}, &refusal));
    CHECK(refusal.empty());
    CHECK(noteIdsOf(late) == std::vector<int>{INT_MAX - 2});
    CHECK(late.nextNoteId() == INT_MAX - 1);
    // The boundary: the last four ids below INT_MAX can be handed out, leaving the counter at INT_MAX, where the
    // next generation is refused.
    DocumentStore last;
    last.replace(doc, 2, 0, 0, INT_MAX - 4);
    CHECK(last.generateBass(1, BassPattern::RootPulse, {}, {}, &refusal));
    CHECK(refusal.empty());
    CHECK(noteIdsOf(last) == std::vector<int>{INT_MAX - 4, INT_MAX - 3, INT_MAX - 2, INT_MAX - 1});
    CHECK(last.nextNoteId() == INT_MAX);
    const DocumentStore lastReference = last;
    CHECK_FALSE(last.generateBass(1, BassPattern::Roots, {}, {}, &refusal));
    CHECK(refusal == "No note ids are left");
    checkRefused(last, lastReference);
}

TEST_CASE("generateBass: refused whole by validateTracks, in its words; the replaced notes do not count") {
    SUBCASE("polyphony across tracks") {
        DocumentStore store = threeChordsAndBass();
        REQUIRE(store.addTrack(TrackRole::Lead) == 2);
        std::vector<NoteSpec> pad;
        for (int i = 0; i < kMaxTrackPolyphony - 1; ++i) {
            pad.push_back(ns(60 + i, 0, kBar));
        }
        REQUIRE(store.insertNotes(2, pad).size() == static_cast<std::size_t>(kMaxTrackPolyphony - 1));
        REQUIRE(store.insertNotes(1, {ns(40, 0, kBar)}).size() == 1);
        REQUIRE(trackPolyphony(store.doc()) == kMaxTrackPolyphony);
        // At the cap: Roots over C replaces the bass's own note, so it still fits.
        CHECK(store.generateBass(1, BassPattern::Roots, {1}));
        CHECK(trackPolyphony(store.doc()) == kMaxTrackPolyphony);
        // One more sounding note anywhere over C, and a generation that adds one is refused whole.
        REQUIRE(store.addTrack(TrackRole::Other) == 3);
        REQUIRE(store.insertNotes(3, {ns(90, kBar + 100, 480)}).size() == 1);
        REQUIRE(store.insertNotes(2, {ns(84, kBar, kBar)}).size() == 1);
        std::vector<NoteSpec> more;
        for (int i = 0; i < kMaxTrackPolyphony - 2; ++i) {
            more.push_back(ns(70 + i, kBar, kBar));
        }
        REQUIRE(store.insertNotes(2, more).size() == more.size());
        REQUIRE(trackPolyphony(store.doc()) == kMaxTrackPolyphony);
        store.setNoteSelection(3, {});
        const DocumentStore reference = store;
        std::string refusal;
        CHECK_FALSE(store.generateBass(1, BassPattern::Roots, {2}, {}, &refusal));
        CHECK(refusal == kPolyphonyMessage);
        checkRefused(store, reference);
    }
    SUBCASE("onsets across tracks") {
        // Fifteen starts of another track inside the first beat of C: the cap. Root pulse over C would start a
        // sixteenth note in that window; over F, a bar later, it fits.
        DocumentStore store = threeChordsAndBass();
        REQUIRE(store.addTrack(TrackRole::Lead) == 2);
        std::vector<NoteSpec> busy;
        for (int i = 0; i < kMaxTrackOnsetsPerBeat; ++i) {
            busy.push_back(ns(60 + i % 12, i * 60, kMinTrackNoteTicks));
        }
        REQUIRE(store.insertNotes(2, busy).size() == busy.size());
        REQUIRE(densestOnsetWindow(store.doc()) == kMaxTrackOnsetsPerBeat);
        store.setNoteSelection(kNoTrackId, {});
        const DocumentStore reference = store;
        std::string refusal;
        CHECK_FALSE(store.generateBass(1, BassPattern::RootPulse, {1}, {}, &refusal));
        CHECK(refusal == kOnsetMessage);
        checkRefused(store, reference);
        CHECK(store.generateBass(1, BassPattern::RootPulse, {2}, {}, &refusal));
        CHECK(refusal.empty());
        CHECK(densestOnsetWindow(store.doc()) == kMaxTrackOnsetsPerBeat);
    }
    SUBCASE("more than kMaxNotesPerTrack notes") {
        // Five 64-beat chords in 7/8: 256 subdivisions each, 1280 Octaves notes; two to the beat over all tracks.
        DocumentStore store;
        store.setMeter({7, 8});
        for (int i = 0; i < 5; ++i) {
            REQUIRE(store.appendChord(kC, kMaxLengthBeats) == i + 1);
        }
        REQUIRE(store.addTrack(TrackRole::Bass) == 1);
        const DocumentStore reference = store;
        std::string refusal;
        CHECK_FALSE(store.generateBass(1, BassPattern::Octaves, {}, {}, &refusal));
        CHECK(refusal == "At most " + std::to_string(kMaxNotesPerTrack) + " notes per track");
        checkRefused(store, reference);
        CHECK(store.generateBass(1, BassPattern::Octaves, {1, 2, 3, 4}, {}, &refusal));  // exactly 1024
        CHECK(notesOf(store).size() == static_cast<std::size_t>(kMaxNotesPerTrack));
    }
}

TEST_CASE("generateBass: nothing owned and nothing generated is a no-op; silence still removes the owned notes") {
    DocumentStore store;
    REQUIRE(store.appendChord(kC, 0.5) == 1);
    REQUIRE(store.addTrack(TrackRole::Bass) == 1);
    Feel down;
    down.rhythm = Rhythm::Arpeggio;
    down.pattern = ArpPattern::Down;
    down.rate = ArpRate::Half;
    store.setFeel(down);  // [0, 480) plays G then E: Follow feel finds no C
    const DocumentStore reference = store;
    std::string refusal = "stale";
    CHECK_FALSE(store.generateBass(1, BassPattern::FollowFeel, {}, {}, &refusal));
    CHECK(refusal.empty());
    checkRefused(store, reference);
    REQUIRE(store.insertNotes(1, {ns(36, 0, 240)}).size() == 1);
    CHECK(store.generateBass(1, BassPattern::FollowFeel, {1}, {}, &refusal));
    CHECK(refusal.empty());
    CHECK(notesOf(store).empty());
}

TEST_CASE("generateBass: a repeat in the scope counts once; regenerating makes a new step with fresh ids") {
    DocumentStore store = threeChordsAndBass();
    REQUIRE(store.generateBass(1, BassPattern::Roots, {2, 2}));
    CHECK(notesOf(store) == std::vector<TrackNote>{TrackNote{1, 29, 2, 0, kBar, 100}});
    const std::uint64_t revision = store.revision();
    REQUIRE(store.generateBass(1, BassPattern::Roots, {2}));
    CHECK(notesOf(store) == std::vector<TrackNote>{TrackNote{2, 29, 2, 0, kBar, 100}});
    CHECK(store.revision() == revision + 1);
    REQUIRE(store.undo());
    CHECK(noteIdsOf(store) == std::vector<int>{1});
}

TEST_CASE("generateBass: the notes are anchored to their chords, so a later resize carries them") {
    DocumentStore store = threeChordsAndBass();
    REQUIRE(store.generateBass(1, BassPattern::RootPulse, {}));
    REQUIRE(notesOf(store).size() == 12);
    const std::vector<TrackNote> before = notesOf(store);
    REQUIRE(store.setLength(1, 8.0));  // F and G7 start a bar later; their notes keep chord and offset
    CHECK(notesOf(store) == before);
    for (const TrackNote& n : notesOf(store)) {
        const std::int64_t chordStart = n.anchorEventId == 1 ? 0 : (n.anchorEventId == 2 ? 2 * kBar : 3 * kBar);
        CHECK(noteStart(store.doc(), n) == chordStart + n.offsetTick);
    }
}

TEST_CASE("generateBass: a role never limits the track it writes to") {
    DocumentStore store = threeChords();
    REQUIRE(store.addTrack(TrackRole::Lead) == 1);
    REQUIRE(store.addTrack(TrackRole::Other) == 2);
    CHECK(store.generateBass(1, BassPattern::Octaves, {1}));
    CHECK(store.generateBass(2, BassPattern::RootFifth, {3}));
    CHECK(notesOf(store, 0).size() == 8);
    CHECK(notesOf(store, 1).size() == 4);
}

TEST_CASE("generateBass: a negative variation is checked first; any other is accepted for every pattern") {
    // Generators design G12: a negative variation is refused for every pattern, before anything else. Generate takes
    // design K8: any other is accepted for every pattern and reduced modulo its take count (takeCount, generate.h), so
    // every pattern, Riff included, writes exactly the notes the generator gives that variation.
    DocumentStore store = threeChordsAndBass();
    std::string refusal;
    for (int p = 0; p < kBassPatternCount; ++p) {
        const auto pattern = static_cast<BassPattern>(p);
        CAPTURE(bassPatternName(pattern));
        for (int variation : {1, 64, INT_MAX}) {
            CAPTURE(variation);
            DocumentStore given = threeChordsAndBass();  // fresh, so every pattern starts from an empty track
            refusal = "stale";
            CHECK(given.generateBass(1, pattern, {}, GenerateOptions{variation}, &refusal));
            CHECK(refusal.empty());
            const std::vector<GeneratedNote> take = generateBass(given.doc(), pattern, {}, GenerateOptions{variation});
            REQUIRE(notesOf(given).size() == take.size());
            for (std::size_t i = 0; i < take.size(); ++i) {
                CAPTURE(i);
                CHECK(notesOf(given)[i].anchorEventId == take[i].anchorEventId);
                CHECK(notesOf(given)[i].offsetTick == take[i].offsetTick);
                CHECK(notesOf(given)[i].lengthTicks == take[i].lengthTicks);
                CHECK(notesOf(given)[i].pitch == take[i].pitch);
                CHECK(notesOf(given)[i].velocity == take[i].velocity);
            }
            // The store records the reduced take, not the variation: Walking's 64 is take 64 % 12 = 4, INT_MAX is
            // take 7 for an 8-take pattern.
            const int reduced = variation % takeCount(pattern);
            REQUIRE(trackAt(given, 0).generated.has_value());
            CHECK(trackAt(given, 0).generated->take == reduced);
            CHECK(trackAt(given, 0).takes.bass[static_cast<std::size_t>(p)] == reduced);
        }
    }
    REQUIRE(store.generateBass(1, BassPattern::Riff, {}, GenerateOptions{1}, &refusal));
    const DocumentStore reference = store;
    for (int p = 0; p < kBassPatternCount; ++p) {
        const auto pattern = static_cast<BassPattern>(p);
        CAPTURE(bassPatternName(pattern));
        for (int variation : {-1, INT_MIN}) {
            CHECK_FALSE(store.generateBass(1, pattern, {}, GenerateOptions{variation}, &refusal));
            CHECK(refusal == "variation must not be negative");
            checkRefused(store, reference);
        }
    }
    // Before the track is looked at: a negative variation is reported even for an unknown track; any other is not a
    // reason, so the unknown track is.
    CHECK_FALSE(store.generateBass(9, BassPattern::Riff, {}, GenerateOptions{-1}, &refusal));
    CHECK(refusal == "variation must not be negative");
    checkRefused(store, reference);
    CHECK_FALSE(store.generateBass(9, BassPattern::Roots, {}, GenerateOptions{1}, &refusal));
    CHECK(refusal == "No track with id 9");
    checkRefused(store, reference);
}

TEST_CASE("generateBass: Walking reads sevenths through the store") {
    // Eight beats of C alone, Loop off. Off: 36 40 43 48 52 48 43 40. On, C's colour B (11) joins the tones the line
    // steps through: 36 40 43 47 48 52 48 47 (test_generate.cpp derives both).
    const auto pitchesWith = [](bool sevenths) {
        DocumentStore store;
        REQUIRE(store.appendChord(kC, 8.0) == 1);
        REQUIRE(store.addTrack(TrackRole::Bass) == 1);
        store.setProgressionLoop(false);  // on by default: the last hit would approach C again
        REQUIRE(store.generateBass(1, BassPattern::Walking, {}, GenerateOptions{0, sevenths}));
        std::vector<int> pitches;
        for (const TrackNote& n : notesOf(store)) {
            pitches.push_back(n.pitch);
        }
        return pitches;
    };
    CHECK(pitchesWith(false) == std::vector<int>{36, 40, 43, 48, 52, 48, 43, 40});
    CHECK(pitchesWith(true) == std::vector<int>{36, 40, 43, 47, 48, 52, 48, 47});
}

// --- generateLead (D22): the same transaction as generateBass ----------------------------------

TEST_CASE("generateLead: replaces the notes the scope's chords own, one undo step, fresh ids, nothing selected") {
    DocumentStore store = threeChordsAndLead();
    REQUIRE(store.insertNotes(1, {ns(60, 100, 480), ns(62, kBar + 200, 480), ns(64, 2 * kBar + 300, 480)}) ==
            std::vector<int>{1, 2, 3});
    store.setNoteSelection(1, {1, 2});
    const std::uint64_t revision = store.revision();
    std::string refusal = "stale";
    // Held tone over C and G7 (a non-contiguous scope, in any order): C holds C5; F, outside the scope, still moves
    // the line (to C5); G7 holds B4, nearest C5.
    CHECK(store.generateLead(1, LeadPattern::HeldTone, {3, 1}, GenerateOptions{0}, &refusal));
    CHECK(refusal.empty());
    CHECK(notesOf(store) == std::vector<TrackNote>{TrackNote{4, 72, 1, 0, kBar, 100}, TrackNote{2, 62, 2, 200, 480, 100},
                                                   TrackNote{5, 71, 3, 0, kBar, 100}});
    CHECK(store.nextNoteId() == 6);
    CHECK(store.revision() == revision + 1);
    CHECK(store.noteSelection() == NoteSelection{1, {2}});  // the generated notes are not selected
    const std::vector<TrackNote> generatedNotes = notesOf(store);
    REQUIRE(store.undo());
    CHECK(noteIdsOf(store) == std::vector<int>{1, 2, 3});
    REQUIRE(store.redo());
    CHECK(notesOf(store) == generatedNotes);
    // The store writes exactly the pure generator's notes, for every pattern.
    for (int p = 0; p < kLeadPatternCount; ++p) {
        const auto pattern = static_cast<LeadPattern>(p);
        CAPTURE(leadPatternName(pattern));
        DocumentStore fresh = threeChordsAndLead();
        const std::vector<GeneratedNote> expected = generateLead(fresh.doc(), pattern, {});
        checkOneStep(fresh, [&](DocumentStore& s) { REQUIRE(s.generateLead(1, pattern, {}, GenerateOptions{0})); }, true);
        REQUIRE(notesOf(fresh).size() == expected.size());
        for (std::size_t i = 0; i < expected.size(); ++i) {
            const TrackNote& n = notesOf(fresh)[i];
            CHECK(n.id == static_cast<int>(i) + 1);
            CHECK(GeneratedNote{n.anchorEventId, n.offsetTick, n.lengthTicks, n.pitch, n.velocity} == expected[i]);
        }
    }
}

TEST_CASE("generateLead: owned notes go, inactive ones included; notes of other chords and tracks stay") {
    DocumentStore store = threeChordsAndLead();
    REQUIRE(store.addTrack(TrackRole::Bass) == 2);
    REQUIRE(store.insertNotes(1, {ns(70, 3000, 480), ns(65, kBar, 2 * kBar)}) == std::vector<int>{1, 2});
    REQUIRE(store.insertNotes(2, {ns(36, 100, 480)}) == std::vector<int>{3});
    REQUIRE(store.setLength(1, 2.0));  // C ends at 1920: note 1 (offset 3000) is inactive, kept
    REQUIRE_FALSE(noteActive(store.doc(), notesOf(store).back()));
    const Track bass = trackAt(store, 1);
    REQUIRE(store.generateLead(1, LeadPattern::HeldTone, {1}, GenerateOptions{0}));
    // C's inactive note went; F's note, lasting into G7, stays.
    const std::vector<TrackNote>& notes = notesOf(store);
    REQUIRE(notes.size() == 2);
    CHECK(notes[0] == TrackNote{4, 72, 1, 0, 1920, 100});
    CHECK(notes[1].id == 2);
    CHECK(trackAt(store, 1) == bass);
}

TEST_CASE("generateLead: Motif's variation; the other patterns accept one too, negatives refused for all") {
    DocumentStore store = threeChordsAndLead();
    REQUIRE(store.generateLead(1, LeadPattern::Motif, {}, GenerateOptions{9}));
    const std::vector<GeneratedNote> nine = generateLead(store.doc(), LeadPattern::Motif, {}, GenerateOptions{9});
    REQUIRE(notesOf(store).size() == nine.size());
    CHECK(notesOf(store).front().pitch == nine.front().pitch);
    // 73 is 9 again (modulo 64): the same notes, fresh ids, a new step.
    const std::vector<TrackNote> before = notesOf(store);
    const std::uint64_t revision = store.revision();
    REQUIRE(store.generateLead(1, LeadPattern::Motif, {}, GenerateOptions{73}));
    CHECK(store.revision() == revision + 1);
    REQUIRE(notesOf(store).size() == before.size());
    for (std::size_t i = 0; i < before.size(); ++i) {
        CHECK(notesOf(store)[i].id == before[i].id + static_cast<int>(before.size()));
        CHECK(notesOf(store)[i].pitch == before[i].pitch);
        CHECK(notesOf(store)[i].offsetTick == before[i].offsetTick);
    }
    CHECK(store.generateLead(1, LeadPattern::Motif, {}, GenerateOptions{INT_MAX}));
    const DocumentStore reference = store;
    std::string refusal;
    for (int p = 0; p < kLeadPatternCount; ++p) {
        const auto pattern = static_cast<LeadPattern>(p);
        CAPTURE(leadPatternName(pattern));
        CHECK_FALSE(store.generateLead(1, pattern, {}, GenerateOptions{-1}, &refusal));
        CHECK(refusal == "variation must not be negative");
        checkRefused(store, reference);
        CHECK_FALSE(store.generateLead(1, pattern, {}, GenerateOptions{INT_MIN}, &refusal));
        CHECK(refusal == "variation must not be negative");
        checkRefused(store, reference);
        if (!hasTakes(pattern)) {
            // Generate takes design K8: accepted and reduced modulo the one take, so the same notes as variation 0
            // (fresh stores, so the ids agree too).
            DocumentStore zero = threeChordsAndLead();
            REQUIRE(zero.generateLead(1, pattern, {}, GenerateOptions{0}));
            for (int variation : {1, 64, INT_MAX}) {
                CAPTURE(variation);
                DocumentStore given = threeChordsAndLead();
                refusal = "stale";
                CHECK(given.generateLead(1, pattern, {}, GenerateOptions{variation}, &refusal));
                CHECK(refusal.empty());
                CHECK(notesOf(given) == notesOf(zero));
            }
        }
    }
    // The negative check comes first: reported even for an unknown track; any other variation is not a reason, so
    // the unknown track is.
    CHECK_FALSE(store.generateLead(9, LeadPattern::HeldTone, {}, GenerateOptions{-1}, &refusal));
    CHECK(refusal == "variation must not be negative");
    checkRefused(store, reference);
    CHECK_FALSE(store.generateLead(9, LeadPattern::HeldTone, {}, GenerateOptions{1}, &refusal));
    CHECK(refusal == "No track with id 9");
    checkRefused(store, reference);
}

TEST_CASE("generateLead: the take patterns accept any non-negative variation") {
    // Motif and Pentatonic riff (generators design G8, G12): 1, 64 and INT_MAX are accepted, each a step writing the
    // pure generator's notes for that variation.
    for (LeadPattern pattern : {LeadPattern::Motif, LeadPattern::PentatonicRiff}) {
        CAPTURE(leadPatternName(pattern));
        REQUIRE(hasTakes(pattern));
        for (int variation : {1, 64, INT_MAX}) {
            CAPTURE(variation);
            DocumentStore store = threeChordsAndLead();
            const std::vector<GeneratedNote> expected =
                generateLead(store.doc(), pattern, {}, GenerateOptions{variation});
            std::string refusal = "stale";
            checkOneStep(store, [&](DocumentStore& s) {
                REQUIRE(s.generateLead(1, pattern, {}, GenerateOptions{variation}, &refusal));
            }, true);
            CHECK(refusal.empty());
            REQUIRE(notesOf(store).size() == expected.size());
            for (std::size_t i = 0; i < expected.size(); ++i) {
                const TrackNote& n = notesOf(store)[i];
                CHECK(GeneratedNote{n.anchorEventId, n.offsetTick, n.lengthTicks, n.pitch, n.velocity} == expected[i]);
            }
        }
    }
}

TEST_CASE("generateLead: refused for an unknown track, no chords, an unknown scope id, exhausted ids") {
    DocumentStore store = threeChordsAndLead();
    const DocumentStore reference = store;
    std::string refusal;
    CHECK_FALSE(store.generateLead(9, LeadPattern::Motif, {}, GenerateOptions{0}, &refusal));
    CHECK(refusal == "No track with id 9");
    checkRefused(store, reference);
    CHECK_FALSE(store.generateLead(1, LeadPattern::Motif, {1, 42, 43}, GenerateOptions{0}, &refusal));
    CHECK(refusal == "No chord with id 42");
    checkRefused(store, reference);
    DocumentStore empty;
    REQUIRE(empty.addTrack(TrackRole::Lead) == 1);
    const DocumentStore emptyReference = empty;
    CHECK_FALSE(empty.generateLead(1, LeadPattern::Stepwise, {}, GenerateOptions{0}, &refusal));
    CHECK(refusal == "Add chords first");
    checkRefused(empty, emptyReference);
    // Four Motif notes need four ids below INT_MAX, one Held tone note one.
    DocumentStore late;
    Document doc;
    doc.events.push_back(ChordEvent{1, kC, 4.0, 100});
    doc.tracks.push_back(Track{1, "Lead", TrackRole::Lead});
    late.replace(doc, 2, 0, 0, INT_MAX - 2);
    const DocumentStore lateReference = late;
    CHECK_FALSE(late.generateLead(1, LeadPattern::Motif, {}, GenerateOptions{0}, &refusal));
    CHECK(refusal == "No note ids are left");
    checkRefused(late, lateReference);
    CHECK(late.generateLead(1, LeadPattern::HeldTone, {}, GenerateOptions{0}, &refusal));
    CHECK(refusal.empty());
    CHECK(noteIdsOf(late) == std::vector<int>{INT_MAX - 2});
}

TEST_CASE("generateLead: the capacity pin is refused whole; a smaller scope of the same line fits") {
    // 32 C power chords of 64 beats under LowThenUpper: within the feel budget, 1,536 Follow feel notes (48 a chord).
    DocumentStore store;
    for (int i = 0; i < 32; ++i) {
        REQUIRE(store.appendChord(chord(0, "5"), kMaxLengthBeats) == i + 1);
    }
    store.setFeel(Feel{Rhythm::LowThenUpper});
    REQUIRE(store.addTrack(TrackRole::Lead) == 1);
    const DocumentStore reference = store;
    std::string refusal;
    CHECK_FALSE(store.generateLead(1, LeadPattern::FollowFeel, {}, GenerateOptions{0}, &refusal));
    CHECK(refusal == "At most " + std::to_string(kMaxNotesPerTrack) + " notes per track");
    checkRefused(store, reference);
    // Capacity is the replacement's own: 21 chords are 1,008 notes.
    std::vector<int> scope;
    for (int id = 1; id <= 21; ++id) {
        scope.push_back(id);
    }
    CHECK(store.generateLead(1, LeadPattern::FollowFeel, scope, GenerateOptions{0}, &refusal));
    CHECK(notesOf(store).size() == 21u * 48u);
}

TEST_CASE("generateLead: nothing owned and nothing generated is a no-op; silence still removes the owned notes") {
    DocumentStore store;
    REQUIRE(store.appendChord(kC, 0.5) == 1);
    REQUIRE(store.addTrack(TrackRole::Lead) == 1);
    Feel up;
    up.rhythm = Rhythm::Arpeggio;
    up.pattern = ArpPattern::Up;
    up.rate = ArpRate::Half;
    store.setFeel(up);  // [0, 480) plays C then E: Follow feel finds no G, the top note's class
    const DocumentStore reference = store;
    std::string refusal = "stale";
    CHECK_FALSE(store.generateLead(1, LeadPattern::FollowFeel, {}, GenerateOptions{0}, &refusal));
    CHECK(refusal.empty());
    checkRefused(store, reference);
    REQUIRE(store.insertNotes(1, {ns(72, 0, 240)}).size() == 1);
    CHECK(store.generateLead(1, LeadPattern::FollowFeel, {1}, GenerateOptions{0}, &refusal));
    CHECK(refusal.empty());
    CHECK(notesOf(store).empty());
}

TEST_CASE("generateLead: every Follow feel note is audible in compilePlayback, none merged into a chord note") {
    // Am, F, C, G under Block feel: Follow feel plays each voicing's top note an octave up. In the same instrument a
    // lead note in unison with the top note, starting with it, would be merged into the chord's note by playback.
    DocumentStore store;
    for (const Chord& c : {chord(9, "min"), kF, kC, chord(7, "maj")}) {
        store.appendChord(c, 4.0, 100);
    }
    REQUIRE(store.addTrack(TrackRole::Lead) == 1);
    const std::size_t chordEvents = compilePlayback(store.doc()).events.size();
    REQUIRE(chordEvents == compile(store.doc()).events.size());
    REQUIRE(store.generateLead(1, LeadPattern::FollowFeel, {}, GenerateOptions{0}));
    REQUIRE(notesOf(store).size() == 4);
    const Compiled played = compilePlayback(store.doc());
    CHECK(played.events.size() == chordEvents + 2 * notesOf(store).size());
    const std::vector<std::vector<int>> voiced = voicings(store.doc());
    for (std::size_t i = 0; i < notesOf(store).size(); ++i) {
        const TrackNote& n = notesOf(store)[i];
        CAPTURE(n.pitch);
        CHECK(n.pitch == voiced[i].back() + 12);
        const double beat = static_cast<double>(noteStart(store.doc(), n)) / kFeelTicksPerBeat;
        const auto ons = std::count_if(played.events.begin(), played.events.end(), [&](const NoteEvent& e) {
            return e.on && e.pitch == n.pitch && e.beat == beat;
        });
        CHECK(ons == 1);
    }
}

TEST_CASE("generateLead: a role never limits the track it writes to") {
    DocumentStore store = threeChords();
    REQUIRE(store.addTrack(TrackRole::Bass) == 1);
    REQUIRE(store.addTrack(TrackRole::Other) == 2);
    CHECK(store.generateLead(1, LeadPattern::Arpeggio, {1}, GenerateOptions{0}));
    CHECK(store.generateLead(2, LeadPattern::GuideTones, {3}, GenerateOptions{0}));
    CHECK(notesOf(store, 0).size() == 8);
    CHECK(notesOf(store, 1).size() == 2);
}

TEST_CASE("generate: sevenths is never refused and changes only the patterns that read it") {
    // Generators design G12: `sevenths` rides along with every pattern, in one undo step each. A pattern that does not
    // read it (G9) writes with it on exactly the notes it writes with it off. Bass Arpeggio reads it: over C and F
    // (no colour of their own) it differs. Walking and Riff read it too but write the same notes here: Walking's four
    // hits over C and F are B, two chord tones below the colour note and the approach (C: 36 40 43 28; F: 29 33 36 30),
    // and Riff's take 0 (shape {0, 0, 2, 0}) never asks for the fourth riff tone, where the colour note goes. Both are
    // shown to differ elsewhere ("generateBass: Walking reads sevenths through the store"; test_generate.cpp).
    // The four lead arpeggios read it too (T', G7) and differ here: C gains B (71, 83), so from 72 Up plays 72 76 79 83
    // (not 84), Down 72 71 (not 67), Up and down 72 76 79 83 (W = 72 76 79 83 84), Broken 72 79 76 83 (not 79).
    // Motif and Guide tones read it (G9) and differ here too. Motif, take 0: F gains its colour E, T' = 60 64 65 69 72
    // 76 77 81 84, base 72 (index 4): 72 76 77 76, where T gives 72 77 81 77. Guide tones: over C, B becomes the
    // colour B, (71, 76) from 72 instead of (76, 79). Pentatonic riff never reads it (G8) and stays equal.
    for (int p = 0; p < kBassPatternCount; ++p) {
        const auto pattern = static_cast<BassPattern>(p);
        CAPTURE(bassPatternName(pattern));
        DocumentStore off = threeChordsAndBass();
        DocumentStore on = threeChordsAndBass();
        std::string refusal = "stale";
        checkOneStep(off, [&](DocumentStore& s) { REQUIRE(s.generateBass(1, pattern, {}, GenerateOptions{0, false})); }, true);
        checkOneStep(on, [&](DocumentStore& s) { REQUIRE(s.generateBass(1, pattern, {}, GenerateOptions{0, true}, &refusal)); }, true);
        CHECK(refusal.empty());
        if (pattern == BassPattern::Arpeggio) {
            CHECK_FALSE(notesOf(on) == notesOf(off));
        } else {
            CHECK(notesOf(on) == notesOf(off));
        }
        CHECK(on.nextNoteId() == off.nextNoteId());
    }
    for (int p = 0; p < kLeadPatternCount; ++p) {
        const auto pattern = static_cast<LeadPattern>(p);
        CAPTURE(leadPatternName(pattern));
        DocumentStore off = threeChordsAndLead();
        DocumentStore on = threeChordsAndLead();
        std::string refusal = "stale";
        checkOneStep(off, [&](DocumentStore& s) { REQUIRE(s.generateLead(1, pattern, {}, GenerateOptions{0, false})); }, true);
        checkOneStep(on, [&](DocumentStore& s) { REQUIRE(s.generateLead(1, pattern, {}, GenerateOptions{0, true}, &refusal)); }, true);
        CHECK(refusal.empty());
        if (pattern == LeadPattern::Arpeggio || pattern == LeadPattern::ArpeggioDown ||
            pattern == LeadPattern::ArpeggioUpDown || pattern == LeadPattern::ArpeggioBroken ||
            pattern == LeadPattern::Motif || pattern == LeadPattern::GuideTones) {
            CHECK_FALSE(notesOf(on) == notesOf(off));
        } else {
            CHECK(notesOf(on) == notesOf(off));
        }
        CHECK(on.nextNoteId() == off.nextNoteId());
    }
}

TEST_CASE("replaceChord: the chord's notes, the sections and both selections stay") {
    DocumentStore store = threeChordsAndLead();
    REQUIRE(store.addSection(1, "B") != kNoSectionId);
    REQUIRE(store.doc().sections.size() == 2);
    REQUIRE(store.insertNotes(1, {ns(65, kBar, 960), ns(69, kBar + 960, 960)}).size() == 2);
    store.setSelectedEvents({1, 2});
    const std::vector<Track> tracksBefore = store.doc().tracks;
    const auto sectionsBefore = store.doc().sections;
    const auto noteSelectionBefore = store.noteSelection();
    const auto eventSelectionBefore = store.selectedEventIds();
    checkOneStep(store, [](DocumentStore& s) { REQUIRE(s.replaceChord(2, chord(2, "min"))); });
    CHECK(store.doc().tracks == tracksBefore);
    CHECK(store.noteSelection() == noteSelectionBefore);
    CHECK(store.selectedEventIds() == eventSelectionBefore);
    CHECK(store.doc().sections == sectionsBefore);
    for (const Track& t : store.doc().tracks) {
        for (const TrackNote& n : t.notes) {
            CHECK(noteActive(store.doc(), n));
        }
    }
}

// --- the new generate patterns through the store (generators design G3-G8) ----------------------

TEST_CASE("generate: each new pattern writes into a track in one undo step, and undo restores the track") {
    // One note already in the track (owned by C, so the generation replaces it): the step both removes and adds.
    const auto check = [](TrackRole role, const auto& generate, const char* name) {
        for (bool sevenths : {false, true}) {
            for (int take : {0, 9}) {
                CAPTURE(std::string(name));
                CAPTURE(sevenths);
                CAPTURE(take);
                DocumentStore store = threeChords();
                REQUIRE(store.addTrack(role) == 1);
                REQUIRE(store.insertNotes(1, {ns(48, 100, 480)}).size() == 1);
                const std::vector<TrackNote> before = notesOf(store);
                checkOneStep(store, [&](DocumentStore& s) { REQUIRE(generate(s, GenerateOptions{take, sevenths})); }, true);
                CHECK_FALSE(notesOf(store).empty());
                CHECK_FALSE(notesOf(store) == before);
                REQUIRE(store.undo());
                CHECK(notesOf(store) == before);
            }
        }
    };
    for (BassPattern pattern : {BassPattern::Arpeggio, BassPattern::RootFifthSeventh, BassPattern::Riff}) {
        // Every pattern accepts a take (generate takes design K8); one with a single take reduces 9 to 0.
        check(TrackRole::Bass,
              [&](DocumentStore& s, GenerateOptions options) { return s.generateBass(1, pattern, {}, options); },
              bassPatternName(pattern));
    }
    for (LeadPattern pattern : {LeadPattern::ColourTone, LeadPattern::ArpeggioDown, LeadPattern::ArpeggioUpDown,
                                LeadPattern::ArpeggioBroken, LeadPattern::PentatonicRiff}) {
        check(TrackRole::Lead,
              [&](DocumentStore& s, GenerateOptions options) { return s.generateLead(1, pattern, {}, options); },
              leadPatternName(pattern));
    }
}

TEST_CASE("generateBass: Arpeggio at the 1024-note limit is accepted, a ninth chord of 128 more notes is refused") {
    // A 64-beat chord in 4/4 is 61440 ticks, 128 subdivisions of 480: Arpeggio rides Octaves' hits, one note each.
    // 8 chords * 128 = 1024 = kMaxNotesPerTrack; a ninth chord of 64 beats asks for 1152.
    const auto build = [](int chords) {
        DocumentStore store;
        for (int i = 0; i < chords; ++i) {
            REQUIRE(store.appendChord(kC, kMaxLengthBeats) == i + 1);
        }
        REQUIRE(store.addTrack(TrackRole::Bass) == 1);
        return store;
    };
    DocumentStore atLimit = build(8);
    std::string refusal = "stale";
    CHECK(atLimit.generateBass(1, BassPattern::Arpeggio, {}, {}, &refusal));
    CHECK(refusal.empty());
    CHECK(notesOf(atLimit).size() == 8 * 128);
    CHECK(notesOf(atLimit).size() == static_cast<std::size_t>(kMaxNotesPerTrack));
    DocumentStore over = build(9);
    const DocumentStore reference = over;
    CHECK_FALSE(over.generateBass(1, BassPattern::Arpeggio, {}, {}, &refusal));
    CHECK(refusal == "At most 1024 notes per track");
    checkRefused(over, reference);
}

TEST_CASE("generateBass: Arpeggio one note over the 1024-note limit is refused, the store untouched") {
    // Eight 64-beat C chords make 8 * 128 = 1024 Arpeggio hits; a ninth chord of a quarter beat (240 ticks, one start
    // at its own start, a gap of 240 gated to 216) adds exactly one more: 1025.
    DocumentStore store;
    for (int i = 0; i < 8; ++i) {
        REQUIRE(store.appendChord(kC, kMaxLengthBeats) == i + 1);
    }
    REQUIRE(store.appendChord(kC, 0.25) == 9);
    REQUIRE(store.addTrack(TrackRole::Bass) == 1);
    const std::vector<GeneratedNote> wanted = generateBass(store.doc(), BassPattern::Arpeggio, {});
    REQUIRE(wanted.size() == static_cast<std::size_t>(kMaxNotesPerTrack) + 1);
    const DocumentStore reference = store;
    std::string refusal = "stale";
    CHECK_FALSE(store.generateBass(1, BassPattern::Arpeggio, {}, {}, &refusal));
    CHECK(refusal == "At most 1024 notes per track");
    checkRefused(store, reference);
}

TEST_CASE("generateBass: a non-contiguous scope keeps exactly the whole line's notes of chords 1 and 3") {
    // C -> G -> Am, four beats each (ids 1, 2, 3): scope {3, 1}, in that order, writes what the whole line holds
    // over chords 1 and 3 and nothing over G.
    for (BassPattern pattern : {BassPattern::Arpeggio, BassPattern::RootFifthSeventh, BassPattern::Riff}) {
        for (bool sevenths : {false, true}) {
            CAPTURE(std::string(bassPatternName(pattern)));
            CAPTURE(sevenths);
            DocumentStore store;
            REQUIRE(store.appendChord(kC, 4.0) == 1);
            REQUIRE(store.appendChord(chord(7, "maj"), 4.0) == 2);
            REQUIRE(store.appendChord(chord(9, "min"), 4.0) == 3);
            REQUIRE(store.addTrack(TrackRole::Bass) == 1);
            const GenerateOptions options{0, sevenths};
            std::vector<GeneratedNote> expected;
            for (const GeneratedNote& n : generateBass(store.doc(), pattern, {}, options)) {
                if (n.anchorEventId != 2) {
                    expected.push_back(n);
                }
            }
            REQUIRE_FALSE(expected.empty());
            REQUIRE(store.generateBass(1, pattern, {3, 1}, options));
            REQUIRE(notesOf(store).size() == expected.size());
            for (std::size_t i = 0; i < expected.size(); ++i) {
                const TrackNote& n = notesOf(store)[i];
                CHECK(GeneratedNote{n.anchorEventId, n.offsetTick, n.lengthTicks, n.pitch, n.velocity} == expected[i]);
            }
        }
    }
}

// --- fit target (fit design F8, live state) -------------------------------------------------

/// `threeChordsAndLead` with the worked check's shape: two notes of the Lead track (id 1) over chord 2, the note
/// selection cleared (`insertNotes` selects what it inserts).
DocumentStore leadOverChord2() {
    DocumentStore store = threeChordsAndLead();
    REQUIRE(store.insertNotes(1, {ns(65, kBar, 960), ns(69, kBar + 1920, 960)}).size() == 2);
    store.setNoteSelection(kNoTrackId, {});
    return store;
}

TEST_CASE("fit target: opened, set and cleared, never the history or the revision") {
    DocumentStore store = leadOverChord2();
    const std::uint64_t revision = store.revision();
    const DocumentStore reference = store;
    CHECK(store.fitTarget() == FitTarget{});  // unset: kNoTrackId and -1
    store.openFitTarget(1);
    CHECK(store.fitTarget() == FitTarget{1, 2});  // the first chord with notes
    store.setFitTarget(1, 3);
    CHECK(store.fitTarget() == FitTarget{1, 3});
    store.setFitTarget(1, 99);  // no such chord
    store.setFitTarget(1, -1);
    store.setFitTarget(9, 2);   // no such track
    CHECK(store.fitTarget() == FitTarget{1, 3});
    store.openFitTarget(9);
    store.openFitTarget(-1);
    CHECK(store.fitTarget() == FitTarget{1, 3});
    REQUIRE(store.addTrack(TrackRole::Other) == 2);  // a real edit, below
    store.openFitTarget(2);                          // a track without notes: nothing to open on, clears
    CHECK(store.fitTarget() == FitTarget{});
    store.setFitTarget(1, 2);
    store.clearFitTarget();
    CHECK(store.fitTarget() == FitTarget{});
    CHECK(store.revision() == revision + 1);  // the addTrack alone
    REQUIRE(store.undo());                    // pops the addTrack, not anything the fit target did
    CHECK(store.doc() == reference.doc());
    CHECK(store.revision() == revision + 2);
}

TEST_CASE("fit target: dropped when its chord or its track goes, kept otherwise") {
    SUBCASE("removeChord of the target clears it; removing another chord keeps it") {
        DocumentStore store = leadOverChord2();
        store.setFitTarget(1, 3);
        REQUIRE(store.removeChord(1));
        CHECK(store.fitTarget() == FitTarget{1, 3});
        REQUIRE(store.removeChord(3));
        CHECK(store.fitTarget() == FitTarget{});
    }
    SUBCASE("replaceChord, setLength and a note edit keep it") {
        DocumentStore store = leadOverChord2();
        store.setFitTarget(1, 2);
        REQUIRE(store.replaceChord(2, kG));
        CHECK(store.fitTarget() == FitTarget{1, 2});
        REQUIRE(store.setLength(2, 6.0));
        CHECK(store.fitTarget() == FitTarget{1, 2});
        REQUIRE(store.updateNotes(1, {NoteEdit{store.doc().tracks[0].notes[0].id, 67, std::nullopt, std::nullopt,
                                               std::nullopt}}));
        CHECK(store.fitTarget() == FitTarget{1, 2});
        REQUIRE(store.undo());
        CHECK(store.fitTarget() == FitTarget{1, 2});
    }
    SUBCASE("removeTrack clears it") {
        DocumentStore store = leadOverChord2();
        store.setFitTarget(1, 2);
        REQUIRE(store.removeTrack(1));
        CHECK(store.fitTarget() == FitTarget{});
    }
    SUBCASE("undo of the edit that made the target's chord clears it; redo does not bring it back") {
        DocumentStore store = leadOverChord2();
        REQUIRE(store.appendChord(kC, 4.0, 100) == 4);
        store.setFitTarget(1, 4);
        REQUIRE(store.undo());
        CHECK(store.fitTarget() == FitTarget{});
        REQUIRE(store.redo());
        CHECK(store.fitTarget() == FitTarget{});
    }
    SUBCASE("replace clears it") {
        DocumentStore store = leadOverChord2();
        store.setFitTarget(1, 2);
        const Document doc = store.doc();
        store.replace(doc, store.nextId(), store.nextSectionId(), store.nextTrackId(), store.nextNoteId());
        CHECK(store.fitTarget() == FitTarget{});
    }
}

// ---- generated record (generate takes design K6, K7) ----

namespace {

TrackNote fpNote(int id, int anchor, int offset, int pitch, int length, int velocity) {
    return TrackNote{id, pitch, anchor, offset, length, velocity};
}

Document recordDoc() {
    Document doc;
    doc.events = {ChordEvent{1, kC, 4.0, 100}, ChordEvent{2, kF, 4.0, 100}, ChordEvent{3, kG, 4.0, 100}};
    return doc;
}

Track recordTrack() {
    Track t{1, "T", TrackRole::Bass};
    t.notes = {fpNote(1, 1, 0, 36, 480, 90), fpNote(2, 2, 0, 41, 480, 90)};
    GeneratedRecord rec;
    rec.family = GenerateFamily::Bass;
    rec.pattern = static_cast<int>(BassPattern::Riff);
    rec.take = 3;
    rec.chordIds = {1, 2};
    rec.fingerprint = noteFingerprint(t.notes, rec.chordIds);
    t.generated = rec;
    return t;
}

}  // namespace

TEST_CASE("noteFingerprint: the pinned FNV-1a 64 values") {
    // Computed twice independently (Codex and a Python script); see the generate takes plan, clarification 1.
    const std::vector<int> ids = {1};
    CHECK(noteFingerprint({}, ids) == 0x4d25767f9dce13f5ULL);
    const TrackNote a = fpNote(10, 1, 0, 60, 480, 90);
    const TrackNote b = fpNote(11, 1, 0, 60, 960, 100);
    CHECK(noteFingerprint({a, b}, ids) == 0xb54cde3b71eec043ULL);
    CHECK(noteFingerprint({b, a}, ids) == 0xb54cde3b71eec043ULL);
    const TrackNote c = fpNote(12, 1, 0, 60, 960, 100);
    CHECK(noteFingerprint({a, b, c}, ids) == 0xe9dc2e12cb0e13c2ULL);
    // Canonical order (anchor, offset, pitch, length, velocity) differs from id order, input order and every other
    // permutation of the five-value key, so this pin fixes the sort order, which the state stores (clarification 1).
    const std::vector<TrackNote> mixed = {fpNote(1, 2, 0, 72, 480, 90),  fpNote(2, 1, 480, 60, 240, 100),
                                          fpNote(3, 1, 0, 64, 480, 80),  fpNote(4, 1, 0, 60, 960, 100),
                                          fpNote(5, 1, 0, 60, 480, 110), fpNote(6, 1, 0, 60, 960, 70)};
    CHECK(noteFingerprint(mixed, {1, 2}) == 0x1553c794d6fa13d6ULL);  // two independent Python scripts
}

TEST_CASE("noteFingerprint: ids and input order do not matter, every other field does") {
    const std::vector<int> ids = {1, 2};
    const std::vector<TrackNote> base = {fpNote(1, 1, 0, 60, 480, 90), fpNote(2, 2, 240, 64, 480, 80)};
    const std::uint64_t ref = noteFingerprint(base, ids);
    const std::vector<TrackNote> other = {fpNote(9, 2, 240, 64, 480, 80), fpNote(8, 1, 0, 60, 480, 90)};
    CHECK(noteFingerprint(other, ids) == ref);
    auto changed = [&](int i, int anchor, int offset, int pitch, int length, int velocity) {
        std::vector<TrackNote> n = base;
        n[static_cast<std::size_t>(i)] = fpNote(1, anchor, offset, pitch, length, velocity);
        return noteFingerprint(n, ids);
    };
    CHECK(changed(0, 1, 0, 61, 480, 90) != ref);
    CHECK(changed(0, 1, 1, 60, 480, 90) != ref);
    CHECK(changed(0, 1, 0, 60, 481, 90) != ref);
    CHECK(changed(0, 1, 0, 60, 480, 91) != ref);
    CHECK(changed(0, 2, 0, 60, 480, 90) != ref);
}

TEST_CASE("noteFingerprint: notes anchored outside the chord ids do not count") {
    const std::vector<int> ids = {1};
    std::vector<TrackNote> n = {fpNote(1, 1, 0, 60, 480, 90)};
    const std::uint64_t ref = noteFingerprint(n, ids);
    n.push_back(fpNote(2, 5, 0, 64, 480, 90));
    CHECK(noteFingerprint(n, ids) == ref);
}

TEST_CASE("generatedIsCurrent: a record is current while its chords exist and their notes are as written") {
    const Document doc = recordDoc();
    Track t = recordTrack();
    CHECK(generatedIsCurrent(doc, t));

    Track none = t;
    none.generated.reset();
    CHECK_FALSE(generatedIsCurrent(doc, none));

    Track empty = t;
    empty.generated->chordIds.clear();
    // The stored fingerprint is that of no notes (FNV-1a 64 of a zero count, clarification 1), so only the empty-scope
    // guard keeps the record from reading as current.
    empty.generated->fingerprint = 0x4d25767f9dce13f5ULL;
    REQUIRE(noteFingerprint(empty.notes, empty.generated->chordIds) == empty.generated->fingerprint);
    CHECK_FALSE(generatedIsCurrent(doc, empty));

    Document gone = doc;
    gone.events.erase(gone.events.begin() + 1);  // chord 2 deleted
    CHECK_FALSE(generatedIsCurrent(gone, t));

    Track extra = t;  // a note of chord 3 is not part of the record
    extra.notes.push_back(fpNote(3, 3, 0, 43, 480, 90));
    CHECK(generatedIsCurrent(doc, extra));

    Track edited = t;
    edited.notes[0].pitch = 37;
    CHECK_FALSE(generatedIsCurrent(doc, edited));
}

TEST_CASE("Track equality compares the generated record and the takes") {
    const Track a = recordTrack();
    CHECK(a == recordTrack());
    Track onlyTakes = a;
    onlyTakes.takes.bass[static_cast<std::size_t>(BassPattern::Riff)] = 5;
    CHECK(onlyTakes != a);
    Track onlyRecord = a;
    onlyRecord.generated->take = 4;
    CHECK(onlyRecord != a);
    Track noRecord = a;
    noRecord.generated.reset();
    CHECK(noRecord != a);
    Track lead = a;
    lead.takes.lead[static_cast<std::size_t>(LeadPattern::Motif)] = 2;
    CHECK(lead != a);
}

// --- the store writes the record and the takes (generate takes design K6, K8) ------------------

namespace {

/// The record a generate of `family` / `pattern` / `take` over `chordIds` leaves on `store`'s first track: the
/// fingerprint is computed from the notes the track holds now, so this is only the record's expected value right
/// after that generate.
GeneratedRecord expectedRecord(const DocumentStore& store, GenerateFamily family, int pattern, int take,
                               std::vector<int> chordIds) {
    GeneratedRecord r;
    r.family = family;
    r.pattern = pattern;
    r.take = take;
    r.fingerprint = noteFingerprint(notesOf(store), chordIds);
    r.chordIds = std::move(chordIds);
    return r;
}

std::size_t slot(BassPattern p) {
    return static_cast<std::size_t>(p);
}

std::size_t slot(LeadPattern p) {
    return static_cast<std::size_t>(p);
}

/// A half-rate arpeggio that strikes the whole chord at each hit.
Feel denseArpeggio(ArpRange range) {
    Feel feel;
    feel.rhythm = Rhythm::Arpeggio;
    feel.pattern = ArpPattern::Chord;
    feel.rate = ArpRate::Half;
    feel.range = range;
    return feel;
}

}  // namespace

TEST_CASE("generateBass: Follow feel fallback keeps its requested take in the store and snapshot") {
    // A 4/4 Cmaj7 bar at half rate has 3840 / 240 = 16 Chord hits, 4 notes per hit, and two events per note:
    // 33 * 16 * 4 * 2 exceeds 4096 even when the generated scope is one chord.
    DocumentStore store;
    for (int id = 1; id <= 33; ++id) {
        REQUIRE(store.appendChord(chord(0, "maj7"), 4.0) == id);
    }
    store.setFeel(denseArpeggio(ArpRange::Two));
    REQUIRE(compile(store.doc()).feelLimited);
    REQUIRE(store.addTrack(TrackRole::Bass) == 1);

    std::vector<int> heldIds;
    SUBCASE("every chord") {
        for (int id = 1; id <= 33; ++id) {
            heldIds.push_back(id);
        }
        REQUIRE(store.generateBass(1, BassPattern::FollowFeel, {}, GenerateOptions{7}));
    }
    SUBCASE("only chord 17") {
        heldIds = {17};
        REQUIRE(store.generateBass(1, BassPattern::FollowFeel, heldIds, GenerateOptions{7}));
    }
    // Roots take 0 writes one note per scoped chord, at offset 0 and pitch 36, for all 4 * 960 ticks at 100.
    // Its generator supplies fresh consecutive note ids. The record and snapshot keep 7 % 4 = 3.
    std::vector<TrackNote> held;
    for (int id : heldIds) {
        held.push_back(TrackNote{static_cast<int>(held.size()) + 1, 36, id, 0, kBar, 100});
    }
    CHECK(notesOf(store) == held);
    CHECK(trackAt(store, 0).generated ==
          expectedRecord(store, GenerateFamily::Bass, static_cast<int>(BassPattern::FollowFeel), 3, heldIds));
    CHECK(trackAt(store, 0).takes.bass[slot(BassPattern::FollowFeel)] == 3);
    const Document& doc = store.doc();
    const auto snapshot = nlohmann::json::parse(snapshotJson(doc, buildPalette(doc.browsedKey, doc.projectKey)));
    CHECK(snapshot.at("tracks").at(0).at("generated") ==
          nlohmann::json({{"family", "bass"}, {"pattern", "followFeel"}, {"take", 3}, {"takeCount", 4}}));
}

TEST_CASE("generateBass: doubled Follow feel is refused whole over the track limits") {
    DocumentStore store;
    std::size_t expectedSingleNotes = 0;
    std::string expectedRefusal;
    SUBCASE("onsets per beat") {
        // One 7/8 bar has 3360 / 120 = 28 half-rate Chord hits, with 960 / 120 = 8 in one quarter-note beat.
        // Each hit plays the bass class. Take 2 asks for 8 * 2 = 16 onsets in that beat, above the cap of 15.
        store.setMeter({7, 8});
        REQUIRE(store.appendChord(kC, 3.5) == 1);
        expectedSingleNotes = 28;
        expectedRefusal = kOnsetMessage;
    }
    SUBCASE("notes per track") {
        // 33 bars of 4/4 give 33 * (3840 / 240) = 528 hits, so 1056 doubled notes exceed 1024.
        // Eight onsets per beat and 528 * 3 * 2 = 3168 chord events stay within their respective budgets.
        for (int id = 1; id <= 33; ++id) {
            REQUIRE(store.appendChord(kC, 4.0) == id);
        }
        expectedSingleNotes = 528;
        expectedRefusal = "At most " + std::to_string(kMaxNotesPerTrack) + " notes per track";
    }
    store.setFeel(denseArpeggio(ArpRange::One));
    REQUIRE_FALSE(compile(store.doc()).feelLimited);
    REQUIRE(store.addTrack(TrackRole::Bass) == 1);
    REQUIRE(store.generateBass(1, BassPattern::Roots, {1}));
    const DocumentStore reference = store;
    std::string refusal;
    CHECK_FALSE(store.generateBass(1, BassPattern::FollowFeel, {}, GenerateOptions{2}, &refusal));
    CHECK(refusal == expectedRefusal);
    checkRefused(store, reference);

    REQUIRE(store.generateBass(1, BassPattern::FollowFeel, {}, GenerateOptions{0}, &refusal));
    CHECK(refusal.empty());
    CHECK(notesOf(store).size() == expectedSingleNotes);
}

TEST_CASE("generate records: one step writes the record and the take with the notes") {
    // Stepwise has one take, so variation 5 reduces to take 0; every chord is the scope {1, 2, 3}, ascending.
    DocumentStore store = threeChordsAndLead();
    std::string refusal = "stale";
    REQUIRE(store.generateLead(1, LeadPattern::Stepwise, {}, GenerateOptions{5}, &refusal));
    CHECK(refusal.empty());
    REQUIRE(trackAt(store, 0).generated.has_value());
    CHECK(*trackAt(store, 0).generated ==
          expectedRecord(store, GenerateFamily::Lead, static_cast<int>(LeadPattern::Stepwise), 0, {1, 2, 3}));
    CHECK(trackAt(store, 0).takes.lead[slot(LeadPattern::Stepwise)] == 0);
    CHECK(trackAt(store, 0).takes == TrackTakes{});
    CHECK(generatedIsCurrent(store.doc(), trackAt(store, 0)));

    // Riff with variation 70 is take 6 (70 mod 64); the scope is chord 2 only.
    DocumentStore bass = threeChordsAndBass();
    REQUIRE(bass.generateBass(1, BassPattern::Riff, {2}, GenerateOptions{70}, &refusal));
    CHECK(refusal.empty());
    REQUIRE(trackAt(bass, 0).generated.has_value());
    CHECK(*trackAt(bass, 0).generated ==
          expectedRecord(bass, GenerateFamily::Bass, static_cast<int>(BassPattern::Riff), 6, {2}));
    CHECK(trackAt(bass, 0).takes.bass[slot(BassPattern::Riff)] == 6);
    CHECK(generatedIsCurrent(bass.doc(), trackAt(bass, 0)));
    // A scope given out of order and with a repeat is recorded ascending and unique.
    DocumentStore lead = threeChordsAndLead();
    REQUIRE(lead.generateLead(1, LeadPattern::Motif, {3, 1, 3}, GenerateOptions{9}));
    CHECK(trackAt(lead, 0).generated->chordIds == std::vector<int>{1, 3});
    CHECK(trackAt(lead, 0).generated->take == 9);
    CHECK(trackAt(lead, 0).takes.lead[slot(LeadPattern::Motif)] == 9);
}

TEST_CASE("generate records: undo restores the previous record and keeps the current takes; redo the new record") {
    DocumentStore store = threeChordsAndBass();
    REQUIRE(store.generateBass(1, BassPattern::Roots, {}));
    const GeneratedRecord roots = *trackAt(store, 0).generated;
    checkOneStep(store,
                 [](DocumentStore& s) { REQUIRE(s.generateBass(1, BassPattern::Riff, {2}, GenerateOptions{70})); },
                 true);
    const GeneratedRecord riff = *trackAt(store, 0).generated;
    CHECK(riff.take == 6);
    CHECK(riff != roots);
    REQUIRE(store.undo());
    CHECK(trackAt(store, 0).generated == roots);
    CHECK(trackAt(store, 0).takes.bass[slot(BassPattern::Riff)] == 6);  // live: the undone take is still the last one
    CHECK(generatedIsCurrent(store.doc(), trackAt(store, 0)));
    REQUIRE(store.redo());
    CHECK(trackAt(store, 0).generated == riff);
    CHECK(trackAt(store, 0).takes.bass[slot(BassPattern::Riff)] == 6);
    // Undoing back past the first generate: no record, and still the Riff take.
    REQUIRE(store.undo());
    REQUIRE(store.undo());
    CHECK_FALSE(trackAt(store, 0).generated.has_value());
    CHECK(trackAt(store, 0).takes.bass[slot(BassPattern::Riff)] == 6);
}

TEST_CASE("generate records: a no-op records nothing; regenerating the same take is a new step") {
    // The bass no-op of "nothing owned and nothing generated" (Follow feel over a stretch where the feel never plays
    // C): false, no reason, and the track gets no record and no take.
    DocumentStore store;
    REQUIRE(store.appendChord(kC, 0.5) == 1);
    REQUIRE(store.addTrack(TrackRole::Bass) == 1);
    Feel down;
    down.rhythm = Rhythm::Arpeggio;
    down.pattern = ArpPattern::Down;
    down.rate = ArpRate::Half;
    store.setFeel(down);
    const DocumentStore reference = store;
    std::string refusal = "stale";
    CHECK_FALSE(store.generateBass(1, BassPattern::FollowFeel, {}, {}, &refusal));
    CHECK(refusal.empty());
    CHECK_FALSE(trackAt(store, 0).generated.has_value());
    checkRefused(store, reference);
    // Silence that removes owned notes does change the notes: it records, with the fingerprint of no notes.
    REQUIRE(store.insertNotes(1, {ns(36, 0, 240)}).size() == 1);
    CHECK(store.generateBass(1, BassPattern::FollowFeel, {1}, {}, &refusal));
    REQUIRE(trackAt(store, 0).generated.has_value());
    CHECK(trackAt(store, 0).generated->fingerprint == 0x4d25767f9dce13f5ULL);  // clarification 1: no notes
    CHECK(generatedIsCurrent(store.doc(), trackAt(store, 0)));

    // Regenerating the same non-empty take: fresh ids, so a new step, and the same record (same notes, same take).
    DocumentStore again = threeChordsAndLead();
    REQUIRE(again.generateLead(1, LeadPattern::Motif, {}, GenerateOptions{3}));
    const GeneratedRecord first = *trackAt(again, 0).generated;
    const std::uint64_t revision = again.revision();
    REQUIRE(again.generateLead(1, LeadPattern::Motif, {}, GenerateOptions{67}));  // 67 mod 64 = 3
    CHECK(again.revision() == revision + 1);
    CHECK(trackAt(again, 0).generated == first);
}

TEST_CASE("generate records: a take refused at the note limit changes nothing, the record and the takes included") {
    // fullDocumentAndLead: 256 chords of 64 beats; Motif writes four notes a bar, 64 a chord, so every chord asks for
    // far more than 1024 notes and is refused whole. Chord 1 alone (64 notes) fits and sets a record and Motif's take.
    DocumentStore store = fullDocumentAndLead();
    REQUIRE(store.generateLead(1, LeadPattern::Motif, {1}, GenerateOptions{3}));
    const GeneratedRecord record = *trackAt(store, 0).generated;
    REQUIRE(trackAt(store, 0).takes.lead[slot(LeadPattern::Motif)] == 3);
    REQUIRE(generateLead(store.doc(), LeadPattern::Motif, {}, GenerateOptions{5}).size() >
            static_cast<std::size_t>(kMaxNotesPerTrack));
    const DocumentStore reference = store;
    std::string refusal;
    CHECK_FALSE(store.generateLead(1, LeadPattern::Motif, {}, GenerateOptions{5}, &refusal));
    CHECK(refusal == "At most " + std::to_string(kMaxNotesPerTrack) + " notes per track");
    checkRefused(store, reference);
    CHECK(trackAt(store, 0).generated == record);
    CHECK(trackAt(store, 0).takes.lead[slot(LeadPattern::Motif)] == 3);  // not 5: a refusal records no take
}

TEST_CASE("generate records: a refusal on a track with a record changes nothing") {
    DocumentStore store = threeChordsAndBass();
    REQUIRE(store.generateBass(1, BassPattern::Riff, {}, GenerateOptions{6}));
    REQUIRE(trackAt(store, 0).generated.has_value());
    const DocumentStore reference = store;
    std::string refusal;
    CHECK_FALSE(store.generateBass(1, BassPattern::Walking, {42}, GenerateOptions{3}, &refusal));
    CHECK(refusal == "No chord with id 42");
    checkRefused(store, reference);
    CHECK(trackAt(store, 0).generated == trackAt(reference, 0).generated);
    CHECK(trackAt(store, 0).takes == trackAt(reference, 0).takes);
    CHECK(trackAt(store, 0).takes.bass[slot(BassPattern::Riff)] == 6);
}

TEST_CASE("generate records: currency through other edits") {
    // Riff take 6 first (a non-zero take that no edit below may disturb), then Root pulse over every chord (four notes
    // a chord): the record covers chords 1, 2 and 3.
    const auto generated = [] {
        DocumentStore store = threeChordsAndBass();
        REQUIRE(store.generateBass(1, BassPattern::Riff, {}, GenerateOptions{6}));
        REQUIRE(store.generateBass(1, BassPattern::RootPulse, {}));
        REQUIRE(notesOf(store).size() == 12);
        REQUIRE(generatedIsCurrent(store.doc(), trackAt(store, 0)));
        return store;
    };
    const auto current = [](const DocumentStore& s) {
        CHECK(trackAt(s, 0).takes.bass[slot(BassPattern::Riff)] == 6);  // no edit touches the takes
        return generatedIsCurrent(s.doc(), trackAt(s, 0));
    };
    const int firstNote = notesOf(generated()).front().id;
    // Edits that leave the notes as they were (notes are stored relative to their chord): still current.
    const auto staysCurrent = [&](const char* name, const auto& mutate) {
        CAPTURE(std::string(name));
        DocumentStore s = generated();
        REQUIRE(mutate(s));
        CHECK(current(s));
        REQUIRE(s.undo());
        CHECK(current(s));
    };
    staysCurrent("moveChord", [](DocumentStore& s) { return s.moveChord(1, 2); });
    staysCurrent("setLength shorter", [](DocumentStore& s) {
        const bool ok = s.setLength(1, 1.0);  // three of C's notes are now inactive, still anchored to C
        const auto inactive = std::count_if(notesOf(s).begin(), notesOf(s).end(),
                                            [&](const TrackNote& n) { return !noteActive(s.doc(), n); });
        CHECK(inactive == 3);
        return ok;
    });
    staysCurrent("replaceChord", [](DocumentStore& s) { return s.replaceChord(2, chord(2, "min")); });
    {
        DocumentStore s = generated();
        REQUIRE(s.setTrackMute(1, true));  // live: nothing to undo
        CHECK(current(s));
    }
    // Edits of the recorded notes or chords: no longer current, and current again after undo.
    const auto clears = [&](const char* name, const auto& mutate) {
        CAPTURE(std::string(name));
        DocumentStore s = generated();
        REQUIRE(mutate(s));
        CHECK_FALSE(current(s));
        REQUIRE(s.undo());
        CHECK(current(s));
    };
    clears("updateNotes pitch", [&](DocumentStore& s) {
        NoteEdit e = edit(firstNote);
        e.pitch = notesOf(s).front().pitch + 1;
        return s.updateNotes(1, {e});
    });
    clears("updateNotes velocity", [&](DocumentStore& s) {
        NoteEdit e = edit(firstNote);
        e.velocity = 64;
        return s.updateNotes(1, {e});
    });
    clears("insertNotes into chord 1", [](DocumentStore& s) { return !s.insertNotes(1, {ns(60, 100, 240)}).empty(); });
    clears("removeNotes", [&](DocumentStore& s) { return s.removeNotes(1, {firstNote}); });
    clears("removeChord of a recorded chord", [](DocumentStore& s) { return s.removeChord(2); });
    clears("transposeProgression", [](DocumentStore& s) { return s.transposeProgression(2); });
}

TEST_CASE("generate records: takes are kept by track id through moveTrack, removeTrack and their undo") {
    // Two tracks with different takes: bass id 1 at Riff take 6, lead id 2 at Motif take 11.
    const auto twoTracks = [] {
        DocumentStore store = threeChordsAndBass();
        REQUIRE(store.addTrack(TrackRole::Lead) == 2);
        REQUIRE(store.generateBass(1, BassPattern::Riff, {}, GenerateOptions{6}));
        REQUIRE(store.generateLead(2, LeadPattern::Motif, {}, GenerateOptions{11}));
        REQUIRE(trackAt(store, 0).takes != trackAt(store, 1).takes);
        return store;
    };
    const auto riffTake = [](const DocumentStore& s, int id) {
        return takesOf(s.doc(), id)->takes.bass[slot(BassPattern::Riff)];
    };
    const auto motifTake = [](const DocumentStore& s, int id) {
        return takesOf(s.doc(), id)->takes.lead[slot(LeadPattern::Motif)];
    };
    {
        // moveTrack, then a new take on track 1 (Riff 20) in the moved order: undoing both brings the old order back,
        // and each track keeps its own current takes (by id: by index the two tracks' takes would swap; without the copy,
        // track 1 would be back at 6).
        DocumentStore store = twoTracks();
        REQUIRE(store.moveTrack(2, 0));
        CHECK(trackIdsOf(store) == std::vector<int>{2, 1});
        REQUIRE(store.generateBass(1, BassPattern::Riff, {}, GenerateOptions{20}));
        REQUIRE(store.undo());
        REQUIRE(store.undo());
        CHECK(trackIdsOf(store) == std::vector<int>{1, 2});
        CHECK(riffTake(store, 1) == 20);
        CHECK(motifTake(store, 2) == 11);
        CHECK(riffTake(store, 2) == 0);
        CHECK(motifTake(store, 1) == 0);
        REQUIRE(store.redo());
        CHECK(trackIdsOf(store) == std::vector<int>{2, 1});
        CHECK(riffTake(store, 1) == 20);
        CHECK(motifTake(store, 2) == 11);
    }
    {
        // removeTrack, then a new take on track 2 (Motif 12): undoing both brings track 1 back with its record and
        // the takes it was stored with, and track 2 keeps its current take.
        DocumentStore store = twoTracks();
        const Track bass = trackAt(store, 0);
        REQUIRE(store.removeTrack(1));
        CHECK(trackIdsOf(store) == std::vector<int>{2});
        REQUIRE(store.generateLead(2, LeadPattern::Motif, {}, GenerateOptions{12}));
        REQUIRE(store.undo());
        REQUIRE(store.undo());
        CHECK(trackIdsOf(store) == std::vector<int>{1, 2});
        CHECK(trackAt(store, 0) == bass);  // the record and the stored takes (Riff 6)
        CHECK(motifTake(store, 2) == 12);
    }
}

TEST_CASE("generate records: replace installs the loaded takes and record as they are, even for reused track ids") {
    DocumentStore store = threeChordsAndBass();
    REQUIRE(store.generateBass(1, BassPattern::Riff, {}, GenerateOptions{6}));
    // A loaded document whose track 1 holds other takes and another record.
    Document doc;
    doc.events.push_back(ChordEvent{1, kC, 4.0, 100});
    Track loaded{1, "Bass", TrackRole::Bass};
    loaded.notes.push_back(TrackNote{1, 36, 1, 0, kBar, 100});
    loaded.takes.bass[slot(BassPattern::Riff)] = 40;
    loaded.takes.lead[slot(LeadPattern::PentatonicRiff)] = 2;
    GeneratedRecord record;
    record.family = GenerateFamily::Bass;
    record.pattern = static_cast<int>(BassPattern::Roots);
    record.chordIds = {1};
    record.fingerprint = noteFingerprint(loaded.notes, record.chordIds);
    loaded.generated = record;
    doc.tracks.push_back(loaded);
    store.replace(doc, 2, 0, 2, 2);
    CHECK(trackAt(store, 0).takes == loaded.takes);
    CHECK(trackAt(store, 0).generated == record);
    CHECK(generatedIsCurrent(store.doc(), trackAt(store, 0)));
}

TEST_CASE("generate records: ordinary edits keep a track's takes (one-step check)") {
    DocumentStore store = threeChordsAndBass();
    REQUIRE(store.addTrack(TrackRole::Lead) == 2);
    std::string refusal;
    REQUIRE_MESSAGE(store.generateBass(1, BassPattern::Riff, {}, GenerateOptions{6}, &refusal), refusal);
    const auto riffTake = [&]() {
        for (const Track& t : store.doc().tracks) {
            if (t.id == 1) {
                return t.takes.bass[slot(BassPattern::Riff)];
            }
        }
        return -1;
    };
    REQUIRE(riffTake() == 6);
    checkOneStep(store, [](DocumentStore& s) { CHECK(s.patchTrack(1, std::string{"Renamed"}, std::nullopt)); });
    CHECK(riffTake() == 6);
    checkOneStep(store, [](DocumentStore& s) { CHECK(s.moveTrack(1, 1)); });
    CHECK(riffTake() == 6);
    const int first = store.doc().tracks.at(1).notes.at(0).id;  // track 1 is now second
    NoteEdit e = edit(first);
    e.velocity = 33;
    checkOneStep(store, [&](DocumentStore& s) { CHECK(s.updateNotes(1, {e})); });
    CHECK(riffTake() == 6);
    checkOneStep(store, [](DocumentStore& s) { CHECK(s.setLength(2, 2.0)); });
    CHECK(riffTake() == 6);
}

// --- the recent list (generate takes design K15) ---------------------------------------------------

namespace {

/// The recent entries of the track with id `id` in `store`, newest first.
std::vector<RecentTake> recentOf(const DocumentStore& store, int id = 1) {
    for (const Track& t : store.doc().tracks) {
        if (t.id == id) {
            return std::vector<RecentTake>(t.recent.entries.begin(), t.recent.entries.begin() + t.recent.count);
        }
    }
    return {};
}

RecentTake bassTake(BassPattern p, int take) {
    return RecentTake{GenerateFamily::Bass, static_cast<int>(p), take};
}

RecentTake leadTake(LeadPattern p, int take) {
    return RecentTake{GenerateFamily::Lead, static_cast<int>(p), take};
}

}  // namespace

TEST_CASE("recent: an applied generateBass and generateLead each add their family, the take reduced") {
    DocumentStore store = threeChordsAndBass();
    CHECK(recentOf(store).empty());
    REQUIRE(store.generateBass(1, BassPattern::Riff, {}, GenerateOptions{3}));
    CHECK(trackAt(store, 0).recent.count == 1);
    CHECK(recentOf(store) == std::vector<RecentTake>{bassTake(BassPattern::Riff, 3)});
    // Walking has 12 takes: 64 reduces to 4.
    REQUIRE(store.generateBass(1, BassPattern::Walking, {}, GenerateOptions{64}));
    CHECK(recentOf(store) ==
          std::vector<RecentTake>{bassTake(BassPattern::Walking, 4), bassTake(BassPattern::Riff, 3)});

    DocumentStore lead = threeChordsAndLead();
    REQUIRE(lead.generateLead(1, LeadPattern::Motif, {}, GenerateOptions{9}));
    CHECK(recentOf(lead) == std::vector<RecentTake>{leadTake(LeadPattern::Motif, 9)});
    // A one-take pattern is take 0 whatever the variation.
    REQUIRE(lead.generateLead(1, LeadPattern::Stepwise, {}, GenerateOptions{5}));
    CHECK(recentOf(lead) ==
          std::vector<RecentTake>{leadTake(LeadPattern::Stepwise, 0), leadTake(LeadPattern::Motif, 9)});
    // The same enum value of the other family is another entry: Bass Roots and Lead Held tone are both pattern 0,
    // take 0, and both stay; Roots written again moves to the front without touching Held tone.
    static_assert(static_cast<int>(BassPattern::Roots) == static_cast<int>(LeadPattern::HeldTone));
    DocumentStore other = threeChords();
    REQUIRE(other.addTrack(TrackRole::Other) == 1);
    REQUIRE(other.generateBass(1, BassPattern::Roots, {}));
    REQUIRE(other.generateLead(1, LeadPattern::HeldTone, {}, GenerateOptions{0}));
    CHECK(recentOf(other) ==
          std::vector<RecentTake>{leadTake(LeadPattern::HeldTone, 0), bassTake(BassPattern::Roots, 0)});
    REQUIRE(other.generateBass(1, BassPattern::Roots, {1}));
    CHECK(recentOf(other) ==
          std::vector<RecentTake>{bassTake(BassPattern::Roots, 0), leadTake(LeadPattern::HeldTone, 0)});
}

TEST_CASE("recent: a refusal or a no-op adds nothing") {
    DocumentStore store = threeChordsAndBass();
    REQUIRE(store.generateBass(1, BassPattern::Riff, {}, GenerateOptions{6}));
    const std::vector<RecentTake> expected{bassTake(BassPattern::Riff, 6)};
    const DocumentStore reference = store;
    std::string refusal;
    CHECK_FALSE(store.generateBass(1, BassPattern::Walking, {}, GenerateOptions{-1}, &refusal));  // negative variation
    CHECK_FALSE(store.generateBass(9, BassPattern::Walking, {}, GenerateOptions{3}, &refusal));   // unknown track
    CHECK_FALSE(store.generateBass(1, BassPattern::Walking, {42}, GenerateOptions{3}, &refusal));  // unknown chord
    CHECK_FALSE(store.generateLead(1, LeadPattern::Motif, {}, GenerateOptions{-2}, &refusal));
    CHECK(recentOf(store) == expected);
    checkRefused(store, reference);

    // Over a track limit: refused whole.
    DocumentStore full = fullDocumentAndLead();
    REQUIRE(full.generateLead(1, LeadPattern::Motif, {1}, GenerateOptions{3}));
    const DocumentStore fullReference = full;
    CHECK_FALSE(full.generateLead(1, LeadPattern::Motif, {}, GenerateOptions{5}, &refusal));
    CHECK(refusal == "At most " + std::to_string(kMaxNotesPerTrack) + " notes per track");
    CHECK(recentOf(full) == std::vector<RecentTake>{leadTake(LeadPattern::Motif, 3)});
    checkRefused(full, fullReference);

    // A no-op (Follow feel over a stretch where the feel never plays C: nothing owned, nothing generated).
    DocumentStore quiet;
    REQUIRE(quiet.appendChord(kC, 0.5) == 1);
    REQUIRE(quiet.addTrack(TrackRole::Bass) == 1);
    Feel down;
    down.rhythm = Rhythm::Arpeggio;
    down.pattern = ArpPattern::Down;
    down.rate = ArpRate::Half;
    quiet.setFeel(down);
    const DocumentStore quietReference = quiet;
    CHECK_FALSE(quiet.generateBass(1, BassPattern::FollowFeel, {}, {}, &refusal));
    CHECK(refusal.empty());
    CHECK(recentOf(quiet).empty());
    checkRefused(quiet, quietReference);

    // An applied Generate that writes no note (Follow feel removing Roots' notes) adds its take; a no-op afterwards
    // leaves a populated list exactly as it was.
    REQUIRE(quiet.generateBass(1, BassPattern::Roots, {}));
    REQUIRE_FALSE(quiet.doc().tracks.at(0).notes.empty());
    REQUIRE(quiet.generateBass(1, BassPattern::FollowFeel, {}));
    CHECK(quiet.doc().tracks.at(0).notes.empty());
    CHECK(recentOf(quiet) ==
          std::vector<RecentTake>{bassTake(BassPattern::FollowFeel, 0), bassTake(BassPattern::Roots, 0)});
    const DocumentStore silentReference = quiet;
    CHECK_FALSE(quiet.generateBass(1, BassPattern::FollowFeel, {}, {}, &refusal));
    CHECK(refusal.empty());
    checkRefused(quiet, silentReference);
}

TEST_CASE("recent: the same pattern and take again moves to the front, a new one evicts the oldest past eight") {
    DocumentStore store = threeChordsAndBass();
    for (int take = 0; take < 3; ++take) {
        REQUIRE(store.generateBass(1, BassPattern::Riff, {}, GenerateOptions{take}));
    }
    CHECK(recentOf(store) == std::vector<RecentTake>{bassTake(BassPattern::Riff, 2), bassTake(BassPattern::Riff, 1),
                                                     bassTake(BassPattern::Riff, 0)});
    // Take 0 again over the same chords: fresh note ids make it a new step, and it moves to the front.
    const std::uint64_t revision = store.revision();
    REQUIRE(store.generateBass(1, BassPattern::Riff, {}, GenerateOptions{0}));
    CHECK(store.revision() == revision + 1);
    CHECK(recentOf(store) == std::vector<RecentTake>{bassTake(BassPattern::Riff, 0), bassTake(BassPattern::Riff, 2),
                                                     bassTake(BassPattern::Riff, 1)});
    // Fill the list to eight, then one more: the oldest (take 1) falls off.
    for (int take = 3; take < 8; ++take) {
        REQUIRE(store.generateBass(1, BassPattern::Riff, {}, GenerateOptions{take}));
    }
    REQUIRE(trackAt(store, 0).recent.count == kMaxRecentTakes);
    REQUIRE(recentOf(store).back() == bassTake(BassPattern::Riff, 1));
    REQUIRE(store.generateBass(1, BassPattern::Riff, {}, GenerateOptions{8}));
    const std::vector<RecentTake> now = recentOf(store);
    CHECK(now.size() == static_cast<std::size_t>(kMaxRecentTakes));
    CHECK(now.front() == bassTake(BassPattern::Riff, 8));
    CHECK(now.back() == bassTake(BassPattern::Riff, 2));
    CHECK(std::find(now.begin(), now.end(), bassTake(BassPattern::Riff, 1)) == now.end());
}

TEST_CASE("recent: undo and redo leave the list, so it can differ from the record") {
    DocumentStore store = threeChordsAndBass();
    REQUIRE(store.generateBass(1, BassPattern::Riff, {}, GenerateOptions{0}));
    REQUIRE(store.generateBass(1, BassPattern::Riff, {}, GenerateOptions{1}));
    const std::vector<RecentTake> list{bassTake(BassPattern::Riff, 1), bassTake(BassPattern::Riff, 0)};
    REQUIRE(recentOf(store) == list);
    REQUIRE(store.undo());
    CHECK(trackAt(store, 0).generated->take == 0);
    CHECK(trackAt(store, 0).takes.bass[slot(BassPattern::Riff)] == 1);
    CHECK(recentOf(store) == list);
    REQUIRE(store.redo());
    CHECK(trackAt(store, 0).generated->take == 1);
    CHECK(recentOf(store) == list);
    // Undone past the first generate: no record, the list as it was.
    REQUIRE(store.undo());
    REQUIRE(store.undo());
    CHECK_FALSE(trackAt(store, 0).generated.has_value());
    CHECK(recentOf(store) == list);
}

TEST_CASE("recent: the list is kept by track id through removeTrack and its undo") {
    DocumentStore store = threeChordsAndBass();
    REQUIRE(store.addTrack(TrackRole::Lead) == 2);
    REQUIRE(store.generateBass(1, BassPattern::Riff, {}, GenerateOptions{6}));         // A's list: [Riff 6]
    REQUIRE(store.generateLead(2, LeadPattern::Motif, {}, GenerateOptions{11}));        // B's list: [Motif 11]
    REQUIRE(store.generateLead(2, LeadPattern::Motif, {}, GenerateOptions{12}));        // B: [Motif 12, 11]
    const std::vector<RecentTake> a{bassTake(BassPattern::Riff, 6)};
    const std::vector<RecentTake> bBefore{leadTake(LeadPattern::Motif, 12), leadTake(LeadPattern::Motif, 11)};
    REQUIRE(recentOf(store, 1) == a);
    REQUIRE(recentOf(store, 2) == bBefore);
    REQUIRE(store.undo());  // B's 12 is undone, the list keeps it
    REQUIRE(recentOf(store, 2) == bBefore);
    REQUIRE(store.removeTrack(1));
    CHECK(trackIdsOf(store) == std::vector<int>{2});
    REQUIRE(store.undo());  // the removal is undone: A comes back with its stored list
    CHECK(trackIdsOf(store) == std::vector<int>{1, 2});
    CHECK(recentOf(store, 1) == a);
    CHECK(recentOf(store, 2) == bBefore);  // B's is as it was before the undo, by id
    // moveTrack and undo keep the lists by id as well.
    REQUIRE(store.moveTrack(2, 0));
    REQUIRE(store.generateBass(1, BassPattern::Walking, {}, GenerateOptions{1}));
    REQUIRE(store.undo());
    REQUIRE(store.undo());
    CHECK(trackIdsOf(store) == std::vector<int>{1, 2});
    CHECK(recentOf(store, 1) ==
          (std::vector<RecentTake>{bassTake(BassPattern::Walking, 1), bassTake(BassPattern::Riff, 6)}));
    CHECK(recentOf(store, 2) == bBefore);
}

// --- fill the empty chords --------------------------------------------------------------

namespace {

DocumentStore fourChordsAndBass() {
    DocumentStore store = threeChordsAndBass();
    REQUIRE(store.appendChord(kC, 4.0) == 4);
    return store;
}

}  // namespace

TEST_CASE("fill: a chord a note starts in is not empty") {
    DocumentStore store = fourChordsAndBass();
    REQUIRE(store.insertNotes(1, {ns(48, 0, 960), ns(55, 2 * kBar, 960)}).size() == 2);
    CHECK(emptyChordIds(trackAt(store, 0), chordTimeline(store.doc())) == std::vector<int>{2, 4});
}

TEST_CASE("fill: a dashed note keeps its own chord, not the chord under it") {
    DocumentStore store = threeChordsAndBass();
    REQUIRE(store.insertNotes(1, {ns(48, kBar + 2880, 960)}).size() == 1);
    REQUIRE(store.setLength(2, 2.0));
    const ChordTimeline timeline = chordTimeline(store.doc());
    const TrackNote& note = notesOf(store).front();
    REQUIRE_FALSE(noteActive(timeline, note));
    REQUIRE(noteStart(timeline, note) > timeline.boundaries[2]);
    CHECK(emptyChordIds(trackAt(store, 0), timeline) == std::vector<int>{1, 3});
}

TEST_CASE("fill: a note ringing in keeps a chord from being empty; one ending on the boundary does not") {
    DocumentStore store = threeChordsAndBass();
    REQUIRE(store.insertNotes(1, {ns(48, 0, kBar + 1)}).size() == 1);
    const ChordTimeline timeline = chordTimeline(store.doc());
    CHECK(emptyChordIds(trackAt(store, 0), timeline) == std::vector<int>{3});
    NoteEdit shorten = edit(notesOf(store).front().id);
    shorten.lengthTicks = kBar;
    REQUIRE(store.updateNotes(1, {shorten}));
    CHECK(emptyChordIds(trackAt(store, 0), timeline) == std::vector<int>{2, 3});
}

TEST_CASE("fill: a ringing note keeps every chord it reaches") {
    DocumentStore store = fourChordsAndBass();
    REQUIRE(store.insertNotes(1, {ns(48, 0, 3 * kBar)}).size() == 1);
    CHECK(emptyChordIds(trackAt(store, 0), chordTimeline(store.doc())) == std::vector<int>{4});
}

TEST_CASE("fill: mute and solo play no part") {
    DocumentStore store = threeChordsAndBass();
    REQUIRE(store.insertNotes(1, {ns(48, 0, kBar + 1)}).size() == 1);
    REQUIRE(store.addTrack(TrackRole::Lead) == 2);
    const ChordTimeline timeline = chordTimeline(store.doc());
    CHECK(emptyChordIds(trackAt(store, 0), timeline) == std::vector<int>{3});
    REQUIRE(store.setTrackMute(1, true));
    REQUIRE(store.setTrackSolo(2, true));
    CHECK(emptyChordIds(trackAt(store, 0), timeline) == std::vector<int>{3});
    REQUIRE(store.setTrackSolo(1, true));
    CHECK(emptyChordIds(trackAt(store, 0), timeline) == std::vector<int>{3});
}

TEST_CASE("fill: soundingChordIds gives the chords notes sound over") {
    DocumentStore store = threeChordsAndLead();
    const ChordTimeline timeline = chordTimeline(store.doc());
    SUBCASE("the notes of the worked check are in chord 2") {
        REQUIRE(store.insertNotes(1, {ns(60, kBar, 960), ns(64, kBar + 960, 960),
                                      ns(67, kBar + 1920, 960)}).size() == 3);
        CHECK(soundingChordIds(trackAt(store, 0), timeline) == std::vector<int>{2});
    }
    SUBCASE("across a boundary, then right up to it") {
        REQUIRE(store.insertNotes(1, {ns(60, kBar / 2, kBar)}).size() == 1);
        CHECK(soundingChordIds(trackAt(store, 0), timeline) == std::vector<int>{1, 2});
        NoteEdit shorten = edit(notesOf(store).front().id);
        shorten.lengthTicks = kBar / 2;
        REQUIRE(store.updateNotes(1, {shorten}));
        CHECK(soundingChordIds(trackAt(store, 0), timeline) == std::vector<int>{1});
    }
    SUBCASE("no notes") {
        CHECK(soundingChordIds(trackAt(store, 0), timeline).empty());
    }
}

TEST_CASE("fill: a track with no notes has every chord empty") {
    const DocumentStore store = fourChordsAndBass();
    CHECK(emptyChordIds(trackAt(store, 0), chordTimeline(store.doc())) == std::vector<int>{1, 2, 3, 4});
}

TEST_CASE("fill: an empty progression has none") {
    DocumentStore store;
    REQUIRE(store.addTrack(TrackRole::Bass) == 1);
    CHECK(emptyChordIds(trackAt(store, 0), chordTimeline(store.doc())).empty());
}

namespace {

using FillNoteKey = std::tuple<int, std::int32_t, int, std::int32_t, int>;

std::vector<FillNoteKey> noteKeysOn(const DocumentStore& store, int chordId, int firstId = 0) {
    std::vector<FillNoteKey> keys;
    for (const TrackNote& note : notesOf(store)) {
        if (note.anchorEventId == chordId && note.id >= firstId) {
            keys.emplace_back(note.anchorEventId, note.offsetTick, note.pitch, note.lengthTicks, note.velocity);
        }
    }
    std::sort(keys.begin(), keys.end());
    return keys;
}

Feel descendingFillFeel() {
    Feel feel;
    feel.rhythm = Rhythm::Arpeggio;
    feel.pattern = ArpPattern::Down;
    feel.rate = ArpRate::Half;
    return feel;
}

}  // namespace

TEST_CASE("fill: writes exactly the whole line's notes of the empty chords, every bass pattern") {
    DocumentStore before = fourChordsAndBass();
    REQUIRE(before.generateBass(1, BassPattern::Walking, {}));
    REQUIRE(before.appendChord(kF, 4.0) == 5);
    REQUIRE(before.appendChord(kG, 4.0) == 6);
    const std::vector<int> empty{5, 6};
    REQUIRE(emptyChordIds(trackAt(before, 0), chordTimeline(before.doc())) == empty);
    for (int i = 0; i < kBassPatternCount; ++i) {
        const auto pattern = static_cast<BassPattern>(i);
        CAPTURE(std::string(bassPatternName(pattern)));
        for (const int variation : {0, 5}) {
            if (variation != 0 && !hasTakes(pattern)) continue;
            CAPTURE(variation);
            DocumentStore whole = before;
            REQUIRE(whole.generateBass(1, pattern, {}, GenerateOptions{variation}));
            DocumentStore filled = before;
            REQUIRE(filled.fillBass(1, pattern, GenerateOptions{variation}));
            for (int chordId : empty) {
                CAPTURE(chordId);
                CHECK(noteKeysOn(filled, chordId, before.nextNoteId()) == noteKeysOn(whole, chordId));
            }
            for (const TrackNote& note : notesOf(filled)) {
                if (note.id >= before.nextNoteId()) {
                    CAPTURE(note.anchorEventId);
                    CHECK(std::count(empty.begin(), empty.end(), note.anchorEventId) == 1);
                }
            }
        }
    }
}

TEST_CASE("fill: writes exactly the whole line's notes of the empty chords, every lead pattern") {
    DocumentStore before = threeChordsAndLead();
    REQUIRE(before.appendChord(kC, 4.0) == 4);
    REQUIRE(before.generateLead(1, LeadPattern::Motif, {}));
    REQUIRE(before.appendChord(kF, 4.0) == 5);
    REQUIRE(before.appendChord(kG, 4.0) == 6);
    const std::vector<int> empty{5, 6};
    REQUIRE(emptyChordIds(trackAt(before, 0), chordTimeline(before.doc())) == empty);
    for (int i = 0; i < kLeadPatternCount; ++i) {
        const auto pattern = static_cast<LeadPattern>(i);
        CAPTURE(std::string(leadPatternName(pattern)));
        for (const int variation : {0, 5}) {
            if (variation != 0 && !hasTakes(pattern)) continue;
            CAPTURE(variation);
            DocumentStore whole = before;
            REQUIRE(whole.generateLead(1, pattern, {}, GenerateOptions{variation}));
            DocumentStore filled = before;
            REQUIRE(filled.fillLead(1, pattern, GenerateOptions{variation}));
            for (int chordId : empty) {
                CAPTURE(chordId);
                CHECK(noteKeysOn(filled, chordId, before.nextNoteId()) == noteKeysOn(whole, chordId));
            }
            for (const TrackNote& note : notesOf(filled)) {
                if (note.id >= before.nextNoteId()) {
                    CAPTURE(note.anchorEventId);
                    CHECK(std::count(empty.begin(), empty.end(), note.anchorEventId) == 1);
                }
            }
        }
    }
}

TEST_CASE("fill: never removes or changes a note") {
    DocumentStore store = fourChordsAndBass();
    REQUIRE(store.addTrack(TrackRole::Lead) == 2);
    REQUIRE(store.insertNotes(1, {ns(48, 0, kBar + 1), ns(50, 2 * kBar + 2880, 960)}).size() == 2);
    REQUIRE(store.insertNotes(2, {ns(67, 3 * kBar, 960)}).size() == 1);
    REQUIRE(store.setLength(3, 2.0));
    REQUIRE_FALSE(noteActive(store.doc(), notesOf(store).back()));
    const DocumentStore before = store;
    REQUIRE(store.fillBass(1, BassPattern::RootPulse));
    for (const TrackNote& note : notesOf(before)) {
        CAPTURE(note.id);
        CHECK(std::find(notesOf(store).begin(), notesOf(store).end(), note) != notesOf(store).end());
    }
    for (const TrackNote& note : notesOf(store)) {
        if (note.id >= before.nextNoteId()) CHECK(note.anchorEventId == 4);
    }
    CHECK(trackAt(store, 1) == trackAt(before, 1));
}

TEST_CASE("fill: no empty chord is refused, nothing changes") {
    DocumentStore store = threeChordsAndBass();
    REQUIRE(store.generateBass(1, BassPattern::Riff, {}, GenerateOptions{2}));
    const DocumentStore before = store;
    std::string refusal;
    CHECK_FALSE(store.fillBass(1, BassPattern::Walking, {}, &refusal));
    CHECK(refusal == "No empty chords to fill");
    checkRefused(store, before);
    CHECK(store.insertNotes(1, {ns(60, 0, 30)}) == std::vector<int>{before.nextNoteId()});
}

TEST_CASE("fill: refusals in order") {
    DocumentStore store;
    std::string refusal;
    CHECK_FALSE(store.fillBass(1, BassPattern::Roots, GenerateOptions{-1}, &refusal));
    CHECK(refusal == "variation must not be negative");
    CHECK_FALSE(store.fillBass(1, BassPattern::Roots, {}, &refusal));
    CHECK(refusal == "No track with id 1");
    REQUIRE(store.addTrack(TrackRole::Bass) == 1);
    CHECK_FALSE(store.fillBass(1, BassPattern::Roots, {}, &refusal));
    CHECK(refusal == "Add chords first");
    REQUIRE(store.appendChord(kC, 4.0) == 1);
    REQUIRE(store.generateBass(1, BassPattern::Roots, {}));
    CHECK_FALSE(store.fillBass(1, BassPattern::Roots, {}, &refusal));
    CHECK(refusal == "No empty chords to fill");
}

TEST_CASE("fill: one undo step; undo restores the notes and the record and keeps takes and recent; redo the fill") {
    DocumentStore store = threeChordsAndBass();
    REQUIRE(store.generateBass(1, BassPattern::Walking, {}));
    REQUIRE(store.appendChord(kC, 4.0) == 4);
    checkOneStep(store, [](DocumentStore& s) {
        REQUIRE(s.fillBass(1, BassPattern::Riff, GenerateOptions{5}));
    }, true);
}

TEST_CASE("fill: the record names the fill's pattern and take over the filled chords") {
    DocumentStore store = threeChordsAndLead();
    REQUIRE(store.generateLead(1, LeadPattern::HeldTone, {2}));
    REQUIRE(store.fillLead(1, LeadPattern::Motif, GenerateOptions{67}));
    CHECK(trackAt(store, 0).generated == expectedRecord(store, GenerateFamily::Lead,
                                                       static_cast<int>(LeadPattern::Motif), 3, {1, 3}));
    CHECK(generatedIsCurrent(store.doc(), trackAt(store, 0)));
    CHECK(trackAt(store, 0).takes.lead[slot(LeadPattern::Motif)] == 3);
    CHECK(trackAt(store, 0).recent.count == 2);
    CHECK(trackAt(store, 0).recent.entries.front() ==
          RecentTake{GenerateFamily::Lead, static_cast<int>(LeadPattern::Motif), 3});
}

TEST_CASE("fill: generated notes are not selected; a selection keeps its surviving ids") {
    DocumentStore store = threeChordsAndBass();
    const auto ids = store.insertNotes(1, {ns(48, 0, 960)});
    REQUIRE(ids.size() == 1);
    SUBCASE("no selection") {
        store.setNoteSelection(1, {});
    }
    SUBCASE("the existing note is selected") {
        REQUIRE(store.noteSelection() == NoteSelection{1, ids});
    }
    const NoteSelection before = store.noteSelection();
    REQUIRE(store.fillBass(1, BassPattern::Roots));
    CHECK(store.noteSelection() == before);
}

TEST_CASE("fill: a track with no notes fills every chord, as a whole Generate") {
    DocumentStore store = threeChordsAndBass();
    DocumentStore whole = store;
    REQUIRE(whole.generateBass(1, BassPattern::Walking, {}));
    REQUIRE(store.fillBass(1, BassPattern::Walking));
    CHECK(store.doc() == whole.doc());
}

TEST_CASE("fill: a fill that writes nothing is an accepted no-op that records nothing") {
    DocumentStore store;
    REQUIRE(store.appendChord(kC, 0.5) == 1);
    REQUIRE(store.addTrack(TrackRole::Bass) == 1);
    store.setFeel(descendingFillFeel());
    const DocumentStore before = store;
    std::string refusal = "stale";
    CHECK_FALSE(store.fillBass(1, BassPattern::FollowFeel, {}, &refusal));
    CHECK(refusal.empty());
    checkRefused(store, before);
}

TEST_CASE("fill: a fill past a track limit is refused with the limit's words") {
    DocumentStore store;
    for (int i = 0; i < kMaxNotesPerTrack / 64; ++i) {
        REQUIRE(store.appendChord(kC, kMaxLengthBeats) == i + 1);
    }
    REQUIRE(store.appendChord(kF, 4.0) != kNoEventId);
    REQUIRE(store.addTrack(TrackRole::Bass) == 1);
    std::vector<NoteSpec> specs;
    for (int i = 0; i < kMaxNotesPerTrack - 1; ++i) {
        specs.push_back(ns(48, std::int64_t{i} * kFeelTicksPerBeat, kMinTrackNoteTicks));
    }
    REQUIRE(store.insertNotes(1, specs).size() == specs.size());
    const DocumentStore before = store;
    std::string refusal;
    CHECK_FALSE(store.fillBass(1, BassPattern::RootPulse, {}, &refusal));
    CHECK(refusal == "At most " + std::to_string(kMaxNotesPerTrack) + " notes per track");
    checkRefused(store, before);
}

TEST_CASE("fill: the empty chords are read when the fill is applied") {
    DocumentStore store;
    REQUIRE(store.appendChord(kC, 4.0) == 1);
    REQUIRE(store.appendChord(kF, 4.0) == 2);
    REQUIRE(store.addTrack(TrackRole::Bass) == 1);
    const auto ids = store.insertNotes(1, {ns(48, kBar, 960)});
    REQUIRE(ids.size() == 1);
    const ChordTimeline timeline = chordTimeline(store.doc());
    REQUIRE(emptyChordIds(trackAt(store, 0), timeline) == std::vector<int>{1});
    NoteEdit move = edit(ids.front());
    move.startTick = 0;
    REQUIRE(store.updateNotes(1, {move}));
    const TrackNote moved = notesOf(store).front();
    REQUIRE(store.fillBass(1, BassPattern::Roots));
    REQUIRE(notesOf(store).size() == 2);
    CHECK(notesOf(store)[0] == moved);
    CHECK(notesOf(store)[1].anchorEventId == 2);
}

TEST_CASE("fill: a partly silent Follow feel fill over chords that are not next to each other") {
    DocumentStore store;
    REQUIRE(store.appendChord(kC, 4.0) == 1);
    REQUIRE(store.appendChord(kC, 0.5) == 2);
    REQUIRE(store.appendChord(kC, 4.0) == 3);
    REQUIRE(store.appendChord(kC, 4.0) == 4);
    REQUIRE(store.appendChord(kC, 4.0) == 5);
    REQUIRE(store.addTrack(TrackRole::Bass) == 1);
    const ChordTimeline timeline = chordTimeline(store.doc());
    const auto& at = timeline.boundaries;
    REQUIRE(store.insertNotes(1, {ns(48, at[0], 30), ns(48, at[2], 30), ns(48, at[4], 30)}).size() == 3);
    store.setFeel(descendingFillFeel());
    REQUIRE(emptyChordIds(trackAt(store, 0), timeline) == std::vector<int>{2, 4});
    const int firstId = store.nextNoteId();
    checkOneStep(store, [](DocumentStore& s) { REQUIRE(s.fillBass(1, BassPattern::FollowFeel)); }, true);
    CHECK(emptyChordIds(trackAt(store, 0), timeline) == std::vector<int>{2});
    REQUIRE(trackAt(store, 0).generated.has_value());
    CHECK(trackAt(store, 0).generated->chordIds == std::vector<int>{2, 4});
    CHECK(store.nextNoteId() > firstId);
    for (const TrackNote& note : notesOf(store)) {
        CHECK((note.anchorEventId == 2 || note.anchorEventId == 4) == (note.id >= firstId));
        if (note.id >= firstId) CHECK(note.anchorEventId == 4);
    }
}

TEST_CASE("fill: after an undo the record and the stored take differ") {
    DocumentStore store = fourChordsAndBass();
    REQUIRE(store.generateBass(1, BassPattern::Riff, {}, GenerateOptions{2}));
    REQUIRE(store.generateBass(1, BassPattern::Riff, {}, GenerateOptions{3}));
    REQUIRE(store.undo());
    REQUIRE(store.appendChord(kF, 4.0) == 5);
    const Track& track = trackAt(store, 0);
    REQUIRE(generatedIsCurrent(store.doc(), track));
    REQUIRE(track.generated->take == 2);
    REQUIRE(track.takes.bass[slot(BassPattern::Riff)] == 3);
    for (const int take : {track.generated->take, track.takes.bass[slot(BassPattern::Riff)]}) {
        CAPTURE(take);
        DocumentStore whole = store;
        REQUIRE(whole.generateBass(1, BassPattern::Riff, {}, GenerateOptions{take}));
        DocumentStore filled = store;
        REQUIRE(filled.fillBass(1, BassPattern::Riff, GenerateOptions{take}));
        REQUIRE(trackAt(filled, 0).generated.has_value());
        CHECK(trackAt(filled, 0).generated->take == take);
        CHECK(noteKeysOn(filled, 5, store.nextNoteId()) == noteKeysOn(whole, 5));
    }
}

namespace {

const Chord kDsus4 = chord(2, "sus4");
using AnchoredPitches = std::vector<std::pair<int, int>>;

DocumentStore keepNoteStore(Document doc, TrackRole role = TrackRole::Bass) {
    const auto nextId = static_cast<int>(doc.events.size()) + 1;
    DocumentStore store;
    store.replace(std::move(doc), nextId);
    REQUIRE(store.addTrack(role) == 1);
    return store;
}

DocumentStore keepNoteAxis(TrackRole role = TrackRole::Bass) {
    auto store = keepNoteStore(keep_note_cases::progression(keep_note_cases::axis()), role);
    REQUIRE(store.addSection(0) == 1);
    return store;
}

DocumentStore extendedKeepNoteAxis(TrackRole role = TrackRole::Bass) {
    auto store = keepNoteAxis(role);
    REQUIRE(store.generateBass(1, BassPattern::KeepANote, {}));
    REQUIRE(store.appendChord(kDsus4, 4.0) == 5);
    REQUIRE(store.appendChord(kDsus4, 4.0) == 6);
    return store;
}

DocumentStore staleKeepNoteAxis() {
    auto store = extendedKeepNoteAxis();
    REQUIRE(generatedIsCurrent(store.doc(), trackAt(store, 0)));
    auto quieter = edit(notesOf(store).front().id);
    quieter.velocity = 90;
    REQUIRE(store.updateNotes(1, {quieter}));
    REQUIRE_FALSE(generatedIsCurrent(store.doc(), trackAt(store, 0)));
    return store;
}

AnchoredPitches anchoredPitches(const DocumentStore& store, int firstId = 0) {
    AnchoredPitches result;
    for (const auto& note : notesOf(store)) {
        if (note.id >= firstId) result.emplace_back(note.anchorEventId, note.pitch);
    }
    return result;
}

int undoDepth(DocumentStore store) {
    int depth = 0;
    while (store.undo()) ++depth;
    return depth;
}

void checkKeepNoteUnchanged(const DocumentStore& store, const DocumentStore& before) {
    checkRefused(store, before);
    CHECK(takesOf(store.doc(), 1) == takesOf(before.doc(), 1));
    CHECK(undoDepth(store) == undoDepth(before));
}

bool fillWrites(const DocumentStore& store) {
    return keepNoteFillWrites(store.doc(), trackAt(store, 0), chordTimeline(store.doc()));
}

}  // namespace

TEST_CASE("keep a note: nothing to play refuses before anything is deleted") {
    auto before = keepNoteAxis(TrackRole::Other);
    REQUIRE(before.generateBass(1, BassPattern::KeepANote, {}, {1}));
    REQUIRE(before.insertNotes(1, {ns(43, kBar, 960)}).size() == 1);
    for (int take : {0, 1}) {
        for (bool bass : {true, false}) {
            CAPTURE(take);
            CAPTURE(bass);
            DocumentStore store = before;
            std::string refusal;
            const bool changed = bass
                ? store.generateBass(1, BassPattern::KeepANote, {2}, {take}, &refusal)
                : store.generateLead(1, LeadPattern::KeepANote, {2}, {take}, &refusal);
            CHECK_FALSE(changed);
            CHECK(refusal == "Keep a note has nothing to play here.");
            checkKeepNoteUnchanged(store, before);
        }
    }
}

TEST_CASE("keep a note: a mixed replace clears the resting chord") {
    auto store = keepNoteAxis();
    REQUIRE(store.insertNotes(1, {ns(48, 0, kBar + 30), ns(50, kBar, 30), ns(51, 2 * kBar, 30),
                                  ns(53, 3 * kBar, 30)}).size() == 4);
    const TrackNote ringsIn = notesOf(store).front();
    REQUIRE(store.generateBass(1, BassPattern::KeepANote, {2, 3, 4}));
    CHECK(anchoredPitches(store) == AnchoredPitches{{1, 48}, {3, 36}, {4, 36}});
    CHECK(notesOf(store).front() == ringsIn);
}

TEST_CASE("keep a note: fill carries the written note on") {
    auto store = extendedKeepNoteAxis();
    auto chords = keep_note_cases::axis();
    chords.insert(chords.end(), 2, kDsus4);
    REQUIRE(keptNote(chords, store.doc().projectKey) == 7);
    REQUIRE(store.fillBass(1, BassPattern::KeepANote));
    CHECK(anchoredPitches(store) == AnchoredPitches{{1, 36}, {3, 36}, {4, 36}, {5, 36}, {6, 36}});
}

TEST_CASE("keep a note: replace chooses afresh") {
    auto store = extendedKeepNoteAxis();
    REQUIRE(store.generateBass(1, BassPattern::KeepANote, {}));
    CHECK(anchoredPitches(store) == AnchoredPitches{{1, 31}, {2, 31}, {3, 31}, {4, 31}, {5, 31}, {6, 31}});
}

TEST_CASE("keep a note: fill in the other family uses its register") {
    auto store = extendedKeepNoteAxis(TrackRole::Other);
    const int firstId = store.nextNoteId();
    REQUIRE(store.fillLead(1, LeadPattern::KeepANote));
    CHECK(anchoredPitches(store, firstId) == AnchoredPitches{{5, 84}, {6, 84}});
    REQUIRE(trackAt(store, 0).generated.has_value());
    CHECK(trackAt(store, 0).generated->family == GenerateFamily::Lead);

    REQUIRE(store.appendChord(kDsus4, 4.0) == 7);
    REQUIRE(generatedIsCurrent(store.doc(), trackAt(store, 0)));
    REQUIRE(store.fillBass(1, BassPattern::KeepANote));
    CHECK(anchoredPitches(store) == AnchoredPitches{{1, 36}, {3, 36}, {4, 36}, {5, 84}, {6, 84}, {7, 36}});
    CHECK(noteKeysOn(store, 2).empty());
    CHECK(trackAt(store, 0).generated == expectedRecord(store, GenerateFamily::Bass, static_cast<int>(BassPattern::KeepANote),
                                                        0, {1, 2, 3, 4, 5, 6, 7}));
}

TEST_CASE("keep a note: a changed role keeps the note") {
    auto store = extendedKeepNoteAxis();
    REQUIRE(store.patchTrack(1, std::nullopt, TrackRole::Lead));
    REQUIRE(generatedIsCurrent(store.doc(), trackAt(store, 0)));
    REQUIRE(trackAt(store, 0).generated->family == GenerateFamily::Bass);
    const int firstId = store.nextNoteId();
    REQUIRE(store.fillLead(1, LeadPattern::KeepANote));
    CHECK(anchoredPitches(store, firstId) == AnchoredPitches{{5, 84}, {6, 84}});
    CHECK(noteKeysOn(store, 2).empty());
}

TEST_CASE("keep a note: fill after a hand edit chooses afresh") {
    auto store = staleKeepNoteAxis();
    CHECK(anchoredPitches(store) == AnchoredPitches{{1, 36}, {3, 36}, {4, 36}});
    const int firstId = store.nextNoteId();
    REQUIRE(store.fillBass(1, BassPattern::KeepANote));
    CHECK(anchoredPitches(store, firstId) == AnchoredPitches{{2, 31}, {5, 31}, {6, 31}});
}

TEST_CASE("keep a note: two notes in one section fall back to the choice") {
    auto store = keepNoteStore(keep_note_cases::progression({kC, chord(2, "min"), kC, chord(4, "min")}));
    REQUIRE(store.addSection(0) == 1);
    REQUIRE(store.addSection(2) == 2);
    REQUIRE(store.generateBass(1, BassPattern::KeepANote, {}));
    REQUIRE(anchoredPitches(store) == AnchoredPitches{{1, 36}, {2, 36}, {3, 28}, {4, 28}});
    REQUIRE(store.appendChord(kC, 4.0) == 5);
    store.removeSection(2);
    REQUIRE(store.doc().sections.size() == 1);
    REQUIRE(generatedIsCurrent(store.doc(), trackAt(store, 0)));
    const int firstId = store.nextNoteId();
    REQUIRE(store.fillBass(1, BassPattern::KeepANote));
    CHECK(anchoredPitches(store, firstId) == AnchoredPitches{{5, 31}});
}

TEST_CASE("keep a note: only active, recorded notes are read") {
    auto chords = keep_note_cases::axis();
    chords.insert(chords.end(), 2, kDsus4);
    auto doc = keep_note_cases::progression(chords);
    doc.sections = {{1, "Section", 0, 0}};
    const std::vector<TrackNote> notes{{1, 36, 1, 0, kBar, 100}, {2, 28, 2, kBar + 30, 30, 100},
                                       {3, 36, 3, 0, kBar, 100}, {4, 36, 4, 0, kBar, 100},
                                       {5, 33, 5, 0, kBar, 100}};
    const std::vector<int> chordIds{1, 2, 3, 4};
    doc.tracks.push_back({1, "Bass", TrackRole::Bass, false, false, notes,
                          GeneratedRecord{GenerateFamily::Bass, static_cast<int>(BassPattern::KeepANote), 0, chordIds,
                                          noteFingerprint(notes, chordIds)}});
    sortTrackNotes(doc.tracks.front().notes, chordTimeline(doc));
    DocumentStore store;
    store.replace(std::move(doc), 7);
    const auto timeline = chordTimeline(store.doc());
    REQUIRE(generatedIsCurrent(store.doc(), trackAt(store, 0)));
    REQUIRE_FALSE(noteActive(timeline, notes[1]));
    REQUIRE(noteActive(timeline, notes[4]));
    REQUIRE(emptyChordIds(trackAt(store, 0), timeline) == std::vector<int>{6});
    const int firstId = store.nextNoteId();
    REQUIRE(store.fillBass(1, BassPattern::KeepANote));
    CHECK(anchoredPitches(store, firstId) == AnchoredPitches{{6, 36}});
}

TEST_CASE("keep a note: a stale record gives no ids to the union") {
    auto store = staleKeepNoteAxis();
    REQUIRE(store.fillBass(1, BassPattern::KeepANote));
    REQUIRE(trackAt(store, 0).generated.has_value());
    CHECK(trackAt(store, 0).generated->chordIds == std::vector<int>{2, 5, 6});
}

TEST_CASE("keep a note: the record is the union after a fill") {
    auto store = extendedKeepNoteAxis();
    const auto& previous = trackAt(store, 0).generated;
    REQUIRE(previous.has_value());
    CHECK(previous->chordIds == std::vector<int>{1, 2, 3, 4});
    CHECK(emptyChordIds(trackAt(store, 0), chordTimeline(store.doc())) == std::vector<int>{2, 5, 6});
    REQUIRE(store.fillBass(1, BassPattern::KeepANote));
    CHECK(noteKeysOn(store, 2).empty());
    CHECK(trackAt(store, 0).generated == expectedRecord(store, GenerateFamily::Bass, static_cast<int>(BassPattern::KeepANote),
                                                        0, {1, 2, 3, 4, 5, 6}));
    REQUIRE(generatedIsCurrent(store.doc(), trackAt(store, 0)));

    REQUIRE(store.appendChord(kDsus4, 4.0) == 7);
    const int firstId = store.nextNoteId();
    REQUIRE(store.fillBass(1, BassPattern::KeepANote, {1}));
    CHECK(anchoredPitches(store, firstId) == AnchoredPitches{{7, 36}, {7, 36}, {7, 36}, {7, 36}});
    CHECK(trackAt(store, 0).generated == expectedRecord(store, GenerateFamily::Bass, static_cast<int>(BassPattern::KeepANote),
                                                        1, {1, 2, 3, 4, 5, 6, 7}));
    CHECK(generatedIsCurrent(store.doc(), trackAt(store, 0)));
}

TEST_CASE("keep a note: fill over another pattern's record is not a union") {
    auto store = keepNoteAxis();
    REQUIRE(store.generateBass(1, BassPattern::Roots, {1, 3, 4}));
    REQUIRE(store.appendChord(kDsus4, 4.0) == 5);
    REQUIRE(generatedIsCurrent(store.doc(), trackAt(store, 0)));
    REQUIRE(store.fillBass(1, BassPattern::KeepANote));
    CHECK(trackAt(store, 0).generated == expectedRecord(store, GenerateFamily::Bass, static_cast<int>(BassPattern::KeepANote),
                                                        0, {2, 5}));
}

TEST_CASE("keep a note: a fill that writes nothing is accepted and records nothing") {
    auto store = keepNoteAxis();
    REQUIRE(store.generateBass(1, BassPattern::KeepANote, {}));
    REQUIRE(emptyChordIds(trackAt(store, 0), chordTimeline(store.doc())) == std::vector<int>{2});
    const DocumentStore before = store;
    std::string refusal = "stale";
    CHECK_FALSE(store.fillBass(1, BassPattern::KeepANote, {1}, &refusal));
    CHECK(refusal.empty());
    checkKeepNoteUnchanged(store, before);
}

TEST_CASE("keep a note: the fill report carries C until a hand edit lets G sound") {
    for (bool bass : {true, false}) {
        CAPTURE(bass);
        auto store = keepNoteStore(keep_note_cases::progression({kC}), bass ? TrackRole::Bass : TrackRole::Lead);
        const bool generated = bass ? store.generateBass(1, BassPattern::KeepANote, {})
                                    : store.generateLead(1, LeadPattern::KeepANote, {});
        REQUIRE(generated);
        REQUIRE(anchoredPitches(store) == AnchoredPitches{{1, bass ? 36 : 84}});
        REQUIRE(store.appendChord(chord(7, "maj"), 4.0) == 2);
        REQUIRE(generatedIsCurrent(store.doc(), trackAt(store, 0)));
        const auto report = [&] {
            const auto& doc = store.doc();
            const auto snapshot = nlohmann::json::parse(snapshotJson(doc, buildPalette(doc.browsedKey, doc.projectKey)));
            return snapshot.at("tracks").at(0).at("fill").at("keepANote").get<bool>();
        };
        std::string refusal;
        const auto fill = [&] {
            return bass ? store.fillBass(1, BassPattern::KeepANote, {}, &refusal)
                        : store.fillLead(1, LeadPattern::KeepANote, {}, &refusal);
        };
        const DocumentStore before = store;
        CHECK_FALSE(report());
        CHECK_FALSE(fill());
        CHECK(refusal.empty());
        checkKeepNoteUnchanged(store, before);

        auto quieter = edit(notesOf(store).front().id);
        quieter.velocity = 90;
        REQUIRE(store.updateNotes(1, {quieter}));
        REQUIRE_FALSE(generatedIsCurrent(store.doc(), trackAt(store, 0)));
        CHECK(report());
        REQUIRE(fill());
        CHECK(anchoredPitches(store) == AnchoredPitches{{1, bass ? 36 : 84}, {2, bass ? 31 : 79}});
    }
}

TEST_CASE("keep a note: the report agrees with the fill") {
    std::vector<DocumentStore> cases;
    for (int occupied = 0; occupied < 15; ++occupied) {
        for (bool mute : {false, true}) {
            auto store = keepNoteAxis();
            std::vector<NoteSpec> notes;
            for (int i = 0; i < 4; ++i) {
                if ((occupied & (1 << i)) != 0) notes.push_back(ns(60, i * kBar, 30));
            }
            if (!notes.empty()) REQUIRE(store.insertNotes(1, notes).size() == notes.size());
            if (mute) REQUIRE(store.setTrackMute(1, true));
            cases.push_back(std::move(store));
        }
    }
    cases.push_back(extendedKeepNoteAxis());
    cases.push_back(staleKeepNoteAxis());
    auto sections = keepNoteAxis();
    for (const auto& chord : keep_note_cases::filterHouse()) REQUIRE(sections.appendChord(chord, 4.0) != kNoEventId);
    REQUIRE(sections.addSection(4) == 2);
    cases.push_back(std::move(sections));
    auto ring = keepNoteAxis();
    REQUIRE(ring.insertNotes(1, {ns(60, kBar, kBar + 30)}).size() == 1);
    cases.push_back(std::move(ring));

    REQUIRE(cases.size() >= 20);
    int writes = 0;
    for (std::size_t i = 0; i < cases.size(); ++i) {
        CAPTURE(i);
        const bool report = fillWrites(cases[i]);
        writes += report;
        for (int take : {0, 1}) {
            CAPTURE(take);
            auto bass = cases[i];
            auto lead = cases[i];
            CHECK(bass.fillBass(1, BassPattern::KeepANote, {take}) == report);
            CHECK((bass.doc() != cases[i].doc()) == report);
            CHECK(lead.fillLead(1, LeadPattern::KeepANote, {take}) == report);
            CHECK((lead.doc() != cases[i].doc()) == report);
        }
    }
    CHECK(writes > 0);
    CHECK(static_cast<std::size_t>(writes) < cases.size());
}

TEST_CASE("keep a note: a fill at the note limit") {
    DocumentStore before;
    for (int i = 0; i < kMaxNotesPerTrack / 64; ++i) {
        REQUIRE(before.appendChord(kC, kMaxLengthBeats) == i + 1);
    }
    REQUIRE(before.appendChord(kF, 4.0) != kNoEventId);
    REQUIRE(before.addTrack(TrackRole::Bass) == 1);
    std::vector<NoteSpec> notes;
    for (int i = 0; i < kMaxNotesPerTrack - 1; ++i) {
        notes.push_back(ns(48, std::int64_t{i} * kFeelTicksPerBeat, kMinTrackNoteTicks));
    }
    REQUIRE(before.insertNotes(1, notes).size() == notes.size());
    CHECK(fillWrites(before));
    auto held = before;
    REQUIRE(held.fillBass(1, BassPattern::KeepANote, {0}));
    CHECK(notesOf(held).size() == kMaxNotesPerTrack);
    auto pulses = before;
    std::string refusal;
    CHECK_FALSE(pulses.fillBass(1, BassPattern::KeepANote, {1}, &refusal));
    CHECK(refusal == "At most 1024 notes per track");
    checkKeepNoteUnchanged(pulses, before);
    CHECK(fillWrites(pulses));
}

TEST_CASE("keep a note: a swap keeps the notes, fill closes the gap") {
    auto store = keepNoteAxis();
    REQUIRE(store.generateBass(1, BassPattern::KeepANote, {}));
    const auto notes = notesOf(store);
    REQUIRE(store.replaceChord(2, chord(7, "sus4")));
    CHECK(notesOf(store) == notes);
    const int firstId = store.nextNoteId();
    REQUIRE(store.fillBass(1, BassPattern::KeepANote));
    CHECK(anchoredPitches(store, firstId) == AnchoredPitches{{2, 36}});
    CHECK(anchoredPitches(store) == AnchoredPitches{{1, 36}, {2, 36}, {3, 36}, {4, 36}});
}
