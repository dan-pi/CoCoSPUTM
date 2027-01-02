# CoCoSPUTM - SCUMM adventure game engine for the Tandy Color Computer 3
# Copyright (C) 2026 dan-pi and contributors.
#
# SPDX-License-Identifier: GPL-3.0-only

"""A player for the built games, for playing them through by script: it works in
the fast emulator (fastsim.py) by the pointer and the button, sees which object
is where and which verbs and answers are on the screen, and is told what to do
in words. PLAYTESTING.md explains it; monkey.py is a walkthrough.

It knows Monkey Island (SCUMM v4) so far: the other games keep their verbs,
objects and script variables in other places.
"""
import argparse
import glob
import os
import pickle
import re
import struct
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.dirname(HERE))
import v4data  # noqa: E402

# the scripts' numbers for the verbs, and their variables
VERBS = dict(open=1, close=2, give=3, on=4, off=5, push=6, pull=7, use=8, look=9, walk=10,
             pick=11, talk=13)
SENTENCE = 100                      # the verb that is the sentence line
ITEMS, UP, DOWN = 101, 107, 108     # the inventory's six places and its arrows
ANSWERS = range(120, 128)
WOODS = 200                         # rooms from here on are places in the forest
MAPS = {2, 3, 4, 5, 6, 85}          # the islands from above: no verbs, only places
BEACHES = {130, 131, 132}           # three places with the picture of room 1
BRIG = 71                           # its guard snores all the time
ROAD = 49                           # where pirates are met
V_CAMERA, V_MESSAGE, V_ROOM = 2, 3, 4
V_OBJECT, V_SECOND, V_WITH = 108, 109, 110       # what is under the pointer
V_ITEMS = 134                       # the objects in the inventory's places
NOBODY, GUYBRUSH = 15, 1            # an object's owner: the room; the player
PEOPLE = range(1, 13)               # numbers for people, where the rest are things

# struct vm (vm.h) in these builds: 1000 objects, 512 bytes of variables, 3 more,
# 20 script slots, 7 bytes of cutscene, then the verbs' arrays
HEAP = 0x22 * 0x2000                # (memmap.h: the rooms, in pages of 256)
V4_VARS = 0x34 * 0x2000 + 0x1800
MAX_VERBS = 51
SLOTS = 1000 + 512 + 3
VERB = SLOTS + 6 * 20 + 40 + 80 + 7
VERB_ID, VERB_ON, VERB_X, VERB_Y = (VERB + MAX_VERBS * k for k in (8, 9, 10, 11))
VERB_NAME = VERB + MAX_VERBS * 13


class Stuck(Exception):
    """The game didn't do what the walkthrough expects."""


