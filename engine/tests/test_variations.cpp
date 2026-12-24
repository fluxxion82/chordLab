// Section variations (plan 2026-12-17, Task 3): the pure `variations` module, D5-D12, and the worked examples.
#include "doctest.h"
#include "untouched_store.h"

#include "chordlab/chord.h"
#include "chordlab/compiler.h"
#include "chordlab/document.h"
#include "chordlab/harmony.h"
#include "chordlab/pitch.h"
#include "chordlab/presets.h"
#include "chordlab/scale.h"
#include "chordlab/suggest.h"
#include "chordlab/tracks.h"
#include "chordlab/variations.h"
#include "chordlab/voicing.h"

#include <algorithm>
#include <climits>
#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

using namespace chordlab;

namespace {

Key key(char letter, int alter, Mode mode) {
    return Key{Tonic{letter, alter}, mode};
}

const Key kCMajor = key('C', 0, Mode::Ionian);
const Key kAMinor = key('A', 0, Mode::Aeolian);
const Key kCMinor = key('C', 0, Mode::Aeolian);
const Key kDDorian = key('D', 0, Mode::Dorian);

/// A chord written as the plan writes it: a root ("C", "Db", "F#") then a suffix: "" major, "m" minor, "°" diminished,
/// "maj7", "maj9", or any other type id as it is ("7", "m7", "m7b5", "add9", "sus4", "5", ...).
Chord ch(std::string_view text) {
    static const std::map<char, int> kLetters{{'C', 0}, {'D', 2}, {'E', 4}, {'F', 5}, {'G', 7}, {'A', 9}, {'B', 11}};
    REQUIRE(!text.empty());
    int root = kLetters.at(text[0]);
    std::size_t i = 1;
    if (i < text.size() && (text[i] == 'b' || text[i] == '#')) {
        root += text[i] == 'b' ? -1 : 1;
        ++i;
    }
    std::string suffix(text.substr(i));
    std::string id;
    if (suffix.empty()) {
        id = "maj";
    } else if (suffix == "m") {
        id = "min";
    } else if (suffix == "\xC2\xB0") {  // °
        id = "dim";
    } else {
        id = suffix;
    }
    return Chord{pitchClassOf(root), &chordType(id)};
}

std::vector<Chord> chs(std::initializer_list<std::string_view> texts) {
    std::vector<Chord> out;
    for (std::string_view t : texts) {
        out.push_back(ch(t));
    }
    return out;
}

/// Source events: the chords at `beats` each, ids 1.., velocity 100, root position, not manual.
std::vector<ChordEvent> source(const std::vector<Chord>& chords, double beats = 4.0) {
    std::vector<ChordEvent> events;
    int id = 1;
    for (const Chord& c : chords) {
        events.push_back(ChordEvent{id++, c, beats, 100});
    }
    return events;
}

/// A chord as text for messages: the root's pitch class and the type id.
std::string text(const Chord& c) {
    return std::to_string(c.root) + ":" + c.type->id;
}

std::string text(const std::vector<Chord>& chords) {
    std::string out;
    for (const Chord& c : chords) {
        out += (out.empty() ? "" : " ") + text(c);
    }
    return out;
}

/// Each take's chords at positions [from, steps.size()), as text.
std::vector<std::string> tails(const std::vector<VariationTake>& takes, std::size_t from) {
    std::vector<std::string> out;
    for (const VariationTake& t : takes) {
        std::vector<Chord> tail;
        for (std::size_t i = from; i < t.steps.size(); ++i) {
            tail.push_back(t.steps[i].chord);
        }
        out.push_back(text(tail));
    }
    return out;
}

std::vector<std::string> expected(std::initializer_list<std::initializer_list<std::string_view>> rows) {
    std::vector<std::string> out;
    for (const auto& row : rows) {
        out.push_back(text(chs(row)));
    }
    return out;
}

std::vector<std::string> origins(const std::vector<VariationTake>& takes) {
    std::vector<std::string> out;
    for (const VariationTake& t : takes) {
        out.push_back(t.origin);
    }
    return out;
}

/// The takes of `kind` over `chords` (four beats each) in `k`, leading into `target` (the first chord by default: a
/// one-section document).
std::vector<VariationTake> takesOf(const Key& k, const std::vector<Chord>& chords, VariationKind kind,
                                   std::optional<Chord> target = std::nullopt, double beats = 4.0) {
    return variationTakes(k, source(chords, beats), target.value_or(chords.front()), kind);
}

/// The bass pitch class of `c` in inversion `i`.
int bassOf(const Chord& c, int i) {
    return voicing(c, i, 0).front() % 12;
}

}  // namespace

// --- The pool (D8) ------------------------------------------------------------------------------

TEST_CASE("variations pool: C major's reduced suggestion pool, in pool order") {
    const std::vector<PoolChord> pool = variationPool(kCMajor);
    using Q = ChordQuality;
    const std::vector<std::pair<int, Q>> want{
        {0, Q::Major},  {2, Q::Minor},  {4, Q::Minor},       {5, Q::Major},      {7, Q::Major},       {9, Q::Minor},
        {11, Q::Diminished},  // the seven diatonic triads
        {9, Q::Major},  {1, Q::Diminished}, {11, Q::Major}, {3, Q::Diminished}, {4, Q::Diminished}, {2, Q::Major},
        {6, Q::Diminished}, {4, Q::Major}, {8, Q::Diminished},  // the applied chords
        {1, Q::Major},  {3, Q::Major},  {8, Q::Major},       {10, Q::Major},  // the borrowed bII, bIII, bVI, bVII
    };
    REQUIRE(pool.size() == want.size());
    for (std::size_t i = 0; i < want.size(); ++i) {
        CAPTURE(i);
        CHECK(pool[i].root == want[i].first);
        CHECK(pool[i].quality == want[i].second);
    }
}

TEST_CASE("variations pool: each pair once, only major, minor and diminished, in every key") {
    for (int m = 0; m < kNumModes; ++m) {
        for (int tonic = 0; tonic < 12; ++tonic) {
            const char* names[] = {"C", "Db", "D", "Eb", "E", "F", "F#", "G", "Ab", "A", "Bb", "B"};
            const std::string name = names[tonic];
            const Key k{Tonic{name[0], name.size() > 1 ? (name[1] == 'b' ? -1 : 1) : 0}, static_cast<Mode>(m)};
            const std::vector<PoolChord> pool = variationPool(k);
            std::set<std::pair<int, int>> seen;
            for (const PoolChord& p : pool) {
                CHECK((p.quality == ChordQuality::Major || p.quality == ChordQuality::Minor ||
                       p.quality == ChordQuality::Diminished));
                CHECK(seen.insert({p.root, static_cast<int>(p.quality)}).second);
            }
            // the seven diatonic roots are always there
            for (int d = 0; d < 7; ++d) {
                const PitchClass root = diatonicTriad(k, d).root;
                bool found = false;
                for (const PoolChord& p : pool) {
                    found = found || p.root == root;
                }
                CHECK(found);
            }
        }
    }
}

// --- Levels, qualities and recolouring (D5, D6) ----------------------------------------------

TEST_CASE("variations: the colour level and raw quality of all 39 types") {
    using L = ColourLevel;
    using Q = ChordQuality;
    const std::map<std::string, std::pair<L, Q>> want{
        {"5", {L::Power, Q::Power}},           {"maj", {L::Triad, Q::Major}},
        {"min", {L::Triad, Q::Minor}},         {"dim", {L::Triad, Q::Diminished}},
        {"aug", {L::Triad, Q::Augmented}},     {"sus2", {L::Sus, Q::Suspended}},
        {"sus4", {L::Sus, Q::Suspended}},      {"6", {L::Sixth, Q::Major}},
        {"m6", {L::Sixth, Q::Minor}},          {"maj7", {L::Seventh, Q::Major}},
        {"7", {L::Seventh, Q::Dominant}},      {"m7", {L::Seventh, Q::Minor}},
        {"m7b5", {L::Seventh, Q::Diminished}}, {"dim7", {L::Seventh, Q::Diminished}},
        {"mMaj7", {L::Seventh, Q::Minor}},     {"augMaj7", {L::Seventh, Q::Augmented}},
        {"add9", {L::Added, Q::Major}},        {"madd9", {L::Added, Q::Minor}},
        {"9", {L::Extended, Q::Dominant}},     {"maj9", {L::Extended, Q::Major}},
        {"m9", {L::Extended, Q::Minor}},       {"69", {L::Extended, Q::Major}},
        {"7sus4", {L::Seventh, Q::Suspended}}, {"maj7#11", {L::Extended, Q::Major}},
        {"mMaj9", {L::Extended, Q::Minor}},    {"7#11", {L::Extended, Q::Dominant}},
        {"11", {L::Extended, Q::Suspended}},   {"m11", {L::Extended, Q::Minor}},
        {"13", {L::Extended, Q::Dominant}},    {"maj13", {L::Extended, Q::Major}},
        {"m13", {L::Extended, Q::Minor}},      {"13sus4", {L::Extended, Q::Suspended}},
        {"7b5", {L::Seventh, Q::Dominant}},    {"7#5", {L::Seventh, Q::Dominant}},
        {"7b9", {L::Extended, Q::Dominant}},   {"7#9", {L::Extended, Q::Dominant}},
        {"7b13", {L::Extended, Q::Dominant}},  {"7#5b9", {L::Extended, Q::Dominant}},
        {"7#5#9", {L::Extended, Q::Dominant}},
    };
    REQUIRE(allChordTypes().size() == 39);
    REQUIRE(want.size() == 39);
    for (const ChordType& t : allChordTypes()) {
        CAPTURE(t.id);
        const auto& w = want.at(t.id);
        CHECK(colourLevel(t) == w.first);
        CHECK(rawQuality(t) == w.second);
    }
}

