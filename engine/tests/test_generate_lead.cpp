#include "doctest.h"

#include "chordlab/generate.h"

#include "chordlab/chord.h"
#include "chordlab/compiler.h"
#include "chordlab/document.h"
#include "chordlab/feel.h"
#include "chordlab/guide.h"
#include "chordlab/meter.h"
#include "chordlab/tracks.h"

#include <algorithm>
#include <array>
#include <climits>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <ostream>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

using namespace chordlab;

// The lead generator, tracks design D22. Every pinned case of D22's "Pinned cases" appears below as its tuples
// (startTick, lengthTicks, pitch, velocity), starts relative to the progression. Unless a case says otherwise the
// document is D22's default: key C major, sequential ids from 1, root position, octave 0, auto voice-leading off,
// chord velocity 100, block feel without strum or humanise, Loop explicitly off, variation 0, the whole scope.
//
// Two rules replace D22's text (decided 2026-11-16 after a probe on ordinary loops): every Motif fragment's base is
// nearest(T, 72), not nearest the previous note (D22's rule ratcheted the line to an edge of the register); Follow feel
// plays the voicing's top note an octave up, not its pitch class nearest the previous note (D22's rule followed fifths
// low, and a later 72..83 placement doubled the top note in unison, which playback merges into the chord note).
// Every Motif and Follow feel pin below is recomputed by these rules; D22's original numbers are kept beside each in
// a comment.

namespace {

struct Pin {
    int start;
    int length;
    int pitch;
    int velocity;
};

bool operator==(const Pin& a, const Pin& b) {
    return a.start == b.start && a.length == b.length && a.pitch == b.pitch && a.velocity == b.velocity;
}

std::ostream& operator<<(std::ostream& os, const Pin& p) {
    return os << "(" << p.start << ", " << p.length << ", " << p.pitch << ", " << p.velocity << ")";
}

std::ostream& operator<<(std::ostream& os, const std::vector<Pin>& pins) {
    os << "[";
    for (std::size_t i = 0; i < pins.size(); ++i) {
        os << (i == 0 ? "" : ", ") << pins[i];
    }
    return os << "]";
}

std::ostream& operator<<(std::ostream& os, const GridHit& h) {
    return os << "(" << h.start << ", " << h.length << ", " << h.velocity << ")";
}

using Pins = std::vector<Pin>;
using Ints = std::vector<int>;
using Hits = std::vector<GridHit>;

Chord chordOf(PitchClass root, const char* typeId) {
    return Chord{root, &chordType(typeId)};
}

const Chord kC = chordOf(0, "maj");
const Chord kG = chordOf(7, "maj");

ChordEvent ev(int id, Chord chord, double beats, int velocity = 100, int inversion = 0) {
    ChordEvent e{id, chord, beats, velocity};
    e.inversion = inversion;
    e.manualVoicing = inversion != 0;
    return e;
}

ChordEvent evTicks(int id, Chord chord, int ticks) {
    return ev(id, chord, ticks / static_cast<double>(kFeelTicksPerBeat));
}

/// D22's default document: key C major (Document's default), Loop explicitly off.
Document docOf(std::vector<ChordEvent> events, Meter meter = {4, 4}, Feel feel = {}) {
    Document doc;
    doc.events = std::move(events);
    doc.meter = meter;
    doc.feel = feel;
    doc.progressionLoop = false;
    return doc;
}

Feel arp(ArpPattern pattern, ArpRate rate = ArpRate::Subdivision, ArpRange range = ArpRange::One) {
    Feel feel;
    feel.rhythm = Rhythm::Arpeggio;
    feel.pattern = pattern;
    feel.rate = rate;
    feel.range = range;
    return feel;
}

/// `generateLead` as pins, each start made absolute through its anchor's boundary.
Pins rawPins(const Document& doc, LeadPattern pattern, const std::vector<int>& scope, GenerateOptions options) {
    const ChordTimeline timeline = chordTimeline(doc);
    Pins pins;
    for (const GeneratedNote& n : generateLead(doc, pattern, scope, options)) {
        const int index = timeline.indexOf(n.anchorEventId);
        REQUIRE(index >= 0);
        pins.push_back(Pin{timeline.boundaries[static_cast<std::size_t>(index)] + n.offsetTick, n.lengthTicks, n.pitch,
                           n.velocity});
    }
    return pins;
}

/// `generateLead` as pins, checking on the way two of D22's invariants for every fixture: turning Loop on changes
/// nothing, and neither do notes already in a track (the generator never reads them). Every pitch lies in 60..84.
Pins lead(const Document& doc, LeadPattern pattern, const std::vector<int>& scope = {}, int variation = 0,
          bool sevenths = false) {
    const GenerateOptions options{variation, sevenths};
    const Pins pins = rawPins(doc, pattern, scope, options);
    Document looped = doc;
    looped.progressionLoop = !doc.progressionLoop;
    CHECK_MESSAGE(rawPins(looped, pattern, scope, options) == pins, "Loop changed the line");
    if (!doc.events.empty()) {
        Document withNotes = doc;
        Track track{1, "Lead", TrackRole::Lead};
        track.notes.push_back(TrackNote{1, 61, doc.events.front().id, 0, 480, 100});
        track.notes.push_back(TrackNote{2, 83, doc.events.back().id, 30, 960, 64});
        withNotes.tracks.push_back(track);
        CHECK_MESSAGE(rawPins(withNotes, pattern, scope, options) == pins, "track notes changed the line");
    }
    // The register holds for every pattern but Follow feel, whose notes are each the chord's voicing top + 12 (unless
    // the feel is over budget and it falls back to Held tone, inside the register).
    const bool octaveUp = pattern == LeadPattern::FollowFeel && !(feelPerforms(doc.feel) && compile(doc).feelLimited);
    const ChordTimeline timeline = chordTimeline(doc);
    const std::vector<std::vector<int>> voiced = voicings(doc);
    for (const GeneratedNote& n : generateLead(doc, pattern, scope, options)) {
        if (octaveUp) {
            CHECK(n.pitch == voiced[static_cast<std::size_t>(timeline.indexOf(n.anchorEventId))].back() + 12);
        } else {
            CHECK(n.pitch >= kLeadLowest);
            CHECK(n.pitch <= kLeadHighest);
        }
    }
    return pins;
}

Ints pitchesOf(const Pins& pins) {
    Ints out;
    for (const Pin& p : pins) {
        out.push_back(p.pitch);
    }
    return out;
}

/// The pins starting at or after `tick`.
Pins from(const Pins& pins, int tick) {
    Pins out;
    for (const Pin& p : pins) {
        if (p.start >= tick) {
            out.push_back(p);
        }
    }
    return out;
}

/// D22's main fixture: C then G, one 4/4 bar each, boundaries 0, 3840, 7680.
Document cThenG() {
    return docOf({ev(1, kC, 4.0), ev(2, kG, 4.0)});
}

/// Am7, Dm7, G7, Cmaj7, four beats each in 4/4.
Document sixTwoFiveOne() {
    return docOf({ev(1, chordOf(9, "m7"), 4.0), ev(2, chordOf(2, "m7"), 4.0), ev(3, chordOf(7, "7"), 4.0),
                  ev(4, chordOf(0, "maj7"), 4.0)});
}

const LeadPattern kAllLead[] = {LeadPattern::HeldTone,     LeadPattern::GuideTones,     LeadPattern::Arpeggio,
                                LeadPattern::Stepwise,     LeadPattern::Motif,          LeadPattern::FollowFeel,
                                LeadPattern::ColourTone,   LeadPattern::ArpeggioDown,   LeadPattern::ArpeggioUpDown,
                                LeadPattern::ArpeggioBroken, LeadPattern::PentatonicRiff};

/// The four arpeggio patterns (generators design G7), the ones that read `T'`.
const LeadPattern kArpeggios[] = {LeadPattern::Arpeggio, LeadPattern::ArpeggioDown, LeadPattern::ArpeggioUpDown,
                                  LeadPattern::ArpeggioBroken};

/// Pins on an even grid from tick 0: hit k starts at `step * k`, lasts `length` and has `velocities[k]`.
Pins gridPins(const Ints& pitches, int step, int length, const Ints& velocities) {
    REQUIRE(pitches.size() == velocities.size());
    Pins pins;
    for (std::size_t k = 0; k < pitches.size(); ++k) {
        pins.push_back(Pin{step * static_cast<int>(k), length, pitches[k], velocities[k]});
    }
    return pins;
}

/// Pins on the 4/4 subdivision from tick 0, as "C -> G: Arpeggio" pins them: one every 480, lasting 432 (480 * 9 /
/// 10), each four-beat chord's eight at 100 (its start), then 80 off the pulse and 90 on it: 100 80 90 80 90 80 90 80.
Pins subdivisionPins44(const Ints& pitches) {
    Ints velocities;
    for (std::size_t k = 0; k < pitches.size(); ++k) {
        velocities.push_back(k % 8 == 0 ? 100 : (k % 2 == 1 ? 80 : 90));
    }
    return gridPins(pitches, 480, 432, velocities);
}

/// `pitches` repeated `times` times, one after another.
Ints repeated(const Ints& pitches, int times) {
    Ints out;
    for (int i = 0; i < times; ++i) {
        out.insert(out.end(), pitches.begin(), pitches.end());
    }
    return out;
}

}  // namespace

// --- names, constants and helpers ----------------------------------------------------------------

TEST_CASE("leadPatternName / leadPatternFromName: one table, twelve names, exact spelling") {
    const char* const names[] = {"heldTone",   "guideTones",   "arpeggio",       "stepwise",       "motif",
                                 "followFeel", "colourTone",   "arpeggioDown",   "arpeggioUpDown", "arpeggioBroken",
                                 "pentatonicRiff", "keepANote"};
    static_assert(kLeadPatternCount == 12, "twelve lead patterns");
    static_assert(sizeof(names) / sizeof(names[0]) == kLeadPatternCount, "one name per pattern");
    for (int i = 0; i < kLeadPatternCount; ++i) {
        const auto pattern = static_cast<LeadPattern>(i);
        CHECK(std::string(leadPatternName(pattern)) == names[i]);
        CHECK(leadPatternFromName(names[i]) == pattern);
    }
    CHECK(leadPatternFromName("Motif") == std::nullopt);
    CHECK(leadPatternFromName("motif ") == std::nullopt);
    CHECK(leadPatternFromName("") == std::nullopt);
    CHECK(leadPatternFromName("held-tone") == std::nullopt);
    CHECK(leadPatternFromName("roots") == std::nullopt);  // the bass family is a different table
    CHECK(bassPatternFromName("motif") == std::nullopt);
    // followFeel is spelled the same in both families, but each table answers for its own enum.
    CHECK(leadPatternFromName("followFeel") == LeadPattern::FollowFeel);
    CHECK(bassPatternFromName("followFeel") == BassPattern::FollowFeel);
}

TEST_CASE("lead register and seed constants") {
    CHECK(kLeadLowest == 60);
    CHECK(kLeadHighest == 84);
    CHECK(kLeadSeed == 72);
    CHECK(kMotifVariationCount == 64);
    CHECK(kFollowFeelOctave == 12);
}

TEST_CASE("gridAccent is bassAccent: chord or bar start 100, other pulse 90, other subdivision 80") {
    for (int tick : {0, 240, 480, 720, 960, 1440, 1920, 2880, 3360, 3840}) {
        for (Meter m : {Meter{4, 4}, Meter{3, 4}, Meter{6, 8}, Meter{7, 8}, Meter{2, 2}}) {
            CHECK(gridAccent(m, 0, tick) == bassAccent(m, 0, tick));
        }
    }
    CHECK(gridAccent({4, 4}, 720, 720) == 100);
    CHECK(gridAccent({2, 2}, 0, 1920) == 90);
    CHECK(gridAccent({2, 2}, 0, 960) == 80);
}

