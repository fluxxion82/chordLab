#include "doctest.h"

#include "chordlab/chord.h"
#include "chordlab/compiler.h"
#include "chordlab/document.h"
#include "chordlab/feel.h"
#include "chordlab/limits.h"
#include "chordlab/meter.h"
#include "chordlab/pitch.h"
#include "chordlab/relatedness.h"
#include "chordlab/scale.h"
#include "chordlab/tracks.h"
#include "chordlab/voicing.h"
#include "untouched_store.h"

#include <climits>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <optional>
#include <random>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

using namespace chordlab;

namespace {

constexpr double kNaN = std::numeric_limits<double>::quiet_NaN();
constexpr double kInf = std::numeric_limits<double>::infinity();

Key key(char letter, int alter, Mode mode) {
    return Key{Tonic{letter, alter}, mode};
}

Chord chord(PitchClass root, std::string_view typeId) {
    return Chord{root, &chordType(typeId)};
}

const Chord kC = chord(0, "maj");
const Chord kF = chord(5, "maj");
const Chord kG = chord(7, "7");

/// Ids of the store's events in playback order.
std::vector<int> idsOf(const DocumentStore& store) {
    std::vector<int> ids;
    for (const ChordEvent& e : store.doc().events) {
        ids.push_back(e.id);
    }
    return ids;
}

/// Start beat of every event in order, followed by the end beat.
std::vector<double> startsOf(const DocumentStore& store) {
    std::vector<double> starts;
    const int n = static_cast<int>(store.doc().events.size());
    for (int i = 0; i <= n; ++i) {
        starts.push_back(store.doc().startBeatOf(i));
    }
    return starts;
}

/// A store holding C (id 1), F (id 2), G7 (id 3), four beats each at velocity 100.
DocumentStore threeChords() {
    DocumentStore store;
    store.appendChord(kC, 4.0, 100);
    store.appendChord(kF, 4.0, 100);
    store.appendChord(kG, 4.0, 100);
    return store;
}

/// The undoable part of a document: the progression, its sections, the project key, the voice-leading
/// mode and the progression octave.
bool sameUndoableState(const Document& a, const Document& b) {
    return a.events == b.events && a.sections == b.sections && a.projectKey == b.projectKey &&
           a.voiceLeading == b.voiceLeading && a.progressionOctave == b.progressionOctave;
}

/// The live (session) part of a document: browsed key, the two transport toggles, the relation mode and
/// the key-transpose switch and hint flag and the new-chord length.
bool sameLiveState(const Document& a, const Document& b) {
    return a.browsedKey == b.browsedKey && a.progressionLoop == b.progressionLoop && a.followHost == b.followHost &&
           a.relationMode == b.relationMode && a.transposeWithKey == b.transposeWithKey &&
           a.keyHintSeen == b.keyHintSeen && a.midiThru == b.midiThru && a.newChordBeats == b.newChordBeats;
}

/// Runs `mutate`, checks it changed the document, then checks that undo restores the document from before
/// and redo restores the document from after. Leaves the store in the "after" state.
template <typename Mutate>
void checkRoundTrip(DocumentStore& store, Mutate mutate) {
    const Document before = store.doc();
    mutate(store);
    const Document after = store.doc();
    REQUIRE_FALSE(after == before);
    REQUIRE(store.undo());
    CHECK(store.doc() == before);
    REQUIRE(store.redo());
    CHECK(store.doc() == after);
}

/// An `insertChords` entry: `c` with an optional length and the store's defaults otherwise.
ChordSpec spec(const Chord& c, std::optional<double> lengthBeats = std::nullopt) {
    ChordSpec s{c};
    s.lengthBeats = lengthBeats;
    return s;
}

/// Length of every event in order.
std::vector<double> lengthsOf(const DocumentStore& store) {
    std::vector<double> lengths;
    for (const ChordEvent& e : store.doc().events) {
        lengths.push_back(e.lengthBeats);
    }
    return lengths;
}

/// Whether `store`'s most recent history entry is `reference`'s: each undoes once (on copies) to the same
/// document. A refused call that wrongly pushed a snapshot would undo to the current document instead.
bool sameHistoryTop(const DocumentStore& store, const DocumentStore& reference) {
    DocumentStore a = store;
    DocumentStore b = reference;
    const bool undoneA = a.undo();
    const bool undoneB = b.undo();
    return undoneA == undoneB && a.doc() == b.doc();
}

}  // namespace

// --- Document ------------------------------------------------------------------------

TEST_CASE("Document: defaults to C Ionian, empty, looping and following the host") {
    const Document doc;
    CHECK(doc.projectKey == key('C', 0, Mode::Ionian));
    CHECK(doc.browsedKey == key('C', 0, Mode::Ionian));
    CHECK(doc.events.empty());
    CHECK(doc.progressionLoop == true);
    CHECK(doc.followHost == true);
    CHECK(doc.voiceLeading == VoiceLeading::Off);
    CHECK(doc.progressionOctave == 0);
    CHECK(doc.sections.empty());
    CHECK(doc.relationMode == RelationMode::Blend);
    CHECK(doc.transposeWithKey == false);
    CHECK(doc.keyHintSeen == false);
    CHECK(doc.midiThru == true);
    CHECK_FALSE(doc.newChordBeats.has_value());
    CHECK(doc.tracks.empty());
    CHECK(doc.chordsMuted == false);
    CHECK(doc.chordsSolo == false);
}

TEST_CASE("Document: empty document has endBeat 0 and startBeatOf(0) 0") {
    const Document doc;
    CHECK(doc.endBeat() == 0.0);
    CHECK(doc.startBeatOf(0) == 0.0);
}

TEST_CASE("Document: startBeatOf is the sum of the lengths before the index; index == size is the end") {
    Document doc;
    doc.events.push_back(ChordEvent{1, kC, 4.0, 100});
    doc.events.push_back(ChordEvent{2, kF, 1.5, 100});
    doc.events.push_back(ChordEvent{3, kG, 0.25, 100});
    CHECK(doc.startBeatOf(0) == 0.0);
    CHECK(doc.startBeatOf(1) == 4.0);
    CHECK(doc.startBeatOf(2) == 5.5);
    CHECK(doc.startBeatOf(3) == 5.75);
    CHECK(doc.endBeat() == 5.75);
}

TEST_CASE("Document::newChordLength: one bar of the meter") {
    Document doc;
    CHECK(doc.newChordLength() == 4.0);
    doc.meter = Meter{7, 8};
    CHECK(doc.newChordLength() == 3.5);
    doc.meter = Meter{6, 8};
    CHECK(doc.newChordLength() == 3.0);
    doc.meter = Meter{12, 8};
    CHECK(doc.newChordLength() == 6.0);
}

TEST_CASE("ChordEvent / Document: equality compares every field") {
    const ChordEvent a{1, kC, 4.0, 100};
    CHECK(a == ChordEvent{1, kC, 4.0, 100});
    CHECK(a != ChordEvent{2, kC, 4.0, 100});
    CHECK(a != ChordEvent{1, kF, 4.0, 100});
    CHECK(a != ChordEvent{1, kC, 2.0, 100});
    CHECK(a != ChordEvent{1, kC, 4.0, 99});
    CHECK(a.inversion == 0);  // the defaults: root position in the default register
    CHECK(a.octave == 0);
    CHECK(a.manualVoicing == false);
    CHECK(a == ChordEvent{1, kC, 4.0, 100, 0, 0, false});
    CHECK(a != ChordEvent{1, kC, 4.0, 100, 1, 0, false});
    CHECK(a != ChordEvent{1, kC, 4.0, 100, 0, -1, false});
    CHECK(a != ChordEvent{1, kC, 4.0, 100, 0, 0, true});

    Document x;
    Document y;
    CHECK(x == y);
    y.projectKey = key('D', 0, Mode::Dorian);
    CHECK(x != y);
    y = x;
    y.browsedKey = key('E', -1, Mode::Lydian);
    CHECK(x != y);
    y = x;
    y.events.push_back(a);
    CHECK(x != y);
    y = x;
    y.progressionLoop = false;
    CHECK(x != y);
    y = x;
    y.followHost = false;
    CHECK(x != y);
    y = x;
    y.midiThru = false;
    CHECK(x != y);
    y = x;
    y.voiceLeading = VoiceLeading::Smooth;
    CHECK(x != y);
    y = x;
    y.progressionOctave = -1;
    CHECK(x != y);
    y = x;
    y.sections.push_back(Section{1, "A", 0, 0});
    CHECK(x != y);
    y = x;
    y.relationMode = RelationMode::Off;
    CHECK(x != y);
    y = x;
    y.transposeWithKey = true;
    CHECK(x != y);
    y = x;
    y.keyHintSeen = true;
    CHECK(x != y);
    y = x;
    y.tracks.push_back(Track{1, "Bass", TrackRole::Bass});
    CHECK(x != y);
    Document z = y;
    CHECK(z == y);
    z.tracks.front().notes.push_back(TrackNote{1, 36, 1, 0, 480, 100});
    CHECK(z != y);
    z = y;
    z.tracks.front().mute = true;  // live flags inside a track count too
    CHECK(z != y);
    y = x;
    y.chordsMuted = true;
    CHECK(x != y);
    y = x;
    y.chordsSolo = true;
    CHECK(x != y);
}

TEST_CASE("kMinLengthBeats / kMaxLengthBeats / kMaxUndoDepth: plan values") {
    CHECK(kMinLengthBeats == 0.25);
    CHECK(kMaxLengthBeats == 64.0);
    CHECK(DocumentStore::kMaxUndoDepth == 200);
}

// --- appendChord ---------------------------------------------------------------------

TEST_CASE("appendChord: three chords abut at 0, 4, 8 with endBeat 12 and ids 1, 2, 3") {
    const DocumentStore store = threeChords();
    CHECK(idsOf(store) == std::vector<int>{1, 2, 3});
    CHECK(startsOf(store) == std::vector<double>{0.0, 4.0, 8.0, 12.0});
    CHECK(store.doc().endBeat() == 12.0);
    CHECK(store.doc().events[0].chord == kC);
    CHECK(store.doc().events[1].chord == kF);
    CHECK(store.doc().events[2].chord == kG);
    CHECK(store.doc().events[0].velocity == 100);
    CHECK(store.doc().events[0].lengthBeats == 4.0);
}

TEST_CASE("appendChord: defaults to one bar of the meter (four beats in 4/4) at velocity 100") {
    DocumentStore store;
    const int id = store.appendChord(kC);
    REQUIRE(store.findIndex(id) == 0);
    CHECK(store.doc().events[0].lengthBeats == 4.0);
    CHECK(store.doc().events[0].velocity == 100);
}

TEST_CASE("appendChord: a new chord is in root position at octave 0") {
    DocumentStore store;
    store.appendChord(kG, 4.0, 100);
    CHECK(store.doc().events[0].inversion == 0);
    CHECK(store.doc().events[0].octave == 0);
    CHECK(store.doc().events[0].manualVoicing == false);
}

TEST_CASE("appendChord: an inversion is set on the new event and marks it manual") {
    const Chord am7 = chord(9, "m7");
    DocumentStore store;
    const int inverted = store.appendChord(am7, 4.0, 100, 2);
    const int zero = store.appendChord(am7, 4.0, 100, 0);
    const int plain = store.appendChord(am7, 4.0, 100);
    REQUIRE(inverted != kNoEventId);
    REQUIRE(zero != kNoEventId);
    REQUIRE(plain != kNoEventId);
    const ChordEvent& a = store.doc().events[static_cast<std::size_t>(store.findIndex(inverted))];
    const ChordEvent& b = store.doc().events[static_cast<std::size_t>(store.findIndex(zero))];
    const ChordEvent& c = store.doc().events[static_cast<std::size_t>(store.findIndex(plain))];
    CHECK(a.inversion == 2);
    CHECK(a.manualVoicing);
    CHECK(b.inversion == 0);
    CHECK(b.manualVoicing);
    CHECK(c.inversion == 0);
    CHECK_FALSE(c.manualVoicing);
}

TEST_CASE("appendChord: an inversion is clamped to the chord's inversions") {
    const Chord am7 = chord(9, "m7");
    DocumentStore store;
    const int high = store.appendChord(am7, 4.0, 100, 9);
    const int low = store.appendChord(am7, 4.0, 100, -3);
    CHECK(store.doc().events[static_cast<std::size_t>(store.findIndex(high))].inversion == inversionCount(am7) - 1);
    CHECK(store.doc().events[static_cast<std::size_t>(store.findIndex(low))].inversion == 0);
    CHECK(store.doc().events[static_cast<std::size_t>(store.findIndex(low))].manualVoicing);
}

TEST_CASE("appendChord: returns ids 1 then 2 for two appends") {
    DocumentStore store;
    CHECK(store.appendChord(kC, 4.0, 100) == 1);
    CHECK(store.appendChord(kC, 4.0, 100) == 2);
}

TEST_CASE("appendChord: clamps length to [kMin, kMax] and velocity to [1, 127]") {
    DocumentStore store;
    const int tooShort = store.appendChord(kC, 0.01, 300);
    const int tooLong = store.appendChord(kC, 1000.0, 0);
    const int negative = store.appendChord(kC, -3.0, -5);
    CHECK(store.doc().events[static_cast<std::size_t>(store.findIndex(tooShort))].lengthBeats == 0.25);
    CHECK(store.doc().events[static_cast<std::size_t>(store.findIndex(tooShort))].velocity == 127);
    CHECK(store.doc().events[static_cast<std::size_t>(store.findIndex(tooLong))].lengthBeats == 64.0);
    CHECK(store.doc().events[static_cast<std::size_t>(store.findIndex(tooLong))].velocity == 1);
    CHECK(store.doc().events[static_cast<std::size_t>(store.findIndex(negative))].lengthBeats == 0.25);
    CHECK(store.doc().events[static_cast<std::size_t>(store.findIndex(negative))].velocity == 1);
}

TEST_CASE("appendChord: a non-finite length is rejected atomically") {
    DocumentStore store;
    store.appendChord(kC);
    store.appendChord(kF);
    REQUIRE(store.undo());  // leaves a pending redo of the second append
    const Document before = store.doc();

    CHECK(store.appendChord(kG, kNaN) == -1);
    CHECK(store.appendChord(kG, kInf) == -1);
    CHECK(store.appendChord(kG, -kInf) == -1);
    CHECK(store.appendChord(kG, kNaN, 300) == -1);
    CHECK(store.doc() == before);

    REQUIRE(store.redo());  // the pending redo survived the rejected appends
    CHECK(idsOf(store) == std::vector<int>{1, 2});
    REQUIRE(store.undo());  // pops the real second append, not a phantom
    CHECK(idsOf(store) == std::vector<int>{1});
    CHECK(store.appendChord(kG) == 3);  // the rejected appends consumed no ids
}

TEST_CASE("appendChord: ids strictly increase across remove + append") {
    DocumentStore store = threeChords();
    store.removeChord(2);
    CHECK(store.appendChord(kC) == 4);
    CHECK(idsOf(store) == std::vector<int>{1, 3, 4});
}

TEST_CASE("appendChord: the next append after undoing an append still gets a fresh id") {
    DocumentStore store;
    CHECK(store.appendChord(kC) == 1);
    REQUIRE(store.undo());
    CHECK(store.doc().events.empty());
    CHECK(store.appendChord(kC) == 2);
    CHECK(idsOf(store) == std::vector<int>{2});
}

TEST_CASE("appendChord: ids are never reused across undo/redo of removes") {
    DocumentStore store = threeChords();
    store.removeChord(3);
    REQUIRE(store.undo());
    CHECK(idsOf(store) == std::vector<int>{1, 2, 3});
    REQUIRE(store.redo());
    CHECK(idsOf(store) == std::vector<int>{1, 2});
    CHECK(store.appendChord(kC) == 4);
}

TEST_CASE("DocumentStore: ids start at the constructor's firstId") {
    DocumentStore store(10);
    CHECK(store.appendChord(kC) == 10);
    CHECK(store.appendChord(kF) == 11);
    CHECK(store.findIndex(1) == -1);
    CHECK(store.findIndex(10) == 0);
}

TEST_CASE("appendChord: returns -1 and changes nothing once the id counter reaches INT_MAX") {
    DocumentStore store(INT_MAX - 1);
    CHECK(store.appendChord(kC) == INT_MAX - 1);
    store.setLength(INT_MAX - 1, 2.0);
    REQUIRE(store.undo());  // leaves a pending redo of the setLength
    const Document before = store.doc();

    CHECK(store.appendChord(kF) == -1);
    CHECK(store.appendChord(kF) == -1);
    CHECK(store.doc() == before);
    CHECK(store.findIndex(-1) == -1);

    REQUIRE(store.redo());  // the pending redo survived
    CHECK(store.doc().events[0].lengthBeats == 2.0);
    REQUIRE(store.undo());
    CHECK(store.doc().events[0].lengthBeats == 4.0);
    REQUIRE(store.undo());  // pops the real append, not a phantom
    CHECK(store.doc().events.empty());
    CHECK_FALSE(store.undo());

    DocumentStore exhausted(INT_MAX);
    CHECK(exhausted.appendChord(kC) == -1);
    CHECK(exhausted.doc().events.empty());
    CHECK_FALSE(exhausted.undo());
}

TEST_CASE("kMaxChords: plan value, and a full document of eight-note chords still fits the chord budget") {
    CHECK(kMaxChords == 256);
    CHECK(static_cast<std::size_t>(kMaxChords) * 8 * 2 <= kMaxChordEvents);
}

TEST_CASE("appendChord: the chord past kMaxChords is refused, changing nothing and keeping the history") {
    DocumentStore store;
    for (int i = 0; i < kMaxChords; ++i) {
        REQUIRE(store.appendChord(kC) == i + 1);
    }
    store.setLength(1, 2.0);
    REQUIRE(store.undo());  // leaves a pending redo that the refusal must not clear
    const Document before = store.doc();
    REQUIRE(before.events.size() == static_cast<std::size_t>(kMaxChords));

    CHECK(store.appendChord(kF) == kNoEventId);
    CHECK(store.appendChord(kF) == kNoEventId);
    CHECK(store.doc() == before);
    CHECK(store.nextId() == kMaxChords + 1);  // no id consumed

    REQUIRE(store.redo());  // the pending redo survived
    CHECK(store.doc().events[0].lengthBeats == 2.0);
    REQUIRE(store.undo());
    CHECK(store.doc() == before);
    REQUIRE(store.undo());  // pops a real append, not a phantom entry
    CHECK(store.doc().events.size() == static_cast<std::size_t>(kMaxChords) - 1);

    // Room for exactly one more once one is gone.
    REQUIRE(store.redo());
    store.removeChord(1);
    CHECK(store.appendChord(kF) == kMaxChords + 1);
    CHECK(store.appendChord(kF) == kNoEventId);
    CHECK(store.doc().events.size() == static_cast<std::size_t>(kMaxChords));
}

// --- findIndex -------------------------------------------------------------------------

TEST_CASE("appendChord: the id counter advances only for an append that happened") {
    DocumentStore store;
    CHECK(store.nextId() == 1);
    CHECK(store.appendChord(kC, kNaN) == kNoEventId);
    CHECK(store.appendChord(kC, kInf) == kNoEventId);
    CHECK(store.nextId() == 1);
    CHECK(store.appendChord(kC) == 1);
    CHECK(store.nextId() == 2);
    REQUIRE(store.undo());
    CHECK(store.nextId() == 2);  // not undoable state

    DocumentStore exhausted(INT_MAX);
    CHECK(exhausted.nextId() == INT_MAX);
    CHECK(exhausted.appendChord(kC) == kNoEventId);
    CHECK(exhausted.nextId() == INT_MAX);
    CHECK(exhausted.doc().events.empty());
}

TEST_CASE("findIndex: position in playback order, -1 when absent") {
    DocumentStore store = threeChords();
    CHECK(store.findIndex(1) == 0);
    CHECK(store.findIndex(2) == 1);
    CHECK(store.findIndex(3) == 2);
    CHECK(store.findIndex(0) == -1);
    CHECK(store.findIndex(4) == -1);
    CHECK(store.findIndex(-1) == -1);
    store.moveChord(3, 0);
    CHECK(store.findIndex(3) == 0);
    CHECK(store.findIndex(1) == 1);
    store.removeChord(1);
    CHECK(store.findIndex(1) == -1);
}

// --- setLength -------------------------------------------------------------------------

TEST_CASE("setLength: shortening the first chord shifts the later starts") {
    DocumentStore store = threeChords();
    store.setLength(1, 2.0);
    CHECK(startsOf(store) == std::vector<double>{0.0, 2.0, 6.0, 10.0});
    CHECK(store.doc().endBeat() == 10.0);
}

TEST_CASE("setLength: clamps to [kMinLengthBeats, kMaxLengthBeats]") {
    DocumentStore store = threeChords();
    store.setLength(2, 0.01);
    CHECK(store.doc().events[1].lengthBeats == 0.25);
    store.setLength(2, 1000.0);
    CHECK(store.doc().events[1].lengthBeats == 64.0);
    store.setLength(2, -1.0);
    CHECK(store.doc().events[1].lengthBeats == 0.25);
    store.setLength(2, 0.25);
    CHECK(store.doc().events[1].lengthBeats == 0.25);
    store.setLength(2, 64.0);
    CHECK(store.doc().events[1].lengthBeats == 64.0);
}

TEST_CASE("setLength: a non-finite length is rejected atomically") {
    DocumentStore store = threeChords();
    store.setLength(1, 2.0);
    REQUIRE(store.undo());  // leaves a pending redo of the setLength
    const Document before = store.doc();

    store.setLength(1, kNaN);
    store.setLength(1, kInf);
    store.setLength(1, -kInf);
    store.setLength(99, kNaN);
    CHECK(store.doc() == before);
    CHECK(store.doc().events[0].lengthBeats == 4.0);

    REQUIRE(store.redo());  // the pending redo survived
    CHECK(store.doc().events[0].lengthBeats == 2.0);
    REQUIRE(store.undo());
    CHECK(store.doc().events[0].lengthBeats == 4.0);
    REQUIRE(store.undo());  // pops the third append, not a phantom setLength
    CHECK(idsOf(store) == std::vector<int>{1, 2});
}

TEST_CASE("setLength: unknown id leaves the document unchanged and pushes no undo entry") {
    DocumentStore store = threeChords();
    const Document before = store.doc();
    store.setLength(99, 1.0);
    store.setLength(0, 1.0);
    store.setLength(-1, 1.0);
    CHECK(store.doc() == before);
    REQUIRE(store.undo());  // pops the third append, not a phantom setLength
    CHECK(idsOf(store) == std::vector<int>{1, 2});
}

