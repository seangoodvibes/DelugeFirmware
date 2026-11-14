/*
 * Copyright © 2016-2023 Synthstrom Audible Limited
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

#include "model/global_effectable/global_effectable.h"

class GlobalEffectableForSong final : public GlobalEffectable {
public:
	GlobalEffectableForSong();

	uint8_t* getModKnobMode() override { return &modKnobMode; }

	uint8_t modKnobMode;
	// Keep the position within a subdivision when a gold encoder turn spans several increments.
	int8_t idleStutterRateKnobPos = 0;

	bool modEncoderButtonAction(uint8_t whichModEncoder, bool on, ModelStackWithThreeMainThings* modelStack) override;
	void setStutterTrigger(bool on);
	bool stutterEncoderButtonAction(uint8_t whichModEncoder, bool on);
	void updateStutterTrigger(ParamManagerForTimeline* paramManager);
	void finishStutterRecording();
	void seekStutterTrigger(int32_t newPos);
	void stopStutterTrigger(ParamManagerForTimeline* paramManager);
	bool isStutterTriggerHeld() const { return stutterTriggerHeld; }
	bool stutterTriggerOwnsCapture() const { return triggerOwnsCapture; }

private:
	int32_t stutterTriggerValue = INT32_MIN;
	bool triggerOwnsCapture = false;
	bool stutterTriggerHeld = false;
	uint8_t stutterEncodersHeld = 0;
	bool changingStutterTrigger = false;
	int32_t stutterTriggerRecordPos = -1;

protected:
	bool isSong() override { return true; }
};
