#include "chordlab/variations.h"

#include "chordlab/harmony.h"
#include "chordlab/meter.h"
#include "chordlab/presets.h"
#include "chordlab/scale.h"
#include "chordlab/suggest.h"
#include "chordlab/tracks.h"
#include "chordlab/voicing.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cassert>
#include <climits>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <tuple>
#include <utility>

namespace chordlab {

namespace {

constexpr std::array<const char*, kNumVariationKinds> kKindNames{
    {"ending", "turnaround", "secondHalf", "colour", "halfTime", "doubleTime"}};

constexpr std::array<const char*, kNumVariationKinds> kKindLabels{
    {"Different ending", "Turnaround", "New second half", "New colour", "Half time", "Double time"}};

constexpr int kNumLevels = 7;
constexpr std::size_t kMaxPresetTakes = 3;  // Q7

// --- Chords as small integers ---------------------------------------------------------------

int typeCount() {
    static const int count = static_cast<int>(allChordTypes().size());
    return count;
}

int typeIndex(const ChordType* type) {
    assert(type != nullptr);
    return static_cast<int>(type - allChordTypes().data());
}

/// A chord as one integer, root-major: 0 .. 12 * typeCount() - 1.
int chordIndex(const Chord& c) {
    return pitchClassOf(c.root) * typeCount() + typeIndex(c.type);
}

/// The type's intervals modulo 12 as a bit set, computed.
unsigned computeIntervalMask(const ChordType& type) {
    unsigned mask = 0;
    for (const int interval : type.intervals) {
        mask |= 1u << static_cast<unsigned>(interval % 12);
    }
    return mask;
}

/// D5's quality of an interval set.
ChordQuality qualityOfMask(unsigned mask) {
    const auto has = [mask](int semitones) { return (mask & (1u << static_cast<unsigned>(semitones))) != 0; };
    if (has(4) && has(10)) {
        return ChordQuality::Dominant;
    }
    if (has(4) && has(8)) {
        return ChordQuality::Augmented;
    }
    if (has(4)) {
        return ChordQuality::Major;
    }
    if (has(3) && has(7)) {
        return ChordQuality::Minor;
    }
    if (has(3) && has(6)) {
        return ChordQuality::Diminished;
    }
    if (mask == ((1u << 0) | (1u << 7))) {
        return ChordQuality::Power;
    }
    return ChordQuality::Suspended;
}

/// D5's level of a type, by its id.
ColourLevel levelOfType(const ChordType& type) {
    static const std::array<std::pair<const char*, ColourLevel>, 21> kLevels{{
        {"5", ColourLevel::Power},        {"maj", ColourLevel::Triad},      {"min", ColourLevel::Triad},
        {"dim", ColourLevel::Triad},      {"aug", ColourLevel::Triad},      {"sus2", ColourLevel::Sus},
        {"sus4", ColourLevel::Sus},       {"6", ColourLevel::Sixth},        {"m6", ColourLevel::Sixth},
        {"add9", ColourLevel::Added},     {"madd9", ColourLevel::Added},    {"maj7", ColourLevel::Seventh},
        {"7", ColourLevel::Seventh},      {"m7", ColourLevel::Seventh},     {"m7b5", ColourLevel::Seventh},
        {"dim7", ColourLevel::Seventh},   {"mMaj7", ColourLevel::Seventh},  {"augMaj7", ColourLevel::Seventh},
        {"7sus4", ColourLevel::Seventh},  {"7b5", ColourLevel::Seventh},    {"7#5", ColourLevel::Seventh},
    }};
    for (const auto& [id, level] : kLevels) {
        if (std::string_view(type.id) == id) {
            return level;
        }
    }
    return ColourLevel::Extended;  // the other 18
}

/// What the module reads of a type, computed once per type.
struct TypeFacts {
    unsigned mask;
    ChordQuality quality;
    ColourLevel level;
};

TypeFacts computeFacts(const ChordType& type) {
    const unsigned mask = computeIntervalMask(type);
    return TypeFacts{mask, qualityOfMask(mask), levelOfType(type)};
}

/// The dictionary's index of `type` when `type` is the dictionary's own entry (not a copy), found without
/// subtracting pointers into unrelated objects: std::less orders any two pointers, and the candidate is confirmed by
/// pointer equality.
std::optional<std::size_t> dictionaryIndex(const ChordType& type) {
    const std::vector<ChordType>& all = allChordTypes();
    const ChordType* p = &type;
    const std::less<const ChordType*> before;
    if (before(p, all.data()) || !before(p, all.data() + all.size())) {
        return std::nullopt;
    }
    const auto offset = reinterpret_cast<std::uintptr_t>(p) - reinterpret_cast<std::uintptr_t>(all.data());
    const std::size_t i = offset / sizeof(ChordType);
    if (i >= all.size() || &all[i] != p) {
        return std::nullopt;
    }
    return i;
}

/// The facts of a dictionary entry, by its index. Internal: a `Chord::type` always points into the dictionary
/// (`chord.h`), so callers with a Chord may use this.
const TypeFacts& dictionaryFacts(const ChordType* type) {
    static const std::vector<TypeFacts> facts = [] {
        std::vector<TypeFacts> out;
        for (const ChordType& t : allChordTypes()) {
            out.push_back(computeFacts(t));
        }
        return out;
    }();
    return facts[static_cast<std::size_t>(typeIndex(type))];
}

/// The facts of any type: the table's when `type` is a dictionary entry, else computed from the argument.
TypeFacts factsOf(const ChordType& type) {
    if (const auto i = dictionaryIndex(type)) {
        return dictionaryFacts(&allChordTypes()[*i]);
    }
    return computeFacts(type);
}

unsigned intervalMask(const ChordType& type) {
    return factsOf(type).mask;
}

bool hasInterval(const ChordType& type, int semitones) {
    return (intervalMask(type) & (1u << static_cast<unsigned>(semitones))) != 0;
}

/// The pitch classes of every chord (12 roots by every type) as bit sets, built once.
const std::vector<unsigned>& chordMasks() {
    static const std::vector<unsigned> masks = [] {
        std::vector<unsigned> out(static_cast<std::size_t>(12 * typeCount()));
        for (int root = 0; root < 12; ++root) {
            for (const ChordType& type : allChordTypes()) {
                unsigned mask = 0;
                for (const PitchClass pc : pitchClasses(Chord{root, &type})) {
                    mask |= 1u << static_cast<unsigned>(pc);
                }
                out[static_cast<std::size_t>(chordIndex(Chord{root, &type}))] = mask;
            }
        }
        return out;
    }();
    return masks;
}

/// The chord's pitch classes as a bit set.
unsigned pcMask(const Chord& c) {
    return chordMasks()[static_cast<std::size_t>(chordIndex(c))];
}

/// `pcVoiceLeadingCost` of every ordered pair of chords (by `chordIndex`), filled in as asked, -1 until then. The cost
/// is a pure function of the two chords (no key, no document), so one table serves every cache, document and thread:
/// relaxed atomics, a race writing the same value twice. It holds what a snapshot of a long source with many
/// distinct targets would otherwise recompute every time (an exact bijection over up to seven notes, D19's cost).
std::atomic<std::int16_t>* sharedCosts() {
    static const std::unique_ptr<std::atomic<std::int16_t>[]> table = [] {
        const auto n = static_cast<std::size_t>(12 * typeCount());
        auto t = std::make_unique<std::atomic<std::int16_t>[]>(n * n);
        for (std::size_t i = 0; i < n * n; ++i) {
            t[i].store(-1, std::memory_order_relaxed);
        }
        return t;
    }();
    return table.get();
}

/// The key's scale as a bit set of pitch classes.
unsigned scaleMask(const Key& key) {
    unsigned mask = 0;
    for (const PitchClass pc : scalePitchClasses(key.tonicPc(), key.mode)) {
        mask |= 1u << static_cast<unsigned>(pc);
    }
    return mask;
}

int popcount(unsigned v) {
    int n = 0;
    for (; v != 0; v &= v - 1) {
        ++n;
    }
    return n;
}

/// How many pitch classes of `c` lie outside `key`.
int foreignNotes(const Chord& c, const Key& key) {
    return popcount(pcMask(c) & ~scaleMask(key));
}

// --- D6: the recolouring table -------------------------------------------------------------------

using Cell = std::vector<const char*>;

/// The types D6 lists for `quality` at `level` (Dominant here is the keepDominant row).
Cell recolourCell(ChordQuality quality, ColourLevel level) {
    using L = ColourLevel;
    switch (quality) {
        case ChordQuality::Major:
            switch (level) {
                case L::Triad: return {"maj"};
                case L::Sixth: return {"6"};
                case L::Added: return {"add9"};
                case L::Seventh: return {"maj7", "7"};
                case L::Extended: return {"maj9", "9"};
                case L::Sus: return {"sus4", "sus2"};
                case L::Power: return {"5"};
            }
            break;
        case ChordQuality::Minor:
            switch (level) {
                case L::Triad: return {"min"};
                case L::Sixth: return {"m6"};
                case L::Added: return {"madd9"};
                case L::Seventh: return {"m7"};
                case L::Extended: return {"m9", "m11"};
                case L::Sus: return {"sus4", "sus2"};
                case L::Power: return {"5"};
            }
            break;
        case ChordQuality::Diminished:
            return level == L::Seventh || level == L::Extended ? Cell{"m7b5", "dim7"} : Cell{"dim"};
        case ChordQuality::Augmented:
            return level == L::Seventh || level == L::Extended ? Cell{"7#5", "augMaj7"} : Cell{"aug"};
        case ChordQuality::Suspended:
            switch (level) {
                case L::Seventh: return {"7sus4"};
                case L::Extended: return {"13sus4", "11"};
                case L::Power: return {"5"};
                case L::Triad:
                case L::Sixth:
                case L::Added:
                case L::Sus: return {"sus4", "sus2"};
            }
            break;
        case ChordQuality::Power:
            return {"5"};
        case ChordQuality::Dominant:
            return level == L::Extended ? Cell{"9"} : Cell{"7"};
    }
    assert(false && "chordlab: quality or level outside the enum");
    return {"maj"};
}

// --- D8: scores --------------------------------------------------------------------------------------

int stepWeight(RootMotion motion) {
    switch (motion) {
        case RootMotion::DownFifth: return 6;
        case RootMotion::SemitoneDown: return 0;
        case RootMotion::StepUp: return 4;
        case RootMotion::UpFifth: return 3;
        case RootMotion::SemitoneUp: return 0;
        case RootMotion::ThirdDown: return 2;
        case RootMotion::ThirdUp: return 2;
        case RootMotion::StepDown: return 4;
        case RootMotion::Tritone: return 0;
        case RootMotion::Same: return -30;
    }
    return 0;
}

int pullWeight(RootMotion motion, bool majorThird) {
    switch (motion) {
        case RootMotion::DownFifth: return majorThird ? 30 : 12;
        case RootMotion::SemitoneDown: return majorThird ? 18 : 4;
        case RootMotion::StepUp: return 16;
        case RootMotion::UpFifth: return 14;
        case RootMotion::SemitoneUp: return 8;
        case RootMotion::ThirdDown: return 6;
        case RootMotion::ThirdUp: return 4;
        case RootMotion::StepDown: return 4;
        case RootMotion::Tritone: return -6;
        case RootMotion::Same: return -30;
    }
    return 0;
}

/// A fitting preset resolved in the project key: its chords as written (roots and types; lengths never read).
struct ResolvedPreset {
    const Preset* preset;
    std::vector<Chord> chords;
};

/// One ranked rule candidate.
struct Ranked {
    Chord chord;
    int score;
    int cost;
};

/// The source's events as the stored steps of a take that changes nothing.
std::vector<VariationStoredStep> sourceSteps(const std::vector<ChordEvent>& source) {
    std::vector<VariationStoredStep> out;
    out.reserve(source.size());
    for (const ChordEvent& e : source) {
        out.push_back(VariationStoredStep{e.chord, e.lengthBeats, e.velocity, e.inversion, e.octave, e.manualVoicing,
                                          false, e.toneMoves});
    }
    return out;
}

/// The takes of one kind as they are collected: each new one is kept unless its stored steps equal the source's or an
/// earlier take's (D7, D11), up to `kMaxVariationTakes`.
class TakeList {
public:
    explicit TakeList(const std::vector<ChordEvent>& source) : source_(source), asSource_(sourceSteps(source)) {}

