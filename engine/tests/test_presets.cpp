#include "doctest.h"

#include "chordlab/chord.h"
#include "chordlab/document.h"
#include "chordlab/meter.h"
#include "chordlab/pitch.h"
#include "chordlab/presets.h"
#include "chordlab/scale.h"
#include "chordlab/symbol.h"

#include <algorithm>
#include <climits>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

using namespace chordlab;

namespace {

Key key(char letter, int alter, Mode mode) {
    return Key{Tonic{letter, alter}, mode};
}

Chord chord(PitchClass root, std::string_view typeId) {
    return Chord{root, &chordType(typeId)};
}

const Key kCIonian = key('C', 0, Mode::Ionian);
const Key kAAeolian = key('A', 0, Mode::Aeolian);

const Preset& preset(std::string_view id) {
    const Preset* p = findPreset(id);
    REQUIRE_MESSAGE(p != nullptr, "no preset " << std::string(id));
    return *p;
}

}  // namespace

// ---- The table ----

TEST_CASE("presets: every record, in table order, with unique ids") {
    const std::vector<std::string> expected{
        "deep-elevens", "parallel-ninths", "sus-stabs", "chicago-house",
        "late-night", "sunset-house", "organ-house", "piano-house", "filter-house", "soulful-house",
        "gospel-house", "garage-lift", "jazz-house", "dark-mediants", "warehouse", "detroit-stabs", "detroit-strings",
        "hypnotic-line", "diminished-tension", "rave-stabs", "peak-time", "melodic-techno",
        "acid-sharp-nine", "edm-minor", "edm-major", "edm-minor-2", "trance", "future-bass", "drum-and-bass",
        "ambient-sus", "ambient-sixths", "axis", "sensitive", "doo-wop",
        "three-chord", "pachelbel", "royal-road", "major-third-lift", "minor-plagal", "open-add9",
        "mixolydian-rock", "classic-rock", "power-ballad", "grunge", "sharp-nine-rock", "blues-12",
        "blues-quick", "minor-blues", "jazz-blues", "ii-v-i", "i-vi-ii-v", "iii-vi-ii-v", "minor-ii-v-i",
        "tritone-sub", "backdoor", "thirteenth-ii-v-i", "altered-ii-v-i", "altered-minor-ii-v-i",
        "passing-diminished", "modal-shift", "major-thirds-cycle", "folk-i-iv-i-v", "country", "neo-soul",
        "rnb-ii-v", "smooth-seven", "neo-soul-turn", "neo-soul-minor", "slow-jam", "epic-minor",
        "andalusian", "film-minor-iv", "heroic-lift", "gospel-iii", "gospel-v7", "gospel-walk-up", "cadential", "circle", "lament"};
    const std::vector<Preset>& all = allPresets();
    REQUIRE(all.size() == expected.size());
    std::set<std::string> ids;
    for (std::size_t i = 0; i < all.size(); ++i) {
        CHECK(std::string(all[i].id) == expected[i]);
        CHECK(ids.insert(all[i].id).second);
    }
    CHECK(std::string(all.front().name) == "Deep elevenths");
    CHECK(std::string(all.front().genre) == "House");
    CHECK(all.front().tonality == Tonality::Minor);
    CHECK(std::string(all.back().name) == "Lament");
    CHECK(std::string(all.back().genre) == "Classical");
    CHECK(all.back().tonality == Tonality::Minor);
    CHECK(preset("blues-12").tonality == Tonality::Any);
    CHECK(preset("blues-12").steps.size() == 12);
    CHECK(preset("pachelbel").steps.size() == 8);
}

TEST_CASE("presets: every step is well formed for the store") {
    for (const Preset& p : allPresets()) {
        CAPTURE(std::string(p.id));
        CHECK_FALSE(p.steps.empty());
        CHECK(p.steps.size() <= static_cast<std::size_t>(kMaxChords));
        CHECK_FALSE(std::string(p.name).empty());
        CHECK(std::string(p.name).size() <= static_cast<std::size_t>(kMaxSectionNameBytes));  // names a section
        CHECK_FALSE(std::string(p.genre).empty());
        for (const PresetStep& s : p.steps) {
            CHECK(s.degree >= 1);
            CHECK(s.degree <= 7);
            CHECK(s.alter >= -1);
            CHECK(s.alter <= 1);
            CHECK_NOTHROW(chordType(s.typeId));
            CHECK(s.beats >= kMinLengthBeats);
            CHECK(s.beats <= kMaxLengthBeats);
        }
    }
}

TEST_CASE("presets: genres are contiguous, names are unique and no two presets are the same progression") {
    std::set<std::string> genres;
    std::set<std::string> names;
    std::set<std::pair<int, std::string>> progressions;
    std::string genre;
    for (const Preset& p : allPresets()) {
        CAPTURE(std::string(p.id));
        if (genre != p.genre) {
            genre = p.genre;
            CHECK(genres.insert(genre).second);  // a genre heading appears once
        }
        CHECK(names.insert(p.name).second);
        std::string steps;
        for (const PresetStep& s : p.steps) {
            steps += std::to_string(s.degree) + "/" + std::to_string(s.alter) + s.typeId + "@" + std::to_string(s.beats) + " ";
        }
        CHECK(progressions.insert({static_cast<int>(p.tonality), steps}).second);
    }
}

TEST_CASE("presets: lengths are four beats except the two-beat records") {
    const std::set<std::string> twoBeat{"i-vi-ii-v", "iii-vi-ii-v", "edm-major",
                                        "passing-diminished", "major-thirds-cycle", "gospel-walk-up"};
    for (const Preset& p : allPresets()) {
        CAPTURE(std::string(p.id));
        for (const PresetStep& s : p.steps) {
            CHECK(s.beats == (twoBeat.count(p.id) == 1 ? 2.0 : 4.0));
        }
    }
}

TEST_CASE("findPreset: known ids, unknown ids") {
    CHECK(findPreset("deep-elevens") == &allPresets().front());
    CHECK(findPreset("lament") == &allPresets().back());
    CHECK(findPreset("") == nullptr);
    CHECK(findPreset("Axis") == nullptr);
    CHECK(findPreset("axis ") == nullptr);
    CHECK(findPreset("nope") == nullptr);
}

TEST_CASE("tonalityName") {
    CHECK(std::string(tonalityName(Tonality::Major)) == "Major");
    CHECK(std::string(tonalityName(Tonality::Minor)) == "Minor");
    CHECK(std::string(tonalityName(Tonality::Any)) == "Any");
}

// ---- Resolution ----

TEST_CASE("resolvePreset: every preset resolves in all twelve tonics of Ionian and Aeolian") {
    for (const Mode mode : {Mode::Ionian, Mode::Aeolian}) {
        for (PitchClass pc = 0; pc < 12; ++pc) {
            const Key k{canonicalTonic(pc, mode), mode};
            for (const Preset& p : allPresets()) {
                CAPTURE(std::string(p.id));
                CAPTURE(pc);
                std::vector<std::pair<Chord, double>> resolved;
                REQUIRE_NOTHROW(resolved = resolvePreset(p, k));
                REQUIRE(resolved.size() == p.steps.size());
                for (std::size_t i = 0; i < resolved.size(); ++i) {
                    const PresetStep& s = p.steps[i];
                    const Chord& c = resolved[i].first;
                    CHECK(c.type == &chordType(s.typeId));
                    CHECK(c.root == pitchClassOf(pc + modeIntervals(Mode::Ionian)[static_cast<std::size_t>(s.degree - 1)] +
                                                 s.alter));
                    CHECK(resolved[i].second == s.beats);
                }
            }
        }
    }
}

