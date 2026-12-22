#include "doctest.h"

#include "alternatives_cases.h"

#include "chordlab/chord_alternatives_detail.h"
#include "chordlab/symbol.h"

#include <algorithm>
#include <array>
#include <bitset>
#include <iterator>
#include <set>
#include <sstream>

using namespace chordlab;

namespace {

Chord chord(PitchClass root, std::string_view type) {
    return {root, &chordType(type)};
}

using NoteSet = std::bitset<12>;

NoteSet notes(const Chord& value) {
    NoteSet result;
    for (auto pc : pitchClasses(value)) result.set(pc);
    return result;
}

constexpr Key cMajor{{'C', 0}, Mode::Ionian};

}  // namespace

TEST_CASE("alternatives: table covers every type") {
    REQUIRE(allChordTypes().size() == 39);
    for (const auto& type : allChordTypes()) {
        CAPTURE(type.id);
        const auto& entries = detail::sameRootTable(type.id);
        REQUIRE_FALSE(entries.empty());
        for (const auto& entry : entries) {
            CHECK_NOTHROW(chordType(entry.typeId));
            CHECK(entry.typeId != type.id);
            if (entry.kind == detail::SameRootKind::InKeyOr) {
                CHECK_NOTHROW(chordType(entry.otherwiseId));
                CHECK(entry.otherwiseId != type.id);
            } else {
                CHECK(entry.otherwiseId.empty());
            }
        }
    }
}

TEST_CASE("alternatives: table matches the design") {
    const std::pair<std::string_view, std::string_view> expected[] = {
        {"5", "!maj !min sus4 sus2"},
        {"maj", "!min maj7? sus4 sus2"},
        {"min", "!maj m7? sus4 sus2"},
        {"dim", "min m7b5 dim7"},
        {"aug", "maj augMaj7 7#5"},
        {"sus2", "maj min sus4"},
        {"sus4", "maj min sus2"},
        {"6", "m6 maj 7/maj7"},
        {"m6", "6 min m7"},
        {"maj7", "!7 maj mMaj7"},
        {"7", "!m7 7sus4 maj7 maj"},
        {"m7", "7 maj7/7sus4 min"},
        {"m7b5", "m7 dim dim7"},
        {"dim7", "m7b5 dim"},
        {"mMaj7", "maj7 m7 min"},
        {"augMaj7", "maj7 aug 7#5"},
        {"add9", "madd9 maj 9/maj9"},
        {"madd9", "add9 min m9"},
        {"9", "m9 7 11"},
        {"maj9", "mMaj9 maj7 9"},
        {"m9", "9 m7 11"},
        {"69", "6 add9 maj9"},
        {"7sus4", "7 m7 sus4"},
        {"maj7#11", "maj7 7#11"},
        {"mMaj9", "maj9 m9 mMaj7"},
        {"7#11", "7 maj7#11 9"},
        {"11", "9 m11 7sus4"},
        {"m11", "m7 11 m9"},
        {"13", "m13 13sus4 7"},
        {"maj13", "13 maj7 m13"},
        {"m13", "13 13sus4 m7"},
        {"13sus4", "13 7sus4 m13"},
        {"7b5", "7 m7b5"},
        {"7#5", "7 aug"},
        {"7b9", "9 7"},
        {"7#9", "9 7"},
        {"7b13", "13 7"},
        {"7#5b9", "7b9 7#5 7"},
        {"7#5#9", "7#9 7#5 7"},
    };
    using Kind = detail::SameRootKind;
    for (const auto& entry : expected) {
        CAPTURE(entry.first);
        std::string actual;
        for (const auto& entry : detail::sameRootTable(entry.first)) {
            if (!actual.empty()) actual += ' ';
            if (entry.kind == Kind::Reserve) actual += '!';
            actual += entry.typeId;
            if (entry.kind == Kind::IfInKey) actual += '?';
            if (entry.kind == Kind::InKeyOr) {
                actual += '/';
                actual += entry.otherwiseId;
            }
        }
        CHECK(actual == entry.second);
    }
}

TEST_CASE("alternatives: dictionary sets are distinct on one root") {
    std::set<unsigned long> seen;
    for (const auto& type : allChordTypes()) {
        CAPTURE(type.id);
        CHECK(seen.insert(notes({0, &type}).to_ulong()).second);
    }
}

