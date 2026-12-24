#pragma once

#include "chordlab/chord.h"
#include "chordlab/meter.h"

#include <array>
#include <cstdint>
#include <optional>
#include <string_view>
#include <utility>
#include <vector>

namespace chordlab {

struct Document;

/// The bass generator's patterns (tracks design D16, Q3): one note per chord lasting it (`Roots`); the sounding bass
/// on every pulse (`RootPulse`); the bass and the chord's structural fifth alternating on the pulses (`RootFifth`);
/// the bass and its octave alternating on the subdivisions (`Octaves`); the bass wherever the document's feel plays
/// a note of the bass's pitch class (`FollowFeel`); a walking line through the chord tones with a chromatic approach
/// to the next chord (`Walking`); the chord's tones, upward from the bass, cycling on the subdivisions (`Arpeggio`,
/// generators design G3); the bass, the fifth, the colour note and the octave on the pulses (`RootFifthSeventh`, G4);
/// a one-bar figure of the bass, the fifth, the octave and the colour note restated in every bar, one of 64 takes
/// (`Riff`, G5). `generateBass` says exactly what each writes. New enumerators go last: the names are the wire format,
/// the integers only index the name table.
enum class BassPattern { Roots, RootPulse, RootFifth, Octaves, FollowFeel, Walking, Arpeggio, RootFifthSeventh, Riff, KeepANote };

/// How many patterns there are: the enum's values are 0..kBassPatternCount - 1.
constexpr int kBassPatternCount = 10;

/// How many takes Riff has (generators design G5): a variation is reduced modulo this, 8 rhythms times 8 shapes.
constexpr int kRiffVariationCount = 64;

/// How many takes bass `pattern` has; `GenerateOptions::variation` is reduced modulo it (generate takes design K8,
/// K10, K11; the counts follow the bass takes plan's tables): Roots, RootPulse, RootFifth, Octaves, Arpeggio and
/// RootFifthSeventh have 8, FollowFeel has 4, Walking has 12, Riff has `kRiffVariationCount` (64), and Keep a note has 2. The one table
/// of bass take counts: the store, the JSON layer and the editor read it. A value outside the enum has 1.
constexpr int takeCount(BassPattern pattern) noexcept {
    switch (pattern) {
        case BassPattern::Roots:
        case BassPattern::RootPulse:
        case BassPattern::RootFifth:
        case BassPattern::Octaves:
        case BassPattern::Arpeggio:
        case BassPattern::RootFifthSeventh:
            return 8;
        case BassPattern::FollowFeel:
            return 4;
        case BassPattern::Walking:
            return 12;
        case BassPattern::Riff:
            return kRiffVariationCount;
        case BassPattern::KeepANote:
            return 2;
    }
    return 1;
}

/// Whether bass `pattern` has takes (reads `GenerateOptions::variation`): more than one.
constexpr bool hasTakes(BassPattern pattern) noexcept { return takeCount(pattern) > 1; }

/// The wire and menu name of a pattern: "roots", "rootPulse", "rootFifth", "octaves", "followFeel", "walking",
/// "arpeggio", "rootFifthSeventh", "riff" or "keepANote". The one table of pattern names: the `generateBass` command and its
/// refusal messages use it.
const char* bassPatternName(BassPattern pattern) noexcept;

/// The pattern named `name` exactly as `bassPatternName` spells it, or empty (case matters, no trimming).
std::optional<BassPattern> bassPatternFromName(std::string_view name) noexcept;

/// The register the sounding bass is placed in (D16): the octave 28 (E1) .. 39 (D#2), so every pitch class has
/// exactly one place in it.
constexpr int kBassLowest = 28;
constexpr int kBassHighest = 39;

/// The top of the range a walking line moves in, `kBassLowest`..`kWalkingHighest` (E1..E3).
constexpr int kWalkingHighest = 52;

/// The shortest hit the generator writes, in ticks: a grid hit gated shorter, or a feel hit shorter, is removed
/// (D16). Equal to `kMinTrackNoteTicks` (tracks.h), so every generated note is long enough for the track domain.
constexpr int kMinBassHitTicks = 30;

/// `pitch` moved by octaves to the lowest pitch of its pitch class in `kBassLowest`..`kBassHighest` (D16's `B`):
/// 60 (C4) is 36, 64 (E4) is 28, 67 (G4) is 31, 63 (D#4) is 39. Any `pitch` is accepted, negative ones included.
int placeBass(int pitch) noexcept;

/// The structural fifth of a chord of `type`, as semitones 0..11 above its root (D16): the perfect fifth (7) when the
/// type has one, else the interval the chord-tone structure letters as its fifth (`chordToneDegree`, symbol.h,
/// degree 4: the diminished fifth of dim, dim7 and m7b5, the augmented fifth of aug and augMaj7), else empty (a power
/// chord has one; sus chords keep their perfect fifth). Found by structure, not by interval order, so `7#11` takes its
/// perfect fifth and never its sharp eleventh (18, a tritone above the root). Reads `type.intervals` only, so a test
/// may pass a type of its own.
std::optional<int> structuralFifth(const ChordType& type);

/// The accent of a generated grid hit at `tick` of a chord starting at `chordStart` (D16, D22): 100 on the chord's
/// start or a bar start of the whole progression (bars counted from tick 0 in `meter`), 90 on any other pulse, 80
/// elsewhere (a subdivision). Absolute velocities, never scaled by the chord's. Shared by the bass and lead
/// generators. `meter` must satisfy `validMeter`.
int gridAccent(Meter meter, int chordStart, int tick) noexcept;

/// The bass generator's name for `gridAccent` (D16), kept as a forwarding wrapper.
int bassAccent(Meter meter, int chordStart, int tick) noexcept;

/// One generated hit, before a pitch is given to it: its absolute start tick, its length and its accent. Shared by
/// the bass and lead generators.
struct GridHit {
    int start;
    int length;
    int velocity;
};

constexpr bool operator==(const GridHit& a, const GridHit& b) noexcept {
    return a.start == b.start && a.length == b.length && a.velocity == b.velocity;
}

constexpr bool operator!=(const GridHit& a, const GridHit& b) noexcept {
    return !(a == b);
}

/// The bass generator's name for a hit (D16).
using BassHit = GridHit;

/// How a finalized hit's length follows from the gap to the next kept start (or the span's end): nine tenths of it,
/// integer division (`Gated`), or all of it (`FullGap`).
enum class HitGate { Gated, FullGap };

/// The common hit finalizer (D16, D22): turns the candidate `starts` of one chord ending at `end` into hits. `starts`
/// must be ascending and distinct, its first element the chord's start (the attack that always stays) and every
/// element below `end`; empty `starts`, or `end <= starts.front()`, gives no hits. Each hit's gap runs to the next
/// kept start, the last one's to `end`, and is first capped at `gapCap` when one is given (Motif's one-pulse cap,
/// D22); its length is that gap under `gate`. **Short hits:** while some hit would last under `kMinBassHitTicks`, the
/// earliest such hit is removed, except that when it is the first hit the hit after it is removed instead; the lengths
/// are recomputed after every removal, the capped length being the one tested. A lone first hit shorter than the
/// minimum is returned as it is (the bass behaviour; `omitShortLoneHit` is the lead's terminal rule). Velocities are
/// `gridAccent` with the chord starting at `starts.front()`. `meter` must satisfy `validMeter`; `gapCap`, when
/// given, must be at least 1.
std::vector<GridHit> finalizeHits(Meter meter, std::vector<int> starts, int end, HitGate gate,
                                  std::optional<int> gapCap = std::nullopt);

/// The candidate starts of a chord spanning [s, e) on a grid of `step` ticks: `s` plus the multiples of `step`
/// strictly inside the span (`gridPointsInside`: counted from tick 0 of the progression, so from its bar starts),
/// ascending and distinct; empty when `e <= s`. What `finalizeHits` takes for the grid patterns.
std::vector<int> gridStarts(int s, int e, int step);

/// The common hits of a chord spanning ticks [s, e) of the whole progression on a grid of `step` ticks (D16):
/// `finalizeHits(meter, gridStarts(s, e, step), e, fullGap ? FullGap : Gated)`. Each hit lasts nine tenths of the gap
/// to the next kept hit (integer division), the last gap ending at `e`; with `fullGap` the whole gap. **Short hits:**
/// while some hit would last under `kMinBassHitTicks`, the earliest such hit is removed, except that when it is the
/// first hit the hit after it is removed instead (the chord-start attack always stays); the lengths are recomputed
/// after every removal, so every hit lasts at least `kMinBassHitTicks` unless the span itself is too short for its one
/// hit (under 34 ticks, 30 with `fullGap`: that hit is returned short; a store's chords are never that short).
/// Velocities are `bassAccent`. Empty when `e <= s`. `[959, 1920)` on the 4/4 pulse is one hit (959, 864, 100);
/// `[0, 961)` is (0, 864, 100). `meter` must satisfy `validMeter` and `step` be at least 1.
std::vector<BassHit> bassGridHits(Meter meter, int s, int e, int step, bool fullGap);

/// One note the generator writes, already anchored (D3): it belongs to the chord `anchorEventId` and starts
/// `offsetTick` ticks after its canonical boundary (`chordBoundaryTicks`), inside it, lasting `lengthTicks` (at least
/// `kMinBassHitTicks`, never past the chord's end). No id: the store hands those out.
struct GeneratedNote {
    int anchorEventId;
    std::int32_t offsetTick;
    std::int32_t lengthTicks;
    int pitch;
    int velocity;
};

constexpr bool operator==(const GeneratedNote& a, const GeneratedNote& b) noexcept {
    return a.anchorEventId == b.anchorEventId && a.offsetTick == b.offsetTick && a.lengthTicks == b.lengthTicks &&
           a.pitch == b.pitch && a.velocity == b.velocity;
}

constexpr bool operator!=(const GeneratedNote& a, const GeneratedNote& b) noexcept {
    return !(a == b);
}

/// Riff's rhythm table (generators design G5): the bar-relative slots, eighths of a bar, of rhythm `index` 0..7, placed
/// by `motifSlotTick`. Every rhythm holds slot 0 and at least three slots, ascending within 0..7, and the eight are
/// distinct sets.
const std::vector<int>& riffRhythm(int index);

/// Riff's shape table (generators design G5): the four riff-tone index offsets of shape `index` 0..7; hit `k` of a
/// bar uses entry `k % 4`. Every shape starts at 0 (the bass) and uses offsets 0..3 only; the first three entries of
/// the eight shapes are pairwise distinct with 3 read as 1 (how three riff tones fold the fourth).
const std::array<int, 4>& riffShape(int index);

/// What a generate command says besides its pattern and scope (generators design G12).
struct GenerateOptions {
    /// The take of a take pattern, reduced modulo its take count by the generator; read by no other pattern.
    int variation = 0;
    /// Add sevenths (G2): a chord without a seventh or sixth of its own gains its colour note in the patterns G9 lists.
    bool sevenths = false;
};

/// One optional Keep a note override per section range, in strip order.
using KeptNotes = std::vector<std::optional<PitchClass>>;

/// A chord's colour note (generators design G1): the pitch class the seventh-playing patterns add, absolute (C = 0),
/// and whether the chord's own type holds it.
struct ColourTone {
    int pitchClass;
    bool own;
};

/// The colour note of `chord` heard in `projectKey` (generators design G1), the first of:
/// 1. the chord's own seventh: the smallest interval of its type whose `chordToneDegree` is 6 (dim7's diminished
///    seventh included), `own` true;
/// 2. its own sixth: the smallest interval below 12 whose `chordToneDegree` is 5 (6, m6, 6/9), `own` true;
/// 3. the tone of the chord scale lettered a seventh above the root: the pitch class in
///    `harmonicGuide(chord, projectKey).scaleMask` whose `name` starts with the letter six steps above the first
///    letter of the root's `name`, when it lies 9, 10 or 11 semitones above the root and its guide role over the
///    chord is not Avoid (with two such tones the larger interval wins), `own` false;
/// 4. the flat seventh, 10 semitones above the root, `own` false. No promise about its guide role: it may lie
///    outside the chord scale, and in keys with a doubly altered tone it may be an Avoid note.
/// `chord.type` must be non-null and `chord.root` in 0..11. Allocates (the guide's strings): not for the audio thread.
ColourTone colourTone(const Chord& chord, const Key& projectKey);

/// The bass notes `pattern` writes over the chords of `scopeEventIds` (tracks design D16), in progression order,
/// each chord's notes by start. An empty scope means every chord; ids no chord has are skipped and a repeat counts
/// once (the store refuses an unknown id before it calls this). Each chord is handled on its own, so a non-contiguous
/// scope works. Pure: it reads the document (chords, voicings, meter, feel, Loop, and for `Arpeggio`,
/// `RootFifthSeventh`, `Riff` and `Walking` the project key, through `colourTone` or the chord scale), never a track,
/// so the store can apply the result to a track of any role.
///
/// Common to every pattern: a chord spans its canonical boundaries [s, e) (`chordBoundaryTicks`, D3); `B`, the
/// sounding bass, is the chord's root under Contrary unless the voicing is manual (`contraryBass`, contrary
/// motion design D6). For manual voicings and in Off or Smooth it is the lowest note of `voicings(doc)` for the
/// chord. In all modes `B` is placed by `placeBass`, and every note is anchored to its chord. `above(B, pc)` is
/// `B + mod12(pc - B)`, the pitch of class `pc` in `B`..`B + 11`. The *bar-restart index* of a kept hit is 0 for the
/// chord's first hit and for a hit whose bar number (`start / barTicks(meter)`) differs from the previous hit's,
/// else the previous hit's index plus one. It is counted over the hits the pattern keeps (`bassGridHits`, or
/// `finalizeHits` for Riff), so a pruned bar-start candidate cannot skip the restart.
/// **Takes** (generate takes design K10, K11): the take `v` is `options.variation` reduced modulo
/// `takeCount(pattern)`, mathematically (a negative value included), from the pattern requested (before Follow feel's
/// fallback, which plays take 0 of `Roots`). Take 0 of every pattern is the pattern as described first below. In
/// the takes' rules, `bar`, `pulse` and `sub` are the meter's `barTicks`, `pulseTicks` and `subdivisionTicks`; the
/// *bar starts in the chord* are the multiples of `bar` strictly inside (s, e); the *bars of the chord* are the
/// multiples `b` of `bar` from `(s / bar) * bar` while `b < e`. A grid-based take's candidate starts are collected,
/// sorted ascending and deduplicated, then given to `finalizeHits` (gated unless the rule says otherwise, with the
/// rule's gap cap), so accents are `gridAccent` and the short-hit rule applies; Roots held (r0) and every Follow feel
/// take keep their own lengths and velocities, as their rules say. No hash, id or random number chooses a take.
/// - `Roots`: one note (s, e - s), `B`, velocity 100. 8 takes: rhythm `r = v % 4`, octave `o = v / 4`; every note
///   plays `P`, `B` with o 0 and `B + 12` with o 1. r0 held: the one note (s, e - s, P, 100), not `finalizeHits`.
///   r1 restruck every half bar: `s`, the bar starts in the chord, and for each bar `b` of the chord the tick
///   `m = b + ((bar / pulse) / 2) * pulse` when `m > b` and `s < m < e` (none in a meter of one pulse per bar); no
///   cap. r2 pushed: `s`, the bar starts in the chord, and for each bar `b` the tick `t = b + pulse + sub` (the "and"
///   of 2) when `t < b + bar` and `s < t < e`; no cap. r3 short hit with rest: `s` and the bar starts in the chord,
///   each gap capped at `pulse`. (4/4 C over [0, 3840): take 1 (0, 1728, 36, 100), (1920, 1728, 36, 90); take 2
///   (0, 1296, 36, 100), (1440, 2160, 36, 80); take 3 (0, 864, 36, 100).)
/// - `RootPulse`: `bassGridHits` on the pulse (`pulseTicks`), every hit `B`. 8 takes: rests `a = v % 2`, pickups
///   `p = (v / 2) % 2`, short `h = v / 4`. The starts are `gridStarts(s, e, pulse)`; with a 1, every one but `s`
///   whose pulse index in its bar, `(t % bar) / pulse`, is odd is dropped (4/4: beats 2 and 4); then, with p 1, for
///   every multiple `b` of `bar` with `s < b - sub` and `b <= e`, the pickup `b - sub` is added (one subdivision
///   before each bar line the chord reaches, its own end included). Gated, each gap capped at `sub` with h 1, else
///   uncapped. Every hit `B`.
/// - `RootFifth`: take 0 alternates `B` and `upper` on gated pulses, where `upper = above(B, root + fifth)` for the
///   chord's `structuralFifth` and `upper = B` without one. 8 takes (generate takes design K11): figure `f = v % 2`,
///   rhythm `r = (v / 2) % 2`, fifth below `l = v / 4`. With l 0 the pair `(R, F)` is `(B, upper)`. With l 1 it is
///   `(B, B)` when `upper == B`, `(B, upper - 12)` when `upper - 12 >= kBassLowest`, else `(B + 12, upper)`.
///   `O = R + 12` when `R + 12 <= kWalkingHighest`, else `R - 12`. f0 cycles `[R, F]`, f1 `[R, F, O, F]`, counted
///   from the chord's first kept hit across bar lines. r0 uses `bassGridHits` on the pulse, gated; r1 uses
///   `slotStarts(meter, s, e, {0, 3, 4, 7})` with `finalizeHits`, gated and uncapped.
/// - `Octaves`: take 0 is `bassGridHits` on the subdivision (`subdivisionTicks`); even hits `B`, odd hits `B + 12`,
///   counted from the chord's first kept hit. 8 takes (generate takes design K11): rhythm `y = v % 4`, short
///   `h = v / 4`; `L = B`, `H = B + 12`. y0 straight (take 0). y1 low-low-high: the same hits, `H` when the
///   chord-counted index `k % 3 == 2`, else `L`. y2 offbeat: candidates `s`, the bar starts in the chord and every
///   multiple of the subdivision strictly inside the span that is not a multiple of the pulse, sorted and
///   deduplicated; a kept hit at `s` or at a multiple of the bar plays `L`, every other `H` (by position, not by
///   index). y3 on the pulses:
///   `gridStarts(s, e, pulse)`, even `L`, odd `H`. Every hit is gated by `finalizeHits`; with h 1 each gap is capped
///   at half the subdivision (4/4: 240, so at most 216 ticks long), else uncapped.
/// - `FollowFeel`: the hits `rhythmHits` gives the chord with the document's feel and meter, its span, its voicing's
///   size, its velocity and its id; a hit's indices read the arpeggio list (`arpeggioNotes`, so Root First's order
///   and the upper octave count) under an arpeggio, else the voicing. A hit is kept when any of its pitches has `B`'s
///   pitch class (an arpeggio's copy above 127 does not play, so it does not count); it becomes one note at `B` with
///   the hit's raw start, end and velocity (no accents), clipped to the span; strum and humanise are ignored. Hits
///   under `kMinBassHitTicks` are dropped and rests are never bridged (the exception to the short-hit rule); no
///   qualifying hit means no note. 4 takes (generate takes design K11):
///   pulse only `q = v % 2`, octave `o = v / 2`. With q 1, keep only hits whose clipped start is a multiple of
///   `pulse`. With o 1, each kept note at `B` is followed by one at `B + 12` with the same start, length and velocity.
///   The store counts both voices toward every track limit (notes, onsets per beat, polyphony) and refuses the whole
///   write if any is exceeded. When the whole document's feel is over budget (`compile(doc).feelLimited`), every take
///   plays `Roots` take 0 in scope (the chords play as block chords). The store records the requested
///   `FollowFeel` take.
/// - `Walking`: `bassGridHits` on the pulse with `fullGap`; pulse accents. The first hit is `B`; in take 0 the line
///   starts going up and each following hit takes the nearest pitch strictly above the previous one (below, going
///   down) in `kBassLowest`..`kWalkingHighest` whose pitch class is a chord tone (`pitchClasses`); with none that way
///   it reverses and keeps the new direction. With `options.sevenths` on and a chord without a seventh or sixth of
///   its own (generators design G9), the pitch class of its colour note (`colourTone(chord, doc.projectKey)`) counts
///   as a chord tone too. With at least two hits and a next chord, the last hit is instead an approach to the next
///   chord's placed bass `N`: take 0 plays `N - 1`, or 29 when `N` is `kBassLowest` (28). The next
///   chord is the document's next chord, in the scope or not; after the last chord, the first chord when the
///   document's Loop (`progressionLoop`) is on, else none (the walk continues to the end). A one-hit chord plays `B`;
///   repeated pitches stay separate notes. 12 takes (generate takes design K11): start direction `d = v % 2` (0 up,
///   1 down), approach `a = (v / 2) % 3`, steps `t = v / 6`. a0 approaches as take 0, a1 plays `N + 1`, and a2
///   plays the perfect fifth of the next sounding bass: `N - 5` when that is at least `kBassLowest`, else `N + 7`.
///   t0 steps through the chord tones and added colour as above. t1 adds the chord scale
///   (`harmonicGuide(chord, doc.projectKey).scaleMask`, read once per chord) to the same set.
/// - `Arpeggio` (generators design G3): `bassGridHits` on the subdivision, gated; Octaves' hits and accents. The cycle
///   `P`: the pitch classes of the root, the third (`guideToneClasses(chord).first`: the structural third, else the 4
///   of a sus4, else the 2 of a sus2, else the root), the `structuralFifth` when the type has one, and the colour note
///   (`colourTone(chord, doc.projectKey)`) when the type has a seventh or sixth of its own or `options.sevenths` is on;
///   each placed at `above(B, pc)`, with `B` itself, duplicates removed, sorted ascending; when that leaves fewer than
///   four pitches `B + 12` is appended. A hit with bar-restart index `k` plays `P[k % |P|]`. So a triad plays B, third,
///   fifth, octave; a seventh chord B, third, fifth, seventh; a power chord B, fifth, octave; under an inversion the
///   root is one of the upper notes (C/E: 28 31 36 40). 8 takes (generate takes design K11): order `o = v % 4`,
///   rhythm `m = v / 4`; `n = |P|`; the hit with bar-restart index `k` plays `P[i]`: o0 up `i = k % n` (take 0); o1
///   down `j = k % n`, `i = j == 0 ? 0 : n - j` (B, then from the top down, so every bar starts on the bass); o2 up and
///   down `i = motifReflectIndex(n, 0, k)`; o3 broken `i = {0, 2, 1, 2}[k % 4]` (it never reads `P[3]`, so Add sevenths
///   does not change it over a root-position triad, where the colour note sorts last; over C/E it does: 28 35 31
///   35). m0 is the subdivision's `bassGridHits`; m1 mixed is `finalizeHits`, gated and uncapped, of `s` and the
///   ticks of slots 0, 2, 3, 6 and 7 of the eight a bar is divided into (as `motifSlotTick`; 4/4: 0, 960, 1440, 2880,
///   3360 in each bar).
/// - `RootFifthSeventh` (G4): `bassGridHits` on the pulse, gated; Root pulse's hits and accents. Take 0 cycles four
///   entries in order, keeping duplicates: `B`; `above(B, root + fifth)`, or `B` without a `structuralFifth`;
///   `above(B, colour)` with the colour note of `colourTone(chord, doc.projectKey)` for either value of
///   `options.sevenths`; `B + 12`.
///   8 takes (generate takes design K11): order `o = v % 4`, seventh below `l = v / 4`. With l 1, lower the placed
///   colour pitch by 12 when the result is at least `kBassLowest`; otherwise keep it. The orders of the entry
///   indices are o0 `{0, 1, 2, 3}`, o1 `{0, 3, 2, 1}`, o2 `{0, 1, 3, 2}`, o3 `{0, 2, 1, 3}`. A hit with
///   bar-restart index `k` plays the entry at position `k % 4` in its order. (Take 0: C/G 31 31 35 43, the fifth in
///   the bass repeating it; Cmaj7/B 35 43 35 47.)
/// - `Riff` (G5): take `v = variation mod 64` (mathematical), rhythm `riffRhythm(v % 8)`, shape `riffShape(v / 8)`. The
///   candidate starts are `s` plus every bar's `motifSlotTick` of the rhythm's slots strictly inside the span (bars
///   from `(s / bar) * bar`), sorted and deduplicated, as Motif's; the hits are `finalizeHits` of them, gated, with no
///   gap cap (a note lasts nine tenths of its gap to the next kept hit, or to `e` for the last one, however long) and a
///   lone short hit kept, as every bass pattern's. The riff tones, in this order, a duplicate of an earlier one
///   dropped: `B`; `above(B, root + fifth)` when the type has a `structuralFifth`; `B + 12`; `above(B, colour)` with
///   `colourTone(chord, doc.projectKey)` when the type has a seventh or sixth of its own or `options.sevenths` is on. A
///   hit with bar-restart index `k` plays the tone at `motifReflectIndex(n, 0, shape[k % 4])`, `n` the number of riff
///   tones, so every bar starts on `B`. (C, take 0: 36 36 48 36 on the pulses; C/G: tones 31 43, the fifth being the
///   bass; Cmaj7/B: tones 35 43 47, the colour being the bass.) No hash, id or random number: the same take over the
///   same chords writes the same notes.
/// Root-fifth's and Octaves' alternations stay counted from each chord's first hit, not restarted at bar lines.
/// `KeepANote` chooses one note per section (or uses its entry in `kept`) and rests on chords it grinds against.
/// It plays in E1..D#2, held on take 0 and with the gated Root pulse hits on take 1.
/// `Arpeggio`, `Walking` and `Riff` read `options.sevenths`. Every pattern reads `options.variation`. The store
/// refuses a negative variation and reduces every non-negative one modulo `takeCount(pattern)` (generate takes
/// design K8). Direct calls reduce negative variations mathematically as well. A later chord, feel or Loop change
/// does not regenerate the result. The document must satisfy the store's invariants (as for `compile`).
std::vector<GeneratedNote> generateBass(const Document& doc, BassPattern pattern,
                                        const std::vector<int>& scopeEventIds, GenerateOptions options = {},
                                        const KeptNotes& kept = {});

// --- the lead generator (tracks design D22) ------------------------------------------------------------------------

/// The lead generator's patterns (tracks design D22): one chord tone held over each chord (`HeldTone`); the chord's
/// third and seventh (or their stand-ins), one per half of the chord (`GuideTones`); the chord tones up and down on the
/// subdivisions (`Arpeggio`); a line stepping through the chord scale between chord tones on the pulses
/// (`Stepwise`); a short rhythmic and melodic figure restated around C5 in every bar, one of 64 takes (`Motif`, the
/// default); the voicing's top note an octave up wherever the document's feel plays its pitch class (`FollowFeel`);
/// the chord's colour note held over it (`ColourTone`, generators design G6); the chord tones starting down
/// (`ArpeggioDown`), up an octave and back (`ArpeggioUpDown`) or in a broken figure (`ArpeggioBroken`, all G7);
/// Motif's figures through the key's pentatonic, one of 64 takes (`PentatonicRiff`, G8).
/// `generateLead` says exactly what each writes. A separate enum from `BassPattern` on purpose: the two families are
/// offered and validated apart. New enumerators go last: the names are the wire format, the integers only index the
/// name table. (`LeadPattern::ColourTone` is a pattern; the struct `ColourTone` is the note `colourTone` names.)
enum class LeadPattern {
    HeldTone,
    GuideTones,
    Arpeggio,
    Stepwise,
    Motif,
    FollowFeel,
    ColourTone,
    ArpeggioDown,
    ArpeggioUpDown,
    ArpeggioBroken,
    PentatonicRiff,
    KeepANote
};

/// How many lead patterns there are: the enum's values are 0..kLeadPatternCount - 1.
constexpr int kLeadPatternCount = 12;

/// How many takes Motif has (D22), and Pentatonic riff (generators design G8): a variation is reduced modulo this,
/// 8 rhythms times 8 contours.
constexpr int kMotifVariationCount = 64;

/// How many takes lead `pattern` has; `GenerateOptions::variation` is reduced modulo it (generate takes design K8,
/// K10): `kMotifVariationCount` for Motif and PentatonicRiff, 2 for Keep a note, 1 for every other pattern.
constexpr int takeCount(LeadPattern pattern) noexcept {
    if (pattern == LeadPattern::KeepANote) return 2;
    return pattern == LeadPattern::Motif || pattern == LeadPattern::PentatonicRiff ? kMotifVariationCount : 1;
}

/// Whether lead `pattern` has takes (reads `GenerateOptions::variation`): more than one.
constexpr bool hasTakes(LeadPattern pattern) noexcept { return takeCount(pattern) > 1; }

/// Which pattern table a record of a generated take names (generate takes design K6): the bass patterns or the lead
/// patterns.
enum class GenerateFamily { Bass, Lead };

/// The wire name of a family, lowercase: "bass" or "lead".
const char* generateFamilyName(GenerateFamily family) noexcept;

/// The family named `name` exactly as `generateFamilyName` spells it, or empty (case matters, no trimming).
std::optional<GenerateFamily> generateFamilyFromName(std::string_view name) noexcept;

/// The wire and menu name of a lead pattern: "heldTone", "guideTones", "arpeggio", "stepwise", "motif", "followFeel",
/// "colourTone", "arpeggioDown", "arpeggioUpDown", "arpeggioBroken", "pentatonicRiff" or "keepANote". The one table of lead
/// pattern names: the `generateLead` command and its messages use it.
const char* leadPatternName(LeadPattern pattern) noexcept;

/// The lead pattern named `name` exactly as `leadPatternName` spells it, or empty (case matters, no trimming).
std::optional<LeadPattern> leadPatternFromName(std::string_view name) noexcept;

/// The inclusive register every generated lead pitch lies in (D22): C4 (60) .. C6 (84).
constexpr int kLeadLowest = 60;
constexpr int kLeadHighest = 84;

/// The pitch a lead line starts from (D22): the previous pitch at progression tick 0, C5. Loop never changes it. Also
/// the pitch every Motif fragment's base is taken nearest to.
constexpr int kLeadSeed = 72;

/// How far above the voicing's top note Follow feel plays (one octave): a note in unison with the chord's top note,
/// starting with it, would be merged into it by playback (`compilePlayback`) and never heard. Voicings top out at 114
/// without moved notes or a progression octave above 0, and can reach 127 with them; where the top note an octave up
/// would pass 127, the line plays the highest of the chord's notes that fits an octave up, or, when none does, the top
/// note an octave down (move a note design M15). A voicing's notes are of distinct pitch classes, so neither is a note
/// of the chord.
constexpr int kFollowFeelOctave = 12;

/// The member of `candidates` nearest `pitch` (D22's `nearest`): the smallest `abs(candidate - pitch)`, an equal
/// distance going to the higher pitch. `candidates` need not be sorted but must not be empty.
int nearestPitch(const std::vector<int>& candidates, int pitch);

/// The two structural pitch classes Guide tones plays over `chord` (D22), absolute (C = 0), `A` first:
/// - `A`, a structural third: the smallest interval of the type whose `chordToneDegree` is 2; without one the
///   interval 5 when the type lists it (sus4, 7sus4), else the interval 2 (sus2), else the root (a power chord).
/// - `B`, a structural seventh: the smallest interval whose `chordToneDegree` is 6 (dim7's diminished seventh
///   included); without one the `structuralFifth`; without either the root; failing that (each of these equal to
///   `A`) the lowest absolute pitch class of the chord other than `A`. A candidate equal to `A` is passed over.
/// `B` is empty when the chord has no second pitch class. Reads `chord.type->intervals` only, so a test may pass a
/// type of its own; `chord.type` must be non-null.
std::pair<int, std::optional<int>> guideToneClasses(const Chord& chord);

/// The tick at which Guide tones moves from `A` to `B` in a chord spanning [s, e) (D22): among the absolute pulse
/// ticks `t` of `meter` strictly inside the span with `t - s >= 30` and `e - t >= 30`, the one minimizing
/// `abs(2t - s - e)`, a tie going to the later tick; empty when there is none. 4/4 [0, 3840): 1920; 7/8 [0, 3360):
/// 1920 (1440 and 1920 tie); 3/4 [0, 2880): 1920. `meter` must satisfy `validMeter`.
std::optional<int> guideToneSplit(Meter meter, int s, int e);

/// The lead side's terminal rule (D22): `hits` without its one hit when it is a lone hit still shorter than
/// `kMinBassHitTicks` (never lengthened past the span); any other `hits` unchanged. With it, gated spans under 34
/// ticks and full-duration spans under 30 emit nothing.
std::vector<GridHit> omitShortLoneHit(std::vector<GridHit> hits);

/// The lead's gated grid hits of a chord spanning [s, e) on a grid of `step` ticks (Arpeggio and Stepwise on the
/// subdivision, D22): `omitShortLoneHit(finalizeHits(meter, gridStarts(s, e, step), e, Gated))`. 4/4 subdivision:
/// [0, 33) none, [0, 34) one hit (0, 30, 100). `meter` must satisfy `validMeter`, `step` be at least 1.
std::vector<GridHit> leadGridHits(Meter meter, int s, int e, int step);

/// The lead's one full-duration hit over [s, e) (Held tone, and Guide tones without a split, D22):
/// `omitShortLoneHit(finalizeHits(meter, {s}, e, FullGap))`, so (s, e - s, 100), or none when the span is shorter than
/// `kMinBassHitTicks` or empty: [0, 29) none, [0, 30) (0, 30, 100). `meter` must satisfy `validMeter`.
std::vector<GridHit> leadSpanHit(Meter meter, int s, int e);

/// Motif's rhythm table (D22): the bar-relative slots, eighths of a bar, of rhythm `index` 0..7. Index 6 has three
/// slots, index 7 five, the others four.
const std::vector<int>& motifRhythm(int index);

/// Motif's contour table (D22): the four chord-tone index offsets, from the fragment's base, of contour `index`
/// 0..7, used by hit `k` of a fragment as entry `k % 4`.
const std::array<int, 4>& motifContour(int index);

/// The tick at which Motif's rhythm slot `slot` (0..7) falls in the bar starting at `barStart` (D22):
/// `barStart + floor(slot * M / 8) * subdivisionTicks(meter)`, `M = barTicks(meter) / subdivisionTicks(meter)`.
/// 4/4: slot j at 480j; 6/8: slots 0, 2, 4, 6 at 0, 480, 1440, 1920; 7/8: at 0, 720, 1680, 2400. `meter` must
/// satisfy `validMeter`.
int motifSlotTick(Meter meter, int barStart, int slot);

/// Motif's reflected chord-tone index (D22): the index `base + offset` folded back at both ends of an `n`-tone
/// list, `period = 2(n - 1)`, `r = (base + offset) mod period` (mathematical), `r < n ? r : period - r`; 0 when
/// `n` is 1. `n` must be at least 1.
int motifReflectIndex(int n, int base, int offset) noexcept;

/// The lead line `pattern` writes over the chords of `scopeEventIds` (tracks design D22), in progression order, each
/// chord's notes by start, anchored to their chords. An empty scope means every chord; ids no chord has are skipped
/// and a repeat counts once (the store refuses an unknown id before it calls this). Pure: it reads the document
/// (chords, key, meter, feel, and for Follow feel the voicings), never a track, so existing track notes never change
/// it and the store can apply it to a track of any role.
///
/// **Continuity.** One line is generated over the whole progression and then filtered by ownership: out-of-scope
/// chords advance the previous pitch and Stepwise's direction exactly as if their notes were kept, so a
/// non-contiguous scope never restarts the line. The previous pitch starts at `kLeadSeed` (72) and becomes each
/// emitted note's pitch; a silent chord leaves it. Held tone, Guide tones, the four arpeggios, Stepwise and Colour
/// tone read it; Motif, Pentatonic riff and Follow feel do not (their notes for a chord never depend on earlier
/// chords), except that Follow feel's over-budget fallback, Held tone, does. Loop changes nothing (no approach to the
/// first chord).
///
/// **Two rules replace D22's text** (decided 2026-11-16, after a probe on ordinary loops showed D22's Motif ratcheting
/// to an edge of the register and its Follow feel following fifths low): every Motif fragment's base is the member of
/// its tone list (T, or T' with `options.sevenths` on) nearest `kLeadSeed`, not nearest the previous note; Follow feel
/// plays the voicing's top note `kFollowFeelOctave` up, not its pitch class nearest the previous note (a review then
/// showed that a 72..83 placement doubled the top note in unison, which playback merges into the chord's note, so the
/// line could not be heard).
///
/// **Pitches.** Every pitch of every pattern but Follow feel lies in `kLeadLowest`..`kLeadHighest`; Follow feel's may
/// leave it (its fallback, Held tone, does not). For each chord, from `harmonicGuide(chord,
/// doc.projectKey)`: `T`, the pitches whose role is Root or ChordTone; `S`, the pitches whose class is in the chord
/// scale (`scaleMask`) and whose role is not Outside. `T'` (generators design G7, G9): `T` plus, when
/// `options.sevenths` is on and the chord's type has no seventh or sixth of its own (`colourTone(chord,
/// doc.projectKey).own` false), the register's pitches of the colour note's class; ascending, distinct; with the
/// switch off it is `T`. `nearest` is `nearestPitch`. Only Follow feel reads `voicings(doc)`, so inversion, octave and
/// the voice-leading mode change no other pattern.
///
/// **Timing.** A chord spans its canonical boundaries [s, e) (`chordBoundaryTicks`); no note passes `e`. Grid hits
/// are `finalizeHits` (nine-tenths gate, the short-hit pruning, `gridAccent` velocities) with the lead's terminal
/// rule (`omitShortLoneHit`); pitches are assigned after pruning; repeated pitches stay separate notes.
/// - `HeldTone`: (s, e - s, nearest(T, previous), 100).
/// - `GuideTones`: `guideToneClasses` A and B and `guideToneSplit` t; with `options.sevenths` on and a chord whose type
///   has no seventh or sixth of its own, B is the colour note's class (`colourTone(chord, doc.projectKey)`, G9) when
///   it differs from A (C: E and B, not E and G); every other case keeps `guideToneClasses`' B (C6: E and G). With a
///   split, of every ordered pair (a, b) in the register with one pitch of each class, in either order (pairs more
///   than 7 semitones apart discarded when any pair is within 7), the least by (|a - previous|, |b - a|, -a, -b):
///   (s, t - s, a, 100) and (t, e - t, b, accent(t)). Without a split, one full-span note at velocity 100 nearest the
///   previous pitch among the pitches of classes A and B; without a B, of class A.
/// - `Arpeggio`: `leadGridHits` on the subdivision. The first pitch is nearest(T', previous); the direction starts up
///   at every chord; each later hit takes the nearest member of T' strictly beyond the last pitch that way, reversing
///   (and keeping the new direction) at an edge, repeating the pitch when neither way has one.
/// - `Stepwise`: the same hits. The structural hits (the first, and every other one on an absolute pulse) take
///   nearest(T, previous), then Arpeggio's step with one direction for the whole progression (starting up, never
///   reset by a new chord). A hit between structural (ta, a) and (tb, b) takes the member of S strictly between a and
///   b minimizing |p(tb - ta) - (a(tb - t) + b(t - ta))|, a tie going to the pitch nearer b, else repeats a; a hit
///   after the chord's last structural hit repeats it. Then each Avoid pitch is kept only when its velocity is 80, its
///   length at most 480, it has a provisional neighbour before and after in the chord, both non-Avoid, and both moves
///   go the same way by one or two semitones; otherwise it becomes its preceding structural pitch.
/// - `Motif`: take v = variation mod 64, rhythm `motifRhythm(v % 8)`, contour `motifContour(v / 8)`. A chord's starts
///   are s plus every bar's `motifSlotTick`s strictly inside it, deduplicated, finalized with the gated length capped
///   at one pulse. Grouped by bar, each chord/bar fragment's base is nearest(T', `kLeadSeed`) (replacing D22's
///   nearest(T, previous)); hit k of the fragment plays T'[`motifReflectIndex`(|T'|, index of base, contour[k % 4])]
///   (T' is T with the switch off, G9: Dm in C major, take 0, plays 74 77 81 77 off and 72 74 77 74 on). No hash, id
///   or random number is involved, and no state from earlier fragments.
/// - `FollowFeel`: when the document's feel is over budget (`feelPerforms` and `compile(doc).feelLimited`) the whole
///   document is generated as `HeldTone`, then filtered. Otherwise each chord's `rhythmHits` (the feel, meter, span,
///   voicing size, chord velocity and id; indices through `arpeggioNotes` under an arpeggio, else the voicing) is kept
///   where a hit plays the pitch class of the voicing's top note (an arpeggio's copy above 127 does not play), clipped
///   to the span and dropped under `kMinBassHitTicks`, at the raw start, end and velocity, at the voicing's top note +
///   `kFollowFeelOctave` (replacing D22's nearest-previous placement; see `kFollowFeelOctave` for a top note above
///   115); one note per hit, strum and humanise ignored; no qualifying hit means silence.
/// - `ColourTone` (generators design G6): `leadSpanHit`, the pitch nearest(the register's pitches of the class of
///   `colourTone(chord, doc.projectKey)`, previous), velocity 100: the colour note always, whatever `options.sevenths`
///   says. (C -> G from 72: 71 then 77, F's 65 and 77 tying at 6 from 71 and the tie going up.)
/// - `ArpeggioDown` (G7): `Arpeggio` with the direction starting down at every chord.
/// - `ArpeggioUpDown` (G7): `leadGridHits` on the subdivision; `p0` = nearest(T', previous). When `p0 + 12` is at most
///   `kLeadHighest` the window `W` is the members of T' in [p0, p0 + 12] and the direction starts up; otherwise `W` is
///   the members in [p0 - 12, p0] and it starts down. The first hit plays `p0`, each later hit Arpeggio's step through
///   `W` (turning at its ends).
/// - `ArpeggioBroken` (G7): the same hits and `p0`; `m` is the number of distinct pitch classes of T'; `up` the members
///   of T' in [p0, p0 + 11], ascending. When `up` holds `m` pitches (every chord note fits above the start inside the
///   register) `W` is `up`; otherwise `W` is the members in [p0 - 11, p0], descending, which is then complete. With
///   `n = |W|`, hit `k` of the chord (counted from each chord's first hit, not restarted at bar lines) plays
///   `W[order[k % 4]]`, `order = {0, min(2, n - 1), min(1, n - 1), n - 1}`: the window's first, third, second and last
///   note. When the figure starts on the root and runs upward that reads 1-5-3-5 on a triad and 1-5-3-7 on a seventh
///   chord; from another chord tone, or running downward, the same order picks other degrees. (Db in C major from 72:
///   73 80 77 80, the three notes fitting below 84 though an octave above 73 does not.)
/// - `PentatonicRiff` (G8): Motif's take, rhythm, contour, starts, hits (the one-pulse cap, `omitShortLoneHit`) and
///   fragments, through another list. The key's pentatonic: with `scale = scalePitchClasses(tonic, mode)` in degree
///   order, its degrees 0, 1, 2, 4, 5 when `scale[2]` lies 4 semitones above the tonic, else its degrees 0, 2, 3, 4, 6
///   (C major: C D E G A; A minor: A C D E G; B Locrian: B D E F A; A harmonic minor: A C D E G#). `P`: the register's
///   pitches whose class is in the key's pentatonic and whose guide role over the chord is Root, ChordTone or Tension,
///   ascending (from the roles, not the chord scale: over E7 in C major G is a Tension and in `P`). Each fragment's
///   base is the member of `P` whose role is Root or ChordTone nearest `kLeadSeed`; hit k plays
///   P[`motifReflectIndex`(|P|, index of base, contour[k % 4])]. A chord with no Root or ChordTone in `P` (Db in
///   C major) is generated exactly as Motif generates it with `options.sevenths` off (T, never T'): the one place
///   this pattern leaves the key. `options.sevenths` never changes this pattern.
/// - `KeepANote` chooses one note per section (or uses its entry in `kept`) and rests on chords it grinds against.
///   It plays in C#5..C6, held on take 0 and with gated pulse hits on take 1.
/// `options.variation` is read by Motif, Pentatonic riff and Keep a note (the store refuses a negative one and reduces every
/// non-negative one modulo `takeCount(pattern)`, generate takes design K8; a negative value is reduced mathematically
/// here); `options.sevenths` is read by the four arpeggios and Motif,
/// through T', and by Guide tones. The result is baked: a later harmony, key, meter, feel, Loop or role change does not
/// regenerate it. The document must satisfy the store's invariants (as for `compile`).
std::vector<GeneratedNote> generateLead(const Document& doc, LeadPattern pattern,
                                        const std::vector<int>& scopeEventIds, GenerateOptions options = {},
                                        const KeptNotes& kept = {});

}  // namespace chordlab
