#include "doctest.h"

#include "chordlab/chord.h"
#include "chordlab/document.h"
#include "chordlab/fit.h"
#include "chordlab/guide.h"
#include "chordlab/meter.h"
#include "chordlab/pitch.h"
#include "chordlab/tracks.h"

#include <cstdint>
#include <string_view>
#include <vector>

using namespace chordlab;

namespace {

Chord chord(PitchClass root, std::string_view typeId) {
    return Chord{root, &chordType(typeId)};
}

constexpr PitchClass C = 0, D = 2, E = 4, F = 5, G = 7, A = 9, B = 11;

const Key kCIonian{{'C', 0}, Mode::Ionian};

/// A store with the key set to C Ionian explicitly, so nothing depends on a fresh document's default.
DocumentStore cMajorStore() {
    DocumentStore store;
    store.setProjectKey(kCIonian);
    store.setBrowsedKey(kCIonian);
    return store;
}

/// C (id 1), Am (id 2), G (id 3), four beats each in 4/4, C major, plus an empty Lead track (id 1). Chord 2 spans
/// ticks 3840..7680.
DocumentStore cAmG() {
    DocumentStore store = cMajorStore();
    store.appendChord(chord(C, "maj"), 4.0, 100);
    store.appendChord(chord(A, "min"), 4.0, 100);
    store.appendChord(chord(G, "maj"), 4.0, 100);
    REQUIRE(store.addTrack(TrackRole::Lead) == 1);
    return store;
}

/// One note on track 1 starting at absolute tick `start`; returns its id.
int addNote(DocumentStore& store, int pitch, std::int64_t start, std::int64_t length, int trackId = 1) {
    const std::vector<int> ids = store.insertNotes(trackId, {NoteSpec{pitch, start, length, 100}});
    REQUIRE(ids.size() == 1);
    return ids[0];
}

/// `cAmG` with the worked check's melody over chord 2: F4 (65) at 3840 for 1920, A4 (69) at 5760 for 960, C5 (72) at
/// 6720 for 960; the note selection cleared (`insertNotes` selects what it inserts).
DocumentStore workedCheck() {
    DocumentStore store = cAmG();
    addNote(store, 65, 3840, 1920);
    addNote(store, 69, 5760, 960);
    addNote(store, 72, 6720, 960);
    store.setNoteSelection(kNoTrackId, {});
    return store;
}

std::vector<int> pitches(const FitNotes& r) {
    std::vector<int> out;
    for (const FitNote& n : r.notes) out.push_back(n.pitch);
    return out;
}

std::vector<std::int64_t> weights(const FitNotes& r) {
    std::vector<std::int64_t> out;
    for (const FitNote& n : r.notes) out.push_back(n.weight);
    return out;
}

using Ints = std::vector<std::int64_t>;

const NoteSelection kNoSelection{};

/// The fit of the worked check's notes (11520 ticks of weight) over `c`, as a Lead track hears it.
int workedFit(const Chord& c) {
    const DocumentStore store = workedCheck();
    const FitNotes r = fitNotes(store.doc(), 1, 2, kNoSelection);
    REQUIRE(r.notes.size() == 3);
    return fitHundredths(r.notes, harmonicGuide(c, kCIonian), TrackRole::Lead);
}

}  // namespace

TEST_CASE("fitNotes: the worked check's three notes, weighted by overlap and beat") {
    const DocumentStore store = workedCheck();
    const FitNotes r = fitNotes(store.doc(), 1, 2, kNoSelection);
    CHECK(pitches(r) == std::vector<int>{65, 69, 72});
    // 1920 x 3, 960 x 3, 960 x 3: each starts inside chord 2 on a beat (3840, 5760 and 6720 are multiples of 960).
    CHECK(weights(r) == Ints{5760, 2880, 2880});
    CHECK_FALSE(r.selectedOnly);
}

TEST_CASE("fitNotes: an off-beat note counts two thirds") {
    DocumentStore store = cAmG();
    addNote(store, 60, 3840 + 480, 480);
    addNote(store, 62, 3840 + 960, 480);
    const FitNotes r = fitNotes(store.doc(), 1, 2, kNoSelection);
    // 3840 + 480 is off the 960 pulse: 480 x 2 = 960. 3840 + 960 is on it: 480 x 3 = 1440.
    CHECK(weights(r) == Ints{960, 1440});
}

