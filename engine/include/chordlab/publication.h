#pragma once

#include "chordlab/compiler.h"
#include "chordlab/document.h"
#include "chordlab/limits.h"
#include "chordlab/note_event.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>

namespace chordlab {

/// One slot of the plug-in's snapshot handoff (a `TripleBuffer<SnapshotSlot>`): the compiled progression
/// as the scheduler plays it, plus `followHost`, the plug-in's gate on the transport, and `midiThru`, its
/// switch for passing the MIDI it hears to the output, which ride along
/// so that the audio thread picks up a progression and the flags that belong with it in one acquire. A
/// state load that replaces the progression and turns Follow Live on can therefore never make the audio
/// thread chase the old progression with the new flag. Preallocated: nothing here allocates.
///
/// The generation (`Publication::generation`, what `TripleBuffer::publish` is called with) covers the
/// scheduler's content only: `events`, `count`, `endBeat`, `loop`. `followHost` and `midiThru` sit outside
/// it. A flag-only change publishes a fresh slot with identical content under the same generation, which the
/// scheduler adopts as unchanged (no flush, playback goes on) while the plug-in reads the new flags from
/// the slot. That keeps the scheduler's rule "same generation, same content" exact.
///
/// Size: `kMaxSnapshotEvents` (12288) events of 24 bytes, about 288 KB a slot and 864 KB for the three of a
/// `TripleBuffer<SnapshotSlot>`, so a slot or a buffer belongs on the heap (or in static storage), never on a
/// stack (a secondary thread on macOS gets 512 KB).
struct SnapshotSlot {
    std::array<NoteEvent, kMaxSnapshotEvents> events;
    std::size_t count = 0;
    double endBeat = 0.0;
    bool loop = true;
    bool followHost = true;
    bool midiThru = true;  // `Document::midiThru`: the audio thread passes incoming MIDI through while true
};

/// Which part of a progression a picked section plays (section playback plan D1): `From` the section's first chord
/// to the progression's end, or `Loop` the section alone.
enum class PlayRangeMode { From, Loop };

/// A range of a progression to play, in its beats as they sound: `[start, end)`, and whether it repeats. Made by
/// `resolvePlayRange`; `fillSlot` cuts it out of the lane it fills (`cutPlayback`). Compared exactly, field by field.
struct PlayRange {
    double start = 0.0;
    double end = 0.0;
    bool loop = true;
};

constexpr bool operator==(const PlayRange& a, const PlayRange& b) noexcept {
    return a.start == b.start && a.end == b.end && a.loop == b.loop;
}

constexpr bool operator!=(const PlayRange& a, const PlayRange& b) noexcept {
    return !(a == b);
}

/// The producer's memory of its last publication, for change detection: the compiled content as
/// published (`compilePlayback`'s, or its cut over `range`), the effective loop (`range`'s when there is one, else
/// the document's), the two other flags, the range it was cut over (`nullopt`: the whole progression), and the
/// generation it went out with (0 before the first).
struct Publication {
    Compiled compiled;
    bool loop = true;
    bool followHost = true;
    bool midiThru = true;
    std::uint32_t generation = 0;
    std::optional<PlayRange> range;
};

/// The range the section with id `sectionId` plays in `mode`, from the chord spans as they sound
/// (`chordPlaySpans(doc)`, taken once): it starts at the span start of the section's first chord. `Loop` ends at the
/// span end of the section's last chord (the chord before the next section's first, or the last chord) and loops;
/// `From` ends at the last chord's span end and loops as the document does (`progressionLoop`). So a `Loop` range is
/// `sectionSpanBeats(doc, index)` bit for bit, and a `From` range ends at `sectionSpanBeats(doc, -1).end`.
/// `nullopt` for an id below 1, an id no section of `doc` has (a document without sections has none), an empty
/// document, or a range that is not `start < end`. Same preconditions as `compile`; runs `performDocument` when the
/// feel performs. Allocates: main thread only.
std::optional<PlayRange> resolvePlayRange(const Document& doc, int sectionId, PlayRangeMode mode);

/// The notes of `playback` (a lane's compiled playback, `compilePlaybackFor`'s) that start in `[start, end)`, shifted
/// so that `start` is beat 0 (section playback plan D3):
/// 1. An invalid range (a bound not finite, `start < 0`, or `end <= start`) gives no events and `endBeat` 0, with
///    `feelLimited` kept. A guard: `resolvePlayRange` never makes one.
/// 2. The events are paired into notes per pitch in event order (per pitch they alternate on, off) before anything is
///    clipped.
/// 3. A note is kept when its on's rounded tick, `llround(on * 960)`, lies in `[llround(start * 960),
///    llround(end * 960))`: `compilePlayback`'s "start together", so a track note on a chord's boundary tick goes
///    with that chord even where the chord's authored beat is up to half a tick off the grid. A note that started
///    before the range is dropped with its off and never re-struck.
/// 4. A kept note becomes `[max(0, on - start), min(off, end) - start)`, not snapped to the grid; one left with no
///    length is dropped. A note clipped at `end` to under `kMinNoteTicks` is kept, as `compilePlayback` keeps one
///    clipped at its `endBeat`.
/// 5. The events are sorted by `(beat, off before on, pitch)`, as `compile` sorts them.
/// 6. `endBeat` is `end - start` (an empty lane included) and `feelLimited` is `playback`'s.
/// Allocates: main thread only.
Compiled cutPlayback(const Compiled& playback, double start, double end);

/// Compiles what `doc` plays (`compilePlayback`: the audible lanes, chords and tracks, merged; tracks design D8)
/// and, when anything a slot carries differs from `last` (or nothing was published yet),
/// fills `slot` with it, records it in `last` and returns true: the caller then publishes `slot` under
/// `last.generation`. The generation is bumped when the content (events, endBeat, loop) changed and kept
/// when only `followHost` or `midiThru` did. Returns false, touching neither `slot` nor `last`, when the document
/// compiles to exactly what was last published (a browsed-key change, a no-op undo, a rejected command, a note
/// selection, an edit of a muted track's notes). The chord budget and the track caps bound the result to the
/// slot: at most `kMaxChordEvents` chord events (`kMaxChords`, document.h, and the feel's budget) plus an on and
/// an off per track note (`kMaxTracks` x `kMaxNotesPerTrack`), which is `kMaxSnapshotEvents`, the merge only
/// removing events. A document that did not fit would be adopted as empty by the scheduler anyway, so it is
/// published as empty, not truncated (and asserts). Allocates (compilePlayback): main thread only.
/// This is the four-argument `fillSlot` with every lane selected (`LaneSelection{}`).
bool fillSlot(const Document& doc, SnapshotSlot& slot, Publication& last);

/// The leader's own fill (per-track instruments plan I5): the three-argument `fillSlot` with
/// `compilePlaybackFor(doc, own)` in place of `compilePlayback(doc)`, so the slot carries only the lanes `own`
/// selects (with linked instances, `AllExcept` the lanes that followers play). Everything else is that
/// `fillSlot`'s contract: a change of `own` alone that changes the compiled events is content and bumps the
/// generation; one that changes nothing publishes nothing. Generations count up by one from 1 with every change
/// of content, so they stay below `kLinkGenerationBase` (link.h, 2^31), where a follower's link generations
/// start: reaching it would take 2^31 - 1 content changes. Allocates: main thread only.
/// This is the five-argument `fillSlot` with no range (`std::nullopt`).
bool fillSlot(const Document& doc, const LaneSelection& own, SnapshotSlot& slot, Publication& last);

/// The four-argument `fillSlot` over `range` (section playback plan D4): with a range, the slot carries
/// `cutPlayback(compilePlaybackFor(doc, own), range->start, range->end)` and loops as `range->loop` says, whatever the
/// document's Loop; with `nullopt`, exactly the four-argument `fillSlot`'s results. The content, and so the
/// generation, changes when the events, `endBeat` or the effective loop differ from `last`'s, or when `range` differs
/// from `last.range` (two sections with equal chords still bump; equal ranges do not). `last.range` records `range`.
/// The phone's session is the caller with a range; the plug-in always passes `nullopt`. Allocates: main thread only.
bool fillSlot(const Document& doc, const LaneSelection& own, const std::optional<PlayRange>& range,
              SnapshotSlot& slot, Publication& last);

}  // namespace chordlab
