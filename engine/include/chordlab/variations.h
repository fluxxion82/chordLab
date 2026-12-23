#pragma once

#include "chordlab/chord.h"
#include "chordlab/document.h"
#include "chordlab/pitch.h"
#include "chordlab/voicing.h"

#include <array>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace chordlab {

// Section variations (plan docs/plans/2026-12-17-section-variations.md, D5-D14): the takes of a variation of a
// section, pure and deterministic, and the chords, notes and name a variation is placed with. Allocates; not for the
// audio thread. Every root is reduced modulo 12.

/// The wire name of `kind`: "ending", "turnaround", "secondHalf", "colour", "halfTime", "doubleTime". A string
/// literal.
const char* variationKindName(VariationKind kind) noexcept;

/// The kind whose wire name is exactly `name`, or empty.
std::optional<VariationKind> variationKindFromName(std::string_view name) noexcept;

/// The label of `kind` as the menus show it: "Different ending", "Turnaround", "New second half", "New colour",
/// "Half time", "Double time". A string literal.
const char* variationKindLabel(VariationKind kind) noexcept;

// --- Colour levels and qualities (D5, D6) ---------------------------------------------------

/// How coloured a chord type is (D5): Power (5); Triad (maj, min, dim, aug); Sus (sus2, sus4); Sixth (6, m6); Added
/// (add9, madd9); Seventh (maj7, 7, m7, m7b5, dim7, mMaj7, augMaj7, 7sus4, 7b5, 7#5); Extended (the other 18).
enum class ColourLevel { Power, Triad, Sus, Sixth, Added, Seventh, Extended };

/// A chord's quality (D5). `Dominant` only ever comes from `rawQuality`.
enum class ChordQuality { Major, Minor, Diminished, Augmented, Suspended, Power, Dominant };

/// `type`'s level, by its id. `type` may be any ChordType, the dictionary's entry or a copy of one; the facts are read
/// from the argument (a table lookup when it is the dictionary's own entry).
ColourLevel colourLevel(const ChordType& type);

/// The quality read from `type`'s intervals (each modulo 12), the first that matches: Dominant (4 and 10), Augmented
/// (4 and 8), Major (4), Minor (3 and 7), Diminished (3 and 6), Power (exactly {0, 7}), else Suspended. Any
/// ChordType, as `colourLevel`.
ChordQuality rawQuality(const ChordType& type);

/// The core quality of a borrowed chord, a preset step or a pool chord (D5): Dominant reads as Major; Power and
/// Suspended read as the quality of the diatonic triad of `key` on the chord's root (Major when the root is outside
/// the scale); the others as they are.
ChordQuality coreQuality(const Chord& chord, const Key& key);

/// `root` in `quality` at `level` (D6's table): from a list of types, the one with the fewest pitch classes outside
/// `key`, the first on a tie. Dominant reads as Major unless `keepDominant`.
Chord recolour(PitchClass root, ChordQuality quality, ColourLevel level, const Key& key, bool keepDominant);

/// One (root, core quality) pair of the rule pool (D8).
struct PoolChord {
    PitchClass root;
    ChordQuality quality;  // Major, Minor or Diminished
};

/// The rule pool of `key` (D8): `suggestionPool(key, key)` reduced to (root, core quality), only Major, Minor and
/// Diminished kept, each pair once, in pool order.
std::vector<PoolChord> variationPool(const Key& key);

// --- Takes (D7-D11) -----------------------------------------------------------------------------

/// One step of a take: the chord at that position of the source, and for smooth bass the inversion it takes.
struct VariationStep {
    Chord chord;
    std::optional<int> inversion;
};

/// One take of a kind (D10): a step per source chord, the length factor (2 for Half time, 0.5 for Double time, else
/// 1), and where it came from (a preset id, a New colour recipe name, "rule" or "pace"), for tests only.
struct VariationTake {
    std::vector<VariationStep> steps;
    double lengthFactor = 1.0;
    std::string origin;
};

/// What a position of a placed variation will hold (D11): chord, length, velocity and voicing (its moved notes
/// included), and whether the chord differs from the source's (`harmonicChange`, which decides note ownership, D13).
struct VariationStoredStep {
    Chord chord;
    double lengthBeats;
    int velocity;
    int inversion;
    int octave;
    bool manualVoicing;
    bool harmonicChange;
    ToneMoves toneMoves{};
};

