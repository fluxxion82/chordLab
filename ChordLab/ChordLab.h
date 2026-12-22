#pragma once

#include "IPlug_include_in_plug_hdr.h"

#include "chordlab/document.h"
#include "chordlab/lifeline.h"
#include "chordlab/link.h"
#include "chordlab/listener.h"
#include "chordlab/midi_in.h"
#include "chordlab/palette.h"
#include "chordlab/publication.h"
#include "chordlab/scheduler.h"
#include "chordlab/triple_buffer.h"

#include <array>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <limits>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

using namespace iplug;

class ChordLab final : public Plugin
{
public:
  ChordLab(const InstanceInfo& info);
  ~ChordLab() override;

  void* OpenWindow(void* pParent) override;
  void CloseWindow() override;
  
  void OnParentWindowResize(int width, int height) override;
  bool OnHostRequestingSupportedViewConfiguration(int width, int height) override;

  void OnUIOpen() override;
  void OnIdle() override;
  void OnReset() override;
  void ProcessBlock(sample** inputs, sample** outputs, int nFrames) override;
  // Once per incoming MIDI event, before the block's ProcessBlock (also while bypassed). VST3 and the
  // standalone APP call it on the audio thread: it runs HandleMidiIn directly. AUv2 calls it on the host's
  // MIDIEvent thread (IPlugAU.cpp DoMIDIEvent): it only queues the raw message, tagged with mInputEpoch,
  // into mRawMidiIn, which ProcessBlock drains (DrainRawMidiIn); while bypassed it queues nothing (the AU
  // wrapper resets on both bypass edges and never calls ProcessBlock in between). Replaces iPlug2's
  // default, which forwards every message to the output unmanaged; the base is never called.
  void ProcessMidiMsg(const IMidiMsg& msg) override;
  // Main thread: the editor's messages (ChordLab-Shared.h). A kMsgTagCommand's "lineage" is read before mModelMutex
  // and compared with mClipboardToken under it; the command is applied only when the lineage is current or absent. A
  // stale one applies nothing and is answered with PushSnapshot; one whose lineage is not a string, or could not be
  // read, with PushError (chordlab::bridge::readLineage / compareLineage).
  bool OnMessage(int msgTag, int ctrlTag, int dataSize, const void* pData) override;
  // Keys the host delivers through the plug-in API (VST3 onKeyDown): forwarded to the Swift editor's
  // key router (ChordLabViewController.handleKey); true when the editor consumed the key.
  bool OnKeyDown(const IKeyPress& key) override;
  // Their releases (VST3 onKeyUp), forwarded the same way (ChordLabViewController.handleKeyUp): they end a
  // held key, since onKeyDown carries no repeat flag; true for a key the editor would consume.
  bool OnKeyUp(const IKeyPress& key) override;

