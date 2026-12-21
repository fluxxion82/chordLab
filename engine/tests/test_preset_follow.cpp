#include "doctest.h"
#include "follow_cases.h"
#include "golden_file.h"

#include "chordlab/applied.h"
#include "chordlab/document.h"
#include "chordlab/harmony.h"
#include "chordlab/preset_follow.h"
#include "chordlab/suggest.h"
#include "chordlab/variations.h"

#include <algorithm>
#include <array>
#include <climits>
#include <initializer_list>
#include <numeric>

using namespace chordlab;

namespace {

const Key kC{{'C', 0}, Mode::Ionian};
const PresetStep c{1, 0, "maj", 4}, f{4, 0, "maj", 4}, g{5, 0, "maj", 4};
const PresetStep am{6, 0, "min", 4}, em{3, 0, "min", 4}, dm7{2, 0, "m7", 4};
const PresetStep g7{5, 0, "7", 4}, cm7{1, 0, "maj7", 4};
const PresetStep c7{1, 0, "7", 4}, f7{4, 0, "7", 4};
const Preset axis{"axis", "Axis", "Pop", Tonality::Major, {c, g, am, f}};
const Preset sensitive{"sensitive", "Sensitive", "Pop", Tonality::Major, {am, f, c, g}};
const Preset dooWop{"doo-wop", "Doo-wop", "Pop", Tonality::Major, {c, am, f, g}};
const Preset pachelbel{"pachelbel", "Pachelbel", "Pop", Tonality::Major, {c, g, am, em, f, c, f, g}};
const Preset blues{"blues", "Blues", "Blues", Tonality::Any,
                   {c7, c7, c7, c7, f7, f7, c7, c7, g7, f7, c7, g7}};
const Preset quickBlues{"quick", "Quick", "Blues", Tonality::Any,
                        {c7, f7, c7, c7, f7, f7, c7, c7, g7, f7, c7, g7}};

Preset preset(const char* id, std::initializer_list<PresetStep> steps, const char* genre = "Pop") {
    return Preset{id, id, genre, Tonality::Any, steps};
}

Chord chord(PitchClass root, const char* type = "maj") {
    return {root, &chordType(type)};
}

PresetStep withBeats(PresetStep step, double beats) {
    step.beats = beats;
    return step;
}

FollowInput inputFrom(const Preset& reference) {
    return {resolvePreset(reference, kC), {}, {}, kC, {4, 4}, {}};
}

FollowInput inputFrom(std::initializer_list<PresetStep> steps) {
    return inputFrom(preset("reference", steps));
}

const FollowRow* rowOf(const std::vector<FollowRow>& rows, FollowKind kind) {
    const auto row = std::find_if(rows.begin(), rows.end(), [kind](const FollowRow& r) { return r.kind == kind; });
    return row == rows.end() ? nullptr : &*row;
}

void checkClose(const FollowInput& input, const std::vector<Preset>& library, const char* id, FollowReason reason) {
    const auto rows = followingPresets(input, library);
    REQUIRE_FALSE(rows.empty());
    CHECK(rows.front().kind == FollowKind::Close);
    CHECK(rows.front().presetId == id);
    CHECK(rows.front().reason == reason);
}

}  // namespace

TEST_CASE("follow: empty reference gives no rows") {
    auto input = inputFrom(axis);
    input.reference.clear();
    input.hasRoom = [](const FollowSteps&) { FAIL("empty input queried room"); return true; };
    const std::vector<Preset> library{sensitive};
    CHECK(followingPresets(input, library).empty());
}

TEST_CASE("follow: empty hasRoom means room") {
    const std::vector<Preset> library{sensitive};
    checkClose(inputFrom(axis), library, "sensitive", FollowReason::Reorder);
}

TEST_CASE("follow: identity is root and type") {
    const std::vector<Preset> library{preset("different-type", {g, cm7}), preset("different-root", {f, g})};
    const auto rows = followingPresets(inputFrom({c, g}), library);
    CHECK(rowOf(rows, FollowKind::Close) == nullptr);
    const auto* sameRoots = rowOf(rows, FollowKind::SameRoots);
    CHECK(sameRoots == nullptr);  // G–CΔ7 also changes the root order.
}

TEST_CASE("follow: reorder needs the same multiset") {
    const std::vector<Preset> first{sensitive}, second{dooWop};
    checkClose(inputFrom(axis), first, "sensitive", FollowReason::Reorder);
    checkClose(inputFrom(axis), second, "doo-wop", FollowReason::Reorder);
    const std::vector<Preset> repeated{preset("same-multiplicities", {c, f, c, g})};
    checkClose(inputFrom({c, c, f, g}), repeated, "same-multiplicities", FollowReason::Reorder);
}

TEST_CASE("follow: same set is not a reorder") {
    const std::vector<Preset> quick{quickBlues}, three{preset("three", {c, f, g, f})}, longer{pachelbel};
    checkClose(inputFrom(blues), quick, "quick", FollowReason::SameSet);
    checkClose(inputFrom({c, f, g}), three, "three", FollowReason::SameSet);
    checkClose(inputFrom(dooWop), longer, "pachelbel", FollowReason::Keeps);
}

