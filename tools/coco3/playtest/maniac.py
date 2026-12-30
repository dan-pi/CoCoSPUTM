#!/usr/bin/env python3
# CoCoSPUTM - SCUMM adventure game engine for the Tandy Color Computer 3
# Copyright (C) 2026 dan-pi and contributors.
#
# SPDX-License-Identifier: GPL-3.0-only

"""Maniac Mansion, played by a robot with Dave, Bernard and Razor (PLAYTESTING.md).

    python3 tools/coco3/playtest/maniac.py /path/to/mm build/mm [--from N] [--to N]
"""
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from scumm2 import V_CURSOR, Stuck, make, play  # noqa: E402

VERBS = {"Push": (9, 0, 19), "Pull": (10, 0, 20), "Give": (3, 0, 21), "Open": (1, 7, 19), "Close": (2, 7, 20),
         "Read": (12, 7, 21), "Walk to": (13, 15, 19), "Pick up": (14, 15, 20), "What is": (15, 15, 21),
         "Unlock": (8, 24, 19), "New kid": (7, 24, 20), "Use": (11, 24, 21), "Turn on": (4, 32, 19),
         "Turn off": (5, 32, 20), "Fix": (6, 32, 21)}
KIDS = {"Dave": 20, "Bernard": 21, "Razor": 22}
V_PAD = 69


def start(r):
    """from switching on, Bernard and Razor picked, to the gate"""
    r.run(1500)
    for x in 238, 200:
        r.tap(x, 125, 120)
    r.tap(290, 76)
    if not r.until(lambda: r.room() == 44 and r.free(), 20000, 50):
        raise Stuck("not at the gate")
    r.settle()
    r.keep("the gate")


def key(r):
    """the key under the door mat, and into the hall"""
    r.go(258, 1)
    r.do("Pick up", 54, expect="leave it here")
    r.do("Open", 61, check=False, expect="locked")
    r.do("Pull", 54)
    r.take(55)
    r.do("Unlock", 61, 55)
    r.go(61, 10)


def kid(r, name):
    """play somebody else"""
    n = KIDS[name] - 20
    r.settle()
    was = r.ego()
    if was == r.variable(47 + n):
        return
    r.tap(24 * 8 + 12, 20 * 8 + 4, 60)
    r.tap(n * 104 + 52, 164, 60)
    if not r.until(lambda: r.ego() != was and r.free(), 3000):
        raise Stuck(f"still {was}")
    r.settle()
    r.keep(name)


def code(r, first, pad=0):
    """the four numbers (variables from `first` on) on a keypad"""
    if not r.until(lambda: r.room() == 43 and r.variable(V_PAD) == 1, 1500):
        raise Stuck("no keypad")
    keys = [520 + k for k in range(16)] if pad else [300] + list(range(429, 438))
    at = lambda: dict(r.scripts()).get(44, 999)     # (script 44 waits for one after the other)
    r.until(lambda: 0x6B <= at() < 0x7A, 1500)      # (the first: the room may take a while to load)
    r.run(30)
    for n in range(4):
        for turn in range(6):
            r.tap(*r.spot(keys[r.variable(first + n)]), 20)
            if r.until(lambda: at() >= (0x7A, 0x8E, 0xA2, 0xB6)[n] or r.variable(V_CURSOR) == 1, 200):
                break
        r.run(30)
        r.keep(f"key {r.variable(first + n)}")
    r.until(lambda: r.room() != 43 and r.free(), 3000)


def fruit(r):
    """wax fruit, for somebody hungry, and paint remover"""
    r.go(230, 11)
    r.go(180, 14, True)
    r.take(198, 200)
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
    r.take(84)
    r.go(81, 10)
    r.go(230, 11)
    steel(r, 182)
    r.go(182, 13)
    r.go(194, 12)
    r.do("Give", 198, to=GREEN)
    r.do("Give", 130, to=GREEN)
    r.go(457, 38)


def radio(r):
    """Bernard mends the radio upstairs, and fetches Green Tentacle's yellow key for Dave"""
    kid(r, "Bernard")
    upstairs(r)
    r.go(460, 21, True)
    r.do("Use", 73, 398)
    if r.owner(73) == r.ego():
        raise Stuck("the tube isn't in the radio")
    r.do("Read", 397)
    r.go(235, 20)
    r.take(215)
    r.go(213, 21)
    r.go(465, 38)
    r.go(463, 25)               # (in the hall Nurse Edna would catch him)
    r.do("Give", 215, to=DAVE)


def strong(r):
    """Dave gets strong on Ted's machine"""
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
    """Razor climbs down for the glowing key and the radio's batteries, and out; Dave lets the
    water back in"""
    kid(r, "Razor")
    r.go(172, 2)
    r.take(141, 142)
    r.do("Open", 142)
    r.go(171, 6)
    kid(r, "Dave")
    r.do("Close", 66)


def garage(r):
    """Dave comes round to the pool, gets the batteries, lifts the garage door and opens the
    car's trunk: there are the tools"""
    r.go(234, 1)
    for door, room in (61, 10), (68, 7), (82, 37), (98, 36), (125, 6):
        r.go(door, room)
    kid(r, "Razor")
    r.do("Give", 167, to=DAVE)
    kid(r, "Dave")
    r.do("Use", 167, 84)
    r.go(138, 16, True)
    r.do("Open", 144, wait=False)
    r.run(300)
    r.settle()
    r.do("Unlock", 151, 215)
    r.take(152)
    r.go(143, 6)


