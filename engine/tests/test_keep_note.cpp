#include "doctest.h"

#include "chordlab/chord_alternatives_detail.h"
#include "chordlab/keep_note.h"
#include "keep_note_cases.h"

#include <algorithm>
#include <array>
#include <string>
#include <vector>

using namespace chordlab;
using namespace chordlab::keep_note_cases;

namespace {

constexpr auto kKeepBass = BassPattern::KeepANote;
constexpr auto kKeepLead = LeadPattern::KeepANote;

std::vector<GeneratedNote> keepBass(const Document& doc, int take = 0, const std::vector<int>& scope = {},
                                    const KeptNotes& kept = {}, bool sevenths = false) {
    return generateBass(doc, kKeepBass, scope, {take, sevenths}, kept);
}

std::vector<GeneratedNote> keepLead(const Document& doc, int take = 0, const std::vector<int>& scope = {},
                                    const KeptNotes& kept = {}, bool sevenths = false) {
    return generateLead(doc, kKeepLead, scope, {take, sevenths}, kept);
}

std::vector<GeneratedNote> held(const Document& doc, const std::vector<int>& pitches) {
    const auto timeline = chordTimeline(doc);
    std::vector<GeneratedNote> result;
    for (std::size_t i = 0; i < pitches.size(); ++i) {
        if (pitches[i] >= 0) {
            result.push_back({doc.events[i].id, 0, timeline.boundaries[i + 1] - timeline.boundaries[i], pitches[i], 100});
        }
    }
    return result;
}

}  // namespace

TEST_CASE("keep a note: wire names, last in both enums, two takes") {
    CHECK(bassPatternFromName("keepANote") == kKeepBass);
    CHECK(leadPatternFromName("keepANote") == kKeepLead);
    CHECK(std::string(bassPatternName(kKeepBass)) == "keepANote");
    CHECK(std::string(leadPatternName(kKeepLead)) == "keepANote");
    CHECK(static_cast<int>(kKeepBass) == kBassPatternCount - 1);
    CHECK(static_cast<int>(kKeepLead) == kLeadPatternCount - 1);
    CHECK(takeCount(kKeepBass) == 2);
    CHECK(takeCount(kKeepLead) == 2);
}

TEST_CASE("keep a note: section ranges cover the strip") {
    CHECK(sectionRanges(Document{}).empty());
    const Document doc = progression(axis());
    const auto unsectioned = sectionRanges(doc);
    REQUIRE(unsectioned.size() == 1);
    CHECK(unsectioned.front().id == kNoSectionId);
    CHECK(unsectioned.front().first == 0);
    CHECK(unsectioned.front().count == doc.events.size());
    DocumentStore store;
    store.replace(doc, 5);
    REQUIRE(store.addSection(0, "A") == 1);
    REQUIRE(store.addSection(2, "B") == 2);
    for (std::size_t count : {2, 3}) {
        const auto ranges = sectionRanges(store.doc());
        REQUIRE(ranges.size() == count);
        std::size_t end = 0;
        for (std::size_t i = 0; i < count; ++i) {
            const auto& range = ranges[i];
            CHECK(range.id == store.doc().sections[i].id);
            CHECK(range.first == static_cast<std::size_t>(store.doc().sections[i].firstEventIndex));
            CHECK(range.first == end);
            end += range.count;
            // Replacing a section leaves every event outside the store's section span in place.
            DocumentStore copy = store;
            REQUIRE(copy.loadIntoSection(range.id, SectionPlace::Replace, {{chord(0), 4.0}}, ""));
            std::vector<int> expected;
            for (std::size_t j = 0; j < doc.events.size(); ++j) {
                if (j == range.first) expected.push_back(5);
                if (j < range.first || j >= end) expected.push_back(doc.events[j].id);
            }
            std::vector<int> actual;
            for (const auto& event : copy.doc().events) actual.push_back(event.id);
            CHECK(actual == expected);
        }
        CHECK(end == doc.events.size());
        if (count == 2) REQUIRE(store.addSection(3, "C") == 3);
    }
}

TEST_CASE("keep a note: one chord, or the same notes again, keeps the first root") {
    const auto g = chord(7);
    const auto am7 = chord(9, "m7");
    const auto c6 = chord(0, "6");
    CHECK(keptNote({}, cMajor) == std::nullopt);
    CHECK(keptNote({g}, cMajor) == 7);
    CHECK(keptNote({g, g, g}, cMajor) == 7);
    CHECK(keptNote({am7, c6}, cMajor) == 9);
    CHECK(keptNote({c6, am7}, cMajor) == 0);
}

