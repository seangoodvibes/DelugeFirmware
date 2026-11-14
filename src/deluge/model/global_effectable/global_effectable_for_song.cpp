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

#include "model/global_effectable/global_effectable_for_song.h"
#include "gui/ui/ui.h"
#include "gui/views/view.h"
#include "model/model_stack.h"
#include "model/song/song.h"
#include "modulation/params/param_set.h"
#include "playback/playback_handler.h"

GlobalEffectableForSong::GlobalEffectableForSong() {
	modKnobMode = 1;
	// UI for kit compressors is TBD so they can only be accessed in song
	maxCompParam = util::to_underlying(CompParam::LAST);
}

namespace params = deluge::modulation::params;

bool GlobalEffectableForSong::modEncoderButtonAction(uint8_t whichModEncoder, bool on,
                                                     ModelStackWithThreeMainThings* modelStack) {
	if (modKnobMode == 6 && whichModEncoder == 1 && playbackHandler.isEitherClockActive()
	    && currentSong->isPlayingAutomationNow() && stutterEncoderButtonAction(whichModEncoder, on)) {
		return true;
	}
	return GlobalEffectable::modEncoderButtonAction(whichModEncoder, on, modelStack);
}

void GlobalEffectableForSong::updateStutterTrigger(ParamManagerForTimeline* paramManager) {
	auto& gate = paramManager->getUnpatchedParamSet()->params[params::UNPATCHED_STUTTER_TRIGGER];
	if (stutterTriggerHeld && !changingStutterTrigger) {
		// Scheduled nodes still advance while a physical gesture owns the gate.
		gate.setCurrentValueBasicForSetup(stutterTriggerValue);
		return;
	}
	int32_t value = params::stutterGateValue(gate.getCurrentValue(), true);
	if (value == stutterTriggerValue) {
		return;
	}
	stutterTriggerValue = value;
	char memory[MODEL_STACK_MAX_SIZE];
	auto* rateStack = currentSong->setupModelStackWithSongAsTimelineCounter(memory)->getUnpatchedAutoParamFromId(
	    params::UNPATCHED_STUTTER_RATE);
	// A live override owns the current rate until the automation lane releases it.
	bool readScheduledRate = !changingStutterTrigger && rateStack->autoParam->isAutomated()
	                         && !rateStack->autoParam->renewedOverridingAtTime;
	if (triggerOwnsCapture) {
		int32_t releasePos = changingStutterTrigger ? stutterTriggerRecordPos : rateStack->getLastProcessedPos();
		stutterer.endStutter(paramManager, changingStutterTrigger ? rateStack : nullptr, releasePos);
		triggerOwnsCapture = false;
		if (readScheduledRate && currentSong->legacyStutterRateSelectors) {
			// The selector restoration node for a pad release has already played at this tick.
			rateStack->autoParam->setCurrentValueBasicForSetup(
			    rateStack->autoParam->getValueAtPos(releasePos, rateStack));
		}
		exitUIMode(UI_MODE_STUTTERING);
	}
	// A manual gesture or a different source can already own the shared capture buffer.
	if (value > 0 && !stutterer.isActive()) {
		int32_t capturePos = changingStutterTrigger ? stutterTriggerRecordPos : rateStack->getLastProcessedPos();
		if (readScheduledRate) {
			// Resolve interpolated automation at the exact gate position when the lane owns the rate.
			rateStack->autoParam->setCurrentValueBasicForSetup(
			    rateStack->autoParam->getValueAtPos(capturePos, rateStack));
		}
		auto error = stutterer.beginStutter(this, paramManager, stutterConfig, currentSong->getInputTickMagnitude(),
		                                    playbackHandler.getTimePerInternalTickInverse(),
		                                    changingStutterTrigger ? rateStack : nullptr, capturePos,
		                                    Stutterer::Source::SONG_GATE);
		triggerOwnsCapture = error == Error::NONE;
	}
	view.notifyParamAutomationOccurred(paramManager);
}