def make(build, game_dir, mame=None, xroar=None, **hardware):
    """A Robot for the disks of `build` (as fastsim.FastEngine's, `hardware`:
    midi, fm; or MameEngine when `mame` is 'coco3'/'coco3h'). The emulator finds
    the engine's symbols through the environment, so it is imported here."""
    os.environ["GAME"] = "monkey"
    os.environ["SPUTM_BUILD"] = build
    if xroar:
        from xroarsim import XRoarEngine
        BaseEngine = XRoarEngine
        hardware["cpu"] = xroar
    elif mame:
        import mamesim
        BaseEngine = mamesim.MameEngine
        hardware["cpu"] = mame
    else:
        import fastsim
        BaseEngine = fastsim.FastEngine

    class Robot(BaseEngine):
        talkative = True

        def __init__(self):
            place = os.path.join(build, "m5", "monkey")
            super().__init__([os.path.join(place, "lfl-boot.dsk")]
                             + sorted(glob.glob(os.path.join(place, "lfl-data-*.dsk"))), **hardware)
            self.objects = {}
            data = v4data.Game(game_dir)
            for room in data.picture_rooms():
                core = data.split_room(room)["core"]
                for tag, at, size in v4data.blocks(core):
                    if tag == "OC":
                        b = core[at:at + size]
                        name = b[b[18]:b.index(0, b[18])].decode("cp437").strip("@")
                        self.objects[struct.unpack_from("<H", b, 6)[0]] = dict(
                            room=room, name=name, x=b[9] * 8, y=(b[10] & 127) * 8,
                            w=b[11] * 8, h=b[17] & 0xF8, walk_y=struct.unpack_from("<h", b, 15)[0])

        # -- what there is to see ------------------------------------------
        def variable(self, n):
            if n < 256:
                return super().variable(n)
            at = V4_VARS + (n - 256) * 2             # (memmap.h)
            return self.m.ram[at] << 8 | self.m.ram[at + 1]

        def vm(self, off):
            return self.m.ram[self.at("_vm_state", off=off)]

        def room(self):
            return self.variable(V_ROOM)

        def ego(self, actor=GUYBRUSH):
            """where Guybrush, or another, stands in the room"""
            a = self.at("_actors") + 26 * actor + 12
            r = self.m.ram
            return r[a] << 8 | r[a + 1], r[a + 2] << 8 | r[a + 3]

        def left(self):
            """the room's column at the screen's left edge"""
            return self.variable(V_CAMERA) - 160

        def lit(self):
            """is there a picture yet, more than the pointer?"""
            grey = self.picture().crop((0, 0, 320, 120)).convert("L").histogram()
            return sum(grey[1:]) > 400

        def verbs(self):
            """{number: (column, row, text)} of what is on the screen's lower part"""
            out = {}
            for k in range(MAX_VERBS):
                number = self.vm(VERB_ID + k)
                if number in (0, 255) or not self.vm(VERB_ON + k) & 1:
                    continue
                name = self.vm(VERB_NAME + 2 * k) << 8 | self.vm(VERB_NAME + 2 * k + 1)
                text = bytearray()
                while name and self.m.ram[0x39 * 0x2000 + name + len(text)] and len(text) < 90:
                    text.append(self.m.ram[0x39 * 0x2000 + name + len(text)])
                out[number] = self.vm(VERB_X + k), self.vm(VERB_Y + k), text.decode("cp437")
            return out

        def answers(self):
            return {n: v[2] for n, v in self.verbs().items() if n in ANSWERS and v[2]}

        def name(self, thing):
            return f"person {thing}" if thing in PEOPLE else f"{thing} {self.objects[thing]['name']}"

        def owner(self, thing):
            if thing in PEOPLE:
                return NOBODY
            return self.m.ram[0x3E * 0x2000 + thing * 4 + 3] & 15

        def state(self, thing):
            return self.m.ram[0x3E * 0x2000 + thing * 4 + 3] >> 4

        def carried(self):
            return [o for o in self.objects if self.owner(o) == GUYBRUSH]

        def free(self):
            """can the player give an order now?"""
            # (on a map the name under the pointer is a message that stays)
            return self.byte("_v3_userput") == 1 and (self.room() in MAPS or
                (not self.variable(V_MESSAGE) or self.room() == BRIG) and VERBS["open"] in self.verbs())

        def answering(self):
            return self.answers() and self.byte("_v3_userput") and not self.variable(V_MESSAGE)

        def scripts(self):
            """The script slots in use, for a report: (slot, script, its next byte)."""
            out = []
            for k in range(20):
                if self.vm(SLOTS + 60 + k) & 7:
                    a = SLOTS + 6 * 20 + 2 * k
                    out.append((k, self.vm(SLOTS + 20 + k), self.vm(a) << 8 | self.vm(a + 1)))
            return out

        # -- waiting ----------------------------------------------------------
        def until(self, what, frames, step=10):
            for _ in range(0, frames, step):
                self.run(step)
                if what():
                    return True
            return False

        def settle(self, frames=25000):
            """until nothing goes on: a picture of a room may take a second, so
            free() has to last"""
            last, calm = None, 0
            for _ in range(0, frames, 20):
                self.run(20)
                now = self.ego(), self.room(), self.left()
                calm = calm + 1 if now == last and self.free() else 0
                last = now
                if calm >= 14 or self.answering():
                    return
            raise Stuck(f"it doesn't settle: scripts {self.scripts()}")

        # -- the pointer ------------------------------------------------------
        def tap(self, x, y, frames=5):
            self.cursor(x, y)
            self.run(20)
            self.cursor(x, y)
            self.m.buttons = 1
            self.run(6)
            self.m.buttons = 0
            self.until(lambda: not self.byte("_input_click")
                       and not self.byte("_input_button_pressed"), 300, 3)
            self.run(frames)

        def tap_verb(self, number, frames=5):
            verbs = self.verbs()
            if number not in verbs:
                raise Stuck(f"verb {number} isn't there: {verbs}")
            x, y, _ = verbs[number]
            self.tap(x * 8 + 8, y * 8 + 4, frames)

        def place(self, thing):
            """where a thing is; scripts move some (the catacombs' walls and caves)"""
            o = self.objects[thing]
            r = self.m.ram
            for k in range(self.byte("_num_objects")):
                at = self.at("_obj_id", off=2 * k)
                if r[at] << 8 | r[at + 1] == thing:
                    at = HEAP + self.byte("_obj_page", k) * 256 + self.byte("_obj_offset", k) + 7
                    return dict(o, x=r[at] * 8, y=(r[at + 1] & 127) * 8)
            return o

        def spot(self, thing, across=.5, down=.5):
            if thing in PEOPLE:                      # (they stand on their point)
                x, y = self.ego(thing)
                return (x - self.left() + int(16 * (across - .5)),
                        y - 8 - int(32 * (1 - down)) + self.byte("_v3_screen_top"))
            o = self.place(thing)
            y = o["y"] + int(o["h"] * down)
            return (o["x"] + int(o["w"] * across) - self.left(),
                    min(y, 197 if o["room"] in MAPS else 141) + self.byte("_v3_screen_top"))

        def near(self, thing):
            """walk until it is on the screen"""
            if self.room() >= WOODS:         # one picture for all, on one screen
                return
            here = 1 if self.room() in BEACHES else self.room()
            if thing not in PEOPLE and self.objects[thing]["room"] != here:
                raise Stuck(f"{thing} {self.objects[thing]['name']} is in room "
                            f"{self.objects[thing]['room']}, not in {self.room()}")
            for turn in range(16):
                x = self.spot(thing)[0]
                if 6 <= x <= 313:
                    return
                self.tap_verb(VERBS["walk"])
                y = self.ego(thing)[1] if thing in PEOPLE else self.objects[thing]["walk_y"]
                y = (y, 138, 100, 120)[turn % 4]         # (if there is no way so)
                self.tap(316 if x > 310 else 3, min(max(y, 60), 138) + self.byte("_v3_screen_top"), 0)
                still, at = 0, None
                for _ in range(50):
                    if still == 8 or 6 <= self.spot(thing)[0] <= 313:
                        break
                    self.run(40)
                    still = still + 1 if (self.ego(), self.left()) == at and self.free() else 0
                    at = self.ego(), self.left()
                if 6 <= self.spot(thing)[0] <= 313:
                    self.run(60)
                    for _ in range(20):                  # (the camera may go on)
                        was = self.left()
                        self.run(40)
                        if self.left() == was and self.free():
                            break
                    if 6 <= self.spot(thing)[0] <= 313:
                        return
            raise Stuck(f"can't get near {thing}")

        def point(self, thing):
            """click on it: hover, as a player does, until the game names it"""
            if self.owner(thing) != NOBODY:
                return self.item(thing)
            self.near(thing)
            slot = V_SECOND if self.variable(V_OBJECT) and self.variable(V_WITH) else V_OBJECT
            for across, down in ((.5, .5), (.5, .75), (.5, .25), (.25, .5), (.75, .5), (.1, .1), (.9, .9)):
                x, y = self.spot(thing, across, down)
                x = max(2, min(317, x))
                self.cursor(x, y)
                self.run(20)
                if self.variable(slot) == thing or \
                        self.until(lambda: self.variable(slot) == thing, 60, 5):
                    return self.tap(x, y)
            # scripts put the forest's paths where they want them: look all over
            for x in [4, 315] + list(range(12, 312, 12)) if self.room() >= WOODS else ():
                for y in range(8, 140, 11):
                    self.cursor(x, y + self.byte("_v3_screen_top"))
                    if self.until(lambda: self.variable(slot) == thing, 12, 4):
                        return self.tap(x, y + self.byte("_v3_screen_top"))
            raise Stuck(f"{self.name(thing)} isn't under the pointer")

        def item(self, thing):
            """click on something carried"""
            self.tap_verb(self.show(thing))

        def show(self, thing):
            """scroll to something carried: its place in the inventory"""
            arrow, seen = DOWN, None
            for turn in range(24):
                shown = [self.variable(V_ITEMS + k) for k in range(6)]
                if thing in shown and ITEMS + shown.index(thing) in self.verbs():
                    return ITEMS + shown.index(thing)
                if shown == seen or arrow not in self.verbs():      # (the end)
                    arrow, seen = UP if arrow == DOWN else DOWN, None
                else:
                    seen = shown
                if arrow in self.verbs():
                    self.tap_verb(arrow)
                    self.until(lambda: self.variable(V_ITEMS) != shown[0], 40, 5)
                else:
                    self.run(40)
            raise Stuck(f"{self.name(thing)} isn't in the inventory")

        # -- orders -----------------------------------------------------------
        def company(self):
            """somebody has come up for a talk (Herman Toothrot): have it first"""
            if self.answering() and VERBS["walk"] not in self.verbs():
                self.talk()

        def do(self, verb, thing, other=None, wait=True):
            """do("pick", 378); do("use", 331, 670)"""
            self.company()
            for it in (thing, other):            # (before the verb: walking there ends an order)
                if it is not None and self.owner(it) == NOBODY:
                    self.near(it)
            for _ in range(4):
                if self.owner(thing) == GUYBRUSH:    # (first: it takes a while)
                    self.show(thing)
                self.tap_verb(VERBS[verb])
                self.point(thing)
                # (the troll's shouting can swallow a click)
                if other is None or self.until(lambda: self.variable(V_OBJECT) == thing
                                               and self.variable(V_WITH), 60, 3):
                    break
            if other is not None:
                self.point(other)
            if wait:
                self.settle()

        def walk(self, x, y, frames=0):
            """to a place in the room"""
            self.tap_verb(VERBS["walk"])
            self.tap(max(2, min(317, x - self.left())), y + self.byte("_v3_screen_top"), frames)

        def go(self, thing, room, opened=False):
            """through a door or along a path, to `room`; opened: open it first
            (each time: the townspeople shut doors behind them)"""
            self.company()
            here = self.room()
            for turn in range(8):
                if opened and self.room() == here:
                    try:
                        self.do("open", thing, wait=turn < 1)
                    except Stuck:
                        if self.room() == here:      # (else he was on his way through)
                            raise
                    self.until(lambda: self.state(thing) & 1, 600)
                if self.room() != here:
                    break
                if here in MAPS:
                    # (at once, till he goes: who stands still is stopped by pirates)
                    for _ in range(8):
                        at = self.ego()
                        self.tap(*self.spot(thing, *((.5, .5), (.3, .3), (.7, .7))[_ % 3]))
                        if self.until(lambda: self.ego() != at or self.room() != here, 60):
                            break
                else:
                    try:
                        self.near(thing)
                        self.tap_verb(VERBS["walk"])
                        self.point(thing)
                    except Stuck:
                        if self.room() == here:      # (else he went on the way there)
                            raise
                self.until(lambda: self.room() != here, 4000 if not turn else 2000)
            self.until(lambda: self.room() != 0, 4000)
            self.run(200)
            self.until(lambda: self.lit(), 1500, 50)       # (it has loaded)
            self.settle()
            self.keep("arrived")
            if self.room() == ROAD != room:        # a pirate on the way
                self.meet()
                self.until(lambda: self.room() != ROAD, 6000)
                if self.room() == room:            # (he had just come to the map)
                    return
                return self.go(thing, room, opened)
            if self.room() != room:
                raise Stuck(f"in room {self.room()}, not {room}")

        def tap_answer(self, words):
            if not self.until(lambda: any(words in t for t in self.answers().values()), 300):
                raise Stuck(f"no \"{words}\" among {self.answers()}")
            x, y, _ = next(v for n, v in self.verbs().items() if n in ANSWERS and words in v[2])
            self.tap(x * 8 + 12, y * 8 + 4, 0)
            self.until(lambda: not self.answers(), 600)

        def meet(self):
            """a pirate on the road: politely, unless a walkthrough has another idea"""
            self.talk("on my way")

        def talk(self, *wanted, turns=30):
            """Answer till the talk is over: of the answers on offer, the first
            that has the words of the first of `wanted`, each answer once (the
            last two of `wanted` up to three times, to say goodbye)."""
            given = {}
            self.until(lambda: not self.free() or self.answers(), 2500, 20)
            for _ in range(turns):
                calm, since = 0, self.m.frame
                while not self.answering():
                    if self.m.frame > since + 20000:
                        raise Stuck("nobody says a thing")
                    self.run(20)
                    calm = calm + 1 if self.free() else 0
                    if calm > 45:
                        return
                self.run(40)
                offer = self.answers()
                pick = next((n for w in wanted for n, text in offer.items()
                             if w.lower() in text.lower()
                             and given.get(text, 0) < (3 if w in wanted[-2:] else 1)), None)
                if pick is None:
                    pick = min(offer, key=lambda n: (given.get(offer[n], 0), n))
                given[offer[pick]] = given.get(offer[pick], 0) + 1
                if self.talkative:
                    print(f"  {self.m.frame}: \"{offer[pick]}\"", flush=True)
                x, y, _ = self.verbs()[pick]
                self.tap(x * 8 + 12, y * 8 + 4, 0)
                self.until(lambda: not self.answers(), 600)
            raise Stuck("the talk goes on and on")

    return Robot()


