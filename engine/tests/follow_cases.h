#pragma once

#include "chordlab/document.h"
#include "chordlab/json_api.h"  // keyName
#include "chordlab/preset_follow.h"
#include "chordlab/symbol.h"

#include <array>
#include <cassert>
#include <iomanip>
#include <initializer_list>
#include <limits>
#include <locale>
#include <sstream>
#include <stdexcept>
#include <string_view>

namespace chordlab::follow_cases {

struct FollowCase {
    std::string id;
    DocumentStore store;
    FollowAt at;
    std::optional<FollowInput> synthetic;

    std::optional<FollowInput> input() const {
        return synthetic ? synthetic : followInput(store, at);
    }

    std::vector<FollowRow> rows() const {
        return synthetic ? followingPresets(*synthetic, allPresets()) : followingPresets(store, at);
    }
};

inline std::string_view placeName(FollowPlace place) {
    switch (place) {
        case FollowPlace::End: return "end";
        case FollowPlace::Before: return "before";
        case FollowPlace::After: return "after";
        case FollowPlace::Replace: return "replace";
    }
    throw std::logic_error("Unknown follow place");
}

inline std::string_view kindName(FollowKind kind) {
    switch (kind) {
        case FollowKind::Close: return "close";
        case FollowKind::Start: return "start";
        case FollowKind::SharedNote: return "sharedNote";
        case FollowKind::SameRoots: return "sameRoots";
        case FollowKind::SecondClose: return "secondClose";
    }
    throw std::logic_error("Unknown follow kind");
}

inline std::string_view reasonName(FollowReason reason) {
    switch (reason) {
        case FollowReason::Reorder: return "reorder";
        case FollowReason::SameSet: return "sameSet";
        case FollowReason::Keeps: return "keeps";
        case FollowReason::StartsOn: return "startsOn";
        case FollowReason::EndsOn: return "endsOn";
        case FollowReason::SharedNote: return "sharedNote";
        case FollowReason::SameRoots: return "sameRoots";
    }
    throw std::logic_error("Unknown follow reason");
}

inline FollowSteps catalogueSteps(std::string_view id, const Key& key, Meter meter = {}) {
    const auto* preset = findPreset(id);
    if (!preset) throw std::logic_error("Missing follow manifest preset " + std::string(id));
    return resolvePreset(*preset, key, meter);
}

inline FollowSteps handSteps(std::initializer_list<std::pair<PitchClass, const char*>> chords) {
    FollowSteps steps;
    for (const auto& [root, type] : chords) steps.emplace_back(Chord{root, &chordType(type)}, 4);
    return steps;
}

inline FollowSteps repeat(const FollowSteps& steps, int times) {
    FollowSteps repeated;
    for (int i = 0; i < times; ++i) repeated.insert(repeated.end(), steps.begin(), steps.end());
    return repeated;
}

inline FollowCase sectionCase(std::string id, const std::vector<FollowSteps>& sections, FollowAt at,
                              Key key, Meter meter = {}, bool loop = true, bool bench = false) {
    Document doc;
    doc.projectKey = doc.browsedKey = key;
    doc.meter = meter;
    doc.progressionLoop = loop;
    for (const auto& section : sections) {
        const auto index = static_cast<int>(doc.sections.size());
        doc.sections.push_back({index + 1, "Section " + std::to_string(index + 1),
                                index % kNumSectionColours, static_cast<int>(doc.events.size())});
        for (const auto& [chord, beats] : section) {
            const auto eventId = static_cast<int>(doc.events.size()) + 1;
            doc.events.push_back({eventId, chord, beats, 100});
        }
    }
    if (bench) {
        int noteId = 1;
        const std::array pitches{24, 29, 96, 101};
        for (int i = 0; i < kMaxTracks; ++i) {
            Track track{i + 1, "Track " + std::to_string(i + 1), i < 2 ? TrackRole::Bass : TrackRole::Lead,
                        false, false, {}};
            for (const auto& event : doc.events) {
                track.notes.push_back({noteId++, pitches[i], event.id, 0, kFeelTicksPerBeat, 90});
            }
            doc.tracks.push_back(std::move(track));
        }
    }
    const auto nextId = static_cast<int>(doc.events.size()) + 1;
    DocumentStore store;
    store.replace(std::move(doc), nextId);
    return {std::move(id), std::move(store), at, std::nullopt};
}

inline std::vector<FollowCase> followCases() {
    const Key c{{'C', 0}, Mode::Ionian}, a{{'A', 0}, Mode::Aeolian};
    const FollowAt end{FollowPlace::End, 0};
    std::vector<FollowCase> cases;
    cases.reserve(126);
    for (const auto& preset : allPresets()) {
        for (const auto& key : {c, a}) {
            if (!presetFits(preset, key)) continue;
            std::string id = "base-" + std::string(preset.id);
            if (preset.tonality == Tonality::Any) id += key == c ? "-major" : "-minor";
            cases.push_back(sectionCase(std::move(id), {resolvePreset(preset, key, Meter{})},
                                        {FollowPlace::After, 1}, key));
        }
    }
    assert(cases.size() == 83);
    const auto axis = catalogueSteps("axis", c);
    const auto dooWop = catalogueSteps("doo-wop", c);
    const auto pachelbel = catalogueSteps("pachelbel", c);
    const std::vector<FollowSteps> placements{axis, dooWop, pachelbel};
    const std::array positions{"first", "middle", "last"};
    for (bool loop : {true, false}) {
        const auto suffix = loop ? "-loop" : "-noloop";
        for (auto place : {FollowPlace::Before, FollowPlace::After, FollowPlace::Replace}) {
            for (std::size_t i = 0; i < positions.size(); ++i) {
                const auto id = "place-" + std::string(placeName(place)) + '-' + positions[i] + suffix;
                cases.push_back(sectionCase(id, placements, {place, static_cast<int>(i) + 1}, c, {}, loop));
            }
        }
        cases.push_back(sectionCase("place-end-song" + std::string(suffix), placements, end, c, {}, loop));
    }
    cases.push_back(sectionCase("custom-a", {handSteps({{5, "maj"}, {9, "min"}, {7, "maj"}, {0, "maj"}})}, end, c));
    cases.push_back(sectionCase("custom-b", {handSteps({{9, "min"}, {4, "min"}, {5, "maj"}, {7, "maj"}})}, end, a));
    cases.push_back(sectionCase("custom-c", {handSteps({{2, "m7"}, {7, "7"}, {0, "maj7"}, {9, "m7"}})}, end, c));

    const Key fSharp{{'F', 1}, Mode::Ionian}, e{{'E', 0}, Mode::Aeolian};
    cases.push_back(sectionCase("proto-axis-fsharp", {catalogueSteps("axis", fSharp)}, end, fSharp));
    cases.push_back(sectionCase("proto-deep-elevens-e", {catalogueSteps("deep-elevens", e)}, end, e));
    cases.push_back(sectionCase("proto-hypnotic", {catalogueSteps("hypnotic-line", a)}, end, a));
    cases.push_back(sectionCase("proto-neo-soul", {catalogueSteps("neo-soul", c)}, end, c));
    cases.push_back(sectionCase("proto-axis-loop-off", {axis}, end, c, {}, false));
    cases.push_back(sectionCase("proto-axis-3-4", {catalogueSteps("axis", c, {3, 4})}, end, c, {3, 4}));
    auto opening = sectionCase("proto-open-before-am-synthetic", {axis}, {FollowPlace::Before, 0}, c);
    opening.synthetic = FollowInput{axis, {}, Chord{9, &chordType("min")}, c, {}, {}};
    cases.push_back(std::move(opening));

    cases.push_back(sectionCase("edge-one-c", {handSteps({{0, "maj"}})}, end, c));
    cases.push_back(sectionCase("edge-one-am", {handSteps({{9, "min"}})}, end, a));
    cases.push_back(sectionCase("edge-repeat", {repeat(handSteps({{0, "maj"}}), 4)}, end, c));
    cases.push_back(sectionCase("edge-outside", {handSteps({{1, "maj"}, {6, "maj"}, {11, "maj"}})}, end, c));
    cases.push_back(sectionCase("edge-long", {repeat(pachelbel, 4)}, end, c));

    cases.push_back(sectionCase("d5-sensitive-dance-major", {catalogueSteps("sensitive", c)}, end, c));
    auto extraC = dooWop;
    extraC.insert(extraC.begin(), dooWop.front());
    cases.push_back(sectionCase("d5-c-c-am-f-g", {extraC}, end, c));
    auto extraC7 = catalogueSteps("blues-12", c);
    const auto firstBluesStep = extraC7.front();
    extraC7.insert(extraC7.begin(), firstBluesStep);
    cases.push_back(sectionCase("d5-blues-extra-c7", {extraC7}, end, c));
    cases.push_back(sectionCase("d5-c-f-g", {handSteps({{0, "maj"}, {5, "maj"}, {7, "maj"}})}, end, c));

    const auto axisTwice = repeat(axis, 2);
    const std::vector<FollowSteps> nearFull(30, axisTwice);
    cases.push_back(sectionCase("bench-end", nearFull, end, c, {}, true, true));
    cases.push_back(sectionCase("bench-after", nearFull, {FollowPlace::After, 16}, c, {}, true, true));
    std::vector<FollowSteps> full(33, axisTwice);
    full[15] = full[16] = axis;
    cases.push_back(sectionCase("bench-replace", full, {FollowPlace::Replace, 16}, c, {}, true, true));
    assert(cases.back().store.doc().events.size() == kMaxChords);
    auto extended = nearFull;
    extended[15] = repeat(handSteps({{2, "m11"}, {7, "13"}, {0, "maj9"}, {9, "m11"}}), 2);
    cases.push_back(sectionCase("bench-extended", extended, {FollowPlace::After, 16}, c, {}, true, true));
    assert(cases.size() == 126);
    return cases;
}

inline std::string formatFollowCase(const FollowCase& item, const std::vector<FollowRow>& rows) {
    const auto& doc = item.store.doc();
    const auto input = item.input();
    const auto place = placeName(item.at.place);
    std::ostringstream out;
    out.imbue(std::locale::classic());
    out << std::setprecision(std::numeric_limits<double>::max_digits10);
    auto writeChord = [&](const Chord& chord) {
        out << chordSymbol(chord, doc.projectKey) << '{' << chord.root << ':' << chord.type->id << '}';
    };
    auto writeStep = [&](const Chord& chord, double beats) {
        out << ' ';
        writeChord(chord);
        out << '@' << beats;
    };
    auto writeNeighbour = [&](const std::optional<Chord>& chord) {
        if (chord) writeChord(*chord);
        else out << '-';
    };

    out << "# " << item.id << " | " << place;
    if (item.synthetic) out << " (synthetic)";
    else if (item.at.place != FollowPlace::End) out << " #" << item.at.sectionId;
    out << " | " << keyName(doc.projectKey) << " | " << doc.meter.num << '/' << doc.meter.den
        << " | Loop " << (doc.progressionLoop ? "on" : "off") << '\n';
    out << "# sections:";
    for (const auto& section : doc.sections) out << " #" << section.id << '@' << section.firstEventIndex;
    out << "\n# events:";
    for (const auto& event : doc.events) writeStep(event.chord, event.lengthBeats);
    out << "\n# reference:";
    if (input) {
        for (const auto& [chord, beats] : input->reference) writeStep(chord, beats);
        out << "\n# before: ";
        writeNeighbour(input->before);
        out << " | after: ";
        writeNeighbour(input->after);
    }
    out << '\n';
    if (rows.empty()) out << item.id << " | " << place << " | (no rows)\n";
    for (const auto& row : rows) {
        out << item.id << " | " << place << " | " << row.presetId << " | " << kindName(row.kind)
            << " | " << reasonName(row.reason) << " | named:";
        if (row.named.empty()) out << " -";
        for (const auto& chord : row.named) {
            out << ' ';
            writeChord(chord);
        }
        out << " | note: ";
        if (row.note) out << spell(*row.note, doc.projectKey).text() << '{' << *row.note << '}';
        else out << '-';
        out << " | steps:";
        for (const auto& [chord, beats] : row.steps) writeStep(chord, beats);
        out << '\n';
    }
    return out.str();
}

}  // namespace chordlab::follow_cases
