# chordlab engine

The plugin's theory, document and playback core: a static library with no UI and no host dependency,
exercised by a doctest suite.

## Layout

```
include/chordlab/   public headers, one per module (pitch, scale, chord, symbol, function, applied,
                    harmony, tension, relations, suggest, relatedness, presets, voicing, palette, document, compiler,
                    note_event, limits, scheduler, triple_buffer, publication, smf, json_api)
src/                the matching implementations
tests/              doctest suite (tests/doctest.h is the vendored framework), one file per module plus
                    test_fixtures.cpp (golden JSON) and test_json_robustness.cpp (mutation fuzz);
                    tests/rt_alloc/ is a second executable that counts allocations (see below)
tests/fixtures/     golden snapshot/state/link-state JSON the readers and writers are compared against byte for byte
fixtures/           golden files the tests compare against (cmaj-1bar.mid)
tools/              developer tools built alongside the library but not run by ctest (see Tools)
third_party/        vendored headers; see third_party/README.md for provenance and hashes
build/              CMake output, ignored by git
```

## Build and test

```
cmake -S engine -B engine/build && cmake --build engine/build && ctest --test-dir engine/build
```

That runs two executables, `engine_tests` (the suite) and `engine_rt_alloc_test` (below); either can be run
directly, e.g. `timeout 300 engine/build/engine_tests`. C++17, `-Wall -Wextra -Wpedantic`, zero warnings
expected. Both must report `0 failed`.

## Tools

`suggest_tune` (`tools/suggest_tune.cpp`, target of the same name) is the grid search behind the weights
frozen in `src/suggest.cpp`: it mirrors `suggestNext`'s scoring with the weights as variables, walks a
grid around the frozen values and reports, per point, the smallest margin by which the Pop expectations
pinned in `tests/test_suggest.cpp` hold; run it after changing the formula or the expectations.

## JSON surface

`json_api.h` is the one description of what crosses the bridge to the UI, and the only place the field
lists live: the snapshot (`snapshotJson`: the keys, the events with symbol, numeral, function, tension,
the voicing `compile` gives them and the "why" of each against the chord before it, the palette cells,
the sections, the live selection, the next-chord suggestions, `homeTriads`, the project key's seven
diatonic triads in the palette cells' shape while another key is browsed, empty otherwise, and the chord
relations: `relationMode`, `relationReference` and each sized cell's `relation` score and
`relationText` against it, from `relatedness.h`, `presets`, the progression library of `presets.h`
with each record's numerals and whether it fits the project key, and `applied`, the browsed key's
applied chords of `applied.h` in the palette cells' shape plus `label` and `target`), the commands (`applyCommandJson`: keys
and browsing, chord edits, voicing and the voice-leading mode, sections, selection, the relation mode, loading
a preset, undo/redo) and the
persisted state (`stateJson` / `loadStateJson`). The rules behind the "why" sentence, the validation of
each command and the defaults a loader applies are in that header's doc blocks and are not repeated
here; `tests/test_json_api.cpp` pins every field. The schema number is 1 and stays 1 while fields are
only added: a reader ignores what it does not know and `loadStateJson` defaults what an older state
lacks.

## Error handling

Three mechanisms, chosen by who can get it wrong:

