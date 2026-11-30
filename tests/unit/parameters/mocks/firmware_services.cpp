// Services which the production action logger, clips, outputs and sounds reach, and which these tests don't link:
// UI, playback, MIDI and file loading. The few the tests reach answer as the firmware does with no UI shown, no
// playback and nothing to load; every other one fails if called.
#include "CppUTest/TestHarness.h"
#include "dsp/granular/GranularProcessor.h"
#include "gui/ui/sound_editor.h"
#include "gui/ui/ui.h"
#include "gui/views/arranger_view.h"
#include "gui/views/automation_view.h"
#include "gui/views/instrument_clip_view.h"
#include "gui/views/session_view.h"
#include "gui/views/timeline_view.h"
#include "gui/views/view.h"
#include "hid/display/display.h"
#include "io/midi/midi_device_manager.h"
#include "io/midi/midi_follow.h"
#include "model/clip/instrument_clip.h"
#include "model/clip/instrument_clip_minder.h"
#include "model/fx/stutterer.h"
#include "model/instrument/kit.h"
#include "model/mod_controllable/filters/filter_config.h"
#include "model/note/note_row.h"
#include "model/sample/sample_recorder.h"
#include "model/song/song.h"
#include "modulation/arpeggiator.h"
#include "modulation/params/param.h"
#include "modulation/sidechain/sidechain.h"
#include "playback/mode/playback_mode.h"
#include "playback/mode/session.h"
#include "playback/playback_handler.h"
#include "processing/engines/audio_engine.h"
#include "processing/sound/sound.h"
#include "util/functions.h"
#include <cstdlib>
#include <source_location>

namespace {
[[noreturn]] void unexpectedService(std::source_location caller = std::source_location::current()) {
	FAIL((SimpleString("Unexpected firmware service in parameter test: ") + caller.function_name()).asCharString());
	std::abort();
}
} // namespace

// The production signatures are kept, so these can't be static or const.
// NOLINTBEGIN(readability-convert-member-functions-to-static,readability-make-member-function-const,cppcoreguidelines-avoid-non-const-global-variables)
PlaybackMode* currentPlaybackMode = nullptr;
deluge::hid::Display* display = nullptr;
namespace MIDIDeviceManager {
bool differentiatingInputsByDevice = false;
MIDICable* readDeviceReferenceFromFile(Deserializer& /*reader*/) {
	unexpectedService();
}
} // namespace MIDIDeviceManager

// No UI is shown: there's no current or root UI, UI mode or clip, and nothing to redraw.
namespace deluge::gui {
UI* getCurrentUI() {
	return nullptr;
}
RootUI* getRootUI() {
	return nullptr;
}
bool isNoUIModeActive() {
	return true;
}
bool SoundEditor::inNoteEditor() {
	return false;
}
bool SoundEditor::inNoteRowEditor() {
	return false;
}
void changeRootUI(UI* /*newUI*/) {
	unexpectedService();
}
void exitUIMode(uint32_t /*uiMode*/) {
	unexpectedService();
}
void renderUIsForOled() {
	unexpectedService();
}
void renderingNeededRegardlessOfUI(uint32_t /*whichMainRows*/, uint32_t /*whichSideRows*/) {
	unexpectedService();
}
void uiNeedsRendering(UI* /*ui*/, uint32_t /*whichMainRows*/, uint32_t /*whichSideRows*/) {
	unexpectedService();
}
bool ArrangerView::initiateXScroll(int32_t /*newScrollPos*/) {
	unexpectedService();
}
void ArrangerView::repopulateOutputsOnScreen(bool /*doRender*/) {
	unexpectedService();
}
void AutomationView::resetShortcutBlinking() {
	unexpectedService();
}
void InstrumentClipView::recalculateColours() {
	unexpectedService();
}
void SessionView::setLedStates() {
	unexpectedService();
}
void SessionView::transitionToSessionView() {
	unexpectedService();
}
void SessionView::transitionToViewForClip(Clip* /*clip*/) {
	unexpectedService();
}
void TimelineView::initiateXScroll(uint32_t /*newXScroll*/, int32_t /*numSquaresToScroll*/) {
	unexpectedService();
}
void TimelineView::initiateXZoom(int32_t /*zoomMagnitude*/, int32_t /*newScroll*/, uint32_t /*oldZoom*/) {
	unexpectedService();
}
void TimelineView::setTripletsLEDState() {
	unexpectedService();
}
void View::setActiveModControllableTimelineCounter(TimelineCounter* /*playPositionCounter*/,
                                                   bool /*shouldSendMidiFeedback*/) {
	unexpectedService();
}
void View::setKnobIndicatorLevels() {
	unexpectedService();
}
void View::setModLedStates() {
	unexpectedService();
}
} // namespace deluge::gui
Clip* getCurrentClip() {
	return nullptr;
}
InstrumentClip* getCurrentInstrumentClip() {
	unexpectedService();
}
void InstrumentClipMinder::setLedStates() {
	unexpectedService();
}