TEST_CASE("alternatives: every table entry yields two candidates in every key") {
    using Kind = detail::SameRootKind;
    for (const auto& type : allChordTypes()) {
        for (PitchClass root = 0; root < 12; ++root) {
            for (int mode = 0; mode < kNumModes; ++mode) {
                const Key key{{'C', 0}, static_cast<Mode>(mode)};
                CAPTURE(type.id);
                CAPTURE(root);
                CAPTURE(mode);
                std::set<unsigned long> distinct{notes({root, &type}).to_ulong()};
                for (const auto& entry : detail::sameRootTable(type.id)) {
                    Chord candidate = chord(root, entry.typeId);
                    if (!fullyInKey(candidate, key)) {
                        if (entry.kind == Kind::IfInKey) continue;
                        if (entry.kind == Kind::InKeyOr) candidate = chord(root, entry.otherwiseId);
                    }
                    distinct.insert(notes(candidate).to_ulong());
                }
                CHECK(distinct.size() >= 3);
            }
        }
    }
}

TEST_CASE("alternatives: shorter move") {
    for (const auto& example :
         {std::array{0, 1, 1, 1}, {1, 0, 1, 0}, {11, 1, 2, 1}, {4, 3, 1, 0}, {5, 2, 3, 0}, {0, 6, 6, 0}}) {
        CAPTURE(example[0]);
        CAPTURE(example[1]);
        const auto move = detail::shorterMove(example[0], example[1]);
        CHECK(move.size == example[2]);
        if (example[2] != 6) CHECK(move.up == static_cast<bool>(example[3]));
    }
}

TEST_CASE("alternatives: change lists in dictionary order") {
    const auto change = detail::changeOf(chord(7, "9"), chord(7, "11"));
    CHECK(change.kept == std::vector<PitchClass>{7, 2, 5, 9});
    CHECK(change.lost == std::vector<PitchClass>{11});
    CHECK(change.gained == std::vector<PitchClass>{0});
}

namespace {

namespace cases = chordlab::alternatives_cases;
using Group = AlternativeGroup;

std::vector<Key> sweepKeys() {
    std::vector<Key> keys{cMajor, cases::aMinor, {{'E', -1}, Mode::Ionian}, {{'F', 1}, Mode::Aeolian},
                          {{'G', 1}, Mode::HarmonicMinor}};
    for (int mode = 0; mode < kNumModes; ++mode) keys.push_back({{'D', 0}, static_cast<Mode>(mode)});
    return keys;
}

template <typename CheckSelection>
void sweepSelections(CheckSelection check) {
    for (const auto& key : sweepKeys()) {
        for (const auto& type : allChordTypes()) {
            for (PitchClass root = 0; root < 12; ++root) {
                CAPTURE(key.tonic.letter);
                CAPTURE(key.tonic.alter);
                CAPTURE(static_cast<int>(key.mode));
                CAPTURE(root);
                CAPTURE(type.id);
                check(Chord{root, &type}, key);
            }
        }
    }
}

std::vector<AlternativeRow> groupRows(const std::vector<AlternativeRow>& rows, Group group) {
    std::vector<AlternativeRow> result;
    std::copy_if(rows.begin(), rows.end(), std::back_inserter(result),
                 [group](const auto& row) { return row.group == group; });
    return result;
}

void checkWorked(const cases::WorkedCase& entry) {
    CAPTURE(entry.id);
    const auto start = chord(entry.selected.root, entry.selected.type);
    const auto rows = chordAlternatives(start, entry.key);
    REQUIRE(rows.size() == 1 + entry.sameRoot.size() + entry.oneNote.size() + entry.bolder.size());
    std::size_t index = 0;
    const auto checkRow = [&](Group group, const cases::ExpectedChord& expected) {
        CAPTURE(index);
        const auto& row = rows[index++];
        CHECK(row.group == group);
        CHECK(row.chord == chord(expected.root, expected.type));
        CHECK(row.outsideKey == expected.outside);
        CHECK(cases::validSentence(start, row, entry.key));
        CHECK(cases::validSentence(start, row, entry.key, true));
    };
    checkRow(Group::Start, entry.selected);
    for (const auto& expected : entry.sameRoot) checkRow(Group::SameRoot, expected);
    for (const auto& expected : entry.oneNote) checkRow(Group::OneNoteDifferent, expected);
    for (const auto& expected : entry.bolder) checkRow(Group::Bolder, expected);
}

void checkWorked(std::string_view id) {
    for (const auto& entry : cases::workedCases()) {
        if (entry.id == id) {
            checkWorked(entry);
            return;
        }
    }
    FAIL("missing worked case " << id);
}

void checkCaption(const std::vector<AlternativeRow>& rows, Group group, Chord candidate, std::string_view text) {
    const auto it = std::find_if(rows.begin(), rows.end(), [&](const auto& row) {
        return row.group == group && row.chord == candidate;
    });
    CAPTURE(candidate.root);
    CAPTURE(candidate.type->id);
    REQUIRE(it != rows.end());
    CHECK(it->sentence == text);
}

struct RankedDestination {
    Chord chord;
    std::array<int, 6> keys;
};

std::vector<RankedDestination> referenceDestinations(const Chord& start, const Key& key) {
    const std::set<std::string_view> allowed[] = {
        {}, {}, {"5"}, {"maj", "min"}, {"maj7", "7", "m7", "6", "m6", "add9", "madd9", "7sus4"},
        {"9", "maj9", "m9", "69", "11", "m11", "13", "maj13", "m13", "13sus4"}
    };
    const auto count = notes(start).count();
    if (count >= std::size(allowed)) return {};
    std::vector<RankedDestination> result;
    const auto& dictionary = allChordTypes();
    for (std::size_t i = 0; i < dictionary.size(); ++i) {
        const auto& type = dictionary[i];
        if (!allowed[count].count(type.id)) continue;
        for (int offset = 1; offset < 12; ++offset) {
            const Chord candidate{(start.root + offset) % 12, &type};
            const auto change = cases::compareNotes(start, candidate);
            if (change.lost.size() != 1 || change.gained.size() != 1) continue;
            const int size = std::abs(cases::signedMove(change.lost[0], change.gained[0]));
            if (size > 2) continue;
            const std::string_view id = type.id;
            const int tier = (id == "maj7" || id == "7" || id == "m7") ? 0 : type.family == Family::Other ? 2 : 1;
            const int distance = std::abs(cases::signedMove(start.root, candidate.root));
            result.push_back({candidate, {!fullyInKey(candidate, key), tier, size, distance, offset, static_cast<int>(i)}});
        }
    }
    std::sort(result.begin(), result.end(), [](const auto& a, const auto& b) { return a.keys < b.keys; });
    return result;
}

std::vector<Chord> chordsIn(const std::vector<AlternativeRow>& rows, Group group) {
    std::vector<Chord> result;
    for (const auto& row : rows) {
        if (row.group == group) result.push_back(row.chord);
    }
    return result;
}

std::set<unsigned long> priorSets(const std::vector<AlternativeRow>& rows, Group group) {
    std::set<unsigned long> used;
    for (const auto& row : rows) {
        if (row.group < group) used.insert(notes(row.chord).to_ulong());
    }
    return used;
}

}  // namespace