bool operator==(const VariationStoredStep& a, const VariationStoredStep& b) noexcept;
bool operator!=(const VariationStoredStep& a, const VariationStoredStep& b) noexcept;

/// The stored steps of `take` over `source` (D11): a position without a harmonic change copies the source event,
/// except that a step's inversion sets the inversion and marks the voicing manual (the octave kept) and the length
/// factor scales the length; a changed position gets the source's length and velocity, inversion 0, octave 0 and an
/// automatic voicing. A kept chord keeps its moved notes (`toneMoves`) and a changed one has none; when any step of
/// `take` names an inversion (New colour's smooth bass), no position has any (move a note design M15a).
std::vector<VariationStoredStep> variationStoredSteps(const std::vector<ChordEvent>& source,
                                                      const VariationTake& take);

/// Why `kind` cannot apply to `source` now, or empty (D12): "needs two chords" (Ending, Turnaround, New second half
/// with fewer than two chords), "no take fits" (New colour when every recipe changes nothing), "a chord would be
/// shorter than a quarter beat" (Double time with a length under 0.5), "a chord would be longer than 64 beats" (Half
/// time with a length over 32). An unblocked kind always has at least one take.
std::optional<std::string> variationBlock(const Key& key, const std::vector<ChordEvent>& source, VariationKind kind);

/// The working set of one key, so that many takes are computed without rebuilding the pool, the fitting presets
/// and the costs (D19): build one per snapshot (or per command), never keep one across documents. The memo is for
/// speed only: every answer equals the uncached functions' (`memo` false keeps nothing and calls
/// `pcVoiceLeadingCost` every time).
class VariationCache {
public:
    explicit VariationCache(const Key& key, bool memo = true);
    ~VariationCache();
    VariationCache(const VariationCache&) = delete;
    VariationCache& operator=(const VariationCache&) = delete;

    const Key& key() const noexcept;

    /// `pcVoiceLeadingCost(pitchClasses(a), pitchClasses(b))`, memoised by the ordered pair of chords (root, type),
    /// never by pitch-class set: the cost pads unequal sizes in chord order. The memo of this pure function is shared
    /// by every cache of the process (thread-safe), so a cost is computed once per process, not once per snapshot.
    int cost(const Chord& a, const Chord& b);

    /// The takes of `kind` over `source` leading into `target` (D7-D10), at most `kMaxVariationTakes`, preset-borrowed
    /// first (at most 3), duplicates and source-equal takes dropped (equal stored steps at every position). Empty
    /// exactly when `variationBlock` blocks the kind. With `sourceId`, the preset-borrowed takes are memoised as
    /// `takeCount` memoises them (the same contract on `sourceId`).
    std::vector<VariationTake> takes(const std::vector<ChordEvent>& source, const Chord& target, VariationKind kind,
                                     std::optional<int> sourceId = std::nullopt);

    /// `takes(source, target, kind).size()`, memoised by (`sourceId`, `kind`, `target`), the target left out for the
    /// kinds that never read it (New colour, Half time, Double time): `sourceId` must name the same chords for the
    /// cache's lifetime. Different ending's and New second half's preset-borrowed takes, which never read the
    /// target, are memoised by (`sourceId`, `kind`), so many targets of one source build them once.
    int takeCount(int sourceId, const std::vector<ChordEvent>& source, const Chord& target, VariationKind kind);

    struct Impl;  // opaque: the module's own functions share it

private:
    std::unique_ptr<Impl> impl_;
};

/// How many lists of takes the calling thread has generated so far: each New colour build (its five recipes and
/// smooth bass, wherever it is called from) and each list of any other kind. Availability (`variationBlock`) never
/// generates one (D19). Tests read it before and after.
std::uint64_t variationTakeGenerations() noexcept;

/// `VariationCache(key, false).takes(source, target, kind)`.
std::vector<VariationTake> variationTakes(const Key& key, const std::vector<ChordEvent>& source, const Chord& target,
                                          VariationKind kind);

