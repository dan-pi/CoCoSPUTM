#!/usr/bin/env python3
# CoCoSPUTM - SCUMM adventure game engine for the Tandy Color Computer 3
# Copyright (C) 2026 dan-pi and contributors.
#
# SPDX-License-Identifier: GPL-3.0-only

"""Zak McKracken, played by a robot (PLAYTESTING.md). To the end, by one route.

    python3 tools/coco3/playtest/zak.py /path/to/zak build/zak [--from N] [--to N]
"""
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from scumm2 import TOP, V_CURSOR, V_NOUN1, V_NOUN2, V_VERB, Left, Stuck, make, play  # noqa: E402

VERBS = {"Push": (9, 0, 19), "Pull": (10, 0, 20), "Give": (3, 0, 21), "Open": (1, 6, 19), "Close": (2, 6, 20),
         "Read": (12, 6, 21), "Walk to": (13, 13, 19), "Pick up": (14, 13, 20), "What is": (15, 13, 21),
         "Put on": (6, 22, 19), "Take off": (7, 22, 20), "Use": (11, 22, 21), "Turn on": (4, 32, 19),
         "Turn off": (5, 32, 20), "Switch": (45, 32, 21), "Buy": (17, 13, 20), "Sell": (18, 0, 21)}
BREAK = 27
ZAK, ANNIE, MELISSA, LESLIE = 1, 2, 3, 4


def start(r):
    """from switching on, past the intro, to Zak's bedroom"""
    for _ in range(60):
        r.run(300)
        if r.variable(V_CURSOR) == 1 and r.room():
            break
        r.key(BREAK)
    r.settle()
    r.keep("awake")


def gone(r, script, frames=20000):
    """a scene that is on its way: until it has been"""
    r.until(lambda: not any(n == script for n, _ in r.scripts()), frames)
    r.settle()


PEOPLE = {ZAK: (0, "Zak"), ANNIE: (10, "Annie"), MELISSA: (20, "Melissa"), LESLIE: (30, "Leslie")}


def play_as(r, who, hurry=False):
    """Switch, and a name out of those that come in place of the verbs"""
    for _ in range(4):
        if r.ego() == who:
            break
        if not hurry:
            r.settle()
        r.tap_verb("Switch")
        r.run(30 if hurry else 60)
        r.tap(8 * PEOPLE[who][0] + 12, 8 * 20 + 4)
        r.run(60)
    else:
        raise Stuck(f"can't play {PEOPLE[who][1]}")
    if not hurry:
        r.settle()
    r.keep(f"as {PEOPLE[who][1]}")


def bedroom(r):
    """the phone bill, the kazoo, a piece of wallpaper, and with it the CashCard from under the desk"""
    r.do("Open", 92)
    r.take(15)
    r.do("Read", 15, expect="$1138")
    r.do("Open", 94)
    r.take(16)
    r.do("Close", 94)
    r.do("Open", 106, check=False, expect="doesn't seem to open")
    r.do("Pick up", 106, expect="under the desk")
    r.take(17)
    r.do("Use", 17, 106)
    if r.owner(18) != ZAK:
        raise Stuck("no CashCard")
    r.go(84, 2)


def flat(r):
    """what is of use in the living room and the kitchen"""
    gone(r, 126)                                # (meanwhile, in a secret room)
    r.do("Open", 119)
    r.take(21)
    r.take(26)
    r.do("Open", 121)
    r.do("Pick up", 25)
    r.take(25) if r.owner(25) != ZAK else None
    r.take(24)
    r.do("Open", 125)
    r.take(22)


def bread(r):
    """the bakery's bell, until the baker throws a loaf"""
    r.go(112, 3)
    for turn in range(6):
        r.do("Push", 147)
        r.until(lambda: not r.on(29) and r.free(), 900)
        print("   ", turn, r.vm(29), r.variable(152))
        try:
            r.take(29)
            return
        except Stuck:
            pass
    raise Stuck("no bread")


def errands(r):
    """the fan club's form, from the phone company, filled in with crayon, into his mailbox"""
    r.go(135, 4)
    r.take(30)
    r.do("Use", 30, 25)
    r.go(151, 3)
    r.do("Use", 138, 24)
    r.do("Use", 138, 30)
    if r.owner(30) == ZAK:
        raise Stuck("the form isn't in the mail")


def shop(r):
    """Lou's Loans: tools, and things to wear"""
    r.go(141, 5)
    r.go(161, 7)
    for t in TOOLKIT, WET_SUIT, NOSE_GLASSES, HAT, GOLF_CLUB:
        for turn in range(3):
            r.do("Buy", t)
            if r.owner(t) == ZAK:
                break
        else:
            raise Stuck(f"can't buy {t}")
    r.go(180, 5)
    r.go(160, 3)
    r.do("Open", TOOLKIT, check=False)
    if r.owner(35) != ZAK:
        raise Stuck("no monkey wrench")


