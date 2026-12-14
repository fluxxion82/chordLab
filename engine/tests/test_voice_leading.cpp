#include "doctest.h"

#include "chordlab/compiler.h"
#include "chordlab/document.h"
#include "chordlab/generate.h"
#include "chordlab/presets.h"
#include "chordlab/voice_leading.h"
#include "chordlab/voicing.h"

#include <algorithm>
#include <cstddef>
#include <cstdlib>
#include <initializer_list>
#include <iterator>
#include <string_view>
#include <utility>
#include <vector>

using namespace chordlab;

namespace {

using Notes = std::vector<int>;
using Progression = std::vector<Notes>;

Chord chord(PitchClass root, std::string_view typeId) {
    return Chord{root, &chordType(typeId)};
}

/// Play the four chords twice, starting with the first chord's stored root-position voicing.
Progression voiceTwice(std::initializer_list<Chord> chords, VoiceLeading mode) {
    Progression result;
    int previousBass = 0;
    for (int pass = 0; pass < 2; ++pass) {
        for (const Chord& c : chords) {
            const int bass = contraryBass(c, false, {});
            if (result.empty()) {
                result.push_back(voicing(c, 0, 0));
            } else if (mode == VoiceLeading::Contrary) {
                const int direction = (bass > previousBass) - (bass < previousBass);
                result.push_back(contraryVoicing(c, result.back(), direction));
            } else {
                result.push_back(smoothVoicing(c, result.back()));
            }
            previousBass = bass;
        }
    }
    return result;
}

constexpr int kE3 = 52;
constexpr int kE6 = 88;
constexpr int kG6 = 91;  // the elevenths and thirteenths span more than an octave and may reach three semitones higher

/// The presets the Contrary rule was tuned on; the trial's percentages are measured over these.
bool tuningPreset(const Preset& preset) {
    constexpr std::string_view ids[] = {
        "axis", "sensitive", "doo-wop", "three-chord", "pachelbel", "mixolydian-rock", "classic-rock", "power-ballad",
        "blues-12", "blues-quick", "ii-v-i", "i-vi-ii-v", "iii-vi-ii-v", "minor-ii-v-i", "folk-i-iv-i-v", "country",
        "edm-minor", "edm-major", "edm-minor-2", "neo-soul", "rnb-ii-v", "epic-minor", "andalusian", "film-minor-iv",
        "gospel-iii", "gospel-v7", "cadential", "circle", "lament"};
    return std::find(std::begin(ids), std::end(ids), std::string_view(preset.id)) != std::end(ids);
}

bool anyPreset(const Preset&) {
    return true;
}

/// Visits every preset `chosen` picks in all twelve keys, written out `passes` times, with its single-pass chord count.
template <typename Choose, typename Visit>
void forEachPreset(int passes, Choose chosen, Visit visit) {
    constexpr Tonic tonics[] = {{'C', 0}, {'C', 1}, {'D', 0}, {'E', -1}, {'E', 0}, {'F', 0},
                                {'F', 1}, {'G', 0}, {'A', -1}, {'A', 0}, {'B', -1}, {'B', 0}};
    for (const Preset& preset : allPresets()) {
        if (!chosen(preset)) continue;
        for (const Tonic tonic : tonics) {
            INFO(std::string_view(preset.name) << " in " << (Spelling{tonic.letter, tonic.alter}.text()));
            const Key key{tonic, preset.tonality == Tonality::Minor ? Mode::Aeolian : Mode::Ionian};
            const auto steps = resolvePreset(preset, key);
            REQUIRE_FALSE(steps.empty());
            std::vector<std::pair<Chord, double>> repeated;
            repeated.reserve(steps.size() * static_cast<std::size_t>(passes));
            for (int pass = 0; pass < passes; ++pass) {
                repeated.insert(repeated.end(), steps.begin(), steps.end());
            }
            DocumentStore store;
            store.setProjectKey(key);
            REQUIRE(store.replaceProgression(repeated, preset.name));
            visit(store, steps.size());
        }
    }
}

int direction(int delta) {
    return (delta > 0) - (delta < 0);
}

double percent(int count, int total) {
    return 100.0 * count / total;
}

struct TrialStats {
    int moves = 0;
    int topContrary = 0;
    int topStill = 0;
    int topSame = 0;
    int topLeaps = 0;
    int voices = 0;
    int voicesSame = 0;
    int parallels = 0;
    int movement = 0;
    int lowest = 127;
    int highest = 0;