  // Versioned state chunk: u8 version, i32 payload length, stateJson payload, then iPlug2's params.
  bool SerializeState(IByteChunk& chunk) const override;
  int UnserializeState(const IByteChunk& chunk, int startPos) override;

private:
  // Palette of the browsed key annotated against the project key; call after anything that may have
  // changed either key (commands, undo/redo, a state load). The caller holds mModelMutex.
  void RebuildPaletteLocked();
  // The instance's publish, through its link endpoint (LinkEndpoint::publishOwn): compiles the document and, when
  // anything a slot carries changed (content, followHost or midiThru), publishes it to the audio thread, without
  // the lanes other instances follow, and hands those lanes to their followers (see "Playback snapshots" and
  // "Links" in ChordLab.mm). Call after every accepted command and state load, after a state load's hooks, and from
  // the republish hook other instances run. The caller holds mModelMutex, which is what makes it the own buffer's
  // single producer.
  void PublishSnapshotLocked();
  // Runs the hooks a link operation returned (LinkEndpoint::adopt and adoptWithoutBlock today, follow and unfollow
  // with the link messages), in order, skipping a null or empty one. The caller holds NO lock: not mModelMutex and
  // not this instance's Lifeline mutex (so never from inside an OnMain hop); each hook enters its own instance
  // through that instance's Lifeline, then its mModelMutex (see "Links" in ChordLab.mm). Any non-audio thread.
  static void RunHooks(const chordlab::LinkRegistry::Hooks& hooks);
  // A fresh random UUID string ([NSUUID UUID]), in its own autorelease pool, so any thread may call it: the
  // instance id, the clipboard token, and the link endpoint's uid generator (document ids, lane uids, the id of a
  // copy). Nothing weaker may ever replace it: the engine relies on a uid never being returned twice, across
  // instances and processes (LinkEndpoint::UidGenerator, LaneUids::Generator).
  static std::string MakeUid();
  // The serial of the process's shared link registry (chordlab::LinkRegistry::shared(), never destroyed) for an
  // instance that links (kLinks, the VST3), else 0. Any thread; touches no member, so OnIdle may call it whatever a
  // destructor on another thread is doing.
  static uint64_t LinkSerial();
  // Pushes snapshotJson(doc, palette) to the editor, on the main thread; a no-op when no editor is open.
  void PushSnapshot();
  // Pushes {"schema":1,"error":message} to the editor, on the main thread.
  void PushError(const std::string& message);
  // Main thread, never under mModelMutex: tells the host that the state SerializeState writes has changed, so
  // that a project whose only edits are ChordLab's is saved (VST3: IComponentHandler2::setDirty; ChordLab has
  // no parameters, so nothing else marks the host's document modified). Called once per accepted command whose
  // documentChanged flag is set (json_api.h); a no-op under the AU and the standalone app.
  void MarkHostDirty();
  // Runs `fn` on the main thread: inline when already there, else queued; dropped once the plugin is gone.
  void OnMain(std::function<void()> fn);
  // Main thread: adopts a restored editor size, asking the host to resize an open editor.
  void RestoreEditorSize(int width, int height);
  // Main thread: parses a kMsgTagPreview payload and offers it (OfferPreview), remembering the last Start for
  // CloseWindow.
  void HandlePreview(std::string_view json);
  // A preview command of this instance's editor (`track`: a Start's lane, empty for the chords lane): VST3 on the main
  // thread first offers it to the instances that play its lane (LinkEndpoint::forwardPreview, under mModelMutex), and
  // unless they took it pushes it into mScheduler, as every other format and thread always does. False when it was
  // dropped for a full ring (this scheduler's, or every follower's it was for). The caller holds no lock. See
  // "Previews on followers" in ChordLab.mm.
  bool OfferPreview(std::optional<int> track, const chordlab::PreviewCmd& cmd);
  // Main thread: pushes {"schema":1,"incompleteBlocks":n,"droppedHeard":n} to the editor (droppedHeard:
  // heard-ring overflows, plus raw MIDI ring overflows under AU).
  void PushStatus(uint32_t incompleteBlocks, uint32_t droppedHeard);
  // Pushes heardJson(mListener, projectKey) as kMsgTagHeard to an open editor and acknowledges the listener,
  // on the main thread (queued when called elsewhere); with no editor it does nothing and leaves `changed`
  // set, and OnUIOpen replays. The JSON is built under mModelMutex (the document only read).
  void PushHeard();
  // Audio thread: runs the scheduler reset OnReset flagged, if one is pending, then pushes a
  // HeardEvent::Reset into mHeardRing so the main-thread listener forgets in order. Called at the top of
  // ProcessBlock and at the top of every HandleMidiIn (before its heard push and pushThru: per message in
  // VST3/APP; under AU_API the flag is never set and the drain applies resets by epoch), so a reset
  // never discards incoming notes of the block it precedes.
  void ApplyPendingReset() noexcept;
  // Audio thread: the reset itself; VST3/APP reach it through the flag, the AU through the drain's epoch.
  void ApplyReset() noexcept;
  // Audio thread: if MIDI arrived while bypassed, asks the scheduler to release every thru note on the
  // next block with frames (Scheduler::releaseThru, which keeps the queue). Called at the top of
  // ProcessBlock and before a callback's first pushThru, always after ApplyPendingReset.
  void ApplyPendingBypassRelease() noexcept;
  // Audio thread: the body of the MIDI-in path (pending reset, the heard push, the thru push) for one
  // message whose offset is within the block about to be processed. Never called from another thread.
  void HandleMidiIn(const IMidiMsg& msg) noexcept;
#if defined(AU_API)
  // Audio thread, first thing in ProcessBlock: hands every message the host delivered since the last block to
  // HandleMidiIn in order, through chordlab::drainRawMidi (at most 256 per block; messages queued before a
  // reset already seen at the top of the block are skipped, that epoch is forgotten; a reset that lands
  // mid-drain is applied in order, after the messages that preceded it; each reset is applied, ApplyReset,
  // right before the first message queued after it, or at the end of the drain). An overflowed ring (more
  // than 256 messages between two blocks) forgets instead: the listener gets an in-band Reset, the scheduler
  // drops its queued thru notes and releases the sounding ones (a lost note-off must never stick one), and
  // mDroppedRaw counts it for the status line. The scheduler is reset (ApplyReset, whose heard Reset then
  // stands for the listener's) only if a host reset was also queued (the epoch moved since the last drain);
  // otherwise the progression plays on untouched.
  void DrainRawMidiIn() noexcept;
#endif
  // Main thread: pushes {"schema":1,"ppq":ppq,"playing":playing,"bpm":bpm} (the playhead and the host tempo) to the editor.
  void PushTransport(double ppq, bool playing, double bpm);
  // Main thread: exports the document (chordlab::exportMidi under mModelMutex, with its meter), writes it as a format 0 MIDI file under a unique, never-reused
  // name in the temporary directory at the host's tempo and pushes kMsgTagExportReady with the path, or
  // kMsgTagError. Nothing is rewritten or deleted here except exports older than ten minutes (see the
  // cleanup note in ChordLab.mm).
  void HandleExport();
  // Main thread: the same for one section (a kMsgTagExportSection payload {"schema":1,"id":n}), compiled
  // with compileSection (re-based to beat 0) and named after the key and the section; an unknown id or a
  // malformed message is a kMsgTagError.
  void HandleExportSection(std::string_view json);
  // Main thread: a kMsgTagExportClip payload {"schema":1,"lanes":["chords"|<trackId>,...]|"all","sectionId":<id>|null}
  // (parseClipExportRequest): exports those lanes (chordlab::exportClip under mModelMutex: format 0 for one lane,
  // format 1 for several), over the whole progression or one section, named after the key, the lane and the section
  // (clipExportLabel). A malformed message, an unknown track id or an unknown section id is a kMsgTagError, with
  // nothing written. Its "lineage" is checked as a command's: a stale request writes nothing and is answered with
  // PushSnapshot, then kMsgTagError (chordlab::bridge::kStaleExportError).
  void HandleExportClip(std::string_view json);
  // The host's last seen bpm, 120 before the first block or when unusable: the export's tempo and the
  // listener's (any thread).
  double HostBpm() const;
  // Main thread: the shared tail of the two exports: writes `bytes` (chordlab::exportMidi) under a unique name carrying
  // `label` ("C Ionian", "C Ionian-Verse"; sanitised), purges stale exports and pushes the path or an error.
  void WriteExport(const std::vector<uint8_t>& bytes, const std::string& label);
  // Main thread: pushes {"schema":1,"path":path} to the editor.
  void PushExportReady(const std::string& path);
  // A kMsgTagLink payload (follow a leader's lane, or stop following; plan I9, I12). Main thread, called only inline
  // from OnMessage, never from inside an OnMain hop, so it holds no Lifeline lock when it runs the hooks. Parsed
  // (parseLinkRequest; a failure is a kMsgTagError), its "lineage" read before mModelMutex and compared under it as
  // a command's, except that an absent one is refused (kMissingLinkLineageError); when it is current,
  // LinkEndpoint::follow / unfollow in that section, then the hooks with nothing held,
  // then the own republish. What follows (dirty, snapshot, error) is chordlab::bridge::linkOutcome; the fresh link
  // state is pushed after every parsed message.
  void HandleLink(std::string_view json);
  // Pushes linkStateJson(mLink->view()) as kMsgTagLinkState to an open editor, on the main thread (queued when called
  // elsewhere); the JSON is built inside the hop under mModelMutex (order: Lifeline, model, the registry's). A no-op
  // without an editor. Display only: nothing that plays depends on it.
  void PushLinkState();
  // A kMsgTagSuggestPresets payload (presets that follow D14, D15): the open Presets list asks which presets follow its
  // place. Main thread, inline from OnMessage. Its "lineage" is read before mModelMutex (readLineage); the request is
  // parsed (parseSuggestionRequest; a malformed one is logged and answered with nothing); under the lock the lineage is
  // compared (compareLineage): current or absent builds presetSuggestionsJson, stale staleSuggestionsJson, malformed or
  // failed nothing; then, the lock released and only while an editor is open, the text goes to the editor as
  // kMsgTagPresetSuggestions, which reaches Swift before the editor's send returns. An allocation failure or other
  // exception that propagates out of parsing or building sends nothing (an allocation failure inside the vendored JSON
  // library's noexcept destructor still terminates, the engine's documented limit). Read-only: no palette rebuild, no publish, no snapshot, no
  // dirty mark, no heard push, never an error message (the editor's load watch reads an error as a refused load).
  void HandleSuggestPresets(std::string_view json);
  // A kMsgTagChordAlternatives payload (try another chord D10, D13): the editor asks for the alternatives of one chord
  // event. Main thread, inline from OnMessage, exactly as HandleSuggestPresets: "lineage" read before mModelMutex; the
  // request parsed (parseAlternativesRequest; a malformed one is logged and answered with nothing); under the lock,
  // current or absent lineage builds chordAlternativesJson, stale staleAlternativesJson(request), malformed or failed
  // nothing; then, the lock released and only while an editor is open, the text goes to the editor as
  // kMsgTagAlternatives before the editor's send returns. An exception out of parsing or building sends nothing.
  // Read-only: no palette rebuild, no publish, no snapshot, no dirty mark, no heard push, never an error message.
  void HandleChordAlternatives(std::string_view json);

