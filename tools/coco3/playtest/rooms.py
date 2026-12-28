#!/usr/bin/env python3
"""A tour of Monkey Island: every place its scripts can send Guybrush to, looked at
for half a minute each, for the engine's own errors (PLAYTESTING.md).

    python3 tools/coco3/playtest/rooms.py /path/to/monkey build/monkey [--out PICTURE.png]

It stands at the dock, puts another place in the script of the way up to the
lookout, and walks there. The rest of the game's state is that of the start, so a
place meant for later can look odd; but it must not stop the engine.

This program is free software: you can redistribute it and/or modify
it under the terms of the GNU General Public License as published by
the Free Software Foundation, either version 3 of the License, or
(at your option) any later version.
"""
import argparse
import os
import struct
import sys

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))
import check_limits  # noqa: E402
import monkey  # noqa: E402
import robot  # noqa: E402
import v4data  # noqa: E402
import v4script  # noqa: E402

DOCK, WAY_UP, STAIRS, LOOKOUT = 33, 435, 494, 38


class Ways(v4script.Script):
    """found: the (object, room) of each loadRoomWithEgo, and (0, room) of loadRoom"""

    def __init__(self, *a):
        self.found = set()
        super().__init__(*a)

    def one(self):
        op, at = self.b[self.p], self.p
        super().one()
        if op & 0x3F == 0x24 and not op & 0xC0:
            self.found.add(struct.unpack_from("<HB", self.b, at + 1))
        elif op == 0x72:
            self.found.add((0, self.b[at + 1]))


def main():
    ap = argparse.ArgumentParser(description=__doc__,
                                 formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("game_dir")
    ap.add_argument("build")
    ap.add_argument("--out", help="a picture of all of them")
    ap.add_argument("--room", type=int, action="append", help="only this room (as often as needed)")
    a = ap.parse_args()
    ways = {}
    for _, block, start in check_limits.scripts(v4data.Game(a.game_dir)):
        for thing, room in Ways(block, start).found:
            if room and (thing or room not in ways):
                ways.setdefault(room, set()).add(thing)
    r = robot.make(a.build, a.game_dir)
    monkey.start(r)
    r.pictures.clear()
    r.near(WAY_UP)
    dock = r.snapshot()
    code = struct.pack("<BHB", 0x24, STAIRS, LOOKOUT)
    wrong = []
    rooms = a.room or sorted(ways)
    for room in rooms:
        r.restore(dock)
        ram, at, n = bytes(r.m.ram), -1, 0
        thing = max(ways.get(room, {0}))
        while (at := ram.find(code, at + 1)) >= 0:
            r.m.ram[at:at + 4] = struct.pack("<BHB", 0x24, thing, room)
            n += 1
        if not n:
            raise SystemExit("the way up isn't in memory")
        try:
            r.tap_verb(robot.VERBS["walk"])
            r.point(WAY_UP)
            if not r.until(lambda: r.room() == room, 3000):
                raise robot.Stuck(f"didn't get there, but to {r.room()}")
            r.run(1800)
            note = ""
        except (RuntimeError, robot.Stuck) as e:
            note = str(e)
            wrong.append((room, note))
            print(f"room {room} (at object {thing}): {note}", flush=True)
        r.keep(note)
    if a.out:
        r.sheet(a.out, 8)
    print(f"{len(rooms)} rooms, {len(wrong)} with trouble")
    sys.exit(bool(wrong))


if __name__ == "__main__":
    main()
