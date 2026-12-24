// Section variations (plan 2026-12-17): the saved state (Task 2), the two commands and the snapshot members
// (Task 6).
#include "doctest.h"
#include "untouched_store.h"

#include "chordlab/chord.h"
#include "chordlab/compiler.h"
#include "chordlab/document.h"
#include "chordlab/harmony.h"
#include "chordlab/json_api.h"
#include "chordlab/palette.h"
#include "chordlab/pitch.h"
#include "chordlab/scale.h"
#include "chordlab/tracks.h"
#include "chordlab/variations.h"
#include "chordlab/voicing.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <climits>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

using namespace chordlab;
using nlohmann::json;

namespace {

Chord chord(PitchClass root, std::string_view typeId) {
    return Chord{root, &chordType(typeId)};
}

/// Seven chords (ids 1..7, four beats each): "Chorus" (id 1) on chords 1-3, "Chorus 2" (id 2) on 4-6, a Different
/// ending of section 1 at take 3, and "Outro" (id 3) on chord 7. Counters derived.
DocumentStore withVariation() {
    Document doc;
    for (int i = 0; i < 7; ++i) {
        doc.events.push_back(ChordEvent{i + 1, chord(i, "maj"), 4.0, 100});
    }
    doc.sections.push_back(Section{1, "Chorus", 0, 0});
    doc.sections.push_back(Section{2, "Chorus 2", 1, 3, SectionVariation{VariationKind::Ending, 3, 1}});
    doc.sections.push_back(Section{3, "Outro", 2, 6});
    DocumentStore store;
    store.replace(std::move(doc), 8);
    return store;
}

const SectionVariation kEnding3{VariationKind::Ending, 3, 1};

const Section& sectionById(const DocumentStore& store, int id) {
    const int s = store.findSectionIndex(id);
    REQUIRE(s >= 0);
    return store.doc().sections[static_cast<std::size_t>(s)];
}

/// `store` saved and loaded into a fresh store.
DocumentStore reloaded(const DocumentStore& store) {
    DocumentStore loaded;
    std::string error;
    REQUIRE_MESSAGE(loadStateJson(loaded, stateJson(store), error), error);
    return loaded;
}

/// The state of `store` with section `index`'s `variation` member set to `value` (or removed for a discarded json).
std::string stateWithVariation(const DocumentStore& store, std::size_t index, const json& value) {
    json state = json::parse(stateJson(store));
    if (value.is_discarded()) {
        state["sections"][index].erase("variation");
    } else {
        state["sections"][index]["variation"] = value;
    }
    return state.dump();
}

}  // namespace

// --- Saved state (D2, D4) -------------------------------------------------------------------

TEST_CASE("variation state: a record is written as {kind, take, source} and read back") {
    const DocumentStore store = withVariation();
    const json state = json::parse(stateJson(store));
    CHECK(state.at("sections").at(1).at("variation") == json({{"kind", "ending"}, {"take", 3}, {"source", 1}}));
    CHECK_FALSE(state.at("sections").at(0).contains("variation"));
    CHECK_FALSE(state.at("sections").at(2).contains("variation"));
    const DocumentStore loaded = reloaded(store);
    CHECK(loaded.doc() == store.doc());
    CHECK(sectionById(loaded, 2).variation == kEnding3);
    CHECK(stateJson(loaded) == stateJson(store));
}

TEST_CASE("variation state: every kind's wire name round-trips") {
    const std::pair<VariationKind, const char*> kinds[] = {
        {VariationKind::Ending, "ending"},         {VariationKind::Turnaround, "turnaround"},
        {VariationKind::SecondHalf, "secondHalf"}, {VariationKind::Colour, "colour"},
        {VariationKind::HalfTime, "halfTime"},     {VariationKind::DoubleTime, "doubleTime"},
    };
    for (const auto& entry : kinds) {
        const VariationKind kind = entry.first;
        const char* name = entry.second;
        CAPTURE(name);
        DocumentStore store = withVariation();
        Document doc = store.doc();
        doc.sections[1].variation = SectionVariation{kind, 5, 3};
        store.replace(doc, 8);
        const json state = json::parse(stateJson(store));
        CHECK(state.at("sections").at(1).at("variation").at("kind") == name);
        CHECK(sectionById(reloaded(store), 2).variation == SectionVariation{kind, 5, 3});
    }
}

TEST_CASE("variation state: a preset Replace on the variation, saved and reloaded, leaves a plain section (Q4)") {
    DocumentStore store = withVariation();
    CHECK(sectionById(reloaded(store), 2).variation == kEnding3);
    std::string error;
    REQUIRE_MESSAGE(applyCommandJson(store, R"({"schema":1,"cmd":"loadPresetAtSection","id":"axis","sectionId":2,)"
                                            R"("place":"replace"})",
                                     error),
                    error);
    CHECK(sectionById(store, 2).variation == std::nullopt);
    const DocumentStore loaded = reloaded(store);
    CHECK(sectionById(loaded, 2).variation == std::nullopt);
    CHECK_FALSE(json::parse(stateJson(loaded)).at("sections").at(1).contains("variation"));
}

TEST_CASE("variation state: an absent member means no record; a state without records is today's bytes") {
    DocumentStore store = withVariation();
    const std::string text = stateWithVariation(store, 1, json(json::value_t::discarded));
    DocumentStore loaded;
    std::string error;
    REQUIRE_MESSAGE(loadStateJson(loaded, text, error), error);
    CHECK(sectionById(loaded, 2).variation == std::nullopt);
    const std::string saved = stateJson(loaded);
    CHECK(saved.find("variation") == std::string::npos);
    // The same document built without the member at all writes the same bytes.
    Document plain = store.doc();
    plain.sections[1].variation.reset();
    DocumentStore plainStore;
    plainStore.replace(plain, 8, loaded.nextSectionId());
    CHECK(stateJson(plainStore) == saved);
}

TEST_CASE("variation state: a malformed or impossible record is dropped, and the state still loads") {
    const DocumentStore store = withVariation();
    const json bad[] = {
        json("ending"),                                                       // not an object
        json::array(),                                                        // not an object
        json(nullptr),                                                        // not an object
        json({{"kind", "chorus"}, {"take", 0}, {"source", 1}}),               // an unknown kind
        json({{"kind", 3}, {"take", 0}, {"source", 1}}),                      // a kind that is no string
        json({{"take", 0}, {"source", 1}}),                                   // no kind
        json({{"kind", "ending"}, {"take", 6}, {"source", 1}}),               // a take outside 0..5
        json({{"kind", "ending"}, {"take", -1}, {"source", 1}}),
        json({{"kind", "ending"}, {"take", 1.5}, {"source", 1}}),
        json({{"kind", "ending"}, {"source", 1}}),                            // no take
        json({{"kind", "ending"}, {"take", 0}, {"source", 0}}),               // a source outside 1..INT_MAX-1
        json({{"kind", "ending"}, {"take", 0}, {"source", INT_MAX}}),
        json({{"kind", "ending"}, {"take", 0}, {"source", 4294967296LL}}),
        json({{"kind", "ending"}, {"take", 0}, {"source", "1"}}),
        json({{"kind", "ending"}, {"take", 0}}),                              // no source
        json({{"kind", "ending"}, {"take", 0}, {"source", 2}}),               // its own id
        json({{"kind", "ending"}, {"take", 0}, {"source", 4}}),               // at the given counter (4): impossible
        json({{"kind", "ending"}, {"take", 0}, {"source", 9}}),               // above the given counter
    };
    for (const json& value : bad) {
        CAPTURE(value.dump());
        DocumentStore loaded;
        std::string error;
        REQUIRE_MESSAGE(loadStateJson(loaded, stateWithVariation(store, 1, value), error), error);
        CHECK(sectionById(loaded, 2).variation == std::nullopt);
        CHECK(sectionById(loaded, 2).name == "Chorus 2");  // only the record goes
        CHECK(loaded.nextSectionId() == 4);
    }
    SUBCASE("a source below the counter is kept, whether or not that section exists") {
        DocumentStore loaded;
        std::string error;
        const json value = {{"kind", "colour"}, {"take", 0}, {"source", 3}};
        REQUIRE(loadStateJson(loaded, stateWithVariation(store, 0, value), error));
        CHECK(sectionById(loaded, 1).variation == SectionVariation{VariationKind::Colour, 0, 3});
    }
}