- **Status returns for expected failures.** Input from outside the process, or a resource that may be
  missing, is reported, never thrown: `applyCommandJson` / `loadStateJson` return false with a message and
  leave the store untouched; `appendChord` returns `kNoEventId` when the document is full or the ids
  are exhausted, `appendProgression` / `replaceProgression` return false for the cases
  `progressionRefusal` names, and `addSection` returns `kNoSectionId` for an index that is not a chord position or
  already starts a section (through JSON that index is a no-op and only exhausted ids are refused); the track and
  note edits and every chord timing edit (which carry the notes, tracks design D3) report a refusal through a
  trailing `std::string* refusal`, a non-empty reason with the failure value (a chord timing edit words a track-limit refusal in chord terms, such
  as "That change would leave more than 8 track notes sounding at once"; the track and note edits and state loads
  keep the validator's text, such as "At most 8 track notes can sound at once"), an empty one for a mere no-op, and JSON reports it as
  `"<command>" refused: <reason>`;
  `writeSmf0` returns an empty vector and `writeFile` false; `pushPreview` returns false
  on a full queue and `process` returns false for a block it could not complete.
- **Assertions for programmer preconditions.** A `Chord` with a null type, a `Key` with a bad letter, a
  `Mode` outside the enum, an unsorted `Snapshot`: these are contract violations, checked with `assert`
  in debug builds and documented on each function. They are not validated at runtime in release.
- **Exceptions only in allocating, non-real-time work.** `chordType(id)` throws `std::out_of_range`
  for an unknown id; the JSON readers are `noexcept`, catch everything (including allocation failure)
  and report `"internal error"` with the store unchanged; `DocumentStore` mutations give the strong
  exception guarantee (see the class comment in `document.h`). Nothing on the audio-thread path throws.

## Real-time rules

What may run on the audio thread is exactly the `Scheduler` surface: `process`, `reset`, `adopt`,
`panic`, `ownersOf`, `sounding`, `pushThru`, `releaseThru`, `dropThru`, plus the consumer side of
`TripleBuffer` (`acquire`, `current`, `currentGeneration`), the producer side of `HeardRing` (`push`;
`pop` and `takeOverflow` are the consumer side, on the main thread), both sides of `RawMidiRing` as the
Audio Unit uses it (`push` on the host's MIDI delivery thread, which is also not allowed to allocate;
`pop`, `takeOverflow` and `drainRawMidi` on the audio thread) and the MIDI adapters `heardEventOf` and
`thruEventOf` (`midi_in.h`). The `Listener` is main-thread only and may allocate: it is fed from the
ring, never from the audio thread. After construction none of these allocates, throws, locks or logs; the
scheduler's only headers are `limits.h` and `note_event.h` plus `<array>`, `<atomic>`, `<cstddef>`,
`<cstdint>`; `triple_buffer.h` adds `<type_traits>` and `spsc_ring.h` (`HeardRing`, `RawMidiRing`)
nothing beyond those; `midi_in.h` also pulls in the main-thread `listener.h`, whose `<vector>` and
`<string>` (via `identify.h`, `pitch.h`) are used only off the audio thread. `engine_rt_alloc_test`
checks it from the outside: a separate process whose global `operator new`/`delete` are replaced by
counting versions runs the scheduler through ten thousand
random blocks (starts, stops, seeks, tempo changes, previews, panics, resets, adopts) and both sides of
the triple buffer, and the raw MIDI ring through pushes, refused pushes, `takeOverflow` and
`drainRawMidi`, and asserts zero intercepted C++ allocations on the exercised paths. It cannot see a
direct `malloc` or a path the random walk never reaches, so it is evidence, not a proof.

Everything else (`DocumentStore`, `compile`, the palette and symbols, `json_api`, `smf`) is ordinary
allocating code for the UI/message thread. The hand-over is a `Snapshot`: `compilePlayback`, called by
`fillSlot`, produces the `NoteEvent` array off the audio thread, and the caller keeps it alive and
unchanged from `adopt` until the next `adopt`, which never reads it (see `Snapshot` in `scheduler.h`).
`kMaxChords` (`document.h`) bounds the chords to the chord budget `kMaxChordEvents` (4096), and the track
caps add at most `kMaxTracks` × `kMaxNotesPerTrack` × 2 = 4 × 1024 × 2 events, so a snapshot always fits
`kMaxSnapshotEvents` (12288, `limits.h`). `TripleBuffer<T>`
(`triple_buffer.h`) is the handoff that satisfies that lifetime rule without a lock: the producer fills
and publishes preallocated slots, the consumer acquires the latest one per block, and the slot it holds
is never written until its next acquire. `publication.h` is the producer's half as the plug-in uses it:
`SnapshotSlot` (the compiled content plus `followHost`, the plug-in's transport gate, and `midiThru`,
which travel with the progression they belong to) and `fillSlot`, which compiles, compares with the last
publication and fills a slot only when something changed, bumping the generation for content and keeping
it for a flag-only change.

## Threading contract

- `scheduler.h`, "Real time" paragraph: which calls belong to the audio thread, that `pushPreview` may
  come from one other thread (SPSC queue), and when `reset` / `adopt` may be called from elsewhere.
- `document.h`, `DocumentStore` class comment: single-threaded, strong exception guarantee, what is
  undoable and what is live state.
- `json_api.h`, "Robustness of the two readers": transactional parsing, the size and depth guards, and
  that additive snapshot fields do not bump the schema.
- `triple_buffer.h`, class comment: one producer thread and one consumer thread, which slot each owns,
  coalescing, and that an acquired slot stays unmodified until the consumer's next acquire.