TEST_CASE("alternatives: g9 to g11 sentence") {
    CHECK(detail::sameRootSentence(chord(7, "9"), chord(7, "11"), cMajor).text == "Same root, no third.");
}

TEST_CASE("alternatives: g in c major word for word") {
    checkWorked("g-in-c");
    const auto rows = chordAlternatives(chord(7, "maj"), cMajor);
    REQUIRE(rows.size() == 8);
    const std::array text{"G, where you started.", "Same root, minor.", "Same root, no third.", "Same root, no third.",
                          "Keeps G and B. D moves up to E.", "Keeps B and D. G moves down to F#.", "Keeps G.", "Keeps B."};
    const std::array spoken{"Where you started.", "Same root, minor.", "Same root, no third.", "Same root, no third.",
                            "Keeps G and B. D moves up to E.", "Keeps B and D. G moves down to F sharp.", "Keeps G.", "Keeps B."};
    for (std::size_t i = 0; i < rows.size(); ++i) {
        CHECK(rows[i].sentence == text[i]);
        CHECK(rows[i].spoken == spoken[i]);
    }
}

TEST_CASE("alternatives: c in c major") { checkWorked("c-in-c"); }
TEST_CASE("alternatives: am in c major") { checkWorked("am-in-c"); }
TEST_CASE("alternatives: bm7b5 in c major") { checkWorked("bm7b5-in-c"); }

TEST_CASE("alternatives: g7 in c major") {
    checkWorked("g7-in-c");
    const auto rows = chordAlternatives(chord(7, "7"), cMajor);
    checkCaption(rows, Group::SameRoot, chord(7, "m7"), "Same root, minor.");
    checkCaption(rows, Group::SameRoot, chord(7, "7sus4"), "Same root, no third.");
    checkCaption(rows, Group::SameRoot, chord(7, "maj"), "Leaves out F.");
    checkCaption(rows, Group::Bolder, chord(1, "7"), "Keeps B and F.");
}

