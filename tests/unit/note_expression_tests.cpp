#include "CppUTest/TestHarness.h"
#include "gui/views/automation/editor_layout/note/expression_values.h"

using namespace note_expression;

TEST_GROUP(NoteExpression){};

TEST(NoteExpression, BipolarDimensionsStraddleNeutralAndHaveFullRange) {
	CHECK_EQUAL(INT32_MIN, valueFromRow(0, true));
	CHECK(valueFromRow(3, true) < 0);
	CHECK(valueFromRow(4, true) > 0);
	CHECK_EQUAL(INT32_MAX, valueFromRow(7, true));
	for (int row = 1; row < 8; ++row) {
		CHECK(valueFromRow(row, true) > valueFromRow(row - 1, true));
	}
}

TEST(NoteExpression, PressureIsUnipolar) {
	CHECK_EQUAL(0, valueFromRow(0, false));
	CHECK_EQUAL(INT32_MAX, valueFromRow(7, false));
	for (int row = 1; row < 8; ++row) {
		CHECK(valueFromRow(row, false) > valueFromRow(row - 1, false));
	}
}

TEST(NoteExpression, LongNoteCanBeEditedAtHeadAndTail) {
	auto head = editableRegion(12, 24, 96, 12, 24);
	auto tail = editableRegion(12, 24, 96, 24, 36);
	CHECK_EQUAL(12, head.start);
	CHECK_EQUAL(24, head.end);
	CHECK_EQUAL(24, tail.start);
	CHECK_EQUAL(36, tail.end);
}

TEST(NoteExpression, OffGridNoteDoesNotWriteOutsideItsBoundaries) {
	auto region = editableRegion(5, 4, 96, 0, 12);
	CHECK_EQUAL(5, region.start);
	CHECK_EQUAL(9, region.end);
}

TEST(NoteExpression, WrappedTailUsesRowLoopLength) {
	auto head = editableRegion(42, 12, 48, 36, 48);
	auto tail = editableRegion(42, 12, 48, 0, 12);
	CHECK_EQUAL(42, head.start);
	CHECK_EQUAL(48, head.end);
	CHECK_EQUAL(0, tail.start);
	CHECK_EQUAL(6, tail.end);
}

TEST(NoteExpression, EmptyRegionDoesNotEditFollowingGap) {
	auto region = editableRegion(0, 6, 96, 12, 24);
	CHECK(region.end <= region.start);
}

TEST(NoteExpression, BipolarRenderingUsesCenterAndBothFullScaleEndpoints) {
	CHECK_EQUAL(0, bipolarKnobPosition(INT32_MIN));
	CHECK_EQUAL(64, bipolarKnobPosition(0));
	CHECK_EQUAL(128, bipolarKnobPosition(INT32_MAX));
	CHECK_EQUAL(37, bipolarKnobPosition(valueFromRow(2, true)));
	CHECK_EQUAL(91, bipolarKnobPosition(valueFromRow(5, true)));
}

TEST(NoteExpression, BipolarRenderingRoundsNearNeutralLikeChannelPitch) {
	CHECK_EQUAL(64, bipolarKnobPosition((1 << 24) - 1));
	CHECK_EQUAL(65, bipolarKnobPosition(1 << 24));
	CHECK_EQUAL(64, bipolarKnobPosition(-(1 << 24)));
	CHECK_EQUAL(63, bipolarKnobPosition(-(1 << 24) - 1));
}

