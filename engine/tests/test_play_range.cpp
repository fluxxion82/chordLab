#include "doctest.h"

#include "chordlab/chord.h"
#include "chordlab/compiler.h"
#include "chordlab/document.h"
#include "chordlab/export.h"
#include "chordlab/feel.h"
#include "chordlab/publication.h"
#include "chordlab/tracks.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <tuple>
#include <vector>

// Section playback (plan 2026-12-15, D1-D4): `cutPlayback` cuts a range out of a lane's compiled playback,
// `resolvePlayRange` finds a section's range as it sounds, and the five-argument `fillSlot` publishes the cut.

using namespace chordlab;

namespace {

constexpr double kTick = 1.0 / kFeelTicksPerBeat;

Chord chord(PitchClass root, std::string_view typeId) {
    return Chord{root, &chordType(typeId)};
}

std::uint64_t bitsOf(double value) {
    std::uint64_t bits = 0;
    std::memcpy(&bits, &value, sizeof bits);
    return bits;
}

bool eventLess(const NoteEvent& a, const NoteEvent& b) {
    return std::make_tuple(a.beat, a.on ? 1 : 0, a.pitch) < std::make_tuple(b.beat, b.on ? 1 : 0, b.pitch);
}

/// One note for building a `Compiled` by hand.
struct N {
    double on;
    double off;
    int pitch;
    int velocity = 100;
};

/// A `Compiled` holding `notes` as compile emits them: an on and an off each, sorted by (beat, off before on, pitch).
Compiled compiledOf(const std::vector<N>& notes, double endBeat, bool feelLimited = false) {
    Compiled c;
    for (const N& n : notes) {
        c.events.push_back(NoteEvent{n.on, true, n.pitch, n.velocity});
        c.events.push_back(NoteEvent{n.off, false, n.pitch, 0});
    }
    std::sort(c.events.begin(), c.events.end(), eventLess);
    c.endBeat = endBeat;
    c.feelLimited = feelLimited;
    return c;
}

/// The notes of `events` paired per pitch in event order, sorted by (pitch, on).
std::vector<N> notesOf(const std::vector<NoteEvent>& events) {
    std::vector<N> out;
    std::vector<std::ptrdiff_t> open(128, -1);
    for (const NoteEvent& e : events) {
        REQUIRE(e.pitch >= 0);
        REQUIRE(e.pitch < 128);
        if (e.on) {
            REQUIRE(open[static_cast<std::size_t>(e.pitch)] < 0);
            open[static_cast<std::size_t>(e.pitch)] = static_cast<std::ptrdiff_t>(out.size());
            out.push_back(N{e.beat, -1.0, e.pitch, e.velocity});
        } else {
            const std::ptrdiff_t at = open[static_cast<std::size_t>(e.pitch)];
            REQUIRE(at >= 0);
            out[static_cast<std::size_t>(at)].off = e.beat;
            open[static_cast<std::size_t>(e.pitch)] = -1;
        }
    }
    for (const std::ptrdiff_t at : open) REQUIRE(at < 0);
    std::sort(out.begin(), out.end(), [](const N& a, const N& b) {
        return a.pitch != b.pitch ? a.pitch < b.pitch : a.on < b.on;
    });
    return out;
}

std::vector<N> pitchNotes(const std::vector<NoteEvent>& events, int pitch) {
    std::vector<N> out;
    for (const N& n : notesOf(events)) {
        if (n.pitch == pitch) out.push_back(n);
    }
    return out;
}

bool sorted(const std::vector<NoteEvent>& events) {
    for (std::size_t i = 1; i < events.size(); ++i) {
        if (!eventLess(events[i - 1], events[i])) return false;
    }
    return true;
}

std::vector<NoteEvent> eventsOf(const SnapshotSlot& slot) {
    return std::vector<NoteEvent>(slot.events.begin(), slot.events.begin() + static_cast<std::ptrdiff_t>(slot.count));
}

std::unique_ptr<SnapshotSlot> newSlot() {
    return std::make_unique<SnapshotSlot>();
}

LaneSelection chordsOnly() {
    return LaneSelection{LaneSelection::Mode::Only, {chordsLane()}};
}

NoteSpec ns(int pitch, std::int64_t startTick, std::int64_t lengthTicks, int velocity = 100) {
    return NoteSpec{pitch, startTick, lengthTicks, velocity};
}

int addTrackWith(DocumentStore& store, const std::vector<NoteSpec>& specs, TrackRole role = TrackRole::Bass) {
    const int id = store.addTrack(role);
    REQUIRE(id != kNoTrackId);
    std::string why;
    REQUIRE_MESSAGE(store.insertNotes(id, specs, &why).size() == specs.size(), why);
    return id;
}

/// The cut of `doc`'s playback for `selection` over `range`, as the five-argument `fillSlot` makes it.
Compiled cutOf(const Document& doc, const LaneSelection& selection, const PlayRange& range) {
    return cutPlayback(compilePlaybackFor(doc, selection), range.start, range.end);
}

int sectionId(const Document& doc, std::size_t index) {
    return doc.sections.at(index).id;
}

/// Six chords of mixed lengths and types in three sections (at chords 0, 2 and 4).
DocumentStore threeSections() {
    DocumentStore store;
    store.appendChord(chord(0, "maj7"), 4.0, 100);
    store.appendChord(chord(9, "m7"), 2.0, 90);
    store.appendChord(chord(5, "maj"), 3.0, 110);
    store.appendChord(chord(7, "7"), 1.0, 80);
    store.appendChord(chord(2, "min"), 2.5, 100);
    store.appendChord(chord(7, "9"), 4.0, 120);
    REQUIRE(store.addSection(2, "B") != kNoSectionId);
    REQUIRE(store.addSection(4, "C") != kNoSectionId);
    REQUIRE(store.doc().sections.size() == 3);
    return store;
}

/// Off-grid lengths in three sections, so the block path's authored beats are not on the tick grid.
DocumentStore offGridSections() {
    DocumentStore store;
    for (const double length : {0.2506, 1.0013, 0.7497, 2.0, 0.2504, 3.0}) store.appendChord(chord(0, "maj"), length, 100);
    REQUIRE(store.addSection(2, "B") != kNoSectionId);
    REQUIRE(store.addSection(4, "C") != kNoSectionId);
    return store;
}

/// Verse (C Am), Verse 2 (C Am) and Chorus (F G), four beats a chord: two sections with equal chords.
DocumentStore twoVerses() {
    DocumentStore store;
    store.appendChord(chord(0, "maj"), 4.0, 100);
    store.appendChord(chord(9, "min"), 4.0, 100);
    store.appendChord(chord(0, "maj"), 4.0, 100);
    store.appendChord(chord(9, "min"), 4.0, 100);
    store.appendChord(chord(5, "maj"), 4.0, 100);
    store.appendChord(chord(7, "maj"), 4.0, 100);
    REQUIRE(store.addSection(2, "Verse 2") != kNoSectionId);
    REQUIRE(store.addSection(4, "Chorus") != kNoSectionId);
    store.renameSection(sectionId(store.doc(), 0), "Verse");
    return store;
}

}  // namespace