TEST_CASE("resolvePreset: bVII is Bb in C Ionian and G in A Aeolian (read against the parallel major)") {
    const Preset& rock = preset("mixolydian-rock");
    REQUIRE(rock.steps[1].degree == 7);
    REQUIRE(rock.steps[1].alter == -1);
    CHECK(resolvePreset(rock, kCIonian)[1].first == chord(10, "maj"));
    CHECK(resolvePreset(rock, kAAeolian)[1].first == chord(7, "maj"));
    // The mode never matters, only the tonic.
    CHECK(resolvePreset(rock, key('C', 0, Mode::Aeolian))[1].first == chord(10, "maj"));
    CHECK(resolvePreset(preset("edm-minor"), kAAeolian) ==
          std::vector<std::pair<Chord, double>>{
              {chord(9, "min"), 4.0}, {chord(5, "maj"), 4.0}, {chord(0, "maj"), 4.0}, {chord(7, "maj"), 4.0}});
}

TEST_CASE("resolvePreset: ii[m9] in C is D-F-A-C-E") {
    const std::vector<std::pair<Chord, double>> r = resolvePreset(preset("rnb-ii-v"), kCIonian);
    REQUIRE(r.size() == 4);
    CHECK(r[0].first == chord(2, "m9"));
    CHECK(pitchClasses(r[0].first) == std::vector<PitchClass>{2, 5, 9, 0, 4});
    CHECK(r[2].first == chord(0, "maj9"));
}

TEST_CASE("resolvePreset: the root is reduced modulo 12 (vii in B wraps past the octave)") {
    // B Ionian: vii is A#, past the octave (11 + 11 = 22 -> 10).
    const std::vector<std::pair<Chord, double>> r = resolvePreset(preset("circle"), key('B', 0, Mode::Ionian));
    CHECK(r[2].first == chord(10, "dim"));
    // C Ionian: the circle of fifths.
    std::vector<PitchClass> roots;
    for (const auto& [c, beats] : resolvePreset(preset("circle"), kCIonian)) {
        roots.push_back(c.root);
    }
    CHECK(roots == std::vector<PitchClass>{0, 5, 11, 4, 9, 2, 7, 0});
}

// ---- Fit ----

TEST_CASE("presetFits: Major fits Ionian, Lydian, Mixolydian; Minor the other six; Any all nine") {
    const Preset& major = preset("axis");
    const Preset& minor = preset("edm-minor");
    const Preset& any = preset("blues-12");
    const std::set<Mode> majorModes{Mode::Ionian, Mode::Lydian, Mode::Mixolydian};
    for (int m = 0; m < kNumModes; ++m) {
        const Mode mode = static_cast<Mode>(m);
        CAPTURE(m);
        const Key k{canonicalTonic(4, mode), mode};
        CHECK(presetFits(major, k) == (majorModes.count(mode) == 1));
        CHECK(presetFits(minor, k) == (majorModes.count(mode) == 0));
        CHECK(presetFits(any, k));
    }
}

// ---- Numerals ----

TEST_CASE("presetNumerals: the engine's spelling, C major for Major and Any, A minor for Minor") {
    CHECK(presetNumerals(preset("edm-minor")) == "i \xE2\x80\x93 bVI \xE2\x80\x93 bIII \xE2\x80\x93 bVII");
    CHECK(presetNumerals(preset("axis")) == "I \xE2\x80\x93 V \xE2\x80\x93 vi \xE2\x80\x93 IV");
    // Consecutive identical steps are not collapsed.
    const std::string blues = presetNumerals(preset("blues-12"));
    CHECK(blues == "I7 – I7 – I7 – I7 – IV7 – IV7 – I7 – I7 – V7 – IV7 – I7 – V7");
    // Every preset, pinned: the text the UI shows and the docs quote.
    const std::vector<std::pair<std::string, std::string>> pinned{
        {"deep-elevens", "i11 – bVIΔ9 – iv9 – bVII13"},
        {"parallel-ninths", "i9 – biii9 – iv9 – biii9"},
        {"sus-stabs", "I11 – bIII11 – bVII11 – IV11"},
        {"chicago-house", "i7 – iv7 – v7 – iv7"},
        {"late-night", "i9 – iv9 – iiø7 – V7#5#9"},
        {"sunset-house", "bVIΔ9 – bVII6/9 – i11 – v7"},
        {"organ-house", "i9 – bVII9 – bVIΔ7 – V7#9"},
        {"piano-house", "vi7 – IVΔ9 – Iadd9 – V7sus4"},
        {"filter-house", "IVΔ7 – iii7 – vi7 – IΔ7"},
        {"soulful-house", "IVΔ9 – iii7 – vi9 – V11"},
        {"gospel-house", "I6/9 – bVII9 – IVΔ9 – iv6"},
        {"garage-lift", "ii9 – V13 – IΔ9 – vi7"},
        {"jazz-house", "ii11 – V7b9 – IΔ13 – VI7b13"},
        {"dark-mediants", "i – biii – i – bvi"},
        {"warehouse", "I5 – bII5 – I5 – bVII5"},
        {"detroit-stabs", "i7 – bvii7 – bvi7 – bvii7"},
        {"detroit-strings", "i9 – bVIΔ9 – bVII6/9 – v7"},
        {"hypnotic-line", "i – iadd9 – i6 – iadd9"},
        {"diminished-tension", "i – i – vii°7 – vii°7"},
        {"rave-stabs", "i – bvi – iv – bvii"},
        {"peak-time", "i – bVI – iv – V7b9"},
        {"melodic-techno", "iadd9 – bVIΔ7 – bIIIadd9 – bVIIsus4"},
        {"acid-sharp-nine", "I7#9 – I7#9 – bIII7#9 – bII7#9"},
        {"edm-minor", "i – bVI – bIII – bVII"},
        {"edm-major", "vi – IV – I – V"},
        {"edm-minor-2", "i – bVII – bVI – bVII"},
        {"trance", "bVI – bVII – i – i"},
        {"future-bass", "IVΔ9 – V7sus4 – vi9 – iii7"},
        {"drum-and-bass", "i9 – bIIIΔ9 – bVII13sus4 – iv11"},
        {"ambient-sus", "Isus2 – IVadd9 – vi7 – Vsus4"},
        {"ambient-sixths", "I6/9 – IV6/9 – vi11 – IVΔ7#11"},
        {"axis", "I – V – vi – IV"},
        {"sensitive", "vi – IV – I – V"},
        {"doo-wop", "I – vi – IV – V"},
        {"three-chord", "I – IV – V – IV"},
        {"pachelbel", "I – V – vi – iii – IV – I – IV – V"},
        {"royal-road", "IVΔ7 – V7 – iii7 – vi7"},
        {"major-third-lift", "I – III – IV – iv"},
        {"minor-plagal", "I – IΔ7 – IV – iv6"},
        {"open-add9", "Iadd9 – Vsus4 – vi7 – IVadd9"},
        {"mixolydian-rock", "I – bVII – IV – IV"},
        {"classic-rock", "I – IV – bVII – IV"},
        {"power-ballad", "I – V – ii – IV"},
        {"grunge", "I5 – IV5 – bIII5 – bVI5"},
        {"sharp-nine-rock", "I7#9 – I7#9 – bIII – IV"},
        {"blues-12", "I7 – I7 – I7 – I7 – IV7 – IV7 – I7 – I7 – V7 – IV7 – I7 – V7"},
        {"blues-quick", "I7 – IV7 – I7 – I7 – IV7 – IV7 – I7 – I7 – V7 – IV7 – I7 – V7"},
        {"minor-blues", "i7 – i7 – i7 – i7 – iv7 – iv7 – i7 – i7 – bVI7 – V7#9 – i7 – V7#9"},
        {"jazz-blues", "I7 – IV7 – I7 – I7 – IV7 – #iv°7 – I7 – VI7b9 – ii7 – V13 – I7 – V7#5"},
        {"ii-v-i", "ii7 – V7 – IΔ7 – IΔ7"},
        {"i-vi-ii-v", "IΔ7 – vi7 – ii7 – V7"},
        {"iii-vi-ii-v", "iii7 – vi7 – ii7 – V7"},
        {"minor-ii-v-i", "iiø7 – V7 – i7 – i7"},
        {"tritone-sub", "ii9 – bII7#11 – IΔ9 – IΔ9"},
        {"backdoor", "ii7 – iv7 – bVII7 – IΔ7"},
        {"thirteenth-ii-v-i", "ii11 – V13 – IΔ13 – IΔ13"},
        {"altered-ii-v-i", "ii9 – V7#5#9 – I6/9 – I6/9"},
        {"altered-minor-ii-v-i", "iiø7 – V7b9 – i6 – iΔ9"},
        {"passing-diminished", "IΔ7 – bii°7 – ii7 – V7b9"},
        {"modal-shift", "i11 – i11 – bii11 – i11"},
        {"major-thirds-cycle", "IΔ7 – bIII7 – bVIΔ7 – VII7 – IIIΔ7 – V7 – IΔ7 – IΔ7"},
        {"folk-i-iv-i-v", "I – IV – I – V"},
        {"country", "I – I – IV – V"},
        {"neo-soul", "IΔ7 – iii7 – vi7 – IVΔ7"},
        {"rnb-ii-v", "ii9 – V7 – IΔ9 – vi7"},
        {"smooth-seven", "IVΔ7 – III7 – vi7 – I7"},
        {"neo-soul-turn", "ii9 – V7#5#9 – IΔ9 – VI7b9"},
        {"neo-soul-minor", "i11 – iv9 – bVII13 – bIIIΔ9"},
        {"slow-jam", "IΔ9 – VI7b13 – ii9 – V11"},
        {"epic-minor", "i – bVI – iv – V"},
        {"andalusian", "i – bVII – bVI – V7"},
        {"film-minor-iv", "i – iv – bVII – bIII"},
        {"heroic-lift", "bVI – bVII – I – I"},
        {"gospel-iii", "I – iii – IV – V"},
        {"gospel-v7", "I – IV – I – V7"},
        {"gospel-walk-up", "IV – #iv°7 – I – VI7b9"},
        {"cadential", "I – IV – V – I"},
        {"circle", "I – IV – vii° – iii – vi – ii – V – I"},
        {"lament", "i – bVII – bVI – V"},
    };
    REQUIRE(pinned.size() == allPresets().size());
    for (const auto& entry : pinned) {
        CAPTURE(entry.first);
        CHECK(presetNumerals(preset(entry.first)) == entry.second);
    }
    // And each is romanNumeral of the step resolved in the reference key.
    for (const Preset& p : allPresets()) {
        CAPTURE(std::string(p.id));
        const Key reference = p.tonality == Tonality::Minor ? kAAeolian : kCIonian;
        std::string expected;
        for (const auto& [c, beats] : resolvePreset(p, reference)) {
            expected += (expected.empty() ? "" : " \xE2\x80\x93 ") + romanNumeral(c, reference);
        }
        CHECK(presetNumerals(p) == expected);
    }
}