TEST_CASE("alternatives: cmaj7 in c major") {
    checkWorked("cmaj7-in-c");
    const auto rows = chordAlternatives(chord(0, "maj7"), cMajor);
    checkCaption(rows, Group::SameRoot, chord(0, "7"), "B moves down to Bb.");
    checkCaption(rows, Group::SameRoot, chord(0, "maj"), "Leaves out B.");
    checkCaption(rows, Group::SameRoot, chord(0, "mMaj7"), "Same root, minor.");
    checkCaption(rows, Group::OneNoteDifferent, chord(9, "m7"), "Keeps C, E and G. B moves down to A.");
    checkCaption(rows, Group::OneNoteDifferent, chord(4, "m7"), "Keeps E, G and B. C moves up to D.");
}

TEST_CASE("alternatives: gsus4 in c major") {
    checkWorked("gsus4-in-c");
    checkCaption(chordAlternatives(chord(7, "sus4"), cMajor), Group::SameRoot, chord(7, "sus2"), "C becomes A.");
}

TEST_CASE("alternatives: e7 in c major") {
    checkWorked("e7-in-c");
    const auto rows = chordAlternatives(chord(4, "7"), cMajor);
    checkCaption(rows, Group::SameRoot, chord(4, "maj7"), "D moves up to D#.");
    checkCaption(rows, Group::OneNoteDifferent, chord(1, "m7"), "Keeps E, G# and B. D moves down to Db.");
    checkCaption(rows, Group::Bolder, chord(10, "7"), "Keeps G# and D.");
}

TEST_CASE("alternatives: a minor cases") {
    for (const auto& entry : cases::workedCases()) {
        if (entry.key == cases::aMinor) checkWorked(entry);
    }
}

TEST_CASE("alternatives: worked lists") {
    for (const auto& entry : cases::workedCases()) checkWorked(entry);
}

TEST_CASE("alternatives: first applicable sentence wins") {
    for (const auto& pair : cases::edgePairs) {
        CAPTURE(pair.start);
        CAPTURE(pair.candidate);
        CHECK(detail::sameRootSentence(chord(0, pair.start), chord(0, pair.candidate), cMajor).text == pair.sentence);
    }
    std::set<std::pair<std::string_view, std::string_view>> fallbackPairs;
    sweepSelections([&](Chord start, const Key& key) {
        for (const auto& row : groupRows(chordAlternatives(start, key), Group::SameRoot)) {
            const auto change = cases::compareNotes(start, row.chord);
            const int rule = cases::firstSameRootRule(start, row.chord, change);
            CHECK(cases::emittedSameRootRule(row.sentence) == rule);
            CHECK(cases::validSentence(start, row, key));
            if (rule == 7) fallbackPairs.emplace(start.type->id, row.chord.type->id);
        }
    });
    const std::set<std::pair<std::string_view, std::string_view>> expected{
        {"m7", "maj7"}, {"maj13", "m13"}, {"7#5b9", "7"}, {"7#5#9", "7"}
    };
    CHECK(fallbackPairs == expected);
}

TEST_CASE("alternatives: t3 reservations and conditional branches") {
    const auto sameRoot = [](PitchClass root, std::string_view type) {
        return groupRows(chordAlternatives(chord(root, type), cMajor), Group::SameRoot);
    };
    const auto g6 = sameRoot(7, "6");
    const auto gadd9 = sameRoot(7, "add9");
    const auto cm7 = sameRoot(0, "m7");
    CHECK(chordsIn(g6, Group::SameRoot) == std::vector<Chord>{chord(7, "maj"), chord(7, "7"), chord(7, "m6")});
    CHECK(chordsIn(gadd9, Group::SameRoot) == std::vector<Chord>{chord(7, "maj"), chord(7, "9"), chord(7, "madd9")});
    CHECK(chordsIn(cm7, Group::SameRoot) == std::vector<Chord>{chord(0, "maj7"), chord(0, "7"), chord(0, "min")});
    checkCaption(g6, Group::SameRoot, chord(7, "maj"), "Leaves out E.");
    checkCaption(g6, Group::SameRoot, chord(7, "7"), "E moves up to F.");
    checkCaption(g6, Group::SameRoot, chord(7, "m6"), "Same root, minor.");
    checkCaption(gadd9, Group::SameRoot, chord(7, "maj"), "Leaves out A.");
    checkCaption(gadd9, Group::SameRoot, chord(7, "9"), "Adds F.");
    checkCaption(gadd9, Group::SameRoot, chord(7, "madd9"), "Same root, minor.");
    checkCaption(cm7, Group::SameRoot, chord(0, "maj7"), "Keeps C and G.");
    checkWorked("c6-in-c");
    checkWorked("cadd9-in-c");
    checkWorked("am7-in-c");
    checkWorked("c-in-c");
    checkWorked("am-in-c");
    checkWorked("g-in-c");
    CHECK(chordsIn(sameRoot(7, "min"), Group::SameRoot) ==
          std::vector<Chord>{chord(7, "maj"), chord(7, "sus4"), chord(7, "sus2")});
    const Key dMinor{{'D', 0}, Mode::Aeolian};
    for (const auto& [start, fallback] : {std::pair{chord(7, "6"), chord(7, "maj7")},
                                          {chord(7, "add9"), chord(7, "maj9")},
                                          {chord(0, "m7"), chord(0, "7sus4")}}) {
        const auto rows = chordsIn(chordAlternatives(start, dMinor), Group::SameRoot);
        CHECK(std::find(rows.begin(), rows.end(), fallback) != rows.end());
    }
}