TEST_CASE("variation state: an absent counter is derived past every record source (D2)") {
    DocumentStore store = withVariation();
    json state = json::parse(stateJson(store));
    state["sections"][1]["variation"]["source"] = 9;  // a section that is gone
    state.erase("nextSectionId");
    DocumentStore loaded;
    std::string error;
    REQUIRE_MESSAGE(loadStateJson(loaded, state.dump(), error), error);
    CHECK(loaded.nextSectionId() == 10);
    CHECK(sectionById(loaded, 2).variation == SectionVariation{VariationKind::Ending, 3, 9});
}

TEST_CASE("variation state: reload, add, undo and redo never reconnect a record to a new section") {
    DocumentStore store = withVariation();
    store.removeSection(1);  // the source goes
    REQUIRE(sectionById(store, 2).variation == kEnding3);
    DocumentStore loaded = reloaded(store);
    const int added = loaded.addSection(1, "New");
    CHECK(added != 1);
    CHECK(added == 4);
    REQUIRE(loaded.undo());
    REQUIRE(loaded.redo());
    CHECK(loaded.findSectionIndex(1) < 0);
    const DocumentStore again = reloaded(loaded);
    CHECK(again.findSectionIndex(1) < 0);
    CHECK(sectionById(again, 2).variation == kEnding3);
    CHECK(again.nextSectionId() == 5);
}

// --- Commands (D16, D17) ---------------------------------------------------------------------------

namespace {

struct Reply {
    bool ok;
    std::string error;
    bool changed;
};

Reply send(DocumentStore& store, json cmd) {
    if (!cmd.contains("schema")) {
        cmd["schema"] = kJsonSchema;
    }
    Reply r{false, {}, true};
    r.ok = applyCommandJson(store, cmd.dump(), r.error, &r.changed);
    return r;
}

json insertVariation(int sectionId, const char* kind) {
    return json{{"cmd", "insertVariation"}, {"sectionId", sectionId}, {"kind", kind}};
}

json retakeVariation(int sectionId) {
    return json{{"cmd", "retakeVariation"}, {"sectionId", sectionId}};
}

/// C major: "Chorus" (section 1) `C Am F G` (ids 1-4), "Outro" (section 2) `C` (id 5), four beats each; a Bass track
/// with one note on each chord.
DocumentStore song() {
    Document doc;
    const Chord chords[] = {chord(0, "maj"), chord(9, "min"), chord(5, "maj"), chord(7, "maj"), chord(0, "maj")};
    Track bass{1, "Bass", TrackRole::Bass};
    for (int i = 0; i < 5; ++i) {
        doc.events.push_back(ChordEvent{i + 1, chords[i], 4.0, 100});
        bass.notes.push_back(TrackNote{i + 1, 36 + i, i + 1, 0, 480, 100});
    }
    doc.sections = {Section{1, "Chorus", 0, 0}, Section{2, "Outro", 1, 4}};
    doc.tracks = {bass};
    DocumentStore store;
    store.replace(std::move(doc), 6);
    return store;
}

/// The chords of section `id`.
std::vector<Chord> chordsOf(const DocumentStore& store, int id) {
    std::vector<Chord> out;
    for (const ChordEvent& e : sectionChords(store.doc(), id)) {
        out.push_back(e.chord);
    }
    return out;
}

/// A refused command: its exact error, nothing changed.
void refused(DocumentStore& store, const json& cmd, const std::string& error) {
    CAPTURE(cmd.dump());
    const testing::Untouched was(store);
    const Reply r = send(store, cmd);
    CHECK_FALSE(r.ok);
    CHECK(r.error == error);
    CHECK_FALSE(r.changed);
    was.check(store);
}

/// 64-beat chords: `filler` F chords in "Long" (section 1), then "Last" (section 2) `Cmaj7 Bm7b5` with a Bass note on
/// Bm7b5 at offset 61440 (inactive), then `after` more F chords in "Tail" (section 3) when `after` > 0.
DocumentStore domainDoc(int filler, int after = 0) {
    Document doc;
    int id = 1;
    for (int i = 0; i < filler; ++i) {
        doc.events.push_back(ChordEvent{id++, chord(5, "maj"), 64.0, 100});
    }
    doc.events.push_back(ChordEvent{id++, chord(0, "maj7"), 64.0, 100});
    const int dim = id;
    doc.events.push_back(ChordEvent{id++, chord(11, "m7b5"), 64.0, 100});
    doc.sections = {Section{1, "Long", 0, 0}, Section{2, "Last", 1, filler}};
    if (after > 0) {
        doc.sections.push_back(Section{3, "Tail", 2, filler + 2});
        for (int i = 0; i < after; ++i) {
            doc.events.push_back(ChordEvent{id++, chord(5, "maj"), 64.0, 100});
        }
    }
    Track bass{1, "Bass", TrackRole::Bass};
    bass.notes = {TrackNote{1, 47, dim, 61440, 30, 100}};
    doc.tracks = {bass};
    DocumentStore store;
    store.replace(std::move(doc), id);
    return store;
}

const std::string kKinds =
    "must be one of \"ending\", \"turnaround\", \"secondHalf\", \"colour\", \"halfTime\", \"doubleTime\"";

}  // namespace

TEST_CASE("insertVariation: names, places and selects the changed chords") {
    DocumentStore store = song();
    const Reply r = send(store, insertVariation(1, "ending"));
    REQUIRE_MESSAGE(r.ok, r.error);
    CHECK(r.changed);
    const Section& added = sectionById(store, 3);
    CHECK(added.name == "Chorus 2");
    CHECK(added.firstEventIndex == 4);
    CHECK(added.variation == SectionVariation{VariationKind::Ending, 0, 1});
    CHECK(chordsOf(store, 3) == std::vector<Chord>{chord(0, "maj"), chord(9, "min"), chord(5, "maj"), chord(9, "min")});
    CHECK(store.selectedEventIds() == std::vector<int>{9});
    CHECK(store.selectedEventId() == 9);
    // the notes of the kept chords came along; the changed chord's did not
    int copied = 0;
    for (const TrackNote& n : store.doc().tracks[0].notes) {
        copied += n.anchorEventId >= 6 ? 1 : 0;
    }
    CHECK(copied == 3);
    SUBCASE("a second variation of the same source") {
        REQUIRE(send(store, insertVariation(1, "turnaround")).ok);
        CHECK(sectionById(store, 4).name == "Chorus 3");
        CHECK(sectionById(store, 4).variation == SectionVariation{VariationKind::Turnaround, 0, 1});
        CHECK(sectionById(store, 4).firstEventIndex == 4);  // right after the source
        CHECK(sectionById(store, 3).firstEventIndex == 8);
    }
}

TEST_CASE("insertVariation: a pace insert selects every chord") {
    DocumentStore store = song();
    REQUIRE(send(store, insertVariation(1, "halfTime")).ok);
    CHECK(store.selectedEventIds() == std::vector<int>{6, 7, 8, 9});
    for (const ChordEvent& e : sectionChords(store.doc(), 3)) {
        CHECK(e.lengthBeats == 8.0);
    }
}

TEST_CASE("insertVariation and retakeVariation: parse errors list the six kinds") {
    DocumentStore store = song();
    refused(store, insertVariation(1, "bridge"), "\"kind\" " + kKinds + " (got \"bridge\")");
    refused(store, json{{"cmd", "insertVariation"}, {"sectionId", 1}}, "\"kind\" is missing; it " + kKinds);
    refused(store, json{{"cmd", "insertVariation"}, {"sectionId", 1}, {"kind", 3}}, "\"kind\" " + kKinds);
    json noId = insertVariation(1, "ending");
    noId.erase("sectionId");
    Reply r = send(store, noId);
    CHECK_FALSE(r.ok);
    CHECK(r.error.find("sectionId") != std::string::npos);
    r = send(store, json{{"cmd", "insertVariation"}, {"sectionId", 1.5}, {"kind", "x"}});  // read in order
    CHECK_FALSE(r.ok);
    CHECK(r.error.find("sectionId") != std::string::npos);
    r = send(store, json{{"cmd", "retakeVariation"}});
    CHECK_FALSE(r.ok);
    CHECK(r.error.find("sectionId") != std::string::npos);
}

