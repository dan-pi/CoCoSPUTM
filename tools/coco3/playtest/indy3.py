#!/usr/bin/env python3
# SPUTM-CoCo - SCUMM adventure game engine for the Tandy Color Computer 3
# Copyright (C) 2026 dan-pi and contributors.
#
# SPDX-License-Identifier: GPL-3.0-only

"""Indiana Jones and the Last Crusade, played by a robot (PLAYTESTING.md).

    python3 tools/coco3/playtest/indy3.py /path/to/indy3 build/indy3 codes.txt [--from N]

codes.txt is the manual's translation table, which the game asks for: a line for
each place, "section row column" and the numbers of its four signs as the notebook
shows them (1 to 12), like "4 V 6 7 11 7 2". It is yours to type in, and stays out
of the repository.
"""
import glob
import os
import pickle
import struct
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.dirname(HERE))
import v3data  # noqa: E402

VERBS = {}                          # word: number, read from the screen
V_CAMERA, V_MESSAGE, V_ROOM = 2, 3, 4
V_TALK = 115
DEBUG = "--debug" in sys.argv
ANSWERS = range(120, 126)
NOTEBOOK, GYM = 92, 73
INDY, NOBODY = 1, 15
MAX_VERBS = 44                      # (vm.h)
SLOTS = 1000 + 512 + 3
VERB = SLOTS + 6 * 20 + 40 + 80 + 7


class Stuck(Exception):
    """The game didn't do what the walkthrough expects."""