TEST_CASE("keep a note: a note in every chord wins, first up from the tonic") {
    CHECK(keptNote(filterHouse(), cMajor) == 4);
    CHECK(keptNote({chord(0), chord(9, "min")}, cMajor) == 0);
    CHECK(keptNote({chord(3), chord(8, "min")}, cMajor) == 3);
}

TEST_CASE("keep a note: shared Eb comes before in-key G in C major") {
    const std::vector<Chord> chords{chord(0, "min"), chord(3)};
    CHECK(keptNote(chords, cMajor) == 3);
    const auto hint = keepHints(progression(chords, cMajor)).at(0);
    REQUIRE(hint.has_value());
    CHECK(hint->kind == KeepHint::Kind::Shared);
    CHECK(hint->note.pc == 3);
    CHECK(hint->note.name == "Eb");
    CHECK(hint->text == "Every chord has Eb.");
}

TEST_CASE("keep a note: otherwise the most chords, then the fewest grinding, then the key, then up from the tonic") {
    CHECK(keptNote(axis(), cMajor) == 0);
    CHECK(keptNote({chord(8), chord(1), chord(5, "min"), chord(7)}, cMajor) == 8);
    // C is present twice despite grinding against B. A grinds against neither but is absent from both.
    CHECK(keptNote({chord(0), chord(0), chord(11)}, cMajor) == 0);
    // C and G are present twice each. C grinds against G major.
    CHECK(keptNote({chord(0), chord(7), chord(5)}, cMajor) == 7);
    // The two chords are a semitone apart. All their notes grind once, and Db falls outside the key.
    CHECK(keptNote({chord(1), chord(2)}, cMajor) == 2);
    // D, F, G and A each appear once, are diatonic and grind against neither chord.
    CHECK(keptNote({chord(5), chord(7)}, cMajor) == 2);
}

TEST_CASE("keep a note: the key's tonic moves the ties") {
    const std::vector<Chord> chords{chord(5), chord(7)};
    CHECK(keptNote(chords, cMajor) == 2);
    CHECK(keptNote(chords, aMinor) == 9);
}

TEST_CASE("keep a note: grinding needs absence and a semitone") {
    CHECK(grindsAgainst(0, chord(7)));
    CHECK_FALSE(grindsAgainst(9, chord(7, "5")));
    CHECK_FALSE(grindsAgainst(4, chord(5, "maj7")));
}

TEST_CASE("keep a note: the design's examples, note for note, take 1") {
    for (const auto& example : examples()) {
        CAPTURE(example.name);
        const Document doc = progression(example.chords, example.key);
        CHECK(keepBass(doc) == held(doc, {example.bass.begin(), example.bass.end()}));
        CHECK(keepLead(doc) == held(doc, {example.lead.begin(), example.lead.end()}));
    }
}

TEST_CASE("keep a note: pulses") {
    struct PulseCase {
        Meter meter;
        int count;
        int gap;
    };
    const PulseCase meters[] = {{{4, 4}, 4, 960}, {{3, 4}, 3, 960}, {{6, 8}, 2, 1440}};
    for (const auto& entry : meters) {
        const auto [meter, count, gap] = entry;
        INFO("Meter: ", entry.meter.num, "/", entry.meter.den);
        auto doc = progression(axis(), cMajor, meter);
        const auto roots = generateBass(doc, BassPattern::RootPulse, {});
        std::vector<GeneratedNote> bass;
        std::vector<GeneratedNote> lead;
        for (int anchor : {1, 3, 4}) {
            for (int i = 0; i < count; ++i) {
                const auto& root = roots[static_cast<std::size_t>((anchor - 1) * count + i)];
                CHECK(root.velocity == (i == 0 ? 100 : 90));
                bass.push_back({anchor, i * gap, gap * 9 / 10, 36, root.velocity});
                lead.push_back({anchor, i * gap, gap * 9 / 10, 84, root.velocity});
            }
        }
        CHECK(keepBass(doc, 1) == bass);
        CHECK(keepLead(doc, 1) == lead);
        CHECK(keepBass(doc, -1) == bass);
        CHECK(keepLead(doc, 2) == keepLead(doc));

        doc.events[0].lengthBeats = 0.25;
        CHECK(keepBass(doc, 1, {1}) == std::vector<GeneratedNote>{{1, 0, 216, 36, 100}});
        CHECK(keepLead(doc, 1, {1}) == std::vector<GeneratedNote>{{1, 0, 216, 84, 100}});
    }
}