TEST_CASE("fitNotes: the chord's own start is a beat even off the pulse grid") {
    DocumentStore store = cMajorStore();
    store.appendChord(chord(C, "maj"), 0.5, 100);  // 0..480
    store.appendChord(chord(A, "min"), 4.0, 100);  // 480..4320
    store.appendChord(chord(G, "maj"), 4.0, 100);  // 4320..8160
    REQUIRE(store.addTrack(TrackRole::Lead) == 1);
    addNote(store, 60, 480, 240);
    addNote(store, 62, 960, 240);
    addNote(store, 64, 1200, 240);
    const FitNotes r = fitNotes(store.doc(), 1, 2, kNoSelection);
    // 480 is the chord's start: 240 x 3 = 720. 960 is on the pulse: 240 x 3 = 720. 1200 is neither: 240 x 2 = 480.
    CHECK(weights(r) == Ints{720, 720, 480});
}

TEST_CASE("fitNotes: in 6/8 the beat is the dotted quarter, in 7/8 the eighth") {
    {
        DocumentStore store = cMajorStore();
        store.setMeter(Meter{6, 8});
        store.appendChord(chord(C, "maj"), 3.0, 100);  // 0..2880
        REQUIRE(store.addTrack(TrackRole::Lead) == 1);
        addNote(store, 60, 1440, 240);
        addNote(store, 62, 960, 240);
        const FitNotes r = fitNotes(store.doc(), 1, 1, kNoSelection);
        // The pulse is 1440: the note at 960 comes first in note order. 960 is off it: 240 x 2 = 480. 1440 is on
        // it: 240 x 3 = 720.
        CHECK(pitches(r) == std::vector<int>{62, 60});
        CHECK(weights(r) == Ints{480, 720});
    }
    {
        DocumentStore store = cMajorStore();
        store.setMeter(Meter{7, 8});
        store.appendChord(chord(C, "maj"), 3.5, 100);  // 0..3360
        REQUIRE(store.addTrack(TrackRole::Lead) == 1);
        addNote(store, 60, 480, 240);
        addNote(store, 62, 240, 240);
        const FitNotes r = fitNotes(store.doc(), 1, 1, kNoSelection);
        // The pulse is 480: 240 is off it: 240 x 2 = 480. 480 is on it: 240 x 3 = 720.
        CHECK(pitches(r) == std::vector<int>{62, 60});
        CHECK(weights(r) == Ints{480, 720});
    }
}

TEST_CASE("fitNotes: a note held over a boundary counts by its overlap") {
    DocumentStore store = cAmG();
    addNote(store, 60, 1920, 3840);  // 1920..5760, anchored in chord 1
    {
        const FitNotes over2 = fitNotes(store.doc(), 1, 2, kNoSelection);
        // Overlap with chord 2 [3840, 7680) is 1920; the note starts outside chord 2: 1920 x 2 = 3840.
        CHECK(weights(over2) == Ints{3840});
        const FitNotes over1 = fitNotes(store.doc(), 1, 1, kNoSelection);
        // Overlap with chord 1 [0, 3840) is 1920; it starts inside, on the pulse (1920 = 2 x 960): 1920 x 3 = 5760.
        CHECK(weights(over1) == Ints{5760});
    }
    // A note that ends exactly on the boundary does not reach the next chord.
    DocumentStore store2 = cAmG();
    addNote(store2, 62, 1920, 1920);  // 1920..3840
    CHECK(fitNotes(store2.doc(), 1, 2, kNoSelection).notes.empty());
    CHECK(fitNotes(store2.doc(), 1, 1, kNoSelection).notes.size() == 1);
}