TEST_CASE("follow: runs equal are excluded") {
    auto extraC7 = blues;
    extraC7.steps.insert(extraC7.steps.begin(), c7);
    auto dance = sensitive;
    for (auto& step : dance.steps) step.beats = 2;
    const std::vector<Preset> first{dooWop}, second{blues}, third{dance};
    CHECK(followingPresets(inputFrom({c, c, am, f, g}), first).empty());
    CHECK(followingPresets(inputFrom(extraC7), second).empty());
    CHECK(followingPresets(inputFrom(sensitive), third).empty());
}

TEST_CASE("follow: whole repeats are excluded") {
    for (const auto& pattern : {axis, preset("closed", {c, g, c}), preset("runs", {f, f, g, c, c})}) {
        CAPTURE(pattern.id);
        for (int copies : {2, 4}) {
            CAPTURE(copies);
            auto repeated = preset("repeated", {});
            for (int i = 0; i < copies; ++i) {
                for (const auto& step : pattern.steps) {
                    repeated.steps.push_back(withBeats(step, step.beats / copies));
                }
            }
            const std::vector<Preset> single{pattern}, multiple{repeated};
            CHECK(followingPresets(inputFrom(repeated), single).empty());
            CHECK(followingPresets(inputFrom(pattern), multiple).empty());
        }
    }
    const std::vector<Preset> closed{preset("closed", {c, g, c})};
    CHECK(followingPresets(inputFrom({c, g, c, g, c}), closed).empty());
    checkClose(inputFrom({c, g, c, g}), closed, "closed", FollowReason::SameSet);
    checkClose(inputFrom({c, g, c, f, c}), closed, "closed", FollowReason::Keeps);
}

TEST_CASE("follow: close needs two shared") {
    const std::vector<Preset> library{preset("one-shared", {c, c, f})};
    const auto rows = followingPresets(inputFrom({c, g, am}), library);
    CHECK(rowOf(rows, FollowKind::Close) == nullptr);
}

TEST_CASE("follow: keeps names reference order") {
    const std::vector<Preset> library{preset("keeps", {f, c, am, em})};
    const auto rows = followingPresets(inputFrom({am, am, c, f, g}), library);
    REQUIRE_FALSE(rows.empty());
    CHECK(rows.front().reason == FollowReason::Keeps);
    CHECK(rows.front().named == std::vector<Chord>{chord(9, "min"), chord(0)});
    CHECK_FALSE(rows.front().note);
}

TEST_CASE("follow: most shared wins") {
    const std::vector<Preset> library{preset("two", {f, c, f, em}), preset("three", {c, g, f, em})};
    checkClose(inputFrom(axis), library, "three", FollowReason::Keeps);
}

TEST_CASE("follow: reorder before same set before keeps") {
    const auto sameSet = preset("same-set", {f, c, g, am, g});
    const std::vector<Preset> withReorder{pachelbel, sameSet, sensitive}, withoutReorder{pachelbel, sameSet};
    checkClose(inputFrom(axis), withReorder, "sensitive", FollowReason::Reorder);
    checkClose(inputFrom(axis), withoutReorder, "same-set", FollowReason::SameSet);
}

TEST_CASE("follow: start conditions") {
    auto input = inputFrom({c, dm7, g7});
    input.before = chord(7, "7");
    const auto close = preset("close", {g7, c, dm7});
    const auto start = preset("start", {dm7, g7, cm7, cm7});
    const std::vector<Preset> library{close, start};
    const auto rows = followingPresets(input, library);
    REQUIRE(rowOf(rows, FollowKind::Start));
    CHECK(rowOf(rows, FollowKind::Start)->presetId == "start");  // two of four steps, not two of three identities

    auto blocked = [&](const FollowInput& ref, const Preset& candidate) {
        const std::vector<Preset> pair{close, candidate};
        const auto result = followingPresets(ref, pair);
        REQUIRE(rowOf(result, FollowKind::Close));
        CHECK(rowOf(result, FollowKind::Close)->presetId == "close");
        CHECK(rowOf(result, FollowKind::Start) == nullptr);
    };
    blocked(input, preset("reference-root", {cm7, dm7, g7, cm7}));
    blocked(input, preset("close-root", {g7, dm7, cm7, cm7}));
    blocked(input, preset("too-many-shared", {dm7, g7, cm7, g7}));
    blocked(input, preset("outside", {dm7, g7, cm7, {1, 0, "aug", 4}}));
    blocked(input, preset("too-short", {withBeats(dm7, 1), withBeats(g7, 1),
                                       withBeats(cm7, 1), withBeats(cm7, 1)}));
    input.before = chord(6);
    input.after = chord(0);  // the outgoing match cannot rescue a failed incoming match
    blocked(input, start);
}

TEST_CASE("follow: starts on note is first up from tonic") {
    auto input = inputFrom(axis);
    input.key = {{'F', 0}, Mode::Ionian};
    input.reference = resolvePreset(axis, input.key);
    input.before = chord(0);
    const std::vector<Preset> library{preset("start", {{5, 0, "7", 4}, {2, 0, "m7", 4}})};
    const auto rows = followingPresets(input, library);
    const auto* start = rowOf(rows, FollowKind::Start);
    REQUIRE(start);
    CHECK(start->reason == FollowReason::StartsOn);
    CHECK(start->named == std::vector<Chord>{chord(0, "7"), chord(0)});
    CHECK(start->note == 7);  // C, E and G qualify; G is first after F.
}