TEST_CASE("nearestPitch: the smallest distance, a tie going up") {
    CHECK(nearestPitch({60, 64, 67, 72}, 72) == 72);
    CHECK(nearestPitch({62, 67, 71, 74, 79, 83}, 72) == 71);
    CHECK(nearestPitch({62, 74}, 68) == 74);  // 6 either way: up
    CHECK(nearestPitch({74, 62}, 68) == 74);  // whatever the order
    CHECK(nearestPitch({62, 67, 71, 74, 79, 83}, 84) == 83);
    CHECK(nearestPitch({65}, 0) == 65);
}

TEST_CASE("guideToneClasses: the structural third and seventh, and their stand-ins") {
    using Classes = std::pair<int, std::optional<int>>;
    CHECK(guideToneClasses(kC) == Classes{4, 7});
    CHECK(guideToneClasses(kG) == Classes{11, 2});
    CHECK(guideToneClasses(chordOf(9, "m7")) == Classes{0, 7});
    CHECK(guideToneClasses(chordOf(2, "m7")) == Classes{5, 0});
    CHECK(guideToneClasses(chordOf(7, "7")) == Classes{11, 5});
    CHECK(guideToneClasses(chordOf(0, "maj7")) == Classes{4, 11});
    CHECK(guideToneClasses(chordOf(0, "sus2")) == Classes{2, 7});
    CHECK(guideToneClasses(chordOf(0, "sus4")) == Classes{5, 7});
    CHECK(guideToneClasses(chordOf(0, "7sus4")) == Classes{5, 10});
    CHECK(guideToneClasses(chordOf(0, "5")) == Classes{0, 7});
    CHECK(guideToneClasses(chordOf(0, "dim")) == Classes{3, 6});
    CHECK(guideToneClasses(chordOf(0, "dim7")) == Classes{3, 9});  // the diminished seventh is structural
    CHECK(guideToneClasses(chordOf(0, "6")) == Classes{4, 7});     // the sixth is no seventh
    CHECK(guideToneClasses(chordOf(0, "7#11")) == Classes{4, 10});
    CHECK(guideToneClasses(chordOf(0, "aug")) == Classes{4, 8});
    // Test-only types: a lone root has no second class; without third, fifth and seventh, B is the root when it differs
    // from A, else the chord's lowest other pitch class.
    const ChordType lone{"test-lone", "1", {0}, Family::Other};
    CHECK(guideToneClasses(Chord{2, &lone}) == Classes{2, std::nullopt});
    const ChordType sixth{"test-sixth", "6only", {0, 9}, Family::Other};  // A = root (no third, 5 or 2)
    CHECK(guideToneClasses(Chord{0, &sixth}) == Classes{0, 9});
    CHECK(guideToneClasses(Chord{5, &sixth}) == Classes{5, 2});            // lowest absolute pitch class other than A
    const ChordType thirdOnly{"test-third", "3", {0, 4}, Family::Other};    // B is the root
    CHECK(guideToneClasses(Chord{0, &thirdOnly}) == Classes{4, 0});
}

TEST_CASE("guideToneSplit: the pulse nearest the middle, the later on a tie, 30 ticks from each end") {
    CHECK(guideToneSplit({4, 4}, 0, 3840) == 1920);
    CHECK(guideToneSplit({6, 8}, 0, 2880) == 1440);
    CHECK(guideToneSplit({7, 8}, 0, 3360) == 1920);
    CHECK(guideToneSplit({3, 4}, 0, 2880) == 1920);
    CHECK(guideToneSplit({4, 4}, 0, 240) == std::nullopt);
    CHECK(guideToneSplit({4, 4}, 0, 989) == std::nullopt);  // 960 is 29 from the end
    CHECK(guideToneSplit({4, 4}, 0, 990) == 960);
    CHECK(guideToneSplit({4, 4}, 931, 2000) == 1920);  // 960 is 29 after the start; 1920 is left
    CHECK(guideToneSplit({4, 4}, 930, 1500) == 960);
    CHECK(guideToneSplit({4, 4}, 100, 100) == std::nullopt);
}

TEST_CASE("timing helpers: D22's boundary pins and the lead's terminal rule") {
    // Gated: [0, 33) is a lone 29-tick hit, omitted; [0, 34) lasts 30.
    CHECK(leadGridHits({4, 4}, 0, 33, 480).empty());
    CHECK(leadGridHits({4, 4}, 0, 34, 480) == Hits{{0, 30, 100}});
    // Full duration: [0, 29) none, [0, 30) the whole span.
    CHECK(leadSpanHit({4, 4}, 0, 29).empty());
    CHECK(leadSpanHit({4, 4}, 0, 30) == Hits{{0, 30, 100}});
    CHECK(leadSpanHit({4, 4}, 500, 3840) == Hits{{500, 3340, 100}});
    // Empty and reversed spans.
    CHECK(leadGridHits({4, 4}, 0, 0, 480).empty());
    CHECK(leadGridHits({4, 4}, 50, 10, 480).empty());
    CHECK(leadSpanHit({4, 4}, 0, 0).empty());
    CHECK(leadSpanHit({4, 4}, 50, 10).empty());
    // The bass keeps its short singleton; the lead rule removes exactly that case.
    CHECK(bassGridHits({4, 4}, 0, 33, 480, false) == Hits{{0, 29, 100}});
    CHECK(omitShortLoneHit(Hits{{0, 29, 100}}).empty());
    CHECK(omitShortLoneHit(Hits{{0, 30, 100}}) == Hits{{0, 30, 100}});
    CHECK(omitShortLoneHit(Hits{}).empty());
    CHECK(omitShortLoneHit(Hits{{0, 432, 100}, {480, 432, 80}}) == Hits{{0, 432, 100}, {480, 432, 80}});
}

TEST_CASE("finalizeHits: explicit starts, gate modes and a gap cap; gridStarts feeds it") {
    CHECK(gridStarts(0, 1920, 480) == Ints{0, 480, 960, 1440});
    CHECK(gridStarts(720, 1920, 480) == Ints{720, 960, 1440});
    CHECK(gridStarts(5, 5, 480).empty());
    CHECK(finalizeHits({4, 4}, gridStarts(0, 3840, 960), 3840, HitGate::Gated) ==
          bassGridHits({4, 4}, 0, 3840, 960, false));
    CHECK(finalizeHits({4, 4}, {0, 1440, 1920}, 3840, HitGate::FullGap) == Hits{{0, 1440, 100}, {1440, 480, 80}, {1920, 1920, 90}});
    // Capped at one pulse: a gap of 1920 lasts 864.
    CHECK(finalizeHits({4, 4}, {0, 1920}, 3840, HitGate::Gated, 960) == Hits{{0, 864, 100}, {1920, 864, 90}});
    // The cap applies to the short-hit test too: a 20-tick gap capped is still short.
    CHECK(finalizeHits({4, 4}, {0, 20, 960}, 3840, HitGate::Gated, 960) == Hits{{0, 864, 100}, {960, 864, 90}});
    CHECK(finalizeHits({4, 4}, {}, 3840, HitGate::Gated).empty());
    CHECK(finalizeHits({4, 4}, {100}, 100, HitGate::Gated).empty());
}

TEST_CASE("Motif tables, slot mapping and reflection") {
    const std::vector<int> rhythms[] = {{0, 2, 4, 6}, {0, 3, 4, 6}, {0, 2, 5, 6}, {0, 2, 4, 7},
                                        {0, 1, 4, 6}, {0, 3, 5, 7}, {0, 4, 6},    {0, 2, 3, 6, 7}};
    const std::array<int, 4> contours[] = {{0, 1, 2, 1}, {0, -1, -2, -1}, {0, 1, 0, -1}, {0, 2, 1, 0},
                                           {0, -1, 1, 0}, {0, 0, 1, 0},    {0, 1, -1, 0}, {0, 2, 0, 1}};
    for (int i = 0; i < 8; ++i) {
        CAPTURE(i);
        CHECK(motifRhythm(i) == rhythms[i]);
        CHECK(motifContour(i) == contours[i]);
    }
    // Slot j at b + floor(j * M / 8) * subdivision.
    for (int j = 0; j < 8; ++j) {
        CHECK(motifSlotTick({4, 4}, 3840, j) == 3840 + 480 * j);
    }
    CHECK(motifSlotTick({6, 8}, 0, 2) == 480);
    CHECK(motifSlotTick({6, 8}, 0, 4) == 1440);
    CHECK(motifSlotTick({6, 8}, 0, 6) == 1920);
    CHECK(motifSlotTick({7, 8}, 0, 2) == 720);
    CHECK(motifSlotTick({7, 8}, 0, 4) == 1680);
    CHECK(motifSlotTick({7, 8}, 0, 6) == 2400);
    CHECK(motifSlotTick({3, 4}, 0, 1) == 0);   // M = 6: slot 1 falls on slot 0
    CHECK(motifSlotTick({2, 2}, 0, 3) == 960);  // M = 4, subdivision 960
    // Reflection at both ends.
    CHECK(motifReflectIndex(6, 1, -1) == 0);
    CHECK(motifReflectIndex(6, 1, -2) == 1);  // G's reflected index in the variation-9 pin
    CHECK(motifReflectIndex(7, 6, 1) == 5);
    CHECK(motifReflectIndex(7, 6, 2) == 4);
    CHECK(motifReflectIndex(7, 3, 2) == 5);
    CHECK(motifReflectIndex(3, 0, -5) == 1);
    CHECK(motifReflectIndex(1, 0, 2) == 0);
    CHECK(motifReflectIndex(1, 0, -1) == 0);
}

// --- C -> G, one 4/4 bar each ------------------------------------------------------------------

TEST_CASE("C -> G: Held tone") {
    REQUIRE(chordBoundaryTicks(cThenG()) == std::vector<std::int32_t>{0, 3840, 7680});
    CHECK(lead(cThenG(), LeadPattern::HeldTone) == Pins{{0, 3840, 72, 100}, {3840, 3840, 71, 100}});
}

TEST_CASE("C -> G: Guide tones") {
    CHECK(lead(cThenG(), LeadPattern::GuideTones) ==
          Pins{{0, 1920, 76, 100}, {1920, 1920, 79, 90}, {3840, 1920, 74, 100}, {5760, 1920, 71, 90}});
}

TEST_CASE("C -> G: Arpeggio") {
    CHECK(lead(cThenG(), LeadPattern::Arpeggio) ==
          Pins{{0, 432, 72, 100},    {480, 432, 76, 80},   {960, 432, 79, 90},   {1440, 432, 84, 80},
               {1920, 432, 79, 90},  {2400, 432, 76, 80},  {2880, 432, 72, 90},  {3360, 432, 67, 80},
               {3840, 432, 67, 100}, {4320, 432, 71, 80},  {4800, 432, 74, 90},  {5280, 432, 79, 80},
               {5760, 432, 83, 90},  {6240, 432, 79, 80},  {6720, 432, 74, 90},  {7200, 432, 71, 80}});
}