TEST_CASE("alternatives: f5 keeps reserved places before the in-key order") {
    // T3 for `5`: `!maj`, `!min`, `sus4`, `sus2`. F and Fm keep their places although Fm is outside C major;
    // of the two unreserved candidates Fsus2 is in the key and Fsus4 (B flat) is not, and only one place is left.
    const auto rows = groupRows(chordAlternatives(chord(5, "5"), cMajor), Group::SameRoot);
    REQUIRE(rows.size() == 3);
    CHECK(rows[0].chord == chord(5, "maj"));
    CHECK(rows[1].chord == chord(5, "min"));
    CHECK(rows[2].chord == chord(5, "sus2"));
    CHECK(rows[0].sentence == "Same root, major.");
    CHECK(rows[1].sentence == "Same root, minor.");
    CHECK(rows[2].sentence == "Adds G.");
}

TEST_CASE("alternatives: t4 ordered destinations") {
    sweepSelections([](Chord start, const Key& key) {
        const auto expected = referenceDestinations(start, key);
        const auto actual = detail::oneNoteCandidates(start, key);
        REQUIRE(actual.size() == expected.size());
        for (std::size_t i = 0; i < expected.size(); ++i) {
            CAPTURE(i);
            const auto& k = actual[i].sortKey;
            CHECK(actual[i].chord == expected[i].chord);
            CHECK(std::array<int, 6>{k.outsideKey, k.tier, k.moveSize, k.rootDistance, k.clockwiseDistance,
                                    static_cast<int>(k.typeIndex)} == expected[i].keys);
        }

        const auto rows = chordAlternatives(start, key);
        auto used = priorSets(rows, Group::OneNoteDifferent);
        std::set<PitchClass> roots;
        std::vector<Chord> survivors;
        for (const auto& item : expected) {
            const auto mask = notes(item.chord).to_ulong();
            if (used.count(mask) || (notes(start).count() >= 4 && roots.count(item.chord.root))) continue;
            used.insert(mask);
            roots.insert(item.chord.root);
            survivors.push_back(item.chord);
            if (survivors.size() == 3) break;
        }
        CHECK(chordsIn(rows, Group::OneNoteDifferent) == survivors);
    });
}

TEST_CASE("alternatives: t4 sort keys") {
    struct SortCase { Chord start, first, second; };
    const SortCase cases[] = {
        {chord(0, "aug"), chord(9, "min"), chord(1, "min")},
        {chord(0, "6"), chord(5, "maj7"), chord(5, "add9")},
        {chord(0, "maj"), chord(4, "min"), chord(9, "min")},
        {chord(0, "maj7"), chord(9, "m7"), chord(4, "m7")},
        {chord(1, "11"), chord(3, "m11"), chord(11, "9")},
        {chord(0, "m11"), chord(5, "9"), chord(5, "m11")},
    };
    for (std::size_t key = 0; key < std::size(cases); ++key) {
        CAPTURE(key);
        const auto& item = cases[key];
        const auto rows = detail::oneNoteCandidates(item.start, cMajor);
        const auto find = [&](Chord value) {
            return std::find_if(rows.begin(), rows.end(), [&](const auto& row) { return row.chord == value; });
        };
        const auto first = find(item.first);
        const auto second = find(item.second);
        REQUIRE(first != rows.end());
        REQUIRE(second != rows.end());
        CHECK(first < second);
        const auto fields = [](const auto& k) {
            return std::array<int, 6>{k.outsideKey, k.tier, k.moveSize, k.rootDistance,
                                      k.clockwiseDistance, static_cast<int>(k.typeIndex)};
        };
        const auto a = fields(first->sortKey);
        const auto b = fields(second->sortKey);
        CHECK(std::equal(a.begin(), a.begin() + key, b.begin()));
        CHECK(a[key] < b[key]);
    }
}