TEST_CASE("follow: ends on when nothing before") {
    auto input = inputFrom(axis);
    input.after = chord(0);
    const std::vector<Preset> library{preset("end", {dm7, g7})};
    const auto rows = followingPresets(input, library);
    const auto* start = rowOf(rows, FollowKind::Start);
    REQUIRE(start);
    CHECK(start->reason == FollowReason::EndsOn);
    CHECK(start->named == std::vector<Chord>{chord(7, "7"), chord(0)});
    CHECK(start->note == 7);
}

TEST_CASE("follow: no neighbours no start") {
    const std::vector<Preset> library{preset("start", {dm7, g7})};
    const auto rows = followingPresets(inputFrom(axis), library);
    CHECK(rowOf(rows, FollowKind::Start) == nullptr);
}

TEST_CASE("follow: shared note") {
    const auto input = inputFrom({c, am});
    const std::vector<Preset> library{preset("shares-e", {em, cm7})}, miss{preset("missing", {em, g})};
    const auto rows = followingPresets(input, library);
    const auto* shared = rowOf(rows, FollowKind::SharedNote);
    REQUIRE(shared);
    CHECK(shared->reason == FollowReason::SharedNote);
    CHECK(shared->note == 4);
    CHECK(shared->named.empty());
    const auto missing = followingPresets(input, miss);
    CHECK(rowOf(missing, FollowKind::SharedNote) == nullptr);
}

TEST_CASE("follow: same roots names first difference") {
    const std::vector<Preset> library{preset("coloured", {c, g7, cm7, {4, 0, "maj7", 4}})};
    const auto rows = followingPresets(inputFrom({c, g, c, f}), library);
    const auto* sameRoots = rowOf(rows, FollowKind::SameRoots);
    REQUIRE(sameRoots);
    CHECK(sameRoots->reason == FollowReason::SameRoots);
    CHECK(sameRoots->named == std::vector<Chord>{chord(7), chord(7, "7")});
    CHECK_FALSE(sameRoots->note);
}

TEST_CASE("follow: same roots has no key condition") {
    const std::vector<Preset> library{preset("outside", {{1, 0, "aug", 4}, g7})};
    const auto rows = followingPresets(inputFrom({c, g}), library);
    REQUIRE(rowOf(rows, FollowKind::SameRoots));
    CHECK(rowOf(rows, FollowKind::SameRoots)->presetId == "outside");
}

TEST_CASE("follow: second close after reorder") {
    const std::vector<Preset> library{sensitive, preset("with-new-chord", {g, c, am, f, em}), dooWop};
    const auto rows = followingPresets(inputFrom(axis), library);
    const auto* second = rowOf(rows, FollowKind::SecondClose);
    REQUIRE(second);
    CHECK(second->presetId == "with-new-chord");
    CHECK(second->reason == FollowReason::Keeps);
    CHECK(second->named == std::vector<Chord>{chord(0), chord(7)});
}

TEST_CASE("follow: second close after same set") {
    const std::vector<Preset> library{quickBlues, preset("other-set", {g7, f7, c7}), preset("jazz", {c7, f7, dm7, g7})};
    const auto rows = followingPresets(inputFrom(blues), library);
    REQUIRE(rowOf(rows, FollowKind::SecondClose));
    CHECK(rowOf(rows, FollowKind::SecondClose)->presetId == "jazz");
}

TEST_CASE("follow: no second close after keeps or without close") {
    const std::vector<Preset> keeps{pachelbel, preset("less", {g, c, em})};
    const std::vector<Preset> noClose{preset("no-close", {cm7, dm7})};
    const auto rows = followingPresets(inputFrom(axis), keeps);
    REQUIRE_FALSE(rows.empty());
    CHECK(rows.front().reason == FollowReason::Keeps);
    CHECK(rowOf(rows, FollowKind::SecondClose) == nullptr);
    const auto unrelated = followingPresets(inputFrom(axis), noClose);
    CHECK(rowOf(unrelated, FollowKind::SecondClose) == nullptr);
}

TEST_CASE("follow: a keeps close cannot leave a reorder or same set for second close") {
    const auto sameSet = preset("same-set", {f, c, g, am, g});
    const std::vector<Preset> keeps{pachelbel}, reordered{pachelbel, sensitive}, newPattern{pachelbel, sameSet};
    checkClose(inputFrom(axis), keeps, "pachelbel", FollowReason::Keeps);
    checkClose(inputFrom(axis), reordered, "sensitive", FollowReason::Reorder);
    checkClose(inputFrom(axis), newPattern, "same-set", FollowReason::SameSet);
}

TEST_CASE("follow: duplicates filtered before best") {
    const auto duplicate = preset("duplicate-endpoints", {am, f, em, c, g});
    const auto other = preset("other", {g, c, em, am});
    const std::vector<Preset> library{sensitive, duplicate, other};
    const auto rows = followingPresets(inputFrom(axis), library);
    REQUIRE(rowOf(rows, FollowKind::SecondClose));
    CHECK(rowOf(rows, FollowKind::SecondClose)->presetId == "other");
}

TEST_CASE("follow: at most three") {
    auto input = inputFrom(axis);
    input.before = chord(5);
    const std::vector<Preset> library{sensitive, pachelbel, preset("start", {f, dm7}),
                                     preset("roots", {cm7, g7, am, f})};
    const auto rows = followingPresets(input, library);
    REQUIRE(rows.size() == 3);
    CHECK(rows[0].kind == FollowKind::Close);
    CHECK(rows[1].kind == FollowKind::Start);
    CHECK(rows[2].kind == FollowKind::SameRoots);
}