  static constexpr uint8_t kStateVersion = 2;   // 1 was the M0 spike payload; it is not migrated

  // The model and the editor size (iPlug2's IEditorDelegate fields) are read and written under mModelMutex
  // from the main thread and from the hosts' state threads; see the ownership note in ChordLab.mm.
  // ProcessBlock never touches any of them.
  mutable std::mutex mModelMutex;
  chordlab::DocumentStore mStore;
  chordlab::Palette mPalette;

  // Playback snapshots, the instance's own buffer. PublishSnapshotLocked (the producer, under mModelMutex) has
  // mLink->publishOwn run chordlab::fillSlot on the back slot of mSnapshots and publish it when anything changed;
  // ProcessBlock (the consumer, through mLinkSource.select) acquires the newest slot at the top of every block and
  // hands the scheduler a Snapshot pointing into it, which the triple buffer keeps unmodified until the next
  // acquire: exactly the lifetime adopt requires. The link buffer (mLink->linkBuffer()) works the same way with
  // the registry as its producer; see "Links" in ChordLab.mm. Every slot is preallocated, so the handoff never allocates, locks or blocks either thread.
  // The generation (mPublication.generation) moves only with the content, so the scheduler's rule "same
  // generation, same content" holds; followHost and midiThru travel in the slot outside the generation, so
  // a block always gates the progression it is playing (and its thru) with the flags that were saved with
  // it, and a flag-only change costs the scheduler nothing (publication.h). mPublication belongs to the
  // producer (under mModelMutex) and is never reset, not even by a state load.
  chordlab::TripleBuffer<chordlab::SnapshotSlot> mSnapshots;
  chordlab::Publication mPublication;
  // Audio thread only (ProcessBlock): which of the two buffers the scheduler plays, mSnapshots or the link buffer,
  // and the adopt that switches between them (LinkSource::select). No lock, no allocation.
  chordlab::LinkSource mLinkSource;

