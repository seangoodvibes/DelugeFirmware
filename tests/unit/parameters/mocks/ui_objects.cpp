// The action logger and clip code compare the current UI, and refer to playback and MIDI follow objects, by address.
// The tests show no UI and run no playback, so nothing reads these; their real definitions need the whole interface.
// This file deliberately sees only their names, giving each a placeholder of the same symbol.
#include <cstddef>

// The production names and types are fixed by the firmware headers this file doesn't include.
// NOLINTBEGIN(cppcoreguidelines-avoid-c-arrays,cppcoreguidelines-avoid-non-const-global-variables,readability-identifier-naming)
namespace deluge::gui {
alignas(std::max_align_t) unsigned char arrangerView[1];
alignas(std::max_align_t) unsigned char audioClipView[1];
alignas(std::max_align_t) unsigned char automationView[1];
alignas(std::max_align_t) unsigned char instrumentClipView[1];
alignas(std::max_align_t) unsigned char keyboardScreen[1];
alignas(std::max_align_t) unsigned char loadPatternUI[1];
alignas(std::max_align_t) unsigned char sessionView[1];
alignas(std::max_align_t) unsigned char soundEditor[1];
} // namespace deluge::gui
alignas(std::max_align_t) unsigned char midiFollow[1];
alignas(std::max_align_t) unsigned char session[1];
// NOLINTEND(cppcoreguidelines-avoid-c-arrays,cppcoreguidelines-avoid-non-const-global-variables,readability-identifier-naming)
