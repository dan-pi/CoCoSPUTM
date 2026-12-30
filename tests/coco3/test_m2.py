#!/usr/bin/env python3
# CoCoSCUM - SCUMM adventure game engine for the Tandy Color Computer 3
# Copyright (C) 2026 dan-pi and contributors.
#
# SPDX-License-Identifier: GPL-3.0-only

"""M2 checks: run build/coco3/m2/M2.DSK in the headless harness, drive the
keyboard, joystick and mouse, and check the cursor, keys and screen.

Run with: make -f Makefile.coco3 test
"""

import os
import re
import sys

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
sys.path.insert(0, os.path.join(ROOT, "tools", "coco3"))

import coco3sim  # noqa: E402

BUILD = os.path.join(ROOT, os.environ.get("SPUTM_BUILD", os.path.join("build", "coco3")), "m2")
CENTRE = 32.5          # a centred joystick reads 32

KEY = {                # (row, column) in the CoCo keyboard matrix
    "@": (0, 0), "a": (0, 1), "m": (1, 5), "up": (3, 3), "down": (3, 4),
    "left": (3, 5), "right": (3, 6), "1": (4, 1), ",": (5, 4),
    "break": (6, 2), "clear": (6, 1), "ctrl": (6, 4), "f1": (6, 5), "f2": (6, 6),
}

failures = 0


def check(cond, message):
    global failures
    print(("ok   " if cond else "FAIL ") + message)
    if not cond:
        failures += 1


def symbols(map_path):
    out = {}
    pat = re.compile(r"^Symbol: (_\w+) \([^)]*\) = ([0-9A-F]{4})$")
    with open(map_path, encoding="latin-1") as f:
        for line in f:
            m = pat.match(line.strip())
            if m:
                out[m.group(1)] = int(m.group(2), 16)
    return out


