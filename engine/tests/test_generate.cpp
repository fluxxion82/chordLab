#include "doctest.h"

#include "chordlab/generate.h"

#include "chordlab/chord.h"
#include "chordlab/compiler.h"
#include "chordlab/document.h"
#include "chordlab/feel.h"
#include "chordlab/guide.h"
#include "chordlab/meter.h"
#include "chordlab/pitch.h"
#include "chordlab/scale.h"
#include "chordlab/symbol.h"
#include "chordlab/tracks.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <ostream>
#include <string>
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

TEST_CASE("bassPatternName / bassPatternFromName: one table, six names, exact spelling") {
    const char* const names[] = {"roots", "rootPulse", "rootFifth", "octaves", "followFeel", "walking"};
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
    doc.autoVoiceLead = true;
    const std::vector<std::vector<int>> voiced = voicings(doc);
    const Pins pins = generated(doc, BassPattern::Roots, {2});
    REQUIRE(pins.size() == 1);
    CHECK(pins[0].pitch == placeBass(voiced[1].front()));
    CHECK(voiced[1] == Ints{60, 65, 69});  // F voice-led after C is F/C
    CHECK(pins[0].pitch == 36);             // so its bass is C, not F's 29
}