TEST_CASE("C -> G: Stepwise, F5 and C5 accepted as Avoid passing notes") {
    CHECK(lead(cThenG(), LeadPattern::Stepwise) ==
          Pins{{0, 432, 72, 100},    {480, 432, 74, 80},   {960, 432, 76, 90},   {1440, 432, 77, 80},
               {1920, 432, 79, 90},  {2400, 432, 81, 80},  {2880, 432, 84, 90},  {3360, 432, 84, 80},
               {3840, 432, 83, 100}, {4320, 432, 81, 80},  {4800, 432, 79, 90},  {5280, 432, 76, 80},
               {5760, 432, 74, 90},  {6240, 432, 72, 80},  {6720, 432, 71, 90},  {7200, 432, 71, 80}});
}

TEST_CASE("C -> G: Motif, variation 0, every fragment based on the chord tone nearest 72") {
    // G's base is B4 (71), nearest 72; D22's rule based it on D5 nearest the previous E5: 74 79 83 79.
    CHECK(lead(cThenG(), LeadPattern::Motif) ==
          Pins{{0, 864, 72, 100},    {960, 864, 76, 90},  {1920, 864, 79, 90}, {2880, 864, 76, 90},
               {3840, 864, 71, 100}, {4800, 864, 74, 90}, {5760, 864, 79, 90}, {6720, 864, 74, 90}});
}

TEST_CASE("C -> G: Follow feel, Block plays the voicing's top note an octave up") {
    // C's top G4 (67) and G's top D5 (74), an octave up (D22's rule: 67 and 62, nearest the previous pitch).
    CHECK(lead(cThenG(), LeadPattern::FollowFeel) == Pins{{0, 3840, 79, 100}, {3840, 3840, 86, 100}});
}

TEST_CASE("Follow feel: the lead follows the progression octave") {
    // Two steps down: the case above, 24 lower.
    Document lower = cThenG();
    lower.progressionOctave = -2;
    CHECK(lead(lower, LeadPattern::FollowFeel) == Pins{{0, 3840, 55, 100}, {3840, 3840, 62, 100}});
    // Two steps up, B13's thirteenth (116) has no octave above: the highest note that has one, 105. `rawPins`, since
    // `lead` asserts the top note plus 12, here 128.
    Document higher = docOf({ev(1, chordOf(11, "13"), 4.0)});
    higher.progressionOctave = 2;
    REQUIRE(voicings(higher).front() == Ints{95, 99, 102, 105, 116});
    CHECK(rawPins(higher, LeadPattern::FollowFeel, {}, {}) == Pins{{0, 3840, 117, 100}});
}

TEST_CASE("generateLead: every other pattern writes the same notes whatever the progression octave") {
    DocumentStore store;
    store.appendChord(kC, 4.0, 100);
    store.appendChord(chordOf(9, "min"), 4.0, 100);
    store.appendChord(chordOf(2, "m7"), 4.0, 90);
    store.appendChord(chordOf(7, "7"), 8.0, 100);
    store.setInversion(1, 1);
    DocumentStore lower = store;
    REQUIRE(lower.shiftProgressionOctave(-1));
    REQUIRE(lower.shiftProgressionOctave(-1));
    REQUIRE(voicings(lower.doc()).front() == Ints{40, 43, 48});
    const auto notesOf = [](DocumentStore s, LeadPattern pattern) {
        const int id = s.addTrack(TrackRole::Lead);
        REQUIRE(s.generateLead(id, pattern, {}));
        return s.doc().tracks.at(static_cast<std::size_t>(s.findTrackIndex(id))).notes;
    };
    for (int i = 0; i < kLeadPatternCount; ++i) {
        const auto pattern = static_cast<LeadPattern>(i);
        if (pattern == LeadPattern::FollowFeel) {
            continue;
        }
        CAPTURE(leadPatternName(pattern));
        const std::vector<TrackNote> expected = notesOf(store, pattern);
        CHECK_FALSE(expected.empty());
        CHECK(notesOf(lower, pattern) == expected);
    }
}

TEST_CASE("C -> G: Motif, variation 9 (rhythm 1, contour 1); 73 equals 9") {
    // G from its base B4 (71): 71 67 62 67 (D22's rule, from G4: 67 62 67 62).
    const Pins nine{{0, 864, 72, 100},    {1440, 432, 67, 80}, {1920, 864, 64, 90}, {2880, 864, 67, 90},
                    {3840, 864, 71, 100}, {5280, 432, 67, 80}, {5760, 864, 62, 90}, {6720, 864, 67, 90}};
    CHECK(lead(cThenG(), LeadPattern::Motif, {}, 9) == nine);
    CHECK(lead(cThenG(), LeadPattern::Motif, {}, 73) == nine);
    CHECK(lead(cThenG(), LeadPattern::Motif, {}, 64) == lead(cThenG(), LeadPattern::Motif, {}, 0));
}

TEST_CASE("variation is read by the take patterns only") {
    CHECK(hasTakes(LeadPattern::Motif));
    CHECK(hasTakes(LeadPattern::PentatonicRiff));
    for (LeadPattern pattern : kAllLead) {
        if (!hasTakes(pattern)) {
            CHECK(rawPins(cThenG(), pattern, {}, GenerateOptions{9}) == rawPins(cThenG(), pattern, {}, GenerateOptions{}));
        }
    }
}

TEST_CASE("Motif over I-V-vi-IV: every bar starts on the chord tone nearest 72; nothing ratchets") {
    const Document doc = docOf({ev(1, kC, 4.0), ev(2, kG, 4.0), ev(3, chordOf(9, "min"), 4.0), ev(4, chordOf(5, "maj"), 4.0)});
    const Pins zero = lead(doc, LeadPattern::Motif, {}, 0);
    CHECK(zero == Pins{{0, 864, 72, 100},     {960, 864, 76, 90},   {1920, 864, 79, 90},  {2880, 864, 76, 90},
                       {3840, 864, 71, 100},  {4800, 864, 74, 90},  {5760, 864, 79, 90},  {6720, 864, 74, 90},
                       {7680, 864, 72, 100},  {8640, 864, 76, 90},  {9600, 864, 81, 90},  {10560, 864, 76, 90},
                       {11520, 864, 72, 100}, {12480, 864, 77, 90}, {13440, 864, 81, 90}, {14400, 864, 77, 90}});
    const Pins nine = lead(doc, LeadPattern::Motif, {}, 9);
    CHECK(nine == Pins{{0, 864, 72, 100},     {1440, 432, 67, 80},  {1920, 864, 64, 90},  {2880, 864, 67, 90},
                       {3840, 864, 71, 100},  {5280, 432, 67, 80},  {5760, 864, 62, 90},  {6720, 864, 67, 90},
                       {7680, 864, 72, 100},  {9120, 432, 69, 80},  {9600, 864, 64, 90},  {10560, 864, 69, 90},
                       {11520, 864, 72, 100}, {12960, 432, 69, 80}, {13440, 864, 65, 90}, {14400, 864, 69, 90}});
    const int firsts[] = {72, 71, 72, 72};  // C5, B4, C5, C5: nearest 72 in C, G, Am, F
    for (const Pins& take : {zero, nine}) {
        for (int bar = 0; bar < 4; ++bar) {
            CHECK(from(take, 3840 * bar).front().pitch == firsts[bar]);
        }
    }
}

TEST_CASE("Motif: a chord's notes do not depend on the chords before it") {
    const Document doc = docOf({ev(1, kC, 4.0), ev(2, kG, 4.0), ev(3, chordOf(9, "min"), 4.0), ev(4, chordOf(5, "maj"), 4.0)});
    for (int v : {0, 9, 27, 63}) {
        CAPTURE(v);
        const Pins whole = lead(doc, LeadPattern::Motif, {}, v);
        const Pins alone = lead(docOf({ev(4, chordOf(5, "maj"), 4.0)}), LeadPattern::Motif, {}, v);
        Pins shifted;
        for (const Pin& p : alone) {
            shifted.push_back(Pin{p.start + 11520, p.length, p.pitch, p.velocity});
        }
        CHECK(from(whole, 11520) == shifted);
    }
}

TEST_CASE("Motif: every one of the 64 takes stays in the register, starts each chord at its start, and differs") {
    const Document doc = sixTwoFiveOne();
    std::vector<Pins> takes;
    for (int v = 0; v < kMotifVariationCount; ++v) {
        CAPTURE(v);
        const Pins pins = lead(doc, LeadPattern::Motif, {}, v);
        REQUIRE_FALSE(pins.empty());
        for (int chordStart : {0, 3840, 7680, 11520}) {
            CHECK(from(pins, chordStart).front().start == chordStart);
        }
        for (const Pins& other : takes) {
            CHECK_FALSE(other == pins);
        }
        takes.push_back(pins);
    }
}

// --- compound and odd meter, one C bar each ----------------------------------------------------

TEST_CASE("6/8 C: Guide tones, Arpeggio, Stepwise, Motif") {
    const Document doc = docOf({ev(1, kC, 3.0)}, {6, 8});
    REQUIRE(chordBoundaryTicks(doc) == std::vector<std::int32_t>{0, 2880});
    CHECK(lead(doc, LeadPattern::GuideTones) == Pins{{0, 1440, 76, 100}, {1440, 1440, 79, 90}});
    CHECK(lead(doc, LeadPattern::Arpeggio) == Pins{{0, 432, 72, 100},   {480, 432, 76, 80},  {960, 432, 79, 80},
                                                   {1440, 432, 84, 90}, {1920, 432, 79, 80}, {2400, 432, 76, 80}});
    CHECK(lead(doc, LeadPattern::Stepwise) == Pins{{0, 432, 72, 100},   {480, 432, 74, 80},  {960, 432, 74, 80},
                                                   {1440, 432, 76, 90}, {1920, 432, 76, 80}, {2400, 432, 76, 80}});
    CHECK(lead(doc, LeadPattern::Motif) ==
          Pins{{0, 432, 72, 100}, {480, 864, 76, 80}, {1440, 432, 79, 90}, {1920, 864, 76, 80}});
}

TEST_CASE("7/8 C: Guide tones split at 1920 (the midpoint tie), Stepwise, Motif") {
    const Document doc = docOf({ev(1, kC, 3.5)}, {7, 8});
    REQUIRE(chordBoundaryTicks(doc) == std::vector<std::int32_t>{0, 3360});
    CHECK(lead(doc, LeadPattern::GuideTones) == Pins{{0, 1920, 76, 100}, {1920, 1440, 79, 90}});
    CHECK(lead(doc, LeadPattern::Stepwise) ==
          Pins{{0, 216, 72, 100},    {240, 216, 74, 80},   {480, 216, 76, 90},   {720, 216, 77, 80},
               {960, 216, 79, 90},   {1200, 216, 81, 80},  {1440, 216, 84, 90},  {1680, 216, 81, 80},
               {1920, 216, 79, 90},  {2160, 216, 77, 80},  {2400, 216, 76, 90},  {2640, 216, 74, 80},
               {2880, 216, 72, 90},  {3120, 216, 72, 80}});
    CHECK(lead(doc, LeadPattern::Motif) ==
          Pins{{0, 432, 72, 100}, {720, 432, 76, 80}, {1680, 432, 79, 80}, {2400, 432, 76, 90}});
}

