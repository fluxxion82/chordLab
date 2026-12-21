#pragma once

#include "chordlab/presets.h"

#include <cstddef>
#include <functional>
#include <optional>

namespace chordlab {

class DocumentStore;

enum class FollowPlace { End, Before, After, Replace };
enum class FollowKind { Close, Start, SharedNote, SameRoots, SecondClose };
enum class FollowReason { Reorder, SameSet, Keeps, StartsOn, EndsOn, SharedNote, SameRoots };

using FollowSteps = std::vector<std::pair<Chord, double>>;

/// Chords must be canonical: roots 0..11 and types from the chord dictionary.
struct FollowInput {
    FollowSteps reference;       // Chords and beats, including repeats in order. Empty gives no rows.
    std::optional<Chord> before;
    std::optional<Chord> after;
    Key key;
    Meter meter;
    /// Empty means every preset has room.
    std::function<bool(const FollowSteps&)> hasRoom;
};

/// Owns the result independently of the library. Chord types point into the chord dictionary.
struct FollowRow {
    std::size_t libraryIndex;
    std::string presetId, name, genre;
    FollowKind kind;
    FollowReason reason;
    FollowSteps steps;                // The resolved steps a load puts in.
    std::vector<Chord> named;         // Two for Keeps, StartsOn, EndsOn and SameRoots. Otherwise empty.
    std::optional<PitchClass> note;    // Present for StartsOn, EndsOn and SharedNote.
};

/// Up to three deterministic rows. Skips presets with no steps or unknown type ids.
/// Allocates, for use outside the audio thread.
std::vector<FollowRow> followingPresets(const FollowInput& input, const std::vector<Preset>& library);

struct FollowAt { FollowPlace place; int sectionId; };  // sectionId is ignored for End.

/// Null for an empty song or missing section. The room callback is valid only while store lives unchanged.
std::optional<FollowInput> followInput(const DocumentStore& store, FollowAt at);

/// Builds input and queries allPresets(). Allocates.
std::vector<FollowRow> followingPresets(const DocumentStore& store, FollowAt at);

}  // namespace chordlab