TEST_CASE("follow: pool") {
    auto input = inputFrom(axis);
    input.before = chord(9, "min");
    input.after = chord(7);
    auto wrongFamily = dooWop;
    wrongFamily.tonality = Tonality::Minor;
    auto tooLong = dooWop;
    tooLong.steps.front().beats = 32;
    const std::vector<Preset> excluded{wrongFamily, axis, tooLong, sensitive}, fits{dooWop};
    CHECK(followingPresets(input, excluded).empty());
    checkClose(input, fits, "doo-wop", FollowReason::Reorder);  // only the outgoing endpoint repeats
    input.hasRoom = [](const FollowSteps&) { return false; };
    CHECK(followingPresets(input, fits).empty());
}

TEST_CASE("follow: half and twice thresholds exact") {
    auto input = inputFrom({c, g, am, f});
    input.before = chord(5);
    const std::vector<Preset> half{preset("half", {dm7, g7})};
    auto belowHalf = half;
    belowHalf.front().steps.front().beats -= 0.25;
    const auto halfRows = followingPresets(input, half);
    REQUIRE(rowOf(halfRows, FollowKind::Start));
    const auto shortRows = followingPresets(input, belowHalf);
    CHECK(rowOf(shortRows, FollowKind::Start) == nullptr);

    auto twice = sensitive;
    for (auto& step : twice.steps) step.beats = 8;
    auto beyond = twice;
    beyond.steps.front().beats += 0.25;
    const std::vector<Preset> atLimit{twice}, overLimit{beyond};
    checkClose(input, atLimit, "sensitive", FollowReason::Reorder);
    CHECK(followingPresets(input, overLimit).empty());
}

TEST_CASE("follow: preferences in order") {
    const auto reference = preset("ref", {c, g, am, f}, "Pop");
    auto input = inputFrom(reference);
    const auto outside = preset("outside", {c, {4, 0, "min", 4}, g}, "Other");
    const auto inKey = preset("in-key", {c, em, g}, "Other");
    const auto pop = preset("pop", {c, em, g}, "Pop");
    const auto highColour = preset("high-colour", {c, cm7, dm7, g7, g});
    const auto distant = preset("distant", {g, c, em});
    const auto tied = preset("tied", {c, em, g});
    const std::vector<Preset> strict{reference, outside, inKey};
    const std::vector<Preset> genre{reference, inKey, pop};
    const std::vector<Preset> colour{reference, highColour, pop};
    const std::vector<Preset> order{reference, pop, tied};
    checkClose(input, strict, "in-key", FollowReason::Keeps);
    checkClose(input, genre, "pop", FollowReason::Keeps);
    checkClose(input, colour, "pop", FollowReason::Keeps);
    checkClose(input, order, "pop", FollowReason::Keeps);
    // The remaining tie-break is scored by the engine; put the worse seam first.
    const auto scores = suggestionHundredths(nullptr, {chord(0), chord(7)}, kC, kC);
    REQUIRE(scores[0] != scores[1]);
    auto seam = scores[0] > scores[1] ? std::vector<Preset>{distant, pop} : std::vector<Preset>{pop, distant};
    checkClose(input, seam, seam.back().id, FollowReason::Keeps);
}

TEST_CASE("follow: genre from text not address") {
    char genre1[] = "Pop", genre2[] = "Pop";
    const auto ref = preset("reference", {c, g, am, f}, genre1);
    const std::vector<Preset> library{ref, preset("other", {c, em, g}, "other"), preset("match", {c, em, g}, genre2)};
    checkClose(inputFrom(ref), library, "match", FollowReason::Keeps);
}

TEST_CASE("follow: genre unknown on disagreement") {
    const auto ref = preset("reference", {c, g, am, f}, "Pop");
    auto nonFitting = preset("other-reference", {c, g, am, f}, "Rock");
    nonFitting.tonality = Tonality::Minor;
    std::vector<Preset> library{ref, nonFitting, preset("first", {c, em, g}, "Rock"), preset("later", {c, em, g})};
    checkClose(inputFrom(ref), library, "first", FollowReason::Keeps);
    std::swap(library[0], library[1]);
    checkClose(inputFrom(ref), library, "first", FollowReason::Keeps);
}

TEST_CASE("follow: genre known when matches agree") {
    const auto ref = preset("reference", {c, g, am, f}, "Pop");
    char alsoPop[] = "Pop";
    const std::vector<Preset> library{ref, preset("another-reference", {c, g, am, f}, alsoPop),
                                      preset("first", {c, em, g}, "Rock"), preset("later", {c, em, g})};
    checkClose(inputFrom(ref), library, "later", FollowReason::Keeps);
}

TEST_CASE("follow: genre needs exact lengths") {
    const auto slow = preset("slow", {c, g, am, f}, "Pop");
    auto fast = preset("fast", {c, g, am, f}, "Dance");
    for (auto& step : fast.steps) step.beats = 2;
    const std::vector<Preset> library{slow, fast, preset("dance", {c, em, g}, "Dance"), preset("pop", {c, em, g})};
    checkClose(inputFrom(slow), library, "pop", FollowReason::Keeps);
    checkClose(inputFrom(fast), library, "dance", FollowReason::Keeps);
    auto edited = inputFrom(slow);
    edited.reference.front().second += 0.25;
    checkClose(edited, library, "dance", FollowReason::Keeps);
}

