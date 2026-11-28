#include "doctest.h"

#include "chordlab/chord.h"
#include "chordlab/document.h"
#include "chordlab/fit.h"
#include "chordlab/guide.h"
#include "chordlab/identify.h"
#include "chordlab/meter.h"
#include "chordlab/pitch.h"
#include "chordlab/scale.h"
#include "chordlab/suggest.h"
#include "chordlab/tracks.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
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

/// The numbers a fit list ranks one candidate by (fit design F3 to F5), recomputed here from the public functions
/// so that a list can be checked against them: the fit, the follow and lead scores, and the raw context.
struct Placement {
    Chord chord;
    int fit;
    int follow;
    int lead;
    int raw;
};

/// Every candidate of the fit list of track `trackId` over chord `eventId` with no note selection, in candidate
/// order (the pool, then the target's chord, then the chord the notes spell, each once), placed as F5 places it.
std::vector<Placement> placements(const Document& doc, int eventId, int trackId = 1) {
    const FitNotes counted = fitNotes(doc, trackId, eventId, kNoSelection);
    TrackRole role = TrackRole::Other;
    for (const Track& t : doc.tracks) {
        if (t.id == trackId) role = t.role;
    }
    std::size_t index = 0;
    while (index < doc.events.size() && doc.events[index].id != eventId) ++index;
    REQUIRE(index < doc.events.size());

    std::vector<Chord> candidates = suggestionPool(doc.projectKey, doc.browsedKey);
    const auto add = [&](const Chord& c) {
        if (std::find(candidates.begin(), candidates.end(), c) == candidates.end()) candidates.push_back(c);
    };
    add(doc.events[index].chord);
    std::vector<int> pitches;
    for (const FitNote& n : counted.notes) pitches.push_back(n.pitch);
    if (const std::optional<HeardChord> heard = identifyChord(pitches)) add(heard->chord);

    const Chord* previous = index > 0 ? &doc.events[index - 1].chord : nullptr;
    const std::vector<int> follow = suggestionHundredths(previous, candidates, doc.projectKey, doc.browsedKey);
    const std::vector<int> lead = index + 1 < doc.events.size()
                                      ? leadHundredths(candidates, doc.events[index + 1].chord, doc.projectKey,
                                                       doc.browsedKey)
                                      : std::vector<int>(candidates.size(), 0);
    int best = follow[0] + lead[0];
    for (std::size_t i = 0; i < candidates.size(); ++i) best = std::max(best, follow[i] + lead[i]);
    std::vector<Placement> out;
    for (std::size_t i = 0; i < candidates.size(); ++i) {
        const int fit = fitHundredths(counted.notes, harmonicGuide(candidates[i], doc.projectKey), role);
        out.push_back(Placement{candidates[i], fit, follow[i], lead[i], follow[i] + lead[i] - best});
    }
    return out;
}

const Placement& placementOf(const std::vector<Placement>& all, const Chord& c) {
    const auto it = std::find_if(all.begin(), all.end(), [&](const Placement& p) { return p.chord == c; });
    REQUIRE(it != all.end());
    return *it;
}

/// F5's context written out: 20 % of the raw context, truncated toward zero, at least -20.
int expectedContext(int raw) {
    return std::max(-20, raw * 20 / 100);
}

detail::FitOrderKey keyOf(const FitRow& row, const std::vector<Placement>& all) {
    return detail::FitOrderKey{row.rank, row.fit, placementOf(all, row.chord).raw, row.chord};
}

std::vector<std::string> labels(const FitList& list) {
    std::vector<std::string> out;
    for (const FitRow& row : list.rows) out.push_back(row.label);
    return out;
}

int rowsWithRoot(const FitList& list, PitchClass root) {
    return static_cast<int>(std::count_if(list.rows.begin(), list.rows.end(),
                                          [&](const FitRow& row) { return row.chord.root == root; }));
}

int rowsMarkedNow(const FitList& list) {
    return static_cast<int>(
        std::count_if(list.rows.begin(), list.rows.end(), [](const FitRow& row) { return row.now; }));
}

int rowsMarkedFromNotes(const FitList& list) {
    return static_cast<int>(
        std::count_if(list.rows.begin(), list.rows.end(), [](const FitRow& row) { return row.fromNotes; }));
}

const FitRow& rowOf(const FitList& list, const Chord& c) {
    const auto it = std::find_if(list.rows.begin(), list.rows.end(), [&](const FitRow& r) { return r.chord == c; });
    REQUIRE(it != list.rows.end());
    return *it;
}

/// Whether a row carries one of the follow score's context sentences (cadence, resolution, preparation).
bool hasContextSentence(const FitRow& row) {
    for (const std::string& text : row.reasonTexts) {
        if (text.rfind("cadence (", 0) == 0 || text.rfind("resolves (", 0) == 0 || text.rfind("prepares (", 0) == 0) {
            return true;
        }
    }
    return false;
}

