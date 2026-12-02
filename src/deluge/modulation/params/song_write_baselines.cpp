/*
 * Copyright © 2026 Synthstrom Audible Limited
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

#include "modulation/params/song_write_baselines.h"
#include "definitions.h"
#include "memory/general_memory_allocator.h"
#include <algorithm>
#include <span>

PLACE_SDRAM_TEXT SongWriteBaselines::Writing::Writing() {
	writing = true;
	noted_count = 0;
}

PLACE_SDRAM_TEXT SongWriteBaselines::Writing::~Writing() {
	writing = false;
	noted_count = 0;
	if (noted != nullptr) {
		delugeDealloc(noted);
		noted = nullptr;
	}
}

PLACE_SDRAM_TEXT bool SongWriteBaselines::noteChange(const int32_t* baseline) {
	if (!writing || baseline == nullptr) {
		return true;
	}
	if (noted == nullptr) {
		noted = static_cast<Entry*>(GeneralMemoryAllocator::get().allocLowSpeed(sizeof(Entry) * kCapacity));
		if (noted == nullptr) {
			return false;
		}
	}
	if (std::ranges::any_of(std::span(noted, noted_count),
	                        [baseline](const Entry& entry) { return entry.baseline == baseline; })) {
		return true;
	}
	if (noted_count == kCapacity) {
		return false;
	}
	noted[noted_count++] = {.baseline = baseline, .value = *baseline};
	return true;
}

PLACE_SDRAM_TEXT int32_t SongWriteBaselines::written(const int32_t* baseline) {
	if (baseline == nullptr) {
		return 0;
	}
	for (const Entry& entry : std::span(noted, noted_count)) {
		if (entry.baseline == baseline) {
			return entry.value;
		}
	}
	return *baseline;
}