// ---- DocumentStore::appendProgression / replaceProgression ----

namespace {

using Steps = std::vector<std::pair<Chord, double>>;

const Steps kFourSteps{{chord(0, "maj"), 4.0}, {chord(7, "maj"), 4.0}, {chord(9, "min"), 4.0}, {chord(5, "maj"), 4.0}};

/// Checks that `after` is exactly `before`: document, every counter, the revision, both selections, the fit target,
/// and the whole undo and redo history (each walked on copies).
void checkSameStore(const DocumentStore& before, const DocumentStore& after) {
    CHECK(after.doc() == before.doc());
    CHECK(after.nextId() == before.nextId());
    CHECK(after.nextSectionId() == before.nextSectionId());
    CHECK(after.nextTrackId() == before.nextTrackId());
    CHECK(after.nextNoteId() == before.nextNoteId());
    CHECK(after.selectedEventId() == before.selectedEventId());
    CHECK(after.selectedEventIds() == before.selectedEventIds());
    CHECK(after.noteSelection() == before.noteSelection());
    CHECK(after.fitTarget() == before.fitTarget());
    CHECK(after.revision() == before.revision());
    for (const bool undoing : {true, false}) {
        DocumentStore a = before;
        DocumentStore b = after;
        for (;;) {
            const bool stepA = undoing ? a.undo() : a.redo();
            const bool stepB = undoing ? b.undo() : b.redo();
            REQUIRE(stepA == stepB);
            if (!stepA) {
                break;
            }
            CHECK(a.doc() == b.doc());
        }
    }
}

/// A store with C, Am (ids 1, 2), no sections, Am selected.
DocumentStore twoChordStore() {
    DocumentStore store;
    REQUIRE(store.appendChord(chord(0, "maj")) == 1);
    REQUIRE(store.appendChord(chord(9, "min"), 2.0, 90) == 2);
    store.setSelectedEvent(2);
    return store;
}

}  // namespace

TEST_CASE("appendProgression: onto an empty document, one section at 0 and one undo step") {
    DocumentStore store;
    store.setProjectKey(key('D', 0, Mode::Dorian));
    store.setBrowsedKey(key('G', 0, Mode::Ionian));
    store.setAutoVoiceLead(true);
    const Document before = store.doc();
    CHECK(store.progressionRefusal(kFourSteps, ProgressionLoad::Append) == ProgressionRefusal::None);
    REQUIRE(store.appendProgression(kFourSteps, "Axis"));
    const Document& d = store.doc();
    REQUIRE(d.events.size() == 4);
    for (std::size_t i = 0; i < 4; ++i) {
        CAPTURE(i);
        CHECK(d.events[i] == ChordEvent{static_cast<int>(i) + 1, kFourSteps[i].first, 4.0, 100, 0, 0, false});
    }
    REQUIRE(d.sections.size() == 1);
    CHECK(d.sections[0] == Section{1, "Axis", 0, 0});
    CHECK(sectionsWellFormed(d));
    CHECK(store.nextId() == 5);
    CHECK(store.nextSectionId() == 2);
    CHECK(d.endBeat() == 16.0);
    // Keys, the voicing flag and live state are untouched.
    CHECK(d.projectKey == before.projectKey);
    CHECK(d.browsedKey == before.browsedKey);
    CHECK(d.voiceLeading == VoiceLeading::Smooth);

    // One step: undo restores the exact document; the counters keep their advance (ids are never reused).
    REQUIRE(store.undo());
    CHECK(store.doc() == before);
    CHECK(store.nextId() == 5);
    CHECK(store.nextSectionId() == 2);
    REQUIRE(store.redo());
    CHECK(store.doc().events.size() == 4);
    CHECK(store.doc().sections.size() == 1);
    REQUIRE(store.undo());
    REQUIRE(store.undo());  // the switch to Smooth: the load was exactly one step
    CHECK(store.doc().voiceLeading == VoiceLeading::Off);
}

TEST_CASE("appendProgression: onto an unsectioned progression, a leading default section and the preset's") {
    DocumentStore store = twoChordStore();
    const Document before = store.doc();
    REQUIRE(store.appendProgression(kFourSteps, "Dance minor"));
    const Document& d = store.doc();
    REQUIRE(d.events.size() == 6);
    CHECK(d.events[0] == before.events[0]);
    CHECK(d.events[1] == before.events[1]);
    CHECK(d.events[2].id == 3);
    CHECK(d.events[5].id == 6);
    REQUIRE(d.sections.size() == 2);
    CHECK(d.sections[0] == Section{1, "Section 1", 0, 0});
    CHECK(d.sections[1] == Section{2, "Dance minor", 1, 2});
    CHECK(sectionsWellFormed(d));
    CHECK(store.nextSectionId() == 3);
    CHECK(store.selectedEventIds() == std::vector<int>{3, 4, 5, 6});  // the loaded chords, the last the anchor
    CHECK(store.selectedEventId() == 6);
    REQUIRE(store.undo());
    CHECK(store.doc() == before);
    CHECK(store.selectedEventId() == kNoEventId);  // the loaded chords are gone; undo never restores a selection
    REQUIRE(store.undo());  // the load was one step: the next undo takes back the second append
    CHECK(store.doc().events.size() == 1);
}

