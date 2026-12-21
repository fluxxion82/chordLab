// latency_bench: the tracks design's D6 latency gate (not a test; check.sh only compiles it).
//
// Build and run (Release, its own build directory):
//   cmake -S engine -B engine/build-bench -DCMAKE_BUILD_TYPE=Release
//   cmake --build engine/build-bench --target latency_bench
//   engine/build-bench/latency_bench [runs] [snapshot-dump-path]
// Then time the Swift decode of the dumped snapshot: engine/tools/latency_bench/decode_bench.sh <dump>.
//
// It builds the worst document (256 one-bar chords with Contrary voice-leading and a section every 16 chords; 4 tracks
// of 1024 notes at the caps: two notes per onset per track, so 8 sound at once, the polyphony cap; a full 200-step
// undo history) and times the shell's command path (ChordLab::OnMessage in ChordLab/ChordLab.mm): applyCommandJson
// with the dirty check, RebuildPaletteLocked, PublishSnapshotLocked (fillSlot into a preallocated slot) and
// PushSnapshot (snapshotJson with SnapshotExtras), for a note edit, a selection change and a chord length edit that
// ripples every note; and (d) the note edit again on a leader whose four tracks are all followed (per-track
// instruments M1): its own fillSlot plays the chords only (AllExcept the four tracks), then it builds the link feed
// with the four tracks compiled and fills four followers' slots from it (fillSlotFromFeed). Then the audio thread: Scheduler::adopt of a full kMaxSnapshotEvents slot, the flush-and-chase
// block after it, seek-and-chase blocks and steady blocks at 64 frames.
//
// Section variations (plan 2026-12-17, D20): ten documents built from the worst one, (a) as it is and (b)-(j) with
// section variation records, each timed for a selection change, a note edit, a chord length edit and the snapshot
// alone; a retake on (c) (on a revision without variations, a loadPresetAtSection Replace with blues-12 of the same
// section); and playback on a second thread during 100 selection changes on (d), with its two controls. The
// records exist only where CHORDLAB_HAS_VARIATIONS is defined (engine/CMakeLists.txt defines it for this target on
// revisions that have them); the same file builds the same documents without them on an older revision.
//   engine/build-bench/latency_bench [runs] [snapshot-dump-path] [variation-dump-dir] [variations [letters]]
// The fourth argument "variations" runs the variation part alone; a fifth, such as "ag", only those documents.
// Use 200 '' '' follow to time only the four preset-suggestion reads (parse through serialized reply).

#include "chordlab/chord.h"
#include "chordlab/compiler.h"
#include "chordlab/document.h"
#include "chordlab/feel.h"
#include "chordlab/guide.h"
#include "chordlab/json_api.h"
#include "chordlab/limits.h"
#include "chordlab/link.h"
#include "chordlab/palette.h"
#include "chordlab/publication.h"
#include "chordlab/scheduler.h"
#include "chordlab/tracks.h"

#if defined(CHORDLAB_HAS_PRESET_FOLLOW)
#include "chordlab/preset_follow.h"
#endif

#if defined(CHORDLAB_HAS_VARIATIONS)
#include "chordlab/variations.h"
#endif

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <memory>
#include <random>
#include <set>
#include <string>
#include <thread>
#include <tuple>
#include <vector>

using namespace chordlab;

namespace {

using Clock = std::chrono::steady_clock;

double msSince(Clock::time_point start) {
    return std::chrono::duration<double, std::milli>(Clock::now() - start).count();
}

void require(bool ok, const char* what) {
    if (!ok) {
        std::fprintf(stderr, "latency_bench: %s\n", what);
        std::exit(1);
    }
}

struct Stats {
    double p50 = 0.0, p95 = 0.0, p99 = 0.0, max = 0.0, mean = 0.0;
};

Stats stats(std::vector<double> v) {
    Stats s;
    if (v.empty()) return s;
    std::sort(v.begin(), v.end());
    const auto at = [&](double q) {
        const std::size_t i = static_cast<std::size_t>(std::ceil(q * static_cast<double>(v.size()))) - 1;
        return v[std::min(i, v.size() - 1)];
    };
    s.p50 = at(0.50);
    s.p95 = at(0.95);
    s.p99 = at(0.99);
    s.max = v.back();
    double sum = 0.0;
    for (double x : v) sum += x;
    s.mean = sum / static_cast<double>(v.size());
    return s;
}

// --- the worst document --------------------------------------------------------------------------------------

constexpr int kChords = kMaxChords;        // 256 one-bar chords: 1024 beats
constexpr std::int64_t kOnsetSpacing = 1920;  // two beats: 512 onsets x 2 notes = 1024 notes per track
constexpr std::int64_t kNoteLength = 960;
constexpr int kTrackBase[kMaxTracks] = {24, 29, 96, 101};  // clear of the chords' pitches: nothing merges

struct Bench {
    std::unique_ptr<DocumentStore> store = std::make_unique<DocumentStore>();
    std::vector<int> trackIds;
};

Chord chordAt(int i) {
    // A ii-V-I-vi walk in sevenths and ninths, moving through the keys: five-note chords, borrowed roots.
    static const char* const kTypes[] = {"m7", "7", "maj7", "m9", "9", "7#11", "m7b5", "maj9"};
    return Chord{static_cast<PitchClass>((i * 5) % 12), &chordType(kTypes[i % 8])};
}

Bench buildWorst(const Feel& feel) {
    Bench b;
    DocumentStore& store = *b.store;
    for (int i = 0; i < kChords; ++i) {
        require(store.appendChord(chordAt(i), 4.0, 100) != kNoEventId, "appendChord refused");
    }
    store.setVoiceLeading(VoiceLeading::Contrary);
    store.setFeel(feel);
    for (int s = 0; s < kChords; s += 16) {
        require(store.addSection(s) != kNoSectionId, "addSection refused");
    }
    for (int t = 0; t < kMaxTracks; ++t) {
        const int id = store.addTrack(t < 2 ? TrackRole::Bass : TrackRole::Lead);
        require(id != kNoTrackId, "addTrack refused");
        b.trackIds.push_back(id);
        std::vector<NoteSpec> specs;
        for (int k = 0; k < kMaxNotesPerTrack / 2; ++k) {
            specs.push_back(NoteSpec{kTrackBase[t], k * kOnsetSpacing, kNoteLength, 90});
            specs.push_back(NoteSpec{kTrackBase[t] + 2, k * kOnsetSpacing, kNoteLength, 90});
        }
        std::string refusal;
        require(store.insertNotes(id, specs, &refusal).size() == specs.size(), "insertNotes refused");
    }
    require(trackPolyphony(store.doc()) == kMaxTrackPolyphony, "the document is not at the polyphony cap");
    // A full history: velocity edits of one note, alternating, through the store (not timed).
    const int note = store.doc().tracks[3].notes[100].id;
    for (std::size_t i = 0; i < DocumentStore::kMaxUndoDepth + 10; ++i) {
        require(store.updateNotes(b.trackIds[3], {NoteEdit{note, std::nullopt, std::nullopt, std::nullopt,
                                                           (i % 2 == 0) ? 80 : 90}}),
                "history edit refused");
    }
    // A live selection of 16 notes, as the roll would leave after a rubber band.
    std::vector<int> sel;
    for (int k = 0; k < 16; ++k) sel.push_back(store.doc().tracks[0].notes[static_cast<std::size_t>(k)].id);
    store.setNoteSelection(b.trackIds[0], sel);
    return b;
}

// --- the shell's command path ---------------------------------------------------------------------------------

/// What a leader adds when every track of its document is followed by another instance (per-track instruments
/// M1): its own slot carries every lane except the followed ones, and each publish builds a feed and fills each
/// follower's link slot from it (in the plug-in the registry does those fills under its mutex).
struct LinkedLeader {
    LaneUids uids;
    LaneSelection own{LaneSelection::Mode::AllExcept, {}};
    std::vector<std::string> followed;
    std::vector<std::unique_ptr<SnapshotSlot>> followerSlots;
    std::vector<Publication> followerPublications;
    std::shared_ptr<const LinkFeed> feed;