TEST_CASE("insertVariation: every refusal, in D16's order") {
    const std::string prefix = "\"insertVariation\" refused: ";
    DocumentStore store = song();
    testing::populate(store, 1, 1, {1, 3});
    refused(store, insertVariation(9, "turnaround"), prefix + "No section with id 9");
    refused(store, insertVariation(2, "turnaround"), prefix + "Turnaround: needs two chords");
    refused(store, insertVariation(2, "ending"), prefix + "Different ending: needs two chords");
    SUBCASE("New colour, no take fits") {
        DocumentStore power;
        Document doc;
        doc.events = {ChordEvent{1, chord(0, "5"), 4.0, 100}};
        doc.sections = {Section{1, "Riff", 0, 0}};
        power.replace(std::move(doc), 2);
        refused(power, insertVariation(1, "colour"), prefix + "New colour: no take fits");
    }
    SUBCASE("pace blocks") {
        DocumentStore paced;
        Document doc;
        doc.events = {ChordEvent{1, chord(0, "maj"), 0.25, 100}, ChordEvent{2, chord(7, "maj"), 48.0, 100}};
        doc.sections = {Section{1, "A", 0, 0}};
        paced.replace(std::move(doc), 3);
        refused(paced, insertVariation(1, "doubleTime"), prefix + "Double time: a chord would be shorter than a quarter beat");
        refused(paced, insertVariation(1, "halfTime"), prefix + "Half time: a chord would be longer than 64 beats");
    }
    SUBCASE("document full, event ids, section ids, note ids") {
        Document doc;
        for (int i = 0; i < 254; ++i) {
            doc.events.push_back(ChordEvent{i + 1, chord(i % 12, "maj"), 1.0, 100});
        }
        doc.sections = {Section{1, "A", 0, 0}, Section{2, "B", 1, 4}};
        Track bass{1, "Bass", TrackRole::Bass};
        bass.notes = {TrackNote{1, 36, 1, 0, 480, 100}};
        doc.tracks = {bass};
        DocumentStore full;
        full.replace(doc, INT_MAX - 2, INT_MAX, 2, INT_MAX - 1);
        testing::populate(full, 1, 1, {1, 2});
        refused(full, insertVariation(1, "halfTime"), prefix + "the document would hold more than 256 chords");
        doc.events.resize(10);
        DocumentStore ids;
        ids.replace(doc, INT_MAX - 2, INT_MAX, 2, INT_MAX - 1);
        testing::populate(ids, 1, 1, {1, 2});
        refused(ids, insertVariation(1, "halfTime"), prefix + "not enough event ids left");
        DocumentStore sections;
        sections.replace(doc, 100, INT_MAX, 2, INT_MAX - 1);
        testing::populate(sections, 1, 1, {1, 2});
        refused(sections, insertVariation(1, "halfTime"), prefix + "not enough section ids left");
        doc.tracks[0].notes.push_back(TrackNote{2, 37, 2, 0, 480, 100});
        DocumentStore notes;
        notes.replace(doc, 100, 10, 2, INT_MAX - 1);
        testing::populate(notes, 1, 1, {1, 2});
        refused(notes, insertVariation(1, "halfTime"), prefix + "No note ids are left");
    }
}

TEST_CASE("insertVariation: the domain end, command level") {
    SUBCASE("254 chords before the insert: refused with the domain words") {
        DocumentStore store = domainDoc(252);
        testing::populate(store, 1, 1, {1, 253});
        refused(store, insertVariation(2, "colour"),
                "\"insertVariation\" refused: That change would move a track note past the end of what ChordLab can hold");
    }
    SUBCASE("253 chords: it commits, and the note is inactive") {
        DocumentStore store = domainDoc(251);
        const Reply r = send(store, insertVariation(2, "colour"));
        REQUIRE_MESSAGE(r.ok, r.error);
        CHECK(chordsOf(store, 3) == std::vector<Chord>{chord(0, "add9"), chord(11, "m7b5")});
        const ChordTimeline timeline = chordTimeline(store.doc());
        int inactive = 0;
        for (const TrackNote& n : store.doc().tracks[0].notes) {
            CHECK(n.offsetTick == 61440);
            inactive += noteActive(timeline, n) ? 0 : 1;
        }
        CHECK(store.doc().tracks[0].notes.size() == 2);
        CHECK(inactive == 2);
    }
    SUBCASE("capacity wins over the domain") {
        DocumentStore store = domainDoc(252, 2);  // 256 chords
        refused(store, insertVariation(2, "colour"),
                "\"insertVariation\" refused: the document would hold more than 256 chords");
    }
    SUBCASE("a growing retake past 256 that would push a note past the end: capacity's words") {
        // 251 F, "Src" `Cmaj7 Dm7 Bm7b5` (its note on Bm7b5 inactive), then a 2-chord New colour variation of it.
        Document doc;
        int id = 1;
        for (int i = 0; i < 251; ++i) {
            doc.events.push_back(ChordEvent{id++, chord(5, "maj"), 64.0, 100});
        }
        doc.events.push_back(ChordEvent{id++, chord(0, "maj7"), 64.0, 100});
        doc.events.push_back(ChordEvent{id++, chord(2, "m7"), 64.0, 100});
        const int dim = id;
        doc.events.push_back(ChordEvent{id++, chord(11, "m7b5"), 64.0, 100});
        doc.events.push_back(ChordEvent{id++, chord(0, "add9"), 64.0, 100});
        doc.events.push_back(ChordEvent{id++, chord(11, "m7b5"), 64.0, 100});
        doc.sections = {Section{1, "Long", 0, 0}, Section{2, "Src", 1, 251},
                        Section{3, "Src 2", 2, 254, SectionVariation{VariationKind::Colour, 0, 2}}};
        Track bass{1, "Bass", TrackRole::Bass};
        bass.notes = {TrackNote{1, 47, dim, 61440, 30, 100}};
        doc.tracks = {bass};
        DocumentStore store;
        store.replace(std::move(doc), id);
        refused(store, retakeVariation(3), "\"retakeVariation\" refused: the document would hold more than 256 chords");
    }
}

TEST_CASE("retakeVariation: cycles through the takes and wraps") {
    DocumentStore store = song();
    REQUIRE(send(store, insertVariation(1, "ending")).ok);
    const std::vector<Chord> endings{chord(9, "min"), chord(1, "maj"), chord(2, "min"),
                                     chord(10, "maj"), chord(9, "maj"), chord(8, "maj")};
    for (int i = 1; i <= 7; ++i) {
        const Reply r = send(store, retakeVariation(3));
        REQUIRE_MESSAGE(r.ok, r.error);
        const int take = i % 6;
        CHECK(sectionById(store, 3).variation == SectionVariation{VariationKind::Ending, take, 1});
        CHECK(chordsOf(store, 3).back() == endings[static_cast<std::size_t>(take)]);
        CHECK(sectionById(store, 3).name == "Chorus 2");
    }
    SUBCASE("undo restores the take") {
        REQUIRE(store.undo());
        CHECK(sectionById(store, 3).variation == SectionVariation{VariationKind::Ending, 0, 1});
        CHECK(chordsOf(store, 3).back() == endings[0]);
    }
}

TEST_CASE("variations: the progression octave stays, and the same chords are written") {
    DocumentStore plain = song();
    DocumentStore shifted = song();
    REQUIRE(shifted.shiftProgressionOctave(-1));
    REQUIRE(shifted.shiftProgressionOctave(-1));
    for (const json& cmd : {insertVariation(1, "ending"), retakeVariation(3)}) {
        CAPTURE(cmd.dump());
        const Reply a = send(plain, cmd);
        const Reply b = send(shifted, cmd);
        REQUIRE_MESSAGE(a.ok, a.error);
        REQUIRE_MESSAGE(b.ok, b.error);
        REQUIRE(a.changed);
        REQUIRE(b.changed);
        CHECK(shifted.doc().progressionOctave == -2);
        CHECK(plain.doc().progressionOctave == 0);
        const auto& plainEvents = plain.doc().events;
        const auto& shiftedEvents = shifted.doc().events;
        REQUIRE_FALSE(plainEvents.empty());
        REQUIRE(plainEvents.size() == shiftedEvents.size());
        for (std::size_t i = 0; i < plainEvents.size(); ++i) {
            CAPTURE(i);
            const ChordEvent& expected = plainEvents[i];
            const ChordEvent& actual = shiftedEvents[i];
            CHECK(actual.chord == expected.chord);
            CHECK(actual.lengthBeats == expected.lengthBeats);
            CHECK(actual.inversion == expected.inversion);
            CHECK(actual.octave == expected.octave);
            CHECK(actual.manualVoicing == expected.manualVoicing);
            CHECK(actual.toneMoves == expected.toneMoves);
        }
    }
}