TEST_CASE("fitNotes: boundaries are the rounded cumulative ones") {
    DocumentStore store = cMajorStore();
    for (int i = 0; i < 3; ++i) store.appendChord(chord(C, "maj"), 0.2506, 100);  // boundaries 0, 241, 481, 722
    REQUIRE(store.addTrack(TrackRole::Lead) == 1);
    addNote(store, 60, 241, 240);  // 241..481: chord 2 exactly
    addNote(store, 62, 240, 60);   // 240..300: straddles the first boundary
    const FitNotes r2 = fitNotes(store.doc(), 1, 2, kNoSelection);
    // The pitch 62 note (start 240) comes first. Over chord 2 it overlaps 300 - 241 = 59 ticks, starts outside: 59 x 2.
    // The pitch 60 note starts on chord 2's start and fills it: 240 x 3.
    CHECK(pitches(r2) == std::vector<int>{62, 60});
    CHECK(weights(r2) == Ints{118, 720});
    const FitNotes r1 = fitNotes(store.doc(), 1, 1, kNoSelection);
    // Over chord 1 [0, 241): the pitch 62 note overlaps 241 - 240 = 1 tick, starts inside, off the pulse: 1 x 2.
    // The pitch 60 note starts at 241, outside chord 1, and overlaps nothing.
    CHECK(pitches(r1) == std::vector<int>{62});
    CHECK(weights(r1) == Ints{2});
    // Chord 3 [481, 722): neither note reaches it.
    CHECK(fitNotes(store.doc(), 1, 3, kNoSelection).notes.empty());
}

TEST_CASE("fitNotes: a note of the greatest length is clipped to the target") {
    DocumentStore store = cAmG();
    // The store clamps the length into [30, kMaxNoteTick - start]: at start 0, kMaxNoteTick (the greatest it accepts).
    const int id = addNote(store, 60, 0, kMaxNoteTick);
    REQUIRE(store.doc().tracks[0].notes[0].id == id);
    REQUIRE(store.doc().tracks[0].notes[0].lengthTicks == kMaxNoteTick);
    const FitNotes r = fitNotes(store.doc(), 1, 2, kNoSelection);
    // The note starts outside chord 2 and covers it whole: 3840 x 2.
    CHECK(weights(r) == Ints{7680});
}

TEST_CASE("fitNotes: inactive notes, other tracks, unknown ids, an empty progression") {
    SUBCASE("a note made inactive by setLength never counts") {
        DocumentStore store = cAmG();
        addNote(store, 60, 3840 + 2000, 240);  // chord 2, offset 2000
        REQUIRE(fitNotes(store.doc(), 1, 2, kNoSelection).notes.size() == 1);
        REQUIRE(store.setLength(2, 1.0));  // chord 2 is now 960 ticks long: offset 2000 is past its end
        CHECK(fitNotes(store.doc(), 1, 1, kNoSelection).notes.empty());
        CHECK(fitNotes(store.doc(), 1, 2, kNoSelection).notes.empty());
        CHECK(fitNotes(store.doc(), 1, 3, kNoSelection).notes.empty());
        CHECK(chordsWithNotes(store.doc(), 1).empty());
    }
    SUBCASE("a second track's notes never count; a muted track's do") {
        DocumentStore store = cAmG();
        REQUIRE(store.addTrack(TrackRole::Bass) == 2);
        addNote(store, 36, 3840, 960, 2);
        CHECK(fitNotes(store.doc(), 1, 2, kNoSelection).notes.empty());
        CHECK(fitNotes(store.doc(), 2, 2, kNoSelection).notes.size() == 1);
        REQUIRE(store.setTrackMute(2, true));
        CHECK(fitNotes(store.doc(), 2, 2, kNoSelection).notes.size() == 1);
        CHECK(chordsWithNotes(store.doc(), 2) == std::vector<int>{2});
    }
    SUBCASE("unknown track or chord") {
        const DocumentStore store = workedCheck();
        CHECK(fitNotes(store.doc(), 99, 2, kNoSelection).notes.empty());
        CHECK(fitNotes(store.doc(), 1, 99, kNoSelection).notes.empty());
        CHECK(chordsWithNotes(store.doc(), 99).empty());
    }
    SUBCASE("a document without chords") {
        DocumentStore store = cMajorStore();
        REQUIRE(store.addTrack(TrackRole::Lead) == 1);
        CHECK(fitNotes(store.doc(), 1, 1, kNoSelection).notes.empty());
        CHECK(chordsWithNotes(store.doc(), 1) == std::vector<int>{});
    }
}

