#pragma once

#include "chordlab/chord.h"
#include "chordlab/feel.h"
#include "chordlab/generate.h"
#include "chordlab/limits.h"
#include "chordlab/meter.h"
#include "chordlab/pitch.h"
#include "chordlab/relatedness.h"
#include "chordlab/scale.h"
#include "chordlab/tracks.h"
#include "chordlab/voice_leading.h"
#include "chordlab/voicing.h"

#include <cstddef>
#include <cstdint>
#include <deque>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace chordlab {

/// Shortest and longest chord length, in beats. `DocumentStore` clamps every finite length into this range.
constexpr double kMinLengthBeats = 0.25;
constexpr double kMaxLengthBeats = 64.0;

/// Softest and loudest velocity. `DocumentStore` clamps every velocity into this range.
constexpr int kMinVelocity = 1;
constexpr int kMaxVelocity = 127;

/// The id `DocumentStore::appendChord` returns when it appended nothing. No event ever has this id.
constexpr int kNoEventId = -1;

/// How many section colours there are: `DocumentStore` clamps every `Section::colourIndex` into
/// 0..kNumSectionColours-1. Which colour each index is, is the UI's business.
constexpr int kNumSectionColours = 8;

/// The id `DocumentStore::addSection` returns when it added nothing. No section ever has this id.
constexpr int kNoSectionId = -1;

/// Longest section name, in UTF-8 bytes. `DocumentStore::addSection` and `renameSection` cut a longer
/// name down to it at a character boundary; `loadStateJson` and `applyCommandJson` reject a longer one.
/// The bound is what keeps the largest state (`kMaxChords` chords, a section on each) far inside
/// `kMaxJsonBytes` (json_api.h) whatever the names hold; test_json_api.cpp pins that size.
constexpr int kMaxSectionNameBytes = 64;

/// The most chords a document may hold: `appendChord` refuses the next one (`kNoEventId`), `loadStateJson`
/// rejects a state with more, and `replace` asserts. The bound exists so that a compiled document always
/// fits the chord budget of one scheduler snapshot: kMaxChords chords x at most 8 voices (headroom; `voicing`
/// has one note per chord tone, at most 5 today, the ninths) x 2 events (on and off) = 4096 = `kMaxChordEvents`
/// (limits.h; the slot holds the tracks' notes on top, `kMaxSnapshotEvents`). With today's voicings a full
/// document compiles to 2560 events. A feel (feel.h) that would perform more than `kMaxChordEvents` falls back to
/// these block chords, so the bound holds for every feel.
constexpr int kMaxChords = 256;
static_assert(static_cast<std::size_t>(kMaxChords) * 8 * 2 <= kMaxChordEvents,
              "a full document of eight-note chords must fit the chord budget of one scheduler snapshot");

/// One chord of the progression. There is no start field: the progression is a contiguous sequence (D9),
/// so an event starts where the previous one ends (see `Document::startBeatOf`).
/// `id` is stable for the life of the event and unique within a `DocumentStore`; it survives moves,
/// undo and redo, and is never reused after a remove.
/// `chord` holds only a pitch class and a dictionary type. Note spelling is derived at display time from
/// the browsed key, so whatever enharmonic spelling the chord was entered with (Gb vs F#) is not preserved
/// by the document: this is policy, not an omission.
/// `inversion` (0..`inversionCount(chord) - 1`, 0 = root position) and `octave` (`kMinVoicingOctave`..
/// `kMaxVoicingOctave`, 0 = the default register) are the chord's voicing as `voicing` in voicing.h reads
/// them, and `manualVoicing` says the user chose them. `DocumentStore::setInversion` and `setOctave` set
/// the flag along with the value (root position in the default register is a choice like any other), and
/// `resetVoicing` clears all of it, so an event the store was never asked to voice is at 0, 0, not manual
/// until a transpose (`transposeEvents`, transpose.h) moves its `octave` along with its root, flag clear,
/// so that in Off its notes move by exactly the interval, subject to the octave clamp.
/// In Smooth or Contrary, `compile` chooses the voicing of each chord after the first whose manual flag
/// is clear. The first chord and manual chords always keep their stored values (see compiler.h).
/// `toneMoves` are the octave moves of single notes on top of that voicing (`movedVoicing`, voicing.h), one per chord
/// tone, 0 past the chord's tones. An event with any move is manual, always.
struct ChordEvent {
    int id;
    Chord chord;
    double lengthBeats;
    int velocity;
    int inversion = 0;
    int octave = 0;
    bool manualVoicing = false;
    ToneMoves toneMoves{};
};

/// Element by element: `std::array`'s own `==` is not constexpr before C++20.
constexpr bool sameToneMoves(const ToneMoves& a, const ToneMoves& b) noexcept {
    for (std::size_t i = 0; i < a.size(); ++i) {
        if (a[i] != b[i]) {
            return false;
        }
    }
    return true;
}

constexpr bool operator==(const ChordEvent& a, const ChordEvent& b) noexcept {
    return a.id == b.id && a.chord == b.chord && a.lengthBeats == b.lengthBeats && a.velocity == b.velocity &&
           a.inversion == b.inversion && a.octave == b.octave && a.manualVoicing == b.manualVoicing &&
           sameToneMoves(a.toneMoves, b.toneMoves);
}

constexpr bool operator!=(const ChordEvent& a, const ChordEvent& b) noexcept {
    return !(a == b);
}

/// Which lane a note of `insertChords` belongs to (tracks design D21): the track `trackId` when this document has
/// one with that id, else the unique track whose name (cut to `kMaxTrackNameBytes`) and `role` are these, else a new
/// track with that name and role. A copy from this document finds its track by id, a paste into another by name and
/// role.
struct LaneRef {
    std::optional<int> trackId;
    std::string name;
    TrackRole role = TrackRole::Other;
};

/// One note a chord of `insertChords` carries (D21): the chord's start plus `offsetTick` is where it starts (the
/// note is anchored to the chord it inserts), `lengthTicks`, `pitch` and `velocity` as `NoteSpec`'s, clamped as the
/// store clamps them (pitch and velocity, the offset to >= 0 and the derived start into the note domain, then the
/// length against what is left; an offset past the chord's end is kept: the note is inactive, D3). 64-bit ticks.
struct ChordNoteSpec {
    LaneRef lane;
    std::int64_t offsetTick = 0;
    std::int64_t lengthTicks = 0;
    int pitch = 0;
    int velocity = 100;
};

/// One chord for `DocumentStore::insertChords` (strip editing design D1): the chord; its length, the
/// document's new-chord length (`Document::newChordLength`) when absent; its velocity; and a voicing as
/// `ChordEvent` holds it. A given `inversion` or `octave` makes the chord manual so it sounds as stored in every
/// mode, unless `manualVoicing` says otherwise, as `appendChord` does with an inversion;
/// `manualVoicing` alone sets the flag with root position in the default register. `toneMoves` other than 0 make the
/// chord manual whatever `manualVoicing` says; those past the chord's tones are dropped. The store clamps every
/// value as its setters clamp it. `notes` are the track notes the chord carries (D21): the copy and paste of
/// chords with their lanes; empty for a plain insert.
struct ChordSpec {
    Chord chord;
    std::optional<double> lengthBeats = std::nullopt;
    int velocity = 100;
    std::optional<int> inversion = std::nullopt;
    std::optional<int> octave = std::nullopt;
    std::optional<bool> manualVoicing = std::nullopt;
    std::vector<ChordNoteSpec> notes = {};
    ToneMoves toneMoves{};
};

/// The six kinds of section variation (section variations plan D5), in wire order: "ending", "turnaround",
/// "secondHalf", "colour", "halfTime", "doubleTime" (`variationKindName`, variations.h).
enum class VariationKind { Ending, Turnaround, SecondHalf, Colour, HalfTime, DoubleTime };

/// How many `VariationKind`s there are.
constexpr int kNumVariationKinds = 6;

/// The most takes a kind offers (plan D7): a record's `take` is in 0..kMaxVariationTakes-1.
constexpr int kMaxVariationTakes = 6;

/// What makes a section a variation of another (section variations plan D1): its kind, the take it holds
/// (0..kMaxVariationTakes-1) and the id of the section it came from, which may be gone (the greyed case) but is in
/// 1..INT_MAX-1 and never the section's own id (`sectionsWellFormed`). Undoable content, as the section is.
struct SectionVariation {
    VariationKind kind = VariationKind::Ending;
    int take = 0;
    int sourceSectionId = 0;
};

constexpr bool operator==(const SectionVariation& a, const SectionVariation& b) noexcept {
    return a.kind == b.kind && a.take == b.take && a.sourceSectionId == b.sourceSectionId;
}

constexpr bool operator!=(const SectionVariation& a, const SectionVariation& b) noexcept {
    return !(a == b);
}

/// A named, coloured stretch of the progression (P2-D6). It starts on the chord at `firstEventIndex` and
/// runs up to the next section's start (or the end of the progression), so a section is never empty.
/// The first section always starts at 0, so when there are sections they partition the whole sequence
/// and every chord is in exactly one; a document without sections behaves as one unnamed section
/// (`compileSection`). `id` is stable for the life of the section and unique within a `DocumentStore`;
/// it survives chord edits, undo and redo, and is never reused after a remove. It is in 1..INT_MAX-1:
/// the store derives its next id as the largest plus one (`replace`), which must not overflow.
/// `colourIndex` is in 0..kNumSectionColours-1. `name` is any UTF-8 string of at most
/// `kMaxSectionNameBytes` bytes. `variation` says the section is a variation of another (section variations plan
/// D1-D3): set by `placeVariation`, kept through hand edits, renames, colour changes, moves and the source's removal,
/// cleared by a preset Replace on the section (`loadIntoSection`), and gone with the section; an `addSection` inside
/// it leaves the record on the first part.
struct Section {
    int id;
    std::string name;
    int colourIndex;
    int firstEventIndex;
    std::optional<SectionVariation> variation{};
};