TEST_CASE("follow: median colour averages middle pair") {
    const auto input = inputFrom({c, c, dm7, dm7});  // median (1 + 5) / 2 = 3
    const PresetStep cadd9{1, 0, "add9", 4}, c6{1, 0, "6", 4}, csus{1, 0, "sus2", 4};
    // Only the second median (2.5) is within one level. Truncating 4.5 would admit the first.
    const std::vector<Preset> library{preset("farther", {c, cadd9, cm7, dm7}), preset("nearer", {c, csus, c6, dm7})};
    checkClose(input, library, "nearer", FollowReason::Keeps);
}

TEST_CASE("follow: colour ordinals") {
    const std::array ids{"5", "maj", "sus4", "6", "add9", "maj7", "maj9"};
    for (std::size_t i = 0; i < ids.size(); ++i) {
        CHECK(static_cast<std::size_t>(colourLevel(chordType(ids[i]))) == i);
    }
}

TEST_CASE("follow: in key borrowed applied") {
    auto input = inputFrom({c, g});
    input.before = chord(5);
    const PresetStep fm{4, 0, "min", 4}, a7{6, 0, "7", 4}, outside{1, 0, "aug", 4};
    CHECK(fullyInKey(chord(5), kC));
    REQUIRE(borrowedFrom(chord(5, "min"), kC));
    CHECK_FALSE(fullyInKey(chord(9, "7"), kC));
    CHECK_FALSE(borrowedFrom(chord(9, "7"), kC));
    const auto applied = appliedChords(kC);
    CHECK(std::any_of(applied.begin(), applied.end(), [](const AppliedChord& a) { return a.chord == chord(9, "7"); }));
    const std::array<std::pair<PresetStep, bool>, 4> eligibility{{{f, true}, {fm, true}, {a7, true}, {outside, false}}};
    for (const auto& [step, eligible] : eligibility) {
        const auto typeId = step.typeId;
        CAPTURE(typeId);
        const std::vector<Preset> library{preset("test", {dm7, step})};
        const auto rows = followingPresets(input, library);
        CHECK((rowOf(rows, FollowKind::Start) != nullptr) == eligible);
    }
}

TEST_CASE("follow: seam scores survive sparse library indices") {
    auto input = inputFrom(axis);
    input.before = chord(5);
    input.after = chord(2, "m7");
    const auto a = preset("a", {c, em, g});
    const auto b = preset("b", {g, em, c});
    const auto invalid = preset("invalid", {{1, 0, "unknown", 4}});
    const auto empty = preset("empty", {});
    const auto entry = suggestionHundredths(&*input.before, {chord(0), chord(7)}, kC, kC);
    const auto exit = leadHundredths({chord(7), chord(0)}, *input.after, kC, kC);
    REQUIRE(entry[0] + exit[0] != entry[1] + exit[1]);
    const auto& better = entry[0] + exit[0] > entry[1] + exit[1] ? a : b;
    const auto& worse = &better == &a ? b : a;
    const std::vector<Preset> library{empty, axis, invalid, worse, invalid, axis, better};
    const auto rows = followingPresets(input, library);
    REQUIRE_FALSE(rows.empty());
    CHECK(rows.front().presetId == better.id);
    CHECK(rows.front().libraryIndex == 6);
}

TEST_CASE("follow: invalid presets skipped") {
    const std::vector<Preset> library{preset("empty", {}), preset("unknown", {c, {1, 0, "unknown", 4}}),
                                      preset("null-type", {{1, 0, nullptr, 4}}), sensitive};
    auto input = inputFrom(axis);
    int roomChecks = 0;
    input.hasRoom = [&](const FollowSteps&) { ++roomChecks; return true; };
    checkClose(input, library, "sensitive", FollowReason::Reorder);
    CHECK(roomChecks == 1);
}

TEST_CASE("follow: deterministic") {
    const auto a = preset("a", {c, em, g}), b = preset("b", {c, em, g});
    const std::vector<Preset> library{a, b};
    const auto input = inputFrom(axis);
    const auto first = followingPresets(input, library);
    REQUIRE(first.size() == 1);
    for (int i = 0; i < 5; ++i) {
        const auto rows = followingPresets(input, library);
        REQUIRE(rows.size() == first.size());
        CHECK(rows.front().presetId == first.front().presetId);
        CHECK(rows.front().steps == first.front().steps);
        CHECK(rows.front().named == first.front().named);
        CHECK(rows.front().reason == first.front().reason);
        CHECK(rows.front().kind == first.front().kind);
        CHECK(rows.front().note == first.front().note);
    }
}

namespace {

DocumentStore makeStore(const std::vector<FollowSteps>& sections, bool loop = true, bool sectioned = true,
                        Key key = kC, int nextId = 0, int nextSectionId = 0) {
    Document doc;
    doc.projectKey = doc.browsedKey = key;
    doc.progressionLoop = loop;
    int id = 1;
    for (const auto& steps : sections) {
        if (sectioned) {
            const int index = static_cast<int>(doc.sections.size());
            doc.sections.push_back({index + 1, "Section", index % kNumSectionColours, id - 1});
        }
        for (const auto& [ch, beats] : steps) doc.events.push_back({id++, ch, beats, 100});
    }
    DocumentStore store;
    store.replace(std::move(doc), nextId ? nextId : id, nextSectionId);
    return store;
}

}  // namespace