/// The rule candidates of one slot ranked as D8 orders them, for tests: the pool recoloured to `level`, each chord
/// once, `prev` and `excluded` dropped, ordered by `step(prev, c) + key(c)` plus `pull(c, target)` when `target` is
/// given, then `cost(prev, c)` ascending, then pool order. `scores` (when given) receives each candidate's score.
std::vector<Chord> rankedVariationCandidates(const Key& key, const Chord& prev, ColourLevel level,
                                             const std::optional<Chord>& target, const std::optional<Chord>& excluded,
                                             std::vector<int>* scores = nullptr);

// --- In a document (D9, D11, D13, D14) ----------------------------------------------------------

/// The chords of section `sectionId` of `doc`, which must exist.
std::vector<ChordEvent> sectionChords(const Document& doc, int sectionId);

/// The chord a variation placed right after section `sectionId` leads into (D9): the first chord of the section after
/// it, or `doc.events[0]` when it is the last. `sectionId` must exist.
Chord variationTarget(const Document& doc, int sectionId);

/// A take laid out for the store (D11, D13): the stored steps and the positions whose stored step differs from the
/// source, ascending (the selection after a commit, the last the anchor).
struct VariationPlan {
    std::vector<VariationStoredStep> steps;
    std::vector<int> changed;
    double lengthFactor = 1.0;
};

/// `take` over the chords of section `sourceId` (which must exist). Cannot fail.
VariationPlan variationSteps(const Document& doc, int sourceId, const VariationTake& take);

/// The specs a placement of `plan` at document index `at` inserts, with their notes (D13), or `domainEnd` and no
/// specs when an inactive copied note would have no inactive offset left before the end of the note domain.
struct VariationNotes {
    std::vector<ChordSpec> specs;
    bool domainEnd = false;
};

/// D13: every note anchored to a source chord at a position without a harmonic change, from every track, inactive
/// ones included, as a `ChordNoteSpec` on the destination timeline: the chords of `doc` before index `at` followed by
/// the plan's lengths, each cumulative beat rounded once. An active note's offset becomes `min(floor(offset * f),
/// S' - 1)`, an inactive one's `max(llround(offset * f), S')`, every length `max(30, llround(length * f))`; pitch
/// and velocity are kept. `at` is where the first placed chord will sit: the source's end for an insert after it, the
/// variation's start for a retake. A domain failure returns, never throws (allocation failures still throw).
VariationNotes variationNotes(const Document& doc, int sourceId, int at, const VariationPlan& plan);

/// What the snapshot says about one section (D18): why each kind cannot apply to it now (`blocks`, in kind order,
/// empty when it can), and, for a variation, its record with the take count, the next take (1-based) and a reason.
struct VariationRecordSummary {
    VariationKind kind;
    int take;
    int takeCount;
    std::optional<int> next;
    int source;
    std::optional<std::string> reason;
};

bool operator==(const VariationRecordSummary& a, const VariationRecordSummary& b);

struct SectionVariationSummary {
    std::array<std::optional<std::string>, kNumVariationKinds> blocks;
    std::optional<VariationRecordSummary> record;
};

bool operator==(const SectionVariationSummary& a, const SectionVariationSummary& b);

/// D18 for section `sectionIndex` (a position in `doc.sections`), with `cache` built for `doc.projectKey`. The record,
/// in this order: pace (one take, no next, no reason, even with the source gone); source gone (no take, the reason
/// "the section it came from is gone"); blocked (no take, the block's reason); otherwise the take count of the
/// source as it is now leading into the chord after the variation, and next = (take + 1) mod count + 1.
SectionVariationSummary sectionVariationSummary(const Document& doc, int sectionIndex, VariationCache& cache);

/// `sectionVariationSummary` of every section of `doc`, in order, for one snapshot (D19): the sections' spans and
/// positions indexed once, each section's six blocks computed once and reused as the block of every record whose
/// source it is, and take counts from `cache` (one build per distinct key).
std::vector<SectionVariationSummary> sectionVariationSummaries(const Document& doc, VariationCache& cache);

/// The name of a new variation of `source` among `sections` (D14): "" for an automatic source name (the store then
/// makes the next "Section n"); otherwise the name without a trailing " N" (N 1..99, no leading zero, when something
/// is left), cut at a character boundary to leave room for " k", then " k", for the first k from 2 that no section
/// has.
std::string variationName(const std::vector<Section>& sections, const Section& source);

}  // namespace chordlab
