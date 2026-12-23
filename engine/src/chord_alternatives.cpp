#include "chordlab/chord_alternatives_detail.h"

#include "chordlab/symbol.h"

#include <algorithm>
#include <array>
#include <bitset>
#include <initializer_list>
#include <map>
#include <utility>

namespace chordlab {
namespace {

using NoteSet = std::bitset<12>;

NoteSet noteSet(const std::vector<PitchClass>& pitches) {
    NoteSet result;
    for (const auto pc : pitches) result.set(pc);
    return result;
}

NoteSet noteSet(const Chord& chord) {
    return noteSet(pitchClasses(chord));
}

std::vector<PitchClass> inDictionaryOrder(const std::vector<PitchClass>& pitches, NoteSet remaining) {
    std::vector<PitchClass> result;
    result.reserve(remaining.count());
    for (const auto pc : pitches) {
        if (remaining.test(pc)) {
            result.push_back(pc);
            remaining.reset(pc);
        }
    }
    return result;
}

Chord withType(PitchClass root, std::string_view id) {
    return {root, &chordType(id)};
}

bool isOneOf(std::string_view id, std::initializer_list<std::string_view> ids) {
    return std::find(ids.begin(), ids.end(), id) != ids.end();
}

bool oneNoteDestination(std::size_t distinctNotes, std::string_view id) {
    switch (distinctNotes) {
        case 2: return id == "5";
        case 3: return isOneOf(id, {"maj", "min"});
        case 4: return isOneOf(id, {"maj7", "7", "m7", "6", "m6", "add9", "madd9", "7sus4"});
        case 5: return isOneOf(id, {"9", "maj9", "m9", "69", "11", "m11", "13", "maj13", "m13", "13sus4"});
        default: return false;
    }
}

PitchClass onlyPitch(const NoteSet& set) {
    PitchClass pc = 0;
    while (!set.test(pc)) ++pc;
    return pc;
}

std::vector<Chord> sameRootCandidates(const Chord& start, const Key& key) {
    using Kind = detail::SameRootKind;
    std::vector<Chord> reserved;
    std::vector<Chord> unreserved;
    for (const auto& entry : detail::sameRootTable(start.type->id)) {
        auto candidate = withType(start.root, entry.typeId);
        if (entry.kind == Kind::Reserve) {
            reserved.push_back(candidate);
            continue;
        }
        if (entry.kind == Kind::IfInKey && !fullyInKey(candidate, key)) continue;
        if (entry.kind == Kind::InKeyOr && !fullyInKey(candidate, key)) {
            candidate = withType(start.root, entry.otherwiseId);
        }
        unreserved.push_back(candidate);
    }
    std::stable_partition(unreserved.begin(), unreserved.end(), [&](const auto& candidate) {
        return fullyInKey(candidate, key);
    });
    reserved.insert(reserved.end(), unreserved.begin(), unreserved.end());
    return reserved;
}

class Sentence {
public:
    void append(std::string_view words) {
        caption_.text += words;
        caption_.spoken += words;
    }

    void note(const Chord& owner, PitchClass pc, const Key& key) {
        const auto spelling = inScale(pc, key.tonicPc(), key.mode) ? spell(pc, key) : chordToneSpelling(owner, pc, key);
        caption_.text += spelling.text();
        caption_.spoken += detail::spokenNote(spelling);
    }

    void keeps(const Chord& start, const std::vector<PitchClass>& kept, const Key& key) {
        append("Keeps ");
        for (std::size_t i = 0; i < kept.size(); ++i) {
            if (i != 0) append(i + 1 == kept.size() ? " and " : ", ");
            note(start, kept[i], key);
        }
        append(".");
    }

    void substitution(const Chord& start, const Chord& candidate, const AlternativeChange& change, const Key& key) {
        const auto from = change.lost.front();
        const auto to = change.gained.front();
        const auto move = detail::shorterMove(from, to);
        note(start, from, key);
        if (move.size <= 2) append(move.up ? " moves up to " : " moves down to ");
        else append(" becomes ");
        note(candidate, to, key);
        append(".");
    }

