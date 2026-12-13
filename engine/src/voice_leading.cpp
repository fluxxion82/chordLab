#include "chordlab/voice_leading.h"

#include "chordlab/generate.h"
#include "chordlab/voicing.h"

#include <algorithm>
#include <array>
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <numeric>
#include <tuple>
#include <utility>

namespace chordlab {

namespace {

/// Wire names in enum order.
constexpr std::array<const char*, kNumVoiceLeadings> kModeNames{{"off", "smooth", "contrary"}};

/// Choose over every inversion and octave, breaking score ties the same way for both rules.
template <typename Score>
std::vector<int> pickVoicing(const Chord& chord, Score score) {
    using Key = std::tuple<std::int64_t, int, int, int>;
    std::vector<int> best;
    Key bestKey{};
    const int count = inversionCount(chord);
    for (int octave = kMinVoicingOctave; octave <= kMaxVoicingOctave; ++octave) {
        for (int inversion = 0; inversion < count; ++inversion) {
            std::vector<int> candidate = voicing(chord, inversion, octave);
            const Key key{score(candidate), std::abs(octave), inversion, octave};
            if (best.empty() || key < bestKey) {
                bestKey = key;
                best = std::move(candidate);
            }
        }
    }
    assert(!best.empty());
    return best;
}

}  // namespace

const char* voiceLeadingName(VoiceLeading mode) noexcept {
    const auto i = static_cast<std::size_t>(mode);
    assert(i < kModeNames.size() && "VoiceLeading outside the enum");
    return i < kModeNames.size() ? kModeNames[i] : "";
}

std::optional<VoiceLeading> voiceLeadingFromName(std::string_view name) noexcept {
    for (std::size_t i = 0; i < kModeNames.size(); ++i) {
        if (name == kModeNames[i]) {
            return static_cast<VoiceLeading>(i);
        }
    }
    return std::nullopt;
}

std::vector<int> smoothVoicing(const Chord& chord, const std::vector<int>& previous) {
    return pickVoicing(chord, [&](const std::vector<int>& candidate) {
        return voiceLeadingCost(previous, candidate);
    });
}

std::vector<int> contraryVoicing(const Chord& chord, const std::vector<int>& previous, int bassDirection) {
    assert(!previous.empty());
    assert(bassDirection >= -1 && bassDirection <= 1);
    const int previousTop = *std::max_element(previous.begin(), previous.end());
    const auto movesWithBass = [bassDirection](int delta) {
        const int direction = (delta > 0) - (delta < 0);
        return bassDirection != 0 && direction == bassDirection;
    };
    return pickVoicing(chord, [&](const std::vector<int>& candidate) {
        std::int64_t movement = 0;
        std::int64_t same = 0;
        for (const auto& [from, to] : voicePairs(previous, candidate)) {
            const int delta = to - from;
            movement += std::abs(delta);
            same += movesWithBass(delta);
        }
        const std::int64_t topSame = movesWithBass(candidate.back() - previousTop);

        // Multiply by 4 * n^2 to clear the quarter units and the squared mean's denominator.
        const auto n = static_cast<std::int64_t>(candidate.size());
        const auto sum = std::accumulate(candidate.begin(), candidate.end(), std::int64_t{0});
        const auto distance = std::abs(sum - kContraryRule.centre * n);
        const auto excess = std::max(std::int64_t{0}, distance - kContraryRule.slack * n);
        const auto motion = movement + kContraryRule.samePerVoice * same + kContraryRule.sameTop * topSame;
        return 4 * n * n * motion + kContraryRule.pullQuarters * excess * excess;
    });
}

int contraryBass(const Chord& chord, bool manualVoicing, const std::vector<int>& voicing) noexcept {
    assert(!manualVoicing || !voicing.empty());
    return placeBass(manualVoicing ? *std::min_element(voicing.begin(), voicing.end()) : chord.root);
}

}  // namespace chordlab