TEST_CASE("appendProgression: the leading default section is named by count, not by id, after sections came and went") {
    DocumentStore store;
    REQUIRE(store.appendChord(chord(0, "maj")) == 1);
    REQUIRE(store.appendChord(chord(9, "min")) == 2);
    REQUIRE(store.addSection(0, "") == 1);
    REQUIRE(store.addSection(1, "") == 2);
    store.removeSection(2);
    store.removeSection(1);
    REQUIRE(store.doc().sections.empty());
    REQUIRE(store.appendProgression(kFourSteps, "Axis"));
    REQUIRE(store.doc().sections.size() == 2);
    CHECK(store.doc().sections[0] == Section{3, "Section 1", 2, 0});  // not "Section 3"
    CHECK(store.doc().sections[1] == Section{4, "Axis", 3, 2});
    // An empty preset name takes the next default: the third section is "Section 3".
    REQUIRE(store.appendProgression(kFourSteps, ""));
    REQUIRE(store.doc().sections.size() == 3);
    CHECK(store.doc().sections[2] == Section{5, "Section 3", 4, 6});
}

TEST_CASE("appendProgression: onto a sectioned progression, one new section at the join") {
    DocumentStore store = twoChordStore();
    REQUIRE(store.addSection(0, "Verse") == 1);
    REQUIRE(store.addSection(1, "Chorus") == 2);
    const Document before = store.doc();
    REQUIRE(store.appendProgression(kFourSteps, "Axis"));
    const Document& d = store.doc();
    REQUIRE(d.sections.size() == 3);
    CHECK(d.sections[0] == before.sections[0]);
    CHECK(d.sections[1] == before.sections[1]);
    CHECK(d.sections[2] == Section{3, "Axis", 2, 2});
    CHECK(sectionsWellFormed(d));
    CHECK(store.nextSectionId() == 4);
    REQUIRE(store.undo());
    CHECK(store.doc() == before);
}

TEST_CASE("replaceProgression: one section at 0, the old chords and sections gone, the loaded chords selected") {
    DocumentStore store = twoChordStore();
    REQUIRE(store.addSection(1, "Chorus") == 2);  // after the leading "Section 1"
    store.setProjectKey(key('A', 0, Mode::Aeolian));
    store.setProgressionLoop(false);
    store.setRelationMode(RelationMode::Function);
    const Document before = store.doc();
    REQUIRE(store.selectedEventId() == 2);
    CHECK(store.progressionRefusal(kFourSteps, ProgressionLoad::Replace) == ProgressionRefusal::None);
    REQUIRE(store.replaceProgression(kFourSteps, "Epic minor"));
    const Document& d = store.doc();
    REQUIRE(d.events.size() == 4);
    CHECK(d.events[0].id == 3);
    CHECK(d.events[3].id == 6);
    CHECK(d.events[3] == ChordEvent{6, kFourSteps[3].first, 4.0, 100, 0, 0, false});
    REQUIRE(d.sections.size() == 1);
    CHECK(d.sections[0] == Section{3, "Epic minor", 2, 0});
    CHECK(sectionsWellFormed(d));
    CHECK(store.selectedEventIds() == std::vector<int>{3, 4, 5, 6});
    CHECK(store.selectedEventId() == 6);
    CHECK(d.projectKey == before.projectKey);
    CHECK(d.progressionLoop == false);
    CHECK(d.relationMode == RelationMode::Function);
    CHECK(store.nextId() == 7);
    CHECK(store.nextSectionId() == 4);
    REQUIRE(store.undo());
    CHECK(store.doc() == before);
    CHECK(store.selectedEventId() == kNoEventId);  // the selection is never restored by undo
}

TEST_CASE("replaceProgression: onto an empty document") {
    DocumentStore store;
    REQUIRE(store.replaceProgression(kFourSteps, "Axis"));
    CHECK(store.doc().events.size() == 4);
    REQUIRE(store.doc().sections.size() == 1);
    CHECK(store.doc().sections[0] == Section{1, "Axis", 0, 0});
    REQUIRE(store.undo());
    CHECK(store.doc() == Document{});
}

TEST_CASE("appendProgression / replaceProgression: lengths clamped, an empty name takes the default") {
    DocumentStore store;
    const Steps steps{{chord(0, "maj"), 100.0}, {chord(2, "min"), 0.1}};
    REQUIRE(store.appendProgression(steps, ""));
    CHECK(store.doc().events[0].lengthBeats == kMaxLengthBeats);
    CHECK(store.doc().events[1].lengthBeats == kMinLengthBeats);
    CHECK(store.doc().sections[0].name == "Section 1");
    REQUIRE(store.replaceProgression(steps, std::string(80, 'x')));
    CHECK(store.doc().sections[0].name == std::string(kMaxSectionNameBytes, 'x'));
}

TEST_CASE("appendProgression / replaceProgression: refusals change nothing") {
    SUBCASE("empty steps") {
        DocumentStore store = twoChordStore();
        const DocumentStore before = store;
        CHECK(store.progressionRefusal({}, ProgressionLoad::Append) == ProgressionRefusal::Empty);
        CHECK(store.progressionRefusal({}, ProgressionLoad::Replace) == ProgressionRefusal::Empty);
        CHECK_FALSE(store.appendProgression({}, "X"));
        CHECK_FALSE(store.replaceProgression({}, "X"));
        checkSameStore(before, store);
    }
    SUBCASE("a non-finite length") {
        DocumentStore store = twoChordStore();
        const DocumentStore before = store;
        const Steps inf{{chord(0, "maj"), 4.0}, {chord(5, "maj"), std::numeric_limits<double>::infinity()}};
        const Steps nan{{chord(0, "maj"), std::nan("")}};
        CHECK(store.progressionRefusal(inf, ProgressionLoad::Append) == ProgressionRefusal::NonFiniteLength);
        CHECK(store.progressionRefusal(nan, ProgressionLoad::Replace) == ProgressionRefusal::NonFiniteLength);
        CHECK_FALSE(store.appendProgression(inf, "X"));
        CHECK_FALSE(store.replaceProgression(nan, "X"));
        checkSameStore(before, store);
    }
    SUBCASE("capacity: an append past kMaxChords, a replace with more than kMaxChords") {
        DocumentStore store;
        for (int i = 0; i < kMaxChords - 2; ++i) {
            REQUIRE(store.appendChord(chord(i % 12, "maj")) != kNoEventId);
        }
        REQUIRE(store.undo());  // 253 chords, and one entry on the redo stack
        store.setSelectedEvent(5);
        const DocumentStore before = store;
        CHECK(store.progressionRefusal(kFourSteps, ProgressionLoad::Append) == ProgressionRefusal::DocumentFull);
        CHECK_FALSE(store.appendProgression(kFourSteps, "Axis"));
        checkSameStore(before, store);
        const Steps full(static_cast<std::size_t>(kMaxChords) + 1, {chord(0, "maj"), 1.0});
        CHECK(store.progressionRefusal(full, ProgressionLoad::Replace) == ProgressionRefusal::DocumentFull);
        CHECK_FALSE(store.replaceProgression(full, "X"));
        checkSameStore(before, store);
        // Exactly full is fine, either way.
        const Steps three(3, {chord(0, "maj"), 1.0});
        CHECK(store.appendProgression(three, "Fill"));
        CHECK(store.doc().events.size() == static_cast<std::size_t>(kMaxChords));
        CHECK(store.replaceProgression(Steps(static_cast<std::size_t>(kMaxChords), {chord(0, "maj"), 1.0}), "All"));
        CHECK(store.doc().events.size() == static_cast<std::size_t>(kMaxChords));
    }
    SUBCASE("event ids: the counter must hand out the whole batch") {
        DocumentStore store(INT_MAX - 3);  // three ids left: INT_MAX-3 .. INT_MAX-1
        const DocumentStore before = store;
        CHECK(store.progressionRefusal(kFourSteps, ProgressionLoad::Append) == ProgressionRefusal::EventIdsExhausted);
        CHECK(store.progressionRefusal(kFourSteps, ProgressionLoad::Replace) == ProgressionRefusal::EventIdsExhausted);
        CHECK_FALSE(store.appendProgression(kFourSteps, "Axis"));
        CHECK_FALSE(store.replaceProgression(kFourSteps, "Axis"));
        checkSameStore(before, store);
        const Steps three(kFourSteps.begin(), kFourSteps.begin() + 3);
        REQUIRE(store.appendProgression(three, "Three"));
        CHECK(store.doc().events.back().id == INT_MAX - 1);
        CHECK(store.nextId() == INT_MAX);
        CHECK(store.appendChord(chord(0, "maj")) == kNoEventId);  // the counter stops, as before
    }
    SUBCASE("section ids: two for an append onto an unsectioned progression, one otherwise") {
        Document doc;
        doc.events.push_back(ChordEvent{1, chord(0, "maj"), 4.0, 100});
        doc.events.push_back(ChordEvent{2, chord(7, "maj"), 4.0, 100});
        DocumentStore store;
        store.replace(doc, 3, INT_MAX - 1);  // one section id left
        store.setSelectedEvent(1);
        const DocumentStore before = store;
        CHECK(store.progressionRefusal(kFourSteps, ProgressionLoad::Append) ==
              ProgressionRefusal::SectionIdsExhausted);
        CHECK_FALSE(store.appendProgression(kFourSteps, "Axis"));
        checkSameStore(before, store);
        CHECK(store.progressionRefusal(kFourSteps, ProgressionLoad::Replace) == ProgressionRefusal::None);
        REQUIRE(store.replaceProgression(kFourSteps, "Axis"));
        CHECK(store.doc().sections.front().id == INT_MAX - 1);
        CHECK(store.nextSectionId() == INT_MAX);
        // None left: both refused, even onto the now-sectioned progression.
        const DocumentStore exhausted = store;
        CHECK(store.progressionRefusal(kFourSteps, ProgressionLoad::Append) ==
              ProgressionRefusal::SectionIdsExhausted);
        CHECK(store.progressionRefusal(kFourSteps, ProgressionLoad::Replace) ==
              ProgressionRefusal::SectionIdsExhausted);
        CHECK_FALSE(store.appendProgression(kFourSteps, "Axis"));
        CHECK_FALSE(store.replaceProgression(kFourSteps, "Axis"));
        checkSameStore(exhausted, store);
    }
    SUBCASE("onto an empty document an append needs one section id") {
        DocumentStore store;
        store.replace(Document{}, 1, INT_MAX - 1);
        REQUIRE(store.appendProgression(kFourSteps, "Axis"));
        CHECK(store.doc().sections.size() == 1);
    }
}