TEST_CASE("keep a note: pulses prune the grid hit just after an off-grid attack") {
    auto doc = progression({chord(0), chord(0)});
    doc.events[0].lengthBeats = 940.0 / kFeelTicksPerBeat;
    doc.events[1].lengthBeats = 1220.0 / kFeelTicksPerBeat;
    REQUIRE(chordTimeline(doc).boundaries == std::vector<std::int32_t>{0, 940, 2160});
    // The 18-tick gate to 960 is too short. Keep 940 and 1920, with gaps of 980 and 240.
    CHECK(keepBass(doc, 1, {2}) == std::vector<GeneratedNote>{{2, 0, 882, 36, 100}, {2, 980, 216, 36, 90}});
    CHECK(keepLead(doc, 1, {2}) == std::vector<GeneratedNote>{{2, 0, 882, 84, 100}, {2, 980, 216, 84, 90}});
}

TEST_CASE("keep a note: the scope is written, the section decides") {
    const auto doc = progression(axis());
    CHECK(keepBass(doc, 0, {3}) == held(doc, {-1, -1, 36, -1}));
    CHECK(keepLead(doc, 0, {3}) == held(doc, {-1, -1, 84, -1}));
}

TEST_CASE("keep a note: each section has its own note") {
    auto chords = axis();
    const auto filter = filterHouse();
    chords.insert(chords.end(), filter.begin(), filter.end());
    auto doc = progression(chords);
    doc.sections = {{1, "Axis", 0, 0}, {2, "Filter house", 1, 4}};
    CHECK(keepBass(doc) == held(doc, {36, -1, 36, 36, 28, 28, 28, 28}));
    CHECK(keepLead(doc) == held(doc, {84, -1, 84, 84, 76, 76, 76, 76}));
}

TEST_CASE("keep a note: every note stays inside its chord and its register") {
    CHECK(allPresets().size() == 79);
    for (const auto& preset : allPresets()) {
        CAPTURE(preset.name);
        const Document doc = presetDocument(preset);
        const auto timeline = chordTimeline(doc);
        for (int take : {0, 1}) {
            for (bool bass : {false, true}) {
                CAPTURE(take);
                CAPTURE(bass);
                const auto notes = bass ? keepBass(doc, take) : keepLead(doc, take);
                CHECK_FALSE(notes.empty());
                for (const auto& note : notes) {
                    const int i = timeline.indexOf(note.anchorEventId);
                    REQUIRE(i >= 0);
                    CHECK(note.pitch == notes.front().pitch);
                    CHECK(note.pitch >= (bass ? 28 : 73));
                    CHECK(note.pitch <= (bass ? 39 : 84));
                    CHECK(note.offsetTick >= 0);
                    CHECK(note.lengthTicks >= kMinTrackNoteTicks);
                    CHECK(note.offsetTick + note.lengthTicks <= timeline.boundaries[i + 1] - timeline.boundaries[i]);
                }
            }
        }
    }
}

TEST_CASE("keep a note: an override replaces the choice for its section only") {
    auto doc = progression({chord(0), chord(7), chord(0), chord(7)});
    doc.sections = {{1, "A", 0, 0}, {2, "B", 1, 2}};
    CHECK(keepBass(doc, 0, {}, {std::nullopt, 0}) == held(doc, {31, 31, 36, -1}));
    CHECK(keepLead(doc, 0, {}, {std::nullopt, 0}) == held(doc, {79, 79, 84, -1}));
    CHECK(keepBass(doc, 0, {}, {0}) == held(doc, {36, -1, 31, 31}));
    CHECK(keepLead(doc, 0, {}, {0}) == held(doc, {84, -1, 79, 79}));
}

TEST_CASE("keep a note: Add sevenths changes nothing") {
    const auto doc = progression(axis());
    for (int take : {0, 1}) {
        const auto bass = keepBass(doc, take);
        const auto lead = keepLead(doc, take);
        CHECK_FALSE(bass.empty());
        CHECK_FALSE(lead.empty());
        CHECK(keepBass(doc, take, {}, {}, true) == bass);
        CHECK(keepLead(doc, take, {}, {}, true) == lead);
    }
}