// --- cutPlayback (D3) ----------------------------------------------------------------------------------------

TEST_CASE("play range: the cut's edges at start and end") {
    const Compiled input = compiledOf({{2.0, 2.5, 50, 101},     // on at start: kept at 0
                                       {4.0, 5.0, 51},          // on at end: out
                                       {1.0, 3.0, 52},          // on before start: dropped with its off
                                       {3.0, 5.0, 53, 102},     // crosses end: clipped
                                       {1.0, 2.0, 54},          // a retrigger at start: the old note goes,
                                       {2.0, 3.0, 54, 103}},    // ... the new one is kept
                                      8.0);
    const Compiled cut = cutPlayback(input, 2.0, 4.0);
    const std::vector<NoteEvent> expected = {
        {0.0, true, 50, 101}, {0.0, true, 54, 103}, {0.5, false, 50, 0},
        {1.0, false, 54, 0},  {1.0, true, 53, 102}, {2.0, false, 53, 0},
    };
    CHECK(cut.events == expected);
    CHECK(cut.endBeat == 2.0);
    CHECK_FALSE(cut.feelLimited);
}

TEST_CASE("play range: membership by rounded tick, both ways at both ends") {
    const Compiled input = compiledOf({{2.0 - 0.4 * kTick, 3.0, 60},   // 0.4 tick before start: kept, clamped to 0
                                       {2.0 - 0.6 * kTick, 3.0, 61},   // 0.6 tick before: dropped
                                       {2.0 + 0.4 * kTick, 3.0, 62},   // 0.4 tick after: keeps its offset
                                       {4.0 - 0.4 * kTick, 4.5, 63},   // 0.4 tick before end: out
                                       {4.0 - 0.6 * kTick, 4.5, 64}},  // 0.6 tick before end: in
                                      8.0);
    const Compiled cut = cutPlayback(input, 2.0, 4.0);
    REQUIRE(pitchNotes(cut.events, 60).size() == 1);
    CHECK(pitchNotes(cut.events, 60)[0].on == 0.0);
    CHECK(pitchNotes(cut.events, 60)[0].off == 1.0);
    CHECK(pitchNotes(cut.events, 61).empty());
    REQUIRE(pitchNotes(cut.events, 62).size() == 1);
    CHECK(bitsOf(pitchNotes(cut.events, 62)[0].on) == bitsOf((2.0 + 0.4 * kTick) - 2.0));
    CHECK(pitchNotes(cut.events, 62)[0].on > 0.0);
    CHECK(pitchNotes(cut.events, 62)[0].off == 1.0);
    CHECK(pitchNotes(cut.events, 63).empty());
    REQUIRE(pitchNotes(cut.events, 64).size() == 1);
    CHECK(bitsOf(pitchNotes(cut.events, 64)[0].on) == bitsOf((4.0 - 0.6 * kTick) - 2.0));
    CHECK(pitchNotes(cut.events, 64)[0].off == 2.0);  // clipped at the end, under five ticks, kept
    CHECK(cut.events.size() == 6);
    CHECK(sorted(cut.events));
}

TEST_CASE("play range: a boundary on an exact half tick rounds away from zero, as the track timeline does") {
    // Block path: chord 0 is 0.2734375 beats, so chord 1 starts at exactly 262.5 ticks; the track timeline rounds
    // the boundary to 263 (`chordBoundaryTicks`, llround). Ties to even would make it 262.
    DocumentStore store;
    store.appendChord(chord(0, "maj"), 0.2734375, 100);
    store.appendChord(chord(5, "maj"), 2.0, 100);
    REQUIRE(store.addSection(1, "Two") != kNoSectionId);
    REQUIRE(store.doc().sections.size() == 2);
    REQUIRE(chordBoundaryTicks(store.doc()) == std::vector<std::int32_t>{0, 263, 2183});
    addTrackWith(store, {ns(40, 262, 500),    // the earlier chord's, sustained across the boundary
                         ns(41, 263, 100)});  // the later chord's, half a tick after its authored start
    const Document& doc = store.doc();
    REQUIRE_FALSE(feelPerforms(doc.feel));

    const auto one = resolvePlayRange(doc, sectionId(doc, 0), PlayRangeMode::Loop);
    REQUIRE(one.has_value());
    CHECK(one->end == 0.2734375);
    const Compiled first = cutOf(doc, LaneSelection{}, *one);
    REQUIRE(pitchNotes(first.events, 40).size() == 1);  // in, clipped at the boundary to half a tick
    CHECK(pitchNotes(first.events, 40)[0].on == 262 / 960.0);
    CHECK(pitchNotes(first.events, 40)[0].off == 0.2734375);
    CHECK(pitchNotes(first.events, 41).empty());  // tick 263 is the next section's

    for (const PlayRangeMode mode : {PlayRangeMode::Loop, PlayRangeMode::From}) {
        const auto two = resolvePlayRange(doc, sectionId(doc, 1), mode);
        REQUIRE(two.has_value());
        CHECK(two->start == 0.2734375);
        const Compiled second = cutOf(doc, LaneSelection{}, *two);
        CHECK(pitchNotes(second.events, 40).empty());  // not re-struck at 0
        REQUIRE(pitchNotes(second.events, 41).size() == 1);
        const double offset = pitchNotes(second.events, 41)[0].on;
        CHECK(offset > 0.0);
        CHECK(std::fabs(offset * kFeelTicksPerBeat - 0.5) < 1e-9);  // keeps its positive half tick
        for (const NoteEvent& e : second.events) {
            if (e.on && e.pitch != 41) CHECK(e.beat == 0.0);  // the chord's own ons on the cut's 0
        }
    }
}

