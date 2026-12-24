#include "chordlab/generate.h"

#include "chordlab/compiler.h"
#include "chordlab/document.h"
#include "chordlab/feel.h"
#include "chordlab/guide.h"
#include "chordlab/keep_note.h"
#include "chordlab/scale.h"
#include "chordlab/symbol.h"
#include "chordlab/tracks.h"
#include "chordlab/voice_leading.h"

#include <algorithm>
#include <array>
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <optional>
#include <utility>
#include <vector>

namespace chordlab {

static_assert(kMinBassHitTicks == kMinTrackNoteTicks, "every generated note fits the track domain's shortest note");
static_assert(kBassHighest - kBassLowest == 11, "the bass register holds each pitch class exactly once");
static_assert(static_cast<int>(BassPattern::KeepANote) == kBassPatternCount - 1,
              "the name table covers the enum");
static_assert(static_cast<int>(LeadPattern::KeepANote) == kLeadPatternCount - 1,
              "the lead name table covers the enum");
static_assert(kLeadLowest <= kLeadSeed && kLeadSeed <= kLeadHighest, "the seed lies in the lead register");
static_assert(kLeadHighest - kLeadLowest >= 11, "the lead register holds every pitch class");

namespace {

constexpr const char* kPatternNames[] = {"roots",   "rootPulse", "rootFifth",        "octaves", "followFeel",
                                         "walking", "arpeggio",  "rootFifthSeventh", "riff", "keepANote"};
static_assert(sizeof(kPatternNames) / sizeof(kPatternNames[0]) == static_cast<std::size_t>(kBassPatternCount),
              "one name per pattern");

constexpr const char* kLeadPatternNames[] = {"heldTone",       "guideTones",     "arpeggio",       "stepwise",
                                             "motif",          "followFeel",     "colourTone",     "arpeggioDown",
                                             "arpeggioUpDown", "arpeggioBroken", "pentatonicRiff", "keepANote"};
static_assert(sizeof(kLeadPatternNames) / sizeof(kLeadPatternNames[0]) == static_cast<std::size_t>(kLeadPatternCount),
              "one name per lead pattern");

/// Motif's contour table (D22), indexed by `variation / 8`.
constexpr std::array<std::array<int, 4>, 8> kMotifContours{{
    {{0, 1, 2, 1}},
    {{0, -1, -2, -1}},
    {{0, 1, 0, -1}},
    {{0, 2, 1, 0}},
    {{0, -1, 1, 0}},
    {{0, 0, 1, 0}},
    {{0, 1, -1, 0}},
    {{0, 2, 0, 1}},
}};

/// Riff's shape table (generators design G5), indexed by `variation / 8`. Starting values, offered for listening
/// (generators plan, clarification 6); `riffShape` states what any replacement must keep.
constexpr std::array<std::array<int, 4>, 8> kRiffShapes{{
    {{0, 0, 2, 0}},
    {{0, 1, 0, 1}},
    {{0, 2, 1, 0}},
    {{0, 0, 0, 0}},
    {{0, 1, 2, 1}},
    {{0, 2, 0, 3}},
    {{0, 0, 1, 0}},
    {{0, 2, 2, 3}},
}};

/// Root-fifth-seventh's orders (generate takes design K11), indexed by `take % 4`. Each order indexes the entries
/// bass, structural fifth, colour note, octave in that order.
constexpr std::array<std::array<std::size_t, 4>, 4> kRootFifthSeventhOrders{{
    {{0, 1, 2, 3}},
    {{0, 3, 2, 1}},
    {{0, 1, 3, 2}},
    {{0, 2, 1, 3}},
}};

/// The longest gated length an Avoid passing note of Stepwise may have (D22).
constexpr int kLongestPassingNote = 480;

/// The accent velocities of D16 (absolute, not scaled by the chord's velocity).
constexpr int kAccentStrong = 100;
constexpr int kAccentPulse = 90;
constexpr int kAccentOther = 80;

/// The pitch a walking line approaches a next bass `next` with: a semitone below, or above when below would leave
/// the register (`next` is the lowest bass, 28: 29).
constexpr int kApproachFromAbove = kBassLowest + 1;

int mod12(int value) noexcept {
    return ((value % 12) + 12) % 12;
}

/// The notes of one chord, collected by the patterns.
struct ChordNotes {
    int eventId;
    int start;  // the chord's boundary: offsets are taken from it
    std::vector<GeneratedNote>& out;