// ---- DocumentStore::loadIntoSection ----

namespace {

using Ids = std::vector<int>;
using Sections = std::vector<Section>;

Ids eventIds(const Document& d) {
    Ids ids;
    for (const ChordEvent& e : d.events) {
        ids.push_back(e.id);
    }
    return ids;
}

/// Seven chords (ids 1..7, lengths 4, 2, 4, 1, 3, 4, 2 beats) in three sections: "Intro" (id 1, colour 0) on
/// chords 1-2, "Verse" (id 2, colour 1) on 3-5 and "Chorus" (id 3, colour 2) on 6-7; chord 4 selected.
DocumentStore threeSections() {
    DocumentStore store;
    const double lengths[] = {4.0, 2.0, 4.0, 1.0, 3.0, 4.0, 2.0};
    for (int i = 0; i < 7; ++i) {
        REQUIRE(store.appendChord(chord(i, "maj"), lengths[i]) == i + 1);
    }
    REQUIRE(store.addSection(0, "Intro") == 1);
    REQUIRE(store.addSection(2, "Verse") == 2);
    REQUIRE(store.addSection(5, "Chorus") == 3);
    store.setSelectedEvent(4);
    return store;
}

/// Three chords (ids 1..3, four beats each), each its own section: "A" (id 1), "B" (id 2), "C" (id 3).
DocumentStore oneChordSections() {
    DocumentStore store;
    for (int i = 0; i < 3; ++i) {
        REQUIRE(store.appendChord(chord(i, "maj"), 4.0) == i + 1);
    }
    REQUIRE(store.addSection(0, "A") == 1);
    REQUIRE(store.addSection(1, "B") == 2);
    REQUIRE(store.addSection(2, "C") == 3);
    return store;
}

/// Gives `store` what a refusal must leave alone besides the document: a Bass track with a note on the first chord,
/// that note selected, the fit list open on that track and chord, the first and last chords selected (the first the
/// anchor), and one step on the redo stack.
void seedLiveState(DocumentStore& store) {
    const int track = store.addTrack(TrackRole::Bass);
    REQUIRE(track != kNoTrackId);
    const int first = store.doc().events.front().id;
    const std::vector<int> notes = store.insertNotes(track, {NoteSpec{36, 0, 240}});
    REQUIRE(notes.size() == 1);
    store.setVelocity(first, 50);
    REQUIRE(store.undo());  // one step on the redo stack
    store.setNoteSelection(track, notes);
    store.setFitTarget(track, first);
    REQUIRE(store.fitTarget() == FitTarget{track, first});
    store.setSelectedEvents({first, store.doc().events.back().id}, first);
    REQUIRE(store.selectedEventIds().size() == 2);
    REQUIRE(store.noteSelection() == NoteSelection{track, notes});
}

/// Runs one `loadIntoSection` that must succeed as ONE undo step: no reason; the sections well formed; the revision
/// moved by one; the loaded chords made as `appendProgression` makes them (fresh ids in order, velocity 100, root
/// position, not manual, lengths clamped), next to each other, the selection with the last the anchor; the event
/// counter moved by their number and the section counter by one for an insert, none for a replace. Undo restores the
/// document exactly and redo the result, each moving the revision once, and the counters keep their advance.
void checkSectionLoad(DocumentStore& store, int sectionId, SectionPlace place, const Steps& steps, std::string name) {
    const Document before = store.doc();
    const int firstId = store.nextId();
    const int sectionIds = store.nextSectionId() + (place == SectionPlace::Replace ? 0 : 1);
    const std::uint64_t revision = store.revision();
    std::string refusal = "stale";
    REQUIRE(store.loadIntoSection(sectionId, place, steps, std::move(name), &refusal));
    CHECK(refusal.empty());
    const Document after = store.doc();
    CHECK(sectionsWellFormed(after));
    CHECK(store.revision() == revision + 1);
    const int n = static_cast<int>(steps.size());
    Ids loaded;
    for (int i = 0; i < n; ++i) {
        loaded.push_back(firstId + i);
    }
    CHECK(store.selectedEventIds() == loaded);
    CHECK(store.selectedEventId() == loaded.back());
    CHECK(store.nextId() == firstId + n);
    CHECK(store.nextSectionId() == sectionIds);
    const int at = store.findIndex(firstId);
    REQUIRE(at >= 0);
    for (int i = 0; i < n; ++i) {
        CAPTURE(i);
        const auto& step = steps[static_cast<std::size_t>(i)];
        CHECK(after.events.at(static_cast<std::size_t>(at + i)) ==
              ChordEvent{firstId + i, step.first, std::clamp(step.second, kMinLengthBeats, kMaxLengthBeats), 100, 0, 0,
                         false});
    }
    REQUIRE(store.undo());
    CHECK(store.doc() == before);
    CHECK(store.revision() == revision + 2);
    CHECK(store.selectedEventId() == kNoEventId);  // the loaded chords are gone; undo restores no selection
    CHECK(store.nextId() == firstId + n);
    CHECK(store.nextSectionId() == sectionIds);
    REQUIRE(store.redo());
    CHECK(store.doc() == after);
    CHECK(store.revision() == revision + 3);
    CHECK(store.nextId() == firstId + n);
    CHECK(store.nextSectionId() == sectionIds);
}

}  // namespace