TEST_CASE("play range: a clipped note under five ticks is kept, a note left with no length is dropped") {
    const Compiled input = compiledOf({{4.0 - 3 * kTick, 6.0, 70},                    // clipped to three ticks: kept
                                       {2.0 - 0.4 * kTick, 2.0 - 0.1 * kTick, 71}},   // kept by rounding, off <= on
                                      8.0);
    const Compiled cut = cutPlayback(input, 2.0, 4.0);
    REQUIRE(pitchNotes(cut.events, 70).size() == 1);
    CHECK(pitchNotes(cut.events, 70)[0].off == 2.0);
    CHECK(pitchNotes(cut.events, 71).empty());
    CHECK(cut.events.size() == 2);
}

TEST_CASE("play range: the cut's shape: event order, endBeat and feelLimited") {
    // Shifted, the notes land on shared beats in an order other than the input's: the result is re-sorted.
    const Compiled input = compiledOf({{1.5, 3.0, 40, 90},
                                       {3.0, 3.25, 72, 91},
                                       {3.0, 3.25, 41, 92},
                                       {2.0, 3.0, 64, 93},
                                       {3.25, 6.0, 41, 94}},
                                      6.5, true);
    const Compiled cut = cutPlayback(input, 2.0, 5.0);
    const std::vector<NoteEvent> expected = {
        {0.0, true, 64, 93},  {1.0, false, 64, 0},  {1.0, true, 41, 92},  {1.0, true, 72, 91},
        {1.25, false, 41, 0}, {1.25, false, 72, 0}, {1.25, true, 41, 94}, {3.0, false, 41, 0},
    };
    CHECK(cut.events == expected);
    CHECK(cut.endBeat == 3.0);
    CHECK(cut.feelLimited);
    CHECK(sorted(cut.events));

    // The input is untouched.
    CHECK(input.events.size() == 10);
    CHECK(input.endBeat == 6.5);
}

TEST_CASE("play range: invalid ranges give nothing; an empty input gives the cut's length") {
    const Compiled input = compiledOf({{0.0, 1.0, 60}, {1.0, 2.0, 62}}, 2.0, true);
    const double nan = std::numeric_limits<double>::quiet_NaN();
    const double inf = std::numeric_limits<double>::infinity();
    const std::vector<std::pair<double, double>> invalid = {
        {nan, 1.0}, {0.0, nan}, {-inf, 1.0}, {0.0, inf}, {-1.0, 1.0}, {-1e-12, 1.0}, {1.0, 1.0}, {1.5, 1.0}, {0.0, 0.0},
    };
    for (const auto& bounds : invalid) {
        const double start = bounds.first;
        const double end = bounds.second;
        CAPTURE(start);
        CAPTURE(end);
        const Compiled cut = cutPlayback(input, start, end);
        CHECK(cut.events.empty());
        CHECK(cut.endBeat == 0.0);
        CHECK(cut.feelLimited);  // kept
    }

    const Compiled empty = cutPlayback(Compiled{}, 2.0, 5.5);
    CHECK(empty.events.empty());
    CHECK(empty.endBeat == 3.5);
    CHECK_FALSE(empty.feelLimited);

    // The whole of a playback is itself.
    const Compiled whole = cutPlayback(input, 0.0, 2.0);
    CHECK(whole.events == input.events);
    CHECK(whole.endBeat == 2.0);
}

// --- resolvePlayRange (D1, D2) -------------------------------------------------------------------------------

TEST_CASE("play range: id 0, an unknown id and an empty document resolve to nothing") {
    const DocumentStore store = threeSections();
    const Document& doc = store.doc();
    for (const PlayRangeMode mode : {PlayRangeMode::From, PlayRangeMode::Loop}) {
        CHECK_FALSE(resolvePlayRange(doc, 0, mode).has_value());
        CHECK_FALSE(resolvePlayRange(doc, -1, mode).has_value());
        CHECK_FALSE(resolvePlayRange(doc, kNoSectionId, mode).has_value());
        CHECK_FALSE(resolvePlayRange(doc, 9999, mode).has_value());
        CHECK_FALSE(resolvePlayRange(Document{}, 1, mode).has_value());
    }
    // A document with chords and no sections has no section ids.
    DocumentStore plain;
    plain.appendChord(chord(0, "maj"), 4.0, 100);
    REQUIRE(plain.doc().sections.empty());
    CHECK_FALSE(resolvePlayRange(plain.doc(), 1, PlayRangeMode::Loop).has_value());
}

TEST_CASE("play range: each section resolves to sectionSpanBeats bit for bit, block and performing") {
    for (const bool performing : {false, true}) {
        for (const bool offGrid : {false, true}) {
            DocumentStore store = offGrid ? offGridSections() : threeSections();
            if (performing) store.setFeel(Feel{Rhythm::Pulse, Strum::Down, StrumSpeed::Loose});
            for (const bool docLoop : {true, false}) {
                store.setProgressionLoop(docLoop);
                const Document& doc = store.doc();
                REQUIRE(feelPerforms(doc.feel) == performing);
                const PlaySpan whole = sectionSpanBeats(doc, -1);
                for (std::size_t i = 0; i < doc.sections.size(); ++i) {
                    CAPTURE(performing);
                    CAPTURE(offGrid);
                    CAPTURE(docLoop);
                    CAPTURE(i);
                    const PlaySpan span = sectionSpanBeats(doc, static_cast<int>(i));
                    const auto loop = resolvePlayRange(doc, sectionId(doc, i), PlayRangeMode::Loop);
                    REQUIRE(loop.has_value());
                    CHECK(bitsOf(loop->start) == bitsOf(span.start));
                    CHECK(bitsOf(loop->end) == bitsOf(span.end));
                    CHECK(loop->loop);
                    const auto from = resolvePlayRange(doc, sectionId(doc, i), PlayRangeMode::From);
                    REQUIRE(from.has_value());
                    CHECK(bitsOf(from->start) == bitsOf(span.start));
                    CHECK(bitsOf(from->end) == bitsOf(whole.end));
                    CHECK(bitsOf(from->end) == bitsOf(chordPlaySpans(doc).back().end));
                    CHECK(from->loop == docLoop);
                    // The last section's two ranges cover the same beats.
                    if (i + 1 == doc.sections.size()) {
                        CHECK(bitsOf(from->end) == bitsOf(loop->end));
                        CHECK((*from == *loop) == docLoop);
                        CHECK((*from != *loop) == !docLoop);
                    } else {
                        CHECK(from->end > loop->end);
                        CHECK(*from != *loop);
                    }
                }
            }
        }
    }
}