namespace {

bool matches(const detail::SwapCandidate& actual, const ExpectedSwap& expected) {
    return actual.target + 1 == expected.position && actual.to == expected.to && actual.note == expected.note;
}

void checkFirstSwap(const std::vector<detail::SwapCandidate>& swaps, const ExpectedSwap& expected) {
    CHECK_FALSE(swaps.empty());
    if (!swaps.empty()) {
        CHECK(swaps.front().target + 1 == expected.position);
        CHECK(swaps.front().to == expected.to);
        CHECK(swaps.front().note == expected.note);
    }
}

detail::HintNoteSet noteSetOf(const Chord& value) {
    detail::HintNoteSet pitches;
    for (auto pc : pitchClasses(value)) pitches.set(pc);
    return pitches;
}

}  // namespace

TEST_CASE("keep a note: the shared hint") {
    const auto hints = keepHints(progression(filterHouse()));
    REQUIRE(hints.size() == 1);
    REQUIRE(hints[0].has_value());
    CHECK(hints[0]->kind == KeepHint::Kind::Shared);
    CHECK(hints[0]->note.pc == 4);
    CHECK(hints[0]->text == "Every chord has E.");
    CHECK_FALSE(hints[0]->swap.has_value());
    for (const std::vector<Chord>& chords : {std::vector{chord(7)}, {chord(7), chord(7)}, {chord(9, "m7"), chord(0, "6")}}) {
        CHECK_FALSE(keepHints(progression(chords)).at(0).has_value());
    }
    const auto ca = keepHints(progression({chord(0), chord(9, "min")})).at(0);
    REQUIRE(ca.has_value());
    CHECK(ca->text == "Every chord has C.");
}

TEST_CASE("keep a note: the swap hint") {
    const auto hint = keepHints(progression(axis())).at(0);
    REQUIRE(hint.has_value());
    CHECK(hint->kind == KeepHint::Kind::Swap);
    CHECK(hint->note.pc == 0);
    CHECK(hint->note.name == "C");
    CHECK(hint->note.spoken == "C");
    REQUIRE(hint->swap.has_value());
    CHECK(hint->swap->eventId == 2);
    CHECK(hint->swap->from == chord(7));
    CHECK(hint->swap->to == chord(7, "sus4"));
    CHECK(hint->text == "Change G to Gsus4 to keep C in every chord.");
    CHECK(hint->swap->rowText == "Keeps C in every chord.");
}

TEST_CASE("keep a note: a shared note outside the key takes the first chord's spelling") {
    const auto hint = keepHints(progression({chord(11, "7"), chord(3)})).at(0);
    REQUIRE(hint.has_value());
    CHECK(hint->note.pc == 3);
    CHECK_FALSE(inScale(hint->note.pc, 0, Mode::Ionian));
    CHECK(hint->note.name == "D#");
    CHECK(hint->note.spoken == "D sharp");
    CHECK(hint->text == "Every chord has D#.");
}

TEST_CASE("keep a note: flats are written in ASCII and spoken in words") {
    const Key bFlat{{'B', -1}, Mode::Ionian};
    const auto hint = keepHints(progression({chord(10), chord(5), chord(7, "min"), chord(3)}, bFlat)).at(0);
    REQUIRE(hint.has_value());
    CHECK(hint->note.name == "Bb");
    CHECK(hint->note.spoken == "B flat");
    CHECK(hint->text == "Change F to Fsus4 to keep Bb in every chord.");
    REQUIRE(hint->swap.has_value());
    CHECK(hint->swap->rowText == "Keeps Bb in every chord.");
}

TEST_CASE("keep a note: swap guards") {
    for (const auto& entry : guardCases()) {
        CAPTURE(std::string(entry.name));
        auto doc = guardDocument(entry);
        const auto range = sectionRanges(doc).at(entry.section);
        CHECK(detail::swapCandidates(doc, range).empty());
        detail::HintGuards guards;
        guards.*entry.guard = false;
        checkFirstSwap(detail::swapCandidates(doc, range, guards), entry.winner);
        const auto hint = keepHints(doc).at(entry.section);
        if (entry.shared) {
            CHECK(hint.has_value());
            if (hint) {
                CHECK(hint->kind == KeepHint::Kind::Shared);
                CHECK(hint->text == entry.shared);
            }
        } else {
            CHECK_FALSE(hint.has_value());
        }
        if (entry.note) {
            doc.tracks.clear();
            checkFirstSwap(detail::swapCandidates(doc, range), entry.winner);
        }
    }
}