TEST_CASE("fitNotes: two or more selected counting notes count alone") {
    DocumentStore store = workedCheck();  // note ids 1, 2, 3 (F, A, C)
    SUBCASE("two selected give those two") {
        const FitNotes r = fitNotes(store.doc(), 1, 2, NoteSelection{1, {1, 3}});
        CHECK(pitches(r) == std::vector<int>{65, 72});
        CHECK(weights(r) == Ints{5760, 2880});
        CHECK(r.selectedOnly);
    }
    SUBCASE("one selected gives all three") {
        const FitNotes r = fitNotes(store.doc(), 1, 2, NoteSelection{1, {2}});
        CHECK(r.notes.size() == 3);
        CHECK_FALSE(r.selectedOnly);
    }
    SUBCASE("two selected, one of them over another chord, gives all three") {
        const int g = addNote(store, 67, 7680, 960);  // over chord 3
        const FitNotes r = fitNotes(store.doc(), 1, 2, NoteSelection{1, {1, g}});
        CHECK(r.notes.size() == 3);
        CHECK_FALSE(r.selectedOnly);
    }
    SUBCASE("a selection on another track gives all three") {
        REQUIRE(store.addTrack(TrackRole::Bass) == 2);
        const FitNotes r = fitNotes(store.doc(), 1, 2, NoteSelection{2, {1, 2}});
        CHECK(r.notes.size() == 3);
        CHECK_FALSE(r.selectedOnly);
    }
    SUBCASE("the same id twice counts as one note") {
        const FitNotes once = fitNotes(store.doc(), 1, 2, NoteSelection{1, {1, 1}});
        CHECK(once.notes.size() == 3);
        CHECK_FALSE(once.selectedOnly);
        const FitNotes two = fitNotes(store.doc(), 1, 2, NoteSelection{1, {1, 1, 2}});
        CHECK(pitches(two) == std::vector<int>{65, 69});
        CHECK(two.selectedOnly);
    }
}

TEST_CASE("chordsWithNotes") {
    SUBCASE("the worked check gives chord 2") {
        const DocumentStore store = workedCheck();
        CHECK(chordsWithNotes(store.doc(), 1) == std::vector<int>{2});
    }
    SUBCASE("a note held over the boundary adds chord 1") {
        DocumentStore store = workedCheck();
        addNote(store, 60, 1920, 3840);  // 1920..5760: chords 1 and 2
        CHECK(chordsWithNotes(store.doc(), 1) == std::vector<int>{1, 2});
    }
    SUBCASE("an empty track gives nothing") {
        const DocumentStore store = cAmG();
        CHECK(chordsWithNotes(store.doc(), 1).empty());
    }
}

TEST_CASE("fitHundredths: the worked check, by the guide's roles") {
    // Notes F (65) 5760, A (69) 2880, C (72) 2880: total weight 11520. Each value is 100 x the average role value.
    CHECK(workedFit(chord(F, "maj")) == 100);  // F A C are all chord tones: 100
    CHECK(workedFit(chord(D, "m7")) == 100);  // D F A C: all chord tones
    // Dm: C is a Tension (40): (576000 + 288000 + 115200) / 11520 = 979200 / 11520 = 85.
    CHECK(workedFit(chord(D, "min")) == 85);
    // Am: F is Avoid (-60): (-345600 + 288000 + 288000) / 11520 = 230400 / 11520 = 20.
    CHECK(workedFit(chord(A, "min")) == 20);
    // C: F Avoid, A Tension, C root: (-345600 + 115200 + 288000) / 11520 = 57600 / 11520 = 5.
    CHECK(workedFit(chord(C, "maj")) == 5);
    // G: F Tension, A Tension, C Avoid: (230400 + 115200 - 172800) / 11520 = 172800 / 11520 = 15.
    CHECK(workedFit(chord(G, "maj")) == 15);
    // G7: F chord tone, A Tension, C Avoid: (576000 + 115200 - 172800) / 11520 = 518400 / 11520 = 45.
    CHECK(workedFit(chord(G, "7")) == 45);
    // Em: F Avoid, A Tension, C Avoid: (-345600 + 115200 - 172800) / 11520 = -403200 / 11520 = -35.
    CHECK(workedFit(chord(E, "min")) == -35);
    // Bdim: F chord tone, A Tension, C Avoid: (576000 + 115200 - 172800) / 11520 = 518400 / 11520 = 45.
    CHECK(workedFit(chord(B, "dim")) == 45);
}