def crumbs(r):
    """bread crumbs: the loaf through the waste disposal, with the pipe under it open"""
    r.go(134, 2)
    r.do("Open", 121)
    r.do("Use", 126, 35)
    r.do("Use", 129, 29)
    r.do("Turn on", 122)
    r.until(lambda: not r.on(23), 900)
    r.do("Turn off", 122)
    r.take(23)


def bill(r):
    """in nose glasses and a hat he is one of theirs: past the counter, to put his own bill right"""
    r.go(112, 3)
    r.go(135, 4)
    r.do("Put on", NOSE_GLASSES)
    r.do("Put on", HAT)
    r.do("Open", 156, check=False)
    r.do("Use", 152)
    r.until(lambda: r.owner(15) != ZAK, 3000)
    if r.owner(15) == ZAK:
        raise Stuck("the bill isn't paid")
    r.settle()
    r.go(151, 3)
    r.do("Take off", NOSE_GLASSES)
    r.do("Take off", HAT)


def ride(r, card):
    r.do("Use", 150, card, wait=False)
    if not r.until(lambda: r.room() not in (3, 0), 9000):
        raise Stuck("the bus doesn't go")
    r.settle()
    r.keep("the airport")


def bus(r):
    """the kazoo wakes the bus driver; to the airport"""
    r.near(142)
    r.walk(740, 112)
    r.do("Use", 16)
    r.run(600)
    r.settle()
    r.keep("awake")
    ride(r, 18)


def plane(r):
    """to Seattle. A clogged sink and an exploding egg keep the stewardess busy, while he looks
    for the oxygen, and a lighter under a cushion"""
    r.do("Walk to", 190, wait=False)
    if not r.until(lambda: r.room() == 11, 9000):
        raise Stuck("he isn't on the plane")
    r.settle()
    r.until(lambda: r.owner(51) == ZAK, 12000)       # (peanuts)
    r.settle()
    r.keep("peanuts")
    r.do("Open", 246)
    r.do("Walk to", 246)
    r.take(47)
    r.do("Use", 242, 47)
    r.do("Turn on", 242)
    if not r.until(lambda: r.on(265), 3000):
        raise Stuck("the sink doesn't run over")
    r.find(22)
    r.do("Push", 245, wait=False)
    r.run(60)
    r.go_through(247, lambda: r.place()[0] > 100)
    r.do("Walk to", 260, wait=False)            # (there is no time to lose: by the oven, egg at hand)
    r.until(lambda: r.place()[0] > 690, 3000)
    if not r.until(lambda: r.variable(248), 6000, 2):
        raise Stuck("she doesn't come")
    r.keep("she is busy")
    r.do("Open", 260, wait=False)
    r.until(lambda: r.on(260), 600)
    r.do("Use", 260, 22, wait=False)
    if not r.until(lambda: r.owner(22) != ZAK, 600):
        raise Stuck("no time to cook an egg")
    r.do("Close", 260, wait=False)
    r.until(lambda: not r.on(260), 600)
    r.do("Turn on", 260, wait=False)
    r.run(100)
    r.walk(560, 108)
    if not r.until(lambda: 0x278 < dict(r.scripts()).get(106, 0) < 0x292, 9000):
        raise Stuck("she doesn't find the egg")
    for b in range(249, 255):                   # (three minutes)
        r.do("Open", b, check=False)
        r.run(60)
        if r.variable(84 + b - 249) == 50:
            r.moved[50] = {"x": 8 * r.variable(50), "y": 32}
            break
    r.take(50)
    r.do("Pick up", 48)
    r.take(49)
    r.do("Walk to", 255, wait=False)
    if not r.until(lambda: r.room() == SEATTLE, 40000, 50):
        raise Stuck("the plane doesn't land")
    r.settle()
    r.keep("Seattle")


SEATTLE = 144


def cave(r):
    """past the squirrel for a bag of peanuts; a fire of a branch and a nest, to draw on the wall by"""
    r.go(191, 12, opened=True)
    r.near(268)
    r.settle()
    for _ in range(4):                          # (he has a headline to think of first)
        r.do("Use", 268, 51)
        if r.owner(51) != ZAK:
            break
    r.take(52)
    r.do("Use", 267, GOLF_CLUB)
    r.go(267, 13)
    r.do("Use", 273, 52)
    r.do("Use", 53, GOLF_CLUB)
    if r.owner(53) != ZAK:
        raise Stuck("no nest")
    r.do("Use", 273, 53)
    r.do("Use", 273, 49)
    r.run(60)
    r.do("Use", 282, 25)
    if not r.on(281):
        raise Stuck("no door in the wall")
    r.go(281, 129, opened=True)
    r.do("Use", 21)
    r.take(55)
    r.settle()
    r.keep("the crystal")

CITIES = {141: 659, 142: 660, 143: 661, 144: 662, 145: 663, 146: 664, 147: 665, 148: 666, 149: 667, 131: 668}
SMALL = 146, 147, 148, 149                      # (these look alike, and the others do)