    explicit LinkedLeader(const Document& doc) {
        int n = 0;
        require(uids.cover(doc, {}, [&n] { return "lane-uid-" + std::to_string(++n); }), "cover changed nothing");
        for (const Track& t : doc.tracks) {
            own.lanes.push_back(trackLane(t.id));
            followed.push_back(uids.uidOf(t.id));
            followerSlots.push_back(std::make_unique<SnapshotSlot>());
            followerPublications.emplace_back();
        }
    }

    /// The link part of a publish: the feed, then every follower's fill.
    void publishLinks(const Document& doc) {
        feed = buildLinkFeed(doc, "bench-document", uids, "bench-lineage", followed);
        for (std::size_t i = 0; i < followed.size(); ++i) {
            fillSlotFromFeed(feed.get(), followed[i], "bench-document", *followerSlots[i], followerPublications[i]);
        }
    }
};

/// What ChordLab::OnMessage does under mModelMutex for an accepted command, then PushSnapshot's section. With a
/// `LinkedLeader`, the fill is the leader's own (its selection) and the link part follows it.
struct Shell {
    DocumentStore& store;
    Palette palette;
    std::unique_ptr<SnapshotSlot> slot = std::make_unique<SnapshotSlot>();
    Publication publication;
    std::string lastJson;
    std::unique_ptr<LinkedLeader> leader;