TEST_CASE("variations: colour level and raw quality of a copied type, not the dictionary's entry") {
    // The helpers take a ChordType, not a Chord, so a copy is a fair argument: its facts come from the copy itself.
    std::vector<ChordType> copies(allChordTypes().begin(), allChordTypes().end());
    std::reverse(copies.begin(), copies.end());  // so a position in the copy never lines up with the dictionary's
    for (const ChordType& copy : copies) {
        CAPTURE(copy.id);
        const ChordType& entry = chordType(copy.id);
        CHECK(colourLevel(copy) == colourLevel(entry));
        CHECK(rawQuality(copy) == rawQuality(entry));
    }
    const ChordType maj7 = chordType("maj7");
    CHECK(colourLevel(maj7) == ColourLevel::Seventh);
    CHECK(rawQuality(maj7) == ChordQuality::Major);
}

TEST_CASE("variations: core quality reads dominants as major and power and sus chords from the key") {
    CHECK(coreQuality(ch("G7"), kCMajor) == ChordQuality::Major);
    CHECK(coreQuality(ch("G7#5#9"), kCMajor) == ChordQuality::Major);
    CHECK(coreQuality(ch("D5"), kCMajor) == ChordQuality::Minor);       // ii
    CHECK(coreQuality(ch("B5"), kCMajor) == ChordQuality::Diminished);  // vii°
    CHECK(coreQuality(ch("Gsus4"), kCMajor) == ChordQuality::Major);
    CHECK(coreQuality(ch("Eb5"), kCMinor) == ChordQuality::Major);      // bIII in minor
    CHECK(coreQuality(ch("Db5"), kCMajor) == ChordQuality::Major);      // outside the scale
    CHECK(coreQuality(ch("Dm7b5"), kCMajor) == ChordQuality::Diminished);
    CHECK(coreQuality(ch("Caug"), kCMajor) == ChordQuality::Augmented);
}

TEST_CASE("variations: D6, cell by cell") {
    using L = ColourLevel;
    using Q = ChordQuality;
    const L levels[] = {L::Triad, L::Sixth, L::Added, L::Seventh, L::Extended, L::Sus, L::Power};
    // Each cell's candidate list; with a chromatic key every type ties on foreign notes, so the first wins.
    const std::map<Q, std::vector<std::vector<std::string>>> table{
        {Q::Major, {{"maj"}, {"6"}, {"add9"}, {"maj7", "7"}, {"maj9", "9"}, {"sus4", "sus2"}, {"5"}}},
        {Q::Minor, {{"min"}, {"m6"}, {"madd9"}, {"m7"}, {"m9", "m11"}, {"sus4", "sus2"}, {"5"}}},
        {Q::Diminished, {{"dim"}, {"dim"}, {"dim"}, {"m7b5", "dim7"}, {"m7b5", "dim7"}, {"dim"}, {"dim"}}},
        {Q::Augmented, {{"aug"}, {"aug"}, {"aug"}, {"7#5", "augMaj7"}, {"7#5", "augMaj7"}, {"aug"}, {"aug"}}},
        {Q::Suspended,
         {{"sus4", "sus2"}, {"sus4", "sus2"}, {"sus4", "sus2"}, {"7sus4"}, {"13sus4", "11"}, {"sus4", "sus2"}, {"5"}}},
        {Q::Power, {{"5"}, {"5"}, {"5"}, {"5"}, {"5"}, {"5"}, {"5"}}},
    };
    for (const auto& entry : table) {
        const ChordQuality quality = entry.first;
        const auto& row = entry.second;
        for (std::size_t l = 0; l < 7; ++l) {
            CAPTURE(static_cast<int>(quality));
            CAPTURE(l);
            const std::vector<std::string>& cell = row[l];
            // Over every root of C major: the listed type with the fewest notes outside the key, the first on a tie.
            for (int root = 0; root < 12; ++root) {
                const Chord got = recolour(root, quality, levels[l], kCMajor, false);
                CHECK(got.root == root);
                bool listed = false;
                for (const std::string& id : cell) {
                    listed = listed || std::string(got.type->id) == id;
                }
                CHECK(listed);
                // the fewest foreign notes, the first on a tie
                int best = 99;
                std::string bestId;
                for (const std::string& id : cell) {
                    int foreign = 0;
                    for (PitchClass pc : pitchClasses(Chord{root, &chordType(id)})) {
                        foreign += inScale(pc, 0, Mode::Ionian) ? 0 : 1;
                    }
                    if (foreign < best) {
                        best = foreign;
                        bestId = id;
                    }
                }
                CHECK(std::string(got.type->id) == bestId);
            }
        }
    }
    SUBCASE("dominant: major without keepDominant, the dominant row with it") {
        const std::vector<std::string> dominantRow{"7", "7", "7", "7", "9", "7", "7"};
        for (std::size_t l = 0; l < 7; ++l) {
            CHECK(std::string(recolour(7, Q::Dominant, levels[l], kCMajor, true).type->id) == dominantRow[l]);
            CHECK(recolour(7, Q::Dominant, levels[l], kCMajor, false) == recolour(7, Q::Major, levels[l], kCMajor, false));
        }
    }
    SUBCASE("the examples D6 gives") {
        CHECK(recolour(7, Q::Major, L::Seventh, kCMajor, false) == ch("G7"));   // Gmaj7 has F#
        CHECK(recolour(9, Q::Major, L::Seventh, kCMajor, false) == ch("A7"));   // V7/ii: Amaj7 has two foreign notes
        CHECK(recolour(0, Q::Major, L::Seventh, kCMajor, false) == ch("Cmaj7"));
    }
}

// --- Worked examples (pinned) ------------------------------------------------------------------

TEST_CASE("variations worked example: C major, C Am F G") {
    const std::vector<Chord> chords = chs({"C", "Am", "F", "G"});
    SUBCASE("Different ending: all rules; Doo-wop gives G, the source") {
        const auto takes = takesOf(kCMajor, chords, VariationKind::Ending);
        CHECK(tails(takes, 3) == expected({{"Am"}, {"Db"}, {"Dm"}, {"Bb"}, {"A"}, {"Ab"}}));
        CHECK(origins(takes) == std::vector<std::string>(6, "rule"));
        for (const VariationTake& t : takes) {
            CHECK(text({t.steps[0].chord, t.steps[1].chord, t.steps[2].chord}) == text(chs({"C", "Am", "F"})));
        }
    }
    SUBCASE("Turnaround") {
        const auto takes = takesOf(kCMajor, chords, VariationKind::Turnaround);
        CHECK(tails(takes, 2) ==
              expected({{"C7", "G7"}, {"Dm", "G7"}, {"C", "G"}, {"Fm", "G7"}, {"Ab", "Bb"}, {"Dm", "Db7"}}));
        CHECK(origins(takes) ==
              std::vector<std::string>{"blues-12", "i-vi-ii-v", "folk-i-iv-i-v", "rule", "rule", "rule"});
    }
    SUBCASE("New second half") {
        const auto takes = takesOf(kCMajor, chords, VariationKind::SecondHalf);
        CHECK(tails(takes, 2) == expected({{"Dm", "G"}, {"F", "Am"}, {"C", "G"}, {"Em", "G"}, {"E", "G"}, {"D", "G"}}));
        CHECK(origins(takes) == std::vector<std::string>{"i-vi-ii-v", "rule", "rule", "rule", "rule", "rule"});
    }
    SUBCASE("New colour: plain triads is skipped") {
        const auto takes = takesOf(kCMajor, chords, VariationKind::Colour);
        CHECK(tails(takes, 0) == expected({{"Cmaj7", "Am7", "Fmaj7", "G7"},
                                           {"Cadd9", "Amadd9", "Fadd9", "Gadd9"},
                                           {"Csus4", "Asus4", "Fsus2", "Gsus4"},
                                           {"Cmaj9", "Am9", "Fmaj9", "G9"},
                                           {"C", "Am", "F", "G"}}));
        CHECK(origins(takes) == std::vector<std::string>{"sevenths", "add9", "sus", "extensions", "smoothBass"});
        const VariationTake& smooth = takes.back();
        REQUIRE(smooth.steps[0].inversion.has_value());  // the first keeps its stored inversion, pinned
        CHECK(*smooth.steps[0].inversion == 0);
        REQUIRE(smooth.steps[1].inversion.has_value());
        CHECK(bassOf(ch("Am"), *smooth.steps[1].inversion) == 0);  // Am/C
        CHECK(bassOf(ch("F"), *smooth.steps[2].inversion) == 0);   // F/C
        CHECK(bassOf(ch("G"), *smooth.steps[3].inversion) == 11);  // G/B
        const auto stored = variationStoredSteps(source(chords), smooth);
        CHECK(stored[0].manualVoicing);
        CHECK(stored[0].inversion == 0);
        CHECK(stored[1].manualVoicing);
        CHECK(stored[3].manualVoicing);
        CHECK(stored[3].inversion == 1);
    }
    SUBCASE("Half and Double time: lengths 8 and 2") {
        const auto half = takesOf(kCMajor, chords, VariationKind::HalfTime);
        const auto dbl = takesOf(kCMajor, chords, VariationKind::DoubleTime);
        REQUIRE(half.size() == 1);
        REQUIRE(dbl.size() == 1);
        CHECK(half[0].lengthFactor == 2.0);
        CHECK(dbl[0].lengthFactor == 0.5);
        for (const auto& s : variationStoredSteps(source(chords), half[0])) {
            CHECK(s.lengthBeats == 8.0);
            CHECK_FALSE(s.harmonicChange);
        }
        for (const auto& s : variationStoredSteps(source(chords), dbl[0])) {
            CHECK(s.lengthBeats == 2.0);
        }
    }
}