void GlobalEffectableForSong::finishStutterRecording() {
	if (stutterTriggerHeld || stutterTriggerValue > 0) {
		setStutterTrigger(false);
	}
}

void GlobalEffectableForSong::seekStutterTrigger(int32_t newPos) {
	if (!stutterTriggerHeld) {
		stopStutterTrigger(&currentSong->paramManager);
		return;
	}
	// Keep the physical capture across a MIDI seek. While recording, close the
	// outgoing segment and open the incoming one, including when seeking backwards.
	char memory[MODEL_STACK_MAX_SIZE];
	auto* gate = currentSong->setupModelStackWithSongAsTimelineCounter(memory)->getUnpatchedAutoParamFromId(
	    params::UNPATCHED_STUTTER_TRIGGER);
	if (Stutterer::isRecordingAutomation(gate)) {
		int32_t oldPos = gate->getLivePos();
		if (oldPos != newPos) {
			gate->autoParam->setCurrentValueInResponseToUserInput(INT32_MIN, gate, true, oldPos);
			gate->autoParam->setCurrentValueInResponseToUserInput(stutterTriggerValue, gate, true, newPos);
		}
	}
}

void GlobalEffectableForSong::stopStutterTrigger(ParamManagerForTimeline* paramManager) {
	if (triggerOwnsCapture) {
		stutterer.endStutter(paramManager);
		exitUIMode(UI_MODE_STUTTERING);
	}
	triggerOwnsCapture = false;
	stutterTriggerValue = INT32_MIN;
	stutterTriggerHeld = false;
	stutterEncodersHeld = 0;
	auto& trigger = paramManager->getUnpatchedParamSet()->params[params::UNPATCHED_STUTTER_TRIGGER];
	trigger.cancelOverriding();
	trigger.setCurrentValueBasicForSetup(INT32_MIN);
}

void GlobalEffectableForSong::setStutterTrigger(bool on) {
	stutterTriggerHeld = on;
	if (!on) {
		stutterEncodersHeld = 0;
	}
	changingStutterTrigger = true;
	// Use the song timeline even if a UI has temporarily selected a different region.
	char memory[MODEL_STACK_MAX_SIZE];
	auto* songStack = currentSong->setupModelStackWithSongAsTimelineCounter(memory);
	auto* param = songStack->getUnpatchedAutoParamFromId(params::UNPATCHED_STUTTER_TRIGGER);
	stutterTriggerRecordPos = param->getLivePos();
	// An Off and the next On can share a tick when switching performance pads.
	// Alternate positive values across adjacent captures so the saved On node retains the retrigger.
	int32_t value = INT32_MIN;
	if (on) {
		bool previousOnWasMax =
		    stutterTriggerRecordPos > 0
		    && params::stutterGateValue(param->autoParam->getValueAtPos(stutterTriggerRecordPos - 1, param), true)
		           == INT32_MAX;
		value = previousOnWasMax ? params::kStutterRetrigger : INT32_MAX;
	}
	param->autoParam->setCurrentValueInResponseToUserInput(value, param, true, stutterTriggerRecordPos);
	if (!on) {
		param->autoParam->cancelOverriding();
	}
	updateStutterTrigger(&currentSong->paramManager);
	changingStutterTrigger = false;
}

bool GlobalEffectableForSong::stutterEncoderButtonAction(uint8_t whichModEncoder, bool on) {
	uint8_t encoderBit = 1u << whichModEncoder;
	if (on) {
		stutterEncodersHeld |= encoderBit;
		if (!stutterTriggerHeld) {
			setStutterTrigger(true);
		}
		return true;
	}
	if (!(stutterEncodersHeld & encoderBit)) {
		return false;
	}
	stutterEncodersHeld &= ~encoderBit;
	if (!stutterEncodersHeld && stutterTriggerHeld) {
		setStutterTrigger(false);
	}
	return true;
}