    explicit Shell(DocumentStore& s, bool linked = false)
        : store(s), palette(buildPalette(s.doc().browsedKey, s.doc().projectKey)) {
        if (linked) {
            leader = std::make_unique<LinkedLeader>(store.doc());
            fillSlot(store.doc(), leader->own, *slot, publication);
            leader->publishLinks(store.doc());
        } else {
            fillSlot(store.doc(), *slot, publication);
        }
    }
};

struct Sample {
    double apply, palette, fill, link, snapshot, total;
};

Sample runCommand(Shell& shell, const std::string& json) {
    Sample s{};
    std::string error;
    bool documentChanged = false;
    const auto t0 = Clock::now();
    const bool accepted = applyCommandJson(shell.store, json, error, &documentChanged);
    s.apply = msSince(t0);
    if (!accepted) {
        std::fprintf(stderr, "latency_bench: command refused: %s\n  %s\n", error.c_str(), json.c_str());
        std::exit(1);
    }
    const auto t1 = Clock::now();
    shell.palette = buildPalette(shell.store.doc().browsedKey, shell.store.doc().projectKey);  // RebuildPaletteLocked
    s.palette = msSince(t1);
    const auto t2 = Clock::now();
    if (shell.leader) {
        fillSlot(shell.store.doc(), shell.leader->own, *shell.slot, shell.publication);
    } else {
        fillSlot(shell.store.doc(), *shell.slot, shell.publication);  // PublishSnapshotLocked (publish is a swap)
    }
    s.fill = msSince(t2);
    if (shell.leader) {
        const auto tl = Clock::now();
        shell.leader->publishLinks(shell.store.doc());
        s.link = msSince(tl);
    }
    const auto t3 = Clock::now();
    const SnapshotExtras extras{shell.store.noteSelection(), shell.store.revision()};
    shell.lastJson = snapshotJson(shell.store.doc(), shell.palette, shell.store.selectedEventId(),
                                  shell.store.selectedEventIds(), extras);
    s.snapshot = msSince(t3);
    s.total = s.apply + s.palette + s.fill + s.link + s.snapshot;
    return s;
}

void printPath(const char* name, const std::vector<Sample>& samples, bool linked = false) {
    std::vector<double> apply, palette, fill, link, snapshot, total;
    for (const Sample& s : samples) {
        apply.push_back(s.apply);
        palette.push_back(s.palette);
        fill.push_back(s.fill);
        link.push_back(s.link);
        snapshot.push_back(s.snapshot);
        total.push_back(s.total);
    }
    const Stats t = stats(total);
    std::printf("  %s (%zu runs)\n", name, samples.size());
    std::printf("    %-34s %8s %8s %8s %8s %7s\n", "stage (ms)", "p50", "p95", "max", "mean", "share");
    const auto row = [&](const char* label, const std::vector<double>& v) {
        const Stats s = stats(v);
        std::printf("    %-34s %8.3f %8.3f %8.3f %8.3f %6.1f%%\n", label, s.p50, s.p95, s.max, s.mean,
                    100.0 * s.mean / t.mean);
    };
    row("applyCommandJson (+ dirty check)", apply);
    row("buildPalette", palette);
    if (linked) {
        row("fillSlot (AllExcept four tracks)", fill);
        row("buildLinkFeed + 4 fillSlotFromFeed", link);
    } else {
        row("fillSlot (compilePlayback)", fill);
    }
    row("snapshotJson", snapshot);
    row("total", total);
}

template <typename F>
std::vector<double> timeRuns(int runs, F&& f) {
    std::vector<double> v;
    v.reserve(static_cast<std::size_t>(runs));
    for (int i = 0; i < runs; ++i) {
        const auto t0 = Clock::now();
        f(i);
        v.push_back(msSince(t0));
    }
    return v;
}

void printPart(const char* label, const std::vector<double>& v) {
    require(!v.empty(), "a timed part has no samples");
    const Stats s = stats(v);
    std::printf("    %-34s %8.3f %8.3f %8.3f %8.3f\n", label, s.p50, s.p95, s.max, s.mean);
}

volatile std::size_t gSink = 0;  // keeps the parts' results alive

void commandPaths(const char* variant, const Feel& feel, int runs, const char* dumpPath) {
    Bench b = buildWorst(feel);
    DocumentStore& store = *b.store;
    const Compiled chords = compile(store.doc());
    const Compiled playback = compilePlayback(store.doc());
    std::printf("\n== %s: %zu chords, %d tracks x %zu notes, history %zu steps; compile %zu events%s, "
                "compilePlayback %zu events\n",
                variant, store.doc().events.size(), kMaxTracks, store.doc().tracks[0].notes.size(),
                DocumentStore::kMaxUndoDepth, chords.events.size(), chords.feelLimited ? " (feelLimited: block)" : "",
                playback.events.size());
    Shell shell(store);

    // (a) a note edit: a drag of one note (pitch down one, start +240 ticks), as the roll sends it, alternating so
    // that every run is a real change; with baseRevision as the roll's gestures carry it.
    const int trackId = b.trackIds[0];
    const TrackNote moved = store.doc().tracks[0].notes[500];
    const std::int64_t baseStart = noteStart(store.doc(), moved);
    std::vector<Sample> noteEdit;
    for (int i = 0; i < runs; ++i) {
        const bool away = i % 2 == 0;
        const std::string json = "{\"schema\":1,\"cmd\":\"updateNotes\",\"trackId\":" + std::to_string(trackId) +
                                 ",\"baseRevision\":" + std::to_string(store.revision()) + ",\"notes\":[{\"id\":" +
                                 std::to_string(moved.id) + ",\"pitch\":" + std::to_string(moved.pitch - (away ? 1 : 0)) +
                                 ",\"start\":" + std::to_string(baseStart + (away ? 240 : 0)) + "}]}";
        noteEdit.push_back(runCommand(shell, json));
    }
    const std::size_t snapshotBytes = shell.lastJson.size();

    // (b) a selection change: 16 notes, then 16 others.
    std::vector<Sample> selection;
    for (int i = 0; i < runs; ++i) {
        std::string ids;
        for (int k = 0; k < 16; ++k) {
            const std::size_t at = static_cast<std::size_t>((i % 2 == 0 ? 200 : 300) + k);
            ids += (k ? "," : "") + std::to_string(store.doc().tracks[1].notes[at].id);
        }
        const std::string json = "{\"schema\":1,\"cmd\":\"selectNotes\",\"trackId\":" + std::to_string(b.trackIds[1]) +
                                 ",\"ids\":[" + ids + "]}";
        selection.push_back(runCommand(shell, json));
    }

    // (c) a chord timing edit: chord 0 shortened by half a beat and back, which ripples every note after it.
    const int firstChord = store.doc().events[0].id;
    std::vector<Sample> ripple;
    for (int i = 0; i < runs; ++i) {
        const std::string json = "{\"schema\":1,\"cmd\":\"setLength\",\"id\":" + std::to_string(firstChord) +
                                 ",\"lengthBeats\":" + (i % 2 == 0 ? "3.5" : "4") + "}";
        ripple.push_back(runCommand(shell, json));
    }

    // (d) the note edit of (a) on a leader whose four tracks are all followed: its own fill, the feed and the four
    // followers' fills. The edited note is in a followed track, so the leader's own content does not change (its
    // fill compiles and compares) while one follower's does.
    Shell linkedShell(store, true);
    std::vector<Sample> linkedNoteEdit;
    for (int i = 0; i < runs; ++i) {
        const bool away = i % 2 == 0;
        const std::string json = "{\"schema\":1,\"cmd\":\"updateNotes\",\"trackId\":" + std::to_string(trackId) +
                                 ",\"baseRevision\":" + std::to_string(store.revision()) + ",\"notes\":[{\"id\":" +
                                 std::to_string(moved.id) + ",\"pitch\":" + std::to_string(moved.pitch - (away ? 1 : 0)) +
                                 ",\"start\":" + std::to_string(baseStart + (away ? 240 : 0)) + "}]}";
        linkedNoteEdit.push_back(runCommand(linkedShell, json));
    }
    require(linkedShell.leader->followerPublications[0].generation == kLinkGenerationBase + 1 +
                                                                           static_cast<std::uint32_t>(runs),
            "the followed track's follower did not see every edit");

    printPath("(a) note edit: updateNotes", noteEdit);
    printPath("(b) selection change: selectNotes", selection);
    printPath("(c) chord timing edit: setLength chord 0 (ripples every note)", ripple);
    printPath("(d) note edit, four tracks followed: updateNotes on the leader", linkedNoteEdit, true);

    // What the stages are made of, timed alone on the same document.
    std::printf("  parts (ms, %d runs each)\n", runs);
    std::printf("    %-34s %8s %8s %8s %8s\n", "part", "p50", "p95", "max", "mean");
    printPart("Document copy (dirty check)", timeRuns(runs, [&](int) {
                  const Document copy = store.doc();
                  gSink = gSink + copy.tracks.size();
              }));
    const Document copy = store.doc();
    printPart("Document == (dirty check)", timeRuns(runs, [&](int) { gSink = gSink + (copy == store.doc() ? 1 : 0); }));
    printPart("applyCommandJson, no dirty check", timeRuns(runs, [&](int i) {
                  std::string error;
                  const bool away = i % 2 == 0;
                  const std::string json =
                      "{\"schema\":1,\"cmd\":\"updateNotes\",\"trackId\":" + std::to_string(trackId) +
                      ",\"notes\":[{\"id\":" + std::to_string(moved.id) + ",\"pitch\":" +
                      std::to_string(moved.pitch - (away ? 1 : 0)) + ",\"start\":" +
                      std::to_string(baseStart + (away ? 240 : 0)) + "}]}";
                  require(applyCommandJson(store, json, error), "note edit refused");
              }));
    printPart("compile (chords)", timeRuns(runs, [&](int) { gSink = gSink + compile(store.doc()).events.size(); }));
    printPart("compilePlayback", timeRuns(runs, [&](int) { gSink = gSink + compilePlayback(store.doc()).events.size(); }));
    printPart("buildLinkFeed, four tracks followed", timeRuns(runs, [&](int) {
                  gSink = gSink + buildLinkFeed(store.doc(), "d", linkedShell.leader->uids, "l",
                                                linkedShell.leader->followed)->lanes.size();
              }));
    printPart("voicings", timeRuns(runs, [&](int) { gSink = gSink + voicings(store.doc()).size(); }));
    printPart("chordPlaySpans (given compile)", timeRuns(runs, [&](int) {
                  gSink = gSink + chordPlaySpans(store.doc(), chords).size();
              }));
    printPart("harmonicGuide x 256", timeRuns(runs, [&](int) {
                  for (const auto& e : store.doc().events) gSink = gSink + harmonicGuide(e.chord, store.doc().projectKey).scaleMask;
              }));
    {
        // The tracks' share of snapshotJson: the same document with its tracks' notes, then its tracks, removed.
        const SnapshotExtras extras{store.noteSelection(), store.revision()};
        Document noNotes = store.doc();
        for (Track& t : noNotes.tracks) t.notes.clear();
        printPart("snapshotJson, tracks without notes", timeRuns(runs, [&](int) {
                      gSink = gSink + snapshotJson(noNotes, shell.palette, -1, {}, extras).size();
                  }));
        Document noTracks = noNotes;
        noTracks.tracks.clear();
        printPart("snapshotJson, no tracks", timeRuns(runs, [&](int) {
                      gSink = gSink + snapshotJson(noTracks, shell.palette, -1, {}, extras).size();
                  }));
    }
    std::printf("  snapshot JSON: %zu bytes (%.1f KiB)\n", snapshotBytes, static_cast<double>(snapshotBytes) / 1024.0);

    if (dumpPath != nullptr) {
        // The note-edit snapshot, the worst the UI decodes per edit.
        const SnapshotExtras extras{store.noteSelection(), store.revision()};
        const std::string json =
            snapshotJson(store.doc(), shell.palette, store.selectedEventId(), store.selectedEventIds(), extras);
        std::ofstream out(dumpPath, std::ios::binary);
        out << json;
        std::printf("  dumped %zu bytes to %s\n", json.size(), dumpPath);
    }
}

// --- the audio thread ----------------------------------------------------------------------------------------

constexpr int kFrames = 64;

/// The full-slot document of test_publication.cpp: 128 one-bar sevenths played Pulse (kMaxChordEvents) and
/// kMaxTracks x kMaxNotesPerTrack short notes, nothing merged: exactly kMaxSnapshotEvents events.
std::unique_ptr<DocumentStore> fullSlotDocument() {
    auto store = std::make_unique<DocumentStore>();
    for (int i = 0; i < 128; ++i) store->appendChord(Chord{static_cast<PitchClass>(i % 12), &chordType("7")}, 4.0, 100);
    store->setFeel(Feel{Rhythm::Pulse});
    const std::int64_t end = chordBoundaryTicks(store->doc()).back();
    const std::int64_t spacing = end / kMaxNotesPerTrack;
    for (int t = 0; t < kMaxTracks; ++t) {
        const int id = store->addTrack(TrackRole::Bass);
        std::vector<NoteSpec> specs;
        for (int k = 0; k < kMaxNotesPerTrack; ++k) specs.push_back(NoteSpec{24 + 2 * t, k * spacing, kMinTrackNoteTicks, 100});
        require(store->insertNotes(id, specs).size() == specs.size(), "full-slot insertNotes refused");
    }
    return store;
}

double usSince(Clock::time_point start) {
    return std::chrono::duration<double, std::micro>(Clock::now() - start).count();
}

void audioRow(const char* label, const std::vector<double>& us, double deadlineUs) {
    const Stats s = stats(us);
    std::printf("    %-30s %9.2f %9.2f %9.2f  %5.1f%% %5.1f%%\n", label, s.p50, s.p99, s.max, 100.0 * s.p99 / deadlineUs,
                100.0 * s.max / deadlineUs);
}

void audioThread(const SnapshotSlot& slot, const char* label) {
    std::printf("\n== audio thread: %s, %zu events, endBeat %.1f, %d-frame blocks, output capacity 512\n", label,
                slot.count, slot.endBeat, kFrames);
    std::printf("    %-30s %9s %9s %9s  %6s %6s\n", "us", "p50", "p99", "max", "p99/dl", "max/dl");
    std::array<MidiOut, 512> out{};  // ChordLab.h: kMidiOutCapacity
    const double rates[] = {44100.0, 48000.0};
    const double tempos[] = {120.0, 300.0};
    std::mt19937 rng(20261114);
    for (double sr : rates) {
        for (double bpm : tempos) {
            const double deadlineUs = 1e6 * kFrames / sr;
            const double beatsPerBlock = kFrames * bpm / 60.0 / sr;
            std::printf("  %.1f kHz, %.0f bpm (deadline %.0f us)\n", sr / 1000.0, bpm, deadlineUs);
            auto scheduler = std::make_unique<Scheduler>();
            scheduler->reset(sr);
            std::uint32_t generation = 1;
            Snapshot snap{slot.events.data(), slot.count, slot.endBeat, slot.loop, generation};
            scheduler->adopt(snap);
            std::size_t written = 0;
            double ppq = 0.0;
            const auto block = [&](double at) {
                const BlockInfo info{at, kFrames, sr, bpm, true, true};
                scheduler->process(info, out.data(), out.size(), written);
            };
            for (int i = 0; i < 100; ++i, ppq += beatsPerBlock) block(ppq);  // warm, playing

            // adopt of a new generation alone, then the block after it (release all + chase over the slot).
            std::vector<double> adoptUs, flushUs, seekUs, worstSeekUs, steadyUs;
            std::uniform_real_distribution<double> anywhere(0.0, 2.0 * slot.endBeat);
            for (int i = 0; i < 2000; ++i) {
                ppq = anywhere(rng);
                block(ppq);  // a seek to somewhere
                ppq += beatsPerBlock;
                block(ppq);
                ppq += beatsPerBlock;
                snap.generation = ++generation;
                auto t0 = Clock::now();
                scheduler->adopt(snap);
                adoptUs.push_back(usSince(t0));
                t0 = Clock::now();
                block(ppq);
                flushUs.push_back(usSince(t0));
                ppq += beatsPerBlock;
            }
            // Seek-and-chase blocks at random positions over two wraps.
            for (int i = 0; i < 2000; ++i) {
                block(ppq);
                ppq = anywhere(rng);
                const auto t0 = Clock::now();
                block(ppq);
                seekUs.push_back(usSince(t0));
                ppq += beatsPerBlock;
            }
            // The worst seek: just before the end of the second wrap, where placeCursor scans the whole previous
            // wrap and then this one, and the chase scans this one.
            std::uniform_real_distribution<double> nearEnd(2.0 * slot.endBeat - 0.5, 2.0 * slot.endBeat - 0.001);
            for (int i = 0; i < 2000; ++i) {
                block(1.0 + i * 0.01);
                ppq = nearEnd(rng);
                const auto t0 = Clock::now();
                block(ppq);
                worstSeekUs.push_back(usSince(t0));
            }
            // Steady blocks: 200000 consecutive blocks from beat 0 (at 300 bpm and 48 kHz about 267 beats).
            ppq = 0.0;
            block(ppq);
            ppq += beatsPerBlock;
            for (int i = 0; i < 200000; ++i, ppq += beatsPerBlock) {
                const auto t0 = Clock::now();
                block(ppq);
                steadyUs.push_back(usSince(t0));
            }
            audioRow("adopt (new generation)", adoptUs, deadlineUs);
            audioRow("block after adopt (flush+chase)", flushUs, deadlineUs);
            audioRow("seek-and-chase, random", seekUs, deadlineUs);
            audioRow("seek-and-chase, wrap 2 end", worstSeekUs, deadlineUs);
            audioRow("steady block", steadyUs, deadlineUs);
        }
    }
}

// --- section variations (plan 2026-12-17, D20) -----------------------------------------------------------------

/// One section of a variation document: its first chord and, where the build has variations, its record.
struct PlannedSection {
    int first;
    int sourceId = 0;  // 0: a plain section; else the record's source section id (take 0)
    int kind = 0;      // the record's kind, as `VariationKind`'s value: 0 ending, 2 secondHalf, 3 colour
};

struct VariationDocPlan {
    const char* name;
    std::vector<Chord> chords;  // kChords of them, replacing buildWorst's
    std::vector<PlannedSection> sections;  // ids 1.. in order
    int records;  // asserted where the build has variations
    int keys;     // distinct (source, kind, target) keys of the records, asserted when >= 0
};

constexpr int kEnding = 0;
constexpr int kSecondHalf = 2;
constexpr int kColour = 3;

std::vector<VariationDocPlan> variationPlans() {
    std::vector<VariationDocPlan> plans;
    const auto worstChords = [] {
        std::vector<Chord> c;
        for (int i = 0; i < kChords; ++i) c.push_back(chordAt(i));
        return c;
    };
    {  // (a) today's worst document
        VariationDocPlan p{"(a) worst document, no records", worstChords(), {}, 0, 0};
        for (int s = 0; s < kChords; s += 16) p.sections.push_back({s});
        plans.push_back(p);
    }
    {  // (b) every section after the first a New second half of the one before
        VariationDocPlan p{"(b) 16 sections, each a New second half of the one before", worstChords(), {}, 15, -1};
        for (int s = 0; s < kChords; s += 16) p.sections.push_back({s, s == 0 ? 0 : s / 16, kSecondHalf});
        plans.push_back(p);
    }
    {  // (c) one 12-chord source, 20 take-0 variations of it, a 4-chord plain last section
        VariationDocPlan p{"(c) a 12-chord source and 20 New second half variations", {}, {}, 20, 1};
        for (int k = 0; k < 21; ++k) {
            for (int i = 0; i < 12; ++i) p.chords.push_back(chordAt(i));
            p.sections.push_back({12 * k, k == 0 ? 0 : 1, kSecondHalf});
        }
        for (int i = 0; i < 4; ++i) p.chords.push_back(chordAt(i));
        p.sections.push_back({252});
        plans.push_back(p);
    }
    {  // (d) one 16-chord source, 14 x (variation + a one-chord section on its own chord), a 2-chord last section
        VariationDocPlan p{"(d) a 16-chord source, 14 variations with 14 different targets", {}, {}, 14, 14};
        for (int i = 0; i < 16; ++i) p.chords.push_back(chordAt(i));
        p.sections.push_back({0});
        for (int j = 0; j < 14; ++j) {
            p.sections.push_back({static_cast<int>(p.chords.size()), 1, kSecondHalf});
            for (int i = 0; i < 16; ++i) p.chords.push_back(chordAt(i));
            p.sections.push_back({static_cast<int>(p.chords.size())});
            p.chords.push_back(Chord{static_cast<PitchClass>(j % 12), &chordType(j < 12 ? "maj" : "min")});
        }
        p.sections.push_back({static_cast<int>(p.chords.size())});
        p.chords.push_back(chordAt(0));
        p.chords.push_back(chordAt(1));
        plans.push_back(p);
    }
    {  // (e) 128 two-chord sections alternating source and Different ending, every pair different
        static const char* const kPairTypes[] = {"maj", "min", "maj7", "m7", "9", "m9"};
        VariationDocPlan p{"(e) 64 two-chord sources, each with a Different ending", {}, {}, 64, -1};
        for (int k = 0; k < 64; ++k) {
            const Chord a{static_cast<PitchClass>(k % 12), &chordType(kPairTypes[k / 12])};
            const Chord b{static_cast<PitchClass>((k + 7) % 12), &chordType("7")};
            p.sections.push_back({4 * k});
            p.sections.push_back({4 * k + 2, 2 * k + 1, kEnding});
            for (int r = 0; r < 2; ++r) {
                p.chords.push_back(a);
                p.chords.push_back(b);
            }
        }
        plans.push_back(p);
    }
    const auto longSource = [&](const char* name, bool distinct, int kind, bool presetSource = false) {
        // (f), (g), (i), (j) one 128-chord source (chordAt, or Dm G C Am repeated: four fitting presets open like
        // it), then 128 one-chord variations of it of `kind`
        VariationDocPlan p{name, {}, {}, 128, presetSource ? -1 : (distinct ? 128 : 1)};
        static const std::pair<int, const char*> kDmGCAm[] = {{2, "min"}, {7, "maj"}, {0, "maj"}, {9, "min"}};
        for (int i = 0; i < 128; ++i) {
            p.chords.push_back(presetSource ? Chord{static_cast<PitchClass>(kDmGCAm[i % 4].first),
                                                    &chordType(kDmGCAm[i % 4].second)}
                                            : chordAt(i));
        }
        p.sections.push_back({0});
        std::vector<Chord> others;
        for (int r = 0; r < 12 && others.size() < 127; ++r) {
            for (const ChordType& t : allChordTypes()) {
                const Chord c{static_cast<PitchClass>(r), &t};
                if (!(c == chordAt(0)) && others.size() < 127) others.push_back(c);
            }
        }
        for (int j = 0; j < 128; ++j) {
            p.sections.push_back({128 + j, 1, kind});
            p.chords.push_back(!distinct || j == 0 ? chordAt(0) : others[static_cast<std::size_t>(j - 1)]);
        }
        return p;
    };
    plans.push_back(longSource("(f) a 128-chord source, 128 one-chord variations, one target", false, kSecondHalf));
    plans.push_back(longSource("(g) a 128-chord source, 128 one-chord variations, 128 targets", true, kSecondHalf));
    {  // (h) 256 one-chord sections, each after the first a New colour of the one before
        VariationDocPlan p{"(h) 256 one-chord sections, each a New colour of the one before", worstChords(), {}, 255, -1};
        for (int s = 0; s < kChords; ++s) p.sections.push_back({s, s == 0 ? 0 : s, kColour});
        plans.push_back(p);
    }
    plans.push_back(longSource("(i) a 128-chord source, 128 one-chord New colour variations, one target", false,
                               kColour));
    plans.push_back(longSource("(j) as (g), the source repeating Dm G C Am (preset-borrowed takes)", true,
                               kSecondHalf, true));
    return plans;
}

/// `buildWorst` with the plan's chords and sections (and records), through `replace`, then buildWorst's history and
/// note selection again (replace clears both).
Bench buildVariationDoc(const VariationDocPlan& plan) {
    Bench b = buildWorst(Feel{Rhythm::Arpeggio});
    DocumentStore& store = *b.store;
    require(plan.chords.size() == static_cast<std::size_t>(kChords), "a variation document needs 256 chords");
    Document doc = store.doc();
    for (std::size_t i = 0; i < doc.events.size(); ++i) doc.events[i].chord = plan.chords[i];
    doc.sections.clear();
    for (std::size_t k = 0; k < plan.sections.size(); ++k) {
        const PlannedSection& ps = plan.sections[k];
        Section section{static_cast<int>(k) + 1, "Part " + std::to_string(k + 1),
                        static_cast<int>(k) % kNumSectionColours, ps.first};
#if defined(CHORDLAB_HAS_VARIATIONS)
        if (ps.sourceId != 0) section.variation = SectionVariation{static_cast<VariationKind>(ps.kind), 0, ps.sourceId};
#endif
        doc.sections.push_back(std::move(section));
    }
    require(sectionsWellFormed(doc), "a variation document's sections are not well formed");
    store.replace(std::move(doc), store.nextId(), 0, store.nextTrackId(), store.nextNoteId());
    const int note = store.doc().tracks[3].notes[100].id;
    for (std::size_t i = 0; i < DocumentStore::kMaxUndoDepth + 10; ++i) {
        require(store.updateNotes(b.trackIds[3], {NoteEdit{note, std::nullopt, std::nullopt, std::nullopt,
                                                           (i % 2 == 0) ? 80 : 90}}),
                "history edit refused");
    }
    std::vector<int> sel;
    for (int k = 0; k < 16; ++k) sel.push_back(store.doc().tracks[0].notes[static_cast<std::size_t>(k)].id);
    store.setNoteSelection(b.trackIds[0], sel);
#if defined(CHORDLAB_HAS_VARIATIONS)
    int records = 0;
    std::set<std::tuple<int, int, int, const ChordType*>> keys;
    for (const Section& section : store.doc().sections) {
        if (!section.variation.has_value()) continue;
        ++records;
        const Chord target = variationTarget(store.doc(), section.id);
        keys.insert({section.variation->sourceSectionId, static_cast<int>(section.variation->kind), target.root,
                     target.type});
    }
    require(records == plan.records, "a variation document has the wrong record count");
    require(plan.keys < 0 || static_cast<int>(keys.size()) == plan.keys,
            "a variation document has the wrong number of distinct (source, kind, target) keys");
    std::printf("  %s: %zu sections, %d records, %zu distinct (source, kind, target) keys\n", plan.name,
                store.doc().sections.size(), records, keys.size());
#else
    std::printf("  %s: %zu sections, built without records (no variations in this revision)\n", plan.name,
                store.doc().sections.size());
#endif
    return b;
}

std::string selectNotesJson(const DocumentStore& store, int trackId, int i) {
    std::string ids;
    for (int k = 0; k < 16; ++k) {
        const std::size_t at = static_cast<std::size_t>((i % 2 == 0 ? 200 : 300) + k);
        ids += (k ? "," : "") + std::to_string(store.doc().tracks[1].notes[at].id);
    }
    return "{\"schema\":1,\"cmd\":\"selectNotes\",\"trackId\":" + std::to_string(trackId) + ",\"ids\":[" + ids + "]}";
}

void totalsRow(const char* label, const std::vector<Sample>& samples) {
    std::vector<double> total, snapshot;
    for (const Sample& s : samples) {
        total.push_back(s.total);
        snapshot.push_back(s.snapshot);
    }
    printPart(label, total);
    std::string inner = std::string("  of which snapshotJson");
    printPart(inner.c_str(), snapshot);
}

/// Playback on a second thread during `selections` selection changes on `b` (D20): the audio thread plays a slot
/// filled once from the document and never written again, starting with the main thread on a barrier and running
/// until the last selection has returned. Repeated until the blocks span every selection. Then the two controls.
void playbackDuringSelections(Bench& b, int selections) {
    DocumentStore& store = *b.store;
    auto slot = std::make_unique<SnapshotSlot>();
    Publication publication;
    fillSlot(store.doc(), *slot, publication);
    const double sr = 48000.0;
    const double bpm = 120.0;
    const double deadlineUs = 1e6 * kFrames / sr;
    const double beatsPerBlock = kFrames * bpm / 60.0 / sr;
    Shell shell(store);
    std::vector<double> concurrentBlocks;
    std::vector<double> concurrentSelections;
    int attempts = 0;
    for (;; ++attempts) {
        require(attempts < 10, "the audio thread never covered the selection span");
        auto scheduler = std::make_unique<Scheduler>();
        scheduler->reset(sr);
        Snapshot snap{slot->events.data(), slot->count, slot->endBeat, slot->loop, 1};
        scheduler->adopt(snap);
        std::array<MidiOut, 512> out{};
        std::atomic<int> ready{0};
        std::atomic<bool> go{false};
        std::atomic<bool> done{false};
        std::atomic<bool> started{false};
        std::vector<double> blocks;
        blocks.reserve(4000000);
        Clock::time_point firstBlockStart, lastBlockEnd;  // of the timed blocks
        std::thread audio([&] {
            double ppq = 0.0;
            std::size_t written = 0;
            const auto block = [&] {
                const BlockInfo info{ppq, kFrames, sr, bpm, true, true};
                scheduler->process(info, out.data(), out.size(), written);
                ppq += beatsPerBlock;
            };
            for (int i = 0; i < 1000; ++i) block();  // warm
            ready.fetch_add(1);
            while (!go.load()) {
            }
            while (!done.load()) {
                const auto t0 = Clock::now();
                if (blocks.empty()) {
                    firstBlockStart = t0;
                    started.store(true);  // the selections start after the first timed block has
                }
                block();
                const auto t1 = Clock::now();
                blocks.push_back(std::chrono::duration<double, std::micro>(t1 - t0).count());
                lastBlockEnd = t1;
            }
        });
        runCommand(shell, selectNotesJson(store, b.trackIds[1], 1));  // warm
        ready.fetch_add(1);
        while (ready.load() < 2) {
        }
        std::vector<double> sel;
        go.store(true);
        while (!started.load()) {
        }
        const Clock::time_point selFirst = Clock::now();
        for (int i = 0; i < selections; ++i) sel.push_back(runCommand(shell, selectNotesJson(store, b.trackIds[1], i)).total);
        const Clock::time_point selLast = Clock::now();
        done.store(true);
        audio.join();
        // Kept only when the timed blocks span every selection, from the first block's start to the last one's end.
        if (!blocks.empty() && !sel.empty() && firstBlockStart <= selFirst && lastBlockEnd >= selLast) {
            concurrentBlocks = std::move(blocks);
            concurrentSelections = std::move(sel);
            break;
        }
    }
    // Control 1: the same number of blocks with no commands running.
    std::vector<double> quietBlocks;
    {
        auto scheduler = std::make_unique<Scheduler>();
        scheduler->reset(sr);
        Snapshot snap{slot->events.data(), slot->count, slot->endBeat, slot->loop, 1};
        scheduler->adopt(snap);
        std::array<MidiOut, 512> out{};
        double ppq = 0.0;
        std::size_t written = 0;
        for (int i = 0; i < 1000; ++i, ppq += beatsPerBlock) {
            scheduler->process(BlockInfo{ppq, kFrames, sr, bpm, true, true}, out.data(), out.size(), written);
        }
        quietBlocks.reserve(concurrentBlocks.size());
        for (std::size_t i = 0; i < concurrentBlocks.size(); ++i, ppq += beatsPerBlock) {
            const auto t0 = Clock::now();
            scheduler->process(BlockInfo{ppq, kFrames, sr, bpm, true, true}, out.data(), out.size(), written);
            quietBlocks.push_back(usSince(t0));
        }
    }
    // Control 2: the same selections with no audio thread.
    std::vector<double> quietSelections;
    for (int i = 0; i < selections; ++i) {
        quietSelections.push_back(runCommand(shell, selectNotesJson(store, b.trackIds[1], i)).total);
    }
    std::printf("  playback during %d selection changes on (d), %.0f kHz, %.0f bpm, %d-frame blocks (deadline %.0f us), "
                "%d rejected runs\n",
                selections, sr / 1000.0, bpm, kFrames, deadlineUs, attempts);
    std::printf("    %-34s %8s %8s %8s %8s\n", "", "p50", "p95", "max", "mean");
    printPart("steady block, during (us)", concurrentBlocks);
    printPart("steady block, control (us)", quietBlocks);
    printPart("selectNotes total, during (ms)", concurrentSelections);
    printPart("selectNotes total, control (ms)", quietSelections);
    std::printf("    blocks during the selections: %zu\n", concurrentBlocks.size());
}

void variationDocuments(int runs, const char* dumpDir, const char* only = nullptr) {
    std::printf("\n== section variations (D20): ten documents, %d runs each\n", runs);
    std::unique_ptr<Bench> forPlayback;
    const std::vector<VariationDocPlan> plans = variationPlans();
    for (std::size_t d = 0; d < plans.size(); ++d) {
        const VariationDocPlan& plan = plans[d];
        if (only != nullptr && std::string(only).find(static_cast<char>('a' + d)) == std::string::npos) continue;
        auto b = std::make_unique<Bench>(buildVariationDoc(plan));
        DocumentStore& store = *b->store;
        Shell shell(store);
        const int trackId = b->trackIds[0];
        const TrackNote moved = store.doc().tracks[0].notes[500];
        const std::int64_t baseStart = noteStart(store.doc(), moved);
        std::vector<Sample> selection, noteEdit, ripple;
        for (int i = 0; i < runs; ++i) selection.push_back(runCommand(shell, selectNotesJson(store, b->trackIds[1], i)));
        for (int i = 0; i < runs; ++i) {
            const bool away = i % 2 == 0;
            const std::string json = "{\"schema\":1,\"cmd\":\"updateNotes\",\"trackId\":" + std::to_string(trackId) +
                                     ",\"baseRevision\":" + std::to_string(store.revision()) + ",\"notes\":[{\"id\":" +
                                     std::to_string(moved.id) + ",\"pitch\":" +
                                     std::to_string(moved.pitch - (away ? 1 : 0)) + ",\"start\":" +
                                     std::to_string(baseStart + (away ? 240 : 0)) + "}]}";
            noteEdit.push_back(runCommand(shell, json));
        }
        const int firstChord = store.doc().events[0].id;
        for (int i = 0; i < runs; ++i) {
            const std::string json = "{\"schema\":1,\"cmd\":\"setLength\",\"id\":" + std::to_string(firstChord) +
                                     ",\"lengthBeats\":" + (i % 2 == 0 ? "3.5" : "4") + "}";
            ripple.push_back(runCommand(shell, json));
        }
        const SnapshotExtras extras{store.noteSelection(), store.revision()};
        std::size_t bytes = 0;
        const std::vector<double> snapshotAlone = timeRuns(runs, [&](int) {
            bytes = snapshotJson(store.doc(), shell.palette, store.selectedEventId(), store.selectedEventIds(), extras)
                        .size();
        });
        // The snapshot just measured, before (c)'s retakes change ids, selection, notes and revision: the one dumped.
        const std::string measured =
            snapshotJson(store.doc(), shell.palette, store.selectedEventId(), store.selectedEventIds(), extras);
        require(measured.size() == bytes, "the dumped snapshot is not the measured one");
        std::printf("    %-34s %8s %8s %8s %8s\n", "ms", "p50", "p95", "max", "mean");
        totalsRow("selectNotes total", selection);
        totalsRow("updateNotes total", noteEdit);
        totalsRow("setLength chord 0 total", ripple);
        printPart("snapshotJson alone", snapshotAlone);
        if (d == 2) {
            // (c): a retake of the last variation, or, without variations, a blues-12 Replace of that section.
            std::vector<Sample> retake;
            for (int i = 0; i < runs; ++i) {
#if defined(CHORDLAB_HAS_VARIATIONS)
                retake.push_back(runCommand(shell, "{\"schema\":1,\"cmd\":\"retakeVariation\",\"sectionId\":21}"));
#else
                retake.push_back(runCommand(shell, "{\"schema\":1,\"cmd\":\"loadPresetAtSection\",\"id\":\"blues-12\","
                                                   "\"sectionId\":21,\"place\":\"replace\"}"));
#endif
                require(store.doc().events.size() == static_cast<std::size_t>(kChords), "the retake changed the size");
            }
#if defined(CHORDLAB_HAS_VARIATIONS)
            totalsRow("retakeVariation 21 total", retake);
#else
            totalsRow("loadPresetAtSection blues-12 total", retake);
#endif
        }
        std::printf("    snapshot JSON: %zu bytes (%.1f KiB)\n", bytes, static_cast<double>(bytes) / 1024.0);
        if (dumpDir != nullptr) {
            const std::string path = std::string(dumpDir) + "/variations-" + std::string(1, static_cast<char>('a' + d)) +
                                     ".json";
            {
                std::ofstream out(path, std::ios::binary);
                out.write(measured.data(), static_cast<std::streamsize>(measured.size()));
                out.close();
                require(!out.fail(), "writing a variation snapshot dump failed");
            }
            std::ifstream back(path, std::ios::binary | std::ios::ate);
            require(back.good() && static_cast<std::size_t>(back.tellg()) == bytes,
                    "a variation snapshot dump has the wrong size");
            std::printf("    dumped %zu bytes to %s\n", measured.size(), path.c_str());
        }
        if (d == 3) forPlayback = std::make_unique<Bench>(buildVariationDoc(plan));
    }
    if (forPlayback) playbackDuringSelections(*forPlayback, 100);
}

#if defined(CHORDLAB_HAS_PRESET_FOLLOW)
struct FollowSpec {
    const char* label;
    const char* query;
    bool full;
    bool extended;
};

DocumentStore buildFollowDoc(const FollowSpec& spec) {
    DocumentStore store;
    const auto* axis = findPreset("axis");
    require(axis != nullptr, "missing Axis");
    const auto once = resolvePreset(*axis, store.doc().projectKey, store.doc().meter);
    const FollowSteps extended{{{2, &chordType("m11")}, 4}, {{7, &chordType("13")}, 4},
                               {{0, &chordType("maj9")}, 4}, {{9, &chordType("m11")}, 4}};
    const int sections = spec.full ? 33 : 30;
    for (int index = 0; index < sections; ++index) {
        const auto& pattern = spec.extended && index == 15 ? extended : once;
        auto steps = pattern;
        if (!(spec.full && (index == 15 || index == 16))) {
            steps.insert(steps.end(), pattern.begin(), pattern.end());
        }
        require(store.appendProgression(steps, "Section " + std::to_string(index + 1)), "follow section refused");
    }
    const int count = spec.full ? 256 : 240;
    require(static_cast<int>(store.doc().events.size()) == count, "wrong follow chord count");
    require(store.doc().sections[15].id == 16, "wrong follow section id");
    for (int track = 0; track < kMaxTracks; ++track) {
        const int id = store.addTrack(track < 2 ? TrackRole::Bass : TrackRole::Lead);
        require(id != kNoTrackId, "follow track refused");
        std::vector<NoteSpec> notes;
        for (int i = 0; i < count; ++i) {
            notes.push_back({kTrackBase[track], i * 4 * kFeelTicksPerBeat, kFeelTicksPerBeat, 90});
        }
        require(store.insertNotes(id, notes).size() == notes.size(), "follow notes refused");
    }
    return store;
}

void followDocuments(int runs) {
    constexpr const char* after = R"({"schema":1,"request":7,"place":"after","sectionId":16})";
    const FollowSpec cases[] = {
        {"End, 240", R"({"schema":1,"request":7,"place":"end"})", false, false},
        {"After, 240", after, false, false},
        {"Replace, 256", R"({"schema":1,"request":7,"place":"replace","sectionId":16})", true, false},
        {"Extended, 240", after, false, true},
    };
    for (const auto& spec : cases) {
        const auto store = buildFollowDoc(spec);
        std::string error;
        const auto request = parseSuggestionRequest(spec.query, error);
        require(request.has_value(), error.c_str());
        const auto rows = followingPresets(store, request->at);
        require(!rows.empty(), "follow query produced no rows");
        if (spec.full) require(rows.size() == 3, "full Replace must offer three rows");

        const auto samples = timeRuns(runs, [&](int) {
            std::string parseError;
            const auto parsed = parseSuggestionRequest(spec.query, parseError);
            require(parsed.has_value(), parseError.c_str());
            gSink += presetSuggestionsJson(store, *parsed).size();
        });
        const double p95 = stats(samples).p95;
        std::printf("follow %-16s %zu rows, %d runs, p95 %.4f ms\n", spec.label, rows.size(), runs, p95);
        require(p95 < 1.0, "follow p95 must be below 1 ms");
    }
}
#endif

}  // namespace