TEST_CASE("setLength: setting the same length pushes no undo entry") {
    DocumentStore store;
    store.appendChord(kC, 4.0, 100);
    REQUIRE(store.undo());
    REQUIRE(store.redo());
    store.setLength(1, 4.0);
    CHECK(store.doc().events[0].lengthBeats == 4.0);
    REQUIRE(store.undo());  // undoes the append, not a phantom setLength
    CHECK(store.doc().events.empty());
    CHECK_FALSE(store.undo());
}

TEST_CASE("setLength: a value that clamps to the current length pushes no undo entry") {
    DocumentStore store;
    store.appendChord(kC, kMaxLengthBeats, 100);
    store.setLength(1, 1000.0);  // clamps to 64, already 64
    REQUIRE(store.undo());
    CHECK(store.doc().events.empty());
    CHECK_FALSE(store.undo());
}

// --- setVelocity -----------------------------------------------------------------------

TEST_CASE("setVelocity: clamps to [1, 127]") {
    DocumentStore store = threeChords();
    store.setVelocity(1, 300);
    CHECK(store.doc().events[0].velocity == 127);
    store.setVelocity(1, 0);
    CHECK(store.doc().events[0].velocity == 1);
    store.setVelocity(1, -42);
    CHECK(store.doc().events[0].velocity == 1);
    store.setVelocity(1, 64);
    CHECK(store.doc().events[0].velocity == 64);
}

TEST_CASE("setVelocity: unknown id and same value are no-ops with no undo entry") {
    DocumentStore store;
    store.appendChord(kC, 4.0, 100);
    store.setVelocity(42, 50);
    CHECK(store.doc().events[0].velocity == 100);
    store.setVelocity(1, 100);
    store.setVelocity(1, 999);  // clamps to 127: a real change
    CHECK(store.doc().events[0].velocity == 127);
    store.setVelocity(1, 127);  // same after clamping
    store.setVelocity(1, 200);  // same after clamping
    REQUIRE(store.undo());
    CHECK(store.doc().events[0].velocity == 100);
    REQUIRE(store.undo());
    CHECK(store.doc().events.empty());
    CHECK_FALSE(store.undo());
}

// --- setInversion / setOctave / resetVoicing -------------------------------------------------

TEST_CASE("setInversion: sets one event's inversion, clamped to the chord's inversions, and marks it manual") {
    DocumentStore store = threeChords();  // C (3 inversions), F, G7 (4 inversions)
    store.setInversion(1, 2);
    CHECK(store.doc().events[0].inversion == 2);
    CHECK(store.doc().events[0].manualVoicing == true);
    CHECK(store.doc().events[1].inversion == 0);
    CHECK(store.doc().events[1].manualVoicing == false);
    CHECK(store.doc().events[2].inversion == 0);
    store.setInversion(1, 3);  // C major has inversions 0..2
    CHECK(store.doc().events[0].inversion == 2);
    store.setInversion(1, 99);
    CHECK(store.doc().events[0].inversion == 2);
    store.setInversion(1, -1);
    CHECK(store.doc().events[0].inversion == 0);
    CHECK(store.doc().events[0].manualVoicing == true);  // root position by choice stays manual
    store.setInversion(1, INT_MIN);
    CHECK(store.doc().events[0].inversion == 0);
    store.setInversion(3, 3);  // G7 has inversions 0..3
    CHECK(store.doc().events[2].inversion == 3);
    store.setInversion(3, INT_MAX);
    CHECK(store.doc().events[2].inversion == 3);
    CHECK(inversionCount(kG) == 4);
}

TEST_CASE("setInversion: setting the current value on a fresh event is a change: it marks the event manual") {
    DocumentStore store;
    store.appendChord(kC, 4.0, 100);
    store.setInversion(1, 0);
    CHECK(store.doc().events[0].inversion == 0);
    CHECK(store.doc().events[0].manualVoicing == true);
    REQUIRE(store.undo());
    CHECK(store.doc().events[0].manualVoicing == false);
    REQUIRE(store.redo());
    CHECK(store.doc().events[0].manualVoicing == true);
}

TEST_CASE("setInversion: unknown id, and the current value on a manual event, are no-ops with no undo entry") {
    DocumentStore store;
    store.appendChord(kC, 4.0, 100);
    store.setInversion(1, 2);
    const Document before = store.doc();
    REQUIRE(before.events[0].manualVoicing == true);
    store.setInversion(42, 1);
    store.setInversion(0, 1);
    store.setInversion(-1, 1);
    store.setInversion(1, 2);    // already 2
    store.setInversion(1, 100);  // clamps to 2
    CHECK(store.doc() == before);
    REQUIRE(store.undo());  // the real setInversion, not a phantom entry
    CHECK(store.doc().events[0].inversion == 0);
    CHECK(store.doc().events[0].manualVoicing == false);
    REQUIRE(store.undo());  // the append
    CHECK(store.doc().events.empty());
    CHECK_FALSE(store.undo());
}

TEST_CASE("setOctave: sets one event's octave, clamped to -1..1, and marks it manual") {
    DocumentStore store = threeChords();
    store.setOctave(2, 1);
    CHECK(store.doc().events[1].octave == 1);
    CHECK(store.doc().events[1].manualVoicing == true);
    CHECK(store.doc().events[0].octave == 0);
    CHECK(store.doc().events[0].manualVoicing == false);
    CHECK(store.doc().events[2].octave == 0);
    store.setOctave(2, 2);
    CHECK(store.doc().events[1].octave == 1);
    store.setOctave(2, INT_MAX);
    CHECK(store.doc().events[1].octave == 1);
    store.setOctave(2, -1);
    CHECK(store.doc().events[1].octave == -1);
    store.setOctave(2, INT_MIN);
    CHECK(store.doc().events[1].octave == -1);
    store.setOctave(2, 0);
    CHECK(store.doc().events[1].octave == 0);
    CHECK(store.doc().events[1].manualVoicing == true);
    CHECK(kMinVoicingOctave == -1);
    CHECK(kMaxVoicingOctave == 1);
}

TEST_CASE("setOctave: the current value on a fresh event marks it manual; on a manual event it is a no-op") {
    DocumentStore store;
    store.appendChord(kC, 4.0, 100);
    const Document fresh = store.doc();
    store.setOctave(42, 1);  // unknown id
    CHECK(store.doc() == fresh);
    store.setOctave(1, 0);   // the current value, but the event was not manual yet
    CHECK(store.doc().events[0].manualVoicing == true);
    const Document manual = store.doc();
    store.setOctave(1, 0);
    store.setOctave(1, 5);   // clamps to 1: a real change
    store.setOctave(1, 1);
    store.setOctave(1, 3);
    CHECK(store.doc().events[0].octave == 1);
    REQUIRE(store.undo());
    CHECK(store.doc() == manual);
    REQUIRE(store.undo());
    CHECK(store.doc().events[0].manualVoicing == false);
    REQUIRE(store.undo());
    CHECK(store.doc().events.empty());
    CHECK_FALSE(store.undo());
}

TEST_CASE("resetVoicing: returns an event to root position in the default register and clears the flag") {
    DocumentStore store = threeChords();
    store.setInversion(2, 1);
    store.setOctave(2, -1);
    store.setInversion(3, 0);  // manual root position
    store.resetVoicing(2);
    CHECK(store.doc().events[1] == ChordEvent{2, kF, 4.0, 100, 0, 0, false});
    CHECK(store.doc().events[2] == ChordEvent{3, kG, 4.0, 100, 0, 0, true});
    store.resetVoicing(3);
    CHECK(store.doc().events[2].manualVoicing == false);
    REQUIRE(store.undo());
    CHECK(store.doc().events[2].manualVoicing == true);
    REQUIRE(store.undo());
    CHECK(store.doc().events[1] == ChordEvent{2, kF, 4.0, 100, 1, -1, true});
    REQUIRE(store.redo());
    CHECK(store.doc().events[1].manualVoicing == false);
}

TEST_CASE("replaceChord: changes the chord in place and clears the voicing in one undo step") {
    DocumentStore store = threeChords();
    store.setInversion(2, 1);
    store.setOctave(2, -1);
    const std::uint64_t revisionBefore = store.revision();
    CHECK(store.replaceChord(2, chord(2, "min")));
    CHECK(store.revision() == revisionBefore + 1);
    CHECK(store.doc().events[1] == ChordEvent{2, chord(2, "min"), 4.0, 100, 0, 0, false});
    CHECK(idsOf(store) == std::vector<int>{1, 2, 3});
    REQUIRE(store.undo());
    CHECK(store.doc().events[1] == ChordEvent{2, kF, 4.0, 100, 1, -1, true});
    REQUIRE(store.redo());
    CHECK(store.doc().events[1] == ChordEvent{2, chord(2, "min"), 4.0, 100, 0, 0, false});
}

TEST_CASE("replaceChord: an unknown id and the same chord are no-ops with no undo entry") {
    DocumentStore store = threeChords();
    const auto revisionBefore = store.revision();
    CHECK_FALSE(store.replaceChord(99, kC));
    CHECK_FALSE(store.replaceChord(0, kC));
    CHECK_FALSE(store.replaceChord(-1, kC));
    store.setInversion(2, 1);
    const auto revisionAfterVoicing = store.revision();
    CHECK_FALSE(store.replaceChord(2, kF));
    CHECK(store.doc().events[1] == ChordEvent{2, kF, 4.0, 100, 1, 0, true});
    CHECK(revisionAfterVoicing == store.revision());
    CHECK(revisionAfterVoicing != revisionBefore);  // only the setInversion moved it
    REQUIRE(store.undo());  // pops the setInversion, not a phantom
    CHECK(store.doc().events[1] == ChordEvent{2, kF, 4.0, 100, 0, 0, false});
}

TEST_CASE("resetVoicing: unknown id and an event already at the defaults are no-ops with no undo entry") {
    DocumentStore store = threeChords();
    const Document before = store.doc();
    store.resetVoicing(99);
    store.resetVoicing(0);
    store.resetVoicing(-1);
    store.resetVoicing(1);  // fresh: already 0, 0, not manual
    CHECK(store.doc() == before);
    REQUIRE(store.undo());  // pops the third append, not a phantom reset
    CHECK(idsOf(store) == std::vector<int>{1, 2});
}

TEST_CASE("setInversion / setOctave: survive a move and a remove of another chord, and undo") {
    DocumentStore store = threeChords();
    store.setInversion(2, 1);
    store.setOctave(2, -1);
    store.moveChord(2, 0);
    store.removeChord(1);
    REQUIRE(idsOf(store) == std::vector<int>{2, 3});
    CHECK(store.doc().events[0].inversion == 1);
    CHECK(store.doc().events[0].octave == -1);
    CHECK(store.doc().events[0].manualVoicing == true);
    REQUIRE(store.undo());
    REQUIRE(store.undo());
    REQUIRE(store.undo());
    CHECK(store.doc().events[1].inversion == 1);
    CHECK(store.doc().events[1].octave == 0);
    CHECK(store.doc().events[1].manualVoicing == true);
    REQUIRE(store.undo());
    CHECK(store.doc().events[1].inversion == 0);
    CHECK(store.doc().events[1].manualVoicing == false);
}

// --- moveChordNote ---------------------------------------------------------------------------

namespace {

using Notes = std::vector<int>;

/// What each chord of the store's progression sounds.
std::vector<Notes> heard(const DocumentStore& store) {
    return voicings(store.doc());
}

/// A store holding C (id 1), F (id 2), G major (id 3) in `mode`: the third chord is chosen as G in its first
/// inversion, an octave down.
DocumentStore cFG(VoiceLeading mode) {
    DocumentStore store;
    store.appendChord(kC);
    store.appendChord(kF);
    store.appendChord(chord(7, "maj"));
    store.setVoiceLeading(mode);
    return store;
}

}  // namespace

TEST_CASE("ChordEvent: equality compares the move of every chord tone") {
    static_assert(ChordEvent{1, Chord{}, 4.0, 100, 0, 0, true, ToneMoves{0, 1}} ==
                  ChordEvent{1, Chord{}, 4.0, 100, 0, 0, true, ToneMoves{0, 1}});
    const ChordEvent still{1, chord(0, "9"), 4.0, 100, 0, 0, true};
    for (std::size_t tone = 0; tone < still.toneMoves.size(); ++tone) {
        CAPTURE(tone);
        ChordEvent moved = still;
        moved.toneMoves[tone] = 1;
        CHECK(moved != still);
    }
}

TEST_CASE("moveChordNote: moves one note of a manual chord by an octave, undo puts it back and redo moves it again") {
    DocumentStore store = threeChords();
    store.setInversion(1, 1);  // already manual: only the move tells the two events apart
    REQUIRE(heard(store)[0] == Notes{64, 67, 72});
    const std::uint64_t revision = store.revision();
    store.moveChordNote(1, 1, 1);
    CHECK(store.revision() == revision + 1);
    CHECK(store.doc().events[0] == ChordEvent{1, kC, 4.0, 100, 1, 0, true, ToneMoves{0, 1}});
    CHECK(heard(store) == std::vector<Notes>{{67, 72, 76}, {65, 69, 72}, {67, 71, 74, 77}});
    REQUIRE(store.undo());
    CHECK(store.doc().events[0] == ChordEvent{1, kC, 4.0, 100, 1, 0, true});
    CHECK(heard(store)[0] == Notes{64, 67, 72});
    REQUIRE(store.redo());
    CHECK(heard(store)[0] == Notes{67, 72, 76});
}

TEST_CASE("moveChordNote: a note already an octave from home stays, with no undo entry") {
    for (const int direction : {-1, 1}) {
        CAPTURE(direction);
        DocumentStore store = threeChords();
        const Document before = store.doc();
        store.moveChordNote(1, 2, direction);
        const Document moved = store.doc();
        const std::uint64_t revision = store.revision();
        store.moveChordNote(1, 2, direction);
        CHECK(store.revision() == revision);
        CHECK(store.doc() == moved);
        REQUIRE(store.undo());  // the first move, not a phantom entry
        CHECK(store.doc() == before);
    }
}

TEST_CASE("moveChordNote: a note moved home again leaves the chord manual, with no moves") {
    DocumentStore store = threeChords();
    store.moveChordNote(1, 1, 1);
    store.moveChordNote(1, 1, -1);
    CHECK(store.doc().events[0] == ChordEvent{1, kC, 4.0, 100, 0, 0, true});
    CHECK(heard(store)[0] == Notes{60, 64, 67});
}

TEST_CASE("moveChordNote: with voice leading off, the move and the manual flag are one undo step") {
    DocumentStore store = threeChords();
    REQUIRE_FALSE(store.doc().events[0].manualVoicing);
    const Document before = store.doc();
    store.moveChordNote(1, 0, -1);
    CHECK(store.doc().events[0] == ChordEvent{1, kC, 4.0, 100, 0, 0, true, ToneMoves{-1}});
    CHECK(heard(store)[0] == Notes{48, 64, 67});
    REQUIRE(store.undo());
    CHECK(store.doc() == before);
    CHECK(heard(store)[0] == Notes{60, 64, 67});
}

TEST_CASE("moveChordNote: a chord voice leading chose keeps its other notes") {
    for (const VoiceLeading mode : {VoiceLeading::Smooth, VoiceLeading::Contrary}) {
        CAPTURE(std::string(voiceLeadingName(mode)));
        DocumentStore store = cFG(mode);
        const Notes chosen = heard(store)[2];
        REQUIRE(chosen == voicing(chord(7, "maj"), 1, -1));  // chosen, and not in root position
        REQUIRE(chosen == Notes{59, 62, 67});
        REQUIRE(store.doc().events[2] == ChordEvent{3, chord(7, "maj"), 4.0, 100});
        const Document before = store.doc();
        store.moveChordNote(3, 0, 1);
        CHECK(store.doc().events[2] == ChordEvent{3, chord(7, "maj"), 4.0, 100, 1, -1, true, ToneMoves{1}});
        CHECK(heard(store)[2] == Notes{59, 62, 79});
        const Document moved = store.doc();
        REQUIRE(store.undo());
        CHECK(store.doc() == before);
        REQUIRE(store.redo());
        CHECK(store.doc() == moved);
    }
}

TEST_CASE("moveChordNote: with a progression octave, a chord voice leading chose keeps its other notes") {
    for (const VoiceLeading mode : {VoiceLeading::Smooth, VoiceLeading::Contrary}) {
        CAPTURE(std::string(voiceLeadingName(mode)));
        DocumentStore store = cFG(mode);
        Document doc = store.doc();
        doc.progressionOctave = -2;
        store.replace(doc, store.nextId());
        const Notes before = heard(store)[2];
        REQUIRE(before == Notes{35, 38, 43});
        store.moveChordNote(3, 0, 1);
        CHECK(heard(store)[2] == Notes{35, 38, 55});  // only the G is an octave higher
        CHECK(store.doc().events[2] == ChordEvent{3, chord(7, "maj"), 4.0, 100, 1, -1, true, ToneMoves{1}});
    }
}

TEST_CASE("moveChordNote: under Contrary the next chord follows the moved notes") {
    DocumentStore store;
    store.appendChord(kC);
    store.appendChord(chord(7, "maj"));
    store.setVoiceLeading(VoiceLeading::Contrary);
    const std::vector<Notes> home{{60, 64, 67}, {59, 62, 67}};
    const std::vector<Notes> moved{{64, 67, 72}, {62, 67, 71}};
    REQUIRE(heard(store) == home);
    store.moveChordNote(1, 0, 1);
    CHECK(heard(store) == moved);
    REQUIRE(store.undo());
    CHECK(heard(store) == home);
    REQUIRE(store.redo());
    CHECK(heard(store) == moved);
    store.resetVoicing(1);
    CHECK(heard(store) == home);
}

TEST_CASE("moveChordNote: the first chord under Smooth keeps its stored octave") {
    DocumentStore store;
    ChordSpec raised = spec(kC);
    raised.octave = 1;
    raised.manualVoicing = false;
    store.insertChords(0, {raised, spec(kF)});
    store.setVoiceLeading(VoiceLeading::Smooth);
    REQUIRE(store.doc().events[0] == ChordEvent{1, kC, 4.0, 100, 0, 1, false});
    REQUIRE(heard(store)[0] == Notes{72, 76, 79});
    store.moveChordNote(1, 1, -1);
    CHECK(store.doc().events[0] == ChordEvent{1, kC, 4.0, 100, 0, 1, true, ToneMoves{0, -1}});
    CHECK(heard(store)[0] == Notes{64, 72, 79});
}

TEST_CASE("moveChordNote: an unknown id, a tone the chord does not have and any other direction are no-ops") {
    DocumentStore store = threeChords();
    const Document before = store.doc();
    const std::uint64_t revision = store.revision();
    store.moveChordNote(99, 0, 1);
    store.moveChordNote(0, 0, 1);
    store.moveChordNote(1, 5, 1);
    store.moveChordNote(1, -1, 1);
    store.moveChordNote(1, 3, 1);  // C major has tones 0..2
    store.moveChordNote(1, 0, 0);
    store.moveChordNote(1, 0, 2);
    store.moveChordNote(1, 0, -2);
    CHECK(store.revision() == revision);
    CHECK(store.doc() == before);
    store.moveChordNote(3, 3, 1);  // G7 has the fourth tone
    CHECK(store.doc().events[2].toneMoves == ToneMoves{0, 0, 0, 1});

    // A type wider than any in the dictionary has no move past the fifth tone.
    static const ChordType cluster{"cluster8", "cl8", {0, 1, 2, 3, 4, 5, 6, 7}, Family::Other};
    store.appendChord(Chord{0, &cluster});
    const Document wide = store.doc();
    const std::uint64_t appended = store.revision();
    store.moveChordNote(4, kMaxChordTones, 1);
    CHECK(store.revision() == appended);
    CHECK(store.doc() == wide);
}

TEST_CASE("resetVoicing: puts every moved note home; an event already so is a no-op") {
    DocumentStore store = threeChords();
    store.setInversion(1, 2);
    store.setOctave(1, -1);
    store.moveChordNote(1, 0, 1);
    store.moveChordNote(1, 2, -1);
    const Document moved = store.doc();
    store.resetVoicing(1);
    CHECK(store.doc().events[0] == ChordEvent{1, kC, 4.0, 100, 0, 0, false});
    CHECK(store.doc().events[0].toneMoves == ToneMoves{});
    const std::uint64_t revision = store.revision();
    store.resetVoicing(1);
    CHECK(store.revision() == revision);
    REQUIRE(store.undo());
    CHECK(store.doc() == moved);
}

TEST_CASE("replaceChord: another chord starts with no moves, the same chord keeps them") {
    DocumentStore store = threeChords();
    store.setInversion(1, 1);
    store.setOctave(1, 1);
    store.moveChordNote(1, 2, -1);
    const Document moved = store.doc();
    REQUIRE(moved.events[0] == ChordEvent{1, kC, 4.0, 100, 1, 1, true, ToneMoves{0, 0, -1}});
    const std::uint64_t revision = store.revision();
    CHECK_FALSE(store.replaceChord(1, kC));
    CHECK(store.revision() == revision);
    CHECK(store.doc() == moved);
    CHECK(store.replaceChord(1, kF));
    CHECK(store.doc().events[0] == ChordEvent{1, kF, 4.0, 100, 0, 0, false});
    CHECK(store.doc().events[0].toneMoves == ToneMoves{});
    REQUIRE(store.undo());
    CHECK(store.doc() == moved);
}

TEST_CASE("moved notes: kept by the inversion, the octave, a move, a resize and edits of other chords") {
    DocumentStore store = threeChords();
    const ToneMoves moves{0, 1, -1};
    store.moveChordNote(2, 1, 1);
    store.moveChordNote(2, 2, -1);
    REQUIRE(heard(store)[1] == Notes{60, 65, 81});
    store.setInversion(2, 1);
    CHECK(store.doc().events[1] == ChordEvent{2, kF, 4.0, 100, 1, 0, true, moves});
    CHECK(heard(store)[1] == Notes{60, 77, 81});
    store.setOctave(2, -1);
    CHECK(store.doc().events[1] == ChordEvent{2, kF, 4.0, 100, 1, -1, true, moves});
    CHECK(heard(store)[1] == Notes{48, 65, 69});
    store.moveChord(2, 0);
    store.setLength(2, 2.0);
    store.setVelocity(2, 90);
    store.removeChord(1);
    store.addSection(0, "A");
    REQUIRE(store.loadIntoSection(1, SectionPlace::After, {{kC, 4.0}}, "B"));
    CHECK(store.doc().events[0] == ChordEvent{2, kF, 2.0, 90, 1, -1, true, moves});
    // A document that holds moves is one `replace` takes.
    DocumentStore loaded;
    loaded.replace(store.doc(), store.nextId());
    CHECK(loaded.doc().events == store.doc().events);
}

