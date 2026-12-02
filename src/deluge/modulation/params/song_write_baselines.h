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

#pragma once

#include <cstdint>

// While a song is written, the baselines changed since the write began, as they were when it began. A linked edit made
// meanwhile, e.g. from MIDI input which the write services, can't then make a clip written after it disagree with the
// baseline written, or with a clip written before it: the song saves each baseline, and each clip's value against it,
// as at the start of the write. The edit still applies. The table is only allocated once a baseline changes.
class SongWriteBaselines {
public:
	// For the whole of a song's write.
	class Writing {
	public:
		Writing();
		~Writing();
		Writing(const Writing&) = delete;
		Writing& operator=(const Writing&) = delete;
		Writing(Writing&&) = delete;
		Writing& operator=(Writing&&) = delete;
	};
	// Before a baseline changes. False if a song is being written and there's no memory to note it, so the change
	// mustn't be made.
	static bool noteChange(const int32_t* baseline);
	// The value a song being written writes for a baseline, and against which it writes clip values.
	static int32_t written(const int32_t* baseline);

private:
	struct Entry {
		const int32_t* baseline;
		int32_t value;
	};
	static constexpr int32_t kCapacity = 64;
	static inline bool writing = false;
	static inline Entry* noted = nullptr;
	static inline int32_t noted_count = 0;
};
