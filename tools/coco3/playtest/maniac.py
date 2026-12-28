#!/usr/bin/env python3
# SPUTM-CoCo - SCUMM adventure game engine for the Tandy Color Computer 3
# Copyright (C) 2026 dan-pi and contributors.
#
# SPDX-License-Identifier: GPL-3.0-only

"""Maniac Mansion, played by a robot with Dave, Bernard and Razor (PLAYTESTING.md).

    python3 tools/coco3/playtest/maniac.py /path/to/mm build/mm [--from N] [--to N]
"""
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from scumm2 import Stuck, make, play  # noqa: E402

VERBS = {"Push": (9, 0, 19), "Pull": (10, 0, 20), "Give": (3, 0, 21), "Open": (1, 7, 19), "Close": (2, 7, 20),
         "Read": (12, 7, 21), "Walk to": (13, 15, 19), "Pick up": (14, 15, 20), "What is": (15, 15, 21),
         "Unlock": (8, 24, 19), "New kid": (7, 24, 20), "Use": (11, 24, 21), "Turn on": (4, 32, 19),
         "Turn off": (5, 32, 20), "Fix": (6, 32, 21)}
KIDS = {"Dave": 20, "Bernard": 21, "Razor": 22}
V_PAD = 69


def start(r):
    """from switching on, Bernard and Razor picked, to the gate"""
    r.run(1500)
    for x in 200, 238:
        r.tap(x, 125, 120)
    r.tap(290, 76)
    if not r.until(lambda: r.room() == 44 and r.free(), 20000, 50):
        raise Stuck("not at the gate")
    r.settle()
    r.keep("the gate")


def key(r):
    """the key under the door mat, and into the hall"""
    r.go(258, 1)
    r.do("Pull", 54)
    r.take(55)
    r.do("Unlock", 61, 55)
    r.go(61, 10)


def kid(r, name):
    """play somebody else"""
    n = KIDS[name]
    r.settle()
    was = r.ego()
    r.tap(24 * 8 + 12, 20 * 8 + 4)
    r.run(30)
    r.tap((n - 20) * 104 + 52, 164, 60)
    if not r.until(lambda: r.ego() != was and r.free(), 3000):
        raise Stuck(f"still {was}")
    r.settle()
    r.keep(name)


def code(r, first, pad=0):
    """the four numbers (variables from `first` on) on a keypad"""
    if not r.until(lambda: r.room() == 43 and r.variable(V_PAD) == 1, 1500):
        raise Stuck("no keypad")
    r.run(100)
    keys = [520 + k for k in range(16)] if pad else [300] + list(range(429, 438))
    at = lambda: dict(r.scripts()).get(44, 999)     # (script 44 waits for one after the other)
    for n in range(4):
        for turn in range(6):
            r.tap(*r.spot(keys[r.variable(first + n)]), 20)
            if r.until(lambda: at() >= (0x7A, 0x8E, 0xA2, 0xB6)[n], 200):
                break
        r.run(30)
        r.keep(f"key {r.variable(first + n)}")
    r.until(lambda: r.room() != 43 and r.free(), 3000)


def fruit(r):
    """wax fruit, for somebody hungry"""
    r.go(230, 11)
    r.go(180, 14, True)
    r.take(198)
    r.go(197, 11)
    r.go(179, 10)


def drinks(r):
    """when Nurse Edna has left the kitchen: the drinks in the pantry"""
    if any(n == 152 for n, _ in r.scripts()):
        r.until(lambda: not any(n == 152 for n, _ in r.scripts()), 30000, 60)
    r.settle()
    r.go(68, 7, True)
    r.go(82, 37, True)
    r.go(98, 36, True)
    r.take(130)
    r.take(132)


def tube(r):
    """Bernard comes in, and takes the tube out of the old radio in the living room"""
    kid(r, "Bernard")
    r.go(258, 1)
    r.go(61, 10, True)
    r.go(70, 3, True)
    r.do("Open", 72)
    r.take(73)
    r.go(71, 10)


def silver(r):
    """Bernard leans on the gargoyle, so Razor can fetch the silver key from the cellar; she waits
    by the pool (in the hall somebody would catch her)"""
    r.do("Push", 351)
    kid(r, "Razor")
    r.go(258, 1)
    r.go(61, 10)
    r.go(69, 8)
    r.do("Turn on", 335)
    r.take(158)
    r.go(154, 10)
    r.go(68, 7, True)
    r.go(82, 37, True)
    r.go(98, 36, True)
    r.do("Unlock", 125, 158)
    r.go(125, 6, True)


def alarm(r):
    """Dave opens the steel door by the code from the manual, and feeds Green Tentacle"""
    kid(r, "Dave")
    r.go(124, 37)
    r.go(95, 7)
    r.go(81, 10)
    r.go(230, 11)
    steel(r, 182)
    r.go(182, 13)
    r.go(194, 12)
    r.do("Give", 198, to=GREEN)
    r.do("Give", 130, to=GREEN)
    r.go(457, 38)