TEST_CASE("ChordSpec: moves make the chord manual, are clamped, and end with the chord's tones") {
    ChordSpec moved = spec(kG, 1.0);
    moved.manualVoicing = false;
    moved.toneMoves = ToneMoves{0, 0, 1, -1};
    ChordSpec movesOnly = spec(kC, 1.0);
    movesOnly.toneMoves = ToneMoves{1};
    ChordSpec beyond = spec(kC, 1.0);  // a triad has no fourth tone
    beyond.manualVoicing = false;
    beyond.toneMoves = ToneMoves{0, 0, 0, 1};
    ChordSpec beyondOnly = beyond;
    beyondOnly.manualVoicing = std::nullopt;
    ChordSpec wide = spec(kC, 1.0);
    wide.inversion = 1;
    wide.toneMoves = ToneMoves{2, -3, 0, 2, -3};
    const std::vector<ChordSpec> specs{moved, movesOnly, beyond, beyondOnly, wide};

    const auto check = [](const std::vector<ChordEvent>& events, std::size_t at, int id) {
        REQUIRE(events.size() >= at + 5);
        CHECK(events[at] == ChordEvent{id, kG, 1.0, 100, 0, 0, true, ToneMoves{0, 0, 1, -1}});
        CHECK(events[at + 1] == ChordEvent{id + 1, kC, 1.0, 100, 0, 0, true, ToneMoves{1}});
        CHECK(events[at + 2] == ChordEvent{id + 2, kC, 1.0, 100, 0, 0, false});
        CHECK(events[at + 3] == ChordEvent{id + 3, kC, 1.0, 100, 0, 0, false});
        CHECK(events[at + 4] == ChordEvent{id + 4, kC, 1.0, 100, 1, 0, true, ToneMoves{1, -1}});
    };
    SUBCASE("insertChords") {
        DocumentStore store;
        store.insertChords(0, specs);
        check(store.doc().events, 0, 1);
    }
    SUBCASE("placed in a section") {
        DocumentStore store = threeChords();
        store.addSection(0, "A");
        REQUIRE(store.placeVariation(1, SectionPlace::After, specs, "", VariationKind::Ending, 0, {0}));
        check(store.doc().events, 3, 4);
    }
}

// --- shiftProgressionOctave ------------------------------------------------------------------

TEST_CASE("shiftProgressionOctave: one step each way, one undo step each, undo and redo restore") {
    DocumentStore store = threeChords();
    const Document before = store.doc();
    CHECK(store.shiftProgressionOctave(-1));
    CHECK(store.shiftProgressionOctave(-1));
    CHECK(store.doc().progressionOctave == -2);
    CHECK(voicings(store.doc())[0] == std::vector<int>{36, 40, 43});
    Document expected = before;
    expected.progressionOctave = -2;
    CHECK(store.doc() == expected);  // nothing else moved: events, key, sections, tracks
    CHECK(store.undo());
    CHECK(store.doc().progressionOctave == -1);
    CHECK(store.undo());
    CHECK(store.doc() == before);
    CHECK(store.redo());
    CHECK(store.doc().progressionOctave == -1);
    CHECK(store.shiftProgressionOctave(1));
    CHECK(store.doc() == before);
}

TEST_CASE("shiftProgressionOctave: refused at the ends of the range, with nothing changed") {
    DocumentStore store = threeChords();
    CHECK(store.shiftProgressionOctave(-1));
    CHECK(store.shiftProgressionOctave(-1));
    CHECK(store.shiftProgressionOctave(-1));
    std::string reason;
    {
        const testing::Untouched was(store);
        CHECK_FALSE(store.shiftProgressionOctave(-1, &reason));
        CHECK(reason == "The chords are already 3 octaves down");
        was.check(store);
    }
    for (int step = 0; step < 5; ++step) {
        CAPTURE(step);
        CHECK(store.shiftProgressionOctave(1, &reason));
        CHECK(reason.empty());  // cleared on entry
    }
    CHECK(store.doc().progressionOctave == 2);
    const testing::Untouched was(store);
    CHECK_FALSE(store.shiftProgressionOctave(1, &reason));
    CHECK(reason == "The chords are already 2 octaves up");
    was.check(store);
}

TEST_CASE("shiftProgressionOctave: refused when a chord would pass the top of the MIDI range") {
    DocumentStore store;
    const int id = store.appendChord(chord(11, "13"), 4.0, 100);
    store.setOctave(id, 1);                  // 83 87 90 93 104
    CHECK(store.shiftProgressionOctave(1));  // 95 99 102 105 116
    std::string reason;
    const testing::Untouched was(store);
    CHECK_FALSE(store.shiftProgressionOctave(1, &reason));  // 128 would not fit
    CHECK(reason == "That would move a chord past the top of the MIDI range");
    CHECK(store.doc().progressionOctave == 1);
    was.check(store);

    DocumentStore moved;  // its thirteenth moved up first: 83 87 90 93 116
    const int other = moved.appendChord(chord(11, "13"), 4.0, 100);
    moved.setOctave(other, 1);
    moved.moveChordNote(other, 4, 1);
    CHECK_FALSE(moved.shiftProgressionOctave(1, &reason));  // even one step up is refused
    CHECK(reason == "That would move a chord past the top of the MIDI range");
    CHECK(moved.shiftProgressionOctave(-1));  // down is not
}

TEST_CASE("shiftProgressionOctave: a chord a later edit pushed past the top plays whole, and never blocks the way down") {
    DocumentStore store;
    store.appendChord(kC, 4.0, 100);
    const int id = store.appendChord(chord(11, "13"), 4.0, 100);  // 71 75 78 81 92
    CHECK(store.shiftProgressionOctave(1));
    CHECK(store.shiftProgressionOctave(1));  // 95 99 102 105 116
    store.setOctave(id, 1);                  // 83 87 90 93 104: takes one octave of the two
    CHECK(heard(store) == std::vector<Notes>{{84, 88, 91}, {95, 99, 102, 105, 116}});
    // Undo and redo across that edit. The chord sounds the same on both sides, 71 75 78 81 92 two octaves up and
    // 83 87 90 93 104 one up, so its stored octave tells them apart.
    const Document partly = store.doc();
    CHECK(store.undo());
    CHECK(store.doc().progressionOctave == 2);
    CHECK(store.doc().events[1].octave == 0);
    CHECK(heard(store) == std::vector<Notes>{{84, 88, 91}, {95, 99, 102, 105, 116}});
    CHECK(store.redo());
    CHECK(store.doc() == partly);
    CHECK(store.doc().progressionOctave == 2);
    CHECK(store.doc().events[1].octave == 1);
    CHECK(heard(store) == std::vector<Notes>{{84, 88, 91}, {95, 99, 102, 105, 116}});
    CHECK(store.shiftProgressionOctave(-1));  // toward 0: never refused
    CHECK(heard(store) == std::vector<Notes>{{72, 76, 79}, {95, 99, 102, 105, 116}});
    std::string reason;
    CHECK_FALSE(store.shiftProgressionOctave(1, &reason));  // back up is refused now
    CHECK(reason == "That would move a chord past the top of the MIDI range");
    CHECK(store.undo());  // undo lands on the state the rule would refuse
    CHECK(store.doc().progressionOctave == 2);
    CHECK(heard(store) == std::vector<Notes>{{84, 88, 91}, {95, 99, 102, 105, 116}});
    CHECK(store.redo());
    CHECK(store.doc().progressionOctave == 1);
}

TEST_CASE("shiftProgressionOctave: three down always fits") {
    DocumentStore store;
    const int id = store.appendChord(kC, 4.0, 100);
    store.setOctave(id, -1);
    store.moveChordNote(id, 0, -1);  // 36 52 55: the lowest note a chord can have
    CHECK(store.shiftProgressionOctave(-1));
    CHECK(store.shiftProgressionOctave(-1));
    CHECK(store.shiftProgressionOctave(-1));
    CHECK(voicings(store.doc())[0] == std::vector<int>{0, 16, 19});
}

TEST_CASE("shiftProgressionOctave: a chord that takes none of the setting still lets the setting come down") {
    // B13 an octave up, its thirteenth moved up (83 87 90 93 116 before the shift), the setting 2 up, put in place
    // with replace. No octave fits at 2 up, nor at 1 up: a rule that refused whenever a chord does not take the
    // whole target would lock the setting here.
    Document doc;
    doc.events = {ChordEvent{1, chord(11, "13"), 4.0, 100}};
    doc.events[0].octave = 1;
    doc.events[0].manualVoicing = true;
    doc.events[0].toneMoves[4] = 1;
    doc.progressionOctave = 2;
    DocumentStore store;
    store.replace(doc, 2);
    CHECK(heard(store) == std::vector<Notes>{{83, 87, 90, 93, 116}});
    std::string reason;
    CHECK(store.shiftProgressionOctave(-1));  // 2 -> 1, though the chord takes 0 of the 1
    CHECK(store.doc().progressionOctave == 1);
    CHECK_FALSE(store.shiftProgressionOctave(1, &reason));  // back up is refused
    CHECK(reason == "That would move a chord past the top of the MIDI range");
    CHECK(store.shiftProgressionOctave(-1));  // 1 -> 0
    CHECK(store.undo());
    CHECK(store.doc().progressionOctave == 1);
    CHECK(store.redo());
    CHECK(store.doc().progressionOctave == 0);
    CHECK(heard(store) == std::vector<Notes>{{83, 87, 90, 93, 116}});
}

TEST_CASE("shiftProgressionOctave: works with no chords; any other direction does nothing and gives no reason") {
    DocumentStore store;
    CHECK(store.shiftProgressionOctave(-1));
    CHECK(store.doc().progressionOctave == -1);
    CHECK(store.undo());
    CHECK(store.doc().progressionOctave == 0);
    CHECK(store.redo());
    CHECK(store.doc().progressionOctave == -1);

    const testing::Untouched was(store);
    for (const int direction : {0, 2, -2}) {
        CAPTURE(direction);
        std::string reason = "x";
        CHECK_FALSE(store.shiftProgressionOctave(direction, &reason));
        CHECK(reason.empty());
    }
    was.check(store);
}

TEST_CASE("shiftProgressionOctave: the setting stays through every other edit") {
    DocumentStore store = threeChords();
    CHECK(store.shiftProgressionOctave(-1));
    CHECK(store.shiftProgressionOctave(-1));
    // Each edit must change the document (a refused one would pass silently) and keep the setting.
    const auto keeps = [&store](const char* name, auto edit) {
        CAPTURE(name);
        const std::uint64_t revision = store.revision();
        edit();
        CHECK(store.revision() == revision + 1);
        CHECK(store.doc().progressionOctave == -2);
    };
    keeps("appendChord", [&] { store.appendChord(kC, 4.0, 100); });
    keeps("insertChords", [&] { store.insertChords(1, {spec(kF)}); });
    keeps("removeChord", [&] { store.removeChord(2); });
    keeps("replaceChord", [&] { store.replaceChord(1, kG); });
    keeps("moveChord", [&] { store.moveChord(1, 2); });
    keeps("setLength", [&] { store.setLength(1, 2.0); });
    keeps("setInversion", [&] { store.setInversion(1, 1); });
    keeps("setOctave", [&] { store.setOctave(1, 1); });
    keeps("moveChordNote", [&] { store.moveChordNote(1, 0, 1); });
    keeps("resetVoicing", [&] { store.resetVoicing(1); });
    keeps("transposeProgression", [&] { store.transposeProgression(1); });
    store.setTransposeWithKey(false);
    keeps("setProjectKey, chords stay", [&] { store.setProjectKey(key('D', 0, Mode::Ionian)); });
    store.setTransposeWithKey(true);
    keeps("setProjectKey, chords move", [&] { store.setProjectKey(key('E', 0, Mode::Ionian)); });
    keeps("transposeFromKey", [&] { store.transposeFromKey(0); });
    keeps("setVoiceLeading", [&] { store.setVoiceLeading(VoiceLeading::Smooth); });
    keeps("addSection", [&] { store.addSection(0, "A"); });
    std::vector<int> ids = idsOf(store);
    keeps("removeChords", [&] { store.removeChords(ids); });
    CHECK(store.doc().events.empty());
    CHECK(store.undo());
    CHECK_FALSE(store.doc().events.empty());
    CHECK(store.doc().progressionOctave == -2);
}

TEST_CASE("shiftProgressionOctave: undo restores the setting across a live setter") {
    DocumentStore store = threeChords();
    CHECK(store.shiftProgressionOctave(-1));
    CHECK(store.shiftProgressionOctave(-1));
    store.setMidiThru(false);
    CHECK(store.undo());
    CHECK(store.doc().progressionOctave == -1);
    CHECK_FALSE(store.doc().midiThru);
}

TEST_CASE("moveChordNote: a note cannot be moved past the top of the MIDI range") {
    DocumentStore store;
    const int id = store.appendChord(chord(11, "13"), 4.0, 100);
    store.setOctave(id, 1);
    CHECK(store.shiftProgressionOctave(1));  // 95 99 102 105 116
    const testing::Untouched was(store);
    store.moveChordNote(id, 4, 1);  // 128
    was.check(store);
    store.moveChordNote(id, 0, 1);  // 95 -> 107 still works
    CHECK(heard(store) == std::vector<Notes>{{99, 102, 105, 107, 116}});

    DocumentStore plain;  // at setting 0 the same chord's thirteenth does move up (104 -> 116)
    const int other = plain.appendChord(chord(11, "13"), 4.0, 100);
    plain.setOctave(other, 1);
    plain.moveChordNote(other, 4, 1);
    CHECK(heard(plain) == std::vector<Notes>{{83, 87, 90, 93, 116}});
}

TEST_CASE("moveChordNote: the top of the MIDI range counts from the notes voice leading chose") {
    const Chord b13 = chord(11, "13");
    DocumentStore store;
    const int first = store.appendChord(b13, 4.0, 100);
    const int second = store.appendChord(b13, 4.0, 100);
    store.setOctave(first, 1);  // 83 87 90 93 104, and Smooth puts the second chord, automatic, there with it
    store.setVoiceLeading(VoiceLeading::Smooth);
    REQUIRE(store.shiftProgressionOctave(1));
    const Notes chosen{95, 99, 102, 105, 116};
    REQUIRE(heard(store) == std::vector<Notes>{chosen, chosen});
    // Its stored inversion and octave alone would give an octave less, where the thirteenth has room to move up.
    const ChordEvent stored = store.doc().events[1];
    REQUIRE(stored == ChordEvent{second, b13, 4.0, 100});
    REQUIRE(shiftedVoicing(voicing(b13, stored.inversion, stored.octave), 1) == Notes{83, 87, 90, 93, 104});

    const testing::Untouched was(store);
    store.moveChordNote(second, 4, 1);  // 116 -> 128
    was.check(store);
    store.moveChordNote(second, 0, 1);  // 95 -> 107 still works
    CHECK(store.doc().events[1] == ChordEvent{second, b13, 4.0, 100, 0, 1, true, ToneMoves{1}});
    CHECK(heard(store) == std::vector<Notes>{chosen, {99, 102, 105, 107, 116}});
}

TEST_CASE("moveChordNote: moving down the note that kept a chord from the setting lets the chord take it") {
    // An accepted corner (design O5), pinned so it is a decision and not an accident.
    DocumentStore store;
    const int id = store.appendChord(chord(11, "13"), 4.0, 100);
    CHECK(store.shiftProgressionOctave(1));
    CHECK(store.shiftProgressionOctave(1));
    store.setOctave(id, 1);  // 83 87 90 93 104 takes one octave of the two
    CHECK(heard(store) == std::vector<Notes>{{95, 99, 102, 105, 116}});
    store.moveChordNote(id, 4, -1);                                        // 83 87 90 92 93 takes both
    CHECK(heard(store) == std::vector<Notes>{{107, 111, 114, 116, 117}});  // the moved note is where it was
    const testing::Untouched was(store);
    store.moveChordNote(id, 4, 1);   // 128: it cannot go back up by itself...
    store.moveChordNote(id, 4, -1);  // ...and is already an octave down
    was.check(store);
    DocumentStore viaUndo = store;  // the ways out: undo, Auto voicing
    CHECK(viaUndo.undo());
    CHECK(heard(viaUndo) == std::vector<Notes>{{95, 99, 102, 105, 116}});
    store.resetVoicing(id);
    CHECK(heard(store) == std::vector<Notes>{{95, 99, 102, 105, 116}});  // 71 75 78 81 92, two octaves up
}

// --- Voice leading (undoable: it changes the compiled progression) ----------------------------

TEST_CASE("setVoiceLeading: each mode change is one undo step and the same mode preserves redo") {
    DocumentStore store;
    CHECK(store.doc().voiceLeading == VoiceLeading::Off);
    store.setVoiceLeading(VoiceLeading::Off);
    CHECK_FALSE(store.undo());

    store.setVoiceLeading(VoiceLeading::Smooth);
    store.setVoiceLeading(VoiceLeading::Contrary);
    CHECK(store.doc().voiceLeading == VoiceLeading::Contrary);
    store.setVoiceLeading(VoiceLeading::Contrary);
    REQUIRE(store.undo());
    CHECK(store.doc().voiceLeading == VoiceLeading::Smooth);
    REQUIRE(store.undo());
    CHECK(store.doc().voiceLeading == VoiceLeading::Off);
    CHECK_FALSE(store.undo());

    store.setVoiceLeading(VoiceLeading::Off);
    REQUIRE(store.redo());
    CHECK(store.doc().voiceLeading == VoiceLeading::Smooth);
    REQUIRE(store.redo());
    CHECK(store.doc().voiceLeading == VoiceLeading::Contrary);
    CHECK_FALSE(store.redo());
}

TEST_CASE("setVoiceLeading: undo and redo restore the mode across live setters") {
    DocumentStore store;
    store.setVoiceLeading(VoiceLeading::Contrary);
    store.setFollowHost(false);
    store.setProgressionLoop(false);
    REQUIRE(store.undo());
    CHECK(store.doc().voiceLeading == VoiceLeading::Off);
    CHECK_FALSE(store.doc().followHost);
    CHECK_FALSE(store.doc().progressionLoop);

    store.setMidiThru(false);
    REQUIRE(store.redo());
    CHECK(store.doc().voiceLeading == VoiceLeading::Contrary);
    CHECK_FALSE(store.doc().followHost);
    CHECK_FALSE(store.doc().progressionLoop);
    CHECK_FALSE(store.doc().midiThru);
}

TEST_CASE("setAutoVoiceLead: undoable, and the same value pushes no undo entry") {
    DocumentStore store;
    store.setAutoVoiceLead(false);  // already off
    CHECK_FALSE(store.undo());
    store.setAutoVoiceLead(true);
    CHECK(store.doc().voiceLeading == VoiceLeading::Smooth);
    store.setAutoVoiceLead(true);
    REQUIRE(store.undo());
    CHECK(store.doc().voiceLeading == VoiceLeading::Off);
    CHECK_FALSE(store.undo());
    REQUIRE(store.redo());
    CHECK(store.doc().voiceLeading == VoiceLeading::Smooth);
    CHECK_FALSE(store.redo());
}

TEST_CASE("undo / redo: voiceLeading is restored with the progression, unlike the live toggles") {
    DocumentStore store;
    store.appendChord(kC);
    store.setAutoVoiceLead(true);
    store.appendChord(kF);
    store.setFollowHost(false);

    REQUIRE(store.undo());  // the second append
    CHECK(idsOf(store) == std::vector<int>{1});
    CHECK(store.doc().voiceLeading == VoiceLeading::Smooth);
    CHECK(store.doc().followHost == false);
    REQUIRE(store.undo());  // the voice-leading mode
    CHECK(store.doc().voiceLeading == VoiceLeading::Off);
    CHECK(store.doc().followHost == false);  // live: kept
    REQUIRE(store.undo());  // the first append
    CHECK(store.doc().events.empty());
    CHECK_FALSE(store.undo());
    REQUIRE(store.redo());
    REQUIRE(store.redo());
    CHECK(store.doc().voiceLeading == VoiceLeading::Smooth);
    REQUIRE(store.redo());
    CHECK(idsOf(store) == std::vector<int>{1, 2});
    CHECK(store.doc().followHost == false);
}

// --- Feel and meter (undoable document fields) ------------------------------------------------

TEST_CASE("Document: feel and meter default to block, off, medium, off and 4/4") {
    Document doc;
    CHECK(doc.feel.rhythm == Rhythm::Block);
    CHECK(doc.feel.strum == Strum::Off);
    CHECK(doc.feel.speed == StrumSpeed::Medium);
    CHECK(doc.feel.humanise == Humanise::Off);
    CHECK(doc.feel.pattern == ArpPattern::Up);
    CHECK(doc.feel.rate == ArpRate::Subdivision);
    CHECK(doc.feel.range == ArpRange::One);
    CHECK(doc.meter.num == 4);
    CHECK(doc.meter.den == 4);
}

TEST_CASE("Document ==: each feel and meter field makes documents unequal") {
    Document a;
    Document b;
    CHECK(a == b);
    b.feel.rhythm = Rhythm::Arpeggio;
    CHECK(a != b);
    b = a;
    b.feel.pattern = ArpPattern::Alberti;
    CHECK(a != b);
    b = a;
    b.feel.rate = ArpRate::Half;
    CHECK(a != b);
    b = a;
    b.feel.range = ArpRange::Two;
    CHECK(a != b);
    b = a;
    b.feel.strum = Strum::DownUp;
    CHECK(a != b);
    b = a;
    b.feel.speed = StrumSpeed::Loose;
    CHECK(a != b);
    b = a;
    b.feel.humanise = Humanise::Heavy;
    CHECK(a != b);
    b = a;
    b.meter.num = 3;
    CHECK(a != b);
    b = a;
    b.meter.den = 8;
    CHECK(a != b);
    b = a;
    b.newChordBeats = 2.0;
    CHECK(a != b);
}

TEST_CASE("setFeel: one undo step, undo and redo restore, an equal value pushes nothing") {
    DocumentStore store;
    store.setFeel(Feel{});  // already the default
    CHECK_FALSE(store.undo());
    Feel feel;
    feel.rhythm = Rhythm::Pulse;
    feel.strum = Strum::Down;
    feel.speed = StrumSpeed::Tight;
    feel.humanise = Humanise::Light;
    store.setFeel(feel);
    CHECK(store.doc().feel == feel);
    store.setFeel(feel);  // equal: nothing
    REQUIRE(store.undo());
    CHECK(store.doc().feel == Feel{});
    CHECK_FALSE(store.undo());
    REQUIRE(store.redo());
    CHECK(store.doc().feel == feel);
    CHECK_FALSE(store.redo());
}

