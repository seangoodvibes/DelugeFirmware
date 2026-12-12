// Scenarios which freeze the firmware: FREEZE_WITH_ERROR(), with which the firmware stops on a check it fails, showing
// the check's code. Here it fails the test which reaches it, naming the code (../firmware/host_services.cpp), and ends
// the run. The tests drive the automation view and the clip view through their pads, buttons and encoders as a user
// does, with playback and recording, length changes, scrolling, zooming, copying and pasting, and undo and redo.
//
// Each scenario found to freeze has a test of what should happen instead, ignored until the firmware is fixed, as its
// freeze would end every other test's run: run them with -ri. The gestures tests make seeded random sequences of the
// same gestures, checking after each that the automation edited still has its nodes in place (README.md).
#include "CppUTest/TestHarness.h"
#include "automation_view.h"
#include "firmware_host.h"
#include "gui/ui/ui.h"
#include "gui/views/automation_view.h"
#include "gui/views/instrument_clip_view.h"
#include "gui/views/view.h"
#include "hid/button.h"
#include "hid/buttons.h"
#include "instruments.h"
#include "model/clip/instrument_clip.h"
#include "model/model_stack.h"
#include "model/note/note_row.h"
#include "modulation/automation/auto_param.h"
#include "playback/playback_handler.h"
#include "storage/flash_storage.h"
#include <array>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <optional>
#include <random>
#include <string>