def make(build, game_dir, codes=None, **hardware):
    os.environ["GAME"] = "indy3"
    os.environ["SPUTM_BUILD"] = build
    import fastsim

    class Robot(fastsim.FastEngine):
        def __init__(self):
            place = os.path.join(build, "m5", "indy3")
            super().__init__([os.path.join(place, "lfl-boot.dsk")]
                             + sorted(glob.glob(os.path.join(place, "lfl-data-*.dsk"))), **hardware)
            self.pictures, self.objects = [], {}
            game = v3data.V3Game(game_dir)
            for room in range(1, 99):
                data = game.has_room(room) and game.resource("room", room)
                if not data:
                    continue
                for o in v3data.room_objects(game, room):
                    c, name = o["code"], ""
                    if c + 18 < len(data):
                        q = c + data[c + 16]
                        name = data[q:data.find(b"\0", q)].decode("latin1").strip("@") if data[c + 16] else ""
                        o = dict(o, walk=struct.unpack_from("<hh", data, c + 11))
                    self.objects[o["number"]] = dict(o, room=room, name=name)
            self.codes = {}
            for line in open(codes) if codes else ():
                f = line.split()
                if len(f) == 7:
                    self.codes[int(f[0]), f[1], int(f[2])] = list(map(int, f[3:]))

        # -- what there is to see ------------------------------------------
        def vm(self, off):
            return self.m.ram[self.at("_vm_state", off=off)]

        def room(self):
            return self.variable(V_ROOM)

        def ego(self, actor=INDY):
            a, r = self.at("_actors") + 26 * actor + 12, self.m.ram
            return r[a] << 8 | r[a + 1], r[a + 2] << 8 | r[a + 3]

        def left(self):
            return self.variable(V_CAMERA) - 160

        def lit(self):
            return sum(self.picture().crop((0, 0, 320, 120)).convert("L").histogram()[1:]) > 400

        def verbs(self):
            """{number: (column, row, text)} of what can be clicked under the picture"""
            out = {}
            for k in range(MAX_VERBS):
                n, on, x, y = (self.vm(VERB + MAX_VERBS * j + k) for j in (8, 9, 10, 11))
                if n in (0, 255) or not on & 1:
                    continue
                at = VERB + MAX_VERBS * 13 + 2 * k
                at = self.vm(at) << 8 | self.vm(at + 1)
                text = bytearray()
                while at and self.m.ram[0x39 * 0x2000 + at + len(text)] and len(text) < 90:
                    text.append(self.m.ram[0x39 * 0x2000 + at + len(text)])
                out[n] = x, y, text.decode("latin1").replace("@", "").strip()
            return out

        def answers(self):
            return {n: v for n, v in self.verbs().items() if n in ANSWERS}

        def owner(self, thing):
            return self.vm(thing) & 15

        def state(self, thing):
            return self.vm(thing) >> 4

        def scripts(self):
            return [(self.vm(SLOTS + 20 + k), (self.vm(SLOTS + 120 + 2 * k) << 8 | self.vm(SLOTS + 121 + 2 * k)) - 4)
                    for k in range(20) if self.vm(SLOTS + 60 + k) & 7]

        def free(self):
            return 0 < self.byte("_v3_userput") < 128 and not self.variable(V_MESSAGE)

        # -- waiting -------------------------------------------------------
        def until(self, what, frames, step=10):
            for _ in range(0, frames, step):
                self.run(step)
                if what():
                    return True
            return False

        def settle(self, frames=30000):
            """until he may act, and stands still (or there is an answer to give)"""
            still, was = 0, None
            for _ in range(0, frames, 20):
                self.run(20)
                now = self.ego(), self.room(), self.left()
                ready = self.free() and self.room()
                still = still + 1 if ready and now == was else 0
                was = now
                if still >= 5:
                    return
            raise Stuck("he never gets to act")

        # -- doing ---------------------------------------------------------
        def tap(self, x, y, frames=10):
            self.cursor(x, y)
            self.run(15)
            self.cursor(x, y)
            self.m.buttons = 1
            self.run(6)
            self.m.buttons = 0
            self.until(lambda: not self.byte("_input_click"), 400, 3)
            self.run(frames)

        def tap_verb(self, word):
            for n, (x, y, text) in self.verbs().items():
                if text.lower() == word.lower() and n != 100:
                    for _ in range(4):
                        self.tap(x * 8 + 8, y * 8 + 4, 5)
                        if n > 13 or word == "Travel" or self.until(
                                lambda: self.sentence().startswith(word), 150, 5):
                            self.run(10)
                            return              # (a click as he finishes something is lost)
                    return
            raise Stuck(f"no {word} in {[v[2] for v in self.verbs().values()]}")

        def spot(self, thing, across=.5, down=.5):
            o = self.objects[thing]
            return (int(o["x"] + o["width"] * across) - self.left(),
                    int(o["y"] + o["height"] * down) + self.byte("_fh_top", bank=3))

        def near(self, thing):
            for turn in range(12):
                x = self.spot(thing)[0]
                if 6 <= x <= 313:
                    return
                verbs, low = bool(self.verbs()), 138
                if verbs:
                    self.tap_verb("Walk to")
                else:
                    low = 195                    # (the mazes: the whole screen, and no verbs)
                y = (self.objects[thing]["walk"][1], 120, 100, 135)[turn % 4]
                self.tap(316 if x > 310 else 3, min(max(y, 40), low) + self.byte("_fh_top", bank=3) % 100)
                self.until(lambda: 6 <= self.spot(thing)[0] <= 313, 900)
                self.settle(6000)
            raise Stuck(f"can't get near {thing} {self.objects[thing]['name']}")

        def find(self, thing):
            """where to click for it: "What is" names what is under the pointer"""
            name = self.objects[thing]["name"]
            if self.owner(thing) != INDY:
                self.near(thing)
                self.tap_verb("What is")
                for a, d in 2 * ([(.5, .5)] + [(a, d) for d in (.5, .25, .75, .1, .9) for a in (.5, .25, .75, .1, .9)]):
                    x, y = self.spot(thing, a, d)
                    if not 2 <= x <= 317:
                        continue
                    self.cursor(x, y)
                    self.run(8)
                    if self.until(lambda: self.sentence() == f"What is {name}", 24, 4):
                        return x, y
                raise Stuck(f"{thing} {name} isn't under the pointer")
            for turn in range(6):                # (in his pockets: the first click only names it,
                self.tap_verb("What is")         # unless it is named already: so nothing, first)
                for x in (160, 60, 250, 110, 210):
                    self.cursor(x, 14 + self.byte("_fh_top", bank=3))
                    if self.until(lambda: self.sentence() == "What is", 60, 5):
                        break
                v = self.verbs()
                self.tap_verb("Look")            # (once: the same verb again would do it)
                for n in range(101, 107):
                    x, y = v[n][0] * 8 + 10, v[n][1] * 8 + 4
                    self.tap(x, y, 40)
                    if self.sentence() == f"Look {name}":
                        return x, y
                arrow = 108 if 108 in v and turn < 3 else 107
                if arrow in v:
                    self.tap(v[arrow][0] * 8 + 4, v[arrow][1] * 8 + 4, 100)
            raise Stuck(f"{thing} {name} isn't under the pointer")

        def sentence(self):
            return self.verbs().get(100, (0, 0, ""))[2]

        def twice(self, x, y):
            """the first click names a thing in the sentence line, and one more on it does it"""
            was = self.sentence()
            self.tap(x, y, 40)
            if self.sentence() != was and self.free():
                self.tap(x, y)

        def person(self, actor, up=22):
            """click on somebody"""
            x, y = self.ego(actor)
            self.twice(x - self.left(), y - up + self.byte("_fh_top", bank=3))

        def do(self, word, *things, wait=True):
            # (what was named last goes into the next sentence: so the first thing last)
            places = [self.find(t) for t in reversed(things)][::-1]
            self.tap_verb(word)
            for t, (x, y) in zip(things, places[:-1]):
                for _ in range(3):
                    if self.until(lambda: self.objects[t]["name"] in self.sentence(), 60, 5):
                        break
                    self.tap(x, y)
            named = self.objects[things[-1]]["name"] in self.sentence()
            self.tap(*places[-1], 60)
            if not named and self.free() and all(self.objects[t]["name"] in self.sentence() for t in things) \
                    and self.sentence().startswith(word):
                self.tap(*places[-1])       # (the first click named it)
            if wait:
                self.run(60)
                self.settle()
            self.keep(f"{word} {' '.join(self.objects[t]['name'] for t in things)}")

        def take(self, *things):
            for t in things:
                for _ in range(4):
                    self.do("Pick up", t)
                    if self.owner(t) == INDY:
                        break
                else:
                    raise Stuck(f"can't take {t} {self.objects[t]['name']}")

        def go(self, thing, room, opened=False):
            here = self.room()
            for turn in range(6):
                if opened:
                    self.do("Open", thing)
                if self.room() == here:
                    place = self.find(thing)
                    self.tap_verb("Walk to")
                    self.tap(*place)
                if self.until(lambda: self.room() not in (here, 0), 2500):
                    break
            self.until(self.lit, 1500, 50)
            self.run(150)
            self.keep(f"by {self.objects[thing]['name']}")
            if self.room() != room:
                raise Stuck(f"in room {self.room()}, not {room}")

        def say(self, words, frames=20000):
            """wait for a choice of answers, and give the one with these words"""
            if not self.until(lambda: self.answers() and self.free(), frames):
                raise Stuck("nothing to answer")
            self.run(30)
            for x, y, text in self.answers().values():
                if words in text:
                    self.keep(f"say {text[:30]}")
                    self.tap(x * 8 + 12, y * 8 + 4)
                    self.until(lambda: not self.answers(), 600)
                    return
            raise Stuck(f"no '{words}' in {[v[2] for v in self.answers().values()]}")

        # -- pictures --------------------------------------------------------
        def keep(self, text):
            self.pictures.append((f"{self.m.frame}: room {self.room()} {text}", self.picture()))

        def sheet(self, path, columns=5, scale=.6):
            from PIL import Image, ImageDraw
            w, h = int(320 * scale), int(200 * scale)
            rows = (len(self.pictures) + columns - 1) // columns
            out = Image.new("RGB", (columns * (w + 4), rows * (h + 14)), (60, 60, 60))
            draw = ImageDraw.Draw(out)
            for i, (text, p) in enumerate(self.pictures):
                x, y = i % columns * (w + 4), i // columns * (h + 14)
                out.paste(p.crop((0, 0, 320, 200)).resize((w, h)), (x, y + 12))
                draw.text((x, y), text[:int(w / 5.6)], fill=(255, 255, 0))
            out.save(path)

    return Robot()