TEST_CASE("DocumentStore::setFeel: each arpeggio field alone is one undoable step") {
    DocumentStore store;
    const Feel start = store.doc().feel;
    Feel f = start;
    f.pattern = ArpPattern::Alberti;
    store.setFeel(f);
    f.rate = ArpRate::Half;
    store.setFeel(f);
    f.range = ArpRange::Two;
    store.setFeel(f);
    store.setFeel(f);  // equal: no step
    CHECK(store.doc().feel == f);
    store.undo();
    CHECK(store.doc().feel.range == ArpRange::One);
    CHECK(store.doc().feel.rate == ArpRate::Half);
    store.undo();
    CHECK(store.doc().feel.rate == ArpRate::Subdivision);
    CHECK(store.doc().feel.pattern == ArpPattern::Alberti);
    store.undo();
    CHECK(store.doc().feel == start);
    store.redo();
    store.redo();
    store.redo();
    CHECK(store.doc().feel == f);
    CHECK_FALSE(store.redo());  // the equal setFeel pushed nothing
}

TEST_CASE("setMeter: one undo step, undo and redo restore, an equal value pushes nothing") {
    DocumentStore store;
    store.setMeter(Meter{4, 4});  // already the default
    CHECK_FALSE(store.undo());
    store.setMeter(Meter{7, 8});
    CHECK(store.doc().meter == Meter{7, 8});
    store.setMeter(Meter{7, 8});  // equal: nothing
    REQUIRE(store.undo());
    CHECK(store.doc().meter == Meter{4, 4});
    CHECK_FALSE(store.undo());
    REQUIRE(store.redo());
    CHECK(store.doc().meter == Meter{7, 8});
    CHECK_FALSE(store.redo());
}

TEST_CASE("undo: feel and meter are restored with the progression, not kept like live state") {
    DocumentStore store;
    store.appendChord(kC);
    Feel feel;
    feel.rhythm = Rhythm::Offbeats;
    store.setFeel(feel);
    store.setMeter(Meter{6, 8});
    store.setFollowHost(false);
    REQUIRE(store.undo());  // the meter
    CHECK(store.doc().meter == Meter{4, 4});
    CHECK(store.doc().feel == feel);
    CHECK(store.doc().followHost == false);  // live: kept
    REQUIRE(store.undo());  // the feel
    CHECK(store.doc().feel == Feel{});
    REQUIRE(store.redo());
    REQUIRE(store.redo());
    CHECK(store.doc().feel == feel);
    CHECK(store.doc().meter == Meter{6, 8});
}

// --- moveChord -------------------------------------------------------------------------

TEST_CASE("moveChord: moving the last chord to the front gives order 3, 1, 2") {
    DocumentStore store = threeChords();
    store.moveChord(3, 0);
    CHECK(idsOf(store) == std::vector<int>{3, 1, 2});
    CHECK(store.doc().events[0].chord == kG);
    CHECK(startsOf(store) == std::vector<double>{0.0, 4.0, 8.0, 12.0});
}

TEST_CASE("moveChord: an index past the end clamps to the last position") {
    DocumentStore store = threeChords();
    store.moveChord(1, 99);
    CHECK(idsOf(store) == std::vector<int>{2, 3, 1});
}

TEST_CASE("moveChord: a negative index clamps to the first position") {
    DocumentStore store = threeChords();
    store.moveChord(2, -5);
    CHECK(idsOf(store) == std::vector<int>{2, 1, 3});
}

TEST_CASE("moveChord: moving forward and backward within the sequence") {
    DocumentStore store = threeChords();
    store.moveChord(1, 1);
    CHECK(idsOf(store) == std::vector<int>{2, 1, 3});
    store.moveChord(3, 1);
    CHECK(idsOf(store) == std::vector<int>{2, 3, 1});
    store.moveChord(1, 0);
    CHECK(idsOf(store) == std::vector<int>{1, 2, 3});
}

TEST_CASE("moveChord: unknown id is a no-op with no undo entry") {
    DocumentStore store = threeChords();
    const Document before = store.doc();
    store.moveChord(7, 0);
    store.moveChord(0, 1);
    store.moveChord(-1, 2);
    CHECK(store.doc() == before);
    REQUIRE(store.undo());  // pops the third append, not a phantom move
    CHECK(idsOf(store) == std::vector<int>{1, 2});
}

TEST_CASE("moveChord: moving a chord to its current index pushes no undo entry") {
    DocumentStore store = threeChords();
    store.moveChord(2, 1);
    store.moveChord(3, 99);  // clamps to 2, where it already is
    store.moveChord(1, -1);  // clamps to 0, where it already is
    CHECK(idsOf(store) == std::vector<int>{1, 2, 3});
    REQUIRE(store.undo());  // pops the third append, not a phantom move
    CHECK(idsOf(store) == std::vector<int>{1, 2});
}

TEST_CASE("moveChord: on an empty document any id is unknown and nothing is pushed") {
    DocumentStore store;
    store.moveChord(1, 0);
    CHECK(store.doc().events.empty());
    CHECK_FALSE(store.undo());
}

// --- removeChord -----------------------------------------------------------------------

TEST_CASE("removeChord: removing the middle chord closes the gap") {
    DocumentStore store = threeChords();
    store.removeChord(2);
    CHECK(store.doc().events.size() == 2);
    CHECK(idsOf(store) == std::vector<int>{1, 3});
    CHECK(startsOf(store) == std::vector<double>{0.0, 4.0, 8.0});
    CHECK(store.doc().endBeat() == 8.0);
}

TEST_CASE("removeChord: removing every chord leaves an empty document") {
    DocumentStore store = threeChords();
    store.removeChord(1);
    store.removeChord(3);
    store.removeChord(2);
    CHECK(store.doc().events.empty());
    CHECK(store.doc().endBeat() == 0.0);
}

TEST_CASE("removeChord: unknown id is a no-op with no undo entry") {
    DocumentStore store = threeChords();
    const Document before = store.doc();
    store.removeChord(2);
    store.removeChord(2);  // already gone
    store.removeChord(0);
    store.removeChord(-1);
    CHECK(idsOf(store) == std::vector<int>{1, 3});
    REQUIRE(store.undo());  // the real remove
    CHECK(store.doc() == before);
    REQUIRE(store.undo());  // pops the third append, not a phantom remove
    CHECK(idsOf(store) == std::vector<int>{1, 2});
}

// --- Project key (undoable) --------------------------------------------------------------

TEST_CASE("setProjectKey: sets the project key, takes a home browse along, and is undoable") {
    DocumentStore store;  // browsing C Ionian, the project key: home
    store.setProjectKey(key('G', 0, Mode::Mixolydian));
    CHECK(store.doc().projectKey == key('G', 0, Mode::Mixolydian));
    CHECK(store.doc().browsedKey == key('G', 0, Mode::Mixolydian));  // home follows
    store.setProjectKey(key('A', 0, Mode::Aeolian));
    CHECK(store.doc().browsedKey == key('A', 0, Mode::Aeolian));
    REQUIRE(store.undo());
    CHECK(store.doc().projectKey == key('G', 0, Mode::Mixolydian));
    REQUIRE(store.undo());
    CHECK(store.doc().projectKey == key('C', 0, Mode::Ionian));
    CHECK_FALSE(store.undo());
    REQUIRE(store.redo());
    CHECK(store.doc().projectKey == key('G', 0, Mode::Mixolydian));

    // Browsing another key: the project key changes alone.
    store.setBrowsedKey(key('E', -1, Mode::Aeolian));
    store.setProjectKey(key('D', 0, Mode::Dorian));
    CHECK(store.doc().projectKey == key('D', 0, Mode::Dorian));
    CHECK(store.doc().browsedKey == key('E', -1, Mode::Aeolian));
}

TEST_CASE("setProjectKey: the same key pushes no undo entry") {
    DocumentStore store;
    store.setProjectKey(key('C', 0, Mode::Ionian));
    CHECK_FALSE(store.undo());
    store.setProjectKey(key('D', 0, Mode::Dorian));
    store.setProjectKey(key('D', 0, Mode::Dorian));
    REQUIRE(store.undo());
    CHECK(store.doc().projectKey == key('C', 0, Mode::Ionian));
    CHECK_FALSE(store.undo());
}

// --- Live state: browsed key and toggles (never undoable) --------------------------------

TEST_CASE("setBrowsedKey: sets the browsed key only and never pushes history") {
    DocumentStore store;
    store.setBrowsedKey(key('E', -1, Mode::Aeolian));
    CHECK(store.doc().browsedKey == key('E', -1, Mode::Aeolian));
    CHECK(store.doc().projectKey == key('C', 0, Mode::Ionian));
    CHECK_FALSE(store.undo());
    store.setBrowsedKey(key('F', +1, Mode::Locrian));
    CHECK(store.doc().browsedKey == key('F', +1, Mode::Locrian));
    CHECK_FALSE(store.undo());
    CHECK_FALSE(store.redo());
}

TEST_CASE("setProgressionLoop / setFollowHost: toggle independently and never push history") {
    DocumentStore store;
    store.setProgressionLoop(false);
    CHECK(store.doc().progressionLoop == false);
    CHECK(store.doc().followHost == true);
    CHECK_FALSE(store.undo());
    store.setFollowHost(false);
    CHECK(store.doc().followHost == false);
    CHECK(store.doc().progressionLoop == false);
    CHECK_FALSE(store.undo());
    store.setProgressionLoop(true);
    store.setFollowHost(true);
    CHECK(store.doc().progressionLoop == true);
    CHECK(store.doc().followHost == true);
    CHECK_FALSE(store.undo());
    CHECK_FALSE(store.redo());
}

TEST_CASE("setMidiThru: live state: defaults on, never pushes history, survives undo and redo") {
    DocumentStore store;
    CHECK(store.doc().midiThru == true);
    store.setMidiThru(false);
    CHECK(store.doc().midiThru == false);
    CHECK_FALSE(store.undo());  // no history was pushed
    CHECK_FALSE(store.redo());

    store.appendChord(kC);
    store.setMidiThru(true);
    store.appendChord(kF);
    store.setMidiThru(false);
    REQUIRE(store.undo());  // the second append
    CHECK(store.doc().events.size() == 1);
    CHECK(store.doc().midiThru == false);  // live: kept
    REQUIRE(store.redo());
    CHECK(store.doc().events.size() == 2);
    CHECK(store.doc().midiThru == false);
    store.setMidiThru(true);
    REQUIRE(store.undo());
    REQUIRE(store.undo());
    CHECK(store.doc().midiThru == true);
    REQUIRE(store.redo());
    CHECK(store.doc().midiThru == true);
}

TEST_CASE("snapNewChordBeats: the nearest quarter beat, halves away from zero, inside 0.25..64") {
    CHECK(snapNewChordBeats(1.5) == 1.5);
    CHECK(snapNewChordBeats(1.3) == 1.25);
    CHECK(snapNewChordBeats(1.375) == 1.5);
    CHECK(snapNewChordBeats(1.125) == 1.25);
    CHECK(snapNewChordBeats(0.1) == 0.25);
    CHECK(snapNewChordBeats(0.0) == 0.25);
    CHECK(snapNewChordBeats(-3.0) == 0.25);
    CHECK(snapNewChordBeats(63.9) == 64.0);
    CHECK(snapNewChordBeats(100.0) == 64.0);
}

TEST_CASE("setNewChordLength: live state on the quarter-beat grid; nullopt is one bar of the meter; no history") {
    DocumentStore store;
    CHECK_FALSE(store.doc().newChordBeats.has_value());
    CHECK(store.doc().newChordLength() == 4.0);
    store.setNewChordLength(1.5);
    CHECK(store.doc().newChordBeats == std::optional<double>(1.5));
    CHECK(store.doc().newChordLength() == 1.5);
    store.setNewChordLength(1.3);
    CHECK(store.doc().newChordBeats == std::optional<double>(1.25));
    store.setNewChordLength(1.375);
    CHECK(store.doc().newChordBeats == std::optional<double>(1.5));
    store.setNewChordLength(0.1);
    CHECK(store.doc().newChordBeats == std::optional<double>(0.25));
    store.setNewChordLength(100.0);
    CHECK(store.doc().newChordBeats == std::optional<double>(64.0));
    store.setNewChordLength(kNaN);  // no-op
    store.setNewChordLength(kInf);
    CHECK(store.doc().newChordBeats == std::optional<double>(64.0));
    CHECK_FALSE(store.undo());  // never history
    store.setNewChordLength(std::nullopt);
    CHECK_FALSE(store.doc().newChordBeats.has_value());
}

TEST_CASE("setNewChordLength: kept by undo and redo; a meter change moves only the one-bar default") {
    DocumentStore store;
    store.setNewChordLength(0.5);
    store.appendChord(kC);
    store.setMeter(Meter{3, 4});
    store.setNewChordLength(0.75);
    REQUIRE(store.undo());  // the meter
    CHECK(store.doc().newChordBeats == std::optional<double>(0.75));
    REQUIRE(store.redo());
    CHECK(store.doc().newChordBeats == std::optional<double>(0.75));
    CHECK(store.doc().newChordLength() == 0.75);
    store.setNewChordLength(std::nullopt);
    CHECK(store.doc().newChordLength() == 3.0);  // one bar of 3/4
    store.setMeter(Meter{7, 8});
    CHECK(store.doc().newChordLength() == 3.5);
    CHECK_FALSE(store.doc().newChordBeats.has_value());
}

TEST_CASE("appendChord and insertChords: a chord without a length takes the new-chord length; a given one wins") {
    DocumentStore store;
    store.setNewChordLength(1.5);
    store.appendChord(kC);
    store.appendChord(kF, 2.0);
    store.insertChords(2, {spec(kG), spec(kC, 0.5)});
    CHECK(lengthsOf(store) == std::vector<double>{1.5, 2.0, 1.5, 0.5});
    store.setNewChordLength(std::nullopt);
    store.appendChord(kF);
    CHECK(store.doc().events.back().lengthBeats == 4.0);
}

TEST_CASE("setRelationMode: live state: every mode sticks, never pushes history, survives undo and redo") {
    DocumentStore store;
    for (const RelationMode mode : {RelationMode::Off, RelationMode::CommonTones, RelationMode::VoiceLeading,
                                    RelationMode::Function, RelationMode::Blend}) {
        store.setRelationMode(mode);
        CHECK(store.doc().relationMode == mode);
        CHECK_FALSE(store.undo());
    }

    store.appendChord(kC);
    store.setRelationMode(RelationMode::Function);
    store.appendChord(kF);
    store.setRelationMode(RelationMode::CommonTones);
    REQUIRE(store.undo());  // the second append
    CHECK(idsOf(store) == std::vector<int>{1});
    CHECK(store.doc().relationMode == RelationMode::CommonTones);  // live: kept, not rolled back to Function
    REQUIRE(store.undo());
    CHECK(store.doc().events.empty());
    CHECK(store.doc().relationMode == RelationMode::CommonTones);
    store.setRelationMode(RelationMode::Off);  // a change while undone...
    REQUIRE(store.redo());                     // ...leaves the redo stack intact and is kept across it
    REQUIRE(store.redo());
    CHECK(idsOf(store) == std::vector<int>{1, 2});
    CHECK(store.doc().relationMode == RelationMode::Off);
    CHECK_FALSE(store.redo());
}

TEST_CASE("setSelectedEvent: live state: selects an event, kNoEventId clears, an unknown id is a no-op, no history") {
    DocumentStore store = threeChords();
    CHECK(store.selectedEventId() == 3);  // the last append selected its chord
    store.setSelectedEvent(2);
    CHECK(store.selectedEventId() == 2);
    store.setSelectedEvent(99);  // nothing to select: the selection stays
    CHECK(store.selectedEventId() == 2);
    store.setSelectedEvent(0);
    CHECK(store.selectedEventId() == 2);
    store.setSelectedEvent(3);
    CHECK(store.selectedEventId() == 3);
    store.setSelectedEvent(kNoEventId);
    CHECK(store.selectedEventId() == kNoEventId);
    store.setSelectedEvent(1);
    CHECK(store.selectedEventId() == 1);

    // Live state: the three appends are the whole history, and undoing them does not restore a selection.
    REQUIRE(store.undo());
    CHECK(store.selectedEventId() == 1);
    REQUIRE(store.undo());
    REQUIRE(store.undo());
    CHECK_FALSE(store.undo());
    CHECK(store.selectedEventId() == kNoEventId);  // event 1 is gone
    REQUIRE(store.redo());
    CHECK(store.selectedEventId() == kNoEventId);  // and does not come back selected
}

TEST_CASE("appendChord: the new chord becomes the selection; an undo of the append clears it") {
    DocumentStore store;
    CHECK(store.selectedEventId() == kNoEventId);
    REQUIRE(store.appendChord(kC) == 1);
    CHECK(store.selectedEventId() == 1);
    REQUIRE(store.appendChord(kF) == 2);
    CHECK(store.selectedEventId() == 2);
    store.setSelectedEvent(1);
    REQUIRE(store.appendChord(kG) == 3);  // whatever was selected before
    CHECK(store.selectedEventId() == 3);
    REQUIRE(store.undo());
    CHECK(store.selectedEventId() == kNoEventId);  // event 3 is gone
    REQUIRE(store.redo());
    CHECK(store.selectedEventId() == kNoEventId);  // live state: a redo does not reselect it
    // A refused append leaves the selection alone.
    store.setSelectedEvent(2);
    CHECK(store.appendChord(kC, kNaN) == kNoEventId);
    CHECK(store.selectedEventId() == 2);
}

TEST_CASE("selectedEventId: kept across edits, undo and redo while the event exists; cleared the moment it goes") {
    DocumentStore store = threeChords();
    store.setSelectedEvent(2);
    store.setLength(2, 1.0);
    store.moveChord(2, 0);
    store.setProjectKey(key('G', 0, Mode::Ionian));
    CHECK(store.selectedEventId() == 2);
    REQUIRE(store.undo());
    REQUIRE(store.undo());
    CHECK(store.selectedEventId() == 2);
    REQUIRE(store.redo());
    CHECK(store.selectedEventId() == 2);

    store.removeChord(2);
    CHECK(store.selectedEventId() == kNoEventId);
    REQUIRE(store.undo());  // the chord is back, the selection is not
    CHECK(store.findIndex(2) >= 0);
    CHECK(store.selectedEventId() == kNoEventId);

    store.setSelectedEvent(3);
    store.removeChord(1);  // another chord: the selection survives
    CHECK(store.selectedEventId() == 3);
    REQUIRE(store.undo());
    REQUIRE(store.undo());  // the removal of 1, then the move: event 3 is there throughout
    CHECK(store.selectedEventId() == 3);
}

TEST_CASE("replace: clears the selection, even when the new document has an event with the same id") {
    DocumentStore store = threeChords();
    store.setSelectedEvent(2);
    Document doc;
    doc.events.push_back(ChordEvent{2, kC, 4.0, 100});
    store.replace(doc, 3);
    CHECK(store.selectedEventId() == kNoEventId);
    store.setSelectedEvent(2);
    CHECK(store.selectedEventId() == 2);
}

namespace {

/// The store's selection, in strip order.
std::vector<int> selectionOf(const DocumentStore& store) {
    return store.selectedEventIds();
}

/// A store holding C (1), F (2), G7 (3), C (4), four beats each.
DocumentStore fourChords() {
    DocumentStore store = threeChords();
    store.appendChord(kC, 4.0, 100);
    return store;
}

}  // namespace

TEST_CASE("setSelectedEvents: unknown ids dropped, repeats collapsed, strip order, the anchor or the last") {
    DocumentStore store = fourChords();
    store.setSelectedEvents({99, 3, 1, 3}, 1);
    CHECK(selectionOf(store) == std::vector<int>{1, 3});
    CHECK(store.selectedEventId() == 1);
    store.setSelectedEvents({4, 2});  // no anchor: the last in strip order
    CHECK(selectionOf(store) == std::vector<int>{2, 4});
    CHECK(store.selectedEventId() == 4);
    store.setSelectedEvents({4, 2}, 3);  // an anchor that is not selected: the last
    CHECK(store.selectedEventId() == 4);
    store.setSelectedEvents({98, 99}, 98);  // nothing that exists: cleared
    CHECK(selectionOf(store).empty());
    CHECK(store.selectedEventId() == kNoEventId);
    store.setSelectedEvents({2}, kNoEventId);
    CHECK(selectionOf(store) == std::vector<int>{2});
    CHECK(store.selectedEventId() == 2);
    store.setSelectedEvents({});
    CHECK(selectionOf(store).empty());
    CHECK(store.selectedEventId() == kNoEventId);
}

TEST_CASE("setSelectedEvent: one block alone after a multi-selection; selection calls never push history") {
    DocumentStore store = fourChords();
    store.setSelectedEvents({1, 2, 3}, 2);
    store.setSelectedEvent(4);
    CHECK(selectionOf(store) == std::vector<int>{4});
    CHECK(store.selectedEventId() == 4);
    store.setSelectedEvents({1, 2, 3}, 2);
    store.setSelectedEvent(99);  // unknown: the selection stays
    CHECK(selectionOf(store) == std::vector<int>{1, 2, 3});
    CHECK(store.selectedEventId() == 2);
    store.setSelectedEvent(kNoEventId);
    CHECK(selectionOf(store).empty());
    for (int i = 0; i < 4; ++i) {
        REQUIRE(store.undo());  // the four appends are the whole history
    }
    CHECK_FALSE(store.undo());
}

TEST_CASE("selection: a removed block leaves it; a removed anchor moves to the next selected block, else the one before") {
    DocumentStore store = fourChords();
    store.setSelectedEvents({1, 2, 4}, 2);
    store.removeChord(2);
    CHECK(selectionOf(store) == std::vector<int>{1, 4});
    CHECK(store.selectedEventId() == 4);  // the next selected block
    store.removeChord(4);
    CHECK(selectionOf(store) == std::vector<int>{1});
    CHECK(store.selectedEventId() == 1);  // none after it: the one before
    store.setSelectedEvents({1, 3}, 1);
    store.removeChord(3);  // not the anchor
    CHECK(selectionOf(store) == std::vector<int>{1});
    CHECK(store.selectedEventId() == 1);
    store.removeChord(1);
    CHECK(selectionOf(store).empty());
    CHECK(store.selectedEventId() == kNoEventId);
}

TEST_CASE("selection: removeChords drops every removed block at once") {
    DocumentStore store = fourChords();
    store.setSelectedEvents({1, 2, 3}, 2);
    store.removeChords({2, 3});
    CHECK(selectionOf(store) == std::vector<int>{1});
    CHECK(store.selectedEventId() == 1);  // 3, after the anchor, went too
}