TEST_CASE("variations worked example: A minor, Am F C G") {
    const std::vector<Chord> chords = chs({"Am", "F", "C", "G"});
    CHECK(tails(takesOf(kAMinor, chords, VariationKind::Ending), 3) ==
          expected({{"Em"}, {"F"}, {"E\xC2\xB0"}, {"Dm"}, {"C#\xC2\xB0"}, {"Bb"}}));
    const auto turnaround = takesOf(kAMinor, chords, VariationKind::Turnaround);
    CHECK(tails(turnaround, 2) ==
          expected({{"Dm", "G7"}, {"B\xC2\xB0", "E7"}, {"F", "E7"}, {"Bm", "E7"}, {"Dm", "E7"}, {"F", "G"}}));
    CHECK(origins(turnaround) ==
          std::vector<std::string>{"deep-elevens", "late-night", "organ-house", "rule", "rule", "rule"});
    const auto second = takesOf(kAMinor, chords, VariationKind::SecondHalf);
    CHECK(tails(second, 2) == expected({{"Dm", "G"}, {"G", "Em"}, {"Dm", "Gm"}, {"Am", "F"}, {"Dm", "Bb"}, {"C", "Em"}}));
    CHECK(origins(second) ==
          std::vector<std::string>{"deep-elevens", "detroit-strings", "rave-stabs", "rule", "rule", "rule"});
    const auto colour = takesOf(kAMinor, chords, VariationKind::Colour);
    REQUIRE(colour.size() == 5);
    CHECK(tails(colour, 0) == expected({{"Am7", "Fmaj7", "Cmaj7", "G7"},
                                        {"Amadd9", "Fadd9", "Cadd9", "Gadd9"},
                                        {"Asus4", "Fsus2", "Csus4", "Gsus4"},
                                        {"Am9", "Fmaj9", "Cmaj9", "G9"},
                                        {"Am", "F", "C", "G"}}));
    const VariationTake& smooth = colour.back();
    CHECK(bassOf(ch("F"), *smooth.steps[1].inversion) == 9);  // F/A
    CHECK(bassOf(ch("C"), *smooth.steps[2].inversion) == 7);  // C/G
    CHECK(bassOf(ch("G"), *smooth.steps[3].inversion) == 7);  // G
}

TEST_CASE("variations worked example: C minor, Cm7 Fm7 Gm7 Fm7") {
    const std::vector<Chord> chords = chs({"Cm7", "Fm7", "Gm7", "Fm7"});
    CHECK(tails(takesOf(kCMinor, chords, VariationKind::Ending), 3) ==
          expected({{"Bb7"}, {"Ebmaj7"}, {"F7"}, {"Em7b5"}, {"Dbmaj7"}, {"Dm7b5"}}));
    const auto turnaround = takesOf(kCMinor, chords, VariationKind::Turnaround);
    CHECK(tails(turnaround, 2) == expected({{"Fm7", "Bb7"},
                                            {"Dm7b5", "G7"},
                                            {"Abmaj7", "G7"},
                                            {"Dm7", "G7"},
                                            {"Fm7", "G7"},
                                            {"Abmaj7", "Bb7"}}));
    CHECK(origins(turnaround) ==
          std::vector<std::string>{"deep-elevens", "late-night", "organ-house", "rule", "rule", "rule"});
    const auto second = takesOf(kCMinor, chords, VariationKind::SecondHalf);
    CHECK(tails(second, 2) == expected({{"Dm7b5", "G7"},
                                        {"Ebmaj7", "Abmaj7"},
                                        {"C7", "C7"},
                                        {"Bb7", "Gm7"},
                                        {"Abmaj7", "Fm7"},
                                        {"Cm7", "Fm7"}}));
    CHECK(origins(second) == std::vector<std::string>{"late-night", "grunge", "blues-quick", "rule", "rule", "rule"});
    const auto colour = takesOf(kCMinor, chords, VariationKind::Colour);
    CHECK(tails(colour, 0) == expected({{"Cmadd9", "Fmadd9", "Gm7", "Fmadd9"},
                                        {"Csus4", "Fsus4", "Gsus4", "Fsus4"},
                                        {"Cm9", "Fm9", "Gm11", "Fm9"},
                                        {"Cm", "Fm", "Gm", "Fm"},
                                        {"Cm7", "Fm7", "Gm7", "Fm7"}}));
    CHECK(origins(colour) == std::vector<std::string>{"add9", "sus", "extensions", "triads", "smoothBass"});
    const VariationTake& smooth = colour.back();
    CHECK(bassOf(ch("Fm7"), *smooth.steps[1].inversion) == 0);   // Fm7/C
    CHECK(bassOf(ch("Gm7"), *smooth.steps[2].inversion) == 10);  // Gm7/Bb
    CHECK(bassOf(ch("Fm7"), *smooth.steps[3].inversion) == 8);   // Fm7/Ab
}

TEST_CASE("variations worked example: D Dorian, Dm7 G7") {
    const std::vector<Chord> chords = chs({"Dm7", "G7"});
    const auto six = expected({{"Fmaj7"}, {"Am7"}, {"Bm7b5"}, {"Bbmaj7"}, {"Cmaj7"}, {"Em7"}});
    CHECK(tails(takesOf(kDDorian, chords, VariationKind::Ending), 1) == six);
    CHECK(tails(takesOf(kDDorian, chords, VariationKind::SecondHalf), 1) == six);  // h = 1: rules only
    const auto turnaround = takesOf(kDDorian, chords, VariationKind::Turnaround);
    CHECK(tails(turnaround, 1) == expected({{"C7"}, {"A7"}, {"Eb7"}, {"Cmaj7"}}));
    CHECK(origins(turnaround) == std::vector<std::string>{"deep-elevens", "late-night", "acid-sharp-nine", "rule"});
    const auto colour = takesOf(kDDorian, chords, VariationKind::Colour);
    CHECK(tails(colour, 0) ==
          expected({{"Dmadd9", "Gadd9"}, {"Dsus4", "Gsus4"}, {"Dm9", "G9"}, {"Dm", "G"}, {"Dm7", "G7"}}));
    CHECK(bassOf(ch("G7"), *colour.back().steps[1].inversion) == 2);  // G7/D
}

TEST_CASE("variations worked example: one chord, C in C major") {
    const std::vector<ChordEvent> one = source(chs({"C"}));
    for (VariationKind k : {VariationKind::Ending, VariationKind::Turnaround, VariationKind::SecondHalf}) {
        CHECK(variationBlock(kCMajor, one, k) == std::optional<std::string>("needs two chords"));
        CHECK(variationTakes(kCMajor, one, ch("C"), k).empty());
    }
    const auto colour = variationTakes(kCMajor, one, ch("C"), VariationKind::Colour);
    CHECK(tails(colour, 0) == expected({{"Cmaj7"}, {"Cadd9"}, {"Csus4"}, {"Cmaj9"}}));  // smooth bass skipped
    CHECK(variationBlock(kCMajor, one, VariationKind::Colour) == std::nullopt);
}

TEST_CASE("variations worked example: 6/8 in C major, C Am at 3 beats") {
    const std::vector<Chord> chords = chs({"C", "Am"});
    const auto takes = takesOf(kCMajor, chords, VariationKind::Ending, std::nullopt, 3.0);
    CHECK(tails(takes, 1) == expected({{"G"}, {"Em"}, {"F"}, {"E"}, {"C#\xC2\xB0"}, {"E\xC2\xB0"}}));
    std::vector<int> scores;
    const auto ranked =
        rankedVariationCandidates(kCMajor, ch("C"), ColourLevel::Triad, ch("C"), ch("Am"), &scores);
    REQUIRE(ranked.size() >= 6);
    CHECK(std::vector<int>(scores.begin(), scores.begin() + 6) == std::vector<int>{35, 26, 22, 8, 6, 6});
    for (const VariationTake& t : takes) {
        for (const auto& s : variationStoredSteps(source(chords, 3.0), t)) {
            CHECK(s.lengthBeats == 3.0);
        }
    }
    const auto half = takesOf(kCMajor, chords, VariationKind::HalfTime, std::nullopt, 3.0);
    const auto dbl = takesOf(kCMajor, chords, VariationKind::DoubleTime, std::nullopt, 3.0);
    CHECK(variationStoredSteps(source(chords, 3.0), half.at(0)).at(1).lengthBeats == 6.0);
    CHECK(variationStoredSteps(source(chords, 3.0), dbl.at(0)).at(1).lengthBeats == 1.5);
}

TEST_CASE("variations worked example: the target matters (Q6), Verse C Am F G leading into F") {
    const auto takes = takesOf(kCMajor, chs({"C", "Am", "F", "G"}), VariationKind::Turnaround, ch("F"));
    CHECK(tails(takes, 2) ==
          expected({{"Am", "C"}, {"Am", "C7"}, {"Gm", "C7"}, {"Bbm", "C7"}, {"Db", "Eb"}, {"Gm", "F#7"}}));
    CHECK(origins(takes) ==
          std::vector<std::string>{"filter-house", "smooth-seven", "rule", "rule", "rule", "rule"});
}

// --- Rules and properties ---------------------------------------------------------------------------

TEST_CASE("variations: deterministic, and the cache gives what the uncached functions give") {
    const std::vector<ChordEvent> src = source(chs({"C", "Am", "F", "G"}));
    VariationCache cache(kCMajor);
    for (int k = 0; k < kNumVariationKinds; ++k) {
        const auto kind = static_cast<VariationKind>(k);
        const auto a = variationTakes(kCMajor, src, ch("C"), kind);
        const auto b = variationTakes(kCMajor, src, ch("C"), kind);
        const auto c = cache.takes(src, ch("C"), kind);
        CHECK(tails(a, 0) == tails(b, 0));
        CHECK(tails(a, 0) == tails(c, 0));
        CHECK(origins(a) == origins(c));
        CHECK(cache.takeCount(1, src, ch("C"), kind) == static_cast<int>(a.size()));
    }
}

TEST_CASE("variations: exact ties fall to pool order") {
    // Over every pool chord as `prev` and every level, candidates with equal score and equal cost keep pool order.
    VariationCache cache(kCMajor);
    std::vector<Chord> poolAtTriad;
    for (const PoolChord& p : variationPool(kCMajor)) {
        const Chord c = recolour(p.root, p.quality, ColourLevel::Triad, kCMajor, false);
        bool seen = false;
        for (const Chord& d : poolAtTriad) {
            seen = seen || d == c;
        }
        if (!seen) {
            poolAtTriad.push_back(c);
        }
    }
    const auto poolIndex = [&](const Chord& c) {
        for (std::size_t i = 0; i < poolAtTriad.size(); ++i) {
            if (poolAtTriad[i] == c) {
                return static_cast<int>(i);
            }
        }
        return -1;
    };
    int ties = 0;
    for (const Chord& prev : poolAtTriad) {
        std::vector<int> scores;
        const auto ranked = rankedVariationCandidates(kCMajor, prev, ColourLevel::Triad, std::nullopt, std::nullopt,
                                                      &scores);
        for (std::size_t i = 1; i < ranked.size(); ++i) {
            if (scores[i] == scores[i - 1] && cache.cost(prev, ranked[i]) == cache.cost(prev, ranked[i - 1])) {
                ++ties;
                CHECK(poolIndex(ranked[i - 1]) < poolIndex(ranked[i]));
            }
        }
    }
    CHECK(ties > 0);  // the case occurs
}

