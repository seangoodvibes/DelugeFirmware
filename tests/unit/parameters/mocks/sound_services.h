#ifndef DELUGE_PARAMETER_TEST_SOUND_SERVICES_H
#define DELUGE_PARAMETER_TEST_SOUND_SERVICES_H

#include <cstdint>

namespace parameter_test {
// How many times a sound has recalculated its patching to a destination, as an active clip's sound does when its
// routes change.
extern int32_t patching_recalculations;
// Playback while a test records automation live: the clock's internal tick, in samples, and whether the song plays
// its clips. Zero and false, outside such a test, make reaching either fail the test.
extern uint32_t time_per_internal_tick;
extern bool clips_active;
} // namespace parameter_test

#endif // DELUGE_PARAMETER_TEST_SOUND_SERVICES_H