  // The scheduler belongs to the audio thread (process, reset, panic, and pushThru from HandleMidiIn);
  // pushPreview is its one other-thread entry and is called from the main thread only (OnMessage,
  // CloseWindow; the AU's CloseWindow may also run from an off-main destructor) and, VST3 only, by the link registry
  // when a leader forwards a preview of the lane this instance plays (its preview sink, given at the registration),
  // from that leader's OnMessage or CloseWindow on the same main thread: one producer. Declared before mLink, as
  // mPanicPending is: the registry may use both until the destructor's mLink.reset(). OnReset and panic requests are
  // flagged here and consumed at the top of ProcessBlock; under
  // VST3 and the APP a pending reset is consumed earlier, by the callback's first HandleMidiIn, when MIDI
  // arrives (bypassed or not). Under AU_API OnReset bumps mInputEpoch instead and DrainRawMidiIn applies the
  // reset in FIFO order (before the first message queued after it, or at the end of the drain).
  chordlab::Scheduler mScheduler;
  // Output capacity (listening design D16): iPlug2's VST3 output queue (IMidiQueue) is sized in
  // setupProcessing to the host's maxSamplesPerBlock rounded up to a 4 KiB page of 8-byte IMidiMsg, so at
  // least 512 entries (exactly 512 at a 512-sample host buffer; IPlugMidi.h's own DEFAULT_BLOCK_SIZE macro,
  // 512, not IPlugConstants.h's 1024, sizes it at construction), and it grows by realloc when full. Incoming
  // MIDI no longer reaches that queue on its own (ProcessMidiMsg overrides iPlug2's forwarding default):
  // thru notes are scheduler output and count against this capacity. The naive worst case of one block, 96 performed + 64
  // preview attacks + 64 thru + 64 retrigger offs + 128 owed releases + 128 flush releases = 544,
  // overstates it: releases are counted by the scheduler's dry run and attacks get only what is left. The
  // engine test "scheduler: a worst-case block fits the plug-in's output capacity" models one burst: over
  // the densest Feel progression with eight 8-pitch previews already sounding, one seek block stops them,
  // starts eight new ones on the same pitches and retriggers the full per-block thru allowance (kMaxThruPerBlock, 64) on those pitches. That
  // modelled burst (full per-block thru allowance, one preview replacement, progression) peaks at 320 events (more than
  // the old 256), and 512 covers it. It is not a bound on every block: a pathological run of queued preview
  // commands (up to 64, each replacing sounding previews) can ask for more, and is bounded by the writer's
  // incomplete-block path (attacks dropped, the block reported), not by this number.
  static constexpr std::size_t kMidiOutCapacity = 512;
  static_assert(kMidiOutCapacity >= chordlab::Scheduler::kCapacityForImmediateRelease,
                "every owed release must fit the block that owes it");
  std::array<chordlab::MidiOut, kMidiOutCapacity> mMidiOut{};
  static_assert(std::atomic<bool>::is_always_lock_free && std::atomic<double>::is_always_lock_free &&
                std::atomic<uint32_t>::is_always_lock_free && std::atomic<uint64_t>::is_always_lock_free,
                "the audio thread must never lock on these");
  std::atomic<bool> mResetPending{false};                      // VST3/APP: OnReset's signal; never set under AU_API
#if defined(AU_API)
  std::atomic<uint32_t> mInputEpoch{0};                        // bumped by OnReset, the AU's only reset signal; tags raw input so the drain skips what preceded a reset and applies it in order
  std::atomic<bool> mAUBypassed{false};                        // the bypass snapshot the property thread publishes with the epoch (OnReset); the producer reads it instead of iPlug2's plain bool
#endif
  std::atomic<double> mResetSampleRate{44100.0};
  std::atomic<bool> mPanicPending{false};                      // the editor's Panic; VST3: also set by the link registry (a leader's Panic, a broken link)
  std::atomic<uint32_t> mIncompleteBlocks{0};                  // blocks whose process() returned false
  uint32_t mReportedIncompleteBlocks = 0;                      // main thread: last value pushed to the UI

