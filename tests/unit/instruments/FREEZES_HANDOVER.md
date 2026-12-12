# Handover: finding `FREEZE_WITH_ERROR` scenarios with the instrument tests

## Goal

Use the firmware-on-host test harness (`../firmware`, `InstrumentTests`) to find user gestures which make the firmware
stop with `FREEZE_WITH_ERROR()`, writing integration tests in the style of the automation view's
(`automation_view_tests.cpp`).

## Status

- Four defects found, each with a minimal reproduction and a test of the correct behaviour, ignored until fixed.
- A seeded random-gesture test runs in CI and passes (400 seeds, ~0.2 s).
- A tool searches more seeds and shrinks a failing sequence.
- The firmware (`src/`) is **unchanged**. Nothing is committed.
- Full build and CTest pass: 24/24 suites; `InstrumentTests` 137 ran, 4 ignored.

## How a freeze shows in the harness

`FREEZE_WITH_ERROR(code)` calls `freezeWithError()`, which the tests' display (`../firmware/host_services.cpp`) turns
into a test failure naming the code, then `abort()`. So a freeze **ends the whole run**: that is why the freeze tests
are `IGNORE_TEST`, and why searches run each batch in its own process. `ALPHA_OR_BETA_VERSION` defaults to 1 and
`NDEBUG` isn't defined, so the alpha-only checks and the node sequentiality checks are both on.

## Findings

All four are in automation (`src/deluge/modulation/automation/auto_param.cpp`), reached through the automation view
and the clip view. Seeds 1–6000 of the random test found only these.

### 1. E433: a held note's region on a row longer than its clip

- **Reproduce:** synth clip, clip view. Hold an audition pad and turn the horizontal encoder once (the row becomes a
  step longer than the clip). Hold a note on that row and turn a gold knob on a global parameter (mode 3, delay).
- **Cause:** `InstrumentClipView` sets the mod region from `InstrumentClip::getDistanceToNextNote()`, measured round
  the *row's* longer loop. The edit goes to the *clip's* automation (global parameter), which loops at the clip's
  length. `AutoParam::setValueForRegion()` rejects a region starting past the loop but never limits its length, so
  `homogenizeRegion()` wraps the region onto itself and the nodes end up out of order.
- **Fix tried (temporary, reverted):** clamp `length` to `effectiveLength` in `setValueForRegion()`. The test passed.
  The clamped region covers the whole clip, so the turn sets the clip's value rather than automating; the test accepts
  either, checking only that the value changed and the nodes are in place.
- **Test:** `FreezeTests.AKnobTurnedOnANoteOfARowLongerThanItsClipSetsItsValueInOrder`

### 2. iiii: recording a knob just after shortening a playing clip past its playhead

- **Reproduce:** record armed, playing, a clip with no notes or automation (it schedules no tick until its loop end).
  Shorten it to before the playhead, then turn a gold knob before the next tick is actioned.
- **Cause:** `Clip::getLivePos()` is `lastProcessedPos` plus the ticks since the last actioned tick, and doesn't wrap
  forward. Until the next tick, it's past the new end. `AutoParam::setValueForLiveInput()` clears 0.2 s from there via
  `homogenizeRegion()`, which leaves nodes at or past the length: `iiii`.
- **On the device:** the turn must come within about a tick of the shortening, so it's timing-dependent but reachable.
  Undoing a doubling while playing past the original length is a variant (seed 2168).
- **Fix tried (temporary, reverted):** wrap `livePos` into the loop in `setValueForLiveInput()`. The test passed. Wrapping
  in `Clip::getLivePos()` may be the better place; not explored.
- **Test:** `FreezeTests.AKnobRecordedJustAfterAPlayingClipIsShortenedPastThePlayheadRecordsWithinTheClip`

### 3. Paste on a page past the clip's end, then iiii

- **Reproduce:** a row longer than the clip lets the automation editor scroll to a page starting past the clip's end
  (scrolling follows the longest row). Copy automation, scroll there, paste. The next pad press anywhere freezes.
- **Cause:** `AutoParam::paste()` inserts a node at `startPos - 1` to keep the value before the paste. With `startPos`
  past the loop, that node is past the end. A related edge: its end fix-up uses `wrappedEndPos + 1`, commented as
  "always within the sequence length", which is false when the paste ends one tick before the loop end (not
  reproduced).
- **Fix tried (temporary, reverted):** return from `paste()` when `startPos >= effectiveLength`. The test passed.
- **Test:** `FreezeTests.PastingOnAPagePastTheClipsEndLeavesItsAutomationWithinTheClip`

### 4. Division by zero when shortening (not a freeze on the device)

- **Reproduce:** synth LPF, 192 ticks: long press (0,1)→(6,1); shift automation left; zoom out; shift left again; zoom
  back in; shorten one step.
- **Cause:** `AutoParam::trimToLength()` keeps the value at 0 by reading it with `getOffsetAtPos(0, ...)`, but the model
  stack already has the new length while the nodes past it still exist. Interpolating from a node at the new end round
  to the first gives a duration of 0, so `interpolateAutomationOffset()` divides by zero.
- **Effect:** SIGFPE on the host. On the device ARM's division helper doesn't trap, so it's a wrong value at the clip's
  start.
- **Fix:** not tried. It needs the clip's old length, which `trimToLength()` doesn't receive (`Clip::lengthChanged()`
  has it).