TEST_CASE("follow: fractional beats at twice the reference length") {
    for (const auto& beats : {std::array{0.3, 0.3, 0.9, 2.5}, std::array{0.3, 2.5, 0.3, 0.9}}) {
        CAPTURE(beats[1]);
        const auto store = makeStore({{{chord(0), beats[0]}, {chord(7), beats[1]},
                                       {chord(9, "min"), beats[2]}, {chord(5), beats[3]}}});
        const auto rows = followingPresets(store, {FollowPlace::End, 0});
        REQUIRE(rows.size() == 2);
        CHECK(rows[0].presetId == "edm-major");
        CHECK(rows[0].kind == FollowKind::Close);
        CHECK(rows[0].reason == FollowReason::Reorder);
        CHECK(rows[1].presetId == "gospel-walk-up");
        CHECK(rows[1].kind == FollowKind::SecondClose);
        CHECK(rows[1].reason == FollowReason::Keeps);
    }
}

TEST_CASE("follow: fractional beats at half the reference length") {
    for (const auto& beats : {std::array{0.3, 0.3, 0.6, 1.8, 13.0}, std::array{0.3, 13.0, 1.8, 0.3, 0.6}}) {
        CAPTURE(beats[1]);
        const auto store = makeStore({{{chord(9, "min"), beats[0]}, {chord(9, "min"), beats[1]},
                                       {chord(5), beats[2]}, {chord(0), beats[3]}, {chord(7), beats[4]}}});
        const auto rows = followingPresets(store, {FollowPlace::End, 0});
        const auto* start = rowOf(rows, FollowKind::Start);
        REQUIRE(start);
        CHECK(start->presetId == "iii-vi-ii-v");
    }
}

TEST_CASE("follow input: neighbours") {
    const FollowSteps first{{chord(0), 1}, {chord(2, "min"), 2}};
    const FollowSteps middle{{chord(4, "min"), 3}, {chord(5), 4}};
    const FollowSteps last{{chord(7), 5}, {chord(9, "min"), 6}};
    for (bool loop : {true, false}) {
        CAPTURE(loop);
        const auto store = makeStore({first, middle, last}, loop);
        const auto wrapBefore = loop ? std::optional<Chord>{last.back().first} : std::nullopt;
        const auto wrapAfter = loop ? std::optional<Chord>{first.front().first} : std::nullopt;
        auto check = [&](FollowAt at, const FollowSteps& reference, std::optional<Chord> before, std::optional<Chord> after) {
            CAPTURE(static_cast<int>(at.place));
            CAPTURE(at.sectionId);
            const auto input = followInput(store, at);
            REQUIRE(input);
            CHECK(input->reference == reference);
            CHECK(input->before == before);
            CHECK(input->after == after);
        };
        check({FollowPlace::Before, 1}, first, wrapBefore, first.front().first);
        check({FollowPlace::Before, 2}, middle, first.back().first, middle.front().first);
        check({FollowPlace::Before, 3}, last, middle.back().first, last.front().first);
        check({FollowPlace::After, 1}, first, first.back().first, middle.front().first);
        check({FollowPlace::After, 2}, middle, middle.back().first, last.front().first);
        check({FollowPlace::After, 3}, last, last.back().first, wrapAfter);
        check({FollowPlace::Replace, 1}, first, wrapBefore, middle.front().first);
        check({FollowPlace::Replace, 2}, middle, first.back().first, last.front().first);
        check({FollowPlace::Replace, 3}, last, middle.back().first, wrapAfter);
        check({FollowPlace::End, -9}, last, last.back().first, wrapAfter);
    }
}

TEST_CASE("follow input: sole section replace has no neighbours") {
    const auto steps = resolvePreset(axis, kC);
    for (bool loop : {true, false}) {
        const auto store = makeStore({steps}, loop);
        const auto input = followInput(store, {FollowPlace::Replace, 1});
        REQUIRE(input);
        CHECK(input->reference == steps);
        CHECK_FALSE(input->before);
        CHECK_FALSE(input->after);
    }
}

TEST_CASE("follow input: unsectioned end uses all chords") {
    const auto steps = resolvePreset(axis, kC);
    for (bool loop : {true, false}) {
        const auto store = makeStore({steps}, loop, false);
        const auto input = followInput(store, {FollowPlace::End, 0});
        REQUIRE(input);
        CHECK(input->reference == steps);
        CHECK(input->before == steps.back().first);
        CHECK(input->after == (loop ? std::optional<Chord>{steps.front().first} : std::nullopt));
    }
}

TEST_CASE("follow input: empty song is nullopt") {
    const DocumentStore store;
    for (auto place : {FollowPlace::End, FollowPlace::Before, FollowPlace::After, FollowPlace::Replace}) {
        CHECK_FALSE(followInput(store, {place, 1}));
        CHECK(followingPresets(store, {place, 1}).empty());
    }
}

TEST_CASE("follow input: unknown section is nullopt") {
    const auto steps = resolvePreset(axis, kC);
    for (bool sectioned : {true, false}) {
        const auto store = makeStore({steps}, true, sectioned);
        for (auto place : {FollowPlace::Before, FollowPlace::After, FollowPlace::Replace}) {
            CHECK_FALSE(followInput(store, {place, 42}));
            CHECK(followingPresets(store, {place, 42}).empty());
        }
    }
}