namespace {
// A device setting, e.g. whether the clip view's shift moves automation, set for as long as this lives.
class SettingFor {
public:
	SettingFor(bool& setting, bool value) : setting_(setting), before_(setting) { setting = value; }
	~SettingFor() { setting_ = before_; }
	SettingFor(const SettingFor&) = delete;
	SettingFor& operator=(const SettingFor&) = delete;
	SettingFor(SettingFor&&) = delete;
	SettingFor& operator=(SettingFor&&) = delete;

private:
	bool& setting_;
	bool before_;
};

// The automation editor's gestures, as automation_view_tests.cpp makes them.
void longPress(int32_t x0, int32_t y0, int32_t x1, int32_t y1) {
	automationView.padAction(x0, y0, 127);
	automationView.padAction(x1, y1, 127);
	automationView.padAction(x1, y1, 0);
	automationView.padAction(x0, y0, 0);
}
// Shift and the horizontal encoder: the clip a step longer or shorter.
void shorten(int32_t steps) {
	press(button::SHIFT);
	automationView.horizontalEncoderAction(steps);
	release(button::SHIFT);
	finishAnimations();
}
// The vertical encoder held and the horizontal turned: the shown parameter's automation shifted a step.
void shiftAuto(int32_t steps) {
	press(button::Y_ENC);
	automationView.horizontalEncoderAction(steps);
	release(button::Y_ENC);
}
void knobOnHeld(int32_t x, int32_t y, int32_t knob, int32_t turn) {
	automationView.padAction(x, y, 127);
	holdOn();
	automationView.modEncoderAction(knob, turn);
	automationView.padAction(x, y, 0);
}
void copyAuto() {
	press(button::LEARN);
	automationView.modEncoderButtonAction(0, true);
	automationView.modEncoderButtonAction(0, false);
	release(button::LEARN);
}
void pasteAuto() {
	press(button::SHIFT);
	press(button::LEARN);
	automationView.modEncoderButtonAction(0, true);
	automationView.modEncoderButtonAction(0, false);
	release(button::LEARN);
	release(button::SHIFT);
}
void doubleClip() {
	press(button::SHIFT);
	press(button::X_ENC);
	release(button::X_ENC);
	release(button::SHIFT);
	finishAnimations();
}
// The clip button: from the automation view to the clip view, and back to the parameter it showed.
void clipButton() {
	press(button::CLIP_VIEW);
	release(button::CLIP_VIEW);
	finishAnimations();
}

// The clip view's pads: a note pad, and an audition pad, the sidebar's right column.
class ClipViewPads {
public:
	static void note(int32_t x, int32_t y) {
		instrumentClipView.padAction(x, y, 127);
		instrumentClipView.padAction(x, y, 0);
	}
	// A note held and both gold knobs turned, which for a parameter a note can't lock automates the note's region
	// (View::modEncoderAction_existentParam()).
	static void turnOnNote(int32_t x, int32_t y, int32_t turn) {
		instrumentClipView.padAction(x, y, 127);
		holdOn();
		instrumentClipView.modEncoderAction(0, turn);
		instrumentClipView.modEncoderAction(1, -turn);
		instrumentClipView.padAction(x, y, 0);
	}
	// An audition pad held and the horizontal encoder turned: the row a step longer or shorter than its clip
	// (InstrumentClipView::editNoteRowLength()).
	static void rowLength(int32_t y, int32_t steps) {
		instrumentClipView.padAction(kDisplayWidth + 1, y, 127);
		instrumentClipView.horizontalEncoderAction(steps);
		instrumentClipView.padAction(kDisplayWidth + 1, y, 0);
		finishAnimations();
	}
};

// Where a clip's parameter's automation nodes are wrong (nodesMisplacedIn()), read as the editor reads it.
std::string misplacedIn(Clip* clip, params::Kind kind, int32_t id) {
	std::array<char, MODEL_STACK_MAX_SIZE> memory{};
	ModelStackWithTimelineCounter* stack = currentSong->setupModelStackWithCurrentClip(memory.data());
	ModelStackWithAutoParam* param = automationView.getModelStackWithParamForClip(stack, clip, id, kind);
	if (param == nullptr || param->autoParam == nullptr) {
		return "";
	}
	return nodesMisplacedIn(*param->autoParam, param->getLoopLength());
}
// A clip's parameter's value at a position, as its automation plays it.
int32_t valueIn(Clip* clip, params::Kind kind, int32_t id, int32_t pos) {
	std::array<char, MODEL_STACK_MAX_SIZE> memory{};
	ModelStackWithTimelineCounter* stack = currentSong->setupModelStackWithCurrentClip(memory.data());
	ModelStackWithAutoParam* param = automationView.getModelStackWithParamForClip(stack, clip, id, kind);
	return param->autoParam->getValuePossiblyAtPos(pos, param);
}

// The synth's clip in the clip view, 96 ticks long and a step a pad, its gold knobs on delay (mode 3), which a held
// note's region automates rather than locks on the note.
class SynthClipView {
public:
	explicit SynthClipView(Instruments& world) : world_(world) {
		world.synth_clip->loopLength = 96;
		world.synth_clip->yScroll = 0;
		world.song->xZoom[NAVIGATION_CLIP] = 12;
		world.song->xScroll[NAVIGATION_CLIP] = 0;
		*world.synth->getModKnobMode() = 3;
		world.song->setCurrentClip(world.synth_clip);
		deluge::gui::setRootUILowLevel(&instrumentClipView);
		view.setActiveModControllableTimelineCounter(world.synth_clip);
	}
	~SynthClipView() {
		view.setActiveModControllableTimelineCounter(nullptr);
		world_.song->setCurrentClip(nullptr);
		firmware_host::showNoUI();
	}
	SynthClipView(const SynthClipView&) = delete;
	SynthClipView& operator=(const SynthClipView&) = delete;
	SynthClipView(SynthClipView&&) = delete;
	SynthClipView& operator=(SynthClipView&&) = delete;

private:
	Instruments& world_;
};

// A sequence of the gestures a user makes, each a line of text: generated from a seed, or replayed from a file, so that
// a sequence which freezes can be shrunk to the gestures which cause it.
class Gestures {
public:
	// "setup lane length shift nudge clear": the lane edited (0 synth LPF, 1 synth route, 2 kit row LPF, 3 kit LPF,
	// 4 MIDI CC, 5 the arrangement's LPF, 6 audio clip LPF), the clip's length, and the clip view's automation
	// settings.
	Gestures(Instruments& world, const std::string& setup) : world_(world) {
		int32_t length = 0;
		int32_t shift = 0;
		int32_t nudge = 0;
		int32_t clear = 0;
		std::sscanf(setup.c_str(), "setup %d %d %d %d %d", &lane_, &length, &shift, &nudge, &clear);
		*world.synth->getModKnobMode() = 3;
		*world.drum->getModKnobMode() = 3;
		shift_.emplace(FlashStorage::automationShift, shift != 0);
		nudge_.emplace(FlashStorage::automationNudgeNote, nudge != 0);
		clear_.emplace(FlashStorage::automationClear, clear != 0);
		switch (lane_) {
		case 0:
			clip_ = world.synth_clip;
			editor_.emplace(world, clip_, params::Kind::PATCHED, params::LOCAL_LPF_FREQ, length);
			break;
		case 1:
			clip_ = world.synth_clip;
			editor_.emplace(world, clip_, params::Kind::PATCH_CABLE, lfoToPan(), length);
			break;
		case 2:
			clip_ = world.kit_clip;
			world.kit->selectedDrum = world.drum;
			world.kit_clip->affectEntire = false;
			editor_.emplace(world, clip_, params::Kind::PATCHED, params::LOCAL_LPF_FREQ, length);
			break;
		case 3:
			clip_ = world.kit_clip;
			world.kit_clip->affectEntire = true;
			editor_.emplace(world, clip_, params::Kind::UNPATCHED_GLOBAL, params::UNPATCHED_LPF_FREQ, length);
			break;
		case 4:
			clip_ = world.addMidiClip();
			editor_.emplace(world, clip_, params::Kind::MIDI, 74, length);
			break;
		case 5:
			clip_ = nullptr;
			editor_.emplace(world, params::Kind::UNPATCHED_GLOBAL, params::UNPATCHED_LPF_FREQ);
			break;
		default:
			clip_ = world.audio_clip;
			editor_.emplace(world, clip_, params::Kind::UNPATCHED_GLOBAL, params::UNPATCHED_LPF_FREQ, length);
			break;
		}
	}
	~Gestures() {
		if (inClipView_) {
			perform("toggleClipView");
		}
		playback_.reset();
		editor_.reset();
		world_.kit_clip->affectEntire = false;
	}
	Gestures(const Gestures&) = delete;
	Gestures& operator=(const Gestures&) = delete;
	Gestures(Gestures&&) = delete;
	Gestures& operator=(Gestures&&) = delete;