- **Test:** `FreezeTests.ShorteningAClipWhoseAutomationWasShiftedKeepsItsValueAtTheStart`. Its expectation (value at the
  start kept) is from the code's own comment and is unverified against a fix.

## What was built

All under `tests/unit/instruments/`:

| File | What |
| --- | --- |
| `freeze_tests.cpp` (new) | `TEST_GROUP(FreezeTests)`: the four ignored tests; `RandomGesturesLeaveAutomationInPlace`; the `Gestures` class which generates, replays and performs gestures |
| `automation_view.h` (new) | Helpers moved unchanged out of `automation_view_tests.cpp` (`press`, `tap`, `scroll`, `zoom`, `undo`, `ParamEditor`, `Playback`, ...), functions made `inline`. Adds `nodesMisplacedIn()` and `ParamEditor::nodesMisplaced()` |
| `automation_view_tests.cpp` | Helpers removed, header included; no test changed |
| `CMakeLists.txt` | Adds `freeze_tests.cpp` |
| `gestures.py` (new) | `search FIRST LAST` and `shrink FILE` |
| `README.md` | New "Freezes" section |

### The random-gesture test

- Each gesture is a line of text (`tap 3 6`, `cvRowLength 5 1`, `advance 21340`, ...), the first line a setup:
  `setup LANE LENGTH SHIFT NUDGE CLEAR`. Lanes: 0 synth LPF, 1 synth route, 2 kit row LPF, 3 kit LPF, 4 MIDI CC 74,
  5 arrangement LPF, 6 audio clip LPF.
- A gesture of the view not showing is skipped, so a shrunk sequence stays one a user could perform.
- After every gesture, the edited parameter's nodes must be strictly ascending within the loop. This catches silent
  corruption (finding 3) before it freezes.
- Environment: `DELUGE_GESTURES_SEED`, `_COUNT`, `_STEPS`, `_DUMP` (file), `_REPLAY` (file), `_TRACE`.
- Default 400 seeds. Seed 449 is the first failure (finding 4), so raising the default needs that bug fixed first.

## How to build and run

Needs 32-bit multilib (the harness builds `-m32` on Linux), as CI installs:

```sh
sudo apt-get install -y gcc-14 g++-14 gcc-14-multilib g++-14-multilib ninja-build
CC=gcc-14 CXX=g++-14 cmake -B build -S tests -G Ninja
cmake --build build --target InstrumentTests   # first build ~30 min on 2 cores

build/unit/instruments/InstrumentTests -g FreezeTests                     # CI: random test only
build/unit/instruments/InstrumentTests -ri -t FreezeTests.<name>          # one ignored test (aborts)
tests/unit/instruments/gestures.py search 401 5000                       # writes gestures-SEED.txt
tests/unit/instruments/gestures.py shrink gestures-1073.txt
DELUGE_GESTURES_REPLAY=seq.txt DELUGE_GESTURES_TRACE=1 \
  build/unit/instruments/InstrumentTests -t FreezeTests.RandomGesturesLeaveAutomationInPlace
```

Run ignored tests one at a time: each aborts the binary. `gdb -ex 'break freezeWithError'` gives the stack of a freeze.

## Harness pitfalls met along the way

- `printf` in a test binds to the firmware's own `printf`, which fails to link (`putchar_`). Use `snprintf` + `fputs`.
- `ClipView` is a firmware class; a test helper of that name is ambiguous.
- The synth's default gold knob mode is 1 (LPF), a per-voice parameter. With a note held, a turn **locks** it on the
  note rather than automating the region. Use a global parameter (mode 3, delay) to reach region automation.
- `finishAnimations()` for a zoom moves the sample clock on a second without actioning ticks. During playback that
  inflates the live position. Finding 2 was confirmed without it.
- Recording on an audio clip reaches the sample recorder, which isn't built (`Unbuilt firmware function`). The random
  test doesn't record on audio clips.
- From the editor opened directly (`ParamEditor`), the clip button goes to the clip view and back to the **overview**,
  not the editor; tap the parameter's pad to reopen it.
- Session-view clip deletion and kit row deletion clear the undo history, so stale-index undo paths (E177 etc.) aren't
  reachable that way.

## Tried by hand, no freeze

Odd clip lengths with a pad partly past the end; pad selection on odd lengths; playback and shortening while playing;
recording on odd lengths; shifting on odd lengths; the clip view's shift, nudge and clear with automation settings on;
copy between clips of different lengths; doubling odd lengths with undo; shortening to the minimum; extreme zooms; kit
rows of their own length (automation view and clip view); kit Affect Entire with rows of different lengths; the
arrangement editor; MIDI CC on odd lengths; a learned MIDI note for a drum the active clip has no row for (the kit
returns before auditioning).

## Next steps

1. Decide whether to fix the four in this branch. For each fix, turn its `IGNORE_TEST` into `TEST`.
2. Fix 4 needs the old length passed to `trimToLength()`, then check the test's expectation holds.
3. After fixes, rerun `gestures.py search` over a wider range and raise the default seed count.
4. Extend `Gestures` to areas not yet covered: the arranger view, the keyboard view, kit row moves, the note editor
   (remembered note rows, E177 via `getNoteRowFromId()`), song save/load mid-sequence.
5. Commit: the work is untracked or modified in the working tree only.
