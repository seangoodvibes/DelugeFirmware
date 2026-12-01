# Parameter unit tests

`ParameterTests` compiles the production `ParamManager`, concrete parameter
collections, `AutoParam`, parameter vectors, value and control-value classes,
deserializers, containers, and sorter from `src/deluge`, and runs them with the
same CppUTest `TEST_GROUP` / `TEST` fixtures and assertions as the existing unit
tests. No parameter, manager or collection algorithm is copied into the tests.

- `../parameter_value_tests.cpp` runs in the existing `UnitTests` binary. It tests
  the production value classes, offset widths, rebinding, saturation and interpolation.
- `param_manager_tests.cpp` covers manager ownership: one shared main allocation with
  correct concrete-type alignment and non-overlapping collections; destruction of populated
  collections, including automation nodes and patch destination tables; setup replacement,
  MIDI setup and preservation of separately allocated expression parameters; independent
  cloning, shallow-copy repair with `beenCloned` and cloning without automation; ownership
  transfer, existing destination collections, both expression-transfer policies and
  self-transfer; and failures allocating the main block or expression block, preserving
  existing ownership and cleaning up partial work.
- `auto_param_tests.cpp` and `midi_param_tests.cpp` test the production AutoParamData
  node operations, attribute serialization/deserialization, cloning, automation
  deletion/recreation, undo/redo state capture and exchange (including saturated clip
  adjustments) and live interpolation-context preservation, undoable-trim replacement
  preparation, and MIDI parameter insertion/deletion, binding, and detachment before an
  output is destroyed.
- `param_render_values_tests.cpp` runs the production render-value cache over AutoParamData: first
  reads, reuse until a value changes, clip-value and baseline edits after the values are resolved,
  automated reads, playback updates which skip a refresh, and a clone resolving from its own layers.
  Every read goes through `ParamRenderValues`, so a stale resolved array fails.
- `track_link_tests.cpp` runs the production Track Link setter over a real `Song` with three
  clips of one synth output and the sound's backed-up managers. Edits record into the production
  action logger, which undoes and redoes them as its undo and redo do, without redrawing or
  navigating. It checks that a linked edit creates a route in every clip, or in none when a clip
  has no free slot, while clearing needs no slot; that an unchanged shared value restores a route
  a clip lacks; that undo leaves no empty routes in backups; that each undo and redo restores the
  polarities its deletion left; and that a control of a route its clip lacks leaves it to the
  linked edit. The clips, output, actions and consequences are the production classes, as are the
  sound's shared values and the reading of a song's baselines in `mod_controllable_audio_presets.cpp`. The sound's audio processing uses
  NEON, which CI's x86 host lacks, and `song.cpp`, `instrument_clip.cpp`, `note_row.cpp`, `kit.cpp`
  and `sound_drum.cpp` don't build for a 64-bit host either, so `mocks/track_link_firmware.cpp`
  gives the song and sound only their members' defaults, and kit rows and note rows aren't covered. `mocks/firmware_services.cpp` stands in for
  the UI, playback, MIDI and file services those classes reach: the few the tests reach answer as
  with no UI shown and nothing playing, and every other one fails if called. A test recording
  automation live sets the playback clock's tick and has the song play its clips
  (`mocks/sound_services.h`) for the length of the recording. The automation editor itself isn't
  built; its region writes go through the production `ParamCollection::setRegionValue()`, which
  the tests call as the editor does. Neither is `sound.cpp`, so a sound template's check that its routes fit in
  every linked clip is tested through the production `Output::linkedRoutesFit()` it calls, and a MIDI clip's
  loading of a CC through `MIDIParamCollection::readLayeredParam()`, which `instrument_clip.cpp` calls. The
  test clips have a loop length of 32 ticks, which `Clip` leaves to whatever creates it.
  `mocks/ui_objects.cpp` gives the UI, session and MIDI follow objects, which the logger compares
  by address, placeholders nothing reads.
- `parameter_io_tests.cpp` compiles the production JSON/XML deserializers and shared
  parameter-table reader. It checks full-width IDs, empty tables, unknown fields,
  and preservation of subsequent fields. Only the file byte transport is mocked.
- The lazy-vector cases from `tests/32bit_unit_tests/container/` also run in
  `ParameterTests`, using the same source as `SmallPointerTests`. They cover curve
  ownership and preservation of the clip-binding tag.

Host adapters replace memory allocation, file bytes and external playback/UI services.
The allocator tracks live blocks and frees, rejects interior/duplicate frees,
and supports allocation-failure injection. The target's own runner installs a CppUTest
plugin which checks for leaked firmware allocations after **every** test.
Unexpected playback/UI calls fail instead of silently succeeding.

The host defines `AudioEngine::bypassCulling` because the real `ResizeableArray`
writes it under allocation pressure; its firmware definition lives in
`voice_culling.cpp`, beside the audio engine, which is not linked into this test target.
This is storage for an external dependency, not a replacement for the container logic.