    bool full() const { return takes_.size() >= static_cast<std::size_t>(kMaxVariationTakes); }

    /// Keeps `take` when it is new; whether it was kept.
    bool add(VariationTake take) {
        if (full()) {
            return false;
        }
        std::vector<VariationStoredStep> stored = variationStoredSteps(source_, take);
        if (stored == asSource_ || std::find(seen_.begin(), seen_.end(), stored) != seen_.end()) {
            return false;
        }
        seen_.push_back(std::move(stored));
        takes_.push_back(std::move(take));
        return true;
    }

    std::vector<VariationTake> release() { return std::move(takes_); }

private:
    const std::vector<ChordEvent>& source_;
    std::vector<VariationStoredStep> asSource_;
    std::vector<std::vector<VariationStoredStep>> seen_;
    std::vector<VariationTake> takes_;
};

/// A take that keeps every source chord, with `origin`; the caller changes the positions it replaces.
VariationTake keepAll(const std::vector<ChordEvent>& source, std::string origin) {
    VariationTake take;
    take.steps.reserve(source.size());
    for (const ChordEvent& e : source) {
        take.steps.push_back(VariationStep{e.chord, std::nullopt});
    }
    take.origin = std::move(origin);
    return take;
}

/// The bass pitch class of `c` in inversion `inversion`, at the default register.
int bassPitchClass(const Chord& c, int inversion) {
    return voicing(c, inversion, 0).front() % 12;
}

int circularDistance(int a, int b) {
    const int d = std::abs(a - b) % 12;
    return std::min(d, 12 - d);
}

bool needsTwoChords(VariationKind kind) {
    return kind == VariationKind::Ending || kind == VariationKind::Turnaround || kind == VariationKind::SecondHalf;
}

/// `name` cut to at most `maxBytes` bytes at a UTF-8 character boundary (as the store's `boundedName`).
std::string cutAtCharacter(std::string name, std::size_t maxBytes) {
    if (name.size() <= maxBytes) {
        return name;
    }
    std::size_t cut = maxBytes;
    while (cut > 0 && (static_cast<unsigned char>(name[cut]) & 0xC0) == 0x80) {
        --cut;
    }
    name.resize(cut);
    return name;
}

/// The chord indices [begin, end) of section position `s`.
std::pair<int, int> spanOf(const Document& doc, std::size_t s) {
    const int begin = doc.sections[s].firstEventIndex;
    const int end = s + 1 < doc.sections.size() ? doc.sections[s + 1].firstEventIndex
                                                : static_cast<int>(doc.events.size());
    return {begin, end};
}

std::size_t sectionPosition(const Document& doc, int sectionId) {
    for (std::size_t s = 0; s < doc.sections.size(); ++s) {
        if (doc.sections[s].id == sectionId) {
            return s;
        }
    }
    assert(false && "chordlab: no section with that id");
    return doc.sections.size();
}

enum class Recipe { Sevenths, Add9, Sus, Extensions, Triads };

constexpr std::pair<Recipe, const char*> kRecipes[] = {{Recipe::Sevenths, "sevenths"},
                                                       {Recipe::Add9, "add9"},
                                                       {Recipe::Sus, "sus"},
                                                       {Recipe::Extensions, "extensions"},
                                                       {Recipe::Triads, "triads"}};

/// What `recipe` makes of `original` (D10): the chord recoloured, or `original` itself when the recipe leaves it
/// alone or the recoloured chord has more out-of-key pitch classes.
Chord recipeChord(Recipe recipe, const Chord& original, const Key& key) {
    ChordQuality q = rawQuality(*original.type);
    if (q == ChordQuality::Dominant) {
        q = ChordQuality::Major;  // so a dominant seventh becomes major-family colour, a sus stays sus
    }
    const bool majorOrMinor = q == ChordQuality::Major || q == ChordQuality::Minor;
    std::optional<ColourLevel> level;
    switch (recipe) {
        case Recipe::Sevenths: level = ColourLevel::Seventh; break;
        case Recipe::Add9: level = majorOrMinor ? std::optional(ColourLevel::Added) : std::nullopt; break;
        case Recipe::Sus: level = majorOrMinor ? std::optional(ColourLevel::Sus) : std::nullopt; break;
        case Recipe::Extensions: level = ColourLevel::Extended; break;
        case Recipe::Triads: level = ColourLevel::Triad; break;
    }
    if (!level.has_value()) {
        return original;
    }
    const Chord recoloured = recolour(original.root, q, *level, key, false);
    return foreignNotes(recoloured, key) <= foreignNotes(original, key) ? recoloured : original;
}

/// Smooth bass's inversions (D10): the first chord's stored one, then each the nearest bass to the one before, the
/// lower inversion on a tie.
std::vector<int> smoothBassInversions(const std::vector<ChordEvent>& source) {
    std::vector<int> out{source[0].inversion};
    int bass = bassPitchClass(source[0].chord, source[0].inversion);
    for (std::size_t i = 1; i < source.size(); ++i) {
        const Chord& c = source[i].chord;
        int chosen = 0;
        int nearest = INT_MAX;
        for (int inversion = 0; inversion < inversionCount(c); ++inversion) {
            const int d = circularDistance(bassPitchClass(c, inversion), bass);
            if (d < nearest) {
                nearest = d;
                chosen = inversion;
            }
        }
        out.push_back(chosen);
        bass = bassPitchClass(c, chosen);
    }
    return out;
}

/// Whether smooth bass moves any inversion but the first (D11: a change to the manual flag alone does not count).
bool smoothBassMoves(const std::vector<ChordEvent>& source, const std::vector<int>& inversions) {
    for (std::size_t i = 1; i < source.size(); ++i) {
        if (inversions[i] != source[i].inversion) {
            return true;
        }
    }
    return false;
}

/// Whether New colour has a take over `source`, without building one (D19): some recipe changes some chord (a take
/// with a changed chord is never source-equal, and the first such take is never a duplicate), or smooth bass moves
/// an inversion. Exactly `!colourTakes(key, source).empty()`.
bool colourApplies(const Key& key, const std::vector<ChordEvent>& source) {
    for (const ChordEvent& e : source) {
        for (const auto& recipe : kRecipes) {
            if (recipeChord(recipe.first, e.chord, key) != e.chord) {
                return true;
            }
        }
    }
    return source.size() >= 2 && smoothBassMoves(source, smoothBassInversions(source));
}

thread_local std::uint64_t tTakeGenerations = 0;  // variationTakeGenerations

/// D10's New colour: the five recipes, then smooth bass.
std::vector<VariationTake> colourTakes(const Key& key, const std::vector<ChordEvent>& source) {
    ++tTakeGenerations;
    const std::size_t n = source.size();
    TakeList list(source);
    for (const auto& [recipe, name] : kRecipes) {
        VariationTake take = keepAll(source, name);
        for (std::size_t i = 0; i < n; ++i) {
            take.steps[i].chord = recipeChord(recipe, source[i].chord, key);
        }
        list.add(std::move(take));
    }
    // Smooth bass: inversions only, each bass the nearest to the one before.
    if (n >= 2) {
        VariationTake take = keepAll(source, "smoothBass");
        const std::vector<int> inversions = smoothBassInversions(source);
        for (std::size_t i = 1; i < n; ++i) {
            take.steps[i].inversion = inversions[i];
        }
        if (smoothBassMoves(source, inversions)) {
            // The chain starts from the first chord's stored bass, so that chord is pinned (manual) as well:
            // left automatic, Smooth or Contrary could voice it on another bass and break the chain.
            take.steps[0].inversion = source[0].inversion;
            list.add(std::move(take));
        }
    }
    return list.release();
}

}  // namespace

// --- Names --------------------------------------------------------------------------------------------

const char* variationKindName(VariationKind kind) noexcept {
    const auto i = static_cast<std::size_t>(kind);
    assert(i < kKindNames.size());
    return i < kKindNames.size() ? kKindNames[i] : "";
}

std::optional<VariationKind> variationKindFromName(std::string_view name) noexcept {
    for (std::size_t i = 0; i < kKindNames.size(); ++i) {
        if (name == kKindNames[i]) {
            return static_cast<VariationKind>(i);
        }
    }
    return std::nullopt;
}

const char* variationKindLabel(VariationKind kind) noexcept {
    const auto i = static_cast<std::size_t>(kind);
    assert(i < kKindLabels.size());
    return i < kKindLabels.size() ? kKindLabels[i] : "";
}

// --- Levels and qualities --------------------------------------------------------------------------

ColourLevel colourLevel(const ChordType& type) {
    return factsOf(type).level;
}

ChordQuality rawQuality(const ChordType& type) {
    return factsOf(type).quality;
}

ChordQuality coreQuality(const Chord& chord, const Key& key) {
    const ChordQuality raw = rawQuality(*chord.type);
    if (raw == ChordQuality::Dominant) {
        return ChordQuality::Major;
    }
    if (raw == ChordQuality::Power || raw == ChordQuality::Suspended) {
        const int degree = degreeOf(pitchClassOf(chord.root), key.tonicPc(), key.mode);
        if (degree < 0) {
            return ChordQuality::Major;
        }
        return rawQuality(*diatonicTriad(key, degree).type);  // maj, min, dim or aug
    }
    return raw;
}

Chord recolour(PitchClass root, ChordQuality quality, ColourLevel level, const Key& key, bool keepDominant) {
    if (quality == ChordQuality::Dominant && !keepDominant) {
        quality = ChordQuality::Major;
    }
    const PitchClass r = pitchClassOf(root);
    Chord best{r, nullptr};
    int fewest = INT_MAX;
    for (const char* id : recolourCell(quality, level)) {
        const Chord candidate{r, &chordType(id)};
        const int foreign = foreignNotes(candidate, key);
        if (foreign < fewest) {  // the first on a tie
            fewest = foreign;
            best = candidate;
        }
    }
    return best;
}

std::vector<PoolChord> variationPool(const Key& key) {
    std::vector<PoolChord> pool;
    for (const Chord& c : suggestionPool(key, key)) {  // the browsed key never matters (D8)
        const ChordQuality q = coreQuality(c, key);
        if (q != ChordQuality::Major && q != ChordQuality::Minor && q != ChordQuality::Diminished) {
            continue;
        }
        const PitchClass root = pitchClassOf(c.root);
        const bool listed = std::any_of(pool.begin(), pool.end(),
                                        [&](const PoolChord& p) { return p.root == root && p.quality == q; });
        if (!listed) {
            pool.push_back(PoolChord{root, q});
        }
    }
    return pool;
}

// --- Stored steps ---------------------------------------------------------------------------------------

bool operator==(const VariationStoredStep& a, const VariationStoredStep& b) noexcept {
    return a.chord == b.chord && a.lengthBeats == b.lengthBeats && a.velocity == b.velocity &&
           a.inversion == b.inversion && a.octave == b.octave && a.manualVoicing == b.manualVoicing &&
           a.toneMoves == b.toneMoves;
}

bool operator!=(const VariationStoredStep& a, const VariationStoredStep& b) noexcept {
    return !(a == b);
}

std::vector<VariationStoredStep> variationStoredSteps(const std::vector<ChordEvent>& source,
                                                      const VariationTake& take) {
    assert(take.steps.size() == source.size());
    // Inversions are picked for the bass they give, which a moved note could change: such a take starts without moves.
    const bool picksInversions = std::any_of(take.steps.begin(), take.steps.end(),
                                             [](const VariationStep& s) { return s.inversion.has_value(); });
    std::vector<VariationStoredStep> out;
    out.reserve(source.size());
    for (std::size_t i = 0; i < source.size(); ++i) {
        const ChordEvent& e = source[i];
        const VariationStep& s = take.steps[i];
        if (s.chord != e.chord) {
            // A new chord: the replaced length and velocity, an automatic voicing, no moved notes.
            out.push_back(VariationStoredStep{s.chord, e.lengthBeats, e.velocity, 0, 0, false, true});
            continue;
        }
        VariationStoredStep kept{e.chord, e.lengthBeats * take.lengthFactor, e.velocity, e.inversion, e.octave,
                                 e.manualVoicing, false, picksInversions ? ToneMoves{} : e.toneMoves};
        if (s.inversion.has_value()) {
            kept.inversion = std::clamp(*s.inversion, 0, inversionCount(e.chord) - 1);
            kept.manualVoicing = true;
        }
        out.push_back(kept);
    }
    return out;
}

// --- The cache and the kinds ------------------------------------------------------------------------

struct VariationCache::Impl {
    Key key;
    bool memo;
    unsigned keyMask;
    std::vector<PoolChord> pool;
    std::array<std::vector<Chord>, kNumLevels> candidates;  // the pool recoloured to each level, each chord once
    std::vector<ResolvedPreset> presets;                    // fitting, in table order
    std::vector<int> topAfter;                              // [prev chord * levels + level], -1 unknown
    std::map<std::tuple<int, int, int>, int> counts;        // (source id, kind, target chord)
    std::map<std::pair<int, int>, std::vector<Ranked>> rankedNoTarget;  // (prev chord, level)
    std::map<std::pair<int, int>, std::vector<VariationTake>> presetTakes;  // (source id, kind): borrowed takes