TEST_CASE("selection: undo and redo keep what exists and never restore; a move keeps strip order") {
    DocumentStore store = threeChords();
    REQUIRE(store.appendChord(kC) == 4);
    store.setSelectedEvents({3, 4}, 4);
    REQUIRE(store.undo());  // event 4 is gone
    CHECK(selectionOf(store) == std::vector<int>{3});
    CHECK(store.selectedEventId() == 3);
    REQUIRE(store.redo());  // back, not reselected
    CHECK(selectionOf(store) == std::vector<int>{3});
    store.setSelectedEvents({1, 3}, 3);
    store.moveChord(3, 0);
    CHECK(idsOf(store) == std::vector<int>{3, 1, 2, 4});
    CHECK(selectionOf(store) == std::vector<int>{3, 1});
    CHECK(store.selectedEventId() == 3);
    REQUIRE(store.undo());  // the move: the order is back
    CHECK(selectionOf(store) == std::vector<int>{1, 3});
}

TEST_CASE("selection: appendChord selects the new chord alone; insertChords every inserted chord, the last the anchor") {
    DocumentStore store = threeChords();
    store.setSelectedEvents({1, 2}, 1);
    REQUIRE(store.appendChord(kF) == 4);
    CHECK(selectionOf(store) == std::vector<int>{4});
    CHECK(store.selectedEventId() == 4);
    CHECK(store.insertChords(1, {spec(kG, 1.0), spec(kC, 1.0)}) == std::vector<int>{5, 6});
    CHECK(selectionOf(store) == std::vector<int>{5, 6});
    CHECK(store.selectedEventId() == 6);
    CHECK(store.insertChords(0, {spec(kC, kNaN)}).empty());  // a refused insert leaves the selection alone
    CHECK(selectionOf(store) == std::vector<int>{5, 6});
    REQUIRE(store.undo());  // the insert: both gone
    CHECK(selectionOf(store).empty());
    CHECK(store.selectedEventId() == kNoEventId);
}

TEST_CASE("replace: clears a multi-selection") {
    DocumentStore store = fourChords();
    store.setSelectedEvents({1, 2, 3});
    store.replace(Document{}, 5);
    CHECK(selectionOf(store).empty());
    CHECK(store.selectedEventId() == kNoEventId);
}

TEST_CASE("undo: browsing between two appends keeps the browsed key while the append is undone") {
    DocumentStore store;
    store.appendChord(kC);
    store.setBrowsedKey(key('E', -1, Mode::Aeolian));
    store.appendChord(kF);
    store.setBrowsedKey(key('F', +1, Mode::Locrian));

    REQUIRE(store.undo());
    CHECK(idsOf(store) == std::vector<int>{1});
    CHECK(store.doc().browsedKey == key('F', +1, Mode::Locrian));
    REQUIRE(store.undo());
    CHECK(store.doc().events.empty());
    CHECK(store.doc().browsedKey == key('F', +1, Mode::Locrian));
    CHECK_FALSE(store.undo());

    REQUIRE(store.redo());
    CHECK(idsOf(store) == std::vector<int>{1});
    CHECK(store.doc().browsedKey == key('F', +1, Mode::Locrian));
    REQUIRE(store.redo());
    CHECK(idsOf(store) == std::vector<int>{1, 2});
    CHECK(store.doc().browsedKey == key('F', +1, Mode::Locrian));
}

TEST_CASE("undo: toggling between two appends keeps the toggles while the append is undone") {
    DocumentStore store;
    store.appendChord(kC);
    store.setProgressionLoop(false);
    store.appendChord(kF);
    store.setFollowHost(false);

    REQUIRE(store.undo());
    CHECK(idsOf(store) == std::vector<int>{1});
    CHECK(store.doc().progressionLoop == false);
    CHECK(store.doc().followHost == false);
    REQUIRE(store.undo());
    CHECK(store.doc().events.empty());
    CHECK(store.doc().progressionLoop == false);
    CHECK(store.doc().followHost == false);
    CHECK_FALSE(store.undo());

    store.setProgressionLoop(true);  // live changes while undone...
    REQUIRE(store.redo());           // ...are kept across redo too
    CHECK(idsOf(store) == std::vector<int>{1});
    CHECK(store.doc().progressionLoop == true);
    CHECK(store.doc().followHost == false);
}

TEST_CASE("undo / redo: the project key is restored while the live state is kept") {
    DocumentStore store;
    store.setProjectKey(key('D', 0, Mode::Dorian));
    store.setBrowsedKey(key('A', 0, Mode::Aeolian));
    store.setProgressionLoop(false);
    REQUIRE(store.undo());
    CHECK(store.doc().projectKey == key('C', 0, Mode::Ionian));
    CHECK(store.doc().browsedKey == key('A', 0, Mode::Aeolian));
    CHECK(store.doc().progressionLoop == false);
    REQUIRE(store.redo());
    CHECK(store.doc().projectKey == key('D', 0, Mode::Dorian));
    CHECK(store.doc().browsedKey == key('A', 0, Mode::Aeolian));
    CHECK(store.doc().progressionLoop == false);
}

TEST_CASE("undo / redo: a browsed key that is the project key follows the key they restore") {
    DocumentStore store;  // C Ionian, browsing C Ionian: home
    store.setProjectKey(key('G', 0, Mode::Ionian));  // home follows: G Ionian, browsing G Ionian
    REQUIRE(store.undo());
    CHECK(store.doc().projectKey == key('C', 0, Mode::Ionian));
    CHECK(store.doc().browsedKey == key('C', 0, Mode::Ionian));  // still home, not left on G
    REQUIRE(store.redo());
    CHECK(store.doc().projectKey == key('G', 0, Mode::Ionian));
    CHECK(store.doc().browsedKey == key('G', 0, Mode::Ionian));

    // A mode-only change is a key change too.
    store.setProjectKey(key('G', 0, Mode::Aeolian));
    CHECK(store.doc().browsedKey == key('G', 0, Mode::Aeolian));
    REQUIRE(store.undo());
    CHECK(store.doc().projectKey == key('G', 0, Mode::Ionian));
    CHECK(store.doc().browsedKey == key('G', 0, Mode::Ionian));

    // Browsing elsewhere is kept as it is, whatever key the undo restores.
    store.setBrowsedKey(key('D', 0, Mode::Dorian));
    REQUIRE(store.undo());
    CHECK(store.doc().projectKey == key('C', 0, Mode::Ionian));
    CHECK(store.doc().browsedKey == key('D', 0, Mode::Dorian));

    // An undo that restores the same key leaves a home browse home.
    store.setBrowsedKey(key('C', 0, Mode::Ionian));
    store.appendChord(kC);
    REQUIRE(store.undo());
    CHECK(store.doc().events.empty());
    CHECK(store.doc().browsedKey == key('C', 0, Mode::Ionian));
}

TEST_CASE("undo / redo: the redo stack survives a browse and a toggle") {
    DocumentStore store;
    store.appendChord(kC);
    store.appendChord(kF);
    REQUIRE(store.undo());
    store.setBrowsedKey(key('B', -1, Mode::Lydian));
    store.setProgressionLoop(false);
    store.setFollowHost(false);
    REQUIRE(store.redo());
    CHECK(idsOf(store) == std::vector<int>{1, 2});
    CHECK(store.doc().browsedKey == key('B', -1, Mode::Lydian));
    CHECK(store.doc().progressionLoop == false);
    CHECK(store.doc().followHost == false);
    CHECK_FALSE(store.redo());
}

// --- undo / redo -----------------------------------------------------------------------

TEST_CASE("undo / redo: return false on a fresh store") {
    DocumentStore store;
    CHECK_FALSE(store.undo());
    CHECK_FALSE(store.redo());
    CHECK(store.doc() == Document{});
}

TEST_CASE("undo / redo: every undoable operation round-trips") {
    DocumentStore store;
    checkRoundTrip(store, [](DocumentStore& s) { s.appendChord(kC, 4.0, 100); });
    checkRoundTrip(store, [](DocumentStore& s) { s.appendChord(kF, 4.0, 100); });
    checkRoundTrip(store, [](DocumentStore& s) { s.appendChord(kG, 4.0, 100); });
    checkRoundTrip(store, [](DocumentStore& s) { s.setLength(1, 2.0); });
    checkRoundTrip(store, [](DocumentStore& s) { s.setLength(2, 0.01); });
    checkRoundTrip(store, [](DocumentStore& s) { s.setLength(3, 1000.0); });
    checkRoundTrip(store, [](DocumentStore& s) { s.setVelocity(1, 300); });
    checkRoundTrip(store, [](DocumentStore& s) { s.setVelocity(2, 0); });
    checkRoundTrip(store, [](DocumentStore& s) { s.moveChord(3, 0); });
    checkRoundTrip(store, [](DocumentStore& s) { s.moveChord(1, 99); });
    checkRoundTrip(store, [](DocumentStore& s) { s.removeChord(2); });
    checkRoundTrip(store, [](DocumentStore& s) { s.setProjectKey(key('A', 0, Mode::Aeolian)); });
    checkRoundTrip(store, [](DocumentStore& s) { s.setInversion(3, 2); });
    checkRoundTrip(store, [](DocumentStore& s) { s.setInversion(1, 99); });
    checkRoundTrip(store, [](DocumentStore& s) { s.setOctave(1, -1); });
    checkRoundTrip(store, [](DocumentStore& s) { s.setOctave(3, 7); });
    checkRoundTrip(store, [](DocumentStore& s) { s.resetVoicing(1); });
    checkRoundTrip(store, [](DocumentStore& s) { s.setInversion(1, 0); });  // the flag alone changes
    checkRoundTrip(store, [](DocumentStore& s) { s.setAutoVoiceLead(true); });
    checkRoundTrip(store, [](DocumentStore& s) { s.setAutoVoiceLead(false); });
    CHECK(idsOf(store) == std::vector<int>{3, 1});
}

TEST_CASE("undo / redo: undo walks back through the whole history and redo walks forward again") {
    DocumentStore store;
    std::vector<Document> history;
    history.push_back(store.doc());
    store.appendChord(kC);
    history.push_back(store.doc());
    store.appendChord(kF);
    history.push_back(store.doc());
    store.setLength(1, 1.0);
    history.push_back(store.doc());
    store.setProjectKey(key('D', 0, Mode::Dorian));
    history.push_back(store.doc());

    for (std::size_t i = history.size() - 1; i > 0; --i) {
        REQUIRE(store.undo());
        CHECK(store.doc() == history[i - 1]);
    }
    CHECK_FALSE(store.undo());
    CHECK(store.doc() == history[0]);
    for (std::size_t i = 1; i < history.size(); ++i) {
        REQUIRE(store.redo());
        CHECK(store.doc() == history[i]);
    }
    CHECK_FALSE(store.redo());
}

TEST_CASE("undo / redo: a new undoable mutation after undo clears the redo stack") {
    DocumentStore store;
    store.appendChord(kC);
    store.appendChord(kF);
    REQUIRE(store.undo());
    store.setProjectKey(key('D', 0, Mode::Dorian));
    CHECK_FALSE(store.redo());
    CHECK(idsOf(store) == std::vector<int>{1});
    CHECK(store.doc().projectKey == key('D', 0, Mode::Dorian));
}

TEST_CASE("undo / redo: a no-op mutation after undo keeps the redo stack") {
    DocumentStore store;
    store.appendChord(kC);
    store.appendChord(kF);
    REQUIRE(store.undo());
    store.setLength(99, 1.0);                     // unknown id
    store.setProjectKey(key('C', 0, Mode::Ionian));  // same value
    store.moveChord(1, 0);                        // already there
    REQUIRE(store.redo());
    CHECK(idsOf(store) == std::vector<int>{1, 2});
}

TEST_CASE("undo: history is capped at kMaxUndoDepth, dropping the oldest snapshots") {
    DocumentStore store;
    for (int i = 0; i < 250; ++i) {
        store.appendChord(kC);
    }
    REQUIRE(store.doc().events.size() == 250);
    int undos = 0;
    while (store.undo()) {
        ++undos;
    }
    CHECK(undos == 200);
    REQUIRE(store.doc().events.size() == 50);
    CHECK(store.doc().events.front().id == 1);  // the oldest 50 appends can no longer be undone
    CHECK(store.doc().events.back().id == 50);
    int redos = 0;
    while (store.redo()) {
        ++redos;
    }
    CHECK(redos == 200);
    CHECK(store.doc().events.size() == 250);
}

// --- replace ---------------------------------------------------------------------------

TEST_CASE("replace: swaps in a document, resets the id counter and clears the whole history") {
    DocumentStore store = threeChords();
    REQUIRE(store.undo());  // one undo entry left, one redo entry

    Document doc;
    doc.projectKey = key('D', 0, Mode::Dorian);
    doc.browsedKey = key('G', 0, Mode::Ionian);
    doc.progressionLoop = false;
    doc.voiceLeading = VoiceLeading::Smooth;
    doc.events.push_back(ChordEvent{7, kC, 2.0, 90, 2, -1, true});
    doc.events.push_back(ChordEvent{5, kF, 2.0, 90, 0, 0, false});
    store.replace(doc, 8);

    CHECK(store.doc() == doc);  // live state included: replace is a load, not an edit
    CHECK(store.doc().events[0].inversion == 2);
    CHECK(store.doc().events[0].octave == -1);
    CHECK(store.doc().events[0].manualVoicing == true);
    CHECK(store.doc().events[1].manualVoicing == false);
    CHECK(store.doc().voiceLeading == VoiceLeading::Smooth);
    CHECK_FALSE(store.undo());
    CHECK_FALSE(store.redo());
    CHECK(store.appendChord(kF) == 8);
    CHECK(store.findIndex(7) == 0);
}

// --- Property test ---------------------------------------------------------------------

// The engine is seeded, but what `std::uniform_int_distribution` / `std::uniform_real_distribution` make
// of it is implementation-defined, so the exact trace differs between standard libraries. The test
// therefore checks only invariants that must hold for every trace, never specific values.
TEST_CASE("DocumentStore: 200 random operations undo to the initial document and redo back") {
    std::mt19937 rng(20261010u);
    auto randInt = [&rng](int lo, int hi) { return std::uniform_int_distribution<int>(lo, hi)(rng); };
    auto randReal = [&rng](double lo, double hi) { return std::uniform_real_distribution<double>(lo, hi)(rng); };
    const auto& types = allChordTypes();

    DocumentStore store;
    const Document initial = store.doc();

    int appends = 0;
    int rejected = 0;
    for (int i = 0; i < 200; ++i) {
        // Every argument is drawn here, in this fixed order and on every iteration regardless of the
        // operation chosen, so the trace cannot depend on the (unspecified) evaluation order of function
        // arguments or on the current document.
        const int kind = randInt(0, 20);
        const int root = randInt(0, 11);
        const std::size_t typeIndex = static_cast<std::size_t>(randInt(0, static_cast<int>(types.size()) - 1));
        const int lengthKind = randInt(0, 11);  // 10 and 11 inject non-finite lengths
        const double finiteLength = randReal(-2.0, 100.0);
        const int velocity = randInt(-10, 200);
        const int index = randInt(-3, 12);
        const bool pickExisting = randInt(0, 4) != 0;
        const int pickPosition = randInt(0, 1000);
        const int rawId = randInt(-2, 400);
        const char letter = static_cast<char>('A' + randInt(0, 6));
        const int alter = randInt(-1, 1);
        const Mode mode = static_cast<Mode>(randInt(0, kNumModes - 1));
        const bool flag = randInt(0, 1) == 1;
        const int inversion = randInt(-2, 6);
        const int octave = randInt(-3, 3);
        const int colour = randInt(-2, 10);
        const int nameNumber = randInt(0, 99);

        const Chord chord{root, &types[typeIndex]};
        const double length = lengthKind == 10 ? kNaN : lengthKind == 11 ? kInf : finiteLength;
        const Key randomKey{Tonic{letter, alter}, mode};
        const auto& events = store.doc().events;
        const auto& sections = store.doc().sections;
        const int id = (pickExisting && !events.empty())
                           ? events[static_cast<std::size_t>(pickPosition) % events.size()].id
                           : rawId;
        const int sectionId = (pickExisting && !sections.empty())
                                  ? sections[static_cast<std::size_t>(pickPosition) % sections.size()].id
                                  : rawId;
        const std::string name = nameNumber % 2 == 0 ? std::string() : "S" + std::to_string(nameNumber);

        switch (kind) {
            case 0:
            case 1:
            case 2:
            case 15:
                if (store.appendChord(chord, length, velocity) == -1) {
                    ++rejected;
                } else {
                    ++appends;
                }
                break;
            case 3:
                store.moveChord(id, index);
                break;
            case 4:
                store.setLength(id, length);
                break;
            case 5:
                store.setVelocity(id, velocity);
                break;
            case 6:
                store.removeChord(id);
                break;
            case 7:
                store.setProjectKey(randomKey);
                break;
            case 8:
                store.setBrowsedKey(randomKey);
                break;
            case 9:
                store.setProgressionLoop(flag);
                // Drawn from a value already drawn, so the seeded sequence of the walk is unchanged.
                store.setRelationMode(static_cast<RelationMode>((colour + 2) % kNumRelationModes));
                break;
            case 10:
                store.setFollowHost(flag);
                break;
            case 11:
                store.setInversion(id, inversion);
                break;
            case 12:
                store.setOctave(id, octave);
                break;
            case 13:
                store.setAutoVoiceLead(flag);
                break;
            case 14:
                store.resetVoicing(id);
                break;
            case 16:
                store.addSection(index, name);
                break;
            case 17:
                store.renameSection(sectionId, name);
                break;
            case 18:
                store.setSectionColour(sectionId, colour);
                break;
            case 19:
                store.removeSection(sectionId);
                break;
            case 20:
                store.moveSectionStart(sectionId, index);
                break;
            default:
                store.undo();  // a neutral pair: exercises undo/redo mid-history
                store.redo();
                break;
        }
    }
    REQUIRE(appends > 20);  // the seed exercised the sequence
    CHECK(rejected >= 0);
    const Document final = store.doc();
    CHECK(sectionsWellFormed(final));

    // Every event's id is unique and the sequence is well formed.
    {
        std::vector<int> seen;
        for (const ChordEvent& e : final.events) {
            CHECK(e.id >= 1);
            for (const int s : seen) {
                CHECK(s != e.id);
            }
            seen.push_back(e.id);
            CHECK(e.lengthBeats >= kMinLengthBeats);
            CHECK(e.lengthBeats <= kMaxLengthBeats);
            CHECK(e.velocity >= 1);
            CHECK(e.velocity <= 127);
            CHECK(e.inversion >= 0);
            CHECK(e.inversion < inversionCount(e.chord));
            CHECK(e.octave >= kMinVoicingOctave);
            CHECK(e.octave <= kMaxVoicingOctave);
            // Non-manual implies the default voicing only because this walk never transposes (a transpose
            // moves the stored octave of non-manual chords).
            if (!e.manualVoicing) {  // what the store's own operations maintain
                CHECK(e.inversion == 0);
                CHECK(e.octave == 0);
            }
        }
    }

    // At most 200 snapshots were pushed, so the cap never truncates this history. The live state is kept
    // through it all, except that a browsed key equal to the project key follows the key each step restores
    // (keepLiveState); `browsed` applies that rule from the outside.
    Key browsed = final.browsedKey;
    int undos = 0;
    for (;;) {
        const Key project = store.doc().projectKey;
        if (!store.undo()) {
            break;
        }
        ++undos;
        if (browsed == project) {
            browsed = store.doc().projectKey;
        }
    }
    CHECK(undos > 0);
    CHECK(undos <= 200);
    CHECK(sameUndoableState(store.doc(), initial));  // progression, sections, key and auto flag unwound
    Document expectedLive = final;
    expectedLive.browsedKey = browsed;
    CHECK(sameLiveState(store.doc(), expectedLive));  // toggles kept; the browse followed home if it was home

    int redos = 0;
    for (;;) {
        const Key project = store.doc().projectKey;
        if (!store.redo()) {
            break;
        }
        ++redos;
        if (browsed == project) {
            browsed = store.doc().projectKey;
        }
    }
    CHECK(redos == undos);
    CHECK(sameUndoableState(store.doc(), final));
    expectedLive.browsedKey = browsed;
    CHECK(sameLiveState(store.doc(), expectedLive));

    // Ids keep increasing after the whole history was replayed.
    const int fresh = store.appendChord(kC);
    for (const ChordEvent& e : final.events) {
        CHECK(fresh > e.id);
    }
}

// --- Sections ----------------------------------------------------------------------------

namespace {

using SectionStarts = std::vector<std::pair<int, int>>;

/// (id, firstEventIndex) of every section, in section order.
SectionStarts sectionStartsOf(const DocumentStore& store) {
    SectionStarts starts;
    for (const Section& s : store.doc().sections) {
        starts.emplace_back(s.id, s.firstEventIndex);
    }
    return starts;
}

/// Id of the chord each section starts on, in section order.
std::vector<int> sectionChordIdsOf(const DocumentStore& store) {
    std::vector<int> ids;
    for (const Section& s : store.doc().sections) {
        ids.push_back(store.doc().events[static_cast<std::size_t>(s.firstEventIndex)].id);
    }
    return ids;
}

/// A store holding C (1), F (2), G7 (3), C (4), four beats each, with "A" (id 1) at 0 and "B" (id 2) at 2.
DocumentStore twoSections() {
    DocumentStore store = threeChords();
    store.appendChord(kC, 4.0, 100);
    store.addSection(0, "A");
    store.addSection(2, "B");
    return store;
}

/// The section invariants: sorted strictly by `firstEventIndex` (so unique), every index a position of
/// the progression, the first section (if any) at 0, every colour in 0..kNumSectionColours-1, ids >= 1
/// and distinct.
void checkSectionInvariants(const Document& doc) {
    if (!doc.sections.empty()) {
        CHECK(doc.sections.front().firstEventIndex == 0);
    }
    int previousIndex = -1;
    std::vector<int> seenIds;
    for (const Section& s : doc.sections) {
        CAPTURE(s.id);
        CHECK(s.firstEventIndex > previousIndex);
        CHECK(s.firstEventIndex >= 0);
        CHECK(static_cast<std::size_t>(s.firstEventIndex) < doc.events.size());
        CHECK(s.colourIndex >= 0);
        CHECK(s.colourIndex < kNumSectionColours);
        CHECK(s.id >= 1);
        for (const int seen : seenIds) {
            CHECK(seen != s.id);
        }
        seenIds.push_back(s.id);
        previousIndex = s.firstEventIndex;
    }
}

}  // namespace

