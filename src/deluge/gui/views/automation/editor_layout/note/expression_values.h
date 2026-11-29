#pragma once

#include "definitions_cxx.hpp"
#include "gui/menu_item/value_scaling.h"
#include "gui/views/automation/editor_layout/pad_values.h"
#include <algorithm>
#include <cstdint>
#include <limits>

namespace note_expression {

// Use the same row values as channel automation, centered for signed MPE X and Y.
constexpr int32_t displayValueFromRow(int32_t row, bool bipolar, bool midi = false) {
	return automation_grid::valueFromRow(row, midi) - (bipolar ? 64 : 0);
}

constexpr int32_t valueFromRow(int32_t row, bool bipolar, bool midi = false) {
	int64_t value = int64_t{displayValueFromRow(row, bipolar, midi)} * (bipolar ? (1 << 25) : (1 << 24));
	return static_cast<int32_t>(std::min(value, int64_t{std::numeric_limits<int32_t>::max()}));
}

// The shared bipolar renderer uses 0..128 with neutral at 64. Round like ParamCollection,
// using a wider intermediate so the positive endpoint cannot overflow.
constexpr int32_t bipolarKnobPosition(int32_t value) {
	return static_cast<int32_t>((int64_t{value} + (1 << 24)) >> 25) + 64;
}

// Match MIDIInstrument's member-channel encoding, including truncation rather than rounding.
// These are per-note values, before any channel sharing or collapse-MPE combination.
constexpr int32_t midiValue(int32_t value, int32_t dimension) {
	switch (dimension) {
	case Expression::X_PITCH_BEND:
		return (value >> 18) + 8192;
	case Expression::Y_SLIDE_TIMBRE:
		return (value >> 25) + 64;
	default:
		return value >> 24;
	}
}

constexpr int32_t minDisplayValue(int32_t dimension, bool midi) {
	return midi || dimension == Expression::Z_PRESSURE ? 0 : kMinMenuRelativeValue;
}

constexpr int32_t maxDisplayValue(int32_t dimension, bool midi) {
	return midi ? (dimension == Expression::X_PITCH_BEND ? 16383 : 127)
	            : (dimension == Expression::Z_PRESSURE ? kMaxMenuValue : kMaxMenuRelativeValue);
}

inline int32_t displayValue(int32_t value, int32_t dimension, bool midi) {
	if (midi) {
		return midiValue(value, dimension);
	}
	return dimension == Expression::Z_PRESSURE ? computeCurrentValueForHalfPrecisionMenuItem(value)
	                                           : computeCurrentValueForPan(value);
}

inline int32_t valueFromDisplay(int32_t value, int32_t dimension, bool midi) {
	if (midi) {
		// Multiply signed values instead of left-shifting negative integers.
		switch (dimension) {
		case Expression::X_PITCH_BEND:
			return (value - 8192) * (1 << 18);
		case Expression::Y_SLIDE_TIMBRE:
			return (value - 64) * (1 << 25);
		default:
			return value * (1 << 24);
		}
	}
	return dimension == Expression::Z_PRESSURE ? computeFinalValueForHalfPrecisionMenuItem(value)
	                                           : computeFinalValueForPan(value);
}

struct Region {
	int32_t start;
	int32_t end;
};

// Intersect the pad with the note, treating a wrapped tail as a note starting before zero.
constexpr Region editableRegion(int32_t noteStart, int32_t noteLength, int32_t loopLength, int32_t squareStart,
                                int32_t squareEnd) {
	if (noteStart >= squareEnd) {
		noteStart -= loopLength;
	}
	return {std::max(squareStart, noteStart), std::min({squareEnd, noteStart + noteLength, loopLength})};
}

} // namespace note_expression
