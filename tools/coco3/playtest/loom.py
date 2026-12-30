#!/usr/bin/env python3
# CoCoSPUTM - SCUMM adventure game engine for the Tandy Color Computer 3
# Copyright (C) 2026 dan-pi and contributors.
#
# SPDX-License-Identifier: GPL-3.0-only

"""Loom (Standard mode), played by a robot (PLAYTESTING.md).

    make -f Makefile.coco3 m5lfldisks GAME=loom BUILD=build/loom V3_GAMEDIR=/path/to/loom
    FASTSIM_6309=1 python3 tools/coco3/playtest/loom.py /path/to/loom build/loom
"""
import argparse
import glob
import hashlib
import os
import pickle
import re
import struct
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.dirname(HERE))
import v3data  # noqa: E402

BOBBIN = 1
V_EGO, V_CAMERA, V_MESSAGE, V_ROOM = 1, 2, 3, 4
SLOTS = 273                                     # vm_state.proc_state (v3)
NOTES = "cdefgabC"


class Stuck(Exception):
    """The game didn't do what the walkthrough expects."""


def make(build, game_dir, mame=None, **hardware):
    os.environ["GAME"] = "loom"
    os.environ["SPUTM_BUILD"] = build
    if mame:
        import mamesim
        BaseEngine = mamesim.MameEngine
        hardware["cpu"] = mame
    else:
        import fastsim
        BaseEngine = fastsim.FastEngine

    place = os.path.join(build, "m5", "loom")
    disks = [os.path.join(place, "lfl-boot.dsk")] + sorted(
        glob.glob(os.path.join(place, "lfl-data-*.dsk"))
    )

    class Robot(BaseEngine):
        def __init__(self):
            super().__init__(disks, **hardware)
            self.pictures = []
            self.objects = {}
            data = v3data.V3Game(game_dir)
            for room in range(1, 90):
                try:
                    raw = data.resource("room", room)
                except Exception:
                    continue
                if not raw:
                    continue
                for o in v3data.room_objects(data, room):
                    c, name = o["code"], ""
                    if c + 18 < len(raw) and raw[c + 16]:
                        q = c + raw[c + 16]
                        name = raw[q:raw.find(b"\0", q)].decode("latin1").strip("@")
                    walk = struct.unpack_from("<hh", raw, c + 11) if c + 18 < len(raw) else (0, 0)
                    self.objects[o["number"]] = dict(o, room=room, name=name, walk=walk)

        def vm(self, off):
            return self.m.ram[self.at("_vm_state", off=off)]

        def room(self):
            return self.variable(V_ROOM)

        def ego(self, actor=BOBBIN):
            a, r = self.at("_actors") + 26 * actor + 12, self.m.ram
            return r[a] << 8 | r[a + 1], r[a + 2] << 8 | r[a + 3]

        def left(self):
            return self.variable(V_CAMERA) - 160

        def lit(self):
            return sum(self.picture().crop((0, 0, 320, 144)).convert("L").histogram()[1:]) > 400

        def free(self):
            return 0 < self.byte("_v3_userput") < 128 and not self.variable(V_MESSAGE)

        def scripts(self):
            return [
                (self.vm(SLOTS + 20 + k),
                 (self.vm(SLOTS + 120 + 2 * k) << 8 | self.vm(SLOTS + 121 + 2 * k)) - 4)
                for k in range(20) if self.vm(SLOTS + 60 + k) & 7
            ]

        def draft(self, n):
            """Four note indices (0..7 = c..C) for draft `n` (var[50 + 2*n])."""
            v = self.variable(50 + 2 * n) & 0x0FFF
            return [(v >> (3 * i)) & 7 for i in range(4)]

        def until(self, what, frames, step=10):
            for _ in range(0, frames, step):
                self.run(step)
                if what():
                    return True
            return False

        def settle(self, frames=30000):
            still, was = 0, None
            for _ in range(0, frames, 20):
                self.run(20)
                now = self.ego(), self.room(), self.left()
                ready = self.free() and self.room()
                still = still + 1 if ready and now == was else 0
                was = now
                if still >= 5:
                    return
            raise Stuck(f"never settles in room {self.room()}: scripts {self.scripts()}")

        def tap(self, x, y, frames=15):
            self.cursor(x, y)
            self.run(12)
            self.cursor(x, y)
            self.m.buttons = 1
            self.until(lambda: self.byte("_input_click"), 60, 2)
            self.m.buttons = 0
            self.until(lambda: not self.byte("_input_click"), 400, 3)
            self.run(frames)

        def dblclick(self, x, y, frames=10):
            self.cursor(x, y)
            self.run(12)
            self.cursor(x, y)
            self.m.buttons = 1
            self.run(4)
            self.m.buttons = 0
            self.run(8)
            self.m.buttons = 1
            self.run(4)
            self.m.buttons = 0
            self.until(lambda: not self.byte("_input_click"), 400, 3)
            self.run(frames)

        def spot(self, thing, across=.5, down=.5):
            o = self.objects[thing]
            return int(o["x"] + o["width"] * across), int(o["y"] + o["height"] * down)

        def point(self, thing, across=.5, down=.5, dbl=False):
            x, y = self.spot(thing, across, down)
            sx = max(4, min(315, x - self.left()))
            sy = max(4, min(140, y))
            (self.dblclick if dbl else self.tap)(sx, sy)

        def walk(self, x, y, frames=0, dbl=False):
            start_room = self.room()
            while not (8 <= x - self.left() <= 312):
                sx = 16 if x < self.left() + 8 else 304
                self.tap(sx, max(4, min(140, y)))
                was = None
                for _ in range(0, 4000, 20):
                    self.run(20)
                    if self.room() != start_room:
                        return
                    now = self.ego(), self.left()
                    if self.free() and now == was:
                        break
                    was = now
            (self.dblclick if dbl else self.tap)(x - self.left(), max(4, min(140, y)), frames)

        def play_notes(self, notes, reverse=False):
            seq = list(reversed(notes)) if reverse else list(notes)
            for n in seq:
                self.tap(self.variable(126 + n) + 12, 176, frames=20)

        def cast(self, draft_num, thing=None, reverse=False):
            if thing is not None:
                self.point(thing)
                self.settle()
            self.play_notes(self.draft(draft_num), reverse=reverse)
            self.settle()

        def go(self, x, y, room, frames=8000):
            for _ in range(4):
                self.walk(x, y, dbl=True)
                if self.until(lambda: self.room() == room, frames // 4, 15):
                    self.settle()
                    return
            raise Stuck(f"never reached room {room} (still in {self.room()} at {self.ego()})")

        def go_obj(self, thing, room, frames=8000):
            x, y = self.spot(thing)
            self.go(x, y, room, frames)

    return Robot()


def start(r):
    """Standard mode from the menu, past the opening, to playable village"""
    if not r.until(lambda: r.room() == 69 and r.free(), 4000):
        raise Stuck("no proficiency menu")
    r.run(60)
    r.tap(160, 72)
    if not r.until(lambda: r.room() == 2 and r.free(), 20000, 20):
        raise Stuck(f"never reached playable village (room {r.room()})")
    r.settle()
    r.keep("village")


def tent(r):
    """into the village and the tent"""
    r.go(540, 108, 5)
    r.keep("village")
    r.go(106, 96, 7)
    r.keep("tent")


def elders(r):
    """into the elders' tent, take the distaff, and open the egg"""
    r.go(430, 133, 8)
    r.walk(659, 131, dbl=True)
    if not r.until(lambda: r.room() == 9 and r.free(), 120000, 40):
        raise Stuck("elders cutscene never finished")
    r.settle()
    r.point(271, dbl=True)
    r.settle()
    r.keep("distaff")
    r.cast(0, 270)
    r.keep("egg hatched")


def dye_tent(r):
    """out to the dye tent, learn Dye, and open the flask"""
    r.go_obj(267, 8)
    r.go_obj(253, 7)
    r.go_obj(251, 5)
    r.go_obj(203, 6)
    r.keep("dye tent")
    r.point(205, dbl=True)
    r.settle()
    r.cast(0, 214)
    r.keep("flask")


STAGES = [start, tent, elders, dye_tent]


def hash_of(data):
    return hashlib.sha256(re.sub(rb"/\S+", b"", data)).hexdigest()


def main():
    ap = argparse.ArgumentParser(description=__doc__,
                                 formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("game_dir", help="Loom EGA directory (00.LFL ...)")
    ap.add_argument("build", help="built directory, e.g. build/loom")
    ap.add_argument("--from", dest="first", type=int, default=0, metavar="N")
    ap.add_argument("--to", dest="last", type=int, default=len(STAGES) - 1, metavar="N")
    ap.add_argument("--out", default="build/playtest-loom")
    ap.add_argument("--mame", nargs="?", const="coco3h", choices=("coco3", "coco3h"))
    a = ap.parse_args()
    os.makedirs(a.out, exist_ok=True)
    robot = make(a.build, a.game_dir, mame=a.mame)
    try:
        with open(os.path.join(a.build, "m5", "eng-loom", "engine.map"), "rb") as f:
            stamp = hash_of(f.read())
        kept = os.path.join(a.out, "stage-%d.sav")
        if a.first:
            with open(kept % (a.first - 1), "rb") as f:
                was, snapshot = pickle.load(f)
            if was != stamp:
                sys.exit("engine rebuilt since: start from stage 0")
            robot.restore(snapshot)
        for n in range(a.first, a.last + 1):
            started, frame = time.time(), robot.m.frame
            trouble = None
            try:
                STAGES[n](robot)
            except (Stuck, RuntimeError) as e:
                trouble = e
                robot.keep(str(e)[:40])
            robot.sheet(os.path.join(a.out, f"stage-{n}.png"), 5)
            doc = (STAGES[n].__doc__ or STAGES[n].__name__).split("\n")[0]
            print(f"{'FAILED' if trouble else 'ok    '} {n} {doc}: room {robot.room()}, "
                  f"{(robot.m.frame - frame) / 60:.0f} s of play in {time.time() - started:.0f} s",
                  flush=True)
            if trouble:
                sys.exit(f"       {type(trouble).__name__}: {trouble}")
            if not a.mame:
                with open(kept % n, "wb") as f:
                    pickle.dump((stamp, robot.snapshot()), f)
    finally:
        if hasattr(robot, "close"):
            robot.close()


if __name__ == "__main__":
    main()
