// vst3host: loads a built ChordLab.vst3 into this process, as a VST3 host does, and runs the shell's scenarios
// (per-track instruments plan, M2 Task 8b) against it: life cycle, state, playback of one instance, two instances
// linked through their states alone, a copy, a state load while playing, and previews a leader's editor sends for
// a lane a follower plays, also under reused ids (M5 Task 9b), and the preset suggestions query an editor sends
// (presets that follow, plan Task 7), and the chord alternatives query (try another chord, plan Task 7), and a note of
// a chord moved by the editor, standing and while it plays (move a note, plan Task 4). Every VST3 call is made on this,
// the main, thread, as Live makes them (plan V14), and `process` is called on the same thread between them. No window
// on screen (an editor is opened into a view in no window: editor.h), no audio or MIDI device, nothing written anywhere.
//
// What the plug-in must play is never computed by the code under test: the expected output of every instance is a
// lone engine scheduler playing a document of its own (the leader's document with the followed lane muted, the
// follower's lane alone by solo, or nothing), compiled by the bare `fillSlot` and adopted at the block where the
// instance under test receives that content, then driven with exactly the blocks the plug-in got (the same
// position, tempo, length and transport flag). It is the reference the engine's two-instance simulation
// (engine/tests/test_link_sim.cpp, `reference`) uses, and what `ChordLab::ProcessBlock` did before linking existed.
// The comparison is message for message: status, pitch, velocity and sample offset in its block.
//
// One line per check ("ok"/"FAIL"; steps reached are printed as "--" and not counted); the first failure ends the
// run with status 1, a crash with status 70 and the step it hit.

#include "editor.h"

#include "public.sdk/source/common/memorystream.h"
#include "public.sdk/source/vst/hosting/eventlist.h"
#include "public.sdk/source/vst/hosting/hostclasses.h"
#include "public.sdk/source/vst/hosting/module.h"

#include "pluginterfaces/vst/ivstaudioprocessor.h"
#include "pluginterfaces/gui/iplugview.h"
#include "pluginterfaces/vst/ivstcomponent.h"
#include "pluginterfaces/vst/ivsteditcontroller.h"
#include "pluginterfaces/vst/ivstevents.h"
#include "pluginterfaces/vst/ivstprocesscontext.h"

#include "chordlab/chord.h"
#include "chordlab/document.h"
#include "chordlab/json_api.h"
#include "chordlab/link.h"
#include "chordlab/link_state.h"
#include "chordlab/palette.h"
#include "chordlab/publication.h"
#include "chordlab/scheduler.h"
#include "chordlab/tracks.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <csignal>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <functional>
#include <iterator>
#include <memory>
#include <optional>
#include <sstream>
#include <string>
#include <vector>

#include <unistd.h>

using namespace Steinberg;
using namespace Steinberg::Vst;
// The engine's names, one by one: Steinberg::Vst has a Chord of its own.
using chordlab::BlockInfo;
using chordlab::chordType;
using chordlab::DocumentStore;
using chordlab::fillSlot;
using chordlab::InstanceState;
using chordlab::kDefaultEditorHeight;
using chordlab::kDefaultEditorWidth;
using chordlab::kNoTrackId;
using chordlab::LinkFollow;
using chordlab::loadStateJson;
using chordlab::MidiOut;
using chordlab::NoteSpec;
using chordlab::PitchClass;
using chordlab::PreviewCmd;
using chordlab::Publication;
using chordlab::Scheduler;
using chordlab::Snapshot;
using chordlab::SnapshotSlot;
using chordlab::stateJson;
using chordlab::TrackRole;

