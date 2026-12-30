# CoCoSPUTM - SCUMM adventure game engine for the Tandy Color Computer 3
# Copyright (C) 2026 dan-pi and contributors.
#
# SPDX-License-Identifier: GPL-3.0-only

"""The hands and eyes of a robot that plays the older games, Maniac Mansion and Zak
McKracken (PLAYTESTING.md). maniac.py and zak.py say what it should do with them."""
import glob
import os
import struct
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.dirname(HERE))

V_EGO, V_CAMERA, V_MESSAGE, V_ROOM, V_CURSOR = 0, 2, 3, 4, 21
V_VERB, V_NOUN1, V_NOUN2 = 26, 27, 28           # the sentence line, as numbers
ROOM = 15                                       # the owner of what nobody has
SCRIPTS, NAME_LEN, MAX_VERBS, TOP = 20, 16, 22, 16


class Stuck(Exception):
    """The game didn't do what the walkthrough expects."""


class Left(Stuck):
    """on the way to a thing the way led through a door."""


def again(step):
    """a scene somewhere else may come between at any time: then once more, from the start"""
    def tried(self, *args, **options):
        for turn in range(3):
            began = self.room(), self.scenes
            try:
                return step(self, *args, **options)
            except Left:
                raise
            except Stuck:
                if turn == 2 or self.free() and (self.room(), self.scenes) == began and step.__name__ != "do":
                    raise
                self.settle()
    return tried


def objects_of(folder):
    """{number: where it is, and its name} out of the room files that gameconv.py wrote"""
    out = {}
    for room in range(1, 60):
        path = next((p for p in glob.glob(f"{folder}/rooms/*") + glob.glob(f"{folder}/*")
                     if os.path.basename(p).lower() == f"{room:02d}.lfl"), None)
        if not path:
            continue
        data = open(path, "rb").read()
        word = lambda at: struct.unpack_from("<H", data, at)[0]
        for i in range(data[20]):
            at = word(28 + 2 * data[20] + 2 * i)
            h = data[at:at + 15]
            name = data[at + h[14]:data.index(b"\0", at + h[14])]
            out[h[4] | h[5] << 8] = dict(
                room=room, x=h[7] * 8, y=(h[8] & 127) * 8, width=h[9] * 8, height=h[13] & 0xF8,
                walk=(h[11] * 8, (h[12] & 31) * 8), parent=h[10],
                name=bytes(b & 127 for b in name).decode().strip("@"))
    return out