def ticket(r, airport):
    """at the terminal: a city, and yes"""
    r.do("Use", 220 if r.room() in SMALL else 194, wait=False)
    if not r.until(lambda: r.room() == 45 and r.scripts() and dict(r.scripts()).get(30, 0) > 0xd0, 3000):
        raise Stuck("no terminal")
    r.run(200)
    r.keep("the terminal")
    offered = [r.variable(68 + k) for k in range(r.variable(46) + 1)]
    r.tap(100, 8 * (3 + 2 * offered.index(CITIES[airport])) + 4 + TOP)
    r.run(200)
    r.keep("a city")
    r.tap(100, 104 + 8 + TOP)
    r.until(lambda: r.room() != 45, 2000)
    r.settle()


def fly(r, airport):
    """buy a ticket, go by the gate, and out at the other end"""
    ticket(r, airport)
    r.do("Walk to", 217 if r.room() in SMALL else 190, wait=False)
    if not r.until(lambda: r.room() == airport and r.free(), 9000):
        raise Stuck(f"no flight to {airport}")
    r.settle()
    r.keep(f"credit {r.variable(61 + r.ego())}")


def home(r):
    """back to San Francisco with the crystal"""
    r.do("Walk to", 297, wait=False)
    r.until(lambda: r.room() not in (129, 0), 1500)
    r.settle()
    r.go(272, 12)
    r.go(266, 144)
    fly(r, 145)


def annie(r):
    """the crystal through the slot of the Society for Ancient Wisdom: that brings Annie"""
    r.do("Walk to", 191, wait=False)
    r.until(lambda: r.room() in (3, 5), 9000)
    r.settle()
    r.keep("home")
    if r.room() == 3:
        r.do("Walk to", 141, wait=False)
        r.until(lambda: r.room() == 5, 3000)
        r.settle()
    r.do("Use", 31, WIRE_CUTTERS)
    r.do("Open", 169)
    r.do("Use", 169, 55, wait=False)
    r.until(lambda: r.on(178) and r.free(), 30000, 50)
    r.settle()
    r.keep("Annie")


def shuttle(r):
    """on Mars: the CashCards, the boom box and the fuse out of the shuttle"""
    play_as(r, LESLIE)
    r.until(lambda: r.room() == 185, 3000)       # (the view of Mars, with its music, first)
    r.settle()
    r.go(452, 30)
    play_as(r, MELISSA)
    r.go(452, 30)
    r.do("Open", 489)
    r.take(74)
    r.take(72, 71, 73)
    play_as(r, LESLIE)
    r.go(488, 185)
    play_as(r, MELISSA)
    r.go(488, 185)
    r.do("Give", 75, to=LESLIE)


def tokens(r):
    """a ticket for the tram each, and another to come back; the sand off the solar panels"""
    for who, card in (MELISSA, 74), (LESLIE, 75):
        play_as(r, who)
        for _ in range(3):
            r.do("Use", 448, card)


def airlock(r, door, room):
    """a door that takes its time"""
    if not r.on(door):
        r.do("Open", door, check=False)
        if not r.until(lambda: r.on(door) and r.free(), 6000):
            raise Stuck(f"{door} stays shut: {r.on(471)} {r.scripts()}")
    r.go(door, room)


def hostel(r):
    """Leslie finds the tape, a flashlight, a ladder, and what is as good as a broom"""
    airlock(r, 449, 181)
    play_as(r, MELISSA)                         # (with the shuttle's fuse, for the one that is burnt)
    airlock(r, 449, 181)
    r.do("Use", 470, 62)                    # (a token turns the screws)
    r.do("Pick up", 64)
    r.do("Use", 470, 73)
    if not r.on(471):
        raise Stuck("no fuse")
    play_as(r, LESLIE)
    airlock(r, 464, 180)
    r.take(67)
    r.do("Open", 476)
    r.take(69, 70)
    for _ in range(3):
        if not r.on(478):
            r.do("Pull", 478)
    r.settle()
    r.take(68)
    airlock(r, 472, 181)
    airlock(r, 463, 185)
    r.do("Use", 451, 68)
    if not r.on(451):
        raise Stuck("still sand on the solar panels")
    play_as(r, MELISSA)
    airlock(r, 463, 185)
    r.near(451)
    play_as(r, LESLIE)
    r.do("Give", 67, to=MELISSA)
    play_as(r, MELISSA)                         # (tape over the hole: now she can record on it)
    r.do("Use", 67, 72)
    r.do("Use", 71, 72)
    if r.owner(72) == MELISSA or r.owner(67) == MELISSA:
        raise Stuck("the tape isn't mended and back")


def book(r):
    """back to the airport; a book from the dancer there; by way of London to Nepal"""
    play_as(r, ZAK)
    r.do("Give", 26, to=ANNIE)                  # (she has a bus to wake up later)
    r.go(172, 5)
    r.go(160, 3)
    bus(r)
    if r.owner(45) != ZAK:
        r.do("Give", 18, to=10, wait=False)
        if not r.until(lambda: r.owner(45) == ZAK, 6000):
            raise Stuck("no book")
        r.settle()
    fly(r, 141)
    fly(r, 148)


