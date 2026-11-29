/*
 * Copyright (c) 2024 Sean Ditny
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

#include "definitions_cxx.hpp"
#include "gui/menu_item/integer.h"
#include "gui/menu_item/note/selected_note.h"
#include "gui/ui/sound_editor.h"
#include "gui/views/automation/editor_layout/note/expression_values.h"
#include "gui/views/instrument_clip_view.h"
#include "gui/views/view.h"
#include "hid/display/oled.h"
#include "model/clip/instrument_clip.h"
#include "model/instrument/kit.h"
#include "model/model_stack.h"
#include "model/note/note.h"
#include "model/note/note_row.h"
#include "model/song/song.h"
#include <algorithm>

namespace deluge::gui::menu_item::note {

using namespace deluge::hid::display;

class ExpressionValue final : public SelectedNote {
public:
	using SelectedNote::SelectedNote;

	ExpressionValue(l10n::String newName, int32_t newExpressionDimension)
	    : SelectedNote(newName), expressionDimension(newExpressionDimension) {}

	[[nodiscard]] int32_t getMaxValue() const override {
		return note_expression::maxDisplayValue(expressionDimension, isMidiClip());
	}
	[[nodiscard]] int32_t getMinValue() const override {
		return note_expression::minDisplayValue(expressionDimension, isMidiClip());
	}
	[[nodiscard]] RenderingStyle getRenderingStyle() const override { return NUMBER; }

	void beginSession(MenuItem* navigatedBackwardFrom = nullptr) final override { readValueAgain(); }

	void readValueAgain() override {
		readCurrentValue();
		if (display->haveOLED()) {
			renderUIsForOled();
		}
	}

	void readCurrentValue() override {
		this->setValue(note_expression::displayValue(0, expressionDimension, isMidiClip()));
		const EditPadPress* target = getSelectedTarget();
		if (!target) {
			return;
		}

		char modelStackMemory[MODEL_STACK_MAX_SIZE];
		auto* modelStack = currentSong->setupModelStackWithCurrentClip(modelStackMemory);
		auto* rowStack = instrumentClipView.get_note_edit_row(modelStack, *target);
		auto* noteRow = rowStack->getNoteRowAllowNull();
		if (!noteRow) {
			return;
		}
		view.setModRegion(target->intendedPos, target->intendedLength, rowStack->noteRowId);

		// Reading an untouched selection must not allocate expression data.
		auto* summary = noteRow->paramManager.getExpressionParamSetSummary();
		auto* expression = static_cast<ExpressionParamSet*>(summary->paramCollection);
		if (!expression) {
			return;
		}
		auto* param = &expression->params[expressionDimension];
		auto* paramStack = rowStack->addOtherTwoThingsAutomaticallyGivenNoteRow()->addParam(expression, summary,
		                                                                                    expressionDimension, param);
		int32_t rawValue = param->getValueAtPos(target->intendedPos, paramStack);
		this->setValue(note_expression::displayValue(rawValue, expressionDimension, isMidiClip()));
	}

	void selectEncoderAction(int32_t offset) override {
		EditPadPress* target = getSelectedTarget();
		if (!target || target->intendedLength <= 0) {
			return;
		}

		char modelStackMemory[MODEL_STACK_MAX_SIZE];
		auto* modelStack = currentSong->setupModelStackWithCurrentClip(modelStackMemory);
		auto* rowStack = instrumentClipView.get_note_edit_row(modelStack, *target);
		auto* noteRow = rowStack->getNoteRowAllowNull();
		if (!noteRow) {
			return;
		}
		auto* paramStack =
		    noteRow->getModelStackWithParam(rowStack, expressionDimension, deluge::modulation::params::Kind::EXPRESSION,
		                                    getCurrentInstrumentClip()->output->type == OutputType::KIT);
		if (!paramStack || !paramStack->autoParam) {
			return;
		}

		int32_t rawValue = paramStack->autoParam->getValueAtPos(target->intendedPos, paramStack);
		int32_t currentValue = note_expression::displayValue(rawValue, expressionDimension, isMidiClip());
		int32_t newValue = std::clamp(currentValue + offset, getMinValue(), getMaxValue());
		int32_t valueBig = note_expression::valueFromDisplay(newValue, expressionDimension, isMidiClip());
		// Edit the saved note region directly, even after release or scrolling. The live-input recording
		// path can otherwise write at the playhead when there is no active modulation region.
		paramStack->autoParam->setValueForRegion(target->intendedPos, target->intendedLength, valueBig, paramStack,
		                                         ActionType::NOTE_EDIT);
		target->deleteOnDepress = false;
		readValueAgain();
	}

	void drawValue() override { display->setText(getDisplayString()); }

	void drawPixelsForOled() override {
		OLED::main.drawStringCentred(getDisplayString(), 18 + OLED_MAIN_TOPMOST_PIXEL, kTextHugeSpacingX,
		                             kTextHugeSizeY);
	}

	void renderInHorizontalMenu(const SlotPosition& slot) override {
		OLED::main.drawStringCentered(getDisplayString(), slot.start_x, slot.start_y + kHorizontalMenuSlotYOffset,
		                              kTextSpacingX, kTextSpacingY, slot.width);
	}

	void getNotificationValue(StringBuf& valueBuf) override { valueBuf.append(getDisplayString()); }

	void writeCurrentValue() override { ; }

private:
	static bool isMidiClip() { return getCurrentInstrumentClip()->output->type == OutputType::MIDI_OUT; }

	EditPadPress* getSelectedTarget() {
		EditPadPress* selected = nullptr;
		for (auto& target : instrumentClipView.get_note_edit_targets()) {
			if (target.isActive && (!selected || target.intendedPos < selected->intendedPos)) {
				selected = &target;
			}
		}
		return selected;
	}

	const char* getDisplayString() {
		static char buffer[16];
		int32_t value = this->getValue();
		intToString(value, buffer);
		return buffer;
	}

	int32_t expressionDimension;
};

} // namespace deluge::gui::menu_item::note