inline bool operator==(const Section& a, const Section& b) noexcept {
    return a.id == b.id && a.name == b.name && a.colourIndex == b.colourIndex &&
           a.firstEventIndex == b.firstEventIndex && a.variation == b.variation;
}

inline bool operator!=(const Section& a, const Section& b) noexcept {
    return !(a == b);
}

/// The whole editable state of a project: the two keys, the progression, its sections, the tracks of notes over
/// it (tracks.h), the voice-leading mode, the transport toggles, the palette's relation mode, the key-transpose switch
/// and hint flag, the MIDI Thru switch, the new-chord length and the chords lane's mute and solo. Plain data
/// so that `DocumentStore` can snapshot it for undo; mutate it through the store, not directly.
///
/// Undo scope: `events`, `sections`, `tracks`, `projectKey`, `voiceLeading`, `progressionOctave`, `feel` and
/// `meter` are undoable. The voice-leading mode and the progression octave can change the notes `compile`
/// produces. `browsedKey`, `progressionLoop`, `followHost`, `relationMode`, `transposeWithKey`, `keyHintSeen`,
/// `midiThru`, `newChordBeats`, `chordsMuted` and `chordsSolo` are live session state, and so are each track's own
/// `mute`, `solo`, `takes` and `recent` (kept by track id; a track's `generated` is undoable content,
/// generate takes design K6, K15): changing them never creates history, and undo/redo
/// leave their current values alone while restoring the rest, with one exception: a `browsedKey` equal to
/// `projectKey` (home) follows the project key wherever it changes, through `setProjectKey`, `undo` and `redo`,
/// so the palette never stays on a key the project just left.
struct Document {
    Key projectKey{{'C', 0}, Mode::Ionian};
    Key browsedKey{{'C', 0}, Mode::Ionian};
    std::vector<ChordEvent> events;  // playback order; chords abut, no gaps
    std::vector<Section> sections;   // sorted by firstEventIndex, strictly increasing from 0, each < events.size()
    VoiceLeading voiceLeading = VoiceLeading::Off;  // how compile chooses voicings (compiler.h)
    /// whole octaves every chord sounds away from its voicing (compiler.h); undoable; in
    /// `kMinProgressionOctave`..`kMaxProgressionOctave` (voicing.h)
    int progressionOctave = 0;
    Feel feel;                       // how the chords are played (feel.h); undoable
    Meter meter;                     // time signature, 4/4 by default; undoable
    bool progressionLoop = true;
    bool followHost = true;
    RelationMode relationMode = RelationMode::Blend;  // what sizes the palette cells (relatedness.h, R5)
    bool transposeWithKey = false;  // live, persisted: a tonic change of the project key transposes the sequence
    bool keyHintSeen = false;       // live, persisted: the one-time "chords kept their notes" hint has shown
    bool midiThru = true;           // live, persisted: the plug-in passes the MIDI it hears to its output
    /// live, persisted: how long a chord added without a length lasts, in beats, on the quarter-beat grid
    /// inside [kMinLengthBeats, kMaxLengthBeats] (`snapNewChordBeats`); nullopt: one bar of the meter (D3)
    std::optional<double> newChordBeats;
    /// tracks of notes anchored to the chords (tracks design D1, D3); undoable; at most `kMaxTracks`
    std::vector<Track> tracks;
    bool chordsMuted = false;  // live, persisted: the chords lane is muted (D8)
    bool chordsSolo = false;   // live, persisted: the chords lane is soloed (D8)

    /// Beat at which the event at `index` starts: the sum of the lengths before it. `index` must be in
    /// 0..events.size(); `startBeatOf(events.size())` is `endBeat()`.
    double startBeatOf(int index) const;

    /// Beat at which the progression ends: the sum of every length (0 for an empty progression).
    double endBeat() const;

    /// How long a chord added without a length lasts (`appendChord`, `insertChords`, D3): `newChordBeats` when
    /// set, else one bar of `meter`, `barTicks(meter) / kFeelTicksPerBeat` beats (4 in 4/4, 3 in 3/4 and 6/8,
    /// 3.5 in 7/8). A meter change moves the second, never the first.
    double newChordLength() const;

    /// Position in `sections` of the section the event at `eventIndex` belongs to: the last section that
    /// starts at or before it. -1 when there are no sections (the first section starts at 0, so otherwise
    /// every event is in one). `eventIndex` must be in 0..events.size()-1.
    int sectionIndexOf(int eventIndex) const;
};

/// Compares every field, live state included.
inline bool operator==(const Document& a, const Document& b) noexcept {
    return a.projectKey == b.projectKey && a.browsedKey == b.browsedKey && a.events == b.events &&
           a.sections == b.sections && a.voiceLeading == b.voiceLeading &&
           a.progressionOctave == b.progressionOctave &&
           a.feel == b.feel && a.meter == b.meter &&
           a.progressionLoop == b.progressionLoop && a.followHost == b.followHost &&
           a.relationMode == b.relationMode && a.transposeWithKey == b.transposeWithKey &&
           a.keyHintSeen == b.keyHintSeen && a.midiThru == b.midiThru && a.newChordBeats == b.newChordBeats &&
           a.tracks == b.tracks && a.chordsMuted == b.chordsMuted && a.chordsSolo == b.chordsSolo;
}

inline bool operator!=(const Document& a, const Document& b) noexcept {
    return !(a == b);
}

/// True when `doc.sections` satisfies the section invariants: sorted strictly by `firstEventIndex` with
/// the first at 0 and every index a position of the progression (so no sections on an empty one),
/// colours in 0..kNumSectionColours-1, ids in 1..INT_MAX-1 and distinct, names of at most
/// `kMaxSectionNameBytes` bytes, and every variation record with one of the six kinds, a take in
/// 0..kMaxVariationTakes-1 and a source in 1..INT_MAX-1 other than the section's own id (the source need not exist).
/// What `DocumentStore::replace` asserts, and what a loader taking a document from outside the process must check
/// before calling it.
bool sectionsWellFormed(const Document& doc);

/// True when `name` has the form of a section name the store makes up (`addSection` and the progression loads
/// without a name): exactly "Section " followed by a decimal number in 1..`kMaxChords` without a leading zero
/// ("Section 1", "Section 256"; not "Section 0", "Section 01", "section 1" or "Section 1 "). The bound is the most
/// sections a document can hold, so a typed "Section 300" is never taken for one. Section presets read it (json_api.h's
/// `loadPresetAtSection`): a replaced section whose name is still such a default takes the preset's name. A name the
/// user typed that happens to match counts as a default too; the store keeps no record of where a name came from.
/// Recognition is bounded, generation is not: a default skips names already taken, so a default can come out above
/// "Section 256" whenever the names below it are taken, by names the user typed or by defaults the store made earlier
/// as sections came and went (remove a section and add one again without a name, more than once). This answers false
/// for such a name ("Section 257"), and a preset replacing that section keeps it. That needs many sections and many
/// removals, so it is rare, and accepted.
bool isDefaultSectionName(std::string_view name);

/// `beats` on the new-chord length's grid (D3): rounded to the nearest quarter beat (halves away from zero),
/// then clamped to [kMinLengthBeats, kMaxLengthBeats]: 1.3 is 1.25, 1.375 is 1.5, 0.1 is 0.25, 100 is 64.
/// `beats` must be finite. What `DocumentStore::setNewChordLength` and `loadStateJson` store.
double snapNewChordBeats(double beats);

/// One note for `DocumentStore::insertNotes` (tracks design D4): an absolute start, which the store clamps and
/// then resolves to its owning chord and offset, and a length, pitch and velocity it clamps (D1). 64-bit ticks,
/// so every value clamps in the store without a narrowing step anywhere.
struct NoteSpec {
    int pitch;
    std::int64_t startTick;
    std::int64_t lengthTicks;
    int velocity = 100;
};

/// One note's change for `DocumentStore::updateNotes`: the note `id` and the fields to set, absolute values
/// clamped as `NoteSpec`'s; an absent field keeps the note's value.
struct NoteEdit {
    int id;
    std::optional<int> pitch;
    std::optional<std::int64_t> startTick;
    std::optional<std::int64_t> lengthTicks;
    std::optional<int> velocity;
};

/// How `DocumentStore::appendProgression` / `replaceProgression` would place a batch of chords: after the
/// last chord, or instead of every chord and section.
enum class ProgressionLoad { Append, Replace };

/// Why `DocumentStore::progressionRefusal` says a batch would be refused, `None` when it would be
/// accepted: an empty batch, a NaN or infinite length, more than `kMaxChords` chords in the result, an
/// event id counter that cannot hand out one id per chord, or a section id counter that cannot hand out
/// the one or two section ids the load needs.
enum class ProgressionRefusal { None, Empty, NonFiniteLength, DocumentFull, EventIdsExhausted, SectionIdsExhausted };

/// Where `DocumentStore::loadIntoSection` puts a batch of chords against a section: instead of the section's chords
/// (`Replace`), or as a new section just before it (`Before`) or just after it (`After`).
enum class SectionPlace { Replace, Before, After };