	static std::string randomSetup(std::mt19937& rng) {
		const std::array<int32_t, 5> lengths{96, 100, 192, 384, 36};
		std::array<char, 64> b{};
		const auto lane = static_cast<int32_t>(rng() % 7);
		const int32_t length = lengths.at(rng() % lengths.size());
		const auto shift = static_cast<int32_t>(rng() % 2);
		const auto nudge = static_cast<int32_t>(rng() % 2);
		const auto clear = static_cast<int32_t>(rng() % 2);
		snprintf(b.data(), b.size(), "setup %d %d %d %d %d", lane, length, shift, nudge, clear);
		return b.data();
	}

	// The next gesture, chosen at random as a user might make it here.
	std::string generate(std::mt19937& rng) {
		auto pick = [&](int32_t n) { return static_cast<int32_t>(rng() % static_cast<uint32_t>(n)); };
		auto dir = [&] { return pick(2) != 0 ? 1 : -1; };
		std::array<char, 64> b{};
		const int32_t x = pick(kDisplayWidth);
		const int32_t y = pick(kDisplayHeight);
		if (inClipView_) {
			switch (pick(9)) {
			case 0:
			case 1:
				snprintf(b.data(), b.size(), "cvNote %d %d", x, y);
				break;
			case 2:
				snprintf(b.data(), b.size(), "cvTurnOnNote %d %d %d", x, y, pick(31) - 15);
				break;
			case 3:
				snprintf(b.data(), b.size(), "cvNudge %d %d %d", x, y, dir());
				break;
			case 4:
				snprintf(b.data(), b.size(), "cvShiftNotes %d", dir());
				break;
			case 5:
				snprintf(b.data(), b.size(), "cvRowLength %d %d", y, dir());
				break;
			case 6:
				return "undo";
			case 7:
				return "redo";
			default:
				return "toggleClipView";
			}
			return b.data();
		}
		switch (pick(24)) {
		case 0:
		case 1:
		case 2:
			snprintf(b.data(), b.size(), "tap %d %d", x, y);
			break;
		case 3:
			snprintf(b.data(), b.size(), "longPress %d %d %d %d", x, y, pick(kDisplayWidth), pick(kDisplayHeight));
			break;
		case 4:
			snprintf(b.data(), b.size(), "knobOnHeld %d %d %d %d", x, y, pick(2), pick(41) - 20);
			break;
		case 5:
			snprintf(b.data(), b.size(), "knob %d %d", pick(2), pick(21) - 10);
			break;
		case 6:
			return "padSelection";
		case 7:
			snprintf(b.data(), b.size(), "length %d", dir());
			break;
		case 8:
			return clip_ == nullptr || clip_->loopLength <= 768 ? "double" : "noop";
		case 9:
			snprintf(b.data(), b.size(), "shiftAuto %d", dir());
			break;
		case 10:
			snprintf(b.data(), b.size(), "scroll %d", dir());
			break;
		case 11:
			snprintf(b.data(), b.size(), "zoom %d", dir());
			break;
		case 12:
			return "copy";
		case 13:
			return "paste";
		case 14:
			return "delete";
		case 15:
		case 16:
			return "undo";
		case 17:
			return "redo";
		case 18:
			return "playOrStop";
		case 19:
			snprintf(b.data(), b.size(), "advance %d", 1 + pick(static_cast<int32_t>(4 * kSamplesPerStep)));
			break;
		case 20:
			// An audio clip records audio, which the tests don't build.
			return clip_ != nullptr && clip_->type == ClipType::AUDIO ? "noop" : "record";
		case 21:
			return "interpolation";
		case 22:
			snprintf(b.data(), b.size(), "select %d", dir());
			break;
		default:
			return clip_ != nullptr && clip_->type == ClipType::INSTRUMENT && !playback_ ? "toggleClipView" : "noop";
		}
		return b.data();
	}