    void add(int tick, int length, int pitch, int velocity) const {
        assert(tick >= start && length >= kMinBassHitTicks);
        out.push_back(GeneratedNote{eventId, static_cast<std::int32_t>(tick - start), static_cast<std::int32_t>(length),
                                    pitch, velocity});
    }
};

/// The next walking pitch after `from` in direction `direction` (+1 up, -1 down): the nearest pitch strictly beyond
/// `from` that way in kBassLowest..kWalkingHighest whose pitch class is set in `tones`. With none that way the line
/// reverses (`direction` flips and stays flipped) and takes the nearest the other way; with none at all (never with a
/// chord of two or more pitch classes over this range) it repeats `from`.
int walkStep(int from, int& direction, unsigned tones) {
    for (int attempt = 0; attempt < 2; ++attempt) {
        for (int p = from + direction; p >= kBassLowest && p <= kWalkingHighest; p += direction) {
            if ((tones & (1u << mod12(p))) != 0) {
                return p;
            }
        }
        direction = -direction;
    }
    return from;  // both ways empty: two flips left the direction as it was
}

/// Walking's approach to the next sounding bass (generate takes design K11): semitone below (above at the floor),
/// semitone above, or the perfect fifth of `next`, placed below when it fits and above otherwise.
int walkingApproach(int next, int approach) noexcept {
    switch (approach) {
        case 0: return next == kBassLowest ? kApproachFromAbove : next - 1;
        case 1: return next + 1;
        default: return next - 5 >= kBassLowest ? next - 5 : next + 7;
    }
}

/// `above(B, pc)` (generators design G3, G4): the pitch of class `pc` in `bass`..`bass + 11`.
int above(int bass, int pc) noexcept {
    return bass + mod12(pc - bass);
}

/// The bar-restart index of every hit of `hits` (one chord's kept hits, ascending): 0 for the first hit and for a hit
/// whose bar number differs from the previous hit's, else the previous index plus one. Keyed to the bars of kept hits,
/// never to bar-start ticks, so a pruned bar-start candidate still restarts the count at the next kept hit.
std::vector<std::size_t> barRestartIndices(const std::vector<GridHit>& hits, int bar) {
    std::vector<std::size_t> indices;
    indices.reserve(hits.size());
    for (std::size_t k = 0; k < hits.size(); ++k) {
        const bool restart = k == 0 || hits[k].start / bar != hits[k - 1].start / bar;
        indices.push_back(restart ? 0 : indices.back() + 1);
    }
    return indices;
}

/// Whether `chord` plays its colour note in the patterns that add it on request (generators design G2, G9): its type
/// has a seventh or sixth of its own (`colour.own`), or the command's `sevenths` is on.
bool usesColour(const ColourTone& colour, const GenerateOptions& options) noexcept {
    return colour.own || options.sevenths;
}

/// Arpeggio's cycle over a chord whose sounding bass is `bass` (generators design G3): root, third (or its stand-in),
/// structural fifth and, when used, the colour note, each placed above `bass`, with `bass` itself; deduplicated, sorted
/// ascending, and `bass + 12` appended when fewer than four pitches remain.
std::vector<int> arpeggioCycle(const Chord& chord, int bass, const Key& key, const GenerateOptions& options) {
    std::vector<int> cycle{bass, above(bass, chord.root), above(bass, guideToneClasses(chord).first)};
    if (const std::optional<int> fifth = structuralFifth(*chord.type)) {
        cycle.push_back(above(bass, chord.root + *fifth));
    }
    const ColourTone colour = colourTone(chord, key);
    if (usesColour(colour, options)) {
        cycle.push_back(above(bass, colour.pitchClass));
    }
    std::sort(cycle.begin(), cycle.end());
    cycle.erase(std::unique(cycle.begin(), cycle.end()), cycle.end());
    if (cycle.size() < 4) {
        cycle.push_back(bass + 12);
    }
    return cycle;
}

/// The candidate starts of a slot-table pattern over a chord spanning [s, e) (Motif, D22; Riff, generators design G5):
/// `s` plus every bar's `motifSlotTick` of `slots` strictly inside the span, bars counted from `(s / bar) * bar` so
/// the bar phase of the whole progression is kept; sorted and deduplicated (a meter with few subdivisions can put two
/// slots on one tick). What `finalizeHits` takes.
std::vector<int> slotStarts(Meter meter, int s, int e, const std::vector<int>& slots) {
    const int bar = barTicks(meter);
    std::vector<int> starts{s};
    for (int b = (s / bar) * bar; b < e; b += bar) {
        for (int slot : slots) {
            const int t = motifSlotTick(meter, b, slot);
            if (t > s && t < e) {
                starts.push_back(t);
            }
        }
    }
    std::sort(starts.begin(), starts.end());
    starts.erase(std::unique(starts.begin(), starts.end()), starts.end());
    return starts;
}

/// `variation` reduced modulo `count`, mathematically, into 0..count - 1 (generate takes design K10; bass takes plan,
/// "Common"): `variation % count`, plus `count` when that is negative, so neither negating `INT_MIN` nor adding `count`
/// to `INT_MAX` can overflow. `count` must be at least 1.
int reducedTake(int variation, int count) noexcept {
    assert(count >= 1);
    int take = variation % count;
    if (take < 0) {
        take += count;
    }
    return take;
}

/// `starts` sorted ascending with repeats dropped: candidate starts as `finalizeHits` takes them (bass takes plan,
/// "Candidates").
std::vector<int> sortedDistinct(std::vector<int> starts) {
    std::sort(starts.begin(), starts.end());
    starts.erase(std::unique(starts.begin(), starts.end()), starts.end());
    return starts;
}

/// The bars of a chord spanning [s, e) (bass takes plan, "Common"): the multiples `b` of `bar` from `(s / bar) * bar`
/// while `b < e`, so the first may start before `s`.
std::vector<int> barsOfChord(int s, int e, int bar) {
    std::vector<int> bars;
    for (int b = (s / bar) * bar; b < e; b += bar) {
        bars.push_back(b);
    }
    return bars;
}

/// The bar starts in a chord spanning [s, e) (bass takes plan, "Common"): the multiples of `bar` strictly inside the
/// span, ascending.
std::vector<int> barStartsIn(int s, int e, int bar) {
    return gridPointsInside(s, e, bar);
}

/// Roots r1's tick in the bar starting at `bar` (generate takes design K11; bass takes plan, Roots): after half the
/// bar's pulses, rounded down, `bar + ((barTicks / pulse) / 2) * pulse`. Equal to `bar` in a meter of one pulse per
/// bar (1/4, 1/2), where r1 adds nothing.
int halfBarTick(Meter meter, int bar) noexcept {
    const int pulse = pulseTicks(meter);
    return bar + ((barTicks(meter) / pulse) / 2) * pulse;
}

/// Roots r2's tick in the bar starting at `bar` (generate takes design K11; bass takes plan, Roots): the "and" of 2,
/// one pulse and one subdivision past the bar start, in every meter. Past the bar's end in a meter of one pulse per
/// bar, where r2 adds nothing.
int pushedTick(Meter meter, int bar) noexcept {
    return bar + pulseTicks(meter) + subdivisionTicks(meter);
}

/// Roots' candidate starts for rhythm `rhythm` (1 restruck every half bar, 2 pushed, 3 short hit with rest) over a
/// chord spanning [s, e) (generate takes design K11; bass takes plan, Roots): `s` and the bar starts in the chord;
/// with r1, for each bar `b` of the chord, `halfBarTick(meter, b)` when it lies past `b` and strictly inside the span;
/// with r2, `pushedTick(meter, b)` when it lies before the next bar start and strictly inside the span. Sorted and
/// deduplicated. Rhythm 0, the held note, takes no starts.
std::vector<int> rootsStarts(Meter meter, int s, int e, int rhythm) {
    assert(rhythm >= 1 && rhythm <= 3);
    const int bar = barTicks(meter);
    std::vector<int> starts{s};
    for (int t : barStartsIn(s, e, bar)) {
        starts.push_back(t);
    }
    for (int b : barsOfChord(s, e, bar)) {
        if (rhythm == 1) {
            const int m = halfBarTick(meter, b);
            if (m > b && m > s && m < e) {
                starts.push_back(m);
            }
        } else if (rhythm == 2) {
            const int t = pushedTick(meter, b);
            if (t < b + bar && t > s && t < e) {
                starts.push_back(t);
            }
        }
    }
    return sortedDistinct(std::move(starts));
}

/// Root pulse's candidate starts over a chord spanning [s, e) (generate takes design K11; bass takes plan, Root
/// pulse): `gridStarts(s, e, pulse)`; with `rests`, every one but `s` whose pulse index in its bar,
/// `(t % bar) / pulse`, is odd is dropped (4/4: beats 2 and 4; 6/8: the second dotted quarter); then, with `pickups`,
/// for every multiple `b` of `bar` with `s < b - sub` and `b <= e`, the pickup `b - sub` is added (one subdivision
/// before each bar line the chord reaches, its own end included; never dropped by `rests`). Sorted and deduplicated.
std::vector<int> rootPulseStarts(Meter meter, int s, int e, bool rests, bool pickups) {
    const int bar = barTicks(meter);
    const int pulse = pulseTicks(meter);
    const int sub = subdivisionTicks(meter);
    std::vector<int> starts;
    for (int t : gridStarts(s, e, pulse)) {
        if (rests && t != s && ((t % bar) / pulse) % 2 == 1) {
            continue;
        }
        starts.push_back(t);
    }
    if (pickups) {
        // Every b <= s has b - sub < s, so the bar lines past s are all there is to look at.
        for (int b = (s / bar + 1) * bar; b <= e; b += bar) {
            if (s < b - sub) {
                starts.push_back(b - sub);
            }
        }
    }
    return sortedDistinct(std::move(starts));
}

/// Octaves' offbeat candidate starts (generate takes design K11; bass takes plan, Octaves y2) over a chord spanning
/// [s, e): `s`, the bar starts in the chord, and every multiple of `subdivision` strictly inside the span that is not a
/// multiple of `pulse`. Sorted and deduplicated.
std::vector<int> octavesOffbeatStarts(int s, int e, int bar, int pulse, int subdivision) {
    std::vector<int> starts{s};
    for (int t : barStartsIn(s, e, bar)) {
        starts.push_back(t);
    }
    for (int t : gridPointsInside(s, e, subdivision)) {
        if (t % pulse != 0) {
            starts.push_back(t);
        }
    }
    return sortedDistinct(std::move(starts));
}

/// Follow feel, bass and lead: whether `hit` sounds a note of `pitchClass`, its notes read as indices into `list`
/// (`arpeggioNotes`, or the voicing). An entry above 127, an arpeggio's upper copy that `performDocument` drops, does
/// not sound.
bool hitSounds(const Hit& hit, const std::vector<int>& list, int pitchClass) {
    return std::any_of(hit.notes.begin(), hit.notes.end(), [&](int index) {
        if (index < 0 || static_cast<std::size_t>(index) >= list.size()) {
            return false;
        }
        const int pitch = list[static_cast<std::size_t>(index)];
        return pitch <= 127 && mod12(pitch) == pitchClass;
    });
}

/// Riff's tones over a chord whose sounding bass is `bass` (generators design G5), in this order, a duplicate of an
/// earlier one dropped: `bass`; the structural fifth above it when the type has one; `bass + 12`; the colour note
/// above it when used. Not sorted: the order is what the shapes index.
std::vector<int> riffTones(const Chord& chord, int bass, const Key& key, const GenerateOptions& options) {
    std::vector<int> tones{bass};
    const auto add = [&tones](int pitch) {
        if (std::find(tones.begin(), tones.end(), pitch) == tones.end()) {
            tones.push_back(pitch);
        }
    };
    if (const std::optional<int> fifth = structuralFifth(*chord.type)) {
        add(above(bass, chord.root + *fifth));
    }
    add(bass + 12);
    const ColourTone colour = colourTone(chord, key);
    if (usesColour(colour, options)) {
        add(above(bass, colour.pitchClass));
    }
    return tones;
}

}  // namespace

const std::vector<int>& riffRhythm(int index) {
    static const std::vector<int> kRhythms[8] = {{0, 2, 4, 6}, {0, 3, 6},    {0, 3, 4, 6}, {0, 2, 3, 6},
                                                 {0, 4, 6},    {0, 3, 4, 7}, {0, 1, 4, 5}, {0, 2, 3, 4, 6, 7}};
    assert(index >= 0 && index < 8);
    return kRhythms[index];
}

const std::array<int, 4>& riffShape(int index) {
    assert(index >= 0 && index < 8);
    return kRiffShapes[static_cast<std::size_t>(index)];
}

const char* generateFamilyName(GenerateFamily family) noexcept {
    return family == GenerateFamily::Lead ? "lead" : "bass";
}

std::optional<GenerateFamily> generateFamilyFromName(std::string_view name) noexcept {
    if (name == "bass") {
        return GenerateFamily::Bass;
    }
    if (name == "lead") {
        return GenerateFamily::Lead;
    }
    return std::nullopt;
}

const char* bassPatternName(BassPattern pattern) noexcept {
    const int i = static_cast<int>(pattern);
    return i >= 0 && i < kBassPatternCount ? kPatternNames[i] : "roots";
}

std::optional<BassPattern> bassPatternFromName(std::string_view name) noexcept {
    for (int i = 0; i < kBassPatternCount; ++i) {
        if (name == kPatternNames[i]) {
            return static_cast<BassPattern>(i);
        }
    }
    return std::nullopt;
}

int placeBass(int pitch) noexcept {
    return kBassLowest + mod12(pitch - kBassLowest);
}

std::optional<int> structuralFifth(const ChordType& type) {
    std::optional<int> altered;
    for (int interval : type.intervals) {
        const int pc = mod12(interval);
        if (pc == 7) {
            return 7;  // the perfect fifth wins whatever else the type holds
        }
        // The chord-tone structure's fifth: the tritone of a type without a perfect fifth is its diminished fifth,
        // eight semitones its augmented fifth; with a perfect fifth neither is (7#11's tritone is its #11).
        if (!altered && chordToneDegree(type, interval) == 4) {
            altered = pc;
        }
    }
    return altered;
}

int gridAccent(Meter meter, int chordStart, int tick) noexcept {
    if (tick == chordStart || tick % barTicks(meter) == 0) {
        return kAccentStrong;
    }
    return tick % pulseTicks(meter) == 0 ? kAccentPulse : kAccentOther;
}

int bassAccent(Meter meter, int chordStart, int tick) noexcept {
    return gridAccent(meter, chordStart, tick);
}

std::vector<GridHit> finalizeHits(Meter meter, std::vector<int> starts, int end, HitGate gate,
                                  std::optional<int> gapCap) {
    std::vector<GridHit> hits;
    if (starts.empty() || end <= starts.front()) {
        return hits;
    }
    assert(std::is_sorted(starts.begin(), starts.end()) &&
           std::adjacent_find(starts.begin(), starts.end()) == starts.end() && starts.back() < end);
    assert(!gapCap || *gapCap >= 1);
    const int chordStart = starts.front();
    const auto lengthAt = [&](std::size_t i) {
        int gap = (i + 1 < starts.size() ? starts[i + 1] : end) - starts[i];
        if (gapCap) {
            gap = std::min(gap, *gapCap);  // Motif's cap: the capped length is also the one the short-hit rule tests
        }
        return gate == HitGate::FullGap ? gap : gap * 9 / 10;
    };
    // Short hits: the earliest too-short hit goes, or the hit after it when it is the chord's first; then again with
    // the gaps the removal changed, until none is left (each pass removes one start, so this ends).
    for (;;) {
        std::size_t shortest = starts.size();
        for (std::size_t i = 0; i < starts.size(); ++i) {
            if (lengthAt(i) < kMinBassHitTicks) {
                shortest = i;
                break;
            }
        }
        if (shortest == starts.size()) {
            break;
        }
        const std::size_t removed = shortest == 0 ? 1 : shortest;
        if (removed >= starts.size()) {
            break;  // a lone chord-start hit under the minimum: returned short (the lead omits it, omitShortLoneHit)
        }
        starts.erase(starts.begin() + static_cast<std::ptrdiff_t>(removed));
    }
    hits.reserve(starts.size());
    for (std::size_t i = 0; i < starts.size(); ++i) {
        hits.push_back(GridHit{starts[i], lengthAt(i), gridAccent(meter, chordStart, starts[i])});
    }
    return hits;
}

std::vector<int> gridStarts(int s, int e, int step) {
    std::vector<int> starts;
    if (e <= s) {
        return starts;
    }
    // The span start plus the grid points strictly inside: ascending and distinct, since every point is > s.
    starts.push_back(s);
    for (int t : gridPointsInside(s, e, step)) {
        starts.push_back(t);
    }
    return starts;
}

std::vector<BassHit> bassGridHits(Meter meter, int s, int e, int step, bool fullGap) {
    if (e <= s) {
        return {};
    }
    return finalizeHits(meter, gridStarts(s, e, step), e, fullGap ? HitGate::FullGap : HitGate::Gated);
}

namespace {

/// `colourTone` with the chord's guide shared by the caller (Walking's scale steps, generate takes design K11).
/// Only the search for a colour outside the chord needs the guide, so build it there when absent.
ColourTone colourTone(const Chord& chord, const Key& projectKey, std::optional<Guide>& chordGuide) {
    assert(chord.type != nullptr);
    assert(chord.root >= 0 && chord.root < 12);
    const ChordType& type = *chord.type;
    // Steps 1 and 2 (generators design G1): the type's own seventh, else its own sixth below the octave.
    std::optional<int> seventh;
    std::optional<int> sixth;
    for (int interval : type.intervals) {
        const int degree = chordToneDegree(type, interval);
        if (degree == 6 && (!seventh || interval < *seventh)) {
            seventh = interval;
        }
        if (degree == 5 && interval < 12 && (!sixth || interval < *sixth)) {
            sixth = interval;
        }
    }
    if (seventh) {
        return {mod12(chord.root + *seventh), true};
    }
    if (sixth) {
        return {mod12(chord.root + *sixth), true};
    }
    // Step 3: the chord scale's tone on the letter six steps above the root's, 9..11 semitones up and not Avoid.
    const Guide& guide = chordGuide ? *chordGuide : chordGuide.emplace(harmonicGuide(chord, projectKey));
    const char rootLetter = guide.name[static_cast<std::size_t>(chord.root)][0];
    const char seventhLetter = static_cast<char>('A' + (rootLetter - 'A' + 6) % 7);
    std::optional<int> best;  // semitones above the root
    for (int pc = 0; pc < 12; ++pc) {
        const auto index = static_cast<std::size_t>(pc);
        if ((guide.scaleMask & (1u << pc)) == 0 || guide.name[index].empty() || guide.name[index][0] != seventhLetter ||
            guide.role[index] == GuideRole::Avoid) {
            continue;
        }
        const int interval = mod12(pc - chord.root);
        if (interval >= 9 && (!best || interval > *best)) {
            best = interval;
        }
    }
    // Step 4: the flat seventh.
    return {mod12(chord.root + (best ? *best : 10)), false};
}

}  // namespace

ColourTone colourTone(const Chord& chord, const Key& projectKey) {
    std::optional<Guide> guide;
    return colourTone(chord, projectKey, guide);
}

std::vector<GeneratedNote> generateBass(const Document& doc, BassPattern pattern,
                                        const std::vector<int>& scopeEventIds, GenerateOptions options,
                                        const KeptNotes& kept) {
    std::vector<GeneratedNote> out;
    const std::size_t count = doc.events.size();
    if (count == 0) {
        return out;
    }
    const ChordTimeline timeline = chordTimeline(doc);
    std::vector<bool> inScope(count, scopeEventIds.empty());
    for (int id : scopeEventIds) {
        const int index = timeline.indexOf(id);
        if (index >= 0) {
            inScope[static_cast<std::size_t>(index)] = true;
        }
    }
    const bool keepsNote = pattern == BassPattern::KeepANote;
    const auto sectionNotes = keepsNote ? detail::keptNotesByEvent(doc, kept) : std::vector<PitchClass>{};
    const auto voiced = keepsNote ? std::vector<std::vector<int>>{} : voicings(doc);
    const auto bassOf = [&](std::size_t i) {
        if (doc.voiceLeading == VoiceLeading::Contrary) {
            const ChordEvent& event = doc.events[i];
            return contraryBass(event.chord, event.manualVoicing, voiced[i]);
        }
        return placeBass(voiced[i].front());
    };
    // The take of the pattern requested (generate takes design K10, K11), reduced before any fallback.
    int take = reducedTake(options.variation, takeCount(pattern));
    // Follow feel reads the whole document's budget verdict: over it, the chords play block and the bass plays Roots,
    // take 0, whatever take was asked for.
    if (pattern == BassPattern::FollowFeel && feelPerforms(doc.feel) && compile(doc).feelLimited) {
        pattern = BassPattern::Roots;
        take = 0;
    }
    const int pulse = pulseTicks(doc.meter);
    const int subdivision = subdivisionTicks(doc.meter);
    const int bar = barTicks(doc.meter);

    for (std::size_t i = 0; i < count; ++i) {
        if (!inScope[i]) {
            continue;
        }
        const ChordEvent& event = doc.events[i];
        const int s = timeline.boundaries[i];
        const int e = timeline.boundaries[i + 1];
        const int bass = keepsNote ? 0 : bassOf(i);
        const ChordNotes notes{event.id, s, out};
        switch (pattern) {
            case BassPattern::Roots: {
                // Rhythm r = take % 4, octave o = take / 4 (K11). Take 0 is the one held note of before takes.
                const int rhythm = take % 4;
                const int pitch = take / 4 == 0 ? bass : bass + 12;
                if (rhythm == 0) {
                    notes.add(s, e - s, pitch, kAccentStrong);
                    break;
                }
                const std::optional<int> cap = rhythm == 3 ? std::optional<int>(pulse) : std::nullopt;
                for (const BassHit& h :
                     finalizeHits(doc.meter, rootsStarts(doc.meter, s, e, rhythm), e, HitGate::Gated, cap)) {
                    notes.add(h.start, h.length, pitch, h.velocity);
                }
                break;
            }
            case BassPattern::RootPulse: {
                // Rests a = take % 2, pickups p = (take / 2) % 2, short h = take / 4 (K11). Take 0 gives
                // `bassGridHits(meter, s, e, pulse, false)`: the same starts, gated, no cap.
                const bool rests = take % 2 == 1;
                const bool pickups = (take / 2) % 2 == 1;
                const std::optional<int> cap = take / 4 == 1 ? std::optional<int>(subdivision) : std::nullopt;
                for (const BassHit& h : finalizeHits(doc.meter, rootPulseStarts(doc.meter, s, e, rests, pickups), e,
                                                     HitGate::Gated, cap)) {
                    notes.add(h.start, h.length, bass, h.velocity);
                }
                break;
            }
            case BassPattern::RootFifth: {
                // Figure f = take % 2, rhythm r = (take / 2) % 2, fifth below l = take / 4 (K11).
                const std::optional<int> fifth = structuralFifth(*event.chord.type);
                const int upper = fifth ? above(bass, event.chord.root + *fifth) : bass;
                int root = bass;
                int fifthPitch = upper;
                if (take / 4 == 1 && upper != bass) {
                    if (upper - 12 >= kBassLowest) {
                        fifthPitch = upper - 12;
                    } else {
                        root = bass + 12;
                    }
                }
                const int octave = root + 12 <= kWalkingHighest ? root + 12 : root - 12;
                const std::array<int, 4> figure{root, fifthPitch, octave, fifthPitch};
                const std::size_t figureSize = take % 2 == 0 ? 2 : figure.size();
                const bool dotted = (take / 2) % 2 == 1;
                const std::vector<BassHit> hits =
                    dotted ? finalizeHits(doc.meter, slotStarts(doc.meter, s, e, {0, 3, 4, 7}), e, HitGate::Gated)
                           : bassGridHits(doc.meter, s, e, pulse, false);
                for (std::size_t k = 0; k < hits.size(); ++k) {
                    notes.add(hits[k].start, hits[k].length, figure[k % figureSize], hits[k].velocity);
                }
                break;
            }
            case BassPattern::Octaves: {
                // Rhythm y = take % 4, short h = take / 4 (K11). y0 straight, y1 low-low-high, y3 on the pulses; y2
                // offbeat, where a hit at the chord's start or on a bar line is low, every other high, by position.
                const int rhythm = take % 4;
                const std::optional<int> cap = take / 4 == 1 ? std::optional<int>(subdivision / 2) : std::nullopt;
                const std::vector<int> starts = rhythm == 2 ? octavesOffbeatStarts(s, e, bar, pulse, subdivision)
                                                            : gridStarts(s, e, rhythm == 3 ? pulse : subdivision);
                const std::vector<BassHit> hits = finalizeHits(doc.meter, starts, e, HitGate::Gated, cap);
                for (std::size_t k = 0; k < hits.size(); ++k) {
                    bool high = k % 2 == 1;
                    if (rhythm == 1) {
                        high = k % 3 == 2;
                    } else if (rhythm == 2) {
                        high = hits[k].start != s && hits[k].start % bar != 0;
                    }
                    notes.add(hits[k].start, hits[k].length, high ? bass + 12 : bass, hits[k].velocity);
                }
                break;
            }
            case BassPattern::FollowFeel: {
                // Pulse only q = take % 2, octave o = take / 2 (generate takes design K11).
                const bool pulseOnly = take % 2 == 1;
                const bool octave = take / 2 == 1;
                const std::vector<int>& voicing = voiced[i];
                const bool arpeggio = doc.feel.rhythm == Rhythm::Arpeggio;
                const std::vector<int> list =
                    arpeggio ? arpeggioNotes(event.chord, voicing, doc.feel.pattern, doc.feel.range) : voicing;
                const int bassClass = mod12(bass);
                for (const Hit& h : rhythmHits(doc.feel, doc.meter, s, e, static_cast<int>(voicing.size()),
                                               event.velocity, event.id)) {
                    const bool plays = hitSounds(h, list, bassClass);
                    const int start = std::max(h.start, s);
                    const int end = std::min(h.end, e);
                    // Raw hits: a short one is dropped, never stretched over the rest after it.
                    if (plays && end - start >= kMinBassHitTicks && (!pulseOnly || start % pulse == 0)) {
                        notes.add(start, end - start, bass, h.velocity);
                        if (octave) {
                            notes.add(start, end - start, bass + 12, h.velocity);
                        }
                    }
                }
                break;
            }
            case BassPattern::Walking: {
                // Start direction d = take % 2, approach a = (take / 2) % 3, steps t = take / 6 (K11).
                const int approach = (take / 2) % 3;
                const std::vector<BassHit> hits = bassGridHits(doc.meter, s, e, pulse, true);
                // The next chord in the document, in the scope or not; past the last, the first only under Loop
                // (read now: the line is baked).
                std::optional<int> next;
                if (i + 1 < count) {
                    next = bassOf(i + 1);
                } else if (doc.progressionLoop) {
                    next = bassOf(0);
                }
                std::optional<Guide> guide;
                unsigned tones = 0;
                if (take / 6 == 1) {
                    guide.emplace(harmonicGuide(event.chord, doc.projectKey));
                    tones = guide->scaleMask;
                }
                for (PitchClass pc : pitchClasses(event.chord)) {
                    tones |= 1u << pc;
                }
                // Add sevenths (G9) adds the colour to the set. A chord's own colour is already in it.
                if (options.sevenths) {
                    tones |= 1u << colourTone(event.chord, doc.projectKey, guide).pitchClass;
                }
                int pitch = bass;
                int direction = take % 2 == 0 ? 1 : -1;
                for (std::size_t k = 0; k < hits.size(); ++k) {
                    if (k > 0) {
                        pitch = next && k + 1 == hits.size() ? walkingApproach(*next, approach)
                                                             : walkStep(pitch, direction, tones);
                    }
                    notes.add(hits[k].start, hits[k].length, pitch, hits[k].velocity);
                }
                break;
            }
            case BassPattern::Arpeggio: {
                // Order o = take % 4, rhythm m = take / 4 (K11). The index k is the hit's bar-restart index.
                const std::vector<int> cycle = arpeggioCycle(event.chord, bass, doc.projectKey, options);
                const int n = static_cast<int>(cycle.size());
                const int order = take % 4;
                const std::vector<BassHit> hits =
                    take / 4 == 1 ? finalizeHits(doc.meter, slotStarts(doc.meter, s, e, {0, 2, 3, 6, 7}), e,
                                                 HitGate::Gated)
                                  : bassGridHits(doc.meter, s, e, subdivision, false);
                const std::vector<std::size_t> index = barRestartIndices(hits, bar);
                constexpr std::array<int, 4> kBroken{0, 2, 1, 2};
                for (std::size_t k = 0; k < hits.size(); ++k) {
                    const int j = static_cast<int>(index[k] % static_cast<std::size_t>(n));
                    int i = j;  // up
                    if (order == 1) {
                        i = j == 0 ? 0 : n - j;  // down: B, then from the top
                    } else if (order == 2) {
                        i = motifReflectIndex(n, 0, static_cast<int>(index[k]));  // up and down
                    } else if (order == 3) {
                        i = kBroken[index[k] % kBroken.size()];  // broken
                    }
                    notes.add(hits[k].start, hits[k].length, cycle[static_cast<std::size_t>(i)], hits[k].velocity);
                }
                break;
            }
            case BassPattern::RootFifthSeventh: {
                // Order o = take % 4, seventh below l = take / 4 (K11). The entries keep duplicates and include the
                // colour note with either setting of `sevenths` (G4).
                const std::optional<int> fifth = structuralFifth(*event.chord.type);
                int colour = above(bass, colourTone(event.chord, doc.projectKey).pitchClass);
                if (take / 4 == 1 && colour - 12 >= kBassLowest) {
                    colour -= 12;
                }
                const std::array<int, 4> entries{bass, fifth ? above(bass, event.chord.root + *fifth) : bass,
                                                 colour, bass + 12};
                const auto& order = kRootFifthSeventhOrders[static_cast<std::size_t>(take % 4)];
                const std::vector<BassHit> hits = bassGridHits(doc.meter, s, e, pulse, false);
                const std::vector<std::size_t> index = barRestartIndices(hits, bar);
                for (std::size_t k = 0; k < hits.size(); ++k) {
                    notes.add(hits[k].start, hits[k].length, entries[order[index[k] % order.size()]], hits[k].velocity);
                }
                break;
            }
            case BassPattern::Riff: {
                // Motif's starts, but a bass's hits: gated with no gap cap (a note lasts nine tenths of its gap to the
                // next kept hit, or to the chord's end for the last one, however long), and a lone short hit kept as
                // every bass pattern keeps it (no omitShortLoneHit).
                const std::vector<int> tones = riffTones(event.chord, bass, doc.projectKey, options);
                const std::array<int, 4>& shape = riffShape(take / 8);
                const std::vector<BassHit> hits =
                    finalizeHits(doc.meter, slotStarts(doc.meter, s, e, riffRhythm(take % 8)), e, HitGate::Gated);
                const std::vector<std::size_t> index = barRestartIndices(hits, bar);
                const int n = static_cast<int>(tones.size());
                for (std::size_t k = 0; k < hits.size(); ++k) {
                    const int tone = motifReflectIndex(n, 0, shape[index[k] % shape.size()]);
                    notes.add(hits[k].start, hits[k].length, tones[static_cast<std::size_t>(tone)], hits[k].velocity);
                }
                break;
            }
            case BassPattern::KeepANote: {
                const auto note = sectionNotes[i];
                if (grindsAgainst(note, event.chord)) break;
                const int pitch = placeBass(note);
                if (take == 0) {
                    notes.add(s, e - s, pitch, kAccentStrong);
                } else {
                    for (const auto& hit : bassGridHits(doc.meter, s, e, pulse, false)) {
                        notes.add(hit.start, hit.length, pitch, hit.velocity);
                    }
                }
                break;
            }
        }
    }
    return out;
}

// --- the lead generator (D22) --------------------------------------------------------------------------------------

namespace {

/// One chord's pitch sets for the lead (D22), from its harmonic guide in the project key: `tones` (T), the register's
/// pitches whose role is Root or ChordTone; `scale` (S), those whose class is in the chord scale and whose role is not
/// Outside; both ascending. `role` is the guide's, by absolute pitch class.
struct LeadSets {
    std::vector<int> tones;
    std::vector<int> scale;
    std::array<GuideRole, 12> role;