TEST_CASE("retakeVariation: every refusal, in D17's order") {
    const std::string prefix = "\"retakeVariation\" refused: ";
    DocumentStore store = song();
    testing::populate(store, 1, 1, {1, 2});
    refused(store, retakeVariation(9), prefix + "No section with id 9");
    refused(store, retakeVariation(1), prefix + "Section with id 1 is not a variation");
    REQUIRE(send(store, insertVariation(1, "halfTime")).ok);   // section 3
    REQUIRE(send(store, insertVariation(1, "doubleTime")).ok);  // section 4
    REQUIRE(send(store, insertVariation(1, "ending")).ok);      // section 5
    testing::populate(store, 1, 1, {1, 5});
    refused(store, retakeVariation(3), prefix + "Half time has one take");
    refused(store, retakeVariation(4), prefix + "Double time has one take");
    SUBCASE("the source cut to one chord: Different ending needs two chords") {
        for (int id : {2, 3, 4}) {
            REQUIRE(store.removeChord(id));
        }
        refused(store, retakeVariation(5), prefix + "Different ending: needs two chords");
    }
    SUBCASE("the source gone") {
        store.removeSection(1);
        refused(store, retakeVariation(5), prefix + "the section it came from is gone");
        refused(store, retakeVariation(3), prefix + "Half time has one take");  // pace before the source
    }
    SUBCASE("New colour: no take fits on the source now") {
        Document doc;
        doc.events = {ChordEvent{1, chord(0, "5"), 4.0, 100}, ChordEvent{2, chord(0, "add9"), 4.0, 100}};
        doc.sections = {Section{1, "Riff", 0, 0}, Section{2, "Riff 2", 1, 1, SectionVariation{VariationKind::Colour, 0, 1}}};
        DocumentStore power;
        power.replace(std::move(doc), 3);
        refused(power, retakeVariation(2), prefix + "New colour: no take fits");
    }
}

TEST_CASE("retakeVariation: reads the source as it is now and the target after the variation") {
    DocumentStore store = song();
    REQUIRE(send(store, insertVariation(1, "ending")).ok);  // section 3 between Chorus and Outro
    REQUIRE(store.replaceChord(3, chord(2, "min")));        // the source's F is a Dm now
    REQUIRE(store.replaceChord(5, chord(5, "maj")));        // Outro starts on F now
    REQUIRE(send(store, retakeVariation(3)).ok);
    std::vector<ChordEvent> source = sectionChords(store.doc(), 1);
    const auto takes = variationTakes(store.doc().projectKey, source, chord(5, "maj"), VariationKind::Ending);
    REQUIRE(takes.size() > 1);
    std::vector<Chord> want;
    for (const VariationStep& s : takes[1].steps) {
        want.push_back(s.chord);
    }
    CHECK(chordsOf(store, 3) == want);
    CHECK(sectionById(store, 3).variation->take == 1);
}

TEST_CASE("retakeVariation: a saved take above a shrunken count wraps; one take reapplies (Q3)") {
    SUBCASE("D Dorian Dm7 G7 Turnaround has four takes: take 5 goes to 2") {
        Document doc;
        doc.projectKey = Key{{'D', 0}, Mode::Dorian};
        doc.browsedKey = doc.projectKey;
        doc.events = {ChordEvent{1, chord(2, "m7"), 4.0, 100}, ChordEvent{2, chord(7, "7"), 4.0, 100},
                      ChordEvent{3, chord(2, "m7"), 4.0, 100}, ChordEvent{4, chord(0, "7"), 4.0, 100}};
        doc.sections = {Section{1, "A", 0, 0}, Section{2, "A 2", 1, 2, SectionVariation{VariationKind::Turnaround, 5, 1}}};
        DocumentStore store;
        store.replace(std::move(doc), 5);
        REQUIRE(send(store, retakeVariation(2)).ok);
        CHECK(sectionById(store, 2).variation->take == 2);
        CHECK(chordsOf(store, 2) == std::vector<Chord>{chord(2, "m7"), chord(3, "7")});  // Eb7
    }
    SUBCASE("C5 G5 has one New colour take: a retake puts back what hand edits changed") {
        Document doc;
        doc.events = {ChordEvent{1, chord(0, "5"), 4.0, 100}, ChordEvent{2, chord(7, "5"), 4.0, 100}};
        doc.sections = {Section{1, "Riff", 0, 0}};
        DocumentStore store;
        store.replace(std::move(doc), 3);
        REQUIRE(send(store, insertVariation(1, "colour")).ok);
        const ChordEvent placed = store.doc().events[3];
        CHECK(placed.inversion == 1);
        CHECK(placed.manualVoicing);
        store.setInversion(placed.id, 0);
        REQUIRE(store.doc().events[3].inversion == 0);
        REQUIRE(send(store, retakeVariation(2)).ok);
        CHECK(sectionById(store, 2).variation->take == 0);
        CHECK(store.doc().events[3].inversion == 1);
    }
}

TEST_CASE("variation commands: lineage is ignored; pasted chords carry no record; no record reaches a new section") {
    DocumentStore plain = song();
    DocumentStore marked = song();
    json stamped = insertVariation(1, "secondHalf");
    stamped["lineage"] = "6F1C2A9E-0B7D-4E52-9C1A-3D8E5F7A1B20";
    const Reply a = send(plain, insertVariation(1, "secondHalf"));
    const Reply b = send(marked, stamped);
    REQUIRE(a.ok);
    CHECK(b.ok);
    CHECK(marked.doc() == plain.doc());
    CHECK(marked.revision() == plain.revision());
    // a paste of the variation's chords makes no section and no record
    const std::size_t sections = plain.doc().sections.size();
    std::vector<ChordSpec> paste;
    for (const ChordEvent& e : sectionChords(plain.doc(), 3)) {
        paste.push_back(ChordSpec{e.chord, e.lengthBeats});
    }
    REQUIRE(plain.insertChords(static_cast<int>(plain.doc().events.size()), paste).size() == paste.size());
    CHECK(plain.doc().sections.size() == sections);
    // a section added now, or after a reload, is nobody's source
    for (DocumentStore* s : {&plain, &marked}) {
        DocumentStore again = reloaded(*s);
        for (DocumentStore* t : {s, &again}) {
            const int added = t->addSection(1, "New");
            REQUIRE(added > 0);
            for (const Section& section : t->doc().sections) {
                if (section.variation.has_value()) {
                    CHECK(section.variation->sourceSectionId != added);
                }
            }
        }
    }
}

// --- Snapshot (D18, D19) ---------------------------------------------------------------------------

namespace {

json snap(const DocumentStore& store) {
    const Document& d = store.doc();
    return json::parse(snapshotJson(d, buildPalette(d.browsedKey, d.projectKey)));
}

const json& snapSection(const json& snapshot, int id) {
    for (const json& s : snapshot.at("sections")) {
        if (s.at("id") == id) {
            return s;
        }
    }
    FAIL("no section " << id);
    return snapshot;
}

json variationsMember(std::initializer_list<const char*> reasons) {
    json out = json::array();
    int i = 0;
    for (const char* reason : reasons) {
        const auto kind = static_cast<VariationKind>(i++);
        out.push_back({{"kind", variationKindName(kind)},
                       {"label", variationKindLabel(kind)},
                       {"reason", reason == nullptr ? json(nullptr) : json(reason)}});
    }
    return out;
}

}  // namespace

TEST_CASE("variation snapshot: every section lists the six kinds with their reasons; a plain one has no variation") {
    const DocumentStore store = song();
    const json snapshot = snap(store);
    CHECK(snapSection(snapshot, 1).at("variations") == variationsMember({nullptr, nullptr, nullptr, nullptr, nullptr, nullptr}));
    CHECK(snapSection(snapshot, 1).at("variation") == json(nullptr));
    CHECK(snapSection(snapshot, 2).at("variations") ==
          variationsMember({"needs two chords", "needs two chords", "needs two chords", nullptr, nullptr, nullptr}));
    // the core members are as they were
    CHECK(snapSection(snapshot, 1).at("name") == "Chorus");
    CHECK(snapSection(snapshot, 1).size() == 7);
}

