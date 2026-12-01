# Parameter value layers

Fixed parameters, MIDI CCs, and patch-cable strengths resolve values through three owners:

| Layer | Owner | Access |
| --- | --- | --- |
| Preset baseline | `ModControllableAudio` for audio owners (including sound drums); `MIDIInstrument` for CCs | `getPresetValue(...)`, `getPresetMidiValue(...)`, or `getPresetPatchCableValues()` |
| Preset + clip offset | `ClipParamValue` owned by a `ParamSet`, `MIDIParam`, or `PatchCable` | `getClipValueStorage(id)->getValue()` |
| Clip value + current automation offset | `AutoParamValue` in the lazily allocated `ParamNodeVector` | `AutoParam::getCurrentValue()` / `getAutomationOffset()` |

`AutoParam` retains the clip-scalar binding and supplies the scalar's current
value to the curve's runtime state when resolving automation.

`ParamSet::getValue()` selects the clip value when there are no automation nodes,
and the evaluated automation value otherwise. Reading the clip or preset layer
does not need an AutoParam. Expression sets also own their clip scalars, but do
not bind to an output preset. MIDI instruments own a CC baseline array,
allocated in SDRAM on first use; each
`MIDIParam` owns its clip scalar. Audio outputs and sound drums own their fixed
parameter baselines and a baseline table keyed by patch-cable route, also
allocated in SDRAM on first use, out of the object; each `PatchCable` owns its
clip scalar. Baselines are only read when a value changes outside playback.
Routes absent from the preset have a zero baseline. A route a clip creates on its own starts at zero, as the
clip played nothing without it; drawing the automation overview reads a shortcut's route without creating it. Both collections expose
`getClipValueStorage(id)`, so clip and preset values can be read without AutoParam.

Offsets use signed 64-bit arithmetic because the difference between INT32_MIN
and INT32_MAX needs 33 signed bits. Consumers receive a clamped int32 value.
Baselines are established on load or first binding. Ordinary clip edits,
playback, clip-value undo, and clip deletion leave them unchanged. With Track
Link enabled, normal edits change the shared baseline, and linked-edit undo
restores its previous value. A kit captures separate baselines for its global
effects and for each sound drum.

## Lifecycle

Baseline binding happens when a preset manager is backed up, when a clip obtains
its manager or claims its output after loading, when a note row obtains its drum,
and when an output activates a clip which isn't bound yet to existing baselines; a launch never
allocates them. Binding preserves the clip value; it
recalculates its offset against the new owner's baseline. Parameter-set cloning
rebinds automation to the destination scalar array after the existing memcpy.
Clones without automation retain the source's effective value as their clip value. Cloning a clip's routes copies
every route's curve, including one patching can't use now, e.g. controlling the depth of a route a linked clear
removed. Such a dormant curve is still repeated, trimmed, shifted and appended with the clip's others, and
restoring its primary route during playback takes its curve up from where playback is, as starting playback does,
and schedules its next node at once. A dormant curve an edit has flagged as automated since, e.g. undoing the
deletion of the clip's automation, is visited once, with the flagged cables.
Converting an old file's values, such as an arpeggiator rate, a volume compensated for
resonance or aftertouch read as channel pressure, converts an automated parameter's clip value
with its nodes, so removing the automation leaves the converted value. An old song's
arpeggiator rate converts as it's read, like the other conversions, before its output takes a baseline from it: a
clip's own in `InstrumentClip::readFromFile()` and a synth's, which may become the baseline, in
`Sound::readFromFile()`. Each converts by its own arpeggiator settings. A clip whose rate it takes from its synth or
another clip, without one of its own, notes whether that one converted it, and converts it only if its own settings
need it and the source's didn't. Where the source converted a rate the clip's settings wouldn't have, it keeps the
converted rate, which only an unsynced arpeggiator plays.

With Track Link off, normal front-panel gold-knob and parameter-menu edits change
the clip value outside live automation recording, even when the parameter already
has a curve. With Track Link on, these controls instead read and edit the shared
output baseline. Live automation recording remains clip-local in either mode.
When editing a fixed parameter's clip scalar, the menu uses `ParamSet::getClipValue()`;
turning a knob starts from that value rather than the momentary automated value.
`ParamCollection` owns the layer decision. Scalar reads do not inspect automation
nodes. The nodes, current automation offset and interpolation remain intact, so
playback follows the shifted curve.
During live recording the same controls write automation. Explicit pad/region
edits modify automation. With no pad held or selected, automation-editor encoders
use the same scalar/recording routing as normal controls.
Learned MIDI controls and MIDI Follow use the same scalar/recording/region routing as panel controls.
Incoming expression, values received on a melodic track's MIDI input channel and performance pads
retain their live-override behavior.
Removing automation from an inactive MIDI clip updates its parameter state
without sending its scalar to the active output.
Deleting automation clears its offset and reveals the underlying clip value.
Undo snapshots the clip, effective and unclipped curve values, plus the node
reference and nodes.