/// Two fit lists compared field by field (FitList has no operator==).
void checkSameList(const FitList& a, const FitList& b) {
    CHECK(a.trackId == b.trackId);
    CHECK(a.eventId == b.eventId);
    CHECK(a.targets == b.targets);
    CHECK(a.noteCount == b.noteCount);
    CHECK(a.selectedOnly == b.selectedOnly);
    REQUIRE(a.rows.size() == b.rows.size());
    for (std::size_t i = 0; i < a.rows.size(); ++i) {
        CHECK(a.rows[i].chord == b.rows[i].chord);
        CHECK(a.rows[i].label == b.rows[i].label);
        CHECK(a.rows[i].roman == b.rows[i].roman);
        CHECK(a.rows[i].fit == b.rows[i].fit);
        CHECK(a.rows[i].rank == b.rows[i].rank);
        CHECK(a.rows[i].now == b.rows[i].now);
        CHECK(a.rows[i].fromNotes == b.rows[i].fromNotes);
        CHECK(a.rows[i].reasonTexts == b.rows[i].reasonTexts);
    }
}

using Strings = std::vector<std::string>;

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
    SUBCASE("a note anchored in chord 1 that crosses the boundary counts for chord 2 as well; ending on it, not") {
        DocumentStore store = cAmG();  // an otherwise empty track; chord 1 spans 0..3840, chord 2 3840..7680
        const int id = addNote(store, 60, 1920, 3840);  // 1920..5760: anchored in chord 1, sounding into chord 2
        CHECK(chordsWithNotes(store.doc(), 1) == std::vector<int>{1, 2});
        REQUIRE(store.updateNotes(1, {NoteEdit{id, std::nullopt, std::nullopt, 1920, std::nullopt}}));  // 1920..3840
        CHECK(chordsWithNotes(store.doc(), 1) == std::vector<int>{1});
    }
    SUBCASE("an empty track gives nothing") {
        const DocumentStore store = cAmG();
        CHECK(chordsWithNotes(store.doc(), 1).empty());
    }
}

/// A selection of `ids` on track `trackId`, exactly as given (no sorting into note order).
NoteSelection selectionOf(int trackId, std::vector<int> ids) {
    NoteSelection selection;
    selection.trackId = trackId;
    selection.ids = std::move(ids);
    return selection;
}

TEST_CASE("fitOpening: the selection's chord, else the strip's, else the first with notes") {
    DocumentStore store = cAmG();
    const int inChord2 = addNote(store, 60, 3840, 960);  // chord 2 spans 3840..7680
    const int inChord3 = addNote(store, 67, 7680, 960);  // chord 3 spans 7680..11520
    REQUIRE(store.addTrack(TrackRole::Bass) == 2);
    const int otherTrack = addNote(store, 36, 0, 960, 2);  // chord 1 on track 2
    const Document& doc = store.doc();
    SUBCASE("a selected note gives its chord, the earliest by note order whatever the order of the ids") {
        CHECK(fitOpening(doc, 1, selectionOf(1, {inChord3}), kNoEventId) == 3);
        CHECK(fitOpening(doc, 1, selectionOf(1, {inChord3, inChord2}), kNoEventId) == 2);
        CHECK(fitOpening(doc, 1, selectionOf(1, {inChord2, inChord3}), 3) == 2);
        CHECK(fitOpening(doc, 1, selectionOf(1, {inChord3}), 1) == 3);  // the selection beats the anchor
    }
    SUBCASE("no selection: the anchor when it has notes, else the first chord with notes") {
        CHECK(fitOpening(doc, 1, kNoSelection, 3) == 3);
        CHECK(fitOpening(doc, 1, kNoSelection, 1) == 2);  // chord 1 has no notes on track 1
        CHECK(fitOpening(doc, 1, kNoSelection, kNoEventId) == 2);
        CHECK(fitOpening(doc, 1, kNoSelection, 99) == 2);  // an unknown anchor
    }
    SUBCASE("a track without notes, an unknown track") {
        REQUIRE(store.addTrack(TrackRole::Other) == 3);
        CHECK(fitOpening(store.doc(), 3, kNoSelection, 2) == kNoEventId);
        CHECK(fitOpening(doc, 99, kNoSelection, 2) == kNoEventId);
        CHECK(fitOpening(doc, 99, selectionOf(1, {inChord3}), 2) == kNoEventId);
    }
    SUBCASE("a selection on another track is ignored") {
        CHECK(fitOpening(doc, 1, selectionOf(2, {otherTrack}), 3) == 3);
        CHECK(fitOpening(doc, 1, selectionOf(2, {otherTrack}), kNoEventId) == 2);
        CHECK(fitOpening(doc, 2, selectionOf(2, {otherTrack}), 3) == 1);
    }
}