/// Owns a `Document` and its undo/redo history.
///
/// Undoable state is `Document::events`, `Document::sections`, `Document::tracks`, `Document::projectKey`,
/// `Document::voiceLeading`, `Document::progressionOctave`, `Document::feel` and `Document::meter`. Every mutation
/// that changes any of them pushes the previous document onto the undo stack and clears the redo stack. A call that
/// changes nothing (an unknown id, a value equal to the current one after clamping, a move to the chord's current
/// position, a rejected argument) pushes nothing and leaves the redo stack intact.
/// `browsedKey`, `progressionLoop`, `followHost`, `relationMode`, `transposeWithKey`, `keyHintSeen`,
/// `midiThru` and `newChordBeats` are live state: their setters never touch the history, and `undo()`/`redo()` keep their current values
/// while restoring the undoable state, except that a browsed key equal to the project key (home) follows the
/// project key they restore, as it follows `setProjectKey`, so that a key change, undone or redone, never
/// leaves the palette on the old key. So is the selection (strip editing design D2), which lives in the store
/// rather than the document: an ordered set of event ids in strip order (`selectedEventIds`) with one of them
/// the anchor (`selectedEventId`), kept across edits, undo and redo for as long as each selected event exists
/// (an id whose event goes is dropped; a dropped anchor moves to the nearest selected block that is left, the
/// next one in strip order, else the one before), never restored by undo and never persisted (`stateJson`
/// leaves it out). The lane flags (tracks design D8: `chordsMuted`, `chordsSolo` and each track's `mute` and
/// `solo`, kept by track id; a track's `takes` and `recent` too) are live state too, and so is the note selection
/// (D5, `noteSelection`), kept as the chord selection is, and so is the fit target (fit design F8, `fitTarget`):
/// the track and the chord a fit list is open on, kept across edits, undo and redo while both exist, cleared when a
/// commit, undo or redo removes either, never persisted.
/// The history holds at most `kMaxUndoDepth` snapshots; beyond that the oldest is dropped.
/// Event ids are handed out from a counter that starts at `firstId` (1 by default), only ever increases
/// and is not part of the undoable state, so an id is never reused even after undo or redo. Section ids,
/// track ids and note ids (unique across all tracks) come from counters of their own (each starting at 1) with
/// the same rules.
///
/// The content revision (`revision`, tracks design D4) counts changes of the undoable state: it starts at 1 and
/// moves by one after every commit that changed the document (chord, section, key, feel and track edits alike),
/// after every successful `undo` and `redo` and after every `replace`; a refused or no-op call, an undo or redo
/// with nothing to do, a live-state setter, a selection change and a fit target change leave it as it is. It is never reused within
/// a store, so a revision names one document state.
///
/// Track and note edits report a refusal through a trailing `std::string* refusal` (may be null). The string is
/// cleared on entry; on a refusal (invalid arguments, a limit, exhausted ids) the edit returns its failure value
/// (false, an empty vector or `kNoTrackId`), changes nothing (no history, no counter, no revision) and writes a
/// short human-readable reason; on a mere no-op (valid, but nothing would change) it returns false (or the empty
/// vector) and leaves the string empty. So a caller tells "refused" (non-empty reason) from "nothing to do".
/// Every one of them runs `validateTracks` (D7) on its candidate document with the counters it will publish, after
/// its own checks, and refuses with the validator's message when that fails (for example "At most 8 track notes
/// can sound at once"); document and counters are then published together.
///
/// The chord timing edits (`appendChord`, `insertChords`, `appendProgression`, `replaceProgression`, `loadIntoSection`,
/// `moveChord`, `setLength`, `setLengths`, `removeChord`, `removeChords`) carry the notes (tracks design D3, ripple): a
/// note stores its chord (`TrackNote::anchorEventId`) and its offset into it, so its position follows the chord and
/// nothing about the note changes; a chord that gets shorter leaves the notes past its new end inactive (kept, neither
/// played nor counted by the playback limits) and lengthening it makes them active again. A removed chord takes the
/// notes it owns along, inactive ones included (ownership follows the start only, so an earlier chord's note sounding
/// into it stays), and `replaceProgression` removes every note (the tracks stay). Each of them re-sorts every track's
/// notes by (derived start, pitch, id) against the new boundaries, runs `validateTracks` on its candidate and, when
/// that fails (moved or reactivated notes past `kMaxTrackPolyphony` or `kMaxTrackOnsetsPerBeat`, or past the note
/// range, D10), refuses whole: no history, no counter consumed, no revision, the selections unchanged, and a refusal in
/// chord terms (D17a): "That change would leave more than N track notes sounding at once" (N = `kMaxTrackPolyphony`),
/// "That change would leave more than M track notes starting within one beat" (M = `kMaxTrackOnsetsPerBeat`) or "That
/// change would move a track note past the end of what ChordLab can hold" (the note range); any other validator failure
/// keeps the validator's text. The track edits and state loads keep the validator's per-note messages. They report
/// through the same trailing `std::string* refusal` channel as the track edits: a refusal returns the failure value
/// with a non-empty reason, a no-op the failure value with an empty one. Notes are never shortened or moved to make an
/// edit fit.
///
/// Sections follow the chords they start on, except that the first section is pinned to the start of the
/// sequence: `moveChord` keeps every section on its start chord and re-sorts the list by the new indices,
/// but keeps the first section at 0 when nothing else starts there; `removeChord` moves the sections
/// after the removed chord up one index and drops a section whose start chord went, except the first,
/// which stays on the new first chord. Details on each method.
///
/// Exception safety: every mutation gives the strong guarantee. Each one does all of its allocating (the
/// new document, the history entry) before it changes any member, and finishes with steps that cannot
/// throw, so an allocation failure part-way through leaves the document, both history stacks and the id
/// counters exactly as they were. This holds by construction (see `commit`), not by test.
class DocumentStore {
public:
    /// Most recent changes that can be undone. Older snapshots are discarded.
    static constexpr std::size_t kMaxUndoDepth = 200;

    /// `firstId` is the id the first append will get; it must be >= 1.
    explicit DocumentStore(int firstId = 1);

    const Document& doc() const;

    /// Appends `chord` to the end of the progression and returns its new id: `insertChords` at the end with one
    /// entry, so its rules hold here too. `chord.type` must be non-null and `chord.root` in 0..11. The length is
    /// `lengthBeats`, or `Document::newChordLength()` without one (D3), clamped to [kMinLengthBeats,
    /// kMaxLengthBeats]; `velocity` is clamped to [kMinVelocity, kMaxVelocity]. The sections are untouched: the
    /// new chord joins the last section, if any. The new chord becomes the selection, alone, as the anchor (live
    /// state: an undo of the append drops it, like any removal), so the suggestions and relations read from it.
    /// Without `inversion` the chord is stored in root position and eligible for automatic voicing. With one,
    /// the event gets it, clamped to 0..`inversionCount(chord) - 1`, and `manualVoicing = true`, so it sounds as
    /// stored (the inversion, at octave 0) in every mode, as after `setInversion`. Returns
    /// `kNoEventId` and changes nothing (no event, no history, no id consumed) when `lengthBeats` is NaN or
    /// infinite, when the document already holds `kMaxChords` chords, or when the id counter has reached
    /// INT_MAX, each with `insertChords`' reason in `refusal`. The notes stay where they are (no boundary before
    /// the end moves), yet the candidate is validated like every timing edit's (see the class comment).
    int appendChord(Chord chord, std::optional<double> lengthBeats = std::nullopt, int velocity = 100,
                    std::optional<int> inversion = std::nullopt, std::string* refusal = nullptr);

    /// Appends a whole progression, `steps` being each chord with its length, as ONE undoable step, and
    /// starts a section named `sectionName` on its first chord (the preset load of P4/P5, json_api.h's
    /// `loadPreset`). Each chord gets a fresh id, in order, velocity 100, inversion 0, octave 0 and no
    /// manual flag, and its length clamped as `appendChord` clamps it.
    /// The new section is made as `addSection` makes one (an empty name takes the default "Section <n>",
    /// a long one is cut to `kMaxSectionNameBytes`, the colour is the id's turn in the cycle). Since the
    /// first section must start at 0, appending onto a non-empty progression that has no sections first
    /// gives the chords already there a section of their own (default name and colour, the lower of the
    /// two ids); onto an empty or an already sectioned progression only the new section is added. Keys,
    /// the voice-leading mode and live state are untouched, and the loaded chords become the selection,
    /// the last of them the anchor.
    /// Returns false and changes nothing (no chord, no section, no history, no id consumed, the selection
    /// as it was) when `progressionRefusal(steps, ProgressionLoad::Append)` is not `None` (a reason naming it
    /// in `refusal`: "The progression is empty", "Chord lengths must be finite", "At most 256 chords", "No event
    /// ids are left", "No section ids are left"), and when the candidate fails `validateTracks` (refused in chord terms,
    /// D17a, see the class comment). That check never refuses an append, which moves no chord boundary, nor a
    /// replace, which leaves no note; it is kept so that every timing edit validates its candidate (totality). Every
    /// chord must satisfy the `Chord` preconditions (chord.h), as for `appendChord`. Both counters advance only once
    /// the load is committed.
    bool appendProgression(const std::vector<std::pair<Chord, double>>& steps, std::string sectionName,
                           std::string* refusal = nullptr);

    /// Replaces every chord and section with `steps`, as ONE undoable step (never `replace`, which clears
    /// the history): the chords as `appendProgression` makes them, and one section named `sectionName`
    /// at 0 covering them all, so a single section id is needed. Keys, the voice-leading mode and live state are
    /// untouched; the loaded chords become the selection, the last of them the anchor (undo drops
    /// them again and restores no selection). Every note of every track is removed with the chords it belonged to
    /// (D3); the tracks stay, with their names, roles, mute and solo. Returns false and changes nothing when
    /// `progressionRefusal(steps, ProgressionLoad::Replace)` is not `None`, with a reason as `appendProgression`
    /// (whose track check, run here too, never refuses a replace: no note is left).
    bool replaceProgression(const std::vector<std::pair<Chord, double>>& steps, std::string sectionName,
                            std::string* refusal = nullptr);