    /// Track the range of every voicing and measure motion only when the placed root changes.
    void measure(const std::vector<ChordEvent>& chords, const Progression& voiced) {
        int previousBass = 0;
        for (std::size_t i = 0; i < voiced.size(); ++i) {
            const Notes& current = voiced[i];
            const int bass = placeBass(chords[i].chord.root);
            const int bassDirection = direction(bass - previousBass);
            lowest = std::min(lowest, current.front());
            highest = std::max(highest, current.back());
            if (i > 0 && bassDirection != 0) {
                const Notes& previous = voiced[i - 1];
                const int topDelta = current.back() - previous.back();
                const int topDirection = direction(topDelta);
                ++moves;
                topContrary += topDirection == -bassDirection;
                topStill += topDirection == 0;
                topSame += topDirection == bassDirection;
                topLeaps += std::abs(topDelta) > 5;
                bool parallel = false;
                for (const auto& [from, to] : voicePairs(previous, current)) {
                    ++voices;
                    movement += std::abs(to - from);
                    if (direction(to - from) == bassDirection) {
                        ++voicesSame;
                        const int before = ((from - previousBass) % 12 + 12) % 12;
                        const int after = ((to - bass) % 12 + 12) % 12;
                        parallel |= before == after && (before == 0 || before == 7);
                    }
                }
                parallels += parallel;
            }
            previousBass = bass;
        }
    }

    void report(std::string_view name) const {
        REQUIRE(moves > 0);
        REQUIRE(voices > 0);
        MESSAGE(name << " | moves " << moves << " | top against " << percent(topContrary, moves)
                     << "% | still " << percent(topStill, moves) << "% | with " << percent(topSame, moves)
                     << "% | voices with " << percent(voicesSame, voices) << "% | parallel 5ths/8ves "
                     << percent(parallels, moves) << "% | movement " << static_cast<double>(movement) / moves
                     << " semitones/change | MIDI range " << lowest << ".." << highest
                     << " | top leaps " << percent(topLeaps, moves) << "%");
    }
};

}  // namespace

TEST_CASE("voiceLeading: wire names round-trip and match exactly") {
    CHECK(kNumVoiceLeadings == 3);
    for (const auto& entry : {std::pair{VoiceLeading::Off, "off"},
                              std::pair{VoiceLeading::Smooth, "smooth"},
                              std::pair{VoiceLeading::Contrary, "contrary"}}) {
        const auto mode = entry.first;
        const std::string_view name = entry.second;
        CAPTURE(name);
        CHECK(std::string_view(voiceLeadingName(mode)) == name);
        CHECK(voiceLeadingFromName(name) == mode);
    }
    for (const std::string_view name : {"", "unknown", "Off", "SMOOTH", "Contrary"}) {
        CAPTURE(name);
        CHECK_FALSE(voiceLeadingFromName(name).has_value());
    }
}

TEST_CASE("voiceLeading: Dance minor II matches the Smooth and Contrary pins") {
    const std::initializer_list<Chord> chords{chord(9, "min"), chord(7, "maj"),
                                              chord(5, "maj"), chord(7, "maj")};
    CHECK(voiceTwice(chords, VoiceLeading::Smooth) == Progression{
        {69, 72, 76}, {67, 71, 74}, {65, 69, 72}, {67, 71, 74},
        {69, 72, 76}, {67, 71, 74}, {65, 69, 72}, {67, 71, 74},
    });
    CHECK(voiceTwice(chords, VoiceLeading::Contrary) == Progression{
        {69, 72, 76}, {71, 74, 79}, {72, 77, 81}, {71, 74, 79},
        {69, 72, 76}, {71, 74, 79}, {72, 77, 81}, {71, 74, 79},
    });
}