TEST(NoteExpression, MidiDisplayMatchesNoteOnAndLiveMpeOutput) {
	for (int dimension = 0; dimension < 3; ++dimension) {
		bool bipolar = dimension != Expression::Z_PRESSURE;
		for (int row = 0; row < 8; ++row) {
			int32_t value = valueFromRow(row, bipolar);
			int16_t noteOnValue = value >> 16;
			int32_t sentAtNoteOn;
			int32_t sentLive;
			if (dimension == Expression::X_PITCH_BEND) {
				sentAtNoteOn = (noteOnValue >> 2) + 8192;
				sentLive = (value >> 18) + 8192;
			}
			else if (dimension == Expression::Y_SLIDE_TIMBRE) {
				sentAtNoteOn = (noteOnValue >> 9) + 64;
				sentLive = (value >> 25) + 64;
			}
			else {
				sentAtNoteOn = noteOnValue >> 8;
				sentLive = value >> 24;
			}
			CHECK_EQUAL(sentAtNoteOn, displayValue(value, dimension, true));
			CHECK_EQUAL(sentLive, displayValue(value, dimension, true));
		}
	}
	CHECK_EQUAL(8192, displayValue(0, Expression::X_PITCH_BEND, true));
	CHECK_EQUAL(64, displayValue(0, Expression::Y_SLIDE_TIMBRE, true));
	CHECK_EQUAL(0, displayValue(0, Expression::Z_PRESSURE, true));
	CHECK_EQUAL(16383, displayValue(INT32_MAX, Expression::X_PITCH_BEND, true));
	CHECK_EQUAL(127, displayValue(INT32_MAX, Expression::Y_SLIDE_TIMBRE, true));
	CHECK_EQUAL(127, displayValue(INT32_MAX, Expression::Z_PRESSURE, true));
}

TEST(NoteExpression, EveryMenuValueRoundTripsInBothClipContexts) {
	for (bool midi : {false, true}) {
		for (int dimension = 0; dimension < 3; ++dimension) {
			for (int value = minDisplayValue(dimension, midi); value <= maxDisplayValue(dimension, midi); ++value) {
				CHECK_EQUAL(value, displayValue(valueFromDisplay(value, dimension, midi), dimension, midi));
			}
		}
	}
}

TEST(NoteExpression, NonMidiDisplayUsesStandardBipolarAndUnipolarMenuScaling) {
	for (int dimension = 0; dimension < 3; ++dimension) {
		bool bipolar = dimension != Expression::Z_PRESSURE;
		CHECK_EQUAL(bipolar ? -25 : 0, displayValue(valueFromRow(0, bipolar), dimension, false));
		CHECK_EQUAL(bipolar ? 25 : 50, displayValue(valueFromRow(7, bipolar), dimension, false));
		CHECK_EQUAL(0, displayValue(0, dimension, false));
		for (int row = 0; row < 8; ++row) {
			int32_t value = valueFromRow(row, bipolar);
			CHECK_EQUAL(bipolar ? computeCurrentValueForPan(value) : computeCurrentValueForHalfPrecisionMenuItem(value),
			            displayValue(value, dimension, false));
		}
	}
}

TEST(NoteExpression, SinglePadsMatchChannelExpressionMapping) {
	constexpr int32_t expectedGridValues[] = {0, 18, 37, 55, 73, 91, 110, 128};
	for (bool midi : {false, true}) {
		for (int row = 0; row < 8; ++row) {
			int32_t expected = midi && row == 7 ? 127 : expectedGridValues[row];
			// Channel pitch converts the grid value to a signed knob position before scaling.
			int64_t pitch = int64_t{expected - 64} * (1 << 25);
			int64_t pressure = int64_t{expected} * (1 << 24);
			CHECK_EQUAL(std::min<int64_t>(pitch, INT32_MAX), valueFromRow(row, true, midi));
			CHECK_EQUAL(std::min<int64_t>(pressure, INT32_MAX), valueFromRow(row, false, midi));
			CHECK_EQUAL(expected, bipolarKnobPosition(valueFromRow(row, true, midi)));
			// The pressed pad must lie in the rendered bar's endpoint band.
			constexpr int32_t minValues[] = {0, 17, 33, 49, 65, 81, 97, 113};
			constexpr int32_t maxValues[] = {16, 32, 48, 64, 80, 96, 112, 128};
			int32_t pressureDisplay = valueFromRow(row, false, midi) >> 24;
			CHECK(pressureDisplay >= minValues[row]);
			CHECK(pressureDisplay <= maxValues[row]);
		}
	}
}