TEST_CASE("Motif in 3/4, 2/2 and 5/4") {
    // 3/4, M = 6: variation 28 is rhythm 4 (slots 0, 1, 4, 6) and contour 3 (0, +2, +1, 0). Slots 0 and 1 both fall on
    // tick 0 and count once, so the hit at 1440 is the fragment's second and takes +2, the one at 1920 takes +1.
    CHECK(lead(docOf({ev(1, kC, 3.0)}, {3, 4}), LeadPattern::Motif, {}, 28) ==
          Pins{{0, 864, 72, 100}, {1440, 432, 79, 80}, {1920, 864, 76, 90}});
    // 2/2, M = 4, subdivision 960, pulse 1920: slots 0, 2, 4, 6 at 0, 960, 1920, 2880.
    CHECK(lead(docOf({ev(1, kC, 4.0)}, {2, 2}), LeadPattern::Motif) ==
          Pins{{0, 864, 72, 100}, {960, 864, 76, 80}, {1920, 864, 79, 90}, {2880, 864, 76, 80}});
    // 5/4, M = 10: slots 0, 2, 4, 6 at 0, 960, 2400, 3360; gaps of 1440 capped at the 960 pulse.
    CHECK(lead(docOf({ev(1, kC, 5.0)}, {5, 4}), LeadPattern::Motif) ==
          Pins{{0, 864, 72, 100}, {960, 864, 76, 90}, {2400, 864, 79, 80}, {3360, 864, 76, 80}});
}

TEST_CASE("Motif and Pentatonic riff: the contour restarts at every bar, take 6 over two bars of C") {
    // Take 6: rhythm 6 = {0, 4, 6}, three hits a bar (motifRhythm(6)), contour 0 = {0, 1, 2, 1}. Eight beats of C in
    // 4/4: slots at 0, 1920, 2880 and 3840, 5760, 6720. Every gap is capped at the 960 pulse (0 -> 1920 and 3840 ->
    // 5760 are 1920 long) or is 960 (1920 -> 2880, 2880 -> 3840, 5760 -> 6720, 6720 -> 7680): gated 960 * 9 / 10 = 864
    // each. Velocities: 100 at the chord start and the bar start 3840, 90 on the pulses 1920, 2880, 5760 and 6720.
    // Motif over C: T = 60 64 67 72 76 79 84, base 72 (index 3); the fragment's hits take offsets 0, 1, 2: 72 76 79,
    // and the second bar restarts at offset 0: 72 76 79. (A contour that ran on would give the fourth hit, tick 3840,
    // offset contour[3] = 1: 76.) Pentatonic riff: P = 60 62 64 67 69 72 74 76 79 81 84, base 72 (index 5): 72 74 76
    // twice; a contour that ran on would give 74 at tick 3840.
    REQUIRE(motifRhythm(6) == Ints{0, 4, 6});
    REQUIRE(motifContour(0) == std::array<int, 4>{0, 1, 2, 1});
    const Document doc = docOf({ev(1, kC, 8.0)});
    CHECK(lead(doc, LeadPattern::Motif, {}, 6) ==
          Pins{{0, 864, 72, 100}, {1920, 864, 76, 90}, {2880, 864, 79, 90},
               {3840, 864, 72, 100}, {5760, 864, 76, 90}, {6720, 864, 79, 90}});
    CHECK(lead(doc, LeadPattern::PentatonicRiff, {}, 6) ==
          Pins{{0, 864, 72, 100}, {1920, 864, 74, 90}, {2880, 864, 76, 90},
               {3840, 864, 72, 100}, {5760, 864, 74, 90}, {6720, 864, 76, 90}});
}

TEST_CASE("3/4 C: Guide tones") {
    CHECK(lead(docOf({ev(1, kC, 3.0)}, {3, 4}), LeadPattern::GuideTones) ==
          Pins{{0, 1920, 76, 100}, {1920, 960, 79, 90}});
}

// --- Am7 -> Dm7 -> G7 -> Cmaj7 -----------------------------------------------------------------

TEST_CASE("Am7 -> Dm7 -> G7 -> Cmaj7: Guide tones") {
    CHECK(lead(sixTwoFiveOne(), LeadPattern::GuideTones) ==
          Pins{{0, 1920, 72, 100},    {1920, 1920, 67, 90},  {3840, 1920, 65, 100}, {5760, 1920, 60, 90},
               {7680, 1920, 65, 100}, {9600, 1920, 71, 90},  {11520, 1920, 71, 100}, {13440, 1920, 76, 90}});
}

TEST_CASE("Am7 -> Dm7 -> G7 -> Cmaj7: Stepwise") {
    CHECK(lead(sixTwoFiveOne(), LeadPattern::Stepwise) ==
          Pins{{0, 432, 72, 100},     {480, 432, 74, 80},    {960, 432, 76, 90},    {1440, 432, 77, 80},
               {1920, 432, 79, 90},   {2400, 432, 79, 80},   {2880, 432, 81, 90},   {3360, 432, 81, 80},
               {3840, 432, 81, 100},  {4320, 432, 83, 80},   {4800, 432, 84, 90},   {5280, 432, 83, 80},
               {5760, 432, 81, 90},   {6240, 432, 79, 80},   {6720, 432, 77, 90},   {7200, 432, 77, 80},
               {7680, 432, 77, 100},  {8160, 432, 76, 80},   {8640, 432, 74, 90},   {9120, 432, 72, 80},
               {9600, 432, 71, 90},   {10080, 432, 69, 80},  {10560, 432, 67, 90},  {11040, 432, 67, 80},
               {11520, 432, 67, 100}, {12000, 432, 65, 80},  {12480, 432, 64, 90},  {12960, 432, 62, 80},
               {13440, 432, 60, 90},  {13920, 432, 62, 80},  {14400, 432, 64, 90},  {14880, 432, 64, 80}});
}

// --- guide-tone structures, each one bar of 4/4 from 72 -----------------------------------------

TEST_CASE("Guide tones: sus, power, diminished structures") {
    const auto guide = [](const char* type) { return lead(docOf({ev(1, chordOf(0, type), 4.0)}), LeadPattern::GuideTones); };
    CHECK(guide("sus2") == Pins{{0, 1920, 74, 100}, {1920, 1920, 79, 90}});
    CHECK(guide("sus4") == Pins{{0, 1920, 77, 100}, {1920, 1920, 79, 90}});
    CHECK(guide("7sus4") == Pins{{0, 1920, 70, 100}, {1920, 1920, 65, 90}});
    CHECK(guide("5") == Pins{{0, 1920, 72, 100}, {1920, 1920, 67, 90}});
    CHECK(guide("dim") == Pins{{0, 1920, 75, 100}, {1920, 1920, 78, 90}});
    CHECK(guide("dim7") == Pins{{0, 1920, 75, 100}, {1920, 1920, 81, 90}});  // the upward tie-break
}

TEST_CASE("Guide tones: a chord with one pitch class holds it; no split holds the nearer of A and B") {
    const ChordType lone{"test-lone", "1", {0}, Family::Other};
    CHECK(lead(docOf({ev(1, Chord{2, &lone}, 4.0)}), LeadPattern::GuideTones) == Pins{{0, 3840, 74, 100}});
    // A one-beat C has no pulse strictly inside: one note, E5 being nearer 72 than G4.
    CHECK(lead(docOf({ev(1, kC, 1.0)}), LeadPattern::GuideTones) == Pins{{0, 960, 76, 100}});
}

// --- Arpeggio reversals --------------------------------------------------------------------------

TEST_CASE("Arpeggio: eight beats of C reverse after 84 and after 60, no turning note doubled") {
    const Ints p{72, 76, 79, 84, 79, 76, 72, 67, 64, 60, 64, 67, 72, 76, 79, 84};
    const Ints v{100, 80, 90, 80, 90, 80, 90, 80, 100, 80, 90, 80, 90, 80, 90, 80};
    Pins expected;
    for (std::size_t k = 0; k < 16; ++k) {
        expected.push_back(Pin{480 * static_cast<int>(k), 432, p[k], v[k]});
    }
    CHECK(lead(docOf({ev(1, kC, 8.0)}), LeadPattern::Arpeggio) == expected);
}

// --- Follow feel -------------------------------------------------------------------------------

TEST_CASE("Follow feel: Up / Half / One arpeggio, and Block at chord velocity 73") {
    const Document up = docOf({ev(1, kC, 4.0), ev(2, kG, 4.0)}, {4, 4}, arp(ArpPattern::Up, ArpRate::Half));
    CHECK(lead(up, LeadPattern::FollowFeel) ==
          Pins{{480, 216, 79, 80},  {1200, 216, 79, 80}, {1920, 216, 79, 90}, {2640, 216, 79, 80}, {3360, 216, 79, 80},
               {4320, 216, 86, 80}, {5040, 216, 86, 80}, {5760, 216, 86, 90}, {6480, 216, 86, 80}, {7200, 216, 86, 80}});
    const Document soft = docOf({ev(1, kC, 4.0, 73), ev(2, kG, 4.0, 73)});
    CHECK(lead(soft, LeadPattern::FollowFeel) == Pins{{0, 3840, 79, 73}, {3840, 3840, 86, 73}});
}

TEST_CASE("Follow feel: the voicing decides the top pitch class") {
    // C/E, manual first inversion: [64, 67, 72], top C.
    const Document inverted = docOf({ev(1, kC, 4.0, 100, 1)});
    REQUIRE(voicings(inverted).front() == Ints{64, 67, 72});
    CHECK(lead(inverted, LeadPattern::FollowFeel) == Pins{{0, 3840, 84, 100}});
    // C -> F with auto voice-leading: F is voiced [60, 65, 69], top A.
    Document led = docOf({ev(1, kC, 4.0), ev(2, chordOf(5, "maj"), 4.0)});
    led.voiceLeading = VoiceLeading::Smooth;
    REQUIRE(voicings(led)[1] == Ints{60, 65, 69});
    CHECK(lead(led, LeadPattern::FollowFeel) == Pins{{0, 3840, 79, 100}, {3840, 3840, 81, 100}});  // A4 + 12
    led.voiceLeading = VoiceLeading::Off;  // F voiced [65, 69, 72], top C: the line changes with the top note
    REQUIRE(voicings(led)[1] == Ints{65, 69, 72});
    CHECK(lead(led, LeadPattern::FollowFeel) == Pins{{0, 3840, 79, 100}, {3840, 3840, 84, 100}});
    // C root position against its inversions: the top note's class moves from G to C to E.
    REQUIRE(voicings(docOf({ev(1, kC, 4.0, 100, 2)})).front() == Ints{67, 72, 76});
    CHECK(lead(docOf({ev(1, kC, 4.0, 100, 2)}), LeadPattern::FollowFeel) == Pins{{0, 3840, 88, 100}});
    // Only Follow feel reads the voicing: the other patterns ignore inversion and auto voice-leading.
    Document plain = docOf({ev(1, kC, 4.0), ev(2, chordOf(5, "maj"), 4.0)});
    Document voiced = docOf({ev(1, kC, 4.0, 100, 2), ev(2, chordOf(5, "maj"), 4.0, 100, 1)});
    voiced.voiceLeading = VoiceLeading::Smooth;
    for (LeadPattern pattern : kAllLead) {
        if (pattern != LeadPattern::FollowFeel) {
            CHECK(lead(voiced, pattern) == lead(plain, pattern));
        }
    }
}

TEST_CASE("Follow feel: the lead plays Contrary's top note, the chord before counting for a selection too") {
    Document doc = docOf({ev(1, chordOf(9, "min"), 4.0), ev(2, kG, 4.0)});
    doc.voiceLeading = VoiceLeading::Smooth;
    CHECK(lead(doc, LeadPattern::FollowFeel, {2}) == Pins{{3840, 3840, 86, 100}});
    doc.voiceLeading = VoiceLeading::Contrary;
    CHECK(lead(doc, LeadPattern::FollowFeel, {2}) == Pins{{3840, 3840, 91, 100}});
}