TEST_CASE("alternatives: shared set skips aliases and keeps walking") {
    const auto g7 = chordAlternatives(chord(7, "7"), cMajor);
    CHECK(notes(chord(7, "m7")) == notes(chord(10, "6")));
    CHECK(chordsIn(g7, Group::OneNoteDifferent) == std::vector<Chord>{chord(4, "m7"), chord(2, "m6")});
    const auto c11 = chordAlternatives(chord(0, "11"), cMajor);
    CHECK(notes(chord(0, "m11")) == notes(chord(3, "69")));
    const auto oneNote = chordsIn(c11, Group::OneNoteDifferent);
    CHECK(std::find(oneNote.begin(), oneNote.end(), chord(3, "69")) == oneNote.end());
    CHECK(std::find(oneNote.begin(), oneNote.end(), chord(3, "maj13")) != oneNote.end());
}

TEST_CASE("alternatives: t4 small chords may repeat a root") {
    const auto rows = chordAlternatives(chord(1, "sus4"), cMajor);
    const auto oneNote = chordsIn(rows, Group::OneNoteDifferent);
    CHECK(std::find(oneNote.begin(), oneNote.end(), chord(6, "min")) != oneNote.end());
    checkCaption(rows, Group::OneNoteDifferent, chord(6, "maj"), "Keeps Db and Gb. Ab moves up to A#.");
}

TEST_CASE("alternatives: t5 exact candidates and drops") {
    const std::set<std::string_view> tritone{
        "7", "9", "13", "7#11", "7b5", "7#5", "7b9", "7#9", "7b13", "7#5b9", "7#5#9"
    };
    const std::set<std::string_view> majorThird{
        "maj", "min", "7", "m7", "maj7", "6", "m6", "add9", "madd9", "9", "m9", "maj9", "13", "m13", "maj13"
    };
    sweepSelections([&](Chord start, const Key& key) {
        const auto rows = chordAlternatives(start, key);
        const auto prior = priorSets(rows, Group::Bolder);
        std::vector<Chord> expected;
        const auto add = [&](Chord candidate) {
            if (prior.count(notes(candidate).to_ulong())) return;
            if ((notes(start) & notes(candidate)).any()) expected.push_back(candidate);
        };
        if (tritone.count(start.type->id)) add(chord((start.root + 6) % 12, "7"));
        if (majorThird.count(start.type->id)) {
            for (int offset : {8, 4}) {
                const Chord candidate{(start.root + offset) % 12, start.type};
                if (!fullyInKey(candidate, key)) add(candidate);
            }
        }
        CHECK(chordsIn(rows, Group::Bolder) == expected);
    });

    checkCaption(chordAlternatives(chord(1, "7b9"), cMajor), Group::Bolder, chord(7, "7"), "Keeps F, B and D.");
    const auto c7b5 = chordAlternatives(chord(0, "7b5"), cMajor);
    CHECK(chordsIn(c7b5, Group::Bolder).empty());
    const auto c7b5OneNote = chordsIn(c7b5, Group::OneNoteDifferent);
    CHECK(std::find(c7b5OneNote.begin(), c7b5OneNote.end(), chord(6, "7")) != c7b5OneNote.end());
    CHECK(chordsIn(chordAlternatives(chord(8, "maj"), cMajor), Group::Bolder) == std::vector<Chord>{chord(4, "maj")});
    checkCaption(chordAlternatives(chord(0, "7#11"), cMajor), Group::Bolder, chord(6, "7"), "Keeps E, Bb and F#.");
}