TEST_CASE("keep a note: sharp nine keeps G") {
    const auto doc = progression({chord(0, "7#9"), chord(0, "7#9"), chord(3), chord(5)});
    const auto range = sectionRanges(doc).front();
    const auto swaps = detail::swapCandidates(doc, range);
    REQUIRE(swaps.size() == 1);
    CHECK(matches(swaps.front(), {4, chord(5, "sus2"), 7}));
    CHECK(swaps.front().row == 2);
    CHECK(swaps.front().prefersAnotherNote);
    CHECK(detail::sameRootRows(chord(5), cMajor) == std::vector{chord(5, "min"), chord(5, "maj7"), chord(5, "sus2")});
    detail::HintGuards guards;
    guards.rowCap = false;
    CHECK(detail::swapCandidates(doc, range, guards).size() == 1);
}

TEST_CASE("keep a note: F# below the added G blocks Sharp nine's final swap") {
    auto doc = progression({chord(0, "7#9"), chord(0, "7#9"), chord(3), chord(5)});
    doc.tracks.push_back({1, "Lead", TrackRole::Lead, false, false, {{1, 66, 4, 0, 480, 100}}});
    const auto range = sectionRanges(doc).front();
    CHECK(detail::swapCandidates(doc, range).empty());
    CHECK_FALSE(keepHints(doc).at(0).has_value());
    detail::HintGuards guards;
    guards.semitone = false;
    checkFirstSwap(detail::swapCandidates(doc, range, guards), {4, chord(5, "sus2"), 7});
}

TEST_CASE("keep a note: which notes rule 6 reads") {
    auto doc = progression(axis());
    const int bar = barTicks(doc.meter);
    struct NoteCase {
        const char* name;
        TrackRole role;
        bool mute;
        int anchor;
        int offset;
        int length;
        bool blocks;
    };
    const NoteCase cases[] = {
        {"ringing in", TrackRole::Bass, false, 1, bar - 120, 240, true},
        {"muted", TrackRole::Bass, true, 2, 0, 240, true},
        {"inactive", TrackRole::Bass, false, 1, bar, 240, false},
        {"ends on target start", TrackRole::Bass, false, 1, bar - 120, 120, false},
        {"starts on target end", TrackRole::Bass, false, 3, 0, 240, false},
        {"bass", TrackRole::Bass, false, 2, 0, 240, true},
        {"lead", TrackRole::Lead, false, 2, 0, 240, true},
        {"other", TrackRole::Other, false, 2, 0, 240, true},
    };
    for (const auto& entry : cases) {
        CAPTURE(entry.name);
        doc.tracks = {{1, "Notes", entry.role, entry.mute, false, {{1, 61, entry.anchor, entry.offset, entry.length, 100}}}};
        const auto hint = keepHints(doc).at(0);
        CHECK(hint.has_value() == !entry.blocks);
        if (hint && hint->swap) CHECK(hint->swap->eventId == 2);
    }
}

TEST_CASE("keep a note: an in-key same root row that drops at most one note adds at most one") {
    for (int mode = 0; mode < kNumModes; ++mode) {
        const Key key{{'C', 0}, static_cast<Mode>(mode)};
        for (PitchClass root = 0; root < 12; ++root) {
            for (const auto& type : allChordTypes()) {
                const Chord start{root, &type};
                if (!fullyInKey(start, key)) continue;
                const auto before = noteSetOf(start);
                for (const Chord& row : detail::sameRootRows(start, key)) {
                    const auto after = noteSetOf(row);
                    if (!fullyInKey(row, key) || (before & ~after).count() > 1) continue;
                    CAPTURE(std::string(type.id));
                    CAPTURE(std::string(row.type->id));
                    CHECK((after & ~before).count() <= 1);
                }
            }
        }
    }
    using Set = detail::HintNoteSet;
    const Set before(0b00111);
    CHECK_FALSE(detail::addsExactlyOne(before, Set(0b00111)));
    CHECK_FALSE(detail::addsExactlyOne(before, Set(0b00101)));
    CHECK_FALSE(detail::addsExactlyOne(before, Set(0b00001)));
    CHECK(detail::addsExactlyOne(before, Set(0b01111)));
    CHECK(detail::addsExactlyOne(before, Set(0b01101)));
    CHECK(detail::addsExactlyOne(before, Set(0b01001)));
    CHECK_FALSE(detail::addsExactlyOne(before, Set(0b11111)));
    CHECK_FALSE(detail::addsExactlyOne(before, Set(0b11101)));
    CHECK_FALSE(detail::addsExactlyOne(before, Set(0b11001)));
}

