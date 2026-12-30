# CoCoSPUTM - SCUMM adventure game engine for the Tandy Color Computer 3
# Copyright (C) 2026 dan-pi and contributors.
#
# SPDX-License-Identifier: GPL-3.0-only

"""Native C checks of the loading controller; no 6809 execution/emulator."""
import ctypes
import re
import shutil
import subprocess
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
CC = shutil.which("cc")


def body(name):
    source = (ROOT / "src/platform/coco3/gfx_coco.c").read_text()
    start = re.search(r"^void " + name + r"\([^\n]*\)\n\{", source, re.M)
    end = re.search(r"^}", source[start.end():], re.M)
    return source[start.start():start.end() + end.end()]


HARNESS = r'''
#include <stdint.h>
#define __huge
#define BLK_ROOM_BITMAP 14
#define ROOM_MAX_STRIPS 120
#define ROOM_ROWS 128
#define HEAP_BLOCK(p) ((uint8_t)(0x28 + ((uintptr_t)(p) >> 13)))
#define HEAP_OFF(p) ((uint16_t)((uintptr_t)(p) & 0x1fff))
#define res_get_huge_ptr(slot) ((uint16_t)(0x1ff0 + (slot) * 0u))
static uint8_t jiffies, room_block, room_strips, room_strip_count, room_new;
static uint8_t room_res_slot;
static int pending, tick, mode, width, calls, cursors, resets, begun, done, bad;
static void find_first_object_header(void) {}
static void v2_objcache_flush(void) {}
static void reset_objects(void) { if (!done) bad = 1; ++resets; }
static void gfx_cursor_refresh(void) { if (!begun || done) bad = 2; ++cursors; }
static void room_decode_begin(uint8_t block, uint16_t off, int8_t first,
                              uint8_t row, uint16_t w, uint8_t height) {
    begun = 1;
    if (mode != 1 || block != 0x29 || off != 0x1ff0 || first || row ||
        w != width || height != 128 || room_block != 14 || room_strips != 120)
        bad = 3;
}
static void room_decode_mask_begin(uint8_t block, uint16_t off, uint8_t cols) {
    begun = 1;
    if (mode != 2 || block != 0x29 || off != 0x20 || cols != width / 8) bad = 4;
}
static uint8_t step(uint8_t quota) {
    if (!begun || quota != (mode == 1 ? 4 : 2)) bad = 5;
    ++calls;
    if (!pending) { done = 1; return 0; }
    --pending; jiffies += tick; return 1;
}
static uint8_t room_decode_step(uint8_t quota) { return step(quota); }
static uint8_t room_decode_mask_step(uint8_t quota) { return step(quota); }
'''

WRAPPER = r'''
int run(int mask, int slices, int advance, int frame, int pixels) {
    pending = slices; tick = advance; jiffies = (uint8_t)frame; width = pixels;
    mode = mask ? 2 : 1; calls = cursors = resets = begun = done = bad = 0;
    if (mask) gfx_decode_masking_buffer(0x30, pixels);
    else gfx_decode_bg_image((uint8_t *)(uintptr_t)0x3ff0, pixels);
    if (!begun || !done || pending) return 6;
    if (resets != (mask ? 0 : 1)) return 7;
    if (!mask && (room_strip_count != pixels / 8 || room_new != 1)) return 8;
    return bad;
}
int step_calls(void) { return calls; }
int cursor_calls(void) { return cursors; }
'''


@unittest.skipUnless(CC, "requires a native C compiler")
class ProgressiveRoomTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.directory = tempfile.TemporaryDirectory()
        cls.addClassCleanup(cls.directory.cleanup)
        source = Path(cls.directory.name) / "controller.c"
        source.write_text(HARNESS + body("gfx_decode_bg_image") +
                          body("gfx_decode_masking_buffer") + WRAPPER)
        library = source.with_suffix(".so")
        result = subprocess.run([CC, "-std=c99", "-Wall", "-Wextra", "-Werror",
                                 "-shared", "-fPIC", str(source), "-o", str(library)],
                                capture_output=True, text=True)
        if result.returncode:
            raise AssertionError(result.stderr)
        cls.lib = ctypes.CDLL(str(library))

    def check(self, mask, slices, tick, frame=0, width=960):
        self.assertEqual(self.lib.run(mask, slices, tick, frame, width), 0)
        self.assertEqual(self.lib.step_calls(), slices + 1)
        self.assertEqual(self.lib.cursor_calls(), slices if tick else 0)

    def test_background_finishes_before_reset_and_refreshes_each_frame(self):
        for width in (0, 320, 512, 960):
            self.check(0, 0, 1, width=width)
            self.check(0, 120, 1, width=width)

    def test_mask_uses_run_budget_and_cursor_handles_tick_wrap(self):
        self.check(1, 200, 1, frame=250)
        self.check(0, 20, 1, frame=255)

    def test_no_frame_wait_or_redundant_cursor_work(self):
        self.check(0, 120, 0)
        self.check(1, 200, 0)


if __name__ == "__main__":
    unittest.main()