TEST_CASE("loadIntoSection Replace: a middle section keeps id, colour and start; later sections move by the difference") {
    SUBCASE("growing: three chords become four") {
        DocumentStore store = threeSections();
        checkSectionLoad(store, 2, SectionPlace::Replace, kFourSteps, "Axis");
        CHECK(eventIds(store.doc()) == Ids{1, 2, 8, 9, 10, 11, 6, 7});
        CHECK(store.doc().sections == Sections{{1, "Intro", 0, 0}, {2, "Axis", 1, 2}, {3, "Chorus", 2, 6}});
        CHECK(store.doc().endBeat() == 28.0);
    }
    SUBCASE("shrinking: three chords become one") {
        DocumentStore store = threeSections();
        checkSectionLoad(store, 2, SectionPlace::Replace, Steps{{chord(9, "min"), 2.0}}, "Axis");
        CHECK(eventIds(store.doc()) == Ids{1, 2, 8, 6, 7});
        CHECK(store.doc().sections == Sections{{1, "Intro", 0, 0}, {2, "Axis", 1, 2}, {3, "Chorus", 2, 3}});
    }
    SUBCASE("as many chords: the later sections stay") {
        DocumentStore store = threeSections();
        const Steps three(kFourSteps.begin(), kFourSteps.begin() + 3);
        checkSectionLoad(store, 2, SectionPlace::Replace, three, "Axis");
        CHECK(eventIds(store.doc()) == Ids{1, 2, 8, 9, 10, 6, 7});
        CHECK(store.doc().sections == Sections{{1, "Intro", 0, 0}, {2, "Axis", 1, 2}, {3, "Chorus", 2, 5}});
    }
}

TEST_CASE("loadIntoSection Replace: the first, the last and the only section") {
    SUBCASE("the first stays at 0") {
        DocumentStore store = threeSections();
        const Steps three(kFourSteps.begin(), kFourSteps.begin() + 3);
        checkSectionLoad(store, 1, SectionPlace::Replace, three, "Lift");
        CHECK(eventIds(store.doc()) == Ids{8, 9, 10, 3, 4, 5, 6, 7});
        CHECK(store.doc().sections == Sections{{1, "Lift", 0, 0}, {2, "Verse", 1, 3}, {3, "Chorus", 2, 6}});
    }
    SUBCASE("the last runs to the end") {
        DocumentStore store = threeSections();
        checkSectionLoad(store, 3, SectionPlace::Replace, Steps{{chord(9, "min"), 4.0}}, "Outro");
        CHECK(eventIds(store.doc()) == Ids{1, 2, 3, 4, 5, 8});
        CHECK(store.doc().sections == Sections{{1, "Intro", 0, 0}, {2, "Verse", 1, 2}, {3, "Outro", 2, 5}});
    }
    SUBCASE("the only section: every chord replaced") {
        DocumentStore store;
        for (int i = 0; i < 3; ++i) {
            REQUIRE(store.appendChord(chord(i, "maj")) == i + 1);
        }
        REQUIRE(store.addSection(0, "All") == 1);
        checkSectionLoad(store, 1, SectionPlace::Replace, kFourSteps, "Axis");
        CHECK(eventIds(store.doc()) == Ids{4, 5, 6, 7});
        CHECK(store.doc().sections == Sections{{1, "Axis", 0, 0}});
    }
}

// checkSectionLoad checks the selection (4..7, anchor 7) straight after each load, before its undo and redo.
TEST_CASE("loadIntoSection Before / After: the only section") {
    const auto onlySection = [] {
        DocumentStore store;
        for (int i = 0; i < 3; ++i) {
            REQUIRE(store.appendChord(chord(i, "maj")) == i + 1);
        }
        REQUIRE(store.addSection(0, "All") == 1);
        return store;
    };
    SUBCASE("before it: the new section first, at 0, the old one after the batch") {
        DocumentStore store = onlySection();
        checkSectionLoad(store, 1, SectionPlace::Before, kFourSteps, "Axis");
        CHECK(eventIds(store.doc()) == Ids{4, 5, 6, 7, 1, 2, 3});
        CHECK(store.doc().sections == Sections{{2, "Axis", 1, 0}, {1, "All", 0, 4}});
    }
    SUBCASE("after it: at the end") {
        DocumentStore store = onlySection();
        checkSectionLoad(store, 1, SectionPlace::After, kFourSteps, "Axis");
        CHECK(eventIds(store.doc()) == Ids{1, 2, 3, 4, 5, 6, 7});
        CHECK(store.doc().sections == Sections{{1, "All", 0, 0}, {2, "Axis", 1, 3}});
    }
}

TEST_CASE("loadIntoSection: lengths are clamped in every place, 0.1 to 0.25 and 100 to 64") {
    const Steps extremes{{chord(0, "maj"), 0.1}, {chord(5, "maj"), 100.0}};
    for (const SectionPlace place : {SectionPlace::Replace, SectionPlace::Before, SectionPlace::After}) {
        CAPTURE(static_cast<int>(place));
        DocumentStore store = threeSections();
        checkSectionLoad(store, 2, place, extremes, "X");
        const Document& d = store.doc();
        CHECK(d.events.at(static_cast<std::size_t>(store.findIndex(8))).lengthBeats == 0.25);
        CHECK(d.events.at(static_cast<std::size_t>(store.findIndex(9))).lengthBeats == 64.0);
    }
}

TEST_CASE("loadIntoSection Replace: an empty name keeps the section's; a long one is cut at a character boundary") {
    DocumentStore store = threeSections();
    checkSectionLoad(store, 2, SectionPlace::Replace, kFourSteps, "");
    CHECK(store.doc().sections.at(1) == Section{2, "Verse", 1, 2});
    const std::string longName = std::string(63, 'x') + "\xCE\x94";  // 65 bytes: the Delta straddles the bound
    checkSectionLoad(store, 2, SectionPlace::Replace, kFourSteps, longName);
    CHECK(store.doc().sections.at(1) == Section{2, std::string(63, 'x'), 1, 2});
    checkSectionLoad(store, 2, SectionPlace::Replace, kFourSteps, std::string(63, 'x'));  // the same name: still a load
    CHECK(eventIds(store.doc()) == Ids{1, 2, 16, 17, 18, 19, 6, 7});
}

TEST_CASE("loadIntoSection Before / After: a new section beside the target, later sections moved by the batch") {
    SUBCASE("before the first: the new section becomes the first, at 0") {
        DocumentStore store = threeSections();
        checkSectionLoad(store, 1, SectionPlace::Before, kFourSteps, "Axis");
        CHECK(eventIds(store.doc()) == Ids{8, 9, 10, 11, 1, 2, 3, 4, 5, 6, 7});
        CHECK(store.doc().sections ==
              Sections{{4, "Axis", 3, 0}, {1, "Intro", 0, 4}, {2, "Verse", 1, 6}, {3, "Chorus", 2, 9}});
    }
    SUBCASE("before a middle section") {
        DocumentStore store = threeSections();
        checkSectionLoad(store, 2, SectionPlace::Before, kFourSteps, "Axis");
        CHECK(eventIds(store.doc()) == Ids{1, 2, 8, 9, 10, 11, 3, 4, 5, 6, 7});
        CHECK(store.doc().sections ==
              Sections{{1, "Intro", 0, 0}, {4, "Axis", 3, 2}, {2, "Verse", 1, 6}, {3, "Chorus", 2, 9}});
    }
    SUBCASE("after a middle section") {
        DocumentStore store = threeSections();
        checkSectionLoad(store, 2, SectionPlace::After, kFourSteps, "Axis");
        CHECK(eventIds(store.doc()) == Ids{1, 2, 3, 4, 5, 8, 9, 10, 11, 6, 7});
        CHECK(store.doc().sections ==
              Sections{{1, "Intro", 0, 0}, {2, "Verse", 1, 2}, {4, "Axis", 3, 5}, {3, "Chorus", 2, 9}});
    }
    SUBCASE("after the last: at the end") {
        DocumentStore store = threeSections();
        checkSectionLoad(store, 3, SectionPlace::After, kFourSteps, "Axis");
        CHECK(eventIds(store.doc()) == Ids{1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11});
        CHECK(store.doc().sections ==
              Sections{{1, "Intro", 0, 0}, {2, "Verse", 1, 2}, {3, "Chorus", 2, 5}, {4, "Axis", 3, 7}});
    }
    SUBCASE("the colour is the new id's turn in the cycle, which may repeat a neighbour's") {
        DocumentStore store;
        Document doc;
        doc.events = {ChordEvent{1, chord(0, "maj"), 4.0, 100}, ChordEvent{2, chord(7, "maj"), 4.0, 100}};
        doc.sections = {Section{1, "Intro", 0, 0}, Section{8, "Verse", 7, 1}};
        store.replace(doc, 3, 9);
        checkSectionLoad(store, 8, SectionPlace::Before, kFourSteps, "Axis");
        CHECK(store.doc().sections == Sections{{1, "Intro", 0, 0}, {9, "Axis", 0, 1}, {8, "Verse", 7, 5}});
    }
    SUBCASE("an empty name takes the next default, past names already taken") {
        DocumentStore store = threeSections();
        checkSectionLoad(store, 2, SectionPlace::After, kFourSteps, "");
        CHECK(store.doc().sections.at(2).name == "Section 4");
        store.renameSection(1, "Section 5");
        checkSectionLoad(store, 1, SectionPlace::Before, kFourSteps, "");
        CHECK(store.doc().sections.at(0).name == "Section 6");
    }
    SUBCASE("a long name is cut") {
        DocumentStore store = threeSections();
        checkSectionLoad(store, 3, SectionPlace::After, kFourSteps, std::string(80, 'y'));
        CHECK(store.doc().sections.back().name == std::string(kMaxSectionNameBytes, 'y'));
    }
}