TEST_CASE("voiceLeading: Andalusian matches the Smooth and Contrary pins") {
    const std::initializer_list<Chord> chords{chord(9, "min"), chord(7, "maj"),
                                              chord(5, "maj"), chord(4, "7")};
    CHECK(voiceTwice(chords, VoiceLeading::Smooth) == Progression{
        {69, 72, 76}, {67, 71, 74}, {65, 69, 72}, {64, 68, 71, 74},
        {64, 69, 72}, {62, 67, 71}, {65, 69, 72}, {64, 68, 71, 74},
    });
    CHECK(voiceTwice(chords, VoiceLeading::Contrary) == Progression{
        {69, 72, 76}, {71, 74, 79}, {72, 77, 81}, {74, 76, 80, 83},
        {72, 76, 81}, {71, 74, 79}, {72, 77, 81}, {74, 76, 80, 83},
    });
}

TEST_CASE("voiceLeading: Axis matches the Smooth and Contrary pins") {
    const std::initializer_list<Chord> chords{chord(0, "maj"), chord(7, "maj"),
                                              chord(9, "min"), chord(5, "maj")};
    CHECK(voiceTwice(chords, VoiceLeading::Smooth) == Progression{
        {60, 64, 67}, {59, 62, 67}, {60, 64, 69}, {60, 65, 69},
        {60, 64, 67}, {59, 62, 67}, {60, 64, 69}, {60, 65, 69},
    });
    CHECK(voiceTwice(chords, VoiceLeading::Contrary) == Progression{
        {60, 64, 67}, {59, 62, 67}, {57, 60, 64}, {57, 60, 65},
        {55, 60, 64}, {59, 62, 67}, {57, 60, 64}, {57, 60, 65},
    });
}

TEST_CASE("voiceLeading: ii-V-I matches the Smooth and Contrary pins") {
    const std::initializer_list<Chord> chords{chord(2, "m7"), chord(7, "7"),
                                              chord(0, "maj7"), chord(0, "maj7")};
    CHECK(voiceTwice(chords, VoiceLeading::Smooth) == Progression{
        {62, 65, 69, 72}, {62, 65, 67, 71}, {60, 64, 67, 71}, {60, 64, 67, 71},
        {62, 65, 69, 72}, {62, 65, 67, 71}, {60, 64, 67, 71}, {60, 64, 67, 71},
    });
    CHECK(voiceTwice(chords, VoiceLeading::Contrary) == Progression{
        {62, 65, 69, 72}, {65, 67, 71, 74}, {64, 67, 71, 72}, {64, 67, 71, 72},
        {62, 65, 69, 72}, {65, 67, 71, 74}, {64, 67, 71, 72}, {64, 67, 71, 72},
    });
}

TEST_CASE("contraryVoicing: a stationary bass counts movement and register pull only") {
    const Chord c7 = chord(0, "7");
    const Notes previous{52, 55, 60};
    // At octave -1, inversions 1 and 2 both move six semitones. Their scaled pulls
    // are 2 * 31^2 and 2 * 19^2, so inversion 2 wins with 6 * 64 + 2 * 19^2 = 1106.
    // Charging for its two stationary pairs would add 256, putting it behind inversion 3 (1250).
    CHECK(smoothVoicing(c7, previous) == Notes{52, 55, 58, 60});
    CHECK(contraryVoicing(c7, previous, 0) == Notes{55, 58, 60, 64});
}

TEST_CASE("contraryVoicing: an exact score tie goes to the smaller inversion") {
    // With the bass rising, E-flat 6/9 at octave -1 has two equal minima:
    // inversion 0: 100 * (10 + 2 * 2 + 3) + 2 * 31^2 = 3622,
    // inversion 1: 100 * (18 + 2 * 4 + 3) + 2 * 19^2 = 3622.
    CHECK(contraryVoicing(chord(3, "69"), {48, 55}, 1) == Notes{51, 55, 58, 60, 65});
}

