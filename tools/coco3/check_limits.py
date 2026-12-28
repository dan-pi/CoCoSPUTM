#!/usr/bin/env python3
# SPUTM-CoCo - SCUMM adventure game engine for the Tandy Color Computer 3
# Copyright (C) 2026 dan-pi and contributors.
#
# SPDX-License-Identifier: GPL-3.0-only

"""Does the game fit the engine? Compares what a SCUMM v4 game's scripts ask for
with the sizes the engine is built with, read from its source: texts that would be
cut, names that would be lost, memory that would run out. Each rule stands for a
fault that playing the games through has found (PLAYTESTING.md).

    check_limits.py GAMEDIR [--pass]

The build runs it for Monkey Island and the Passport. It can't see what depends on
the moment, such as which characters are in a room together.
"""
import argparse
import os
import re
import struct
import subprocess
import sys

import v4data
import v4script

SRC = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "src")


def scripts(game):
    """(name, block, where its instructions start)"""
    for i in range(len(game.index["SC"])):
        b = game.resource("SC", i)
        if b:
            yield f"script {i}", b, 6
    for room in game.picture_rooms():
        r = game.split_room(room)
        for tag, q, m in v4data.blocks(r["core"]):
            b = r["core"][q:q + m]
            if tag in ("EN", "EX"):
                yield f"room {room}'s {tag}", b, 6
            elif tag == "OC":
                verbs = []
                p = 19
                while b[p]:
                    verbs.append(struct.unpack_from("<H", b, p + 1)[0])
                    p += 3
                yield (f"object {struct.unpack_from('<H', b, 6)[0]} in room {room}", b,
                       min(verbs, default=len(b)))
        for k, b in r["scripts"].items():
            yield f"script {k} of room {room}", b, 7


def depth_planes(picture):
    """How many planes of things in front of the actors a room's picture has."""
    if len(picture) < 8:
        return 0
    at, n = 6 + struct.unpack_from("<H", picture, 6)[0], 0
    while at + 2 <= len(picture) and struct.unpack_from("<H", picture, at)[0]:
        n += 1
        at += struct.unpack_from("<H", picture, at)[0]
    return n