	void perform(const std::string& gesture) {
		std::array<int32_t, 4> a{};
		std::array<char, 32> name{};
		std::sscanf(gesture.c_str(), "%31s %d %d %d %d", name.data(), &a[0], &a[1], &a[2], &a[3]);
		const std::string g = name.data();
		// A gesture of the view not showing isn't made: a shrunk sequence keeps only what a user could do.
		const bool clip_view_gesture = g.starts_with("cv");
		const bool either_view = g == "undo" || g == "redo" || g == "toggleClipView";
		if (!either_view && clip_view_gesture != inClipView_) {
			return;
		}
		if (std::getenv("DELUGE_GESTURES_TRACE") != nullptr) {
			std::fputs((gesture + "\n").c_str(), stderr);
		}
		if (g == "tap") {
			tap(a[0], a[1]);
		}
		else if (g == "longPress") {
			longPress(a[0], a[1], a[2], a[3]);
		}
		else if (g == "knobOnHeld") {
			knobOnHeld(a[0], a[1], a[2], a[3]);
		}
		else if (g == "knob") {
			automationView.modEncoderAction(a[0], a[1]);
		}
		else if (g == "padSelection") {
			press(button::SHIFT);
			tap(0, kPadSelectionPadY);
			release(button::SHIFT);
		}
		else if (g == "length") {
			shorten(a[0]);
		}
		else if (g == "double") {
			doubleClip();
		}
		else if (g == "shiftAuto") {
			shiftAuto(a[0]);
		}
		else if (g == "scroll") {
			scroll(a[0]);
		}
		else if (g == "zoom") {
			zoom(a[0]);
		}
		else if (g == "copy") {
			copyAuto();
		}
		else if (g == "paste") {
			pasteAuto();
		}
		else if (g == "delete") {
			press(button::SHIFT);
			automationView.modEncoderButtonAction(0, true);
			automationView.modEncoderButtonAction(0, false);
			release(button::SHIFT);
		}
		else if (g == "undo") {
			undo();
		}
		else if (g == "redo") {
			redo();
		}
		else if (g == "playOrStop") {
			if (playback_) {
				playback_.reset();
			}
			else {
				playback_.emplace(world_, clip_);
			}
		}
		else if (g == "advance") {
			if (playback_) {
				playback_->play(static_cast<uint32_t>(a[0]));
				Playback::showAutomation();
			}
		}
		else if (g == "record") {
			press(button::RECORD);
			release(button::RECORD);
		}
		else if (g == "interpolation") {
			press(button::SHIFT);
			tap(0, kInterpolationPadY);
			release(button::SHIFT);
		}
		else if (g == "select") {
			automationView.selectEncoderAction(a[0]);
		}
		else if (g == "toggleClipView") {
			press(button::CLIP_VIEW);
			release(button::CLIP_VIEW);
			finishAnimations();
			inClipView_ = deluge::gui::getRootUI() == &instrumentClipView;
		}
		else if (g == "cvNote") {
			ClipViewPads::note(a[0], a[1]);
		}
		else if (g == "cvTurnOnNote") {
			ClipViewPads::turnOnNote(a[0], a[1], a[2]);
		}
		else if (g == "cvNudge") {
			instrumentClipView.padAction(a[0], a[1], 127);
			press(button::X_ENC);
			instrumentClipView.horizontalEncoderAction(a[2]);
			release(button::X_ENC);
			instrumentClipView.padAction(a[0], a[1], 0);
		}
		else if (g == "cvShiftNotes") {
			press(button::Y_ENC);
			instrumentClipView.horizontalEncoderAction(a[0]);
			release(button::Y_ENC);
		}
		else if (g == "cvRowLength") {
			instrumentClipView.padAction(kDisplayWidth + 1, a[0], 127);
			instrumentClipView.horizontalEncoderAction(a[1]);
			instrumentClipView.padAction(kDisplayWidth + 1, a[0], 0);
			finishAnimations();
		}
		if (!inClipView_ && automationView.onAutomationOverview()) {
			tap(kLpfPad[0], kLpfPad[1]);
		}
		const std::string wrong = editor_->nodesMisplaced();
		if (!wrong.empty()) {
			FAIL(("misplaced after " + gesture + ": " + wrong).c_str());
		}
	}

private:
	Instruments& world_;
	int32_t lane_ = 0;
	Clip* clip_ = nullptr;
	bool inClipView_ = false;
	std::optional<SettingFor> shift_;
	std::optional<SettingFor> nudge_;
	std::optional<SettingFor> clear_;
	std::optional<ParamEditor> editor_;
	std::optional<Playback> playback_;
};
// The seeds the gestures test runs by default, each of which passes.
constexpr uint32_t kSeeds = 400;
uint32_t fromEnvironment(const char* name, uint32_t fallback) {
	const char* value = std::getenv(name);
	return value != nullptr ? static_cast<uint32_t>(std::strtoul(value, nullptr, 10)) : fallback;
}
} // namespace