    GuideRole roleOf(int pitch) const {
        return role[static_cast<std::size_t>(mod12(pitch))];
    }
};

LeadSets leadSets(const Chord& chord, const Key& key) {
    const Guide guide = harmonicGuide(chord, key);
    LeadSets sets{{}, {}, guide.role};
    for (int p = kLeadLowest; p <= kLeadHighest; ++p) {
        const int pc = mod12(p);
        const GuideRole role = guide.role[static_cast<std::size_t>(pc)];
        if (role == GuideRole::Root || role == GuideRole::ChordTone) {
            sets.tones.push_back(p);
        }
        if (((guide.scaleMask >> pc) & 1U) != 0 && role != GuideRole::Outside) {
            sets.scale.push_back(p);
        }
    }
    return sets;
}

/// The register's pitches of pitch class `pc`, ascending.
std::vector<int> leadPitchesOf(int pc) {
    std::vector<int> out;
    for (int p = kLeadLowest; p <= kLeadHighest; ++p) {
        if (mod12(p) == mod12(pc)) {
            out.push_back(p);
        }
    }
    return out;
}

/// `T'` beside `leadSets`' `T` (generators design G7, G9): `tones` plus, when `options.sevenths` is on and `chord` has
/// no seventh or sixth of its own, the register's pitches of its colour note's class; ascending, distinct. With the
/// switch off it is `tones` exactly, and `colourTone` is not consulted.
std::vector<int> leadTonesWithColour(const std::vector<int>& tones, const Chord& chord, const Key& key,
                                     const GenerateOptions& options) {
    if (!options.sevenths) {
        return tones;
    }
    const ColourTone colour = colourTone(chord, key);
    if (colour.own) {
        return tones;  // its own seventh or sixth is already a chord tone
    }
    std::vector<int> out = tones;
    const std::vector<int> added = leadPitchesOf(colour.pitchClass);
    out.insert(out.end(), added.begin(), added.end());
    std::sort(out.begin(), out.end());
    out.erase(std::unique(out.begin(), out.end()), out.end());
    return out;
}

/// Arpeggio's (and Stepwise's structural) step (D22): the nearest member of `tones` (ascending) strictly beyond `from`
/// in `direction` (+1 up, -1 down); with none that way the direction reverses, and stays reversed, and the nearest the
/// other way is taken; with none either way (two flips leave the direction as it was) `from` repeats.
int stepThrough(const std::vector<int>& tones, int from, int& direction) {
    for (int attempt = 0; attempt < 2; ++attempt) {
        if (direction > 0) {
            const auto above = std::upper_bound(tones.begin(), tones.end(), from);
            if (above != tones.end()) {
                return *above;
            }
        } else {
            const auto below = std::lower_bound(tones.begin(), tones.end(), from);
            if (below != tones.begin()) {
                return *(below - 1);
            }
        }
        direction = -direction;
    }
    return from;
}

/// A lead note of one chord before ownership filtering, start absolute.
struct LeadNote {
    int start;
    int length;
    int pitch;
    int velocity;
};

/// The members of `tones` (ascending) in [lo, hi], ascending.
std::vector<int> tonesBetween(const std::vector<int>& tones, int lo, int hi) {
    std::vector<int> out;
    for (int p : tones) {
        if (p >= lo && p <= hi) {
            out.push_back(p);
        }
    }
    return out;
}

/// Arpeggio up and down over one chord (generators design G7): from `p0`, the members of `tones` (T') within an octave
/// above it, starting up, or, when that octave leaves the register, within an octave below it, starting down; each
/// later hit steps through that window, turning at its ends.
void arpeggioUpDownOf(const std::vector<int>& tones, const std::vector<GridHit>& hits, int p0,
                      std::vector<LeadNote>& notes) {
    const bool fitsAbove = p0 + 12 <= kLeadHighest;
    const std::vector<int> window = fitsAbove ? tonesBetween(tones, p0, p0 + 12) : tonesBetween(tones, p0 - 12, p0);
    int direction = fitsAbove ? 1 : -1;
    int pitch = p0;
    for (std::size_t k = 0; k < hits.size(); ++k) {
        if (k > 0) {
            pitch = stepThrough(window, pitch, direction);
        }
        notes.push_back(LeadNote{hits[k].start, hits[k].length, pitch, hits[k].velocity});
    }
}

/// Arpeggio broken over one chord (generators design G7, plan clarification 7): the window `W` from `p0` upward when
/// every pitch class of `tones` (T') has a member in [p0, p0 + 11], else from `p0` downward over [p0 - 11, p0] (then
/// complete: `p0` is high enough for that octave to lie in the register); hit `k` of the chord plays
/// `W[order[k % 4]]`, `order = {0, min(2, n - 1), min(1, n - 1), n - 1}`.
void arpeggioBrokenOf(const std::vector<int>& tones, const std::vector<GridHit>& hits, int p0,
                      std::vector<LeadNote>& notes) {
    std::array<bool, 12> classes{};
    for (int p : tones) {
        classes[static_cast<std::size_t>(mod12(p))] = true;
    }
    const auto m = static_cast<std::size_t>(std::count(classes.begin(), classes.end(), true));
    std::vector<int> window = tonesBetween(tones, p0, p0 + 11);
    if (window.size() != m) {
        window = tonesBetween(tones, p0 - 11, p0);
        std::reverse(window.begin(), window.end());
    }
    assert(!window.empty() && window.front() == p0);
    const std::size_t last = window.size() - 1;
    const std::array<std::size_t, 4> order{0, std::min<std::size_t>(2, last), std::min<std::size_t>(1, last), last};
    for (std::size_t k = 0; k < hits.size(); ++k) {
        notes.push_back(LeadNote{hits[k].start, hits[k].length, window[order[k % order.size()]], hits[k].velocity});
    }
}

/// Guide tones over one chord (D22), from `previous`. `colourClass`, when given, replaces `guideToneClasses`' B
/// unless it equals A (the colour note of a chord without one of its own under `sevenths`, generators design G9).
void guideTonesOf(const Chord& chord, std::optional<int> colourClass, Meter meter, int s, int e, int previous,
                  std::vector<LeadNote>& notes) {
    std::pair<int, std::optional<int>> classes = guideToneClasses(chord);
    if (colourClass && mod12(*colourClass) != classes.first) {
        classes.second = mod12(*colourClass);
    }
    const std::vector<int> as = leadPitchesOf(classes.first);
    if (!classes.second) {
        for (const GridHit& h : leadSpanHit(meter, s, e)) {
            notes.push_back(LeadNote{h.start, h.length, nearestPitch(as, previous), h.velocity});
        }
        return;
    }
    const std::vector<int> bs = leadPitchesOf(*classes.second);
    const std::optional<int> split = guideToneSplit(meter, s, e);
    if (!split) {
        std::vector<int> both = as;
        both.insert(both.end(), bs.begin(), bs.end());
        for (const GridHit& h : leadSpanHit(meter, s, e)) {
            notes.push_back(LeadNote{h.start, h.length, nearestPitch(both, previous), h.velocity});
        }
        return;
    }
    // Every ordered pair with one pitch of each class, either first; within seven semitones when any pair is.
    struct Pair {
        int a;
        int b;
    };
    std::vector<Pair> pairs;
    for (int x : as) {
        for (int y : bs) {
            pairs.push_back(Pair{x, y});
            pairs.push_back(Pair{y, x});
        }
    }
    const bool anyClose =
        std::any_of(pairs.begin(), pairs.end(), [](const Pair& p) { return std::abs(p.b - p.a) <= 7; });
    if (anyClose) {
        pairs.erase(std::remove_if(pairs.begin(), pairs.end(), [](const Pair& p) { return std::abs(p.b - p.a) > 7; }),
                    pairs.end());
    }
    // Lexicographically least (|a - previous|, |b - a|, -a, -b).
    const auto key = [previous](const Pair& p) {
        return std::array<int, 4>{std::abs(p.a - previous), std::abs(p.b - p.a), -p.a, -p.b};
    };
    const Pair best = *std::min_element(pairs.begin(), pairs.end(),
                                        [&](const Pair& x, const Pair& y) { return key(x) < key(y); });
    const int t = *split;
    notes.push_back(LeadNote{s, t - s, best.a, kAccentStrong});
    notes.push_back(LeadNote{t, e - t, best.b, gridAccent(meter, s, t)});
}

/// Stepwise over one chord (D22): `previous` is the incoming pitch, `direction` the progression's direction state,
/// updated by the structural steps.
void stepwiseOf(const LeadSets& sets, Meter meter, int s, int e, int previous, int& direction,
                std::vector<LeadNote>& notes) {
    const std::vector<GridHit> hits = leadGridHits(meter, s, e, subdivisionTicks(meter));
    const std::size_t n = hits.size();
    if (n == 0) {
        return;
    }
    const int pulse = pulseTicks(meter);
    // The chord-tone skeleton: the first hit and every later one on an absolute pulse.
    std::vector<std::size_t> structural;
    for (std::size_t k = 0; k < n; ++k) {
        if (k == 0 || hits[k].start % pulse == 0) {
            structural.push_back(k);
        }
    }
    std::vector<int> provisional(n, 0);
    for (std::size_t j = 0; j < structural.size(); ++j) {
        const std::size_t k = structural[j];
        provisional[k] = j == 0 ? nearestPitch(sets.tones, previous)
                                : stepThrough(sets.tones, provisional[structural[j - 1]], direction);
    }
    // The preceding structural hit of every hit (itself for a structural one).
    std::vector<std::size_t> before(n, 0);
    for (std::size_t j = 0; j < structural.size(); ++j) {
        const std::size_t last = j + 1 < structural.size() ? structural[j + 1] : n;
        for (std::size_t k = structural[j]; k < last; ++k) {
            before[k] = structural[j];
        }
    }
    // The hits between two structural notes: the member of S strictly between them nearest the linear interpolation
    // in time (exact integer comparison), a tie going to the pitch nearer b; none repeats a. Hits after the last
    // structural one repeat it.
    for (std::size_t j = 0; j < structural.size(); ++j) {
        const std::size_t ia = structural[j];
        const bool hasNext = j + 1 < structural.size();
        const std::size_t ib = hasNext ? structural[j + 1] : n;
        for (std::size_t k = ia + 1; k < ib; ++k) {
            const int a = provisional[ia];
            if (!hasNext) {
                provisional[k] = a;
                continue;
            }
            const int b = provisional[ib];
            const std::int64_t ta = hits[ia].start;
            const std::int64_t tb = hits[ib].start;
            const std::int64_t t = hits[k].start;
            const int lo = std::min(a, b);
            const int hi = std::max(a, b);
            std::optional<int> chosen;
            std::int64_t chosenScore = 0;
            for (int p : sets.scale) {
                if (p <= lo || p >= hi) {
                    continue;
                }
                const std::int64_t score = std::llabs(p * (tb - ta) - (a * (tb - t) + b * (t - ta)));
                if (!chosen || score < chosenScore ||
                    (score == chosenScore && std::abs(p - b) < std::abs(*chosen - b))) {
                    chosen = p;
                    chosenScore = score;
                }
            }
            provisional[k] = chosen ? *chosen : a;
        }
    }
    // Avoid notes survive only as checked passing notes, judged against the completed provisional sequence; anything
    // else becomes its preceding structural pitch. Non-Avoid pitches never change.
    std::vector<int> pitches = provisional;
    for (std::size_t k = 0; k < n; ++k) {
        if (sets.roleOf(provisional[k]) != GuideRole::Avoid) {
            continue;
        }
        bool passing = hits[k].velocity == kAccentOther && hits[k].length <= kLongestPassingNote && k > 0 && k + 1 < n;
        if (passing) {
            const int prev = provisional[k - 1];
            const int next = provisional[k + 1];
            const int in = provisional[k] - prev;
            const int out = next - provisional[k];
            passing = sets.roleOf(prev) != GuideRole::Avoid && sets.roleOf(next) != GuideRole::Avoid &&
                      ((in > 0 && out > 0) || (in < 0 && out < 0)) && std::abs(in) <= 2 && std::abs(out) <= 2;
        }
        if (!passing) {
            pitches[k] = provisional[before[k]];
        }
    }
    for (std::size_t k = 0; k < n; ++k) {
        notes.push_back(LeadNote{hits[k].start, hits[k].length, pitches[k], hits[k].velocity});
    }
}

/// The key's pentatonic (generators design G8), by absolute pitch class: of `scalePitchClasses` in degree order, the
/// degrees 0, 1, 2, 4, 5 when the third degree lies 4 semitones above the tonic, else the degrees 0, 2, 3, 4, 6.
std::array<bool, 12> keyPentatonic(const Key& key) {
    const PitchClass tonic = key.tonicPc();
    const std::array<PitchClass, 7> scale = scalePitchClasses(tonic, key.mode);
    const bool majorThird = mod12(scale[2] - tonic) == 4;
    const std::array<std::size_t, 5> degrees =
        majorThird ? std::array<std::size_t, 5>{0, 1, 2, 4, 5} : std::array<std::size_t, 5>{0, 2, 3, 4, 6};
    std::array<bool, 12> in{};
    for (std::size_t d : degrees) {
        in[static_cast<std::size_t>(mod12(scale[d]))] = true;
    }
    return in;
}

/// The pitch Follow feel's lead plays over a chord sounding `voicing` (ascending, not empty): the highest note of
/// `voicing` that still fits an octave up, played an octave up; this is the top note unless a moved note or a progression
/// octave above 0 puts it above 115. When none fits, the top note an octave down. Never a pitch of `voicing`, whose notes
/// are of distinct pitch classes: a unison would start with the chord's own note and playback would merge the two.
int followFeelLeadPitch(const std::vector<int>& voicing) {
    for (auto note = voicing.rbegin(); note != voicing.rend(); ++note) {
        if (*note + kFollowFeelOctave <= 127) {
            return *note + kFollowFeelOctave;
        }
    }
    return voicing.back() - kFollowFeelOctave;
}

/// Motif's figure over one chord's `hits` (D22, and Pentatonic riff's, generators design G8): one fragment per
/// chord/bar intersection, whose first kept hit sets the base, the member of `bases` nearest `kLeadSeed`, and restarts
/// the contour; hit k of a fragment plays `tones[motifReflectIndex(|tones|, index of base, contour[k % 4])]`.
/// `tones` is ascending; `bases` is a non-empty subset of it.
void motifOf(const std::vector<int>& tones, const std::vector<int>& bases, const std::vector<GridHit>& hits, int bar,
             const std::array<int, 4>& contour, std::vector<LeadNote>& notes) {
    // The base is the tone nearest the seed, never the previous note (replaces D22's rule, which ratcheted the line
    // to an edge of the register): no state is carried between fragments.
    const int base = nearestPitch(bases, kLeadSeed);
    const auto found = std::lower_bound(tones.begin(), tones.end(), base);
    assert(found != tones.end() && *found == base);
    const int baseIndex = static_cast<int>(found - tones.begin());
    int fragmentBar = -1;
    std::size_t k = 0;
    for (const GridHit& h : hits) {
        if (h.start / bar != fragmentBar) {
            fragmentBar = h.start / bar;
            k = 0;
        }
        const int index = motifReflectIndex(static_cast<int>(tones.size()), baseIndex, contour[k % contour.size()]);
        notes.push_back(LeadNote{h.start, h.length, tones[static_cast<std::size_t>(index)], h.velocity});
        ++k;
    }
}

}  // namespace

const char* leadPatternName(LeadPattern pattern) noexcept {
    const int i = static_cast<int>(pattern);
    return i >= 0 && i < kLeadPatternCount ? kLeadPatternNames[i] : "motif";
}

std::optional<LeadPattern> leadPatternFromName(std::string_view name) noexcept {
    for (int i = 0; i < kLeadPatternCount; ++i) {
        if (name == kLeadPatternNames[i]) {
            return static_cast<LeadPattern>(i);
        }
    }
    return std::nullopt;
}

int nearestPitch(const std::vector<int>& candidates, int pitch) {
    assert(!candidates.empty());
    int best = candidates.front();
    for (int c : candidates) {
        const int d = std::abs(c - pitch);
        const int bestD = std::abs(best - pitch);
        if (d < bestD || (d == bestD && c > best)) {
            best = c;
        }
    }
    return best;
}

std::pair<int, std::optional<int>> guideToneClasses(const Chord& chord) {
    assert(chord.type != nullptr);
    const ChordType& type = *chord.type;
    const auto smallestOfDegree = [&](int degree) {
        std::optional<int> best;
        for (int interval : type.intervals) {
            if (chordToneDegree(type, interval) == degree && (!best || interval < *best)) {
                best = interval;
            }
        }
        return best;
    };
    const auto lists = [&](int interval) {
        return std::find(type.intervals.begin(), type.intervals.end(), interval) != type.intervals.end();
    };
    // A: the structural third; else the literal 4th (5), else the literal 2nd (2), else the root.
    const std::optional<int> third = smallestOfDegree(2);
    const int aInterval = third ? *third : (lists(5) ? 5 : (lists(2) ? 2 : 0));
    const int a = mod12(chord.root + aInterval);
    // B: the structural seventh, else the structural fifth, else the root; a candidate equal to A is passed over.
    for (const std::optional<int>& interval : {smallestOfDegree(6), structuralFifth(type), std::optional<int>{0}}) {
        if (interval && mod12(chord.root + *interval) != a) {
            return {a, mod12(chord.root + *interval)};
        }
    }
    // Failing those: the chord's lowest absolute pitch class other than A.
    std::optional<int> lowest;
    for (int interval : type.intervals) {
        const int pc = mod12(chord.root + interval);
        if (pc != a && (!lowest || pc < *lowest)) {
            lowest = pc;
        }
    }
    return {a, lowest};
}

std::optional<int> guideToneSplit(Meter meter, int s, int e) {
    std::optional<int> best;
    std::int64_t bestScore = 0;
    for (int t : gridPointsInside(s, e, pulseTicks(meter))) {
        if (t - s < kMinBassHitTicks || e - t < kMinBassHitTicks) {
            continue;
        }
        const std::int64_t score =
            std::llabs(2 * static_cast<std::int64_t>(t) - static_cast<std::int64_t>(s) - static_cast<std::int64_t>(e));
        if (!best || score <= bestScore) {  // ascending ticks: an equal score is a later tick, which wins the tie
            best = t;
            bestScore = score;
        }
    }
    return best;
}

std::vector<GridHit> omitShortLoneHit(std::vector<GridHit> hits) {
    if (hits.size() == 1 && hits.front().length < kMinBassHitTicks) {
        hits.clear();
    }
    return hits;
}

std::vector<GridHit> leadGridHits(Meter meter, int s, int e, int step) {
    return omitShortLoneHit(finalizeHits(meter, gridStarts(s, e, step), e, HitGate::Gated));
}

std::vector<GridHit> leadSpanHit(Meter meter, int s, int e) {
    if (e <= s) {
        return {};
    }
    return omitShortLoneHit(finalizeHits(meter, {s}, e, HitGate::FullGap));
}

const std::vector<int>& motifRhythm(int index) {
    static const std::vector<int> kRhythms[8] = {{0, 2, 4, 6}, {0, 3, 4, 6}, {0, 2, 5, 6}, {0, 2, 4, 7},
                                                 {0, 1, 4, 6}, {0, 3, 5, 7}, {0, 4, 6},    {0, 2, 3, 6, 7}};
    assert(index >= 0 && index < 8);
    return kRhythms[index];
}

const std::array<int, 4>& motifContour(int index) {
    assert(index >= 0 && index < 8);
    return kMotifContours[static_cast<std::size_t>(index)];
}

int motifSlotTick(Meter meter, int barStart, int slot) {
    const int subdivision = subdivisionTicks(meter);
    const int perBar = barTicks(meter) / subdivision;  // M
    return barStart + (slot * perBar / 8) * subdivision;
}

int motifReflectIndex(int n, int base, int offset) noexcept {
    if (n <= 1) {
        return 0;
    }
    const int period = 2 * (n - 1);
    const int r = ((base + offset) % period + period) % period;
    return r < n ? r : period - r;
}

std::vector<GeneratedNote> generateLead(const Document& doc, LeadPattern pattern,
                                        const std::vector<int>& scopeEventIds, GenerateOptions options,
                                        const KeptNotes& kept) {
    std::vector<GeneratedNote> out;
    const std::size_t count = doc.events.size();
    if (count == 0) {
        return out;
    }
    const ChordTimeline timeline = chordTimeline(doc);
    std::vector<bool> inScope(count, scopeEventIds.empty());
    for (int id : scopeEventIds) {
        const int index = timeline.indexOf(id);
        if (index >= 0) {
            inScope[static_cast<std::size_t>(index)] = true;
        }
    }
    // Follow feel over a feel the whole document cannot afford: Held tone everywhere, then the scope.
    if (pattern == LeadPattern::FollowFeel && feelPerforms(doc.feel) && compile(doc).feelLimited) {
        pattern = LeadPattern::HeldTone;
    }
    std::vector<std::vector<int>> voiced;
    if (pattern == LeadPattern::FollowFeel) {
        voiced = voicings(doc);  // the only pattern that reads them
    }
    const Meter meter = doc.meter;
    const int pulse = pulseTicks(meter);
    const int subdivision = subdivisionTicks(meter);
    const int bar = barTicks(meter);
    const bool keepsNote = pattern == LeadPattern::KeepANote;
    const auto sectionNotes = keepsNote ? detail::keptNotesByEvent(doc, kept) : std::vector<PitchClass>{};
    const int take = reducedTake(options.variation, takeCount(pattern));
    const std::vector<int>& rhythm = motifRhythm(take % 8);
    const std::array<int, 4>& contour = motifContour(take / 8);

    // The line's state over the whole progression, scope or not: the previous pitch and Stepwise's direction.
    int previous = kLeadSeed;
    int stepDirection = 1;
    std::vector<LeadNote> notes;
    for (std::size_t i = 0; i < count; ++i) {
        const ChordEvent& event = doc.events[i];
        const int s = timeline.boundaries[i];
        const int e = timeline.boundaries[i + 1];
        const LeadSets sets = keepsNote ? LeadSets{} : leadSets(event.chord, doc.projectKey);
        // T' (G7, G9): read by the four arpeggios and Motif; with `sevenths` off it is T.
        const bool readsColourTones = pattern == LeadPattern::Arpeggio || pattern == LeadPattern::ArpeggioDown ||
                                      pattern == LeadPattern::ArpeggioUpDown ||
                                      pattern == LeadPattern::ArpeggioBroken || pattern == LeadPattern::Motif;
        const std::vector<int> tonesWithColour =
            readsColourTones ? leadTonesWithColour(sets.tones, event.chord, doc.projectKey, options) : sets.tones;
        notes.clear();
        switch (pattern) {
            case LeadPattern::HeldTone:
                for (const GridHit& h : leadSpanHit(meter, s, e)) {
                    notes.push_back(LeadNote{h.start, h.length, nearestPitch(sets.tones, previous), kAccentStrong});
                }
                break;
            case LeadPattern::GuideTones: {
                // With `sevenths`, a chord without a colour of its own takes its colour note as B (G9).
                std::optional<int> colourClass;
                if (options.sevenths) {
                    const ColourTone colour = colourTone(event.chord, doc.projectKey);
                    if (!colour.own) {
                        colourClass = colour.pitchClass;
                    }
                }
                guideTonesOf(event.chord, colourClass, meter, s, e, previous, notes);
                break;
            }
            case LeadPattern::Arpeggio:
            case LeadPattern::ArpeggioDown: {
                // Reset at every chord: upward for Arpeggio, downward for Arpeggio down (G7).
                int direction = pattern == LeadPattern::Arpeggio ? 1 : -1;
                int pitch = previous;
                bool first = true;
                for (const GridHit& h : leadGridHits(meter, s, e, subdivision)) {
                    pitch = first ? nearestPitch(tonesWithColour, previous)
                                  : stepThrough(tonesWithColour, pitch, direction);
                    first = false;
                    notes.push_back(LeadNote{h.start, h.length, pitch, h.velocity});
                }
                break;
            }
            case LeadPattern::Stepwise:
                stepwiseOf(sets, meter, s, e, previous, stepDirection, notes);
                break;
            case LeadPattern::Motif:
            case LeadPattern::PentatonicRiff: {
                // The chord's start plus every bar's rhythm slots strictly inside it, absolute bar phase kept; gated
                // with the one-pulse cap, and the lead's terminal rule.
                const std::vector<GridHit> hits =
                    omitShortLoneHit(finalizeHits(meter, slotStarts(meter, s, e, rhythm), e, HitGate::Gated, pulse));
                if (pattern == LeadPattern::Motif) {
                    motifOf(tonesWithColour, tonesWithColour, hits, bar, contour, notes);  // T' (G9)
                    break;
                }
                // Pentatonic riff (G8): P from the guide roles and the key's pentatonic; the base among its chord
                // notes. With none, Motif's notes with the switch off (T): `sevenths` never changes this pattern.
                const std::array<bool, 12> pentatonic = keyPentatonic(doc.projectKey);
                std::vector<int> tones;
                std::vector<int> bases;
                for (int p = kLeadLowest; p <= kLeadHighest; ++p) {
                    const GuideRole role = sets.roleOf(p);
                    const bool chordNote = role == GuideRole::Root || role == GuideRole::ChordTone;
                    if (pentatonic[static_cast<std::size_t>(mod12(p))] && (chordNote || role == GuideRole::Tension)) {
                        tones.push_back(p);
                        if (chordNote) {
                            bases.push_back(p);
                        }
                    }
                }
                if (bases.empty()) {
                    motifOf(sets.tones, sets.tones, hits, bar, contour, notes);
                } else {
                    motifOf(tones, bases, hits, bar, contour, notes);
                }
                break;
            }
            case LeadPattern::FollowFeel: {
                const std::vector<int>& voicing = voiced[i];
                const bool arpeggio = doc.feel.rhythm == Rhythm::Arpeggio;
                const std::vector<int> list =
                    arpeggio ? arpeggioNotes(event.chord, voicing, doc.feel.pattern, doc.feel.range) : voicing;
                const int topClass = mod12(voicing.back());
                const int pitch = followFeelLeadPitch(voicing);  // for every kept hit (not D22's nearest-previous)
                for (const Hit& h : rhythmHits(doc.feel, meter, s, e, static_cast<int>(voicing.size()), event.velocity,
                                               event.id)) {
                    const bool plays = hitSounds(h, list, topClass);
                    const int start = std::max(h.start, s);
                    const int end = std::min(h.end, e);
                    // Clipped first, then the minimum: a short hit is dropped, never stretched over a rest.
                    if (plays && end - start >= kMinBassHitTicks) {
                        notes.push_back(LeadNote{start, end - start, pitch, h.velocity});
                    }
                }
                break;
            }
            case LeadPattern::ColourTone: {
                // The colour note always (G6), whatever `sevenths` says: nearest the previous pitch, held.
                const int colourClass = colourTone(event.chord, doc.projectKey).pitchClass;
                for (const GridHit& h : leadSpanHit(meter, s, e)) {
                    notes.push_back(LeadNote{h.start, h.length, nearestPitch(leadPitchesOf(colourClass), previous),
                                             kAccentStrong});
                }
                break;
            }
            case LeadPattern::ArpeggioUpDown:
                arpeggioUpDownOf(tonesWithColour, leadGridHits(meter, s, e, subdivision),
                                 nearestPitch(tonesWithColour, previous), notes);
                break;
            case LeadPattern::ArpeggioBroken:
                arpeggioBrokenOf(tonesWithColour, leadGridHits(meter, s, e, subdivision),
                                 nearestPitch(tonesWithColour, previous), notes);
                break;
            case LeadPattern::KeepANote: {
                const auto note = sectionNotes[i];
                if (!inScope[i] || grindsAgainst(note, event.chord)) break;
                const int pitch = 73 + mod12(note - 73);
                const auto hits = take == 0 ? leadSpanHit(meter, s, e) : leadGridHits(meter, s, e, pulse);
                for (const auto& hit : hits) {
                    notes.push_back(LeadNote{hit.start, hit.length, pitch, hit.velocity});
                }
                break;
            }
        }
        // Held tone, Guide tones, the arpeggios, Stepwise and Colour tone read it; Motif, Pentatonic riff and Follow
        // feel ignore it (Follow feel's over-budget fallback is Held tone, which reads it).
        if (!notes.empty()) {
            previous = notes.back().pitch;
        }
        if (inScope[i]) {
            for (const LeadNote& n : notes) {
                assert(n.start >= s && n.length >= kMinBassHitTicks && n.start + n.length <= e);
                out.push_back(GeneratedNote{event.id, static_cast<std::int32_t>(n.start - s),
                                            static_cast<std::int32_t>(n.length), n.pitch, n.velocity});
            }
        }
    }
    return out;
}

}  // namespace chordlab