def pictures(room, budget, small=256, spare=0x240):
    """The object pictures the loader leaves out for want of room, and pairs it
    would take for the same: as v4_lec_core.h does it."""
    codes = sum(tag == "OC" for tag, q, m in v4data.blocks(room["core"]))
    left = budget - 29 - 4 * codes - len(room["core"]) - len(room["picture"]) - sum(
        map(len, room["scripts"].values()))
    lost, mixed, seen = [], [], {}
    for thing, b in room["images"].items():
        if len(b) <= 10:
            continue
        like = len(b)
        if like >= small:
            for c in b[len(b) // 2:][:32]:
                like = (like * 5 + c) & 0xffff
            if like in seen and seen[like][1][8:] != b[8:]:
                mixed.append((thing, seen[like][0]))
            if like in seen:
                continue
            seen[like] = thing, b
        if len(b) + spare * (len(b) >= small) > left:
            lost.append(thing)
        else:
            left -= len(b)
    return lost, mixed


class Reader(v4script.Script):
    """notes what each string is for: [(command, object or None, text)]"""

    def __init__(self, *a):
        self.texts, self.op, self.at = [], 0, 0
        self.new_verbs, self.verbs_go = set(), False
        super().__init__(*a)

    def one(self):
        op, at = self.op, self.at
        self.op, self.at = self.b[self.p], self.p
        super().one()
        if self.op & 0x7F == 0x7A:
            self.verb()
        if self.op == 0x80:             # (the answers so far are put up together)
            self.texts.append(("break", None, b""))
        self.op, self.at = op, at

    def verb(self):
        """is this one new, or does it go?"""
        end, self.p = self.p, self.at + 1
        self.args(self.op, "b")
        while (sub := self.u8()) != 0xFF:
            if sub & 31 == 9 and not self.op & 0x80:
                self.new_verbs.add(self.b[self.at + 1])
            self.verbs_go |= sub & 31 == 8
            texts = len(self.texts)
            self.args(sub, self.table(sub & 31, v4script.VERB, "verb"))
            del self.texts[texts:]
        self.p = end

    def string(self):
        start = self.p
        super().string()
        low, name = self.op & 0x7F, None
        what = {0x54: "name", 0x7A: "verb", 0x14: "print", 0x58: "print"}.get(low, "other")
        if low == 0x54 and not self.op & 0x80:
            name = struct.unpack_from("<H", self.b, self.at + 1)[0]
        stays = what == "print" and self.op == 0x14 and self.b[self.at + 1] == 254
        self.texts.append(("stays" if stays else what, name, bytes(self.b[start:self.p - 1])))


def shown(text):
    """how long a text gets: a number five digits, a name in it 20"""
    text = re.sub(rb"\xff[\x05-\x07]..", b"n" * 20, text, flags=re.S)
    text = re.sub(rb"\xff\x04..", b"5" * 5, text, flags=re.S)
    return len(re.sub(rb"\xff[\x01-\x03]", b"|", text))


def define(path, name, sampler):
    """A #define's value in the engine's build for this game, by the C
    preprocessor's rules."""
    flags = ["GAME_MM", "SCUMM_V3", "SCUMM_V4", "GAME_MONKEY", "V3_FONTS"]
    flags += ["GAME_PASS"] if sampler else []
    keep, on = [], []
    for line in open(os.path.join(SRC, path), encoding="latin1"):
        m = re.match(r"\s*#\s*(ifdef|ifndef|if|elif|else|endif)\b(.*)", line)
        if m:
            word, rest = m[1], re.sub(r"/\*.*", "", m[2])
            test = re.sub(r"defined\s*\(?\s*(\w+)\s*\)?", lambda d: str(d[1] in flags), rest)
            test = test.replace("&&", " and ").replace("||", " or ").replace("!", " not ")
            if word in ("ifdef", "ifndef"):
                on.append([(rest.split()[0] in flags) == (word == "ifdef"), False])
                on[-1][1] = on[-1][0]
            elif word in ("if", "elif"):
                try:
                    true = bool(eval(test, {"__builtins__": {}}))
                except Exception:              # (something else: taken as not so)
                    true = False
                if word == "if":
                    on.append([true, true])
                else:
                    on[-1][0] = true and not on[-1][1]
                    on[-1][1] = on[-1][1] or true
            elif word == "else":
                on[-1][0] = not on[-1][1]
                on[-1][1] = True
            else:
                on.pop()
            continue
        if all(x[0] for x in on):
            keep.append(line)
    found = re.findall(rf"#\s*define\s+{name}\s+\(?(0x[0-9A-Fa-f]+|\d+)", "".join(keep))
    if not found:
        raise SystemExit(f"check_limits: no {name} in {path}")
    return int(found[-1], 0)


def main():
    ap = argparse.ArgumentParser(description=__doc__,
                                 formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("game_dir")
    ap.add_argument("--pass", dest="sampler", action="store_true", help="the Passport's build")
    a = ap.parse_args()
    game = v4data.Game(a.game_dir)
    size = {n: define(p, n, a.sampler) for n, p in (
        ("V4_ROOM_BUDGET", "platform/coco3/v4_lec_core.h"),
        ("VERB_NAME_MAX", "vm.h"), ("V3_TEXT_MAX", "vm.h"), ("NEW_NAME_LEN", "new_names.h"),
        ("OBJECT_NAME_MAX", "vm.h"), ("V4_NAMES_SIZE", "platform/coco3/memmap.h"),
        ("ARENA_SIZE", "platform/coco3/engine_bank.c"), ("MAX_VERBS", "vm.h"),
        ("KEEP_MAX", "script_v3_font.c"), ("KEEP_CHARS", "script_v3_font.c"))}
    wrong, names, by_script = [], {}, {}

    def limit(what, need, have, where):
        if need > have:
            wrong.append(f"{what}: {need}, and there is room for {have} ({where})")

    new_verbs, verbs_go = set(), False
    for where, block, start in scripts(game):
        verbs = []
        script = Reader(block, start)
        new_verbs |= script.new_verbs
        verbs_go |= script.verbs_go
        for what, thing, text in script.texts + [("break", None, b"")]:
            n = shown(text)
            if what == "verb":
                limit("a verb's or an answer's text", n, size["VERB_NAME_MAX"] - 8, where)
                verbs.append(n)
            elif what == "break":
                if sum(verbs) > sum(by_script.get(where, ())):
                    by_script[where] = verbs
                verbs = []
            elif what == "stays":
                # (the engine takes out the spaces before a line's end)
                n = shown(re.sub(rb" +\xff\x01", b"\xff\x01", text))
                limit("a text that stays", n, size["V3_TEXT_MAX"] - 8, where)
            elif what == "name":
                n = shown(text.split(b"@")[0]) if b"\xff" not in text else shown(text)
                limit("an object's new name", n, min(size["NEW_NAME_LEN"] - 1,
                                                     size["OBJECT_NAME_MAX"] - 8), where)
                names[thing if thing is not None else where] = max(
                    n, names.get(thing if thing is not None else where, 0))
        stay = [shown(t) for what, _, t in script.texts if what == "stays" and t]
        if where.endswith("'s EN") and not a.sampler:    # (the sampler's pages are branches of one)
            limit("texts that stay on a page", len(stay), size["KEEP_MAX"], where)
            limit("the letters on a page", sum(stay), size["KEEP_CHARS"], where)
    for room in game.picture_rooms():   # (V4_PLANE2: plane 2 is kept below a picture of 144 rows)
        r = game.split_room(room)
        rows = [struct.unpack_from("<H", r["core"], q + 8)[0]
                for tag, q, m in v4data.blocks(r["core"]) if tag == "HD"][0]
        limit("depth planes", depth_planes(r["picture"]),
              2 if rows == 144 and not a.sampler else 1, f"room {room}, {rows} rows high")
        lost, mixed = pictures(r, size["V4_ROOM_BUDGET"])
        limit("object pictures taken for another", len(mixed), 0, f"room {room}: {mixed}")
        if lost:                        # (known: a warning, not an error)
            print(f"check_limits: room {room} is too large: no picture for {len(lost)} "
                  f"of its {len(r['images'])} objects ({', '.join(map(str, lost))})")
    if not verbs_go:                    # (else how many there are at once depends)
        limit("verbs", len(new_verbs), size["MAX_VERBS"] - 1, "slot 0 isn't used")
    limit("all new names together", sum(n + 3 for n in names.values()) + 2,
          size["V4_NAMES_SIZE"], f"{len(names)} objects")
    # the small heap: the answers put up together (or the most a choice among them
    # can be: 8), each with 3 bytes to spare, beside the verbs and the scripts'
    # strings (about 750 bytes, measured in the full game)
    where, most = max(((w, sum(n + 3 for n in sorted(v)[-8:])) for w, v in by_script.items()),
                      key=lambda x: x[1])
    limit("the longest answers together", most + 750, size["ARENA_SIZE"], where)
    if wrong:
        for line in dict.fromkeys(wrong):
            print("check_limits: " + line)
        sys.exit(f"check_limits: {len(set(wrong))} place(s) where the game is too large for the engine")
    print(f"check_limits: the game fits ({len(names)} renamed objects; answers up to "
          f"{max(max(v) for v in by_script.values())} letters, {most} bytes of them at once)")


if __name__ == "__main__":
    main()