TEST_CASE("Follow feel: the over-budget 33-bar Cmaj7 document falls back to Held tone") {
    const Feel dense = arp(ArpPattern::Chord, ArpRate::Half, ArpRange::Two);
    std::vector<ChordEvent> bars;
    for (int i = 0; i < 33; ++i) {
        bars.push_back(ev(i + 1, chordOf(0, "maj7"), 4.0));
    }
    const Document over = docOf(bars, {4, 4}, dense);
    REQUIRE(compile(over).feelLimited);
    Pins expected;
    for (int i = 0; i < 33; ++i) {
        expected.push_back(Pin{3840 * i, 3840, 72, 100});
    }
    CHECK(lead(over, LeadPattern::FollowFeel) == expected);
    CHECK(lead(over, LeadPattern::FollowFeel, {5, 9}) == Pins{{3840 * 4, 3840, 72, 100}, {3840 * 8, 3840, 72, 100}});
}

TEST_CASE("Follow feel: the capacity pin, 32 C power chords of 64 beats under LowThenUpper, 1,536 notes") {
    std::vector<ChordEvent> chords;
    for (int i = 0; i < 32; ++i) {
        chords.push_back(ev(i + 1, chordOf(0, "5"), kMaxLengthBeats));
    }
    const Document doc = docOf(chords, {4, 4}, Feel{Rhythm::LowThenUpper});
    REQUIRE_FALSE(compile(doc).feelLimited);
    const std::vector<GeneratedNote> notes = generateLead(doc, LeadPattern::FollowFeel, {});
    CHECK(notes.size() == 1536);
    // The bar start plays the low C; the top note, G, plays on the other 48 pulses of each chord.
    CHECK(notes.front().anchorEventId == 1);
    CHECK(notes.front().offsetTick == 960);
    CHECK(notes.front().pitch == 79);
}

TEST_CASE("Follow feel: strum and humanise do not change the line") {
    const std::vector<ChordEvent> events{ev(1, kC, 4.0), ev(2, kG, 4.0, 73)};
    const Feel feels[] = {arp(ArpPattern::Up, ArpRate::Half), arp(ArpPattern::Chord), Feel{Rhythm::Pulse},
                          Feel{Rhythm::Subdivided}, Feel{Rhythm::LowThenUpper}};
    for (const Feel& plain : feels) {
        Feel moved = plain;
        moved.strum = Strum::DownUp;
        moved.speed = StrumSpeed::Loose;
        moved.humanise = Humanise::Heavy;
        const Document plainDoc = docOf(events, {4, 4}, plain);
        const Document movedDoc = docOf(events, {4, 4}, moved);
        REQUIRE_FALSE(compile(movedDoc).events == compile(plainDoc).events);
        const Pins expected = lead(plainDoc, LeadPattern::FollowFeel);
        CHECK_FALSE(expected.empty());
        CHECK(lead(movedDoc, LeadPattern::FollowFeel) == expected);
    }
}

TEST_CASE("Follow feel: a Random arpeggio follows the chord's id; a two-octave arpeggio keeps both octaves' hits") {
    // Random, id 1, three notes: 1 0 2 0 2 0 1 2, so G (index 2) sounds on hits 2, 4 and 7.
    const Document random = docOf({ev(1, kC, 4.0)}, {4, 4}, arp(ArpPattern::Random));
    CHECK(lead(random, LeadPattern::FollowFeel) == Pins{{960, 432, 79, 90}, {1920, 432, 79, 90}, {3360, 432, 79, 80}});
    // Up, half rate, two octaves over [60, 64, 67]: G4 (index 2) and G5 (index 5) both qualify; each note is G4 + 12.
    const Document two = docOf({ev(1, kC, 4.0)}, {4, 4}, arp(ArpPattern::Up, ArpRate::Half, ArpRange::Two));
    CHECK(lead(two, LeadPattern::FollowFeel) ==
          Pins{{480, 216, 79, 80}, {1200, 216, 79, 80}, {1920, 216, 79, 90}, {2640, 216, 79, 80}, {3360, 216, 79, 80}});
}

// --- one-hit chords ------------------------------------------------------------------------------

TEST_CASE("One-hit chords: a C of a quarter beat, [0, 240)") {
    const Document doc = docOf({ev(1, kC, 0.25)});
    REQUIRE(chordBoundaryTicks(doc) == std::vector<std::int32_t>{0, 240});
    CHECK(lead(doc, LeadPattern::HeldTone) == Pins{{0, 240, 72, 100}});
    CHECK(lead(doc, LeadPattern::GuideTones) == Pins{{0, 240, 76, 100}});
    CHECK(lead(doc, LeadPattern::Arpeggio) == Pins{{0, 216, 72, 100}});
    CHECK(lead(doc, LeadPattern::Stepwise) == Pins{{0, 216, 72, 100}});
    CHECK(lead(doc, LeadPattern::Motif) == Pins{{0, 216, 72, 100}});
    CHECK(lead(doc, LeadPattern::FollowFeel) == Pins{{0, 240, 79, 100}});
    CHECK(lead(docOf({ev(1, kC, 0.25)}, {4, 4}, arp(ArpPattern::Up, ArpRate::Half)), LeadPattern::FollowFeel).empty());
    CHECK(lead(docOf({ev(1, kC, 0.25)}, {4, 4}, arp(ArpPattern::Down, ArpRate::Half)), LeadPattern::FollowFeel) ==
          Pins{{0, 216, 79, 100}});
}

// --- scope, pruning, Avoid rejection --------------------------------------------------------------

TEST_CASE("Scope {2} of C -> G: exactly G's notes of the whole line, for every pattern") {
    for (LeadPattern pattern : kAllLead) {
        CAPTURE(leadPatternName(pattern));
        const Pins whole = lead(cThenG(), pattern);
        CHECK(lead(cThenG(), pattern, {2}) == from(whole, 3840));
    }
    CHECK(lead(cThenG(), LeadPattern::Arpeggio, {2}).front().pitch == 67);
    CHECK(lead(cThenG(), LeadPattern::Stepwise, {2}).front().pitch == 83);
    CHECK(lead(cThenG(), LeadPattern::FollowFeel, {2}).front().pitch == 86);
    CHECK(lead(cThenG(), LeadPattern::Motif, {2}).front().pitch == 71);
}

TEST_CASE("Scope {3, 1, 3} of C -> G -> Am, Held tone: G advances the line out of scope") {
    const Document doc = docOf({ev(1, kC, 4.0), ev(2, kG, 4.0), ev(3, chordOf(9, "min"), 4.0)});
    CHECK(lead(doc, LeadPattern::HeldTone, {3, 1, 3}) == Pins{{0, 3840, 72, 100}, {7680, 3840, 72, 100}});
    CHECK(lead(doc, LeadPattern::HeldTone, {3, 99}) == Pins{{7680, 3840, 72, 100}});  // an unknown id is skipped
    // Anchored to their chords, offsets from each chord's boundary.
    const std::vector<GeneratedNote> notes = generateLead(doc, LeadPattern::Motif, {2});
    REQUIRE(notes.size() == 4);
    CHECK(notes[0].anchorEventId == 2);
    CHECK(notes[0].offsetTick == 0);
    CHECK(notes[3].offsetTick == 2880);
    CHECK(generateLead(Document{}, LeadPattern::Stepwise, {}).empty());
}

TEST_CASE("Scope: Stepwise's direction is carried through chords outside the scope") {
    // The line's direction turns inside Dm7 and Cmaj7; generating any one chord alone must give its notes of the whole.
    const Pins whole = lead(sixTwoFiveOne(), LeadPattern::Stepwise);
    for (int id = 1; id <= 4; ++id) {
        CAPTURE(id);
        Pins expected;
        for (const Pin& p : whole) {
            if (p.start >= 3840 * (id - 1) && p.start < 3840 * id) {
                expected.push_back(p);
            }
        }
        CHECK(lead(sixTwoFiveOne(), LeadPattern::Stepwise, {id}) == expected);
    }
}

TEST_CASE("Pruning: a first C spanning [0, 961), Arpeggio, loses the 960 attack before pitches are given") {
    const Document doc = docOf({evTicks(1, kC, 961), evTicks(2, kG, 959)});
    REQUIRE(chordBoundaryTicks(doc) == std::vector<std::int32_t>{0, 961, 1920});
    CHECK(lead(doc, LeadPattern::Arpeggio, {1}) == Pins{{0, 432, 72, 100}, {480, 432, 76, 80}});
}

TEST_CASE("Stepwise: C in 2/2, subdivision 960, gated 864") {
    // D22 describes this case as rejecting a long F, but over one bar the hit at 960 lies between C and E and takes D:
    // no Avoid note arises, so nothing is rejected. The next case exercises the rejection.
    const Document doc = docOf({ev(1, kC, 4.0)}, {2, 2});
    CHECK(lead(doc, LeadPattern::Stepwise) ==
          Pins{{0, 864, 72, 100}, {960, 864, 74, 80}, {1920, 864, 76, 90}, {2880, 864, 76, 80}});
}

TEST_CASE("Stepwise: Avoid rejection - too long, and a repeated F ornament") {
    // Two bars of C in 2/2: F between E and G lasts 864 (> 480), so it becomes the preceding E.
    CHECK(pitchesOf(lead(docOf({ev(1, kC, 8.0)}, {2, 2}), LeadPattern::Stepwise)) == Ints{72, 74, 76, 76, 79, 81, 84, 84});
    // Two bars of C in 6/8: E to G has two intervening subdivisions, both F; each has an Avoid neighbour (and one
    // a repeated pitch), so both become E.
    CHECK(pitchesOf(lead(docOf({ev(1, kC, 6.0)}, {6, 8}), LeadPattern::Stepwise)) ==
          Ints{72, 74, 74, 76, 76, 76, 79, 81, 83, 84, 84, 84});
    // A step larger than two semitones: Am over two bars of 6/8 in A harmonic minor. Between E5 and A5 the two
    // subdivisions take F5 (Avoid) and G#5 (Tension); F's step on to G# is three semitones, so F becomes E.
    Document minor = docOf({ev(1, chordOf(9, "min"), 6.0)}, {6, 8});
    minor.projectKey = Key{{'A', 0}, Mode::HarmonicMinor};
    CHECK(pitchesOf(lead(minor, LeadPattern::Stepwise)) == Ints{72, 74, 74, 76, 76, 80, 81, 83, 83, 84, 84, 84});
}

// --- Colour tone and the arpeggio directions (generators design G6, G7; plan Task 5) ------------
//
// C -> G in C major, `sevenths` off unless said. C's T is 60 64 67 72 76 79 84, G's 62 67 71 74 79 83. `T'` is T plus,
// with `sevenths` on and no colour of the chord's own, the register's pitches of the colour note (C gains B: 71, 83;
// G gains F: 65, 77). `previous` starts at 72 and becomes the last note written.

TEST_CASE("C -> G: Colour tone, the colour note nearest the previous pitch, whatever sevenths says") {
    // C's colour is B: 71 and 83 lie in the register, 71 is nearest 72 (1 against 11). G's is F: 65 and 77 are both 6
    // from 71, and a tie goes up: 77. Full span, velocity 100 (leadSpanHit).
    const Pins expected{{0, 3840, 71, 100}, {3840, 3840, 77, 100}};
    CHECK(lead(cThenG(), LeadPattern::ColourTone) == expected);
    CHECK(lead(cThenG(), LeadPattern::ColourTone, {}, 0, true) == expected);
}