    Impl(const Key& k, bool m) : key(k), memo(m), keyMask(scaleMask(k)), pool(variationPool(k)) {
        for (int l = 0; l < kNumLevels; ++l) {
            std::vector<Chord>& list = candidates[static_cast<std::size_t>(l)];
            for (const PoolChord& p : pool) {
                const Chord c = recolour(p.root, p.quality, static_cast<ColourLevel>(l), key, false);
                if (std::find(list.begin(), list.end(), c) == list.end()) {
                    list.push_back(c);
                }
            }
        }
        for (const Preset& preset : allPresets()) {
            if (!presetFits(preset, key)) {
                continue;
            }
            ResolvedPreset resolved{&preset, {}};
            for (const auto& step : resolvePreset(preset, key)) {
                resolved.chords.push_back(step.first);
            }
            presets.push_back(std::move(resolved));
        }
    }

    int cost(const Chord& a, const Chord& b) {
        if (!memo) {
            return pcVoiceLeadingCost(pitchClasses(a), pitchClasses(b));
        }
        const auto chords = static_cast<std::size_t>(12 * typeCount());
        std::atomic<std::int16_t>& slot =
            sharedCosts()[static_cast<std::size_t>(chordIndex(a)) * chords + static_cast<std::size_t>(chordIndex(b))];
        int known = slot.load(std::memory_order_relaxed);
        if (known < 0) {
            known = pcVoiceLeadingCost(pitchClasses(a), pitchClasses(b));
            slot.store(static_cast<std::int16_t>(known), std::memory_order_relaxed);
        }
        return known;
    }