TEST_CASE("Section: equality compares every field; kNumSectionColours and kNoSectionId are the plan values") {
    const Section a{1, "A", 0, 0};
    CHECK(a == Section{1, "A", 0, 0});
    CHECK(a != Section{2, "A", 0, 0});
    CHECK(a != Section{1, "B", 0, 0});
    CHECK(a != Section{1, "A", 1, 0});
    CHECK(a != Section{1, "A", 0, 1});
    CHECK(kNumSectionColours == 8);
    CHECK(kNoSectionId == -1);
}

// --- addSection ----------------------------------------------------------------------------

TEST_CASE("addSection: inserts in index order, returns ids 1, 2, 3 and defaults the name and colour") {
    DocumentStore store = threeChords();
    CHECK(store.addSection(0, "Verse") == 1);
    CHECK(store.addSection(2, "Chorus") == 2);
    CHECK(store.addSection(1) == 3);
    REQUIRE(store.doc().sections.size() == 3);
    CHECK(store.doc().sections[0] == Section{1, "Verse", 0, 0});
    CHECK(store.doc().sections[1] == Section{3, "Section 3", 2, 1});
    CHECK(store.doc().sections[2] == Section{2, "Chorus", 1, 2});
    CHECK(store.doc().events.size() == 3);  // chords untouched
}

TEST_CASE("addSection: an empty name takes the default; the default colour cycles through the eight by id") {
    DocumentStore store;
    for (int i = 0; i < 9; ++i) {
        REQUIRE(store.appendChord(kC) == i + 1);
    }
    for (int i = 0; i < 9; ++i) {
        REQUIRE(store.addSection(i, "") == i + 1);
    }
    for (int i = 0; i < 9; ++i) {
        CAPTURE(i);
        CHECK(store.doc().sections[static_cast<std::size_t>(i)].name == "Section " + std::to_string(i + 1));
        CHECK(store.doc().sections[static_cast<std::size_t>(i)].colourIndex == i % kNumSectionColours);
    }
}

TEST_CASE("addSection: an index out of range, already used, or on an empty document is refused atomically") {
    DocumentStore empty;
    CHECK(empty.addSection(0, "A") == kNoSectionId);
    CHECK(empty.doc().sections.empty());
    CHECK_FALSE(empty.undo());
    CHECK(empty.nextSectionId() == 1);

    DocumentStore store = threeChords();
    REQUIRE(store.addSection(0, "A") == 1);
    store.renameSection(1, "B");
    REQUIRE(store.undo());  // leaves a pending redo of the rename
    const Document before = store.doc();

    CHECK(store.addSection(-1, "X") == kNoSectionId);
    CHECK(store.addSection(3, "X") == kNoSectionId);  // one past the last chord
    CHECK(store.addSection(99, "X") == kNoSectionId);
    CHECK(store.addSection(0, "X") == kNoSectionId);  // index 0 already starts a section
    CHECK(store.doc() == before);
    CHECK(store.nextSectionId() == 2);  // no id consumed

    REQUIRE(store.redo());  // the pending redo survived
    CHECK(store.doc().sections[0].name == "B");
}

TEST_CASE("addSection: ids never repeat across remove, undo and redo") {
    DocumentStore store = threeChords();
    CHECK(store.addSection(0) == 1);
    store.removeSection(1);
    CHECK(store.addSection(0) == 2);
    REQUIRE(store.undo());
    CHECK(store.doc().sections.empty());
    CHECK(store.nextSectionId() == 3);  // not undoable state
    CHECK(store.addSection(0) == 3);
    REQUIRE(store.undo());
    REQUIRE(store.redo());
    CHECK(store.addSection(1) == 4);
    CHECK(sectionStartsOf(store) == SectionStarts{{3, 0}, {4, 1}});
}

TEST_CASE("addSection: the default name counts the sections and steps over a name taken; never the id") {
    DocumentStore store = threeChords();
    store.appendChord(kC);
    store.appendChord(kF);  // five chords
    REQUIRE(store.addSection(0) == 1);
    REQUIRE(store.addSection(1) == 2);
    REQUIRE(store.addSection(2) == 3);
    CHECK(store.doc().sections[2].name == "Section 3");
    store.removeSection(3);
    store.removeSection(2);
    store.removeSection(1);
    REQUIRE(store.doc().sections.empty());
    // The first section there is, not the fourth id (the Live run's "Section 9").
    REQUIRE(store.addSection(0) == 4);
    CHECK(store.doc().sections[0] == Section{4, "Section 1", 3, 0});  // the colour still cycles by id
    REQUIRE(store.addSection(2, "Chorus") == 5);
    REQUIRE(store.addSection(4) == 6);
    CHECK(store.doc().sections[2].name == "Section 3");  // the third section, whatever the others are called
    // A name a section already has is stepped over: with "Section 1" gone and "Section 3" kept, the new
    // second of three is "Section 4".
    store.removeSection(4);  // its chords join "Chorus", now at 0
    REQUIRE(store.addSection(1) == 7);
    CHECK(store.doc().sections[1] == Section{7, "Section 4", 6, 1});
    CHECK(store.doc().sections[2].name == "Section 3");
}

TEST_CASE("addSection: the first section added at an inner chord gets a leading section before it, in one step") {
    DocumentStore store = threeChords();
    store.appendChord(kC);  // four chords
    CHECK(store.addSection(2, "Chorus") == 2);
    REQUIRE(store.doc().sections.size() == 2);
    CHECK(store.doc().sections[0] == Section{1, "Section 1", 0, 0});  // the chords before it
    CHECK(store.doc().sections[1] == Section{2, "Chorus", 1, 2});
    CHECK(store.nextSectionId() == 3);
    REQUIRE(store.undo());  // one history entry for both
    CHECK(store.doc().sections.empty());
    REQUIRE(store.redo());
    CHECK(sectionStartsOf(store) == SectionStarts{{1, 0}, {2, 2}});
    CHECK(store.addSection(1, "Pre") == 3);  // with a section present, an inner add is just that one
    CHECK(sectionStartsOf(store) == SectionStarts{{1, 0}, {3, 1}, {2, 2}});
}

TEST_CASE("addSection: a two-section add needs two ids and is refused when only one is left") {
    Document doc;
    doc.events.push_back(ChordEvent{1, kC, 4.0, 100});
    doc.events.push_back(ChordEvent{2, kF, 4.0, 100});
    DocumentStore store;
    store.replace(doc, 3, INT_MAX - 1);
    CHECK(store.addSection(1, "X") == kNoSectionId);  // would need INT_MAX - 1 and INT_MAX
    CHECK(store.doc().sections.empty());
    CHECK(store.nextSectionId() == INT_MAX - 1);
    CHECK_FALSE(store.undo());
    CHECK(store.addSection(0, "A") == INT_MAX - 1);  // one id: fine
    CHECK(store.addSection(1, "X") == kNoSectionId);  // the counter is exhausted
    CHECK(store.doc().sections.size() == 1);
}

TEST_CASE("appendChord: keeps the sections where they are") {
    DocumentStore store = twoSections();
    store.appendChord(kF);
    CHECK(sectionStartsOf(store) == SectionStarts{{1, 0}, {2, 2}});
    CHECK(store.doc().sectionIndexOf(4) == 1);  // the new chord joins the last section
}

// --- Section names ----------------------------------------------------------------------------

TEST_CASE("kMaxSectionNameBytes: plan value") {
    CHECK(kMaxSectionNameBytes == 64);
}

TEST_CASE("addSection / renameSection: names longer than kMaxSectionNameBytes are cut at a UTF-8 boundary") {
    DocumentStore store = threeChords();
    const std::string sixtyFour(64, 'x');
    REQUIRE(store.addSection(0, std::string(100, 'x')) == 1);
    CHECK(store.doc().sections[0].name == sixtyFour);
    REQUIRE(store.addSection(1, sixtyFour) == 2);  // exactly the bound: kept whole
    CHECK(store.doc().sections[1].name == sixtyFour);

    // A two-byte character straddling the bound is dropped whole, never split.
    store.renameSection(1, std::string(63, 'a') + "\xC3\xA9");  // 63 a + e-acute = 65 bytes
    CHECK(store.doc().sections[0].name == std::string(63, 'a'));
    store.renameSection(1, std::string(62, 'a') + "\xC3\xA9");  // 64 bytes: kept
    CHECK(store.doc().sections[0].name == std::string(62, 'a') + "\xC3\xA9");
    // A four-byte character likewise.
    store.renameSection(1, std::string(61, 'a') + "\xF0\x9F\x8E\xB5");  // 65 bytes
    CHECK(store.doc().sections[0].name == std::string(61, 'a'));
    store.renameSection(1, std::string(60, 'a') + "\xF0\x9F\x8E\xB5");  // 64 bytes
    CHECK(store.doc().sections[0].name.size() == 64);
}

TEST_CASE("renameSection: a name that cuts down to the current one pushes no undo entry") {
    DocumentStore store = threeChords();
    REQUIRE(store.addSection(0, std::string(64, 'x')) == 1);
    REQUIRE(store.undo());
    REQUIRE(store.redo());
    store.renameSection(1, std::string(300, 'x'));  // cuts to the current name
    CHECK(store.doc().sections[0].name == std::string(64, 'x'));
    REQUIRE(store.undo());  // the add, not a rename
    CHECK(store.doc().sections.empty());
}

TEST_CASE("sectionsWellFormed: a name longer than kMaxSectionNameBytes breaks the invariants") {
    Document doc;
    doc.events.push_back(ChordEvent{1, kC, 4.0, 100});
    doc.sections.push_back(Section{1, std::string(64, 'n'), 0, 0});
    CHECK(sectionsWellFormed(doc));
    doc.sections[0].name.push_back('n');
    CHECK_FALSE(sectionsWellFormed(doc));
}

// --- renameSection / setSectionColour / removeSection / moveSectionStart -------------------

TEST_CASE("renameSection: sets the name; unknown id and the same name push no undo entry") {
    DocumentStore store = twoSections();
    store.renameSection(2, "Chorus");
    CHECK(store.doc().sections[1].name == "Chorus");
    CHECK(store.doc().sections[0].name == "A");
    const Document after = store.doc();
    store.renameSection(2, "Chorus");  // same name
    store.renameSection(99, "X");      // unknown
    store.renameSection(kNoSectionId, "X");
    CHECK(store.doc() == after);
    REQUIRE(store.undo());  // the real rename
    CHECK(store.doc().sections[1].name == "B");
    REQUIRE(store.undo());  // pops the add of B, not a phantom rename
    CHECK(store.doc().sections.size() == 1);
}

TEST_CASE("setSectionColour: clamps to 0..7; unknown id and an unchanged colour push no undo entry") {
    DocumentStore store = twoSections();
    store.setSectionColour(1, 5);
    CHECK(store.doc().sections[0].colourIndex == 5);
    store.setSectionColour(1, 99);
    CHECK(store.doc().sections[0].colourIndex == 7);
    store.setSectionColour(1, -3);
    CHECK(store.doc().sections[0].colourIndex == 0);
    CHECK(store.doc().sections[1].colourIndex == 1);  // the other section is untouched
    const Document after = store.doc();
    store.setSectionColour(1, 0);
    store.setSectionColour(1, -1);  // clamps to 0, already 0
    store.setSectionColour(99, 3);
    CHECK(store.doc() == after);
    REQUIRE(store.undo());
    CHECK(store.doc().sections[0].colourIndex == 7);
    REQUIRE(store.undo());
    CHECK(store.doc().sections[0].colourIndex == 5);
    REQUIRE(store.undo());
    CHECK(store.doc().sections[0].colourIndex == 0);
    REQUIRE(store.undo());  // pops the add of B, not a phantom colour change
    CHECK(store.doc().sections.size() == 1);
}

TEST_CASE("removeSection: the chords join the neighbouring section; removing the first hands index 0 to the next") {
    DocumentStore store = twoSections();  // A at 0, B at 2
    store.removeSection(1);
    REQUIRE(store.doc().sections.size() == 1);
    CHECK(store.doc().sections[0] == Section{2, "B", 1, 0});  // B now starts the sequence
    CHECK(store.doc().events.size() == 4);  // chords untouched
    CHECK(store.doc().sectionIndexOf(0) == 0);
    const Document after = store.doc();
    store.removeSection(1);  // already gone
    store.removeSection(99);
    CHECK(store.doc() == after);
    REQUIRE(store.undo());  // the real remove
    CHECK(sectionStartsOf(store) == SectionStarts{{1, 0}, {2, 2}});
    store.removeSection(2);  // a later section: the one before it absorbs its chords
    CHECK(sectionStartsOf(store) == SectionStarts{{1, 0}});
    store.removeSection(1);  // the only section
    CHECK(store.doc().sections.empty());
    REQUIRE(store.undo());
    REQUIRE(store.undo());
    CHECK(sectionStartsOf(store) == SectionStarts{{1, 0}, {2, 2}});
    REQUIRE(store.undo());  // pops the add of B, not a phantom remove
    CHECK(store.doc().sections.size() == 1);
}

TEST_CASE("moveSectionStart: moves the start and keeps the sections sorted by index") {
    DocumentStore store = twoSections();  // A at 0, B at 2
    store.appendChord(kC);                // five chords
    store.moveSectionStart(2, 1);
    CHECK(sectionStartsOf(store) == SectionStarts{{1, 0}, {2, 1}});
    store.moveSectionStart(2, 3);
    CHECK(sectionStartsOf(store) == SectionStarts{{1, 0}, {2, 3}});
    REQUIRE(store.addSection(4, "C") == 3);
    store.moveSectionStart(3, 2);  // C jumps before B
    CHECK(sectionStartsOf(store) == SectionStarts{{1, 0}, {3, 2}, {2, 3}});
    CHECK(store.doc().sections[1].name == "C");
    CHECK(store.doc().sectionIndexOf(1) == 0);
    CHECK(store.doc().sectionIndexOf(2) == 1);
    CHECK(store.doc().sectionIndexOf(4) == 2);
}

TEST_CASE("moveSectionStart: the first section is pinned; a collision, an index out of range, an unknown id and the same index are no-ops") {
    DocumentStore store = twoSections();
    const Document before = store.doc();
    store.moveSectionStart(1, 1);  // the first section stays at 0
    store.moveSectionStart(1, 3);
    store.moveSectionStart(2, 0);  // the first section is there
    store.moveSectionStart(2, -1);
    store.moveSectionStart(2, 4);  // one past the last chord
    store.moveSectionStart(99, 1);
    store.moveSectionStart(2, 2);  // already there
    CHECK(store.doc() == before);
    REQUIRE(store.undo());  // pops the add of B, not a phantom move
    CHECK(store.doc().sections.size() == 1);
}

TEST_CASE("findSectionIndex: position in section order, -1 when absent") {
    DocumentStore store = twoSections();
    CHECK(store.findSectionIndex(1) == 0);
    CHECK(store.findSectionIndex(2) == 1);
    CHECK(store.findSectionIndex(3) == -1);
    CHECK(store.findSectionIndex(0) == -1);
    CHECK(store.findSectionIndex(kNoSectionId) == -1);
    store.addSection(1, "C");  // id 3, between A and B
    CHECK(store.findSectionIndex(3) == 1);
    CHECK(store.findSectionIndex(2) == 2);
    store.removeSection(1);  // C takes the start
    CHECK(store.findSectionIndex(1) == -1);
    CHECK(store.findSectionIndex(3) == 0);
    CHECK(store.findSectionIndex(2) == 1);
}

// --- sectionIndexOf --------------------------------------------------------------------------

TEST_CASE("Document::sectionIndexOf: -1 without sections; else the section containing the event") {
    DocumentStore store = threeChords();
    store.appendChord(kC);
    for (int i = 0; i < 4; ++i) {
        CAPTURE(i);
        CHECK(store.doc().sectionIndexOf(i) == -1);
    }
    store.addSection(0, "A");
    store.addSection(3, "B");
    CHECK(store.doc().sectionIndexOf(0) == 0);
    CHECK(store.doc().sectionIndexOf(1) == 0);
    CHECK(store.doc().sectionIndexOf(2) == 0);
    CHECK(store.doc().sectionIndexOf(3) == 1);
    store.addSection(1, "Pre");
    CHECK(store.doc().sectionIndexOf(0) == 0);
    CHECK(store.doc().sectionIndexOf(1) == 1);
    CHECK(store.doc().sectionIndexOf(2) == 1);
    CHECK(store.doc().sectionIndexOf(3) == 2);
}

// --- Re-indexing on chord edits --------------------------------------------------------------

TEST_CASE("removeChord: a section after the removed chord moves up one index and keeps its start chord") {
    DocumentStore store = threeChords();
    store.appendChord(kC);     // ids 1 2 3 4
    store.addSection(2, "B");  // starts on chord 3; "Section 1" (id 1) is created at 0 before it
    store.removeChord(2);
    CHECK(idsOf(store) == std::vector<int>{1, 3, 4});
    CHECK(sectionStartsOf(store) == SectionStarts{{1, 0}, {2, 1}});
    CHECK(sectionChordIdsOf(store) == std::vector<int>{1, 3});
    REQUIRE(store.undo());
    CHECK(sectionStartsOf(store) == SectionStarts{{1, 0}, {2, 2}});
}

TEST_CASE("removeChord: removing a section's start chord removes the section") {
    DocumentStore store = twoSections();  // A at 0 on chord 1, B at 2 on chord 3
    store.removeChord(3);
    CHECK(idsOf(store) == std::vector<int>{1, 2, 4});
    CHECK(sectionStartsOf(store) == SectionStarts{{1, 0}});
    REQUIRE(store.undo());
    CHECK(sectionStartsOf(store) == SectionStarts{{1, 0}, {2, 2}});
    REQUIRE(store.redo());
    CHECK(sectionStartsOf(store) == SectionStarts{{1, 0}});
}

TEST_CASE("removeChord: the first chord's section stays at 0 on the new first chord when other sections follow") {
    DocumentStore store = twoSections();  // A at 0 on chord 1, B at 2 on chord 3
    store.removeChord(1);
    CHECK(idsOf(store) == std::vector<int>{2, 3, 4});
    CHECK(sectionStartsOf(store) == SectionStarts{{1, 0}, {2, 1}});
    CHECK(sectionChordIdsOf(store) == std::vector<int>{2, 3});
    CHECK(store.doc().sections[0].name == "A");
    REQUIRE(store.undo());
    CHECK(sectionChordIdsOf(store) == std::vector<int>{1, 3});
}

TEST_CASE("removeChord: the first chord's section goes when the next chord already starts a section") {
    DocumentStore store = threeChords();  // chords 1 2 3
    store.addSection(0, "A");
    store.addSection(1, "B");
    store.removeChord(1);  // A has no chord left to inherit: B's chord is B's
    CHECK(idsOf(store) == std::vector<int>{2, 3});
    CHECK(sectionStartsOf(store) == SectionStarts{{2, 0}});
    CHECK(store.doc().sections[0].name == "B");
    REQUIRE(store.undo());
    CHECK(sectionStartsOf(store) == SectionStarts{{1, 0}, {2, 1}});
}

TEST_CASE("removeChord: a lone section at 0 survives on the new first chord until no chord is left") {
    DocumentStore store = threeChords();
    store.addSection(0, "A");
    store.removeChord(1);
    CHECK(idsOf(store) == std::vector<int>{2, 3});
    CHECK(sectionStartsOf(store) == SectionStarts{{1, 0}});
    CHECK(store.doc().sections[0].name == "A");
    store.removeChord(2);
    CHECK(sectionStartsOf(store) == SectionStarts{{1, 0}});
    store.removeChord(3);  // the last chord: nothing left to be a section of
    CHECK(store.doc().events.empty());
    CHECK(store.doc().sections.empty());
    REQUIRE(store.undo());
    CHECK(sectionStartsOf(store) == SectionStarts{{1, 0}});
}

TEST_CASE("removeChord: a chord inside a section leaves the sections alone; the last chord takes its section with it") {
    DocumentStore store = twoSections();
    store.removeChord(4);  // the last chord, inside B but not its start
    CHECK(sectionStartsOf(store) == SectionStarts{{1, 0}, {2, 2}});
    store.removeChord(2);  // inside A, not its start
    CHECK(sectionStartsOf(store) == SectionStarts{{1, 0}, {2, 1}});
    CHECK(sectionChordIdsOf(store) == std::vector<int>{1, 3});

    DocumentStore one;
    one.appendChord(kC);
    one.addSection(0, "A");
    one.removeChord(1);
    CHECK(one.doc().events.empty());
    CHECK(one.doc().sections.empty());
}

TEST_CASE("moveChord: a section's start chord moved to the front makes that section the first") {
    DocumentStore store = twoSections();  // chords 1 2 3 4; A on 1 at 0, B on 3 at 2
    store.moveChord(3, 0);
    CHECK(idsOf(store) == std::vector<int>{3, 1, 2, 4});
    CHECK(sectionStartsOf(store) == SectionStarts{{2, 0}, {1, 1}});  // A follows its chord
    CHECK(sectionChordIdsOf(store) == std::vector<int>{3, 1});
    CHECK(store.doc().sections[0].name == "B");
    REQUIRE(store.undo());
    CHECK(sectionStartsOf(store) == SectionStarts{{1, 0}, {2, 2}});
    REQUIRE(store.redo());
    CHECK(sectionStartsOf(store) == SectionStarts{{2, 0}, {1, 1}});
}

TEST_CASE("moveChord: moving a chord that starts no section across a boundary shifts the later section") {
    DocumentStore store = twoSections();  // chords 1 2 3 4; A on 1 at 0, B on 3 at 2
    store.moveChord(2, 3);
    CHECK(idsOf(store) == std::vector<int>{1, 3, 4, 2});
    CHECK(sectionStartsOf(store) == SectionStarts{{1, 0}, {2, 1}});
    CHECK(sectionChordIdsOf(store) == std::vector<int>{1, 3});
    store.moveChord(4, 0);  // to the front: the first section is pinned there and takes it in
    CHECK(idsOf(store) == std::vector<int>{4, 1, 3, 2});
    CHECK(sectionStartsOf(store) == SectionStarts{{1, 0}, {2, 2}});
    CHECK(sectionChordIdsOf(store) == std::vector<int>{4, 3});
    CHECK(store.doc().sectionIndexOf(0) == 0);
}

TEST_CASE("moveChord: the first section is pinned to the start when its own chord moves away") {
    DocumentStore store = twoSections();  // chords 1 2 3 4; A on 1 at 0, B on 3 at 2
    store.moveChord(1, 99);
    CHECK(idsOf(store) == std::vector<int>{2, 3, 4, 1});
    CHECK(sectionStartsOf(store) == SectionStarts{{1, 0}, {2, 1}});  // A keeps the start, B follows chord 3
    CHECK(sectionChordIdsOf(store) == std::vector<int>{2, 3});
    REQUIRE(store.undo());
    store.moveChord(1, 1);  // within the first section
    CHECK(idsOf(store) == std::vector<int>{2, 1, 3, 4});
    CHECK(sectionStartsOf(store) == SectionStarts{{1, 0}, {2, 2}});

    DocumentStore lone = threeChords();
    lone.addSection(0, "A");
    lone.moveChord(1, 2);
    CHECK(idsOf(lone) == std::vector<int>{2, 3, 1});
    CHECK(sectionStartsOf(lone) == SectionStarts{{1, 0}});
}