def radio(r):
    """Bernard mends the radio in the room behind the hall upstairs; Razor goes to the front door"""
    kid(r, "Bernard")
    upstairs(r)
    r.go(460, 21, True)
    r.do("Use", 73, 398)
    if r.owner(73) == r.ego():
        raise Stuck("the tube isn't in the radio")
    r.do("Read", 397)           # (and stays there: in the hall Nurse Edna would catch him)


def strong(r):
    """Dave gets strong on Ted's machine"""
    kid(r, "Dave")
    r.go(463, 25, True)
    r.do("Use", 111)


def steel(r, door):
    """the security door, if it is shut (Ed shuts it behind him)"""
    if not r.on(door):
        r.do("Open", door, wait=False)
        code(r, 63, pad=1)
        if not r.until(lambda: r.on(door), 1500):
            raise Stuck("the steel door stays shut")
        r.settle()


def upstairs(r):
    r.go(230, 11)
    steel(r, 182)
    r.go(182, 13)
    r.go(194, 12)
    r.go(457, 38)


def downstairs(r):
    r.go(229, 12)
    r.go(456, 13)
    steel(r, 193)
    r.go(193, 11)
    r.go(179, 10)


def drain(r):
    """Dave goes out, under the bushes, and through the grating to the pool's valve"""
    kid(r, "Dave")
    if not r.until(lambda: r.actor(ED, "room") == 26 and not r.on(462), 30000):
        raise Stuck("Ed doesn't go home")
    r.go(109, 38)
    downstairs(r)
    r.go(67, 1)
    r.do("Open", 52)
    r.do("Open", 53)
    r.go(53, 29)
    r.do("Open", 66)


def pool(r):
    """Razor climbs down for the glowing key, and out; Dave lets the water back in"""
    kid(r, "Razor")
    r.go(172, 2)
    r.take(141)
    r.go(171, 6)
    kid(r, "Dave")
    r.do("Close", 66)


def card(r):
    """the postman rings, and while Weird Ed goes down for his package, Bernard takes his card key,
    and with it he is put into the dungeon"""
    if not r.until(lambda: r.actor(ED, "room") == 13, 40000):
        raise Stuck("Ed doesn't come")
    kid(r, "Bernard")
    r.go(465, 38, True)
    r.go(462, 26, True)
    r.take(34, 104)             # (it lies under the hamster)
    r.go(39, 38)
    if not r.until(lambda: r.room() == 4, 30000):       # (Ed is back soon, and not pleased)
        raise Stuck("Ed doesn't catch him")
    r.settle()


def caught(r):
    """Razor comes up and lets Nurse Edna catch her too, with the glowing key"""
    kid(r, "Razor")
    for door, room in (137, 36), (124, 37), (95, 7), (81, 10):
        r.go(door, room, True)
    upstairs(r)
    r.do("Open", 461)
    r.tap_verb("Walk to")
    r.tap(*r.spot(461))
    if not r.until(lambda: r.room() == 4, 20000):
        raise Stuck("Edna doesn't catch her")
    r.settle()
    kid(r, "Bernard")
    r.do("Give", 104, to=RAZOR)
    if r.owner(104) != RAZOR:
        raise Stuck("she hasn't got the card key")
    kid(r, "Razor")


def cell(r):
    """the dungeon's two padlocks and the code: both doors to the lab are open"""
    r.do("Unlock", 161, 141)
    r.do("Unlock", 162, 141)
    r.do("Open", 160)
    r.do("Open", 163, wait=False)
    code(r, 59)
    r.settle()
    if not r.on(163):
        raise Stuck("the inner door is shut")


def police(r):
    """Dave calls the Meteor Police on the radio, and they come for the meteor"""
    kid(r, "Dave")
    r.go(234, 1)
    r.go(61, 10, True)
    upstairs(r)
    r.go(460, 21, True)
    r.do("Turn on", 399)
    r.do("Use", 399, wait=False)
    code(r, 77)
    if not r.until(lambda: r.variable(162) == 3, 60000, 50):
        raise Stuck("nobody comes for the meteor")
    r.settle()


ED, GREEN, RAZOR = 11, 14, 2    # (their numbers among the people)
STAGES = [start, key, fruit, drinks, tube, silver, alarm, radio, strong, card, drain, pool, caught, cell,
          police]


def main():
    args = sys.argv[1:]
    option = lambda name: int(args[args.index(name) + 1]) if name in args else None
    r = make("mm", args[1], args[0], VERBS)
    if not play(r, STAGES, "build/playtest-mm", option("--from") or 0, option("--to")):
        sys.exit(1)


if __name__ == "__main__":
    main()