TEST_CASE("loadIntoSection: one-chord sections, first, middle and last, in every place") {
    struct Case {
        int sectionId;
        SectionPlace place;
        Ids events;
        Sections sections;
    };
    const Case cases[] = {
        {1, SectionPlace::Replace, {4, 5, 2, 3}, {{1, "New", 0, 0}, {2, "B", 1, 2}, {3, "C", 2, 3}}},
        {2, SectionPlace::Replace, {1, 4, 5, 3}, {{1, "A", 0, 0}, {2, "New", 1, 1}, {3, "C", 2, 3}}},
        {3, SectionPlace::Replace, {1, 2, 4, 5}, {{1, "A", 0, 0}, {2, "B", 1, 1}, {3, "New", 2, 2}}},
        {1, SectionPlace::Before, {4, 5, 1, 2, 3}, {{4, "New", 3, 0}, {1, "A", 0, 2}, {2, "B", 1, 3}, {3, "C", 2, 4}}},
        {2, SectionPlace::Before, {1, 4, 5, 2, 3}, {{1, "A", 0, 0}, {4, "New", 3, 1}, {2, "B", 1, 3}, {3, "C", 2, 4}}},
        {3, SectionPlace::Before, {1, 2, 4, 5, 3}, {{1, "A", 0, 0}, {2, "B", 1, 1}, {4, "New", 3, 2}, {3, "C", 2, 4}}},
        {1, SectionPlace::After, {1, 4, 5, 2, 3}, {{1, "A", 0, 0}, {4, "New", 3, 1}, {2, "B", 1, 3}, {3, "C", 2, 4}}},
        {2, SectionPlace::After, {1, 2, 4, 5, 3}, {{1, "A", 0, 0}, {2, "B", 1, 1}, {4, "New", 3, 2}, {3, "C", 2, 4}}},
        {3, SectionPlace::After, {1, 2, 3, 4, 5}, {{1, "A", 0, 0}, {2, "B", 1, 1}, {3, "C", 2, 2}, {4, "New", 3, 3}}},
    };
    const Steps two{{chord(9, "min"), 2.0}, {chord(5, "maj"), 6.0}};
    for (const Case& c : cases) {
        CAPTURE(c.sectionId);
        CAPTURE(static_cast<int>(c.place));
        DocumentStore store = oneChordSections();
        checkSectionLoad(store, c.sectionId, c.place, two, "New");
        CHECK(eventIds(store.doc()) == c.events);
        CHECK(store.doc().sections == c.sections);
    }
}

TEST_CASE("loadIntoSection: refusals change nothing, each with its reason") {
    constexpr SectionPlace kPlaces[] = {SectionPlace::Replace, SectionPlace::Before, SectionPlace::After};
    SUBCASE("an unknown section id, checked before anything else") {
        DocumentStore store = threeSections();
        seedLiveState(store);
        const DocumentStore before = store;
        std::string refusal;
        for (const SectionPlace place : kPlaces) {
            CHECK_FALSE(store.loadIntoSection(9, place, kFourSteps, "Axis", &refusal));
            CHECK(refusal == "No section with id 9");
            CHECK_FALSE(store.loadIntoSection(9, place, {}, "Axis", &refusal));
            CHECK(refusal == "No section with id 9");
        }
        CHECK_FALSE(store.loadIntoSection(kNoSectionId, SectionPlace::Replace, kFourSteps, "Axis", &refusal));
        CHECK(refusal == "No section with id -1");
        checkSameStore(before, store);
    }
    SUBCASE("an empty batch and a non-finite length") {
        DocumentStore store = threeSections();
        seedLiveState(store);
        const DocumentStore before = store;
        const Steps nan{{chord(0, "maj"), 4.0}, {chord(5, "maj"), std::nan("")}};
        const Steps inf{{chord(0, "maj"), std::numeric_limits<double>::infinity()}};
        std::string refusal;
        for (const SectionPlace place : kPlaces) {
            CHECK(store.progressionRefusal({}, 2, place) == ProgressionRefusal::Empty);
            CHECK_FALSE(store.loadIntoSection(2, place, {}, "Axis", &refusal));
            CHECK(refusal == "The progression is empty");
            CHECK(store.progressionRefusal(nan, 2, place) == ProgressionRefusal::NonFiniteLength);
            CHECK_FALSE(store.loadIntoSection(2, place, nan, "Axis", &refusal));
            CHECK(refusal == "Chord lengths must be finite");
            CHECK_FALSE(store.loadIntoSection(2, place, inf, "Axis", &refusal));
            CHECK(refusal == "Chord lengths must be finite");
        }
        checkSameStore(before, store);
    }
    SUBCASE("capacity: a replace frees the section's chords first") {
        DocumentStore store;
        for (int i = 0; i < kMaxChords - 4; ++i) {
            REQUIRE(store.appendChord(chord(i % 12, "maj"), 1.0) != kNoEventId);
        }
        REQUIRE(store.addSection(0, "Head") == 1);
        REQUIRE(store.addSection(kMaxChords - 8, "Tail") == 2);  // the last four of 252 chords
        seedLiveState(store);
        const DocumentStore before = store;
        const Steps eight(8, {chord(2, "min"), 1.0});
        const Steps nine(9, {chord(2, "min"), 1.0});
        const Steps four(4, {chord(2, "min"), 1.0});
        const Steps five(5, {chord(2, "min"), 1.0});
        std::string refusal;
        CHECK(store.progressionRefusal(nine, 2, SectionPlace::Replace) == ProgressionRefusal::DocumentFull);
        CHECK_FALSE(store.loadIntoSection(2, SectionPlace::Replace, nine, "X", &refusal));
        CHECK(refusal == "At most 256 chords");
        for (const SectionPlace place : {SectionPlace::Before, SectionPlace::After}) {
            CHECK(store.progressionRefusal(five, 2, place) == ProgressionRefusal::DocumentFull);
            CHECK_FALSE(store.loadIntoSection(2, place, five, "X", &refusal));
            CHECK(refusal == "At most 256 chords");
        }
        checkSameStore(before, store);
        // Exactly full is fine: 252 - 4 + 8, and 252 + 4.
        CHECK(store.progressionRefusal(eight, 2, SectionPlace::Replace) == ProgressionRefusal::None);
        checkSectionLoad(store, 2, SectionPlace::Replace, eight, "X");
        CHECK(store.doc().events.size() == static_cast<std::size_t>(kMaxChords));
        for (const SectionPlace place : {SectionPlace::Before, SectionPlace::After}) {
            DocumentStore copy = before;
            CHECK(copy.progressionRefusal(four, 1, place) == ProgressionRefusal::None);
            checkSectionLoad(copy, 1, place, four, "X");
            CHECK(copy.doc().events.size() == static_cast<std::size_t>(kMaxChords));
        }
    }
    SUBCASE("event ids: the counter must hand out the whole batch") {
        Document doc;
        for (int i = 1; i <= 3; ++i) {
            doc.events.push_back(ChordEvent{i, chord(i, "maj"), 4.0, 100});
        }
        doc.sections = {Section{1, "A", 0, 0}, Section{2, "B", 1, 2}};
        DocumentStore store;
        store.replace(doc, INT_MAX - 3);  // three ids left: INT_MAX-3 .. INT_MAX-1
        seedLiveState(store);
        const DocumentStore before = store;
        std::string refusal;
        for (const SectionPlace place : kPlaces) {
            CHECK(store.progressionRefusal(kFourSteps, 2, place) == ProgressionRefusal::EventIdsExhausted);
            CHECK_FALSE(store.loadIntoSection(2, place, kFourSteps, "Axis", &refusal));
            CHECK(refusal == "No event ids are left");
        }
        checkSameStore(before, store);
        const Steps three(kFourSteps.begin(), kFourSteps.begin() + 3);
        for (const SectionPlace place : kPlaces) {
            DocumentStore copy = before;
            checkSectionLoad(copy, 2, place, three, "Axis");
            CHECK(copy.nextId() == INT_MAX);
            CHECK(copy.findIndex(INT_MAX - 1) >= 0);
        }
    }
    SUBCASE("section ids: an insert needs one, a replace none") {
        Document doc;
        doc.events = {ChordEvent{1, chord(0, "maj"), 4.0, 100}, ChordEvent{2, chord(7, "maj"), 4.0, 100}};
        doc.sections = {Section{1, "A", 0, 0}, Section{2, "B", 1, 1}};
        DocumentStore store;
        store.replace(doc, 3, INT_MAX);  // none left
        seedLiveState(store);
        const DocumentStore before = store;
        std::string refusal;
        for (const SectionPlace place : {SectionPlace::Before, SectionPlace::After}) {
            CHECK(store.progressionRefusal(kFourSteps, 2, place) == ProgressionRefusal::SectionIdsExhausted);
            CHECK_FALSE(store.loadIntoSection(2, place, kFourSteps, "Axis", &refusal));
            CHECK(refusal == "No section ids are left");
        }
        checkSameStore(before, store);
        CHECK(store.progressionRefusal(kFourSteps, 2, SectionPlace::Replace) == ProgressionRefusal::None);
        checkSectionLoad(store, 2, SectionPlace::Replace, kFourSteps, "Axis");
        CHECK(store.nextSectionId() == INT_MAX);
        // Exactly one left: an insert takes it.
        DocumentStore last;
        last.replace(doc, 3, INT_MAX - 1);
        checkSectionLoad(last, 1, SectionPlace::After, kFourSteps, "Axis");
        CHECK(last.doc().sections.at(1).id == INT_MAX - 1);
        CHECK(last.nextSectionId() == INT_MAX);
    }
}