TEST_CASE("voicePairs: pairs in ascending order with an octave doubling on the shorter side") {
    using Pairs = std::vector<std::pair<int, int>>;
    CHECK(voicePairs({60, 52, 55}, {65, 60, 63, 57}) == Pairs{{52, 57}, {55, 60}, {60, 63}, {64, 65}});
    CHECK(voicePairs({65, 60, 63, 57}, {60, 52, 55}) == Pairs{{57, 52}, {60, 55}, {63, 60}, {65, 64}});
}

TEST_CASE("contraryVoicing: the doubled voice counts but the top is the real highest note") {
    const Notes previous{52, 55, 60};
    // Counting 64 -> 65 in first-inversion F7 makes it lose to root position, 1842 to 1762.
    CHECK(contraryVoicing(chord(5, "7"), previous, 1) == Notes{53, 57, 60, 63});
    // In first-inversion D7, 64 -> 62 falls but the real top 60 -> 62 rises. Charging for
    // the real top makes it lose to second inversion, 1890 to 1842.
    CHECK(contraryVoicing(chord(2, "7"), previous, 1) == Notes{57, 60, 62, 66});
}

TEST_CASE("contraryBass: an automatic C/E uses C2 and a manual C/E uses E1") {
    const Chord c = chord(0, "maj");
    const Notes firstInversion = voicing(c, 1, 0);
    CHECK(contraryBass(c, false, firstInversion) == 36);
    CHECK(contraryBass(c, true, firstInversion) == 28);
    CHECK(contraryBass(c, true, voicing(c, 0, 0)) == 36);
}

TEST_CASE("Contrary preset trial: more contrary motion and fewer parallels than Smooth") {
    TrialStats off;
    TrialStats smooth;
    TrialStats contrary;
    forEachPreset(4, tuningPreset, [&](DocumentStore& store, std::size_t) {
        store.setVoiceLeading(VoiceLeading::Off);
        const Progression offVoicings = voicings(store.doc());
        store.setVoiceLeading(VoiceLeading::Smooth);
        const Progression smoothVoicings = voicings(store.doc());
        store.setVoiceLeading(VoiceLeading::Contrary);
        const Progression contraryVoicings = voicings(store.doc());

        const auto& chords = store.doc().events;
        off.measure(chords, offVoicings);
        smooth.measure(chords, smoothVoicings);
        contrary.measure(chords, contraryVoicings);
    });
    off.report("Off");
    smooth.report("Smooth");
    contrary.report("Contrary");

    CHECK(off.moves == 5724);
    CHECK(smooth.moves == 5724);
    CHECK(contrary.moves == 5724);
    CHECK(percent(contrary.topContrary, contrary.moves) >= 65.0);
    CHECK(percent(contrary.topSame, contrary.moves) <= 12.0);
    CHECK(percent(contrary.parallels, contrary.moves) <= 6.0);
    CHECK(static_cast<double>(contrary.movement) / contrary.moves <= 6.0);
    CHECK(contrary.lowest >= kE3);
    CHECK(contrary.highest <= kE6);
    CHECK(percent(contrary.topContrary, contrary.moves) > percent(smooth.topContrary, smooth.moves));
    CHECK(percent(contrary.topSame, contrary.moves) < percent(smooth.topSame, smooth.moves));
    CHECK(percent(contrary.parallels, contrary.moves) < percent(smooth.parallels, smooth.moves));
}

TEST_CASE("Contrary preset repeats: a progression written out again and again settles by its fifth pass") {
    // A pass depends only on the last chord before it, so a sixth pass equal to the fifth proves every later one equal.
    forEachPreset(6, anyPreset, [](DocumentStore& store, std::size_t chordsPerPass) {
        store.setVoiceLeading(VoiceLeading::Contrary);
        const Progression voiced = voicings(store.doc());
        REQUIRE(voiced.size() == 6 * chordsPerPass);
        CHECK(std::all_of(voiced.begin(), voiced.end(), [](const Notes& notes) {
            return notes.front() >= kE3 && notes.back() <= kG6;
        }));
        const auto stride = static_cast<Progression::difference_type>(chordsPerPass);
        CHECK(std::equal(voiced.begin() + 4 * stride, voiced.begin() + 5 * stride, voiced.begin() + 5 * stride));
    });
}