TEST_CASE("variation snapshot: D18's four cases") {
    DocumentStore store = song();
    REQUIRE(send(store, insertVariation(1, "ending")).ok);     // 3
    REQUIRE(send(store, insertVariation(1, "halfTime")).ok);   // 4
    const json ending = snap(store);
    CHECK(snapSection(ending, 3).at("variation") ==
          json::parse(R"({"kind":"ending","label":"Different ending","take":0,"takeCount":6,"next":2,"source":1,"reason":null})"));
    CHECK(snapSection(ending, 4).at("variation") ==
          json::parse(R"({"kind":"halfTime","label":"Half time","take":0,"takeCount":1,"next":null,"source":1,"reason":null})"));
    SUBCASE("otherwise: next wraps to 1 after the last take") {
        for (int i = 0; i < 5; ++i) {
            REQUIRE(send(store, retakeVariation(3)).ok);
        }
        const json v = snapSection(snap(store), 3).at("variation");
        CHECK(v.at("take") == 5);
        CHECK(v.at("next") == 1);
    }
    SUBCASE("blocked: the source cut to one chord") {
        for (int id : {2, 3, 4}) {
            REQUIRE(store.removeChord(id));
        }
        CHECK(snapSection(snap(store), 3).at("variation") ==
              json::parse(R"({"kind":"ending","label":"Different ending","take":0,"takeCount":0,"next":null,"source":1,"reason":"needs two chords"})"));
    }
    SUBCASE("source gone; pace still has its one take") {
        store.removeSection(1);
        const json gone = snap(store);
        CHECK(snapSection(gone, 3).at("variation") ==
              json::parse(R"({"kind":"ending","label":"Different ending","take":0,"takeCount":0,"next":null,"source":1,"reason":"the section it came from is gone"})"));
        CHECK(snapSection(gone, 4).at("variation") ==
              json::parse(R"({"kind":"halfTime","label":"Half time","take":0,"takeCount":1,"next":null,"source":1,"reason":null})"));
    }
    SUBCASE("one take: next is 1 (Q3)") {
        Document doc;
        doc.events = {ChordEvent{1, chord(0, "5"), 4.0, 100}, ChordEvent{2, chord(7, "5"), 4.0, 100}};
        doc.sections = {Section{1, "Riff", 0, 0}};
        DocumentStore riff;
        riff.replace(std::move(doc), 3);
        REQUIRE(send(riff, insertVariation(1, "colour")).ok);
        const json v = snapSection(snap(riff), 2).at("variation");
        CHECK(v.at("takeCount") == 1);
        CHECK(v.at("next") == 1);
    }
}

TEST_CASE("variation snapshot: a preset Replace on a variation shows none, and undo brings it back (Q4)") {
    DocumentStore store = song();
    REQUIRE(send(store, insertVariation(1, "ending")).ok);
    REQUIRE(send(store, json{{"cmd", "loadPresetAtSection"}, {"id", "axis"}, {"sectionId", 3}, {"place", "replace"}}).ok);
    CHECK(snapSection(snap(store), 3).at("variation") == json(nullptr));
    REQUIRE(store.undo());
    CHECK(snapSection(snap(store), 3).at("variation").at("takeCount") == 6);
}

TEST_CASE("variation snapshot: the per-snapshot cache answers as the uncached functions, forwards and backwards") {
    DocumentStore store = song();
    for (const char* kind : {"ending", "turnaround", "secondHalf", "colour", "halfTime", "doubleTime"}) {
        REQUIRE(send(store, insertVariation(1, kind)).ok);
    }
    REQUIRE(send(store, insertVariation(3, "colour")).ok);  // a variation of a variation
    const Document& doc = store.doc();
    const int count = static_cast<int>(doc.sections.size());
    std::vector<int> order;
    for (int i = 0; i < count; ++i) {
        order.push_back(i);
    }
    for (int i = count - 1; i >= 0; --i) {
        order.push_back(i);
    }
    VariationCache cache(doc.projectKey);
    for (const int i : order) {
        CAPTURE(i);
        VariationCache uncached(doc.projectKey, false);
        CHECK(sectionVariationSummary(doc, i, cache) == sectionVariationSummary(doc, i, uncached));
    }
    for (const ChordEvent& a : doc.events) {
        for (const ChordEvent& b : doc.events) {
            CHECK(cache.cost(a.chord, b.chord) == pcVoiceLeadingCost(pitchClasses(a.chord), pitchClasses(b.chord)));
        }
    }
}

namespace {

/// A long source (id 1, `sourceLength` chords cycling C Am F G Em Dm) and, after it, `copies` one-chord Colour
/// records of it (take 0). With `distinctTargets`, each record is followed by a one-chord plain section on its own
/// chord, so every record leads into a different target; else the records follow one another and all lead into the
/// chord after the last (the source's first, round the loop).
Document colourRecords(int sourceLength, int copies, bool distinctTargets) {
    static const std::pair<int, const char*> kCycle[] = {{0, "maj"}, {9, "min"}, {5, "maj"},
                                                         {7, "maj"}, {4, "min"}, {2, "min"}};
    Document doc;
    int id = 1;
    for (int i = 0; i < sourceLength; ++i) {
        const auto& [root, type] = kCycle[i % 6];
        doc.events.push_back(ChordEvent{id++, chord(root, type), 4.0, 100});
    }
    doc.sections.push_back(Section{1, "Source", 0, 0});
    int sectionId = 2;
    for (int j = 0; j < copies; ++j) {
        doc.sections.push_back(Section{sectionId, "Copy " + std::to_string(sectionId), 1,
                                       static_cast<int>(doc.events.size()),
                                       SectionVariation{VariationKind::Colour, 0, 1}});
        ++sectionId;
        doc.events.push_back(ChordEvent{id++, chord(0, "maj"), 4.0, 100});
        if (distinctTargets) {
            doc.sections.push_back(Section{sectionId++, "Plain", 2, static_cast<int>(doc.events.size())});
            doc.events.push_back(ChordEvent{id++, chord(j % 12, j < 12 ? "min" : "7"), 4.0, 100});
        }
    }
    REQUIRE(sectionsWellFormed(doc));
    return doc;
}

}  // namespace

TEST_CASE("variation snapshot: whole-document summaries equal the per-section ones (D18, D19)") {
    DocumentStore store = song();
    for (const char* kind : {"ending", "turnaround", "secondHalf", "colour", "halfTime", "doubleTime"}) {
        REQUIRE(send(store, insertVariation(1, kind)).ok);
    }
    REQUIRE(send(store, insertVariation(3, "colour")).ok);
    for (const Document& doc : {store.doc(), colourRecords(16, 8, true), colourRecords(16, 8, false)}) {
        VariationCache cache(doc.projectKey);
        const std::vector<SectionVariationSummary> all = sectionVariationSummaries(doc, cache);
        REQUIRE(all.size() == doc.sections.size());
        for (std::size_t i = 0; i < all.size(); ++i) {
            CAPTURE(i);
            VariationCache uncached(doc.projectKey, false);
            CHECK(all[i] == sectionVariationSummary(doc, static_cast<int>(i), uncached));
        }
    }
}

TEST_CASE("variation snapshot: availability builds no takes, and each distinct key builds them once (D19)") {
    SUBCASE("plain sections: availability alone") {
        Document doc = colourRecords(32, 0, false);
        doc.sections.clear();
        for (int s = 0; s < 32; s += 4) {
            doc.sections.push_back(Section{s / 4 + 1, "Part", 0, s});
        }
        VariationCache cache(doc.projectKey);
        const std::uint64_t before = variationTakeGenerations();
        (void)sectionVariationSummaries(doc, cache);
        CHECK(variationTakeGenerations() - before == 0);
    }
    SUBCASE("Colour records of one source, one target") {
        const Document doc = colourRecords(128, 64, false);
        VariationCache cache(doc.projectKey);
        const std::uint64_t before = variationTakeGenerations();
        const auto all = sectionVariationSummaries(doc, cache);
        CHECK(all[1].record->takeCount == all[64].record->takeCount);
        CHECK(variationTakeGenerations() - before == 1);
    }
    SUBCASE("Colour records of one source, every target different: Colour ignores the target") {
        const Document doc = colourRecords(128, 24, true);
        VariationCache cache(doc.projectKey);
        const std::uint64_t before = variationTakeGenerations();
        (void)sectionVariationSummaries(doc, cache);
        CHECK(variationTakeGenerations() - before == 1);
    }
    SUBCASE("New second half records: once per distinct target") {
        Document doc = colourRecords(16, 6, true);
        for (Section& s : doc.sections) {
            if (s.variation.has_value()) {
                s.variation->kind = VariationKind::SecondHalf;
            }
        }
        // The copies are one chord long, the source sixteen: the copies' chords do not matter to the summary.
        VariationCache cache(doc.projectKey);
        const std::uint64_t before = variationTakeGenerations();
        (void)sectionVariationSummaries(doc, cache);
        CHECK(variationTakeGenerations() - before == 6);
    }
}