TEST_CASE("isDefaultSectionName: exactly \"Section <n>\", n in 1..256 without a leading zero") {
    for (const char* name : {"Section 1", "Section 12", "Section 99", "Section 256"}) {
        CAPTURE(name);
        CHECK(isDefaultSectionName(name));
    }
    for (const char* name : {"Section 0", "Section 01", "Section 007", "Section", "Section ", "section 1", "SECTION 1",
                             "Section 1 ", " Section 1", "Section  1", "Section -1", "Section +1", "Section 1a",
                             "Section 1.0", "Section\t1", "Section 257", "Section 1000", "Section 2147483648",
                             "Section 99999999999999999999", "Verse", ""}) {
        CAPTURE(name);
        CHECK_FALSE(isDefaultSectionName(name));
    }
    // Every default name the store hands out up to the bound passes.
    DocumentStore store;
    for (int i = 0; i < kMaxChords; ++i) {
        REQUIRE(store.appendChord(chord(0, "maj"), 1.0) != kNoEventId);
    }
    for (int i = 0; i < kMaxChords; ++i) {
        REQUIRE(store.addSection(i) != kNoSectionId);
    }
    for (const Section& s : store.doc().sections) {
        CAPTURE(s.name);
        CHECK(isDefaultSectionName(s.name));
    }
}

TEST_CASE("isPresetName: every preset's name and the fourteen retired ones, exactly") {
    REQUIRE(allPresets().size() == 79);
    for (const Preset& p : allPresets()) {
        CAPTURE(p.name);
        CHECK(isPresetName(p.name));
    }
    // The names step 1 removed: projects and sketches saved before it still hold sections named so.
    const char* const retired[] = {"Deep house",      "Dorian house",     "Phrygian techno", "Semitone minor",
                                   "Tritone pull",    "Dub techno",       "Dub shift",       "Whole-tone haze",
                                   "Wide thirteenths", "Slow minor",      "Funk vamp",       "Lydian float",
                                   "Mystery",         "Deep space"};
    for (const char* name : retired) {
        CAPTURE(name);
        CHECK(isPresetName(name));
        CHECK(std::none_of(allPresets().begin(), allPresets().end(),
                           [&](const Preset& p) { return std::string_view(p.name) == name; }));
    }
    for (const char* name : {"Verse", "deep house", "Deep house ", "Deep", "Axis ", "axis", "Section 1", ""}) {
        CAPTURE(name);
        CHECK_FALSE(isPresetName(name));
    }
}

TEST_CASE("loading a resolved preset: every preset appends and replaces as one step") {
    for (const Preset& p : allPresets()) {
        CAPTURE(std::string(p.id));
        DocumentStore store = twoChordStore();
        const Document before = store.doc();
        const Steps steps = resolvePreset(p, key('E', -1, Mode::Ionian));
        REQUIRE(store.appendProgression(steps, p.name));
        CHECK(store.doc().events.size() == 2 + steps.size());
        CHECK(store.doc().sections.back().name == p.name);
        CHECK(store.doc().endBeat() == doctest::Approx(before.endBeat() + [&] {
                  double sum = 0.0;
                  for (const PresetStep& s : p.steps) {
                      sum += s.beats;
                  }
                  return sum;
              }()));
        REQUIRE(store.replaceProgression(steps, p.name));
        CHECK(store.doc().events.size() == steps.size());
        REQUIRE(store.undo());
        REQUIRE(store.undo());
        CHECK(store.doc() == before);
    }
}

TEST_CASE("resolvePreset with a meter: each step's beats scale by barBeats / 4") {
    const Preset& axis = preset("axis");  // four one-bar chords
    const struct { Meter m; double beats; } cases[] = {{{4, 4}, 4.0}, {{3, 4}, 3.0}, {{6, 8}, 3.0},
                                                       {{7, 8}, 3.5}, {{2, 4}, 2.0}, {{12, 8}, 6.0}};
    for (const auto& c : cases) {
        CAPTURE(c.m.num);
        CAPTURE(c.m.den);
        const Steps steps = resolvePreset(axis, kCIonian, c.m);
        REQUIRE(steps.size() == 4);
        for (const auto& s : steps) {
            CHECK(s.second == c.beats);
        }
    }
    // the same chords as the meterless overload
    CHECK(resolvePreset(axis, kCIonian, Meter{3, 4}).front().first == resolvePreset(axis, kCIonian).front().first);
}

TEST_CASE("resolvePreset with a meter: scaled lengths stay within the store's limits") {
    for (const Preset& p : allPresets()) {
        for (const Meter m : {Meter{1, 8}, Meter{16, 2}, Meter{16, 4}}) {
            for (const auto& s : resolvePreset(p, kCIonian, m)) {
                CHECK(std::isfinite(s.second));
                CHECK(s.second >= kMinLengthBeats);
                CHECK(s.second <= kMaxLengthBeats);
            }
        }
    }
    CHECK(resolvePreset(preset("axis"), kCIonian, Meter{1, 8}).front().second == 0.5);   // 4 * 0.5 / 4
    CHECK(resolvePreset(preset("axis"), kCIonian, Meter{16, 2}).front().second == 32.0);
}
