# Parameter value layers

Fixed parameters, MIDI CCs and patch-cable strengths each resolve their value from three layers. This document
describes where the layers live, how controls edit them, how they're saved and loaded, and what they cost.
Later sections cover the song's own baselines,
Reset Param Values,
Track Link, which edits a baseline shared by every clip of an output,
and the issues deliberately left for later.

## Background: parameters before the layers

Before this work, each parameter was one `AutoParam`: a single current value (`currentValue`), plus any automation
nodes, holding absolute values. Each clip owned a full, independent copy of its output's parameters, taken from the
preset when the clip was made or loaded. Nothing recorded which values had come from the preset.

### How it worked

- **Reading.** `ParamSet::getValue()` returned `AutoParam::getCurrentValue()`. Rendering, menus, knobs and indicators
  all read the value from the AutoParam.
- **Playback.** Reaching each node, playback wrote the automation's value into that same current value.
- **Editing.** Outside recording, a knob turn set the current value. On an automated parameter during playback, that
  was a live override lasting until the next node. While stopped, playback overwrote it when it next started.
- **Deleting automation.** The current value stayed wherever playback had left it.
- **Saving.** A song saved the current value, then each node's absolute value and position. A preset saved the
  current value.

### Pain points

| Pain point | Why it happened | Now |
| --- | --- | --- |
| Code needing a value had to reach into the AutoParam | It held the only value | Each layer can be read without an AutoParam (`getClipValueStorage(id)`, the owner's `getPresetValue()`), and rendering reads resolved values in one load |
| An automation curve couldn't be moved up or down as a whole | Nodes held absolute values, and a knob turn only overrode the curve until its next node | Nodes are offsets from the clip value, so changing the clip value shifts the whole curve without rewriting it |
| Automation irreversibly replaced the value the preset had given | Playback wrote the curve into the only value, so the value from before the automation was lost | The clip value is kept separately from the curve, and the preset's value separately again, as the owner's baseline. Automation never changes either |
| Deleting automation kept the value of the last node played | The current value stayed where playback left it | Deleting automation reveals the clip value from before the automation |
| A saved song's value depended on where playback was | Songs saved the current value, wherever the curve had taken it | Songs save the clip value, and the curve as offsets from it |
| The parameters of all clips of a track couldn't be edited together | Each clip owned its values independently, with no shared preset value | Each output or sound drum owns its baselines, and with [Track Link](#track-link) an edit changes the baseline every clip shares |
| Nothing could restore a clip's values to the preset's | Nothing recorded which values had come from the preset | [Reset Param Values](#reset-param-values) restores the clip values to their baselines |

### Before and after

| | Before | After |
| --- | --- | --- |
| Values per parameter | One current value | A baseline, a clip value (the baseline plus an offset), and an automation offset |
| The preset's values | Copied into each clip, then forgotten | Kept by the output or sound drum, as baselines |
| Automation nodes | Absolute values | Offsets from the clip value |
| A knob turn on an automated parameter, outside recording | A temporary override until the next node | Sets the clip value, moving the curve with it |
| Automation playback | Overwrites the current value | Changes only the automation offset |
| Deleting automation | Keeps the last value played | Reveals the clip value |
| Reading a value | Through `AutoParam::getCurrentValue()` | Each layer directly; rendering reads resolved values |
| Song files | The current value and absolute nodes | A versioned string of the clip value and node offsets, and baselines saved with the output |
| The song's own parameters | One current value each | A song baseline, captured on load, with its own clip values |
| Editing every clip of a track | One clip at a time | One edit of the shared baseline, with Track Link |
| Returning to the preset's values | Not possible | Reset Param Values |

## The three layers

| Layer | Owner | Access |
| --- | --- | --- |
| Preset baseline | `ModControllableAudio` for audio owners (including sound drums); `MIDIInstrument` for CCs | `getPresetValue(...)`, `getPresetMidiValue(...)`, or `getPresetPatchCableValues()` |
| Preset + clip offset | `ClipParamValue` owned by a `ParamSet`, `MIDIParam`, or `PatchCable` | `getClipValueStorage(id)->getValue()` |
| Clip value + current automation offset | `AutoParamValue` in the lazily allocated `ParamNodeVector` | `AutoParam::getCurrentValue()` / `getAutomationOffset()` |

### Where each layer lives

| Values | Baselines | Clip values |
| --- | --- | --- |
| Fixed parameters | The audio output or sound drum, allocated in SDRAM on first use, out of the object | Each `ParamSet` |
| MIDI CCs | The `MIDIInstrument`'s CC array, allocated in SDRAM on first use | Each `MIDIParam` |
| Patch-cable routes | The audio output or sound drum's table keyed by route, allocated with its fixed baselines | Each `PatchCable` |
| Expression parameters | None | Each expression set |

- Baselines are only read when a value changes outside playback, which is why they live in SDRAM.
- A kit captures separate baselines for its global effects and for each sound drum.
- A route absent from the preset has a zero baseline.
- A route a clip creates on its own starts at zero, as the clip played nothing without it. Drawing the automation
  overview reads a shortcut's route without creating it.

### Reading values

- `ParamSet::getValue()` returns the clip value when there are no automation nodes, and the evaluated automation
  value otherwise.
- Reading the clip or baseline layer doesn't need an AutoParam: every collection exposes `getClipValueStorage(id)`.
- `AutoParam` keeps the clip value's binding, and supplies its current value to the curve's runtime state when
  resolving automation.
- Offsets use signed 64-bit arithmetic, as the difference between `INT32_MIN` and `INT32_MAX` needs 33 signed bits.
  Consumers receive a clamped int32 value.

### When baselines change

- Baselines are established on load or on first binding.
- Ordinary clip edits, playback, clip-value undo and clip deletion leave them unchanged.
- A successful preset save makes its saved values the baseline (see [Saving a preset](#saving-a-preset)).
- With Track Link enabled, normal edits change the shared baseline, and linked-edit undo restores its previous
  value (see [Track Link](#track-link)).

## Lifecycle

### Binding

A clip's values bind to their owner's baselines:

- when a preset manager is backed up;
- when a clip obtains its manager, or claims its output after loading;
- when a note row obtains its drum;
- when an output activates a clip which isn't bound to its existing baselines yet. A launch never allocates them.

Binding preserves the clip value, and recalculates its offset against the new owner's baseline.

### Cloning

- Cloning a parameter set rebinds its automation to the destination's clip values after the existing memcpy.
- A clone without automation keeps the source's effective value as its clip value.
- Recording an audio clip into the arrangement copies each value to the next clip at the loop, including any part
  past the parameter's range, so every repeat moves the same way with a later baseline change:
  - a repeat without automation takes the whole clip value of the clip before it, with the automation playing over
    that;
  - an automated repeat keeps its curve against its own clip value, taking the value the clip before it plays.
- Cloning a clip's routes copies every route's curve, including one patching can't use now, e.g. one controlling
  the depth of a route a linked clear removed.
- Such a dormant curve is still repeated, trimmed, shifted and appended with the clip's other curves. One an edit
  has flagged as automated since, e.g. by undoing the deletion of the clip's automation, is visited once, with the
  flagged cables.
- Restoring a dormant curve's primary route during playback takes the curve up from the live play position, as
  starting playback does, and schedules its next node at once. The live position can be past the last event the
  clip processed.

### Converting old files

- Converting an old file's values, such as an arpeggiator rate, a volume compensated for resonance, or aftertouch
  read as channel pressure, converts an automated parameter's clip value together with its nodes. Removing the
  automation then leaves the converted value.
- An old song's arpeggiator rate converts as it's read, like the other conversions, before its output takes a
  baseline from it:
  - a clip's own rate in `InstrumentClip::readFromFile()`;
  - a synth's, which may become the baseline, in `Sound::readFromFile()`.
- Each converts by its own arpeggiator settings. A clip which takes its rate from its synth or from another clip,
  without one of its own, notes whether that source converted it, and converts it only if its own settings need it
  and the source's didn't. Each clip records, while loading, whether its rate is converted, as its settings don't
  show it for a rate it took from its synth.
- Where the source converted a rate the clip's settings wouldn't have, the clip keeps the converted rate, which only
  an unsynced arpeggiator plays.

## Editing values

### Which layer a control edits

| Control | Track Link off | Track Link on |
| --- | --- | --- |
| Gold knobs and parameter menus | The clip value, even when the parameter has a curve | The output's shared baseline |
| Any control during live automation recording | The clip's automation | The clip's automation |
| A held or selected pad, or another explicit region edit | That automation region | That automation region |
| Automation editor encoders with no pad held or selected | As gold knobs | As gold knobs |
| Learned MIDI controls and MIDI Follow | As gold knobs | As gold knobs |
| Incoming expression, values received on a melodic track's MIDI input channel, performance pads | A live override | A live override |

- `ParamCollection` decides which layer a control edits.
- A menu editing a fixed parameter's clip value reads it with `ParamSet::getClipValue()`, so turning a knob starts
  from that value rather than the momentary automated one.
- Editing a clip value reads no automation nodes. The nodes, the current automation offset and interpolation stay
  intact, so playback follows the shifted curve.
- Undo records such an edit as the clip value alone (`ConsequenceClipValueChange`), whatever automation the parameter
  has. The edit changes no node, so its record copies none.
- Removing automation from an inactive MIDI clip updates its parameter state without sending its clip value to the
  active output.

### Deleting automation and undo

- Deleting automation clears its offset and reveals the clip value underneath.
- Undo snapshots the clip, effective and unclipped curve values, plus the node reference and the nodes.

### Automation nodes

- Nodes store signed 64-bit offsets from the clip value in memory. Changing a clip value shifts the whole curve
  without rewriting the nodes.
- Interpolation works on those offsets and clamps only the resolved audible value, so a shifted ramp keeps
  progressing even beyond a parameter limit.
- Unbound temporary parameters and clipboard nodes use a zero reference, keeping the existing absolute-value paste
  behaviour across parameter types.
- Clipboard nodes hold whole, unclamped values, so a pasted curve past a parameter's range keeps its shape.
- Pasting over every node keeps the curve's current value, which lives with the nodes.
- Append and stolen-node operations translate between source and destination references to preserve their sound.

### Writing automation regions

- Writing a region over the whole loop, or recording into a loop shorter than the recorder's clearing window,
  deletes the automation, then sets the value, and notifies once the value is in place. A route left without effect
  isn't deleted with another cable moved under the value.
- The automation editor writes each pad's region once, then looks the route up again, as the write can delete it.
- The nodes it re-creates either side of an edited pad keep their whole values, which may lie past the parameter's
  range, as does the current value when it comes from one of them.
- Shortening a clip past all but one of a curve's nodes deletes the curve, and keeps the value playing as the clip
  value.

## Persistence

### Preset files

- Preset files keep the existing format: each parameter attribute holds its effective value, and the file itself
  is the baseline.
- Saving a preset omits the song's historical baseline, so loading it establishes its saved sound as a fresh
  baseline.

### Song files

Each parameter's whole state is one versioned string, so a loader never combines fields written at different times.
Older firmware doesn't read these strings, as with newer note data, so songs give community firmware 1.4.0 as the
earliest compatible firmware, and earlier firmware refuses to load them.

#### Format, version 1

```
string := "1:" value node*
value  := 8 hex digits                 (a value that fits in 32 bits)
        | "w" 16 hex digits            (a wider one)
node   := 8 hex digits value           (position, with bit 31 set if interpolated; offset)
```

- Values are two's complement.
- The first value is the unclamped clip value. Each node's offset is from the clip value, clamped as the parameter's
  own value is.
- A value which doesn't fit in 32 bits, such as a clip offset carried past the parameter's maximum, is written as
  `w` and 16 digits: `1:w0000000080000000`.

#### Tags and keys

| Written as | Holds |
| --- | --- |
| `layeredPatchedParams`, `layeredUnpatchedParams` | A clip's fixed parameters, one attribute each, keyed by `params::paramKeyForFile()` |
| `amountLayered` | A patch cable's string |
| `valueLayered` | A MIDI CC entry's string |
| `<name>Layered`, e.g. `pitchBendLayered` | An expression parameter's string |
| `presetPatchedParams`, `presetUnpatchedParams` | An output's fixed-parameter baselines, by parameter key, in decimal |
| `presetPatchCables` | An output's route baselines, by route name, in decimal |
| `presetPatchCablePolarities` | The polarity of each route baseline known to have one, by route name: `bipolar` or `unipolar` |
| `presetMidiValues` | An output's CC baselines, by `p` followed by the CC number, in decimal |

- `params::paramKeyForFile()` gives the name `paramNameForFile()` gives a parameter, and `tempo` for the song's
  tempo. A compile-time check ensures each parameter of a collection has a name of its own which maps back to it.
- A few keys differ from the legacy attribute names, because the legacy names depend on where the attribute is
  nested. For example, a sound's legacy `volume` attribute is the `volumePostFX` key, and `attack` in `<envelope1>`
  is `env1Attack`.
- A route is named by its destination parameter, then its sources from the nearest to the destination, joined by
  `.`, such as `lpfFrequency.lfo1` or `lpfFrequency.lfo1.envelope2`.
- The legacy parameter attributes aren't written in songs.

#### Writing

- Each string is written from a copy of the parameter taken before the parameter's first write, as writing can run
  playback and MIDI input.
- Copying a parameter to write announces no change (`UnannouncedParameterChanges`), so saving makes no collection
  resolve its render values again.
- A song saves each route's polarity from the cable whose curve it copies, before writing any of that route, so MIDI
  input run by the write can't pair one cable's polarity with another's strength.
- A route gone by the time it's written, e.g. cleared, is written as a route the clip lost, so the routes
  controlling its depth keep their curves. A depth route gone by then isn't written.
- A song keeps a route controlling the depth of a route a clip lost, e.g. to a linked clear, under that
  route marked `absent`, which loads as no route and takes no cable, so its automation survives. A preset, which
  would load such a route as nothing, doesn't write it.
- Saving a song doesn't change the song baseline.

#### Loading

- A curve's current value isn't saved. Playback sets it from the curve, and a loaded curve starts at its value at
  the loop start.
- A MIDI clip's CC instead starts at its clip value, as the legacy format loads it. What an external synth last
  received is unknown, so the first playback start after loading which can send, e.g. with the output not muted,
  sends each automated CC's value, even one unchanged.
- Nodes at or past the timeline limit a loader reads up to are dropped.
- A string which isn't version 1, or is cut short before its clip value, leaves the parameter as it was. A node
  whose offset is out of range ends the curve there. A saved value beyond 2^52 is rejected.
- Loading fails, rather than losing values, when there isn't memory to hold them:
  - a curve a loader can't hold every node of. Readers which return no error report it to the deserializer, which
    the load checks once the file is read;
  - a song whose song baselines can't be held;
  - a MIDI preset or song whose CC baselines can't be held;
  - a song whose synth baselines can't be held.

#### Missing baselines

- Every fixed parameter has a baseline. A loaded song names each one. One it doesn't name, as in a song saved before
  baselines, takes the value of the first clip bound to the output.
- A patch route or CC either is in the preset or isn't, so one a saved table doesn't name has none, which reads as
  zero.
- A route's baseline keeps its polarity too: the polarity of the first clip bound with the route, unless a preset
  save gives it the saved one. A song saves it in a tag of its own, which firmware reading only the strengths skips.
  A route whose polarity a song doesn't name, e.g. one saved before polarities were, takes that of the first clip
  bound with it.
- If a song has no route or CC table, they're taken from the first clip, as for fixed parameters.
- Older files use their saved instrument or default values as the baseline, or the first associated clip's values
  if no instrument defaults were saved. Loading never rereads a preset file to guess a lost original baseline.
- MIDI vector relocation and patch-cable sorting rebind AutoParams to their moved clip values.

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

A real save shows the same change. `TEMPOTEST.XML`'s song tempo automation, saved before
and after:

```xml
tempo="0x0000BB8000002EE0000000000000177000000060"
tempo="1:00002EE0000000000000000000000060FFFFE890"
```

Before, the current value `0xBB80` comes first, then the nodes 12000 at tick 0 and 6000
at tick 96. After, the clip value is 12000, and the nodes are offsets of 0 and −6000.

### Saving a preset

After a successful instrument preset save, its saved values become the in-memory baseline.

#### What moves

| Saved with the preset | Values | Undo records |
| --- | --- | --- |
| The saved clip or drum row | Kept | Unchanged |
| Every other clip, drum row and backup of the owner | Keep their offsets and relative curves, so they move with the new baseline | Earlier edits shift by the same amount, so undoing one restores its earlier offset against the new baseline |

- The owner's backed-up managers, such as removed kit rows, are bound too, and gain any parameter the save adds to
  its clips.
- Saving a kit row as a sound preset rebases that drum the same way.

#### Routes and CCs

- Clips lacking a saved MIDI CC or patch route gain it with no offset, so it follows the baseline, even if the save
  doesn't move the baseline. An active clip's sound then recalculates its patching to the route, as when one is
  deleted.
- Routes in the baseline table which the preset didn't save, or saved at zero, get a zero baseline. As after any
  edit, a clip's cable is then removed only if its offset and automation are also zero; otherwise it keeps its
  offset. Backed-up managers drop such a route too.
- A preset holds, and records as the baseline, the strength rendering plays, so a layered value beyond the playable
  range is saved at the limit.
- A route controlling the depth of a route saved without strength loads as nothing, so the save records it at zero.
- A route the save creates in another clip takes the polarity written to the file, which the save records with its
  strength.
- A CC the saved clip lacks is saved at its baseline, and clips lacking it gain it too.

#### All or nothing

- A save checks that every manager has room for the routes it adds, counting the slots of the routes it clears
  there, and clears those before adding any.
- It allocates every MIDI CC a clip lacks before changing any baseline, making room for all the saved CCs in every
  clip before creating any, so running out of memory changes none.
- Storage for every parameter is prepared first, and if that fails no baseline changes. The file is still saved and
  the error is reported.

#### The saved values

- Preset saving temporarily records the exact values serialized (16 bytes per entry on ARM, holding a route's
  polarity, plus array capacity), then releases the record. Automation advancing during SD IO therefore can't
  change the new baseline.
- Entries are keyed by collection address and parameter ID, not by the parameter's own address, because file IO
  runs the audio and MIDI routines, which can move parameter storage.

## Validation and costs

See [the parameter tests](../../tests/unit/parameters/README.md) for the CI-executable production-code tests.
Emulator A/B/C inspection uses layout offsets compiled from each revision, not assumed shared object layouts.

### Memory

| Item | Size on ARM | Notes |
| --- | --- | --- |
| `AutoParam` without automation | 8 bytes | Only its lazy curve pointer and clip-value binding |
| Clip value (`ClipParamValue`) | 12 bytes | Its offset, normally as the difference of two int32 endpoints |
| Curve runtime value | 24 bytes | The full-width offset, its cached base and result, and the baseline version it was evaluated against |
| `ParamNodeVector` | 104 bytes | Before allocator rounding, including the pointers to a ramp its collection holds |
| Automation node | 12 bytes | `ParamNodeOffset` packs the offset into 56 signed bits after the interpolation flag |
| Resolved render value | 4 bytes | One per fixed parameter, and one per patch cable slot |
| Patch-route baseline | 8 bytes, plus 2 bits | Route ID and strength, and its polarity if known. 32 per audio output or sound drum, with its fixed baselines |
| Preset-save record entry | 16 bytes | Plus array capacity, only while a preset saves |
| Clip value undo record (`ConsequenceClipValueChange`) | 64 bytes | An edit or reset of a clip value alone, copying no curve |
| Parameter undo snapshot (`ConsequenceParamChange`) | 96 bytes | Plus a copy of the curve, 104 bytes and 12 a node, for an edit of automation |
| `PatchingReservation` | About 800 bytes per patch cable set | Only until the operation which reserved it ends |

- Detaching or rebinding saturated values can need more than 33 bits. A second pointer tag then stores a signed
  64-bit offset in the clip value's same two words, preserving the full unclamped value without growing the object.
  The zero-offset tag still gives a direct shared-baseline read.
- Automation playback state is allocated with the node vector, only when needed. The binding and standalone value
  stay with `AutoParam`.
- Offsets saturate rather than wrap.
- All parameter storage keeps the allocator's power-of-two size classes, so freed blocks can be reused by later
  allocations rather than fragmenting the heap.
- The collections a `ParamManager` sets up together (unpatched, patched and patch cable sets) share one allocation,
  as they're always moved and freed together. Expression parameters, which come and go separately, have their own.
- Preset arrays and additional firmware code still consume memory. Emulator A/B measurements must include those
  costs as well as heap allocations. Hardware rendering performance needs separate verification before release.

### Cloning and undoing curves

- Cloning copies curve data into independent storage. `AutoParam::cloneFrom()` resets interpolation increments and
  override timing; `AutoParam::beenCloned()` clears override timing.
- Undo swaps curve ownership while keeping the owning parameter's clip binding and live interpolation and override
  context.

### Evaluating curves

- A curve reuses its evaluated value while the global baseline version (`parameter_baseline_epoch`) is unchanged, so
  automation ticks and render reads of automated parameters don't read the clip or baseline layers.
- `ClipParamValue` edits, binding changes and baseline writes advance the version. Code that writes baseline storage
  directly must call `parameterBaselinesChanged()`.
- A control edit of a clip value is the exception, since only its own parameter reads it.
  `ParamCollection::setValueFromControl` writes it with `setValueForOwner()`, and the collection's
  `clipValueChanged()` updates just that parameter's curve, held ramp and resolved value. Collections without
  resolved values announce the change globally instead. Turning a knob therefore doesn't make every curve evaluate
  and every collection resolve again.
- Attaching, copying or structurally editing a curve marks its evaluation as unchecked, so an emptied curve reads as
  unautomated.

### Resolved render values

Rendering reads resolved values rather than the layers. Each fixed parameter set keeps one int32 per parameter, and
each patch cable set one unclamped strength per cable slot, holding the value its parameter resolves to through
the automation summary.

- A second global version, `parameter_value_epoch`, advances whenever any parameter value may have changed:
  - every baseline change;
  - every curve or standalone value change;
  - gaining or losing a curve, or an automation summary bit;
  - `setupPatching()`.
- A render read whose collection was resolved at an older version first resolves the whole collection again.
  Otherwise a render read is one load.
- Playback doesn't advance the version for the parameters it moves. A tick writes the parameter's resolved value
  directly, and the collection playback loops (`processCurrentPos`, `setPlayPos`, `grabValuesFromPos`) hold a
  `ParameterPlaybackScope` naming the parameter they advance and its resolved value, so its changes are written
  there instead of announced.
- Any other value change, including one made during a notification from the loop, is announced. Code that changes
  a curve or standalone value must do so through the `AutoParamData` mutators, which announce or record the
  change.
- So while a song plays without edits, nothing is resolved again, and an edit costs one resolution of each
  collection that renders afterwards.
- Building with `PARAMETER_RESOLVED_VERIFY` defined checks every resolved read against the layers, and counts
  reads, mismatches, version changes and resolutions in global variables for emulator inspection.

### Held ramps

A curve's memory is separate from the arrays that rendering reads, so it's rarely in cache when playback next
advances it.

- While a bound, current curve ramps by a 32-bit step per half tick and stays below its limits, its collection
  holds the ramp: the parameter's resolved render value is its current value, and a step array, allocated on the
  collection's first tick and indexed like the render values, holds its step. Ticks then advance only the render
  value.
- The curve records where its ramp is held. Its offset is brought up to date (the held value minus the base it was
  evaluated against) whenever anything else obtains the curve through `LazyParamNodeVector::get()`. Node queries,
  which don't involve the value, leave the ramp held.
- Patch cable sets store held ramps before moving cables between indices.
- A collection's tick loop only advances held ramps if no baseline has changed since its previous tick. Otherwise
  each parameter takes the general path, which stores the ramp and evaluates the curve again.
- Only collections with interpolating automation pay for the step array.

### Notifications

- Playback ticks pass the value they produced to `ParamCollection::notifyParamValueModified`, so a notification
  doesn't read the layered value again in each collection layer.
- Other callers use `notifyParamModifiedInSomeWay`, which removes the automation offset of a parameter that lost
  its automation, then reads the new value once.

### Code placement

- Code that runs only on load, save, clone, undo/redo or a user edit runs from SDRAM, leaving internal RAM for the
  audio path.
- The linker script places serialization there, as it does GUI code: any function named `*ToFile` or `*FromFile`,
  or taking a `Serializer` or `Deserializer`. Other such code is marked `PLACE_SDRAM_TEXT`.
- `PLACE_SDRAM_TEXT` must never be used on code that can run while rendering.

## Song baselines

### Owner and capture

- The song's `GlobalEffectableForSong` owns its baseline.
- New songs capture their initialized values. Loaded songs capture their saved, resolved song values after loading
  and migration, so each load establishes a fresh baseline.
- Song value offsets become zero, except for hidden overshoot kept by the saved string.
- Song parameters are saved as strings like any clip's. Historical song baselines aren't saved.

### Automation

- Song automation stays relative to the independent song value, except tempo automation, which holds absolute
  tempos. Changing the tempo value never moves it.
- Leaving arrangement playback clears the current automation offset and reveals the song value, including edits or
  resets made during playback.
- Loading a song clears it too, as the song loads into session playback. The tempo then follows the clock the file
  saved.

### Tempo and the clock

| Change | Effect |
| --- | --- |
| A tempo edit | Sets the value of unautomated tempo. Like any live input, it overrides automated tempo until the next node, or records it. |
| Tap tempo, or tempo taken from an audio clip | Sets the clock exactly. The value of unautomated tempo follows. |
| Tempo undo or redo | Restores the value together with the timer period. |
| A reset which changes the tempo value | Leaves tempo automation's absolute tempos unchanged and forces a clock refresh. Otherwise an exact tapped clock is kept. |
| Leaving arrangement playback | Refreshes the clock unless it already plays the song tempo, so an exact tapped clock is kept. |
| Removing song tempo automation | Refreshes the clock immediately, so the value applies even while playback is stopped. |

- A clock set by a tempo edit, tap tempo, an audio clip or undo keeps playing over automated tempo until the
  automation's value next changes.
- Clock-facing reads clamp a nonpositive tempo, which only a damaged file could hold, to 0.01 BPM, without altering
  stored curves.

## Reset Param Values

### What it resets

The Actions menus of sounds, kits, audio clips, MIDI/CV instruments and the song offer **Reset Param Values**, with
the same confirmation UI as Reset Settings. Cancel leaves all values untouched.

- Confirm restores the clip-value layer to its baseline, without changing relative automation nodes, the current
  automation offset or interpolation state.
- Outside the song menu, it applies to the parameter manager being edited: the current clip, or the selected drum.
  It doesn't reset other clips sharing the output.
- Song Actions applies only to song parameters.
- It's a parameter-value reset, not a reload of sample files, oscillator types or other preset configuration.
- It includes MIDI CCs and patch strengths. It removes new unautomated routes whose baseline strength is zero, and
  recreates missing baseline routes when there's capacity, with the baseline's polarity. Automated routes keep their
  curves, even with a zero clip value.
- Expression parameters have no baseline and are excluded.
- With Track Link, it still resets the current clip's offsets to the current shared baseline.

### When it's refused

A reset is refused before any value changes:

- when it couldn't be undone, for lack of memory or while recording the arrangement;
- without memory for the baselines it resets to;
- without memory to rebuild the clip's patching, which it reserves before changing anything, so a route it deletes
  can't stay in its slot, playing nothing;
- when its baselines may hold edits: they were taken after an earlier bind failed for memory, e.g. setting up a new
  song or loading a MIDI clip. Until a preset save sets them all again, Reset refuses them. A clone of the output,
  e.g. one an audio overdub creates, takes whether its baselines may be late, and marks them late when it can't
  hold them.

### Undo

- A reset is one undoable action. Every value it changes is recorded first, as its clip value alone
  (`ConsequenceClipValueChange`): a reset leaves curves as they are, so its record copies none of their nodes.
- The song's tempo automation is absolute, so a reset of its clip value rebases the nodes to keep the tempos they play.
  Undo and redo give back the clip value the same way.
- Undo deletes a route or CC the reset recreated, failing without memory to rebuild the patching rather than
  leaving it. Redo recreates it, giving a route the polarity the reset did.
- Undo restores the polarity a deleted route had, even if the default polarity has changed since.
- Undo gives back a route the reset deleted at zero strength, with its polarity. Restoring its value alone would
  delete it again, as a route without automation, offset or baseline.
- A reset which fails partway, e.g. without memory to recreate a route, keeps its action with only what it changed.
  Undo and redo leave alone a route or CC it didn't create.
- A reset which fails before changing anything, e.g. without a slot for the only route it recreates, keeps no
  action and leaves the redo history, as one with nothing to change does. Only a reset which changed something
  replaces the redo history (`ParamManager::resetValuesAsAction()`).
- Undoing a song reset which changed the tempo also restores the tempo clock. One which left the tempo alone doesn't
  touch the clock, as tempo automation may have moved it since.
- The clock, and the tempo it caches from the automation, are restored once the rest of the action, including the
  tempo's value and curve, has reverted (`Consequence::actionReverted()`), in either direction.

## Track Link

### Overview

Sound Actions includes a per-output **Track Link** toggle, off by default. While it's on, normal parameter controls
display and edit the output's baseline. Every clip using the output keeps its own offsets and relative curves, so
its values move with the shared baseline.

- It covers MIDI CCs, patch strengths, audio and kit global parameters, and the corresponding sound drum across kit
  clips. Song and expression parameters are unaffected.
- Live automation recording and explicit automation-region editing stay clip-local.
- Turning the toggle on or off doesn't change any parameter values.
- The toggle and the edited baselines are saved with the output in the song. Like the track's other settings, the
  toggle is kept when the track's instrument or output is replaced.
- Toggling it sends MIDI Follow feedback for the layer the next CC will edit.

### Linked edits

- A linked edit updates the active clip, even when made from a different clip.
- It creates a missing MIDI CC or patch route in the other clips and in the owner's backed-up managers. A created
  parameter inherits the baseline with a zero offset.
- A route the edit creates takes the polarity of the edited clip's route. Where the edited clip lacks it too, a
  route the patch cable menu creates takes the polarity the menu shows (`Output::CreatedRoutePolarity`), and any
  other takes its baseline's, as a reset recreating it would. Routes clips already have keep theirs.
- The baseline keeps the polarity the edit gave the routes it created, so Reset recreates the route with it.
- A clip a bind failed for, e.g. on load, binds before the edit reads the baseline it replaces, capturing that
  baseline from the clips' values, so undo restores it rather than zero.
- Every clip binds again once the parameter has a baseline slot, so a route a clip created on its own, bound to a
  zero baseline until then, moves with the edit.
- Setting an unchanged shared value still creates the route or CC in clips which lack it.
- A sound template, gold knob or learned MIDI knob leaves a route the edited clip lacks to the linked edit, which
  creates it in every clip once all of them have room.
- A route a clip creates on its own, e.g. for an automation lane, follows the shared strength.
- A learned MIDI knob sent its current position recalls a route's full shared strength in every clip lacking it,
  whichever clip receives it. The routes it recreates take the polarity of the receiving clip's route.
- Without Track Link, a control of a patch route a clip doesn't have reads zero, as the route plays nothing there,
  and editing it creates the route from zero.

### Capacity and memory

- Patch-route capacity and allocation failures are reported before the shared value changes.
- A linked MIDI CC edit makes room for the CC in every clip before creating it in any.
- Creating a route without memory to rebuild a clip's patching keeps the patching the clip had, and fails the edit.
- Deleting a cable without memory to rebuild the patching keeps it, playing nothing if it has no effect.
- A `PatchingReservation` allocates, before anything changes, the destination tables of every patch cable set a
  linked edit, a recall, an undo or a preset save will add routes to or delete routes from, so no rebuild can fail
  midway. A reserved set rebuilds into the same full-size tables, which are shortened to fit when the reservation
  ends.

### Sound templates

- A template reserves its cables' patching before changing anything, so its deletions can't fail.
- With Track Link, it checks that the routes it adds fit, together, in every clip sharing the sound, and in the
  sound's table of shared strengths. Without Track Link, it checks the edited clip has room for them.
- The check first binds every clip to the shared strengths. Baselines a bind left uncaptured, after it failed for
  memory, fill the table with the clip's routes, so they are counted before the template deletes any.
- It binds them even for a template adding no routes, e.g. MPE. Its parameter edits would otherwise bind them, and
  could fail for memory after the template had changed its envelope modes.
- With Affect Entire, every drum of the kit with a row in the clip is checked before any changes.

### Clearing a route

- Setting a route's shared value to zero needs no capacity: clips without the route already follow a zero
  baseline. Clearing a route without a baseline slot needs no slot.
- It deletes the route from each clip it leaves without effect, reserving memory to rebuild their patching first,
  so it deletes the route from all of them or, without the memory, changes nothing.
- A zero baseline deletes routes left without effect from the owner's backed-up managers too, as they aren't
  notified like live clips.
- Zero-strength routes with a local offset are kept through saving and loading, since later shared edits can make
  them audible again.
- Reusing a zero baseline slot detaches only the routes bound to that slot.

### Undo and redo of linked edits

- Linked edits have a shared-baseline undo record, independent of automation-node snapshots. Linked sound-menu
  edits take part in undo, and during normal recording, linked edits share the recording transaction.
- Each linked edit's record notes, before its first edit, which clips and backups have the route, and its polarity
  there. Undo and redo restore exactly that:
  - they recreate the route only where it was;
  - they give it its polarity wherever it was;
  - they delete a route the edit added, unless something has given it an offset or automation since.
- Undoing or redoing an action first deletes the routes each of its edits added, so a route it restores can use a
  slot another edit frees. Then its edits returning a route to zero revert, freeing their baseline slots.
- A route whose baseline slot later edits reused reclaims a zero slot first, which routes that kept a local offset
  follow again.
- Setting an unchanged shared value which creates missing routes is recorded the same way. A route created or
  recreated, or given back its polarity, without its baseline moving, updates the active clip's sound.
- A linked MIDI CC edit is recorded for undo only once every clip has the CC, so one without memory for it leaves
  the redo history.
- An edit without memory for a snapshot is undone and redone by creating the route wherever it's missing, as the
  edit does. Undo without memory to note the routes for redo still restores the snapshot; redo then creates the
  route wherever it's missing.
- When a preset save moves a baseline, linked-edit undo records shift by the same amount, so undoing or redoing a
  linked edit still moves the baseline as much as the edit did.

### Reserving undo and redo

Undo and redo reserve what an action needs in `ActionLogger::revert()`, before any consequence of the action reverts
(`Consequence::reservePatching`), and hold it until the whole action has reverted. Without it, the undo or redo is
refused with nothing changed, keeping the action and the history where they were.

| When the action | It reserves |
| --- | --- |
| Gives a clip a route, or takes one away | Memory to rebuild that clip's patching |
| Restores a route: a parameter snapshot's or clip value record's, a reset's redo, or a linked edit's undo or redo | A free cable slot as well |
| Deletes a route before creating others | Credit for that route's slot, for the routes created after it |
| Redoes a reset which recreated MIDI CCs | Room in each clip's CC array for all of them, which undo deleting a clip's only CC frees |
| Restores a row's parameters held in the song's backed-up managers, e.g. redoing a kit clip's creation | All of the above, for the row they go back to |
| Reverts a linked edit which had no memory for its route snapshot, so sets the value as a linked edit does | A free slot in each clip lacking the route. Clearing a route with a shared strength instead credits the slot of each route it deletes, as it does so before the action's later changes restore theirs |
| Restores a shared strength the owner's table has no slot for | A free slot in the table, or one at zero strength, counting those the action's clears zero first, and not those another of its changes restores |

A route an action deletes before creating others is one of these:

- one a reset's undo deletes;
- one whose snapshot or clip value record restores no automation, offset or baseline, e.g. redoing a reset which
  exchanged routes;
- one a linked edit added. The first linked edit of the action to revert deletes every linked edit's added routes
  before any restores one.

### Controls

#### Mod-encoder indicators

- While playback is stopped, indicators show the same layer as normal controls: the clip value with Track Link off,
  or the shared baseline with it on.
- During ordinary playback, linked indicators keep showing the shared baseline, rather than following each clip's
  different automation.
- Recording and explicit automation-region editing keep their automation indication. Unlinked playback keeps its
  existing automation display.

#### Automation parameter editor

- Either mod encoder edits the clip-value layer when no pad is held or selected, with the same routing as in clip
  view: the clip value normally, the shared baseline with Track Link on, and clip-local automation during recording.
- Holding or selecting a pad still edits its automation region.
- The graph keeps the relative curve and moves with value edits. Stopped readouts and LEDs show the value being
  edited.
- A turn which leaves the knob position unchanged, e.g. past the end of the range, writes nothing, so a value
  saturated past the range keeps its hidden part.
- A patch route's knob position shows the strength rendering plays, even where its layered value exceeds it.
- With two pads selected, an encoder turn rewrites only the ramp between the endpoints, leaving the other endpoint
  whole.

#### MIDI Follow

- Feedback reports the layer an incoming CC edits: the shared baseline with Track Link on, otherwise the clip value.
- An edit of a route the clip lacks sends feedback for that route only.
- Only automation feedback without Track Link follows the live automated value.

#### Other controls

- While a quantized stutter runs, its rate control edits the stutter's centred clip value, even with Track Link on.
- Expression controls and incoming expression remain live overrides, even with Track Link on.
- Non-automatable controls keep their automation restriction during region edits.

## Control access boundary

### Control API

Normal parameter controls call `ParamCollection::getValueForControl(id, context)` and
`setValueFromControl(value, parameterContext, position, length)`. The context needs a parameter ID and collection,
not an AutoParam pointer.

| Edit | Selects |
| --- | --- |
| A nonzero region length with a timeline | An explicit automation edit |
| With Track Link on | The shared baseline |
| Recording, or expression | Live automation input |
| Any other | The clip value |

- Baseline edits and unchanged clip values return before the dispatcher resolves AutoParam.
- Changed clip-value edits still access automation, for undo and effective-value notifications.
- Automation drawing in the editor calls `setValueForRegion` explicitly. Empty regions are skipped, including
  endpoint remainders at the smallest zoom, so drawing can't fall through to clip-value or shared-baseline editing.
- Fixed, MIDI and cable reads share the production `readControlValue` operation. Baseline and clip reads don't
  dereference AutoParam, and MIDI reads don't create missing CC entries.

### Render API

Audio rendering uses a separate read-only API, reading the resolved values described under
[Resolved render values](#resolved-render-values). Patching reads cable strengths with
`PatchCableSet::getStrengthForRender`.

| Route | For | Cost |
| --- | --- | --- |
| `ParamManager::getPatchedValueForRender`, `getUnpatchedValueForRender` | Isolated reads | Checks the value version, then one load |
| `patchedRenderValues()` or `unpatchedRenderValues()` once, then the returned reader's `get()` | Repeated reads within a render operation | One load |

- Only ParamManager can construct a `ParamRenderValues` reader, pairing the set with its own automation summary.
- The reader brings the set's resolved values up to date when it's made, then reads them directly, and playback
  keeps them current. So it mustn't be kept across any other parameter value change, nor across collection
  replacement, cloning or song loading.
- The resolved values live in the `ParamCollection` base, so these reads need only `param_render_values.h`.
- Render readers must not be used to choose which value a control edits. That decision belongs to the control API.

### AutoParam access

- AutoParam privately inherits `AutoParamData`, so its node vector and playback state change only through
  AutoParam's own operations: evaluated reads, scalar inspection, serialization, curve editing such as
  `setValueForRegion()` and `deleteAutomation()`, and the setup, ownership and playback operations its owners use.
- Ordinary parameter controls use ParamCollection rather than AutoParam's live setters.
- `nodeAt()` returns `const ParamNode*`. Node counts, searches and allocation identity expose no mutable vector or
  playback-state pointer.
- `AutoParamData` contains the independently owned data algorithms from `auto_param_value.cpp` and
  `auto_param_storage.cpp`. AutoParam returns only `const AutoParamData&` from `data()`, so a caller can't convert a
  live AutoParam to mutable data or use that view to edit nodes.
- Standalone data objects remain usable for production data operations and unit tests. Tests exercise these exact
  production implementations, not copies, and have no test-only friendship. MIDI tests exercise the real owning
  entry and vector APIs for loading, playback and cleanup.
- C++ assertions check the inaccessible constructors, private setters, immutable live data view and hidden node
  storage.
- The interfaces contain only transient references and inline forwarding methods. They add no per-parameter fields
  or virtual dispatch, and compile-time size and layout assertions keep AutoParam's two-pointer representation.
- As elsewhere in the firmware, these boundaries don't defend against deliberate `const_cast` or
  `reinterpret_cast` misuse, or against independently modifying an owner's ClipParamValue.

## Making changes

These are the practices the parameter layers were built and reviewed with. Follow them for later changes, so the
code, its tests and this document stay consistent.

### Triaging an issue

1. **Reproduce it first.** Write a host test which fails on the current code, using the production classes (see
   [Tests](#tests) below). Where the code isn't built for the host, e.g. the clip loader or the sound editor, trace it
   through the source instead, and say that it was traced.
2. **Decide where it comes from.** Compare against the code the change was based on:

   | The issue is | Then |
   | --- | --- |
   | Introduced by the parameter layers | Fix it in the commit that introduced it (see [History](#history)). |
   | Already in firmware before the parameter layers | Explain it, and fix it only if it's decided to. A fix goes in its own commit, before the parameter commits, so it isn't hidden among them. |
   | Deferred, either way | Add it to [Deferred issues](#deferred-issues), with why it was left and what a fix would take. |

3. **Look for the same bug elsewhere.** A finding is usually one instance of a pattern. Check:
   - every path to the same operation: menus, gold knobs, learned MIDI knobs, MIDI Follow, templates, the automation
     editor and recording;
   - both directions of undo, and a redo after it;
   - each owner: synths, kit rows, audio clips, MIDI and the song;
   - the clip being edited, its siblings, and the owner's backed-up managers;
   - fallback paths, e.g. an undo record without its route snapshot.

### Resolving it

- **Fix the cause, at the layer that owns the decision.** `ParamCollection` decides which layer a control edits;
  `Output::setPresetParameter()` makes linked edits; a `Consequence` reverts its own changes.
- **All or nothing.** An operation which can't complete must change nothing and report why. Check capacity and memory
  before changing anything, and reserve what the change will need:
  - patch cable slots and destination tables with a `PatchingReservation` (`addRoute()` for a route created,
    `removeRoute()` for one deleted first);
  - MIDI CC room with `MIDIParamVector::reserve()`, counting every CC the operation creates.
- **Undo and redo check before they start.** A consequence reserves in `Consequence::reservePatching()`, which
  `ActionLogger::revert()` calls before the action leaves its list. Nothing may fail after that, as the logger then
  discards the earlier history. Count what each consequence needs in the order the action reverts them.
- **State derived from several consequences** updates in `Consequence::actionReverted()`, once all of them have
  reverted, as the tempo clock does.
- **Record only what the change changes.** An undo record holds the state its change replaces and nothing more, so
  undo and redo reflect the nature of the change and need no memory for state it leaves alone. An edit or reset of a
  clip value records the value (`ConsequenceClipValueChange`), not the curve a whole-parameter snapshot
  (`ConsequenceParamChange`) would copy.
- **Keep the audio path cheap.** Never allocate while rendering, or on a clip launch. Code that runs only on load,
  save, clone, undo/redo or an edit goes in SDRAM, through the linker script or `PLACE_SDRAM_TEXT`, which must never
  be used on code that can run while rendering. Render reads stay one load of a resolved value. Measure a change's
  cost in memory and CPU, including object sizes on ARM: a new member should use existing padding where it can.
- **Keep files compatible.** Bump the string version for a format change rather than reinterpreting an old one.
  Convert an old file's values as they're read, together with their nodes, before an output takes a baseline from
  them.
- **Don't widen the change.** Leave unrelated issues for their own change, and record them as deferred.

### Tests

- **Production code only.** Tests compile the production sources; only external services, such as the UI, file IO,
  MIDI and the allocator, are faked, and those fail if called unexpectedly. Never copy firmware code into a test.
- **Every fix gets a test which fails without it.** Check that by removing the fix, rebuilding and rerunning the test,
  then restoring the fix. A fix which can't be host-tested says so, and is checked by the ARM build.
- **Run out of memory everywhere.** For an operation which allocates, loop over every allocation point with
  `failAllocationAfter()`, or `failAllocationsAfter()` for containers which retry a smaller size, and check it either
  completes or changes nothing and reports the failure.
- **Check the history.** For undo and redo, check that a refused one returns false, shows the error, and keeps the
  action and the earlier history where they were.
- **Name tests as the behaviour they check,** as a sentence, e.g. `UndoingALinkedClearWithoutASlotForTheRouteIsRefused`,
  with a comment giving the case and why it matters.
- **Document them.** Add the test to its category in [the parameter tests' README](../../tests/unit/parameters/README.md),
  and to the bugs table there if it guards against a bug found.

### Documentation

- Update this document, and the tests' README, in the same commit as the behaviour they describe.
- Keep the structure: sections and subsections, tables for comparisons, bullets for lists. No long paragraphs.
- Describe the code as it is at that commit, not a later one.

### History

- Each fix goes into the commit that introduced the issue, so every commit stands on its own. A fix to behaviour
  already on `main` goes in a commit of its own, before the parameter commits.
- The review branch carries the same changes as incremental commits on top, with the same final tree.
- Every commit must pass on its own:

  | Check | Passes when |
  | --- | --- |
  | `clang-format` | It changes nothing in the commit's changed files. |
  | ARM build (`deluge`, Release) | It builds with no new warnings. |
  | Host tests (`UnitTests`, `ParameterTests`, and all of `ctest`) | They all pass. |
  | `clang-tidy` on the changed lines | It reports nothing new. |

- Run the parameter tests on Linux too, where CI runs them, when a change touches the test fixtures: uninitialised
  values can pass on macOS and fail on Linux.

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
`presetPatchCables` and `presetMidiValues`), as decimal values, separately from each clip's layered strings, with
route polarities by name (`presetPatchCablePolarities`). Putting the baseline into the clip strings would repeat it in
every clip and need a rule for which clip's copy wins on load; writing it in the same `1:` hex form as clip values is
possible. Left as it is for now.

#### Earliest compatible firmware

Layered songs record `earliestCompatibleFirmware="c1.4.0"`, so community firmware before 1.4.0 refuses them.
Development builds of 1.4.0 from before the layered format can't be told apart and would try to load them; that's
accepted.
