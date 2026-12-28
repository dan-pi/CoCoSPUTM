# SPUTM-CoCo - SCUMM adventure game engine for the Tandy Color Computer 3
# Copyright (C) 2026 dan-pi and contributors.
#
# SPDX-License-Identifier: GPL-3.0-only

"""Native C tests of V2 delay encoding/expiry; no CoCo emulator."""
import ctypes
import random
import shutil
import subprocess
import tempfile
import unittest
from pathlib import Path

from test_shared_compat import function

CC = shutil.which("cc")

PREFIX = r'''
#include <stdint.h>
#include <string.h>
#define NUM_SCRIPT_SLOTS 20
#define PROC_STATE_WAITING_FOR_TIMER 2
#define PROC_STATE_RUNNING 1
struct { uint8_t proc_state[20]; int32_t proc_wait_timer[20]; } vm_state;
uint8_t ntsc, active_script_slot;
static uint8_t bytes[3], *pc;
static uint16_t variable_value;
static void set_proc_state(uint8_t slot, uint8_t state) { vm_state.proc_state[slot] = state; }
static uint8_t read_byte(void) { return 0; }
static uint8_t opcode;
typedef uint8_t varref_t;
static varref_t read_varref(void) { return 0; }
#define READ_VAR(r) vm_read_var(r)
static uint16_t vm_read_var(uint8_t var) { (void)var; return variable_value; }
static uint8_t vm_timer_next(uint8_t slot, uint8_t elapsed, uint8_t *state, int32_t *timers) {
  for (; slot < NUM_SCRIPT_SLOTS; ++slot) {
    if (state[slot] == PROC_STATE_WAITING_FOR_TIMER) {
      timers[slot] += elapsed;
      if (timers[slot] >= 0) return slot;
    }
  }
  return 0xff;
}
'''

WRAPPER = r'''
int32_t decode(uint32_t encoded) {
    bytes[0] = encoded; bytes[1] = encoded >> 8; bytes[2] = encoded >> 16;
    pc = bytes; return read_v2_delay_counter();
}
int consumed(void) { return (int)(pc - bytes); }
void reset(void) { memset(&vm_state, 0, sizeof(vm_state)); active_script_slot = 0; }
void set_slot(int slot, int state, int32_t counter) {
    vm_state.proc_state[slot] = state; vm_state.proc_wait_timer[slot] = counter;
}
void advance(int ticks, int tv) { ntsc = tv; update_script_timers((uint8_t)ticks); }
int state(int slot) { return vm_state.proc_state[slot]; }
int32_t counter(int slot) { return vm_state.proc_wait_timer[slot]; }
int32_t variable_delay(uint16_t value) {
    variable_value = value; sleep_for_variable(); return vm_state.proc_wait_timer[0];
}
'''


@unittest.skipUnless(CC, "requires a native C compiler")
class V2TimerTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.directory = tempfile.TemporaryDirectory()
        cls.addClassCleanup(cls.directory.cleanup)
        source = Path(cls.directory.name) / "timers.c"
        source.write_text(PREFIX + "\n".join(function(path, name) for path, name in [
            ("src/vm.c", "vm_set_script_wait_timer"),
            ("src/vm.c", "update_script_timers"),
            ("src/script.c", "read_v2_delay_counter"),
            ("src/script.c", "sleep_for_variable"),
        ]) + WRAPPER)
        cls.libraries = {}
        for game in ("zak", "mm"):
            library = source.with_name(game + ".so")
            result = subprocess.run([CC, "-std=c99", "-Wall", "-Wextra", "-Werror", "-Wno-unused",
                                     "-shared", "-fPIC", "-DGAME_" + game.upper(),
                                     str(source), "-o", str(library)],
                                    capture_output=True, text=True)
            if result.returncode:
                raise AssertionError(result.stderr)
            lib = ctypes.CDLL(str(library))
            lib.decode.argtypes = [ctypes.c_uint32]
            lib.decode.restype = ctypes.c_int32
            lib.set_slot.argtypes = [ctypes.c_int, ctypes.c_int, ctypes.c_int32]
            lib.counter.restype = ctypes.c_int32
            lib.variable_delay.argtypes = [ctypes.c_uint16]
            lib.variable_delay.restype = ctypes.c_int32
            cls.libraries[game] = lib

    def test_entire_delay_range_boundaries_and_operand_consumption(self):
        samples = [0, 1, 0x7fffff, 0x800000, 0xfffffd, 0xfffffe, 0xffffff]
        random_source = random.Random(0x5c02)
        samples += [random_source.randrange(0x1000000) for _ in range(2048)]
        for lib in self.libraries.values():
            for encoded in samples:
                # ScummVM D = 0xffffff - encoded; port N = -D - 1.
                self.assertEqual(lib.decode(encoded), encoded - 0x1000000)
                self.assertEqual(lib.consumed(), 3)

    def test_expiry_matches_reference_countdown_boundary(self):
        for game, lib in self.libraries.items():
            for delay in list(range(129)) + [255, 256, 65535, 0xffffff]:
                for ticks in (0, 1, 2, 3, 15, 255):
                    for tv in (0, 1):
                        lib.reset()
                        lib.set_slot(0, 2, -delay - 1)
                        lib.advance(ticks, tv)
                        self.assertEqual(lib.state(0), 1 if delay - ticks < 0 else 2,
                                         (game, delay, ticks, tv))

    def test_accumulated_logical_ticks_including_pal_sequence(self):
        for lib in self.libraries.values():
            for delay in (0, 1, 2, 5, 10, 30):
                for pattern in ([1] * 40, [1, 1, 1, 1, 2] * 8,
                                [0, 2, 0, 1, 5, 0, 30]):
                    lib.reset()
                    lib.set_slot(0, 2, -delay - 1)
                    elapsed = 0
                    for ticks in pattern:
                        elapsed += ticks
                        lib.advance(ticks, 0)
                        self.assertEqual(lib.state(0), 1 if elapsed > delay else 2)

    def test_frozen_and_nonwaiting_slots_are_untouched(self):
        for lib in self.libraries.values():
            lib.reset()
            states = [0, 1, 2, 3, 0x82, 0x42, 0x81] * 3
            for slot in range(20):
                lib.set_slot(slot, states[slot], -3)
            lib.advance(5, 0)
            for slot in range(20):
                waiting = states[slot] == 2
                self.assertEqual(lib.state(slot), 1 if waiting else states[slot])
                self.assertEqual(lib.counter(slot), 2 if waiting else -3)

    def test_variable_delay_uses_the_same_counter_representation(self):
        for lib in self.libraries.values():
            for value in (0, 1, 255, 256, 32767, 32768, 65535):
                lib.reset()
                self.assertEqual(lib.variable_delay(value), -value - 1)
                self.assertEqual(lib.state(0), 2)


if __name__ == "__main__":
    unittest.main()
