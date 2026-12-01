/*
 * Copyright © 2017-2023 Synthstrom Audible Limited
 *
 * This file is part of The Synthstrom Audible Deluge Firmware.
 *
 * The Synthstrom Audible Deluge Firmware is free software: you can redistribute it and/or modify it under the
 * terms of the GNU General Public License as published by the Free Software Foundation,
 * either version 3 of the License, or (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY;
 * without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License along with this program.
 * If not, see <https://www.gnu.org/licenses/>.
 */

#pragma once

#include "model/consequence/consequence.h"
#include "model/model_stack.h"
#include "modulation/automation/auto_param.h"
#include <cstdint>

class ConsequenceParamChange final : public Consequence {
public:
	ConsequenceParamChange(ModelStackWithAutoParam const* modelStack, bool stealData);
	Error revert(TimeType time, ModelStack* modelStackWithSong) override;
	// Restoring a patch route which has gone, e.g. one a reset deleted, creates it, rebuilding its set's patching.
	bool reservePatching(TimeType time, ModelStack* modelStackWithSong, PatchingReservation& reservation) override;

	union {
		char modelStackMemory[MODEL_STACK_MAX_SIZE];
		ModelStackWithParamId modelStack; // TODO: yikes, is this safe? What about NoteRow pointers etc?
	};
	AutoParamState state;
	// NoteRows are stored by value and move when rows are added or removed. Point a copied stack whose
	// collection belongs to a NoteRow at that row again; false if the row is gone, with its parameters.
	static bool refreshNoteRowPointers(ModelStackWithParamId& modelStack);
	// Whether a collection is in one of the song's backed-up managers, e.g. a deleted clip's row's, which redoing the
	// clip's creation gives back to its row before the action's later records revert.
	static bool isBackedUp(Song* song, ParamCollection const* collection);
	// For a reset's snapshot: reverting it doesn't transmit a MIDI clip's values unless the clip is active.
	void silenceInactiveMidiClips() { silent_for_inactive_midi_clips_ = true; }

private:
	// True if the param lives in the ParamManager of modelStack's NoteRow (kit row params, note expression)
	bool paramsBelongToNoteRow;
	bool silent_for_inactive_midi_clips_ = false;
};
