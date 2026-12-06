/*
 * Copyright © 2026 Sean Ditny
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

// MIDI input held while a song is written (Output::SongWrite), and handled once it's written.
#include "definitions_cxx.hpp"
#include "hid/display/display.h"
#include "memory/general_memory_allocator.h"
#include "model/clip/clip.h"
#include "model/output.h"
#include "model/song/song.h"
#include "modulation/params/param_collection.h"
#include <algorithm>
#include <array>
#include <span>

namespace {
// MIDI input waiting for a song's write to finish (Output::SongWrite), allocated when the first arrives. A controller
// swept throughout a long write sends a few hundred messages; past this many, later ones are dropped and reported.
constexpr int32_t kMaxWaitingInputs = 1024;
// What was decided as each message arrived, kept with it: the clips which recorded its edits then, and whether MIDI
// Follow took it for an echo of its feedback. Once the song is written the message is handled again as it would have
// been then, whatever has changed since, e.g. a count-in ending or the echo's time running out.
struct HeldInput {
	Output::SongWrite::WaitingInput message;
	uint16_t num_recorded;
	bool feedback_echo;
};
struct HeldInputs {
	std::array<HeldInput, kMaxWaitingInputs> inputs;
	// Every held message's clips which recorded, one run after another, in the messages' order.
	std::array<TimelineCounter const*, kMaxWaitingInputs> recorded;
};
HeldInputs* held = nullptr;
int32_t num_held = 0;
int32_t num_recorded = 0;
bool held_overflowed = false;

// The message being handled: the clips which recorded it, and MIDI Follow's verdict. Its handlers reach a clip of
// each output at most. Past this many clips recording, a message which an edit waits for too is dropped and
// reported, as one is once the held messages fill.
constexpr int32_t kMaxRecordingClips = 16;
std::array<TimelineCounter const*, kMaxRecordingClips> recording;
int32_t num_recording = 0;
bool recording_overflowed = false;
bool feedback_echo = false;

// The message being handled again once the song is written, and the clips which recorded it.
HeldInput const* replayed = nullptr;
std::span<TimelineCounter const* const> replayed_recorded;
} // namespace

PLACE_SDRAM_TEXT Output::SongWrite::SongWrite(Song* song) {
	writing_song = song;
	num_held = 0;
	num_recorded = 0;
	held_overflowed = false;
}

// NOLINTNEXTLINE(bugprone-exception-escape)
PLACE_SDRAM_TEXT Output::SongWrite::~SongWrite() {
	writing_song = nullptr;
	// Handled in the order received, as each was as it arrived. The save screen is still the current UI, so the
	// action logger is told (replaying()) to take their undo records all the same.
	replaying_ = true;
	if (held != nullptr) {
		int32_t first_recorded = 0;
		for (const HeldInput& input : std::span(held->inputs.data(), num_held)) {
			replayed = &input;
			replayed_recorded = std::span(held->recorded.data() + first_recorded, input.num_recorded);
			first_recorded += input.num_recorded;
			replayParameterInput(input.message);
		}
	}
	replayed = nullptr;
	replayed_recorded = {};
	replaying_ = false;
	num_held = 0;
	num_recorded = 0;
	if (held != nullptr) {
		delugeDealloc(held);
		held = nullptr;
	}
	if (held_overflowed) {
		display->displayError(Error::INSUFFICIENT_RAM);
	}
}

PLACE_SDRAM_TEXT void Output::SongWrite::addArrangementOnlyClip(Song* song, Clip* clip) {
	int32_t index = (writing_song == song) ? song->arrangementOnlyClips.getNumElements() : 0;
	if (song->arrangementOnlyClips.insertClipAtIndex(clip, index) == Error::NONE) {
		clip->indexForSaving = index;
	}
}

PLACE_SDRAM_TEXT bool Output::SongWrite::waitForParameterInput(TimelineCounter const* timelineCounter) {
	if (replaying_) {
		// An edit recorded as the message arrived was made then.
		return std::ranges::find(replayed_recorded, timelineCounter) != replayed_recorded.end();
	}
	if (!writing()) {
		return false;
	}
	if (ParamCollection::recordsAutomation(timelineCounter)) {
		std::span recording_now(recording.data(), num_recording);
		if (std::ranges::find(recording_now, timelineCounter) == recording_now.end()) {
			if (num_recording == kMaxRecordingClips) {
				recording_overflowed = true;
			}
			else {
				recording[num_recording++] = timelineCounter;
			}
		}
		return false;
	}
	wanted_ = true;
	return true;
}

PLACE_SDRAM_TEXT bool Output::SongWrite::feedbackEchoAsReceived(bool echo_now) {
	if (replaying_) {
		return replayed->feedback_echo;
	}
	if (handling_input_ && writing()) {
		feedback_echo = feedback_echo || echo_now;
	}
	return echo_now;
}

PLACE_SDRAM_TEXT void Output::SongWrite::beginInput() {
	wanted_ = false;
	handling_input_ = true;
	num_recording = 0;
	recording_overflowed = false;
	feedback_echo = false;
}

PLACE_SDRAM_TEXT void Output::SongWrite::endInput(const WaitingInput& input) {
	handling_input_ = false;
	if (!wanted_ || !writing()) {
		return;
	}
	wanted_ = false;
	if (held == nullptr) {
		held = static_cast<HeldInputs*>(GeneralMemoryAllocator::get().allocLowSpeed(sizeof(HeldInputs)));
	}
	if (held == nullptr || num_held == kMaxWaitingInputs || recording_overflowed
	    || num_recorded + num_recording > kMaxWaitingInputs) {
		held_overflowed = true;
		return;
	}
	std::ranges::copy(std::span(recording.data(), num_recording), held->recorded.begin() + num_recorded);
	num_recorded += num_recording;
	held->inputs[num_held++] = {
	    .message = input, .num_recorded = static_cast<uint16_t>(num_recording), .feedback_echo = feedback_echo};
}