TEST_CASE("moveChord: when the first chord moves away and the next section's start chord slides into 0, that section is first") {
    DocumentStore store = threeChords();  // chords 1 2 3
    store.addSection(0, "A");
    store.addSection(1, "B");
    store.moveChord(1, 2);
    CHECK(idsOf(store) == std::vector<int>{2, 3, 1});
    CHECK(sectionStartsOf(store) == SectionStarts{{2, 0}, {1, 2}});  // B's chord is first now; A follows its chord
    CHECK(sectionChordIdsOf(store) == std::vector<int>{2, 1});
    REQUIRE(store.undo());
    CHECK(sectionStartsOf(store) == SectionStarts{{1, 0}, {2, 1}});
    REQUIRE(store.redo());
    CHECK(sectionStartsOf(store) == SectionStarts{{2, 0}, {1, 2}});
}

// --- Undo / redo of sections -------------------------------------------------------------------

TEST_CASE("insertChords: at 0, in the middle, at the end, and an index past either end clamps") {
    DocumentStore store = threeChords();  // C 1, F 2, G7 3, four beats each
    CHECK(store.insertChords(1, {spec(kG, 2.0), spec(kF, 1.0)}) == std::vector<int>{4, 5});
    CHECK(idsOf(store) == std::vector<int>{1, 4, 5, 2, 3});
    CHECK(startsOf(store) == std::vector<double>{0.0, 4.0, 6.0, 7.0, 11.0, 15.0});
    CHECK(store.doc().events[1].chord == kG);
    CHECK(store.doc().events[2].chord == kF);
    CHECK(store.insertChords(0, {spec(kC, 0.5)}) == std::vector<int>{6});
    CHECK(idsOf(store) == std::vector<int>{6, 1, 4, 5, 2, 3});
    CHECK(store.insertChords(6, {spec(kF, 1.0)}) == std::vector<int>{7});  // index == size: the end
    CHECK(idsOf(store) == std::vector<int>{6, 1, 4, 5, 2, 3, 7});
    CHECK(store.insertChords(99, {spec(kG, 1.0)}) == std::vector<int>{8});
    CHECK(store.insertChords(-5, {spec(kC, 1.0)}) == std::vector<int>{9});
    CHECK(idsOf(store) == std::vector<int>{9, 6, 1, 4, 5, 2, 3, 7, 8});
}

TEST_CASE("insertChords: N chords are one undo step with fresh increasing ids, never reused") {
    DocumentStore store = threeChords();
    const Document before = store.doc();
    REQUIRE(store.insertChords(1, {spec(kC, 1.0), spec(kF, 1.0), spec(kG, 1.0)}) == std::vector<int>{4, 5, 6});
    const Document after = store.doc();
    REQUIRE(store.undo());
    CHECK(store.doc() == before);
    REQUIRE(store.undo());  // the third append: the insert was exactly one step
    CHECK(idsOf(store) == std::vector<int>{1, 2});
    REQUIRE(store.redo());
    REQUIRE(store.redo());
    CHECK(store.doc() == after);
    CHECK(store.nextId() == 7);
    REQUIRE(store.undo());
    CHECK(store.insertChords(3, {spec(kC, 1.0)}) == std::vector<int>{7});  // 4..6 are never handed out again
}

TEST_CASE("insertChords: refused whole past kMaxChords; exactly kMaxChords is allowed; an empty batch is refused") {
    DocumentStore store;
    for (int i = 0; i < kMaxChords - 3; ++i) {
        REQUIRE(store.appendChord(kC, 1.0) == i + 1);
    }
    const DocumentStore reference = store;
    CHECK(store.insertChords(0, {}).empty());
    CHECK(store.insertChords(0, std::vector<ChordSpec>(4, spec(kF, 1.0))).empty());  // 253 + 4 = 257
    CHECK(store.doc() == reference.doc());
    CHECK(store.nextId() == kMaxChords - 2);
    CHECK(sameHistoryTop(store, reference));
    const std::vector<int> ids = store.insertChords(10, std::vector<ChordSpec>(3, spec(kF, 1.0)));  // exactly 256
    CHECK(ids == std::vector<int>{kMaxChords - 2, kMaxChords - 1, kMaxChords});
    CHECK(store.doc().events.size() == static_cast<std::size_t>(kMaxChords));
    CHECK(store.insertChords(0, {spec(kC, 1.0)}).empty());
}

TEST_CASE("insertChords: a pasted chord takes the octave of the document it lands in") {
    ChordSpec inverted = spec(kC, 1.0);
    inverted.inversion = 1;
    DocumentStore lower;
    REQUIRE(lower.shiftProgressionOctave(-1));
    REQUIRE(lower.shiftProgressionOctave(-1));
    REQUIRE(lower.insertChords(0, {inverted}).size() == 1);
    CHECK(voicings(lower.doc()) == std::vector<std::vector<int>>{{40, 43, 48}});
    DocumentStore fresh;
    REQUIRE(fresh.insertChords(0, {inverted}).size() == 1);
    CHECK(voicings(fresh.doc()) == std::vector<std::vector<int>>{{64, 67, 72}});
}

TEST_CASE("insertChords: refused whole when the id counter cannot hand out one id per chord") {
    DocumentStore store(INT_MAX - 2);
    CHECK(store.insertChords(0, std::vector<ChordSpec>(3, spec(kC, 1.0))).empty());  // would need INT_MAX itself
    CHECK(store.doc().events.empty());
    CHECK(store.nextId() == INT_MAX - 2);
    CHECK(store.insertChords(0, std::vector<ChordSpec>(2, spec(kC, 1.0))) == std::vector<int>{INT_MAX - 2, INT_MAX - 1});
    CHECK(store.nextId() == INT_MAX);
    CHECK(store.insertChords(0, {spec(kC, 1.0)}).empty());
}

TEST_CASE("insertChords: a NaN or infinite length refuses the whole batch") {
    DocumentStore store = threeChords();
    const DocumentStore reference = store;
    CHECK(store.insertChords(1, {spec(kC, 1.0), spec(kF, kNaN)}).empty());
    CHECK(store.insertChords(1, {spec(kC, kInf)}).empty());
    CHECK(store.doc() == reference.doc());
    CHECK(store.nextId() == 4);
    CHECK(sameHistoryTop(store, reference));
}

TEST_CASE("insertChords: lengths and velocities clamp; an entry without a length lasts one bar of the meter") {
    DocumentStore store;
    store.setMeter(Meter{7, 8});
    store.insertChords(0, {spec(kC), spec(kF, 0.1), spec(kG, 100.0)});
    CHECK(lengthsOf(store) == std::vector<double>{3.5, 0.25, 64.0});
    ChordSpec quiet = spec(kC, 1.0);
    quiet.velocity = 0;
    ChordSpec loud = spec(kC, 1.0);
    loud.velocity = 200;
    store.insertChords(3, {quiet, loud});
    CHECK(store.doc().events[3].velocity == 1);
    CHECK(store.doc().events[4].velocity == 127);
    CHECK(store.doc().events[0].velocity == 100);  // the default
}

TEST_CASE("insertChords: voicing fields as ChordEvent holds them; a given inversion or octave marks the chord manual") {
    DocumentStore store;
    ChordSpec inverted = spec(kC, 1.0);
    inverted.inversion = 1;
    ChordSpec lowered = spec(kC, 1.0);
    lowered.octave = -1;
    ChordSpec notManual = spec(kC, 1.0);
    notManual.inversion = 2;
    notManual.manualVoicing = false;
    ChordSpec manualOnly = spec(kC, 1.0);
    manualOnly.manualVoicing = true;
    ChordSpec clamped = spec(kG, 1.0);  // G7: inversions 0..3
    clamped.inversion = 9;
    clamped.octave = 5;
    store.insertChords(0, {inverted, lowered, notManual, manualOnly, spec(kF, 1.0), clamped});
    const auto& e = store.doc().events;
    REQUIRE(e.size() == 6);
    CHECK(e[0] == ChordEvent{1, kC, 1.0, 100, 1, 0, true});
    CHECK(e[1] == ChordEvent{2, kC, 1.0, 100, 0, -1, true});
    CHECK(e[2] == ChordEvent{3, kC, 1.0, 100, 2, 0, false});
    CHECK(e[3] == ChordEvent{4, kC, 1.0, 100, 0, 0, true});
    CHECK(e[4] == ChordEvent{5, kF, 1.0, 100, 0, 0, false});
    CHECK(e[5] == ChordEvent{6, kG, 1.0, 100, 3, 1, true});
}

TEST_CASE("insertChords: sections at or after the index move by the batch; the first stays pinned at 0") {
    // twoSections: C 1, F 2, G7 3, C 4; "A" (id 1) at 0, "B" (id 2) at 2.
    {
        DocumentStore store = twoSections();
        store.insertChords(2, {spec(kF, 1.0), spec(kG, 1.0)});  // at B's start: the new chords end A
        CHECK(sectionStartsOf(store) == SectionStarts{{1, 0}, {2, 4}});
        CHECK(sectionChordIdsOf(store) == std::vector<int>{1, 3});
        checkSectionInvariants(store.doc());
    }
    {
        DocumentStore store = twoSections();
        store.insertChords(0, {spec(kF, 1.0)});  // at 0: into the first section, which stays at 0
        CHECK(sectionStartsOf(store) == SectionStarts{{1, 0}, {2, 3}});
        CHECK(sectionChordIdsOf(store) == std::vector<int>{5, 3});
        checkSectionInvariants(store.doc());
    }
    {
        DocumentStore store = twoSections();
        store.insertChords(1, {spec(kF, 1.0)});  // inside A
        CHECK(sectionStartsOf(store) == SectionStarts{{1, 0}, {2, 3}});
        CHECK(sectionChordIdsOf(store) == std::vector<int>{1, 3});
    }
    {
        DocumentStore store = twoSections();
        store.insertChords(3, {spec(kF, 1.0)});  // inside B
        store.insertChords(5, {spec(kG, 1.0)});  // at the end: B grows
        CHECK(sectionStartsOf(store) == SectionStarts{{1, 0}, {2, 2}});
        CHECK(idsOf(store) == std::vector<int>{1, 2, 3, 5, 4, 6});
    }
    {
        DocumentStore store = threeChords();  // no sections: none appear
        store.insertChords(1, {spec(kF, 1.0)});
        CHECK(store.doc().sections.empty());
    }
}

TEST_CASE("removeChords: every listed chord that exists, in index order, as removeChord would; one undo step") {
    DocumentStore store = twoSections();
    DocumentStore sequential = store;
    const Document before = store.doc();
    CHECK(store.removeChords({3, 99, 1, 3}));  // unknown skipped, the repeat applied once
    sequential.removeChord(1);
    sequential.removeChord(3);
    CHECK(idsOf(store) == std::vector<int>{2, 4});
    CHECK(sectionStartsOf(store) == SectionStarts{{1, 0}});  // B started on 3: gone; A stays on the new first chord
    CHECK(store.doc().events == sequential.doc().events);
    CHECK(store.doc().sections == sequential.doc().sections);
    REQUIRE(store.undo());
    CHECK(store.doc() == before);
}

TEST_CASE("removeChords: index order decides which section survives when both start chords go") {
    // A (id 1) at 0 and B (id 2) at 1. In index order, removing chord 1 drops A (the next chord starts B, which
    // becomes first); removing chord 2 then leaves B pinned on the one chord left. Back to front would keep A.
    DocumentStore store = threeChords();
    REQUIRE(store.addSection(0, "A") == 1);
    REQUIRE(store.addSection(1, "B") == 2);
    DocumentStore sequential = store;
    CHECK(store.removeChords({2, 1}));
    sequential.removeChord(1);
    sequential.removeChord(2);
    CHECK(idsOf(store) == std::vector<int>{3});
    CHECK(sectionStartsOf(store) == SectionStarts{{2, 0}});
    CHECK(store.doc().sections == sequential.doc().sections);
}

TEST_CASE("removeChords: all chords leave no sections; nothing that exists is a no-op without history") {
    DocumentStore store = twoSections();
    const DocumentStore reference = store;
    CHECK_FALSE(store.removeChords({}));
    CHECK_FALSE(store.removeChords({98, 99}));
    CHECK(store.doc() == reference.doc());
    CHECK(sameHistoryTop(store, reference));
    CHECK(store.removeChords({4, 3, 2, 1}));
    CHECK(store.doc().events.empty());
    CHECK(store.doc().sections.empty());
}

TEST_CASE("setLengths: every listed chord that exists, clamped, one undo step; nothing changed is a no-op") {
    DocumentStore store = threeChords();
    const Document before = store.doc();
    CHECK(store.setLengths({1, 3, 99, 3}, 2.5));
    CHECK(lengthsOf(store) == std::vector<double>{2.5, 4.0, 2.5});
    REQUIRE(store.undo());
    CHECK(store.doc() == before);
    CHECK(store.setLengths({1, 2}, 0.1));
    CHECK(lengthsOf(store) == std::vector<double>{0.25, 0.25, 4.0});
    CHECK(store.setLengths({2}, 100.0));
    CHECK(lengthsOf(store) == std::vector<double>{0.25, 64.0, 4.0});
    const DocumentStore reference = store;
    CHECK_FALSE(store.setLengths({1}, 0.25));  // already
    CHECK_FALSE(store.setLengths({1}, 0.2));   // clamps to the current value
    CHECK_FALSE(store.setLengths({99}, 1.0));
    CHECK_FALSE(store.setLengths({}, 1.0));
    CHECK_FALSE(store.setLengths({1, 2}, kNaN));
    CHECK_FALSE(store.setLengths({1, 2}, kInf));
    CHECK(store.doc() == reference.doc());
    CHECK(sameHistoryTop(store, reference));
}

TEST_CASE("undo / redo: every section operation round-trips") {
    DocumentStore store = threeChords();
    store.appendChord(kC);  // ids 1 2 3 4
    checkRoundTrip(store, [](DocumentStore& s) { s.addSection(0, "A"); });
    checkRoundTrip(store, [](DocumentStore& s) { s.addSection(2); });
    checkRoundTrip(store, [](DocumentStore& s) { s.renameSection(2, "B"); });
    checkRoundTrip(store, [](DocumentStore& s) { s.setSectionColour(2, 99); });
    checkRoundTrip(store, [](DocumentStore& s) { s.moveSectionStart(2, 3); });  // B onto chord 4
    checkRoundTrip(store, [](DocumentStore& s) { s.removeChord(2); });          // B re-indexed to 2
    checkRoundTrip(store, [](DocumentStore& s) { s.moveChord(4, 0); });         // B to 0, A to 1
    checkRoundTrip(store, [](DocumentStore& s) { s.removeSection(1); });
    checkRoundTrip(store, [](DocumentStore& s) { s.removeChord(4); });          // B's start chord: B stays first
    CHECK(idsOf(store) == std::vector<int>{1, 3});
    CHECK(sectionStartsOf(store) == SectionStarts{{2, 0}});
    checkRoundTrip(store, [](DocumentStore& s) { s.removeSection(2); });
    CHECK(store.doc().sections.empty());
}

TEST_CASE("undo / redo: sections are undoable; the live state and the section id counter are not") {
    DocumentStore store = threeChords();
    store.addSection(0, "A");
    store.setBrowsedKey(key('E', -1, Mode::Aeolian));
    store.setFollowHost(false);
    REQUIRE(store.undo());
    CHECK(store.doc().sections.empty());
    CHECK(store.doc().browsedKey == key('E', -1, Mode::Aeolian));
    CHECK(store.doc().followHost == false);
    CHECK(store.nextSectionId() == 2);
    REQUIRE(store.redo());
    CHECK(sectionStartsOf(store) == SectionStarts{{1, 0}});
    CHECK(store.doc().browsedKey == key('E', -1, Mode::Aeolian));
    CHECK(store.doc().followHost == false);
}

// --- replace -----------------------------------------------------------------------------------

TEST_CASE("replace: takes the sections along and restarts the section id counter past the largest id") {
    DocumentStore store = twoSections();
    Document doc;
    doc.events.push_back(ChordEvent{7, kC, 2.0, 90});
    doc.events.push_back(ChordEvent{8, kF, 2.0, 90});
    doc.sections.push_back(Section{5, "X", 3, 0});
    doc.sections.push_back(Section{3, "Y", 1, 1});  // sorted by index; ids need not be
    store.replace(doc, 9);
    CHECK(store.doc() == doc);
    CHECK_FALSE(store.undo());
    CHECK_FALSE(store.redo());
    CHECK(store.nextSectionId() == 6);
    CHECK(store.appendChord(kG) == 9);
    CHECK(store.addSection(2, "Z") == 6);

    DocumentStore explicitCounter;
    explicitCounter.replace(doc, 9, 42);
    CHECK(explicitCounter.nextSectionId() == 42);
    explicitCounter.appendChord(kG);
    CHECK(explicitCounter.addSection(2) == 42);

    DocumentStore none = twoSections();
    none.replace(Document{}, 1);
    CHECK(none.doc().sections.empty());
    CHECK(none.nextSectionId() == 1);
}

TEST_CASE("sectionsWellFormed: the section invariants replace asserts, with ids bounded so the derived counter cannot overflow") {
    Document doc;
    CHECK(sectionsWellFormed(doc));  // no chords, no sections
    doc.events.push_back(ChordEvent{1, kC, 4.0, 100});
    doc.events.push_back(ChordEvent{2, kF, 4.0, 100});
    CHECK(sectionsWellFormed(doc));  // chords, no sections
    doc.sections.push_back(Section{1, "A", 0, 0});
    CHECK(sectionsWellFormed(doc));

    Document ok = doc;
    ok.sections.push_back(Section{INT_MAX - 1, "B", 7, 1});  // the largest id allowed
    CHECK(sectionsWellFormed(ok));

    Document bad = doc;
    bad.sections[0].id = INT_MAX;  // max(id) + 1 would overflow
    CHECK_FALSE(sectionsWellFormed(bad));
    bad = doc;
    bad.sections[0].id = 0;
    CHECK_FALSE(sectionsWellFormed(bad));
    bad = doc;
    bad.sections[0].id = kNoSectionId;
    CHECK_FALSE(sectionsWellFormed(bad));
    bad = doc;
    bad.sections[0].firstEventIndex = 1;  // the first section must start at 0
    CHECK_FALSE(sectionsWellFormed(bad));
    bad = doc;
    bad.sections.push_back(Section{2, "B", 0, 2});  // one past the last chord
    CHECK_FALSE(sectionsWellFormed(bad));
    bad = doc;
    bad.sections.push_back(Section{2, "B", 0, 0});  // not strictly increasing
    CHECK_FALSE(sectionsWellFormed(bad));
    bad = doc;
    bad.sections.push_back(Section{1, "B", 0, 1});  // duplicate id
    CHECK_FALSE(sectionsWellFormed(bad));
    bad = doc;
    bad.sections[0].colourIndex = kNumSectionColours;
    CHECK_FALSE(sectionsWellFormed(bad));
    bad = doc;
    bad.sections[0].colourIndex = -1;
    CHECK_FALSE(sectionsWellFormed(bad));
    bad = doc;
    bad.events.clear();  // a section with no chord to start on
    CHECK_FALSE(sectionsWellFormed(bad));
}

TEST_CASE("replace: a section id of INT_MAX - 1 derives the counter INT_MAX, and the next addSection is refused unchanged") {
    Document doc;
    doc.events.push_back(ChordEvent{1, kC, 4.0, 100});
    doc.events.push_back(ChordEvent{2, kF, 4.0, 100});
    doc.sections.push_back(Section{INT_MAX - 1, "A", 0, 0});
    REQUIRE(sectionsWellFormed(doc));
    DocumentStore store;
    store.replace(doc, 3);
    CHECK(store.nextSectionId() == INT_MAX);

    CHECK(store.addSection(1, "B") == kNoSectionId);
    CHECK(store.doc() == doc);
    CHECK_FALSE(store.undo());
    CHECK(store.nextSectionId() == INT_MAX);

    store.renameSection(INT_MAX - 1, "Z");  // the existing section is still editable
    CHECK(store.doc().sections[0].name == "Z");
    REQUIRE(store.undo());
    CHECK(store.doc() == doc);
}

// --- Property test -----------------------------------------------------------------------------