    detail::AlternativeSentence finish() && {
        return std::move(caption_);
    }

private:
    detail::AlternativeSentence caption_;
};

detail::AlternativeSentence describeSameRoot(const Chord& start, const Chord& candidate,
                                             const AlternativeChange& change, const Key& key) {
    const auto before = noteSet({0, start.type});
    const auto after = noteSet({0, candidate.type});
    const auto lost = before & ~after;
    const auto gained = after & ~before;
    const NoteSet minorThird(1u << 3);
    const NoteSet majorThird(1u << 4);
    const NoteSet power((1u << 0) | (1u << 7));

    const bool exchangedThirds = (lost == majorThird && gained == minorThird) ||
                                 (lost == minorThird && gained == majorThird);
    const bool addedThird = before == power && lost.none() && (gained == minorThird || gained == majorThird);
    Sentence sentence;
    if ((before.test(7) && after.test(7) && exchangedThirds) || addedThird) {
        sentence.append(after.test(3) ? "Same root, minor." : "Same root, major.");
    } else if ((lost == minorThird || lost == majorThird) &&
               (gained == NoteSet(1u << 2) || gained == NoteSet(1u << 5)) && !after.test(3) && !after.test(4)) {
        sentence.append("Same root, no third.");
    } else if (lost.none() && gained.count() == 1) {
        sentence.append("Adds ");
        sentence.note(candidate, change.gained.front(), key);
        sentence.append(".");
    } else if (lost.count() == 1 && gained.none()) {
        sentence.append("Leaves out ");
        sentence.note(start, change.lost.front(), key);
        sentence.append(".");
    } else if (lost.count() == 1 && gained.count() == 1) {
        sentence.substitution(start, candidate, change, key);
    } else {
        sentence.keeps(start, change.kept, key);
    }
    return std::move(sentence).finish();
}

detail::AlternativeSentence describeOneNote(const Chord& start, const Chord& candidate,
                                            const AlternativeChange& change, const Key& key) {
    Sentence sentence;
    sentence.keeps(start, change.kept, key);
    sentence.append(" ");
    sentence.substitution(start, candidate, change, key);
    return std::move(sentence).finish();
}

detail::AlternativeSentence describeBolder(const Chord& start, const AlternativeChange& change, const Key& key) {
    Sentence sentence;
    sentence.keeps(start, change.kept, key);
    return std::move(sentence).finish();
}

}  // namespace

namespace detail {

std::string spokenNote(const Spelling& note) {
    constexpr std::array suffix{" double flat", " flat", "", " sharp", " double sharp"};
    return std::string(1, note.letter) + suffix.at(note.alter + 2);
}

const std::vector<SameRootEntry>& sameRootTable(std::string_view startType) {
    using Kind = SameRootKind;
    static const std::map<std::string_view, std::vector<SameRootEntry>> table{
        {"5", {{"maj", Kind::Reserve}, {"min", Kind::Reserve}, {"sus4"}, {"sus2"}}},
        {"maj", {{"min", Kind::Reserve}, {"maj7", Kind::IfInKey}, {"sus4"}, {"sus2"}}},
        {"min", {{"maj", Kind::Reserve}, {"m7", Kind::IfInKey}, {"sus4"}, {"sus2"}}},
        {"dim", {{"min"}, {"m7b5"}, {"dim7"}}},
        {"aug", {{"maj"}, {"augMaj7"}, {"7#5"}}},
        {"sus2", {{"maj"}, {"min"}, {"sus4"}}},
        {"sus4", {{"maj"}, {"min"}, {"sus2"}}},
        {"6", {{"m6"}, {"maj"}, {"7", Kind::InKeyOr, "maj7"}}},
        {"m6", {{"6"}, {"min"}, {"m7"}}},
        {"maj7", {{"7", Kind::Reserve}, {"maj"}, {"mMaj7"}}},
        {"7", {{"m7", Kind::Reserve}, {"7sus4"}, {"maj7"}, {"maj"}}},
        {"m7", {{"7"}, {"maj7", Kind::InKeyOr, "7sus4"}, {"min"}}},
        {"m7b5", {{"m7"}, {"dim"}, {"dim7"}}},
        {"dim7", {{"m7b5"}, {"dim"}}},
        {"mMaj7", {{"maj7"}, {"m7"}, {"min"}}},
        {"augMaj7", {{"maj7"}, {"aug"}, {"7#5"}}},
        {"add9", {{"madd9"}, {"maj"}, {"9", Kind::InKeyOr, "maj9"}}},
        {"madd9", {{"add9"}, {"min"}, {"m9"}}},
        {"9", {{"m9"}, {"7"}, {"11"}}},
        {"maj9", {{"mMaj9"}, {"maj7"}, {"9"}}},
        {"m9", {{"9"}, {"m7"}, {"11"}}},
        {"69", {{"6"}, {"add9"}, {"maj9"}}},
        {"7sus4", {{"7"}, {"m7"}, {"sus4"}}},
        {"maj7#11", {{"maj7"}, {"7#11"}}},
        {"mMaj9", {{"maj9"}, {"m9"}, {"mMaj7"}}},
        {"7#11", {{"7"}, {"maj7#11"}, {"9"}}},
        {"11", {{"9"}, {"m11"}, {"7sus4"}}},
        {"m11", {{"m7"}, {"11"}, {"m9"}}},
        {"13", {{"m13"}, {"13sus4"}, {"7"}}},
        {"maj13", {{"13"}, {"maj7"}, {"m13"}}},
        {"m13", {{"13"}, {"13sus4"}, {"m7"}}},
        {"13sus4", {{"13"}, {"7sus4"}, {"m13"}}},
        {"7b5", {{"7"}, {"m7b5"}}},
        {"7#5", {{"7"}, {"aug"}}},
        {"7b9", {{"9"}, {"7"}}},
        {"7#9", {{"9"}, {"7"}}},
        {"7b13", {{"13"}, {"7"}}},
        {"7#5b9", {{"7b9"}, {"7#5"}, {"7"}}},
        {"7#5#9", {{"7#9"}, {"7#5"}, {"7"}}},
    };
    return table.at(startType);
}

ShorterMove shorterMove(PitchClass from, PitchClass to) {
    const auto distance = pitchClassOf(to - from);
    return {std::min(distance, 12 - distance), distance >= 1 && distance <= 5};
}

AlternativeChange changeOf(const Chord& start, const Chord& candidate) {
    const auto startPitches = pitchClasses(start);
    const auto candidatePitches = pitchClasses(candidate);
    const auto selected = noteSet(startPitches);
    const auto destination = noteSet(candidatePitches);
    return {inDictionaryOrder(startPitches, selected & destination),
            inDictionaryOrder(startPitches, selected & ~destination),
            inDictionaryOrder(candidatePitches, destination & ~selected)};
}

std::vector<Chord> sameRootRows(const Chord& start, const Key& key, std::size_t limit) {
    std::vector<NoteSet> used{noteSet(start)};
    std::vector<Chord> rows;
    for (const auto& candidate : sameRootCandidates(start, key)) {
        if (rows.size() == limit) break;
        const auto set = noteSet(candidate);
        if (std::find(used.begin(), used.end(), set) != used.end()) continue;
        used.push_back(set);
        rows.push_back(candidate);
    }
    return rows;
}

AlternativeSentence sameRootSentence(const Chord& start, const Chord& candidate, const Key& key) {
    return describeSameRoot(start, candidate, changeOf(start, candidate), key);
}

AlternativeSentence oneNoteSentence(const Chord& start, const Chord& candidate, const Key& key) {
    return describeOneNote(start, candidate, changeOf(start, candidate), key);
}

AlternativeSentence bolderSentence(const Chord& start, const Chord& candidate, const Key& key) {
    return describeBolder(start, changeOf(start, candidate), key);
}

std::vector<OneNoteCandidate> oneNoteCandidates(const Chord& start, const Key& key) {
    const auto selected = noteSet(start);
    const auto distinctNotes = selected.count();
    const auto& dictionary = allChordTypes();
    std::vector<OneNoteCandidate> result;
    for (std::size_t i = 0; i < dictionary.size(); ++i) {
        const auto& type = dictionary[i];
        if (!oneNoteDestination(distinctNotes, type.id)) continue;
        const int tier = isOneOf(type.id, {"maj7", "7", "m7"}) ? 0 : (type.family == Family::Other ? 2 : 1);
        for (int d = 1; d < 12; ++d) {
            const Chord candidate{pitchClassOf(start.root + d), &type};
            const auto sets = noteSet(candidate);
            if (sets.count() != distinctNotes) continue;
            const auto lost = selected & ~sets;
            const auto gained = sets & ~selected;
            if (lost.count() != 1 || gained.count() != 1) continue;
            const int size = shorterMove(onlyPitch(lost), onlyPitch(gained)).size;
            if (size > 2) continue;
            result.push_back({candidate, {!fullyInKey(candidate, key), tier, size, std::min(d, 12 - d), d, i}});
        }
    }
    std::sort(result.begin(), result.end(), [](const auto& a, const auto& b) {
        return a.sortKey.order() < b.sortKey.order();
    });
    return result;
}

}  // namespace detail

std::vector<AlternativeRow> chordAlternatives(const Chord& start, const Key& key) {
    const auto selected = noteSet(start);
    std::vector<NoteSet> used{selected};
    std::vector<AlternativeRow> rows;
    rows.reserve(10);
    rows.push_back({start, AlternativeGroup::Start, detail::changeOf(start, start),
                    chordSymbol(start, key) + ", where you started.", "Where you started.", !fullyInKey(start, key)});

    auto admit = [&](const Chord& candidate, AlternativeGroup group, bool outside, const auto& describe) {
        const auto set = noteSet(candidate);
        if (std::find(used.begin(), used.end(), set) != used.end()) return false;
        auto change = detail::changeOf(start, candidate);
        auto sentence = describe(candidate, change);
        rows.push_back({candidate, group, std::move(change), std::move(sentence.text), std::move(sentence.spoken), outside});
        used.push_back(set);
        return true;
    };

    const auto sameRoot = [&](const Chord& candidate, const AlternativeChange& change) {
        return describeSameRoot(start, candidate, change, key);
    };
    for (const auto& candidate : detail::sameRootRows(start, key)) {
        admit(candidate, AlternativeGroup::SameRoot, !fullyInKey(candidate, key), sameRoot);
    }

    const auto oneNote = [&](const Chord& candidate, const AlternativeChange& change) {
        return describeOneNote(start, candidate, change, key);
    };
    NoteSet oneNoteRoots;
    int oneNoteCount = 0;
    for (const auto& candidate : detail::oneNoteCandidates(start, key)) {
        const auto root = candidate.chord.root;
        if (selected.count() >= 4 && oneNoteRoots.test(root)) continue;
        if (admit(candidate.chord, AlternativeGroup::OneNoteDifferent, candidate.sortKey.outsideKey, oneNote)) {
            oneNoteRoots.set(root);
            if (++oneNoteCount == 3) break;
        }
    }

    const auto bolder = [&](const Chord&, const AlternativeChange& change) { return describeBolder(start, change, key); };
    const auto tryBolder = [&](const Chord& candidate, bool requireOutside) {
        const bool outside = !fullyInKey(candidate, key);
        if ((!requireOutside || outside) && (selected & noteSet(candidate)).any()) {
            admit(candidate, AlternativeGroup::Bolder, outside, bolder);
        }
    };
    const std::string_view id = start.type->id;
    if (isOneOf(id, {"7", "9", "13", "7#11", "7b5", "7#5", "7b9", "7#9", "7b13", "7#5b9", "7#5#9"})) {
        tryBolder(withType(pitchClassOf(start.root + 6), "7"), false);
    }
    if (isOneOf(id, {"maj", "min", "7", "m7", "maj7", "6", "m6", "add9", "madd9", "9", "m9", "maj9",
                     "13", "m13", "maj13"})) {
        tryBolder({pitchClassOf(start.root - 4), start.type}, true);
        tryBolder({pitchClassOf(start.root + 4), start.type}, true);
    }
    return rows;
}

OutsideTag outsideTag(const Key& key) {
    constexpr std::array modes{"major", "Dorian", "Phrygian", "Lydian", "Mixolydian", "minor", "Locrian",
                               "harmonic minor", "melodic minor"};
    const Spelling tonic{key.tonic.letter, key.tonic.alter};
    const auto suffix = " " + std::string(modes.at(static_cast<std::size_t>(key.mode)));
    return {"outside " + tonic.text() + suffix, "outside " + detail::spokenNote(tonic) + suffix};
}

}  // namespace chordlab