namespace {

/// "Src" (section 1) `C Am F` and its Different ending "Src 2" (section 2, take 0) cut by hand to `C Am`, then
/// "Rest" (section 3) of F chords up to `total` chords; one beat each. A Bass note on each of Src's chords.
DocumentStore growingRetake(int total, int nextId = 0) {
    Document doc;
    int id = 1;
    for (const Chord& c : {chord(0, "maj"), chord(9, "min"), chord(5, "maj"), chord(0, "maj"), chord(9, "min")}) {
        doc.events.push_back(ChordEvent{id++, c, 1.0, 100});
    }
    while (static_cast<int>(doc.events.size()) < total) {
        doc.events.push_back(ChordEvent{id++, chord(5, "maj"), 1.0, 100});
    }
    doc.sections = {Section{1, "Src", 0, 0}, Section{2, "Src 2", 1, 3, SectionVariation{VariationKind::Ending, 0, 1}},
                    Section{3, "Rest", 2, 5}};
    Track bass{1, "Bass", TrackRole::Bass};
    for (int i = 0; i < 3; ++i) {
        bass.notes.push_back(TrackNote{i + 1, 36 + i, i + 1, 0, 240, 100});
    }
    doc.tracks = {bass};
    DocumentStore store;
    store.replace(std::move(doc), nextId > 0 ? nextId : id, 4, 2, 4);
    testing::populate(store, 1, 1, {1, 4});
    return store;
}

/// song() with "Chorus 2" (section 3), a Different ending of Chorus at take 0, whose notes were deleted by hand;
/// counters as given.
DocumentStore songWithEnding(int nextId, int nextNoteId) {
    DocumentStore made = song();
    REQUIRE(send(made, insertVariation(1, "ending")).ok);
    Document doc = made.doc();
    std::vector<TrackNote>& notes = doc.tracks[0].notes;
    notes.erase(std::remove_if(notes.begin(), notes.end(), [](const TrackNote& n) { return n.anchorEventId >= 6; }),
                notes.end());
    DocumentStore store;
    store.replace(std::move(doc), nextId, 4, 2, nextNoteId);
    testing::populate(store, 1, 1, {1, 6});
    return store;
}

}  // namespace

TEST_CASE("retakeVariation: a three-chord source over a two-chord variation, at 255 and 256 chords") {
    SUBCASE("255: the retake grows the document to 256 and commits") {
        DocumentStore store = growingRetake(255);
        const auto takes = variationTakes(store.doc().projectKey, sectionChords(store.doc(), 1), chord(5, "maj"),
                                          VariationKind::Ending);
        REQUIRE(takes.size() > 1);
        const Reply r = send(store, retakeVariation(2));
        REQUIRE_MESSAGE(r.ok, r.error);
        CHECK(store.doc().events.size() == 256);
        CHECK(sectionById(store, 2).variation == SectionVariation{VariationKind::Ending, 1, 1});
        std::vector<Chord> want;
        for (const VariationStep& s : takes[1].steps) {
            want.push_back(s.chord);
        }
        CHECK(chordsOf(store, 2) == want);
        CHECK(sectionById(store, 3).firstEventIndex == 6);
        const std::vector<ChordEvent> placed = sectionChords(store.doc(), 2);
        CHECK(store.selectedEventIds() == std::vector<int>{placed[2].id});
        int copied = 0;
        for (const TrackNote& n : store.doc().tracks[0].notes) {
            copied += (n.anchorEventId == placed[0].id || n.anchorEventId == placed[1].id) ? 1 : 0;
        }
        CHECK(copied == 2);
    }
    SUBCASE("256: refused with capacity's words, nothing changed") {
        DocumentStore store = growingRetake(256);
        refused(store, retakeVariation(2), "\"retakeVariation\" refused: the document would hold more than 256 chords");
    }
}

TEST_CASE("retakeVariation: id exhaustion and the store's own refusals, exact") {
    const std::string prefix = "\"retakeVariation\" refused: ";
    SUBCASE("event ids: three new chords, two ids left") {
        DocumentStore store = growingRetake(10, INT_MAX - 1);
        refused(store, retakeVariation(2), prefix + "not enough event ids left");
    }
    SUBCASE("note ids: three notes to copy, one id left") {
        DocumentStore store = songWithEnding(100, INT_MAX);
        refused(store, retakeVariation(3), prefix + "No note ids are left");
    }
    SUBCASE("1024 notes per track") {
        DocumentStore store = songWithEnding(100, 10);
        // Fill the track to 1024 with short notes on Outro (id 5), past its end (inactive), every 120 ticks.
        Document doc = store.doc();
        std::vector<TrackNote>& notes = doc.tracks[0].notes;
        int id = 10;
        for (int i = 0; notes.size() < 1024; ++i) {
            notes.push_back(TrackNote{id++, 60, 5, 1920 + i * 120, 30, 100});
        }
        store.replace(std::move(doc), 100, 4, 2, id);
        REQUIRE(store.doc().tracks[0].notes.size() == 1024);
        testing::populate(store, 1, 1, {1, 6});
        refused(store, retakeVariation(3), prefix + "At most 1024 notes per track");
    }
    SUBCASE("more than 8 notes sounding at once") {
        DocumentStore store = songWithEnding(100, 10);
        // Eight notes on Chorus's C (one there already), and the G's note held over Chorus 2's start.
        std::vector<NoteSpec> chordC;
        for (int i = 0; i < 7; ++i) {
            chordC.push_back(NoteSpec{60 + i, 0, 480});
        }
        REQUIRE(store.insertNotes(1, chordC).size() == 7);
        REQUIRE(store.updateNotes(1, {NoteEdit{4, std::nullopt, std::nullopt, 4200, std::nullopt}}));  // to 15720
        testing::populate(store, 1, 1, {1, 6});
        refused(store, retakeVariation(3), prefix + "That change would leave more than 8 track notes sounding at once");
    }
}

TEST_CASE("insertVariation, retakeVariation and the snapshot never read the browsed key") {
    DocumentStore plain = song();
    DocumentStore browsing = song();
    browsing.setBrowsedKey(Key{{'E', -1}, Mode::Phrygian});
    REQUIRE_FALSE(browsing.doc().browsedKey == plain.doc().browsedKey);
    for (const char* kind : {"ending", "turnaround", "secondHalf", "colour", "halfTime", "doubleTime"}) {
        CAPTURE(kind);
        REQUIRE(send(plain, insertVariation(1, kind)).ok);
        REQUIRE(send(browsing, insertVariation(1, kind)).ok);
    }
    for (int i = 0; i < 3; ++i) {
        for (const int id : {3, 4, 5, 6}) {  // the four with more than one take, or their refusals
            const Reply a = send(plain, retakeVariation(id));
            const Reply b = send(browsing, retakeVariation(id));
            CHECK(a.ok == b.ok);
            CHECK(a.error == b.error);
        }
    }
    CHECK(plain.doc().events == browsing.doc().events);
    CHECK(plain.doc().sections == browsing.doc().sections);
    CHECK(plain.doc().tracks == browsing.doc().tracks);
    CHECK(plain.selectedEventIds() == browsing.selectedEventIds());
    const json a = snap(plain);
    const json b = snap(browsing);
    REQUIRE(a.at("sections").size() == b.at("sections").size());
    for (std::size_t i = 0; i < a.at("sections").size(); ++i) {
        CHECK(a.at("sections")[i].at("variations") == b.at("sections")[i].at("variations"));
        CHECK(a.at("sections")[i].at("variation") == b.at("sections")[i].at("variation"));
    }
    VariationCache cache(plain.doc().projectKey);
    VariationCache other(plain.doc().projectKey);
    const auto mine = sectionVariationSummaries(plain.doc(), cache);
    const auto theirs = sectionVariationSummaries(browsing.doc(), other);
    CHECK(mine == theirs);
}

