/*
 * Copyright © 2016-2024 Synthstrom Audible Limited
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

#include "model/fx/stutterer.h"
#include "dsp/stereo_sample.h"
#include "model/model_stack.h"
#include "model/song/song.h"
#include "model/timeline_counter.h"
#include "modulation/params/param_manager.h"
#include "modulation/params/param_node.h"
#include "modulation/params/param_set.h"
#include "playback/playback_handler.h"

namespace params = deluge::modulation::params;

Stutterer stutterer{};

// An explicit timeline is supplied only for a live press/release, never for playback.
bool Stutterer::isRecordingAutomation(ModelStackWithAutoParam const* modelStack) {
	return modelStack && modelStack->timelineCounterIsSet() && playbackHandler.isEitherClockActive()
	       && !playbackHandler.ticksLeftInCountIn && playbackHandler.recording != RecordingMode::OFF
	       && modelStack->getTimelineCounter()->armedForRecording
	       && modelStack->getTimelineCounter()->isPlayingAutomationNow();
}

static void recordRateBoundary(ModelStackWithAutoParam const* modelStack, int32_t value, int32_t pos) {
	// Rate normalization/restoration are instantaneous, not knob ramps. In particular,
	// don't interpolate backwards from the release into the end of the held gesture.
	modelStack->autoParam->setCurrentValueInResponseToUserInput(value, modelStack, true, pos, false, false, true);
}

bool Stutterer::recordRateTurn(ModelStackWithAutoParam* stack, int32_t before, int32_t after, bool quantizedSongRate) {
	if (!isRecordingAutomation(stack)) {
		return false;
	}
	bool relativeTurn = selectorCapture && idleValueForSave(*stack->autoParam);
	int32_t pos = stack->getLivePos();
	// The buffer has already been sized at the gate's opening tick. Keep that
	// tick's rate on replay even if the encoder moved before the next tick.
	bool afterOpeningTick = pos == songGateStartPos && isStuttering(stack->modControllable) && pos < INT32_MAX - 1;
	bool firstSongTurn =
	    !stack->autoParam->isAutomated() && stack->song && stack->paramManager == &stack->song->paramManager;
	if (!quantizedSongRate && !relativeTurn && !afterOpeningTick && !firstSongTurn) {
		return false; // Continuous automation uses the usual ramp recording away from the opening tick.
	}
	if (afterOpeningTick) {
		++pos;
		if (!deferredTurn) {
			auto& nodes = stack->autoParam->nodes;
			int32_t i = nodes.searchExact(pos);
			replacedRateNode = i >= 0;
			if (replacedRateNode) {
				auto* node = nodes.getElement(i);
				replacedRateValue = node->value;
				replacedRateInterpolated = node->interpolated;
			}
			deferredTurn = true;
		}
	}
	if (!stack->autoParam->isAutomated()) {
		// Anchor the rate before the first turn so earlier drawn gates retain their subdivision.
		int32_t baseline = stack->autoParam->getCurrentValue();
		if (idleValueForSave(*stack->autoParam)) {
			baseline = valueBeforeStuttering;
			// Let the first write snapshot the idle value for undo.
			stack->autoParam->setCurrentValueBasicForSetup(valueBeforeStuttering);
		}
		if (quantizedSongRate && idleValueForSave(*stack->autoParam)) {
			before = std::clamp(before + lastQuantizedKnobDiff, -64_i32, 64_i32);
			after = std::clamp(after + lastQuantizedKnobDiff, -64_i32, 64_i32);
		}
		else if (quantizedSongRate) {
			before = quantizedKnobPos(before);
			after = quantizedKnobPos(after);
		}
		if (pos > 0) {
			if (quantizedSongRate) {
				baseline = stack->paramCollection->knobPosToParamValue(before, stack);
			}
			recordRateBoundary(stack, baseline, 0);
		}
	}
	recordRateBoundary(stack, stack->paramCollection->knobPosToParamValue(after, stack), pos);
	if (afterOpeningTick) {
		// Let the next tick play the step we just wrote. A recording latch would overdub it as a ramp.
		stack->autoParam->cancelOverriding();
	}
	if (relativeTurn) {
		recordedSelectorTurn = true;
	}
	else if (idleValueForSave(*stack->autoParam) && stack->autoParam->isAutomated()) {
		lastQuantizedKnobDiff = 0;
	}
	return true;
}

void Stutterer::finishRecordingSelectorTurn(ModelStackWithThreeMainThings const& context) {
	if (!recordedSelectorTurn || !isStuttering(context.modControllable) || !context.timelineCounterIsSet()) {
		return;
	}
	char memory[MODEL_STACK_MAX_SIZE];
	copyModelStack(memory, &context, sizeof(context));
	auto* stack = reinterpret_cast<ModelStackWithThreeMainThings*>(memory)->getUnpatchedAutoParamFromId(
	    params::UNPATCHED_STUTTER_RATE);
	if (stack && isCapturingQuantizedRate(*stack->autoParam) && isRecordingAutomation(stack)) {
		// Close the recorded gesture at the transport position. The physical control can still be held.
		int32_t heldRate = stack->autoParam->getCurrentValue();
		recordRateBoundary(stack, valueBeforeStuttering, stack->getLivePos());
		stack->autoParam->cancelOverriding();
		stack->autoParam->setCurrentValueBasicForSetup(heldRate);
		recordedSelectorTurn = false;
	}
}

void Stutterer::initParams(ParamManager* paramManager) {
	paramManager->getUnpatchedParamSet()->params[params::UNPATCHED_STUTTER_RATE].setCurrentValueBasicForSetup(0);
}

int32_t Stutterer::getStutterRate(ParamManager* paramManager, int32_t magnitude, uint32_t timePerTickInverse) {
	UnpatchedParamSet* unpatchedParams = paramManager->getUnpatchedParamSet();
	int32_t paramValue = unpatchedParams->getValue(params::UNPATCHED_STUTTER_RATE);

	// Quantized Stutter diff
	// Convert to knobPos (range -64 to 64) for easy operation
	int32_t knobPos = unpatchedParams->paramValueToKnobPos(paramValue, nullptr);
	// Add diff "lastQuantizedKnobDiff" (this value will be set if Quantized Stutter is On, zero if not so this will be
	// a no-op)
	knobPos = knobPos + lastQuantizedKnobDiff;
	// Avoid the param to go beyond limits
	if (knobPos < -64) {
		knobPos = -64;
	}
	else if (knobPos > 64) {
		knobPos = 64;
	}
	// Convert back to value range
	paramValue = unpatchedParams->knobPosToParamValue(knobPos, nullptr);

	int32_t rate =
	    getFinalParameterValueExp(paramNeutralValues[params::GLOBAL_DELAY_RATE], cableToExpParamShortcut(paramValue));

	if (sync != 0) {
		rate = multiply_32x32_rshift32(rate, timePerTickInverse);

		// Limit to the biggest number we can store...
		int32_t lShiftAmount = sync + 6 - magnitude;
		int32_t limit = 2147483647 >> lShiftAmount;
		rate = std::min(rate, limit);
		rate <<= lShiftAmount;
	}
	return rate;
}

int32_t Stutterer::subdivisionIndex(int32_t knobPos, bool automated) {
	int32_t effective = automated ? knobPos : quantizedKnobPos(knobPos);
	return std::clamp((effective + 20) / 8, 0_i32, 4_i32);
}

Error Stutterer::beginStutter(void* source, ParamManagerForTimeline* paramManager, StutterConfig sc, int32_t magnitude,
                              uint32_t timePerTickInverse, ModelStackWithAutoParam const* rateModelStack,
                              int32_t recordPos, Source sourceType) {
	bool songGate = sourceType == Source::SONG_GATE;
	selectorCapture =
	    sc.quantized && (sourceType == Source::CLIP || (currentSong && currentSong->legacyStutterRateSelectors));
	stutterConfig = sc;
	currentReverse = stutterConfig.reversed;
	UnpatchedParamSet* unpatchedParams = paramManager->getUnpatchedParamSet();
	auto& rateParam = unpatchedParams->params[params::UNPATCHED_STUTTER_RATE];
	bool recordRate = !selectorCapture && isRecordingAutomation(rateModelStack);
	rateWasAutomated = rateParam.isAutomated();
	int32_t paramValue = rateParam.getCurrentValue();
	valueBeforeStuttering = paramValue;
	lastQuantizedKnobDiff = 0;
	// Clip lanes and older song lanes store selectors even when they have automation.
	if (stutterConfig.quantized && (!rateWasAutomated || selectorCapture)) {
		int32_t knobPos = unpatchedParams->paramValueToKnobPos(paramValue, nullptr);
		knobPos = quantizedKnobPos(knobPos);
		if (recordRate || (songGate && !selectorCapture)) {
			// A song gate can acquire rate automation mid-capture. Keep turns in playback units.
			rateParam.setCurrentValueBasicForSetup(unpatchedParams->knobPosToParamValue(knobPos, nullptr));
		}
		else {
			// Preserve the centered, relative control for unautomated manual stutter.
			lastQuantizedKnobDiff = knobPos;
			rateParam.setCurrentValueBasicForSetup(0);
		}
	}

	// You'd think I should apply "false" here, to make it not add extra space to the buffer, but somehow this seems to
	// sound as good if not better (in terms of ticking / crackling)...
	Error error = buffer.init(getStutterRate(paramManager, magnitude, timePerTickInverse), 0, true);
	if (error == Error::NONE) {
		status = Status::RECORDING;
		sizeLeftUntilRecordFinished = buffer.size();
		stutterSource = source;
		songGateStartPos = songGate ? recordPos : -1;
		activeQuantizedRate = stutterConfig.quantized ? &rateParam : nullptr;
		if (recordRate && !rateWasAutomated) {
			int32_t initialRate = rateParam.getCurrentValue();
			// Snapshot the original idle value for undo, not the normalized rate.
			rateParam.setCurrentValueBasicForSetup(valueBeforeStuttering);
			if (songGate && recordPos > 0) {
				// A non-looping song still looks up the last node before its first node.
				// Keep earlier gates at the rate they used before this first press.
				recordRateBoundary(rateModelStack, initialRate, 0);
			}
			recordRateBoundary(rateModelStack, initialRate, recordPos);
		}
	}
	else {
		rateParam.setCurrentValueBasicForSetup(valueBeforeStuttering);
	}
	return error;
}
void Stutterer::processStutter(std::span<StereoSample> audio, ParamManager* paramManager, int32_t magnitude,
                               uint32_t timePerTickInverse) {
	int32_t rate = getStutterRate(paramManager, magnitude, timePerTickInverse);

	buffer.setupForRender(rate);

	if (status == Status::RECORDING) {
		for (StereoSample sample : audio) {
			int32_t strength1;
			int32_t strength2;

			if (buffer.isNative()) {
				buffer.clearAndMoveOn();
				sizeLeftUntilRecordFinished--;
			}
			else {
				strength2 = buffer.advance([&] {
					buffer.clearAndMoveOn();
					sizeLeftUntilRecordFinished--;
				});
				strength1 = 65536 - strength2;
			}

			buffer.write(sample, strength1, strength2);
		}

		if (sizeLeftUntilRecordFinished < 0) {
			if (currentReverse) {
				buffer.setCurrent(buffer.end() - 1);
			}
			else {
				buffer.setCurrent(buffer.begin());
			}
			status = Status::PLAYING;
		}
	}
	else { // PLAYING
		for (StereoSample& sample : audio) {
			int32_t strength1;
			int32_t strength2;

			if (buffer.isNative()) {
				if (currentReverse) {
					buffer.moveBack(); // move backward in the buffer
				}
				else {
					buffer.moveOn(); // move forward in the buffer
				}
				sample.l = buffer.current().l;
				sample.r = buffer.current().r;
			}
			else {
				if (currentReverse) {
					strength2 = buffer.retreat([&] { buffer.moveBack(); });
				}
				else {
					strength2 = buffer.advance([&] { buffer.moveOn(); });
				}

				strength1 = 65536 - strength2;

				// Both cursor directions return a fraction toward the next sample.
				StereoSample* nextPos = &buffer.current() + 1;
				if (nextPos == buffer.end()) {
					nextPos = buffer.begin();
				}
				StereoSample& fromDelay1 = buffer.current();
				StereoSample& fromDelay2 = *nextPos;
				sample.l = (multiply_32x32_rshift32(fromDelay1.l, strength1 << 14)
				            + multiply_32x32_rshift32(fromDelay2.l, strength2 << 14))
				           << 2;
				sample.r = (multiply_32x32_rshift32(fromDelay1.r, strength1 << 14)
				            + multiply_32x32_rshift32(fromDelay2.r, strength2 << 14))
				           << 2;
			}

			// If ping-pong is active and we're at the start or end of the buffer, reverse the direction
			if (stutterConfig.pingPong
			    && ((currentReverse && &buffer.current() == buffer.begin())
			        || (!currentReverse && &buffer.current() == buffer.end() - 1))) {
				currentReverse = !currentReverse;
			}
		}
	}
}

// paramManager is optional - if you don't send it, it won't change the stutter rate
void Stutterer::endStutter(ParamManagerForTimeline* paramManager, ModelStackWithAutoParam const* rateModelStack,
                           int32_t recordPos) {
	bool wasActive = isActive();
	buffer.discard();
	status = Status::OFF;

	if (paramManager && wasActive) {
		auto& rateParam = paramManager->getUnpatchedParamSet()->params[params::UNPATCHED_STUTTER_RATE];
		// Only finish a rate recording if the lane acquired nodes. Ending a take can
		// release a capture started by gate automation without ever touching the rate.
		bool recordRate = rateParam.isAutomated() && isRecordingAutomation(rateModelStack);
		if (deferredTurn && recordPos == songGateStartPos) {
			// The gesture ended before its first rate adjustment could play.
			if (rateWasAutomated) {
				rateParam.setCurrentValueBasicForSetup(valueBeforeStuttering);
			}
			int32_t pos = songGateStartPos + 1;
			if (replacedRateNode) {
				rateParam.setNodeAtPos(pos, replacedRateValue, replacedRateInterpolated);
			}
			else {
				int32_t i = rateParam.nodes.searchExact(pos);
				if (i >= 0) {
					rateParam.nodes.deleteAtIndex(i);
				}
			}
		}
		if (selectorCapture) {
			if (recordedSelectorTurn && recordRate) {
				recordRateBoundary(rateModelStack, valueBeforeStuttering, recordPos);
			}
			else {
				rateParam.setCurrentValueBasicForSetup(valueBeforeStuttering);
			}
			if (recordRate) {
				rateParam.cancelOverriding();
			}
		}
		// Playback owns an automated rate; releasing the gate must not overwrite it.
		else if (rateWasAutomated) {
			if (recordRate) {
				rateParam.cancelOverriding();
			}
		}
		else if (recordRate || !rateParam.isAutomated()) {
			int32_t restoredRate =
			    stutterConfig.quantized ? valueBeforeStuttering : std::max(0_i32, rateParam.getCurrentValue());
			if (recordRate) {
				if (stutterConfig.quantized) {
					// The first recorded press converts the lane from idle selections to effective rates.
					auto* params = paramManager->getUnpatchedParamSet();
					int32_t idle = params->paramValueToKnobPos(valueBeforeStuttering, nullptr);
					restoredRate = params->knobPosToParamValue(quantizedKnobPos(idle), nullptr);
				}
				recordRateBoundary(rateModelStack, restoredRate, recordPos);
				rateParam.cancelOverriding();
			}
			else {
				rateParam.setCurrentValueBasicForSetup(restoredRate);
			}
		}
	}
	lastQuantizedKnobDiff = 0;
	valueBeforeStuttering = 0;
	activeQuantizedRate = nullptr;
	songGateStartPos = -1;
	deferredTurn = false;
	recordedSelectorTurn = false;
	stutterSource = nullptr;
}