Unrelated firmware entry points are discarded by the linker, while virtual
collection methods remain linked. The mocks supply their external dependencies.
The allocator deliberately declines in-place growth and shrinking; these tests
do not validate firmware allocator size classes, voice stealing, or playback/UI
behavior.

Value tests exercise full-width detachment/rebinding
and MIDI backup destruction with the real storage classes.

These cases do not simulate physical encoder input, whole UI transactions or menu reset
commands. Changing a ClipParamValue directly tests that value object's behavior,
not those callers. Parser and attribute IO tests do not exercise whole-song loading or physical SD IO.

The trim regression cases call the production replacement-vector preparation used
by `AutoParam::trimToLength()`, then exercise real vector ownership and undo/redo
state exchange. They do not instantiate the UI action logger or a clip-length UI.

The save/reload regression cases exercise the production supplemental relative
serializer and reader with positive and negative overshoot, retained timeline
limits, and saturated cloning. Preset rebasing tests preserve another clip's
hidden overshoot and leave unrelated owners untouched. Tempo tests exercise the
clock-value boundary and the production undo transaction, including coalesced
edits and redo with an automation curve. Whole-song UI save/reset/stop routing is
validated separately in delugemu; these unit tests do not emulate those UIs.

Preset-save tests also verify that the scoped snapshot retains the actual
serialized value while automation advances and does not alter the baseline
itself. The production patch-cable writer records a route's strength as rendering plays it, and
a depth route of a route without strength at zero; `param.cpp` supplies parameter names, and
`mocks/firmware.cpp` names each source by its number, which reads back as the same source, as
source names are in `util/functions.cpp`, which needs the firmware's file system and display. A
song's route controlling the depth of a missing route is written and read back through the
production JSON writer and reader, with every other cable slot used too. Bound-data tests round-trip relative data through the production cloning
algorithm with independently bound scalars. MIDI tests exercise real entry/vector
loading and relocation, and the control tests also check a real PatchCable.
The production JSON writer writes MIDI CCs, keeping its bytes instead of a file, and the
production JSON reader then reads each CC's layered string back. Song loading's JSON reading
of `midiParams` is not covered; it doesn't enter the JSON objects, which predates this format.

`parameter_control_value_tests.cpp` compiles the production control-value reader
and scalar-edit operation. It verifies distinct preset/clip/live reads, scalar
reads with no AutoParam, unchanged curve storage and interpolation state after
editing, saturation, and patch-cable behavior. MIDI tests call the production
sparse-vector control reader, including absent CCs without materialization.
The tempo setup regression preserves the saved scalar and nodes while reconciling
the live value from the timer. These tests don't mock ParamCollection; the action logger, playback and UI are only
fail-on-call stubs, so full dispatcher/caller behavior is exercised separately in delugemu.

C++ compile-time assertions verify that the internal scalar/curve helpers and
mutable node storage are inaccessible to ordinary callers. These checks supplement the
production-code value tests.

AutoParam privately owns the AutoParamData implementation. Standalone data fixtures
can prepare interpolation/undo inputs without mutable access to a live AutoParam's
storage. Compile-time checks cover mutable-base conversion and node access.
There is no test-only friend, alternate implementation, or access-check script.

## Running

Use a compiler supporting C++23 and the repository's normal host test setup:

```sh
cmake -S tests -B build/tests -G Ninja
cmake --build build/tests --target UnitTests ParameterTests
ctest --test-dir build/tests -R '^(UnitTests|ParameterTests)$' --output-on-failure
```

Run a specific group directly with the standard CppUTest arguments, for example
`build/tests/unit/parameters/ParameterTests -g AutoParamTests -v` or
`build/tests/unit/UnitTests -g ParameterValueTests -v`. The x86 PR workflow builds
and runs both binaries through CTest.

For AddressSanitizer and UndefinedBehaviorSanitizer, use a separate build directory:

```sh
cmake -S tests -B build/parameter-sanitizers -G Ninja \
  -DCMAKE_C_FLAGS='-fsanitize=address,undefined -fno-omit-frame-pointer' \
  -DCMAKE_CXX_FLAGS='-fsanitize=address,undefined -fno-omit-frame-pointer' \
  -DCMAKE_EXE_LINKER_FLAGS='-fsanitize=address,undefined'
cmake --build build/parameter-sanitizers --target ParameterTests
ASAN_OPTIONS=detect_leaks=1 UBSAN_OPTIONS=halt_on_error=1 \
  ctest --test-dir build/parameter-sanitizers -R '^ParameterTests$' --output-on-failure
```

The top-level test configuration selects 32-bit builds on Linux and native builds
on macOS; Linux therefore also needs the usual multilib toolchain and sanitizer libraries.
