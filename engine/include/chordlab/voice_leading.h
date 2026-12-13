#pragma once

#include "chordlab/chord.h"

#include <optional>
#include <string_view>
#include <vector>

namespace chordlab {

/// How automatic chord voicings are chosen: stored, least movement, or against the bass.
enum class VoiceLeading { Off, Smooth, Contrary };

constexpr int kNumVoiceLeadings = 3;

/// The wire name of a declared mode: "off", "smooth", or "contrary".
const char* voiceLeadingName(VoiceLeading mode) noexcept;

/// The mode with this exact, case-sensitive wire name, or nullopt.
std::optional<VoiceLeading> voiceLeadingFromName(std::string_view name) noexcept;

/// Contrary's score weights and register target (contrary motion design D3).
struct ContraryRule {
    /// Penalty in semitones of movement for each paired voice moving with the bass.
    int samePerVoice;
    /// Extra penalty in semitones of movement when the real top note moves with the bass.
    int sameTop;
    /// Target average pitch as a MIDI note number (69 is A4).
    int centre;
    /// Distance in semitones from the target allowed before the register penalty applies.
    int slack;
    /// Register penalty per squared semitone beyond slack, in quarter-semitones of movement (2 gives 0.5).
    int pullQuarters;
};

constexpr ContraryRule kContraryRule{2, 3, 69, 5, 2};

/// The voicing with least movement from `previous` over all inversions at octaves -1..1.
/// Ties prefer the smallest absolute octave, then the smallest inversion, then the lower octave.
/// `previous` must meet the MIDI voicing preconditions of `voiceLeadingCost` (voicing.h).
std::vector<int> smoothVoicing(const Chord& chord, const std::vector<int>& previous);

/// The voicing with the lowest Contrary score, over the same candidates and with the same ties and
/// preconditions as `smoothVoicing`. `bassDirection` is -1 for falling, 0 for still, or 1 for rising.
/// When the bass stays still, only movement and register pull count.
std::vector<int> contraryVoicing(const Chord& chord, const std::vector<int>& previous, int bassDirection);

/// The bass pitch in E1..D#2 that Contrary moves against, from the chord's root or, for a manual
/// voicing, its lowest note. For a manual chord, `voicing` must be a non-empty list of MIDI notes.
int contraryBass(const Chord& chord, bool manualVoicing, const std::vector<int>& voicing) noexcept;

}  // namespace chordlab