TEST_GROUP(FreezeTests){};

// Found to freeze ---------------------------------------------------------------------------------------------------

// A row made a step longer than its clip, its audition pad held and the horizontal encoder turned, then a note held on
// it and a gold knob turned: the note's region runs to the next note round the row's longer loop, and is written to
// the clip's automation, which loops at the clip's length. A region longer than
// the clip wraps onto itself, putting nodes out of order: E433 (AutoParam::setValueForRegion() limits where a region
// starts, not its length).
IGNORE_TEST(FreezeTests, AKnobTurnedOnANoteOfARowLongerThanItsClipSetsItsValueInOrder) {
	Instruments world;
	SynthClipView clip_view(world);
	ClipViewPads::rowLength(5, 1);
	NoteRow* row = world.synth_clip->getNoteRowOnScreen(5, world.song);
	const int32_t row_length = row != nullptr ? row->loopLengthIfIndependent : 0;
	const int32_t before = valueIn(world.synth_clip, params::Kind::PATCHED, params::GLOBAL_DELAY_RATE, 12);
	ClipViewPads::turnOnNote(1, 5, 2);

	LONGS_EQUAL(108, row_length);
	CHECK(valueIn(world.synth_clip, params::Kind::PATCHED, params::GLOBAL_DELAY_RATE, 12) != before);
	STRCMP_EQUAL("", misplacedIn(world.synth_clip, params::Kind::PATCHED, params::GLOBAL_DELAY_RATE).c_str());
}

