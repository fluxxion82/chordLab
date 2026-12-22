#ifndef ChordLab_Shared_h
#define ChordLab_Shared_h

// Shared between C++ (ObjC++) and Swift via the bridging header.
// `static`: a plain `const` C global has external linkage, and Swift emits a definition of a bridged
// constant in every Swift object file that uses it, so two Swift files referencing the same constant
// fail to link with a duplicate symbol. `static const` gives each translation unit its own copy.

static const int kNumPresets = 1;

static const NSInteger kParamGain = 0;   // placeholder parameter from the scaffold; unused but still declared and saved
static const NSInteger kNumParams = 1;

static const NSInteger kNoCtrlTag = -1;

// Message tags of the UI <-> plugin bridge. Every payload is UTF-8 JSON in the engine's wire format
// (engine/include/chordlab/json_api.h): commands and snapshots carry "schema":1.
// UI -> plugin
static const NSInteger kMsgTagCommand = 10;          // payload: one command, {"schema":1,"cmd":"...",...,"lineage":"<token>"}; the editor stamps every command with its document lineage (the clipboard token), and a lineage that is not the shell's current token applies nothing and is answered with the current snapshot (bridge/command_lineage.h); a command without lineage is applied unchecked
static const NSInteger kMsgTagRequestSnapshot = 11;  // no payload: asks for a fresh snapshot (and the heard and link states)
static const NSInteger kMsgTagPreview = 12;          // payload: {"schema":1,"id":n,"on":true|false,"velocity":100,"pitches":[..]} (<= 8) or {"schema":1,"id":n,"extend":true}
static const NSInteger kMsgTagPanic = 13;            // no payload: silence everything on the next audio block
static const NSInteger kMsgTagExport = 14;           // no payload: write the progression as a .mid file; answered by kMsgTagExportReady or kMsgTagError
static const NSInteger kMsgTagExportSection = 15;    // payload: {"schema":1,"id":<sectionId>}: write that section alone as a .mid file; same answers
static const NSInteger kMsgTagClearHeard = 16;       // no payload: forget what the listener heard (the chip's x); answered by kMsgTagHeard
static const NSInteger kMsgTagExportClip = 17;       // payload: {"schema":1,"lanes":["chords"|<trackId>,...]|"all","sectionId":<id>|null}: write those lanes (the whole progression, or one section) as a .mid file, format 0 for one lane, format 1 for several; answered by kMsgTagExportReady or kMsgTagError; carries "lineage" like a command: a stale one writes nothing and is answered with the current snapshot, then kMsgTagError "The project was reloaded; drag again"
static const NSInteger kMsgTagLink = 18;             // payload: {"schema":1,"op":"follow","leader":"<id>","lane":"chords"|"<lane uid>","leaderLineage":"<leader token>","lineage":"<own token>"} or {"schema":1,"op":"unfollow","lineage":"<own token>"} (bridge/link_request.h); "lineage" is checked as a command's (a stale one applies nothing and is answered with the current snapshot); every handled one is answered with kMsgTagLinkState, a refused follow with nothing else; VST3 only links (the AU and the app see no other instance)
static const NSInteger kMsgTagSuggestPresets = 19;   // payload: {"schema":1,"request":n,"place":"end"|"before"|"after"|"replace","sectionId":<id>(absent or null for end),"lineage":"<token>"} (json_api.h parseSuggestionRequest): read-only, answered inline on the main thread by kMsgTagPresetSuggestions, or by nothing (a malformed request or lineage, no editor); never by a snapshot or an error; a stale lineage is answered with the stale result
static const NSInteger kMsgTagChordAlternatives = 28; // payload: {"schema":1,"request":n,"eventId":<id>,"lineage":"<token>"} (json_api.h parseAlternativesRequest): read-only, answered inline on the main thread by kMsgTagAlternatives, or by nothing (a malformed request or lineage, no editor); never by a snapshot, an error or a dirty mark; a stale lineage is answered with the stale result (the 10–19 range is full, hence 28)
// plugin -> UI
static const NSInteger kMsgTagSnapshot = 20;         // payload: snapshotJson (document + palette)
static const NSInteger kMsgTagError = 21;            // payload: {"schema":1,"error":"..."} for a rejected command or preview, or a failed export
static const NSInteger kMsgTagStatus = 22;           // payload: {"schema":1,"incompleteBlocks":n,"droppedHeard":n} (debug aid: scheduler blocks, heard-ring overflows, plus raw MIDI ring overflows under AU)
static const NSInteger kMsgTagTransport = 23;        // payload: {"schema":1,"ppq":<beats>,"playing":true|false,"bpm":<tempo>}, ~15 Hz while it changes
static const NSInteger kMsgTagExportReady = 24;      // payload: {"schema":1,"path":"/.../ChordLab/ChordLab-<label>-<stamp>-<pid>-<counter>-<uuid8>.mid"} (see ChordLab.mm, "MIDI export files")
static const NSInteger kMsgTagHeard = 25;            // payload: heardJson ({"schema":1,"active":..,"held":[..],"chord":..,"key":..}); "active":false hides the Heard group
static const NSInteger kMsgTagLinkState = 26;        // payload: linkStateJson (json_api.h: {"schema":1,"self":..,"following":..,"leaders":[..],"routed":[..]}); on OnUIOpen, after every handled kMsgTagLink, and from OnIdle when the registry's serial moved; display only
static const NSInteger kMsgTagPresetSuggestions = 27; // payload: presetSuggestionsJson or staleSuggestionsJson (json_api.h): the answer to one kMsgTagSuggestPresets, sent before its send returns; display only, no snapshot, no error
static const NSInteger kMsgTagAlternatives = 29;     // payload: chordAlternativesJson or staleAlternativesJson (json_api.h): the answer to one kMsgTagChordAlternatives, sent before its send returns; display only, no snapshot, no error

#endif /* ChordLab_Shared_h */