def play(stages, doc):
    """The command line of a walkthrough: `stages` in order, each a function of
    the robot. The machine is kept after each, to go on from there."""
    ap = argparse.ArgumentParser(description=doc,
                                 formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("game_dir", help="the original game's files")
    ap.add_argument("build", help="the build to play, e.g. build/monkey")
    ap.add_argument("--from", dest="first", type=int, default=0, metavar="N",
                    help="start at stage N, from what an earlier run kept")
    ap.add_argument("--to", dest="last", type=int, default=len(stages) - 1, metavar="N")
    ap.add_argument("--out", default="build/playtest", help="for the pictures and what is kept")
    ap.add_argument("--fm", type=int, default=0, choices=(0, 1, 2), help="1: FM+, 2: OPL")
    ap.add_argument("--midi", action="store_true", help="an MT-32")
    live = ap.add_mutually_exclusive_group()
    live.add_argument("--mame", nargs="?", const="coco3h", choices=("coco3", "coco3h"),
                    help="run live in MAME (default coco3h when flag given)")
    live.add_argument("--xroar", nargs="?", const="coco3", choices=("coco3", "coco3h"),
                      help="run in patched XRoar (default coco3 when flag given)")
    a = ap.parse_args()
    if a.xroar and a.first:
        ap.error("XRoar walkthroughs must start at stage 0")
    os.makedirs(a.out, exist_ok=True)
    robot = make(a.build, a.game_dir, mame=a.mame, xroar=a.xroar, midi=a.midi, fm=a.fm)
    try:
        # (what is kept has the engine's code in it: it is no use to another build)
        with open(os.path.join(a.build, "m5", "eng-monkey", "engine.map"), "rb") as f:
            stamp = hash_of(f.read())
        kept = os.path.join(a.out, "stage-%d.sav")
        if a.first:
            with open(kept % (a.first - 1), "rb") as f:
                was, snapshot = pickle.load(f)
            if was != stamp:
                sys.exit("the engine has been built again since: start from stage 0")
            robot.restore(snapshot)
        for n in range(a.first, a.last + 1):
            started, frame = time.time(), robot.m.frame
            trouble = None
            try:
                stages[n](robot)
            except (Stuck, RuntimeError) as e:       # RuntimeError: the engine's own error
                trouble = e
                robot.keep(str(e)[:40])
            robot.sheet(os.path.join(a.out, f"stage-{n}.png"), 5)
            name = (stages[n].__doc__ or stages[n].__name__).split("\n")[0]
            print(f"{'FAILED' if trouble else 'ok    '} {n} {name}: room {robot.room()}, "
                  f"{(robot.m.frame - frame) / 60:.0f} s of play in {time.time() - started:.0f} s; carrying "
                  + (", ".join(robot.objects[o]["name"] for o in robot.carried()) or "nothing"), flush=True)
            if trouble:
                sys.exit(f"       {type(trouble).__name__}: {trouble}")
            if a.xroar:
                robot.save_snapshot(os.path.join(a.out, f"stage-{n}.sna"))
            elif not a.mame:
                with open(kept % n, "wb") as f:
                    pickle.dump((stamp, robot.snapshot()), f)
    finally:
        if hasattr(robot, "close"):
            robot.close()


def hash_of(data):
    import hashlib
    return hashlib.sha256(re.sub(rb"/\S+", b"", data)).hexdigest()
