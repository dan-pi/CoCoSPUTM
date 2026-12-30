#!/usr/bin/env python3
# CoCoSPUTM - SCUMM adventure game engine for the Tandy Color Computer 3
# Copyright (C) 2026 dan-pi and contributors.
#
# SPDX-License-Identifier: GPL-3.0-only

"""passgerman.py's parts: other strings in a script (v4script.py), an object's
verbs and name, and a strip of the menu's picture. No game files needed.
"""
import os
import struct
import sys
import unittest

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "../../tools/coco3"))
import passgerman
import v3data
import v4script

bad = 0


def check(ok, what):
    global bad
    if not ok:
        bad += 1
        print("FAILED:", what)


def block(tag, body):
    return struct.pack("<I2s", len(body) + 6, tag) + body


# if (!V1) goto end; printEgo 'Yes'; printEgo 'No'; goto start; end: stop
code = (b"\x28\x01\x00" + struct.pack("<H", 6 + 5 + 3) + b"\xD8\x0FYes\0" + b"\xD8\x0FNo\0"
        + b"\x18" + struct.pack("<h", -(5 + 6 + 5 + 3)) + b"\x00")
s = block(b"SC", code)
a = v4script.Script(s, 6)
check([s[x:y] for x, y in a.strings] == [b"Yes", b"No"], "strings")
check([t for _, t in a.jumps] == [len(s) - 1, 6], "jumps")
b, moved = v4script.replace(s, 6, {0: b"Jawohl", 1: b"\xff\x01N\xff\x06\x05\x00"})
c = v4script.Script(b, 6)
check([b[x:y] for x, y in c.strings] == [b"Jawohl", b"\xff\x01N\xff\x06\x05\x00"], "new strings")
check([t for _, t in c.jumps] == [len(b) - 1, 6], "new jumps")
check(struct.unpack_from("<I", b)[0] == len(b), "size")
check(v4script.replace(s, 6, {})[0] == s, "nothing to replace")

# an object: verbs 9 and 11, each its line
table = 19
name_at = table + 7
first = name_at + len(b"door\0")
second = first + len(b"\xD8\x0FA door.\0\x00")
o = bytearray(block(b"OC", bytes(12)))
o += bytes([name_at]) + struct.pack("<BHBHB", 9, first, 11, second, 0) + b"door\0"
o += b"\xD8\x0FA door.\0\x00" + b"\xD8\x0FNo.\0\x00"
struct.pack_into("<I", o, 0, len(o))
o = bytes(o)
g = passgerman.translate(o, passgerman.oc_script(o)[0], {0: b"Eine T\x81r."}, b"T\x81r@@@@@")
check(g[g[18]:g.index(0, g[18])] == b"T\x81r@@@@@", "name")
def run_checks():
    global bad
    bad = 0
    lines = []
    for w in passgerman.oc_script(g)[1]:
        at = struct.unpack_from("<H", g, w)[0]
        check(g[at:at + 2] == b"\xD8\x0F", "a verb's code")
        lines.append(g[at + 2:g.index(0, at + 2)])
    check(lines == [b"Eine T\x81r.", b"No."], "verbs")
    check(struct.unpack_from("<I", g)[0] == len(g), "object's size")

    rows = [[(x * y >> 3) & 15 if y % 50 < 20 else 15 * (y > 170) for x in range(8)] for y in range(200)]
    check(v3data.decode_strip_ega(passgerman.encode_strip(rows), 0, 200) == rows, "strip")
    check(all(len(v) == 48 for v in passgerman.HELP.values()), "help letters")
    check(passgerman.encode('"Ä"{3}|™', b"") == b"\x19\x8e\x19\xff\x03\xff\x01\x0f", "text")
    return bad


class PassGermanTest(unittest.TestCase):
    def test_passgerman(self):
        self.assertEqual(run_checks(), 0)


if __name__ == "__main__":
    n = run_checks()
    print(f"passgerman: {n} failure(s)")
    sys.exit(bool(n))