TEST_CASE("alternatives: spelling") {
    const auto e7 = chordAlternatives(chord(4, "7"), cMajor);
    checkCaption(e7, Group::SameRoot, chord(4, "maj7"), "D moves up to D#.");
    checkCaption(e7, Group::OneNoteDifferent, chord(1, "m7"), "Keeps E, G# and B. D moves down to Db.");
    checkCaption(e7, Group::Bolder, chord(10, "7"), "Keeps G# and D.");
    const Key gSharpMinor{{'G', 1}, Mode::HarmonicMinor};
    const Key eFlatMajor{{'E', -1}, Mode::Ionian};
    const Key fSharpMinor{{'F', 1}, Mode::Aeolian};
    CHECK(detail::sameRootSentence(chord(8, "maj7"), chord(8, "7"), gSharpMinor).text == "Fx moves down to F#.");
    CHECK(detail::sameRootSentence(chord(3, "5"), chord(3, "sus4"), eFlatMajor).text == "Adds Ab.");
    CHECK(detail::sameRootSentence(chord(6, "5"), chord(6, "sus2"), fSharpMinor).text == "Adds G#.");
}

TEST_CASE("alternatives: long captions") {
    checkCaption(chordAlternatives(chord(1, "11"), cMajor), Group::OneNoteDifferent, chord(3, "m11"),
                 "Keeps Db, Ab, Eb and Gb. B moves down to Bb.");
    const auto sentence = detail::oneNoteSentence(chord(0, "11"), chord(2, "m11"), cases::fFlatLocrian);
    CHECK(sentence.text == "Keeps Dbb, Abb, Ebb and Gbb. Cbb moves down to Bbb.");
    CHECK(sentence.spoken ==
          "Keeps D double flat, A double flat, E double flat and G double flat. C double flat moves down to B double flat.");
}

TEST_CASE("alternatives: outside tag") {
    const struct { Key key; const char* text; const char* spoken; } expected[] = {
        {cMajor, "outside C major", "outside C major"},
        {cases::aMinor, "outside A minor", "outside A minor"},
        {{{'F', 1}, Mode::Aeolian}, "outside F# minor", "outside F sharp minor"},
        {{{'G', 1}, Mode::HarmonicMinor}, "outside G# harmonic minor", "outside G sharp harmonic minor"},
        {{{'D', 0}, Mode::Dorian}, "outside D Dorian", "outside D Dorian"},
        {{{'D', 0}, Mode::Phrygian}, "outside D Phrygian", "outside D Phrygian"},
        {{{'F', 0}, Mode::Lydian}, "outside F Lydian", "outside F Lydian"},
        {{{'B', -1}, Mode::Mixolydian}, "outside Bb Mixolydian", "outside B flat Mixolydian"},
        {{{'B', 0}, Mode::Locrian}, "outside B Locrian", "outside B Locrian"},
        {{{'E', 0}, Mode::MelodicMinor}, "outside E melodic minor", "outside E melodic minor"},
    };
    for (const auto& item : expected) {
        const auto tag = outsideTag(item.key);
        CHECK(tag.text == item.text);
        CHECK(tag.spoken == item.spoken);
    }
}

TEST_CASE("alternatives: vocabulary") {
    const std::set<std::string> words{
        "Same", "root", "minor", "major", "no", "third", "Adds", "Leaves", "out", "moves", "up", "down", "to",
        "becomes", "Keeps", "and", "where", "you", "started", "outside", "harmonic", "melodic",
        "Dorian", "Phrygian", "Lydian", "Mixolydian", "Locrian"
    };
    const std::set<std::string> accidental{"", "#", "b", "x", "bb"};
    const auto checkWords = [&](std::string text) {
        for (char& c : text) {
            if (c == ',' || c == '.') c = ' ';
        }
        std::istringstream input(text);
        for (std::string word; input >> word;) {
            const bool note = word[0] >= 'A' && word[0] <= 'G' && accidental.count(word.substr(1));
            CAPTURE(word);
            CHECK((note || words.count(word)));
        }
    };
    sweepSelections([&](Chord start, const Key& key) {
        const auto rows = chordAlternatives(start, key);
        REQUIRE_FALSE(rows.empty());
        const std::string symbol = chordSymbol(start, key) + ',';
        REQUIRE(cases::startsWith(rows.front().sentence, symbol));
        checkWords(rows.front().sentence.substr(symbol.size()));
        for (auto i = std::next(rows.begin()); i != rows.end(); ++i) checkWords(i->sentence);
        checkWords(outsideTag(key).text);
    });
}

TEST_CASE("alternatives: spoken forms") {
    const auto c7 = detail::sameRootSentence(chord(0, "maj7"), chord(0, "7"), cMajor);
    CHECK(c7.text == "B moves down to Bb.");
    CHECK(c7.spoken == "B moves down to B flat.");
    const auto fx = detail::sameRootSentence(chord(8, "maj7"), chord(8, "7"), {{'G', 1}, Mode::HarmonicMinor});
    CHECK(fx.spoken == "F double sharp moves down to F sharp.");
    const auto rows = chordAlternatives(chord(7, "maj"), cMajor);
    REQUIRE_FALSE(rows.empty());
    CHECK(rows.front().spoken == "Where you started.");
}