TEST_CASE("variations: the cost of unequal chord sizes keeps chord order (D19)") {
    VariationCache cache(kCMajor);
    VariationCache uncached(kCMajor, false);
    // C6 and Am7 share a pitch-class set, yet cost 4 and 7 into Cmaj9
    CHECK(cache.cost(ch("C6"), ch("Cmaj9")) == 4);
    CHECK(cache.cost(ch("Am7"), ch("Cmaj9")) == 7);
    CHECK(uncached.cost(ch("C6"), ch("Cmaj9")) == 4);
    CHECK(uncached.cost(ch("Am7"), ch("Cmaj9")) == 7);
    CHECK(cache.cost(ch("Cmaj9"), ch("C6")) == pcVoiceLeadingCost(pitchClasses(ch("Cmaj9")), pitchClasses(ch("C6"))));
}

TEST_CASE("variations: odd-length chains, n = 3 and n = 5") {
    for (const auto& chords : {chs({"C", "F", "G"}), chs({"C", "Am", "Dm", "G", "Em"})}) {
        const std::size_t n = chords.size();
        const std::size_t h = std::max<std::size_t>(1, n / 2);
        const auto takes = takesOf(kCMajor, chords, VariationKind::SecondHalf);
        CHECK(takes.size() >= 1);
        CHECK(takes.size() <= 6);
        for (const VariationTake& t : takes) {
            REQUIRE(t.steps.size() == n);
            for (std::size_t i = 0; i < h; ++i) {
                CHECK(t.steps[i].chord == chords[i]);
            }
        }
        const auto turnaround = takesOf(kCMajor, chords, VariationKind::Turnaround);
        for (const VariationTake& t : turnaround) {
            const std::size_t k = n >= 4 ? 2 : 1;
            for (std::size_t i = 0; i + k < n; ++i) {
                CHECK(t.steps[i].chord == chords[i]);
            }
        }
    }
}

TEST_CASE("variations: an 8-chord section matches a 4-step preset played twice") {
    // C G Am F C G Am Dm: Axis (I V vi IV) matches the first seven roots looped and lends its F.
    const auto takes = takesOf(kCMajor, chs({"C", "G", "Am", "F", "C", "G", "Am", "Dm"}), VariationKind::Ending);
    bool axis = false;
    for (const VariationTake& t : takes) {
        if (t.origin == "axis") {
            axis = true;
            CHECK(t.steps[7].chord == ch("F"));
        }
    }
    CHECK(axis);
}

TEST_CASE("variations: altered dominants stay dominants in Turnaround") {
    // Dm9 G9 in D Dorian at Extended level: the presets' dominants come back as ninths, not major ninths.
    const auto takes = takesOf(kDDorian, chs({"Dm9", "G9"}), VariationKind::Turnaround);
    REQUIRE(takes.size() >= 3);
    CHECK(tails(takes, 1).at(0) == text(chs({"C9"})));  // deep-elevens' bVII13
    CHECK(tails(takes, 1).at(1) == text(chs({"A9"})));  // late-night's V7#5#9
    CHECK(tails(takes, 1).at(2) == text(chs({"Eb9"})));  // acid-sharp-nine's bII7#9
}

TEST_CASE("variations: harmonic minor, melodic minor and Locrian give valid, deterministic takes") {
    const std::pair<Key, std::vector<Chord>> cases[] = {
        {key('A', 0, Mode::HarmonicMinor), chs({"Am", "Dm", "E7", "Am"})},
        {key('C', 0, Mode::MelodicMinor), chs({"CmMaj7", "Dm7", "G7", "Cm6"})},
        {key('B', 0, Mode::Locrian), chs({"B\xC2\xB0", "C", "Am", "G"})},
    };
    for (const auto& [k, chords] : cases) {
        for (int kk = 0; kk < kNumVariationKinds; ++kk) {
            const auto kind = static_cast<VariationKind>(kk);
            CAPTURE(kk);
            const auto a = takesOf(k, chords, kind);
            const auto b = takesOf(k, chords, kind);
            CHECK(a.size() >= 1);
            CHECK(a.size() <= 6);
            CHECK(tails(a, 0) == tails(b, 0));
            for (const VariationTake& t : a) {
                REQUIRE(t.steps.size() == chords.size());
                for (const VariationStep& s : t.steps) {
                    CHECK(s.chord.type != nullptr);
                    CHECK(s.chord.root >= 0);
                    CHECK(s.chord.root < 12);
                }
            }
        }
    }
}

TEST_CASE("variations: the three predicates (D11)") {
    const std::vector<ChordEvent> src = source(chs({"C", "Am", "F", "G"}));
    SUBCASE("pace takes are never source-equal: their lengths differ") {
        for (VariationKind k : {VariationKind::HalfTime, VariationKind::DoubleTime}) {
            const auto takes = variationTakes(kCMajor, src, ch("C"), k);
            REQUIRE(takes.size() == 1);
            const auto stored = variationStoredSteps(src, takes[0]);
            for (std::size_t i = 0; i < src.size(); ++i) {
                CHECK_FALSE(stored[i].harmonicChange);  // the notes stay
                CHECK(stored[i].lengthBeats != src[i].lengthBeats);
            }
        }
    }
    SUBCASE("smooth bass is source-unequal through its inversions, never through the flag alone") {
        std::vector<ChordEvent> already = src;
        already[1].inversion = 1;  // Am/C
        already[2].inversion = 2;  // F/C
        already[3].inversion = 1;  // G/B, none of them manual
        const auto takes = variationTakes(kCMajor, already, ch("C"), VariationKind::Colour);
        for (const VariationTake& t : takes) {
            CHECK(t.origin != "smoothBass");
        }
        const auto withSmooth = variationTakes(kCMajor, src, ch("C"), VariationKind::Colour);
        CHECK(withSmooth.back().origin == "smoothBass");
        const auto stored = variationStoredSteps(src, withSmooth.back());
        for (const auto& s : stored) {
            CHECK_FALSE(s.harmonicChange);
        }
    }
    SUBCASE("a chord change is a harmonic change; equal chords are not") {
        const auto takes = variationTakes(kCMajor, src, ch("C"), VariationKind::Ending);
        const auto stored = variationStoredSteps(src, takes.front());
        CHECK_FALSE(stored[0].harmonicChange);
        CHECK(stored[3].harmonicChange);
        CHECK(stored[3].inversion == 0);
        CHECK(stored[3].lengthBeats == 4.0);
    }
}

TEST_CASE("variation stored steps: a kept chord's moves count in the comparison") {
    const VariationStoredStep still{ch("C9"), 4.0, 100, 0, 0, true, false};
    CHECK(still == VariationStoredStep{ch("C9"), 4.0, 100, 0, 0, true, false});
    for (std::size_t tone = 0; tone < still.toneMoves.size(); ++tone) {
        CAPTURE(tone);
        VariationStoredStep moved = still;
        moved.toneMoves[tone] = 1;
        CHECK(moved != still);
        CHECK_FALSE(moved == still);
    }
}

TEST_CASE("variations: C Phrygian C5 Db5, Different ending ranks exactly nine candidates (D12)") {
    const Key phrygian = key('C', 0, Mode::Phrygian);
    const auto ranked =
        rankedVariationCandidates(phrygian, ch("C5"), ColourLevel::Power, ch("C5"), ch("Db5"));
    CHECK(ranked.size() == 9);
    std::set<std::string> got;
    for (const Chord& c : ranked) {
        got.insert(text(c));
    }
    std::set<std::string> want;
    for (const Chord& c : chs({"Eb5", "F5", "Ab5", "Bb5", "G\xC2\xB0", "C\xC2\xB0", "D\xC2\xB0", "E\xC2\xB0",
                               "A\xC2\xB0"})) {
        want.insert(text(c));
    }
    CHECK(got == want);
    CHECK(takesOf(phrygian, chs({"C5", "Db5"}), VariationKind::Ending).size() == 6);
}