// As with the chord-only random walk: the trace is implementation-defined, so only invariants are checked.
TEST_CASE("DocumentStore: 200 random chord and section operations keep the section invariants and undo to empty") {
    std::mt19937 rng(20261011u);
    auto randInt = [&rng](int lo, int hi) { return std::uniform_int_distribution<int>(lo, hi)(rng); };
    const Chord chords[3] = {kC, kF, kG};

    DocumentStore store;
    int addedSections = 0;
    int removedStartChords = 0;
    for (int i = 0; i < 200; ++i) {
        // Every argument is drawn here, in a fixed order, on every iteration (see the chord-only walk).
        const int kind = randInt(0, 15);
        const int chordIndex = randInt(0, 2);
        const int index = randInt(-1, 12);
        const int colour = randInt(-2, 10);
        const bool pickExisting = randInt(0, 4) != 0;
        const int pickPosition = randInt(0, 1000);
        const int rawId = randInt(-1, 50);
        const int nameNumber = randInt(0, 99);
        const int inversion = randInt(-2, 6);
        const int octave = randInt(-3, 3);
        const bool flag = randInt(0, 1) == 1;

        const auto& events = store.doc().events;
        const auto& sections = store.doc().sections;
        const int eventId = (pickExisting && !events.empty())
                                ? events[static_cast<std::size_t>(pickPosition) % events.size()].id
                                : rawId;
        const int sectionId = (pickExisting && !sections.empty())
                                  ? sections[static_cast<std::size_t>(pickPosition) % sections.size()].id
                                  : rawId;
        const std::string name = nameNumber % 2 == 0 ? std::string() : "S" + std::to_string(nameNumber);

        switch (kind) {
            case 0:
            case 1:
                store.appendChord(chords[chordIndex]);
                break;
            case 2:
            case 3: {
                const int at = store.findIndex(eventId);
                bool startsSection = false;
                for (const Section& s : sections) {
                    startsSection = startsSection || s.firstEventIndex == at;
                }
                store.removeChord(eventId);
                if (at >= 0 && startsSection) {
                    ++removedStartChords;
                }
                break;
            }
            case 4:
                store.moveChord(eventId, index);
                break;
            case 5:
            case 6:
                if (store.addSection(index, name) != kNoSectionId) {
                    ++addedSections;
                }
                break;
            case 7:
                store.renameSection(sectionId, name);
                break;
            case 8:
                store.setSectionColour(sectionId, colour);
                break;
            case 9:
                store.removeSection(sectionId);
                break;
            case 10:
                store.moveSectionStart(sectionId, index);
                break;
            case 11:
                store.setInversion(eventId, inversion);
                break;
            case 12:
                store.setOctave(eventId, octave);
                break;
            case 13:
                store.resetVoicing(eventId);
                break;
            case 14:
                store.setAutoVoiceLead(flag);
                break;
            default:
                store.undo();  // a neutral pair: exercises undo/redo mid-history
                store.redo();
                break;
        }
        CAPTURE(i);
        checkSectionInvariants(store.doc());
    }
    REQUIRE(addedSections >= 5);        // the seed exercised the section ops
    REQUIRE(removedStartChords > 0);    // and the re-indexing on remove
    const Document final = store.doc();
    for (const ChordEvent& e : final.events) {  // the voicing invariants hold alongside the section ones
        CAPTURE(e.id);
        CHECK(e.inversion >= 0);
        CHECK(e.inversion < inversionCount(e.chord));
        CHECK(e.octave >= kMinVoicingOctave);
        CHECK(e.octave <= kMaxVoicingOctave);
        // Non-manual implies the default voicing only because this walk never transposes (a transpose
        // moves the stored octave of non-manual chords).
        if (!e.manualVoicing) {
            CHECK(e.inversion == 0);
            CHECK(e.octave == 0);
        }
    }

    // At most 200 snapshots were pushed, so the cap never truncates this history.
    int undos = 0;
    while (store.undo()) {
        ++undos;
        checkSectionInvariants(store.doc());
    }
    CHECK(undos > 0);
    CHECK(undos <= 200);
    CHECK(store.doc().events.empty());
    CHECK(store.doc().sections.empty());
    CHECK(store.doc().voiceLeading == VoiceLeading::Off);

    int redos = 0;
    while (store.redo()) {
        ++redos;
        checkSectionInvariants(store.doc());
    }
    CHECK(redos == undos);
    CHECK(store.doc() == final);

    // Section ids keep increasing after the whole history was replayed.
    for (const Section& s : final.sections) {
        CHECK(store.nextSectionId() > s.id);
    }
}

// --- revision ----------------------------------------------------------------------------

TEST_CASE("revision: starts at 1; every content commit moves it by one, chord edits included") {
    DocumentStore store;
    CHECK(store.revision() == 1);
    REQUIRE(store.appendChord(kC, 4.0) == 1);
    CHECK(store.revision() == 2);
    store.setLength(1, 2.0);
    CHECK(store.revision() == 3);
    store.setProjectKey(key('D', 0, Mode::Dorian));
    CHECK(store.revision() == 4);
    store.setFeel(Feel{Rhythm::Pulse});
    CHECK(store.revision() == 5);
    REQUIRE(store.addSection(0, "A") == 1);
    CHECK(store.revision() == 6);
    REQUIRE(store.addTrack(TrackRole::Bass) == 1);
    CHECK(store.revision() == 7);
}

TEST_CASE("revision: refusals and no-ops leave it, chord and track edits alike") {
    DocumentStore store = threeChords();
    const std::uint64_t r = store.revision();
    CHECK(store.appendChord(kC, kNaN) == kNoEventId);
    store.setLength(1, 4.0);   // the current length
    store.setLength(99, 1.0);  // unknown id
    store.moveChord(2, 1);     // where it is
    CHECK_FALSE(store.removeChords({98}));
    CHECK(store.addSection(7, "X") == kNoSectionId);
    CHECK_FALSE(store.removeTrack(1));
    CHECK(store.insertNotes(1, {NoteSpec{36, 0, 480}}).empty());
    CHECK(store.revision() == r);
}

TEST_CASE("revision: live state and the selection never move it") {
    DocumentStore store = threeChords();
    const std::uint64_t r = store.revision();
    store.setBrowsedKey(key('E', -1, Mode::Lydian));
    store.setProgressionLoop(false);
    store.setFollowHost(false);
    store.setRelationMode(RelationMode::Off);
    store.setTransposeWithKey(true);
    store.setKeyHintSeen(true);
    store.setMidiThru(false);
    store.setNewChordLength(2.0);
    store.setSelectedEvent(2);
    store.setSelectedEvents({1, 3});
    CHECK(store.revision() == r);
}

TEST_CASE("revision: a successful undo and redo each move it; with nothing to undo or redo it stays") {
    DocumentStore store;
    CHECK_FALSE(store.undo());
    CHECK_FALSE(store.redo());
    CHECK(store.revision() == 1);
    REQUIRE(store.appendChord(kC) == 1);
    CHECK(store.revision() == 2);
    REQUIRE(store.undo());
    CHECK(store.revision() == 3);  // back to the empty document, but a newer revision: never reused
    CHECK_FALSE(store.undo());
    CHECK(store.revision() == 3);
    REQUIRE(store.redo());
    CHECK(store.revision() == 4);
    CHECK_FALSE(store.redo());
    CHECK(store.revision() == 4);
}

TEST_CASE("revision: replace moves it, even to an equal document") {
    DocumentStore store = threeChords();
    const std::uint64_t r = store.revision();
    store.replace(store.doc(), store.nextId());
    CHECK(store.revision() == r + 1);
    store.replace(Document{}, 1);
    CHECK(store.revision() == r + 2);
}

// --- chord timing edits: status returns and reasons (tracks Task 2a) ---------------------------------

TEST_CASE("chord timing edits return whether they changed the document; a no-op is false with no reason") {
    DocumentStore store = threeChords();
    std::string refusal = "stale";
    const auto noOp = [&](bool result) {
        CHECK_FALSE(result);
        CHECK(refusal.empty());
        refusal = "stale";
    };
    noOp(store.moveChord(99, 0, &refusal));  // unknown id
    noOp(store.moveChord(1, -5, &refusal));  // clamped to its own index
    noOp(store.setLength(99, 2.0, &refusal));
    noOp(store.setLength(1, kNaN, &refusal));
    noOp(store.setLength(1, 4.0, &refusal));  // the current length
    noOp(store.removeChord(99, &refusal));
    noOp(store.removeChords({}, &refusal));
    noOp(store.removeChords({98, 99}, &refusal));
    noOp(store.setLengths({1, 2, 3}, 4.0, &refusal));
    noOp(store.setLengths({1}, kInf, &refusal));
    CHECK(store.moveChord(1, 2, &refusal));
    CHECK(refusal.empty());
    CHECK(store.setLength(2, 2.0, &refusal));
    CHECK(store.setLengths({2, 3}, 1.0, &refusal));
    CHECK(store.removeChords({2, 99}, &refusal));
    CHECK(store.removeChord(3, &refusal));
    CHECK(refusal.empty());
    CHECK(store.doc().events.size() == 1);
    // The refusal channel is optional.
    CHECK(store.setLength(1, 3.0));
    CHECK_FALSE(store.moveChord(1, 0));
    CHECK_FALSE(store.removeChord(42));
}

TEST_CASE("insertChords / appendChord: their own refusals carry a reason and leave no history") {
    std::string refusal;
    {
        DocumentStore store = threeChords();
        const DocumentStore reference = store;
        CHECK(store.insertChords(0, {}, &refusal).empty());
        CHECK(refusal == "No chords to insert");
        CHECK(store.insertChords(0, {ChordSpec{kC, kNaN}}, &refusal).empty());
        CHECK(refusal == "Chord lengths must be finite");
        CHECK(store.appendChord(kC, kNaN, 100, std::nullopt, &refusal) == kNoEventId);
        CHECK(refusal == "Chord lengths must be finite");
        CHECK(store.doc() == reference.doc());
        CHECK(sameHistoryTop(store, reference));
        CHECK(store.nextId() == reference.nextId());
    }
    {
        DocumentStore store;
        for (int i = 0; i < kMaxChords; ++i) {
            REQUIRE(store.appendChord(kC, 1.0) != kNoEventId);
        }
        const DocumentStore reference = store;
        CHECK(store.appendChord(kC, 1.0, 100, std::nullopt, &refusal) == kNoEventId);
        CHECK(refusal == "At most " + std::to_string(kMaxChords) + " chords");
        CHECK(store.insertChords(0, {ChordSpec{kC}}, &refusal).empty());
        CHECK(refusal == "At most " + std::to_string(kMaxChords) + " chords");
        CHECK(store.doc() == reference.doc());
        CHECK(sameHistoryTop(store, reference));
    }
    {
        DocumentStore store(INT_MAX);
        CHECK(store.appendChord(kC, 1.0, 100, std::nullopt, &refusal) == kNoEventId);
        CHECK(refusal == "No event ids are left");
        CHECK(store.doc().events.empty());
        CHECK_FALSE(store.undo());
    }
}

TEST_CASE("appendProgression / replaceProgression: the progressionRefusal pre-checks carry a reason") {
    std::string refusal;
    DocumentStore store = threeChords();
    const DocumentStore reference = store;
    CHECK_FALSE(store.appendProgression({}, "A", &refusal));
    CHECK(refusal == "The progression is empty");
    CHECK_FALSE(store.replaceProgression({{kC, kNaN}}, "A", &refusal));
    CHECK(refusal == "Chord lengths must be finite");
    const std::vector<std::pair<Chord, double>> tooMany(static_cast<std::size_t>(kMaxChords) - 2, {kC, 1.0});
    CHECK_FALSE(store.appendProgression(tooMany, "A", &refusal));
    CHECK(refusal == "At most " + std::to_string(kMaxChords) + " chords");
    CHECK(store.doc() == reference.doc());
    CHECK(sameHistoryTop(store, reference));
    CHECK(store.replaceProgression(tooMany, "A", &refusal));  // alone they fit
    CHECK(refusal.empty());
    DocumentStore noIds(INT_MAX - 1);
    CHECK_FALSE(noIds.replaceProgression({{kC, 1.0}, {kF, 1.0}}, "A", &refusal));
    CHECK(refusal == "No event ids are left");
    DocumentStore noSections;
    noSections.replace(Document{}, 1, INT_MAX);
    CHECK_FALSE(noSections.appendProgression({{kC, 1.0}}, "A", &refusal));
    CHECK(refusal == "No section ids are left");
}

// --- the track ids of the history ---------------------------------------------------------------------------------

TEST_CASE("store: historyTrackIds lists every track id an undo or redo snapshot holds, sorted, once") {
    using Ids = std::vector<int>;
    DocumentStore store;
    CHECK(store.historyTrackIds().empty());
    store.appendChord(Chord{0, &chordType("maj")}, 4.0, 100);
    const int a = store.addTrack(TrackRole::Bass);
    CHECK(store.historyTrackIds().empty());  // the snapshots before it hold no track
    const int b = store.addTrack(TrackRole::Lead);
    CHECK(store.historyTrackIds() == Ids{a});
    REQUIRE(store.removeTrack(a));
    CHECK(store.historyTrackIds() == Ids{a, b});  // a and b each held by several snapshots: listed once

    REQUIRE(store.undo());                         // the redo snapshot holds b alone
    CHECK(store.historyTrackIds() == Ids{a, b});
    REQUIRE(store.undo());
    CHECK(store.historyTrackIds() == Ids{a, b});   // a in the undo stack, a and b in the redo stack
    REQUIRE(store.redo());
    CHECK(store.historyTrackIds() == Ids{a, b});

    // A commit after an undo clears the redo stack: b was only there.
    REQUIRE(store.undo());
    REQUIRE(store.doc().tracks.size() == 1);
    const int c = store.addTrack(TrackRole::Other);
    REQUIRE(c > b);  // ids are never reused, even after undo
    CHECK(store.historyTrackIds() == Ids{a});

    // More than kMaxUndoDepth commits: the snapshots that held c drop off.
    REQUIRE(store.removeTrack(c));
    CHECK(store.historyTrackIds() == Ids{a, c});
    for (std::size_t i = 0; i < DocumentStore::kMaxUndoDepth; ++i) {
        store.setVelocity(store.doc().events[0].id, i % 2 == 0 ? 90 : 100);
    }
    CHECK(store.historyTrackIds() == Ids{a});

    // A load clears both stacks.
    store.replace(store.doc(), store.nextId(), store.nextSectionId(), store.nextTrackId(), store.nextNoteId());
    CHECK(store.historyTrackIds().empty());
}

// --- Section variation records (section variations plan D1-D3) ---------------------------

namespace {

/// Seven chords (ids 1..7, four beats each) in three sections: "Chorus" (id 1) on chords 1-3, "Chorus 2" (id 2) on
/// 4-6, a Different ending of section 1 at take 3, and "Outro" (id 3) on chord 7. Counters derived.
DocumentStore withVariation() {
    Document doc;
    for (int i = 0; i < 7; ++i) {
        doc.events.push_back(ChordEvent{i + 1, chord(i, "maj"), 4.0, 100});
    }
    doc.sections.push_back(Section{1, "Chorus", 0, 0});
    doc.sections.push_back(Section{2, "Chorus 2", 1, 3, SectionVariation{VariationKind::Ending, 3, 1}});
    doc.sections.push_back(Section{3, "Outro", 2, 6});
    DocumentStore store;
    store.replace(std::move(doc), 8);
    return store;
}

const SectionVariation kEnding3{VariationKind::Ending, 3, 1};

const Section& sectionById(const DocumentStore& store, int id) {
    const int s = store.findSectionIndex(id);
    REQUIRE(s >= 0);
    return store.doc().sections[static_cast<std::size_t>(s)];
}

}  // namespace

TEST_CASE("section variation: a record compares, and sectionsWellFormed checks take and source") {
    DocumentStore store = withVariation();
    CHECK(sectionsWellFormed(store.doc()));
    CHECK(sectionById(store, 2).variation == kEnding3);
    Document doc = store.doc();
    Section plain = doc.sections[1];
    plain.variation.reset();
    CHECK(plain != doc.sections[1]);
    Section otherTake = doc.sections[1];
    otherTake.variation->take = 4;
    CHECK(otherTake != doc.sections[1]);
    SUBCASE("a take outside 0..5") {
        doc.sections[1].variation->take = 6;
        CHECK_FALSE(sectionsWellFormed(doc));
        doc.sections[1].variation->take = -1;
        CHECK_FALSE(sectionsWellFormed(doc));
        doc.sections[1].variation->take = 5;
        CHECK(sectionsWellFormed(doc));
    }
    SUBCASE("a kind outside the six") {
        doc.sections[1].variation->kind = static_cast<VariationKind>(kNumVariationKinds);
        CHECK_FALSE(sectionsWellFormed(doc));
        doc.sections[1].variation->kind = static_cast<VariationKind>(-1);
        CHECK_FALSE(sectionsWellFormed(doc));
        doc.sections[1].variation->kind = static_cast<VariationKind>(kNumVariationKinds - 1);
        CHECK(sectionsWellFormed(doc));
    }
    SUBCASE("a source outside 1..INT_MAX-1") {
        doc.sections[1].variation->sourceSectionId = 0;
        CHECK_FALSE(sectionsWellFormed(doc));
        doc.sections[1].variation->sourceSectionId = INT_MAX;
        CHECK_FALSE(sectionsWellFormed(doc));
        doc.sections[1].variation->sourceSectionId = INT_MAX - 1;  // missing, but a possible id
        CHECK(sectionsWellFormed(doc));
    }
    SUBCASE("the section's own id as source") {
        doc.sections[1].variation->sourceSectionId = 2;
        CHECK_FALSE(sectionsWellFormed(doc));
    }
}

TEST_CASE("section variation: a derived section counter skips record sources (D2)") {
    Document doc;
    doc.events.push_back(ChordEvent{1, kC, 4.0, 100});
    doc.events.push_back(ChordEvent{2, kF, 4.0, 100});
    doc.sections.push_back(Section{1, "Chorus", 0, 0});
    doc.sections.push_back(Section{2, "Chorus 2", 1, 1, SectionVariation{VariationKind::Colour, 0, 9}});
    DocumentStore store;
    store.replace(doc, 3);  // counter 0: derived
    CHECK(store.nextSectionId() == 10);
    CHECK(store.addSection(0) == kNoSectionId);  // a section starts there already
    store.removeSection(2);
    CHECK(store.addSection(1) == 10);  // never 9: the record named it
    REQUIRE(store.undo());
    REQUIRE(store.undo());
    CHECK(sectionById(store, 2).variation == SectionVariation{VariationKind::Colour, 0, 9});
    REQUIRE(store.redo());
    REQUIRE(store.redo());
    CHECK(store.findSectionIndex(9) < 0);
    CHECK(store.findSectionIndex(10) >= 0);
}

TEST_CASE("section variation: undo and redo restore the record") {
    DocumentStore store = withVariation();
    const Document before = store.doc();
    store.removeSection(2);
    CHECK(store.findSectionIndex(2) < 0);  // removing the section drops its record with it
    REQUIRE(store.undo());
    CHECK(store.doc() == before);
    CHECK(sectionById(store, 2).variation == kEnding3);
    REQUIRE(store.redo());
    CHECK(store.findSectionIndex(2) < 0);
}

TEST_CASE("section variation: rename, colour and moving the start keep the record") {
    DocumentStore store = withVariation();
    store.renameSection(2, "Big chorus");
    CHECK(sectionById(store, 2).variation == kEnding3);
    store.setSectionColour(2, 5);
    CHECK(sectionById(store, 2).variation == kEnding3);
    store.moveSectionStart(2, 4);
    CHECK(sectionById(store, 2).firstEventIndex == 4);
    CHECK(sectionById(store, 2).variation == kEnding3);
    SUBCASE("a reorder past the next section") {
        store.moveSectionStart(3, 2);  // Outro now starts before the variation
        REQUIRE(store.doc().sections[1].id == 3);
        CHECK(store.doc().sections[2].variation == kEnding3);
        CHECK(store.doc().sections[1].variation == std::nullopt);
    }
}

TEST_CASE("section variation: the source removed, or replaced by a preset, keeps the record") {
    DocumentStore store = withVariation();
    SUBCASE("source removed") {
        store.removeSection(1);  // the first section's chords join the variation, which moves to 0
        CHECK(sectionById(store, 2).firstEventIndex == 0);
        CHECK(sectionById(store, 2).variation == kEnding3);
    }
    SUBCASE("source replaced by a preset") {
        REQUIRE(store.loadIntoSection(1, SectionPlace::Replace, {{kC, 4.0}, {kF, 4.0}}, "Axis"));
        CHECK(sectionById(store, 1).variation == std::nullopt);
        CHECK(sectionById(store, 2).variation == kEnding3);  // still names section 1, which kept its id
    }
}

TEST_CASE("section variation: chord removals take the record with the section, pinned-first excepted") {
    SUBCASE("removing the variation's start chord drops the section and its record") {
        DocumentStore store = withVariation();
        REQUIRE(store.removeChord(4));
        CHECK(store.findSectionIndex(2) < 0);
        CHECK(sectionsWellFormed(store.doc()));
    }
    SUBCASE("a variation first in the document stays on the new first chord") {
        Document doc;
        doc.events.push_back(ChordEvent{1, kC, 4.0, 100});
        doc.events.push_back(ChordEvent{2, kF, 4.0, 100});
        doc.events.push_back(ChordEvent{3, kG, 4.0, 100});
        doc.sections.push_back(Section{4, "Chorus 2", 0, 0, SectionVariation{VariationKind::Turnaround, 1, 1}});
        doc.sections.push_back(Section{5, "Outro", 1, 2});
        DocumentStore store;
        store.replace(doc, 4);
        REQUIRE(store.removeChord(1));
        REQUIRE(store.doc().sections.size() == 2);
        CHECK(store.doc().sections[0].id == 4);
        CHECK(store.doc().sections[0].firstEventIndex == 0);
        CHECK(store.doc().sections[0].variation == SectionVariation{VariationKind::Turnaround, 1, 1});
    }
    SUBCASE("removing the first section moves its chords to the next, the variation") {
        DocumentStore store = withVariation();
        store.removeSection(1);
        CHECK(store.doc().sections.front().id == 2);
        CHECK(store.doc().sections.front().variation == kEnding3);
    }
}

TEST_CASE("section variation: a paste at a non-zero start moves the sections with their records") {
    DocumentStore store = withVariation();
    REQUIRE(store.insertChords(1, {spec(kC, 4.0), spec(kF, 4.0)}).size() == 2);
    CHECK(sectionById(store, 2).firstEventIndex == 5);
    CHECK(sectionById(store, 2).variation == kEnding3);
    CHECK(sectionById(store, 3).firstEventIndex == 8);
}

TEST_CASE("section variation: preset Before and After beside a variation leave it alone") {
    DocumentStore store = withVariation();
    REQUIRE(store.loadIntoSection(2, SectionPlace::Before, {{kC, 4.0}}, "Axis"));
    REQUIRE(store.loadIntoSection(2, SectionPlace::After, {{kF, 4.0}}, "Axis"));
    CHECK(sectionById(store, 2).variation == kEnding3);
    CHECK(sectionById(store, 2).firstEventIndex == 4);
    for (const Section& s : store.doc().sections) {
        if (s.id != 2) {
            CHECK(s.variation == std::nullopt);
        }
    }
}

TEST_CASE("section variation: a preset Replace on the variation itself clears its record (Q4)") {
    DocumentStore store = withVariation();
    const int track = store.addTrack(TrackRole::Bass);
    REQUIRE(store.insertNotes(track, {NoteSpec{40, 3 * 3840 + 120, 240}}).size() == 1);  // on chord 4, the variation's
    const Document before = store.doc();
    REQUIRE(store.loadIntoSection(2, SectionPlace::Replace, {{kC, 4.0}, {kF, 4.0}}, "Axis"));
    const Document after = store.doc();
    CHECK(sectionById(store, 2).variation == std::nullopt);
    CHECK(store.doc().tracks.front().notes.empty());
    REQUIRE(store.undo());
    CHECK(store.doc() == before);
    CHECK(sectionById(store, 2).variation == kEnding3);
    CHECK(store.doc().tracks.front().notes.size() == 1);
    REQUIRE(store.redo());
    CHECK(store.doc() == after);
    CHECK(sectionById(store, 2).variation == std::nullopt);
}

TEST_CASE("section variation: addSection inside a variation keeps the record on its first part only") {
    DocumentStore store = withVariation();
    const int added = store.addSection(4, "Bridge");
    REQUIRE(added == 4);
    CHECK(sectionById(store, 2).variation == kEnding3);
    CHECK(sectionById(store, added).variation == std::nullopt);
}