def guru(r):
    """the book opens the door; what the blue crystal is for"""
    r.go(218, 17)
    r.do("Give", 45, to=10)
    r.settle()
    r.go(351, 19)
    r.do("Walk to", 379, wait=False)
    if not r.until(lambda: r.locked(55) and r.free(), 30000, 50):
        raise Stuck("nothing learnt")
    r.settle()
    r.keep("he knows")


def pole(r):
    """the flagpole, and away on the yak before the policeman is there"""
    r.go(375, 17, opened=False)
    r.walk(230, 116)
    r.settle()
    r.find(18)
    r.do("Pick up", 59, wait=False)
    r.until(lambda: r.owner(59) == ZAK, 900, 5)
    r.tap_verb("Walk to")
    r.tap(300, 106 + TOP, frames=5)             # (the narrow way past the yak: no corner to cut)
    r.until(lambda: r.spot(352, .15)[0] < 316, 900, 5)
    r.tap_verb("Use")                           # (no time for What is)
    r.name(V_NOUN1, 352, lambda: r.spot(352, .15))
    r.name(V_NOUN2, 18, lambda: r.find(18))
    r.tap(*r.find(18), frames=5)
    if not r.until(lambda: r.room() == 148 and r.free(), 6000):
        raise Stuck("arrested")
    r.settle()
    r.keep("away")
    fly(r, 147)


def leave(r, thing, frames=3000):
    """walk out by it, wherever that leads"""
    here = r.room()
    try:
        r.do("Walk to", thing, wait=False)
    except Left:
        pass
    if not r.until(lambda: r.room() not in (here, 0), frames):
        raise Stuck(f"still in {here}, by {thing}")


def jungle(r, room):
    """five times any way but back"""
    maze = range(168, 176)
    for _ in range(12):
        r.settle()
        if r.room() not in maze:
            break
        r.run(100)
        flags = [r.variable(v) for v in (45, 46, 49, 50)]
        places = {572: r.variable(47), 573: r.variable(48), 574: r.variable(49), 575: r.variable(50)}
        back, here = r.variable(58), r.room()
        for path, flag in zip(places, flags):
            if flag and path != back:
                r.moved[path] = {"x": 8 * places[path], "y": 0}
                try:
                    r.do("Walk to", path, wait=False)
                    r.until(lambda: r.room() not in (here, 0), 2000)
                except Left:                    # (he was there before the click)
                    pass
                break
        r.keep(f"path {path}")
    if r.room() != room:
        raise Stuck(f"lost in the jungle, in {r.room()}")


def shaman(r):
    """in Zaire: a golf club for a dance, and the dance is the way into the face on Mars"""
    leave(r, 218)
    jungle(r, 150)
    r.go(578, 151, opened=False)
    r.settle()
    r.do("Give", GOLF_CLUB, to=10)
    r.until(lambda: r.room() == 150 and r.free(), 30000, 50)
    r.settle()
    print("   the dance:", [r.variable(131 + k) for k in range(6)])
    r.keep("the dance")


def bum(r):
    """in Miami somebody swaps his whiskey for the book"""
    leave(r, 576)
    jungle(r, 147)
    fly(r, 146)
    fly(r, 143)
    r.do("Give", 45, to=10, wait=False)
    if not r.until(lambda: r.owner(46) == ZAK and r.free(), 9000):
        raise Stuck("no whiskey")
    r.settle()
    r.keep("whiskey")
    fly(r, 142)