TEST_CASE("play range: a section resolves by its id, not by its position, and a removed one's id by nothing") {
    // Starts 0, 1, 3, 6, 10, 15; end 21. A section at chord 4 first (with the leading one), then one at chord 2:
    // in playback order the ids are not in order.
    DocumentStore store;
    for (const double length : {1.0, 2.0, 3.0, 4.0, 5.0, 6.0}) store.appendChord(chord(0, "maj"), length, 100);
    const int late = store.addSection(4, "Late");
    REQUIRE(late != kNoSectionId);
    const int middle = store.addSection(2, "Middle");
    REQUIRE(middle != kNoSectionId);
    REQUIRE(store.doc().sections.size() == 3);
    const int leading = sectionId(store.doc(), 0);
    REQUIRE(sectionId(store.doc(), 1) == middle);
    REQUIRE(sectionId(store.doc(), 2) == late);
    CHECK(std::vector<int>{leading, middle, late} == std::vector<int>{1, 3, 2});

    const auto expect = [&](int id, double start, double end) {
        CAPTURE(id);
        const auto loop = resolvePlayRange(store.doc(), id, PlayRangeMode::Loop);
        REQUIRE(loop.has_value());
        CHECK(*loop == PlayRange{start, end, true});
        const auto from = resolvePlayRange(store.doc(), id, PlayRangeMode::From);
        REQUIRE(from.has_value());
        CHECK(*from == PlayRange{start, 21.0, true});
    };
    expect(leading, 0.0, 3.0);
    expect(middle, 3.0, 10.0);
    expect(late, 10.0, 21.0);

    store.removeSection(middle);  // its chords join the leading section
    REQUIRE(store.doc().sections.size() == 2);
    CHECK_FALSE(resolvePlayRange(store.doc(), middle, PlayRangeMode::Loop).has_value());
    CHECK_FALSE(resolvePlayRange(store.doc(), middle, PlayRangeMode::From).has_value());
    expect(leading, 0.0, 10.0);
    expect(late, 10.0, 21.0);
}

TEST_CASE("play range: PlayRange compares every field exactly") {
    const PlayRange a{1.0, 2.0, true};
    CHECK(a == PlayRange{1.0, 2.0, true});
    CHECK_FALSE(a != PlayRange{1.0, 2.0, true});
    CHECK(a != PlayRange{1.0 + kTick, 2.0, true});
    CHECK(a != PlayRange{1.0, std::nextafter(2.0, 3.0), true});
    CHECK(a != PlayRange{1.0, 2.0, false});
    CHECK(PlayRange{} == PlayRange{0.0, 0.0, true});
}

// --- The feel oracle (D2): a section's Loop cut is what compileSection plays ---------------------------------

namespace {

/// The oracle: for each section of `doc`, the Loop cut of the chords-only playback is `compileSection`'s, by rounded
/// tick, on, pitch, velocity and count, with `endBeat` within 1e-9 and nothing outside [0, endBeat]. The first on
/// sits exactly at 0 unless humanised, when it lies in [0, 24] ticks (heavy: a late first hit of up to 20 ticks and a
/// note amount of 4) and may be 0.
void checkLoopCutIsSection(const Document& doc, bool humanised) {
    for (std::size_t i = 0; i < doc.sections.size(); ++i) {
        CAPTURE(i);
        const auto range = resolvePlayRange(doc, sectionId(doc, i), PlayRangeMode::Loop);
        REQUIRE(range.has_value());
        const Compiled cut = cutOf(doc, chordsOnly(), *range);
        const Compiled section = compileSection(doc, static_cast<int>(i));
        CHECK(cut.feelLimited == section.feelLimited);
        CHECK(std::fabs(cut.endBeat - section.endBeat) < 1e-9);
        REQUIRE(cut.events.size() == section.events.size());
        REQUIRE_FALSE(cut.events.empty());
        for (std::size_t k = 0; k < cut.events.size(); ++k) {
            CAPTURE(k);
            const NoteEvent& a = cut.events[k];
            const NoteEvent& b = section.events[k];
            CHECK(std::llround(a.beat * kFeelTicksPerBeat) == std::llround(b.beat * kFeelTicksPerBeat));
            CHECK(a.on == b.on);
            CHECK(a.pitch == b.pitch);
            CHECK(a.velocity == b.velocity);
        }
        for (const NoteEvent& e : cut.events) {
            CHECK(e.beat >= 0.0);
            CHECK(e.beat <= cut.endBeat);
        }
        CHECK(sorted(cut.events));
        const NoteEvent& first = cut.events.front();
        CHECK(first.on);
        if (humanised) {
            const long long tick = std::llround(first.beat * kFeelTicksPerBeat);
            CHECK(tick >= 0);
            CHECK(tick <= 24);
        } else {
            CHECK(bitsOf(first.beat) == bitsOf(0.0));
        }
    }
}

}  // namespace

TEST_CASE("play range: under every feel a section's Loop cut of the chords is compileSection's") {
    struct Case {
        const char* name;
        Feel feel;
        bool humanised;
    };
    const std::vector<Case> cases = {
        {"strum down loose", Feel{Rhythm::Pulse, Strum::Down, StrumSpeed::Loose}, false},
        {"strum up loose", Feel{Rhythm::Pulse, Strum::Up, StrumSpeed::Loose}, false},
        {"strum down-up loose", Feel{Rhythm::Pulse, Strum::DownUp, StrumSpeed::Loose}, false},
        {"arpeggio up", Feel{Rhythm::Arpeggio, Strum::Off, StrumSpeed::Medium, Humanise::Off, ArpPattern::Up}, false},
        {"arpeggio down", Feel{Rhythm::Arpeggio, Strum::Off, StrumSpeed::Medium, Humanise::Off, ArpPattern::Down}, false},
        {"arpeggio Alberti",
         Feel{Rhythm::Arpeggio, Strum::Off, StrumSpeed::Medium, Humanise::Off, ArpPattern::Alberti}, false},
        {"heavy humanise", Feel{Rhythm::Pulse, Strum::Off, StrumSpeed::Medium, Humanise::Heavy}, true},
        {"strum with heavy humanise", Feel{Rhythm::Pulse, Strum::Down, StrumSpeed::Loose, Humanise::Heavy}, true},
    };
    for (const Case& c : cases) {
        for (const bool offGrid : {false, true}) {
            const std::string name = c.name;
            CAPTURE(name);
            CAPTURE(offGrid);
            DocumentStore store = offGrid ? offGridSections() : threeSections();
            if (offGrid) {  // a different chord in each slot, so the pitches tell the sections apart
                for (std::size_t j = 0; j < store.doc().events.size(); ++j) {
                    REQUIRE(store.replaceChord(store.doc().events[j].id,
                                               chord(static_cast<PitchClass>((j * 5 + 1) % 12), j % 2 ? "m7" : "maj")));
                }
            }
            store.setFeel(c.feel);
            REQUIRE(feelPerforms(store.doc().feel));
            REQUIRE_FALSE(compile(store.doc()).feelLimited);
            // A track is present and selected out: the chords-only selection is what is compared.
            addTrackWith(store, {ns(36, 0, 1920)});
            checkLoopCutIsSection(store.doc(), c.humanised);
        }
    }
}

