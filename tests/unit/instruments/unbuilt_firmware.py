#!/usr/bin/env python3
"""Writes a stand-in for every firmware symbol the instrument tests link against and don't build.

The tests build the firmware's instruments, clips and MIDI input whole, and those refer to the rest of the firmware:
the UI, the audio engine, the SD card and the hardware. This links the tests once, leaving what's missing unresolved,
asks the result which symbols those are, and writes a C file with one definition for each:

  a function   fails the test which calls it, naming the function (unbuilt_firmware() in host_services.cpp)
  a vtable     of a class whose file isn't built: each of its virtual functions fails the test which calls it
  an object    64 KB of zeroes: nothing constructed it, so it reads as zero. Only for the objects named in
               ZEROED_OBJECTS below and the UI's own (deluge::gui); any other missing object stops the build

Nothing here is written by hand from a firmware signature, so a change to the firmware can't leave a stand-in
behind: what's built is the firmware's, and what isn't can't be called without failing.

  unbuilt_firmware.py --output unbuilt_firmware.c --nm <nm> -- <link command without -o>
"""
import argparse
import os
import subprocess
import sys
import tempfile

# Objects of firmware which isn't built, which the tests' code reads but nothing constructs. Each reads as zero:
# no audio engine runs, no card is accessed, and the settings in flash are zero.
ZEROED_OBJECTS = (
    'AudioEngine::',
    'FlashStorage::',
    'Cluster::size',
    'deluge::gui::',
    'deluge::hid::display::OLED::',
    'deluge::hid::encoders::',
    'deluge::usb_audio::',
    'InstrumentClipMinder::',
    'FmCore::algorithms',
)
# Symbols without C++ names, whose kind the name doesn't give. One which isn't here stops the build.
C_OBJECTS = {
    'activeDeserializer', 'audioFileManager', 'currentlyAccessingCard', 'cvEngine', 'preLoadedSong',
    'preLoadedSongIsComplete', 'sdRoutineLock', 'song_firmware_version', 'stemExport', 'zeroMPEValues',
    'smSerializer', 'smJsonSerializer', 'smDeserializer', 'smJsonDeserializer', 'writeJsonFlag',
    'anyUSBSendingStillHappening', 'anythingInUSBOutputBuffer', 'developerSysexCodeReceived', 'midiTxBuffer',
    'uartItems',
}
C_FUNCTIONS = {
    'f_close', 'f_closedir', 'f_lseek', 'f_mkdir', 'f_open', 'f_opendir', 'f_read', 'f_readdir', 'f_rename',
    'f_stat', 'f_unlink', 'f_write', 'floatToString', 'getRxBufferEnd', 'getSystemTicks', 'setOutputState',
    'slotToString', 'snprintf_', 'sprintf_', 'yield', 'routineForSD', 'pack_8bit_to_7bit', 'pack_8to7_rle',
    'unpack_7bit_to_8bit', 'unpack_7to8_rle', 'R_SFLASH_ByteProgram', 'R_SFLASH_EraseSector',
    'ENTER_CRITICAL_SECTION', 'EXIT_CRITICAL_SECTION', 'enqueueCVMessage', 'enqueueOLEDFrame', 'uartPrintln',
    'uartPrint', 'uartPrintNumber', 'uartFlushIfNotSending', 'uartGetTxBufferSpace', 'msToSlowTimerCount',
    'disk_status', 'oledRoutine',
}
OBJECT_BYTES = 65536
VTABLE_SLOTS = 128


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('--output', required=True)
    ap.add_argument('--nm', default='nm')
    ap.add_argument('link', nargs=argparse.REMAINDER, help='the link command, after --')
    args = ap.parse_args()
    link = [word for word in args.link if word != '--']

    with tempfile.TemporaryDirectory() as folder:
        trial = os.path.join(folder, 'trial')
        done = subprocess.run(link + ['-Wl,--unresolved-symbols=ignore-all', '-o', trial], capture_output=True,
                              text=True)
        if done.returncode != 0:
            sys.stderr.write(done.stderr)
            return 1
        listed = subprocess.run([args.nm, '-u', trial], capture_output=True, text=True, check=True).stdout
    # A symbol a shared library provides carries its version (name@GLIBC_2.x); the rest are the firmware's.
    symbols = sorted({line.split()[-1] for line in listed.splitlines()
                      if line.split() and '@' not in line.split()[-1]} - {'_ITM_deregisterTMCloneTable',
                                                                         '_ITM_registerTMCloneTable',
                                                                         '__gmon_start__'})
    names = subprocess.run(['c++filt'], input='\n'.join(symbols), capture_output=True, text=True,
                           check=True).stdout.splitlines()

    lines = ['/* Written by unbuilt_firmware.py: stand-ins for the firmware the instrument tests do not build. */',
             'extern void unbuilt_firmware(const char* symbol) __attribute__((noreturn));', '']
    functions = objects = vtables = 0
    refused = []
    for index, (symbol, name) in enumerate(zip(symbols, names)):
        mangled = symbol.startswith('_Z')
        if name.startswith('vtable for '):
            # Of a class whose file isn't built. Every virtual function of an object of that class fails the test.
            lines.append(f'static void unbuilt_{index}_call(void) {{ unbuilt_firmware("{symbol}"); }}')
            lines.append(f'void (*const unbuilt_{index}[{VTABLE_SLOTS}])(void) __asm__("{symbol}") = '
                         f'{{[0 ... {VTABLE_SLOTS - 1}] = unbuilt_{index}_call}};')
            vtables += 1
            continue
        if name.startswith(('typeinfo for ', 'typeinfo name for ', 'VTT for ')):
            lines.append(f'char unbuilt_{index}[64] __asm__("{symbol}");')
            continue
        if (mangled and '(' in name) or (not mangled and symbol in C_FUNCTIONS):
            lines.append(f'void unbuilt_{index}(void) __asm__("{symbol}");')
            lines.append(f'void unbuilt_{index}(void) {{ unbuilt_firmware("{symbol}"); }}')
            functions += 1
        elif (mangled and name.startswith(ZEROED_OBJECTS)) or (not mangled and symbol in C_OBJECTS):
            lines.append(f'char unbuilt_{index}[{OBJECT_BYTES}] __asm__("{symbol}") __attribute__((aligned(16)));')
            objects += 1
        else:
            refused.append(name)
    if refused:
        sys.stderr.write('unbuilt_firmware.py: the instrument tests refer to these, which nothing built defines.\n'
                         'Build the file which defines each, or say in unbuilt_firmware.py what it is:\n  '
                         + '\n  '.join(refused) + '\n')
        return 1
    with open(args.output, 'w') as out:
        out.write('\n'.join(lines) + '\n')
    print(f'unbuilt_firmware.py: {functions} functions and the virtual functions of {vtables} classes fail if called, '
          f'{objects} objects read as zero')
    return 0


if __name__ == '__main__':
    sys.exit(main())
