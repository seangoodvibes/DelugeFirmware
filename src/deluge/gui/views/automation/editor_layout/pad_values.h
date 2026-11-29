#pragma once

#include <cstdint>

namespace automation_grid {

// Shared by channel automation and per-note expression. Values are in the 0..128 grid range.
inline constexpr int32_t padPressValues[] = {0, 18, 37, 55, 73, 91, 110, 128};

constexpr int32_t valueFromRow(int32_t row, bool midi) {
	int32_t value = padPressValues[row];
	return midi && value == 128 ? 127 : value;
}

} // namespace automation_grid
