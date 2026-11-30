#ifndef DELUGE_PARAMETER_TEST_SOUND_SERVICES_H
#define DELUGE_PARAMETER_TEST_SOUND_SERVICES_H

#include <cstdint>

namespace parameter_test {
// How many times a sound has recalculated its patching to a destination, as an active clip's sound does when its
// routes change.
extern int32_t patching_recalculations;
} // namespace parameter_test

#endif // DELUGE_PARAMETER_TEST_SOUND_SERVICES_H
