#include "doctest.h"

#include "chordlab/voice_leading.h"
#include "chordlab/voicing.h"

#include <initializer_list>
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