def make(game, build, folder, verbs, **hardware):
    os.environ["GAME"], os.environ["SPUTM_BUILD"] = game, build
    import fastsim
    disks = sorted(d for d in glob.glob(os.path.join(build, "m5", game, "*.DSK")) if "SAVE" not in d)
    mm = game == "mm"
    actors = 25 if mm else 13
    slots = 780 + 512 + 2 + (1 + SCRIPTS if mm else 0)

    class Robot(fastsim.FastEngine):
        def __init__(self):
            super().__init__(disks, **hardware)
            self.pictures, self.objects, self.scenes = [], objects_of(folder), 0

        # -- what there is to see ------------------------------------------
        def vm(self, off):
            return self.m.ram[self.at("_vm_state", off=off)]

        def room(self):
            return self.variable(V_ROOM)

        def ego(self):
            return self.variable(V_EGO)

        def actor(self, who, what):
            """costume, talk color, room, local number, x, y of somebody"""
            skip = actors * ((2 if mm else 1) + NAME_LEN)
            return self.byte("_actors", skip + who + actors * ("costume", "color", "room", "local", "x", "y").index(what))

        def place(self, who=None):
            who = self.ego() if who is None else who
            return self.actor(who, "x") * 8, self.actor(who, "y") * 2

        def left(self):
            return (self.byte("_camera_x") << 8 | self.byte("_camera_x", 1)) * 8 - 160

        def owner(self, thing):
            return self.vm(thing) & 15

        def on(self, thing):
            return self.vm(thing) >> 7

        def locked(self, thing):
            return self.vm(thing) >> 6 & 1

        def scripts(self):
            """(number, where it is) of what runs; an object's script has its number + 1000"""
            out = []
            for k in range(SCRIPTS):
                b = lambda n: self.vm(slots + n * SCRIPTS + k)
                if b(2) & 7:
                    t, pc = (4, 5) if mm else (3, 4)
                    at = slots + pc * SCRIPTS + 2 * k
                    thing = not b(t) & 1
                    out.append((b(0) + (b(1) << 8) + 1000 * thing, (self.vm(at) << 8 | self.vm(at + 1)) - 4))
            return out

        def free(self):
            state = self.variable(V_CURSOR)
            return (state == 1 or state == 3 and self.ego() > 4) and not self.variable(V_MESSAGE)

        def sentence(self):
            return tuple(map(self.variable, (V_VERB, V_NOUN1, V_NOUN2)))

        def text_row(self, row):
            at = self.at("_text_chr", bank=3, off=(row if row < 2 else row - 16) * 40)
            return bytes(self.m.ram[at:at + 40]).decode("ascii", "replace").strip()

        def dialog(self):
            return " ".join(line for line in (self.text_row(0), self.text_row(1)) if line)

        def lit(self):
            return sum(self.picture().crop((0, TOP, 320, TOP + 128)).convert("L").histogram()[1:]) > 600

        def pockets(self):
            """[number of the thing in each of the four places shown], 0 where there is none"""
            base = slots + (5 if mm else 4) * SCRIPTS + 2 * SCRIPTS + 4 * SCRIPTS + 7 + 7 * MAX_VERBS + 128 + 1
            out = []
            for k in range(min(self.byte("_inv_ui_entries"), 4)):
                at = base + 2 * self.byte("_inv_ui_entries", 2 + k)
                at = 0x35 * 0x2000 + ((self.vm(at) << 8 | self.vm(at + 1)) - 0x8000)
                out.append(self.m.ram[at + 4] | self.m.ram[at + 5] << 8)
            return out + [0] * (4 - len(out))

        # -- waiting -------------------------------------------------------
        def run(self, frames):
            super().run(frames)
            self.scenes += self.variable(V_CURSOR) > 100

        def until(self, what, frames, step=10):
            for _ in range(0, frames, step):
                self.run(step)
                if what():
                    return True
            return False

        def settle(self, frames=30000, still=5):
            """until there is something to do, and the one that is played stands still
            (some never stop talking: Green Tentacle, until he is fed)"""
            count, was, talk, dark = 0, None, 0, 0
            for _ in range(0, frames, 20):
                self.run(20)
                now = self.place(), self.room(), self.left(), self.ego()
                talk = talk + 1 if self.variable(V_MESSAGE) else 0
                ready = (self.free() or talk > 40 and self.variable(V_CURSOR) == 1) and self.room() and not any(n == 2 for n, _ in self.scripts()) \
                    and not self.byte("_sentence_stack")
                count = count + 1 if ready and now == was else 0
                was = now
                if count >= still:
                    if self.lit():
                        return
                    dark += 1                    # (still being read from disk: or no light here)
                    if dark > 6:
                        return
                    count = 0
            raise Stuck(f"nobody gets to act: room {self.room()} {self.scripts()}")

        # -- doing ---------------------------------------------------------
        def tap(self, x, y, frames=30):
            self.cursor(x, y)
            self.run(12)
            self.cursor(x, y)
            self.m.buttons = 1
            self.run(6)
            self.m.buttons = 0
            self.run(frames)

        def tap_verb(self, word):
            number, x, y = verbs[word]
            for _ in range(5):
                self.tap(x * 8 + 12, y * 8 + 4)
                if self.until(lambda: self.variable(V_VERB) == number, 60, 5):
                    return
            raise Stuck(f"{word}: the verb isn't taken: {self.sentence()}")

        def name(self, noun, thing, where):
            """click until the sentence has it"""
            for _ in range(5):
                self.tap(*where(), frames=2)
                if self.until(lambda: self.variable(noun) == thing, 60, 5):
                    return
            raise Stuck(f"{thing} doesn't come into the sentence: {self.sentence()}")

        moved = {}                      # thing: {"x":, "y":}, of what a script has drawn elsewhere

        def spot(self, thing, across=.5, down=.5):
            o = dict(self.objects[thing], **self.moved.get(thing, {}))
            return int(o["x"] + o["width"] * across) - self.left(), int(o["y"] + o["height"] * down) + TOP

        @again
        def near(self, thing):
            here = self.room()
            for turn in range(14):
                if self.room() != here:
                    raise Left(f"in room {self.room()}, on the way to {thing}")
                x = self.spot(thing)[0]
                if 4 <= x <= 315:
                    return
                self.tap_verb("Walk to")
                y = (dict(self.objects[thing], **self.moved.get(thing, {}))["walk"][1], self.place()[1], 124, 110, 100)[turn % 5]
                self.tap(314 if x > 310 else 5, min(max(y, 20), 124) + TOP)
                self.until(lambda: 4 <= self.spot(thing)[0] <= 315, 500)
                self.settle(6000)
            raise Stuck(f"can't get near {thing} {self.objects[thing]['name']}")

        @again
        def find(self, thing):
            """where to click for it: "What is" names what is under the pointer"""
            if self.owner(thing) == ROOM or self.objects[thing]["room"] == self.room() and \
                    self.owner(thing) != self.ego():
                self.near(thing)
                self.tap_verb("What is")
                self.until(lambda: self.variable(V_NOUN1) != thing, 60, 5)     # (from before)
                for a, d in [(.5, .5)] + [(a, d) for d in (.5, .25, .75, .1, .9) for a in (.5, .25, .75, .1, .9)]:
                    x, y = self.spot(thing, a, d)
                    if not 1 <= x <= 318:
                        continue
                    self.cursor(x, y)
                    if self.until(lambda: self.variable(V_NOUN1) == thing, 60, 5):
                        return x, y
                raise Stuck(f"{thing} {self.objects[thing]['name']} isn't under the pointer")
            for turn in range(40):               # (in the pockets: four at a time, and arrows)
                if thing in self.pockets():
                    k = self.pockets().index(thing)
                    return (40, 220)[k & 1], (180, 188)[k >> 1]
                self.tap(160, 188 if turn < 20 else 180)
            raise Stuck(f"{thing} {self.objects[thing]['name']} isn't in the pockets of {self.ego()}")

        @again
        def do(self, word, *things, wait=True, to=None, check=True, expect=None):
            """a verb and a thing or two; `to`: somebody to give it to"""
            if to is not None:
                self.meet(to)
            # (what was named last goes into the next sentence: so the first thing last)
            places = [self.find(t) for t in reversed(things)][::-1]
            self.tap_verb(word)
            nouns = list(things)
            if to is not None:
                x, y = self.place(to)
                nouns.append(to)
                places.append((x - self.left() + 4, y - 24 + TOP))
            tapped = False
            for t, at, noun in zip(nouns, places, (V_NOUN1, V_NOUN2)):
                for _ in range(4):               # (the first click names it, one more does it)
                    if t != to and self.owner(t) == self.ego():
                        at = places[nouns.index(t)] = self.find(t)      # (others may show by now)
                    if self.variable(noun) == t or tapped and self.variable(V_VERB) != verbs[word][0]:
                        break                        # (or it is being done already)
                    self.tap(*at)
                    tapped = True
                else:
                    raise Stuck(f"{word} {t}: it isn't taken: {self.sentence()}")
            for _ in range(4 if word != "Walk to" else 1):
                if self.variable(V_VERB) != verbs[word][0]:
                    break
                if to is not None:                   # (he walks about)
                    x, y = self.place(to)
                    places[-1] = x - self.left() + 4, y - 24 + TOP
                self.tap(*places[-1], frames=5)
                self.until(lambda: self.variable(V_VERB) != verbs[word][0], 40, 5)
            if expect is not None:
                want = (expect,) if isinstance(expect, str) else tuple(expect)
                seen = ""
                def saw():
                    nonlocal seen
                    d = self.dialog()
                    if d:
                        seen = d
                    return any(w.lower() in d.lower() for w in want)
                if not self.until(saw, 3000, 5):
                    raise Stuck(f"{word} {things}: expected {expect!r}, got {seen!r}")
            if wait:
                self.run(40)
                self.settle()
                done = {"Open": lambda: self.on(things[0]), "Close": lambda: not self.on(things[0]),
                        "Fix": lambda: self.on(things[0]),
                        "Unlock": lambda: not self.locked(things[0])}.get(word)
                if check and done and not done():          # (a scene came just then)
                    raise Stuck(f"{word} {things}: it isn't done")
            self.keep(f"{word} {' '.join(self.objects[t]['name'] for t in things)}")

        def meet(self, who):
            """walk until somebody is in view"""
            for _ in range(8):
                x = self.place(who)[0] - self.left()
                if self.actor(who, "room") != self.room():
                    raise Stuck(f"{who} isn't here")
                if 16 <= x <= 300:
                    return
                self.tap_verb("Walk to")
                self.tap(5 if x < 16 else 314, self.place()[1] + TOP)
                self.settle()

        def take(self, *things):
            for t in things:
                for _ in range(4):
                    self.do("Pick up", t)
                    if self.owner(t) == self.ego():
                        break
                else:
                    raise Stuck(f"can't take {t} {self.objects[t]['name']}")

        @again
        def go(self, thing, room, opened=None):
            """through a door (which is opened first), until in that room"""
            if opened is None:
                opened = self.objects[thing]["name"].endswith("door")
            for turn in range(6):
                if self.room() == room:          # (he was already on his way when a scene came)
                    break
                if opened and not self.on(thing):
                    self.do("Open", thing)
                here = self.room()
                try:
                    place = self.find(thing)
                except Left:
                    continue
                left = self.left()
                self.tap_verb("Walk to")
                if self.left() != left:              # (the picture moved on)
                    continue
                self.tap(*place)
                self.until(lambda: self.room() != here, 1500)
                self.settle()                    # (a scene elsewhere may come between)
                if self.room() == room:
                    break
            self.run(60)
            self.keep(f"by {self.objects[thing]['name']}")
            if self.room() != room:
                raise Stuck(f"in room {self.room()}, not {room}")

        def go_through(self, thing, there):
            """by a door that leads to another part of the same room, until there()"""
            for _ in range(5):
                self.do("Walk to", thing, wait=False)
                if self.until(there, 1500):          # (a script can wait for its sound first)
                    return
            raise Stuck(f"he doesn't get past {thing}")

        def walk(self, x, y):
            """to a place in the room"""
            self.tap_verb("Walk to")
            self.tap(x - self.left(), y + TOP)
            self.settle()

        # -- pictures --------------------------------------------------------
        def keep(self, text=""):
            self.pictures.append((f"{self.m.frame}: {self.ego()} in {self.room()} {text}", self.picture()))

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


def play(r, stages, where, first=0, last=None):
    """each stage from the one before it, whose state is kept in a file (good for this build only)"""
    import pickle
    os.makedirs(where, exist_ok=True)
    save = lambda n: os.path.join(where, f"stage-{n}.sav")
    if first:
        r.restore(pickle.load(open(save(first - 1), "rb")))
    for n, stage in enumerate(stages):
        if n < first or last is not None and n > last:
            continue
        r.pictures, began, stuck = [], r.m.frame, None
        try:
            stage(r)
        except (Stuck, RuntimeError) as e:
            stuck = e
            r.keep("STUCK")
        if r.pictures: r.sheet(os.path.join(where, f"stage-{n}.png"))
        print(f"stage {n:2d} {'STUCK: ' + str(stuck) if stuck else 'ok'}  {(r.m.frame - began) / 60:.0f} s  "
              f"{(stage.__doc__ or stage.__name__).strip()}", flush=True)
        if stuck:
            return False
        pickle.dump(r.snapshot(), open(save(n), "wb"))
    return True