// No playback runs, and nothing loads from SD.
namespace AudioEngine {
void routineWithClusterLoading(bool /*mayProcessUserActionsBetween*/) {
}
} // namespace AudioEngine
void PlaybackHandler::expectEvent() {
	unexpectedService();
}
int32_t PlaybackHandler::getActualArrangementRecordPos() {
	unexpectedService();
}
int32_t PlaybackHandler::getNumSwungTicksInSinceLastActionedSwungTick(uint32_t* /*timeRemainder*/) {
	unexpectedService();
}
bool Session::willClipContinuePlayingAtEnd(ModelStackWithTimelineCounter const* /*modelStack*/) {
	unexpectedService();
}
// MIDI follow holds no notes, so a clip being freed has nothing to forget.
void MidiFollow::removeClip(Clip* /*clip*/) {
}
void SampleRecorder::abort() {
	unexpectedService();
}

// The song has no overdubs pending; the rest of the song's code isn't reached.
bool Song::deletePendingOverdubs(Output* /*onlyWithOutput*/, int32_t* /*originalClipIndex*/,
                                 bool /*createConsequencesForOtherLinearlyRecordingClips*/) {
	return false;
}
int32_t Song::getYScrollSongViewWithoutPendingOverdubs() {
	return songViewYScroll;
}
void Song::clearArrangementBeyondPos(int32_t /*pos*/, Action* /*action*/) {
	unexpectedService();
}
int32_t Song::convertSyncLevelFromFileValueToInternalValue(int32_t /*fileValue*/) {
	unexpectedService();
}
ParamManager* Song::getBackedUpParamManagerPreferablyWithClip(ModControllableAudio* /*modControllable*/, Clip* /*clip*/,
                                                              ParamManager* /*stealInto*/) {
	unexpectedService();
}
Clip* Song::getSyncScalingClip() {
	unexpectedService();
}
bool Song::isClipActive(Clip const* /*clip*/) const {
	unexpectedService();
}
void Song::setClipLength(Clip* /*clip*/, uint32_t /*newLength*/, Action* /*action*/, bool /*mayReSyncClip*/) {
	unexpectedService();
}

// Instrument clips, kits, note rows and sounds aren't linked, and their file loading isn't reached.
int32_t InstrumentClip::getNoteRowId(NoteRow* /*noteRow*/, int32_t /*noteRowIndex*/) {
	unexpectedService();
}
Drum* Kit::getDrumFromIndex(int32_t /*index*/) {
	unexpectedService();
}
int32_t Kit::getDrumIndex(Drum* /*drum*/) {
	unexpectedService();
}
SequenceDirection NoteRow::getEffectiveSequenceDirectionMode(ModelStackWithNoteRow const* /*modelStack*/) {
	unexpectedService();
}
bool NoteRow::hasIndependentPlayPos() {
	unexpectedService();
}
Error Sound::createParamManagerForLoading(ParamManagerForTimeline* /*paramManager*/) {
	unexpectedService();
}
bool ArpeggiatorSettings::readCommonTagsFromFile(Deserializer& /*reader*/, char const* /*tagName*/,
                                                 Song* /*songToConvertSyncLevel*/) {
	unexpectedService();
}
void SideChain::cloneFrom(SideChain* /*other*/) {
	unexpectedService();
}
void Stutterer::endStutter(ParamManagerForTimeline* /*paramManager*/) {
	unexpectedService();
}
GranularProcessor::~GranularProcessor() {
	unexpectedService();
}
namespace deluge::modulation::params {
ParamType fileKeyToParam(Kind /*kind*/, char const* /*name*/) {
	unexpectedService();
}
ParamType fileStringToParam(Kind /*kind*/, char const* /*name*/, bool /*allowPatched*/) {
	unexpectedService();
}
} // namespace deluge::modulation::params
int32_t howMuchMoreMagnitude(uint32_t /*to*/, uint32_t /*from*/) {
	unexpectedService();
}
char const* launchStyleToString(LaunchStyle /*launchStyle*/) {
	unexpectedService();
}
char const* sequenceDirectionModeToString(SequenceDirection /*sequenceDirectionMode*/) {
	unexpectedService();
}
PatchSource stringToSource(char const* /*string*/) {
	unexpectedService();
}
FilterRoute stringToFilterRoute(char const* /*string*/) {
	unexpectedService();
}
FilterMode stringToLPFType(char const* /*string*/) {
	unexpectedService();
}
// NOLINTEND(readability-convert-member-functions-to-static,readability-make-member-function-const,cppcoreguidelines-avoid-non-const-global-variables)