  // MIDI in (see "MIDI in" in ChordLab.mm). HandleMidiIn (the producer, always on the audio thread) pushes
  // every note and pedal event into mHeardRing stamped on mSampleClock, which ProcessBlock advances by
  // nFrames at the end of each block (a watermark: every stamp is at or before the published clock once its
  // block is done);
  // OnIdle (the consumer) drains it into mListener and pushes kMsgTagHeard when its visible outputs change.
  // ApplyReset pushes an in-band HeardEvent::Reset (same producer thread) after a host reset.
  chordlab::HeardRing mHeardRing;
  std::atomic<uint64_t> mSampleClock{0};                       // processed samples since construction
  std::atomic<bool> mBlockRefused{false};                      // a thru push was refused in the block being gathered
  std::atomic<bool> mBypassSeen{false};                        // MIDI arrived while bypassed: the thru notes are released after it
  uint32_t mDroppedHeard = 0;                                  // main thread: heard-ring overflows, plus raw MIDI ring overflows under AU
#if defined(AU_API)
  chordlab::RawMidiRing mRawMidiIn;                            // producer: the host's MIDIEvent thread; consumer: ProcessBlock
  std::atomic<uint32_t> mDroppedRaw{0};                        // overflows of mRawMidiIn; OnIdle folds them into droppedHeard
  uint32_t mAppliedEpoch = 0;                                  // render thread only: the last epoch whose reset the drain performed
#endif
  uint32_t mReportedDroppedHeard = 0;                          // main thread: last value pushed to the UI
  uint64_t mReportedLinkSerial = 0;                            // main thread: LinkSerial() when a link state was last pushed (OnUIOpen, OnIdle, HandleLink, a snapshot request)
  chordlab::Listener mListener;                                // main thread only (it may allocate)
  std::chrono::steady_clock::time_point mLastHeardTick{};      // main thread: the last mListener.advance
  static constexpr std::chrono::milliseconds kHeardInterval{67};   // key evaluation and heard pushes, at most ~15 Hz