TEST_CASE("C -> G: Arpeggio down") {
    // C from 72, direction down: 67 64 60; nothing below 60, so it turns: 64 67 72 76. G starts at 74, nearest 76
    // among 62 67 71 74 79 83 (2 against 79's 3), down 71 67 62, turns: 67 71 74 79.
    CHECK(lead(cThenG(), LeadPattern::ArpeggioDown) ==
          subdivisionPins44({72, 67, 64, 60, 64, 67, 72, 76, 74, 71, 67, 62, 67, 71, 74, 79}));
}

TEST_CASE("C -> G: Arpeggio up and down") {
    // C: p0 = 72; 72 + 12 = 84 <= 84, so W = T in [72, 84] = 72 76 79 84, starting up: 72 76 79 84, turn at 84 79 76
    // 72, turn at 72 76. G: p0 = 74 (nearest 76); 74 + 12 = 86 > 84, so W = T in [62, 74] = 62 67 71 74, starting
    // down: 74 71 67 62, turn 67 71 74, turn 71.
    CHECK(lead(cThenG(), LeadPattern::ArpeggioUpDown) ==
          subdivisionPins44({72, 76, 79, 84, 79, 76, 72, 76, 74, 71, 67, 62, 67, 71, 74, 71}));
}

TEST_CASE("C -> G: Arpeggio broken") {
    // C: p0 = 72, m = 3 (C E G), up = T in [72, 83] = 72 76 79: three of three, W = up, n = 3, order {0, 2, 1, 2}:
    // 72 79 76 79, twice. G: p0 = 79 (nearest the last note, 79), up = T in [79, 90] = 79 83: two of three, so W = T in
    // [68, 79] descending = 79 74 71, order {0, 2, 1, 2}: 79 71 74 71, twice.
    CHECK(lead(cThenG(), LeadPattern::ArpeggioBroken) ==
          subdivisionPins44({72, 79, 76, 79, 72, 79, 76, 79, 79, 71, 74, 71, 79, 71, 74, 71}));
}

TEST_CASE("C -> G: Arpeggio broken with sevenths") {
    // C: T' = 60 64 67 71 72 76 79 83 84, m = 4, p0 = 72, up = T' in [72, 83] = 72 76 79 83: four of four, n = 4,
    // order {0, 2, 1, 3}: 72 79 76 83, twice. G: T' = 62 65 67 71 74 77 79 83, p0 = 83 (nearest the last note, 83),
    // up = T' in [83, 94] = 83 alone, so W = T' in [72, 83] descending = 83 79 77 74, order {0, 2, 1, 3}: 83 77 79 74,
    // twice.
    CHECK(lead(cThenG(), LeadPattern::ArpeggioBroken, {}, 0, true) ==
          subdivisionPins44({72, 79, 76, 83, 72, 79, 76, 83, 83, 77, 79, 74, 83, 77, 79, 74}));
}

TEST_CASE("Arpeggio broken: D-flat major runs upward because its three notes fit, not because an octave does") {
    // Db in C major: T = 61 65 68 73 77 80. p0 = 73 (1 from 72, against 68's 4). up = T in [73, 84] = 73 77 80, all
    // three classes: W = up, order {0, 2, 1, 2}: 73 80 77 80, twice. An octave above 73 (85) would not fit.
    CHECK(pitchesOf(lead(docOf({ev(1, chordOf(1, "maj"), 4.0)}), LeadPattern::ArpeggioBroken)) ==
          repeated({73, 80, 77, 80}, 2));
}

TEST_CASE("Arpeggio broken: the figure is counted from the chord's first hit and does not restart at bars") {
    // C held for six beats of 3/4, two bars of 2880: subdivision 480, twelve hits at 0, 480, ..., 5280, each gated
    // 480 * 9 / 10 = 432. W = 72 76 79 (every class of C has a member in [72, 83]), n = 3, order {0, 2, 1, 2}: hit k
    // plays W[order[k % 4]], 72 79 76 79 repeated three times. Hit 6 is at 2880, the second bar's start: k % 4 = 2, so
    // 76; a figure restarted at the bar line would play 72 there (and at hit 8, tick 3840, 76 instead of 72).
    // Velocities: 100 at each bar's start (0, 2880), 90 on the other pulses (960, 1920, 3840, 4800), 80 between.
    const Document doc = docOf({ev(1, kC, 6.0)}, {3, 4});
    const Ints v34{100, 80, 90, 80, 90, 80};
    Ints velocities = v34;
    velocities.insert(velocities.end(), v34.begin(), v34.end());
    const Pins expected = gridPins(repeated({72, 79, 76, 79}, 3), 480, 432, velocities);
    CHECK(lead(doc, LeadPattern::ArpeggioBroken) == expected);
    REQUIRE(expected.size() == 12);
    CHECK(expected[6].start == 2880);
    CHECK(expected[6].pitch == 76);
}

TEST_CASE("Arpeggio (up) with sevenths: C alone climbs through B and turns at 84") {
    // T' = 60 64 67 71 72 76 79 83 84 from 72, up: 76 79 83 84, nothing above 84, turns: 83 79 76.
    CHECK(pitchesOf(lead(docOf({ev(1, kC, 4.0)}), LeadPattern::Arpeggio, {}, 0, true)) ==
          Ints{72, 76, 79, 83, 84, 83, 79, 76});
}

TEST_CASE("Arpeggio directions over chords of one, two and five notes") {
    // A root alone: T = 60 72 84. Broken: p0 = 72, m = 1, up = 72, W = {72}, order {0, 0, 0, 0}. Up and down: 72 + 12
    // = 84 fits, W = 72 84, starting up: 72 84, turn 72, turn 84, ...
    const ChordType lone{"test-lone", "1", {0}, Family::Other};
    const Document root = docOf({ev(1, Chord{0, &lone}, 4.0)});
    CHECK(pitchesOf(lead(root, LeadPattern::ArpeggioBroken)) == repeated({72}, 8));
    CHECK(pitchesOf(lead(root, LeadPattern::ArpeggioUpDown)) == repeated({72, 84}, 4));
    // C5: T = 60 67 72 79 84, m = 2, up = 72 79, n = 2, order {0, min(2, 1), min(1, 1), 1} = {0, 1, 1, 1}.
    CHECK(pitchesOf(lead(docOf({ev(1, chordOf(0, "5"), 4.0)}), LeadPattern::ArpeggioBroken)) ==
          repeated({72, 79, 79, 79}, 2));
    // C9 (C E G Bb D): m = 5, up = T in [72, 83] = 72 74 76 79 82, n = 5, order {0, 2, 1, 4}: 72 76 74 82 (the figure
    // passes over the fifth: the first, third, second and last of five).
    CHECK(pitchesOf(lead(docOf({ev(1, chordOf(0, "9"), 4.0)}), LeadPattern::ArpeggioBroken)) ==
          repeated({72, 76, 74, 82}, 2));
}

TEST_CASE("Colour tone and the arpeggio directions in 3/4, 6/8 and 7/8, one bar of C from 72") {
    // 3/4: bar 2880, pulse 960, subdivision 480: six hits every 480, lasting 432; 100 at the start, 90 on the pulses
    // 960 and 1920, 80 between.
    const Document threeFour = docOf({ev(1, kC, 3.0)}, {3, 4});
    const Ints v34{100, 80, 90, 80, 90, 80};
    // 6/8: bar 2880, pulse 1440, subdivision 480: the same starts; 90 only on the pulse 1440 (the file's "6/8 C").
    const Document sixEight = docOf({ev(1, kC, 3.0)}, {6, 8});
    const Ints v68{100, 80, 80, 90, 80, 80};
    // 7/8: bar 3360, pulse 480, subdivision 240: fourteen hits every 240, lasting 216; 100, then 80 off the pulse and
    // 90 on it.
    const Document sevenEight = docOf({ev(1, kC, 3.5)}, {7, 8});
    Ints v78{100};
    for (int k = 1; k < 14; ++k) {
        v78.push_back(k % 2 == 1 ? 80 : 90);
    }
    // Down from 72: 67 64 60, turns at 60: 64 67 72 76 79 84, turns at 84: 79 76 72 67.
    const Ints down{72, 67, 64, 60, 64, 67, 72, 76, 79, 84, 79, 76, 72, 67};
    // Up and down: W = 72 76 79 84, turning at both ends.
    const Ints upDown{72, 76, 79, 84, 79, 76, 72, 76, 79, 84, 79, 76, 72, 76};
    // Broken: W = 72 76 79, order {0, 2, 1, 2}: 72 79 76 79 round and round (three and a half times in 7/8).
    const Ints broken = repeated({72, 79, 76, 79}, 4);
    const auto firstOf = [](const Ints& pitches, std::size_t n) { return Ints(pitches.begin(), pitches.begin() + n); };
    for (const auto& [doc, velocities, step, length] :
         {std::tuple<Document, Ints, int, int>{threeFour, v34, 480, 432}, {sixEight, v68, 480, 432},
          {sevenEight, v78, 240, 216}}) {
        const std::size_t n = velocities.size();
        CAPTURE(n);
        CHECK(lead(doc, LeadPattern::ArpeggioDown) == gridPins(firstOf(down, n), step, length, velocities));
        CHECK(lead(doc, LeadPattern::ArpeggioUpDown) == gridPins(firstOf(upDown, n), step, length, velocities));
        CHECK(lead(doc, LeadPattern::ArpeggioBroken) == gridPins(firstOf(broken, n), step, length, velocities));
        // Colour tone: one note over the whole span at B4 (71, nearest 72), velocity 100.
        CHECK(lead(doc, LeadPattern::ColourTone) == Pins{{0, chordBoundaryTicks(doc).back(), 71, 100}});
    }
    REQUIRE(chordBoundaryTicks(threeFour).back() == 2880);
    REQUIRE(chordBoundaryTicks(sevenEight).back() == 3360);
}

TEST_CASE("Colour tone and the arpeggio directions: a one-hit C of a quarter beat, [0, 240)") {
    const Document doc = docOf({ev(1, kC, 0.25)});
    // Colour tone: the whole span, B4. The arpeggios: one gated hit, 240 * 9 / 10 = 216, at the start note 72.
    CHECK(lead(doc, LeadPattern::ColourTone) == Pins{{0, 240, 71, 100}});
    for (LeadPattern pattern : {LeadPattern::ArpeggioDown, LeadPattern::ArpeggioUpDown, LeadPattern::ArpeggioBroken}) {
        CAPTURE(leadPatternName(pattern));
        CHECK(lead(doc, pattern) == Pins{{0, 216, 72, 100}});
    }
}

TEST_CASE("Sevenths: the arpeggios are unchanged where every chord has a colour of its own; others ignore it") {
    // Am7, Dm7, G7 and Cmaj7 each have their own seventh, so T' is T (G9).
    for (LeadPattern pattern : kArpeggios) {
        CAPTURE(leadPatternName(pattern));
        CHECK(lead(sixTwoFiveOne(), pattern, {}, 0, true) == lead(sixTwoFiveOne(), pattern));
    }
    // Colour tone always plays the colour note; Held tone and Stepwise never read the switch (G9).
    for (LeadPattern pattern : {LeadPattern::ColourTone, LeadPattern::HeldTone, LeadPattern::Stepwise}) {
        CAPTURE(leadPatternName(pattern));
        CHECK(lead(cThenG(), pattern, {}, 0, true) == lead(cThenG(), pattern));
        CHECK(lead(sixTwoFiveOne(), pattern, {}, 0, true) == lead(sixTwoFiveOne(), pattern));
    }
    // Over C -> G (no colour of their own) every arpeggio direction changes with the switch.
    for (LeadPattern pattern : kArpeggios) {
        CAPTURE(leadPatternName(pattern));
        CHECK_FALSE(lead(cThenG(), pattern, {}, 0, true) == lead(cThenG(), pattern));
    }
}