namespace {

// --- reporting ----------------------------------------------------------------------------------------------------

char gStep[512] = "start";   // what the host is doing now, for the crash report

void setStep(const std::string& what) {
    std::snprintf(gStep, sizeof gStep, "%s", what.c_str());
}

void onCrash(int sig) {
    char line[700];
    const int n = std::snprintf(line, sizeof line, "CRASH (signal %d) during: %s\n", sig, gStep);
    if (n > 0) (void) !write(STDOUT_FILENO, line, static_cast<size_t>(std::min(n, static_cast<int>(sizeof line) - 1)));
    _exit(70);
}

void installCrashHandlers() {
    for (const int sig : {SIGSEGV, SIGBUS, SIGILL, SIGFPE, SIGABRT, SIGTRAP}) std::signal(sig, onCrash);
}

int gChecks = 0;

void check(bool ok, const std::string& what) {
    ++gChecks;
    std::printf("%s %s\n", ok ? "ok  " : "FAIL", what.c_str());
    std::fflush(stdout);
    if (!ok) std::exit(1);
}

/// A step reached, not a comparison: printed, not counted (a crash on the way is reported by the signal handler).
void progress(const std::string& what) {
    std::printf("--   %s\n", what.c_str());
    std::fflush(stdout);
}

[[noreturn]] void fail(const std::string& what) {
    check(false, what);
    std::exit(1);
}

// --- the transport ----------------------------------------------------------------------------------------------

constexpr double kSampleRate = 48000.0;
constexpr int kBlock = 256;
constexpr double kTempo = 120.0;
constexpr double kSamplesPerBeat = kSampleRate * 60.0 / kTempo;   // 24000
constexpr int kLoopBlocks = static_cast<int>(8 * kSamplesPerBeat / kBlock) + 1;   // a little more than 8 beats

/// One process call as the host describes it.
struct Span {
    long start;     // its first sample on the host's timeline
    int frames;
    double ppq;     // the host's position at that sample
    bool playing;
};

/// `playing` blocks of kBlock from sample 0 with the transport running, then `stopped` blocks with it stopped where it
/// stopped (as a host does on stop: the position stands).
std::vector<Span> transport(int playing, int stopped) {
    std::vector<Span> spans;
    long position = 0;
    for (int i = 0; i < playing; ++i, position += kBlock)
        spans.push_back(Span{position, kBlock, static_cast<double>(position) / kSamplesPerBeat, true});
    for (int i = 0; i < stopped; ++i)
        spans.push_back(Span{position, kBlock, static_cast<double>(position) / kSamplesPerBeat, false});
    return spans;
}

/// The block that contains beat `beat`.
std::size_t blockAtBeat(double beat) {
    return static_cast<std::size_t>(beat * kSamplesPerBeat / kBlock);
}

// --- MIDI as the plug-in sends it ---------------------------------------------------------------------------------

struct Msg {
    int offset;
    int status;   // 0x90 or 0x80
    int pitch;
    int velocity;
    bool operator==(const Msg& o) const {
        return offset == o.offset && status == o.status && pitch == o.pitch && velocity == o.velocity;
    }
};
using Midi = std::vector<Msg>;
using Run = std::vector<Midi>;   // one Midi per span, by span index

std::string describe(const Midi& midi) {
    std::ostringstream os;
    os << "[";
    for (std::size_t i = 0; i < midi.size(); ++i)
        os << (i ? " " : "") << (midi[i].status == 0x90 ? "on" : "off") << midi[i].pitch << "v" << midi[i].velocity
           << "@" << midi[i].offset;
    os << "]";
    return os.str();
}

/// Spans [from, to) of `got` equal `want`, message for message.
void expectRun(const Run& got, const Run& want, std::size_t from, std::size_t to, const std::string& what) {
    std::size_t messages = 0;
    for (std::size_t i = from; i < to; ++i) {
        if (!(got[i] == want[i]))
            fail(what + ": block " + std::to_string(i) + " sent " + describe(got[i]) + ", expected " +
                 describe(want[i]));
        messages += got[i].size();
    }
    check(true, what + " (blocks " + std::to_string(from) + ".." + std::to_string(to - 1) + ", " +
                    std::to_string(messages) + " messages, exact)");
}

/// Every note-on of a silent pitch, every note-off of a sounding one, and nothing sounding after the last span.
void expectClean(const Run& run, std::size_t from, std::size_t to, const std::string& what) {
    std::array<bool, 128> on{};
    for (std::size_t i = from; i < to; ++i) {
        for (const Msg& m : run[i]) {
            const bool noteOn = m.status == 0x90;
            if (noteOn == on[static_cast<std::size_t>(m.pitch)])
                fail(what + ": block " + std::to_string(i) + ": " + (noteOn ? "a note-on of a sounding" : "a note-off of a silent") +
                     " pitch " + std::to_string(m.pitch));
            on[static_cast<std::size_t>(m.pitch)] = noteOn;
        }
    }
    const bool none = std::none_of(on.begin(), on.end(), [](bool b) { return b; });
    check(none, what + ": every note-on has its note-off, nothing left sounding");
}

std::array<bool, 128> pitchesIn(const Run& run, std::size_t from, std::size_t to) {
    std::array<bool, 128> seen{};
    for (std::size_t i = from; i < to; ++i)
        for (const Msg& m : run[i])
            if (m.status == 0x90) seen[static_cast<std::size_t>(m.pitch)] = true;
    return seen;
}

bool silentBetween(const Run& run, std::size_t from, std::size_t to) {
    for (std::size_t i = from; i < to; ++i)
        if (!run[i].empty()) return false;
    return true;
}

// --- documents, states and the expected output ---------------------------------------------------------------------

chordlab::Chord chordOf(PitchClass root, const char* type) {
    return chordlab::Chord{root, &chordType(type)};
}

constexpr int kBass1 = 36;   // the song's bass pitches; no chord of the song contains them
constexpr int kBass2 = 41;

/// A document and the number of its bass track.
struct Song {
    std::string json;   // its state, without an instance block
    int bass = 0;
};

int addTrack(DocumentStore& store, TrackRole role, const char* name, const std::vector<NoteSpec>& notes) {
    const int id = store.addTrack(role, name);
    std::string why;
    if (id == kNoTrackId || store.insertNotes(id, notes, &why).size() != notes.size())
        fail(std::string("building a document: ") + why);
    return id;
}

/// C then Am, four beats each (looped over 8 beats), and a bass track: 36 on beat 0 for one beat, 41 from beat 5
/// for two beats (960 ticks a beat).
Song song() {
    DocumentStore s;
    s.appendChord(chordOf(0, "maj"), 4.0, 100);
    s.appendChord(chordOf(9, "min"), 4.0, 100);
    Song out;
    out.bass = addTrack(s, TrackRole::Bass, "Bass", {NoteSpec{kBass1, 0, 960, 100}, NoteSpec{kBass2, 4800, 1920, 100}});
    out.json = stateJson(s);
    return out;
}

/// Another project: E minor then G, three beats each, and its own bass track (48 on beat 1). Same track number.
Song otherSong() {
    DocumentStore s;
    s.appendChord(chordOf(4, "min"), 3.0, 100);
    s.appendChord(chordOf(7, "maj"), 3.0, 100);
    Song out;
    out.bass = addTrack(s, TrackRole::Bass, "Bass", {NoteSpec{48, 960, 960, 100}});
    out.json = stateJson(s);
    return out;
}

/// A follower's state: its own document (one D major chord, never played while it follows) and an instance block
/// that follows `lane` of `leaderId`'s document `leaderDoc`.
std::string followerState(const std::string& id, const std::string& leaderId, const std::string& leaderDoc,
                          const std::string& lane) {
    DocumentStore s;
    s.appendChord(chordOf(2, "maj"), 4.0, 100);
    InstanceState instance;
    instance.id = id;
    instance.documentId = id + "-doc";
    instance.follow = LinkFollow{leaderId, leaderDoc, lane, "Bass", "bass", "ChordLab A"};
    return stateJson(s, kDefaultEditorWidth, kDefaultEditorHeight, &instance);
}

/// What one instance is given to play from a block on: `json`'s document (empty: nothing) after `tweak`.
struct Content {
    std::size_t span;
    std::string json;
    std::function<void(DocumentStore&)> tweak;
};

/// A preview command one instance is given before it processes `span`.
struct GivenPreview {
    std::size_t span;
    PreviewCmd cmd;
};

/// The expected output of an instance that starts processing at span `from` and receives each content and each preview
/// at its span: a lone scheduler, reset as the plug-in's is at setupProcessing, adopting the bare `fillSlot` of each
/// content (a new generation each time) and processed with the plug-in's flags (playing = the transport's AND the
/// content's followHost; thru from the content).
Run reference(const std::vector<Span>& spans, std::size_t from, const std::vector<Content>& contents,
              const std::vector<GivenPreview>& previews = {}) {
    std::vector<std::unique_ptr<SnapshotSlot>> slots;
    for (const Content& c : contents) {
        DocumentStore store;
        if (!c.json.empty()) {
            std::string error;
            if (!loadStateJson(store, c.json, error)) fail("reference: " + error);
        }
        if (c.tweak) c.tweak(store);
        auto slot = std::make_unique<SnapshotSlot>();
        Publication publication;
        fillSlot(store.doc(), *slot, publication);
        slots.push_back(std::move(slot));
    }
    auto scheduler = std::make_unique<Scheduler>();
    scheduler->reset(kSampleRate);
    std::array<MidiOut, 512> out{};
    Run run(spans.size());
    const SnapshotSlot* front = nullptr;
    std::uint32_t generation = 0;
    for (std::size_t i = from; i < spans.size(); ++i) {
        for (std::size_t c = 0; c < contents.size(); ++c) {
            if (contents[c].span == i) {
                front = slots[c].get();
                scheduler->adopt(Snapshot{front->events.data(), front->count, front->endBeat, front->loop, ++generation});
            }
        }
        for (const GivenPreview& p : previews)
            if (p.span == i && !scheduler->pushPreview(p.cmd)) fail("reference: the preview queue is full");
        const bool followHost = front ? front->followHost : true;
        const bool thru = front ? front->midiThru : true;
        std::size_t written = 0;
        const BlockInfo info{spans[i].ppq, spans[i].frames, kSampleRate, kTempo, spans[i].playing && followHost, thru};
        if (!scheduler->process(info, out.data(), out.size(), written)) fail("reference: an incomplete block");
        for (std::size_t k = 0; k < written; ++k)
            run[i].push_back(Msg{out[k].sampleOffset, out[k].status, out[k].data1, out[k].data2});
    }
    return run;
}

std::function<void(DocumentStore&)> soloTrack(int id) {
    return [id](DocumentStore& d) { d.setTrackSolo(id, true); };
}
std::function<void(DocumentStore&)> muteTrack(int id) {
    return [id](DocumentStore& d) { d.setTrackMute(id, true); };
}

// --- the state envelope --------------------------------------------------------------------------------------------

using Bytes = std::vector<std::uint8_t>;

/// ChordLab's state as iPlug2's VST3 getState writes it: u8 version, i32 length, the state JSON, then iPlug2's
/// parameters (one double per parameter: ChordLab has one) and the bypass flag (i32).
struct Envelope {
    std::uint8_t version = 0;
    std::string json;
    Bytes trailer;
    std::optional<InstanceState> instance;   // the JSON's instance block, as the engine reads it
};

constexpr std::size_t kTrailerBytes = 1 * sizeof(double) + sizeof(std::int32_t);

Envelope parse(const Bytes& bytes, const std::string& what) {
    Envelope e;
    if (bytes.size() < 5) fail(what + ": a state of " + std::to_string(bytes.size()) + " bytes");
    e.version = bytes[0];
    std::int32_t length = 0;
    std::memcpy(&length, bytes.data() + 1, sizeof length);
    if (length < 0 || static_cast<std::size_t>(length) > bytes.size() - 5) fail(what + ": a bad payload length");
    e.json.assign(reinterpret_cast<const char*>(bytes.data() + 5), static_cast<std::size_t>(length));
    e.trailer.assign(bytes.begin() + 5 + length, bytes.end());
    DocumentStore store;
    std::string error;
    if (!loadStateJson(store, e.json, error, nullptr, nullptr, &e.instance)) fail(what + ": the engine refuses the JSON: " + error);
    return e;
}

Bytes wrap(const std::string& json, const Bytes& trailer) {
    Bytes bytes;
    bytes.push_back(2);
    const std::int32_t length = static_cast<std::int32_t>(json.size());
    const auto* l = reinterpret_cast<const std::uint8_t*>(&length);
    bytes.insert(bytes.end(), l, l + sizeof length);
    bytes.insert(bytes.end(), json.begin(), json.end());
    bytes.insert(bytes.end(), trailer.begin(), trailer.end());
    return bytes;
}

/// The JSON without the instance block and the editor size: what the document part of two states shares.
nlohmann::json documentPart(const std::string& json) {
    nlohmann::json j = nlohmann::json::parse(json);
    j.erase("instance");
    j.erase("editor");
    return j;
}

// --- one plug-in instance -------------------------------------------------------------------------------------------

struct Plug {
    const VST3::Hosting::PluginFactory* factory = nullptr;
    VST3::UID classId;
    FUnknown* host = nullptr;
};

class Instance {
public:
    Instance(const Plug& plug, std::string name) : name_(std::move(name)), events_(4096) {
        setStep(name_ + ": construct (factory createInstance)");
        component_ = plug.factory->createInstance<IComponent>(plug.classId);
        if (!component_) fail(name_ + ": the factory made no IComponent");
        setStep(name_ + ": initialize");
        expectOk(component_->initialize(plug.host), "initialize");
        processor_ = FUnknownPtr<IAudioProcessor>(component_);
        if (!processor_) fail(name_ + ": no IAudioProcessor");
        setStep(name_ + ": alive");
    }

    ~Instance() {
        if (view_) closeEditor();
        setStep(name_ + ": destroy");
        if (processing_) {
            processor_->setProcessing(false);
            component_->setActive(false);
        }
        component_->terminate();
        processor_ = nullptr;
        component_ = nullptr;   // the last reference: the plug-in is deleted here
        setStep(name_ + ": destroyed");
    }

    Instance(const Instance&) = delete;
    Instance& operator=(const Instance&) = delete;

    Bytes getState() {
        setStep(name_ + ": getState");
        IPtr<MemoryStream> stream = owned(new MemoryStream());
        expectOk(component_->getState(stream), "getState");
        const char* data = stream->getData();
        return Bytes(data, data + stream->getSize());
    }

    void setState(Bytes bytes) {
        setStep(name_ + ": setState");
        IPtr<MemoryStream> stream = owned(new MemoryStream(bytes.data(), static_cast<TSize>(bytes.size())));
        expectOk(component_->setState(stream), "setState");
    }

    /// setupProcessing (48 kHz, kBlock frames, 32-bit, real time), the main buses on, setActive, setProcessing.
    void start() {
        setStep(name_ + ": start processing");
        ProcessSetup setup{kRealtime, kSample32, kBlock, kSampleRate};
        expectOk(processor_->setupProcessing(setup), "setupProcessing");
        component_->activateBus(kAudio, kOutput, 0, true);
        component_->activateBus(kEvent, kOutput, 0, true);
        expectOk(component_->setActive(true), "setActive(true)");
        expectOk(processor_->setProcessing(true), "setProcessing(true)");
        processing_ = true;
    }

    /// One process call for `span`; returns the note events the plug-in sent.
    Midi process(const Span& span, std::size_t index) {
        setStep(name_ + ": process block " + std::to_string(index));
        ProcessContext context{};
        context.state = ProcessContext::kTempoValid | ProcessContext::kProjectTimeMusicValid |
                        ProcessContext::kTimeSigValid | (span.playing ? ProcessContext::kPlaying : 0);
        context.sampleRate = kSampleRate;
        context.projectTimeSamples = span.start;
        context.projectTimeMusic = span.ppq;
        context.tempo = kTempo;
        context.timeSigNumerator = 4;
        context.timeSigDenominator = 4;
        float* channels[2] = {left_.data(), right_.data()};
        AudioBusBuffers out{};
        out.numChannels = 2;
        out.channelBuffers32 = channels;
        ProcessData data{};
        data.processMode = kRealtime;
        data.symbolicSampleSize = kSample32;
        data.numSamples = span.frames;
        data.numInputs = 0;
        data.numOutputs = 1;
        data.outputs = &out;
        data.outputEvents = &events_;
        data.processContext = &context;
        events_.clear();
        expectOk(processor_->process(data), "process");
        Midi midi;
        for (int32 i = 0; i < events_.getEventCount(); ++i) {
            Event e{};
            events_.getEvent(i, e);
            if (e.type == Event::kNoteOnEvent)
                midi.push_back(Msg{e.sampleOffset, 0x90, e.noteOn.pitch, static_cast<int>(std::lround(e.noteOn.velocity * 127.f))});
            else if (e.type == Event::kNoteOffEvent)
                midi.push_back(Msg{e.sampleOffset, 0x80, e.noteOff.pitch, static_cast<int>(std::lround(e.noteOff.velocity * 127.f))});
            else
                fail(name_ + ": block " + std::to_string(index) + ": an event of type " + std::to_string(e.type));
        }
        if (static_cast<int>(midi.size()) >= 4096) fail(name_ + ": the output event list overflowed");
        return midi;
    }