TEST_CASE("follow input: variation section reads its current chords") {
    const auto source = resolvePreset(axis, kC);
    auto store = makeStore({source, resolvePreset(sensitive, kC)});
    auto doc = store.doc();
    doc.sections[1].variation = SectionVariation{VariationKind::Ending, 0, 1};
    store.replace(std::move(doc), store.nextId());
    REQUIRE(store.replaceChord(5, chord(2, "m7")));
    store.setInversion(5, 1);
    store.setOctave(5, -1);
    auto expected = resolvePreset(sensitive, kC);
    expected.front().first = chord(2, "m7");
    const auto input = followInput(store, {FollowPlace::After, 2});
    REQUIRE(input);
    CHECK(input->reference == expected);
    CHECK(store.doc().sections[1].variation.has_value());
}

TEST_CASE("follow input: long reference is used whole") {
    const auto* record = findPreset("pachelbel");
    const auto* axisRecord = findPreset("axis");
    REQUIRE(record);
    REQUIRE(axisRecord);
    const auto once = resolvePreset(*record, kC);
    FollowSteps steps;
    for (int i = 0; i < 4; ++i) steps.insert(steps.end(), once.begin(), once.end());
    const auto store = makeStore({steps});
    const auto input = followInput(store, {FollowPlace::End, 0});
    REQUIRE(input);
    CHECK(input->reference.size() == 32);
    CHECK(std::accumulate(input->reference.begin(), input->reference.end(), 0.0,
                         [](double beats, const auto& step) { return beats + step.second; }) == 128);
    const auto axisSteps = resolvePreset(*axisRecord, kC);
    CHECK(store.progressionRefusal(axisSteps, ProgressionLoad::Append) == ProgressionRefusal::None);
    CHECK(input->hasRoom(axisSteps));
    const std::vector<Preset> library{*axisRecord};
    checkClose(*input, library, "axis", FollowReason::Keeps);
}

TEST_CASE("follow input: room") {
    const auto steps = resolvePreset(axis, kC);
    const auto contender = resolvePreset(sensitive, kC);
    using Refusal = ProgressionRefusal;
    auto checkEnd = [&](const DocumentStore& store, Refusal expected) {
        const auto input = followInput(store, {FollowPlace::End, 0});
        REQUIRE(input);
        const auto actual = store.progressionRefusal(contender, ProgressionLoad::Append);
        CHECK(actual == expected);
        CHECK(input->hasRoom(contender) == (actual == Refusal::None));
    };
    auto checkSection = [&](const DocumentStore& store, FollowPlace place, SectionPlace sectionPlace,
                            const FollowSteps& batch, Refusal expected) {
        const auto input = followInput(store, {place, 1});
        REQUIRE(input);
        const auto actual = store.progressionRefusal(batch, 1, sectionPlace);
        CHECK(actual == expected);
        CHECK(input->hasRoom(batch) == (actual == Refusal::None));
    };

    const auto exhaustedEvents = makeStore({steps}, true, true, kC, INT_MAX);
    checkEnd(exhaustedEvents, Refusal::EventIdsExhausted);
    checkSection(exhaustedEvents, FollowPlace::Replace, SectionPlace::Replace, contender, Refusal::EventIdsExhausted);
    checkEnd(makeStore({steps}, true, false, kC, 0, INT_MAX - 1), Refusal::SectionIdsExhausted);
    checkEnd(makeStore({steps}, true, true, kC, 0, INT_MAX - 1), Refusal::None);
    const auto exhaustedSections = makeStore({steps}, true, true, kC, 0, INT_MAX);
    checkSection(exhaustedSections, FollowPlace::Before, SectionPlace::Before, contender, Refusal::SectionIdsExhausted);
    checkSection(exhaustedSections, FollowPlace::After, SectionPlace::After, contender, Refusal::SectionIdsExhausted);
    checkSection(exhaustedSections, FollowPlace::Replace, SectionPlace::Replace, contender, Refusal::None);

    FollowSteps section;
    for (int i = 0; i < 4; ++i) section.insert(section.end(), steps.begin(), steps.end());
    section[7].first = chord(4, "min");
    const auto full = makeStore({section, FollowSteps(kMaxChords - 16, {chord(5), 4})});
    checkEnd(full, Refusal::DocumentFull);
    checkSection(full, FollowPlace::Before, SectionPlace::Before, contender, Refusal::DocumentFull);
    CHECK(followingPresets(full, {FollowPlace::End, 0}).empty());
    CHECK(followingPresets(full, {FollowPlace::Before, 1}).empty());
    auto bigger = preset("bigger", {c, f, g, am, em});
    bigger.steps.resize(17, c);
    const auto biggerSteps = resolvePreset(bigger, kC);
    checkSection(full, FollowPlace::Replace, SectionPlace::Replace, section, Refusal::None);
    checkSection(full, FollowPlace::Replace, SectionPlace::Replace, biggerSteps, Refusal::DocumentFull);
    checkSection(full, FollowPlace::Replace, SectionPlace::Replace, contender, Refusal::None);
    auto input = followInput(full, {FollowPlace::Replace, 1});
    REQUIRE(input);
    const std::vector<Preset> library{bigger, sensitive};
    checkClose(*input, library, "sensitive", FollowReason::Keeps);
    input->hasRoom = {};
    checkClose(*input, library, "bigger", FollowReason::SameSet);
}