    /// Why `appendProgression` (`how == Append`) or `replaceProgression` (`Replace`) would refuse `steps`
    /// now, checked in this order: `Empty`; `NonFiniteLength` for any NaN or infinite length;
    /// `DocumentFull` when the result would hold more than `kMaxChords` chords (the current ones plus
    /// `steps` for an append, `steps` alone for a replace); `EventIdsExhausted` when the event id
    /// counter cannot hand out `steps.size()` ids below INT_MAX; `SectionIdsExhausted` when the section
    /// id counter cannot hand out the ids the load needs (two for an append onto a non-empty progression
    /// without sections, one otherwise). `None` means the call would succeed. Lets a caller report the
    /// reason without repeating the rules.
    ProgressionRefusal progressionRefusal(const std::vector<std::pair<Chord, double>>& steps,
                                          ProgressionLoad how) const;

    /// Loads `steps` at section `sectionId`, as ONE undoable step (section presets, json_api.h's
    /// `loadPresetAtSection`). The chords are made as `appendProgression` makes them (fresh ids in order, velocity
    /// 100, root position, not manual, lengths clamped) and become the selection, the last of them the anchor. The
    /// section runs from its start to the next section's start, or to the end of the progression.
    /// - `Replace`: the section's chords give way to `steps`. The section keeps its id, its colour and its start
    ///   (its place in the order); a non-empty `sectionName` becomes its name (cut to `kMaxSectionNameBytes` as
    ///   `renameSection` cuts one), an empty one keeps the name it has. Every later section moves by the difference
    ///   in chord count. Every note the replaced chords own goes with them, inactive ones included, from every track
    ///   (as `removeChord`'s: ownership follows the start, so a note of an earlier chord sounding into the section
    ///   stays); the tracks stay. A variation record the section held is cleared: the section is plain now (section
    ///   variations plan D3, Q4). No section id is used.
    /// - `Before` / `After`: `steps` go in at the section's start / end, as a new section starting on the first of
    ///   them, made as `addSection` makes one (the next section id, the id's turn in the colour cycle, `sectionName`
    ///   or, empty, the default "Section <n>", a long one cut). It sits just before / after the target in the
    ///   section order; the sections after it move by `steps.size()`. Before the first section, the new one becomes
    ///   the first, at 0. No note is removed.
    /// Either way the notes after the change keep their chords and offsets, so they move with them (D3), the tracks
    /// are re-sorted, and the candidate is validated like every chord timing edit's (see the class comment).
    /// Keys, the voice-leading mode and the live state are untouched; a fit target or a note selection whose chord
    /// or notes went is dropped, as after any commit.
    /// Returns false and changes nothing (no chord, no section, no history, no id consumed, no revision, both
    /// selections and the fit target as they were) with a reason in `refusal`, checked in this order: an unknown
    /// `sectionId` ("No section with id 9"); then `progressionRefusal(steps, sectionId, place)`'s reasons in
    /// `appendProgression`'s words; then the track invariant (in chord terms, D17a). Every chord must satisfy the
    /// `Chord` preconditions (chord.h). Both counters advance only once the load is committed.
    bool loadIntoSection(int sectionId, SectionPlace place, const std::vector<std::pair<Chord, double>>& steps,
                         std::string sectionName, std::string* refusal = nullptr);

    /// Places a take of a section variation (section variations plan D15), as ONE undoable step: `specs` as
    /// `insertChords` builds chords (fresh ids in order, voicings as given, the notes each carries attached to it),
    /// laid out as `loadIntoSection` lays out its chords.
    /// - `After`: a new section after `sectionId`, named `name` (empty: the default "Section <n>"), recording
    ///   `{kind, take, sectionId}`: the placement section is the source.
    /// - `Replace`: `sectionId` must be a variation of `kind` whose source still exists. Its chords and their notes
    ///   give way; it keeps its id, colour, start, name (a non-empty `name` renames it) and source, and records
    ///   `take`. No section id is used.
    /// `selected` holds the local positions (0..specs.size()-1, ascending, not empty) that become the selection, the
    /// last the anchor. `place` must not be `Before`, and `kind` must be one of the six (a native caller's
    /// precondition, asserted; the JSON reader rejects any other kind).
    /// Returns false and changes nothing (no chord, no section, no history, no id consumed, no revision, both
    /// selections and the fit target as they were) with a reason in `refusal`, checked in this order: an unknown
    /// `sectionId` ("No section with id 9"); a `take` outside 0..kMaxVariationTakes-1 ("No take 6"); for `Replace`,
    /// "Section with id 3 is not a variation", "Section with id 3 is a Turnaround, not a Different ending" (its kind,
    /// then `kind`) and "the section it came from is gone"; then `placementRefusal(specs, sectionId, place)`'s reasons
    /// in `appendProgression`'s words; then the notes' and the track invariant's reasons. Every counter advances only
    /// once the placement is committed.
    bool placeVariation(int sectionId, SectionPlace place, const std::vector<ChordSpec>& specs, std::string name,
                        VariationKind kind, int take, const std::vector<int>& selected, std::string* refusal = nullptr);

    /// Why `loadIntoSection(sectionId, place, steps, ...)` would refuse `steps` now for one of `progressionRefusal`'s
    /// reasons, in its order: `Empty`; `NonFiniteLength`; `DocumentFull` when the result would hold more than
    /// `kMaxChords` chords (the section's own chords are freed first by a `Replace`: the current count minus them plus
    /// `steps`; the current count plus `steps` for an insert); `EventIdsExhausted`; `SectionIdsExhausted` when an
    /// insert cannot have one more section id (a `Replace` needs none). An unknown `sectionId` is not among them:
    /// `loadIntoSection` refuses it first, and for one this answers as for an empty section (a caller checks
    /// `findSectionIndex`). `None` means only the track invariant can still refuse. Lets a caller word the reason
    /// itself without repeating the rules.
    ProgressionRefusal progressionRefusal(const std::vector<std::pair<Chord, double>>& steps, int sectionId,
                                          SectionPlace place) const;

    /// `progressionRefusal(steps, sectionId, place)`'s rules for a batch of `ChordSpec`s (section variations plan
    /// D15), in its order: `Empty`; `NonFiniteLength` for a given NaN or infinite length (an absent one is the
    /// new-chord length); `DocumentFull` (a `Replace` frees the section's own chords first); `EventIdsExhausted`;
    /// `SectionIdsExhausted` for `Before` and `After` only. An unknown `sectionId` answers as for an empty section.
    /// What `insertVariation` and `retakeVariation` (json_api.h) classify before the store sees a placement.
    ProgressionRefusal placementRefusal(const std::vector<ChordSpec>& specs, int sectionId, SectionPlace place) const;

    /// Moves the event `id` so that it sits at `newIndex` in playback order; `newIndex` is clamped to
    /// 0..size-1. Every section keeps starting on the same chord as before (its index is recomputed from
    /// that chord's new position) and the list is re-sorted, so a section whose start chord is moved
    /// travels with it, with one exception: the first section is pinned to the start. When no section's
    /// start chord ends up at index 0 (the first section's own chord moved away, or a chord from inside a
    /// section was moved to the front), the section that was first stays at 0 and takes the new first
    /// chord in. When another section's start chord does end up at 0, whether it was moved there or slid
    /// there because the first chord moved away from in front of it, that section becomes the first and
    /// the old first follows its chord. The moved chord's notes go with it and the chords it passes shift with
    /// theirs (D3); the tracks are re-sorted. Returns true when it moved the chord. Unknown id, or the chord's
    /// current index: a no-op (false, no reason). Refused (false, in chord terms, D17a) when the moved notes
    /// would break the track invariant (see the class comment). A move that narrows a fractional chord by a rounded
    /// tick deactivates its last-offset notes, which never count; it can still be refused, like any timing edit,
    /// when the shifted chords' notes land under an earlier long note or among an earlier chord's onsets, or when a
    /// fractional chord gains a rounded tick and reactivates a note (D10).
    bool moveChord(int id, int newIndex, std::string* refusal = nullptr);

    /// Sets the length of event `id`, clamped to [kMinLengthBeats, kMaxLengthBeats]. The later chords' notes move
    /// with their chords; the chord's own notes keep their offsets, so a shorter chord makes the ones past its new
    /// end inactive and a longer one brings them back (D3). Returns true when the length changed. Unknown id, a NaN
    /// or infinite `lengthBeats`, or the current length after clamping: a no-op (false, no reason). Refused (false,
    /// in chord terms, D17a) when the moved or reactivated notes would break the track invariant (see the class
    /// comment). A shorten is no exception (D10): the notes it makes inactive never count against it, but the later
    /// chords' notes move up and can land under an earlier long note or among an earlier chord's onsets, and a later
    /// fractional chord can gain a rounded tick and reactivate a note at its last offset.
    bool setLength(int id, double lengthBeats, std::string* refusal = nullptr);

    /// Sets the velocity of event `id`, clamped to [kMinVelocity, kMaxVelocity]. Unknown id: no-op.
    void setVelocity(int id, int velocity);

    /// Sets the inversion of event `id`, clamped to 0..`inversionCount(chord) - 1`, and marks its voicing
    /// manual, in one undoable step. Unknown id: no-op. The current value on an event already manual: no-op.
    void setInversion(int id, int inversion);

    /// Sets the octave of event `id`, clamped to [kMinVoicingOctave, kMaxVoicingOctave], and marks its
    /// voicing manual, in one undoable step. Unknown id: no-op. The current value on an event already
    /// manual: no-op.
    void setOctave(int id, int octave);