TEST_CASE("keep a note: the order of candidates") {
    const auto cases = orderingCases();
    for (std::size_t deciding = 0; deciding < cases.size(); ++deciding) {
        const auto& entry = cases[deciding];
        CAPTURE(entry.name);
        const auto doc = progression(entry.chords);
        const auto candidates = detail::swapCandidates(doc, sectionRanges(doc).front());
        checkFirstSwap(candidates, entry.winner);
        const auto runnerUp = std::find_if(candidates.begin(), candidates.end(), [&](const auto& candidate) {
            return matches(candidate, entry.runnerUp);
        });
        CHECK(runnerUp != candidates.end());
        if (candidates.empty() || runnerUp == candidates.end()) continue;
        const auto values = [](const detail::SwapCandidate& candidate) {
            return std::array<std::size_t, 4>{candidate.dropped.count(), candidate.prefersAnotherNote,
                                               candidate.row, candidate.target};
        };
        const auto winner = values(candidates.front());
        const auto runner = values(*runnerUp);
        for (std::size_t i = 0; i < deciding; ++i) CHECK(winner[i] == runner[i]);
        CHECK(winner[deciding] < runner[deciding]);
        for (std::size_t i = deciding + 1; i < winner.size(); ++i) CHECK(runner[i] < winner[i]);
    }
}

TEST_CASE("keep a note: all presets, the counts of the reference") {
    std::array<int, 3> coverage{};
    std::array<int, 3> hintKinds{};
    std::size_t qualifying = 0;
    int closingRests = 0;
    for (const auto& preset : allPresets()) {
        const auto doc = presetDocument(preset);
        std::vector<Chord> chords;
        for (const auto& event : doc.events) chords.push_back(event.chord);
        const auto note = keptNote(chords, doc.projectKey);
        REQUIRE(note.has_value());
        std::size_t missing = 0;
        for (const auto& value : chords) missing += !noteSetOf(value).test(*note);
        ++coverage[std::min(missing, std::size_t{2})];
        const auto hint = keepHints(doc).at(0);
        ++hintKinds[!hint ? 2 : hint->kind == KeepHint::Kind::Shared ? 0 : 1];
        const auto swaps = detail::swapCandidates(doc, sectionRanges(doc).front());
        qualifying += swaps.size();
        if (!swaps.empty()) closingRests += grindsAgainst(*note, doc.events[swaps.front().target].chord);
    }
    CHECK(coverage == std::array{24, 39, 16});
    CHECK(hintKinds == std::array{24, 25, 30});
    CHECK(qualifying == 36);
    CHECK(closingRests == 6);
}

TEST_CASE("keep a note: after any qualifying swap exactly one note is in every chord") {
    std::size_t count = 0;
    for (const auto& preset : allPresets()) {
        CAPTURE(preset.name);
        const auto doc = presetDocument(preset);
        const auto swaps = detail::swapCandidates(doc, sectionRanges(doc).front());
        for (const auto& swap : swaps) {
            ++count;
            std::vector<Chord> chords;
            detail::HintNoteSet common;
            common.set();
            for (std::size_t i = 0; i < doc.events.size(); ++i) {
                chords.push_back(i == swap.target ? swap.to : doc.events[i].chord);
                common &= noteSetOf(chords.back());
            }
            CHECK(common.count() == 1);
            CHECK(common.test(swap.note));
            CHECK(keptNote(chords, doc.projectKey) == swap.note);
        }
    }
    CHECK(count == 36);
}

TEST_CASE("keep a note: hints per section") {
    auto chords = axis();
    const auto filter = filterHouse();
    chords.insert(chords.end(), filter.begin(), filter.end());
    auto doc = progression(chords);
    doc.sections = {{1, "Axis", 0, 0}, {2, "Filter house", 1, 4}};
    const auto before = keepHints(doc);
    REQUIRE(before.size() == 2);
    REQUIRE(before[0].has_value());
    REQUIRE(before[1].has_value());
    CHECK(before[0]->kind == KeepHint::Kind::Swap);
    CHECK(before[1]->text == "Every chord has E.");
    doc.events[1].chord = chord(7, "sus4");
    const auto after = keepHints(doc);
    REQUIRE(after.size() == 2);
    REQUIRE(after[0].has_value());
    REQUIRE(after[1].has_value());
    CHECK(after[0]->text == "Every chord has C.");
    CHECK(after[1]->kind == before[1]->kind);
    CHECK(after[1]->note.pc == before[1]->note.pc);
    CHECK(after[1]->text == before[1]->text);
}
