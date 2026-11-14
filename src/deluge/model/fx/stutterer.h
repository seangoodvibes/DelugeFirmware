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

#pragma once

#include "dsp/delay/delay_buffer.h"
#include <algorithm>
#include <cstdint>
#include <span>

class AutoParam;
class ParamManagerForTimeline;
class ParamManager;
class ModelStackWithAutoParam;
class ModelStackWithThreeMainThings;
class StereoSample;

struct StutterConfig {
	bool useSongStutter = true;
	bool quantized = true;
	bool reversed = false;
	bool pingPong = false;
};

class Stutterer {
public:
	enum class Source { CLIP, SONG_MANUAL, SONG_GATE };
	Stutterer() = default;
	static bool isRecordingAutomation(ModelStackWithAutoParam const* modelStack);
	static constexpr int32_t quantizedKnobPos(int32_t knobPos) {
		if (knobPos < -39) {
			return -16; // 4ths
		}
		if (knobPos < -14) {
			return -8; // 8ths
		}
		if (knobPos < 14) {
			return 0; // 16ths
		}
		return knobPos < 39 ? 8 : 16; // 32nds or 64ths
	}
	static int32_t subdivisionIndex(int32_t knobPos, bool automated);
	static int32_t selectorForEffectiveRate(int32_t knobPos) {
		return (std::clamp<int32_t>((knobPos + 20) / 8, 0, 4) - 2) * 32;
	}
	bool recordRateTurn(ModelStackWithAutoParam* stack, int32_t before, int32_t after, bool quantizedSongRate);
	void finishRecordingSelectorTurn(ModelStackWithThreeMainThings const& context);
	static void initParams(ParamManager* paramManager);
	inline bool isStuttering(void* source) { return stutterSource == source; }
	const int32_t* idleValueForSave(const AutoParam& rate) const {
		return &rate == activeQuantizedRate && (!rateWasAutomated || selectorCapture) ? &valueBeforeStuttering
		                                                                              : nullptr;
	}
	bool isCapturingQuantizedRate(const AutoParam& rate) const { return activeQuantizedRate == &rate; }
	// Undo restores the persistent selector. Keep the engine in the units of the open capture.
	int32_t restoreIdleSelector(int32_t value, int32_t knobPos) {
		valueBeforeStuttering = value;
		rateWasAutomated = false;
		deferredTurn = false;
		recordedSelectorTurn = false;
		int32_t effective = quantizedKnobPos(knobPos);
		if (selectorCapture || lastQuantizedKnobDiff != 0) {
			lastQuantizedKnobDiff = effective;
			return 0;
		}
		return effective;
	}
	bool isActive() const { return stutterSource != nullptr; }
	// These calls are slightly awkward with the magniture & timePerTickInverse, but that's the price for not depending
	// on currentSong and playbackhandler...
	[[nodiscard]] Error beginStutter(void* source, ParamManagerForTimeline* paramManager, StutterConfig stutterConfig,
	                                 int32_t magnitude, uint32_t timePerTickInverse,
	                                 ModelStackWithAutoParam const* rateModelStack = nullptr, int32_t recordPos = -1,
	                                 Source sourceType = Source::SONG_MANUAL);
	void processStutter(std::span<StereoSample> audio, ParamManager* paramManager, int32_t magnitude,
	                    uint32_t timePerTickInverse);
	void endStutter(ParamManagerForTimeline* paramManager = nullptr,
	                ModelStackWithAutoParam const* rateModelStack = nullptr, int32_t recordPos = -1);

private:
	enum class Status {
		OFF,
		RECORDING,
		PLAYING,
	};
	int32_t getStutterRate(ParamManager* paramManager, int32_t magnitude, uint32_t timePerTickInverse);
	bool currentReverse;
	DelayBuffer buffer;
	Status status = Status::OFF;
	// TODO: This is currently unused! It's set to 7 initially, and never modified. Either we should set it depending
	// on sync, or get rid of it entirely.
	uint8_t sync = 7;
	StutterConfig stutterConfig;
	int32_t sizeLeftUntilRecordFinished = 0;
	int32_t valueBeforeStuttering = 0;
	bool rateWasAutomated = false;
	bool selectorCapture = false;
	bool recordedSelectorTurn = false;
	bool deferredTurn = false;
	bool replacedRateNode = false;
	bool replacedRateInterpolated = false;
	int32_t replacedRateValue = 0;
	const AutoParam* activeQuantizedRate = nullptr;
	int32_t songGateStartPos = -1;
	int32_t lastQuantizedKnobDiff = 0;
	/// This functions as cookie, allowing different users to know who is currently stuttering, so only those who
	/// are will send audio here.
	void* stutterSource = nullptr;
};

// There's only one stutter effect active at a time, so we have a global stutterer to save memory.
extern Stutterer stutterer;