TEST_CASE("play range: under an over-budget feel a section's Loop cut is compileSection's block chords") {
    DocumentStore store;
    for (int i = 0; i < 64; ++i) store.appendChord(chord(static_cast<PitchClass>(i % 12), "9"), 4.0, 100);
    store.appendChord(chord(0, "maj"), 4.0, 100);
    REQUIRE(store.addSection(32, "Second half") != kNoSectionId);
    REQUIRE(store.addSection(64, "Tail") != kNoSectionId);
    REQUIRE(store.doc().sections.size() == 3);
    store.setFeel(Feel{Rhythm::Subdivided, Strum::Down, StrumSpeed::Medium, Humanise::Light});
    REQUIRE(compile(store.doc()).feelLimited);
    checkLoopCutIsSection(store.doc(), false);
}

// --- Tracks --------------------------------------------------------------------------------------------------

TEST_CASE("play range: a track note sounding in from before is absent, one running past the end is clipped") {
    DocumentStore store;
    for (const int root : {0, 9, 5, 7}) store.appendChord(chord(root, "maj"), 4.0, 100);
    REQUIRE(store.addSection(1, "B") != kNoSectionId);  // beats [4, 12)
    REQUIRE(store.addSection(3, "C") != kNoSectionId);
    const int bass = addTrackWith(store, {ns(36, 2880, 1920),      // beats 3..5: sounds in from before, absent
                                          ns(38, 3840, 960, 77),   // beats 4..5: kept at 0..1
                                          ns(40, 10560, 1920),     // beats 11..13: clipped to 7..8
                                          ns(41, 11520, 480)});    // beat 12: the next section's
    const Document& doc = store.doc();
    const auto range = resolvePlayRange(doc, sectionId(doc, 1), PlayRangeMode::Loop);
    REQUIRE(range.has_value());
    CHECK(range->start == 4.0);
    CHECK(range->end == 12.0);
    const Compiled cut = cutOf(doc, LaneSelection{}, *range);
    CHECK(cut.endBeat == 8.0);
    CHECK(pitchNotes(cut.events, 36).empty());
    REQUIRE(pitchNotes(cut.events, 38).size() == 1);
    CHECK(pitchNotes(cut.events, 38)[0].on == 0.0);
    CHECK(pitchNotes(cut.events, 38)[0].off == 1.0);
    CHECK(pitchNotes(cut.events, 38)[0].velocity == 77);
    REQUIRE(pitchNotes(cut.events, 40).size() == 1);
    CHECK(pitchNotes(cut.events, 40)[0].on == 7.0);
    CHECK(pitchNotes(cut.events, 40)[0].off == 8.0);
    CHECK(pitchNotes(cut.events, 41).empty());
    // The chords of the section are there too, whole.
    const Compiled chords = cutOf(doc, chordsOnly(), *range);
    CHECK(chords.events == compileSection(doc, 1).events);
    // From runs to the end: the clipped note is whole and the next section's is there.
    const auto from = resolvePlayRange(doc, sectionId(doc, 1), PlayRangeMode::From);
    REQUIRE(from.has_value());
    const Compiled tail = cutOf(doc, LaneSelection{}, *from);
    CHECK(tail.endBeat == 12.0);
    CHECK(pitchNotes(tail.events, 36).empty());
    REQUIRE(pitchNotes(tail.events, 40).size() == 1);
    CHECK(pitchNotes(tail.events, 40)[0].off == 9.0);
    REQUIRE(pitchNotes(tail.events, 41).size() == 1);
    CHECK(pitchNotes(tail.events, 41)[0].on == 8.0);
    (void)bass;
}

TEST_CASE("play range: on the 0.2506 document a track note keeps its offset, or is clamped to 0") {
    // Block path: chords at the authored 0, 0.2506, 0.5012; their boundary ticks {0, 241, 481, 722}.
    DocumentStore store;
    for (int i = 0; i < 3; ++i) store.appendChord(chord(0, "maj"), 0.2506, 100);
    REQUIRE(store.addSection(1, "One") != kNoSectionId);
    REQUIRE(store.addSection(2, "Two") != kNoSectionId);
    REQUIRE(store.doc().sections.size() == 3);
    REQUIRE(chordBoundaryTicks(store.doc()) == std::vector<std::int32_t>{0, 241, 481, 722});
    addTrackWith(store, {ns(40, 241, 100), ns(41, 481, 100)});
    const Document& doc = store.doc();
    REQUIRE_FALSE(feelPerforms(doc.feel));

    const auto one = resolvePlayRange(doc, sectionId(doc, 1), PlayRangeMode::Loop);
    REQUIRE(one.has_value());
    CHECK(one->start == 0.2506);
    const Compiled first = cutOf(doc, LaneSelection{}, *one);
    REQUIRE(pitchNotes(first.events, 40).size() == 1);
    CHECK(std::fabs(pitchNotes(first.events, 40)[0].on * kFeelTicksPerBeat - 0.424) < 1e-6);  // +0.42 tick
    CHECK(pitchNotes(first.events, 41).empty());  // 481 is chord 2's tick
    // The chord's own ons sit exactly on the cut's 0.
    for (const NoteEvent& e : first.events) {
        if (e.on && e.pitch != 40) CHECK(e.beat == 0.0);
    }

    const auto two = resolvePlayRange(doc, sectionId(doc, 2), PlayRangeMode::Loop);
    REQUIRE(two.has_value());
    CHECK(two->start == 0.2506 + 0.2506);
    const Compiled second = cutOf(doc, LaneSelection{}, *two);
    REQUIRE(pitchNotes(second.events, 41).size() == 1);
    CHECK(pitchNotes(second.events, 41)[0].on == 0.0);  // 0.15 tick before the start: clamped
    CHECK(pitchNotes(second.events, 40).empty());
}