def start(r):
    """from switching on, past the notebook, to the gym"""
    if not r.until(lambda: r.room() == NOTEBOOK, 20000, 50):
        raise Stuck("no notebook")
    r.until(r.lit, 9000, 50)
    r.run(300)
    r.tap(160, 100, 400)
    place = r.variable(105), chr(64 + r.variable(103)), r.variable(104)
    signs = [s - 1 for s in r.codes[place]] if place in r.codes else [r.variable(v) for v in (99, 100, 101, 102)]
    for sign in signs:
        r.tap(105 + sign % 6 * 25, 158 if sign < 6 else 181, 60)
    r.until(lambda: r.room() == GYM, 9000)
    r.settle()
    r.keep("the gym")


def has(r, *things):
    for t in things:
        if r.owner(t) != INDY:
            raise Stuck(f"no {t} {r.objects[t]['name']}")


def talk(r, over, *wanted):
    """answer with the first of these words that is on offer, or else the first answer, until over()"""
    for _ in range(40):
        if not r.until(lambda: over() or r.answers() and r.free(), 20000) or over():
            break
        r.run(30)
        texts = [v[2] for v in r.answers().values()]
        pick = next((w for w in wanted if any(w in t for t in texts)), texts[0][:20])
        print("   ", texts, "->", pick, flush=True)
        r.say(pick)
    if not over():
        raise Stuck("the talk goes on")


def persuade(r, *offers, goal=None):
    """a guard in the castle: every answer is tried, from a snapshot of the machine, until he
    lets him pass (variable 115 is 2 then; 1: it comes to blows). Says which answers did it."""
    met = r.variable(V_TALK)                    # (left from the last one, where it isn't used)
    over = lambda: r.variable(V_TALK) if r.variable(V_TALK) != met else 0
    todo, tried = [((), None)], 0
    while todo:
        said, at = todo.pop()
        if at:
            r.restore(at)
            pictures = len(r.pictures)
            try:
                r.say(said[-1].split(": ")[0] if "Offer" in said[-1] else said[-1])
                if "Offer" in said[-1]:
                    r.run(200)
                    thing = said[-1].split(": ")[1]
                    for arrow in (0, 0, 9, 9, 9):               # (up, or down)
                        if any(v[2] == thing for v in r.verbs().values()):
                            break
                        x, y, _ = next(v for v in r.verbs().values() if v[2].startswith("\1"))
                        r.tap(x * 8 + 4 + arrow, y * 8 + 4)
                        r.run(60)
                    r.tap_verb(thing)
                    r.run(100)
            except Stuck:
                continue
            del r.pictures[pictures:]
            tried += 1
            if DEBUG: print("       ", [t[:22] for t in said], r.variable(V_TALK), flush=True)
        r.until(lambda: goal and goal() or over() or r.answers() and r.free(), 20000)
        r.run(60)                               # (they're put up one by one)
        if DEBUG:
            print("       ->", r.variable(V_TALK), r.free(), r.variable(V_MESSAGE), r.scripts(), [v[2][:20] for v in r.answers().values()])
        if goal() if goal else over() >= 2:
            print("   ", tried, "answers tried:", " / ".join(said), flush=True)
            r.keep("talked past him")
            return said
        if not over() and len(said) < 9 and r.answers():
            at = r.snapshot()
            texts = [v[2] for v in r.answers().values()]
            if any("Offer" in t for t in texts):
                todo += [(said + ("Offer an item: " + o,), at) for o in offers]
            todo += [(said + (t,), at) for t in texts if "punch" not in t and "Offer" not in t and t][::-1]
    raise Stuck(f"no way to talk past him ({tried} answers)")