    int stepScore(const Chord& prev, const Chord& c) {
        const int common = popcount(pcMask(prev) & pcMask(c));
        int score = 8 * std::min(common, 2) - 2 * cost(prev, c) + stepWeight(rootMotion(prev.root, c.root));
        if (rawQuality(*c.type) == ChordQuality::Diminished) {
            score -= 10;
        }
        return score;
    }

    int pullScore(const Chord& c, const Chord& target) {
        return pullWeight(rootMotion(c.root, target.root), hasInterval(*c.type, 4)) - 2 * cost(c, target);
    }

    int keyScore(const Chord& c) const { return (pcMask(c) & ~keyMask) == 0 ? 6 : 0; }

    /// D8's ranking of the slot after `prev` at `level`.
    std::vector<Ranked> rank(const Chord& prev, ColourLevel level, const std::optional<Chord>& target,
                             const std::optional<Chord>& excluded) {
        std::vector<Ranked> ranked;
        for (const Chord& c : candidates[static_cast<std::size_t>(level)]) {
            if (c == prev || (excluded.has_value() && c == *excluded)) {
                continue;
            }
            int score = stepScore(prev, c) + keyScore(c);
            if (target.has_value()) {
                score += pullScore(c, *target);
            }
            ranked.push_back(Ranked{c, score, cost(prev, c)});
        }
        // Pool order is the list's order, so a stable sort leaves exact ties in it.
        std::stable_sort(ranked.begin(), ranked.end(), [](const Ranked& a, const Ranked& b) {
            return a.score != b.score ? a.score > b.score : a.cost < b.cost;
        });
        return ranked;
    }