TEST_CASE("variations property: every preset in C in all nine modes, every slice of 2-8 chords") {
    // Failures are collected rather than checked one by one: the property runs some 40,000 kind-and-slice pairs.
    std::vector<std::string> failures;
    const auto fail = [&](const std::string& what, const Key& k, const std::vector<Chord>& slice, VariationKind kind) {
        if (failures.size() < 20) {
            failures.push_back(what + " in mode " + std::to_string(static_cast<int>(k.mode)) + ", " +
                               variationKindName(kind) + ": " + text(slice));
        }
    };
    int slices = 0;
    for (int m = 0; m < kNumModes; ++m) {
        const Key k{Tonic{'C', 0}, static_cast<Mode>(m)};
        VariationCache cache(k);
        std::set<std::string> done;  // presets share slices; each distinct one once
        for (const Preset& preset : allPresets()) {
            std::vector<Chord> looped;
            const auto resolved = resolvePreset(preset, k);
            for (std::size_t i = 0; i < resolved.size() + 8; ++i) {
                looped.push_back(resolved[i % resolved.size()].first);
            }
            for (std::size_t start = 0; start < resolved.size(); ++start) {
                for (std::size_t len = 2; len <= 8; ++len) {
                    const std::vector<Chord> slice(looped.begin() + static_cast<std::ptrdiff_t>(start),
                                                   looped.begin() + static_cast<std::ptrdiff_t>(start + len));
                    if (!done.insert(text(slice)).second) {
                        continue;
                    }
                    const std::vector<ChordEvent> src = source(slice);
                    std::vector<VariationStoredStep> asSource;
                    for (const ChordEvent& e : src) {
                        asSource.push_back(VariationStoredStep{e.chord, e.lengthBeats, e.velocity, e.inversion,
                                                               e.octave, e.manualVoicing, false});
                    }
                    ++slices;
                    for (int kk = 0; kk < kNumVariationKinds; ++kk) {
                        const auto kind = static_cast<VariationKind>(kk);
                        const auto takes = cache.takes(src, slice.front(), kind);
                        const bool blocked = variationBlock(k, src, kind).has_value();
                        if (blocked) {
                            if (kind == VariationKind::Ending || kind == VariationKind::Turnaround ||
                                kind == VariationKind::SecondHalf) {
                                fail("blocked", k, slice, kind);
                            }
                            if (!takes.empty()) {
                                fail("takes while blocked", k, slice, kind);
                            }
                            continue;
                        }
                        if (takes.empty() || takes.size() > 6) {
                            fail("take count " + std::to_string(takes.size()), k, slice, kind);
                        }
                        std::vector<std::vector<VariationStoredStep>> seen;
                        for (const VariationTake& t : takes) {
                            const auto stored = variationStoredSteps(src, t);
                            if (stored == asSource) {
                                fail("source-equal take " + t.origin, k, slice, kind);
                            }
                            if (std::find(seen.begin(), seen.end(), stored) != seen.end()) {
                                fail("duplicate take " + t.origin, k, slice, kind);
                            }
                            seen.push_back(stored);
                            if (kind != VariationKind::HalfTime && kind != VariationKind::DoubleTime) {
                                for (std::size_t i = 0; i < src.size(); ++i) {
                                    if (stored[i].lengthBeats != src[i].lengthBeats) {
                                        fail("length changed by " + t.origin, k, slice, kind);
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }
    }
    CHECK(failures == std::vector<std::string>{});
    CHECK(slices > 1000);
    MESSAGE("distinct slices: " << slices);
}

TEST_CASE("variations: availability's four reasons") {
    const std::vector<ChordEvent> one = source(chs({"C"}));
    CHECK(variationBlock(kCMajor, one, VariationKind::Ending) == std::optional<std::string>("needs two chords"));
    CHECK(variationBlock(kCMajor, one, VariationKind::Turnaround) == std::optional<std::string>("needs two chords"));
    CHECK(variationBlock(kCMajor, one, VariationKind::SecondHalf) == std::optional<std::string>("needs two chords"));
    // New colour: every recipe changes nothing. A power chord stays a power chord under every recipe but add9 and sus,
    // which leave it alone too (they take only major and minor chords), and smooth bass has no later chord.
    const std::vector<ChordEvent> power = source(chs({"C5"}));
    CHECK(variationBlock(kCMajor, power, VariationKind::Colour) == std::optional<std::string>("no take fits"));
    CHECK(variationTakes(kCMajor, power, ch("C5"), VariationKind::Colour).empty());
    std::vector<ChordEvent> shortChord = source(chs({"C", "F"}));
    shortChord[1].lengthBeats = 0.25;
    CHECK(variationBlock(kCMajor, shortChord, VariationKind::DoubleTime) ==
          std::optional<std::string>("a chord would be shorter than a quarter beat"));
    shortChord[1].lengthBeats = 0.5;
    CHECK(variationBlock(kCMajor, shortChord, VariationKind::DoubleTime) == std::nullopt);
    std::vector<ChordEvent> longChord = source(chs({"C", "F"}));
    longChord[0].lengthBeats = 32.25;
    CHECK(variationBlock(kCMajor, longChord, VariationKind::HalfTime) ==
          std::optional<std::string>("a chord would be longer than 64 beats"));
    longChord[0].lengthBeats = 32.0;
    CHECK(variationBlock(kCMajor, longChord, VariationKind::HalfTime) == std::nullopt);
    for (int kk = 0; kk < kNumVariationKinds; ++kk) {
        CHECK(variationBlock(kCMajor, source(chs({"C", "Am", "F", "G"})), static_cast<VariationKind>(kk)) ==
              std::nullopt);
    }
}

// --- Task 4: chords, notes, names (D11, D13, D14) -------------------------------------------------

namespace {

TrackNote note(int id, int pitch, int anchor, std::int32_t offset, std::int32_t length, int velocity = 100) {
    return TrackNote{id, pitch, anchor, offset, length, velocity};
}

/// "Chorus" `C Am F G` at 4 beats (ids 1-4) in C major, with a Bass and a Lead track.
Document chorusDoc() {
    Document doc;
    const std::vector<Chord> chords = chs({"C", "Am", "F", "G"});
    for (std::size_t i = 0; i < chords.size(); ++i) {
        doc.events.push_back(ChordEvent{static_cast<int>(i) + 1, chords[i], 4.0, 100});
    }
    doc.sections.push_back(Section{1, "Chorus", 0, 0});
    Track bass{1, "Bass", TrackRole::Bass};
    bass.notes = {note(1, 36, 1, 0, 480), note(2, 40, 1, 479, 480, 90), note(3, 43, 1, 3840, 480, 80),
                  note(4, 45, 2, 0, 480), note(5, 41, 3, 0, 7680), note(6, 43, 4, 0, 480)};
    Track lead{2, "Lead", TrackRole::Lead};
    lead.notes = {note(7, 72, 4, 960, 480), note(8, 0, 2, 100, 40), note(9, 127, 2, 200, 41)};
    doc.tracks = {bass, lead};
    return doc;
}

/// A take of `source` that keeps every chord but those `changes` names.
VariationTake manualTake(const std::vector<ChordEvent>& src, std::vector<std::pair<std::size_t, Chord>> changes,
                         double factor = 1.0) {
    VariationTake take;
    for (const ChordEvent& e : src) {
        take.steps.push_back(VariationStep{e.chord, std::nullopt});
    }
    for (const auto& change : changes) {
        take.steps[change.first].chord = change.second;
    }
    take.lengthFactor = factor;
    take.origin = "test";
    return take;
}

struct N {
    int track;
    std::int64_t offset;
    std::int64_t length;
    int pitch;
    int velocity;
};

std::vector<std::string> notesOf(const ChordSpec& spec) {
    std::vector<std::string> out;
    for (const ChordNoteSpec& n : spec.notes) {
        out.push_back(std::to_string(n.lane.trackId.value_or(-1)) + "@" + std::to_string(n.offsetTick) + "+" +
                      std::to_string(n.lengthTicks) + " p" + std::to_string(n.pitch) + " v" +
                      std::to_string(n.velocity));
    }
    return out;
}

std::vector<std::string> ns(std::initializer_list<N> list) {
    std::vector<std::string> out;
    for (const N& n : list) {
        out.push_back(std::to_string(n.track) + "@" + std::to_string(n.offset) + "+" + std::to_string(n.length) +
                      " p" + std::to_string(n.pitch) + " v" + std::to_string(n.velocity));
    }
    return out;
}

Section named(int id, std::string name, int first = 0) {
    return Section{id, std::move(name), 0, first};
}

}  // namespace

TEST_CASE("variation notes: every track's notes under unchanged positions, none under changed ones") {
    const Document doc = chorusDoc();
    const VariationTake take = manualTake(sectionChords(doc, 1), {{3, ch("Am")}});
    const VariationPlan plan = variationSteps(doc, 1, take);
    CHECK(plan.changed == std::vector<int>{3});
    const VariationNotes out = variationNotes(doc, 1, 4, plan);
    REQUIRE_FALSE(out.domainEnd);
    REQUIRE(out.specs.size() == 4);
    // inactive ones included, every track
    CHECK(notesOf(out.specs[0]) == ns({{1, 0, 480, 36, 100}, {1, 479, 480, 40, 90}, {1, 3840, 480, 43, 80}}));
    CHECK(notesOf(out.specs[1]) == ns({{1, 0, 480, 45, 100}, {2, 100, 40, 0, 100}, {2, 200, 41, 127, 100}}));
    // a kept chord's sustain over the changed chord is kept
    CHECK(notesOf(out.specs[2]) == ns({{1, 0, 7680, 41, 100}}));
    // the changed chord's own notes are absent
    CHECK(out.specs[3].notes.empty());
    CHECK(out.specs[3].chord == ch("Am"));
    CHECK(out.specs[3].inversion == 0);
    CHECK(out.specs[3].manualVoicing == false);
    CHECK(out.specs[3].lengthBeats == 4.0);
}

TEST_CASE("variation notes: the C major pace row, exactly") {
    const Document doc = chorusDoc();
    const std::vector<ChordEvent> src = sectionChords(doc, 1);
    SUBCASE("Half time") {
        const auto takes = variationTakes(kCMajor, src, ch("C"), VariationKind::HalfTime);
        const VariationPlan plan = variationSteps(doc, 1, takes.at(0));
        CHECK(plan.changed == std::vector<int>{0, 1, 2, 3});
        const VariationNotes out = variationNotes(doc, 1, 4, plan);
        CHECK(notesOf(out.specs[0]) == ns({{1, 0, 960, 36, 100}, {1, 958, 960, 40, 90}, {1, 7680, 960, 43, 80}}));
        CHECK(out.specs[0].lengthBeats == 8.0);
        CHECK(notesOf(out.specs[2]) == ns({{1, 0, 15360, 41, 100}}));
        // the 40- and 41-tick notes double
        CHECK(notesOf(out.specs[1]) == ns({{1, 0, 960, 45, 100}, {2, 200, 80, 0, 100}, {2, 400, 82, 127, 100}}));
    }
    SUBCASE("Double time") {
        const auto takes = variationTakes(kCMajor, src, ch("C"), VariationKind::DoubleTime);
        const VariationNotes out = variationNotes(doc, 1, 4, variationSteps(doc, 1, takes.at(0)));
        CHECK(notesOf(out.specs[0]) == ns({{1, 0, 240, 36, 100}, {1, 239, 240, 40, 90}, {1, 1920, 240, 43, 80}}));
        CHECK(out.specs[0].lengthBeats == 2.0);
        // a 40-tick note stays at 30, a 41-tick one too (llround(20.5) = 21); pitches 0 and 127 kept
        CHECK(notesOf(out.specs[1]) == ns({{1, 0, 240, 45, 100}, {2, 50, 30, 0, 100}, {2, 100, 30, 127, 100}}));
    }
}

TEST_CASE("variation notes: odd ticks and the last active tick, paced and unpaced") {
    Document doc = chorusDoc();
    doc.tracks[0].notes = {note(1, 50, 1, 3, 41), note(2, 51, 1, 3839, 61), note(3, 52, 1, 3841, 33)};
    doc.tracks[1].notes.clear();
    const std::vector<ChordEvent> src = sectionChords(doc, 1);
    SUBCASE("unpaced") {
        const auto out = variationNotes(doc, 1, 4, variationSteps(doc, 1, manualTake(src, {{3, ch("Am")}})));
        CHECK(notesOf(out.specs[0]) == ns({{1, 3, 41, 50, 100}, {1, 3839, 61, 51, 100}, {1, 3841, 33, 52, 100}}));
    }
    SUBCASE("Double time: floor for active, llround for inactive, never across the end") {
        const auto out = variationNotes(doc, 1, 4, variationSteps(doc, 1, manualTake(src, {}, 0.5)));
        // 1.5 -> 1; 1919.5 -> 1919 = S' - 1 (active); 1920.5 -> 1921 (inactive); lengths 20.5 -> 30, 30.5 -> 31, 16.5 -> 30
        CHECK(notesOf(out.specs[0]) == ns({{1, 1, 30, 50, 100}, {1, 1919, 31, 51, 100}, {1, 1921, 30, 52, 100}}));
    }
    SUBCASE("Half time") {
        const auto out = variationNotes(doc, 1, 4, variationSteps(doc, 1, manualTake(src, {}, 2.0)));
        CHECK(notesOf(out.specs[0]) == ns({{1, 6, 82, 50, 100}, {1, 7678, 122, 51, 100}, {1, 7682, 66, 52, 100}}));
    }
}

TEST_CASE("variation notes: fractional spans, 241 to 240 and 240 to 241 (D13)") {
    // A source 0.2506, 0.25 beats at beat 0: spans 241 and 240. Its copy at beat 0.5006: first span 240 (481 to 721).
    Document doc;
    doc.events = {ChordEvent{1, ch("C"), 0.2506, 100}, ChordEvent{2, ch("F"), 0.25, 100}};
    doc.sections = {Section{1, "A", 0, 0}};
    Track bass{1, "Bass", TrackRole::Bass};
    bass.notes = {note(1, 36, 1, 240, 30), note(2, 37, 1, 241, 30)};  // active at S - 1, inactive at S
    doc.tracks = {bass};
    REQUIRE(chordBoundaryTicks(doc) == std::vector<std::int32_t>{0, 241, 481});
    const auto copy = variationNotes(doc, 1, 2, variationSteps(doc, 1, manualTake(sectionChords(doc, 1), {{1, ch("G")}})));
    CHECK(notesOf(copy.specs[0]) == ns({{1, 239, 30, 36, 100}, {1, 241, 30, 37, 100}}));
    // The reverse: the copy as a second section, an active note at 239 and an inactive one at 240; its variation at
    // beat 1.0012 has a first span of 241 (961 to 1202).
    doc.events.push_back(ChordEvent{3, ch("C"), 0.2506, 100});
    doc.events.push_back(ChordEvent{4, ch("G"), 0.25, 100});
    doc.sections.push_back(Section{2, "A 2", 1, 2});
    doc.tracks[0].notes.push_back(note(3, 38, 3, 239, 30));
    doc.tracks[0].notes.push_back(note(4, 39, 3, 240, 30));
    REQUIRE(chordBoundaryTicks(doc) == std::vector<std::int32_t>{0, 241, 481, 721, 961});
    const auto again = variationNotes(doc, 2, 4, variationSteps(doc, 2, manualTake(sectionChords(doc, 2), {{1, ch("F")}})));
    CHECK(notesOf(again.specs[0]) == ns({{1, 239, 30, 38, 100}, {1, 241, 30, 39, 100}}));
}

TEST_CASE("variation notes: the domain end, helper level (D13)") {
    // `C B°` at 64 beats, the add9 take keeps B° (diminished stays dim) and its inactive note at 61440.
    Document doc;
    for (int i = 0; i < 252; ++i) {
        doc.events.push_back(ChordEvent{i + 1, ch("F"), 64.0, 100});
    }
    doc.events.push_back(ChordEvent{253, ch("C"), 64.0, 100});
    doc.events.push_back(ChordEvent{254, ch("B\xC2\xB0"), 64.0, 100});
    doc.sections = {Section{1, "Long", 0, 0}, Section{2, "Last", 1, 252}};
    Track bass{1, "Bass", TrackRole::Bass};
    bass.notes = {note(1, 47, 254, 61440, 30)};
    doc.tracks = {bass};
    const auto takes = variationTakes(kCMajor, sectionChords(doc, 2), ch("F"), VariationKind::Colour);
    const VariationTake* add9 = nullptr;
    for (const VariationTake& t : takes) {
        add9 = t.origin == "add9" ? &t : add9;
    }
    REQUIRE(add9 != nullptr);
    CHECK(add9->steps[0].chord == ch("Cadd9"));
    CHECK(add9->steps[1].chord == ch("B\xC2\xB0"));
    const VariationPlan plan = variationSteps(doc, 2, *add9);
    SUBCASE("placed so the copy ends at kMaxNoteTick: domainEnd, no specs, no throw") {
        VariationNotes out;
        CHECK_NOTHROW(out = variationNotes(doc, 2, 254, plan));
        CHECK(out.domainEnd);
        CHECK(out.specs.empty());
    }
    SUBCASE("one chord earlier: the note keeps its inactive offset") {
        const VariationNotes out = variationNotes(doc, 2, 253, plan);
        CHECK_FALSE(out.domainEnd);
        REQUIRE(out.specs.size() == 2);
        CHECK(notesOf(out.specs[1]) == ns({{1, 61440, 30, 47, 100}}));
    }
}

TEST_CASE("variation notes: same-pitch retriggers compile to paired ons and offs") {
    // G's bass note sounds on into the copy, whose first chord starts the same pitch.
    Document doc = chorusDoc();
    doc.tracks[1].notes.clear();
    doc.tracks[0].notes = {note(1, 36, 1, 0, 960), note(2, 36, 4, 0, 4800)};
    DocumentStore store;
    store.replace(doc, 5, 2, 3, 3);
    const auto plan = variationSteps(store.doc(), 1, manualTake(sectionChords(store.doc(), 1), {{2, ch("Dm")}}));
    const auto out = variationNotes(store.doc(), 1, 4, plan);
    REQUIRE(store.insertChords(4, out.specs).size() == 4);
    const Compiled compiled = compilePlayback(store.doc());
    std::vector<std::pair<double, bool>> pitch36;
    for (const NoteEvent& e : compiled.events) {
        if (e.pitch == 36) {
            pitch36.emplace_back(e.beat, e.on);
        }
    }
    REQUIRE(pitch36.size() % 2 == 0);
    for (std::size_t i = 0; i < pitch36.size(); ++i) {
        CHECK(pitch36[i].second == (i % 2 == 0));
        if (i > 0) {
            CHECK(pitch36[i - 1].first <= pitch36[i].first);
        }
    }
    CHECK(pitch36.size() == 8);  // C, G, the copy's C (retriggered over G's sustain), the copy's G
}

TEST_CASE("variation steps: smooth bass stored and compiled, in Off and Smooth") {
    for (VoiceLeading mode : {VoiceLeading::Off, VoiceLeading::Smooth}) {
        CAPTURE(static_cast<int>(mode));
        Document doc = chorusDoc();
        doc.tracks.clear();
        doc.voiceLeading = mode;
        DocumentStore store;
        store.replace(doc, 5, 2);
        const auto takes = variationTakes(kCMajor, sectionChords(store.doc(), 1), ch("C"), VariationKind::Colour);
        REQUIRE(takes.back().origin == "smoothBass");
        const VariationPlan plan = variationSteps(store.doc(), 1, takes.back());
        CHECK(plan.changed == std::vector<int>{0, 1, 2, 3});  // the first chord's inversion is pinned too
        CHECK(plan.steps[0].manualVoicing);
        CHECK(plan.steps[0].inversion == 0);
        const auto out = variationNotes(store.doc(), 1, 4, plan);
        REQUIRE(store.insertChords(4, out.specs).size() == 4);
        const auto& events = store.doc().events;
        CHECK(events[5].inversion == 1);  // Am/C
        CHECK(events[6].inversion == 2);  // F/C
        CHECK(events[7].inversion == 1);  // G/B
        const auto played = voicings(store.doc());
        for (std::size_t i = 4; i < 8; ++i) {
            CHECK(events[i].manualVoicing);
            CHECK(played[i] == voicing(events[i].chord, events[i].inversion, events[i].octave));
        }
        CHECK(played[5].front() % 12 == 0);
        CHECK(played[6].front() % 12 == 0);
        CHECK(played[7].front() % 12 == 11);
    }
}

TEST_CASE("variation steps: smooth bass pins the first chord, so automatic voice leading keeps the chain (C5 G5)") {
    // Section C5 G5 with the G5 manually in root position: smooth bass keeps C5's bass C and moves G5 to D (G5/D).
    // Played after the source's G5 (G-D), an automatic C5 would be voiced G-C in Smooth, and the bass would run G
    // to D instead of the chain's C to D.
    for (VoiceLeading mode : {VoiceLeading::Off, VoiceLeading::Smooth, VoiceLeading::Contrary}) {
        CAPTURE(static_cast<int>(mode));
        Document doc;
        doc.events.push_back(ChordEvent{1, ch("C5"), 4.0, 100});
        doc.events.push_back(ChordEvent{2, ch("G5"), 4.0, 100});
        doc.events[1].manualVoicing = true;
        doc.sections.push_back(Section{1, "Riff", 0, 0});
        doc.voiceLeading = mode;
        DocumentStore store;
        store.replace(doc, 3, 2);
        const auto takes = variationTakes(kCMajor, sectionChords(store.doc(), 1), ch("C5"), VariationKind::Colour);
        REQUIRE(takes.back().origin == "smoothBass");
        const VariationPlan plan = variationSteps(store.doc(), 1, takes.back());
        CHECK(plan.steps[0].inversion == 0);
        CHECK(plan.steps[0].manualVoicing);
        CHECK(plan.steps[1].inversion == 1);
        CHECK(plan.steps[1].manualVoicing);
        const auto out = variationNotes(store.doc(), 1, 2, plan);
        REQUIRE(store.insertChords(2, out.specs).size() == 2);
        const auto played = voicings(store.doc());
        REQUIRE(played.size() == 4);
        const auto& events = store.doc().events;
        for (std::size_t i = 2; i < 4; ++i) {
            CAPTURE(i);
            CHECK(events[i].manualVoicing);
            CHECK(played[i] == voicing(events[i].chord, events[i].inversion, events[i].octave));
        }
        CHECK(played[2].front() % 12 == 0);  // C
        CHECK(played[3].front() % 12 == 2);  // D
    }
}

TEST_CASE("variation name (D14)") {
    const Section chorus = named(1, "Chorus");
    CHECK(variationName({chorus}, chorus) == "Chorus 2");
    CHECK(variationName({chorus, named(2, "Chorus 2")}, chorus) == "Chorus 3");
    const Section chorus2 = named(2, "Chorus 2");
    CHECK(variationName({chorus, chorus2}, chorus2) == "Chorus 3");
    CHECK(variationName({named(4, "Section 4")}, named(4, "Section 4")) == "");
    CHECK(variationName({named(1, "Verse 10")}, named(1, "Verse 10")) == "Verse 2");
    CHECK(variationName({named(1, "Verse 100")}, named(1, "Verse 100")) == "Verse 100 2");  // N above 99
    CHECK(variationName({named(1, "Verse 05")}, named(1, "Verse 05")) == "Verse 05 2");    // a leading zero
    CHECK(variationName({named(1, " 7")}, named(1, " 7")) == " 7 2");                      // nothing would be left
    SUBCASE("a 64-byte name is cut to leave room") {
        const std::string long64(64, 'x');
        CHECK(variationName({named(1, long64)}, named(1, long64)) == std::string(62, 'x') + " 2");
    }
    SUBCASE("a multibyte cut stops at a character boundary") {
        std::string name(61, 'a');
        name += "\xC3\xA9";  // é, bytes 62 and 63
        name += "b";         // 64 bytes
        // room for 62 bytes: the é would be split, so the cut leaves 61
        CHECK(variationName({named(1, name)}, named(1, name)) == std::string(61, 'a') + " 2");
    }
    SUBCASE("two 64-byte names sharing 62 bytes: the second's variation gets \" 3\"") {
        const std::string first = std::string(62, 'y') + "ab";
        const std::string second = std::string(62, 'y') + "cd";
        const std::vector<Section> sections{named(1, first), named(2, second), named(3, std::string(62, 'y') + " 2")};
        CHECK(variationName(sections, sections[1]) == std::string(62, 'y') + " 3");
    }
    SUBCASE("\" 2\" to \" 9\" taken: \" 10\", with one byte more cut") {
        const std::string base = std::string(64, 'z');
        std::vector<Section> sections{named(1, base)};
        for (int k = 2; k <= 9; ++k) {
            sections.push_back(named(k, std::string(62, 'z') + " " + std::to_string(k)));
        }
        CHECK(variationName(sections, sections[0]) == std::string(61, 'z') + " 10");
    }
}

// --- Task 5: the store (D15) -------------------------------------------------------------------------

namespace {

/// Seven major chords on roots 0..6 at 4 beats, ids 1-7; "Chorus" (1-3), "Chorus 2" (4-6) a Different ending (take 3)
/// of section 1, "Outro" (7); a Bass track (id 1) with a note on chord 1.
DocumentStore storeWithVariation() {
    Document doc;
    for (int i = 0; i < 7; ++i) {
        doc.events.push_back(ChordEvent{i + 1, Chord{i, &chordType("maj")}, 4.0, 100});
    }
    doc.sections = {Section{1, "Chorus", 0, 0}, Section{2, "Chorus 2", 1, 3, SectionVariation{VariationKind::Ending, 3, 1}},
                    Section{3, "Outro", 2, 6}};
    Track bass{1, "Bass", TrackRole::Bass};
    bass.notes = {note(1, 36, 1, 0, 480)};
    doc.tracks = {bass};
    DocumentStore store;
    store.replace(std::move(doc), 8);
    return store;
}

ChordSpec plainSpec(const Chord& c, double beats = 4.0) {
    ChordSpec s;
    s.chord = c;
    s.lengthBeats = beats;
    return s;
}

const Section& sectionWithId(const DocumentStore& store, int id) {
    const int s = store.findSectionIndex(id);
    REQUIRE(s >= 0);
    return store.doc().sections[static_cast<std::size_t>(s)];
}

using testing::populate;
using testing::Untouched;

}  // namespace

TEST_CASE("variation store: After places a new variation section, records the placement section as source") {
    DocumentStore store = storeWithVariation();
    const Document before = store.doc();
    const std::uint64_t revision = store.revision();
    std::vector<ChordSpec> specs{plainSpec(ch("C")), plainSpec(ch("Dm")), plainSpec(ch("G"))};
    specs[0].notes.push_back(ChordNoteSpec{LaneRef{1, "", TrackRole::Other}, 0, 480, 36, 100});
    std::string refusal;
    REQUIRE(store.placeVariation(1, SectionPlace::After, specs, "Chorus 3", VariationKind::SecondHalf, 0, {0, 2},
                                 &refusal));
    CHECK(refusal.empty());
    const Section& added = sectionWithId(store, 4);
    CHECK(added.name == "Chorus 3");
    CHECK(added.firstEventIndex == 3);
    CHECK(added.variation == SectionVariation{VariationKind::SecondHalf, 0, 1});
    // the colour a plain After placement gives the same id
    DocumentStore plain = storeWithVariation();
    REQUIRE(plain.loadIntoSection(1, SectionPlace::After, {{ch("C"), 4.0}}, "x"));
    CHECK(added.colourIndex == sectionWithId(plain, 4).colourIndex);
    CHECK(sectionWithId(store, 2).firstEventIndex == 6);
    CHECK(sectionWithId(store, 3).firstEventIndex == 9);
    // non-contiguous selection, the last the anchor
    CHECK(store.selectedEventIds() == std::vector<int>{8, 10});
    CHECK(store.selectedEventId() == 10);
    CHECK(store.nextId() == 11);
    CHECK(store.nextSectionId() == 5);
    CHECK(store.nextNoteId() == 3);
    CHECK(store.revision() != revision);
    CHECK(store.doc().tracks[0].notes.size() == 2);
    // one undo step
    REQUIRE(store.undo());
    CHECK(store.doc() == before);
    CHECK_FALSE(store.undo());
}

TEST_CASE("variation store: Replace keeps the source and takes the new take; wrong targets refuse") {
    DocumentStore store = storeWithVariation();
    const std::vector<ChordSpec> specs{plainSpec(ch("D")), plainSpec(ch("E")), plainSpec(ch("A"))};
    SUBCASE("a variation of this kind") {
        REQUIRE(store.placeVariation(2, SectionPlace::Replace, specs, "", VariationKind::Ending, 4, {2}));
        CHECK(sectionWithId(store, 2).variation == SectionVariation{VariationKind::Ending, 4, 1});
        CHECK(sectionWithId(store, 2).name == "Chorus 2");
        CHECK(store.nextSectionId() == 4);  // no section id
        CHECK(store.selectedEventIds() == std::vector<int>{10});
    }
    SUBCASE("refusals, each changing nothing") {
        populate(store, 1, 1, {4, 6});
        const auto refused = [&](int sectionId, VariationKind kind, int take, const std::vector<ChordSpec>& with,
                                 const std::string& words, SectionPlace place = SectionPlace::Replace) {
            const Untouched was(store);
            std::string refusal;
            CHECK_FALSE(store.placeVariation(sectionId, place, with, "", kind, take, {0}, &refusal));
            CHECK(refusal == words);
            was.check(store);
        };
        refused(1, VariationKind::Ending, 0, specs, "Section with id 1 is not a variation");
        refused(2, VariationKind::Turnaround, 0, specs, "Section with id 2 is a Different ending, not a Turnaround");
        refused(2, VariationKind::Ending, 6, specs, "No take 6");
        refused(2, VariationKind::Ending, -1, specs, "No take -1");
        refused(9, VariationKind::Ending, 0, specs, "No section with id 9");
        refused(9, VariationKind::Ending, 0, {}, "No section with id 9", SectionPlace::After);  // before Empty
        refused(9, VariationKind::Ending, 9, {}, "No section with id 9", SectionPlace::Replace);
        store.removeSection(1);  // section 2 now starts at 0; its source is gone
        REQUIRE(store.findSectionIndex(1) < 0);
        refused(2, VariationKind::Ending, 0, specs, "the section it came from is gone");
    }
}

TEST_CASE("variation store: refusals in placementRefusal's order") {
    const std::vector<ChordSpec> three{plainSpec(ch("C")), plainSpec(ch("F")), plainSpec(ch("G"))};
    // 254 chords: sections "A" (0..1) and its variation "B" (2..3), then a plain rest.
    const auto build = [](int chords, int nextId, int nextSectionId, int nextNoteId) {
        Document doc;
        for (int i = 0; i < chords; ++i) {
            doc.events.push_back(ChordEvent{i + 1, Chord{i % 12, &chordType("maj")}, 1.0, 100});
        }
        doc.sections = {Section{1, "A", 0, 0}, Section{2, "A 2", 1, 2, SectionVariation{VariationKind::Ending, 0, 1}},
                        Section{3, "Rest", 2, 4}};
        Track bass{1, "Bass", TrackRole::Bass};
        bass.notes = {note(1, 36, 1, 0, 480)};
        doc.tracks = {bass};
        DocumentStore store;
        store.replace(std::move(doc), nextId, nextSectionId, 2, nextNoteId);
        populate(store, 1, 1, {1, 3});
        return store;
    };
    const auto refusedWith = [&](DocumentStore& store, int sectionId, SectionPlace place,
                                 const std::vector<ChordSpec>& specs) {
        const Untouched was(store);
        std::string refusal;
        CHECK_FALSE(store.placeVariation(sectionId, place, specs, "", VariationKind::Ending, 1, {0}, &refusal));
        was.check(store);
        return refusal;
    };
    SUBCASE("256 chords first, even with every id exhausted") {
        DocumentStore store = build(254, INT_MAX - 2, INT_MAX, INT_MAX - 1);
        CHECK(refusedWith(store, 1, SectionPlace::After, three) == "At most 256 chords");
    }
    SUBCASE("then event ids") {
        DocumentStore store = build(10, INT_MAX - 2, INT_MAX, INT_MAX - 1);
        CHECK(refusedWith(store, 1, SectionPlace::After, three) == "No event ids are left");
    }
    SUBCASE("then section ids, After only; Replace takes none") {
        DocumentStore store = build(10, 100, INT_MAX, 2);
        CHECK(refusedWith(store, 1, SectionPlace::After, three) == "No section ids are left");
        CHECK(store.placeVariation(2, SectionPlace::Replace, three, "", VariationKind::Ending, 1, {0}));
    }
    SUBCASE("then note ids") {
        DocumentStore store = build(10, 100, 10, INT_MAX - 1);
        std::vector<ChordSpec> withNotes = three;
        withNotes[0].notes = {ChordNoteSpec{LaneRef{1, "", TrackRole::Other}, 0, 480, 40, 100},
                              ChordNoteSpec{LaneRef{1, "", TrackRole::Other}, 480, 480, 41, 100}};
        CHECK(refusedWith(store, 1, SectionPlace::After, withNotes) == "No note ids are left");
    }
    SUBCASE("a growing retake on a full document refuses; with one free slot it commits") {
        DocumentStore full = build(256, 300, 10, 2);  // the variation holds 2 chords; the retake places 3
        CHECK(refusedWith(full, 2, SectionPlace::Replace, three) == "At most 256 chords");
        CHECK(sectionWithId(full, 2).variation == SectionVariation{VariationKind::Ending, 0, 1});
        DocumentStore room = build(255, 300, 10, 2);
        REQUIRE(room.placeVariation(2, SectionPlace::Replace, three, "", VariationKind::Ending, 1, {2}));
        CHECK(room.doc().events.size() == 256);
        CHECK(sectionWithId(room, 2).variation == SectionVariation{VariationKind::Ending, 1, 1});
    }
}

TEST_CASE("variation store: note limits at the boundary") {
    SUBCASE("1024 notes accepted, 1025 refused") {
        // Eight 64-beat chords; 1021 notes on the Bass track, one every half beat; the source is chord 1 alone.
        Document doc;
        for (int i = 0; i < 8; ++i) {
            doc.events.push_back(ChordEvent{i + 1, ch("C"), 64.0, 100});
        }
        doc.sections = {Section{1, "A", 0, 0}, Section{2, "B", 1, 1}};
        doc.tracks = {Track{1, "Bass", TrackRole::Bass}};
        DocumentStore store;
        store.replace(std::move(doc), 9);
        std::vector<NoteSpec> notes;
        for (int i = 0; i < 1021; ++i) {
            notes.push_back(NoteSpec{40, static_cast<std::int64_t>(i) * 480, 240});
        }
        REQUIRE(store.insertNotes(1, notes).size() == 1021);
        const auto withNotes = [](int count) {
            ChordSpec s = plainSpec(ch("C"), 4.0);
            for (int i = 0; i < count; ++i) {
                s.notes.push_back(ChordNoteSpec{LaneRef{1, "", TrackRole::Other}, i * 960, 240, 50, 100});
            }
            return s;
        };
        DocumentStore copy = store;
        populate(copy, 1, copy.doc().tracks[0].notes[0].id, {1, 2});
        const Untouched was(copy);
        std::string refusal;
        CHECK_FALSE(copy.placeVariation(1, SectionPlace::After, {withNotes(4)}, "", VariationKind::HalfTime, 0, {0},
                                        &refusal));
        CHECK(refusal == "At most 1024 notes per track");
        was.check(copy);  // the counters advanced by attachChordNotes are not published
        CHECK(store.placeVariation(1, SectionPlace::After, {withNotes(3)}, "", VariationKind::HalfTime, 0, {0}));
        CHECK(store.doc().tracks[0].notes.size() == 1024);
    }
    SUBCASE("15 onsets per beat accepted, 16 refused, under Double time") {
        const auto run = [](int second) {
            Document doc;
            doc.events = {ChordEvent{1, ch("C"), 4.0, 100}, ChordEvent{2, ch("F"), 4.0, 100}};
            doc.sections = {Section{1, "A", 0, 0}, Section{2, "B", 1, 1}};
            Track bass{1, "Bass", TrackRole::Bass};
            int id = 1;
            for (int i = 0; i < 8; ++i) {
                bass.notes.push_back(note(id++, 40 + i, 1, i * 120, 30));
            }
            for (int i = 0; i < second; ++i) {
                bass.notes.push_back(note(id++, 50 + i, 1, 960 + i * 120, 30));
            }
            doc.tracks = {bass};
            DocumentStore store;
            store.replace(std::move(doc), 3);
            const auto takes = variationTakes(kCMajor, sectionChords(store.doc(), 1), ch("F"), VariationKind::DoubleTime);
            const auto out = variationNotes(store.doc(), 1, 1, variationSteps(store.doc(), 1, takes.at(0)));
            populate(store, 1, 1, {1, 2});
            const Untouched was(store);
            std::string refusal;
            const bool ok = store.placeVariation(1, SectionPlace::After, out.specs, "", VariationKind::DoubleTime, 0,
                                                 {0}, &refusal);
            if (!ok) {
                was.check(store);
            }
            return std::make_pair(ok, refusal);
        };
        CHECK(run(7) == std::make_pair(true, std::string()));
        CHECK(run(8) == std::make_pair(false, std::string("That change would leave more than 15 track notes starting within one beat")));
    }
    SUBCASE("8 notes at once accepted, 9 refused, across muted and unmuted tracks") {
        const auto run = [](int chordNotes) {
            Document doc;
            doc.events = {ChordEvent{1, ch("C"), 4.0, 100}, ChordEvent{2, ch("F"), 4.0, 100}};
            doc.sections = {Section{1, "A", 0, 0}, Section{2, "B", 1, 1}};
            Track bass{1, "Bass", TrackRole::Bass};
            Track lead{2, "Lead", TrackRole::Lead};
            lead.mute = true;
            int id = 1;
            bass.notes.push_back(note(id++, 30, 1, 0, 120));
            for (int i = 0; i < chordNotes; ++i) {
                (i % 2 == 0 ? bass : lead).notes.push_back(note(id++, 60 + i, 1, 0, 480));
            }
            // sounds from 3000 over the copy's start at 3840
            bass.notes.push_back(note(id++, 20, 1, 3000, 1400));
            std::sort(bass.notes.begin(), bass.notes.end(), [](const TrackNote& a, const TrackNote& b) {
                return std::make_tuple(a.offsetTick, a.pitch, a.id) < std::make_tuple(b.offsetTick, b.pitch, b.id);
            });
            doc.tracks = {bass, lead};
            DocumentStore store;
            store.replace(std::move(doc), 3);
            VariationTake keep = manualTake(sectionChords(store.doc(), 1), {});
            const auto out = variationNotes(store.doc(), 1, 1, variationSteps(store.doc(), 1, keep));
            populate(store, 1, 1, {1, 2});
            const Untouched was(store);
            std::string refusal;
            const bool ok = store.placeVariation(1, SectionPlace::After, out.specs, "", VariationKind::Colour, 0, {0},
                                                 &refusal);
            if (!ok) {
                was.check(store);
            }
            return std::make_pair(ok, refusal);
        };
        CHECK(run(6).first);  // copy start: 1 + 6 + the sustain = 8
        CHECK(run(7) == std::make_pair(false, std::string("That change would leave more than 8 track notes sounding at once")));
    }
}

TEST_CASE("variation store: history restores records and notes, never reuses ids or brings a selection back") {
    DocumentStore store = storeWithVariation();
    std::vector<ChordSpec> specs{plainSpec(ch("C")), plainSpec(ch("Dm")), plainSpec(ch("G"))};
    specs[0].notes.push_back(ChordNoteSpec{LaneRef{1, "", TrackRole::Other}, 0, 480, 38, 100});
    REQUIRE(store.placeVariation(1, SectionPlace::After, specs, "", VariationKind::Ending, 0, {2}));
    const Document placed = store.doc();
    REQUIRE(store.placeVariation(4, SectionPlace::Replace, specs, "", VariationKind::Ending, 1, {1}));
    CHECK(sectionWithId(store, 4).variation == SectionVariation{VariationKind::Ending, 1, 1});
    REQUIRE(store.undo());
    CHECK(store.doc() == placed);
    CHECK(sectionWithId(store, 4).variation == SectionVariation{VariationKind::Ending, 0, 1});
    CHECK(store.selectedEventIds().empty());
    REQUIRE(store.undo());
    CHECK(store.findSectionIndex(4) < 0);
    REQUIRE(store.redo());
    CHECK(store.doc() == placed);
    CHECK(store.selectedEventIds().empty());
    REQUIRE(store.placeVariation(1, SectionPlace::After, specs, "", VariationKind::Ending, 0, {0}));
    // fresh ids, never the undone placement's
    CHECK(store.selectedEventIds() == std::vector<int>{14});
    CHECK(sectionWithId(store, 5).variation == SectionVariation{VariationKind::Ending, 0, 1});
    // a new section never becomes anyone's source
    const int added = store.addSection(0, "New");
    for (const Section& s : store.doc().sections) {
        if (s.variation.has_value()) {
            CHECK(s.variation->sourceSectionId != added);
        }
    }
}