// A clip without notes or automation actions no tick until its loop's end, so its live position is its last
// processed one, 0, plus the ticks played since. Shortened to before that position while recording, the live
// position is past its end until the next tick is actioned; a gold knob turned before then records the 0.2 seconds
// it clears there, leaving nodes past the clip's end: "iiii" (AutoParam::homogenizeRegion()). On the device, the turn
// must come within a tick of the shortening.
IGNORE_TEST(FreezeTests, AKnobRecordedJustAfterAPlayingClipIsShortenedPastThePlayheadRecordsWithinTheClip) {
	Instruments world;
	ParamEditor editor(world, world.synth_clip, params::Kind::PATCHED, params::LOCAL_LPF_FREQ);
	press(button::RECORD);
	release(button::RECORD);
	int32_t shortened = 0;
	{
		Playback playback(world);
		playback.play((136 * kSamplesPerTick) + 100);
		for (int32_t i = 0; i < 6; ++i) {
			shorten(-1);
		}
		shortened = world.synth_clip->loopLength;
		automationView.modEncoderAction(0, 10);
		press(button::RECORD);
		release(button::RECORD);
	}

	LONGS_EQUAL(120, shortened);
	CHECK(editor.automated());
	STRCMP_EQUAL("", editor.nodesMisplaced().c_str());
}

// A row a step or two longer than its clip lets the automation editor scroll to a page past the clip's end, which it
// greys. The clip button goes to the clip view, where the row is lengthened, and back to the automation overview, where
// the parameter's pad opens it again. Automation pasted there leaves a node before the page, past the clip's end
// (AutoParam::paste(), at startPos - 1), and the next pad pressed anywhere then freezes: "iiii".
IGNORE_TEST(FreezeTests, PastingOnAPagePastTheClipsEndLeavesItsAutomationWithinTheClip) {
	Instruments world;
	ParamEditor editor(world, world.synth_clip, params::Kind::PATCHED, params::LOCAL_LPF_FREQ, 180);
	longPress(0, 0, 14, 7);
	copyAuto();
	clipButton();
	const bool in_clip_view = deluge::gui::getRootUI() == &instrumentClipView;
	ClipViewPads::rowLength(3, 1);
	ClipViewPads::rowLength(3, 1);
	clipButton();
	const bool on_overview = automationView.onAutomationOverview();
	tap(kLpfPad[0], kLpfPad[1]);
	const bool in_editor = automationView.inAutomationEditor();
	scroll(1);
	const int32_t page_start = world.song->xScroll[NAVIGATION_CLIP];
	pasteAuto();
	const std::string pasted = editor.nodesMisplaced();
	scroll(-1);
	tap(2, 2);

	CHECK(in_clip_view);
	CHECK(on_overview);
	CHECK(in_editor);
	CHECK(page_start >= world.synth_clip->loopLength);
	STRCMP_EQUAL("", pasted.c_str());
	STRCMP_EQUAL("", editor.nodesMisplaced().c_str());
}