    /// Moves chord tone `tone` (its index in the chord type's intervals) of event `id` one octave in `direction`
    /// (-1 or +1), within `kMinToneMove`..`kMaxToneMove`, and marks the voicing manual, in one undoable step. When
    /// Smooth or Contrary chose the event's notes, first stores the inversion and octave that are sounding, so the
    /// chord's other notes stay; the inversion and octave stored are those before the progression octave. Unknown id,
    /// `tone` outside the chord's tones, a direction other than -1 or +1, a move already at its limit, or a move that
    /// would sound the note outside 0..127 (the note it sounds now, in `voicings`, plus 12 x `direction`; only a
    /// progression octave above 0 reaches that): no-op, no undo step, revision unchanged.
    void moveChordNote(int id, int tone, int direction);

    /// Returns event `id` to root position in the default register with no moved notes and makes it eligible for
    /// automatic voicing again. Unknown id, or an event already so: no-op.
    void resetVoicing(int id);

    /// Replaces the chord of event `id` in place (fit design F7): the event takes `chord` and its voicing returns to
    /// automatic (inversion 0, octave 0, no moves, not manual, as `resetVoicing`), because an inversion chosen for
    /// another chord means nothing. Its id, length and velocity, the sections, every track note and both selections
    /// stay as they are: no boundary moves, so no note moves or changes its activity. One undoable step; returns true
    /// when the chord changed. Unknown id: a no-op (false). The chord the event already has: a no-op (false) whatever
    /// its voicing, so a manual voicing survives. `chord` must be valid (asserted, as `appendChord`).
    bool replaceChord(int id, const Chord& chord);

    /// Removes event `id`; the events after it move up so the sequence stays contiguous, and so do the
    /// sections starting after it. A section starting on the removed chord is removed with it (its other
    /// chords join the section before it), except the first section, which is pinned to the start: it
    /// stays at 0 on the new first chord, unless that chord already starts a section (then that section
    /// becomes the first) or no chord is left (then no section is). Every note the chord owns (its
    /// `anchorEventId`), inactive ones included, goes with it, from every track; a note of an earlier chord that
    /// sounds into it stays, and the later chords' notes move up with their chords (D3). Returns true when it
    /// removed the chord. Unknown id: a no-op (false, no reason). Refused (false, in chord terms, D17a) when the
    /// notes that move up would break the track invariant (see the class comment).
    bool removeChord(int id, std::string* refusal = nullptr);

    /// Inserts `chords` so that the first lands at `index` (clamped to 0..size) and the rest follow in order, as
    /// ONE undoable step, and returns their new ids in order (fresh and increasing, as `appendChord` hands them
    /// out). Each entry becomes an event as `ChordSpec` says: its length clamped to [kMinLengthBeats,
    /// kMaxLengthBeats] (`Document::newChordLength` without one), its velocity to [kMinVelocity, kMaxVelocity],
    /// its inversion to 0..`inversionCount(chord) - 1`, its octave to [kMinVoicingOctave, kMaxVoicingOctave].
    /// Sections: every section starting at or after `index` moves by `chords.size()`, except the first, which
    /// is pinned at 0; so chords inserted at a section's start end the section before it, and chords inserted
    /// at 0 join the first section. Returns an empty vector and changes nothing (no event, no history, no id
    /// consumed) when `chords` is empty, when any length is NaN or infinite, when the result would hold more
    /// than `kMaxChords` chords, or when the id counter cannot hand out `chords.size()` ids below INT_MAX, each
    /// with a reason in `refusal` ("No chords to insert", "Chord lengths must be finite", "At most 256 chords",
    /// "No event ids are left"). The notes keep their chords and offsets, so those of the chords after `index`
    /// move with them (D3); refused too (in chord terms, D17a) when the candidate fails `validateTracks`: a note
    /// pushed later can leave the note range (D1; "That change would move a track note past the end of what
    /// ChordLab can hold" for one sounding to `kMaxNoteTick`), and a fractional chord pushed along may gain a
    /// rounded tick and reactivate a note at its last offset over a cap (see the class comment).
    /// The inserted chords become the selection, the last of them the anchor (live state, set after the commit).
    /// Every chord must satisfy the `Chord` preconditions (chord.h). The counter advances only once the insert
    /// is committed.
    ///
    /// **Chord notes (tracks D21).** Each `ChordSpec::notes` entry joins a lane resolved inside the same commit
    /// (`LaneRef`): the track with that id when the document has one, else the unique track whose name (cut to
    /// `kMaxTrackNameBytes`) and role match, else a new track appended with that name (as given: an empty one stays
    /// empty) and role, shared by every note of the batch naming the same absent (name, role). The note is anchored to
    /// the chord it comes with and clamped as `ChordNoteSpec` says; note ids come from the counter in chord, then
    /// entry order, and so do the ids of new tracks. Further refusal reasons: more than one track with the lane's name
    /// and role ("Lane \"Bass\" (bass) matches more than one track"), no room for a new track ("At most 4 tracks"),
    /// the track or note id counter unable to hand out the ids the batch needs ("No track ids are left", "No note
    /// ids are left"); and the whole candidate (chords, moved notes, new tracks and notes) is validated by
    /// `validateTracks` with the counters it publishes, so a track over its note limit refuses the insert with the
    /// validator's text ("At most N notes per track"), the playback caps and the note range read in chord terms
    /// (D17a), and no track is left behind. The note selection is unchanged (the stale
    /// drop apart); a refusal changes nothing.
    std::vector<int> insertChords(int index, const std::vector<ChordSpec>& chords, std::string* refusal = nullptr);

    /// Removes every chord of `ids` that exists, as ONE undoable step: in index order, each with
    /// `removeChord`'s section rules (so when several start chords go, the order decides which section is left
    /// at 0, exactly as successive `removeChord` calls from the front would), and with `removeChord`'s note rules:
    /// every note the removed chords own goes, inactive ones included. Ids no event has are skipped and a
    /// repeated id counts once. Returns true when it removed something; false and pushes nothing when no listed id
    /// exists (a no-op, no reason), or when the candidate fails `validateTracks` (refused, in chord terms, D17a).
    bool removeChords(const std::vector<int>& ids, std::string* refusal = nullptr);

    /// Sets the length of every chord of `ids` that exists to `lengthBeats`, clamped as `setLength` clamps it,
    /// as ONE undoable step, with `setLength`'s note rules; unknown ids are skipped. Returns true when a length
    /// changed; false and pushes nothing when `lengthBeats` is NaN or infinite, or when no length changed (no
    /// listed id exists, or each already has the clamped value): a no-op, no reason; or when the candidate fails
    /// `validateTracks` (refused, in chord terms, D17a), which a shorten can do too, as `setLength` says.
    bool setLengths(const std::vector<int>& ids, double lengthBeats, std::string* refusal = nullptr);

    /// Undoable. `key.tonic` must satisfy the `Tonic` preconditions of pitch.h and `key.mode` be a
    /// declared `Mode`. When `Document::transposeWithKey` is on and the tonic's pitch class changes (a
    /// mode-only change or an enharmonic respelling does not), every chord of the sequence moves by the
    /// interval between the two tonics in the same commit, so key and chords are one undo step: the
    /// direction is `chooseKeyTranspose`'s, the move `transposeEvents`' (transpose.h). The track notes move in
    /// that commit too (tracks design D18), by the same signed interval (`transposeNotes`: pitches only, a note
    /// that would leave 0..127 lands an octave off; the notes are re-sorted and the note selection follows their
    /// new order). With no chords the move would be `trackOnlyInterval` (-5..+6), but that case is unreachable
    /// today: notes need an anchor chord, so a document with no chords has no notes, and `hasTrackNotes` in the
    /// transpose paths is defensive, not a path that runs. With the switch off, or for a
    /// mode-only change or an enharmonic respelling, no note moves. A browsed key equal
    /// to the current project key (home) becomes `key` too, so the palette follows the project; any other
    /// browsed key is left alone. Sections, ids, the selection and the id counters are untouched.
    void setProjectKey(Key key);

    /// Moves every chord from `fromTonic` (a pitch class; reduced modulo 12) to the current project key's
    /// tonic, as a key change with the switch on would (direction by `chooseKeyTranspose`), as ONE
    /// undoable step; the track notes move in that step by the same signed interval (D18, see `setProjectKey`).
    /// The key itself does not change. Returns false and changes nothing (no history, no revision) when there
    /// are neither chords nor notes or the two tonics are the same pitch class. What the one-time hint's
    /// "Move once" does after a tonic change made with the switch off.
    bool transposeFromKey(PitchClass fromTonic);

    /// Moves every chord by `semitones` (-11..11, signed, exactly as given: no direction choice) as ONE
    /// undoable step; see `transposeEvents` (transpose.h) for how the octaves follow. The track notes move by
    /// exactly `semitones` in the same step (D18: no direction choice for them either; a note leaving 0..127
    /// lands an octave off, `transposeNotes`), re-sorted, the note selection following. The key does not
    /// change. Returns false and changes nothing (no history, no revision) when there are neither chords nor
    /// notes, `semitones` is 0 or outside -11..11.
    bool transposeProgression(int semitones);

    /// Sets how `compile` chooses voicings. Undoable, with no history entry for the current mode.
    void setVoiceLeading(VoiceLeading mode);

    /// Sets Smooth when `on` is true and Off otherwise, whatever mode was set before.
    void setAutoVoiceLead(bool on);

    /// Moves `Document::progressionOctave` one step in `direction` (-1 or +1) as ONE undoable step and returns
    /// true. It works with no chords too. Refused (false, a reason in `refusal`, nothing changed, no history, the
    /// revision unchanged) at an end of `kMinProgressionOctave`..`kMaxProgressionOctave` ("The chords are already
    /// 3 octaves down", "The chords are already 2 octaves up"), and when a step away from 0 would leave some chord
    /// unable to take the whole new setting (`fittingOctaves`, voicing.h: "That would move a chord past the top of
    /// the MIDI range", or "... past the bottom ..." going down, which no chord can reach). A step toward 0 is never
    /// refused by a chord that already does not fit, which a later edit can leave. Any other `direction`: a no-op
    /// (false, no reason).
    bool shiftProgressionOctave(int direction, std::string* refusal = nullptr);