TEST_CASE("play range: mute and solo decide the lanes of the cut") {
    DocumentStore store;
    for (const int root : {0, 9, 5, 7}) store.appendChord(chord(root, "maj"), 4.0, 100);
    REQUIRE(store.addSection(2, "B") != kNoSectionId);  // beats [8, 16)
    const int bass = addTrackWith(store, {ns(36, 7680, 960), ns(38, 1920, 960)});
    const int lead = addTrackWith(store, {ns(84, 8640, 960)}, TrackRole::Lead);
    const auto pitches = [](const Compiled& c) {
        std::vector<int> out;
        for (const N& n : notesOf(c.events)) out.push_back(n.pitch);
        out.erase(std::unique(out.begin(), out.end()), out.end());
        return out;
    };
    const auto cut = [&]() {
        const auto range = resolvePlayRange(store.doc(), sectionId(store.doc(), 1), PlayRangeMode::Loop);
        REQUIRE(range.has_value());
        return cutOf(store.doc(), LaneSelection{}, *range);
    };
    const std::vector<int> chordPitches = pitches(compileSection(store.doc(), 1));
    const auto with = [&](std::vector<int> extra) {
        std::vector<int> all = chordPitches;
        all.insert(all.end(), extra.begin(), extra.end());
        std::sort(all.begin(), all.end());
        all.erase(std::unique(all.begin(), all.end()), all.end());
        return all;
    };

    CHECK(pitches(cut()) == with({36, 84}));  // 38 lies in the first section
    REQUIRE(store.setTrackMute(bass, true));
    CHECK(pitches(cut()) == with({84}));
    REQUIRE(store.setTrackSolo(bass, true));  // a soloed lane sounds, mute ignored; the others do not
    CHECK(pitches(cut()) == std::vector<int>{36});
    REQUIRE(store.setChordsSolo(true));
    CHECK(pitches(cut()) == with({36}));
    REQUIRE(store.setTrackSolo(bass, false));
    REQUIRE(store.setChordsSolo(false));
    REQUIRE(store.setTrackMute(bass, false));
    REQUIRE(store.setChordsMute(true));
    CHECK(pitches(cut()) == std::vector<int>{36, 84});
    REQUIRE(store.setTrackSolo(lead, true));
    CHECK(pitches(cut()) == std::vector<int>{84});
}

// --- fillSlot with a range (D4) ------------------------------------------------------------------------------

namespace {

/// Fills `slot` from `doc` over `range` with every lane, for the generation cases.
bool fill(const Document& doc, const std::optional<PlayRange>& range, SnapshotSlot& slot, Publication& last,
          const LaneSelection& own = LaneSelection{}) {
    return fillSlot(doc, own, range, slot, last);
}

std::optional<PlayRange> rangeOf(const Document& doc, std::size_t section, PlayRangeMode mode) {
    const auto range = resolvePlayRange(doc, sectionId(doc, section), mode);
    REQUIRE(range.has_value());
    return range;
}

}  // namespace

TEST_CASE("play range: fillSlot with no range is the four-argument fillSlot over a scripted edit sequence") {
    DocumentStore store;
    Publication four;
    Publication five;
    auto slotFour = newSlot();
    auto slotFive = newSlot();
    const LaneSelection own{LaneSelection::Mode::AllExcept, {}};
    int step = 0;
    // `published` and `generation` are the expected decision and generation after the step, written out here rather
    // than taken from either fill; the published content is checked against `compilePlaybackFor` and the document.
    const auto compare = [&](bool published, std::uint32_t generation) {
        CAPTURE(step);
        const bool a = fillSlot(store.doc(), own, *slotFour, four);
        const bool b = fillSlot(store.doc(), own, std::nullopt, *slotFive, five);
        CHECK(a == published);
        CHECK(b == published);
        CHECK(four.generation == generation);
        CHECK(five.generation == generation);
        const Compiled expected = compilePlaybackFor(store.doc(), own);
        for (const Publication* last : {&four, &five}) {
            CHECK(last->compiled.events == expected.events);
            CHECK(bitsOf(last->compiled.endBeat) == bitsOf(expected.endBeat));
            CHECK(last->compiled.feelLimited == expected.feelLimited);
            CHECK(last->loop == store.doc().progressionLoop);
            CHECK(last->followHost == store.doc().followHost);
            CHECK(last->midiThru == store.doc().midiThru);
            CHECK_FALSE(last->range.has_value());
        }
        for (const SnapshotSlot* slot : {slotFour.get(), slotFive.get()}) {
            CHECK(eventsOf(*slot) == expected.events);
            CHECK(bitsOf(slot->endBeat) == bitsOf(expected.endBeat));
            CHECK(slot->loop == store.doc().progressionLoop);
            CHECK(slot->followHost == store.doc().followHost);
            CHECK(slot->midiThru == store.doc().midiThru);
        }
        ++step;
    };
    compare(true, 1);  // empty: the first fill publishes
    const int c = store.appendChord(chord(0, "maj"), 4.0, 100);
    compare(true, 2);
    store.appendChord(chord(9, "min"), 2.5, 90);
    compare(true, 3);
    compare(false, 3);  // nothing changed
    REQUIRE(store.addSection(1, "B") != kNoSectionId);
    compare(false, 3);  // sections play nothing
    store.setProgressionLoop(false);
    compare(true, 4);
    store.setFollowHost(false);
    compare(true, 4);  // a flag: published under the same generation
    store.setMidiThru(false);
    compare(true, 4);
    store.setBrowsedKey(Key{{'G', 0}, Mode::Ionian});
    compare(false, 4);
    store.setFeel(Feel{Rhythm::Pulse, Strum::Down, StrumSpeed::Loose, Humanise::Heavy});
    compare(true, 5);
    const int bass = addTrackWith(store, {ns(36, 0, 960), ns(43, 3840, 480)});
    compare(true, 6);
    REQUIRE(store.setTrackMute(bass, true));
    compare(true, 7);
    REQUIRE(store.setLength(c, 3.0));
    compare(true, 8);
    REQUIRE(store.replaceChord(c, chord(2, "m7")));
    compare(true, 9);
    store.setProgressionLoop(true);
    compare(true, 10);
    REQUIRE(store.undo());
    compare(true, 11);
    REQUIRE(store.removeChord(c));
    compare(true, 12);
}