  // The playhead. ProcessBlock stores the block's host position and whether the progression plays; OnIdle
  // pushes them, with the host tempo, as kMsgTagTransport at most every kTransportPushInterval, and only when one of them changed (the tempo by 0.01 bpm or more).
  std::atomic<double> mTransportPpq{0.0};
  std::atomic<bool> mTransportPlaying{false};
  // The host tempo as ProcessBlock last saw it, for the MIDI export and the listener; 120 until the first block.
  std::atomic<double> mHostBpm{120.0};
  std::string mLastExportPath;                                 // main thread: the path the UI was last given
  // The clipboard token of this instance's document lineage (tracks design D21): a UUID made in the constructor and
  // made anew by every UnserializeState that replaces the document (track ids mean nothing across that), handed to
  // every editor's view controller in OpenWindow and to an open one by PushSnapshot, so a chord copy pasted back
  // into the same lineage keeps its track ids even after the editor window was closed and reopened, and one made
  // before a state load pastes as foreign. It is also every command's lineage: OnMessage applies no kMsgTagCommand
  // whose "lineage" differs from it (tracks plan Task 24a, see "Ownership and threads" in ChordLab.mm).
  // Guarded by mModelMutex (UnserializeState may run off the main thread).
  std::string mClipboardToken;
  std::vector<std::string> mExportPaths;                       // main thread: this instance's exports, for the destructor's cleanup
  uint32_t mExportCounter = 0;                                 // main thread: part of every export's unique name
  static constexpr std::chrono::milliseconds kTransportPushInterval{67};   // at most ~15 Hz
  std::chrono::steady_clock::time_point mLastTransportPush{};               // main thread
  double mPushedPpq = std::numeric_limits<double>::quiet_NaN();              // main thread; NaN: nothing pushed yet
  bool mPushedPlaying = false;                                              // main thread
  double mPushedBpm = std::numeric_limits<double>::quiet_NaN();               // main thread; NaN: nothing pushed yet
  int mOpenPreviewId = -1;                                     // main thread: Start without a Stop yet, here or forwarded