TEST_CASE("fitHundredths: on a Bass track the root counts double a chord tone") {
    const std::vector<FitNote> notes{{38, 1000}, {45, 1000}};  // D2 and A2, equal weight
    const Guide dm = harmonicGuide(chord(D, "min"), kCIonian);
    const Guide am = harmonicGuide(chord(A, "min"), kCIonian);
    const Guide f = harmonicGuide(chord(F, "maj"), kCIonian);
    // Dm: D root 100, A chord tone (Bass 50, Lead 100): Bass (100 + 50) / 2 = 75, Lead 100.
    CHECK(fitHundredths(notes, dm, TrackRole::Bass) == 75);
    CHECK(fitHundredths(notes, dm, TrackRole::Lead) == 100);
    // Am: A root 100, D Tension 40: (100 + 40) / 2 = 70 on both.
    CHECK(fitHundredths(notes, am, TrackRole::Bass) == 70);
    CHECK(fitHundredths(notes, am, TrackRole::Lead) == 70);
    // F: D Tension 40, A chord tone (Bass 50, Lead 100): Bass (40 + 50) / 2 = 45, Lead (40 + 100) / 2 = 70.
    CHECK(fitHundredths(notes, f, TrackRole::Bass) == 45);
    CHECK(fitHundredths(notes, f, TrackRole::Lead) == 70);
}

TEST_CASE("fitHundredths: halves round away from zero") {
    const Guide c = harmonicGuide(chord(C, "maj"), kCIonian);
    // Bass over C: C root 100 (x3), G chord tone 50: (300 + 50) / 4 = 87.5, rounded to 88.
    CHECK(fitHundredths({{36, 1}, {48, 1}, {60, 1}, {43, 1}}, c, TrackRole::Bass) == 88);
    // F Avoid (-60) x3 and G 50: (-180 + 50) / 4 = -32.5, rounded away from zero to -33.
    CHECK(fitHundredths({{41, 1}, {53, 1}, {65, 1}, {43, 1}}, c, TrackRole::Bass) == -33);
    CHECK(fitHundredths({}, c, TrackRole::Bass) == 0);
}

TEST_CASE("fitHundredths: passing notes and a suspension") {
    SUBCASE("a scale run in eighths") {
        DocumentStore store = cAmG();
        addNote(store, 60, 0, 480);    // C4 on the beat
        addNote(store, 62, 480, 480);  // D4 off
        addNote(store, 64, 960, 480);  // E4 on
        addNote(store, 65, 1440, 480);  // F4 off
        const FitNotes r = fitNotes(store.doc(), 1, 1, kNoSelection);
        REQUIRE(weights(r) == Ints{1440, 960, 1440, 960});
        // Over C (Lead): C 100, D Tension 40, E 100, F Avoid -60, total weight 4800:
        // (144000 + 38400 + 144000 - 57600) / 4800 = 268800 / 4800 = 56.
        CHECK(fitHundredths(r.notes, harmonicGuide(chord(C, "maj"), kCIonian), TrackRole::Lead) == 56);
    }
    SUBCASE("a suspension") {
        DocumentStore store = cAmG();
        addNote(store, 65, 0, 1920);     // F4 held two beats
        addNote(store, 64, 1920, 1920);  // then E4 two beats, both on the beat
        const FitNotes r = fitNotes(store.doc(), 1, 1, kNoSelection);
        REQUIRE(weights(r) == Ints{5760, 5760});
        // Over C: F Avoid -60, E chord tone 100: (-60 + 100) / 2 = 20.
        CHECK(fitHundredths(r.notes, harmonicGuide(chord(C, "maj"), kCIonian), TrackRole::Lead) == 20);
        // Over F: F root 100, E Tension 40 (its 7): (100 + 40) / 2 = 70.
        CHECK(fitHundredths(r.notes, harmonicGuide(chord(F, "maj"), kCIonian), TrackRole::Lead) == 70);
    }
}