def draw(r, wall):
    """with the yellow crayon on a wall, what is to be seen on another (in Mexico, from Mars; at the
    Sphinx, from Mars; on Mars, from below the Sphinx: the robot has it from the game's variables)"""
    r.do("Use", wall, 25, wait=False)
    if not r.until(lambda: r.room() == 48 and r.variable(V_CURSOR) == 3, 3000):
        raise Stuck(f"no drawing: {r.room()} {r.variable(V_CURSOR)}")
    r.run(500)                                  # (until the room is there)
    want = r.variable(119) | r.variable(120) << 16
    for k in range(24):
        want_it = r.variable(119 + k // 16) >> k % 16 & 1
        for _ in range(4):
            if r.on(672 + k) == bool(want_it):
                break
            r.tap(*r.spot(672 + k))
    r.keep(f"drawn {want:x}")
    r.tap(8 * 24 + 12, 8 * 21 + 4)
    r.until(lambda: r.room() != 48 and r.free(), 6000)
    r.settle()


def temple(r):
    """in Mexico: through the dark to the other half of the yellow crystal"""
    leave(r, 191)
    jungle(r, 39)
    r.go(594, 156, opened=False)
    big = {747: (104, 1), 741: (30, 4), 742: (52, 4), 743: (74, 4), 744: (0, 0), 745: (115, 0)}
    end = {747: (5, 1), 741: (30, 4), 745: (38, 0)}
    for places, door, room in (big, 747, 159), (big, 745, 164), (end, 747, 165), (end, 747, 166), (end, 741, 130):
        r.moved.update({t: {"x": 8 * x, "y": 8 * y} for t, (x, y) in places.items()})
        r.go(door, room, opened=False)
    draw(r, 294)
    r.take(56)
    r.settle()


def crystal(r, beast, who):
    """the blue crystal: into another's head"""
    at = r.find(beast)
    r.tap_verb("Use")
    r.name(V_NOUN1, beast, lambda: at)
    r.name(V_NOUN2, 55, lambda: r.find(55))
    r.tap(*r.find(55), frames=5)
    if not r.until(lambda: r.ego() == who and r.free(), 40000):          # (the aliens notice)
        raise Stuck(f"no {beast}")
    r.keep(f"as {r.objects[beast]['name']}")


def awake(r):
    """back in his own head"""
    if r.ego() != ZAK:
        r.tap(8 * 32 + 12, 8 * 21 + 4)
        r.until(lambda: r.ego() == ZAK and r.free(), 9000)
    r.settle()


def dash(r, thing, room, height=100):
    """to a door without a look round: the aliens are on their way"""
    for _ in range(12):
        x, y = r.spot(thing)
        r.tap_verb("Walk to")
        if 4 <= x <= 315:
            r.tap(x, y, frames=2)
            if r.variable(V_NOUN1) == thing:
                r.tap(x, y, frames=2)
        else:
            r.tap(314 if x > 315 else 5, height + TOP, frames=2)
        if r.until(lambda: r.room() == room or not 4 <= x <= 315 and 4 <= r.spot(thing)[0] <= 315, 600, 5) \
                and r.room() == room:
            break
    r.until(r.free, 900, 5)
    r.keep(f"in {room}")


def out_of_temple(r):
    """from the chamber to the airport of Mexico"""
    r.go(297, 166, opened=False)
    big = {744: (0, 0), 745: (115, 0)}
    end = {741: (30, 4), 745: (38, 0)}
    for places, door, room in (end, 745, 165), (end, 745, 164), (end, 741, 159), (big, 744, 156), (big, 745, 39):
        r.moved.update({t: {"x": 8 * x, "y": 8 * y} for t, (x, y) in places.items()})
        r.go(door, room, opened=False)
    leave(r, 595)
    jungle(r, 142)


def peru(r):
    """out of the temple, and on to the bird feeder of the Incas"""
    out_of_temple(r)
    fly(r, 149)
    leave(r, 218)
    jungle(r, 42)
    r.do("Use", 621, 23)
    r.until(lambda: r.on(630) or any(n == 1629 for n, _ in r.scripts()), 9000)
    r.settle()
    r.keep("the bird comes")


def bird(r):
    """into the bird's head, and through the eye of a carving for a scroll"""
    crystal(r, 630, 6)
    dash(r, 620, 138, 40)
    dash(r, 636, 136)
    r.do("Pick up", 79, wait=False)
    if not r.until(lambda: r.owner(79) == 6, 900, 5):
        raise Stuck("the scroll is too heavy")
    dash(r, 631, 138)
    dash(r, 638, 42)
    for _ in range(8):
        if 8 <= r.place(ZAK)[0] - r.left() <= 300:
            break
        r.tap_verb("Walk to")
        r.tap(5, 68 + TOP, frames=2)              # (on the slant: straight to him)
        r.until(lambda: 8 <= r.place(ZAK)[0] - r.left() <= 300, 600, 5)
    r.do("Give", 79, to=ZAK, wait=False)
    r.until(lambda: r.owner(79) == ZAK, 1500, 5)
    if r.owner(79) != ZAK:
        raise Stuck("no scroll")
    awake(r)
    r.keep("the scroll")


def london(r):
    """Zak and Annie, one after the other, to Stonehenge"""
    leave(r, 619)
    jungle(r, 149)
    fly(r, 142)
    fly(r, 141)
    leave(r, 191)
    r.settle()
    play_as(r, ANNIE)
    r.do("Pick up", 175)                        # (under the blotter)
    r.take(32)
    r.go(172, 5)
    r.go(160, 3)
    r.near(142)
    r.do("Use", 142, 26)
    r.run(600)
    r.settle()
    ride(r, 32)
    fly(r, 141)
    leave(r, 191)
    r.settle()
    r.walk(180, 116)
    r.settle()
    r.keep("both")


def stonehenge(r):
    """whiskey for the sentry, a hole in the fence, and lightning for the two halves of a crystal"""
    play_as(r, ZAK)
    r.do("Give", 46, to=ANNIE)
    r.do("Give", 79, to=ANNIE)
    play_as(r, ANNIE)
    r.do("Give", 46, to=10)
    r.settle()
    r.do("Turn off", 642, check=False)
    play_as(r, ZAK)
    r.do("Use", 643, WIRE_CUTTERS)
    if not r.on(643):
        raise Stuck("no hole in the fence")
    r.go(644, 134, opened=False)
    r.do("Use", 648, 59)
    r.do("Use", 648, 33)
    r.do("Use", 648, 56)
    play_as(r, ANNIE)
    r.go(644, 134, opened=False)
    r.do("Read", 79, wait=False)
    if not r.until(lambda: r.owner(79) == 0 and r.free(), 20000, 50):
        raise Stuck("no crystal")
    r.settle()
    r.keep("the yellow crystal")


def witch_doctor(r):
    """how the yellow crystal takes him to places on a map; and the map"""
    play_as(r, ZAK)
    r.take(81)
    r.go(652, 133, opened=False)
    leave(r, 639)
    r.settle()
    fly(r, 146)
    fly(r, 147)
    leave(r, 218)
    jungle(r, 150)
    r.go(578, 151, opened=False)
    r.settle()
    r.do("Give", 81, to=10)
    if not r.until(lambda: r.locked(81) and r.free(), 30000, 50):
        raise Stuck("the shaman doesn't teach")
    r.settle()
    r.do("Use", 25, 17)
    r.go(579, 150, opened=False)
    leave(r, 576)
    jungle(r, 147)
    fly(r, 146)


def sphinx(r):
    """what is drawn in the face on Mars opens a leg of the Sphinx; three buttons far inside show
    a map of that face"""
    leave(r, 218)
    r.settle()
    r.go(388, 140, opened=False)                    # (it is always the other leg)
    r.go(398, 20, opened=False)
    r.go(387, 139, opened=False)
    draw(r, 399)
    r.go(400, 207, opened=False)
    for door, x, room in ((406, 74, 211), (406, 30, 210), (406, 30, 213), (406, 8, 214), (406, 8, 215), (403, 0, 216),
                          (406, 30, 218), (408, 5, 152)):
        r.moved[door] = {"x": 8 * x, "y": 8 * (door != 403), "walk": (0, 118)}
        r.go(door, room, opened=False)
    for k in range(3):                              # (the hieroglyphs say which: Annie can read them)
        r.do("Push", r.variable(110 + k))
    r.until(lambda: r.on(322) and r.free(), 9000)
    r.settle()
    r.do("Use", 25, 17)
    r.keep("the maps")


def teleport(r, spot, room):
    """the yellow crystal, and a place on the map"""
    r.do("Use", 81, wait=False)
    if not r.until(lambda: r.room() in (153, 154), 3000):
        raise Stuck("no map")
    r.run(400)
    for _ in range(4):
        r.tap(*r.spot(spot))
        if r.until(lambda: r.room() == room, 3000):
            break
    if not r.until(lambda: r.room() == room and r.free(), 6000):
        raise Stuck(f"he doesn't get to {room}, but to {r.room()}")
    r.settle()
    r.keep(f"in {room}")


def candelabra(r):
    """into the other eye in Peru, out by Mexico, and on a sightseeing flight from Miami"""
    teleport(r, 482, 137)
    r.take(80)
    teleport(r, 481, 130)
    out_of_temple(r)
    fly(r, 143)
    ticket(r, 131)
    r.do("Walk to", 190, wait=False)
    if not r.until(lambda: r.room() == 131 and r.owner(77) == ZAK, 9000):
        raise Stuck("no plane")
    r.keep("a parachute")


def dolphin(r):
    """off the plane, a tune for a dolphin, and in its head to Atlantis"""
    r.until(r.free, 3000)
    r.do("Open", 77, wait=False, check=False)
    if not r.until(lambda: r.room() == 31 and r.free(), 20000):
        raise Stuck("he didn't jump")
    r.keep("in the sea")
    r.do("Use", 16)
    r.run(1200)
    r.settle()
    r.keep("a dolphin")
    crystal(r, 504, 5)
    dash(r, 505, 41)
    r.do("Pull", 614, wait=False)
    r.until(lambda: r.variable(V_VERB) == 13 and not any(n == 2 for n, _ in r.scripts()), 3000)
    r.do("Pick up", 78, wait=False)
    if not r.until(lambda: r.owner(78) == 5, 3000):
        raise Stuck("nothing there")
    dash(r, 605, 31)
    r.tap_verb("Give")
    r.name(V_NOUN1, 78, lambda: r.find(78))
    heads = [(x, y) for y in (112, 104, 120) for x in (4, 12, 20, -4)]        # (the rest of him is under water)
    for dx, y in heads:
        at = r.place(ZAK)[0] - r.left() + dx, y
        r.tap(*at, frames=2)
        if r.until(lambda: r.variable(V_NOUN2) == ZAK, 40, 4):
            break
    r.tap(*at, frames=5)
    if not r.until(lambda: r.owner(78) == ZAK, 6000):
        raise Stuck("he hasn't got it")
    if r.ego() != ZAK:
        r.tap(8 * 32 + 12, 8 * 21 + 4)
        r.until(lambda: r.ego() == ZAK and r.free(), 9000, 5)
    r.keep("what glows")
    teleport(r, 480, 129)                       # (the aliens would take it all from him)


def sushi(r):
    """home from Seattle, for a helmet: the goldfish may stay in the sink"""
    r.do("Walk to", 297, wait=False)
    r.until(lambda: r.room() not in (129, 0), 1500)
    r.settle()
    r.go(272, 12)
    r.go(266, 144)
    fly(r, 145)
    leave(r, 191)
    r.settle()
    r.go(134, 2, opened=False)
    r.go(111, 1)
    r.take(14)
    r.go(84, 2)
    r.do("Use", 129, 14)
    r.do("Use", 36, 14)
    if not r.locked(14):
        raise Stuck("the fish bowl isn't taped")
    r.settle()
    r.keep("a helmet")


def oxygen(r):
    """on Mars they fill their tanks again"""
    for who, tank in (MELISSA, 206), (LESLIE, 207):
        play_as(r, who)
        r.go(452, 30)
        r.do("Turn on", 496)
        if r.variable(tank) < 200:
            raise Stuck("no oxygen")
    for who in LESLIE, MELISSA:
        play_as(r, who)
        r.go(488, 185)


def face(r):
    """the shaman's dance on three buttons, from a ladder, opens the face on Mars"""
    play_as(r, MELISSA)
    r.go(444, 182, opened=False)
    play_as(r, LESLIE)
    r.go(444, 182, opened=False)
    r.do("Use", 530, 70)
    for k in range(6):
        r.do("Push", r.variable(131 + k))
        r.run(60)
    r.settle()
    if not r.on(530):
        raise Stuck("the door stays shut")
    r.do("Pick up", 537)
    r.go(538, 32, opened=False)
    play_as(r, MELISSA)
    r.go(538, 32, opened=False)


def boom_box(r, key):
    """Turn on, and Play or Record"""
    r.do("Turn on", 71, wait=False)
    r.run(120)
    r.keep("play or record")
    r.tap(20 if key == "Play" else 220, 8 * 20 + 4)
    r.run(60)


def chamber(r):
    """a sphere that sings opens a door; where there is none to reach, a recording of it does"""
    r.go(510, 191, opened=False)
    play_as(r, LESLIE)
    r.go(510, 191, opened=False)
    r.do("Use", 518, 70)
    play_as(r, MELISSA)
    boom_box(r, "Record")
    play_as(r, LESLIE)
    r.do("Push", 520)
    if not r.until(lambda: r.on(517) and r.free(), 6000):
        raise Stuck("no song")
    r.do("Pick up", 535)
    r.settle()
    play_as(r, MELISSA)
    r.go(515, 32, opened=False)
    r.go(509, 190, opened=False)
    boom_box(r, "Play")
    if not r.until(lambda: r.on(517) and r.free(), 6000):
        raise Stuck("the recording doesn't open it")
    r.go(517, 197, opened=False)
    r.moved[568] = {"x": 8 * 41, "y": 0, "walk": (0, 118)}
    r.go(568, 192, opened=False)
    r.take(57)
    r.go(297, 197, opened=False)
    r.moved[563] = {"x": 0, "y": 0, "walk": (0, 118)}
    r.go(563, 190, opened=False)
    r.go(515, 32, opened=False)
    r.go(510, 191, opened=False)                # (this one still stands open)
    r.go(517, 196, opened=False)
    r.moved[566] = {"x": 8 * 41, "y": 0, "walk": (0, 118)}
    r.go(566, 195, opened=False)
    r.do("Use", 549, 57)
    r.settle()
    r.take(76)
    r.keep("a golden key")


def doors(r, *way):
    """through the dark behind the great doors on Mars: (door, how far to the right, room)"""
    for door, x, room in way:
        if x is not None:
            r.moved[door] = {"x": 8 * x, "y": 0, "walk": (0, 118)}
        r.go(door, room, opened=False)


def to_mars(r):
    """Melissa opens one more door; Zak puts on what he has for a spacesuit, and is there"""
    play_as(r, MELISSA)
    doors(r, (543, None, 196), (563, 0, 191), (515, None, 32), (508, None, 189))
    boom_box(r, "Play")
    if not r.until(lambda: r.on(517) and r.free(), 6000):
        raise Stuck("the recording doesn't open it")
    play_as(r, ZAK)
    for thing in 39, 50, 14:                    # (the air first)
        r.do("Put on", thing)
    teleport(r, 486, 193)
    draw(r, 293)
    r.keep("the doors open")


def together(r):
    """the three of them to the tram"""
    doors(r, (300, None, 202), (567, 8, 198), (563, 0, 189), (515, None, 32), (507, None, 182), (534, None, 185))
    r.do("Use", 448, 18)
    play_as(r, MELISSA)
    doors(r, (515, None, 32), (507, None, 182), (534, None, 185))
    r.near(445)
    play_as(r, LESLIE)
    doors(r, (515, None, 32), (507, None, 182), (534, None, 185))
    r.near(445)
    for who, token in (LESLIE, 63), (MELISSA, 62), (ZAK, 61):
        play_as(r, who, hurry=True)             # (it leaves in twenty seconds)
        r.do("Use", 445, token, wait=False)
        r.run(20)
    if not r.until(lambda: r.room() == 184 and r.free(), 20000):
        raise Stuck("no tram")
    r.settle()
    r.keep("the other end")


def pyramid(r):
    """broom and bobby pin open the pyramid on Mars. One keeps the stairs open, one presses
    the button, and Zak takes the white crystal"""
    play_as(r, LESLIE)
    r.go(456, 183, opened=False)
    r.do("Use", 391, 68)
    r.until(r.free, 20000)
    play_as(r, ZAK)
    r.go(456, 183, opened=False)
    r.do("Use", 393, 31)
    if not r.on(392):
        raise Stuck("the pyramid stays shut")
    r.moved[408] = {"x": 8 * 27, "y": 8, "walk": (0, 118)}
    r.go(392, 187, opened=False)
    r.go(408, 186, opened=False)
    play_as(r, MELISSA)
    r.go(456, 183, opened=False)
    r.go(392, 187, opened=False)
    r.go(408, 186, opened=False)
    play_as(r, LESLIE)
    r.go(392, 187, opened=False)
    r.go(408, 186, opened=False)
    r.do("Push", 414)
    if not r.on(415):
        raise Stuck("no stairs")
    for who in MELISSA, ZAK:
        play_as(r, who)
        r.go(420, 188, opened=False)
    play_as(r, LESLIE)                          # (nobody gets past the open stairs up there)
    r.do("Walk to", 421, wait=False)
    if not r.until(lambda: not r.on(415), 1500, 5):
        raise Stuck("the stairs stay open")
    r.tap(160, 118 + TOP)
    r.settle()
    play_as(r, MELISSA)
    r.do("Use", 325, 76)
    if not r.until(lambda: r.on(325), 3000):
        raise Stuck("the box stays shut")
    play_as(r, ZAK)
    r.do("Walk to", 58)
    play_as(r, MELISSA)
    r.do("Push", 326, wait=False)
    r.until(lambda: r.on(326), 900, 5)
    play_as(r, ZAK, hurry=True)
    at = r.find(58)
    for _ in range(12):
        r.tap_verb("Pick up")
        for _ in range(2):
            r.tap(*at, frames=2)
        if r.until(lambda: r.owner(58) == ZAK, 90, 5):
            break
    else:
        raise Stuck("the white crystal is still held")
    r.settle()
    r.keep("the white crystal")


def the_end(r):
    """in the pyramid of Cairo: everything in its place, and a switch for each of them"""
    teleport(r, 484, 25)
    r.do("Use", 426, 78)
    r.do("Use", 427, 80)
    r.do("Use", 428, 58)
    r.do("Use", 428, 55)
    r.do("Use", 428, 81)
    r.do("Pull", 423)
    play_as(r, ANNIE)
    r.go(652, 133, opened=False)
    leave(r, 639)
    r.settle()
    fly(r, 146)
    leave(r, 218)
    r.settle()
    r.go(386, 135, opened=False)
    r.go(392, 206, opened=False)
    r.moved[408] = {"x": 8 * 27, "y": 8, "walk": (0, 118)}
    r.go(408, 155, opened=False)
    r.go(420, 25, opened=False)
    play_as(r, ZAK)
    r.do("Pull", 423)                           # (the way past the stairs)
    r.settle()
    play_as(r, ANNIE)
    r.do("Turn on", 425)
    if not r.until(lambda: r.on(425), 3000):
        raise Stuck("Annie can't reach her switch")
    play_as(r, ZAK)
    r.do("Turn on", 424, wait=False)
    if not r.until(lambda: any(n in (66, 149) for n, _ in r.scripts()), 9000):
        raise Stuck("nothing happens")
    for k in range(7):
        r.run(1500)
        r.keep(f"the end {k}")
    if not r.until(lambda: dict(r.scripts()).get(149, 0) > 0x418, 9000, 5):
        raise Stuck("no end")
    r.run(60)
    r.keep("THE END")
    r.picture().save("build/playtest-zak/the-end.png")


WIRE_CUTTERS = 38
TOOLKIT, WET_SUIT, NOSE_GLASSES, HAT, GOLF_CLUB = 34, 39, 40, 43, 44
STAGES = [start, bedroom, flat, bread, errands, shop, crumbs, bill, bus, plane, cave, home, annie, shuttle, tokens, hostel, book, guru, pole, shaman, bum, temple, peru, bird, london, stonehenge, witch_doctor, sphinx, candelabra, dolphin, sushi, oxygen, face, chamber, to_mars, together, pyramid, the_end]


def main():
    args = sys.argv[1:]
    option = lambda name: int(args[args.index(name) + 1]) if name in args else None
    r = make("zak", args[1], args[0], VERBS)
    if not play(r, STAGES, "build/playtest-zak", option("--from") or 0, option("--to")):
        sys.exit(1)


if __name__ == "__main__":
    main()