TEST_CASE("follow input: meter") {
    const FollowSteps reference{{chord(0), 17}, {chord(7), 17}, {chord(9, "min"), 17}, {chord(5), 17}};
    auto store = makeStore({reference});
    const auto clamped = preset("clamped", {withBeats(f, 0.25), withBeats(c, 64), g, am});
    const std::vector<Preset> library{clamped};
    for (const auto meter : {Meter{3, 4}, Meter{1, 8}, Meter{16, 2}}) {
        store.setMeter(meter);
        const auto input = followInput(store, {FollowPlace::Replace, 1});
        REQUIRE(input);
        CHECK(input->meter == meter);
        CHECK(input->reference == reference);
        const auto rows = followingPresets(*input, library);
        REQUIRE(rows.size() == 1);
        CHECK(rows.front().steps == resolvePreset(clamped, kC, meter));
        switch (meter.num) {
            case 3:
                CHECK(rows.front().steps == FollowSteps{{chord(5), 0.25}, {chord(0), 48},
                                                        {chord(7), 3}, {chord(9, "min"), 3}});
                break;
            case 1:
                CHECK(rows.front().steps == FollowSteps{{chord(5), 0.25}, {chord(0), 8},
                                                        {chord(7), 0.5}, {chord(9, "min"), 0.5}});
                break;
            case 16:
                CHECK(rows.front().steps == FollowSteps{{chord(5), 2}, {chord(0), 64},
                                                        {chord(7), 32}, {chord(9, "min"), 32}});
                break;
        }
    }
}

TEST_CASE("follow input: every mode") {
    auto reference = axis;
    reference.tonality = Tonality::Any;
    const auto sameRoots = preset("different-colours", {{1, 0, "aug", 4}, g7, {6, 0, "m7", 4}, {4, 0, "maj7", 4}});
    const std::vector<Preset> library{sameRoots};
    for (int mode = 0; mode < kNumModes; ++mode) {
        CAPTURE(mode);
        const Key key{{'D', 0}, static_cast<Mode>(mode)};
        const auto steps = resolvePreset(reference, key);
        const auto store = makeStore({steps}, true, true, key);
        const auto input = followInput(store, {FollowPlace::After, 1});
        REQUIRE(input);
        CHECK(input->key == key);
        CHECK(input->reference == steps);
        CHECK(input->before == chord(7));
        CHECK(input->after == chord(2));
        const auto expected = resolvePreset(sameRoots, key);
        if (key.mode == Mode::Lydian || key.mode == Mode::Locrian) {
            CHECK_FALSE(std::all_of(expected.begin(), expected.end(),
                                    [&](const auto& step) { return fullyInKey(step.first, key); }));
        }
        const auto rows = followingPresets(*input, library);
        REQUIRE(rows.size() == 1);
        CHECK(rows.front().kind == FollowKind::SameRoots);
        CHECK(rows.front().steps == expected);
    }
}

TEST_CASE("golden: follow table") {
    std::string table;
    const auto cases = follow_cases::followCases();
    REQUIRE(cases.size() == 126);
    for (const auto& item : cases) table += follow_cases::formatFollowCase(item, item.rows());
    chordlab_golden::checkGolden("follow-table.txt", table);
}

TEST_CASE("follow: every tonic and mode") {
    const std::array<Tonic, 12> tonics{{{'C', 0}, {'C', 1}, {'D', 0}, {'E', -1}, {'E', 0}, {'F', 0},
                                       {'F', 1}, {'G', 0}, {'A', -1}, {'A', 0}, {'B', -1}, {'B', 0}}};
    for (int mode = 0; mode < kNumModes; ++mode) {
        for (const auto& record : allPresets()) {
            CAPTURE(std::string(record.id));
            using Selection = std::vector<std::pair<std::string, FollowKind>>;
            Selection expected;
            for (const auto& tonic : tonics) {
                const Key key{tonic, static_cast<Mode>(mode)};
                CAPTURE(keyName(key));
                const auto store = makeStore({resolvePreset(record, key, Meter{})}, true, true, key);
                Selection actual;
                for (const auto& row : followingPresets(store, {FollowPlace::After, 1})) {
                    actual.emplace_back(row.presetId, row.kind);
                }
                if (tonic == tonics.front()) expected = actual;
                else CHECK(actual == expected);
            }
        }
    }
}

TEST_CASE("follow: real catalogue identity cases") {
    auto steps = [](const char* id) { return follow_cases::catalogueSteps(id, kC); };
    auto classify = [&](const FollowSteps& reference, const char* id, std::optional<FollowReason> expected) {
        CAPTURE(std::string(id));
        const auto* candidate = findPreset(id);
        REQUIRE(candidate);
        const std::vector<Preset> library{*candidate};
        const FollowInput input{reference, {}, {}, kC, {}, {}};
        if (expected) checkClose(input, library, id, *expected);
        else CHECK(followingPresets(input, library).empty());
    };
    classify(steps("axis"), "sensitive", FollowReason::Reorder);
    classify(steps("axis"), "doo-wop", FollowReason::Reorder);
    auto extraC = steps("doo-wop");
    extraC.insert(extraC.begin(), {chord(0), 4});
    classify(extraC, "doo-wop", std::nullopt);
    auto extraC7 = steps("blues-12");
    extraC7.insert(extraC7.begin(), {chord(0, "7"), 4});
    classify(extraC7, "blues-12", std::nullopt);
    classify(steps("sensitive"), "edm-major", std::nullopt);
    classify(steps("blues-12"), "blues-quick", FollowReason::SameSet);
    classify(inputFrom({c, f, g}).reference, "three-chord", FollowReason::SameSet);
    classify(steps("doo-wop"), "pachelbel", FollowReason::Keeps);
}