    /// Undoable: the feel changes how the progression is played. An equal value pushes no history.
    void setFeel(Feel feel);

    /// Undoable. `meter` must satisfy `validMeter`. An equal value pushes no history.
    void setMeter(Meter meter);

    /// Live state, never recorded in the history. Same preconditions as `setProjectKey`.
    void setBrowsedKey(Key key);

    /// Live state, never recorded in the history.
    void setProgressionLoop(bool loop);
    void setFollowHost(bool follow);

    /// Live state, never recorded in the history: which relation sizes the palette cells (relatedness.h).
    /// Persisted by `stateJson`. `mode` must be a declared `RelationMode`.
    void setRelationMode(RelationMode mode);

    /// Live state, never recorded in the history. Persisted by `stateJson`. Whether `setProjectKey`
    /// transposes the sequence when the tonic changes.
    void setTransposeWithKey(bool on);

    /// Live state, never recorded in the history. Persisted by `stateJson`. Whether the one-time hint
    /// offering to move the chords after a tonic change has been shown in this project.
    void setKeyHintSeen(bool seen);

    /// Live state, never recorded in the history. Persisted by `stateJson`. Whether the plug-in passes the
    /// MIDI it hears through to its output (on by default); the audio thread reads it from the snapshot
    /// slot (publication.h).
    void setMidiThru(bool on);

    /// Live state, never recorded in the history and kept by undo and redo; persisted by `stateJson` (D3): the
    /// length of a chord added without one. A value is stored as `snapNewChordBeats` gives it; nullopt returns
    /// to one bar of the meter. A NaN or infinite value is a no-op. A meter change leaves it alone.
    void setNewChordLength(std::optional<double> lengthBeats);

    /// The anchor of the selection (D2): the block the suggestions, the palette relations and the snapshot's
    /// `selectedEventId` follow, or `kNoEventId` when nothing is selected. Always one of `selectedEventIds()`
    /// when that is not empty. Live state (see the class comment): never restored by undo and not persisted.
    int selectedEventId() const;

    /// Every selected event's id, in strip (index) order, without repeats; empty when nothing is selected. Kept
    /// across edits, undo and redo for as long as each event exists: an id whose event goes is dropped, and when
    /// it was the anchor the anchor moves to the nearest selected block that is left, the next one in strip
    /// order as it was before the change, else the one before, else none.
    const std::vector<int>& selectedEventIds() const;

    /// Selects event `id` alone, as the anchor; `kNoEventId` clears the selection. An id no event has is a
    /// no-op (the UI may name an event that an edit just removed). Never recorded in the history.
    void setSelectedEvent(int id);

    /// Selects the events of `ids` that exist (unknown ids dropped, repeats collapsed), in strip order, with
    /// `anchor` the anchor when it is one of them, else the last of them in strip order. An empty result (an
    /// empty `ids`, or none that exists) clears the selection. Never recorded in the history.
    void setSelectedEvents(const std::vector<int>& ids, int anchor = kNoEventId);

    /// Starts a section on the chord at `firstEventIndex` and returns its new id; the list stays sorted.
    /// An empty `name` takes the default "Section <n>", n the number of sections there are once it is added,
    /// moved up past a name a section already has (so a document whose sections came and went shows no gap
    /// and no repeat); a name longer than `kMaxSectionNameBytes` bytes
    /// is cut down to the bound at a UTF-8 character boundary (a character straddling it is dropped
    /// whole); the colour is the id's turn in the cycle of
    /// `kNumSectionColours` (id 1 gets colour 0). The first section always starts at 0: when the document
    /// has no sections yet and `firstEventIndex` > 0, the chords before it get a section of their own
    /// first (default name and colour, the lower id) in the same undoable step, and the returned id is
    /// the requested section's. Undoable.
    /// Returns `kNoSectionId` and changes nothing (no section, no history, no id consumed) when
    /// `firstEventIndex` is not a position of the progression (so never on an empty document), when a
    /// section already starts there, or when the section id counter cannot supply the one or two ids
    /// needed (it stops at INT_MAX).
    int addSection(int firstEventIndex, std::string name = {});

    /// Sets the name of section `id` to `name`, any UTF-8 string, cut down to `kMaxSectionNameBytes`
    /// bytes at a character boundary as `addSection` does. Unknown id, or a name that cuts down to the
    /// current one: no-op.
    void renameSection(int id, std::string name);

    /// Sets the colour of section `id`, clamped to 0..kNumSectionColours-1. Unknown id: no-op.
    void setSectionColour(int id, int colourIndex);

    /// Removes section `id`; its chords stay and join the section before it. For the first section they
    /// join the next one instead, which then starts at 0 (the last section's removal leaves none).
    /// Unknown id: no-op.
    void removeSection(int id);

    /// Moves the start of section `id` to the chord at `newFirstEventIndex`; the list is re-sorted.
    /// No-op when the id is unknown, when the index is not a position of the progression, when another
    /// section already starts there, or when `id` is the first section, which is pinned to index 0.
    void moveSectionStart(int id, int newFirstEventIndex);

    /// Adds an empty track with `role` at the end of the list and returns its new id, as one undoable step (tracks
    /// design D4). An absent or empty `name` takes `defaultTrackName(doc, role)`; a longer name than
    /// `kMaxTrackNameBytes` is cut at a UTF-8 character boundary as `addSection` cuts one. A track needs no chords.
    /// Refused (`kNoTrackId`, see the class comment) when the document already holds `kMaxTracks` tracks or the
    /// track id counter has reached INT_MAX. `role` must be a declared `TrackRole`.
    int addTrack(TrackRole role, std::optional<std::string> name = std::nullopt, std::string* refusal = nullptr);

    /// Removes track `id` with its notes, as one undoable step. Refused (false) for an unknown id.
    bool removeTrack(int id, std::string* refusal = nullptr);

    /// Sets the name and/or the role of track `id` in ONE candidate document and one undoable step. The name is
    /// cut as `addTrack` cuts it; an empty name is stored empty, exactly as `renameSection` stores one (no
    /// default is substituted: that happens only when a track is added). Refused (false) for an unknown id or
    /// when neither field is given; a no-op (false, no reason) when the result equals the current track.
    bool patchTrack(int id, std::optional<std::string> name, std::optional<TrackRole> role,
                    std::string* refusal = nullptr);

    /// Moves track `id` to `newIndex`, clamped to 0..size-1 (as `moveChord`), as one undoable step. Refused
    /// (false) for an unknown id; a no-op (false, no reason) when it is already there.
    bool moveTrack(int id, int newIndex, std::string* refusal = nullptr);

    /// Inserts `specs` into track `trackId` as ONE undoable step and returns their new ids in spec order (fresh
    /// and increasing). Each spec is clamped in D1's order (pitch and velocity; the start into [0, kMaxNoteTick -
    /// kMinTrackNoteTicks] first; then the length against the space the start leaves) and its clamped start is
    /// resolved to the owning chord and offset (`resolveStart`: half-open, a boundary tick belongs to the next
    /// chord); the track's notes are then re-sorted by (derived start, pitch, id). Refused whole (empty vector, no
    /// id consumed) for an unknown track, empty `specs` ("No notes to insert": unlike `removeNotes` and
    /// `updateNotes`, for which an empty list is a silent no-op), more than `kMaxNotesPerTrack` notes in the track
    /// afterwards, a note id counter that cannot hand out `specs.size()` ids below INT_MAX, an empty
    /// progression ("Add chords first"), or any start no chord owns (at or after the end: "A note must start
    /// before the end of the progression"), and when the result fails `validateTracks` (the playback limits, D10).
    /// Refused too, before anything is derived, when a note already in the track anchors no chord (the sort reads
    /// every note's derived start), with `validateTracks`' message ("Note 3 belongs to no chord").
    /// The inserted notes become the note selection, exactly them, in the track's note order (live state, set
    /// after the commit).
    std::vector<int> insertNotes(int trackId, const std::vector<NoteSpec>& specs, std::string* refusal = nullptr);

    /// Removes the notes of `ids` that track `trackId` holds, as ONE undoable step; ids it does not hold are
    /// skipped and a repeat counts once. Refused (false) for an unknown track; a no-op (false, no reason) when
    /// none of `ids` is in the track, an empty `ids` included (unlike `insertNotes`, which refuses an empty list).
    bool removeNotes(int trackId, const std::vector<int>& ids, std::string* refusal = nullptr);

    /// Applies `edits` to track `trackId`'s notes as ONE undoable step: each given field is an absolute value,
    /// clamped as `insertNotes` clamps it. A start equal to the note's current derived start, as given or once
    /// clamped, counts as absent (D15: a drag re-sends the snapshot's start): the note keeps its anchor and offset,
    /// so a pitch-only drag never moves an inactive note to another chord or reactivates it, and is accepted even
    /// when that derived start lies at or after the end of the progression. A different start is clamped and
    /// resolved again, so moving a note (or its left edge) across a chord boundary changes its anchor (an inactive
    /// note moved is re-anchored). When the start moved or a length is given, the length (given or kept) is then
    /// clamped against the note's start: the new one, else its current derived start clamped into [0,
    /// kMaxNoteTick - kMinTrackNoteTicks] (a defence: the chord timing edits refuse to push a derived start past
    /// that bound, so in a store's document the clamp leaves it as it is). The notes are re-sorted afterwards. Refused whole (false) for an
    /// unknown track, an id the track does not hold, an id listed twice (two edits of one note would make the
    /// result depend on their order, so the call is ambiguous), or a moved start no chord owns ("A note must
    /// start before the end of the progression", "Add chords first" when the progression is empty). A no-op
    /// (false, no reason) when nothing changes, an empty `edits` included (unlike `insertNotes`, which refuses an
    /// empty list). Refused, before anything is derived, when any note of the track, not only an edited one,
    /// anchors no chord (the sort reads every note's derived start), with `validateTracks`' message ("Note 3
    /// belongs to no chord"); an empty `edits` stays a no-op even then.
    bool updateNotes(int trackId, const std::vector<NoteEdit>& edits, std::string* refusal = nullptr);