Automation nodes store signed 64-bit offsets from the clip value in memory.
Changing a clip scalar shifts its entire curve without rewriting the nodes.
Interpolation operates on those offsets and clamps only the resolved audible
value, so a shifted ramp keeps progressing even beyond a parameter limit.
Unbound temporary parameters and clipboard nodes use a zero reference to retain the existing absolute-value paste
behavior across different parameter types. Clipboard nodes hold whole values, unclamped, so a pasted curve past a
parameter's range keeps its shape. Pasting over every node keeps the curve's current value, which lives with
the nodes. Append and stolen-node operations
translate between source and destination references to preserve their sound.


## Persistence

Preset files keep the existing format: each parameter attribute holds its effective
value, and the file itself is the baseline.

Song files hold each parameter's whole state in one versioned string, so a loader
never combines fields written at different times. Older firmware doesn't read these
strings, as with newer note data, so songs give community firmware 1.4.0 as the earliest
compatible firmware, and earlier firmware refuses to load them. Version 1 of the string is:

```
string := "1:" value node*
value  := 8 hex digits                 (a value that fits in 32 bits)
        | "w" 16 hex digits            (a wider one)
node   := 8 hex digits value           (position, with bit 31 set if interpolated; offset)
```

Values are two's complement. The first value is the unclamped clip value; each node's
offset is from the clip value, clamped as the parameter's own value is. A curve's current
value isn't saved: playback sets it from the curve, and a loaded curve starts at its
value at the loop start. A MIDI clip's CC instead starts at its clip value, as the legacy format loads it, and,
as what an external synth last received is unknown, the first playback start after loading which can send, e.g.
with the output not muted, sends each automated CC's value, even one unchanged. Nodes at or past the timeline
limit a loader reads up to are dropped. A curve a loader can't hold every node of, without memory, fails the
song's load: readers which return no error report it to the deserializer, which the load checks once the file
is read, as does a song whose song baselines can't be held. A song saves each route's polarity from the cable whose
curve it copies, before writing any of that route, so MIDI input run by the write can't pair one cable's polarity
with another's strength, and a route gone by then, e.g. cleared, as a route the clip lost, so the routes controlling
its depth keep their curves; a depth route gone by then isn't written. Copying a parameter to write announces no change (`UnannouncedParameterChanges`), so
saving makes no collection resolve its render values again.

A clip's fixed parameters are written in `layeredPatchedParams` and
`layeredUnpatchedParams` tags, with one attribute per parameter keyed by
`params::paramKeyForFile()`: the name `paramNameForFile()` gives it, and `tempo` for the
song's tempo. A compile-time check ensures each parameter of a collection has a name of
its own which maps back to it. The legacy parameter attributes aren't written in songs.
A patch cable writes its string as `amountLayered`, a MIDI CC entry as `valueLayered`,
and an expression parameter as its name with a `Layered` suffix, such as
`pitchBendLayered`. Each string is written from a copy of the parameter taken before
the parameter's first write, as writing can run playback and MIDI input.

Song output definitions hold the baselines, keyed by name, in decimal:
`presetPatchedParams` and `presetUnpatchedParams` by parameter key, `presetPatchCables`
by route, and `presetMidiValues` by CC number (`p` followed by the number). A route is
named by its destination parameter, then its sources from the nearest to the destination,
joined by `.`, such as `lpfFrequency.lfo1` or `lpfFrequency.lfo1.envelope2`.
Every fixed parameter has a baseline. A loaded song names each one; one it doesn't
name, as in a song saved before baselines, takes the value of the first clip bound to the
output. A patch route or CC either is in the preset or isn't, so one a saved table
doesn't name has none, which reads as zero. If a song has no route or CC table, they're
taken from the first clip as for fixed parameters. MIDI vector relocation and patch-cable
sorting rebind AutoParams to their moved clip scalars.

### Example: a synth's filter frequency

Each case shows one song as firmware before this change saves it ("before"), and as it's
saved now ("after"). The synth's preset sets `lpfFrequency` to `0x50000000`
(1342177280). Only the lines for that parameter are shown. Song files list output
definitions (`<sound>`) before clips (`<instrumentClip>`).

**1. Preset value only.** The clip leaves the filter where the preset has it.

Before: the clip holds the effective value, and nothing records that it's the preset's.

```xml
<sound name="SYNTH">
</sound>
<instrumentClip>
	<soundParams
		lpfFrequency="0x50000000" />
</instrumentClip>
```

After: the output holds the baseline, and the clip's value equals it, so the clip's
offset is zero.

```xml
<sound name="SYNTH">
	<presetPatchedParams
		lpfFrequency="1342177280" />
</sound>
<instrumentClip>
	<soundParams>
		<layeredPatchedParams
			lpfFrequency="1:50000000" />
	</soundParams>
</instrumentClip>
```

**2. Preset value and clip offset.** The clip turns the filter up to `0x60000000`.

Before: only the effective value is saved.

```xml
<instrumentClip>
	<soundParams
		lpfFrequency="0x60000000" />
</instrumentClip>
```

After: the baseline is unchanged, and the clip value is `0x60000000`. Loading binds it to
the baseline as an offset of `0x10000000`, so if the preset is saved again with another
frequency, this clip keeps its offset and moves with it.