int main(int argc, char** argv) {
    const int runs = argc > 1 ? std::max(10, std::atoi(argv[1])) : 200;
    const char* dumpPath = argc > 2 && argv[2][0] != '\0' ? argv[2] : nullptr;
    const char* variationDumpDir = argc > 3 && argv[3][0] != '\0' ? argv[3] : nullptr;
    const bool variationsOnly = argc > 4 && std::string(argv[4]) == "variations";
    const char* only = argc > 5 ? argv[5] : nullptr;  // with "variations": the documents to run, as "ag"
#ifndef NDEBUG
    std::printf("latency_bench: WARNING, a Debug build (asserts on); the gate's numbers are Release\n");
#endif
#if defined(CHORDLAB_HAS_PRESET_FOLLOW)
    if (argc > 4 && std::string(argv[4]) == "follow") {
        followDocuments(runs);
        return 0;
    }
#endif
    if (variationsOnly) {
        variationDocuments(runs, variationDumpDir, only);
        return 0;
    }
    commandPaths("worst document, arpeggio (up, subdivision)", Feel{Rhythm::Arpeggio}, runs, dumpPath);
    commandPaths("worst document, block chords", Feel{}, runs, nullptr);

    {
        Bench b = buildWorst(Feel{Rhythm::Arpeggio});
        auto slot = std::make_unique<SnapshotSlot>();
        Publication publication;
        fillSlot(b.store->doc(), *slot, publication);
        audioThread(*slot, "the worst document's slot (arpeggio)");
    }
    {
        auto store = fullSlotDocument();
        auto slot = std::make_unique<SnapshotSlot>();
        Publication publication;
        fillSlot(store->doc(), *slot, publication);
        require(slot->count == kMaxSnapshotEvents, "the full-slot document does not fill the slot");
        audioThread(*slot, "a full slot (test_publication's caps document)");
    }
    variationDocuments(runs, variationDumpDir);
    return 0;
}