def fight(r, width=12, move=24):
    """fists. The best few lines of the fight are kept at once, each a snapshot of the machine;
    from each, every blow, block and step is tried, and so is waiting. So he may take one on the
    chin, or let his strength come back, if that leads to a better place some moves later."""
    running = lambda: any(n == 35 for n, _ in r.scripts())
    if not r.until(running, 20000):
        raise Stuck("no fight")
    r.run(300)
    r.keep("the fight")
    # his health and stamina, his next punch's strength; the same of the other man
    look = lambda: [v - 65536 if v > 32767 else v for v in map(r.variable, (193, 194, 214, 195, 196, 202))]
    start, began = look(), r.m.frame
    lines = [(0, r.snapshot(), "")]
    for turn in range(1500):
        after = {}
        for _, at, moves in lines:
            for k in "963" "852" "7 ":
                r.restore(at)
                if k != " ":
                    r.key(k)
                r.run(move)
                now = look()
                if now[0] <= 0:
                    continue                    # (he's down, or as good as)
                # (without stamina a blow costs health, and he's out when both are gone and the
                # game has noticed: script 80. A moment later he has some stamina again.)
                if now[3] <= 0 and now[4] <= 0 and (not running() or any(n == 80 for n, _ in r.scripts())):
                    if running() and not r.until(lambda: not running(), 3000):
                        continue
                    print("   ", f"won in {turn + 1} moves, {(r.m.frame - began) // 60} s: health {start[0]} -> {now[0]}, "
                          f"{len(set(moves))} kinds of move", flush=True)
                    r.keep("won")
                    return
                score = 3 * now[0] + now[1] + now[2] - 3 * now[3] - 2 * now[4] - now[5] // 4
                # (a blow on its way is another place than standing still: 38 and up are the punches)
                key = (tuple(now), r.ego()[0], r.ego(10)[0], r.ego(11)[0], r.variable(191), r.variable(192),
                       tuple(n for n, _ in r.scripts() if n in (38, 39, 40)))
                if key not in after or score > after[key][0]:
                    after[key] = score, r.snapshot(), moves + k
        if not after:
            raise Stuck(f"lost the fight after {turn} moves")
        # (some places are for the lines that are hitting him: a blow costs strength first)
        order = sorted(after.items(), key=lambda v: -v[1][0])
        hitting = [v for k, v in order if 38 in k[-1]][:width // 3]
        lines = hitting + [v for _, v in order if v not in hitting][:width - len(hitting)]
        lines.sort(key=lambda v: -v[0])
        if DEBUG and turn % 40 == 0:
            r.restore(lines[0][1])
            print("       ", turn, look(), len(after), flush=True)
    raise Stuck("the fight goes on")


def meet(r, *offers):
    """talk him round, or else hit him"""
    before = r.snapshot()
    try:
        return persuade(r, *offers)
    except Stuck as e:
        print("   ", e, flush=True)
    r.restore(before)
    r.say("Throw a punch")
    fight(r)


def college(r):
    """out of the gym, and in among his students"""
    r.go(830, 1)
    r.settle()
    r.go(23, 3, opened=True)
    r.keep("students")


def students(r):
    """promises for everyone, and into the office"""
    r.settle()
    if r.room() == 3:
        r.tap_verb("Talk")
        r.twice(*r.spot(114))
        talk(r, lambda: r.room() != 3, "Irene, take down", "Please relax", "Just a moment", "Hey, take it easy")
    r.settle()
    r.keep("past them")
    if r.room() == 4:
        r.go(116, 2, opened=True)


def package(r):
    """the package under the papers on his desk, and out by the window"""
    r.settle()
    r.take(65, 66, 67, 68)
    r.do("Open", 68)                        # (there's a diary in it)
    r.go(64, 6, opened=True)


def donovan(r):
    """two men with a car, and Mr Donovan's story of the Grail"""
    r.settle(90000)
    r.keep("back")


def travel(r, where, *room):
    if not r.until(lambda: any(v[2] == "Travel" for v in r.verbs().values()), 20000):
        raise Stuck("nowhere to travel to")
    r.settle()
    r.keep("off")
    r.tap_verb("Travel")
    r.run(100)
    print("   ", [v[2] for n, v in r.verbs().items() if n in range(90, 100)])
    r.tap_verb(where)
    r.until(lambda: r.room() in room, 9000)
    r.until(r.lit, 3000, 50)
    r.settle(90000)
    r.keep(where)


def house(r):
    """Henry's house: a painting, and sticky tape with something in it"""
    travel(r, "To Henry's House", 7)
    r.take(128)
    r.do("Pull", 129)                       # (the bookcase, and what is behind it)
    r.take(133)
    r.do("Pick up", 131)                    # (the plant: he puts it on the floor)
    r.do("Pull", 134)                       # (off a chest, which is locked)
    r.go(130, 6)


def jar(r):
    """back to the office: the tape in the jar, which leaves a key"""
    r.settle()
    r.go(123, 1, opened=True)
    r.settle()
    r.go(23, 3, opened=True)                # (they haven't gone away)
    students(r)
    r.settle()
    r.do("Open", 71)
    r.do("Use", 133, 71)
    r.objects[133]["name"] = "small key"
    r.find(133)
    r.go(64, 6)


def chest(r):
    """the old book in the chest, and the plane to Venice"""
    r.objects[133]["name"] = "small key"
    travel(r, "To Henry's House", 7)
    r.do("Use", 133, 135)
    r.do("Open", 135)
    r.take(136)
    r.go(130, 6)
    travel(r, "To the Plane to Venice", 15, 16)


def piazza(r):
    """a bottle from the cafe, filled at the fountain"""
    r.go(208, 15)
    r.until(lambda: r.ego()[0] > 400, 6000)     # (the square is up, and he's at the library's door)
    r.settle()
    r.do("Look", 203)                       # (a bad year: now they will part with it)
    r.take(203)
    r.do("Use", 203, 204)
    r.go(178, 16)
    r.settle()


WINDOWS = range(179, 184)                   # the rooms with a window; between them, and to the
V_POST, V_WINDOW, V_SLAB = 120, 121, 122    # hall (16), are rooms full of books (167 to 178)


def stacks(r, target):
    """through the library to a room with a window"""
    ways = {16: {210: 167, 211: 168, 212: 178, 213: 177}}
    for k, w in enumerate(WINDOWS):
        ways[w] = dict(zip((246, 247, 248, 249), (169 + 2 * k, 170 + 2 * k, 168 + 2 * k, 167 + 2 * k)))
    ways[183][246], ways[183][247] = 177, 178
    ends = {}
    for a, exits in ways.items():
        for b in exits.values():
            ends.setdefault(b, set()).add(a)
    for _ in range(14):
        here = r.room()
        if here == target:
            return
        if here in ways:                        # (the way round, whichever is shorter)
            seen, todo = {here}, [(here, None)]
            while todo:
                at, first = todo.pop(0)
                if at == target:
                    break
                for thing, books in ways[at].items():
                    for on in ends[books] - seen:
                        seen.add(on)
                        todo.append((on, first or (thing, books, on)))
            thing, books, on = first
            r.go(thing, books)
            r.settle()
        exit = 224 if r.variable(100) == on else 225
        r.go(exit, on)
        r.settle()
    raise Stuck("lost in the library")


def library(r):
    """the post from one window, and the slab at the one in the diary"""
    post, window, slab = (r.variable(n) for n in (V_POST, V_WINDOW, V_SLAB))
    print("    the post is in", post, "the window in", window, "the slab is", slab - 252)
    stacks(r, post)
    r.take(270)                             # (the cordon)
    r.objects[270]["name"] = "red cordon"
    r.take(272)
    stacks(r, window)
    r.do("Use", 272, slab, wait=False)
    if not r.until(lambda: r.room() == 50, 12000):
        raise Stuck("the slab holds")
    r.until(r.lit, 3000, 50)
    r.settle()
    r.keep("down the hole")


def maze(r, thing, room):
    """along the tunnels, seen from above, to one of their ends"""
    here = r.room()
    for turn in range(10):
        if r.room() == here:
            r.near(thing)
            r.tap(*r.spot(thing))
            r.until(lambda: r.room() not in (here, 0), 2500)
        if r.room() not in (here, 0):
            break
    r.until(r.lit, 1500, 50)
    r.settle()
    r.keep("maze")
    if r.room() != room:
        raise Stuck(f"in room {r.room()}, not {room}")


def torch(r):
    """a pirate's hook, and water on the torch: a way further down"""
    r.go(667, 47)
    r.settle()
    maze(r, 633, 52)
    r.take(676)
    r.go(673, 47)
    r.settle()
    maze(r, 631, 51)
    r.do("Use", 203, 669)
    r.do("Pull", 669, wait=False)
    if not r.until(lambda: r.room() == 60, 9000):
        raise Stuck("the torch holds")
    r.settle()
    r.keep("further down")


def plug(r):
    """the hook in a wooden plug, the whip round it: the pool above runs dry"""
    r.objects[676]["name"] = "hook"
    maze(r, 728, 61)
    r.do("Use", 676, 749)
    r.objects[749]["name"] = "hook"
    r.do("Use", 202, 749)
    r.run(300)
    r.settle()
    r.keep("dry")
    r.go(757, 60)
    r.settle()
    maze(r, 729, 63)
    r.go(775, 49)
    r.settle()
    r.keep("up again")


def machine(r):
    """over the dry pool to an old machine: the cordon for a belt, and a drawbridge is down"""
    r.objects[270]["name"] = "red cordon"
    r.go(664, 47)
    r.settle()
    maze(r, 638, 56)
    r.go(710, 47)
    r.settle()
    maze(r, 637, 54)
    r.do("Use", 270, 695)
    r.do("Push", 685)
    if r.variable(125) != 1:
        raise Stuck("the bridge is still up")
    r.go(698, 47)
    r.settle()


def statues(r):
    """three statues, turned as the diary has them: a door, and down again"""
    maze(r, 624, 48)
    want = [r.variable(247 + k) for k in range(3)]
    # (the third turns the first, too, and the first the second: so in this order)
    for which, thing in ((2, 659), (0, 657), (1, 658)):
        for _ in range(5):
            now = [r.variable(127 + k) for k in range(3)]
            print("   ", now, "->", want)
            if now[which] == want[which]:
                break
            r.do("Push", thing)
    if not r.state(641):
        r.run(600)
        r.settle()
    r.objects[641]["name"] = "staircase"
    r.go(641, 60)
    r.settle()


def skulls(r):
    """over the bridge, and a tune on the skulls, from the diary: another door"""
    maze(r, 733, 57)
    r.go(716, 60)
    r.settle()
    maze(r, 735, 59)
    maze(r, 724, 60)
    maze(r, 730, 62)
    for k in range(5):
        r.do("Push", 769 + r.variable(134 + k))
    r.run(400)
    r.settle()
    r.objects[760]["name"] = "doorway"
    r.go(760, 60)
    r.settle()


def casket(r):
    """through the dark to a knight's casket, and out by the sewer"""
    maze(r, 732, 66)
    maze(r, 777, 58)
    r.do("Open", 718)
    r.do("Look", 718, wait=False)
    r.run(600)
    r.keep("the shield")
    r.tap(160, 100)
    r.settle()
    r.do("Open", 720)
    r.objects[719]["name"] = "sewage pipe"
    r.go(719, 53)
    r.settle()
    r.do("Push", 681)
    r.settle()
    r.go(679, 15)
    r.settle()


def butler(r):
    """Castle Brunwald: the butler, a talk and a punch or two"""
    r.until(lambda: r.room() == 12, 20000)
    r.settle(90000)
    maze(r, 153, 22)
    r.until(lambda: r.answers(), 5000)
    r.keep("the butler")
    persuade(r)
    r.settle()


def sneak(r, thing, room, *offers):
    """across a floor of the castle, past the guards. Where one can't be talked round, he
    waits a little longer before he sets out, until he meets nobody (or somebody else)"""
    before = r.snapshot()
    for wait in range(0, 1700, 170):
        try:
            return cross(r, thing, room, persuade, *offers)
        except Stuck as e:
            print("   ", e, "- waits", wait + 170, flush=True)
            r.restore(before)
            r.run(wait + 170)
    print("    fists, then", flush=True)
    r.restore(before)
    cross(r, thing, room, meet, *offers)


def cross(r, thing, room, pass_by, *offers):
    """seen from above; the guards stop him, and he talks"""
    here = r.room()
    for turn in range(40):
        if r.room() == here and r.free() and not r.answers():
            r.tap(*r.spot(thing))
        r.until(lambda: r.room() not in (here, 0) or r.answers(), 900)
        if r.answers() or r.room() not in (here, 0):
            r.settle()                          # (a scene elsewhere, a guard, or he's through)
            r.until(lambda: r.answers() or r.room() in (here, room), 5000)
            if r.answers():
                r.keep("stopped by a guard")
                pass_by(r, *offers)
                r.until(lambda: r.room() == here and r.free(), 9000)
            if r.room() not in (here, 0):
                break
    r.until(r.lit, 1500, 50)
    r.settle()
    r.keep("upstairs" if room in (28, 32) else "inside")
    if r.room() != room:
        raise Stuck(f"in room {r.room()}, not {room}")


def disguise(r):
    """a servant's uniform from the cloakroom, past two guards, and up to the first floor"""
    r.until(lambda: r.free() and any(v[2] == "What is" for v in r.verbs().values()), 9000)
    r.settle()
    r.go(318, 20)
    r.until(lambda: r.room() == 20 and r.free() and r.lit(), 20000)
    sneak(r, 299, 27)
    r.take(405)
    r.go(404, 20)
    sneak(r, 296, 28)
    sneak(r, 431, 142)                          # (no verbs on the maps: he changes in a room)
    r.do("Use", 405)
    r.go(346, 28)


def wear(r, thing):
    """on the first floor, in the room by the stairs"""
    sneak(r, 431, 142)
    r.do("Use", thing)
    r.settle()
    r.go(346, 28)
    r.settle()


def halves(r, right):
    """the ground floor's two halves meet in the hall only"""
    sneak(r, 309 if right else 310, 22)
    r.go(317 if right else 318, 20)
    r.settle()


def chest2(r):
    """an officer's uniform in a chest, too small, with a key in it"""
    sneak(r, 437, 147)
    r.do("Open", 350)
    r.do("Look", 350)
    r.settle()
    r.objects[357]["name"] = "uniform"
    r.do("Look", 357)
    r.settle()
    r.objects[357]["name"] = "brass key"
    r.go(346, 28)
    wear(r, 403)
    sneak(r, 428, 20)


def stein(r):
    """a drunk's stein, and a grey uniform behind a lock"""
    halves(r, True)
    sneak(r, 308, 140)
    r.until(lambda: r.answers(), 3000)
    persuade(r, goal=lambda: r.owner(337) == INDY)
    r.settle()
    r.go(328, 20)
    halves(r, False)
    sneak(r, 299, 27)
    r.objects[357]["name"] = "brass key"
    r.do("Use", 357, 407)
    r.settle()
    r.take(406)
    r.go(404, 20)


def boar(r):
    """ale on the coals, and a roast boar"""
    halves(r, True)
    sneak(r, 307, 26)
    r.do("Use", 337, 395)
    r.settle()
    r.do("Use", 337, 401)
    r.settle()
    r.run(3000)
    r.take(402)
    r.go(373, 20)
    halves(r, False)
    sneak(r, 296, 28)
    wear(r, 406)
    sneak(r, 429, 32)


def dog(r):
    """the colonel's dog and the colonel's trophy, and what's in his files"""
    sneak(r, 489, 34)
    r.do("Open", 518, wait=False)                # (the dog's there first)
    r.settle()
    r.keep("the dog")
    place = r.find(402)
    r.tap_verb("Give")
    r.tap(*place)
    r.run(60)
    r.person(9, 10)
    r.run(300)
    r.keep("the boar")
    r.settle()
    r.do("Open", 518)
    r.take(520)
    r.go(516, 32)


def ale(r):
    """down to the keg with the trophy, and up again"""
    sneak(r, 488, 28)
    wear(r, 403)
    sneak(r, 428, 20)
    halves(r, True)
    sneak(r, 307, 26)
    r.do("Use", 520, 395)
    r.settle()
    r.go(373, 20)
    halves(r, False)
    sneak(r, 296, 28)
    wear(r, 406)
    sneak(r, 429, 32)


def biff(r):
    """the biggest guard, who drinks it all; and the silver key"""
    for turn in range(9):
        r.tap(*r.spot(495))
        if r.until(lambda: r.answers(), 1500):
            break
    persuade(r, "trophy", goal=lambda: r.variable(135) == 6)
    fight(r)
    r.settle()
    r.keep("past Biff")
    sneak(r, 495, 162)
    r.take(359)
    r.go(354, 32)


def wall(r):
    """a loose brick, a window, the whip, and along the ledge to his father's window"""
    sneak(r, 440, 150, "painting")
    r.go(347, 156)
    r.do("Open", 336)
    r.go(336, 13)
    r.settle()                                  # (he changes, it's slippery)
    r.do("Open", 162)
    r.go(162, 155)
    r.do("Push", 338)
    r.settle()
    r.do("Open", 336)
    r.go(336, 13)
    r.settle()
    r.do("Use", 202, 164)
    r.settle()
    cell = r.variable(181)
    window = {164: 159, 165: 158, 166: 157}[cell]
    r.go(window, cell, opened=True)
    r.settle()


def caught(r):
    """the third door, his father, the alarm, and the two of them tied to chairs"""
    cell = r.variable(181)
    sneak(r, {166: 497, 165: 498, 164: 499}[cell], 295 - cell)
    r.do("Use", 359, 311)                       # (it opens it, too)
    if not r.until(lambda: r.answers(), 20000):
        raise Stuck("nobody came")
    r.keep("caught")
    persuade(r)
    r.until(lambda: r.room() == 25, 20000)
    r.settle()
    r.keep("tied up")


def chairs(r):
    """chairs, hopping to the axe, exactly; and out by the fireplace"""
    for hop in range(250):
        x = r.ego()[0]
        if x == 397:
            break
        r.tap_verb("Pull" if x < 397 else "Push")
        r.tap(x - r.left(), 85)
        r.until(lambda: r.ego()[0] != x, 300)
        r.settle()
    r.keep(f"at {r.ego()[0]}")
    r.do("Use", 365)
    r.settle()
    r.keep("free")
    if r.ego()[0] == 397:
        raise Stuck("still tied")


def motorcycle(r):
    """a statue's belly, the way behind the fireplace, and a motorcycle"""
    r.do("Push", 362)
    r.settle()
    r.go(363, 77)
    r.settle()
    for turn in range(5):
        try:
            r.do("Use", 847, wait=False)
        except Stuck:
            pass                                # (he's on it already)
        if r.until(lambda: r.room() not in (77, 0), 5000):
            break
    else:
        raise Stuck("no motorcycle")
    r.settle(90000)
    r.keep("away")


def checkpoints(r):
    """the checkpoints on the road"""
    met = 0
    while True:
        r.until(lambda: r.answers() or r.free() and r.lit() and 0 < r.room() < 128 and r.room() not in (8, 67) and r.verbs(), 30000)
        if not r.answers():
            if r.room() == 8:
                raise Stuck("game over")
            if not met:
                raise Stuck("no checkpoint")
            break
        met += 1
        r.run(60)
        r.keep(f"checkpoint {r.room() - 184}")
        meet(r)
        here = r.room()
        r.until(lambda: r.room() != here, 20000)
    r.settle()
    r.keep("through")


def berlin(r):
    """the diary back from Elsa, and an autograph from the last man he'd want to meet"""
    r.until(lambda: r.answers(), 20000)
    r.run(60)
    persuade(r, "old book", "painting", "grail diary", goal=lambda: r.room() not in (46, 0))
    r.settle(90000)
    r.keep("the airport")


def biplane(r):
    """past the zeppelin to a biplane: its dashboard, before the mechanics come"""
    r.settle(90000)
    r.go(522, 36)
    r.settle()
    r.go(537, 37)
    r.until(r.lit, 3000)
    r.run(60)

    def press(thing, what, *state):
        for _ in range(12):
            if what():
                return
            r.tap(*r.spot(thing), 12)
            r.until(what, 90, 5)
            r.until(lambda: not any(n == 2 for n, _ in r.scripts()), 600, 5)    # (one at a time)
        r.keep(f"{thing}")
        raise Stuck(f"{thing} {r.objects[thing]['name']} does nothing")

    on = lambda k: lambda: r.state(k) & 8
    press(553, lambda: r.variable(99) == 556)   # fuel
    for k in (565, 560, 566, 569, 570):
        press(k, on(k))
    press(574, on(563))                         # the mixture
    if not r.until(lambda: r.state(559) & 8, 900):
        raise Stuck("no oil pressure")
    r.keep("the dashboard")
    print("   ", {k: r.state(k) for k in (559, 560, 563, 565, 572)}, r.variable(99))
    r.tap(*r.spot(573), 12)
    if not r.until(lambda: r.room() == 70, 5000):
        raise Stuck("it doesn't start")
    r.keep("off")


def car(r):
    """shot down, and on by car"""
    r.until(lambda: r.room() == 71, 60000)
    r.settle(90000)
    r.keep("a barn")
    r.do("Use", 793, wait=False)
    r.until(lambda: r.room() not in (71, 0), 20000)
    checkpoints(r)


def trials(r):
    """kneel; the name of God, letter by letter; and a step off the ledge"""
    r.go(858, 82)
    r.settle()
    r.keep("the hall")
    for step in range(12):                      # (further in, until Donovan speaks)
        if r.ego()[0] > 350 or r.room() != 82:
            break
        r.tap_verb("Walk to")
        r.tap(300, 118)
        r.settle()
    if not r.until(lambda: r.room() == 83, 40000):
        raise Stuck("no way to the trials")
    r.until(r.lit, 3000, 50)
    r.settle()
    r.keep("only the penitent man")
    while r.ego()[0] < 240:                     # (to the edge, and no further: it would be the end)
        was = r.ego()
        r.tap(min(300, 270 - r.left()), 108)
        r.settle()
        if r.ego() == was:
            raise Stuck(f"at {was}")
    r.keep("kneel")
    at = r.objects[878]
    print("   ", "kneels at", at["x"] + at["width"] // 2, at["y"] + at["height"] // 2, "from", r.ego(), r.left())
    r.tap(at["x"] + at["width"] // 2 - r.left(), at["y"] + at["height"] // 2 + r.byte("_fh_top", bank=3))
    if not r.until(lambda: r.room() == 84, 9000):
        raise Stuck("he didn't kneel")
    r.until(r.lit, 3000, 50)
    r.run(200)
    r.keep("the name of God")
    name = ["JEHOVA", "IEHOVA", "JEHOVU", "GEHOVA", "JEHOBA", "JEHUVA"][r.variable(116)]
    rows = ("....RGVFJA DRJONES....", "..  OJ H R JME H H  ..", ".I HUX HUNEIH  AT B U.", ".JE ABPE E G KC ETOEX.",
            ".GZD IH QHE DBFU VHKA.", "..     AO  HH E Q J ..", "....O NF LJ  V SRP....")
    path, seen = [[(0, 4)]], {(0, 4)}
    while path[0][-1][0] < 21:
        way = path.pop(0)
        x, y = way[-1]
        for a in (1, 0, -1):
            for b in (0, 1, -1):
                q = x + a, y + b
                if q not in seen and 0 <= q[0] < 22 and 1 <= q[1] <= 7 and rows[q[1] - 1][q[0]] in name + ".":
                    seen.add(q)
                    path.append(way + [q])
    print("   ", name, "".join(rows[y - 1][x] for x, y in path[0]), path[0][1:], flush=True)
    for x, y in path[0][1:]:
        for turn in range(6):
            if (r.variable(100), r.variable(101)) == (x, y):
                break
            r.settle()                          # (the view may still be moving: a wrong stone)
            if r.room() != 84:
                raise Stuck(f"he fell at {x, y}")
            r.tap(120 + 24 * x + 12 - r.left(), 24 * y + 12)
            r.until(lambda: (r.variable(100), r.variable(101)) == (x, y), 400)
        else:
            raise Stuck(f"no jump to {x, y}")
        r.run(60)
    if not r.until(lambda: r.room() == 85, 5000):
        raise Stuck(f"in room {r.room()}, not over the letters")
    r.until(r.lit, 3000, 50)
    r.settle()
    r.keep("a leap of faith")
    if r.ego()[1] != 94:
        raise Stuck(f"at {r.ego()}, he'd fall")
    at = r.objects[880]
    r.tap(at["x"] + at["width"] // 2 - r.left(), at["y"] + at["height"] // 2 + r.byte("_fh_top", bank=3))
    if not r.until(lambda: r.room() == 86, 9000):
        raise Stuck("he didn't get across")
    r.settle(90000)
    r.keep("the last knight")


def grail(r):
    """the cup of a carpenter; his father; and the Grail stays where it belongs"""
    for step in range(12):                      # (on into the chamber, until he speaks)
        if r.until(lambda: any(n == 201 and pc > 250 for n, pc in r.scripts()), 600):
            break
        r.tap_verb("Walk to")
        r.tap(40, 118)
    r.until(lambda: not any(n == 201 for n, _ in r.scripts()), 40000)
    r.settle()
    r.keep("choose")
    cup = 887 + r.variable(253)                 # (the one the diary describes)
    print("   ", r.objects[cup]["name"])
    r.take(cup)
    r.do("Use", cup, 898)
    if not r.until(lambda: r.room() == 82, 30000):
        raise Stuck("he hasn't drunk")
    for scene in range(8):                      # (his father drinks, and is well again)
        if r.until(lambda: any(n == 201 and pc > 1205 for n, pc in r.scripts()), 6000):
            break
        r.keep("his father")
    r.keep("healed")
    grail = lambda: any(v[2] == "Pick up" for v in r.verbs().values())
    r.until(lambda: r.byte("_v3_userput") and grail(), 3000, 4)
    x, y, _ = next(v for v in r.verbs().values() if v[2] == "Pick up")
    while r.owner(873) != INDY:                 # (four seconds, then Elsa has it)
        r.tap(x * 8 + 8, y * 8 + 4, 6)
        r.until(lambda: r.sentence().startswith("Pick up"), 60, 3)
        for click in range(2):
            r.tap(*r.spot(873), 6)
        if r.until(lambda: r.owner(873) == INDY or r.owner(873) == 3 or any(n == 204 for n, _ in r.scripts()), 400, 5) \
                and r.owner(873) != INDY:
            raise Stuck("Elsa has it")
    r.settle()
    r.keep("he has the Grail")
    place = r.find(873)
    r.tap_verb("Give")
    r.tap(*place)
    r.run(40)
    r.person(10)
    r.keep("to the Knight")
    r.until(lambda: r.room() != 82, 60000)
    for _ in range(12):
        r.run(600)
        r.keep("the end")
    if r.room() != 94:
        raise Stuck("not the end")


STAGES = [start, college, students, package, donovan, house, jar, chest, piazza, library, torch, plug, machine, statues, skulls, casket, butler, disguise, chest2, stein, boar, dog, ale, biff, caught, chairs, motorcycle, checkpoints, berlin, biplane, car, trials, grail]


def main():
    game, build = sys.argv[1:3]
    codes = sys.argv[3] if len(sys.argv) > 3 and not sys.argv[3].startswith("--") else None
    first = int(sys.argv[sys.argv.index("--from") + 1]) if "--from" in sys.argv else 0
    place = os.path.join("build", "playtest-indy3")
    os.makedirs(place, exist_ok=True)
    r = make(build, game, codes)
    if first:
        with open(os.path.join(place, f"stage-{first - 1}.sav"), "rb") as f:
            r.restore(pickle.load(f))
    for n, stage in enumerate(STAGES[first:], first):
        r.pictures, clock, at = [], time.time(), r.m.frame
        try:
            stage(r)
            verdict, why = "ok    ", ""
        except (Stuck, RuntimeError, KeyError) as e:
            verdict, why = "FAILED", f"\n       {type(e).__name__}: {e}"
            r.keep(str(e)[:40])
        if r.pictures:
            r.sheet(os.path.join(place, f"stage-{n}.png"))
        print(f"{verdict} {n:2} {stage.__doc__}: room {r.room()}, {(r.m.frame - at) // 60} s of play in "
              f"{time.time() - clock:.0f} s{why}", flush=True)
        if why:
            print("      ", r.ego(), r.left(), r.byte("_v3_userput"), r.scripts(), [v[2] for v in r.verbs().values()])
            return 1
        with open(os.path.join(place, f"stage-{n}.sav"), "wb") as f:
            pickle.dump(r.snapshot(), f)
    return 0


if __name__ == "__main__":
    sys.exit(main())
