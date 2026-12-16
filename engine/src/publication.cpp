#include "chordlab/publication.h"

#include "chordlab/link.h"
#include "chordlab/meter.h"

#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstddef>
#include <tuple>
#include <unordered_map>
#include <utility>
#include <vector>

namespace chordlab {

namespace {

/// The sort `compile` uses: (beat, off before on, pitch). `export.cpp`'s is file-local; this is its copy.
bool eventLess(const NoteEvent& a, const NoteEvent& b) {
    return std::make_tuple(a.beat, a.on ? 1 : 0, a.pitch) < std::make_tuple(b.beat, b.on ? 1 : 0, b.pitch);
}

/// `llround(beat * 960)`. The product is held inside the range of `long long` first, so a finite bound far beyond
/// any document cannot leave `llround`'s domain (no range `resolvePlayRange` makes comes near).
long long roundedTick(double beat) {
    constexpr double kLimit = 0x1p62;
    return std::llround(std::clamp(beat * kFeelTicksPerBeat, -kLimit, kLimit));
}

}  // namespace

std::optional<PlayRange> resolvePlayRange(const Document& doc, int sectionId, PlayRangeMode mode) {
    if (sectionId < 1) {
        return std::nullopt;
    }
    const auto section = std::find_if(doc.sections.begin(), doc.sections.end(),
                                      [sectionId](const Section& s) { return s.id == sectionId; });
    if (section == doc.sections.end()) {
        return std::nullopt;
    }
    const std::vector<PlaySpan> spans = chordPlaySpans(doc);
    if (spans.empty()) {
        return std::nullopt;
    }
    const std::size_t index = static_cast<std::size_t>(section - doc.sections.begin());
    const std::size_t first = static_cast<std::size_t>(section->firstEventIndex);
    const std::size_t next = index + 1 < doc.sections.size()
                                 ? static_cast<std::size_t>(doc.sections[index + 1].firstEventIndex)
                                 : spans.size();
    assert(first < next && next <= spans.size() && "the section invariants of Document::sections");
    if (!(first < next && next <= spans.size())) {
        return std::nullopt;
    }
    PlayRange range;
    range.start = spans[first].start;
    if (mode == PlayRangeMode::Loop) {
        range.end = spans[next - 1].end;
        range.loop = true;
    } else {
        range.end = spans.back().end;
        range.loop = doc.progressionLoop;
    }
    if (!(range.start < range.end)) {
        return std::nullopt;
    }
    return range;
}

Compiled cutPlayback(const Compiled& playback, double start, double end) {
    Compiled cut;
    cut.feelLimited = playback.feelLimited;
    if (!std::isfinite(start) || !std::isfinite(end) || start < 0.0 || !(start < end)) {
        return cut;
    }
    cut.endBeat = end - start;
    const long long startTick = roundedTick(start);
    const long long endTick = roundedTick(end);
    // Per pitch, the index of the on still waiting for its off. The notes of one pitch alternate on, off; an off
    // with no on waiting is ignored and an on never closed is dropped (neither occurs in a compiled playback).
    std::unordered_map<int, std::size_t> open;
    for (std::size_t i = 0; i < playback.events.size(); ++i) {
        const NoteEvent& event = playback.events[i];
        if (event.on) {
            open[event.pitch] = i;
            continue;
        }
        const auto waiting = open.find(event.pitch);
        if (waiting == open.end()) {
            continue;
        }
        const NoteEvent& on = playback.events[waiting->second];
        open.erase(waiting);
        const long long onTick = roundedTick(on.beat);
        if (onTick < startTick || onTick >= endTick) {
            continue;
        }
        const double noteStart = std::max(0.0, on.beat - start);
        const double noteEnd = std::min(event.beat, end) - start;
        if (!(noteStart < noteEnd)) {
            continue;
        }
        cut.events.push_back(NoteEvent{noteStart, true, on.pitch, on.velocity});
        cut.events.push_back(NoteEvent{noteEnd, false, event.pitch, event.velocity});
    }
    std::sort(cut.events.begin(), cut.events.end(), eventLess);
    return cut;
}

bool fillSlot(const Document& doc, SnapshotSlot& slot, Publication& last) {
    return fillSlot(doc, LaneSelection{}, slot, last);
}

bool fillSlot(const Document& doc, const LaneSelection& own, SnapshotSlot& slot, Publication& last) {
    return fillSlot(doc, own, std::nullopt, slot, last);
}

bool fillSlot(const Document& doc, const LaneSelection& own, const std::optional<PlayRange>& range,
              SnapshotSlot& slot, Publication& last) {
    Compiled compiled = range ? cutPlayback(compilePlaybackFor(doc, own), range->start, range->end)
                              : compilePlaybackFor(doc, own);
    const bool loop = range ? range->loop : doc.progressionLoop;
    const bool first = last.generation == 0;
    const bool contentChanged = first || compiled.events != last.compiled.events ||
                                compiled.endBeat != last.compiled.endBeat || loop != last.loop ||
                                range != last.range;
    const bool followChanged = first || doc.followHost != last.followHost;
    const bool thruChanged = first || doc.midiThru != last.midiThru;
    if (!contentChanged && !followChanged && !thruChanged) {
        return false;
    }
    const bool fits = compiled.events.size() <= slot.events.size();
    assert(fits && "the chord budget and the track caps bound compilePlaybackFor to one snapshot slot");
    slot.count = fits ? compiled.events.size() : 0;
    std::copy_n(compiled.events.begin(), slot.count, slot.events.begin());
    slot.endBeat = fits ? compiled.endBeat : 0.0;
    slot.loop = loop;
    slot.followHost = doc.followHost;
    slot.midiThru = doc.midiThru;
    last.compiled = std::move(compiled);
    last.loop = loop;
    last.range = range;
    last.followHost = doc.followHost;
    last.midiThru = doc.midiThru;
    if (contentChanged) {
        ++last.generation;
        assert(last.generation < kLinkGenerationBase && "an own generation stays below the link generations");
    }
    return true;
}

}  // namespace chordlab