def card(r):
    """the postman rings, and while Weird Ed goes down for his package, Bernard takes his card key,
    and with it he is put into the dungeon"""
    if not r.until(lambda: r.actor(ED, "room") == 13, 40000):
        raise Stuck("Ed doesn't come")
    kid(r, "Bernard")
    r.go(109, 38)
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


def wires(r):
    """Dave takes the paint off the hidden door to the attic. Razor leans on the loose brick, so
    Bernard gets out into the cellar and shuts the power off; Dave mends the wires, and it is
    on again"""
    kid(r, "Dave")
    for door, room in (137, 36), (124, 37), (95, 7), (81, 10):
        r.go(door, room)
    upstairs(r)
    r.go(464, 27)
    r.do("Use", 200, 101)
    r.go(102, 15)
    r.do("Turn on", 84)
    r.walk(72, 112)
    kid(r, "Bernard")
    r.walk(488, 104)
    for turn in range(5):                       # (it is open for three seconds)
        kid(r, "Razor")
        r.do("Push", 453, wait=False)
        if not r.until(lambda: r.on(159), 1500, 2):
            raise Stuck("the brick does nothing")
        r.tap(24 * 8 + 12, 20 * 8 + 4, 12)
        r.tap(104 + 52, 164, 4)
        r.until(lambda: r.ego() != RAZOR, 60, 2)
        r.tap(15 * 8 + 12, 19 * 8 + 4, 4)       # Walk to
        r.tap(*r.spot(159), 4)
        if r.until(lambda: r.room() == 8, 400):
            break
    r.settle()
    r.keep("in the cellar")
    r.do("Turn on", 335)
    r.do("Open", 156)
    r.do("Turn off", 157)
    kid(r, "Dave")
    r.do("Fix", 225, 152)
    if not r.on(225):
        raise Stuck("the wires aren't mended")
    kid(r, "Bernard")
    r.do("Turn on", 157)


def cell(r):
    """Dr. Fred plays Meteor Mess at night, and his score is the code. Razor opens the dungeon's
    two padlocks and the door to the lab"""
    kid(r, "Dave")
    r.go(223, 27)
    if not r.until(lambda: r.variable(59) < 10, 60000, 50):
        raise Stuck("Dr. Fred doesn't play")
    kid(r, "Razor")
    r.do("Unlock", 161, 141, check=False)
    r.do("Unlock", 162, 141, check=False)
    r.do("Open", 160)
    r.do("Open", 163, wait=False)
    code(r, 59)
    if not r.until(lambda: r.on(163), 1500):
        raise Stuck("the inner door is shut")


def police(r):
    """Dave calls the Meteor Police on the radio, and they come for the meteor"""
    kid(r, "Dave")
    r.go(99, 38)
    r.go(460, 21, True)
    r.do("Turn on", 399)
    r.do("Use", 399, wait=False)
    code(r, 77)
    if not r.until(lambda: r.variable(162) == 3, 60000, 50):
        raise Stuck("nobody comes for the meteor")
    r.settle()


def lab(r):
    """a badge is left in the dungeon. Razor shows it to Purple Tentacle, and goes on to where
    Dr. Fred has Sandy, by the card key to the meteor's room, and throws the switch"""
    kid(r, "Razor")
    r.take(214)
    r.go(163, 31)
    badge = r.find(214)
    r.tap(15 * 8 + 12, 19 * 8 + 4, 4)           # (a few steps in he sees her, and comes)
    r.tap(230, 128, 4)
    r.until(lambda: r.place(PURPLE)[0] - r.left() < 300, 1500, 2)
    r.tap(0 * 8 + 12, 21 * 8 + 4, 4)            # Give
    r.tap(*badge, 4)
    for turn in range(8):
        x, y = r.place(PURPLE)
        r.tap(x - r.left() + 4, y - 8, 4)
        if any(n == 157 for n, _ in r.scripts()):
            break
    r.keep("the badge")
    if not r.until(lambda: r.variable(151) == 1, 6000):
        raise Stuck("he isn't impressed")
    r.settle()
    r.go(168, 30)
    r.do("Unlock", 255, 104)
    r.go(255, 51)
    r.do("Push", 176, wait=False)
    if not r.until(lambda: any(n == 63 for n, _ in r.scripts()), 20000):
        raise Stuck("Sandy isn't free")


def end(r):
    """in front of the house: the game is won"""
    said = lambda: bytes(r.byte("_message_buffer", k) for k in range(60))
    for _ in range(40):
        r.run(150)
        r.keep()
        if b"Congratulations" in said():
            break
    if not r.until(lambda: b"play again" in said(), 3000):
        raise Stuck(f"not the end: {said()}")
    r.keep()


PURPLE = 13
ED, GREEN, RAZOR, DAVE = 11, 14, 2, 3    # (their numbers among the people)
STAGES = [start, key, fruit, drinks, tube, silver, alarm, strong, radio, card, drain, pool, garage, caught,
          wires, cell, police, lab, end]


def main():
    args = sys.argv[1:]
    option = lambda name: int(args[args.index(name) + 1]) if name in args else None
    r = make("mm", args[1], args[0], VERBS)
    if not play(r, STAGES, "build/playtest-mm", option("--from") or 0, option("--to")):
        sys.exit(1)


if __name__ == "__main__":
    main()