def pixel(machine, x, y):
    byte = machine.ram[y * 256 + x // 2]          # screen A at block 0; rows of 256 bytes
    return byte & 0x0F if x & 1 else byte >> 4


def main():
    sym = symbols(os.path.join(BUILD, "SPUTM.map"))
    m = coco3sim.Machine()
    m.analog["rx"] = m.analog["ry"] = CENTRE
    sim = coco3sim.Sim(m)
    sim.boot_like_disk_basic()
    _segs, exec_addr = sim.loadm(coco3sim.read_dsk_file(os.path.join(BUILD, "M2.DSK"), "SPUTM.BIN"))
    sim.start(exec_addr)

    def u8(name):
        return m.read_byte(sym[name])

    def u16(name):
        return m.read_word(sym[name])

    def cursor():
        return u16("_input_cursor_x"), u8("_input_cursor_y")

    def hold(keys=(), frames=1, buttons=0):
        m.keys_down = {KEY[k] for k in keys}
        m.buttons = buttons
        sim.run_frames(frames)
        m.keys_down = set()
        m.buttons = 0

    def tap(key):
        hold([key], 2)
        sim.run_frames(2)

    sim.run_frames(151)                 # (start-up clears the 51K screen)
    f0 = u16("_m2_frames")
    sim.run_frames(60)
    f1 = u16("_m2_frames")
    check(f1 - f0 >= 59, f"main loop keeps up with vsync ({f1 - f0} loops in 60 frames)")
    check(cursor() == (160, 100), f"cursor starts centred with the mouse centred ({cursor()})")

    x0, y0 = cursor()
    hold(["right"], 20)
    x1, y1 = cursor()
    check(x1 - x0 in (38, 40, 42) and y1 == y0, f"RIGHT held 20 frames moves 2 px/frame ({x1 - x0})")
    hold(["up"], 10)
    x2, y2 = cursor()
    check(y1 - y2 in (18, 20, 22) and x2 == x1, f"UP held 10 frames moves up ({y1 - y2})")

    # The joystick is the default; a small wobble near centre holds the arrows' place.
    check(u8("_input_device") == 0, "starts with the joystick")
    m.analog["rx"], m.analog["ry"] = CENTRE - 1, CENTRE + 1
    sim.run_frames(6)
    check(cursor() == (x2, y2), f"a wavering port leaves the cursor where the arrows put it ({cursor()})")
    m.analog["rx"] = m.analog["ry"] = CENTRE
    x2, y2 = cursor()

    m.analog["rx"] = 60.5                       # pushed right: (60-32)/4 = 7 px/frame
    sim.run_frames(10)
    m.analog["rx"] = CENTRE
    x3, _ = cursor()
    check(x3 - x2 in (63, 70, 77), f"joystick pushed right moves 7 px/frame ({x3 - x2} in 10 frames)")
    sim.run_frames(5)                           # (the axes are read in turn: a frame or
    x4, _ = cursor()                            #  two of the push may still show)
    sim.run_frames(10)
    check(cursor()[0] == x4 and x4 - x3 <= 14, "centred joystick holds the cursor still")

    m.analog["ry"] = 2.5
    sim.run_frames(60)
    m.analog["ry"] = CENTRE
    check(cursor()[1] == 0, "cursor stops at the top edge")

    tap("a")
    check(u8("_m2_last_key") == ord("a"), f"A gives 'a' ({u8('_m2_last_key'):#04x})")
    tap("break")
    check(u8("_m2_last_key") == 0x1B, f"BREAK gives the override key ({u8('_m2_last_key'):#04x})")
    tap("1")
    check(u8("_m2_last_key") == 1, "1 gives function key code 1")
    tap("f1")
    check(u8("_m2_last_key") == 0x1f, "F1 gives help key code 0x1f")
    tap("f2")
    check(u8("_m2_last_key") == 5, "F2 gives save/load key code 5")
    tap("clear")
    check(u8("_m2_last_key") == 8, "CLEAR gives restart key code 8")
    tap(",")
    check(u8("_m2_last_key") == ord("<"), "comma gives '<'")
    hold(["a"], 10)
    sim.run_frames(2)
    check(u8("_m2_last_key") == ord("a"), "a held key is reported once")

    hold([], 3, buttons=0x04)                   # button 2
    sim.run_frames(2)
    check(u8("_m2_last_key") == 0x1B, "button 2 gives the override key")

    # Paint with button 1 at a known spot, then move away.
    m.analog["rx"], m.analog["ry"] = CENTRE, CENTRE
    hold(["down"], 50)
    px, py = cursor()
    hold([], 3, buttons=0x01)
    painted = (px & 0xFFFE, py)
    hold([], 35)                  # a click lasts at least 30 frames (input.c)
    hold(["left"], 30)
    check(pixel(m, painted[0], painted[1]) == 15 and pixel(m, painted[0] + 1, painted[1]) == 15,
          f"button 1 painted a white dot at {painted}")

    clear_at = cursor()
    tap("ctrl")
    hold([], 35)                  # (the minimum click length)
    check(u8("_input_button_pressed") == 0, "button released after CTRL is let go")
    clear_dot = (clear_at[0] & 0xFFFE, clear_at[1])
    check(pixel(m, clear_dot[0], clear_dot[1]) == 15, "CTRL works as the button (painted a dot)")

    # Mouse mode: absolute position from the analog port.
    tap("m")
    check(u8("_input_device") == 1, "M switches to the mouse")
    m.analog["rx"], m.analog["ry"] = 10.5, 20.5
    sim.run_frames(4)
    check(cursor() == (50, 62), f"mouse at (10, 20) puts the cursor at (50, 62) ({cursor()})")
    m.analog["rx"], m.analog["ry"] = 63.5, 63.5
    sim.run_frames(4)
    check(cursor() == (315, 196), f"mouse at (63, 63) puts the cursor at (315, 196) ({cursor()})")
    hold(["left"], 5)
    check(cursor() == (305, 196), "arrow keys still move the cursor in mouse mode")
    m.analog["rx"], m.analog["ry"] = CENTRE, CENTRE
    tap("m")
    check(u8("_input_device") == 0, "M switches back to the joystick")

    # Rat Mouse mode via @ (0 -> 1 -> 3 -> 0): 2-bit Gray code voltage levels 15, 24, 42, 33
    tap("@")
    m.analog["rx"], m.analog["ry"] = 15.5, 15.5
    tap("@")
    check(u8("_input_device") == 3, "@ cycles to the Rat Mouse")
    rx, ry = cursor()
    for lvl in (24.5, 42.5, 33.5, 15.5):
        m.analog["rx"], m.analog["ry"] = lvl, lvl
        sim.run_frames(2)
    check(cursor() == (rx + 8, ry + 8), f"Rat Mouse forward quadrature moves (+8, +8) ({cursor()})")
    for lvl in (33.5, 42.5, 24.5, 15.5):
        m.analog["rx"], m.analog["ry"] = lvl, lvl
        sim.run_frames(2)
    check(cursor() == (rx, ry), f"Rat Mouse reverse quadrature returns to ({rx}, {ry}) ({cursor()})")
    m.analog["rx"], m.analog["ry"] = CENTRE, CENTRE
    tap("@")
    check(u8("_input_device") == 0, "@ cycles back to the joystick")

    # Background intact everywhere except the painted dot, the status boxes
    # and where the cursor is now.
    cx, cy = cursor()
    damaged = 0
    for y in range(24, 200):
        for x in range(320):
            if abs(x - cx) <= 7 and abs(y - cy) <= 7:
                continue
            if (x, y) in (painted, (painted[0] + 1, painted[1]),
                          clear_dot, (clear_dot[0] + 1, clear_dot[1])):
                continue
            if pixel(m, x, y) != x // 20:
                damaged += 1
    check(damaged == 0, f"colour bars intact after the cursor moved over them ({damaged} pixels differ)")

    # The cursor itself is visible at its position.
    centre_colour = pixel(m, cx, max(cy - 7, 0))
    check(centre_colour in (7, 8, 15), f"cursor drawn in a cycle colour ({centre_colour})")

    print(f"{failures} failure(s)")
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