TEST_CASE("insertVariation: an active note at the very end is clamped into the domain and stays active") {
    // 252 F at 64 beats, then "Last" `Cmaj7 Bm7b5` with a Bass note on Bm7b5 at offset 61439, active (the chord spans
    // 61440 ticks). New colour keeps Bm7b5, so its copy lands as chord 256, starting 255 * 61440: the copied note's
    // start would be kMaxNoteTick - 1; the store clamps it to kMaxNoteTick - 30 (offset 61410), length 30.
    Document doc;
    int id = 1;
    for (int i = 0; i < 252; ++i) {
        doc.events.push_back(ChordEvent{id++, chord(5, "maj"), 64.0, 100});
    }
    doc.events.push_back(ChordEvent{id++, chord(0, "maj7"), 64.0, 100});
    const int dim = id;
    doc.events.push_back(ChordEvent{id++, chord(11, "m7b5"), 64.0, 100});
    doc.sections = {Section{1, "Long", 0, 0}, Section{2, "Last", 1, 252}};
    Track bass{1, "Bass", TrackRole::Bass};
    bass.notes = {TrackNote{1, 47, dim, 61439, 1, 100}};
    REQUIRE(kMinTrackNoteTicks == 30);
    bass.notes[0].lengthTicks = 30;
    doc.tracks = {bass};
    DocumentStore store;
    store.replace(std::move(doc), id);
    const Reply r = send(store, insertVariation(2, "colour"));
    REQUIRE_MESSAGE(r.ok, r.error);
    REQUIRE(store.doc().events.size() == 256);
    const int copy = store.doc().events.back().id;
    CHECK(store.doc().events.back().chord == chord(11, "m7b5"));
    const ChordTimeline timeline = chordTimeline(store.doc());
    int found = 0;
    for (const TrackNote& n : store.doc().tracks[0].notes) {
        if (n.anchorEventId != copy) {
            continue;
        }
        ++found;
        CHECK(n.offsetTick == 61410);
        CHECK(n.lengthTicks == 30);
        CHECK(noteActive(timeline, n));
        CHECK(noteStart(timeline, n) == kMaxNoteTick - kMinTrackNoteTicks);
    }
    CHECK(found == 1);
}

TEST_CASE("variations: two stores on two threads share the cost memo and get what one thread gets") {
    // The memo of pcVoiceLeadingCost is process-wide (relaxed atomics, D19). Two threads each run every insert and a
    // retake on their own store and take snapshots, and each sweeps the costs of 240 chords in an opposite order, so
    // both write entries the other reads. Under TSan this is the race check; everywhere it checks the answers.
    const auto session = [] {
        DocumentStore store = song();
        std::vector<std::string> out;
        for (const char* kind : {"ending", "turnaround", "secondHalf", "colour", "halfTime", "doubleTime"}) {
            REQUIRE(send(store, insertVariation(1, kind)).ok);
            out.push_back(snap(store).at("sections").dump());
        }
        REQUIRE(send(store, retakeVariation(3)).ok);
        out.push_back(snap(store).at("sections").dump());
        return out;
    };
    std::vector<Chord> chords;
    for (int root = 0; root < 12; ++root) {
        for (std::size_t t = 0; t < 20; ++t) {
            chords.push_back(Chord{root, &allChordTypes()[t]});
        }
    }
    const auto sweep = [&](bool backwards) {
        VariationCache cache(Key{{'C', 0}, Mode::Ionian});
        std::vector<int> costs(chords.size() * chords.size());
        for (std::size_t k = 0; k < costs.size(); ++k) {
            const std::size_t i = backwards ? costs.size() - 1 - k : k;
            costs[i] = cache.cost(chords[i / chords.size()], chords[i % chords.size()]);
        }
        return costs;
    };
    const std::vector<std::string> expected = session();
    std::vector<std::string> first, second;
    std::vector<int> forwards, backwards;
    std::thread a([&] {
        first = session();
        forwards = sweep(false);
    });
    std::thread b([&] {
        backwards = sweep(true);
        second = session();
    });
    a.join();
    b.join();
    CHECK(first == expected);
    CHECK(second == expected);
    REQUIRE(forwards.size() == backwards.size());
    CHECK(forwards == backwards);
    for (std::size_t i = 0; i < forwards.size(); i += 37) {  // a sample against the function itself
        const Chord& x = chords[i / chords.size()];
        const Chord& y = chords[i % chords.size()];
        CHECK(forwards[i] == pcVoiceLeadingCost(pitchClasses(x), pitchClasses(y)));
    }
}

TEST_CASE("variation snapshot: a preset-matching source over many targets counts as the uncached functions (D19)") {
    // A 16-chord source repeating Dm G C Am (four fitting presets open like it), then New second half and Different
    // ending records of it, each followed by a one-chord section on a different chord: the cache builds the borrowed
    // takes once per (source, kind) and adds each target's rule takes after them.
    Document doc;
    const Chord cycle[] = {chord(2, "min"), chord(7, "maj"), chord(0, "maj"), chord(9, "min")};
    int id = 1;
    for (int i = 0; i < 16; ++i) {
        doc.events.push_back(ChordEvent{id++, cycle[i % 4], 4.0, 100});
    }
    doc.sections.push_back(Section{1, "Source", 0, 0});
    int sectionId = 2;
    for (int j = 0; j < 24; ++j) {
        const VariationKind kind = j % 2 == 0 ? VariationKind::SecondHalf : VariationKind::Ending;
        doc.sections.push_back(Section{sectionId++, "Copy", 1, static_cast<int>(doc.events.size()),
                                       SectionVariation{kind, 0, 1}});
        doc.events.push_back(ChordEvent{id++, chord(0, "maj"), 4.0, 100});
        doc.sections.push_back(Section{sectionId++, "Plain", 2, static_cast<int>(doc.events.size())});
        doc.events.push_back(ChordEvent{id++, chord(j % 12, j < 12 ? "maj7" : "7"), 4.0, 100});
    }
    REQUIRE(sectionsWellFormed(doc));
    const auto presetTakes = variationTakes(doc.projectKey, sectionChords(doc, 1), chord(5, "maj"),
                                            VariationKind::SecondHalf);
    REQUIRE_FALSE(presetTakes.empty());
    CHECK(presetTakes.front().origin != "rule");  // the source does borrow from presets
    VariationCache cache(doc.projectKey);
    const auto all = sectionVariationSummaries(doc, cache);
    for (std::size_t i = 0; i < all.size(); ++i) {
        CAPTURE(i);
        VariationCache uncached(doc.projectKey, false);
        CHECK(all[i] == sectionVariationSummary(doc, static_cast<int>(i), uncached));
    }
    // and the takes themselves, through the memoised path, match the uncached ones target by target
    const std::vector<ChordEvent> source = sectionChords(doc, 1);
    for (std::size_t s = 1; s < doc.sections.size(); s += 2) {
        CAPTURE(s);
        const Chord target = variationTarget(doc, doc.sections[s].id);
        const VariationKind kind = doc.sections[s].variation->kind;
        const auto memoised = cache.takes(source, target, kind, 1);
        const auto uncached = variationTakes(doc.projectKey, source, target, kind);
        REQUIRE(memoised.size() == uncached.size());
        for (std::size_t t = 0; t < memoised.size(); ++t) {
            CHECK(memoised[t].origin == uncached[t].origin);
            CHECK(variationStoredSteps(source, memoised[t]) == variationStoredSteps(source, uncached[t]));
        }
    }
}

TEST_CASE("retakeVariation: a same-size retake ending at the domain end refuses with the domain words") {
    // 252 F at 64 beats, "Last" `Cmaj7 Bm7b5` with an inactive Bass note on Bm7b5 (offset 61440), then its New colour
    // "Last 2" (take 0, `Cadd9 Bm7b5`, its note deleted by hand) as chords 255-256, ending at kMaxNoteTick. The next
    // take keeps Bm7b5, so its copied note would stay inactive past the domain's end: capacity is no issue (same
    // size), so the domain refusal is what answers.
    Document doc;
    int id = 1;
    for (int i = 0; i < 252; ++i) {
        doc.events.push_back(ChordEvent{id++, chord(5, "maj"), 64.0, 100});
    }
    doc.events.push_back(ChordEvent{id++, chord(0, "maj7"), 64.0, 100});
    const int dim = id;
    doc.events.push_back(ChordEvent{id++, chord(11, "m7b5"), 64.0, 100});
    doc.events.push_back(ChordEvent{id++, chord(0, "add9"), 64.0, 100});
    doc.events.push_back(ChordEvent{id++, chord(11, "m7b5"), 64.0, 100});
    doc.sections = {Section{1, "Long", 0, 0}, Section{2, "Last", 1, 252},
                    Section{3, "Last 2", 2, 254, SectionVariation{VariationKind::Colour, 0, 2}}};
    Track bass{1, "Bass", TrackRole::Bass};
    bass.notes = {TrackNote{1, 47, dim, 61440, 30, 100}};
    doc.tracks = {bass};
    DocumentStore store;
    store.replace(std::move(doc), id);
    REQUIRE(chordBoundaryTicks(store.doc()).back() == kMaxNoteTick);
    const auto takes = variationTakes(store.doc().projectKey, sectionChords(store.doc(), 2), chord(5, "maj"),
                                      VariationKind::Colour);
    REQUIRE(takes.size() > 1);
    REQUIRE(takes[0].steps[0].chord == chord(0, "add9"));
    REQUIRE(takes[1].steps[1].chord == chord(11, "m7b5"));  // kept, so its note is copied
    testing::populate(store, 1, 1, {1, 256});
    refused(store, retakeVariation(3),
            "\"retakeVariation\" refused: That change would move a track note past the end of what ChordLab can hold");
}