TEST_CASE("Scope {3, 1} of C -> G -> Am: each new pattern keeps exactly chords 1 and 3 of the whole line") {
    const Document doc = docOf({ev(1, kC, 4.0), ev(2, kG, 4.0), ev(3, chordOf(9, "min"), 4.0)});
    for (bool sevenths : {false, true}) {
        for (LeadPattern pattern : {LeadPattern::ColourTone, LeadPattern::ArpeggioDown, LeadPattern::ArpeggioUpDown,
                                    LeadPattern::ArpeggioBroken}) {
            CAPTURE(leadPatternName(pattern));
            CAPTURE(sevenths);
            Pins expected;
            for (const Pin& p : lead(doc, pattern, {}, 0, sevenths)) {
                if (p.start < 3840 || p.start >= 7680) {
                    expected.push_back(p);
                }
            }
            REQUIRE_FALSE(expected.empty());
            CHECK(lead(doc, pattern, {3, 1}, 0, sevenths) == expected);
        }
    }
}

// --- Pentatonic riff (generators design G8); Motif and Guide tones with sevenths (G9) ------------------------------

namespace {

/// `doc` heard in `key`.
Document inKey(Document doc, Key key) {
    doc.projectKey = key;
    return doc;
}

}  // namespace

TEST_CASE("C -> G: Pentatonic riff, take 0") {
    // Take 0 is Motif's: rhythm {0, 2, 4, 6} (the four pulses, gaps of 960 capped at the 960 pulse, gated 864),
    // contour {0, 1, 2, 1}. C major's pentatonic is C D E G A (E lies 4 above C: degrees 0, 1, 2, 4, 5).
    // C: none of the five is Avoid over C, P = 60 62 64 67 69 72 74 76 79 81 84; the chord notes nearest 72 is 72
    // (index 5): 72 74 76 74. G: C is Avoid over G (a semitone above B) and drops out, P = 62 64 67 69 74 76 79 81;
    // of the chord notes D and G, 74 is nearest 72 (index 4): 74 76 79 76.
    const Pins expected{{0, 864, 72, 100},    {960, 864, 74, 90},  {1920, 864, 76, 90}, {2880, 864, 74, 90},
                        {3840, 864, 74, 100}, {4800, 864, 76, 90}, {5760, 864, 79, 90}, {6720, 864, 76, 90}};
    CHECK(lead(cThenG(), LeadPattern::PentatonicRiff) == expected);
    CHECK(lead(cThenG(), LeadPattern::PentatonicRiff, {}, 64) == expected);  // 64 is take 0
}

TEST_CASE("Pentatonic riff: take 9 over C") {
    // Take 9: rhythm 1 (slots 0, 3, 4, 6 at 0, 1440, 1920, 2880; gaps 1440 -> 960 cap, 480, 960, 960; gated 864,
    // 432, 864, 864; 1440 is off the pulse, 80) and contour 1 {0, -1, -2, -1}: from P[5] = 72, P[4] = 69, P[3] = 67.
    const Pins expected{{0, 864, 72, 100}, {1440, 432, 69, 80}, {1920, 864, 67, 90}, {2880, 864, 69, 90}};
    CHECK(lead(docOf({ev(1, kC, 4.0)}), LeadPattern::PentatonicRiff, {}, 9) == expected);
    CHECK(lead(docOf({ev(1, kC, 4.0)}), LeadPattern::PentatonicRiff, {}, 73) == expected);  // 73 is take 9
    // The same notes open C -> G.
    Pins first;
    for (const Pin& p : lead(cThenG(), LeadPattern::PentatonicRiff, {}, 9)) {
        if (p.start < 3840) {
            first.push_back(p);
        }
    }
    CHECK(first == expected);
}

TEST_CASE("Pentatonic riff: E7 keeps G, a Tension by the dominant exception, though G-sharp replaced it") {
    // E7 in C major: E Root, D a ChordTone, C and G Tensions (b13 and #9, the dominant exception), A Avoid (a
    // semitone above G#). P = the classes C D E G: 60 62 64 67 72 74 76 79 84. The chord notes in P are D and E; 74
    // is nearest 72 (index 5): 74 76 79 76. G is in P though the chord scale (C D E F G# A B) has no G.
    const Document doc = docOf({ev(1, chordOf(4, "7"), 4.0)});
    CHECK(pitchesOf(lead(doc, LeadPattern::PentatonicRiff)) == Ints{74, 76, 79, 76});
}

TEST_CASE("Pentatonic riff: the key's pentatonic, read from the key's own scale") {
    // Third major (scale[2] 4 above the tonic): degrees 0, 1, 2, 4, 5; else 0, 2, 3, 4, 6.
    struct Case {
        Key key;
        Chord tonic;
        std::array<int, 5> pentatonic;
    };
    const Case cases[] = {
        {Key{Tonic{'A', 0}, Mode::Aeolian}, chordOf(9, "min"), {9, 0, 2, 4, 7}},         // A C D E G
        {Key{Tonic{'D', 0}, Mode::Dorian}, chordOf(2, "min"), {2, 5, 7, 9, 0}},          // D F G A C
        {Key{Tonic{'C', 0}, Mode::Lydian}, chordOf(0, "maj"), {0, 2, 4, 7, 9}},          // C D E G A
        {Key{Tonic{'B', 0}, Mode::Locrian}, chordOf(11, "dim"), {11, 2, 4, 5, 9}},       // B D E F A
        {Key{Tonic{'A', 0}, Mode::HarmonicMinor}, chordOf(9, "min"), {9, 0, 2, 4, 8}},   // A C D E G#
        {Key{Tonic{'A', 0}, Mode::MelodicMinor}, chordOf(9, "min"), {9, 0, 2, 4, 8}},    // A C D E G#
    };
    for (const Case& c : cases) {
        CAPTURE(c.tonic.root);
        CAPTURE(static_cast<int>(c.key.mode));
        const Document doc = inKey(docOf({ev(1, c.tonic, 4.0)}), c.key);
        for (int v = 0; v < kMotifVariationCount; ++v) {
            CAPTURE(v);
            const Pins pins = lead(doc, LeadPattern::PentatonicRiff, {}, v);
            REQUIRE_FALSE(pins.empty());
            for (const Pin& p : pins) {
                CHECK(std::find(c.pentatonic.begin(), c.pentatonic.end(), p.pitch % 12) != c.pentatonic.end());
            }
        }
    }
    // Am in A minor, take 0: B and F are not in the pentatonic, none of A C D E G is Avoid over Am, P = 60 62 64 67 69
    // 72 74 76 79 81 84, base 72 (index 5): 72 74 76 74.
    CHECK(pitchesOf(lead(inKey(docOf({ev(1, chordOf(9, "min"), 4.0)}), Key{Tonic{'A', 0}, Mode::Aeolian}),
                         LeadPattern::PentatonicRiff)) == Ints{72, 74, 76, 74});
}

TEST_CASE("Pentatonic riff: the raised seventh is in the pentatonic of A harmonic and melodic minor") {
    // Take 8: rhythm 0 = {0, 2, 4, 6}, contour 1 = {0, -1, -2, -1}. Over a lone Am (A C E) in either key the pentatonic
    // is A C D E G# (the third is minor, so degrees 0, 2, 3, 4, 6 of A B C D E F G# and of A B C D E F# G#: the two
    // scales differ only at the sixth degree, which the pentatonic leaves out; the raised seventh is G# = 8).
    // None of the five is Avoid over Am (G# lies below A, not a semitone above a chord note), so P over 60..84 is
    // 60 62 64 68 69 72 74 76 80 81 84 (C D E G# A, then the next octave). Chord notes A, C, E; the one nearest 72 is
    // 72 itself (index 5). Offsets 0, -1, -2, -1 give indices 5, 4, 3, 4: 72 69 68 69, G# (68) among them.
    for (Mode mode : {Mode::HarmonicMinor, Mode::MelodicMinor}) {
        CAPTURE(static_cast<int>(mode));
        const Document doc = inKey(docOf({ev(1, chordOf(9, "min"), 4.0)}), Key{Tonic{'A', 0}, mode});
        CHECK(pitchesOf(lead(doc, LeadPattern::PentatonicRiff, {}, 8)) == Ints{72, 69, 68, 69});
    }
}

TEST_CASE("Motif and Pentatonic riff: a negative take is reduced mathematically by the generator itself") {
    // The store refuses a negative variation, so only the pure generator sees one. -1 mod 64 = ((-1 % 64) + 64) % 64 =
    // 63; INT_MIN = -2^31 = -2^25 * 64 leaves remainder 0, so it is take 0, with no negation of it.
    for (LeadPattern pattern : {LeadPattern::Motif, LeadPattern::PentatonicRiff}) {
        CAPTURE(leadPatternName(pattern));
        const Document doc = cThenG();
        const auto notes = [&](int variation) { return generateLead(doc, pattern, {}, GenerateOptions{variation}); };
        CHECK(notes(-1) == notes(63));
        CHECK(notes(INT_MIN) == notes(0));
        CHECK_FALSE(notes(63) == notes(0));  // the pair is not vacuous: takes 63 and 0 differ
    }
}

TEST_CASE("Pentatonic riff in 3/4, 6/8 and 7/8: Motif take 0's hits, pitches 72 74 76 74") {
    // 3/4: M = 6, slots 0, 2, 4, 6 at 0, 480 (floor(12 / 8) = 1 subdivision), 1440 (3), 1920 (4); gaps 480, 960, 480,
    // 960 (to 2880), capped at the 960 pulse, gated 432, 864, 432, 864; 480 and 1440 are off the pulse (80), 1920 on
    // it (90).
    const Document threeFour = docOf({ev(1, kC, 3.0)}, {3, 4});
    CHECK(lead(threeFour, LeadPattern::PentatonicRiff) ==
          Pins{{0, 432, 72, 100}, {480, 864, 74, 80}, {1440, 432, 76, 80}, {1920, 864, 74, 90}});
    // 6/8 and 7/8: the hits of the file's "6/8 C" and "7/8 C" Motif pins, with P's pitches.
    CHECK(lead(docOf({ev(1, kC, 3.0)}, {6, 8}), LeadPattern::PentatonicRiff) ==
          Pins{{0, 432, 72, 100}, {480, 864, 74, 80}, {1440, 432, 76, 90}, {1920, 864, 74, 80}});
    CHECK(lead(docOf({ev(1, kC, 3.5)}, {7, 8}), LeadPattern::PentatonicRiff) ==
          Pins{{0, 432, 72, 100}, {720, 432, 74, 80}, {1680, 432, 76, 80}, {2400, 432, 74, 90}});
    // In each meter the hits are Motif's own.
    for (const Document& doc : {threeFour, docOf({ev(1, kC, 3.0)}, {6, 8}), docOf({ev(1, kC, 3.5)}, {7, 8})}) {
        const Pins riff = lead(doc, LeadPattern::PentatonicRiff);
        const Pins motif = lead(doc, LeadPattern::Motif);
        REQUIRE(riff.size() == motif.size());
        for (std::size_t k = 0; k < riff.size(); ++k) {
            CHECK(riff[k].start == motif[k].start);
            CHECK(riff[k].length == motif[k].length);
            CHECK(riff[k].velocity == motif[k].velocity);
        }
    }
}

TEST_CASE("Pentatonic riff: a one-hit C of a quarter beat, [0, 240)") {
    // One start; the gap 240 under the 960 cap, gated 216; the base 72.
    CHECK(lead(docOf({ev(1, kC, 0.25)}), LeadPattern::PentatonicRiff) == Pins{{0, 216, 72, 100}});
}