```xml
<sound name="SYNTH">
	<presetPatchedParams
		lpfFrequency="1342177280" />
</sound>
<instrumentClip>
	<soundParams>
		<layeredPatchedParams
			lpfFrequency="1:60000000" />
	</soundParams>
</instrumentClip>
```

**3. Preset value, clip offset and automation offsets.** The clip also automates the
filter: at tick 0 it steps to `0x70000000`, and by tick 96 it ramps to `0x50000000`.
The song is saved with playback at tick 0.

Before: the current value, then each node's absolute value and position (bit 31 set if
the node is reached by a ramp). The clip value under the automation isn't saved.

```xml
lpfFrequency="0x7000000070000000000000005000000080000060"
```

| Part       | Meaning                                         |
|------------|-------------------------------------------------|
| `70000000` | current value, wherever playback was            |
| `70000000` | node value                                      |
| `00000000` | node position: tick 0, a step                   |
| `50000000` | node value                                      |
| `80000060` | node position: tick 96, a ramp                  |

After: the clip value, then each node's position and its offset from the clip value.

```xml
lpfFrequency="1:60000000000000001000000080000060F0000000"
```

| Part       | Meaning                                                   |
|------------|-----------------------------------------------------------|
| `1:`       | version                                                   |
| `60000000` | clip value                                                |
| `00000000` | node position: tick 0, a step                             |
| `10000000` | node offset: +`0x10000000`, so `0x70000000`               |
| `80000060` | node position: tick 96, a ramp                            |
| `F0000000` | node offset: −`0x10000000`, so `0x50000000`               |

The values played are the same. Deleting the automation after loading reveals the clip
value, `0x60000000`, and the curve moves with the clip value and the preset beneath it.
A value which doesn't fit in 32 bits, such as a clip offset carried past the
parameter's maximum, is written as `w` and 16 digits: `1:w0000000080000000`.

A real save shows the same change. `TEMPOTEST.XML`'s song tempo automation, saved before
and after:

```xml
tempo="0x0000BB8000002EE0000000000000177000000060"
tempo="1:00002EE0000000000000000000000060FFFFE890"
```

Before, the current value `0xBB80` comes first, then the nodes 12000 at tick 0 and 6000
at tick 96. After, the clip value is 12000, and the nodes are offsets of 0 and −6000.

A few keys differ from the legacy attribute names, because the legacy names depend on
where the attribute is nested. For example, a sound's legacy `volume` attribute is the
`volumePostFX` key, and `attack` in `<envelope1>` is `env1Attack`.