TEST_CASE("play range: two sections with equal chords bump the generation") {
    const DocumentStore store = twoVerses();
    const Document& doc = store.doc();
    Publication last;
    auto slot = newSlot();
    REQUIRE(fill(doc, rangeOf(doc, 0, PlayRangeMode::Loop), *slot, last));
    CHECK(last.generation == 1);
    const std::vector<NoteEvent> verse = eventsOf(*slot);
    REQUIRE(fill(doc, rangeOf(doc, 1, PlayRangeMode::Loop), *slot, last));
    CHECK(last.generation == 2);
    CHECK(eventsOf(*slot) == verse);  // the same notes, other coordinates
    CHECK(slot->endBeat == 8.0);
    CHECK(slot->loop);
    REQUIRE(last.range.has_value());
    CHECK(*last.range == *rangeOf(doc, 1, PlayRangeMode::Loop));
    CHECK_FALSE(fill(doc, rangeOf(doc, 1, PlayRangeMode::Loop), *slot, last));  // the same again: nothing
    CHECK(last.generation == 2);
}

TEST_CASE("play range: From then Loop bumps on a middle section, not on the last with the document Loop on") {
    DocumentStore store = twoVerses();
    Publication last;
    auto slot = newSlot();
    {
        const Document& doc = store.doc();
        REQUIRE(fill(doc, rangeOf(doc, 1, PlayRangeMode::From), *slot, last));
        CHECK(last.generation == 1);
        CHECK(slot->endBeat == 16.0);
        REQUIRE(fill(doc, rangeOf(doc, 1, PlayRangeMode::Loop), *slot, last));
        CHECK(last.generation == 2);
        CHECK(slot->endBeat == 8.0);

        REQUIRE(fill(doc, rangeOf(doc, 2, PlayRangeMode::From), *slot, last));
        CHECK(last.generation == 3);
        CHECK_FALSE(fill(doc, rangeOf(doc, 2, PlayRangeMode::Loop), *slot, last));  // the same range
        CHECK(last.generation == 3);
        CHECK(slot->loop);
    }
    // With the document Loop off, From on the last section plays once and Loop repeats: they differ.
    store.setProgressionLoop(false);
    const Document& doc = store.doc();
    REQUIRE(fill(doc, rangeOf(doc, 2, PlayRangeMode::From), *slot, last));
    CHECK(last.generation == 4);
    CHECK_FALSE(slot->loop);
    REQUIRE(fill(doc, rangeOf(doc, 2, PlayRangeMode::Loop), *slot, last));
    CHECK(last.generation == 5);
    CHECK(slot->loop);
}

TEST_CASE("play range: a document Loop change during Loop publishes nothing for the chords lane") {
    DocumentStore store = twoVerses();
    Publication last;
    auto slot = newSlot();
    REQUIRE(fill(store.doc(), rangeOf(store.doc(), 1, PlayRangeMode::Loop), *slot, last, chordsOnly()));
    CHECK(last.generation == 1);
    store.setProgressionLoop(false);
    CHECK_FALSE(fill(store.doc(), rangeOf(store.doc(), 1, PlayRangeMode::Loop), *slot, last, chordsOnly()));
    CHECK(last.generation == 1);
    CHECK(slot->loop);
    CHECK(last.loop);
    store.setProgressionLoop(true);
    CHECK_FALSE(fill(store.doc(), rangeOf(store.doc(), 1, PlayRangeMode::Loop), *slot, last, chordsOnly()));
    // Under From the document's Loop is the slot's: a change publishes.
    store.setProgressionLoop(false);
    REQUIRE(fill(store.doc(), rangeOf(store.doc(), 1, PlayRangeMode::From), *slot, last, chordsOnly()));
    CHECK(last.generation == 2);
    CHECK_FALSE(slot->loop);
    store.setProgressionLoop(true);
    REQUIRE(fill(store.doc(), rangeOf(store.doc(), 1, PlayRangeMode::From), *slot, last, chordsOnly()));
    CHECK(last.generation == 3);
    CHECK(slot->loop);
}

TEST_CASE("play range: an edit inside, a moved start and clearing the range each bump") {
    DocumentStore store = twoVerses();
    Publication last;
    auto slot = newSlot();
    REQUIRE(fill(store.doc(), rangeOf(store.doc(), 1, PlayRangeMode::Loop), *slot, last));
    CHECK(last.generation == 1);
    const std::vector<NoteEvent> before = eventsOf(*slot);

    // An edit inside the section: its notes change.
    REQUIRE(store.replaceChord(store.doc().events[3].id, chord(4, "min")));
    REQUIRE(fill(store.doc(), rangeOf(store.doc(), 1, PlayRangeMode::Loop), *slot, last));
    CHECK(last.generation == 2);
    CHECK(eventsOf(*slot) != before);

    // An edit outside it that leaves its notes alone and its start where it was: nothing to publish.
    REQUIRE(store.replaceChord(store.doc().events[5].id, chord(2, "min")));
    CHECK_FALSE(fill(store.doc(), rangeOf(store.doc(), 1, PlayRangeMode::Loop), *slot, last));
    CHECK(last.generation == 2);

    // A longer chord before it moves its start, not its notes.
    const std::vector<NoteEvent> inside = eventsOf(*slot);
    REQUIRE(store.setLength(store.doc().events[0].id, 6.0));
    const auto moved = rangeOf(store.doc(), 1, PlayRangeMode::Loop);
    CHECK(moved->start == 10.0);
    REQUIRE(fill(store.doc(), moved, *slot, last));
    CHECK(last.generation == 3);
    CHECK(eventsOf(*slot) == inside);

    // Clearing the range: the whole progression.
    REQUIRE(fill(store.doc(), std::nullopt, *slot, last));
    CHECK(last.generation == 4);
    CHECK_FALSE(last.range.has_value());
    CHECK(eventsOf(*slot) == compilePlayback(store.doc()).events);
    CHECK(slot->endBeat == compilePlayback(store.doc()).endBeat);
    CHECK_FALSE(fill(store.doc(), std::nullopt, *slot, last));
}