    /// Writes the bass line `pattern` gives the chords of `scopeEventIds` (every chord when empty; a repeat counts
    /// once) into track `trackId`, as ONE candidate document and ONE undoable step (tracks design D16): the notes the
    /// scope's chords own in that track (`anchorEventId` one of them, inactive notes included, D3) are removed, and
    /// `generateBass(doc, pattern, scopeEventIds, options)`'s notes (generate.h) are inserted, anchored to their
    /// chords, with fresh increasing ids in the generator's order; the track's notes are then re-sorted by (derived
    /// start, pitch, id). Notes anchored to chords outside the scope stay, also when they sound over a scope chord, and
    /// so does every other track. Works on a track of any role (a role never limits what may be written, D2). The
    /// candidate is validated whole (`validateTracks`, with the note counter it would publish), so a result past
    /// `kMaxNotesPerTrack` notes in the track or past the playback limits (D10) is refused with the validator's wording
    /// ("At most 1024 notes per track", "At most 8 track notes can sound at once"); nothing is ever partly inserted.
    /// Refused too (false, a reason, no history, no id consumed, no revision) for an unknown track
    /// ("No track with id 9"), an empty progression ("Add chords first"), a scope id no chord has
    /// ("No chord with id 42", the first such id in the list), a note id counter that cannot hand out the generated
    /// notes' ids below INT_MAX ("No note ids are left"), and, before anything is derived, a note of the track that
    /// anchors no chord (as `insertNotes`). A no-op (false, no reason; nothing pushed, nothing recorded) when the
    /// resulting notes equal the track's current notes: nothing owned to remove and nothing generated (Follow feel
    /// finding no bass-class hit over an empty stretch).
    /// Regenerating the same pattern is a new step all the same (the notes get fresh ids). The generated notes are not
    /// selected: the note selection only drops the ids that went, as after any commit. `options` (generate.h):
    /// `variation` is checked before anything else, the track included: a negative value is refused ("variation must
    /// not be negative") with no history, no id consumed, no revision. Any other value is accepted for every pattern
    /// and reduced modulo `takeCount(pattern)` (generate takes design K8; the counts are `takeCount`'s, generate.h, and
    /// a pattern with one take so always writes its take 0); the generator gets the reduced take. In the same step as
    /// the notes, and only when the notes change (a no-op records nothing), the track's `generated` becomes {Bass,
    /// `pattern`, the reduced take, the scope as resolved in ascending id order (every chord's id when empty), the
    /// `noteFingerprint` of the notes then anchored to those chords} and its `takes.bass[pattern]` the reduced take
    /// (K6), and its `recent` list gets {Bass, `pattern`, the reduced take} in front (K15): `generated` is undoable
    /// content, `takes` and `recent` live state that undo and redo keep. A refusal or a no-op changes none of them.
    /// `sevenths` is read by Arpeggio, Walking and Riff, accepted with every pattern and ignored where the pattern does
    /// not read it (generators design G9), never refused.
    bool generateBass(int trackId, BassPattern pattern, const std::vector<int>& scopeEventIds,
                      GenerateOptions options = {}, std::string* refusal = nullptr);

    /// Writes the lead line `pattern` gives the chords of `scopeEventIds` into track `trackId` (tracks design D22),
    /// exactly as `generateBass` writes a bass line: the same single transaction (ownership removal of active and
    /// inactive notes anchored to the scope's chords, insertion of `generateLead(doc, pattern, scopeEventIds,
    /// options)`'s notes with fresh increasing ids in the generator's order, re-sorting, whole validation), the same
    /// refusals in the same order, the same no-op rule, one undo step, any role, and the generated notes are not
    /// selected. The track, scope, id and validation refusals share their wording with `generateBass`'s. The line is
    /// computed over the whole progression and filtered by ownership, so chords outside the scope still steer it
    /// (generate.h); the capacity limits apply to the replacement actually written.
    /// `options.variation` as for `generateBass`: a negative value is refused first ("variation must not be
    /// negative"), any other accepted for every pattern and reduced modulo `takeCount(pattern)` (generate takes design
    /// K8; the counts are `takeCount`'s, generate.h). The record and the take are written as
    /// `generateBass` writes them, with family Lead and `takes.lead[pattern]` (K6), and so is the recent entry (K15).
    /// `options.sevenths` is read by the four arpeggios, Motif and Guide tones, accepted with every pattern and
    /// ignored where the pattern does not read it (generators design G9); it is never refused.
    bool generateLead(int trackId, LeadPattern pattern, const std::vector<int>& scopeEventIds,
                      GenerateOptions options = {}, std::string* refusal = nullptr);

    /// Generate into the chords that are empty on this track when applied (fill design F3, F9). No existing note is
    /// removed. Refuses a negative variation, an unknown track, an empty progression, a dangling anchor, or an empty
    /// scope ("No empty chords to fill"), in that order. The rules for scoped Generate apply with these exceptions
    /// for Keep a note (K6, K7). Fill uses the track's current Keep a note record from either family. If the active
    /// notes on the recorded chords in a section have exactly one pitch class, Fill carries it forward in that
    /// section. Otherwise it chooses afresh. A write records the sorted union of the earlier record's chord ids and the
    /// resolved Fill scope. A Fill that would write nothing is a no-op. Replace refuses before deleting any notes
    /// when every requested chord would rest.
    bool fillBass(int trackId, BassPattern pattern, GenerateOptions options = {}, std::string* refusal = nullptr);
    bool fillLead(int trackId, LeadPattern pattern, GenerateOptions options = {}, std::string* refusal = nullptr);

    /// Live state (tracks design D4, D8): mutes or soloes track `id`. Never recorded in the history and leaves the
    /// revision alone; undo and redo keep each track's current flags by track id (a restored track that the
    /// current document does not hold, such as one an undone `removeTrack` brings back, keeps the flags it was
    /// stored with). The flags count for `Document` equality, so a toggle dirties the host (D17). Returns false,
    /// changing nothing, for an unknown id or a value the track already has.
    bool setTrackMute(int id, bool on);
    bool setTrackSolo(int id, bool on);

    /// Live state, as `setTrackMute`: mutes or soloes the chords lane (`Document::chordsMuted` / `chordsSolo`).
    /// Returns false, changing nothing, for a value the lane already has.
    bool setChordsMute(bool on);
    bool setChordsSolo(bool on);

    /// The note selection (D5): live state, one track at a time, its ids in the track's note order. Kept across
    /// edits, undo and redo for as long as each note exists: after every commit, undo and redo, ids no longer in
    /// the track are dropped and the rest re-sorted into its note order, and the selection is cleared when the
    /// track is gone or no id is left. `insertNotes` selects exactly what it inserted; `replace` clears it. Never
    /// recorded in the history, never moves the revision, never persisted.
    const NoteSelection& noteSelection() const;

    /// Selects the notes of `ids` that track `trackId` holds (unknown ids dropped, repeats collapsed), in its note
    /// order. An empty result, or `kNoTrackId`, clears the selection; a track id no track has is a no-op (as
    /// `setSelectedEvent` with an unknown id). Never recorded in the history.
    void setNoteSelection(int trackId, const std::vector<int>& ids);

    /// The fit target (fit design F8): live state, kept across edits, undo and redo while its track and its chord
    /// exist, cleared after a commit, undo or redo that removes either, and by `replace`. Never recorded in the
    /// history, never moves the revision, never persisted.
    const FitTarget& fitTarget() const noexcept;

    /// Opens the fit list of track `trackId` on the chord `fitOpening` names (for the note selection and the chord
    /// selection's anchor), or clears the target when it names none. A track id no track has: a no-op.
    void openFitTarget(int trackId);

    /// Sets the target to chord `eventId` of track `trackId` when both exist; else a no-op (the UI may name a chord
    /// an edit just removed).
    void setFitTarget(int trackId, int eventId);

    /// Clears the target.
    void clearFitTarget() noexcept;

    /// Restores the undoable state from before the most recent change, keeping the live state (a browsed
    /// key that is the project key stays so: it follows the restored key). Returns false, changing nothing,
    /// when there is nothing to undo.
    bool undo();

    /// Reapplies the most recently undone change, keeping the live state (the browsed key as `undo`).
    /// Returns false, changing nothing, when there is nothing to redo.
    bool redo();