    /// Opens the editor into `parent` (editor::makeParent) as a host does: createView("editor"), then attached,
    /// which runs ChordLab::OpenWindow.
    void openEditor(void* parent) {
        setStep(name_ + ": open the editor");
        FUnknownPtr<IEditController> controller(component_);
        if (!controller) fail(name_ + ": no IEditController");
        editor::withPool([&] {
            view_ = owned(controller->createView(ViewType::kEditor));
            if (!view_) fail(name_ + ": createView made no editor");
            if (view_->isPlatformTypeSupported(kPlatformTypeNSView) != kResultTrue) fail(name_ + ": the editor takes no NSView");
            expectOk(view_->attached(parent, kPlatformTypeNSView), "attached");
        });
    }

    /// Closes it as a host does: removed (ChordLab::CloseWindow), then the view's release.
    void closeEditor() {
        setStep(name_ + ": close the editor");
        editor::withPool([&] {
            expectOk(view_->removed(), "removed");
            view_ = nullptr;
        });
    }

    /// Installs `handler` as the edit controller's component handler, as a host does (setComponentHandler).
    void setComponentHandler(IComponentHandler* handler) {
        setStep(name_ + ": setComponentHandler");
        FUnknownPtr<IEditController> controller(component_);
        if (!controller) fail(name_ + ": no IEditController");
        expectOk(controller->setComponentHandler(handler), "setComponentHandler");
    }

    const std::string& name() const { return name_; }

private:
    void expectOk(tresult r, const char* call) {
        if (r != kResultOk) fail(name_ + ": " + call + " returned " + std::to_string(r));
    }