TEST_CASE("Pentatonic riff: a chord with no pentatonic chord note plays Motif's notes, sevenths off") {
    // D-flat major in C major: none of Db, F, Ab is in C D E G A, so no member of P is a Root or ChordTone.
    const Document doc = docOf({ev(1, chordOf(1, "maj"), 4.0)});
    for (int v = 0; v < kMotifVariationCount; ++v) {
        CAPTURE(v);
        const Pins motif = lead(doc, LeadPattern::Motif, {}, v, false);
        REQUIRE_FALSE(motif.empty());
        CHECK(lead(doc, LeadPattern::PentatonicRiff, {}, v, false) == motif);
        CHECK(lead(doc, LeadPattern::PentatonicRiff, {}, v, true) == motif);
    }
    // With the switch on Motif itself reads T' (Db gains its colour C), so the fallback is not Motif-with-the-switch.
    CHECK_FALSE(lead(doc, LeadPattern::Motif, {}, 0, true) == lead(doc, LeadPattern::Motif, {}, 0, false));
}

TEST_CASE("Pentatonic riff: 64 takes over C -> G -> Am -> F") {
    const Chord chords[] = {kC, kG, chordOf(9, "min"), chordOf(5, "maj")};
    const Document doc = docOf({ev(1, chords[0], 4.0), ev(2, chords[1], 4.0), ev(3, chords[2], 4.0),
                                ev(4, chords[3], 4.0)});
    std::vector<Pins> takes;
    for (int v = 0; v < kMotifVariationCount; ++v) {
        CAPTURE(v);
        const Pins pins = lead(doc, LeadPattern::PentatonicRiff, {}, v);
        REQUIRE_FALSE(pins.empty());
        for (int c = 0; c < 4; ++c) {
            const Guide guide = harmonicGuide(chords[c], doc.projectKey);
            for (const Pin& p : pins) {
                if (p.start >= 3840 * c && p.start < 3840 * (c + 1)) {
                    CHECK(p.pitch >= kLeadLowest);
                    CHECK(p.pitch <= kLeadHighest);
                    CHECK(guide.role[static_cast<std::size_t>(p.pitch % 12)] != GuideRole::Avoid);
                }
            }
            REQUIRE_FALSE(from(pins, 3840 * c).empty());
            CHECK(from(pins, 3840 * c).front().start == 3840 * c);
        }
        for (const Pins& other : takes) {
            CHECK_FALSE(other == pins);
        }
        CHECK(lead(doc, LeadPattern::PentatonicRiff, {}, v) == pins);
        CHECK(lead(doc, LeadPattern::PentatonicRiff, {}, v, true) == pins);
        takes.push_back(pins);
    }
}

TEST_CASE("Pentatonic riff: scope {3, 1} of C -> G -> Am keeps exactly chords 1 and 3 of the whole line") {
    const Document doc = docOf({ev(1, kC, 4.0), ev(2, kG, 4.0), ev(3, chordOf(9, "min"), 4.0)});
    for (int v : {0, 9, 63}) {
        CAPTURE(v);
        Pins expected;
        for (const Pin& p : lead(doc, LeadPattern::PentatonicRiff, {}, v)) {
            if (p.start < 3840 || p.start >= 7680) {
                expected.push_back(p);
            }
        }
        REQUIRE_FALSE(expected.empty());
        CHECK(lead(doc, LeadPattern::PentatonicRiff, {3, 1}, v) == expected);
    }
}

TEST_CASE("the new patterns keep the track domain") {
    // The new lead patterns (generators design G6-G8), every one a single voice: whatever the meter, progression,
    // first chord length, sevenths and take, each chord gets a note, every note lies inside its chord, lasts at least
    // kMinBassHitTicks (the lead's hits share the bass's floor) and ends by the chord's end, pitches stay in
    // kLeadLowest..kLeadHighest, and no two notes overlap in time.
    struct MeterCase {
        const char* name;
        Meter meter;
    };
    const MeterCase meters[] = {{"4/4", {4, 4}}, {"3/4", {3, 4}}, {"6/8", {6, 8}}, {"7/8", {7, 8}}, {"2/2", {2, 2}},
                                {"5/4", {5, 4}}};
    struct Progression {
        const char* name;
        std::vector<ChordEvent> events;
    };
    const Progression progressions[] = {
        {"C -> G", {ev(1, kC, 4.0), ev(2, kG, 4.0)}},
        {"Am7 -> Dm7 -> G7 -> Cmaj7",
         {ev(1, chordOf(9, "m7"), 4.0), ev(2, chordOf(2, "m7"), 4.0), ev(3, chordOf(7, "7"), 4.0),
          ev(4, chordOf(0, "maj7"), 4.0)}}};
    const LeadPattern patterns[] = {LeadPattern::ColourTone, LeadPattern::ArpeggioDown, LeadPattern::ArpeggioUpDown,
                                    LeadPattern::ArpeggioBroken, LeadPattern::PentatonicRiff};
    // 0.75 beats is 720 ticks, off the 480-tick subdivision grid of 4/4 and every pulse of the other meters.
    constexpr double kOffGridBeats = 0.75;
    int combinations = 0;
    int chordsChecked = 0;
    for (const MeterCase& m : meters) {
        CAPTURE(std::string(m.name));
        for (const Progression& progression : progressions) {
            CAPTURE(std::string(progression.name));
            for (bool offGrid : {false, true}) {
                CAPTURE(offGrid);
                std::vector<ChordEvent> events = progression.events;
                if (offGrid) {
                    events.front().lengthBeats = kOffGridBeats;
                }
                const Document doc = docOf(events, m.meter);
                const ChordTimeline timeline = chordTimeline(doc);
                REQUIRE(timeline.boundaries.size() == events.size() + 1);
                for (LeadPattern pattern : patterns) {
                    CAPTURE(std::string(leadPatternName(pattern)));
                    for (bool sevenths : {false, true}) {
                        CAPTURE(sevenths);
                        // The take patterns get takes 0, 9 and 63; the others read no variation, so one call.
                        const Ints takes = hasTakes(pattern) ? Ints{0, 9, 63} : Ints{0};
                        for (int take : takes) {
                            CAPTURE(take);
                            const std::vector<GeneratedNote> notes =
                                generateLead(doc, pattern, {}, GenerateOptions{take, sevenths});
                            ++combinations;
                            std::vector<int> perChord(events.size(), 0);
                            std::vector<std::pair<int, int>> spans;  // absolute [start, end) of every note
                            for (const GeneratedNote& n : notes) {
                                const int index = timeline.indexOf(n.anchorEventId);
                                REQUIRE(index >= 0);
                                CAPTURE(index);
                                const int start = timeline.boundaries[static_cast<std::size_t>(index)];
                                const int end = timeline.boundaries[static_cast<std::size_t>(index) + 1];
                                CHECK(n.offsetTick >= 0);
                                CHECK(start + n.offsetTick < end);
                                CHECK(n.lengthTicks >= kMinBassHitTicks);
                                CHECK(start + n.offsetTick + n.lengthTicks <= end);
                                CHECK(n.pitch >= kLeadLowest);
                                CHECK(n.pitch <= kLeadHighest);
                                ++perChord[static_cast<std::size_t>(index)];
                                spans.emplace_back(start + n.offsetTick, start + n.offsetTick + n.lengthTicks);
                            }
                            for (std::size_t chord = 0; chord < events.size(); ++chord) {
                                CAPTURE(chord);
                                CHECK(perChord[chord] >= 1);
                                ++chordsChecked;
                            }
                            std::sort(spans.begin(), spans.end());
                            for (std::size_t i = 1; i < spans.size(); ++i) {
                                CAPTURE(i);
                                CHECK(spans[i].first >= spans[i - 1].second);
                            }
                        }
                    }
                }
            }
        }
    }
    // Calls: 6 meters * 2 progressions * 2 first chords * 2 switch values = 48 documents-with-switch, each making
    // 7 calls (Colour tone, the three arpeggios 1 each, Pentatonic riff 3): 48 * 7 = 336.
    CHECK(combinations == 6 * 2 * 2 * 2 * (1 + 1 + 1 + 1 + 3));
    // Chords: the two progressions have 2 and 4 chords, and each call checks all of its document's chords:
    // 6 meters * (2 + 4) * 2 first chords * 2 switch values * 7 calls = 1008.
    CHECK(chordsChecked == 6 * (2 + 4) * 2 * 2 * 7);
}

TEST_CASE("Motif with sevenths, C -> G, take 0") {
    // C: T' = 60 64 67 71 72 76 79 83 84 (B added), base 72 (index 4): 72 76 79 76, as without the switch (71 lies
    // below the base and contour {0, 1, 2, 1} never goes below it). G: T' = 62 65 67 71 74 77 79 83 (F added), base 71
    // (index 3): 71 74 77 74; off, T = 62 67 71 74 79 83, base 71 (index 2): 71 74 79 74.
    CHECK(lead(cThenG(), LeadPattern::Motif, {}, 0, true) ==
          Pins{{0, 864, 72, 100},    {960, 864, 76, 90},  {1920, 864, 79, 90}, {2880, 864, 76, 90},
               {3840, 864, 71, 100}, {4800, 864, 74, 90}, {5760, 864, 77, 90}, {6720, 864, 74, 90}});
}

TEST_CASE("Motif with sevenths: Dm alone, take 0") {
    // Off: T = 62 65 69 74 77 81, base 74 (index 3; 69 is 3 away, 74 2): 74 77 81 77. On: the colour C adds 60 72 84,
    // T' = 60 62 65 69 72 74 77 81 84, base 72 (index 4): 72 74 77 74.
    const Document doc = docOf({ev(1, chordOf(2, "min"), 4.0)});
    CHECK(pitchesOf(lead(doc, LeadPattern::Motif)) == Ints{74, 77, 81, 77});
    CHECK(pitchesOf(lead(doc, LeadPattern::Motif, {}, 0, true)) == Ints{72, 74, 77, 74});
}

TEST_CASE("Guide tones with sevenths, C -> G") {
    // C: A = E, B = the colour B (not G). Pairs within 7 semitones of E and B pitches; from 72 the least by
    // (|a - 72|, |b - a|, -a, -b) is (71, 76): (1, 5). G: A = B, B = the colour F; from 76, a = 77 is nearest (1 away);
    // (77, 71) and (77, 83) tie on (1, 6, -77) and -83 < -71 picks 83.
    CHECK(lead(cThenG(), LeadPattern::GuideTones, {}, 0, true) ==
          Pins{{0, 1920, 71, 100}, {1920, 1920, 76, 90}, {3840, 1920, 77, 100}, {5760, 1920, 83, 90}});
}

TEST_CASE("Guide tones with sevenths: a chord with a colour of its own is unchanged") {
    // Am7, Dm7, G7 and Cmaj7 have their own sevenths; C6 its own sixth (E and G either way).
    CHECK(lead(sixTwoFiveOne(), LeadPattern::GuideTones, {}, 0, true) ==
          lead(sixTwoFiveOne(), LeadPattern::GuideTones));
    const Document six = docOf({ev(1, chordOf(0, "6"), 4.0)});
    CHECK(lead(six, LeadPattern::GuideTones, {}, 0, true) == lead(six, LeadPattern::GuideTones));
    CHECK(lead(six, LeadPattern::GuideTones) == Pins{{0, 1920, 76, 100}, {1920, 1920, 79, 90}});
}