    /// Replaces the whole document, live state included, and restarts the id counters: what a load does.
    /// Clears the undo and redo history, both selections, chords and notes (a loaded document starts
    /// unselected, even when it holds an event with the selected id), and the fit target, and changes nothing else.
    /// `doc` must satisfy the store's invariants (valid chords and keys, finite lengths within
    /// [kMinLengthBeats, kMaxLengthBeats], velocities within [kMinVelocity, kMaxVelocity], inversions
    /// within 0..`inversionCount(chord) - 1`, octaves within [kMinVoicingOctave, kMaxVoicingOctave],
    /// tone moves as `validToneMoves` (voicing.h) requires and none on an event that is not manual,
    /// `progressionOctave` within `kMinProgressionOctave`..`kMaxProgressionOctave`,
    /// `newChordBeats` absent or a value `snapNewChordBeats` leaves unchanged,
    /// distinct ids, at most `kMaxChords` events; sections as `sectionsWellFormed` requires, in particular
    /// ids in 1..INT_MAX-1) and `nextId` must be >= 1 and greater than every event id, so that ids stay
    /// unique. `nextSectionId` must likewise be >= 1 and greater than every section id and every variation record's
    /// source (section variations plan D2: a missing source must never become a new section), or 0 (the
    /// default): one past the largest of those ids in `doc` (which the id bound keeps from overflowing), 1
    /// when it has none; a derived INT_MAX means the next `addSection` is refused. Callers that take
    /// documents from outside the process (`loadStateJson`) validate before calling.
    /// `nextTrackId` and `nextNoteId` follow `nextSectionId`'s rule: >= 1 and greater than every track id
    /// (respectively every note id of every track), or 0 to derive one past the largest (1 when there is none).
    /// `nextId` must also be greater than every chord id recorded in any track's `generated` record, deleted
    /// chords included (a record can outlive its chords): the state reader drops a record whose id is >= the state's
    /// `nextId`, so a smaller one would change the text on a save-load-save round trip (asserted in debug builds;
    /// `loadStateJson`'s reader guarantees it).
    /// The tracks must pass `validateTracks` with the counters `replace` publishes (asserted in debug builds; a
    /// loader validates first). Moves the revision.
    void replace(Document doc, int nextId, int nextSectionId = 0, int nextTrackId = 0, int nextNoteId = 0);

    /// The id the next successful append will get. Persisted by `stateJson` so that a reloaded document
    /// keeps handing out fresh ids.
    int nextId() const;

    /// The id the next successful `addSection` will get. Persisted by `stateJson` like `nextId`; `replace`
    /// derives it when the state carries none.
    int nextSectionId() const;

    /// The id the next successful `addTrack` will get; `replace` derives it when the state carries none.
    int nextTrackId() const;

    /// The id the next note `insertNotes` hands out; `replace` derives it when the state carries none.
    int nextNoteId() const;

    /// The content revision (see the class comment): 1 for a new store.
    std::uint64_t revision() const;

    /// The ids of every track held by any undo or redo snapshot, ascending, each once (the current document's are
    /// not included unless a snapshot holds them too). A track id is never reused within a store, so a track that
    /// is not in the document can come back with its id only while one of these snapshots holds it; `replace`
    /// clears both stacks, and the oldest undo snapshot drops off past `kMaxUndoDepth`. Undo and redo together
    /// never hold more than `kMaxUndoDepth` snapshots (a commit caps the undo stack and clears the redo stack; undo
    /// and redo move one snapshot between them), so this lists at most `kMaxTracks x kMaxUndoDepth` ids.
    std::vector<int> historyTrackIds() const;

    /// Position of event `id` in playback order, or -1 if no event has that id.
    int findIndex(int id) const;

    /// Position of section `id` in `doc().sections`, or -1 if no section has that id.
    int findSectionIndex(int id) const;

    /// Position of track `id` in `doc().tracks`, or -1 if no track has that id.
    int findTrackIndex(int id) const;

private:
    /// Makes `next` the current document if it differs from the current one, recording the current one
    /// for undo (dropping the oldest snapshot past `kMaxUndoDepth`), clearing the redo stack and moving the
    /// revision. Returns whether anything changed.
    bool commit(Document next);

    /// `commit` for the track and note edits (D7): a candidate equal to the current document is a no-op (false, no
    /// reason); otherwise it must pass `validateTracks` with the counters the edit will publish (`nextTrackId`,
    /// `nextNoteId`), else nothing changes and the refusal goes to `refusal`. The caller publishes
    /// those counters right after a true return, with no throwing step in between.
    /// Used by the track and note edits and, through `commitTimingWithIds`, the chord timing edits; with
    /// `inChordTerms`, a Domain, Polyphony or Onsets fault is worded in chord terms (D17a); any other fault keeps
    /// the validator's text.
    bool commitTracks(Document next, int nextTrackId, int nextNoteId, std::string* refusal, bool inChordTerms = false);

    /// `commitTracks` for the chord timing edits (D3): first re-sorts every track's notes by (derived start, pitch,
    /// id) against `next`'s boundaries (a move or a resize reorders derived starts), then validates with the current
    /// track and note counters (a timing edit hands out no track or note id). Every note of `next` must anchor one
    /// of its chords: the removals drop the notes of the chords they remove before calling it.
    bool commitTiming(Document next, std::string* refusal);

    /// What a generator gives a generation transaction: the notes for the chords of the scope (empty: every chord),
    /// anchored, from the current document. `generateBass` and `generateLead` pass the pure generators of generate.h.
    using NoteGenerator = std::function<std::vector<GeneratedNote>(const Document&, const std::vector<int>&)>;

    /// What a generation transaction records on the track it writes (generate takes design K6): the family, the
    /// pattern (a `BassPattern` or `LeadPattern` value of `family`) and the take, already reduced modulo the
    /// pattern's `takeCount`.
    struct GenerateMark {
        GenerateFamily family = GenerateFamily::Bass;
        int pattern = 0;
        int take = 0;
    };

    enum class GenerateMode { Replace, Fill };
    bool writeBass(int trackId, BassPattern pattern, const std::vector<int>& scopeEventIds,
                   GenerateOptions options, GenerateMode mode, std::string* refusal);
    bool writeLead(int trackId, LeadPattern pattern, const std::vector<int>& scopeEventIds,
                   GenerateOptions options, GenerateMode mode, std::string* refusal);
    KeptNotes keptForWrite(int trackId, const GenerateMark& mark, GenerateMode mode) const;

    /// Resolves a non-empty scope for Fill, checking the track's anchors before deriving its empty chords.
    bool fillScope(int trackId, int variation, std::vector<int>& scope, std::string* refusal) const;

    /// The one body of `generateBass` and `generateLead` (D16, D22): refuses an unknown track, an empty progression,
    /// an unknown scope id (the first in the list) and, before anything is derived, a note of the track anchoring no
    /// chord; calls `generate`; refuses an all-rest Keep a note Replace or a result that would exhaust the note ids;
    /// removes the track's notes owned by
    /// the scope's chords (inactive ones included), inserts the generated notes with fresh ids, re-sorts, and commits
    /// through `commitTracks` (whole validation). The note selection is not set. When the resulting notes equal the
    /// track's current ones (nothing owned, nothing generated) it is a no-op (false, no reason) that records nothing
    /// (generate takes design K6, clarification 8); otherwise the same candidate also sets the track's `generated`
    /// to `mark` over the resolved scope (ascending), including the earlier current Keep a note record's chords
    /// when doing a Keep a note Fill, with the `noteFingerprint` of the new notes, and its
    /// `takes` entry for `mark`'s pattern to `mark.take` and puts `mark` in front of its `recent` list (an equal entry
    /// moves to the front, a new one evicts the oldest past `kMaxRecentTakes`, generate takes design K15), so notes,
    /// record, take and list are one step. A refusal changes nothing, the takes and the list included.
    bool generateIntoTrack(int trackId, const std::vector<int>& scopeEventIds, const NoteGenerator& generate,
                           const GenerateMark& mark, GenerateMode mode, std::string* refusal);

    /// `commitTiming` publishing `nextTrackId` and `nextNoteId` with the document (an insert that created tracks
    /// and notes): validated with them; the caller assigns the counters after a true return, as the track edits do.
    bool commitTimingWithIds(Document next, int nextTrackId, int nextNoteId, std::string* refusal);

    /// The one body of `appendProgression` and `replaceProgression`: checks `progressionRefusal`, builds
    /// the next document (events, sections and, for a replace, tracks emptied of notes) and commits it once.
    bool loadProgression(const std::vector<std::pair<Chord, double>>& steps, std::string sectionName,
                         ProgressionLoad how, std::string* refusal);

    /// The one body of `loadIntoSection` and `placeVariation` (section variations plan D15). Section `sectionId`
    /// must exist (asserted: both public operations refuse an unknown one first). Refuses with
    /// `placementRefusal`'s reasons in `appendProgression`'s words, then `attachChordNotes`' and the track
    /// invariant's (in chord terms). The chords are built as `insertChords` builds them, with fresh ids in order, and
    /// their notes attached in the same candidate. `Replace` keeps the section's id, colour and start, renames it to a
    /// non-empty `sectionName`, drops the replaced chords' notes and sets its record to `record`; `Before` and
    /// `After` add a section carrying `record`, made as `addSection` makes one. `selected` is the sorted local
    /// positions (0..n-1) of the placed chords to select, the last the anchor; empty selects every placed chord.
    /// ONE undoable step; the counters are published only after the commit.
    bool placeIntoSection(int sectionId, SectionPlace place, const std::vector<ChordSpec>& specs,
                          std::string sectionName, std::optional<SectionVariation> record,
                          const std::vector<int>& selected, std::string* refusal);

    /// Drops the selected ids no event of the current document has, moving a dropped anchor as
    /// `selectedEventIds` says, and re-sorts the rest into the document's strip order; does the same for the note
    /// selection against its track's notes (clearing it when the track is gone or nothing is left), and clears the
    /// fit target when its track or its chord is gone. Called after every change of `doc_` (a commit, an undo, a
    /// redo); `replace` clears all three unconditionally.
    void dropStaleSelection() noexcept;

    Document doc_;
    std::deque<Document> undoStack_;
    std::deque<Document> redoStack_;
    int nextId_;
    int nextSectionId_ = 1;
    int nextTrackId_ = 1;
    int nextNoteId_ = 1;
    std::uint64_t revision_ = 1;
    std::vector<int> selectedEventIds_;  // strip order; empty: nothing selected
    int anchorEventId_ = kNoEventId;     // one of selectedEventIds_, or kNoEventId when it is empty
    NoteSelection noteSelection_;        // the track's note order; empty ids exactly when trackId is kNoTrackId
    FitTarget fitTarget_;                // unset, or a track and a chord of doc_
};

}  // namespace chordlab