    /// `rank(prev, level, target, nullopt).front()` without building the ranking: the first candidate of greatest
    /// score, then least cost, in pool order.
    Ranked best(const Chord& prev, ColourLevel level, const std::optional<Chord>& target) {
        std::optional<Ranked> found;
        for (const Chord& c : candidates[static_cast<std::size_t>(level)]) {
            if (c == prev) {
                continue;
            }
            int score = stepScore(prev, c) + keyScore(c);
            if (target.has_value()) {
                score += pullScore(c, *target);
            }
            const Ranked r{c, score, cost(prev, c)};
            if (!found.has_value() || r.score > found->score || (r.score == found->score && r.cost < found->cost)) {
                found = r;
            }
        }
        assert(found.has_value());  // at least seven distinct chords at every level (D12)
        return *found;
    }

    /// `rank(prev, level, nullopt, nullopt)`, memoised by (`prev`, `level`): the first slot of a New second half that
    /// is not its last never depends on the target.
    const std::vector<Ranked>& rankNoTarget(const Chord& prev, ColourLevel level) {
        const auto memoKey = std::make_pair(chordIndex(prev), static_cast<int>(level));
        auto found = rankedNoTarget.find(memoKey);
        if (found == rankedNoTarget.end()) {
            found = rankedNoTarget.emplace(memoKey, rank(prev, level, std::nullopt, std::nullopt)).first;
        }
        return found->second;
    }

    /// The top candidate of the slot after `prev` at `level`, without pull: the inner slots of a New second half
    /// chain, which never depend on the target.
    Chord top(const Chord& prev, ColourLevel level) {
        if (!memo) {
            return best(prev, level, std::nullopt).chord;
        }
        if (topAfter.empty()) {
            topAfter.assign(static_cast<std::size_t>(12 * typeCount() * kNumLevels), -1);
        }
        int& slot = topAfter[static_cast<std::size_t>(chordIndex(prev) * kNumLevels + static_cast<int>(level))];
        if (slot < 0) {
            slot = chordIndex(best(prev, level, std::nullopt).chord);
        }
        return Chord{slot / typeCount(), &allChordTypes()[static_cast<std::size_t>(slot % typeCount())]};
    }

    /// Whether `preset`'s roots, looped, open as `source`'s first `count` do.
    static bool opensLike(const ResolvedPreset& preset, const std::vector<ChordEvent>& source, std::size_t count) {
        const std::size_t m = preset.chords.size();
        for (std::size_t i = 0; i < count; ++i) {
            if (preset.chords[i % m].root != pitchClassOf(source[i].chord.root)) {
                return false;
            }
        }
        return true;
    }

    /// Different ending's preset-borrowed takes (D10): they never read the target.
    std::vector<VariationTake> endingPresets(const std::vector<ChordEvent>& source) {
        const std::size_t n = source.size();
        TakeList list(source);
        const ColourLevel level = colourLevel(*source[n - 1].chord.type);
        if (n >= 3) {  // a match needs two roots (Q8)
            std::size_t borrowed = 0;
            for (const ResolvedPreset& p : presets) {
                if (borrowed >= kMaxPresetTakes) {
                    break;
                }
                if (!opensLike(p, source, n - 1)) {
                    continue;
                }
                const Chord step = p.chords[(n - 1) % p.chords.size()];
                VariationTake take = keepAll(source, p.preset->id);
                take.steps[n - 1].chord = recolour(step.root, coreQuality(step, key), level, key, false);
                borrowed += list.add(std::move(take)) ? 1 : 0;
            }
        }
        return list.release();
    }

    std::vector<VariationTake> ending(const std::vector<ChordEvent>& source, const Chord& target,
                                      const std::vector<VariationTake>& borrowed) {
        const std::size_t n = source.size();
        TakeList list(source);
        for (const VariationTake& take : borrowed) {
            list.add(take);
        }
        const ColourLevel level = colourLevel(*source[n - 1].chord.type);
        for (const Ranked& r : rank(source[n - 2].chord, level, target, source[n - 1].chord)) {
            if (list.full()) {
                break;
            }
            VariationTake take = keepAll(source, "rule");
            take.steps[n - 1].chord = r.chord;
            list.add(std::move(take));
        }
        return list.release();
    }