  // Whether an editor is attached: set at the end of OpenWindow, cleared in CloseWindow (both main
  // thread). Any thread may read it; mViewController itself is only touched on the main thread.
  std::atomic<bool> mEditorOpen{false};
#if defined(AU_API)
  // Main thread, AU only: the container OpenWindow returned (ChordLabAUHostView) while it is armed; the host
  // owns it, CloseWindow disarms it and forgets it.
  void* mAUHostView = nullptr;
#endif

  // Shared with the main-thread hops OnMain queues and with the republish hook other instances hold
  // (chordlab::guardedHook). A hop or a hook runs under `mutex` and does nothing once `alive` is false; the
  // destructor retires it (chordlab::retire: `alive` false under the same mutex), so it waits for a hop or hook
  // that is running and makes later ones no-ops. Lock order: Lifeline::mutex, then mModelMutex, then the
  // registry's mutex (see ChordLab.mm).
  using Lifeline = chordlab::Lifeline;
  std::shared_ptr<Lifeline> mLifeline = std::make_shared<Lifeline>();

  // Linking (per-track instruments plan I4 to I7, I15; "Links" in ChordLab.mm). Declared after mModelMutex, mStore,
  // mSnapshots, mPublication and mLifeline, so destroyed before them; the destructor resets mLink explicitly anyway,
  // after retiring mLifeline.
  // Whether this instance links (plan I15): only the VST3 joins the process's shared registry, where other
  // instances can see it. The one format conditional of linking: the constructor picks the registry by it,
  // UnserializeState drops a loaded follow when it is false (chordlab::bridge::adoptableState: a follow that can never
  // bind would leave the instance playing an empty link buffer), and HandleLink applies no link message when it is
  // false (chordlab::bridge::linkApplies / linkOutcome).
#if defined(VST3_API)
  static constexpr bool kLinks = true;
#else
  static constexpr bool kLinks = false;
#endif
  // Not VST3 only: the registry of this instance alone, made in the constructor before mLink and destroyed after it
  // (declared first); no other instance can see it, so the AU and the app run the same code and never link. Null
  // under VST3, which joins chordlab::LinkRegistry::shared(). Touched by the constructor and the destructor only.
  std::unique_ptr<chordlab::LinkRegistry> mPrivateRegistry;
  // The instance's link endpoint: its registration, document id, lane uids, link buffer and feed. Made in the
  // constructor (under mModelMutex, before the first publish) and non-null from then until the destructor's
  // mLink.reset(), which ends that guarantee (after retiring mLifeline; PushLinkState and OfferPreview check it,
  // OnIdle never reads it: LinkSerial). Every call is made under mModelMutex (main thread, the host's state thread),
  // except following() and linkBuffer(), the audio thread's (ProcessBlock). VST3: its registration holds the preview
  // sink (&mScheduler, &mPanicPending, declared above, so they outlive it).
  std::unique_ptr<chordlab::LinkEndpoint> mLink;
};