// Automation shifted so its first node is after the clip's start and a node falls on the step a shortening removes:
// to keep the value at the clip's start, the shortening reads it (AutoParam::trimToLength()) at the new length while
// the node past it is still there, interpolating between two nodes no distance apart. That divides by zero, which
// kills the tests with SIGFPE; the device's division gives a wrong value instead.
IGNORE_TEST(FreezeTests, ShorteningAClipWhoseAutomationWasShiftedKeepsItsValueAtTheStart) {
	Instruments world;
	ParamEditor editor(world, world.synth_clip, params::Kind::PATCHED, params::LOCAL_LPF_FREQ);
	longPress(0, 1, 6, 1);
	shiftAuto(-1);
	zoom(1);
	shiftAuto(-1);
	zoom(-1);
	const int32_t at_start = editor.at(0);
	shorten(-1);

	LONGS_EQUAL(180, world.synth_clip->loopLength);
	LONGS_EQUAL(at_start, editor.at(0));
	STRCMP_EQUAL("", editor.nodesMisplaced().c_str());
}

// Gestures ----------------------------------------------------------------------------------------------------------

// Seeded random sequences of the automation view's and the clip view's gestures, from a random setup, leave the
// automation edited with its nodes in place and freeze nothing. DELUGE_GESTURES_SEED, _COUNT and _STEPS choose the
// seeds and each sequence's length; DELUGE_GESTURES_DUMP names a file each sequence is written to, as it's made, and
// DELUGE_GESTURES_REPLAY one to replay; DELUGE_GESTURES_TRACE prints each gesture made. shrink_gestures.py shrinks a
// sequence which fails to the fewest gestures failing the same way.
TEST(FreezeTests, RandomGesturesLeaveAutomationInPlace) {
	if (const char* replay = std::getenv("DELUGE_GESTURES_REPLAY")) {
		std::ifstream in(replay);
		std::string setup;
		std::getline(in, setup);
		Instruments world;
		Gestures gestures(world, setup);
		for (std::string line; std::getline(in, line);) {
			if (!line.empty()) {
				gestures.perform(line);
			}
		}
		return;
	}
	const uint32_t first = fromEnvironment("DELUGE_GESTURES_SEED", 1);
	const uint32_t count = fromEnvironment("DELUGE_GESTURES_COUNT", kSeeds);
	const uint32_t steps = fromEnvironment("DELUGE_GESTURES_STEPS", 150);
	const char* dump = std::getenv("DELUGE_GESTURES_DUMP");
	// A search names each seed as it starts, so a freeze, which ends the run, can be traced to its seed.
	const bool searching = std::getenv("DELUGE_GESTURES_COUNT") != nullptr;
	for (uint32_t seed = first; seed < first + count; ++seed) {
		if (searching) {
			std::fputs(("seed " + std::to_string(seed) + "\n").c_str(), stderr);
		}
		std::mt19937 rng(seed);
		const std::string setup = Gestures::randomSetup(rng);
		std::ofstream out;
		if (dump != nullptr) {
			out.open(dump);
			out << setup << '\n' << std::flush;
		}
		Instruments world;
		Gestures gestures(world, setup);
		for (uint32_t i = 0; i < steps; ++i) {
			const std::string gesture = gestures.generate(rng);
			if (dump != nullptr) {
				out << gesture << '\n' << std::flush;
			}
			gestures.perform(gesture);
		}
	}
}