New firmware loads older files using their saved instrument/default values as the
baseline, or the first associated clip's values if no instrument defaults were saved.
It never rereads a preset file to guess a lost original baseline. Saving a preset
omits the song's historical baseline, so loading it establishes its saved sound
as a fresh baseline. After a successful instrument preset save, its saved values
also become the in-memory baseline. The saved clip or drum row keeps its values.
Every other associated clip, drum row and backup keeps its scalar offset and
relative curve, so its value moves with the new baseline. Their undo records of earlier
edits shift by the same amount, so undoing one restores its earlier offset against the
new baseline. The saved clip's records are unchanged, as are its values. The owner's
backed-up managers, such as removed kit rows, are bound too, and gain any parameter
the save adds to its clips.
Clips lacking a saved MIDI CC or patch route gain it with no offset, so it follows
the baseline, even if the save doesn't move the baseline; an active clip's sound then
recalculates its patching to the route, as when one is deleted. Routes in the baseline
table which the preset did not save, or saved at zero, get a zero baseline. As after any edit, a clip's cable is then removed only if its offset and
automation are also zero; otherwise it keeps its offset. Backed-up managers drop such a
route too. A save checks that every manager has room for the routes it adds, counting the
slots of the routes it clears there, and clears those before adding any. It allocates every
MIDI CC a clip lacks before changing any baseline, making room for all the saved CCs in every clip before creating
any, so running out of memory changes none.
A preset holds, and records as the baseline, the strength rendering plays, so a layered
value beyond the playable range is saved at the limit. A route controlling the depth of a
route saved without strength loads as nothing, so the save records it at zero. A route the save
creates in another clip takes the polarity written to the file, which the save records with its strength. A CC the saved clip lacks
is saved at its baseline, and clips lacking it gain it too. A MIDI preset or song whose CC
baselines can't be held fails to load, as does a song whose synth baselines can't be. A song keeps a route
controlling the depth of a route a clip lost, e.g. to a linked clear, under that route marked `absent`, which
loads as no route and takes no cable, so its automation survives. A preset, which would load such a route as
nothing, doesn't write it. Writing a region over the whole loop, or recording into a loop shorter
than the recorder's clearing window, deletes automation then sets the value, and notifies once the value is in
place, so a route left without effect isn't deleted with another cable moved under the value. The automation
editor writes each pad's region once, then looks the route up again, as the write can delete it. The nodes it
re-creates either side of an edited pad keep their whole values, which may lie past the parameter's range, as
does the current value when it comes from one of them. Shortening a clip past all but one of a curve's nodes
deletes the curve and keeps the value playing as the clip value.
Song saving does not change the song baseline. Preset saving temporarily records
the exact values serialized (16 bytes per entry on ARM, holding a route's polarity, plus array capacity), then
releases that snapshot. This prevents automation advancing during SD IO from
changing the new baseline. Entries are keyed by collection address and parameter ID,
not by the parameter's own address, because file IO runs the audio and MIDI routines,
which can move parameter storage. Saving a kit
row as a sound preset rebases that drum the same way. The rebase is all or
nothing: storage for every parameter is prepared first, and if that fails no
baseline changes. The file is still saved and the error is reported.

A string which isn't version 1, or is cut short before its clip value, leaves the
parameter as it was. A node whose offset is out of range ends the curve there.

## Validation and costs

See [the parameter tests](../../tests/unit/parameters/README.md) for the
CI-executable production-code tests. Emulator A/B/C inspection uses layout
offsets compiled from each revision, not assumed shared object layouts.

Unautomated parameters retain only their lazy curve pointer and scalar binding:
`AutoParam` is 8 bytes on ARM.
Each clip scalar is 12 bytes, storing its offset normally as the difference of
two int32 endpoints. Detachment or rebinding of saturated values can need more
than 33 bits; a second pointer tag selects a
signed 64-bit offset encoded in those same two words. This preserves the full
unclamped value without growing the object. The zero-offset tag still provides
a direct shared-preset read.
Automation playback state is allocated with the node vector only when needed.
The runtime value stores the full-width offset, its cached base/result and the
baseline version the result was evaluated against (24 bytes on ARM); the binding
and standalone scalar remain with `AutoParam`.
The complete `ParamNodeVector` is 104 bytes before allocator rounding, including
the pointers to a ramp its collection holds (see below).
Cloning copies curve data into independent storage. `AutoParam::cloneFrom()`
resets interpolation increments and override timing; `AutoParam::beenCloned()`
clears override timing. Undo swaps curve ownership while retaining the owning
parameter's clip binding and live interpolation/override context.
A curve reuses its evaluated value while the global baseline version
(`parameter_baseline_epoch`) is unchanged, so automation ticks and render reads of
automated parameters do not read the clip or preset layers. `ClipParamValue`
edits, binding changes and baseline writes advance the version; code that
writes baseline storage directly must call `parameterBaselinesChanged()`.
A control edit of a clip value is the exception, since only its own parameter
reads it: `ParamCollection::setValueFromControl` writes it with
`setValueForOwner()`, and the collection's `clipValueChanged()` updates just that
parameter's curve, held ramp and resolved value. Collections without resolved
values announce the change globally instead. Turning a knob therefore doesn't
make every curve evaluate and every collection resolve again.
Attaching, copying or structurally editing a curve marks its evaluation as
unchecked, so an emptied curve reads as unautomated.

Rendering reads resolved values rather than the layers. Each fixed parameter set
keeps one int32 per parameter (4 bytes each), and each patch cable set one
unclamped strength per cable slot, holding the value its parameter resolves to
through the automation summary. A second global version, `parameter_value_epoch`,
advances whenever any parameter value may have changed: every baseline change,
every curve or standalone value change, gaining or losing a curve or an
automation summary bit, and `setupPatching()`. A render read whose collection
was resolved at an older version first resolves the whole collection again; a
render read is otherwise one load. Playback does not advance the version for
the parameters it moves: a tick writes the parameter's resolved value directly,
and the collection playback loops (`processCurrentPos`, `setPlayPos`,
`grabValuesFromPos`) hold a `ParameterPlaybackScope` naming the parameter they
advance and its resolved value, so its changes are written there instead of
announced. Any other value change, including one made during a notification
from the loop, is announced. Code that changes a curve or standalone value must
do so through the `AutoParamData` mutators, which announce or record the change.
So while a song plays without edits, nothing is resolved again; an edit costs one
resolution of each collection that renders afterwards. Building with
`PARAMETER_RESOLVED_VERIFY` defined checks every resolved read against the layers
and counts reads, mismatches, version changes and resolutions in global
variables for emulator inspection.

A curve's memory is separate from the arrays that rendering reads, so it is
rarely in cache when playback next advances it. While a bound, current curve
ramps by a 32-bit step per half tick and stays below its limits, its collection
holds the ramp: the parameter's resolved render value is its current value, and
a step array, allocated on the collection's first tick and indexed like the
render values, holds its step. Ticks then advance only the render value. The
curve records where its ramp is held, and its offset is brought up to date (the
held value minus the base it was evaluated against) whenever anything else
obtains the curve through `LazyParamNodeVector::get()`; node queries, which
don't involve the value, leave the ramp held. Patch cable sets store held ramps
before moving cables between indices. A collection's tick loop only advances
held ramps if no baseline has changed since its previous tick; otherwise each
parameter takes the general path, which stores the ramp and reevaluates the
curve. Only collections with interpolating automation pay for the step array.

Playback ticks pass the value they produced to
`ParamCollection::notifyParamValueModified`, so a notification does not read the
layered value again in each collection layer. Other callers use
`notifyParamModifiedInSomeWay`, which removes the automation offset of a
parameter that lost its automation and then reads the new value once.

Nodes stay 12 bytes: `ParamNodeOffset` packs each offset into 56 signed bits
after the interpolation flag. Differences of int32 values need 33 bits; a saved
value beyond 2^52 is rejected on load, and offsets saturate rather than wrap.
All parameter storage keeps the allocator's power-of-two size classes, so freed
blocks can be reused by later allocations rather than fragmenting the heap. The
collections a `ParamManager` sets up together (unpatched, patched and patch
cable sets) share one allocation, as they are always moved and freed together;
expression parameters, which come and go separately, have their own.
Code that runs only on load, save, clone, undo/redo or a user edit runs from SDRAM,
leaving internal RAM for the audio path. The linker script places serialization there,
any function named `*ToFile` or `*FromFile` or taking a `Serializer` or `Deserializer`,
as it does GUI code; other such code is marked `PLACE_SDRAM_TEXT`. That must never be
used on code that can run while rendering.
Preset arrays and additional firmware code still consume memory; emulator A/B
measurements must include those costs as well as heap allocations. Hardware
rendering performance needs separate verification before release.

## Resetting values and song baselines

The Actions menus of sounds, kits, audio clips, MIDI/CV instruments and the song
offer **Reset Param Values**, with the same confirmation UI as Reset Settings. Cancel leaves all values untouched. Confirm
restores the scalar layer to its baseline without changing relative automation
nodes, the current automation offset, or interpolation state. Outside the song
menu, this applies to the parameter manager being edited (the current clip, or the
selected drum); it does not reset other clips sharing the output. Song Actions applies only to song
parameters. This is a parameter-value reset, not a reload of sample files,
oscillator types, or other preset configuration.

Reset includes MIDI CCs and patch strengths. It removes new unautomated routes
whose preset strength is zero and recreates missing preset routes when capacity
permits. Automated routes retain their curves, even with a zero scalar. Expression
parameters have no preset baseline and are excluded. A reset is one undoable
action; undoing a song reset which changed the tempo also restores the tempo clock, which one leaving it alone
doesn't touch, as tempo automation may have moved it since. The clock, and the tempo it caches from the automation,
are restored once the rest of the action, including the tempo's value and curve, has reverted
(`Consequence::actionReverted()`), in either direction. Every value it changes is
snapshotted first, and a reset which couldn't be undone, for lack of memory or while
recording the arrangement, is refused before any value changes, as is one without memory for the baselines it
resets to, or whose baselines may hold edits: taken after an earlier bind failed for memory, e.g. setting up a new
song or loading a MIDI clip, until a preset save sets them all again. A clone of the output, e.g. one an audio
overdub creates, takes whether its baselines may be late, and marks them late when it can't hold them. A snapshot
must hold every automation node. Undo deletes a route or CC the reset recreated, failing without memory to rebuild
the patching rather than leaving it, and restores the polarity of a route it deleted.

The song's `GlobalEffectableForSong` owns its baseline. New songs capture their
initialized values; loaded songs capture their saved, resolved song scalars after
loading and migration. Each load therefore establishes a fresh baseline. Song
value offsets become zero except for hidden scalar overshoot retained by the
saved string. Song automation stays relative to the independent song scalar, except tempo
automation, which holds absolute tempos; changing the tempo scalar never moves it.
Song parameters are saved as strings like any clip's; historical song baselines
are not saved. Leaving
arrangement playback clears the current automation offset and reveals the
song scalar, including edits or resets made during playback. Loading a song clears it too,
as the song loads into session playback; the tempo then follows the clock the file saved. A tempo edit
sets the scalar of unautomated tempo; like any live input, it overrides automated
tempo until the next node, or records it. Tap tempo and tempo taken from an audio
clip set the clock exactly; the scalar of unautomated tempo follows.
Tempo undo/redo restores the scalar together with the timer period. A clock set any of
these ways keeps playing over automated tempo until the automation's value next changes.
Clock-facing
reads clamp a nonpositive tempo, which only a damaged file could hold, to 0.01 BPM
without altering stored curves. A reset which changes the tempo scalar leaves tempo automation's absolute tempos
unchanged and forces a clock refresh; otherwise an exact
tapped clock is kept.
Leaving arrangement playback refreshes the clock unless it already plays the
song tempo, so an exact tapped clock is kept.
Removing song tempo automation refreshes the clock immediately, so the scalar
tempo applies even while playback is stopped.


## Track Link

Sound Actions includes a per-output **Track Link** toggle (off by default).
While enabled, normal parameter controls display and edit the output baseline.
All clips using that output retain their own scalar offsets and relative
curves, so their evaluated values move with the shared baseline. This includes
MIDI CCs, patch strengths, audio/kit global parameters and the corresponding
sound drum across kit clips. Song and expression parameters are unaffected.

Live automation recording and explicit automation-region editing remain
clip-local. Turning the toggle on or off does not change any parameter values.
The toggle and edited baseline are saved with the output in the song. Like the
track's other settings, the toggle is kept when the track's instrument or output
is replaced. Toggling it sends MIDI Follow feedback for the layer the next CC will
edit. Linked
edits have a shared-baseline undo consequence, independent of automation-node
snapshots. Linked sound-menu edits participate in undo; during normal recording,
linked edits share the recording transaction. Reset Param Values still resets the current clip's offsets to the
now-current shared baseline.

Linked edits update the active clip even when made from a different clip, and
materialize missing MIDI parameters or patch routes in other clips and in the owner's
backed-up managers. A missing
dynamic parameter inherits the baseline with zero local offset. A route the patch cable menu creates this way takes
the polarity the menu shows in every clip (`Output::CreatedRoutePolarity`); routes clips already have keep theirs.
Every clip binds to the baselines before the edit reads the one it replaces, so after a bind failed for memory, e.g.
on load, the edit captures that baseline from the clips' values, and undo restores it rather than zero. Without Track Link, a
control of a patch route a clip doesn't have reads zero, as the route plays nothing there,
and editing it creates the route from zero. Patch-route
capacity and allocation failures are reported before changing the shared value. A sound
template, gold knob or learned MIDI knob leaves a route the edited clip lacks to the linked
edit, which creates it in every clip once all of them have room. With Track Link, a route a clip
creates on its own, e.g. for an automation lane, follows the shared strength. A learned MIDI knob
sent its current position recalls a route's full shared strength in every clip lacking it,
whichever clip receives it. Creating a route without memory to rebuild a clip's patching keeps the
patching the clip had and fails the edit. A `PatchingReservation` allocates, before anything changes, the
destination tables of every patch cable set a linked edit, a recall, undo or a preset save will add routes
to or delete routes from (about 800 bytes each, held until the operation ends), so rebuilding none can fail
midway. A reserved set rebuilds into the same full-size tables, shortened to fit when the reservation ends.
Deleting a cable without memory to rebuild the patching keeps it, playing nothing if it has no effect. A sound
template reserves its cables' patching before changing anything, so its deletions can't fail, and with Track
Link checks that the routes it adds fit, together, in every clip sharing the sound, and in the sound's table of
shared strengths; without Track Link it checks the edited clip has room for them. With Affect Entire, a kit's every
drum with a row in the clip is checked before any changes. Undo and redo reserve, in
`ActionLogger::revert()` before any consequence of the action reverts (`Consequence::reservePatching`), for every
clip its edits give a route to or take one from, including a route a parameter's snapshot restores, a reset's
redo recreates or a linked edit's undo or redo restores, which needs a free cable slot too, and crediting the slot
of a route the action deletes before creating others: one a reset's undo deletes, one whose snapshot restores no
automation, offset or baseline, e.g. redoing a reset which exchanged routes, or one a linked edit added, which the
first linked edit of the action to revert deletes for all of them before any restores a route. A reset's redo
makes room in each clip's CC array for every CC the reset recreated there, which undo deleting the clip's only CC
frees. A row's parameters the reverts restore may be in the song's backed-up managers when reserving, e.g. redoing a
kit clip's creation, which gives them back to the clip's rows first; they're reserved for there. The reservation is held until the whole action has reverted. Without the memory, the undo or redo is refused with nothing
changed, keeping the action and the history where they were. A linked MIDI CC edit makes room for the CC in every clip
before creating it in any. A linked MIDI CC edit is recorded for undo only once
every clip has the CC, so one without memory for it leaves the redo history. Setting an unchanged shared
value still creates the route or MIDI CC in clips which lack it.
Setting a route's shared value to zero needs no capacity: clips without the route
already follow a zero baseline. It deletes the route from each clip it leaves without effect, reserving memory to
rebuild their patching first, so it deletes the route from all of them or, without the memory, changes nothing.
A zero baseline deletes routes left with no effect from the owner's backed-up managers too, as they aren't notified like live clips. Each linked-edit
undo record notes, before its first edit, which clips and backups have the route, and its
polarity there. Undo and redo restore exactly that: they recreate the route only where it
was, give it its polarity wherever it was, and delete one the edit added unless something
has given it an offset or automation since. A route whose baseline slot later edits reused
reclaims a zero slot first, which routes that kept a local offset follow again. Undoing or
redoing an action first deletes the routes each of its edits added, so a route it restores
can use a slot another edit frees; then its edits returning a route to zero revert, freeing their
baseline slots. Clearing a route without a baseline slot needs none. Setting an unchanged shared value which creates missing routes
is recorded the same way, and a route created or recreated, or given back its polarity,
without its baseline moving updates the active clip's sound. An edit without memory for a
snapshot is undone and redone by creating the route wherever it's missing, as the edit does.
Undo without memory to note the routes for redo still restores the snapshot; redo then
creates the route wherever it's missing.
Zero-strength routes with a local offset are retained through save/load, since
later shared edits can make them audible again. Reusing a zero baseline slot
detaches only the routes bound to that slot. When a preset save moves a
baseline, linked-edit undo records are shifted by the same amount, so undoing or
redoing a linked edit still moves the baseline as much as the edit did.

Mod-encoder indicators use the same scalar layer as normal controls while
playback is stopped: the clip scalar with Track Link off, or the shared baseline
with it on. Linked indicators continue to show the shared baseline during
ordinary playback, rather than following each clip's different automation.
Recording and explicit automation-region editing retain their automation
indication. Unlinked playback retains its existing automation display.

In the automation parameter editor, either mod encoder edits the scalar layer
when no pad is held or selected. This uses the same control routing as regular
clip view: clip value normally, shared baseline with Track Link enabled, and
clip-local automation during recording. Holding/selecting a pad still edits its
automation region. The graph retains the relative curve and moves with scalar
edits; stopped readouts and LEDs show the scalar being edited. A turn which leaves the knob position unchanged,
e.g. past the end of the range, writes nothing, so a value saturated past the range keeps its hidden part. A
patch route's knob position shows the strength rendering plays, even where its layered value exceeds it. With two
pads selected, an encoder turn rewrites only the ramp between the endpoints, leaving the other endpoint whole.

MIDI Follow feedback reports the layer an incoming CC edits: the linked preset
layer with Track Link on, otherwise the clip scalar. An edit of a route the clip lacks sends feedback for that
route only. Only automation feedback
without Track Link follows the live automated value.
While a quantized stutter runs, its rate control edits the stutter's centred clip value
even with Track Link on.
Expression controls and incoming expression remain live overrides,
even with Track Link enabled.
Non-automatable controls retain their automation restriction during region edits.

## Control access boundary

Normal parameter controls call `ParamCollection::getValueForControl(id, context)`
and `setValueFromControl(value, parameterContext, position, length)`. The context
requires a parameter ID and collection, not an AutoParam pointer. A nonzero
region length with a timeline selects an explicit automation edit; otherwise
Track Link selects the shared preset, ordinary edits select the clip scalar,
and recording/expression select live automation input. Preset edits and unchanged
clip scalars return before the dispatcher resolves AutoParam. Changed scalar
edits still access automation for undo and effective-value notifications.

Automation drawing in the editor calls `setValueForRegion` explicitly.
Empty regions are skipped, including endpoint remainders at the smallest zoom,
so drawing cannot fall through to clip or shared-preset editing.

Fixed, MIDI and cable reads share the production `readControlValue` operation.
Preset/clip reads do not dereference AutoParam. MIDI reads do not create missing
CC entries. Audio rendering uses a separate read-only API, reading the resolved
values described under validation and costs. Patching reads cable strengths with
`PatchCableSet::getStrengthForRender`. There are two parameter render routes:

- For isolated reads, use `ParamManager::getPatchedValueForRender` or
  `getUnpatchedValueForRender`. Each checks the value version, then loads.
- For repeated reads within a render operation, obtain `patchedRenderValues()`
  or `unpatchedRenderValues()` once and use the returned reader's `get()`, which
  is a single load.

Only ParamManager can construct a `ParamRenderValues` reader, pairing the set
with its own automation summary. The reader brings the set's resolved values up
to date when it is made, then reads them directly; playback keeps them current.
So it must not be kept across any other parameter value change, nor across
collection replacement, cloning or song loading. The resolved values live in the
`ParamCollection` base, so these reads need only `param_render_values.h`.
Render readers must not be used to choose which value a control edits; that
decision belongs to the control API above.

### AutoParam access

AutoParam privately inherits `AutoParamData`, so its node vector and playback
state change only through AutoParam's own operations: evaluated reads, scalar
inspection, serialization, curve editing such as `setValueForRegion()` and
`deleteAutomation()`, and the setup, ownership and playback operations its
owners use. Ordinary parameter controls use ParamCollection rather than
AutoParam's live setters. `nodeAt()` returns `const ParamNode*`; node counts,
searches and allocation identity expose no mutable vector or playback-state
pointer.

`AutoParamData` contains the independently owned data algorithms from
`auto_param_value.cpp` and `auto_param_storage.cpp`. AutoParam privately inherits
that storage and returns only `const AutoParamData&` from `data()`. A caller
cannot convert a live AutoParam to mutable data or use that view to edit nodes.
Standalone data objects remain usable for production data operations and unit
tests. Tests exercise these exact production implementations, not copies, and
have no test-only friendship. MIDI tests exercise the real owning entry/vector
APIs for loading, playback and cleanup. C++ assertions check the inaccessible
constructors, private setters, immutable live data view and hidden node storage.

The interfaces contain only transient references and inline forwarding methods.
They add no per-parameter fields or virtual dispatch. Compile-time size and layout
assertions retain AutoParam's two-pointer representation. As elsewhere in the
firmware, these boundaries do not defend against deliberate `const_cast` or
`reinterpret_cast` misuse, or independently modifying an owner's ClipParamValue.

## Deferred issues

These were found in review, or while testing this work, and deliberately left for later.

### Behaviour firmware before the parameter layers already has

The parameter layers don't make these worse.

#### Rebuilding every clip's patching without memory

The DX7 and sample templates, and changing a synth's mode, rebuild the patching of every clip sharing the sound
(`setupPatchingForAllParamManagers()`), as their filter modes decide which cables are usable. Each rebuild frees the
clip's old destination tables before allocating new ones, so a clip whose allocation fails is left without patching,
playing without modulation, while the template reports success. Firmware before the parameter layers behaves the same.

Here, a template reserves the patching of the clip being edited and, with Track Link, of every clip a linked route is
added to (`Sound::templateFits()`), so those rebuild into memory set aside before anything changes. Only the other
clips' rebuilds can still fail. While the template runs, each reserved set holds full-size tables (792 bytes) rather
than shortened ones until the reservation ends, leaving slightly less fast memory for the unreserved rebuilds.

A fix would reserve every set the rebuild touches, by sharing `Song::setupPatchingForAllParamManagersForInstrument()`
and `ForDrum()`'s traversal with a reserving pass, before the template or mode change starts. It was deferred because
it holds a full-size table pair for every clip of the sound at once, up to about 40 KB of fast memory with 50 clips,
and refuses the template when that isn't available.

#### Older songs losing automation without memory

Reading a legacy (pre-layered) parameter's curve discards the reader's allocation failure (`ParamSet::readParam()`),
so a song whose nodes can't all be held loads with the curve shortened or gone and reports success. Saving it then
makes the loss permanent. The layered readers return the error, failing the load instead.

#### Duplicating a clip without memory

`ParamSet::beenCloned()` ignores each parameter's failure to copy its curve, so a clip duplicated without memory for a
curve's nodes silently has that parameter unautomated, while the duplication reports success.

#### Copying part of a ramp

Copying a region whose end falls between two nodes keeps the nodes inside it, plus one at its start when none is there
(`AutoParam::copy()`), but none at its end. Pasting a copy of part of a ramp therefore holds the last copied node's
value to the end of the region instead of ramping on to the value the curve had there.

#### Pasting automation

- A node a paste inserts before the region, to keep what played there, takes the value at the region's first tick
  rather than the value at its own tick. For patch cables this was hidden on main by comparing a cable's destination
  value with the clipboard's doubled cable value.
- A paste deletes the nodes in the region before inserting the copied ones, so one without memory for them leaves the
  region empty.
- An empty paste clears the redo history, as it creates its action before finding nothing to paste.

#### MIDI ramps stopping one CC value short

A MIDI clip decides whether a CC's value changed enough to send by truncating both values to seven bits
(`MIDIInstrument::valueChangedEnoughToMatter()`), while sending rounds. Two values the detector sees as equal can send
as different CC values, so a ramp's final step can be suppressed, leaving the external synth one value short until the
next change. Comparing with the sender's conversion would fix it.

#### JSON song files

Release firmware loads `.Json` song files but never writes them (`writeJsonFlag` is false), so these need hand-made or
development files:

- A song reloaded from JSON drops its clips, for reasons unrelated to parameters.
- MIDI CC parameters read from JSON don't open their object (`match('{')`). A fix is on the unpushed local branch
  `json-midi-loader` (`d9ff04e9bc`).
- `JsonDeserializer` ends a value at any quote and doesn't handle escapes, and a value which ends early consumes its
  closing quote without marking the value read, so a malformed value can skip the next parameter.
- `JsonSerializer::writeAttributeHexBytes()` writes its key unquoted.

#### Undo after saving a song

In testing on the emulator, undo did nothing after the song had been saved between the edit and the undo, for any kind
of edit, on firmware without the parameter layers too. The cause wasn't investigated.

#### Automation view during recording

While recording automation, nodes the playhead records over after the last knob turn (`AutoParam::processCurrentPos()`)
aren't shown until the grid next redraws, e.g. when record is pressed, so the shape appears to change then. A fix
would flag such writes for the parameter shown, and have the automation view's 25 ms timer redraw the pads when
flagged, at most one grid redraw per 25 ms while recording.

### Design choices put off

#### Patch cables shared by a track's clips

Each clip, and each kit row of a clip, owns its own `PatchCableSet` of up to 32 routes, so clips sharing a sound can
have different routes. Most of the edge cases Track Link handles come from that: creating a linked route in every clip
and checking each has a free slot, reserving slots for undo and redo, preset saves creating routes in sibling clips
and backups, depth curves left unusable in a clip which lost the primary route, and the matching MIDI CC cases.

A track-wide route list, with each clip holding only its offset and automation for each route, would remove those
cases. It was deferred as a change in ownership of the same size as the parameter layers. It would need old songs'
differing routes merged on load, possibly past the 32-route limit, which would then apply per track rather than per
clip. Each clip would still need its own patching tables, skipping routes at zero in that clip, so launching a clip
doesn't allocate on the audio path. A smaller step would keep each clip's set but always give every clip of a sound
the same routes, as linked edits already do, so unlinked edits change only values.

#### Where baselines are saved

An output's baselines are saved once, on the instrument or sound (`presetPatchedParams`, `presetUnpatchedParams`,
`presetPatchCables` and `presetMidiValues`), as decimal values, separately from each clip's layered strings. Putting
the baseline into the clip strings would repeat it in every clip and need a rule for which clip's copy wins on load;
writing it in the same `1:` hex form as clip values is possible. Left as it is for now.

#### Earliest compatible firmware

Layered songs record `earliestCompatibleFirmware="c1.4.0"`, so community firmware before 1.4.0 refuses them.
Development builds of 1.4.0 from before the layered format can't be told apart and would try to load them; that's
accepted.
