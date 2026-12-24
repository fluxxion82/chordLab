#include "doctest.h"
#include "golden_file.h"

#include "chordlab/generate.h"

#include "chordlab/chord.h"
#include "chordlab/compiler.h"
#include "chordlab/document.h"
#include "chordlab/feel.h"
#include "chordlab/guide.h"
#include "chordlab/json_api.h"
#include "chordlab/meter.h"
#include "chordlab/pitch.h"
#include "chordlab/scale.h"
#include "chordlab/symbol.h"
#include "chordlab/tracks.h"

#include <algorithm>
#include <array>
#include <climits>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <ostream>
#include <string>
#include <utility>
#include <vector>

using namespace chordlab;

namespace {

/// A pinned note of D16, `(startTick, lengthTicks, pitch, velocity)`, the start absolute (the chord's boundary plus
/// the note's offset), so a chord that starts at 0 reads exactly as D16 writes it.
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

using Pins = std::vector<Pin>;
using Ints = std::vector<int>;

Chord chordOf(PitchClass root, const char* typeId) {
    return Chord{root, &chordType(typeId)};
}

const Chord kC = chordOf(0, "maj");
const Chord kG = chordOf(7, "maj");

/// A chord event of `beats` beats; `inversion` given makes it manual.
ChordEvent ev(int id, Chord chord, double beats, int velocity = 100, int inversion = 0) {
    ChordEvent e{id, chord, beats, velocity};
    e.inversion = inversion;
    e.manualVoicing = inversion != 0;
    return e;
}

/// A chord of exactly `ticks` ticks (the boundaries round the cumulative beats once, D3).
ChordEvent evTicks(int id, Chord chord, int ticks) {
    return ev(id, chord, ticks / static_cast<double>(kFeelTicksPerBeat));
}

Document docOf(std::vector<ChordEvent> events, Meter meter = {4, 4}, Feel feel = {}, bool loop = false) {
    Document doc;
    doc.events = std::move(events);
    doc.meter = meter;
    doc.feel = feel;
    doc.progressionLoop = loop;
    return doc;
}

/// An arpeggio feel: strum off, humanise off.
Feel arp(ArpPattern pattern, ArpRate rate = ArpRate::Subdivision, ArpRange range = ArpRange::One) {
    Feel feel;
    feel.rhythm = Rhythm::Arpeggio;
    feel.pattern = pattern;
    feel.rate = rate;
    feel.range = range;
    return feel;
}

/// `generateBass` as pins, each start made absolute through its anchor's boundary.
Pins generated(const Document& doc, BassPattern pattern, const std::vector<int>& scope = {},
               GenerateOptions options = {}) {
    const ChordTimeline timeline = chordTimeline(doc);
    Pins pins;
    for (const GeneratedNote& n : generateBass(doc, pattern, scope, options)) {
        const int index = timeline.indexOf(n.anchorEventId);
        REQUIRE(index >= 0);
        pins.push_back(Pin{timeline.boundaries[static_cast<std::size_t>(index)] + n.offsetTick, n.lengthTicks, n.pitch,
                           n.velocity});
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

Ints startsOf(const Pins& pins) {
    Ints out;
    for (const Pin& p : pins) {
        out.push_back(p.start);
    }
    return out;
}

Ints lengthsOf(const Pins& pins) {
    Ints out;
    for (const Pin& p : pins) {
        out.push_back(p.length);
    }
    return out;
}

Ints velocitiesOf(const Pins& pins) {
    Ints out;
    for (const Pin& p : pins) {
        out.push_back(p.velocity);
    }
    return out;
}

/// `count` values `value`.
Ints repeated(int count, int value) {
    return Ints(static_cast<std::size_t>(count), value);
}

/// A test-only chord type without a fifth (a dominant seventh, no fifth), not in the dictionary.
const ChordType kNoFifth{"test-no-fifth", "7no5", {0, 4, 10}, Family::Major};

}  // namespace

// --- names and helpers -------------------------------------------------------------------

TEST_CASE("bassPatternName / bassPatternFromName: one table, ten names, exact spelling") {
    const char* const names[] = {"roots",   "rootPulse", "rootFifth",        "octaves", "followFeel",
                                 "walking", "arpeggio",  "rootFifthSeventh", "riff", "keepANote"};
    static_assert(sizeof(names) / sizeof(names[0]) == kBassPatternCount, "one name per pattern");
    for (int i = 0; i < kBassPatternCount; ++i) {
        const auto pattern = static_cast<BassPattern>(i);
        CHECK(std::string(bassPatternName(pattern)) == names[i]);
        CHECK(bassPatternFromName(names[i]) == pattern);
    }
    CHECK(bassPatternFromName("Roots") == std::nullopt);
    CHECK(bassPatternFromName(" roots") == std::nullopt);
    CHECK(bassPatternFromName("") == std::nullopt);
    CHECK(bassPatternFromName("root-fifth") == std::nullopt);
}

TEST_CASE("placeBass: the lowest pitch of the class in 28..39") {
    CHECK(kBassLowest == 28);
    CHECK(kBassHighest == 39);
    CHECK(kWalkingHighest == 52);
    CHECK(kMinBassHitTicks == kMinTrackNoteTicks);
    CHECK(placeBass(60) == 36);
    CHECK(placeBass(64) == 28);
    CHECK(placeBass(67) == 31);
    CHECK(placeBass(63) == 39);
    CHECK(placeBass(28) == 28);
    CHECK(placeBass(39) == 39);
    CHECK(placeBass(40) == 28);
    CHECK(placeBass(27) == 39);
    CHECK(placeBass(0) == 36);
    CHECK(placeBass(127) == 31);
    CHECK(placeBass(-1) == 35);
}

TEST_CASE("structuralFifth: perfect when the type has one, else the altered fifth by structure; none without") {
    CHECK(structuralFifth(chordType("maj")) == 7);
    CHECK(structuralFifth(chordType("min")) == 7);
    CHECK(structuralFifth(chordType("5")) == 7);
    CHECK(structuralFifth(chordType("sus2")) == 7);
    CHECK(structuralFifth(chordType("sus4")) == 7);
    CHECK(structuralFifth(chordType("dim")) == 6);
    CHECK(structuralFifth(chordType("m7b5")) == 6);
    CHECK(structuralFifth(chordType("dim7")) == 6);
    CHECK(structuralFifth(chordType("aug")) == 8);
    CHECK(structuralFifth(chordType("augMaj7")) == 8);
    CHECK(structuralFifth(chordType("7#11")) == 7);  // its #11 is a tritone, but not its fifth
    CHECK(structuralFifth(chordType("maj7#11")) == 7);
    CHECK(structuralFifth(kNoFifth) == std::nullopt);
    for (const ChordType& type : allChordTypes()) {
        CAPTURE(type.id);
        CHECK(structuralFifth(type).has_value());  // every dictionary type has one
    }
}

TEST_CASE("bassAccent: chord or bar start 100, other pulse 90, other subdivision 80") {
    CHECK(bassAccent({4, 4}, 720, 720) == 100);
    CHECK(bassAccent({4, 4}, 0, 3840) == 100);
    CHECK(bassAccent({4, 4}, 0, 960) == 90);
    CHECK(bassAccent({4, 4}, 0, 480) == 80);
    CHECK(bassAccent({6, 8}, 0, 1440) == 90);
    CHECK(bassAccent({6, 8}, 0, 480) == 80);
    CHECK(bassAccent({6, 8}, 0, 2880) == 100);
    CHECK(bassAccent({7, 8}, 0, 480) == 90);
    CHECK(bassAccent({7, 8}, 0, 240) == 80);
    CHECK(bassAccent({7, 8}, 0, 3360) == 100);
}

// --- the colour note ---------------------------------------------------------------------

namespace {

const Key kCMajorKey{Tonic{'C', 0}, Mode::Ionian};

/// `colourTone` as text, "<pitch class> own" or "<pitch class> key", so a failure names both halves.
std::string colourOf(const Chord& chord, const Key& key) {
    const ColourTone tone = colourTone(chord, key);
    return std::to_string(tone.pitchClass) + (tone.own ? " own" : " key");
}

}  // namespace

TEST_CASE("colourTone: the chord's own seventh or sixth") {
    // Step 1, the smallest interval lettered a seventh (chordToneDegree 6), root C = 0.
    CHECK(colourOf(chordOf(0, "maj7"), kCMajorKey) == "11 own");  // 11, B
    CHECK(colourOf(chordOf(0, "7"), kCMajorKey) == "10 own");     // 10, Bb
    CHECK(colourOf(chordOf(0, "m7"), kCMajorKey) == "10 own");    // 10, Bb
    CHECK(colourOf(chordOf(0, "dim7"), kCMajorKey) == "9 own");   // 9 beside a b5 is lettered a seventh: Bbb
    CHECK(colourOf(chordOf(0, "m7b5"), kCMajorKey) == "10 own");  // 10, Bb
    CHECK(colourOf(chordOf(0, "9"), kCMajorKey) == "10 own");     // 10, Bb (14 is the ninth, degree 1)
    // Step 2, no seventh: the interval below 12 lettered a sixth (chordToneDegree 5).
    CHECK(colourOf(chordOf(0, "6"), kCMajorKey) == "9 own");   // 9, A
    CHECK(colourOf(chordOf(0, "m6"), kCMajorKey) == "9 own");  // 9, A
    CHECK(colourOf(chordOf(0, "69"), kCMajorKey) == "9 own");  // 9, A (14 is the ninth, degree 1)
}

TEST_CASE("colourTone: from the key, C major") {
    // Step 3 over the key's own chords: the root's letter, six letters up, the key's tone on that letter.
    // Chord scale = C D E F G A B for every chord here (no chord tone outside the key).
    CHECK(colourOf(chordOf(0, "maj"), kCMajorKey) == "11 key");  // C -> B: B = 11, 11 above C, Tension
    CHECK(colourOf(chordOf(2, "min"), kCMajorKey) == "0 key");   // D -> C: C = 0, 10 above D, Tension
    CHECK(colourOf(chordOf(4, "min"), kCMajorKey) == "2 key");   // E -> D: D = 2, 10 above E, Tension
    CHECK(colourOf(chordOf(5, "maj"), kCMajorKey) == "4 key");   // F -> E: E = 4, 11 above F, Tension
    CHECK(colourOf(chordOf(7, "maj"), kCMajorKey) == "5 key");   // G -> F: F = 5, 10 above G, Tension (E is no chord note)
    CHECK(colourOf(chordOf(9, "min"), kCMajorKey) == "7 key");   // A -> G: G = 7, 10 above A, Tension
    CHECK(colourOf(chordOf(11, "dim"), kCMajorKey) == "9 key");  // B -> A: A = 9, 10 above B, Tension
    CHECK(colourOf(chordOf(0, "sus4"), kCMajorKey) == "11 key");  // C -> B: 11; B is not a semitone above C F G
    CHECK(colourOf(chordOf(0, "5"), kCMajorKey) == "11 key");     // C -> B: 11
    CHECK(colourOf(chordOf(0, "add9"), kCMajorKey) == "11 key");  // C -> B: 11 (add9 has no seventh or sixth)
}

TEST_CASE("colourTone: chords from outside the key") {
    // In C major; each chord tone outside the key replaces the key's tone on its letter (guide.h step 2).
    // D (D F# A): scale C D E F# G A B; D -> C: C = 0, 10 above D, Tension (the applied dominant's minor seventh).
    CHECK(colourOf(chordOf(2, "maj"), kCMajorKey) == "0 key");
    // E (E G# B): scale C D E F G# A B; E -> D: D = 2, 10 above E, Tension.
    CHECK(colourOf(chordOf(4, "maj"), kCMajorKey) == "2 key");
    // Fm (F Ab C): scale C D E F G Ab B; F -> E: E = 4, 11 above F, Tension (the key's note, a major seventh).
    CHECK(colourOf(chordOf(5, "min"), kCMajorKey) == "4 key");
    // Bb (Bb D F): scale C D E F G A Bb; B -> A: A = 9, 11 above Bb, Tension.
    CHECK(colourOf(chordOf(10, "maj"), kCMajorKey) == "9 key");
    // Ab (Ab C Eb): scale C D Eb F G Ab B; A -> G: G = 7, 11 above Ab, Tension.
    CHECK(colourOf(chordOf(8, "maj"), kCMajorKey) == "7 key");
    // Eb (Eb G Bb): scale C D Eb F G A Bb; E -> D: D = 2, 11 above Eb, Tension.
    CHECK(colourOf(chordOf(3, "maj"), kCMajorKey) == "2 key");
    // Db (Db F Ab): scale C Db E F G Ab B; D -> C: C = 0, 11 above Db, Tension.
    CHECK(colourOf(chordOf(1, "maj"), kCMajorKey) == "0 key");
}

TEST_CASE("colourTone: the key decides") {
    // C in F major (F G A Bb C D E): C -> B: Bb = 10, 10 above C, Tension.
    CHECK(colourOf(chordOf(0, "maj"), Key{Tonic{'F', 0}, Mode::Ionian}) == "10 key");
    // C in G major (G A B C D E F#): C -> B: B = 11, 11 above C, Tension.
    CHECK(colourOf(chordOf(0, "maj"), Key{Tonic{'G', 0}, Mode::Ionian}) == "11 key");
    const Key cHarmonicMinor{Tonic{'C', 0}, Mode::HarmonicMinor};  // C D Eb F G Ab B
    // Bdim (B D F): B -> A: Ab = 8, 8 - 11 = -3, 9 above B, Tension.
    CHECK(colourOf(chordOf(11, "dim"), cHarmonicMinor) == "8 key");
    // Cm (C Eb G): C -> B: B = 11, 11 above C, Tension (not a semitone above Bb, which is no chord tone).
    CHECK(colourOf(chordOf(0, "min"), cHarmonicMinor) == "11 key");
    // Cm in C minor (C D Eb F G Ab Bb): C -> B: Bb = 10, 10 above C, Tension.
    CHECK(colourOf(chordOf(0, "min"), Key{Tonic{'C', 0}, Mode::Aeolian}) == "10 key");
}

TEST_CASE("colourTone: the flat seventh when the key's note clashes or is too low") {
    // F#aug (F# A# Cx = D) in C Dorian (C D Eb F G A Bb): F# replaces F, A# and D are key pitch classes, so the
    // scale is C D Eb F# G A Bb. F -> E: Eb = 3, 3 - 6 = -3, 9 above F#, but a semitone above the chord's D: Avoid.
    // Step 4: 6 + 10 = 16 = 4, E (generators plan clarification 5).
    CHECK(colourOf(chordOf(6, "aug"), Key{Tonic{'C', 0}, Mode::Dorian}) == "4 key");
    // Caug (C E G#) in C major: scale C D E F G# A B; C -> B: B = 11, 11 above C, Tension: step 3.
    CHECK(colourOf(chordOf(0, "aug"), kCMajorKey) == "11 key");
    // B (B D# F#) in Fb Locrian (Fb Gbb Abb Bbb Cbb Dbb Ebb = 4 5 7 9 10 0 2), a spelling the engine accepts but
    // never chooses. B -> A: Abb = 7, 7 - 11 = -4, 8 above B: too low, so step 4: 11 + 10 = 21 = 9, A natural.
    // A is the key's Bbb, which the chord's B replaced in the chord scale, so its guide role is Avoid: step 4
    // promises no role.
    const Key fFlatLocrian{Tonic{'F', -1}, Mode::Locrian};
    const Chord bMajor = chordOf(11, "maj");
    CHECK(colourOf(bMajor, fFlatLocrian) == "9 key");
    CHECK(harmonicGuide(bMajor, fFlatLocrian).role[9] == GuideRole::Avoid);
}

TEST_CASE("colourTone: a sweep") {
    int cases = 0;
    for (PitchClass pc = 0; pc < 12; ++pc) {
        for (int m = 0; m < kNumModes; ++m) {
            const Key key{canonicalTonic(pc, Mode(m)), Mode(m)};
            for (PitchClass root = 0; root < 12; ++root) {
                for (const ChordType& type : allChordTypes()) {
                    const Chord chord{root, &type};
                    const ColourTone tone = colourTone(chord, key);
                    const int interval = pitchClassOf(tone.pitchClass - root);
                    bool hasSeventh = false;
                    bool hasSixth = false;
                    for (int i : type.intervals) {
                        hasSeventh = hasSeventh || chordToneDegree(type, i) == 6;
                        hasSixth = hasSixth || (i < 12 && chordToneDegree(type, i) == 5);
                    }
                    // Every colour note lies 9, 10 or 11 above the root. Own: the type's interval of that size is its
                    // seventh (degree 6), or its sixth (degree 5) when it has no seventh. Not own: never Avoid
                    // (canonical keys only).
                    bool bad = tone.pitchClass < 0 || tone.pitchClass > 11 || interval < 9 ||
                               tone.own != (hasSeventh || hasSixth);
                    if (!bad && tone.own) {
                        bool held = false;
                        for (int i : type.intervals) {
                            held = held || (i == interval && chordToneDegree(type, i) == (hasSeventh ? 6 : 5));
                        }
                        bad = !held;
                    } else if (!bad) {
                        const Guide guide = harmonicGuide(chord, key);
                        bad = guide.role[static_cast<std::size_t>(tone.pitchClass)] == GuideRole::Avoid;
                    }
                    if (bad) {
                        CAPTURE(pc);
                        CAPTURE(m);
                        CAPTURE(root);
                        CAPTURE(type.id);
                        CAPTURE(tone.pitchClass);
                        CAPTURE(tone.own);
                        CHECK_FALSE(bad);
                    }
                    ++cases;
                }
            }
        }
    }
    CHECK(cases == 12 * kNumModes * 12 * static_cast<int>(allChordTypes().size()));
}

// --- the common hit builder --------------------------------------------------------------

TEST_CASE("bassGridHits: D16's pinned spans [959, 1920) and [0, 961) keep the chord-start attack") {
    // [959, 1920): hits 959 and 960; the first would last 0, so the hit after it goes; 961 * 9 / 10 = 864.
    CHECK(bassGridHits({4, 4}, 959, 1920, 960, false) == std::vector<BassHit>{{959, 864, 100}});
    // [0, 961): hits 0 and 960; the second would last 0 and goes.
    CHECK(bassGridHits({4, 4}, 0, 961, 960, false) == std::vector<BassHit>{{0, 864, 100}});
    // Full gap: the same removals, lengths to the end.
    CHECK(bassGridHits({4, 4}, 959, 1920, 960, true) == std::vector<BassHit>{{959, 961, 100}});
}

TEST_CASE("bassGridHits: gates, accents, full gaps; removal repeats with the gaps recomputed") {
    CHECK(bassGridHits({4, 4}, 0, 3840, 960, false) ==
          std::vector<BassHit>{{0, 864, 100}, {960, 864, 90}, {1920, 864, 90}, {2880, 864, 90}});
    CHECK(bassGridHits({4, 4}, 0, 3840, 960, true) ==
          std::vector<BassHit>{{0, 960, 100}, {960, 960, 90}, {1920, 960, 90}, {2880, 960, 90}});
    CHECK(bassGridHits({4, 4}, 720, 1920, 480, false) ==
          std::vector<BassHit>{{720, 216, 100}, {960, 432, 90}, {1440, 432, 80}});
    // A short middle hit: [0, 990) on the 4/4 subdivision is 0, 480, 960; 960 lasts 27 and goes, 480 then lasts 459.
    CHECK(bassGridHits({4, 4}, 0, 990, 480, false) == std::vector<BassHit>{{0, 432, 100}, {480, 459, 80}});
    // Gated 9/10 the cut is at 34 ticks: [0, 994) keeps 960 at 30, [0, 993) loses it at 29.
    CHECK(bassGridHits({4, 4}, 0, 994, 480, false).size() == 3);
    CHECK(bassGridHits({4, 4}, 0, 993, 480, false).size() == 2);
    // Full gap: the cut is at 30 ticks.
    CHECK(bassGridHits({4, 4}, 0, 990, 480, true).size() == 3);
    CHECK(bassGridHits({4, 4}, 0, 989, 480, true).size() == 2);
    // Repeated removal: [935, 1440) on the 7/8 half step (120): 935, 960, 1080, ...; 935 lasts 22, so 960 goes, then
    // 935 lasts 130 and stays.
    const std::vector<BassHit> hits = bassGridHits({7, 8}, 935, 1440, 120, false);
    REQUIRE(hits.size() == 4);
    CHECK(hits[0] == BassHit{935, 130, 100});
    CHECK(hits[1].start == 1080);
    CHECK(bassGridHits({4, 4}, 100, 100, 960, false).empty());
}

// --- Roots ------------------------------------------------------------------------------

TEST_CASE("Roots: one note over the whole span at B, velocity 100, whatever the chord velocity") {
    CHECK(generated(docOf({ev(1, kC, 4.0, 60)}), BassPattern::Roots) == Pins{{0, 3840, 36, 100}});
    CHECK(generated(docOf({ev(1, kC, 4.0), ev(2, kC, 4.0, 100, 1)}), BassPattern::Roots) ==
          Pins{{0, 3840, 36, 100}, {3840, 3840, 28, 100}});  // C/E sounds E
    // An off-grid span: from its start to its end.
    CHECK(generated(docOf({evTicks(1, kC, 959), evTicks(2, kG, 961)}), BassPattern::Roots, {2}) ==
          Pins{{959, 961, 31, 100}});
}

// --- Root pulse -------------------------------------------------------------------------

TEST_CASE("Root pulse: pulse hits, gated, B, accents; D16's [959, 1920) and [0, 961) through a document") {
    CHECK(generated(docOf({ev(1, kC, 4.0)}), BassPattern::RootPulse) ==
          Pins{{0, 864, 36, 100}, {960, 864, 36, 90}, {1920, 864, 36, 90}, {2880, 864, 36, 90}});
    const Document offGrid = docOf({evTicks(1, kC, 959), evTicks(2, kC, 961)});
    REQUIRE(chordBoundaryTicks(offGrid) == std::vector<std::int32_t>{0, 959, 1920});
    CHECK(generated(offGrid, BassPattern::RootPulse, {2}) == Pins{{959, 864, 36, 100}});
    const Document shortTail = docOf({evTicks(1, kC, 961)});
    CHECK(generated(shortTail, BassPattern::RootPulse) == Pins{{0, 864, 36, 100}});
    // A bar start inside a chord is accented as one.
    CHECK(velocitiesOf(generated(docOf({ev(1, kC, 8.0)}), BassPattern::RootPulse)) == Ints{100, 90, 90, 90, 100, 90, 90, 90});
}

// --- Root–fifth -------------------------------------------------------------------------

TEST_CASE("Root-fifth: D16's seven chords on a 4-beat 4/4 chord") {
    const auto check = [](Chord chord, int inversion, const Ints& expected) {
        const Pins pins = generated(docOf({ev(1, chord, 4.0, 100, inversion)}), BassPattern::RootFifth);
        CHECK(startsOf(pins) == Ints{0, 960, 1920, 2880});
        CHECK(lengthsOf(pins) == repeated(4, 864));
        CHECK(velocitiesOf(pins) == Ints{100, 90, 90, 90});
        CHECK(pitchesOf(pins) == expected);
    };
    SUBCASE("C") { check(kC, 0, {36, 43, 36, 43}); }
    SUBCASE("Cdim") { check(chordOf(0, "dim"), 0, {36, 42, 36, 42}); }
    SUBCASE("Caug") { check(chordOf(0, "aug"), 0, {36, 44, 36, 44}); }
    SUBCASE("C7#11 takes its perfect fifth") { check(chordOf(0, "7#11"), 0, {36, 43, 36, 43}); }
    SUBCASE("C/E: the bass and the fifth above it") { check(kC, 1, {28, 31, 28, 31}); }
    SUBCASE("C/G: the fifth in the bass repeats B") { check(kC, 2, {31, 31, 31, 31}); }
    SUBCASE("a type without a fifth repeats B") { check(Chord{0, &kNoFifth}, 0, {36, 36, 36, 36}); }
}

TEST_CASE("Root-fifth: 6/8, and the alternation restarts at each chord") {
    const Pins pins = generated(docOf({ev(1, kC, 3.0)}, {6, 8}), BassPattern::RootFifth);
    CHECK(pins == Pins{{0, 1296, 36, 100}, {1440, 1296, 43, 90}});
    // Three beats of C then G: C's third hit is even (B); G restarts on its own B.
    CHECK(pitchesOf(generated(docOf({ev(1, kC, 3.0), ev(2, kG, 2.0)}), BassPattern::RootFifth)) ==
          Ints{36, 43, 36, 31, 38});
}

// --- Octaves ----------------------------------------------------------------------------

TEST_CASE("Octaves: subdivision hits alternating B and B + 12 in 4/4, 6/8 and 7/8") {
    SUBCASE("4/4 [0, 3840)") {
        const Pins pins = generated(docOf({ev(1, kC, 4.0)}), BassPattern::Octaves);
        CHECK(startsOf(pins) == Ints{0, 480, 960, 1440, 1920, 2400, 2880, 3360});
        CHECK(lengthsOf(pins) == repeated(8, 432));
        CHECK(pitchesOf(pins) == Ints{36, 48, 36, 48, 36, 48, 36, 48});
        CHECK(velocitiesOf(pins) == Ints{100, 80, 90, 80, 90, 80, 90, 80});
    }
    SUBCASE("6/8 [0, 2880)") {
        const Pins pins = generated(docOf({ev(1, kC, 3.0)}, {6, 8}), BassPattern::Octaves);
        CHECK(startsOf(pins) == Ints{0, 480, 960, 1440, 1920, 2400});
        CHECK(lengthsOf(pins) == repeated(6, 432));
        CHECK(pitchesOf(pins) == Ints{36, 48, 36, 48, 36, 48});
        CHECK(velocitiesOf(pins) == Ints{100, 80, 80, 90, 80, 80});
    }
    SUBCASE("7/8 [0, 3360)") {
        const Pins pins = generated(docOf({ev(1, kC, 3.5)}, {7, 8}), BassPattern::Octaves);
        Ints starts;
        Ints pitches;
        Ints velocities;
        for (int i = 0; i < 14; ++i) {
            starts.push_back(240 * i);
            pitches.push_back(i % 2 == 0 ? 36 : 48);
            velocities.push_back(i == 0 ? 100 : (i % 2 == 0 ? 90 : 80));
        }
        CHECK(startsOf(pins) == starts);
        CHECK(lengthsOf(pins) == repeated(14, 216));
        CHECK(pitchesOf(pins) == pitches);
        CHECK(velocitiesOf(pins) == velocities);
    }
    SUBCASE("off-grid [720, 1920)") {
        const Document doc = docOf({ev(1, kG, 0.75), ev(2, kC, 1.25)});
        CHECK(generated(doc, BassPattern::Octaves, {2}) == Pins{{720, 216, 36, 100}, {960, 432, 48, 90}, {1440, 432, 36, 80}});
    }
}

// --- Follow feel ------------------------------------------------------------------------

TEST_CASE("Follow feel: the arpeggio's bass-class hits at B, raw starts, ends and velocities") {
    SUBCASE("C triad 4/4 [0, 1920), half rate, Up") {
        const Document doc = docOf({ev(1, kC, 2.0)}, {4, 4}, arp(ArpPattern::Up, ArpRate::Half));
        CHECK(generated(doc, BassPattern::FollowFeel) == Pins{{0, 216, 36, 100}, {720, 216, 36, 80}, {1440, 216, 36, 80}});
    }
    SUBCASE("Down") {
        const Document doc = docOf({ev(1, kC, 2.0)}, {4, 4}, arp(ArpPattern::Down, ArpRate::Half));
        CHECK(generated(doc, BassPattern::FollowFeel) == Pins{{480, 216, 36, 80}, {1200, 216, 36, 80}});
    }
    SUBCASE("Down [0, 480): no bass-class hit, no note") {
        const Document doc = docOf({ev(1, kC, 0.5)}, {4, 4}, arp(ArpPattern::Down, ArpRate::Half));
        CHECK(generated(doc, BassPattern::FollowFeel).empty());
    }
    SUBCASE("Root First on C/E [64, 67, 72]: the list's order counts, B is E") {
        const Document doc = docOf({ev(1, kC, 2.0, 100, 1)}, {4, 4}, arp(ArpPattern::RootFirst, ArpRate::Half));
        REQUIRE(voicings(doc).front() == Ints{64, 67, 72});
        CHECK(generated(doc, BassPattern::FollowFeel) == Pins{{240, 216, 28, 80}, {960, 216, 28, 90}, {1680, 216, 28, 80}});
    }
    SUBCASE("two-octave Down [0, 1440) keeps both bass-class hits, the upper octave's included") {
        const Document doc = docOf({ev(1, kC, 1.5)}, {4, 4}, arp(ArpPattern::Down, ArpRate::Half, ArpRange::Two));
        CHECK(generated(doc, BassPattern::FollowFeel) == Pins{{480, 216, 36, 80}, {1200, 216, 36, 80}});
    }
    SUBCASE("Random follows the chord's id: id 1 plays 1 0 2 0 2 0 1 2") {
        const Document doc = docOf({ev(1, kC, 4.0)}, {4, 4}, arp(ArpPattern::Random));
        CHECK(generated(doc, BassPattern::FollowFeel) == Pins{{480, 432, 36, 80}, {1440, 432, 36, 80}, {2400, 432, 36, 80}});
        // Another id, another order: id 2 plays 0 2 0 2 1 2 1 0, so the C sounds on hits 0, 2 and 7.
        const Document other = docOf({ev(2, kC, 4.0)}, {4, 4}, arp(ArpPattern::Random));
        const Pins expected{{0, 432, 36, 100}, {960, 432, 36, 90}, {3360, 432, 36, 80}};
        CHECK(generated(other, BassPattern::FollowFeel) == expected);
        int previous = -1;
        for (int k = 0; k < 8; ++k) {  // exactly the hits whose arpRandomIndex is 0
            previous = arpRandomIndex(2, k, 3, previous);
            CHECK((previous == 0) == (k == 0 || k == 2 || k == 7));
        }
    }
}

TEST_CASE("Follow feel: low-then-upper, a pulse with a short first hit, block") {
    SUBCASE("LowThenUpper C [0, 7680): only the bar starts play the low note") {
        const Document doc = docOf({ev(1, kC, 8.0)}, {4, 4}, Feel{Rhythm::LowThenUpper});
        CHECK(generated(doc, BassPattern::FollowFeel) == Pins{{0, 864, 36, 100}, {3840, 864, 36, 100}});
    }
    SUBCASE("pulse [959, 1200): the 5-tick first hit is dropped, the rest is not bridged") {
        const Document doc = docOf({evTicks(1, kG, 959), evTicks(2, kC, 241)}, {4, 4}, Feel{Rhythm::Pulse});
        REQUIRE(chordBoundaryTicks(doc) == std::vector<std::int32_t>{0, 959, 1200});
        CHECK(generated(doc, BassPattern::FollowFeel, {2}) == Pins{{960, 216, 36, 90}});
    }
    SUBCASE("Block at velocity 73: one note over the chord at its velocity") {
        const Document doc = docOf({ev(1, kC, 4.0, 73)});
        CHECK(generated(doc, BassPattern::FollowFeel) == Pins{{0, 3840, 36, 73}});
    }
}

TEST_CASE("Follow feel: strum and humanise are ignored") {
    // D16: the bass follows the rhythm's raw hits. The strum's stagger and humanise's timing and velocity variation
    // change what the chords play (the REQUIRE), never the generated line.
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
        const Pins expected = generated(plainDoc, BassPattern::FollowFeel);
        CHECK_FALSE(expected.empty());
        CHECK(generated(movedDoc, BassPattern::FollowFeel) == expected);
    }
}

TEST_CASE("Follow feel: the over-budget 33-bar Cmaj7 document falls back to Roots") {
    // test_feel.cpp's budget boundary (4/4, half rate, Chord, two octaves, one-bar sevenths: 128 events a bar, so
    // 32 bars are exactly the chord budget and 33 over it), with every bar Cmaj7 as D16 pins it.
    const Feel dense = arp(ArpPattern::Chord, ArpRate::Half, ArpRange::Two);
    std::vector<ChordEvent> bars;
    for (int i = 0; i < 33; ++i) {
        bars.push_back(ev(i + 1, chordOf(0, "maj7"), 4.0));
    }
    const Document over = docOf(bars, {4, 4}, dense);
    REQUIRE(compile(over).feelLimited);
    Pins expected;
    for (int i = 0; i < 33; ++i) {
        expected.push_back(Pin{3840 * i, 3840, 36, 100});
    }
    CHECK(generated(over, BassPattern::FollowFeel) == expected);
    // The budget is the whole document's: 32 bars are within it and follow the feel (16 hits a bar, all with C).
    bars.pop_back();
    const Document within = docOf(bars, {4, 4}, dense);
    REQUIRE_FALSE(compile(within).feelLimited);
    const Pins followed = generated(within, BassPattern::FollowFeel, {1});
    CHECK(followed.size() == 16);
    CHECK(followed.front() == Pin{0, 216, 36, 100});
}

// --- Moved notes (move a note design M15) -------------------------------------------------

namespace {

/// B13 in inversion 4 an octave up (104 105 107 111 114 with no moves), with `moves`.
ChordEvent highB13(const ToneMoves& moves, double beats) {
    ChordEvent e = ev(1, chordOf(11, "13"), beats, 100, 4);
    e.octave = 1;
    e.toneMoves = moves;
    return e;
}

const ToneMoves kFifthUp{0, 0, 1};
const ToneMoves kAllUp{1, 1, 1, 1, 1};

/// `generateLead` at take 0 as pins, for documents whose one chord starts at 0.
Pins generatedLead(const Document& doc, LeadPattern pattern) {
    Pins pins;
    for (const GeneratedNote& n : generateLead(doc, pattern, {})) {
        pins.push_back(Pin{n.offsetTick, n.lengthTicks, n.pitch, n.velocity});
    }
    return pins;
}

}  // namespace

TEST_CASE("Follow feel: the lead over a chord moved to the top of the range sounds a pitch the chord does not") {
    struct Case {
        ToneMoves moves;
        Ints notes;
        int lead;
    };
    // 126 + 12 is no pitch: the highest note that fits an octave up (111 -> 123), else the top an octave down.
    for (const Case& c : {Case{kFifthUp, {104, 105, 107, 111, 126}, 123}, Case{kAllUp, {116, 117, 119, 123, 126}, 114}}) {
        CAPTURE(c.lead);
        Document doc = docOf({highB13(c.moves, 4.0)});
        REQUIRE(voicings(doc).front() == c.notes);
        const Pins pins = generatedLead(doc, LeadPattern::FollowFeel);
        CHECK(pins == Pins{{0, 3840, c.lead, 100}});
        CHECK(std::find(c.notes.begin(), c.notes.end(), c.lead) == c.notes.end());
        Track track{1, "Lead", TrackRole::Lead};
        for (const Pin& p : pins) {
            track.notes.push_back(TrackNote{static_cast<int>(track.notes.size()) + 1, p.pitch, 1, p.start, p.length,
                                            p.velocity});
        }
        doc.tracks = {track};
        Ints ons;
        for (const NoteEvent& e : compilePlayback(doc).events) {
            if (e.on) {
                ons.push_back(e.pitch);
            }
        }
        Ints expected = c.notes;
        expected.push_back(c.lead);
        std::sort(expected.begin(), expected.end());
        CHECK(ons == expected);
    }
}

TEST_CASE("Follow feel: a hit on an arpeggio copy above 127 writes no bass and no lead note") {
    // Ten hits: 1 to 5 play 116 117 119 123 126, 6 to 10 the same an octave up, which never sounds.
    const Document doc =
        docOf({highB13(kAllUp, 5.0)}, {4, 4}, arp(ArpPattern::Up, ArpRate::Subdivision, ArpRange::Two));
    REQUIRE(voicings(doc).front() == Ints{116, 117, 119, 123, 126});
    REQUIRE(rhythmHits(doc.feel, doc.meter, 0, 4800, 5, 100, 1).size() == 10);
    CHECK(generated(doc, BassPattern::FollowFeel) == Pins{{0, 432, 32, 100}});             // hit 1, G sharp
    CHECK(generatedLead(doc, LeadPattern::FollowFeel) == Pins{{1920, 432, 114, 90}});  // hit 5, 126 - 12
}

TEST_CASE("a moved note: written lines stay, the patterns that read the sounding notes follow it when generated again") {
    DocumentStore store;
    store.appendChord(kC, 4.0, 100);
    const int bass = store.addTrack(TrackRole::Bass);
    const int lead = store.addTrack(TrackRole::Lead);
    const int held = store.addTrack(TrackRole::Lead);
    const auto pitches = [&store](int trackId) {
        Ints out;
        for (const TrackNote& n : store.doc().tracks.at(static_cast<std::size_t>(store.findTrackIndex(trackId))).notes) {
            out.push_back(n.pitch);
        }
        return out;
    };
    const auto generateAll = [&] {
        store.generateBass(bass, BassPattern::Roots, {});
        store.generateLead(lead, LeadPattern::FollowFeel, {});
        store.generateLead(held, LeadPattern::HeldTone, {});
    };
    generateAll();
    CHECK(pitches(bass) == Ints{36});
    CHECK(pitches(lead) == Ints{79});
    const Ints heldBefore = pitches(held);
    REQUIRE(heldBefore.size() == 1);
    const std::vector<Track> written = store.doc().tracks;

    store.moveChordNote(1, 0, 1);
    CHECK(voicings(store.doc()).front() == Ints{64, 67, 72});
    CHECK(store.doc().tracks == written);

    generateAll();
    CHECK(pitches(bass) == Ints{28});
    CHECK(pitches(lead) == Ints{84});
    CHECK(pitches(held) == heldBefore);
}

// --- The progression octave (progression octave design O9) ----------------------------------

namespace {

/// C in its first inversion, Am, Dm7 and two bars of G7: a store whose chords the patterns have something to read in.
DocumentStore octaveProgression() {
    DocumentStore store;
    store.appendChord(kC, 4.0, 100);
    store.appendChord(chordOf(9, "min"), 4.0, 100);
    store.appendChord(chordOf(2, "m7"), 4.0, 90);
    store.appendChord(chordOf(7, "7"), 8.0, 100);
    store.setInversion(1, 1);
    return store;
}

/// `store` two "Down an octave" steps lower, every chord sounding 24 semitones down.
DocumentStore twoOctavesDown(const DocumentStore& store) {
    DocumentStore lower = store;
    REQUIRE(lower.shiftProgressionOctave(-1));
    REQUIRE(lower.shiftProgressionOctave(-1));
    std::vector<std::vector<int>> expected = voicings(store.doc());
    REQUIRE_FALSE(expected.empty());
    for (std::vector<int>& chord : expected) {
        for (int& pitch : chord) {
            pitch -= 24;
        }
    }
    REQUIRE(voicings(lower.doc()) == expected);
    return lower;
}

/// The notes a new bass track holds after `pattern` is generated into it.
std::vector<TrackNote> bassTrackNotes(DocumentStore store, BassPattern pattern) {
    const int id = store.addTrack(TrackRole::Bass);
    REQUIRE(store.generateBass(id, pattern, {}));
    return store.doc().tracks.at(static_cast<std::size_t>(store.findTrackIndex(id))).notes;
}

}  // namespace

TEST_CASE("generateBass: every pattern but Follow feel writes the same notes whatever the progression octave") {
    const DocumentStore store = octaveProgression();
    const DocumentStore lower = twoOctavesDown(store);
    for (int i = 0; i < kBassPatternCount; ++i) {
        const auto pattern = static_cast<BassPattern>(i);
        if (pattern == BassPattern::FollowFeel) {
            continue;
        }
        CAPTURE(bassPatternName(pattern));
        const std::vector<TrackNote> expected = bassTrackNotes(store, pattern);
        CHECK_FALSE(expected.empty());
        CHECK(bassTrackNotes(lower, pattern) == expected);
    }
}

TEST_CASE("Follow feel bass: the same notes whatever the progression octave, unless an arpeggio copy crosses 127") {
    for (const Feel& feel : {Feel{}, arp(ArpPattern::Up)}) {
        CAPTURE(static_cast<int>(feel.rhythm));
        DocumentStore store = octaveProgression();
        store.setFeel(feel);
        const std::vector<TrackNote> expected = bassTrackNotes(store, BassPattern::FollowFeel);
        CHECK_FALSE(expected.empty());
        CHECK(bassTrackNotes(twoOctavesDown(store), BassPattern::FollowFeel) == expected);
    }

    // Two steps down the upper copies of hits 6 to 10 come back under 127, and hit 6 is a bass hit again.
    const Document top =
        docOf({highB13(kAllUp, 5.0)}, {4, 4}, arp(ArpPattern::Up, ArpRate::Subdivision, ArpRange::Two));
    DocumentStore store;
    store.replace(top, 2);
    const DocumentStore lower = twoOctavesDown(store);
    REQUIRE(voicings(lower.doc()).front() == Ints{92, 93, 95, 99, 102});
    CHECK(generated(top, BassPattern::FollowFeel) == Pins{{0, 432, 32, 100}});
    CHECK(generated(lower.doc(), BassPattern::FollowFeel) == Pins{{0, 432, 32, 100}, {2400, 432, 32, 80}});
    CHECK(generatedLead(top, LeadPattern::FollowFeel) == Pins{{1920, 432, 114, 90}});
    CHECK(generatedLead(lower.doc(), LeadPattern::FollowFeel) == Pins{{1920, 432, 114, 90}, {4320, 432, 114, 80}});
}

TEST_CASE("Follow feel: at the edge of the event budget the progression octave decides between the feel and the fallback") {
    // test_feel.cpp's edge: 52 four-beat B13 chords, the Chord arpeggio over two octaves. The feel needs 4160 events
    // where every upper step keeps its thirteenth, 3744 where two octaves up it passes 127.
    std::vector<ChordEvent> events;
    for (int i = 0; i < 52; ++i) {
        events.push_back(ev(i + 1, chordOf(11, "13"), 4.0));
    }
    Document doc = docOf(events, {4, 4}, arp(ArpPattern::Chord, ArpRate::Subdivision, ArpRange::Two));
    const auto leadOf = [](const Document& d, LeadPattern pattern) {
        std::vector<std::array<int, 4>> notes;
        for (const GeneratedNote& n : generateLead(d, pattern, {1})) {
            CHECK(n.anchorEventId == 1);
            notes.push_back({n.offsetTick, n.lengthTicks, n.pitch, n.velocity});
        }
        return notes;
    };
    using Tuples = std::vector<std::array<int, 4>>;

    REQUIRE(compile(doc).feelLimited);
    CHECK(generated(doc, BassPattern::FollowFeel, {1}) == Pins{{0, 3840, 35, 100}});
    CHECK(generated(doc, BassPattern::Roots, {1}) == Pins{{0, 3840, 35, 100}});
    CHECK(leadOf(doc, LeadPattern::FollowFeel) == Tuples{{0, 3840, 71, 100}});
    CHECK(leadOf(doc, LeadPattern::HeldTone) == Tuples{{0, 3840, 71, 100}});

    doc.progressionOctave = 2;
    REQUIRE_FALSE(compile(doc).feelLimited);
    const Ints velocities{100, 80, 90, 80, 90, 80, 90, 80};
    Pins bass;
    for (int k = 0; k < 8; ++k) {
        bass.push_back(Pin{480 * k, 432, 35, velocities[static_cast<std::size_t>(k)]});
    }
    CHECK(generated(doc, BassPattern::FollowFeel, {1}) == bass);
    CHECK(leadOf(doc, LeadPattern::FollowFeel) ==
          Tuples{{0, 432, 117, 100}, {960, 432, 117, 90}, {1920, 432, 117, 90}, {2880, 432, 117, 90}});
}

// --- Walking ----------------------------------------------------------------------------

TEST_CASE("Walking: C then G in four meters, full-gap lengths, a chromatic approach to G's bass") {
    SUBCASE("4/4") {
        const Pins pins = generated(docOf({ev(1, kC, 4.0), ev(2, kG, 4.0)}), BassPattern::Walking, {1});
        CHECK(pins == Pins{{0, 960, 36, 100}, {960, 960, 40, 90}, {1920, 960, 43, 90}, {2880, 960, 30, 90}});
    }
    SUBCASE("3/4") {
        const Pins pins = generated(docOf({ev(1, kC, 3.0), ev(2, kG, 3.0)}, {3, 4}), BassPattern::Walking, {1});
        CHECK(pitchesOf(pins) == Ints{36, 40, 30});
        CHECK(lengthsOf(pins) == repeated(3, 960));
    }
    SUBCASE("6/8") {
        const Pins pins = generated(docOf({ev(1, kC, 3.0), ev(2, kG, 3.0)}, {6, 8}), BassPattern::Walking, {1});
        CHECK(pins == Pins{{0, 1440, 36, 100}, {1440, 1440, 30, 90}});
    }
    SUBCASE("7/8: up to 52, reversing there") {
        const Pins pins = generated(docOf({ev(1, kC, 3.5), ev(2, kG, 3.5)}, {7, 8}), BassPattern::Walking, {1});
        CHECK(pitchesOf(pins) == Ints{36, 40, 43, 48, 52, 48, 30});
        CHECK(startsOf(pins) == Ints{0, 480, 960, 1440, 1920, 2400, 2880});
        CHECK(lengthsOf(pins) == repeated(7, 480));
    }
}

TEST_CASE("Walking: one hit, an inversion, a repeated pitch, an approach to 28") {
    SUBCASE("one-hit C [0, 240)") {
        CHECK(generated(docOf({ev(1, kC, 0.25), ev(2, kG, 4.0)}), BassPattern::Walking, {1}) == Pins{{0, 240, 36, 100}});
    }
    SUBCASE("C/E then G: from E") {
        const Pins pins = generated(docOf({ev(1, kC, 4.0, 100, 1), ev(2, kG, 4.0)}), BassPattern::Walking, {1});
        CHECK(pitchesOf(pins) == Ints{28, 31, 36, 30});
    }
    SUBCASE("two-hit C then C#: the approach repeats C, two attacks") {
        const Pins pins = generated(docOf({ev(1, kC, 2.0), ev(2, chordOf(1, "maj"), 4.0)}), BassPattern::Walking, {1});
        CHECK(pins == Pins{{0, 960, 36, 100}, {960, 960, 36, 90}});
    }
    SUBCASE("next bass E (28): the approach is 29, from above") {
        const Pins pins = generated(docOf({ev(1, kC, 4.0), ev(2, chordOf(4, "maj"), 4.0)}), BassPattern::Walking, {1});
        CHECK(pitchesOf(pins) == Ints{36, 40, 43, 29});
    }
}

TEST_CASE("Walking: after the last chord the Loop decides; the next chord counts outside the scope") {
    SUBCASE("final C, Loop off: the walk continues") {
        CHECK(pitchesOf(generated(docOf({ev(1, kC, 4.0)}, {4, 4}, {}, false), BassPattern::Walking)) ==
              Ints{36, 40, 43, 48});
    }
    SUBCASE("final C, Loop on: an approach to the first chord, C") {
        CHECK(pitchesOf(generated(docOf({ev(1, kC, 4.0)}, {4, 4}, {}, true), BassPattern::Walking)) ==
              Ints{36, 40, 43, 35});
        // G then C with Loop on: C approaches G again.
        const Pins both = generated(docOf({ev(1, kG, 4.0), ev(2, kC, 4.0)}, {4, 4}, {}, true), BassPattern::Walking);
        CHECK(pitchesOf(both) == Ints{31, 35, 38, 35, 36, 40, 43, 30});
    }
    SUBCASE("generating only C in C then G still approaches G") {
        const Document doc = docOf({ev(1, kC, 4.0), ev(2, kG, 4.0)});
        CHECK(pitchesOf(generated(doc, BassPattern::Walking, {1})) == Ints{36, 40, 43, 30});
        // And all of it: G is last, Loop off, so it walks on from its own bass.
        CHECK(pitchesOf(generated(doc, BassPattern::Walking)) == Ints{36, 40, 43, 30, 31, 35, 38, 43});
    }
}

TEST_CASE("Walking: a longer C reverses at 52 and again at its lowest chord tone") {
    const Pins pins = generated(docOf({ev(1, kC, 16.0)}), BassPattern::Walking);
    CHECK(pitchesOf(pins) == Ints{36, 40, 43, 48, 52, 48, 43, 40, 36, 31, 28, 31, 36, 40, 43, 48});
    CHECK(lengthsOf(pins) == repeated(16, 960));
    CHECK(velocitiesOf(pins) == Ints{100, 90, 90, 90, 100, 90, 90, 90, 100, 90, 90, 90, 100, 90, 90, 90});
}

TEST_CASE("Walking: sevenths adds the colour note to the tones the line steps through") {
    // Eight beats of C alone, Loop off: eight pulse hits, no next chord, so no approach.
    const Document eight = docOf({ev(1, kC, 8.0)});
    // Off (the regression guard): C E G from 36, the nearest chord tone above each time: 40, 43, 48, 52 (the ceiling),
    // then down: 48, 43, 40.
    const Pins off = generated(eight, BassPattern::Walking, {}, GenerateOptions{0, false});
    CHECK(pitchesOf(off) == Ints{36, 40, 43, 48, 52, 48, 43, 40});
    CHECK(pitchesOf(generated(eight, BassPattern::Walking)) == pitchesOf(off));
    // On: C's colour in C major is B (11), so the tones are C E G B: up 40, 43, 47, 48, 52; nothing above 52 in
    // 28..52 is a tone, so down: 51, 50, 49 are not, 48 is; then 47.
    const Pins on = generated(eight, BassPattern::Walking, {}, GenerateOptions{0, true});
    CHECK(pitchesOf(on) == Ints{36, 40, 43, 47, 48, 52, 48, 47});
    // The ceiling, the full-gap lengths and the accents do not change.
    CHECK(startsOf(on) == startsOf(off));
    CHECK(lengthsOf(on) == repeated(8, 960));
    CHECK(velocitiesOf(on) == velocitiesOf(off));
    // A chord with its own colour is the same either way: Cmaj7 already steps through its B.
    const Document maj7 = docOf({ev(1, chordOf(0, "maj7"), 8.0)});
    CHECK(generated(maj7, BassPattern::Walking, {}, GenerateOptions{0, true}) ==
          generated(maj7, BassPattern::Walking, {}, GenerateOptions{0, false}));
    // The approach to the next chord stays: C then G, the switch on, C's four hits 36 40 43 and G's bass 31 - 1 = 30.
    CHECK(pitchesOf(generated(docOf({ev(1, kC, 4.0), ev(2, kG, 4.0)}), BassPattern::Walking, {1},
                              GenerateOptions{0, true})) == Ints{36, 40, 43, 30});
}

// --- Arpeggio ---------------------------------------------------------------------------

namespace {

/// One 4-beat 4/4 chord, key C major, as `pattern` writes it with `sevenths`.
Pins oneChord(Chord chord, BassPattern pattern, bool sevenths = false, int inversion = 0) {
    return generated(docOf({ev(1, chord, 4.0, 100, inversion)}), pattern, {}, GenerateOptions{0, sevenths});
}

/// `cycle` played over `count` hits from its start.
Ints cycled(const Ints& cycle, int count) {
    Ints out;
    for (int k = 0; k < count; ++k) {
        out.push_back(cycle[static_cast<std::size_t>(k) % cycle.size()]);
    }
    return out;
}

/// A chord spanning [3839, 5760): its candidate at 3840 (the bar start) is one tick after its start and is pruned.
Document prunedBarStart() {
    Document doc = docOf({evTicks(1, kG, 3839), evTicks(2, kC, 1921)});
    REQUIRE(chordBoundaryTicks(doc) == std::vector<std::int32_t>{0, 3839, 5760});
    return doc;
}

}  // namespace

TEST_CASE("Arpeggio: the cycle of a 4-beat 4/4 chord on Octaves' hits") {
    // B = 36 for root C; a tone of class pc sits at above(B, pc) = B + mod12(pc - B). The cycle is sorted and, below
    // four pitches, gains B + 12. Hits are Octaves' (subdivision 480, 3840 / 480 = 8, gated 480 * 9 / 10 = 432).
    const auto check = [](Chord chord, bool sevenths, int inversion, const Ints& cycle) {
        const Pins pins = oneChord(chord, BassPattern::Arpeggio, sevenths, inversion);
        CHECK(startsOf(pins) == Ints{0, 480, 960, 1440, 1920, 2400, 2880, 3360});
        CHECK(lengthsOf(pins) == repeated(8, 432));
        // Velocities: the chord's first hit (start 0) is 100; a start on a pulse (tick % 960 == 0: 960, 1920, 2880) is
        // 90; any other subdivision start (480, 1440, 2400, 3360) is 80.
        CHECK(velocitiesOf(pins) == Ints{100, 80, 90, 80, 90, 80, 90, 80});
        CHECK(pitchesOf(pins) == cycled(cycle, 8));
    };
    // C: E at 36 + 4 = 40, G at 36 + 7 = 43; three tones, so 36 + 12 = 48 is appended.
    SUBCASE("C") { check(kC, false, 0, {36, 40, 43, 48}); }
    // The colour of C in C major is B (11): 36 + mod12(11 - 36) = 36 + 11 = 47; four tones, no octave.
    SUBCASE("C, sevenths on") { check(kC, true, 0, {36, 40, 43, 47}); }
    // Own colours, switch off: maj7's B = 36 + 11 = 47; 7's Bb = 36 + 10 = 46; 6's A = 36 + 9 = 45.
    SUBCASE("Cmaj7") { check(chordOf(0, "maj7"), false, 0, {36, 40, 43, 47}); }
    SUBCASE("C7") { check(chordOf(0, "7"), false, 0, {36, 40, 43, 46}); }
    SUBCASE("C6: the sixth is the colour") { check(chordOf(0, "6"), false, 0, {36, 40, 43, 45}); }
    // The sus note in the third's place: F = 36 + 5 = 41, D = 36 + 2 = 38; then G 43 and the octave 48.
    SUBCASE("Csus4") { check(chordOf(0, "sus4"), false, 0, {36, 41, 43, 48}); }
    SUBCASE("Csus2") { check(chordOf(0, "sus2"), false, 0, {36, 38, 43, 48}); }
    // C5: the third stand-in is the root, which collapses into B; 36 43, then 48: a cycle of three.
    SUBCASE("C5: a cycle of three") { check(chordOf(0, "5"), false, 0, {36, 43, 48}); }
    // Cdim: Eb 36 + 3 = 39, Gb 36 + 6 = 42, then 48. Caug: E 40, G# 36 + 8 = 44, then 48.
    SUBCASE("Cdim") { check(chordOf(0, "dim"), false, 0, {36, 39, 42, 48}); }
    SUBCASE("Caug") { check(chordOf(0, "aug"), false, 0, {36, 40, 44, 48}); }
    // C/E: B = 28 (E); G at 28 + mod12(7 - 28) = 28 + 3 = 31, C at 28 + mod12(0 - 28) = 28 + 8 = 36, then 28 + 12 = 40.
    SUBCASE("C/E") { check(kC, false, 1, {28, 31, 36, 40}); }
    // C/G: B = 31 (G); C at 31 + mod12(0 - 31) = 31 + 5 = 36, E at 31 + mod12(4 - 31) = 31 + 9 = 40, then 43.
    SUBCASE("C/G") { check(kC, false, 2, {31, 36, 40, 43}); }
    // G: B = 31; B at 31 + 4 = 35, D at 31 + 7 = 38, its colour F (5) at 31 + mod12(5 - 31) = 31 + 10 = 41.
    SUBCASE("G, sevenths on") { check(kG, true, 0, {31, 35, 38, 41}); }
}

TEST_CASE("Arpeggio: sevenths changes nothing over a chord with its own colour") {
    // Cmaj7's colour is its own B either way: 36 40 43 47 twice.
    CHECK(oneChord(chordOf(0, "maj7"), BassPattern::Arpeggio, true) ==
          oneChord(chordOf(0, "maj7"), BassPattern::Arpeggio, false));
    CHECK(oneChord(chordOf(0, "6"), BassPattern::Arpeggio, true) == oneChord(chordOf(0, "6"), BassPattern::Arpeggio, false));
}

TEST_CASE("Arpeggio: 6/8, 3/4 and 7/8 restart the cycle at every bar") {
    SUBCASE("6/8, three beats: one bar") {
        // Subdivision 480: 2880 / 480 = 6 hits, 432 long; pulses at 0 and 1440, so 100 80 80 90 80 80.
        const Pins pins = generated(docOf({ev(1, kC, 3.0)}, {6, 8}), BassPattern::Arpeggio);
        CHECK(startsOf(pins) == Ints{0, 480, 960, 1440, 1920, 2400});
        CHECK(lengthsOf(pins) == repeated(6, 432));
        CHECK(pitchesOf(pins) == Ints{36, 40, 43, 48, 36, 40});
        CHECK(velocitiesOf(pins) == Ints{100, 80, 80, 90, 80, 80});
    }
    SUBCASE("3/4, six beats: two bars") {
        // Bar 2880, subdivision 480: six hits a bar. Without the restart the seventh hit (2880) would be index 6, 43.
        const Pins pins = generated(docOf({ev(1, kC, 6.0)}, {3, 4}), BassPattern::Arpeggio);
        REQUIRE(pins.size() == 12);
        CHECK(pins[6].start == 2880);
        CHECK(pitchesOf(pins) == Ints{36, 40, 43, 48, 36, 40, 36, 40, 43, 48, 36, 40});
    }
    SUBCASE("7/8, 3.5 beats: one bar of fourteen") {
        // Subdivision 240: 3360 / 240 = 14 hits, 216 long; pulses every 480 (90), the others 80.
        const Pins pins = generated(docOf({ev(1, kC, 3.5)}, {7, 8}), BassPattern::Arpeggio);
        Ints starts;
        Ints velocities;
        for (int i = 0; i < 14; ++i) {
            starts.push_back(240 * i);
            velocities.push_back(i == 0 ? 100 : (i % 2 == 0 ? 90 : 80));
        }
        CHECK(startsOf(pins) == starts);
        CHECK(lengthsOf(pins) == repeated(14, 216));
        CHECK(velocitiesOf(pins) == velocities);
        CHECK(pitchesOf(pins) == cycled({36, 40, 43, 48}, 14));
    }
}

TEST_CASE("Arpeggio: off the grid, and a pruned bar start still restarts the cycle") {
    SUBCASE("off-grid [720, 1920): Octaves' hits") {
        const Document doc = docOf({ev(1, kG, 0.75), ev(2, kC, 1.25)});
        CHECK(generated(doc, BassPattern::Arpeggio, {2}) ==
              Pins{{720, 216, 36, 100}, {960, 432, 40, 90}, {1440, 432, 43, 80}});
    }
    SUBCASE("[3839, 5760): the bar-start candidate is pruned") {
        // Candidates 3839, 3840, 4320, 4800, 5280; 3839 would last 1 * 9 / 10 = 0, so the hit after it (3840) goes and
        // 3839 lasts 481 * 9 / 10 = 432. Kept 3839 (bar 0), 4320 (bar 4320 / 3840 = 1: restart), 4800, 5280.
        // Velocities: chord start 100; 4320 % 960 = 480: 80; 4800 % 960 = 0: 90; 5280: 80.
        CHECK(generated(prunedBarStart(), BassPattern::Arpeggio, {2}) ==
              Pins{{3839, 432, 36, 100}, {4320, 432, 36, 80}, {4800, 432, 40, 90}, {5280, 432, 43, 80}});
    }
}

// --- Root–fifth–seventh -----------------------------------------------------------------

TEST_CASE("Root-fifth-seventh: B, the fifth, the colour note and B + 12 on the pulses of a 4-beat 4/4 chord") {
    // The four entries: B; above(B, root + fifth), or B without a fifth; above(B, colour); B + 12. Pulse hits.
    const auto check = [](Chord chord, int inversion, const Ints& expected, Key key = Key{Tonic{'C', 0}, Mode::Ionian}) {
        for (bool sevenths : {false, true}) {  // the colour note is always played: the switch changes nothing
            CAPTURE(sevenths);
            Document doc = docOf({ev(1, chord, 4.0, 100, inversion)});
            doc.projectKey = key;
            const Pins pins = generated(doc, BassPattern::RootFifthSeventh, {}, GenerateOptions{0, sevenths});
            CHECK(startsOf(pins) == Ints{0, 960, 1920, 2880});
            CHECK(lengthsOf(pins) == repeated(4, 864));
            // Velocities: the chord's first hit (start 0) is 100; every other start is on a pulse (tick % 960 == 0:
            // 960, 1920, 2880), so 90.
            CHECK(velocitiesOf(pins) == Ints{100, 90, 90, 90});
            CHECK(pitchesOf(pins) == expected);
        }
    };
    // C: G at 36 + 7 = 43, colour B at 36 + 11 = 47, 48.
    SUBCASE("C") { check(kC, 0, {36, 43, 47, 48}); }
    // G: B = 31, D at 31 + 7 = 38, colour F at 31 + mod12(5 - 31) = 31 + 10 = 41, 43.
    SUBCASE("G") { check(kG, 0, {31, 38, 41, 43}); }
    // Own colours: 7's Bb 36 + 10 = 46; 6's A 36 + 9 = 45; dim7's Gb 36 + 6 = 42 and its Bbb 36 + 9 = 45.
    SUBCASE("C7") { check(chordOf(0, "7"), 0, {36, 43, 46, 48}); }
    SUBCASE("C6") { check(chordOf(0, "6"), 0, {36, 43, 45, 48}); }
    SUBCASE("Cdim7") { check(chordOf(0, "dim7"), 0, {36, 42, 45, 48}); }
    // C in F major: the key's Bb (10), 36 + 10 = 46.
    SUBCASE("C in F major") { check(kC, 0, {36, 43, 46, 48}, Key{Tonic{'F', 0}, Mode::Ionian}); }
    // C/E: B = 28; G at 28 + mod12(7 - 28) = 31; B natural at 28 + mod12(11 - 28) = 28 + 7 = 35; 40.
    SUBCASE("C/E") { check(kC, 1, {28, 31, 35, 40}); }
    // C/G: B = 31; the fifth is the bass, 31 + 0 = 31; B at 31 + mod12(11 - 31) = 31 + 4 = 35; 43.
    SUBCASE("C/G: the fifth is the bass") { check(kC, 2, {31, 31, 35, 43}); }
    // Cmaj7/B: B = 35; G at 35 + mod12(7 - 35) = 35 + 8 = 43; the colour B is the bass, 35; 47.
    SUBCASE("Cmaj7/B: the colour is the bass") { check(chordOf(0, "maj7"), 3, {35, 43, 35, 47}); }
    // No fifth repeats B (36); its own seventh Bb at 36 + 10 = 46; 48.
    SUBCASE("a type without a fifth") { check(Chord{0, &kNoFifth}, 0, {36, 36, 46, 48}); }
}

TEST_CASE("Root-fifth-seventh: 6/8, 3/4 and 7/8 restart at every bar") {
    for (bool sevenths : {false, true}) {
        CAPTURE(sevenths);
        const GenerateOptions options{0, sevenths};
        // 6/8, three beats: pulses 0 and 1440, each 1440 * 9 / 10 = 1296 (the known limit: two pulses).
        CHECK(generated(docOf({ev(1, kC, 3.0)}, {6, 8}), BassPattern::RootFifthSeventh, {}, options) ==
              Pins{{0, 1296, 36, 100}, {1440, 1296, 43, 90}});
        // 3/4, six beats: pulse 960, bar 2880, three pulses a bar; the cycle restarts at 2880.
        const Pins threeFour = generated(docOf({ev(1, kC, 6.0)}, {3, 4}), BassPattern::RootFifthSeventh, {}, options);
        CHECK(startsOf(threeFour) == Ints{0, 960, 1920, 2880, 3840, 4800});
        CHECK(pitchesOf(threeFour) == Ints{36, 43, 47, 36, 43, 47});
        // 7/8, 3.5 beats: pulse 480, seven pulses in one bar, 432 long; 100 then 90.
        const Pins sevenEight = generated(docOf({ev(1, kC, 3.5)}, {7, 8}), BassPattern::RootFifthSeventh, {}, options);
        CHECK(startsOf(sevenEight) == Ints{0, 480, 960, 1440, 1920, 2400, 2880});
        CHECK(lengthsOf(sevenEight) == repeated(7, 432));
        CHECK(velocitiesOf(sevenEight) == Ints{100, 90, 90, 90, 90, 90, 90});
        CHECK(pitchesOf(sevenEight) == Ints{36, 43, 47, 48, 36, 43, 47});
        // [3839, 5760): candidates 3839, 3840, 4800; 3840 is pruned, 3839 lasts 961 * 9 / 10 = 864. 4800 is the next
        // kept hit and lies in bar 4800 / 3840 = 1: a restart, so B again. 4800 % 960 = 0: 90.
        CHECK(generated(prunedBarStart(), BassPattern::RootFifthSeventh, {2}, options) ==
              Pins{{3839, 864, 36, 100}, {4800, 864, 36, 90}});
    }
}

// --- Riff -------------------------------------------------------------------------------

namespace {

/// Riff's take `take` over `doc` (key C major), with `sevenths`.
Pins riff(const Document& doc, int take, bool sevenths = false) {
    return generated(doc, BassPattern::Riff, {}, GenerateOptions{take, sevenths});
}

/// Take `take` of `pattern` over `scope`, Add sevenths off.
Pins takeOf(const Document& doc, BassPattern pattern, int take, const std::vector<int>& scope = {}) {
    return generated(doc, pattern, scope, GenerateOptions{take, false});
}

/// One bar of C alone in `meter`, its span [0, barTicks(meter)).
Document oneBarOfC(Meter meter) {
    return docOf({evTicks(1, kC, barTicks(meter))}, meter);
}

}  // namespace

TEST_CASE("Riff: the tables keep the promises the takes rely on") {
    // Generators design G5 and Task 4: whatever values the tables hold, every take must start each bar on B, have at
    // least three hits a bar, and the 64 takes over three riff tones must differ.
    // The plan's Task 4 values, row by row: the take numbering (rhythm v % 8, shape v / 8) is published, so a swapped
    // pair of rows must fail here even where the promises below still hold.
    const std::vector<int> planRhythms[8] = {{0, 2, 4, 6}, {0, 3, 6},    {0, 3, 4, 6}, {0, 2, 3, 6},
                                             {0, 4, 6},    {0, 3, 4, 7}, {0, 1, 4, 5}, {0, 2, 3, 4, 6, 7}};
    const std::array<int, 4> planShapes[8] = {{0, 0, 2, 0}, {0, 1, 0, 1}, {0, 2, 1, 0}, {0, 0, 0, 0},
                                              {0, 1, 2, 1}, {0, 2, 0, 3}, {0, 0, 1, 0}, {0, 2, 2, 3}};
    std::vector<std::vector<int>> rhythms;
    for (int r = 0; r < 8; ++r) {
        CAPTURE(r);
        const std::vector<int>& rhythm = riffRhythm(r);
        CHECK(rhythm == planRhythms[r]);
        REQUIRE(rhythm.size() >= 3);
        CHECK(rhythm.front() == 0);
        CHECK(rhythm.back() <= 7);
        CHECK(std::adjacent_find(rhythm.begin(), rhythm.end(), [](int a, int b) { return a >= b; }) == rhythm.end());
        CHECK(std::find(rhythms.begin(), rhythms.end(), rhythm) == rhythms.end());
        rhythms.push_back(rhythm);
    }
    // Three riff tones fold offset 3 onto 1, and the shortest rhythm has three hits: the first three entries of the
    // shapes must stay pairwise distinct after that fold.
    std::vector<std::array<int, 3>> heads;
    for (int s = 0; s < 8; ++s) {
        CAPTURE(s);
        const std::array<int, 4>& shape = riffShape(s);
        CHECK(shape == planShapes[s]);
        CHECK(shape[0] == 0);
        for (int offset : shape) {
            CHECK(offset >= 0);
            CHECK(offset <= 3);
        }
        const auto fold = [](int offset) { return offset == 3 ? 1 : offset; };
        const std::array<int, 3> head{fold(shape[0]), fold(shape[1]), fold(shape[2])};
        CHECK(std::find(heads.begin(), heads.end(), head) == heads.end());
        heads.push_back(head);
    }
    CHECK(kRiffVariationCount == 64);
}

TEST_CASE("Riff: takes 0, 1, 8 and 40 over a 4-beat 4/4 C") {
    // C's riff tones (B = 36): B 36; the fifth G at above(36, 7) = 36 + 7 = 43; B + 12 = 48; with the switch the colour
    // B at above(36, 11) = 36 + 11 = 47, fourth. Take v: rhythm v % 8, shape v / 8. A hit with bar-restart index k plays
    // the tone at motifReflectIndex(n, 0, shape[k % 4]); three tones fold the offsets 0, 1, 2, 3 to 0, 1, 2, 1.
    const Document c = docOf({ev(1, kC, 4.0)});
    // Take 0: rhythm {0, 2, 4, 6}, slot j at 480j: 0, 960, 1920, 2880; every gap 960 (the last to 3840), gated
    // 960 * 9 / 10 = 864; the chord start 100, the pulses 90. Shape {0, 0, 2, 0}: 36 36 48 36.
    CHECK(riff(c, 0) == Pins{{0, 864, 36, 100}, {960, 864, 36, 90}, {1920, 864, 48, 90}, {2880, 864, 36, 90}});
    // Take 1: rhythm {0, 3, 6}: 0, 1440, 2880; gaps 1440, 1440, 960 give 1296, 1296, 864 (no gap cap: Motif's one-pulse
    // cap would give 864 each); 1440 % 960 = 480 is no pulse, 80; 2880 % 960 = 0, 90. Shape 0 over three hits: 36 36 48.
    CHECK(riff(c, 1) == Pins{{0, 1296, 36, 100}, {1440, 1296, 36, 80}, {2880, 864, 48, 90}});
    // Take 8: rhythm 0, shape 1 = {0, 1, 0, 1}: 36 43 36 43, Root-fifth's notes over the same pulses.
    CHECK(pitchesOf(riff(c, 8)) == Ints{36, 43, 36, 43});
    CHECK(riff(c, 8) == generated(c, BassPattern::RootFifth));
    // Take 40: 40 % 8 = 0, 40 / 8 = 5, shape {0, 2, 0, 3}. Off, three tones: 3 folds to 1 (period 4, 4 - 3 = 1),
    // 36 48 36 43. On, four tones: 36 48 36 47.
    CHECK(pitchesOf(riff(c, 40)) == Ints{36, 48, 36, 43});
    CHECK(pitchesOf(riff(c, 40, true)) == Ints{36, 48, 36, 47});
    // Shape 0 never asks for the fourth tone: take 0 is the same with the switch on (clarification 1, three tones).
    CHECK(riff(c, 0, true) == riff(c, 0));
}

TEST_CASE("Riff: an own colour, the fifth in the bass, the colour in the bass") {
    // G7: B = 31; the fifth D at above(31, 2) = 31 + mod12(2 - 31) = 31 + 7 = 38; 31 + 12 = 43; its own seventh F at
    // above(31, 5) = 31 + 10 = 41, used with the switch off. Take 40, shape {0, 2, 0, 3}: 31 43 31 41.
    CHECK(pitchesOf(riff(docOf({ev(1, chordOf(7, "7"), 4.0)}), 40)) == Ints{31, 43, 31, 41});
    // C/G: B = 31; the fifth G at above(31, 7) = 31 is the bass, a duplicate, dropped; 31 + 12 = 43. Two tones fold the
    // offsets 0, 1, 2, 3 to 0, 1, 0, 1 (period 2). Take 8, shape {0, 1, 0, 1}: 31 43 31 43; take 0, {0, 0, 2, 0}: all 31.
    const Document cOverG = docOf({ev(1, kC, 4.0, 100, 2)});
    CHECK(pitchesOf(riff(cOverG, 8)) == Ints{31, 43, 31, 43});
    CHECK(pitchesOf(riff(cOverG, 0)) == Ints{31, 31, 31, 31});
    // On: the colour B at above(31, 11) = 31 + 4 = 35 becomes the third tone (31, 43, 35), and take 0's 2 reaches it.
    CHECK(pitchesOf(riff(cOverG, 0, true)) == Ints{31, 31, 35, 31});
    // Cmaj7/B (inversion 3): B = 35; G at above(35, 7) = 35 + 8 = 43; 35 + 12 = 47; the colour B at above(35, 11) = 35
    // is the bass, dropped: 35, 43, 47. Take 0: 35 35 47 35.
    CHECK(pitchesOf(riff(docOf({ev(1, chordOf(0, "maj7"), 4.0, 100, 3)}), 0)) == Ints{35, 35, 47, 35});
}

TEST_CASE("Riff: takes wrap at 64, and a second bar repeats the first") {
    const Document c = docOf({ev(1, kC, 4.0)});
    CHECK(riff(c, 64) == riff(c, 0));  // 64 mod 64 = 0
    CHECK(riff(c, 73) == riff(c, 9));  // 73 mod 64 = 9
    CHECK_FALSE(riff(c, 9) == riff(c, 0));
    // Eight beats: the second bar from 3840 is the first again, the shape restarting there (bar-restart index 0);
    // 3840 is a bar start, 100.
    const Pins two = riff(docOf({ev(1, kC, 8.0)}), 0);
    CHECK(startsOf(two) == Ints{0, 960, 1920, 2880, 3840, 4800, 5760, 6720});
    CHECK(lengthsOf(two) == repeated(8, 864));
    CHECK(velocitiesOf(two) == Ints{100, 90, 90, 90, 100, 90, 90, 90});
    CHECK(pitchesOf(two) == Ints{36, 36, 48, 36, 36, 36, 48, 36});
}

TEST_CASE("Riff: the shape restarts at each bar when the bar has an odd number of hits") {
    // Take 9: 9 % 8 = 1, rhythm {0, 3, 6}, three hits a bar; 9 / 8 = 1, shape {0, 1, 0, 1}. Eight beats of C: slots at
    // 0, 1440, 2880 and, a bar (3840) on, 3840, 5280, 6720. Tones 36, 43, 48 (n = 3). Bar one: hit indices 0, 1, 2 take
    // shape entries 0, 1, 0: 36 43 36. Bar two restarts at index 0 and repeats it: 36 43 36. A counter that kept going
    // would give the fourth hit (tick 3840) index 3, entry shape[3] = 1, and play 43 there, then 36 and 43 again.
    const Pins nine = riff(docOf({ev(1, kC, 8.0)}), 9);
    CHECK(startsOf(nine) == Ints{0, 1440, 2880, 3840, 5280, 6720});
    CHECK(pitchesOf(nine) == Ints{36, 43, 36, 36, 43, 36});
    // Gaps 1440, 1440, 960 (2880 to 3840), 1440, 1440, 960 (6720 to 7680): lengths 1296, 1296, 864, 1296, 1296, 864;
    // 100 at each bar's start, 80 at 1440 and 5280 (no pulse), 90 at 2880 and 6720 (pulses).
    CHECK(lengthsOf(nine) == Ints{1296, 1296, 864, 1296, 1296, 864});
    CHECK(velocitiesOf(nine) == Ints{100, 80, 90, 100, 80, 90});
}

TEST_CASE("Riff: a negative take is reduced mathematically by the generator itself") {
    // The store refuses a negative variation, so only the pure generator sees one. -1 mod 64 = ((-1 % 64) + 64) % 64 =
    // (-1 + 64) % 64 = 63; INT_MIN = -2^31 = -2^25 * 64 leaves remainder 0, so it is take 0, with no negation of it.
    const Document doc = docOf({ev(1, kC, 4.0), ev(2, kG, 4.0)});
    const auto notes = [&](int variation) {
        return generateBass(doc, BassPattern::Riff, {}, GenerateOptions{variation, false});
    };
    CHECK(notes(-1) == notes(63));
    CHECK(notes(INT_MIN) == notes(0));
    CHECK_FALSE(notes(63) == notes(0));  // the pair is not vacuous: takes 63 and 0 differ
}

TEST_CASE("Riff: takes 0 and 1 over one bar of C in 3/4, 6/8, 7/8, 2/2 and 5/4") {
    // Slot j falls at floor(j * M / 8) * subdivision, M the subdivisions in a bar (motifSlotTick). Take 0 plays slots
    // 0, 2, 4, 6 and take 1 slots 0, 3, 6, both with shape {0, 0, 2, 0}: 36 36 48 36 and 36 36 48. Lengths are nine
    // tenths of the gaps, the last gap ending at the bar's end; accents by gridAccent: 100 at the start, 90 on a pulse,
    // 80 elsewhere.
    const auto check = [](Meter meter, double beats, const Pins& take0, const Pins& take1) {
        CAPTURE(meter.num);
        CAPTURE(meter.den);
        const Document doc = docOf({ev(1, kC, beats)}, meter);
        CHECK(riff(doc, 0) == take0);
        CHECK(riff(doc, 1) == take1);
    };
    // 3/4: bar 2880, pulse 960, subdivision 480, M = 6. Take 0: floor(0, 12, 24, 36 / 8) = 0, 1, 3, 4 subdivisions:
    // 0, 480, 1440, 1920; gaps 480, 960, 480, 960 give 432, 864, 432, 864; 480 and 1440 are off the pulse (80), 1920 on
    // it (90). Take 1: floor(0, 18, 36 / 8) = 0, 2, 4: 0, 960, 1920; gaps 960 each, 864; both pulses, 90.
    SUBCASE("3/4") {
        check({3, 4}, 3.0, {{0, 432, 36, 100}, {480, 864, 36, 80}, {1440, 432, 48, 80}, {1920, 864, 36, 90}},
              {{0, 864, 36, 100}, {960, 864, 36, 90}, {1920, 864, 48, 90}});
    }
    // 6/8: bar 2880, pulse 1440, subdivision 480, M = 6: 3/4's starts and lengths, its pulse accents differ. Take 0:
    // 480 % 1440 = 480, 80; 1440, 90; 1920 % 1440 = 480, 80. Take 1: 960, 80; 1920, 80.
    SUBCASE("6/8") {
        check({6, 8}, 3.0, {{0, 432, 36, 100}, {480, 864, 36, 80}, {1440, 432, 48, 90}, {1920, 864, 36, 80}},
              {{0, 864, 36, 100}, {960, 864, 36, 80}, {1920, 864, 48, 80}});
    }
    // 7/8: bar 3360, pulse 480, subdivision 240, M = 14. Take 0: floor(0, 28, 56, 84 / 8) = 0, 3, 7, 10 subdivisions:
    // 0, 720, 1680, 2400; gaps 720, 960, 720, 960 give 648, 864, 648, 864; 720 % 480 = 240 and 1680 % 480 = 240, 80;
    // 2400 % 480 = 0, 90. Take 1: floor(0, 42, 84 / 8) = 0, 5, 10: 0, 1200, 2400; gaps 1200, 1200, 960 give 1080, 1080,
    // 864; 1200 % 480 = 240, 80; 2400, 90.
    SUBCASE("7/8") {
        check({7, 8}, 3.5, {{0, 648, 36, 100}, {720, 864, 36, 80}, {1680, 648, 48, 80}, {2400, 864, 36, 90}},
              {{0, 1080, 36, 100}, {1200, 1080, 36, 80}, {2400, 864, 48, 90}});
    }
    // 2/2: bar 3840, pulse 1920, subdivision 960, M = 4. Take 0: floor(0, 8, 16, 24 / 8) = 0, 1, 2, 3: 0, 960, 1920,
    // 2880; gaps 960, 864 each; 960 and 2880 off the pulse (80), 1920 on it (90). Take 1: floor(0, 12, 24 / 8) = 0, 1,
    // 3: 0, 960, 2880; gaps 960, 1920, 960 give 864, 1728, 864; 960 and 2880 % 1920 = 960, 80.
    SUBCASE("2/2") {
        check({2, 2}, 4.0, {{0, 864, 36, 100}, {960, 864, 36, 80}, {1920, 864, 48, 90}, {2880, 864, 36, 80}},
              {{0, 864, 36, 100}, {960, 1728, 36, 80}, {2880, 864, 48, 80}});
    }
    // 5/4: bar 4800, pulse 960, subdivision 480, M = 10. Take 0: floor(0, 20, 40, 60 / 8) = 0, 2, 5, 7: 0, 960, 2400,
    // 3360; gaps 960, 1440, 960, 1440 give 864, 1296, 864, 1296; 960, 90; 2400 % 960 = 480 and 3360 % 960 = 480, 80.
    // Take 1: floor(0, 30, 60 / 8) = 0, 3, 7: 0, 1440, 3360; gaps 1440, 1920, 1440 give 1296, 1728, 1296; both 80.
    SUBCASE("5/4") {
        check({5, 4}, 5.0, {{0, 864, 36, 100}, {960, 1296, 36, 90}, {2400, 864, 48, 80}, {3360, 1296, 36, 80}},
              {{0, 1296, 36, 100}, {1440, 1728, 36, 80}, {3360, 1296, 48, 80}});
    }
}

TEST_CASE("Riff: 64 takes") {
    // The root-position 4/4 C->G, each chord one bar (B 36, then 31). Pairwise difference is a property of this
    // fixture (three or four riff tones; 4/4 keeps every rhythm's slots apart), not of every document.
    const Document doc = docOf({ev(1, kC, 4.0), ev(2, kG, 4.0)});
    const Ints bassOfBar{36, 31};
    for (bool sevenths : {false, true}) {
        CAPTURE(sevenths);
        std::vector<Pins> takes;
        for (int take = 0; take < kRiffVariationCount; ++take) {
            CAPTURE(take);
            const Pins pins = riff(doc, take, sevenths);
            CHECK(pins == riff(doc, take, sevenths));  // the same call gives the same notes
            REQUIRE_FALSE(pins.empty());
            for (const Pin& p : pins) {
                CHECK(p.pitch >= kBassLowest);
                CHECK(p.pitch <= kBassHighest + 12);
                CHECK(p.start >= 0);
                CHECK(p.start < 2 * 3840);  // nothing beyond the two bars
            }
            // Each bar is one chord, checked on its own: its first note is at the bar's start (a hit at tick 0 and at
            // tick 3840), and plays the chord's B.
            for (std::size_t bar = 0; bar < bassOfBar.size(); ++bar) {
                CAPTURE(bar);
                const int barStart = static_cast<int>(bar) * 3840;
                const auto first =
                    std::find_if(pins.begin(), pins.end(), [&](const Pin& p) { return p.start >= barStart; });
                REQUIRE(first != pins.end());
                CHECK(first->start == barStart);
                CHECK(first->pitch == bassOfBar[bar]);
            }
            takes.push_back(pins);
        }
        int equalPairs = 0;
        for (std::size_t i = 0; i < takes.size(); ++i) {
            for (std::size_t j = i + 1; j < takes.size(); ++j) {
                equalPairs += takes[i] == takes[j] ? 1 : 0;
            }
        }
        CHECK(equalPairs == 0);
    }
}

TEST_CASE("Arpeggio, Root-fifth-seventh and Riff: a one-hit C of a quarter beat, [0, 240)") {
    // The chord spans 240 ticks: one start (0), one gap of 240, gated 240 * 9 / 10 = 216, no gap cap in play; the
    // chord's start accents 100. B is 36 and the first entry of each pattern's cycle is B (Arpeggio's P[0],
    // Root-fifth-seventh's entry 0, Riff's tone 0, every shape starting at offset 0).
    const Document doc = docOf({ev(1, kC, 0.25)});
    for (BassPattern pattern : {BassPattern::Arpeggio, BassPattern::RootFifthSeventh, BassPattern::Riff}) {
        CAPTURE(bassPatternName(pattern));
        CHECK(generated(doc, pattern) == Pins{{0, 216, 36, 100}});
    }
}

TEST_CASE("every bass pattern reads its variation modulo its take count") {
    // Generate takes design K8, K10: the generator reduces `variation` modulo `takeCount(pattern)` for every pattern,
    // so v + n and v + 7 * n (n the count) write the notes of v; a pattern with one take writes take 0 for any value.
    const Document doc = docOf({ev(1, kC, 4.0), ev(2, kG, 4.0)});
    for (int p = 0; p < kBassPatternCount; ++p) {
        const auto pattern = static_cast<BassPattern>(p);
        CAPTURE(bassPatternName(pattern));
        const int n = takeCount(pattern);
        CHECK(hasTakes(pattern) == (n > 1));
        for (bool sevenths : {false, true}) {
            CAPTURE(sevenths);
            for (int v : {0, 1, n - 1}) {
                CAPTURE(v);
                const Pins take = generated(doc, pattern, {}, GenerateOptions{v, sevenths});
                CHECK(generated(doc, pattern, {}, GenerateOptions{v + n, sevenths}) == take);
                CHECK(generated(doc, pattern, {}, GenerateOptions{v + 7 * n, sevenths}) == take);
            }
        }
    }
}

// --- bass takes: Roots and Root pulse (generate takes design K11; bass takes plan, Task 1) -----------------------

// Shared below: 4/4 has bar 3840, pulse 960, subdivision 480; gated lengths are nine tenths of the gap (integer
// division); accents 100 on the chord's start or a bar start, 90 on another pulse, 80 elsewhere (gridAccent).

TEST_CASE("Roots takes over one bar of 4/4 C") {
    // r = v % 4 (rhythm), o = v / 4 (octave): P = B = 36, or 48 with o 1.
    const Document doc = oneBarOfC({4, 4});
    // Take 0, r0 held: one note (s, e - s, P, 100), today's.
    CHECK(takeOf(doc, BassPattern::Roots, 0) == Pins{{0, 3840, 36, 100}});
    // Take 1, r1 restruck every half bar: s = 0 and m = 0 + ((3840 / 960) / 2) * 960 = 1920; gaps 1920, 1920 give
    // 1728, 1728; 1920 is a pulse, 90.
    CHECK(takeOf(doc, BassPattern::Roots, 1) == Pins{{0, 1728, 36, 100}, {1920, 1728, 36, 90}});
    // Take 2, r2 pushed: s = 0 and t = 0 + 960 + 480 = 1440 (the "and" of 2); gaps 1440, 2400 give 1296, 2160;
    // 1440 % 960 = 480, 80.
    CHECK(takeOf(doc, BassPattern::Roots, 2) == Pins{{0, 1296, 36, 100}, {1440, 2160, 36, 80}});
    // Take 3, r3 short hit with rest: s alone, its gap 3840 capped at the pulse, 960, gives 864.
    CHECK(takeOf(doc, BassPattern::Roots, 3) == Pins{{0, 864, 36, 100}});
    // Take 4, r0 with o 1: held, 36 + 12 = 48. Take 7, r3 with o 1.
    CHECK(takeOf(doc, BassPattern::Roots, 4) == Pins{{0, 3840, 48, 100}});
    CHECK(takeOf(doc, BassPattern::Roots, 5) == Pins{{0, 1728, 48, 100}, {1920, 1728, 48, 90}});
    CHECK(takeOf(doc, BassPattern::Roots, 6) == Pins{{0, 1296, 48, 100}, {1440, 2160, 48, 80}});
    CHECK(takeOf(doc, BassPattern::Roots, 7) == Pins{{0, 864, 48, 100}});
}

TEST_CASE("Roots takes 1 and 2 over one bar of C in other meters") {
    // r1's m = b + ((bar / pulse) / 2) * pulse when m > b; r2's t = b + pulse + sub when t < b + bar. B = 36.
    struct Case {
        const char* name;
        Meter meter;
        Pins halfBar;
        Pins pushed;
    };
    const Case cases[] = {
        // 3/4 (2880, 960, 480): m = (3 / 2) * 960 = 960, gaps 960, 1920 give 864, 1728, 960 a pulse (90);
        // t = 960 + 480 = 1440, gaps 1440, 1440 give 1296, 1296, 1440 % 960 = 480 (80).
        {"3/4", {3, 4}, {{0, 864, 36, 100}, {960, 1728, 36, 90}}, {{0, 1296, 36, 100}, {1440, 1296, 36, 80}}},
        // 6/8 (2880, 1440, 480): m = (2 / 2) * 1440 = 1440, gaps 1440, 1440 give 1296, 1296 (90);
        // t = 1440 + 480 = 1920, gaps 1920, 960 give 1728, 864, 1920 % 1440 = 480 (80).
        {"6/8", {6, 8}, {{0, 1296, 36, 100}, {1440, 1296, 36, 90}}, {{0, 1728, 36, 100}, {1920, 864, 36, 80}}},
        // 7/8 (3360, 480, 240): m = (7 / 2) * 480 = 1440, gaps 1440, 1920 give 1296, 1728, 1440 % 480 = 0 (90);
        // t = 480 + 240 = 720, gaps 720, 2640 give 648, 2376, 720 % 480 = 240 (80).
        {"7/8", {7, 8}, {{0, 1296, 36, 100}, {1440, 1728, 36, 90}}, {{0, 648, 36, 100}, {720, 2376, 36, 80}}},
        // 2/2 (3840, 1920, 960): m = (2 / 2) * 1920 = 1920, gaps 1920, 1920 give 1728, 1728 (90);
        // t = 1920 + 960 = 2880, gaps 2880, 960 give 2592, 864, 2880 % 1920 = 960 (80).
        {"2/2", {2, 2}, {{0, 1728, 36, 100}, {1920, 1728, 36, 90}}, {{0, 2592, 36, 100}, {2880, 864, 36, 80}}},
        // 9/8 (4320, 1440, 480): m = (3 / 2) * 1440 = 1440, gaps 1440, 2880 give 1296, 2592 (90);
        // t = 1440 + 480 = 1920, gaps 1920, 2400 give 1728, 2160, 1920 % 1440 = 480 (80).
        {"9/8", {9, 8}, {{0, 1296, 36, 100}, {1440, 2592, 36, 90}}, {{0, 1728, 36, 100}, {1920, 2160, 36, 80}}},
        // 5/4 (4800, 960, 480): m = (5 / 2) * 960 = 1920, gaps 1920, 2880 give 1728, 2592 (90);
        // t = 960 + 480 = 1440, gaps 1440, 3360 give 1296, 3024 (80).
        {"5/4", {5, 4}, {{0, 1728, 36, 100}, {1920, 2592, 36, 90}}, {{0, 1296, 36, 100}, {1440, 3024, 36, 80}}},
        // 1/4 (960, 960, 480): m = 0 + (1 / 2) * 960 = 0 is not past the bar start, and t = 960 + 480 = 1440 is not
        // inside the bar: s alone, its gap 960 gated to 864, for both.
        {"1/4", {1, 4}, {{0, 864, 36, 100}}, {{0, 864, 36, 100}}},
    };
    for (const Case& c : cases) {
        CAPTURE(std::string(c.name));
        const Document doc = oneBarOfC(c.meter);
        CHECK(takeOf(doc, BassPattern::Roots, 1) == c.halfBar);
        CHECK(takeOf(doc, BassPattern::Roots, 2) == c.pushed);
    }
}

TEST_CASE("Roots takes over a two-bar C, an off-grid C and a three-bar C starting off the grid") {
    SUBCASE("two bars of 4/4 C, [0, 7680)") {
        const Document doc = docOf({ev(1, kC, 8.0)});
        // r1: s = 0, the bar start 3840, and per bar m = 1920 and 3840 + 1920 = 5760: four gaps of 1920 give 1728;
        // 3840 is a bar start (100), 1920 and 5760 pulses (90).
        CHECK(takeOf(doc, BassPattern::Roots, 1) ==
              Pins{{0, 1728, 36, 100}, {1920, 1728, 36, 90}, {3840, 1728, 36, 100}, {5760, 1728, 36, 90}});
        // r3: s = 0 and the bar start 3840, each gap capped at 960: 864.
        CHECK(takeOf(doc, BassPattern::Roots, 3) == Pins{{0, 864, 36, 100}, {3840, 864, 36, 100}});
    }
    SUBCASE("C over [720, 3840), after 720 ticks of G") {
        const Document doc = docOf({evTicks(1, kG, 720), evTicks(2, kC, 3120)});
        // r0: (720, 3120, 36, 100).
        CHECK(takeOf(doc, BassPattern::Roots, 0, {2}) == Pins{{720, 3120, 36, 100}});
        // r1: no bar start inside (720, 3840); the chord's one bar b = (720 / 3840) * 3840 = 0 gives m = 1920, inside;
        // gaps 1200, 1920 give 1080, 1728; 720 is the chord's start (100), 1920 a pulse (90).
        CHECK(takeOf(doc, BassPattern::Roots, 1, {2}) == Pins{{720, 1080, 36, 100}, {1920, 1728, 36, 90}});
        // r2: t = 0 + 960 + 480 = 1440, inside; gaps 720, 2400 give 648, 2160; 1440 % 960 = 480 (80).
        CHECK(takeOf(doc, BassPattern::Roots, 2, {2}) == Pins{{720, 648, 36, 100}, {1440, 2160, 36, 80}});
        // r3: 720 alone, its gap 3120 capped at 960: 864.
        CHECK(takeOf(doc, BassPattern::Roots, 3, {2}) == Pins{{720, 864, 36, 100}});
        // Take 5, r1 an octave up: 48.
        CHECK(takeOf(doc, BassPattern::Roots, 5, {2}) == Pins{{720, 1080, 48, 100}, {1920, 1728, 48, 90}});
    }
    SUBCASE("C over [720, 12240), three bars starting off the grid, after 720 ticks of G") {
        const Document doc = docOf({evTicks(1, kG, 720), evTicks(2, kC, 3 * 3840)});
        // r1: bar starts 3840, 7680, 11520 and, over the bars 0, 3840, 7680, 11520, m = 1920, 5760, 9600 (13440 is
        // past 12240): sorted 720 1920 3840 5760 7680 9600 11520. Gaps 1200, 1920 * 5, 720 give 1080, 1728 * 5, 648.
        // Bar starts 100; 1920, 5760 (5760 % 3840 = 1920) and 9600 (9600 % 3840 = 1920) pulses, 90.
        CHECK(takeOf(doc, BassPattern::Roots, 1, {2}) ==
              Pins{{720, 1080, 36, 100}, {1920, 1728, 36, 90}, {3840, 1728, 36, 100}, {5760, 1728, 36, 90},
                   {7680, 1728, 36, 100}, {9600, 1728, 36, 90}, {11520, 648, 36, 100}});
        // r2: t = 1440, 5280, 9120 (12960 is past 12240): sorted 720 1440 3840 5280 7680 9120 11520. Gaps 720, 2400,
        // 1440, 2400, 1440, 2400, 720 give 648, 2160, 1296, 2160, 1296, 2160, 648. 1440, 5280 and 9120 lie 480 past a
        // pulse (80).
        CHECK(takeOf(doc, BassPattern::Roots, 2, {2}) ==
              Pins{{720, 648, 36, 100}, {1440, 2160, 36, 80}, {3840, 1296, 36, 100}, {5280, 2160, 36, 80},
                   {7680, 1296, 36, 100}, {9120, 2160, 36, 80}, {11520, 648, 36, 100}});
        // r3: 720 and the bar starts, each gap capped at 960 (864), the last one's 720 (648).
        CHECK(takeOf(doc, BassPattern::Roots, 3, {2}) ==
              Pins{{720, 864, 36, 100}, {3840, 864, 36, 100}, {7680, 864, 36, 100}, {11520, 648, 36, 100}});
    }
    SUBCASE("two bars of 1/4 C, [0, 1920): r2's pushed tick must stay inside its own bar") {
        // 1/4 (960, 960, 480): the starts are 0 and the bar start 960. Over the bar b = 0, t = 0 + 960 + 480 = 1440
        // is not before b + bar = 960, so it is not added even though it lies inside the chord; over b = 960,
        // t = 2400 is past the end. Gaps 960, 960 give 864, 864; both are bar starts (100).
        const Meter quarter{1, 4};
        const Document doc = docOf({evTicks(1, kC, 2 * barTicks(quarter))}, quarter);
        CHECK(takeOf(doc, BassPattern::Roots, 2) == Pins{{0, 864, 36, 100}, {960, 864, 36, 100}});
    }
}

TEST_CASE("Root pulse takes over 4/4 C then G") {
    // a = v % 2 (rests), p = (v / 2) % 2 (pickups), h = v / 4 (short). C [0, 3840) is B 36, G [3840, 7680) is 31.
    // Each chord is one bar starting on its bar line, so G's notes are C's moved by 3840, at 31.
    const Document doc = docOf({ev(1, kC, 4.0), ev(2, kG, 4.0)});
    const auto both = [](const Pins& c) {
        Pins pins = c;
        for (const Pin& n : c) {
            pins.push_back(Pin{n.start + 3840, n.length, 31, n.velocity});
        }
        return pins;
    };
    // Take 0: the pulses 0 960 1920 2880, gaps 960 give 864 (today's).
    CHECK(takeOf(doc, BassPattern::RootPulse, 0) ==
          both({{0, 864, 36, 100}, {960, 864, 36, 90}, {1920, 864, 36, 90}, {2880, 864, 36, 90}}));
    // Take 1, rests: 960 and 2880 have odd pulse indices (1, 3) and go; gaps 1920, 1920 give 1728.
    CHECK(takeOf(doc, BassPattern::RootPulse, 1) == both({{0, 1728, 36, 100}, {1920, 1728, 36, 90}}));
    // Take 2, pickups: the bar line 3840 the chord reaches adds 3840 - 480 = 3360 (G's own end, 7680, adds 7200, so
    // the last chord keeps its pickup); gaps 960, 960, 960, 480, 480 give 864, 864, 864, 432, 432; 3360 % 960 = 480
    // (80).
    CHECK(takeOf(doc, BassPattern::RootPulse, 2) ==
          both({{0, 864, 36, 100}, {960, 864, 36, 90}, {1920, 864, 36, 90}, {2880, 432, 36, 90}, {3360, 432, 36, 80}}));
    // Take 3, rests and pickups: 0 1920 3360, gaps 1920, 1440, 480 give 1728, 1296, 432.
    CHECK(takeOf(doc, BassPattern::RootPulse, 3) ==
          both({{0, 1728, 36, 100}, {1920, 1296, 36, 90}, {3360, 432, 36, 80}}));
    // Take 4, short: take 0's starts, every gap capped at the subdivision, 480: 432.
    CHECK(takeOf(doc, BassPattern::RootPulse, 4) ==
          both({{0, 432, 36, 100}, {960, 432, 36, 90}, {1920, 432, 36, 90}, {2880, 432, 36, 90}}));
    // Take 7, rests, pickups and short: 0 1920 3360, each 432.
    CHECK(takeOf(doc, BassPattern::RootPulse, 7) ==
          both({{0, 432, 36, 100}, {1920, 432, 36, 90}, {3360, 432, 36, 80}}));
}

TEST_CASE("Root pulse takes 1 and 2 in other meters") {
    SUBCASE("take 1 over one bar of C in 3/4, 6/8 and 7/8") {
        // 3/4 (2880, 960): pulses 0 960 1920, 960 has index 1 and goes; gaps 1920, 960 give 1728, 864.
        CHECK(takeOf(oneBarOfC({3, 4}), BassPattern::RootPulse, 1) == Pins{{0, 1728, 36, 100}, {1920, 864, 36, 90}});
        // 6/8 (2880, 1440): pulses 0 1440, 1440 (index 1, the second dotted quarter) goes; 0 alone, 2880 * 9 / 10 =
        // 2592.
        CHECK(takeOf(oneBarOfC({6, 8}), BassPattern::RootPulse, 1) == Pins{{0, 2592, 36, 100}});
        // 7/8 (3360, 480): the odd eighths 480 1440 2400 go, 0 960 1920 2880 stay; gaps 960, 960, 960, 480 give 864,
        // 864, 864, 432; each a pulse (90).
        CHECK(takeOf(oneBarOfC({7, 8}), BassPattern::RootPulse, 1) ==
              Pins{{0, 864, 36, 100}, {960, 864, 36, 90}, {1920, 864, 36, 90}, {2880, 432, 36, 90}});
    }
    SUBCASE("take 2 over one bar of C in 7/8 and 2/2") {
        // 7/8 (3360, 480, 240): the pulses 0 .. 2880 and the pickup 3360 - 240 = 3120; gaps 480 * 6, 240, 240 give
        // 432 * 6, 216, 216; 3120 % 480 = 240 (80).
        CHECK(takeOf(oneBarOfC({7, 8}), BassPattern::RootPulse, 2) ==
              Pins{{0, 432, 36, 100},
                   {480, 432, 36, 90},
                   {960, 432, 36, 90},
                   {1440, 432, 36, 90},
                   {1920, 432, 36, 90},
                   {2400, 432, 36, 90},
                   {2880, 216, 36, 90},
                   {3120, 216, 36, 80}});
        // 2/2 (3840, 1920, 960): the pulses 0 1920 and the pickup a quarter before the bar line, 3840 - 960 = 2880;
        // gaps 1920, 960, 960 give 1728, 864, 864; 2880 % 1920 = 960 (80).
        CHECK(takeOf(oneBarOfC({2, 2}), BassPattern::RootPulse, 2) ==
              Pins{{0, 1728, 36, 100}, {1920, 864, 36, 90}, {2880, 864, 36, 80}});
    }
    SUBCASE("take 1 keeps a chord's own start on an odd pulse") {
        // G [0, 960) then C [960, 3840), scope C. C's start 960 has pulse index 1 but is kept as the chord's start
        // (100); 1920 has index 2 and stays (90); 2880 has index 3 and goes. Gaps 960, 1920 give 864, 1728.
        const Document doc = docOf({evTicks(1, kG, 960), evTicks(2, kC, 2880)});
        CHECK(takeOf(doc, BassPattern::RootPulse, 1, {2}) == Pins{{960, 864, 36, 100}, {1920, 1728, 36, 90}});
    }
    SUBCASE("take 3 over an off-grid C, [720, 3840), after 720 ticks of G") {
        // Rests drop 960 and 2880 (indices 1 and 3) and keep the chord's start 720 and 1920; the bar line 3840 adds the
        // pickup 3360 (720 < 3360 and 3840 <= 3840). Gaps 1200, 1440, 480 give 1080, 1296, 432; 720 the chord's start
        // (100), 1920 a pulse (90), 3360 % 960 = 480 (80).
        const Document doc = docOf({evTicks(1, kG, 720), evTicks(2, kC, 3120)});
        CHECK(takeOf(doc, BassPattern::RootPulse, 3, {2}) ==
              Pins{{720, 1080, 36, 100}, {1920, 1296, 36, 90}, {3360, 432, 36, 80}});
    }
    SUBCASE("the last chord of a progression keeps its pickup") {
        // One bar of 4/4 C, the only chord: its own end, 3840, is a bar line it reaches, so 3360 is added.
        CHECK(takeOf(oneBarOfC({4, 4}), BassPattern::RootPulse, 2) == Pins{{0, 864, 36, 100},
                                                                           {960, 864, 36, 90},
                                                                           {1920, 864, 36, 90},
                                                                           {2880, 432, 36, 90},
                                                                           {3360, 432, 36, 80}});
    }
}

TEST_CASE("Roots and Root pulse: takes pairwise different over 4/4 C then G, repeatable, take count is take 0") {
    const Document doc = docOf({ev(1, kC, 4.0), ev(2, kG, 4.0)});
    for (BassPattern pattern : {BassPattern::Roots, BassPattern::RootPulse}) {
        CAPTURE(bassPatternName(pattern));
        const int n = takeCount(pattern);
        REQUIRE(n == 8);
        std::vector<Pins> takes;
        for (int take = 0; take < n; ++take) {
            CAPTURE(take);
            const Pins pins = takeOf(doc, pattern, take);
            CHECK(takeOf(doc, pattern, take) == pins);  // the same call gives the same notes
            takes.push_back(pins);
        }
        for (std::size_t i = 0; i < takes.size(); ++i) {
            for (std::size_t j = i + 1; j < takes.size(); ++j) {
                CAPTURE(i);
                CAPTURE(j);
                CHECK_FALSE(takes[i] == takes[j]);
            }
        }
        CHECK(takeOf(doc, pattern, n) == takes[0]);
    }
}

TEST_CASE("Root-fifth takes over 4/4 C, G and E") {
    const Document c = oneBarOfC({4, 4});
    const Document g = docOf({ev(1, kG, 4.0)});
    const Document e = docOf({ev(1, chordOf(4, "maj"), 4.0)});
    // Take 1 (f1 r0 l0): pulses every 960, gated to 960 * 9 / 10 = 864; chord start 100, other pulses 90.
    // The figure is [R, F, O, F]: R = 36, F = 36 + 7 = 43, O = 36 + 12 = 48.
    CHECK(takeOf(c, BassPattern::RootFifth, 1) ==
          Pins{{0, 864, 36, 100}, {960, 864, 43, 90}, {1920, 864, 48, 90}, {2880, 864, 43, 90}});
    // Take 2 (f0 r1 l0): slots 0, 3, 4, 7 of eight 480-tick subdivisions give starts 0, 1440, 1920, 3360.
    // Gaps 1440, 480, 1440, 480 gate to 1296, 432, 1296, 432; 1440 and 3360 are off-pulse (80).
    CHECK(takeOf(c, BassPattern::RootFifth, 2) ==
          Pins{{0, 1296, 36, 100}, {1440, 432, 43, 80}, {1920, 1296, 36, 90}, {3360, 432, 43, 80}});
    // Take 4 (f0 r0 l1): C's upper 43 can move down to 43 - 12 = 31 >= 28 with R still 36.
    CHECK(pitchesOf(takeOf(c, BassPattern::RootFifth, 4)) == Ints{36, 31, 36, 31});
    // G's upper 31 + 7 = 38 cannot move down (38 - 12 = 26 < 28), so R goes up to 31 + 12 = 43.
    CHECK(pitchesOf(takeOf(g, BassPattern::RootFifth, 4)) == Ints{43, 38, 43, 38});
    // Take 5 (f1 r0 l1): G's R + 12 = 55 > 52, so O = 43 - 12 = 31.
    CHECK(pitchesOf(takeOf(g, BassPattern::RootFifth, 5)) == Ints{43, 38, 31, 38});
    // E: B = 28, upper = 28 + 7 = 35; 35 - 12 = 23 < 28, so R = 40. O = 40 + 12 = 52 fits exactly.
    CHECK(pitchesOf(takeOf(e, BassPattern::RootFifth, 5)) == Ints{40, 35, 52, 35});
    // F: B = 29, upper = 29 + 7 = 36; 36 - 12 = 24 < 28, so R = 41; 41 + 12 = 53 > 52, so O = 41 - 12 = 29.
    const Document f = docOf({ev(1, chordOf(5, "maj"), 4.0)});
    CHECK(pitchesOf(takeOf(f, BassPattern::RootFifth, 5)) == Ints{41, 36, 29, 36});
}

TEST_CASE("Root-fifth takes with absent, inverted, diminished and augmented fifths") {
    const Document noFifth = docOf({ev(1, Chord{0, &kNoFifth}, 4.0)});
    const Document fifthInBass = docOf({ev(1, kC, 4.0, 100, 2)});
    for (int take = 0; take < 8; ++take) {
        CAPTURE(take);
        // Without a fifth (C, B = 36), or with the fifth already in the bass (C/G, B = 31; mod12(7 - 31) = 0),
        // upper = B and R = F = B even with l1. Both rhythms give four hits. Only f1 uses O at index 2:
        // C's O = 36 + 12 = 48 and C/G's O = 31 + 12 = 43, both <= 52.
        CHECK(pitchesOf(takeOf(noFifth, BassPattern::RootFifth, take)) ==
              Ints{36, 36, take % 2 == 1 ? 48 : 36, 36});
        CHECK(pitchesOf(takeOf(fifthInBass, BassPattern::RootFifth, take)) ==
              Ints{31, 31, take % 2 == 1 ? 43 : 31, 31});
    }
    // Adim: upper = 33 + 6 = 39; 39 - 12 = 27 < 28, so take 4 raises R to 33 + 12 = 45 and keeps F = 39.
    const Document dim = docOf({ev(1, chordOf(9, "dim"), 4.0)});
    CHECK(pitchesOf(takeOf(dim, BassPattern::RootFifth, 4)) == Ints{45, 39, 45, 39});
    // G#aug: upper = 32 + 8 = 40; 40 - 12 = 28 fits exactly, so take 4 keeps R = 32 and lowers F to 28.
    const Document aug = docOf({ev(1, chordOf(8, "aug"), 4.0)});
    CHECK(pitchesOf(takeOf(aug, BassPattern::RootFifth, 4)) == Ints{32, 28, 32, 28});
}

TEST_CASE("Root-fifth takes the dotted slots in 3/4 and 7/8") {
    // Take 2 alternates C's B = 36 and upper = 36 + 7 = 43. In 3/4, (slot * 6 / 8) * 480 gives starts
    // 0, 960, 1440, 2400. Gaps 960, 480, 960, 480 gate to 864, 432, 864, 432; only 960 is another pulse (90).
    CHECK(takeOf(oneBarOfC({3, 4}), BassPattern::RootFifth, 2) ==
          Pins{{0, 864, 36, 100}, {960, 432, 43, 90}, {1440, 864, 36, 80}, {2400, 432, 43, 80}});
    // In 7/8, (slot * 14 / 8) * 240 gives starts 0, 1200, 1680, 2880. Gaps 1200, 480, 1200, 480 gate to
    // 1080, 432, 1080, 432; only 2880 is another pulse (2880 % 480 = 0, 90).
    CHECK(takeOf(oneBarOfC({7, 8}), BassPattern::RootFifth, 2) ==
          Pins{{0, 1080, 36, 100}, {1200, 432, 43, 80}, {1680, 1080, 36, 80}, {2880, 432, 43, 90}});
}

TEST_CASE("Root-fifth takes count kept hits across bar lines") {
    // Take 3 (f1 r1 l0), C [1439, 6240) after G. Dotted candidates 1439, 1440, 1920, 3360, 3840, 5280, 5760.
    // The first gap 1 gates to 0, so 1440 is pruned. Gaps 481, 1440, 480, 1440, 480, 480 gate to
    // 432, 1296, 432, 1296, 432, 432. Starts 1439 and 3840 get 100; 1920 and 5760 get 90; the others get 80.
    // The figure [36, 36 + 7, 36 + 12, 36 + 7] uses kept hits, so the bar start is index 3 and plays 43.
    const Document doc = docOf({evTicks(1, kG, 1439), evTicks(2, kC, 6240 - 1439)});
    CHECK(takeOf(doc, BassPattern::RootFifth, 3, {2}) ==
          Pins{{1439, 432, 36, 100}, {1920, 1296, 43, 90}, {3360, 432, 48, 80}, {3840, 1296, 43, 100},
               {5280, 432, 36, 80}, {5760, 432, 43, 90}});
}

TEST_CASE("Root-fifth-seventh takes reorder and lower the colour note over 4/4 C") {
    const Document doc = oneBarOfC({4, 4});
    // The entries are [36, 36 + 7, 36 + 11, 36 + 12] and the four hits are pulses.
    // Take 1 (o1 l0) reads 0, 3, 2, 1.
    CHECK(pitchesOf(takeOf(doc, BassPattern::RootFifthSeventh, 1)) == Ints{36, 48, 47, 43});
    // Take 2 (o2 l0) reads 0, 1, 3, 2.
    CHECK(pitchesOf(takeOf(doc, BassPattern::RootFifthSeventh, 2)) == Ints{36, 43, 48, 47});
    // Take 3 (o3 l0) reads 0, 2, 1, 3.
    CHECK(pitchesOf(takeOf(doc, BassPattern::RootFifthSeventh, 3)) == Ints{36, 47, 43, 48});
    // Take 4 (o0 l1) reads 0, 1, 2, 3, with colour 47 - 12 = 35 >= 28.
    CHECK(pitchesOf(takeOf(doc, BassPattern::RootFifthSeventh, 4)) == Ints{36, 43, 35, 48});
}

TEST_CASE("Root-fifth-seventh takes keep the colour note in range") {
    // Take 4 keeps order 0, 1, 2, 3 on the four 4/4 pulses and tries to lower the colour by 12.
    // G in C major: B = 31, fifth = 31 + 7 = 38, F = 31 + 10 = 41 lowers to 29, octave = 31 + 12 = 43.
    const Document g = docOf({ev(1, kG, 4.0)});
    CHECK(pitchesOf(takeOf(g, BassPattern::RootFifthSeventh, 4)) == Ints{31, 38, 29, 43});
    // E7: B = 28, fifth = 28 + 7 = 35, D = 28 + 10 = 38 stays (38 - 12 = 26 < 28), octave = 40.
    const Document e7 = docOf({ev(1, chordOf(4, "7"), 4.0)});
    CHECK(pitchesOf(takeOf(e7, BassPattern::RootFifthSeventh, 4)) == Ints{28, 35, 38, 40});
    // Fmaj7: B = 29, fifth = 29 + 7 = 36, E = 29 + 11 = 40 lowers exactly to 28, octave = 41.
    const Document fMaj7 = docOf({ev(1, chordOf(5, "maj7"), 4.0)});
    CHECK(pitchesOf(takeOf(fMaj7, BassPattern::RootFifthSeventh, 4)) == Ints{29, 36, 28, 41});
    // Cmaj7/B: B = 35, fifth = 35 + mod12(7 - 35) = 43, colour is B and stays (35 - 12 = 23 < 28), octave = 47.
    const Document cMaj7OverB = docOf({ev(1, chordOf(0, "maj7"), 4.0, 100, 3)});
    CHECK(pitchesOf(takeOf(cMaj7OverB, BassPattern::RootFifthSeventh, 4)) == Ints{35, 43, 35, 47});
    // F7: B = 29, fifth = 36, Eb = 29 + mod12(3 - 29) = 39 stays (39 - 12 = 27 < 28), octave = 41.
    const Document f7 = docOf({ev(1, chordOf(5, "7"), 4.0)});
    CHECK(pitchesOf(takeOf(f7, BassPattern::RootFifthSeventh, 4)) == Ints{29, 36, 39, 41});
}

TEST_CASE("Root-fifth-seventh takes restart at every bar in 6/8 and 7/8") {
    // Two bars of C in 6/8, pulse 1440, bar 2880. Gated lengths 1440 * 9 / 10 = 1296; bar starts 100, pulses 90.
    // Take 5 (o1 l1) plays the first two entries, B = 36 and B + 12 = 48, in both bars. Without the restart the
    // hit at 2880 would get the colour 36 + 11 - 12 = 35.
    const Document sixEight = docOf({ev(1, kC, 6.0)}, {6, 8});
    CHECK(takeOf(sixEight, BassPattern::RootFifthSeventh, 5) ==
          Pins{{0, 1296, 36, 100}, {1440, 1296, 48, 90}, {2880, 1296, 36, 100}, {4320, 1296, 48, 90}});
    // Two bars of C in 7/8, seven 480-tick pulses per bar, bar 3360, lengths 480 * 9 / 10 = 432.
    // Take 7 (o3 l1) cycles [36, 36 + 11 - 12, 36 + 7, 36 + 12] by the kept index in each bar. The hit at 3360
    // starts again on 36; a chord-counted index would be 7 % 4 = 3 and play 48.
    const Document sevenEight = docOf({ev(1, kC, 7.0)}, {7, 8});
    const Pins pins = takeOf(sevenEight, BassPattern::RootFifthSeventh, 7);
    CHECK(startsOf(pins) == Ints{0, 480, 960, 1440, 1920, 2400, 2880, 3360, 3840, 4320, 4800, 5280, 5760, 6240});
    CHECK(lengthsOf(pins) == repeated(14, 432));
    CHECK(velocitiesOf(pins) == Ints{100, 90, 90, 90, 90, 90, 90, 100, 90, 90, 90, 90, 90, 90});
    CHECK(pitchesOf(pins) == Ints{36, 35, 43, 48, 36, 35, 43, 36, 35, 43, 48, 36, 35, 43});
}

TEST_CASE("Root-fifth and Root-fifth-seventh takes are distinct and repeatable over 4/4 C then G") {
    const Document doc = docOf({ev(1, kC, 4.0), ev(2, kG, 4.0)});
    for (BassPattern pattern : {BassPattern::RootFifth, BassPattern::RootFifthSeventh}) {
        CAPTURE(bassPatternName(pattern));
        std::vector<Pins> takes;
        for (int take = 0; take < 8; ++take) {
            CAPTURE(take);
            const Pins pins = takeOf(doc, pattern, take);
            CHECK(takeOf(doc, pattern, take) == pins);
            // Both patterns keep their pitches and rhythm with Add sevenths on, for all 8 takes.
            CHECK(generated(doc, pattern, {}, GenerateOptions{take, true}) == pins);
            takes.push_back(pins);
        }
        for (std::size_t i = 0; i < takes.size(); ++i) {
            for (std::size_t j = i + 1; j < takes.size(); ++j) {
                CAPTURE(i);
                CAPTURE(j);
                CHECK_FALSE(takes[i] == takes[j]);
            }
        }
    }
}

TEST_CASE("Octaves takes over 4/4 C") {
    const Document c = oneBarOfC({4, 4});
    // Eight hits on the 480-tick subdivision, gated to 480 * 9 / 10 = 432; chord start 100, pulses (960 multiples)
    // 90, other subdivisions 80. L = 36, H = 36 + 12 = 48.
    const Ints velocities{100, 80, 90, 80, 90, 80, 90, 80};
    // Take 1 (y1): H when the chord-counted index k % 3 == 2, that is k = 2 and 5.
    const Pins low = takeOf(c, BassPattern::Octaves, 1);
    CHECK(pitchesOf(low) == Ints{36, 36, 48, 36, 36, 48, 36, 36});
    CHECK(startsOf(low) == Ints{0, 480, 960, 1440, 1920, 2400, 2880, 3360});
    CHECK(lengthsOf(low) == repeated(8, 432));
    CHECK(velocitiesOf(low) == velocities);
    // Take 2 (y2): s, then the subdivisions that are not pulses: 480, 1440, 2400, 3360. Gaps 480, 960, 960, 960, 480
    // gate to 432, 864, 864, 864, 432; only the chord start is L; the offbeats are 80.
    CHECK(takeOf(c, BassPattern::Octaves, 2) ==
          Pins{{0, 432, 36, 100}, {480, 864, 48, 80}, {1440, 864, 48, 80}, {2400, 864, 48, 80}, {3360, 432, 48, 80}});
    // Take 3 (y3): the four pulses, gaps 960 gate to 864; alternating L, H.
    CHECK(takeOf(c, BassPattern::Octaves, 3) ==
          Pins{{0, 864, 36, 100}, {960, 864, 48, 90}, {1920, 864, 36, 90}, {2880, 864, 48, 90}});
    // Takes 4-7 are takes 0-3 with every gap capped at 480 / 2 = 240, so every length is 240 * 9 / 10 = 216.
    const Pins four = takeOf(c, BassPattern::Octaves, 4);
    CHECK(pitchesOf(four) == Ints{36, 48, 36, 48, 36, 48, 36, 48});
    CHECK(lengthsOf(four) == repeated(8, 216));
    CHECK(velocitiesOf(four) == velocities);
    const Pins five = takeOf(c, BassPattern::Octaves, 5);
    CHECK(pitchesOf(five) == Ints{36, 36, 48, 36, 36, 48, 36, 36});
    CHECK(lengthsOf(five) == repeated(8, 216));
    CHECK(takeOf(c, BassPattern::Octaves, 6) ==
          Pins{{0, 216, 36, 100}, {480, 216, 48, 80}, {1440, 216, 48, 80}, {2400, 216, 48, 80}, {3360, 216, 48, 80}});
    CHECK(takeOf(c, BassPattern::Octaves, 7) ==
          Pins{{0, 216, 36, 100}, {960, 216, 48, 90}, {1920, 216, 36, 90}, {2880, 216, 48, 90}});
}

TEST_CASE("Octaves takes in 6/8 and 7/8") {
    // 6/8: bar 2880, pulse 1440, subdivision 480. Take 2's offbeats are the multiples of 480 that are not multiples of
    // 1440: 480, 960, 1920, 2400; gaps 480, 480, 960, 480, 480 gate to 432, 432, 864, 432, 432. Only the chord start
    // is on a pulse here (1440 is dropped), so every other velocity is 80.
    CHECK(takeOf(oneBarOfC({6, 8}), BassPattern::Octaves, 2) ==
          Pins{{0, 432, 36, 100}, {480, 432, 48, 80}, {960, 864, 48, 80}, {1920, 432, 48, 80}, {2400, 432, 48, 80}});
    // 7/8: bar 3360, pulse 480, subdivision 240. Take 2's offbeats are the odd multiples of 240 (240 ... 3120); gaps
    // 240, 480 x 6, 240 gate to 216, 432 x 6, 216.
    const Pins seven = takeOf(oneBarOfC({7, 8}), BassPattern::Octaves, 2);
    CHECK(startsOf(seven) == Ints{0, 240, 720, 1200, 1680, 2160, 2640, 3120});
    CHECK(lengthsOf(seven) == Ints{216, 432, 432, 432, 432, 432, 432, 216});
    CHECK(pitchesOf(seven) == Ints{36, 48, 48, 48, 48, 48, 48, 48});
    CHECK(velocitiesOf(seven) == Ints{100, 80, 80, 80, 80, 80, 80, 80});
    // Take 7 (y3 short): the seven pulses of 480, each gap capped at 240 / 2 = 120 and gated to 120 * 9 / 10 = 108.
    const Pins sevenShort = takeOf(oneBarOfC({7, 8}), BassPattern::Octaves, 7);
    CHECK(startsOf(sevenShort) == Ints{0, 480, 960, 1440, 1920, 2400, 2880});
    CHECK(lengthsOf(sevenShort) == repeated(7, 108));
    CHECK(pitchesOf(sevenShort) == Ints{36, 48, 36, 48, 36, 48, 36});
    CHECK(velocitiesOf(sevenShort) == Ints{100, 90, 90, 90, 90, 90, 90});
}

TEST_CASE("Octaves takes count from the chord, and take 2 places highs by position") {
    SUBCASE("take 1 over an off-grid chord counts from its first hit") {
        // C [720, 3840) after 720 ticks of G: hits 720, 960, 1440, 1920, 2400, 2880, 3360. Index k = 0 ... 6, H at
        // k = 2 and 5 (1440 and 2880). Gaps 240, 480, ... gate to 216, 432, ...; 720 is the chord start (100), pulses
        // 960, 1920, 2880 are 90, the others 80. A count from the grid (tick / 480) would put H elsewhere.
        const Document doc = docOf({evTicks(1, kG, 720), evTicks(2, kC, 3120)});
        CHECK(takeOf(doc, BassPattern::Octaves, 1, {2}) ==
              Pins{{720, 216, 36, 100}, {960, 432, 36, 90}, {1440, 432, 48, 80}, {1920, 432, 36, 90},
                   {2400, 432, 36, 80}, {2880, 432, 48, 90}, {3360, 432, 36, 80}});
    }
    SUBCASE("take 1 over two bars does not restart at the bar line") {
        // 16 hits of C over [0, 7680): H at k % 3 == 2: 2, 5, 8, 11, 14. A restart at 3840 (k = 8) would make it low.
        const Document doc = docOf({ev(1, kC, 8.0)});
        CHECK(pitchesOf(takeOf(doc, BassPattern::Octaves, 1)) ==
              Ints{36, 36, 48, 36, 36, 48, 36, 36, 48, 36, 36, 48, 36, 36, 48, 36});
    }
    SUBCASE("take 3 over two bars of 7/8 does not restart at the bar line") {
        // 14 pulses of 480 over [0, 6720); the bar line 3360 is hit 7, odd, so H (a restart would make it L).
        const Pins pins = takeOf(docOf({ev(1, kC, 7.0)}, {7, 8}), BassPattern::Octaves, 3);
        REQUIRE(pins.size() == 14);
        CHECK(pins[7].start == 3360);
        CHECK(pitchesOf(pins) == Ints{36, 48, 36, 48, 36, 48, 36, 48, 36, 48, 36, 48, 36, 48});
    }
    SUBCASE("take 2 over [720, 3840): the off-grid chord start plays low") {
        // Starts 720 and the non-pulse subdivisions 1440, 2400, 3360 (3840 is the end, not inside). Gaps 720, 960,
        // 960, 480 gate to 648, 864, 864, 432. 720 is not a multiple of the bar: it is L only because it is the
        // chord's start.
        const Document doc = docOf({evTicks(1, kG, 720), evTicks(2, kC, 3120)});
        CHECK(takeOf(doc, BassPattern::Octaves, 2, {2}) ==
              Pins{{720, 648, 36, 100}, {1440, 864, 48, 80}, {2400, 864, 48, 80}, {3360, 432, 48, 80}});
    }
    SUBCASE("take 2 over two bars: the second bar line is a hit and plays low") {
        // Bar lines are multiples of the pulse, so only the bar-start candidate gives 3840. Offbeats 480, 1440, 2400,
        // 3360 and 4320, 5280, 6240, 7200; gaps 480, 960 x 3, 480 and again.
        const Pins pins = takeOf(docOf({ev(1, kC, 8.0)}), BassPattern::Octaves, 2);
        CHECK(startsOf(pins) == Ints{0, 480, 1440, 2400, 3360, 3840, 4320, 5280, 6240, 7200});
        CHECK(lengthsOf(pins) == Ints{432, 864, 864, 864, 432, 432, 864, 864, 864, 432});
        CHECK(pitchesOf(pins) == Ints{36, 48, 48, 48, 48, 36, 48, 48, 48, 48});
    }
    SUBCASE("take 2 over [3839, 5760): a pruned bar start leaves 4320 high") {
        // Candidates 3839, 3840, 4320, 5280 (4800 is a pulse). 3839 would last 0, so 3840 goes; 3839 lasts
        // 481 * 9 / 10 = 432, 4320 lasts 960 * 9 / 10 = 864, 5280 lasts 480 * 9 / 10 = 432. 4320 % 3840 != 0: high.
        CHECK(takeOf(prunedBarStart(), BassPattern::Octaves, 2, {2}) ==
              Pins{{3839, 432, 36, 100}, {4320, 864, 48, 80}, {5280, 432, 48, 80}});
    }
    SUBCASE("take 1 over [3839, 5760) counts the kept hits, after the pruning") {
        // Candidates 3839, 3840, 4320, 4800, 5280; 3840 is pruned (3839 would last 0). Kept indices 0, 1, 2, 3, so H
        // at 4800 (k = 2); counting before the pruning would put H at 4320.
        CHECK(pitchesOf(takeOf(prunedBarStart(), BassPattern::Octaves, 1, {2})) == Ints{36, 36, 48, 36});
    }
    SUBCASE("take 2 over [446, 960): a gap of 34 ticks still keeps its hit") {
        // C after 446 ticks of G. Candidates 446 and the offbeat 480. 446 lasts 34 * 9 / 10 = 30, exactly
        // kMinBassHitTicks, so it stays; 480 lasts 480 * 9 / 10 = 432, high (not s, not a bar line), off the pulse (80).
        const Document doc = docOf({evTicks(1, kG, 446), evTicks(2, kC, 514)});
        CHECK(takeOf(doc, BassPattern::Octaves, 2, {2}) == Pins{{446, 30, 36, 100}, {480, 432, 48, 80}});
    }
    SUBCASE("take 7 over [0, 240) in 2/2: the cap only shortens a longer gap") {
        // 2/2: subdivision 960, so the cap is 480. The one pulse hit's gap is 240, below the cap: 240 * 9 / 10 = 216.
        CHECK(takeOf(docOf({evTicks(1, kC, 240)}, {2, 2}), BassPattern::Octaves, 7) == Pins{{0, 216, 36, 100}});
    }
}

TEST_CASE("Octaves: takes pairwise different over 4/4 C then G, repeatable, take count is take 0") {
    const Document doc = docOf({ev(1, kC, 4.0), ev(2, kG, 4.0)});
    CHECK(takeCount(BassPattern::Octaves) == 8);
    std::vector<Pins> takes;
    for (int take = 0; take < 8; ++take) {
        CAPTURE(take);
        const Pins pins = takeOf(doc, BassPattern::Octaves, take);
        CHECK(takeOf(doc, BassPattern::Octaves, take) == pins);
        takes.push_back(pins);
    }
    for (std::size_t i = 0; i < takes.size(); ++i) {
        for (std::size_t j = i + 1; j < takes.size(); ++j) {
            CAPTURE(i);
            CAPTURE(j);
            CHECK_FALSE(takes[i] == takes[j]);
        }
    }
    CHECK(takeOf(doc, BassPattern::Octaves, 8) == takes[0]);
}

TEST_CASE("Arpeggio takes over 4/4 C: orders and the mixed rhythm") {
    const Document c = oneBarOfC({4, 4});
    // P = [36, 36 + 4, 36 + 7, 36 + 12], n = 4; eight hits on the subdivision (k = 0 ... 7).
    // Take 1, down: j = k % 4, i = 0 for j = 0 else 4 - j: 0 3 2 1 0 3 2 1.
    CHECK(pitchesOf(takeOf(c, BassPattern::Arpeggio, 1)) == Ints{36, 48, 43, 40, 36, 48, 43, 40});
    // Take 2, up and down: motifReflectIndex(4, 0, k), period 6: 0 1 2 3 2 1 0 1.
    CHECK(pitchesOf(takeOf(c, BassPattern::Arpeggio, 2)) == Ints{36, 40, 43, 48, 43, 40, 36, 40});
    // Take 3, broken: {0, 2, 1, 2}[k % 4].
    CHECK(pitchesOf(takeOf(c, BassPattern::Arpeggio, 3)) == Ints{36, 43, 40, 43, 36, 43, 40, 43});
    // The first three keep take 0's rhythm.
    for (int take = 1; take <= 3; ++take) {
        CAPTURE(take);
        CHECK(startsOf(takeOf(c, BassPattern::Arpeggio, take)) == Ints{0, 480, 960, 1440, 1920, 2400, 2880, 3360});
        CHECK(lengthsOf(takeOf(c, BassPattern::Arpeggio, take)) == repeated(8, 432));
    }
    // Take 4 (m1, up): slots 0, 2, 3, 6, 7 of eight give starts 0, 960, 1440, 2880, 3360; gaps 960, 480, 1440, 480,
    // 480 gate to 864, 432, 1296, 432, 432; 960 and 2880 are pulses (90), 1440 and 3360 are 80.
    CHECK(takeOf(c, BassPattern::Arpeggio, 4) ==
          Pins{{0, 864, 36, 100}, {960, 432, 40, 90}, {1440, 1296, 43, 80}, {2880, 432, 48, 90}, {3360, 432, 36, 80}});
    // Takes 5-7 are the other orders on those five hits: down 0 3 2 1 0, up and down 0 1 2 3 2, broken 0 2 1 2 0.
    CHECK(pitchesOf(takeOf(c, BassPattern::Arpeggio, 5)) == Ints{36, 48, 43, 40, 36});
    CHECK(pitchesOf(takeOf(c, BassPattern::Arpeggio, 6)) == Ints{36, 40, 43, 48, 43});
    CHECK(pitchesOf(takeOf(c, BassPattern::Arpeggio, 7)) == Ints{36, 43, 40, 43, 36});
    for (int take = 5; take <= 7; ++take) {
        CAPTURE(take);
        CHECK(startsOf(takeOf(c, BassPattern::Arpeggio, take)) == Ints{0, 960, 1440, 2880, 3360});
    }
}

TEST_CASE("Arpeggio takes over other cycles") {
    const auto chordOnly = [](Chord chord, int inversion) { return docOf({ev(1, chord, 4.0, 100, inversion)}); };
    // Cmaj7: P = 36 40 43 47, down 0 3 2 1.
    CHECK(pitchesOf(takeOf(chordOnly(chordOf(0, "maj7"), 0), BassPattern::Arpeggio, 1)) ==
          Ints{36, 47, 43, 40, 36, 47, 43, 40});
    // C5: P = 36 43 48, n = 3. Take 2 reflects with period 4: 0 1 2 1 0 1 2 1.
    CHECK(pitchesOf(takeOf(chordOnly(chordOf(0, "5"), 0), BassPattern::Arpeggio, 2)) ==
          Ints{36, 43, 48, 43, 36, 43, 48, 43});
    // Take 1 on three pitches: j = k % 3, i = 0, 2, 1: 36 48 43 36 48 43 36 48.
    CHECK(pitchesOf(takeOf(chordOnly(chordOf(0, "5"), 0), BassPattern::Arpeggio, 1)) ==
          Ints{36, 48, 43, 36, 48, 43, 36, 48});
    // Take 3 on three pitches uses indices 0, 2, 1, 2 only: 36 48 43 48.
    CHECK(pitchesOf(takeOf(chordOnly(chordOf(0, "5"), 0), BassPattern::Arpeggio, 3)) ==
          Ints{36, 48, 43, 48, 36, 48, 43, 48});
    // C/E: B = 28, P = 28 31 36 40; take 3 plays indices 0 2 1 2: 28 36 31 36.
    CHECK(pitchesOf(takeOf(chordOnly(kC, 1), BassPattern::Arpeggio, 3)) ==
          Ints{28, 36, 31, 36, 28, 36, 31, 36});
    // Cmaj9/D (the ninth in the bass): B = 38, P = 38 40 43 47 48 (C above D is 48), n = 5. Down: i = 0, 4, 3, 2, 1,
    // then 0, 4, 3 again: the whole five-pitch cycle, not four of it.
    CHECK(pitchesOf(takeOf(chordOnly(chordOf(0, "maj9"), 4), BassPattern::Arpeggio, 1)) ==
          Ints{38, 48, 47, 43, 40, 38, 48, 47});
}

TEST_CASE("Arpeggio takes in 3/4, 6/8 and 7/8, restarting at every bar") {
    SUBCASE("take 4 in 3/4 and 6/8, one bar") {
        // Bar 2880, subdivision 480, six per bar: slot * 6 / 8 * 480 gives 0 (slot 0), 480 (2), 960 (3), 1920 (6) and
        // 2400 (7). Gaps 480, 480, 960, 480, 480 gate to 432, 432, 864, 432, 432. Pitches P[0], P[1], P[2], P[3], P[0]
        // of 36 40 43 48.
        // In 3/4 the pulse is 960: 0 is 100, 960 and 1920 are 90, 480 and 2400 are 80. In 6/8 the pulse is 1440, so
        // only the chord start is on one.
        CHECK(takeOf(docOf({ev(1, kC, 3.0)}, {3, 4}), BassPattern::Arpeggio, 4) ==
              Pins{{0, 432, 36, 100}, {480, 432, 40, 80}, {960, 864, 43, 90}, {1920, 432, 48, 90}, {2400, 432, 36, 80}});
        CHECK(takeOf(docOf({ev(1, kC, 3.0)}, {6, 8}), BassPattern::Arpeggio, 4) ==
              Pins{{0, 432, 36, 100}, {480, 432, 40, 80}, {960, 864, 43, 80}, {1920, 432, 48, 80}, {2400, 432, 36, 80}});
    }
    SUBCASE("take 4 over two bars of 3/4 restarts the order") {
        // Five hits a bar; the sixth hit (2880) is bar-restart index 0 again, so 36 40 43 48 36 twice. Without the
        // restart it would play P[5 % 4].
        const Pins pins = takeOf(docOf({ev(1, kC, 6.0)}, {3, 4}), BassPattern::Arpeggio, 4);
        CHECK(startsOf(pins) == Ints{0, 480, 960, 1920, 2400, 2880, 3360, 3840, 4800, 5280});
        CHECK(pitchesOf(pins) == Ints{36, 40, 43, 48, 36, 36, 40, 43, 48, 36});
    }
    SUBCASE("takes 1, 2 and 3 over two bars of 7/8 restart the order") {
        // 14 hits a bar on the 240-tick subdivision, so a count that kept running would start the second bar at
        // k = 14, which is 2 mod 4, 2 mod 6 (reflect) and 2 mod 4 (broken).
        const Document doc = docOf({ev(1, kC, 7.0)}, {7, 8});
        const auto twice = [](Ints bar) {
            Ints both = bar;
            both.insert(both.end(), bar.begin(), bar.end());
            return both;
        };
        // Down: k % 4 -> 0 3 2 1 ...; up and down: 0 1 2 3 2 1 ...; broken: 0 2 1 2 ... (P = 36 40 43 48).
        CHECK(pitchesOf(takeOf(doc, BassPattern::Arpeggio, 1)) ==
              twice({36, 48, 43, 40, 36, 48, 43, 40, 36, 48, 43, 40, 36, 48}));
        CHECK(pitchesOf(takeOf(doc, BassPattern::Arpeggio, 2)) ==
              twice({36, 40, 43, 48, 43, 40, 36, 40, 43, 48, 43, 40, 36, 40}));
        CHECK(pitchesOf(takeOf(doc, BassPattern::Arpeggio, 3)) ==
              twice({36, 43, 40, 43, 36, 43, 40, 43, 36, 43, 40, 43, 36, 43}));
    }
    SUBCASE("takes 1 and 2 over [3839, 5760): a pruned bar start still restarts the order") {
        // Kept 3839, 4320, 4800, 5280 (as take 0): bar-restart indices 0, 0, 1, 2 (a chord count would give 0 1 2 3).
        // Take 1: i = 0, 0, 3, 2 -> 36 36 48 43. Take 2 (reflect): i = 0, 0, 1, 2 -> 36 36 40 43.
        CHECK(takeOf(prunedBarStart(), BassPattern::Arpeggio, 1, {2}) ==
              Pins{{3839, 432, 36, 100}, {4320, 432, 36, 80}, {4800, 432, 48, 90}, {5280, 432, 43, 80}});
        CHECK(pitchesOf(takeOf(prunedBarStart(), BassPattern::Arpeggio, 2, {2})) == Ints{36, 36, 40, 43});
    }
    SUBCASE("take 5 over [3839, 5760): the mixed rhythm restarts in a bar whose start was pruned") {
        // Mixed starts 3839, 3840, 4800 (3840 + 960), 5280 (3840 + 1440); 3840 is pruned. 3839 lasts 961 * 9 / 10 = 864,
        // 4800 and 5280 last 432. 4800 is the second bar's first kept hit, index 0: B (36, a pulse, 90); 5280 index 1,
        // down i = 4 - 1 = 3: 48 (80). Restarting only on a hit at a bar line would play 48 at 4800.
        CHECK(takeOf(prunedBarStart(), BassPattern::Arpeggio, 5, {2}) ==
              Pins{{3839, 864, 36, 100}, {4800, 432, 36, 90}, {5280, 432, 48, 80}});
    }
    SUBCASE("take 4 over [3300, 5000): both partial bars keep their slots") {
        // C after 3300 ticks of G. Mixed starts: 3300, slot 7 of the first bar 3360, then 3840 and 4800 (slot 3, 5280,
        // is past 5000). Gaps 60, 480, 960, 200 gate to 54, 432, 864, 180. Indices 0, 1 in the first bar, 0, 1 in the
        // second: 36 40 36 40. 3300 the chord start (100), 3360 off the pulse (80), 3840 a bar start (100), 4800 a
        // pulse (90).
        const Document doc = docOf({evTicks(1, kG, 3300), evTicks(2, kC, 1700)});
        CHECK(takeOf(doc, BassPattern::Arpeggio, 4, {2}) ==
              Pins{{3300, 54, 36, 100}, {3360, 432, 40, 80}, {3840, 864, 36, 100}, {4800, 180, 40, 90}});
    }
}

TEST_CASE("Arpeggio takes with Add sevenths over C") {
    const Document c = oneBarOfC({4, 4});
    // Over C the switch adds the colour B (47) in place of the octave (48): P = 36 40 43 47.
    const auto withSevenths = [&](int take) {
        return pitchesOf(generated(c, BassPattern::Arpeggio, {}, GenerateOptions{take, true}));
    };
    CHECK(withSevenths(0) == Ints{36, 40, 43, 47, 36, 40, 43, 47});
    CHECK(withSevenths(1) == Ints{36, 47, 43, 40, 36, 47, 43, 40});
    CHECK(withSevenths(2) == Ints{36, 40, 43, 47, 43, 40, 36, 40});
    // The broken order never reads P[3], so the switch changes nothing in takes 3 and 7.
    CHECK(withSevenths(3) == pitchesOf(takeOf(c, BassPattern::Arpeggio, 3)));
    CHECK(withSevenths(3) == Ints{36, 43, 40, 43, 36, 43, 40, 43});
    CHECK(generated(c, BassPattern::Arpeggio, {}, GenerateOptions{7, true}) == takeOf(c, BassPattern::Arpeggio, 7));
    // The mixed rhythm reads it too: take 5 (down) 0 3 2 1 0 -> 36 47 43 40 36.
    CHECK(pitchesOf(generated(c, BassPattern::Arpeggio, {}, GenerateOptions{5, true})) == Ints{36, 47, 43, 40, 36});
}

TEST_CASE("Arpeggio: takes pairwise different over 4/4 C then G, repeatable, take count is take 0") {
    const Document doc = docOf({ev(1, kC, 4.0), ev(2, kG, 4.0)});
    CHECK(takeCount(BassPattern::Arpeggio) == 8);
    std::vector<Pins> takes;
    for (int take = 0; take < 8; ++take) {
        CAPTURE(take);
        const Pins pins = takeOf(doc, BassPattern::Arpeggio, take);
        CHECK(takeOf(doc, BassPattern::Arpeggio, take) == pins);
        takes.push_back(pins);
    }
    for (std::size_t i = 0; i < takes.size(); ++i) {
        for (std::size_t j = i + 1; j < takes.size(); ++j) {
            CAPTURE(i);
            CAPTURE(j);
            CHECK_FALSE(takes[i] == takes[j]);
        }
    }
    CHECK(takeOf(doc, BassPattern::Arpeggio, 8) == takes[0]);
}

TEST_CASE("Walking takes: start direction and approaches over 4/4 C then G") {
    const Document doc = docOf({ev(1, kC, 4.0), ev(2, kG, 4.0)});
    // Four full pulse gaps of 960 per bar, velocity 100 at its start and 90 elsewhere. Take 1 starts down from
    // C (36): G (31), E (28), then N - 1 = 31 - 1 = 30. G starts down at 31 but its D below is 26, so it
    // reverses and walks B (35), D (38), G (43) with Loop off.
    CHECK(takeOf(doc, BassPattern::Walking, 1) ==
          Pins{{0, 960, 36, 100}, {960, 960, 31, 90}, {1920, 960, 28, 90}, {2880, 960, 30, 90},
               {3840, 960, 31, 100}, {4800, 960, 35, 90}, {5760, 960, 38, 90}, {6720, 960, 43, 90}});
    // Takes 2 and 3 approach from above (31 + 1) after the first three pitches of the ascending or descending triad.
    CHECK(pitchesOf(takeOf(doc, BassPattern::Walking, 2, {1})) == Ints{36, 40, 43, 32});
    CHECK(pitchesOf(takeOf(doc, BassPattern::Walking, 3, {1})) == Ints{36, 31, 28, 32});
    // Take 4 approaches from the fifth above G (31 + 7), since 31 - 5 = 26 is below the register.
    CHECK(pitchesOf(takeOf(doc, BassPattern::Walking, 4, {1})) == Ints{36, 40, 43, 38});
    // With A next, the fifth below fits exactly (33 - 5 = 28). Take 5 starts down (36, 31, 28).
    const Document aNext = docOf({ev(1, kC, 4.0), ev(2, chordOf(9, "maj"), 4.0)});
    CHECK(pitchesOf(takeOf(aNext, BassPattern::Walking, 5, {1})) == Ints{36, 31, 28, 28});
    // C/E puts E at 28, so its sounding bass's fifth is 28 + 7 = 35, even with the next chord out of scope.
    const Document inversion = docOf({ev(1, kC, 4.0), ev(2, kC, 4.0, 100, 1)});
    CHECK(pitchesOf(takeOf(inversion, BassPattern::Walking, 4, {1})) == Ints{36, 40, 43, 35});
    // Take 2 (a1) plays N + 1 = 28 + 1 = 29 before C/E: N == 28 is a special case for a0 only.
    CHECK(pitchesOf(takeOf(inversion, BassPattern::Walking, 2, {1})) == Ints{36, 40, 43, 29});
    // With Ab next (32), the fifth below would be 32 - 5 = 27 < 28, so take 4 plays the fifth above, 32 + 7 = 39.
    const Document abNext = docOf({ev(1, kC, 4.0), ev(2, chordOf(8, "maj"), 4.0)});
    CHECK(pitchesOf(takeOf(abNext, BassPattern::Walking, 4, {1})) == Ints{36, 40, 43, 39});
    // With F next (29), take 0's approach is N - 1 = 28: only N == 28 itself plays 29.
    const Document fNext = docOf({ev(1, kC, 4.0), ev(2, chordOf(5, "maj"), 4.0)});
    CHECK(pitchesOf(takeOf(fNext, BassPattern::Walking, 0, {1})) == Ints{36, 40, 43, 28});
    // Take 6 adds the C-major scale. C walks C D E (36, 38, 40) then G - 1 = 30. G walks G A B C (31, 33, 35, 36).
    CHECK(pitchesOf(takeOf(doc, BassPattern::Walking, 6)) == Ints{36, 38, 40, 30, 31, 33, 35, 36});

    // One kept hit is always the bass, even before a fifth approach to G. It fills the 240-tick chord.
    const Document oneHit = docOf({ev(1, kC, 0.25), ev(2, kG, 4.0)});
    CHECK(takeOf(oneHit, BassPattern::Walking, 4, {1}) == Pins{{0, 240, 36, 100}});
}

TEST_CASE("Walking take 7: three bars of 7/8 turn at both ends of the register") {
    // The C-major scale from C (36) down to E (28), back up to E (52), then down to D (50). With Loop off
    // the final hit is still a step. Three bars give 3 * 7 hits that fill their 480-tick gaps, with velocity
    // 100 at multiples of 3360 and 90 on the other pulses.
    const Document doc = docOf({ev(1, kC, 3 * 3.5)}, {7, 8});
    CHECK(takeOf(doc, BassPattern::Walking, 7) ==
          Pins{{0, 480, 36, 100}, {480, 480, 35, 90}, {960, 480, 33, 90}, {1440, 480, 31, 90},
               {1920, 480, 29, 90}, {2400, 480, 28, 90}, {2880, 480, 29, 90},
               {3360, 480, 31, 100}, {3840, 480, 33, 90}, {4320, 480, 35, 90}, {4800, 480, 36, 90},
               {5280, 480, 38, 90}, {5760, 480, 40, 90}, {6240, 480, 41, 90},
               {6720, 480, 43, 100}, {7200, 480, 45, 90}, {7680, 480, 47, 90}, {8160, 480, 48, 90},
               {8640, 480, 50, 90}, {9120, 480, 52, 90}, {9600, 480, 50, 90}});
}

TEST_CASE("Walking scale steps use the chord scale and keep Add sevenths") {
    // E7 in C major replaces G with G# (32), giving the ascending pitches E F G# A (28, 29, 32, 33).
    const Document e7 = docOf({ev(1, chordOf(4, "7"), 4.0)});
    CHECK(pitchesOf(takeOf(e7, BassPattern::Walking, 6)) == Ints{28, 29, 32, 33});

    // Eight pulses of C major from 36 walk C D E F G A B C. The added B (47) is already in the scale.
    const Document c = docOf({ev(1, kC, 8.0)});
    CHECK(pitchesOf(takeOf(c, BassPattern::Walking, 6)) == Ints{36, 38, 40, 41, 43, 45, 47, 48});
    CHECK(generated(c, BassPattern::Walking, {}, GenerateOptions{6, true}) == takeOf(c, BassPattern::Walking, 6));

    // Eaug in C Phrygian: E replaces Eb, G# and B# already sound as Ab and C. Db is Avoid above C, so the
    // colour falls back to E + 10 = D. The scale walks E F G Ab Bb C Db E, and adding D (38) between Db (37)
    // and E (40) changes the eighth pulse.
    Document aug = docOf({ev(1, chordOf(4, "aug"), 8.0)});
    aug.projectKey = {{'C', 0}, Mode::Phrygian};
    CHECK(pitchesOf(takeOf(aug, BassPattern::Walking, 6)) == Ints{28, 29, 31, 32, 34, 36, 37, 40});
    CHECK(pitchesOf(generated(aug, BassPattern::Walking, {}, GenerateOptions{6, true})) ==
          Ints{28, 29, 31, 32, 34, 36, 37, 38});
}

TEST_CASE("Walking takes: Loop approaches the first chord and variation reduces modulo 12") {
    // The second chord is scoped alone, but Loop targets the first bass C (36). G walks 31, 35, 38, then
    // 36 - 1, 36 + 1 or 36 - 5 for approaches 0, 1 or 2.
    const Document loop = docOf({ev(1, kC, 4.0), ev(2, kG, 4.0)}, {4, 4}, {}, true);
    CHECK(pitchesOf(takeOf(loop, BassPattern::Walking, 0, {2})) == Ints{31, 35, 38, 35});
    CHECK(pitchesOf(takeOf(loop, BassPattern::Walking, 2, {2})) == Ints{31, 35, 38, 37});
    CHECK(pitchesOf(takeOf(loop, BassPattern::Walking, 4, {2})) == Ints{31, 35, 38, 31});

    // For 32-bit int: -1 % 12 = -1 and INT_MIN % 12 = -8, normalized by adding 12.
    // 64 = 5 * 12 + 4 and INT_MAX = 178956970 * 12 + 7.
    CHECK(takeOf(loop, BassPattern::Walking, -1) == takeOf(loop, BassPattern::Walking, 11));
    CHECK(takeOf(loop, BassPattern::Walking, INT_MIN) == takeOf(loop, BassPattern::Walking, 4));
    CHECK(takeOf(loop, BassPattern::Walking, 64) == takeOf(loop, BassPattern::Walking, 4));
    CHECK(takeOf(loop, BassPattern::Walking, INT_MAX) == takeOf(loop, BassPattern::Walking, 7));
}

TEST_CASE("Follow feel takes: pulse filtering and octave pairs preserve raw hits") {
    const Document doc = docOf({ev(1, kC, 2.0)}, {4, 4}, arp(ArpPattern::Up, ArpRate::Half));
    // Up on C E G plays C (36) on every third 240-tick hit, at 0, 720 and 1440. Each gates to 216.
    // Take 1 keeps only multiples of pulse 960. Take 2 puts 36 + 12 = 48 after each low note, and take 3 does both.
    CHECK(takeOf(doc, BassPattern::FollowFeel, 1) == Pins{{0, 216, 36, 100}});
    CHECK(takeOf(doc, BassPattern::FollowFeel, 2) ==
          Pins{{0, 216, 36, 100}, {0, 216, 48, 100}, {720, 216, 36, 80}, {720, 216, 48, 80},
               {1440, 216, 36, 80}, {1440, 216, 48, 80}});
    CHECK(takeOf(doc, BassPattern::FollowFeel, 3) == Pins{{0, 216, 36, 100}, {0, 216, 48, 100}});
    // In 7/8 C spans [240, 960). Pulse 480 is absolute: take 3 drops the chord start (240), keeps 480,
    // then doubles it. The next raw boundary is 960, giving length 480 * 9 / 10 = 432 at pulse velocity 90.
    const Document offGrid = docOf({evTicks(1, kG, 240), evTicks(2, kC, 720)}, {7, 8}, Feel{Rhythm::Pulse});
    CHECK(takeOf(offGrid, BassPattern::FollowFeel, 3, {2}) == Pins{{480, 432, 36, 90}, {480, 432, 48, 90}});

    // Take 2 considers both starts before the length check. The first gap gates to 33 * 9 / 10 = 29, below the
    // 30-tick minimum. The next lasts (1200 - 960) * 9 / 10 = 216 and is doubled at 36 and 48.
    const Document shortHit = docOf({evTicks(1, kG, 927), evTicks(2, kC, 273)}, {4, 4}, Feel{Rhythm::Pulse});
    CHECK(takeOf(shortHit, BassPattern::FollowFeel, 2, {2}) == Pins{{960, 216, 36, 90}, {960, 216, 48, 90}});
    // A gap of 34 gates to exactly 30, keeping both voices at the off-grid start 926 with chord velocity 100.
    const Document minimum = docOf({evTicks(1, kG, 926), evTicks(2, kC, 274)}, {4, 4}, Feel{Rhythm::Pulse});
    CHECK(takeOf(minimum, BassPattern::FollowFeel, 2, {2}) ==
          Pins{{926, 30, 36, 100}, {926, 30, 48, 100}, {960, 216, 36, 90}, {960, 216, 48, 90}});
}

TEST_CASE("Follow feel takes: an over-budget feel writes held roots for every take") {
    // 33 bars of Cmaj7 at half rate, Chord, two octaves: 33 * 16 hits * 4 notes * 2 events exceeds 4096.
    // Every take writes the one held root per bar, length 4 * 960 = 3840, C at 36, velocity 100.
    std::vector<ChordEvent> bars;
    Pins expected;
    for (int i = 0; i < 33; ++i) {
        bars.push_back(ev(i + 1, chordOf(0, "maj7"), 4.0));
        expected.push_back(Pin{i * 3840, 3840, 36, 100});
    }
    const Document doc = docOf(bars, {4, 4}, arp(ArpPattern::Chord, ArpRate::Half, ArpRange::Two));
    REQUIRE(compile(doc).feelLimited);
    for (int take = 0; take < 4; ++take) {
        CAPTURE(take);
        CHECK(takeOf(doc, BassPattern::FollowFeel, take) == expected);
    }
}

TEST_CASE("Walking and Follow feel: takes pairwise different over 4/4 C then G and repeatable") {
    const Document doc = docOf({ev(1, kC, 4.0), ev(2, kG, 4.0)}, {4, 4}, arp(ArpPattern::Up, ArpRate::Half));
    for (const auto pattern : {BassPattern::Walking, BassPattern::FollowFeel}) {
        CAPTURE(bassPatternName(pattern));
        // Walking: 2 start directions * 3 approaches * 2 step sets. Follow feel: 2 hit sets * 2 octave choices.
        const int count = pattern == BassPattern::Walking ? 12 : 4;
        std::vector<Pins> takes;
        for (int take = 0; take < count; ++take) {
            CAPTURE(take);
            const Pins pins = takeOf(doc, pattern, take);
            CHECK(takeOf(doc, pattern, take) == pins);
            for (std::size_t earlier = 0; earlier < takes.size(); ++earlier) {
                CAPTURE(earlier);
                CHECK_FALSE(pins == takes[earlier]);
            }
            takes.push_back(pins);
        }
    }
}

TEST_CASE("every bass pattern and take keeps the track domain") {
    // Every bass pattern and every take (Riff's 0, 9 and 63; bass takes plan, Task 1): whatever the meter, progression,
    // first chord length, sevenths and take, every note lies inside its chord, lasts at least kMinBassHitTicks and
    // ends by the chord's end; pitches stay in 28..52 for Walking and Root-fifth (kWalkingHighest, Root-fifth's octave
    // above the root), 28..51 for the others (the octave above the register's top, kBassHighest + 12); each chord gets
    // a note but under Follow feel (a pulse-only take may skip a chord); and no two notes overlap in time, but under
    // Follow feel takes 2 and 3, whose notes come exactly in pairs (B, B + 12) of equal start, length and velocity.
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
    // 0.75 beats is 720 ticks, off the 480-tick subdivision grid of 4/4 and every pulse of the other meters.
    constexpr double kOffGridBeats = 0.75;
    constexpr int kBassTop = kBassHighest + 12;  // the octave above the register's top: 39 + 12 = 51
    // The takes each pattern is called with: Riff's 0, 9 and 63, every take of every other pattern.
    const auto takesOf = [](BassPattern pattern) {
        Ints takes;
        if (pattern == BassPattern::Riff) {
            takes = {0, 9, 63};
        } else {
            for (int take = 0; take < takeCount(pattern); ++take) {
                takes.push_back(take);
            }
        }
        return takes;
    };
    int callsPerDocument = 0;  // per document and switch value: the sum over the patterns of their takes' sizes
    for (int p = 0; p < kBassPatternCount; ++p) {
        callsPerDocument += static_cast<int>(takesOf(static_cast<BassPattern>(p)).size());
    }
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
                const std::vector<std::vector<int>> voiced = voicings(doc);
                for (int p = 0; p < kBassPatternCount; ++p) {
                    const auto pattern = static_cast<BassPattern>(p);
                    CAPTURE(std::string(bassPatternName(pattern)));
                    const bool walkingTop = pattern == BassPattern::Walking || pattern == BassPattern::RootFifth;
                    const int top = walkingTop ? kWalkingHighest : kBassTop;
                    for (bool sevenths : {false, true}) {
                        CAPTURE(sevenths);
                        for (int take : takesOf(pattern)) {
                            CAPTURE(take);
                            const bool doubled = pattern == BassPattern::FollowFeel && take >= 2;
                            const std::vector<GeneratedNote> notes =
                                generateBass(doc, pattern, {}, GenerateOptions{take, sevenths});
                            ++combinations;
                            std::vector<int> perChord(events.size(), 0);
                            std::vector<std::pair<int, int>> spans;  // absolute [start, end) of every single voice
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
                                CHECK(n.pitch >= kBassLowest);
                                CHECK(n.pitch <= top);
                                ++perChord[static_cast<std::size_t>(index)];
                                if (doubled) {
                                    // Two voices: every note is B or B + 12, with its partner at the other pitch
                                    // and the same chord, start, length and velocity; only the B voice is checked
                                    // for overlaps.
                                    const int bass = placeBass(voiced[static_cast<std::size_t>(index)].front());
                                    CHECK((n.pitch == bass || n.pitch == bass + 12));
                                    const int partner = n.pitch == bass ? bass + 12 : bass;
                                    CHECK(std::count_if(notes.begin(), notes.end(), [&](const GeneratedNote& o) {
                                              return o.anchorEventId == n.anchorEventId &&
                                                     o.offsetTick == n.offsetTick && o.lengthTicks == n.lengthTicks &&
                                                     o.velocity == n.velocity && o.pitch == partner;
                                          }) == 1);
                                    if (n.pitch != bass) {
                                        continue;
                                    }
                                }
                                spans.emplace_back(start + n.offsetTick, start + n.offsetTick + n.lengthTicks);
                            }
                            for (std::size_t chord = 0; chord < events.size(); ++chord) {
                                CAPTURE(chord);
                                if (pattern != BassPattern::FollowFeel) {
                                    CHECK(perChord[chord] >= 1);
                                }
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
    // callsPerDocument calls: every take of each pattern but Riff, and 3 of Riff's.
    CHECK(combinations == 6 * 2 * 2 * 2 * callsPerDocument);
    // Chords: the two progressions have 2 and 4 chords, and each call visits all of its document's chords:
    // 6 meters * (2 + 4) * 2 first chords * 2 switch values * callsPerDocument calls.
    CHECK(chordsChecked == 6 * (2 + 4) * 2 * 2 * callsPerDocument);
}

TEST_CASE("bass takes: every take in four meters") {
    // The golden of every bass take (generate takes design K10, K11, K13; bass takes plan, Task 1): for 4/4, 3/4, 6/8
    // and 7/8, the document C, Am, Dm7 (one bar each) and G7 (two bars), key C major, Loop on, root position, the
    // arpeggio feel Up at the subdivision rate (only Follow feel reads it). For every bass pattern in enum order and
    // every take 0 .. takeCount(p) - 1, Add sevenths off; then, for the patterns that read it (Arpeggio, Walking and
    // Riff), every take again with it on. One line per (meter, pattern, sevenths, take):
    //     <meter> <pattern> take <v> sevenths <off|on> | <chord>: <pitch>@<offset>/<length>/<velocity> ... | ...
    // offsets from the chord's start. The loops run in that order, so a pattern's new takes are new lines and no
    // existing line moves or changes: the file only grows as takes are added. Regenerate with exactly this test
    // selected (CHORDLAB_UPDATE_FIXTURES=1 engine/build/engine_tests -tc="bass takes: every take in four meters").
    struct MeterCase {
        const char* name;
        Meter meter;
    };
    const MeterCase meters[] = {{"4/4", {4, 4}}, {"3/4", {3, 4}}, {"6/8", {6, 8}}, {"7/8", {7, 8}}};
    const Chord chords[] = {kC, chordOf(9, "min"), chordOf(2, "m7"), chordOf(7, "7")};
    std::string text;
    for (const MeterCase& m : meters) {
        const int bar = barTicks(m.meter);
        Document doc = docOf({evTicks(1, chords[0], bar), evTicks(2, chords[1], bar), evTicks(3, chords[2], bar),
                              evTicks(4, chords[3], 2 * bar)},
                             m.meter, arp(ArpPattern::Up, ArpRate::Subdivision), true);
        const ChordTimeline timeline = chordTimeline(doc);
        for (int p = 0; p < kBassPatternCount; ++p) {
            const auto pattern = static_cast<BassPattern>(p);
            const bool readsSevenths = pattern == BassPattern::Arpeggio || pattern == BassPattern::Walking ||
                                       pattern == BassPattern::Riff;
            for (bool sevenths : {false, true}) {
                if (sevenths && !readsSevenths) {
                    continue;
                }
                for (int take = 0; take < takeCount(pattern); ++take) {
                    const std::vector<GeneratedNote> notes =
                        generateBass(doc, pattern, {}, GenerateOptions{take, sevenths});
                    std::string line = std::string(m.name) + " " + bassPatternName(pattern) + " take " +
                                       std::to_string(take) + " sevenths " + (sevenths ? "on" : "off");
                    for (std::size_t c = 0; c < doc.events.size(); ++c) {
                        line += " | " + chordSymbol(doc.events[c].chord, doc.projectKey, SymbolStyle::Standard) + ":";
                        for (const GeneratedNote& n : notes) {
                            REQUIRE(timeline.indexOf(n.anchorEventId) >= 0);
                            if (n.anchorEventId == doc.events[c].id) {
                                line += " " + std::to_string(n.pitch) + "@" + std::to_string(n.offsetTick) + "/" +
                                        std::to_string(n.lengthTicks) + "/" + std::to_string(n.velocity);
                            }
                        }
                    }
                    text += line + "\n";
                }
            }
        }
    }
    chordlab_golden::checkGolden("bass-takes.txt", text);
}

// --- scope and anchoring ----------------------------------------------------------------

TEST_CASE("generateBass: an empty scope is every chord; a non-contiguous scope, repeats and unknown ids") {
    const Document doc = docOf({ev(1, kC, 4.0), ev(2, kG, 4.0), ev(3, chordOf(9, "min"), 4.0)});
    CHECK(generated(doc, BassPattern::Roots) == Pins{{0, 3840, 36, 100}, {3840, 3840, 31, 100}, {7680, 3840, 33, 100}});
    CHECK(generated(doc, BassPattern::Roots, {3, 1}) == Pins{{0, 3840, 36, 100}, {7680, 3840, 33, 100}});
    CHECK(generated(doc, BassPattern::Roots, {3, 3, 99}) == Pins{{7680, 3840, 33, 100}});
    // Anchored to their chords, offsets from each chord's boundary.
    const std::vector<GeneratedNote> notes = generateBass(doc, BassPattern::RootPulse, {2});
    REQUIRE(notes.size() == 4);
    CHECK(notes[0] == GeneratedNote{2, 0, 864, 31, 100});
    CHECK(notes[3] == GeneratedNote{2, 2880, 864, 31, 90});
    CHECK(generateBass(Document{}, BassPattern::Walking, {}).empty());
}

TEST_CASE("generateBass: auto voice-leading decides the sounding bass") {
    Document doc = docOf({ev(1, kC, 4.0), ev(2, chordOf(5, "maj"), 4.0)});
    doc.voiceLeading = VoiceLeading::Smooth;
    const std::vector<std::vector<int>> voiced = voicings(doc);
    const Pins pins = generated(doc, BassPattern::Roots, {2});
    REQUIRE(pins.size() == 1);
    CHECK(pins[0].pitch == placeBass(voiced[1].front()));
    CHECK(voiced[1] == Ints{60, 65, 69});  // F voice-led after C is F/C
    CHECK(pins[0].pitch == 36);             // so its bass is C, not F's 29
}

TEST_CASE("Contrary Roots: automatic chords use their roots and manual chords use their bass notes") {
    Document doc = docOf({ev(1, kC, 4.0), ev(2, chordOf(5, "maj"), 4.0), ev(3, kC, 2.0, 100, 1)});
    doc.voiceLeading = VoiceLeading::Contrary;
    REQUIRE(voicings(doc)[1] == Ints{60, 65, 69});  // The automatic F sounds in second inversion.
    CHECK(generated(doc, BassPattern::Roots) == Pins{{0, 3840, 36, 100}, {3840, 3840, 29, 100},
                                                    {7680, 1920, 28, 100}});
}

TEST_CASE("Contrary Walking: approaches the next bass across scope and Loop boundaries") {
    const Chord f = chordOf(5, "maj");
    Document doc = docOf({ev(1, kC, 4.0), ev(2, f, 4.0)});
    doc.voiceLeading = VoiceLeading::Contrary;
    const Pins first{{0, 960, 36, 100}, {960, 960, 40, 90}, {1920, 960, 43, 90}, {2880, 960, 28, 90}};
    CHECK(generated(doc, BassPattern::Walking, {1}) == first);
    Pins both = first;
    both.insert(both.end(), {{3840, 960, 29, 100}, {4800, 960, 33, 90}, {5760, 960, 36, 90},
                             {6720, 960, 41, 90}});
    CHECK(generated(doc, BassPattern::Walking) == both);

    doc.progressionLoop = true;
    doc.events[0].inversion = 2;  // The first chord sounds as stored, but the walk approaches its root.
    REQUIRE(voicings(doc).front() == Ints{67, 72, 76});
    CHECK(generated(doc, BassPattern::Walking, {2}) ==
          Pins{{3840, 960, 29, 100}, {4800, 960, 33, 90}, {5760, 960, 36, 90}, {6720, 960, 35, 90}});
    doc.events[0] = ev(1, kC, 4.0, 100, 1);  // Across the loop, approach E1 from above.
    CHECK(generated(doc, BassPattern::Walking, {2}) ==
          Pins{{3840, 960, 29, 100}, {4800, 960, 33, 90}, {5760, 960, 36, 90}, {6720, 960, 29, 90}});

    doc.events[0] = ev(1, kC, 4.0);
    doc.events[1] = ev(2, f, 4.0, 100, 1);  // F/A lies outside scope, with its bass at 33.
    CHECK(generated(doc, BassPattern::Walking, {1}) ==
          Pins{{0, 960, 36, 100}, {960, 960, 40, 90}, {1920, 960, 43, 90}, {2880, 960, 32, 90}});
}

TEST_CASE("Contrary bass takes except Follow feel match Off with automatic chords in root position") {
    Document doc = docOf({ev(1, kC, 4.0), ev(2, chordOf(5, "maj"), 6.5), ev(3, kC, 1.25, 80, 1),
                          ev(4, chordOf(2, "m7"), 3.0), ev(5, kG, 6.0)}, {4, 4}, {}, true);
    doc.events[3].manualVoicing = true;
    doc.events[3].octave = -1;
    doc.events[4].inversion = 1;  // An automatic chord's stored inversion is immaterial under Contrary.
    doc.voiceLeading = VoiceLeading::Contrary;
    Document reference = doc;
    reference.voiceLeading = VoiceLeading::Off;
    for (ChordEvent& event : reference.events) {
        if (!event.manualVoicing) {
            event.inversion = 0;
        }
    }
    for (int p = 0; p < kBassPatternCount; ++p) {
        const auto pattern = static_cast<BassPattern>(p);
        if (pattern == BassPattern::FollowFeel) {
            continue;
        }
        CAPTURE(std::string(bassPatternName(pattern)));
        for (int take = 0; take < takeCount(pattern); ++take) {
            CAPTURE(take);
            for (bool sevenths : {false, true}) {
                CAPTURE(sevenths);
                const GenerateOptions options{take, sevenths};
                CHECK(generateBass(doc, pattern, {}, options) == generateBass(reference, pattern, {}, options));
            }
        }
    }
}

TEST_CASE("Contrary Follow feel: follows the root-class hits of the sounding voicing") {
    Document doc = docOf({ev(1, kC, 4.0), ev(2, chordOf(5, "maj"), 4.0, 73)}, {4, 4}, Feel{Rhythm::LowThenUpper});
    doc.voiceLeading = VoiceLeading::Contrary;
    REQUIRE(voicings(doc)[1] == Ints{60, 65, 69});
    // C plays its root on the bar start. F/C plays F only in the upper pulses. All qualifying hits are on pulses.
    const Pins low{{0, 864, 36, 100}, {4800, 864, 29, 66}, {5760, 864, 29, 66}, {6720, 864, 29, 66}};
    const Pins doubled{{0, 864, 36, 100}, {0, 864, 48, 100}, {4800, 864, 29, 66}, {4800, 864, 41, 66},
                       {5760, 864, 29, 66}, {5760, 864, 41, 66}, {6720, 864, 29, 66}, {6720, 864, 41, 66}};
    CHECK(takeOf(doc, BassPattern::FollowFeel, 0) == low);
    CHECK(takeOf(doc, BassPattern::FollowFeel, 1) == low);
    CHECK(takeOf(doc, BassPattern::FollowFeel, 2) == doubled);
    CHECK(takeOf(doc, BassPattern::FollowFeel, 3) == doubled);

    // A stored first-inversion C puts F in root position. F sounds at its off-pulse attack and at the bar line.
    doc.events[0].inversion = 1;
    doc.events[0].lengthBeats = 2.5;
    doc.events[1].lengthBeats = 2.5;
    REQUIRE(voicings(doc)[1] == Ints{65, 69, 72});
    CHECK(takeOf(doc, BassPattern::FollowFeel, 0) ==
          Pins{{960, 864, 36, 90}, {1920, 432, 36, 90}, {2400, 432, 29, 73}, {3840, 864, 29, 73}});
    CHECK(takeOf(doc, BassPattern::FollowFeel, 1) ==
          Pins{{960, 864, 36, 90}, {1920, 432, 36, 90}, {3840, 864, 29, 73}});
}

TEST_CASE("Contrary Follow feel: over budget every take writes held roots") {
    // At half rate, Chord, two octaves, 33 seventh-chord bars exceed the feel event budget.
    std::vector<ChordEvent> bars;
    for (int i = 0; i < 33; ++i) {
        bars.push_back(ev(i + 1, chordOf(i % 2 == 0 ? 0 : 5, "maj7"), 4.0));
    }
    Document doc = docOf(bars, {4, 4}, arp(ArpPattern::Chord, ArpRate::Half, ArpRange::Two));
    doc.voiceLeading = VoiceLeading::Contrary;
    REQUIRE(compile(doc).feelLimited);
    for (int take = 0; take < takeCount(BassPattern::FollowFeel); ++take) {
        CAPTURE(take);
        CHECK(takeOf(doc, BassPattern::FollowFeel, take, {1, 2}) == Pins{{0, 3840, 36, 100}, {3840, 3840, 29, 100}});
    }
}

TEST_CASE("Contrary generateBass: the store and JSON command write roots to a track") {
    DocumentStore store;
    const int c = store.appendChord(kC, 4.0, 100);
    const int f = store.appendChord(chordOf(5, "maj"), 4.0, 100);
    store.setVoiceLeading(VoiceLeading::Contrary);
    const int track = store.addTrack(TrackRole::Bass);
    REQUIRE(track == 1);
    SUBCASE("store") {
        REQUIRE(store.generateBass(track, BassPattern::Roots, {}));
    }
    SUBCASE("JSON command") {
        std::string error;
        REQUIRE(applyCommandJson(store, R"({"schema":1,"cmd":"generateBass","trackId":1,"pattern":"roots"})", error));
    }
    CHECK(store.doc().tracks.front().notes ==
          std::vector<TrackNote>{{1, 36, c, 0, 3840, 100}, {2, 29, f, 0, 3840, 100}});
}

TEST_CASE("takeCount: each bass pattern's count of the table, 64 for the lead riff patterns, 2 for Keep a note, 1 for every other lead") {
    static_assert(takeCount(BassPattern::Riff) == 64, "constant expression");
    static_assert(takeCount(LeadPattern::Motif) == 64, "constant expression");
    static_assert(noexcept(takeCount(BassPattern::Roots)), "never throws");
    CHECK(takeCount(BassPattern::Riff) == kRiffVariationCount);
    CHECK(takeCount(LeadPattern::Motif) == kMotifVariationCount);
    CHECK(takeCount(LeadPattern::PentatonicRiff) == kMotifVariationCount);
    // The bass takes plan's counts (generate takes design K11, K13), in enum order: Roots, RootPulse, RootFifth,
    // Octaves, FollowFeel, Walking, Arpeggio, RootFifthSeventh, Riff, KeepANote. Each task of the plan sets its patterns here.
    constexpr std::array<int, kBassPatternCount> kExpectedBassTakes{8, 8, 8, 8, 4, 12, 8, 8, 64, 2};
    for (int i = 0; i < kBassPatternCount; ++i) {
        const auto p = static_cast<BassPattern>(i);
        CAPTURE(bassPatternName(p));
        CHECK(takeCount(p) == kExpectedBassTakes[static_cast<std::size_t>(i)]);
        CHECK(hasTakes(p) == (takeCount(p) > 1));
    }
    for (int i = 0; i < kLeadPatternCount; ++i) {
        const auto p = static_cast<LeadPattern>(i);
        const bool riff = p == LeadPattern::Motif || p == LeadPattern::PentatonicRiff;
        const int expected = p == LeadPattern::KeepANote ? 2 : (riff ? 64 : 1);
        CHECK(takeCount(p) == expected);
        CHECK(hasTakes(p) == (takeCount(p) > 1));
    }
}

TEST_CASE("generate family names round-trip, unknown and case-changed names give empty") {
    CHECK(std::string(generateFamilyName(GenerateFamily::Bass)) == "bass");
    CHECK(std::string(generateFamilyName(GenerateFamily::Lead)) == "lead");
    CHECK(generateFamilyFromName("bass") == GenerateFamily::Bass);
    CHECK(generateFamilyFromName("lead") == GenerateFamily::Lead);
    CHECK_FALSE(generateFamilyFromName("Bass").has_value());
    CHECK_FALSE(generateFamilyFromName("LEAD").has_value());
    CHECK_FALSE(generateFamilyFromName("").has_value());
    CHECK_FALSE(generateFamilyFromName("other").has_value());
    CHECK_FALSE(generateFamilyFromName(" bass").has_value());
}
