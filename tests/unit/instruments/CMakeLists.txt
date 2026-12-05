# The firmware's instruments, built whole: synths, kits with their drums, audio outputs, their clips, the song, and
# the MIDI input which reaches them. The parameter tests (../parameters) stand a small output in for these; here
# the classes are the firmware's, so what's tested includes how each passes MIDI input on.
#
# Their sources need a host whose pointers are 32 bits wide, as the firmware's are, so this is only built where
# the tests are built 32-bit (see ../../CMakeLists.txt): on Linux, as in CI.
#
# The rest of the firmware, which these refer to and the tests don't build, isn't written out by hand:
# unbuilt_firmware.py links the tests once and writes a stand-in for each symbol left over, which fails the test
# that calls it.
find_package(Python3 COMPONENTS Interpreter REQUIRED)

set(firmware ${CMAKE_CURRENT_SOURCE_DIR}/../../../src/deluge)
file(GLOB_RECURSE instrument_firmware_SOURCES CONFIGURE_DEPENDS ${firmware}/*.cpp ${firmware}/*.c)
# The UI, the hardware, the audio engine, the SD card and the firmware's own allocator and start-up: not built.
list(FILTER instrument_firmware_SOURCES EXCLUDE REGEX
  "/src/deluge/(memory|hid|drivers|testing|version)/|/src/deluge/deluge\\.cpp$|/gui/(ui|views|menu_item|context_menu|waveform|fonts)/|/io/debug/|/io/midi/(midi_engine|sysex)\\.cpp$|/processing/(engines|stem_export)/|/storage/(flash_storage|smsysex)\\.cpp$")
# Files which don't compile for a host: ARM-only code, or a header of the firmware's own C library.
list(FILTER instrument_firmware_SOURCES EXCLUDE REGEX
  "/dsp/dx/(EngineMkI|fm_core)\\.cpp$|/storage/audio/(audio_file|audio_file_manager)\\.cpp$|/storage/cluster/cluster\\.cpp$|/storage/wave_table/wave_table\\.cpp$|/processing/live/live_pitch_shifter_play_head\\.cpp$|/model/sync\\.cpp$")
# An instrument clip keeps the keyboard's state: its chord list and its column controls.
file(GLOB instrument_keyboard_SOURCES CONFIGURE_DEPENDS ${firmware}/gui/ui/keyboard/column_controls/*.cpp)
list(APPEND instrument_firmware_SOURCES ${firmware}/gui/ui/keyboard/chords.cpp ${instrument_keyboard_SOURCES})

set(instrument_INCLUDES
  ${CMAKE_CURRENT_SOURCE_DIR}/host
  ${CMAKE_CURRENT_SOURCE_DIR}/../parameters
  ${CMAKE_CURRENT_SOURCE_DIR}/../parameters/mocks/clip_iterators
  ${CMAKE_CURRENT_SOURCE_DIR}/../../32bit_unit_tests/mocks
  ${CMAKE_CURRENT_SOURCE_DIR}/../../../src
  ${firmware}
  ${CMAKE_CURRENT_SOURCE_DIR}/../../../src/NE10/inc
  ${CMAKE_CURRENT_SOURCE_DIR}/../../../src/lib
  ${CMAKE_CURRENT_SOURCE_DIR}/../../../src/OSLikeStuff
  ${CMAKE_CURRENT_SOURCE_DIR}/../../../src/fatfs
  ${simde_SOURCE_DIR}/simde)

add_library(InstrumentFirmware STATIC ${instrument_firmware_SOURCES})
target_include_directories(InstrumentFirmware PRIVATE ${instrument_INCLUDES})
target_compile_definitions(InstrumentFirmware PRIVATE IN_UNIT_TESTS=1 CPPUTEST_MEM_LEAK_DETECTION_DISABLED)
# The firmware's own warnings are the firmware build's to report.
target_compile_options(InstrumentFirmware PRIVATE -w -ffunction-sections -fdata-sections)
target_link_libraries(InstrumentFirmware PRIVATE CppUTestExt argon etl::etl)
set_target_properties(InstrumentFirmware PROPERTIES CXX_STANDARD 23 CXX_STANDARD_REQUIRED ON C_STANDARD 23)

# The parameter tests' allocator, which here answers the size of a block from an address inside it, as the
# firmware's String::set() asks.
add_library(InstrumentTestObjects OBJECT
  RunAllTests.cpp
  instrument_input_tests.cpp
  host_services.cpp
  ../parameters/mocks/memory.cpp)
target_include_directories(InstrumentTestObjects PRIVATE ${instrument_INCLUDES})
target_compile_definitions(InstrumentTestObjects PRIVATE
  IN_UNIT_TESTS=1 CPPUTEST_MEM_LEAK_DETECTION_DISABLED TEST_ALLOCATOR_SIZES_INTERIOR_ADDRESSES=1)
target_compile_options(InstrumentTestObjects PRIVATE -ffunction-sections -fdata-sections)
target_link_libraries(InstrumentTestObjects PRIVATE CppUTestExt argon etl::etl)
set_target_properties(InstrumentTestObjects PROPERTIES CXX_STANDARD 23 CXX_STANDARD_REQUIRED ON)

set(unbuilt ${CMAKE_CURRENT_BINARY_DIR}/unbuilt_firmware.c)
add_custom_command(
  OUTPUT ${unbuilt}
  COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/unbuilt_firmware.py --output ${unbuilt} --nm ${CMAKE_NM}
          -- ${CMAKE_CXX_COMPILER} -m32 $<TARGET_OBJECTS:InstrumentTestObjects> $<TARGET_FILE:InstrumentFirmware>
          $<TARGET_FILE:CppUTestExt> $<TARGET_FILE:CppUTest> -Wl,--gc-sections
  DEPENDS InstrumentFirmware InstrumentTestObjects $<TARGET_OBJECTS:InstrumentTestObjects> CppUTestExt CppUTest
          ${CMAKE_CURRENT_SOURCE_DIR}/unbuilt_firmware.py
  COMMAND_EXPAND_LISTS
  VERBATIM
  COMMENT "Writing stand-ins for the firmware the instrument tests don't build")

add_executable(InstrumentTests $<TARGET_OBJECTS:InstrumentTestObjects> ${unbuilt})
target_link_libraries(InstrumentTests PRIVATE InstrumentFirmware CppUTestExt CppUTest)
target_link_options(InstrumentTests PRIVATE -Wl,--gc-sections)
add_test(NAME InstrumentTests COMMAND InstrumentTests)
set_tests_properties(InstrumentTests PROPERTIES LABELS "instruments" TIMEOUT 60)