TEST_CASE("fitOpening: inactive selected notes are passed over") {
    SUBCASE("a selection of one inactive note falls through to the strip's anchor, then the first chord") {
        DocumentStore store = cAmG();
        addNote(store, 60, 0, 960);                                    // chord 1, active
        const int inactive = addNote(store, 62, 3840 + 2000, 240);     // chord 2, offset 2000
        addNote(store, 67, 7680, 960);                                 // chord 3, active
        REQUIRE(store.setLength(2, 1.0));  // chord 2 is 960 ticks long now: the note at offset 2000 is inactive
        for (const TrackNote& n : store.doc().tracks[0].notes) {
            REQUIRE(noteActive(store.doc(), n) == (n.id != inactive));
        }
        CHECK(fitOpening(store.doc(), 1, selectionOf(1, {inactive}), 3) == 3);
        CHECK(fitOpening(store.doc(), 1, selectionOf(1, {inactive}), kNoEventId) == 1);
    }
    SUBCASE("an inactive and an active note in a later chord give the active note's chord") {
        DocumentStore store = cAmG();
        addNote(store, 60, 0, 960);
        const int inactive = addNote(store, 62, 3840 + 2000, 240);     // chord 2, offset 2000
        const int active = addNote(store, 67, 7680, 960);              // chord 3
        REQUIRE(store.setLength(2, 1.0));
        CHECK(fitOpening(store.doc(), 1, selectionOf(1, {active, inactive}), 1) == 3);
        CHECK(fitOpening(store.doc(), 1, selectionOf(1, {inactive, active}), 1) == 3);
    }
    SUBCASE("a selected note anchored in chord 1 and held into chord 2 gives 1") {
        DocumentStore store = cAmG();
        const int held = addNote(store, 60, 1920, 3840);  // 1920..5760: starts in chord 1
        addNote(store, 67, 7680, 960);
        CHECK(fitOpening(store.doc(), 1, selectionOf(1, {held}), 3) == 1);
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

TEST_CASE("fitHundredths: the greatest permitted total of weights") {
    const Guide c = harmonicGuide(chord(C, "maj"), kCIonian);
    // One note of weight kMaxFitWeightSum: its role value is the whole average, whatever the weight's size.
    // Root C (60): 100 * W / W = 100. Outside C# (61): -100 * W / W = -100.
    CHECK(fitHundredths({{60, kMaxFitWeightSum}}, c, TrackRole::Lead) == 100);
    CHECK(fitHundredths({{61, kMaxFitWeightSum}}, c, TrackRole::Lead) == -100);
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

TEST_CASE("fitChords: the worked check") {
    const DocumentStore store = workedCheck();
    const std::optional<FitList> list = fitChords(store.doc(), FitTarget{1, 2}, kNoSelection);
    REQUIRE(list.has_value());
    CHECK(list->trackId == 1);
    CHECK(list->eventId == 2);
    CHECK(list->targets == std::vector<int>{2});
    CHECK(list->noteCount == 3);
    CHECK_FALSE(list->selectedOnly);

    // Previous C, next G, C major. The melody F A C weighs 5760, 2880, 2880 (total 11520), as Task 3 pins it.
    // F after C: T->PD 80 + one common tone (C) 10 - voice leading 3 (E->F 1, G->A 2) x 5 + in key 20 + triad 25
    // + prior IV 90 = 210. G after F: PD->D 90 + no common tone - voice leading 6 x 5 + in key 20 + triad 25 + prior
    // V 90 = 195. 210 + 195 = 405, the largest sum of any candidate (the next case checks it), so F's raw context
    // is 0 and its rank 100 + 0 = 100. Each other row, as fit + max(-20, (follow + lead - 405) x 20 / 100):
    //   F6     100, 150 + 210 = 360, raw  -45, context  -9: rank 91
    //   Dm7    100, 120 + 210 = 330, raw  -75, context -15: rank 85
    //   Dm9    100, 105 + 195 = 300, raw -105, context -20 (-21 capped): rank 80
    //   Bb      70,  75 + 190 = 265, raw -140, context -20: rank 50 (A and C Tensions: (576000 + 115200 + 115200)
    //                                                        / 11520 = 70)
    //   D#dim7  70,  58 + 150 = 208, raw -197, context -20: rank 50 (the guide spells it on Eb: A and C chord
    //                                                        tones, F a Tension: same arithmetic, 70)
    //   G9      60,  95 + 175 = 270, raw -135, context -20: rank 40 (C Avoid: (576000 + 288000 - 172800) / 11520)
    //   Bm7b5   60,  35 + 175 = 210, raw -195, context -20: rank 40 (C Avoid, the b9: same arithmetic, 60)
    //   Am      20, 165 + 170 = 335, raw  -70, context -14: rank 6, appended as the target's chord
    // Bb, D7 and D#dim7 tie at rank 50 and fit 70 and sort by raw (-140, -145, -197); D7 is passed over (third
    // root D). G9 sorts before Bm7b5 by raw (-135 against -195). Passed over by the root limit: Fmaj7 (rank 89),
    // Fmaj9 (87), Dm (79), F5 (70), D7 (50), Dm6 (45).
    CHECK(labels(*list) == Strings{"F", "F6", "Dm7", "Dm9", "Bb", "D#dim7", "G9", "Bm7b5", "Am"});
    std::vector<int> ranks;
    std::vector<int> fits;
    for (const FitRow& row : list->rows) {
        ranks.push_back(row.rank);
        fits.push_back(row.fit);
    }
    CHECK(ranks == std::vector<int>{100, 91, 85, 80, 50, 50, 40, 40, 6});
    CHECK(fits == std::vector<int>{100, 100, 100, 100, 70, 70, 60, 60, 20});

    const FitRow& f = list->rows[0];
    CHECK(f.chord == chord(F, "maj"));
    CHECK(f.label == "F");
    CHECK(f.roman == "IV");
    CHECK(f.fit == 100);
    CHECK(f.rank == 100);
    REQUIRE_FALSE(f.reasonTexts.empty());
    CHECK(f.reasonTexts[0] == "all 3 notes are chord tones");
    CHECK(f.reasonTexts.size() == 1);  // T -> PD carries no cadence, resolution or preparation

    CHECK(rowsMarkedNow(*list) == 1);
    const FitRow& am = list->rows.back();
    CHECK(am.now);
    CHECK(am.chord == chord(A, "min"));
    CHECK(am.fit == 20);
    REQUIRE_FALSE(am.reasonTexts.empty());
    CHECK(am.reasonTexts[0] == "F is an avoid note (b6)");

    // The notes spell F, which the pool lists: no row is pinned.
    CHECK(rowsMarkedFromNotes(*list) == 0);
    CHECK(rowsWithRoot(*list, F) == 2);
    CHECK(rowsWithRoot(*list, D) == 2);
    // Dm7 before Dm9: equal fit, and Dm7's rank is higher (85 against 80; its raw context -75 against -105).
    CHECK(list->rows[2].chord == chord(D, "m7"));
    CHECK(list->rows[3].chord == chord(D, "m9"));
    CHECK(std::none_of(list->rows.begin(), list->rows.end(),
                       [](const FitRow& row) { return row.chord == chord(D, "min"); }));

    // The first eight rows follow rule 5's order.
    const std::vector<Placement> all = placements(store.doc(), 2);
    for (std::size_t i = 0; i + 1 < 8; ++i) {
        CHECK(detail::fitOrderBefore(keyOf(list->rows[i], all), keyOf(list->rows[i + 1], all)));
    }
    // The reasons of the other listed rows: tensions and avoid notes by the guide's name and degree.
    CHECK(list->rows[4].reasonTexts == Strings{"C is the 2, A the 7"});  // Bb: equal weights, lower class first
    CHECK(list->rows[5].reasonTexts == Strings{"F is the 9"});           // D#dim7, spelled on Eb
    CHECK(list->rows[6].reasonTexts == Strings{"C is an avoid note (11)"});
    CHECK(list->rows[7].reasonTexts == Strings{"C is an avoid note (b9)"});
}

TEST_CASE("fitChords: context is taken against the best combined placement") {
    const DocumentStore store = workedCheck();
    const std::optional<FitList> list = fitChords(store.doc(), FitTarget{1, 2}, kNoSelection);
    REQUIRE(list.has_value());
    const std::vector<Placement> all = placements(store.doc(), 2);

    // The largest follow is 210 (F), the largest lead 225 (Dm6), the largest sum 405 (F alone).
    int bestFollow = all[0].follow;
    int bestLead = all[0].lead;
    for (const Placement& p : all) {
        bestFollow = std::max(bestFollow, p.follow);
        bestLead = std::max(bestLead, p.lead);
    }
    CHECK(bestFollow == 210);
    CHECK(placementOf(all, chord(F, "maj")).follow == 210);
    CHECK(bestLead == 225);
    CHECK(placementOf(all, chord(D, "m6")).lead == 225);
    CHECK(std::count_if(all.begin(), all.end(), [](const Placement& p) { return p.raw == 0; }) == 1);
    CHECK(placementOf(all, chord(F, "maj")).raw == 0);
    CHECK(placementOf(all, chord(F, "maj")).follow + placementOf(all, chord(F, "maj")).lead == 405);
    CHECK(rowOf(*list, chord(F, "maj")).rank == rowOf(*list, chord(F, "maj")).fit);

    // Every row: rank is fit plus F5's context of its raw placement, so rank <= fit and fit - rank <= 20.
    bool cappedRow = false;
    for (const FitRow& row : list->rows) {
        const int raw = placementOf(all, row.chord).raw;
        CHECK(row.rank == row.fit + expectedContext(raw));
        CHECK(row.rank <= row.fit);
        CHECK(row.fit - row.rank <= 20);
        if (raw <= -100) {
            CHECK(row.fit - row.rank == 20);
            cappedRow = true;
        }
    }
    CHECK(cappedRow);  // Dm9 (-105), Bb (-140), D#dim7 (-197), G9 (-135), Bm7b5 (-195)

    // A deficit of 1 to 4 costs nothing. No real list has one: every term of the suggestion score is a multiple of
    // 5 except the halved prior (17) of an applied chord of iii, and an exhaustive search (every key, previous and
    // next chord from the pool or none, project C Ionian against every browsed key) found no candidate 1 to 4
    // below the best. So the truncation is pinned on the function fitChords takes its context from.
    CHECK(detail::fitContext(0) == 0);
    CHECK(detail::fitContext(-1) == 0);   // -20 / 100 truncates to 0
    CHECK(detail::fitContext(-4) == 0);   // -80 / 100 truncates to 0
    CHECK(detail::fitContext(-5) == -1);  // -100 / 100
    CHECK(detail::fitContext(-9) == -1);  // -180 / 100 truncates to -1
    CHECK(detail::fitContext(-45) == -9);
    CHECK(detail::fitContext(-99) == -19);   // -1980 / 100 truncates to -19
    CHECK(detail::fitContext(-100) == -20);  // the cap reached exactly
    CHECK(detail::fitContext(-105) == -20);  // -21, capped
    CHECK(detail::fitContext(-100000) == -20);
}

TEST_CASE("fitChords: the first, the last and an only chord") {
    const auto checkAgainstPlacements = [](const DocumentStore& store, int eventId) {
        const std::optional<FitList> list = fitChords(store.doc(), FitTarget{1, eventId}, kNoSelection);
        REQUIRE(list.has_value());
        REQUIRE_FALSE(list->rows.empty());
        const std::vector<Placement> all = placements(store.doc(), eventId);
        for (const FitRow& row : list->rows) {
            CHECK(row.rank == row.fit + expectedContext(placementOf(all, row.chord).raw));
        }
        return *list;
    };
    SUBCASE("the first chord is scored as an opening chord") {
        DocumentStore store = cAmG();
        addNote(store, 65, 0, 1920);
        addNote(store, 69, 1920, 960);
        addNote(store, 72, 2880, 960);
        const std::vector<Placement> all = placements(store.doc(), 1);
        std::vector<Chord> candidates;
        for (const Placement& p : all) candidates.push_back(p.chord);
        const std::vector<int> opening = suggestionHundredths(nullptr, candidates, kCIonian, kCIonian);
        for (std::size_t i = 0; i < all.size(); ++i) CHECK(all[i].follow == opening[i]);
        const FitList list = checkAgainstPlacements(store, 1);
        for (const FitRow& row : list.rows) CHECK_FALSE(hasContextSentence(row));
        // F opens: PD 60 + in key 20 + triad 25 + prior IV 90 = 195. Am after F: PD->T 40 + two common tones (A, C)
        // 20 - voice leading 1 (F->E) x 5 + in key 20 + triad 25 + prior vi 80 = 180. 195 + 180 = 375.
        CHECK(placementOf(all, chord(F, "maj")).follow == 195);
        CHECK(placementOf(all, chord(F, "maj")).lead == 180);
    }
    SUBCASE("the last chord: lead adds nothing") {
        DocumentStore store = cAmG();
        addNote(store, 65, 7680, 1920);
        addNote(store, 69, 9600, 960);
        addNote(store, 72, 10560, 960);
        const std::vector<Placement> all = placements(store.doc(), 3);
        for (const Placement& p : all) CHECK(p.lead == 0);
        std::vector<Chord> candidates;
        for (const Placement& p : all) candidates.push_back(p.chord);
        const Chord am = chord(A, "min");
        const std::vector<int> follow = suggestionHundredths(&am, candidates, kCIonian, kCIonian);
        for (std::size_t i = 0; i < all.size(); ++i) CHECK(all[i].follow == follow[i]);
        const FitList list = checkAgainstPlacements(store, 3);
        std::vector<std::string> labels;
        for (const FitRow& row : list.rows) labels.push_back(row.label);
        // The notes (F4, A4, C5 over chord 3, G) are all chord tones of F, so F and its F maj7 fit 100 each. Last chord:
        // lead is 0 for everyone, so raw = follow - best follow. F follows Am best (230), so F: raw 0, context 0, rank
        // 100 + 0 = 100. F maj7: follow 165, raw 165 - 230 = -65, context -65 x 20 / 100 = -13, rank 100 - 13 = 87. That
        // puts F first and F maj7 second (Dm7 and Dm9 share fit 100 and rank 80; Dm7's raw -105 beats Dm9's -130).
        // The current chord G (fit 15, rank 3) is not among the pool's first nine, so it is appended last.
        const std::vector<std::string> expected{"F",  "F\xCE\x94" "7", "Dm7", "Dm9", "Bb",
                                                "D#dim7", "G9", "Bm7b5", "G"};
        CHECK(labels == expected);
    }
    SUBCASE("an only chord: both") {
        DocumentStore store = cMajorStore();
        store.appendChord(chord(A, "min"), 4.0, 100);
        REQUIRE(store.addTrack(TrackRole::Lead) == 1);
        addNote(store, 65, 0, 1920);
        addNote(store, 69, 1920, 960);
        addNote(store, 72, 2880, 960);
        const std::vector<Placement> all = placements(store.doc(), 1);
        std::vector<Chord> candidates;
        for (const Placement& p : all) candidates.push_back(p.chord);
        const std::vector<int> opening = suggestionHundredths(nullptr, candidates, kCIonian, kCIonian);
        for (std::size_t i = 0; i < all.size(); ++i) {
            CHECK(all[i].lead == 0);
            CHECK(all[i].follow == opening[i]);
        }
        const FitList list = checkAgainstPlacements(store, 1);
        for (const FitRow& row : list.rows) CHECK_FALSE(hasContextSentence(row));
    }
}

TEST_CASE("fitChords: equal rank, fit and context fall back to root, then type order") {
    // No pair of listed rows ties on rank, fit and raw context, so the order is checked on the comparator fitChords
    // sorts its candidates with (detail::fitOrderBefore).
    // A real tie, among the worked check's unlisted candidates: over Em and over G6 alike F and C are Avoid and A a
    // Tension, so both fit (-345600 + 115200 - 172800) / 11520 = -35; both sum to 330 (Em 125 + 205, G6 150 + 180),
    // so raw 330 - 405 = -75, context -15, rank -50. Em (root 4) comes before G6 (root 7).
    const DocumentStore store = workedCheck();
    const std::vector<Placement> all = placements(store.doc(), 2);
    const Placement& em = placementOf(all, chord(E, "min"));
    const Placement& g6 = placementOf(all, chord(G, "6"));
    REQUIRE(em.fit == -35);
    REQUIRE(g6.fit == -35);
    REQUIRE(em.raw == -75);
    REQUIRE(g6.raw == -75);
    const detail::FitOrderKey emKey{em.fit + expectedContext(em.raw), em.fit, em.raw, em.chord};
    const detail::FitOrderKey g6Key{g6.fit + expectedContext(g6.raw), g6.fit, g6.raw, g6.chord};
    CHECK(emKey.rank == -50);
    CHECK(detail::fitOrderBefore(emKey, g6Key));
    CHECK_FALSE(detail::fitOrderBefore(g6Key, emKey));

    // A made tie on one root: Dm and Dm7 given the same numbers sort by dictionary order (min before m7).
    const detail::FitOrderKey dm{50, 60, -30, chord(D, "min")};
    const detail::FitOrderKey dm7{50, 60, -30, chord(D, "m7")};
    CHECK(detail::fitOrderBefore(dm, dm7));
    CHECK_FALSE(detail::fitOrderBefore(dm7, dm));
    CHECK_FALSE(detail::fitOrderBefore(dm, dm));
    // Each earlier key decides before the later ones: rank, then fit, then raw, then root.
    CHECK(detail::fitOrderBefore({51, 0, -200, chord(B, "m7")}, {50, 100, 0, chord(C, "maj")}));
    CHECK(detail::fitOrderBefore({50, 61, -200, chord(B, "m7")}, {50, 60, 0, chord(C, "maj")}));
    CHECK(detail::fitOrderBefore({50, 60, -29, chord(B, "m7")}, {50, 60, -30, chord(C, "maj")}));
    CHECK(detail::fitOrderBefore({50, 60, -30, chord(C, "m7")}, {50, 60, -30, chord(D, "maj")}));
}

TEST_CASE("fitChords: reasons name tensions, avoid notes and outside notes") {
    SUBCASE("over C: an avoid note, then a tension") {
        DocumentStore store = workedCheck();
        REQUIRE(store.replaceChord(2, chord(C, "maj")));
        const std::optional<FitList> list = fitChords(store.doc(), FitTarget{1, 2}, kNoSelection);
        REQUIRE(list.has_value());
        const FitRow& now = rowOf(*list, chord(C, "maj"));
        CHECK(now.now);
        CHECK(now.reasonTexts == Strings{"F is an avoid note (4)", "A is the 6"});
    }
    SUBCASE("over Dm: the tension") {
        DocumentStore store = workedCheck();
        REQUIRE(store.replaceChord(2, chord(D, "min")));
        const std::optional<FitList> list = fitChords(store.doc(), FitTarget{1, 2}, kNoSelection);
        REQUIRE(list.has_value());
        const FitRow& now = rowOf(*list, chord(D, "min"));
        CHECK(now.now);
        REQUIRE_FALSE(now.reasonTexts.empty());
        CHECK(now.reasonTexts[0] == "C is the b7");
    }
    SUBCASE("an outside note comes first") {
        DocumentStore store = workedCheck();
        addNote(store, 66, 4800, 960);  // F#4 on beat 2 of chord 2
        store.setNoteSelection(kNoTrackId, {});
        const std::optional<FitList> list = fitChords(store.doc(), FitTarget{1, 2}, kNoSelection);
        REQUIRE(list.has_value());
        const FitRow& now = rowOf(*list, chord(A, "min"));
        CHECK(now.now);
        REQUIRE_FALSE(now.reasonTexts.empty());
        CHECK(now.reasonTexts[0] == "F# is outside the scale");
        CHECK(now.reasonTexts == Strings{"F# is outside the scale", "F is an avoid note (b6)"});
    }
    SUBCASE("two and more of a kind, grouped by pitch class, heaviest first") {
        DocumentStore store = cAmG();
        REQUIRE(store.replaceChord(2, chord(C, "maj")));
        addNote(store, 66, 3840, 960);   // F#4: 960 x 3 = 2880
        addNote(store, 56, 4800, 960);   // G#3 / Ab3: 2880
        addNote(store, 68, 4800, 960);   // G#4 / Ab4: 2880, so pitch class 8 weighs 5760 in all
        addNote(store, 70, 5760, 480);   // Bb4: 480 x 3 = 1440
        addNote(store, 74, 6720, 480);   // D5: 1440, a Tension (2)
        addNote(store, 69, 7200, 240);   // A4 off the beat: 240 x 2 = 480, a Tension (6)
        addNote(store, 71, 7440, 240);   // B4 off the beat: 480, a Tension (7)
        store.setNoteSelection(kNoTrackId, {});
        const std::optional<FitList> list = fitChords(store.doc(), FitTarget{1, 2}, kNoSelection);
        REQUIRE(list.has_value());
        // Outside: pitch class 8 (5760) is named Ab, the guide's letter for the b6 over C, then F# (2880), then
        // Bb (1440) counted. Tensions: D (1440), then A and B (480 each), the lower class first.
        CHECK(rowOf(*list, chord(C, "maj")).reasonTexts ==
              Strings{"Ab and F# (+1 more) are outside the scale", "D is the 2, A the 6 (+1 more)"});
    }
    SUBCASE("two avoid notes") {
        DocumentStore store = cAmG();
        REQUIRE(store.replaceChord(2, chord(E, "m7")));
        addNote(store, 65, 3840, 960);  // F4 and C5, equal weight: the lower pitch class (C) first
        addNote(store, 72, 4800, 960);
        store.setNoteSelection(kNoTrackId, {});
        const std::optional<FitList> list = fitChords(store.doc(), FitTarget{1, 2}, kNoSelection);
        REQUIRE(list.has_value());
        CHECK(rowOf(*list, chord(E, "m7")).reasonTexts == Strings{"C and F are avoid notes (b13, b9)"});
    }
    SUBCASE("one counting note") {
        DocumentStore store = cAmG();
        addNote(store, 69, 3840, 960);
        store.setNoteSelection(kNoTrackId, {});
        const std::optional<FitList> list = fitChords(store.doc(), FitTarget{1, 2}, kNoSelection);
        REQUIRE(list.has_value());
        CHECK(list->noteCount == 1);
        CHECK(rowOf(*list, chord(A, "min")).reasonTexts == Strings{"the note is a chord tone"});
    }
}

TEST_CASE("fitChords: a cadence is named") {
    DocumentStore store = cMajorStore();
    store.appendChord(chord(G, "7"), 4.0, 100);
    store.appendChord(chord(C, "maj"), 4.0, 100);
    store.appendChord(chord(C, "maj"), 4.0, 100);
    REQUIRE(store.addTrack(TrackRole::Lead) == 1);
    addNote(store, 72, 3840, 960);
    addNote(store, 76, 4800, 960);
    addNote(store, 79, 5760, 960);
    store.setNoteSelection(kNoTrackId, {});
    const std::optional<FitList> list = fitChords(store.doc(), FitTarget{1, 2}, kNoSelection);
    REQUIRE(list.has_value());
    const FitRow& c = rowOf(*list, chord(C, "maj"));
    CHECK(c.now);
    // The arrow is U+2192, written as suggest.cpp writes it.
    CHECK(c.reasonTexts == Strings{"all 3 notes are chord tones", "cadence (V7\u2192I)"});
}

TEST_CASE("fitChords: the chord the notes spell is pinned when the pool lacks it, before and after it is chosen") {
    const Chord gsus4 = chord(G, "sus4");
    const std::vector<Chord> pool = suggestionPool(kCIonian, kCIonian);
    REQUIRE(std::find(pool.begin(), pool.end(), gsus4) == pool.end());
    DocumentStore store = cAmG();
    addNote(store, 67, 3840, 960);  // G4 C5 D5: identifyChord reads Gsus4 over the lowest note G
    addNote(store, 72, 4800, 960);
    addNote(store, 74, 5760, 960);
    store.setNoteSelection(kNoTrackId, {});
    {
        const std::optional<FitList> list = fitChords(store.doc(), FitTarget{1, 2}, kNoSelection);
        REQUIRE(list.has_value());
        REQUIRE_FALSE(list->rows.empty());
        CHECK(list->rows[0].fromNotes);
        CHECK(list->rows[0].chord == gsus4);
        CHECK(list->rows[0].fit == 100);  // G root, C and D chord tones
        CHECK_FALSE(list->rows[0].now);
        CHECK(rowsMarkedFromNotes(*list) == 1);
        CHECK(rowsMarkedNow(*list) == 1);
        CHECK(rowOf(*list, chord(A, "min")).now);
    }
    REQUIRE(store.replaceChord(2, gsus4));
    {
        const std::optional<FitList> list = fitChords(store.doc(), FitTarget{1, 2}, kNoSelection);
        REQUIRE(list.has_value());
        REQUIRE_FALSE(list->rows.empty());
        CHECK(list->rows[0].fromNotes);
        CHECK(list->rows[0].now);
        CHECK(list->rows[0].chord == gsus4);
        CHECK(std::count_if(list->rows.begin(), list->rows.end(), [&](const FitRow& r) { return r.chord == gsus4; }) ==
              1);
        CHECK(rowsMarkedNow(*list) == 1);
        CHECK(rowsMarkedFromNotes(*list) == 1);
    }
}

TEST_CASE("fitChords: at most two rows per root, the pinned row included, the appended current chord excepted") {
    SUBCASE("a pinned row takes one of its root's two places") {
        const Chord fsus2 = chord(F, "sus2");
        const std::vector<Chord> pool = suggestionPool(kCIonian, kCIonian);
        REQUIRE(std::find(pool.begin(), pool.end(), fsus2) == pool.end());
        DocumentStore store = cAmG();
        addNote(store, 65, 3840, 960);  // F4 G4 C5: identifyChord reads Fsus2 over the lowest note F
        addNote(store, 67, 4800, 960);
        addNote(store, 72, 5760, 960);
        store.setNoteSelection(kNoTrackId, {});
        const std::optional<FitList> list = fitChords(store.doc(), FitTarget{1, 2}, kNoSelection);
        REQUIRE(list.has_value());
        REQUIRE(list->rows.size() >= 9);
        CHECK(list->rows[0].chord == fsus2);
        CHECK(list->rows[0].fromNotes);
        CHECK(rowsWithRoot(*list, F) == 2);
        // Two or more pool chords on F rank at least as high as the last row the walk listed (rows[8]), so
        // without the pinned row two of them would be listed.
        const std::vector<Placement> all = placements(store.doc(), 2);
        const FitRow& lastWalked = list->rows[8];
        int strongF = 0;
        for (const Placement& p : all) {
            if (p.chord.root != F || p.chord == fsus2) continue;
            if (p.fit + expectedContext(p.raw) >= lastWalked.rank) ++strongF;
        }
        CHECK(strongF >= 2);
    }
    SUBCASE("a current chord that fits badly is appended last whatever its root") {
        DocumentStore store = workedCheck();
        const Chord dsus4 = chord(D, "sus4");
        REQUIRE(store.replaceChord(2, dsus4));
        const std::optional<FitList> list = fitChords(store.doc(), FitTarget{1, 2}, kNoSelection);
        REQUIRE(list.has_value());
        REQUIRE(list->rows.size() == 9);
        // Dsus4: F Avoid (its b3), A chord tone, C Tension: (-345600 + 288000 + 115200) / 11520 = 5.
        CHECK(list->rows.back().chord == dsus4);
        CHECK(list->rows.back().now);
        CHECK(list->rows.back().fit == 5);
        CHECK(list->rows.back().rank < list->rows[7].rank);
        CHECK(rowsWithRoot(*list, D) == 3);  // Dm7 and Dm9 from the walk, then Dsus4
        CHECK(rowsMarkedNow(*list) == 1);
    }
}

TEST_CASE("fitChords: no counting notes") {
    const DocumentStore store = workedCheck();
    const std::optional<FitList> list = fitChords(store.doc(), FitTarget{1, 3}, kNoSelection);
    REQUIRE(list.has_value());
    CHECK(list->trackId == 1);
    CHECK(list->eventId == 3);
    CHECK(list->rows.empty());
    CHECK(list->noteCount == 0);
    CHECK_FALSE(list->selectedOnly);
    CHECK(list->targets == std::vector<int>{2, 3});
    // A target before the chords with notes goes first.
    const std::optional<FitList> first = fitChords(store.doc(), FitTarget{1, 1}, kNoSelection);
    REQUIRE(first.has_value());
    CHECK(first->targets == std::vector<int>{1, 2});
}

TEST_CASE("fitChords: unset or stale targets") {
    const DocumentStore store = workedCheck();
    CHECK_FALSE(fitChords(store.doc(), FitTarget{}, kNoSelection).has_value());
    CHECK_FALSE(fitChords(store.doc(), FitTarget{kNoTrackId, 2}, kNoSelection).has_value());
    CHECK_FALSE(fitChords(store.doc(), FitTarget{99, 2}, kNoSelection).has_value());
    CHECK_FALSE(fitChords(store.doc(), FitTarget{1, 99}, kNoSelection).has_value());
    CHECK_FALSE(fitChords(store.doc(), FitTarget{1, -1}, kNoSelection).has_value());
    CHECK(FitTarget{} == FitTarget{kNoTrackId, -1});
    CHECK(FitTarget{1, 2} != FitTarget{1, 3});
    CHECK(FitTarget{1, 2} != FitTarget{2, 2});
}

TEST_CASE("fitChords: two selected notes narrow the list") {
    const DocumentStore store = workedCheck();  // note ids 1, 2, 3 (F, A, C)
    const std::optional<FitList> list = fitChords(store.doc(), FitTarget{1, 2}, NoteSelection{1, {2, 3}});
    REQUIRE(list.has_value());
    CHECK(list->selectedOnly);
    CHECK(list->noteCount == 2);
    // A and C spell no dictionary chord (identifyChord needs every chord tone): nothing pinned.
    CHECK(rowsMarkedFromNotes(*list) == 0);
    CHECK(rowOf(*list, chord(A, "min")).reasonTexts[0] == "all 2 notes are chord tones");
}

TEST_CASE("fitChords: every key and mode keeps the invariants") {
    for (int pc = 0; pc < 12; ++pc) {
        for (int m = 0; m < kNumModes; ++m) {
            const Mode mode = static_cast<Mode>(m);
            const Key key{canonicalTonic(pc, mode), mode};
            CAPTURE(pc);
            CAPTURE(m);
            DocumentStore store;
            store.setProjectKey(key);
            store.setBrowsedKey(key);
            store.appendChord(diatonicTriad(key, 3), 4.0, 100);
            store.appendChord(diatonicTriad(key, 0), 4.0, 100);  // the tonic triad's slot, chord 2
            store.appendChord(diatonicTriad(key, 4), 4.0, 100);
            REQUIRE(store.addTrack(TrackRole::Lead) == 1);
            // C4 E4 G4 Bb4, one beat each: C7, which some pools list and others do not.
            addNote(store, 60, 3840, 960);
            addNote(store, 64, 4800, 960);
            addNote(store, 67, 5760, 960);
            addNote(store, 70, 6720, 960);
            store.setNoteSelection(kNoTrackId, {});
            const std::optional<FitList> list = fitChords(store.doc(), FitTarget{1, 2}, kNoSelection);
            REQUIRE(list.has_value());
            CHECK(list->noteCount == 4);
            CHECK(list->targets == std::vector<int>{2});
            REQUIRE_FALSE(list->rows.empty());
            CHECK(list->rows.size() <= 10);
            CHECK(rowsMarkedNow(*list) == 1);
            CHECK(rowsMarkedFromNotes(*list) <= 1);
            for (std::size_t i = 0; i < list->rows.size(); ++i) {
                const FitRow& row = list->rows[i];
                CHECK(row.rank <= row.fit);
                CHECK(row.fit - row.rank <= 20);
                CHECK(row.fit >= -100);
                CHECK(row.fit <= 100);
                CHECK(row.reasonTexts.size() <= 3);
                CHECK_FALSE(row.reasonTexts.empty());
                CHECK_FALSE(row.label.empty());
                CHECK_FALSE(row.roman.empty());
                for (std::size_t j = i + 1; j < list->rows.size(); ++j) CHECK(row.chord != list->rows[j].chord);
            }
            const std::optional<FitList> again = fitChords(store.doc(), FitTarget{1, 2}, kNoSelection);
            REQUIRE(again.has_value());
            checkSameList(*list, *again);
        }
    }
}