TEST_CASE("alternatives: sweep") {
    sweepSelections([](Chord start, const Key& key) {
        const auto rows = chordAlternatives(start, key);
        REQUIRE(rows.size() >= 3);
        CHECK(rows.front().chord == start);
        CHECK(rows.front().group == Group::Start);
        std::array<int, 4> sizes{};
        std::set<unsigned long> used;
        std::set<PitchClass> oneNoteRoots;
        auto previous = Group::Start;
        for (const auto& row : rows) {
            CAPTURE(row.chord.root);
            CAPTURE(row.chord.type->id);
            CAPTURE(row.sentence);
            CHECK(used.insert(notes(row.chord).to_ulong()).second);
            CHECK(row.group >= previous);
            previous = row.group;
            ++sizes.at(static_cast<std::size_t>(row.group));
            if (row.group != Group::Start) CHECK(row.chord != start);
            if (row.group == Group::OneNoteDifferent && notes(start).count() >= 4) {
                CHECK(oneNoteRoots.insert(row.chord.root).second);
            }
            const auto change = cases::compareNotes(start, row.chord);
            CHECK(row.change.kept == change.kept);
            CHECK(row.change.lost == change.lost);
            CHECK(row.change.gained == change.gained);
            CHECK(cases::validSentence(start, row, key));
            CHECK(cases::validSentence(start, row, key, true));
            CHECK(row.outsideKey == !fullyInKey(row.chord, key));
        }
        CHECK(sizes[0] == 1);
        for (std::size_t i = 1; i < sizes.size(); ++i) CHECK(sizes[i] <= 3);
    });
}

TEST_CASE("alternatives: deterministic") {
    sweepSelections([](Chord start, const Key& key) {
        const auto first = chordAlternatives(start, key);
        REQUIRE_FALSE(first.empty());
        const auto second = chordAlternatives(start, key);
        REQUIRE(first.size() == second.size());
        for (std::size_t i = 0; i < first.size(); ++i) {
            const auto& a = first[i];
            const auto& b = second[i];
            CHECK(a.chord == b.chord);
            CHECK(a.group == b.group);
            CHECK(a.change.kept == b.change.kept);
            CHECK(a.change.lost == b.change.lost);
            CHECK(a.change.gained == b.change.gained);
            CHECK(a.sentence == b.sentence);
            CHECK(a.spoken == b.spoken);
            CHECK(a.outsideKey == b.outsideKey);
        }
    });
}

TEST_CASE("alternatives: table format and sweep counts") {
    const auto start = chord(7, "maj");
    const auto rows = chordAlternatives(start, cMajor);
    const auto formatted = cases::formatCase("g-in-c", cMajor, rows);
    CHECK(cases::startsWith(formatted, "# g-in-c | C Ionian | 7 alternatives\n"));
    CHECK(formatted.find("Start | G {7:maj} | G, where you started. | false | V\n") != std::string::npos);
    CHECK(formatted.find("Same root | Gm {7:min} | Same root, minor. | true | v\n") != std::string::npos);
    CHECK(formatted.find("One note different | Em {4:min} | Keeps G and B. D moves up to E. | false | iii\n") !=
          std::string::npos);
    CHECK(formatted.find("Bolder | Eb {3:maj} | Keeps G. | true | bIII\n") != std::string::npos);
    CHECK(std::count(formatted.begin(), formatted.end(), '\n') == 9);

    cases::SweepCounts counts;
    cases::countSelection(counts, start, cMajor, rows);
    CHECK(counts.selections == 1);
    CHECK(counts.alternatives == 7);
    CHECK(counts.groups == std::array<std::size_t, 3>{3, 2, 2});
    CHECK(counts.sameRootRules == std::array<std::size_t, 7>{1, 2, 0, 0, 0, 0, 0});
    CHECK(counts.minimum == 7);
    CHECK(counts.maximum == 7);
    CHECK(counts.empty == 0);
    CHECK(counts.allOutside == 0);
    CHECK(counts.listSizes == std::map<std::size_t, std::size_t>{{7, 1}});
    CHECK(counts.sameRootPairs.size() == 3);
    CHECK(counts.duplicateSets == 0);
    CHECK(counts.overCapGroups == 0);
    CHECK(counts.failedSentences == 0);
    CHECK(counts.repeatedT4Roots == 0);
}