    std::vector<VariationTake> turnaround(const std::vector<ChordEvent>& source, const Chord& target) {
        const std::size_t n = source.size();
        const std::size_t k = n >= 4 ? 2 : 1;
        TakeList list(source);
        const auto levelAt = [&](std::size_t j) { return colourLevel(*source[n - k + j].chord.type); };
        std::size_t borrowed = 0;
        for (const ResolvedPreset& p : presets) {
            if (borrowed >= kMaxPresetTakes) {
                break;
            }
            const std::size_t m = p.chords.size();
            if (m < k + 1 || p.chords.front().root != pitchClassOf(target.root)) {
                continue;  // matched by the target's root (Q6), no prefix match (Q8)
            }
            const Chord& last = p.chords.back();
            const RootMotion home = rootMotion(last.root, p.chords.front().root);
            if (!hasInterval(*last.type, 4) ||
                (home != RootMotion::DownFifth && home != RootMotion::SemitoneDown && home != RootMotion::StepUp)) {
                continue;
            }
            VariationTake take = keepAll(source, p.preset->id);
            for (std::size_t j = 0; j < k; ++j) {
                const Chord& step = p.chords[m - k + j];
                take.steps[n - k + j].chord = recolour(step.root, rawQuality(*step.type), levelAt(j), key, true);
            }
            borrowed += list.add(std::move(take)) ? 1 : 0;
        }
        const int t = pitchClassOf(target.root);
        using Q = ChordQuality;
        using Rule = std::vector<std::pair<int, Q>>;
        const std::vector<Rule> rules =
            k == 1 ? std::vector<Rule>{{{7, Q::Dominant}}, {{10, Q::Major}}, {{1, Q::Dominant}}}
                   : std::vector<Rule>{{{2, Q::Minor}, {7, Q::Dominant}},
                                       {{5, Q::Minor}, {7, Q::Dominant}},
                                       {{8, Q::Major}, {10, Q::Major}},
                                       {{2, Q::Minor}, {1, Q::Dominant}},
                                       {{2, Q::Dominant}, {7, Q::Dominant}}};
        for (const Rule& rule : rules) {
            if (list.full()) {
                break;
            }
            VariationTake take = keepAll(source, "rule");
            for (std::size_t j = 0; j < k; ++j) {
                take.steps[n - k + j].chord =
                    recolour(pitchClassOf(t + rule[j].first), rule[j].second, levelAt(j), key, true);
            }
            list.add(std::move(take));
        }
        return list.release();
    }

    /// New second half's preset-borrowed takes (D10): they never read the target.
    std::vector<VariationTake> secondHalfPresets(const std::vector<ChordEvent>& source) {
        const std::size_t n = source.size();
        const std::size_t h = std::max<std::size_t>(1, n / 2);
        TakeList list(source);
        const auto levelAt = [&](std::size_t i) { return colourLevel(*source[i].chord.type); };
        if (h >= 2) {  // a match needs two roots (Q8)
            std::size_t borrowed = 0;
            for (const ResolvedPreset& p : presets) {
                if (borrowed >= kMaxPresetTakes) {
                    break;
                }
                if (!opensLike(p, source, h)) {
                    continue;
                }
                VariationTake take = keepAll(source, p.preset->id);
                for (std::size_t i = h; i < n; ++i) {
                    const Chord& step = p.chords[i % p.chords.size()];
                    take.steps[i].chord = recolour(step.root, coreQuality(step, key), levelAt(i), key, false);
                }
                borrowed += list.add(std::move(take)) ? 1 : 0;
            }
        }
        return list.release();
    }

    std::vector<VariationTake> secondHalf(const std::vector<ChordEvent>& source, const Chord& target,
                                          const std::vector<VariationTake>& borrowed) {
        const std::size_t n = source.size();
        const std::size_t h = std::max<std::size_t>(1, n / 2);
        TakeList list(source);
        for (const VariationTake& take : borrowed) {
            list.add(take);
        }
        const auto levelAt = [&](std::size_t i) { return colourLevel(*source[i].chord.type); };
        const bool lastSlot = h == n - 1;
        std::vector<Ranked> withPull;
        if (lastSlot || !memo) {
            withPull = rank(source[h - 1].chord, levelAt(h), lastSlot ? std::optional<Chord>(target) : std::nullopt,
                            std::nullopt);
        }
        const std::vector<Ranked>& first =
            lastSlot || !memo ? withPull : rankNoTarget(source[h - 1].chord, levelAt(h));
        for (const Ranked& r : first) {
            if (list.full()) {
                break;
            }
            VariationTake take = keepAll(source, "rule");
            take.steps[h].chord = r.chord;
            Chord prev = r.chord;
            for (std::size_t j = h + 1; j < n; ++j) {
                // Greedy: the top candidate after the previous slot; the last slot adds the pull into the target.
                prev = j + 1 < n ? top(prev, levelAt(j)) : best(prev, levelAt(j), target).chord;
                take.steps[j].chord = prev;
            }
            list.add(std::move(take));
        }
        return list.release();
    }

    std::vector<VariationTake> colour(const std::vector<ChordEvent>& source) const { return colourTakes(key, source); }

    /// The preset-borrowed takes of Different ending or New second half over `source`, memoised by (`sourceId`,
    /// `kind`) when the cache memoises and `sourceId` is given (D19: they never read the target).
    std::vector<VariationTake> borrowedTakes(const std::vector<ChordEvent>& source, VariationKind kind,
                                             std::optional<int> sourceId) {
        const auto build = [&] {
            return kind == VariationKind::Ending ? endingPresets(source) : secondHalfPresets(source);
        };
        if (!memo || !sourceId.has_value()) {
            return build();
        }
        const auto memoKey = std::make_pair(*sourceId, static_cast<int>(kind));
        auto found = presetTakes.find(memoKey);
        if (found == presetTakes.end()) {
            found = presetTakes.emplace(memoKey, build()).first;
        }
        return found->second;
    }

    std::vector<VariationTake> takes(const std::vector<ChordEvent>& source, const Chord& target, VariationKind kind,
                                     std::optional<int> sourceId = std::nullopt) {
        if (source.empty() || variationBlock(key, source, kind, /*colourChecked=*/true).has_value()) {
            return {};
        }
        if (kind != VariationKind::Colour) {
            ++tTakeGenerations;  // New colour counts in colourTakes, wherever that is called from
        }
        std::vector<VariationTake> out;
        switch (kind) {
            case VariationKind::Ending: out = ending(source, target, borrowedTakes(source, kind, sourceId)); break;
            case VariationKind::Turnaround: out = turnaround(source, target); break;
            case VariationKind::SecondHalf:
                out = secondHalf(source, target, borrowedTakes(source, kind, sourceId));
                break;
            case VariationKind::Colour: out = colour(source); break;
            case VariationKind::HalfTime:
            case VariationKind::DoubleTime: {
                VariationTake take = keepAll(source, "pace");
                take.lengthFactor = kind == VariationKind::HalfTime ? 2.0 : 0.5;
                out.push_back(std::move(take));
                break;
            }
        }
        assert(!out.empty() || kind == VariationKind::Colour);  // availability is exact (D12)
        return out;
    }