TEST_CASE("play range: a range that plays the whole progression still bumps when it is set and when it is cleared") {
    // From on the first section with the document Loop on: the same events, length and loop as the whole progression.
    const DocumentStore store = twoVerses();
    const Document& doc = store.doc();
    REQUIRE(doc.progressionLoop);
    const auto whole = rangeOf(doc, 0, PlayRangeMode::From);
    REQUIRE(*whole == (PlayRange{0.0, 24.0, true}));
    REQUIRE(cutOf(doc, LaneSelection{}, *whole).events == compilePlayback(doc).events);
    Publication last;
    auto slot = newSlot();
    REQUIRE(fill(doc, std::nullopt, *slot, last));
    CHECK(last.generation == 1);
    CHECK_FALSE(fill(doc, std::nullopt, *slot, last));
    const std::vector<NoteEvent> events = eventsOf(*slot);
    REQUIRE(fill(doc, whole, *slot, last));  // the pick is set
    CHECK(last.generation == 2);
    CHECK(eventsOf(*slot) == events);
    CHECK(slot->endBeat == 24.0);
    CHECK(slot->loop);
    CHECK_FALSE(fill(doc, whole, *slot, last));
    CHECK(last.generation == 2);
    REQUIRE(fill(doc, std::nullopt, *slot, last));  // the pick is cleared
    CHECK(last.generation == 3);
    CHECK_FALSE(last.range.has_value());
    CHECK(eventsOf(*slot) == events);
    CHECK_FALSE(fill(doc, std::nullopt, *slot, last));
    CHECK(last.generation == 3);
}

TEST_CASE("play range: fillSlot carries the cut, the range's loop and the flags into the slot") {
    DocumentStore store = twoVerses();
    store.setFollowHost(false);
    store.setMidiThru(false);
    store.setProgressionLoop(false);
    const int bass = addTrackWith(store, {ns(36, 3840 * 2, 960), ns(38, 3840 * 4 - 480, 960)});
    (void)bass;
    const Document& doc = store.doc();
    const auto range = rangeOf(doc, 1, PlayRangeMode::Loop);
    Publication last;
    auto slot = newSlot();
    REQUIRE(fill(doc, range, *slot, last));
    const Compiled expected = cutOf(doc, LaneSelection{}, *range);
    CHECK(eventsOf(*slot) == expected.events);
    CHECK(last.compiled.events == expected.events);
    CHECK(slot->endBeat == expected.endBeat);
    CHECK(slot->loop);  // Loop repeats whatever the document says
    CHECK(last.loop);
    CHECK_FALSE(slot->followHost);
    CHECK_FALSE(slot->midiThru);
    REQUIRE(last.range.has_value());
    CHECK(*last.range == *range);
    // The bass note at beat 15.5 runs past the section's end at 16 and is clipped.
    REQUIRE(pitchNotes(expected.events, 38).size() == 1);
    CHECK(pitchNotes(expected.events, 38)[0].off == 8.0);
    // A flag-only change keeps the generation, range or not.
    store.setFollowHost(true);
    REQUIRE(fill(store.doc(), range, *slot, last));
    CHECK(last.generation == 1);
    CHECK(slot->followHost);
}

TEST_CASE("play range: the ranged fillSlot plays only the lanes it is given, at the cut's length") {
    DocumentStore store;
    for (const int root : {0, 9, 5, 7}) store.appendChord(chord(root, "maj"), 4.0, 100);
    REQUIRE(store.addSection(2, "B") != kNoSectionId);  // beats [8, 16)
    const int bass = addTrackWith(store, {ns(36, 7680, 960, 90),     // [8, 9): [0, 1)
                                          ns(38, 1920, 960),         // the first section's
                                          ns(40, 14400, 1920, 70)}); // [15, 17): clipped to [7, 8)
    const int lead = addTrackWith(store, {ns(84, 8640, 960, 110),    // [9, 10): [1, 2)
                                          ns(86, 13440, 480, 60)},   // [14, 14.5): [6, 6.5)
                                  TrackRole::Lead);
    const std::vector<NoteEvent> chordEvents = compileSection(store.doc(), 1).events;
    REQUIRE_FALSE(chordEvents.empty());
    const std::vector<NoteEvent> bassEvents = {
        {0.0, true, 36, 90}, {1.0, false, 36, 0}, {7.0, true, 40, 70}, {8.0, false, 40, 0}};
    const std::vector<NoteEvent> leadEvents = {
        {1.0, true, 84, 110}, {2.0, false, 84, 0}, {6.0, true, 86, 60}, {6.5, false, 86, 0}};
    const auto merged = [](std::vector<NoteEvent> a, const std::vector<NoteEvent>& b) {
        a.insert(a.end(), b.begin(), b.end());
        std::sort(a.begin(), a.end(), eventLess);
        return a;
    };
    const auto only = [](std::vector<LaneKey> lanes) { return LaneSelection{LaneSelection::Mode::Only, lanes}; };

    const auto expect = [&](const LaneSelection& own, const std::vector<NoteEvent>& events) {
        const auto range = rangeOf(store.doc(), 1, PlayRangeMode::Loop);
        Publication last;
        auto slot = newSlot();
        REQUIRE(fill(store.doc(), range, *slot, last, own));
        CHECK(eventsOf(*slot) == events);
        CHECK(last.compiled.events == events);
        CHECK(slot->endBeat == 8.0);
        CHECK(last.compiled.endBeat == 8.0);
        CHECK(slot->loop);
    };

    SUBCASE("each lane alone, pairs, and nothing") {
        expect(only({chordsLane()}), chordEvents);
        expect(only({trackLane(bass)}), bassEvents);
        expect(only({trackLane(lead)}), leadEvents);
        expect(only({}), {});
        expect(only({trackLane(bass), trackLane(lead)}), merged(bassEvents, leadEvents));
        expect(LaneSelection{LaneSelection::Mode::AllExcept, {trackLane(bass)}}, merged(chordEvents, leadEvents));
        expect(LaneSelection{}, merged(merged(chordEvents, bassEvents), leadEvents));
    }
    SUBCASE("a lane silenced by another lane's solo") {
        REQUIRE(store.setTrackSolo(lead, true));
        expect(only({trackLane(bass)}), {});
        expect(only({chordsLane()}), {});
        expect(only({trackLane(lead)}), leadEvents);
        expect(only({chordsLane(), trackLane(bass)}), {});
    }
}