TEST_CASE("insertVariation: the rolling onset limit through the command, exact and atomic") {
    // As the store test: 8 Bass notes on C's first beat, `second` more on its second beat; Double time packs both
    // groups into one beat of the copy: 15 onsets commit, 16 refuse.
    const auto make = [](int second) {
        Document doc;
        doc.events = {ChordEvent{1, chord(0, "maj"), 4.0, 100}, ChordEvent{2, chord(5, "maj"), 4.0, 100}};
        doc.sections = {Section{1, "A", 0, 0}, Section{2, "B", 1, 1}};
        Track bass{1, "Bass", TrackRole::Bass};
        int id = 1;
        for (int i = 0; i < 8; ++i) {
            bass.notes.push_back(TrackNote{id++, 40 + i, 1, i * 120, 30, 100});
        }
        for (int i = 0; i < second; ++i) {
            bass.notes.push_back(TrackNote{id++, 50 + i, 1, 960 + i * 120, 30, 100});
        }
        doc.tracks = {bass};
        DocumentStore store;
        store.replace(std::move(doc), 3);
        testing::populate(store, 1, 1, {1, 2});
        return store;
    };
    DocumentStore fits = make(7);
    const Reply r = send(fits, insertVariation(1, "doubleTime"));
    CHECK_MESSAGE(r.ok, r.error);
    DocumentStore over = make(8);
    refused(over, insertVariation(1, "doubleTime"),
            "\"insertVariation\" refused: That change would leave more than 15 track notes starting within one beat");
}

// --- Moved notes (move a note design M15a) ----------------------------------------------------------

namespace {

/// The moves of each chord of section `id`.
std::vector<ToneMoves> movesOf(const DocumentStore& store, int id) {
    std::vector<ToneMoves> out;
    for (const ChordEvent& e : sectionChords(store.doc(), id)) {
        out.push_back(e.toneMoves);
    }
    return out;
}

/// The sounding notes of each chord of section `id`.
std::vector<std::vector<int>> notesOf(const DocumentStore& store, int id) {
    const auto first = static_cast<std::size_t>(sectionById(store, id).firstEventIndex);
    const std::vector<std::vector<int>> all = voicings(store.doc());
    const std::size_t count = sectionChords(store.doc(), id).size();
    REQUIRE(first + count <= all.size());
    const auto begin = all.begin() + static_cast<std::ptrdiff_t>(first);
    return std::vector<std::vector<int>>(begin, begin + static_cast<std::ptrdiff_t>(count));
}

/// Sends `cmd`, which must be one undo step: undo gives the document back as it was, redo the new one again.
void sendUndoRedo(DocumentStore& store, const json& cmd) {
    CAPTURE(cmd.dump());
    const Document before = store.doc();
    const Reply r = send(store, cmd);
    REQUIRE_MESSAGE(r.ok, r.error);
    const Document after = store.doc();
    CHECK(after != before);
    REQUIRE(store.undo());
    CHECK(store.doc() == before);
    REQUIRE(store.redo());
    CHECK(store.doc() == after);
}

const ToneMoves kNoMoves{};

}  // namespace

TEST_CASE("insertVariation: Half time keeps a chord's moved notes") {
    DocumentStore store = song();
    store.setInversion(1, 2);
    store.setOctave(1, -1);
    store.moveChordNote(1, 1, 1);   // 55 60 64, its E an octave up
    store.moveChordNote(3, 0, -1);  // 65 69 72, its F an octave down
    REQUIRE(notesOf(store, 1)[0] == std::vector<int>{55, 60, 76});
    REQUIRE(notesOf(store, 1)[2] == std::vector<int>{53, 69, 72});
    sendUndoRedo(store, insertVariation(1, "halfTime"));
    const std::vector<ChordEvent> source = sectionChords(store.doc(), 1);
    const std::vector<ChordEvent> half = sectionChords(store.doc(), 3);
    REQUIRE(half.size() == source.size());
    for (std::size_t i = 0; i < half.size(); ++i) {
        CAPTURE(i);
        CHECK(half[i].chord == source[i].chord);
        CHECK(half[i].lengthBeats == 2 * source[i].lengthBeats);
        CHECK(half[i].inversion == source[i].inversion);
        CHECK(half[i].octave == source[i].octave);
        CHECK(half[i].manualVoicing == source[i].manualVoicing);
        CHECK(half[i].toneMoves == source[i].toneMoves);
    }
    CHECK(half[0].inversion == 2);
    CHECK(half[0].octave == -1);
    CHECK(half[0].manualVoicing);
    CHECK(movesOf(store, 3) == std::vector<ToneMoves>{{0, 1}, kNoMoves, {-1}, kNoMoves});
    CHECK(notesOf(store, 3) == notesOf(store, 1));
}

TEST_CASE("insertVariation: a chord the variation changes starts with no moved notes") {
    DocumentStore store = song();
    store.moveChordNote(1, 1, 1);
    store.moveChordNote(4, 0, 1);  // G, which Different ending replaces
    sendUndoRedo(store, insertVariation(1, "ending"));
    REQUIRE(chordsOf(store, 3).back() == chord(9, "min"));
    CHECK(movesOf(store, 3) == std::vector<ToneMoves>{{0, 1}, kNoMoves, kNoMoves, kNoMoves});
    CHECK_FALSE(sectionChords(store.doc(), 3).back().manualVoicing);
    CHECK(movesOf(store, 1) == std::vector<ToneMoves>{{0, 1}, kNoMoves, kNoMoves, {1}});  // the source keeps its own
    CHECK(notesOf(store, 3)[0] == notesOf(store, 1)[0]);
}

TEST_CASE("insertVariation: a chord New colour leaves as it is keeps its moved notes") {
    DocumentStore store = song();
    REQUIRE(store.replaceChord(4, chord(7, "7")));  // the sevenths recipe leaves G7
    store.moveChordNote(1, 1, 1);
    store.moveChordNote(4, 3, -1);
    sendUndoRedo(store, insertVariation(1, "colour"));
    REQUIRE(chordsOf(store, 3) ==
            std::vector<Chord>{chord(0, "maj7"), chord(9, "m7"), chord(5, "maj7"), chord(7, "7")});
    CHECK(movesOf(store, 3) == std::vector<ToneMoves>{kNoMoves, kNoMoves, kNoMoves, {0, 0, 0, -1}});
    CHECK(sectionChords(store.doc(), 3)[3].manualVoicing);
    CHECK(notesOf(store, 3)[3] == notesOf(store, 1)[3]);
}

TEST_CASE("retakeVariation: New colour's smooth bass starts every chord without moved notes") {
    DocumentStore store = song();
    store.moveChordNote(1, 1, 1);
    store.moveChordNote(3, 2, -1);
    const std::vector<ToneMoves> sourceMoves{{0, 1}, kNoMoves, {0, 0, -1}, kNoMoves};
    REQUIRE(movesOf(store, 1) == sourceMoves);
    const auto takes = variationTakes(store.doc().projectKey, sectionChords(store.doc(), 1),
                                      variationTarget(store.doc(), 1), VariationKind::Colour);
    REQUIRE(takes.size() == 5);
    REQUIRE(takes[4].origin == "smoothBass");
    REQUIRE(send(store, insertVariation(1, "colour")).ok);
    for (int take = 1; take <= 4; ++take) {
        sendUndoRedo(store, retakeVariation(3));
        REQUIRE(sectionById(store, 3).variation == SectionVariation{VariationKind::Colour, take, 1});
    }
    REQUIRE(chordsOf(store, 3) == chordsOf(store, 1));
    CHECK(movesOf(store, 3) == std::vector<ToneMoves>(4));
    // Each bass is the one smooth bass chose from the inversions: C, C (Am), C (F), B (G).
    const std::vector<std::vector<int>> notes = notesOf(store, 3);
    const std::vector<ChordEvent> smooth = sectionChords(store.doc(), 3);
    const int basses[] = {0, 0, 0, 11};
    for (std::size_t i = 0; i < smooth.size(); ++i) {
        CAPTURE(i);
        CHECK(smooth[i].manualVoicing);
        CHECK(notes[i] == voicing(smooth[i].chord, smooth[i].inversion, smooth[i].octave));
        CHECK(notes[i].front() % 12 == basses[i]);
    }
    CHECK(movesOf(store, 1) == sourceMoves);
}