    static std::optional<std::string> variationBlock(const Key& key, const std::vector<ChordEvent>& source,
                                                     VariationKind kind, bool colourChecked);
};

std::optional<std::string> VariationCache::Impl::variationBlock(const Key& key, const std::vector<ChordEvent>& source,
                                                                VariationKind kind, bool colourChecked) {
    if (needsTwoChords(kind) && source.size() < 2) {
        return std::string("needs two chords");
    }
    if (kind == VariationKind::DoubleTime &&
        std::any_of(source.begin(), source.end(), [](const ChordEvent& e) { return e.lengthBeats < 0.5; })) {
        return std::string("a chord would be shorter than a quarter beat");
    }
    if (kind == VariationKind::HalfTime &&
        std::any_of(source.begin(), source.end(), [](const ChordEvent& e) { return e.lengthBeats > 32.0; })) {
        return std::string("a chord would be longer than 64 beats");
    }
    if (kind == VariationKind::Colour && !colourChecked) {
        if (!colourApplies(key, source)) {
            return std::string("no take fits");
        }
    }
    return std::nullopt;
}

VariationCache::VariationCache(const Key& key, bool memo) : impl_(std::make_unique<Impl>(key, memo)) {}

VariationCache::~VariationCache() = default;

const Key& VariationCache::key() const noexcept {
    return impl_->key;
}

int VariationCache::cost(const Chord& a, const Chord& b) {
    return impl_->cost(a, b);
}

std::vector<VariationTake> VariationCache::takes(const std::vector<ChordEvent>& source, const Chord& target,
                                                 VariationKind kind, std::optional<int> sourceId) {
    return impl_->takes(source, target, kind, sourceId);
}

int VariationCache::takeCount(int sourceId, const std::vector<ChordEvent>& source, const Chord& target,
                              VariationKind kind) {
    if (!impl_->memo) {
        return static_cast<int>(takes(source, target, kind).size());
    }
    const bool readsTarget =
        kind == VariationKind::Ending || kind == VariationKind::Turnaround || kind == VariationKind::SecondHalf;
    const auto memoKey = std::make_tuple(sourceId, static_cast<int>(kind), readsTarget ? chordIndex(target) : -1);
    const auto found = impl_->counts.find(memoKey);
    if (found != impl_->counts.end()) {
        return found->second;
    }
    const int count = static_cast<int>(impl_->takes(source, target, kind, sourceId).size());
    impl_->counts.emplace(memoKey, count);
    return count;
}

std::uint64_t variationTakeGenerations() noexcept {
    return tTakeGenerations;
}

std::vector<VariationTake> variationTakes(const Key& key, const std::vector<ChordEvent>& source, const Chord& target,
                                          VariationKind kind) {
    return VariationCache(key, false).takes(source, target, kind);
}

std::optional<std::string> variationBlock(const Key& key, const std::vector<ChordEvent>& source, VariationKind kind) {
    return VariationCache::Impl::variationBlock(key, source, kind, false);
}

std::vector<Chord> rankedVariationCandidates(const Key& key, const Chord& prev, ColourLevel level,
                                             const std::optional<Chord>& target, const std::optional<Chord>& excluded,
                                             std::vector<int>* scores) {
    VariationCache::Impl impl(key, false);
    std::vector<Chord> out;
    if (scores != nullptr) {
        scores->clear();
    }
    for (const Ranked& r : impl.rank(prev, level, target, excluded)) {
        out.push_back(r.chord);
        if (scores != nullptr) {
            scores->push_back(r.score);
        }
    }
    return out;
}

// --- In a document -------------------------------------------------------------------------------------

std::vector<ChordEvent> sectionChords(const Document& doc, int sectionId) {
    const auto [begin, end] = spanOf(doc, sectionPosition(doc, sectionId));
    return std::vector<ChordEvent>(doc.events.begin() + begin, doc.events.begin() + end);
}

Chord variationTarget(const Document& doc, int sectionId) {
    const std::size_t s = sectionPosition(doc, sectionId);
    if (s + 1 < doc.sections.size()) {
        return doc.events[static_cast<std::size_t>(doc.sections[s + 1].firstEventIndex)].chord;
    }
    return doc.events.front().chord;  // the last section leads round to the start
}

VariationPlan variationSteps(const Document& doc, int sourceId, const VariationTake& take) {
    const std::vector<ChordEvent> source = sectionChords(doc, sourceId);
    VariationPlan plan;
    plan.steps = variationStoredSteps(source, take);
    plan.lengthFactor = take.lengthFactor;
    const std::vector<VariationStoredStep> unchanged = sourceSteps(source);
    for (std::size_t i = 0; i < source.size(); ++i) {
        if (plan.steps[i] != unchanged[i]) {
            plan.changed.push_back(static_cast<int>(i));
        }
    }
    return plan;
}

VariationNotes variationNotes(const Document& doc, int sourceId, int at, const VariationPlan& plan) {
    const auto [begin, end] = spanOf(doc, sectionPosition(doc, sourceId));
    assert(static_cast<std::size_t>(end - begin) == plan.steps.size());
    assert(at >= 0 && static_cast<std::size_t>(at) <= doc.events.size());
    const std::vector<std::int32_t> boundaries = chordBoundaryTicks(doc);
    // The destination timeline, as `chordBoundaryTicks` would compute it for the candidate: the beats of every chord
    // before `at`, then the new lengths, each cumulative beat rounded once.
    double beat = 0.0;
    for (int i = 0; i < at; ++i) {
        beat += doc.events[static_cast<std::size_t>(i)].lengthBeats;
    }
    std::vector<std::int64_t> destination{std::lround(beat * kFeelTicksPerBeat)};
    for (const VariationStoredStep& s : plan.steps) {
        beat += s.lengthBeats;
        destination.push_back(std::lround(beat * kFeelTicksPerBeat));
    }
    const double f = plan.lengthFactor;
    VariationNotes out;
    out.specs.reserve(plan.steps.size());
    for (std::size_t j = 0; j < plan.steps.size(); ++j) {
        const VariationStoredStep& s = plan.steps[j];
        ChordSpec spec{s.chord, s.lengthBeats, s.velocity, s.inversion, s.octave, s.manualVoicing, {}, s.toneMoves};
        if (!s.harmonicChange) {
            const ChordEvent& from = doc.events[static_cast<std::size_t>(begin) + j];
            const std::int64_t span = boundaries[static_cast<std::size_t>(begin) + j + 1] -
                                      boundaries[static_cast<std::size_t>(begin) + j];
            const std::int64_t start = destination[j];
            const std::int64_t newSpan = destination[j + 1] - destination[j];
            for (const Track& t : doc.tracks) {
                for (const TrackNote& n : t.notes) {
                    if (n.anchorEventId != from.id) {
                        continue;
                    }
                    std::int64_t offset = 0;
                    if (n.offsetTick < span) {  // active: stays active
                        offset = std::min(static_cast<std::int64_t>(std::floor(n.offsetTick * f)), newSpan - 1);
                    } else {  // inactive: stays inactive, if the domain leaves room for that
                        if (start + newSpan > kMaxNoteTick - kMinTrackNoteTicks) {
                            out.specs.clear();
                            out.domainEnd = true;
                            return out;
                        }
                        offset = std::max(static_cast<std::int64_t>(std::llround(n.offsetTick * f)), newSpan);
                    }
                    const std::int64_t length =
                        std::max<std::int64_t>(kMinTrackNoteTicks, std::llround(n.lengthTicks * f));
                    spec.notes.push_back(ChordNoteSpec{LaneRef{t.id, t.name, t.role}, offset, length, n.pitch,
                                                       n.velocity});
                }
            }
        }
        out.specs.push_back(std::move(spec));
    }
    return out;
}

bool operator==(const VariationRecordSummary& a, const VariationRecordSummary& b) {
    return a.kind == b.kind && a.take == b.take && a.takeCount == b.takeCount && a.next == b.next &&
           a.source == b.source && a.reason == b.reason;
}

bool operator==(const SectionVariationSummary& a, const SectionVariationSummary& b) {
    return a.blocks == b.blocks && a.record == b.record;
}

namespace {

using Blocks = std::array<std::optional<std::string>, kNumVariationKinds>;

Blocks blocksOf(const Key& key, const std::vector<ChordEvent>& chords) {
    Blocks out;
    for (int k = 0; k < kNumVariationKinds; ++k) {
        out[static_cast<std::size_t>(k)] = variationBlock(key, chords, static_cast<VariationKind>(k));
    }
    return out;
}

/// D18's record summary, in its order: pace, source gone (`sourceChords` null), blocked (`sourceBlock`), counted.
VariationRecordSummary recordSummary(const SectionVariation& record, const std::vector<ChordEvent>* sourceChords,
                                     const std::optional<std::string>& sourceBlock, const Chord& target,
                                     VariationCache& cache) {
    VariationRecordSummary summary{record.kind, record.take, 0, std::nullopt, record.sourceSectionId, std::nullopt};
    if (record.kind == VariationKind::HalfTime || record.kind == VariationKind::DoubleTime) {
        summary.takeCount = 1;
    } else if (sourceChords == nullptr) {
        summary.reason = "the section it came from is gone";
    } else if (sourceBlock.has_value()) {
        summary.reason = sourceBlock;
    } else {
        summary.takeCount = cache.takeCount(record.sourceSectionId, *sourceChords, target, record.kind);
        assert(summary.takeCount >= 1);  // availability is exact (D12)
        summary.next = (record.take + 1) % summary.takeCount + 1;
    }
    return summary;
}

/// The chord after section `s` (D9): the next section's first, or the document's first after the last section.
const Chord& targetAfter(const Document& doc, std::size_t s) {
    if (s + 1 < doc.sections.size()) {
        return doc.events[static_cast<std::size_t>(doc.sections[s + 1].firstEventIndex)].chord;
    }
    return doc.events.front().chord;
}

}  // namespace

SectionVariationSummary sectionVariationSummary(const Document& doc, int sectionIndex, VariationCache& cache) {
    assert(sectionIndex >= 0 && static_cast<std::size_t>(sectionIndex) < doc.sections.size());
    const auto s = static_cast<std::size_t>(sectionIndex);
    const Section& section = doc.sections[s];
    const auto [begin, end] = spanOf(doc, s);
    const std::vector<ChordEvent> chords(doc.events.begin() + begin, doc.events.begin() + end);
    SectionVariationSummary out;
    out.blocks = blocksOf(cache.key(), chords);
    if (!section.variation.has_value()) {
        return out;
    }
    const SectionVariation& record = *section.variation;
    const auto source = std::find_if(doc.sections.begin(), doc.sections.end(),
                                     [&](const Section& x) { return x.id == record.sourceSectionId; });
    if (source == doc.sections.end()) {
        out.record = recordSummary(record, nullptr, std::nullopt, targetAfter(doc, s), cache);
        return out;
    }
    const std::vector<ChordEvent> sourceChords = sectionChords(doc, record.sourceSectionId);
    out.record = recordSummary(record, &sourceChords, variationBlock(cache.key(), sourceChords, record.kind),
                               targetAfter(doc, s), cache);
    return out;
}

std::vector<SectionVariationSummary> sectionVariationSummaries(const Document& doc, VariationCache& cache) {
    const std::size_t count = doc.sections.size();
    std::vector<std::vector<ChordEvent>> chords(count);
    std::map<int, std::size_t> position;
    std::vector<SectionVariationSummary> out(count);
    for (std::size_t s = 0; s < count; ++s) {
        const auto [begin, end] = spanOf(doc, s);
        chords[s].assign(doc.events.begin() + begin, doc.events.begin() + end);
        position.emplace(doc.sections[s].id, s);
        out[s].blocks = blocksOf(cache.key(), chords[s]);
    }
    for (std::size_t s = 0; s < count; ++s) {
        const std::optional<SectionVariation>& record = doc.sections[s].variation;
        if (!record.has_value()) {
            continue;
        }
        const auto found = position.find(record->sourceSectionId);
        if (found == position.end()) {
            out[s].record = recordSummary(*record, nullptr, std::nullopt, targetAfter(doc, s), cache);
        } else {
            const std::size_t src = found->second;
            out[s].record = recordSummary(*record, &chords[src],
                                          out[src].blocks[static_cast<std::size_t>(record->kind)],
                                          targetAfter(doc, s), cache);
        }
    }
    return out;
}

std::string variationName(const std::vector<Section>& sections, const Section& source) {
    if (isDefaultSectionName(source.name)) {
        return {};  // the store makes the next "Section n"
    }
    std::string base = source.name;
    // A trailing " N", N in 1..99 without a leading zero, counts as a number, when something is left before it.
    const std::size_t space = base.rfind(' ');
    if (space != std::string::npos && space > 0) {
        const std::string digits = base.substr(space + 1);
        const bool number = !digits.empty() && digits.size() <= 2 && digits.front() != '0' &&
                            std::all_of(digits.begin(), digits.end(), [](char c) { return c >= '0' && c <= '9'; });
        if (number) {
            base.resize(space);
        }
    }
    for (int k = 2;; ++k) {
        const std::string suffix = " " + std::to_string(k);
        const std::string candidate =
            cutAtCharacter(base, static_cast<std::size_t>(kMaxSectionNameBytes) - suffix.size()) + suffix;
        const bool taken =
            std::any_of(sections.begin(), sections.end(), [&](const Section& s) { return s.name == candidate; });
        if (!taken) {
            return candidate;
        }
    }
}

}  // namespace chordlab