    std::string name_;
    IPtr<IComponent> component_;
    IPtr<IAudioProcessor> processor_;
    IPtr<IPlugView> view_;
    EventList events_;
    std::array<float, kBlock> left_{};
    std::array<float, kBlock> right_{};
    bool processing_ = false;
};

/// Runs `instances` over `spans` [from, to), each span in the given order (one thread, as a host's single audio
/// thread would for one track after another), appending to `runs` (one Run per instance, sized to spans).
/// `between(i, k)` is called after instance k processed span i.
void play(const std::vector<Instance*>& instances, std::vector<Run*> runs, const std::vector<Span>& spans,
          std::size_t from, std::size_t to, const std::function<void(std::size_t, std::size_t)>& between = nullptr) {
    for (std::size_t i = from; i < to; ++i) {
        for (std::size_t k = 0; k < instances.size(); ++k) {
            if (instances[k]) (*runs[k])[i] = instances[k]->process(spans[i], i);
            if (between) between(i, k);
        }
    }
}

// --- the scenarios --------------------------------------------------------------------------------------------------

Bytes gTrailer;   // the parameter and bypass trailer of a fresh instance's state (scenario 2), for states built here

/// 1. Construction and destruction: twice in a row, then two alive at once destroyed in both orders.
void lifeCycle(const Plug& plug) {
    std::puts("== 1 life cycle");
    for (int n = 1; n <= 2; ++n) {
        { Instance a(plug, "instance " + std::to_string(n)); }
        progress("create, initialize, terminate, release, run " + std::to_string(n));
    }
    {
        auto a = std::make_unique<Instance>(plug, "A");
        auto b = std::make_unique<Instance>(plug, "B");
        a.reset();
        b.reset();
        progress("two alive at once, destroyed first-made first");
    }
    {
        auto a = std::make_unique<Instance>(plug, "A");
        auto b = std::make_unique<Instance>(plug, "B");
        b.reset();
        a.reset();
        progress("two alive at once, destroyed last-made first");
    }
}

/// 2. getState and setState: the envelope, the instance block, a state without a block.
void state(const Plug& plug) {
    std::puts("== 2 state");
    Instance a(plug, "A");
    const Envelope fresh = parse(a.getState(), "fresh getState");
    check(fresh.version == 2, "fresh getState: version byte 2");
    check(fresh.trailer.size() == kTrailerBytes,
          "fresh getState: JSON then the parameters and bypass trailer (" + std::to_string(fresh.trailer.size()) + " bytes)");
    gTrailer = fresh.trailer;
    check(fresh.instance.has_value(), "fresh getState: the JSON loads with the engine and carries an instance block");
    check(!fresh.instance->id.empty() && !fresh.instance->documentId.empty() && fresh.instance->id != fresh.instance->documentId,
          "fresh getState: an instance id (" + fresh.instance->id + ") and a document id (" + fresh.instance->documentId + ")");
    check(!fresh.instance->follow.has_value(), "fresh getState: no follow");

    a.setState(wrap(fresh.json, fresh.trailer));
    const Envelope again = parse(a.getState(), "getState after setState of its own state");
    check(documentPart(again.json) == documentPart(fresh.json), "setState of its own state: the document part is unchanged");
    check(again.instance && again.instance->id == fresh.instance->id && again.instance->documentId == fresh.instance->documentId,
          "setState of its own state: the instance block keeps its id and document id");

    std::ifstream file(CHORDLAB_ENGINE_FIXTURE_DIR "/state-legacy-feel.json", std::ios::binary);
    const std::string legacy((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
    if (legacy.empty()) fail("could not read the fixture state-legacy-feel.json");
    check(nlohmann::json::parse(legacy).count("instance") == 0, "fixture state-legacy-feel.json has no instance block");
    a.setState(wrap(legacy, fresh.trailer));
    const Envelope loaded = parse(a.getState(), "getState after a state without a block");
    DocumentStore expected;
    std::string error;
    if (!loadStateJson(expected, legacy, error)) fail("the engine refuses the fixture: " + error);
    check(documentPart(loaded.json) == documentPart(stateJson(expected)),
          "a state without a block: the plug-in holds the fixture's document (as the engine round-trips it)");
    check(loaded.instance.has_value(), "a state without a block: the next getState has a block");
    check(loaded.instance->id == fresh.instance->id, "a state without a block: the instance keeps its id");
    check(!loaded.instance->documentId.empty() && loaded.instance->documentId != fresh.instance->documentId,
          "a state without a block: a new document id (" + loaded.instance->documentId + ")");
    check(!loaded.instance->follow.has_value(), "a state without a block: no follow");
}

/// 3. One instance plays the song: exactly what a lone scheduler plays from the same document and blocks.
void playback(const Plug& plug) {
    std::puts("== 3 playback of one instance");
    const Song s = song();
    const std::vector<Span> spans = transport(2 * kLoopBlocks, 8);
    Instance a(plug, "A");
    a.setState(wrap(s.json, gTrailer));
    a.start();
    Run got(spans.size());
    play({&a}, {&got}, spans, 0, spans.size());
    const Run want = reference(spans, 0, {Content{0, s.json, nullptr}});
    expectRun(got, want, 0, spans.size(), "A plays the song (two loops, then the transport stops)");
    const auto seen = pitchesIn(got, 0, spans.size());
    check(seen[kBass1] && seen[kBass2] && seen[60], "A's output holds the bass (36, 41) and the chords");
    expectClean(got, 0, spans.size(), "A");
}

/// What a leader's saved state tells a follower: its id, its document id and the bass lane's uid.
struct Leader {
    Bytes saved;
    std::string id;
    std::string doc;
    std::string bassUid;
};

Leader leaderOf(Instance& a, const Song& s) {
    Leader l;
    l.saved = a.getState();
    const Envelope e = parse(l.saved, a.name() + "'s getState");
    if (!e.instance) fail(a.name() + "'s state has no instance block");
    l.id = e.instance->id;
    l.doc = e.instance->documentId;
    const auto it = e.instance->lanes.find(s.bass);
    if (it == e.instance->lanes.end()) fail(a.name() + "'s state has no lane uid for the bass track");
    l.bassUid = it->second;
    return l;
}

/// 4. Two instances linked by their states alone.
void linked(const Plug& plug) {
    std::puts("== 4 two linked instances, through state alone");
    const Song s = song();
    const std::vector<Span> spans = transport(3 * kLoopBlocks, 8);
    const std::size_t end = spans.size();
    const std::string bId = "vst3host-follower-b";

    // A leads, B follows A's bass; both loaded before the transport starts.
    auto a = std::make_unique<Instance>(plug, "A");
    a->setState(wrap(s.json, gTrailer));
    const Leader leader = leaderOf(*a, s);
    progress("A: id " + leader.id + ", document " + leader.doc + ", bass lane " + leader.bassUid);
    auto b = std::make_unique<Instance>(plug, "B");
    b->setState(wrap(followerState(bId, leader.id, leader.doc, leader.bassUid), gTrailer));
    a->start();
    b->start();

    // A is destroyed at beat 5.5 (B's 41 sounds), A2 takes A's saved state about 300 blocks later (beat 0.7 of the
    // second loop, where B's 36 sounds again): B must stop, wait, and play again with nothing done to it.
    const std::size_t gone = blockAtBeat(5.5);
    const std::size_t back = gone + 300;
    Run ra(end), rb(end), ra2(end);
    play({a.get(), b.get()}, {&ra, &rb}, spans, 0, gone);
    expectRun(ra, reference(spans, 0, {Content{0, s.json, muteTrack(s.bass)}}), 0, gone, "A plays everything but the bass");
    expectRun(rb, reference(spans, 0, {Content{0, s.json, soloTrack(s.bass)}}), 0, gone, "B plays exactly the bass lane");
    const auto aSeen = pitchesIn(ra, 0, gone), bSeen = pitchesIn(rb, 0, gone);
    check(!aSeen[kBass1] && !aSeen[kBass2], "no pitch of the bass on A");
    check(bSeen[kBass1] && bSeen[kBass2] && std::count(bSeen.begin(), bSeen.end(), true) == 2, "nothing but the bass on B");

    a.reset();
    progress("A destroyed while B lives");
    play({b.get()}, {&rb}, spans, gone, back);
    bool releasedFirst = !rb[gone].empty() && std::all_of(rb[gone].begin(), rb[gone].end(), [](const Msg& m) { return m.status == 0x80; });
    check(releasedFirst && std::any_of(rb[gone].begin(), rb[gone].end(), [](const Msg& m) { return m.pitch == kBass2; }),
          "B's next block releases what sounds (" + describe(rb[gone]) + ")");
    check(silentBetween(rb, gone + 1, back), "then B stays silent");
    const Envelope waiting = parse(b->getState(), "B's getState while A is gone");
    check(waiting.instance && waiting.instance->follow && waiting.instance->follow->leaderId == leader.id &&
              waiting.instance->follow->laneUid == leader.bassUid && waiting.instance->follow->documentId == leader.doc,
          "B's getState still carries the follow (it waits for " + leader.id + ")");

    auto a2 = std::make_unique<Instance>(plug, "A2");
    a2->setState(leader.saved);
    a2->start();
    const Envelope a2State = parse(a2->getState(), "A2's getState");
    check(a2State.instance && a2State.instance->id == leader.id, "A2 took A's id from A's saved state");
    play({a2.get(), b.get()}, {&ra2, &rb}, spans, back, end);
    expectRun(rb,
              reference(spans, 0, {Content{0, s.json, soloTrack(s.bass)}, Content{gone, "", nullptr},
                                   Content{back, s.json, soloTrack(s.bass)}}),
              0, end, "B over the whole run: the bass, released and silent while A is gone, the bass again with A2");
    expectRun(ra2, reference(spans, back, {Content{back, s.json, muteTrack(s.bass)}}), back, end,
              "A2 plays everything but the bass from its first block");
    expectClean(rb, 0, end, "B");
    expectClean(ra2, back, end, "A2");
    a2.reset();
    b.reset();

    // The same pair loaded follower first, then the leader with its saved state.
    {
        auto b1 = std::make_unique<Instance>(plug, "B (loaded first)");
        b1->setState(wrap(followerState(bId, leader.id, leader.doc, leader.bassUid), gTrailer));
        auto a1 = std::make_unique<Instance>(plug, "A (loaded second)");
        a1->setState(leader.saved);
        a1->start();
        b1->start();
        Run r1(end), r2(end);
        play({a1.get(), b1.get()}, {&r1, &r2}, spans, 0, end);
        expectRun(r1, reference(spans, 0, {Content{0, s.json, muteTrack(s.bass)}}), 0, end,
                  "follower loaded first: A plays everything but the bass");
        expectRun(r2, reference(spans, 0, {Content{0, s.json, soloTrack(s.bass)}}), 0, end,
                  "follower loaded first: B plays exactly the bass lane");
        expectClean(r1, 0, end, "A (loaded second)");
        expectClean(r2, 0, end, "B (loaded first)");
    }

    // A follow of a lane uid the leader does not have.
    {
        auto a1 = std::make_unique<Instance>(plug, "A");
        a1->setState(leader.saved);
        auto b1 = std::make_unique<Instance>(plug, "B (missing lane)");
        b1->setState(wrap(followerState(bId, leader.id, leader.doc, "vst3host-no-such-lane"), gTrailer));
        a1->start();
        b1->start();
        Run r1(end), r2(end);
        play({a1.get(), b1.get()}, {&r1, &r2}, spans, 0, end);
        expectRun(r1, reference(spans, 0, {Content{0, s.json, nullptr}}), 0, end, "a missing lane: A plays everything");
        check(silentBetween(r2, 0, end), "a missing lane: B is silent");
    }
}

/// 5. A copy: a third instance given A's exact state while A lives (Live's duplicate).
void copy(const Plug& plug) {
    std::puts("== 5 a copy");
    const Song s = song();
    const std::vector<Span> spans = transport(2 * kLoopBlocks, 8);
    const std::size_t end = spans.size();
    Instance a(plug, "A");
    a.setState(wrap(s.json, gTrailer));
    const Leader leader = leaderOf(a, s);
    Instance b(plug, "B");
    b.setState(wrap(followerState("vst3host-follower-b", leader.id, leader.doc, leader.bassUid), gTrailer));
    Instance c(plug, "C (copy of A)");
    c.setState(leader.saved);
    const Envelope cs = parse(c.getState(), "C's getState");
    check(cs.instance && cs.instance->id != leader.id && !cs.instance->id.empty(),
          "the copy's getState shows a different instance id (" + (cs.instance ? cs.instance->id : std::string("none")) + ")");
    const Envelope bs = parse(b.getState(), "B's getState");
    check(bs.instance && bs.instance->follow && bs.instance->follow->leaderId == leader.id, "B still follows A");
    a.start();
    b.start();
    c.start();
    Run ra(end), rb(end), rc(end);
    play({&a, &b, &c}, {&ra, &rb, &rc}, spans, 0, end);
    expectRun(ra, reference(spans, 0, {Content{0, s.json, muteTrack(s.bass)}}), 0, end, "A keeps its follower: everything but the bass");
    expectRun(rb, reference(spans, 0, {Content{0, s.json, soloTrack(s.bass)}}), 0, end, "B plays the bass");
    expectRun(rc, reference(spans, 0, {Content{0, s.json, nullptr}}), 0, end, "the copy plays every lane itself");
}

/// 6. A state load on the leader between its process call and its follower's.
void loadWhilePlaying(const Plug& plug) {
    std::puts("== 6 state load while playing");
    const Song s = song();
    const Song other = otherSong();
    const std::vector<Span> spans = transport(2 * kLoopBlocks, 8);
    const std::size_t end = spans.size();
    Instance a(plug, "A");
    a.setState(wrap(s.json, gTrailer));
    const Leader leader = leaderOf(a, s);
    Instance b(plug, "B");
    b.setState(wrap(followerState("vst3host-follower-b", leader.id, leader.doc, leader.bassUid), gTrailer));
    a.start();
    b.start();
    const std::size_t at = blockAtBeat(5.5);   // B's 41 sounds
    Run ra(end), rb(end);
    play({&a, &b}, {&ra, &rb}, spans, 0, end, [&](std::size_t i, std::size_t k) {
        if (i == at && k == 0) a.setState(wrap(other.json, gTrailer));   // after A's block, before B's
    });
    expectRun(ra,
              reference(spans, 0, {Content{0, s.json, muteTrack(s.bass)}, Content{at + 1, other.json, nullptr}}), 0, end,
              "A plays everything but the bass, then the new document whole from its next block");
    expectRun(rb, reference(spans, 0, {Content{0, s.json, soloTrack(s.bass)}, Content{at, "", nullptr}}), 0, end,
              "B plays the bass, then releases it in the block after the load and stays silent");
    check(silentBetween(rb, at + 1, end), "B is silent after the load");
    expectClean(ra, 0, end, "A");
    expectClean(rb, 0, end, "B");
}

/// A block's notes in order, offsets and note-off velocities left out: "on50v90 off50".
std::string notes(const Midi& midi) {
    std::string out;
    for (const Msg& m : midi)
        out += (out.empty() ? "" : " ") + (m.status == 0x90 ? "on" + std::to_string(m.pitch) + "v" + std::to_string(m.velocity)
                                                            : "off" + std::to_string(m.pitch));
    return out;
}

/// A preview message as the editor writes it (ChordLab/UI/Core/PreviewBook.swift): a Start with its lane's track
/// when it comes from a track's roll, a Stop, an Extend.
std::string previewStart(int id, int pitch, int velocity, std::optional<int> track) {
    nlohmann::json j = {{"schema", 1}, {"id", id}, {"on", true}, {"velocity", velocity}, {"pitches", {pitch}}};
    if (track) j["track"] = *track;
    return j.dump();
}
std::string previewStop(int id) {
    return nlohmann::json{{"schema", 1}, {"id", id}, {"on", false}}.dump();
}
std::string previewExtend(int id) {
    return nlohmann::json{{"schema", 1}, {"id", id}, {"extend", true}}.dump();
}

/// 7. Previews: B follows A's bass; A's editor sends previews as the editor does. A Start of the bass track's roll
/// sounds on B alone, its Extends keep it there past the watchdog, A's Panic and A's editor closing end it there; a
/// Start of the chords lane, or of a track nobody follows, sounds on A alone; an id of the registry's own range is
/// refused. The transport stands, so nothing but previews sounds.
void previews(const Plug& plug) {
    std::puts("== 7 previews of a followed lane");
    const Song s = song();
    const std::vector<Span> spans = transport(0, 1100);
    Instance a(plug, "A");
    a.setState(wrap(s.json, gTrailer));
    const Leader leader = leaderOf(a, s);
    Instance b(plug, "B");
    b.setState(wrap(followerState("vst3host-follower-b", leader.id, leader.doc, leader.bassUid), gTrailer));
    a.start();
    b.start();
    void* parent = editor::makeParent(kDefaultEditorWidth, kDefaultEditorHeight);
    a.openEditor(parent);
    check(editor::hasController(parent), "A's editor is open, and its view controller takes the editor's messages");
    editor::takeErrors();

    Run ra(spans.size()), rb(spans.size());
    std::size_t next = 0;
    // `blocks` spans for both, A first; returns the index of the first.
    const auto run = [&](std::size_t blocks) {
        const std::size_t first = next;
        play({&a, &b}, {&ra, &rb}, spans, first, first + blocks);
        next += blocks;
        return first;
    };
    const auto send = [&](int tag, const std::string& json, const std::string& what) {
        setStep("A's editor sends " + what);
        if (!editor::send(parent, tag, json)) fail("A's editor is gone before it sends " + what);
    };
    const auto noErrors = [&](const std::string& what) {
        const std::vector<std::string> errors = editor::takeErrors();
        check(errors.empty(), what + ": no error reaches the editor" + (errors.empty() ? "" : " (" + errors.front() + ")"));
    };
    // The block after a message: exactly `wantA` on A and `wantB` on B.
    const auto expectNext = [&](const std::string& wantA, const std::string& wantB, const std::string& what) {
        const std::size_t i = run(1);
        check(notes(ra[i]) == wantA && notes(rb[i]) == wantB,
              what + ": A [" + notes(ra[i]) + "], B [" + notes(rb[i]) + "] in block " + std::to_string(i));
    };
    const auto expectSilent = [&](std::size_t blocks, const std::string& what) {
        const std::size_t i = run(blocks);
        check(silentBetween(ra, i, next) && silentBetween(rb, i, next),
              what + " (blocks " + std::to_string(i) + ".." + std::to_string(next - 1) + ")");
    };

    expectSilent(4, "both silent before any preview");

    send(editor::kPreview, previewStart(1, 50, 90, s.bass), "a Start of the bass roll");
    expectNext("", "on50v90", "a Start of the bass track sounds on B, the bass's ChordLab, and not on A");
    noErrors("the bass track's Start");
    expectSilent(20, "it holds on B");
    send(editor::kPreview, previewStop(1), "its Stop");
    expectNext("", "off50", "its Stop ends it on B");

    send(editor::kPreview, previewStart(2, 62, 80, std::nullopt), "a Start of the chords lane");
    expectNext("on62v80", "", "a Start without track (the chords lane, which nobody follows) sounds on A, not on B");
    send(editor::kPreview, previewStop(2), "its Stop");
    expectNext("off62", "", "its Stop ends it on A");

    send(editor::kPreview, previewStart(3, 64, 100, 99), "a Start of a track A has not");
    expectNext("on64v100", "", "a Start of a track nobody follows sounds on A, not on B");
    send(editor::kPreview, previewStop(3), "its Stop");
    expectNext("off64", "", "its Stop ends it on A");
    noErrors("the own previews");

    // Held past the watchdog (4 s of processed audio, 750 blocks) by the Extends, which must reach B as the Start did.
    send(editor::kPreview, previewStart(4, 52, 100, s.bass), "a held Start of the bass roll");
    expectNext("", "on52v100", "a held Start of the bass track sounds on B");
    for (int k = 0; k < 6; ++k) {
        run(150);
        send(editor::kPreview, previewExtend(4), "its Extend");
    }
    const std::size_t heldFrom = next - 900;
    check(silentBetween(ra, heldFrom, next) && silentBetween(rb, heldFrom, next),
          "its Extends keep it sounding on B past the watchdog (900 blocks, nothing released)");
    noErrors("the held preview's Extends");
    send(editor::kPanic, "", "Panic");
    expectNext("", "off52", "A's Panic ends the held preview on B at B's next block");
    send(editor::kPreview, previewStop(4), "the Stop of the panicked preview");
    expectSilent(2, "a Stop after the Panic sounds nothing anywhere");
    noErrors("Panic and the late Stop");

    send(editor::kPreview, previewStart(chordlab::kForwardedPreviewIdFirst, 55, 100, s.bass), "a Start of a reserved id");
    const std::vector<std::string> refused = editor::takeErrors();
    check(refused.size() == 1 && refused.front().find("preview message needs schema 1, an id and on:true|false") != std::string::npos,
          "a Start of an id in the registry's own range is refused with the id's error (" +
              (refused.empty() ? std::string("no error") : refused.front()) + ")");
    expectSilent(2, "and it sounds nowhere");

    // A's editor closing ends everything A forwarded: the held preview and a one-shot started over it with another
    // id (only the latter is CloseWindow's last Start), both on B's next block; a preview A plays itself as well.
    send(editor::kPreview, previewStart(5, 57, 100, s.bass), "a held Start of the bass roll");
    expectNext("", "on57v100", "a held Start of the bass track sounds on B");
    send(editor::kPreview, previewStart(6, 59, 100, s.bass), "a one-shot Start of the bass roll over it");
    expectNext("", "on59v100", "the one-shot sounds on B beside the held preview");
    a.closeEditor();
    expectNext("", "off57 off59", "A's editor closing ends both on B");
    noErrors("the previews before the editor closed");
    expectSilent(4, "both silent after");

    // A preview A plays itself (the chords lane, which nobody follows) is still ended by CloseWindow's own Stop.
    a.openEditor(parent);
    check(editor::hasController(parent), "A's editor is open again");
    send(editor::kPreview, previewStart(7, 62, 80, std::nullopt), "a held Start of the chords lane");
    expectNext("on62v80", "", "a Start of the chords lane sounds on A, not on B");
    a.closeEditor();
    expectNext("off62", "", "A's editor closing ends it on A");
    expectSilent(4, "both silent after");
    editor::releaseParent(parent);

    expectClean(ra, 0, next, "A");
    expectClean(rb, 0, next, "B");
}

/// 8. Reused preview ids: the editor's ids restart when it reopens, so a Start may reuse an id that still sounds
/// where its lane went before. A Start forwarded to B ends A's own preview of that id; a Start A plays itself ends
/// what that id forwarded to B; a follower that unlinks releases what it was forwarded, and the id then plays on A.
/// The transport stands, so nothing but previews sounds.
void reusedPreviewIds(const Plug& plug) {
    std::puts("== 8 reused preview ids");
    const Song s = song();
    const std::vector<Span> spans = transport(0, 400);
    Instance a(plug, "A");
    a.setState(wrap(s.json, gTrailer));
    const Leader leader = leaderOf(a, s);
    Instance b(plug, "B");
    a.start();
    b.start();
    void* parent = editor::makeParent(kDefaultEditorWidth, kDefaultEditorHeight);
    a.openEditor(parent);
    check(editor::hasController(parent), "A's editor is open, and its view controller takes the editor's messages");
    editor::takeErrors();

    Run ra(spans.size()), rb(spans.size());
    std::size_t next = 0;
    const auto run = [&](std::size_t blocks) {
        const std::size_t first = next;
        play({&a, &b}, {&ra, &rb}, spans, first, first + blocks);
        next += blocks;
        return first;
    };
    const auto send = [&](const std::string& json, const std::string& what) {
        setStep("A's editor sends " + what);
        if (!editor::send(parent, editor::kPreview, json)) fail("A's editor is gone before it sends " + what);
    };
    const auto expectNext = [&](const std::string& wantA, const std::string& wantB, const std::string& what) {
        const std::size_t i = run(1);
        check(notes(ra[i]) == wantA && notes(rb[i]) == wantB,
              what + ": A [" + notes(ra[i]) + "], B [" + notes(rb[i]) + "] in block " + std::to_string(i));
    };
    const auto expectSilent = [&](std::size_t blocks, const std::string& what) {
        const std::size_t i = run(blocks);
        check(silentBetween(ra, i, next) && silentBetween(rb, i, next),
              what + " (blocks " + std::to_string(i) + ".." + std::to_string(next - 1) + ")");
    };

    expectSilent(2, "both silent before any preview");

    // A's own, then forwarded under the same id.
    send(previewStart(7, 50, 90, s.bass), "a held Start of the bass roll");
    expectNext("on50v90", "", "nobody follows the bass yet: A plays it");
    b.setState(wrap(followerState("vst3host-follower-b", leader.id, leader.doc, leader.bassUid), gTrailer));
    expectSilent(2, "B now follows A's bass; A's preview goes on");
    send(previewStart(7, 52, 100, s.bass), "a Start of the bass roll under the same id");
    expectNext("off50", "on52v100", "the same id, now forwarded: it sounds on B and ends A's own");
    send(previewStop(7), "its Stop");
    expectNext("", "off52", "its Stop ends it on B");

    // Forwarded, then A's own under the same id.
    send(previewStart(8, 55, 100, s.bass), "a held Start of the bass roll");
    expectNext("", "on55v100", "a Start of the bass track sounds on B");
    send(previewStart(8, 62, 80, std::nullopt), "a Start of the chords lane under the same id");
    expectNext("on62v80", "off55", "the same id for the chords lane, which A plays: it ends B's");
    send(previewStop(8), "its Stop");
    expectNext("off62", "", "its Stop ends it on A");

    // Forwarded, then B unlinks, then the id again: A's own now.
    send(previewStart(9, 57, 100, s.bass), "a held Start of the bass roll");
    expectNext("", "on57v100", "a Start of the bass track sounds on B");
    b.setState(wrap(otherSong().json, gTrailer));  // a state without an instance block: B follows nothing
    expectNext("", "off57", "B unlinks: its next block releases the forwarded preview");
    send(previewStart(9, 59, 100, s.bass), "a Start of the bass roll under the same id");
    expectNext("on59v100", "", "the same id again: nobody follows the bass now, A plays it, and B stays silent");
    send(previewStop(9), "its Stop");
    expectNext("off59", "", "its Stop ends it on A");
    const std::vector<std::string> errors = editor::takeErrors();
    check(errors.empty(), "no error reaches the editor" + (errors.empty() ? "" : " (" + errors.front() + ")"));

    a.closeEditor();
    expectSilent(4, "both silent after");
    editor::releaseParent(parent);
    expectClean(ra, 0, next, "A");
    expectClean(rb, 0, next, "B");
}


/// The editor's suggestion request (presets that follow D17), with `lineage` as given: nullopt leaves it out, a string
/// is sent as one, and `malformedLineage` sends a number instead.
std::string suggestionRequest(int request, const std::string& place, std::optional<int> sectionId,
                              const std::optional<std::string>& lineage, bool malformedLineage = false) {
    nlohmann::json j{{"schema", 1}, {"request", request}, {"place", place}};
    if (sectionId) j["sectionId"] = *sectionId;
    if (lineage) j["lineage"] = *lineage;
    if (malformedLineage) j["lineage"] = 5;
    return j.dump();
}

std::string describeMessages(const std::vector<editor::Message>& messages) {
    std::string out;
    for (const editor::Message& m : messages) out += (out.empty() ? "" : ", ") + std::to_string(m.tag);
    return "[" + out + "]";
}

/// 9. Preset suggestions (presets that follow D14, D15): A's editor sends kMsgTagSuggestPresets as the Swift editor
/// does; the answer, one kMsgTagPresetSuggestions, has arrived before the send returns, and nothing else does (no
/// snapshot, no error). A current or absent lineage is answered with the engine's own result for A's document, a stale
/// one with the stale result; a malformed lineage or payload with nothing at all. B, another instance with its editor
/// open, hears nothing of A's queries. The queries change nothing of A's state.
void suggestions(const Plug& plug) {
    std::puts("== 9 preset suggestions");
    DocumentStore axis;   // Axis in C, four beats each, no sections: the rows of suggestions-end-unsectioned.json
    axis.appendChord(chordOf(0, "maj"), 4.0, 100);
    axis.appendChord(chordOf(7, "maj"), 4.0, 100);
    axis.appendChord(chordOf(9, "min"), 4.0, 100);
    axis.appendChord(chordOf(5, "maj"), 4.0, 100);
    const std::string axisJson = stateJson(axis);
    DocumentStore expected;   // what the engine answers for that document, never from the code under test
    {
        std::string error;
        if (!loadStateJson(expected, axisJson, error)) fail("suggestions: the engine refuses its own state: " + error);
    }
    const auto engineAnswer = [&](int request, chordlab::FollowPlace place, int sectionId) {
        return nlohmann::json::parse(chordlab::presetSuggestionsJson(expected, chordlab::SuggestionRequest{request, {place, sectionId}}));
    };

    Instance a(plug, "A");
    a.setState(wrap(axisJson, gTrailer));
    Instance b(plug, "B");
    b.setState(wrap(song().json, gTrailer));
    void* parentA = editor::makeParent(kDefaultEditorWidth, kDefaultEditorHeight);
    void* parentB = editor::makeParent(kDefaultEditorWidth, kDefaultEditorHeight);
    a.openEditor(parentA);
    b.openEditor(parentB);
    check(editor::hasController(parentA) && editor::hasController(parentB), "A's and B's editors are open");
    const std::string token = editor::clipboardToken(parentA);
    check(!token.empty() && token != editor::clipboardToken(parentB), "A's editor holds A's lineage, not B's");
    editor::takeErrors();
    // The opening's own traffic drained; then A's editor asks for a fresh snapshot (the send installs the recorder, so
    // this does not depend on an earlier scenario having installed it), whose revision every answer must echo (the
    // queries change nothing). Its traffic is drained with it.
    editor::takeMessages(parentA);
    editor::takeMessages(parentB);
    setStep("A's editor asks for a fresh snapshot");
    if (!editor::send(parentA, editor::kRequestSnapshot, std::string())) fail("A's editor is gone before its snapshot request");
    const std::vector<editor::Message> opening = editor::takeMessages(parentA);
    editor::takeMessages(parentB);
    std::uint64_t revision = 0;
    bool haveRevision = false;
    for (const editor::Message& m : opening) {
        if (m.tag != editor::kSnapshot) continue;
        const nlohmann::json snap = nlohmann::json::parse(m.payload, nullptr, false);
        if (snap.is_object() && snap.contains("revision") && snap["revision"].is_number_unsigned()) {
            revision = snap["revision"].get<std::uint64_t>();
            haveRevision = true;
        }
    }
    check(haveRevision, "A's editor got a fresh snapshot with a revision when it asked " + describeMessages(opening));
    const nlohmann::json before = documentPart(parse(a.getState(), "A before the queries").json);

    // Sends `json` from A's editor; returns what reached A's editor before the send returned, and checks that B's
    // editor got nothing.
    const auto ask = [&](const std::string& json, const std::string& what) {
        setStep("A's editor asks for suggestions: " + what);
        if (!editor::send(parentA, editor::kSuggestPresets, json)) fail("A's editor is gone before it asks " + what);
        const std::vector<editor::Message> got = editor::takeMessages(parentA);
        const std::vector<editor::Message> other = editor::takeMessages(parentB);
        check(other.empty(), what + ": nothing reaches B's editor " + describeMessages(other));
        return got;
    };
    // Exactly one kMsgTagPresetSuggestions and nothing else; its payload parsed.
    const auto oneAnswer = [&](const std::vector<editor::Message>& got, const std::string& what) {
        const bool one = got.size() == 1 && got.front().tag == editor::kPresetSuggestions;
        check(one, what + ": exactly one suggestions message, no snapshot, no error, before the send returns " +
                       describeMessages(got));
        check(got.front().handled, what + ": the editor's view controller handles tag 27 (onMessage returned YES)");
        nlohmann::json j = nlohmann::json::parse(got.front().payload, nullptr, false);
        if (j.is_discarded() || !j.is_object()) fail(what + ": the answer is not a JSON object: " + got.front().payload);
        return j;
    };
    // The answer is the engine's own result for A's document, field for field, and its revision is exactly the one A's
    // snapshot carried (the engine's reference store has its own).
    const auto isEngineAnswer = [&](nlohmann::json got, nlohmann::json want, const std::string& what) {
        check(got.contains("revision") && got["revision"].is_number_unsigned() &&
                  got["revision"].get<std::uint64_t>() == revision,
              what + ": echoes A's snapshot revision " + std::to_string(revision) + " (" +
                  (got.contains("revision") ? got["revision"].dump() : std::string("none")) + ")");
        got.erase("revision");
        want.erase("revision");
        check(got == want, what + ": the engine's result for A's document (" + got.dump() + ")");
    };

    const nlohmann::json current = oneAnswer(ask(suggestionRequest(7, "end", std::nullopt, token), "a current lineage"),
                                             "a current lineage");
    isEngineAnswer(current, engineAnswer(7, chordlab::FollowPlace::End, 0), "a current lineage, Add to end");
    check(current["request"] == 7 && current["place"] == "end" && current["sectionId"].is_null() &&
              current["rows"].is_array() && current["rows"].size() == 3 && !current.contains("stale"),
          "a current lineage: request 7 echoed, End with a null sectionId, three rows");

    const nlohmann::json absent = oneAnswer(ask(suggestionRequest(8, "end", std::nullopt, std::nullopt), "no lineage"),
                                            "no lineage");
    isEngineAnswer(absent, engineAnswer(8, chordlab::FollowPlace::End, 0), "no lineage, Add to end");

    const nlohmann::json missing = oneAnswer(ask(suggestionRequest(9, "after", 42, token), "a section A has not"),
                                             "a section A has not");
    isEngineAnswer(missing, engineAnswer(9, chordlab::FollowPlace::After, 42), "a section A has not");
    check(missing["reference"].is_null() && missing["rows"].empty() && missing["sectionId"] == 42,
          "a section A has not: no reference, no rows, sectionId 42 echoed");

    const std::vector<editor::Message> stale = ask(suggestionRequest(10, "end", std::nullopt, token + "-old"), "a stale lineage");
    oneAnswer(stale, "a stale lineage");
    check(stale.front().payload == chordlab::staleSuggestionsJson(chordlab::SuggestionRequest{10, {chordlab::FollowPlace::End, 0}}),
          "a stale lineage: exactly the stale result (" + stale.front().payload + ")");

    const std::vector<editor::Message> malformedLineage =
        ask(suggestionRequest(11, "end", std::nullopt, std::nullopt, true), "a malformed lineage");
    check(malformedLineage.empty(), "a malformed lineage: nothing at all reaches A's editor " + describeMessages(malformedLineage));

    const std::vector<std::pair<std::string, std::string>> malformed = {
        {"not JSON", "{\"schema\":1,"},
        {"request 0", suggestionRequest(0, "end", std::nullopt, token)},
        {"an unknown place", suggestionRequest(12, "middle", std::nullopt, token)},
        {"a section place without sectionId", suggestionRequest(13, "after", std::nullopt, token)},
        {"End with a sectionId", suggestionRequest(14, "end", 1, token)},
        {"schema 2", nlohmann::json{{"schema", 2}, {"request", 15}, {"place", "end"}, {"lineage", token}}.dump()},
        {"an empty payload", ""},
    };
    for (const auto& [what, json] : malformed) {
        const std::vector<editor::Message> got = ask(json, "a malformed payload (" + what + ")");
        check(got.empty() && editor::takeErrors().empty(),
              "a malformed payload (" + what + "): nothing at all reaches A's editor " + describeMessages(got));
    }

    const nlohmann::json after = documentPart(parse(a.getState(), "A after the queries").json);
    check(after == before, "the queries leave A's document as it was");
    a.closeEditor();
    b.closeEditor();
    editor::releaseParent(parentA);
    editor::releaseParent(parentB);
}


/// A component handler that also offers IComponentHandler2, as Live's does: it counts setDirty calls (the shell marks
/// a changed document dirty through IComponentHandler2::setDirty) and accepts everything else. Owned by the scenario,
/// never deleted through its reference count.
class DirtyRecorder : public IComponentHandler, public IComponentHandler2 {
public:
    int dirtyCalls = 0;
    bool lastDirty = false;   // the argument of the last setDirty

    tresult PLUGIN_API beginEdit(ParamID) override { return kResultOk; }
    tresult PLUGIN_API performEdit(ParamID, ParamValue) override { return kResultOk; }
    tresult PLUGIN_API endEdit(ParamID) override { return kResultOk; }
    tresult PLUGIN_API restartComponent(int32) override { return kResultOk; }
    tresult PLUGIN_API setDirty(TBool state) override {
        ++dirtyCalls;
        lastDirty = state != 0;
        return kResultOk;
    }
    tresult PLUGIN_API requestOpenEditor(FIDString) override { return kResultOk; }
    tresult PLUGIN_API startGroupEdit() override { return kResultOk; }
    tresult PLUGIN_API finishGroupEdit() override { return kResultOk; }

    tresult PLUGIN_API queryInterface(const TUID iid, void** obj) override {
        if (FUnknownPrivate::iidEqual(iid, FUnknown::iid) || FUnknownPrivate::iidEqual(iid, IComponentHandler::iid)) {
            addRef();
            *obj = static_cast<IComponentHandler*>(this);
            return kResultOk;
        }
        if (FUnknownPrivate::iidEqual(iid, IComponentHandler2::iid)) {
            addRef();
            *obj = static_cast<IComponentHandler2*>(this);
            return kResultOk;
        }
        *obj = nullptr;
        return kNoInterface;
    }
    uint32 PLUGIN_API addRef() override { return ++refs_; }
    uint32 PLUGIN_API release() override { return --refs_; }

private:
    uint32 refs_ = 1;
};

/// The editor's alternatives request (try another chord D10, D15), with `lineage` as given: nullopt leaves it out, a
/// string is sent as one, and `malformedLineage` sends a number instead.
std::string alternativesRequest(int request, int eventId, const std::optional<std::string>& lineage,
                                bool malformedLineage = false) {
    nlohmann::json j{{"schema", 1}, {"request", request}, {"eventId", eventId}};
    if (lineage) j["lineage"] = *lineage;
    if (malformedLineage) j["lineage"] = 5;
    return j.dump();
}

/// 10. Chord alternatives (try another chord D10, D12, D13): A's editor sends kMsgTagChordAlternatives as the Swift
/// editor does; the answer, one kMsgTagAlternatives, has arrived before the send returns, and nothing else does (no
/// snapshot, no error). A current or absent lineage is answered with the engine's own result for the asked event of
/// A's document, a stale one with the stale result echoing the request; a malformed lineage, malformed JSON, an empty
/// payload or one with a trailing NUL (read at its exact length, so not JSON) with nothing at all. B, another instance
/// with its editor open, hears nothing of A's queries. The editor's Swift view controller handles each answer (its
/// onMessage::: returns YES for tag 29). The queries leave A's document as it was and never mark it dirty: a recording
/// component handler first sees a document-changing command mark it, then no mark at all.
void alternatives(const Plug& plug) {
    std::puts("== 10 chord alternatives");
    DocumentStore doc;   // C then G in C major, four beats each
    doc.appendChord(chordOf(0, "maj"), 4.0, 100);
    doc.appendChord(chordOf(7, "maj"), 4.0, 100);
    const std::string docJson = stateJson(doc);

    DirtyRecorder dirty;   // outlives both instances: their controllers hold it until terminate
    Instance a(plug, "A");
    a.setState(wrap(docJson, gTrailer));
    a.setComponentHandler(&dirty);
    Instance b(plug, "B");
    b.setState(wrap(song().json, gTrailer));
    void* parentA = editor::makeParent(kDefaultEditorWidth, kDefaultEditorHeight);
    void* parentB = editor::makeParent(kDefaultEditorWidth, kDefaultEditorHeight);
    a.openEditor(parentA);
    b.openEditor(parentB);
    check(editor::hasController(parentA) && editor::hasController(parentB), "A's and B's editors are open");
    const std::string token = editor::clipboardToken(parentA);
    check(!token.empty() && token != editor::clipboardToken(parentB), "A's editor holds A's lineage, not B's");
    editor::takeErrors();
    editor::takeMessages(parentA);
    editor::takeMessages(parentB);

    // The recorder works: a document-changing command (an appended Am) marks A dirty; its snapshot carries the revision
    // every answer must echo.
    setStep("A's editor appends a chord");
    const std::string append = nlohmann::json{{"schema", 1}, {"cmd", "appendChord"}, {"root", 9}, {"type", "min"},
                                              {"lineage", token}}.dump();
    if (!editor::send(parentA, editor::kCommand, append)) fail("A's editor is gone before its command");
    const std::vector<editor::Message> appended = editor::takeMessages(parentA);
    editor::takeMessages(parentB);
    check(dirty.dirtyCalls >= 1, "a document-changing command marks A dirty (" + std::to_string(dirty.dirtyCalls) +
                                     " setDirty calls)");
    dirty.dirtyCalls = 0;
    std::uint64_t revision = 0;
    bool haveRevision = false;
    for (const editor::Message& m : appended) {
        if (m.tag != editor::kSnapshot) continue;
        const nlohmann::json snap = nlohmann::json::parse(m.payload, nullptr, false);
        if (snap.is_object() && snap.contains("revision") && snap["revision"].is_number_unsigned()) {
            revision = snap["revision"].get<std::uint64_t>();
            haveRevision = true;
        }
    }
    check(haveRevision, "the command's snapshot carries a revision " + describeMessages(appended));

    // What the engine answers for A's document as it is now, never from the code under test.
    const std::string before = parse(a.getState(), "A before the queries").json;
    DocumentStore expected;
    {
        std::string error;
        if (!loadStateJson(expected, before, error)) fail("alternatives: the engine refuses A's state: " + error);
    }
    int gId = 0;
    for (const chordlab::ChordEvent& event : expected.doc().events)
        if (event.chord.root == 7) gId = event.id;
    check(gId > 0, "A's document holds G (event " + std::to_string(gId) + ")");
    const auto engineAnswer = [&](int request, int eventId) {
        return nlohmann::json::parse(chordlab::chordAlternativesJson(expected, chordlab::AlternativesRequest{request, eventId}));
    };
    const nlohmann::json beforeDoc = documentPart(before);

    const auto ask = [&](const std::string& json, const std::string& what) {
        setStep("A's editor asks for alternatives: " + what);
        if (!editor::send(parentA, editor::kChordAlternatives, json)) fail("A's editor is gone before it asks " + what);
        const std::vector<editor::Message> got = editor::takeMessages(parentA);
        const std::vector<editor::Message> other = editor::takeMessages(parentB);
        check(other.empty(), what + ": nothing reaches B's editor " + describeMessages(other));
        return got;
    };
    const auto oneAnswer = [&](const std::vector<editor::Message>& got, const std::string& what) {
        const bool one = got.size() == 1 && got.front().tag == editor::kAlternatives;
        check(one, what + ": exactly one alternatives message (tag 29), no snapshot, no error, before the send returns " +
                       describeMessages(got));
        check(got.front().handled, what + ": the editor's view controller handles tag 29 (onMessage returned YES)");
        nlohmann::json j = nlohmann::json::parse(got.front().payload, nullptr, false);
        if (j.is_discarded() || !j.is_object()) fail(what + ": the answer is not a JSON object: " + got.front().payload);
        return j;
    };
    const auto isEngineAnswer = [&](nlohmann::json got, nlohmann::json want, const std::string& what) {
        check(got.contains("revision") && got["revision"].is_number_unsigned() &&
                  got["revision"].get<std::uint64_t>() == revision,
              what + ": echoes A's snapshot revision " + std::to_string(revision));
        got.erase("revision");
        want.erase("revision");
        check(got == want, what + ": the engine's result for A's document (" + got.dump() + ")");
    };

    const nlohmann::json current = oneAnswer(ask(alternativesRequest(41, gId, token), "a current lineage"),
                                             "a current lineage");
    isEngineAnswer(current, engineAnswer(41, gId), "a current lineage");
    check(current["request"] == 41 && current["eventId"] == gId && current["start"].is_object() &&
              current["start"]["root"] == 7 && current["start"]["type"] == "maj" && current["rows"].is_array() &&
              current["rows"].size() == 8 && current["rows"][0]["group"] == "start" && !current.contains("stale"),
          "a current lineage: request 41 and the event echoed, G the start, eight rows, the start row first");

    const nlohmann::json absent = oneAnswer(ask(alternativesRequest(42, gId, std::nullopt), "no lineage"), "no lineage");
    isEngineAnswer(absent, engineAnswer(42, gId), "no lineage");

    const nlohmann::json missing = oneAnswer(ask(alternativesRequest(43, 999, token), "an event A has not"),
                                             "an event A has not");
    isEngineAnswer(missing, engineAnswer(43, 999), "an event A has not");
    check(missing["start"].is_null() && missing["rows"].empty() && missing["eventId"] == 999,
          "an event A has not: start null, no rows, eventId 999 echoed");

    const std::vector<editor::Message> stale = ask(alternativesRequest(44, gId, token + "-old"), "a stale lineage");
    const nlohmann::json staleJson = oneAnswer(stale, "a stale lineage");
    check(staleJson == nlohmann::json::parse(chordlab::staleAlternativesJson(44)) && staleJson.size() == 4 &&
              staleJson["request"] == 44 && staleJson["stale"] == true,
          "a stale lineage: exactly the stale result, request 44 echoed (" + stale.front().payload + ")");

    const std::vector<editor::Message> malformedLineage =
        ask(alternativesRequest(45, gId, std::nullopt, true), "a malformed lineage");
    check(malformedLineage.empty(), "a malformed lineage: nothing at all reaches A's editor " +
                                        describeMessages(malformedLineage));

    const std::string withNul = alternativesRequest(46, gId, token) + std::string(1, '\0');
    const std::vector<std::pair<std::string, std::string>> malformed = {
        {"not JSON", "{\"schema\":1,"},
        {"request 0", alternativesRequest(0, gId, token)},
        {"eventId 0", alternativesRequest(47, 0, token)},
        {"schema 2", nlohmann::json{{"schema", 2}, {"request", 48}, {"eventId", gId}, {"lineage", token}}.dump()},
        {"an empty payload", ""},
        {"a trailing NUL", withNul},
    };
    for (const auto& [what, json] : malformed) {
        const std::vector<editor::Message> got = ask(json, "a malformed payload (" + what + ")");
        check(got.empty() && editor::takeErrors().empty(),
              "a malformed payload (" + what + "): nothing at all reaches A's editor " + describeMessages(got));
    }

    const nlohmann::json after = documentPart(parse(a.getState(), "A after the queries").json);
    check(after == beforeDoc, "the queries leave A's document as it was");
    check(dirty.dirtyCalls == 0, "the queries never mark A dirty (" + std::to_string(dirty.dirtyCalls) +
                                     " setDirty calls)");
    check(editor::takeErrors().empty(), "no error reaches either editor");
    a.closeEditor();
    b.closeEditor();
    editor::releaseParent(parentA);
    editor::releaseParent(parentB);
}

/// The editor's command to move the note of chord tone `tone` of chord `eventId` by one octave.
std::string moveNoteCommand(int eventId, int tone, int direction, const std::string& lineage) {
    return nlohmann::json{{"schema", 1}, {"cmd", "moveChordNote"}, {"id", eventId}, {"tone", tone},
                          {"direction", direction}, {"lineage", lineage}}.dump();
}

/// What the engine shows of `store`'s chords.
nlohmann::json engineEvents(const DocumentStore& store) {
    const chordlab::Document& d = store.doc();
    return nlohmann::json::parse(chordlab::snapshotJson(d, chordlab::buildPalette(d.browsedKey, d.projectKey)))["events"];
}

/// C (id 1) then Dm (id 2), four beats each: no pitch of either, moved or not, is in the other.
DocumentStore twoChords() {
    DocumentStore store;
    store.appendChord(chordOf(0, "maj"), 4.0, 100);
    store.appendChord(chordOf(2, "min"), 4.0, 100);
    return store;
}

/// 11. A moved note (move a note M3, M8, M9): A's editor moves the root of C up; the snapshot that answers, before the
/// send returns, shows the moved notes, their tones and the moves, and A is marked dirty. The same move again is at its
/// limit: a snapshot of the same document, no dirty mark, no error. A's saved state restored into B sounds the moved
/// notes.
void movedNote(const Plug& plug) {
    std::puts("== 11 a moved note");
    DocumentStore expected = twoChords();
    const std::string before = stateJson(expected);
    expected.moveChordNote(1, 0, 1);

    DirtyRecorder dirty;   // outlives the instance: its controller holds it until terminate
    Instance a(plug, "A");
    a.setState(wrap(before, gTrailer));
    a.setComponentHandler(&dirty);
    void* parent = editor::makeParent(kDefaultEditorWidth, kDefaultEditorHeight);
    a.openEditor(parent);
    check(editor::hasController(parent), "A's editor is open");
    const std::string token = editor::clipboardToken(parent);
    editor::takeErrors();
    editor::takeMessages(parent);
    dirty.dirtyCalls = 0;

    // Sends the move; returns the one snapshot that answered it.
    const auto move = [&](const std::string& what) {
        setStep("A's editor sends " + what);
        if (!editor::send(parent, editor::kCommand, moveNoteCommand(1, 0, 1, token)))
            fail("A's editor is gone before it sends " + what);
        const std::vector<editor::Message> got = editor::takeMessages(parent);
        check(got.size() == 1 && got.front().tag == editor::kSnapshot && editor::takeErrors().empty(),
              what + ": one snapshot, no error, before the send returns " + describeMessages(got));
        return nlohmann::json::parse(got.front().payload);
    };

    const nlohmann::json moved = move("the root of C up an octave");
    const nlohmann::json& c = moved["events"][0];
    check(c["voicing"] == nlohmann::json({64, 67, 72}) && c["voicingTones"] == nlohmann::json({1, 2, 0}) &&
              c["toneMoves"] == nlohmann::json({1, 0, 0}) && c["manualVoicing"] == true,
          "the snapshot shows C as " + c["voicing"].dump() + ", tones " + c["voicingTones"].dump() + ", moves " +
              c["toneMoves"].dump() + ", hand-set");
    check(moved["events"] == engineEvents(expected), "the snapshot's chords are the engine's for that document");
    check(dirty.dirtyCalls >= 1 && dirty.lastDirty, "the move marks A dirty (" + std::to_string(dirty.dirtyCalls) +
                                                       " setDirty calls, the last " +
                                                       (dirty.lastDirty ? "true)" : "false)"));
    dirty.dirtyCalls = 0;

    const nlohmann::json again = move("the same move at its limit");
    check(again["events"] == moved["events"] && again["revision"] == moved["revision"],
          "at the limit: the same chords, the same revision");
    check(dirty.dirtyCalls == 0, "at the limit: A is not marked dirty (" + std::to_string(dirty.dirtyCalls) +
                                     " setDirty calls)");

    const Bytes saved = a.getState();
    a.closeEditor();
    editor::releaseParent(parent);
    check(documentPart(parse(saved, "A's getState").json) == documentPart(stateJson(expected)),
          "A's saved state holds the moved document");
    Instance b(plug, "B");
    b.setState(saved);
    b.start();
    const std::vector<Span> spans = transport(kLoopBlocks, 8);
    Run got(spans.size());
    play({&b}, {&got}, spans, 0, spans.size());
    check(notes(got[0]) == "on64v100 on67v100 on72v100",
          "B, restored from it, starts with the moved notes: [" + notes(got[0]) + "]");
    expectRun(got, reference(spans, 0, {Content{0, stateJson(expected), nullptr}}), 0, spans.size(),
              "B plays the moved document");
    expectClean(got, 0, spans.size(), "B");
}

/// 12. A note of the sounding chord moved while a one-shot preview of its new notes starts (move a note M12), as the
/// editor sends them: the move and the preview in both orders, before the same block and before two blocks in a row.
/// Any edit makes the scheduler release and strike again what the progression sounds, and a preview joining a pitch
/// that sounds is silent, so one block with both strikes C5 twice at the same instant: pinned as it is. What must
/// hold: every note-on has its note-off, the preview's end leaves the chord sounding until it ends, and one second
/// after the transport stops nothing sounds. The last case moves late in the chord, so that the chord ends first: the
/// preview's pitches then sound on until its own Stop.
void movedWhilePlaying(const Plug& plug) {
    std::puts("== 12 a note moved while its chord plays");
    const std::string before = stateJson(twoChords());
    DocumentStore movedStore = twoChords();
    movedStore.moveChordNote(1, 0, 1);
    const std::string after = stateJson(movedStore);

    const std::size_t at = blockAtBeat(1.0);                // the first message, one beat into C
    const std::size_t previewBlocks = 113;                  // 0.6 s
    const std::size_t chordEnd = blockAtBeat(4.0);
    const std::size_t late = chordEnd - previewBlocks / 2;  // a preview from here outlasts the chord
    const std::size_t stop = blockAtBeat(9.0);              // one beat into C again, on the second pass
    const std::size_t second = static_cast<std::size_t>(kSampleRate / kBlock) + 1;
    const std::vector<Span> spans = transport(static_cast<int>(stop), static_cast<int>(second) + 20);
    const PreviewCmd start{PreviewCmd::Start, 1, 100, 3, {64, 67, 72}};
    const PreviewCmd end{PreviewCmd::Stop, 1, 0, 0, {}};
    const std::string strikeAgain = "off64 on64v100 off67 on67v100 off72 on72v100";

    struct Case {
        const char* name;
        std::size_t moveAt;
        std::size_t previewAt;
        bool previewFirst;
        std::string first;    // block `at`
        std::string second;   // the block after it
    };
    const Case cases[] = {
        {"preview then move, one block", at, at, true, "on72v100 off60 " + strikeAgain, ""},
        {"move then preview, one block", at, at, false, "on72v100 off60 " + strikeAgain, ""},
        {"preview, the move a block later", at + 1, at, true, "on72v100", "off60 " + strikeAgain},
        {"move, the preview a block later", at, at + 1, false, "off60 off64 off67 on64v100 on67v100 on72v100", ""},
        {"move, the preview a block later, past the chord's end", late, late + 1, false,
         "off60 off64 off67 on64v100 on67v100 on72v100", ""},
    };
    for (const Case& c : cases) {
        const std::string name = c.name;
        Instance a(plug, "A (" + name + ")");
        a.setState(wrap(before, gTrailer));
        a.start();
        void* parent = editor::makeParent(kDefaultEditorWidth, kDefaultEditorHeight);
        a.openEditor(parent);
        check(editor::hasController(parent), name + ": A's editor is open");
        const std::string token = editor::clipboardToken(parent);
        editor::takeErrors();
        const auto send = [&](int tag, const std::string& json, const std::string& what) {
            setStep("A's editor sends " + what + " (" + name + ")");
            if (!editor::send(parent, tag, json)) fail(name + ": A's editor is gone before it sends " + what);
        };
        const auto sendMove = [&] { send(editor::kCommand, moveNoteCommand(1, 0, 1, token), "the move"); };
        const auto sendPreview = [&] {
            send(editor::kPreview,
                 nlohmann::json{{"schema", 1}, {"id", 1}, {"on", true}, {"velocity", 100}, {"pitches", {64, 67, 72}}}.dump(),
                 "the preview");
        };

        Run got(spans.size());
        const std::size_t first = std::min(c.moveAt, c.previewAt);
        const std::size_t previewEnd = c.previewAt + previewBlocks;
        play({&a}, {&got}, spans, 0, first);
        for (std::size_t i = first; i <= first + 1; ++i) {
            if (c.previewFirst && c.previewAt == i) sendPreview();
            if (c.moveAt == i) sendMove();
            if (!c.previewFirst && c.previewAt == i) sendPreview();
            play({&a}, {&got}, spans, i, i + 1);
        }
        play({&a}, {&got}, spans, first + 2, previewEnd);
        send(editor::kPreview, previewStop(1), "the preview's Stop");
        play({&a}, {&got}, spans, previewEnd, spans.size());
        check(editor::takeErrors().empty(), name + ": no error reaches the editor");
        a.closeEditor();
        editor::releaseParent(parent);

        check(notes(got[0]) == "on60v100 on64v100 on67v100", name + ": C sounds first [" + notes(got[0]) + "]");
        check(notes(got[first]) == c.first && notes(got[first + 1]) == c.second,
              name + ": the two blocks send [" + notes(got[first]) + "] and [" + notes(got[first + 1]) + "]");
        if (previewEnd < chordEnd) {
            check(silentBetween(got, first + 2, chordEnd),
                  name + ": nothing more is sent, at the preview's end either, so the moved chord sounds on");
            check(notes(got[chordEnd]) == "off64 off67 off72 on62v100 on65v100 on69v100",
                  name + ": the chord's end releases it [" + notes(got[chordEnd]) + "]");
        } else {
            check(silentBetween(got, first + 2, chordEnd) && notes(got[chordEnd]) == "on62v100 on65v100 on69v100",
                  name + ": the preview holds the moved notes past the chord's end [" + notes(got[chordEnd]) + "]");
            check(silentBetween(got, chordEnd + 1, previewEnd) && notes(got[previewEnd]) == "off64 off67 off72",
                  name + ": its own Stop releases them [" + notes(got[previewEnd]) + "]");
        }
        check(notes(got[stop]) == "off64 off67 off72", name + ": the transport's stop releases it on the second pass [" +
                                                           notes(got[stop]) + "]");
        expectClean(got, 0, stop + second, name + ", one second after the stop");
        check(silentBetween(got, stop + second, spans.size()), name + ": and it stays silent");
        expectRun(got, reference(spans, 0, {Content{0, before, nullptr}, Content{c.moveAt, after, nullptr}},
                                 {GivenPreview{c.previewAt, start}, GivenPreview{previewEnd, end}}),
                  0, spans.size(), name + ": what a lone scheduler plays");
    }
}

}  // namespace

int main(int argc, char** argv) {
    installCrashHandlers();
    editor::startApplication();
    if (argc != 2) {
        std::fprintf(stderr, "usage: vst3host <path to ChordLab.vst3>\n");
        return 2;
    }
    const std::string path = argv[1];
    std::printf("vst3host: %s\n", path.c_str());
    setStep("load the module");
    std::string error;
    VST3::Hosting::Module::Ptr module = VST3::Hosting::Module::create(path, error);
    if (!module) fail("load the module: " + error);
    progress("module loaded");
    IPtr<HostApplication> hostApp = owned(new HostApplication());
    const VST3::Hosting::PluginFactory& factory = module->getFactory();
    factory.setHostContext(hostApp);
    Plug plug;
    plug.factory = &factory;
    plug.host = hostApp;
    bool found = false;
    for (const auto& info : factory.classInfos()) {
        if (info.category() == kVstAudioEffectClass) {
            plug.classId = info.ID();
            found = true;
            progress("audio module class '" + info.name() + "' (" + info.subCategoriesString() + ")");
            break;
        }
    }
    if (!found) fail("the factory has no audio module class");

    lifeCycle(plug);
    state(plug);
    playback(plug);
    linked(plug);
    copy(plug);
    loadWhilePlaying(plug);
    previews(plug);
    reusedPreviewIds(plug);
    suggestions(plug);
    alternatives(plug);
    movedNote(plug);
    movedWhilePlaying(plug);

    setStep("unload the module");
    module.reset();
    std::printf("vst3host: ALL PASS (%d checks)\n", gChecks);
    return 0;
}
