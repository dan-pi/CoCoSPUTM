#!/usr/bin/env python3
# SPUTM-CoCo - SCUMM adventure game engine for the Tandy Color Computer 3
# Copyright (C) 2026 dan-pi and contributors.
#
# SPDX-License-Identifier: GPL-3.0-only

"""The Secret of Monkey Island, played by the robot (robot.py, PLAYTESTING.md).

    make -f Makefile.coco3 m5lfldisks GAME=monkey BUILD=build/monkey V3_GAMEDIR=/path/to/monkey
    python3 tools/coco3/playtest/monkey.py /path/to/monkey build/monkey

It goes from switching on to the end, credits and all.
"""
import robot

V_MONEY = 194
V_GOAL, V_LOOKS = 163, 273                     # the navigator's head: at what, and which way


def start(r):
    """the title and the lookout, to the dock"""
    r.run(2400)
    r.key(13)                                   # the history quiz: Enter goes on
    if not r.until(lambda: r.room() == 33 and r.free(), 40000):
        raise robot.Stuck("no dock")
    r.settle()
    r.keep("the dock")


def leaders(r):
    """the pirate leaders, who set the three trials"""
    r.go(437, 28, opened=True)
    r.do("talk", 332, wait=False)
    r.talk("I want to be a pirate", "about mastering the sword", "thievery", "treasure hunting",
           "running along")
    r.keep("told")


COOK = 6


def kitchen(r):
    """the kitchen, while the cook is out: the meat and the pot"""
    r.near(323)
    for _ in range(8):
        # he comes out, walks to the left end of the bar and back: the way is
        # clear while he is far from his door
        x = r.objects[323]["x"]
        r.until(lambda: x - 260 < r.ego(COOK)[0] < x - 120, 30000)
        r.keep(f"cook at {r.ego(COOK)}")
        try:
            r.go(323, 41, opened=True)
            break
        except robot.Stuck as e:
            print("  ", e)
    r.do("pick", 331)
    r.do("pick", 333)
    r.keep("meat and pot")


def fish(r):
    """the fish outside, from under the seagull"""
    r.do("open", 324)
    for _ in range(14):
        r.walk(250, 132, 200)                    # step on the loose board: up it goes
        r.walk(300, 132)
        r.until(lambda: not r.free(), 900, 2)
        r.until(r.free, 900, 2)
        r.do("pick", 378)
        if r.owner(378) == robot.GUYBRUSH:
            break
        r.keep("not yet")
    else:
        raise robot.Stuck("the gull has the fish")
    r.keep("got it")


def dock(r):
    """back through the bar to the dock"""
    r.go(894, 28, opened=True)
    r.go(322, 33, opened=True)


def circus(r):
    """over the island to the circus: a pot for a helmet, and 478 pieces of eight"""
    r.go(435, 38)
    r.go(496, 85)
    r.go(867, 52)
    r.go(621, 51)
    r.talk("how much", "helmet", "sure", "pot", "yes", "okay")
    r.keep("asked for a helmet")
    r.do("give", 333, 4, wait=False)
    r.talk("yes", "okay")
    r.keep("paid")
    if r.owner(497) != robot.GUYBRUSH:
        raise robot.Stuck("no money")


def town(r):
    """back to the town, for the map to the treasure"""
    r.go(623, 85)
    r.go(872, 33)
    r.go(436, 35)
    r.do("talk", 448, wait=False)
    r.talk("cousin Sven", "a barber named", "take it")
    r.keep("the map")
    if r.owner(449) != robot.GUYBRUSH:
        raise robot.Stuck("no map")


def shop(r):
    """the shop: a sword and a shovel, paid for"""
    r.go(459, 34)
    r.go(446, 30, opened=True)
    r.do("pick", 402)
    r.do("pick", 410)
    try:
        r.do("talk", 408, wait=False)
    except robot.Stuck:                         # (he's in the back, or not)
        r.do("push", 932)
        if not r.answers():
            r.do("talk", 408, wait=False)
    r.talk("about this sword", "take it", "I want it", "about this shovel", "browse")
    r.keep("paid")
    if r.variable(V_MONEY) != 478 - 100 - 100 - 75:
        raise robot.Stuck(f"{r.variable(V_MONEY)} pieces of eight left")


def treasure(r):
    """through the forest by the map's dance steps, for a petal and the treasure"""
    r.go(401, 34, opened=True)
    r.go(442, 35)
    r.go(458, 33)
    r.go(435, 38)
    r.go(496, 85)
    r.go(866, 218)
    r.go(666, 215)
    r.do("pick", 659)
    r.keep("a petal")
    # (207 has a ravine through it: it has to be entered from 219)
    for path, place in ((669, 220), (666, 210), (669, 214), (666, 208), (669, 219), (666, 207),
                        (666, 211), (668, 216), (669, 201), (666, 64)):
        r.go(path, place)
    r.do("use", 410, 726, wait=False)
    r.until(lambda: r.owner(729) == robot.GUYBRUSH, 9000)
    r.settle()
    r.keep("dug")
    if r.owner(729) != robot.GUYBRUSH:
        raise robot.Stuck("no treasure")


def has(r, thing):
    if r.owner(thing) != robot.GUYBRUSH:
        raise robot.Stuck(f"no {r.objects[thing]['name']}")


def prisoner(r):
    """to the jail, to the shop for a breath mint, and back to the prisoner"""
    r.go(727, 85)
    r.go(872, 33)
    r.go(436, 35)
    r.go(459, 34)
    r.go(443, 31)
    r.do("talk", 418, wait=False)
    r.talk("Can I get you anything", "Who are you", "stiff upper lip")
    r.go(413, 34)
    r.go(446, 30, opened=True)
    try:
        r.do("talk", 408, wait=False)
    except robot.Stuck:
        r.do("push", 932)
        if not r.answers():
            r.do("talk", 408, wait=False)
    r.talk("breath mint", "browse")
    has(r, 409)
    r.go(401, 34, opened=True)
    r.go(443, 31)
    r.do("give", 409, 418, wait=False)          # (which starts a talk)
    r.talk("Can I get you anything", "stiff upper lip")
    r.keep("minty")


def poodles(r):
    """the poodles' supper, and the first fight in the Governor's mansion"""
    r.go(413, 34)
    r.do("use", 670, 331)
    r.go(440, 36)
    r.do("give", 331, 475, wait=False)
    r.settle()
    r.keep("asleep")
    r.go(473, 53, opened=True)
    r.do("open", 632)
    r.do("walk", 632, wait=False)
    r.until(lambda: r.owner(889) == robot.GUYBRUSH, 20000)
    r.settle()
    r.keep("fought")
    has(r, 889)


def idol(r):
    """a cake for the repellent, the file in it, and the second fight for the idol"""
    r.go(633, 36, opened=True)
    r.go(474, 34)
    r.go(443, 31)
    r.do("give", 889, 418, wait=False)
    r.until(lambda: r.owner(893) == robot.GUYBRUSH, 6000)
    r.settle()
    has(r, 893)
    r.do("open", 893)
    r.go(413, 34)
    r.go(440, 36)
    r.go(473, 53, opened=True)
    r.do("walk", 886, wait=False)
    r.until(lambda: r.owner(884) == robot.GUYBRUSH, 20000)
    r.settle()
    r.keep("the idol")
    has(r, 884)


def under(r):
    """the sheriff, the bottom of the harbour, and the Governor"""
    r.talk("museum")
    r.keep("alone again")
    r.do("open", 633, wait=False)
    r.talk("safe-deposit")
    r.until(lambda: r.room() == 42 and r.free(), 9000)
    r.settle()
    r.keep("under water")
    r.do("pick", 586, wait=False)
    r.until(lambda: r.room() == 83, 6000)       # (up the ladder by himself)
    r.run(300)
    r.keep("the Governor")
    r.talk("")
    r.settle(20000)
    r.keep("ashore")


def smirk(r):
    """a red herring for the troll, and a lesson from Captain Smirk"""
    r.go(863, 33)
    r.go(435, 38)
    r.go(496, 85)
    r.go(869, 57)
    r.do("give", 378, 637, wait=False)
    r.until(lambda: r.room() == 85, 9000)
    r.keep("over the bridge")
    r.go(871, 43)
    r.do("open", 592, wait=False)
    r.talk("train me to be", "30 pieces", "check it out", "fight like a cow", "I do so", "I do so!")
    r.keep("taught")


class Duel:
    """Insult sword fighting. The game numbers its insults: 1 to 16 are the pirates',
    17 to 33 the Sword Master's; the comeback to 1-16 has the same number, and
    to the Sword Master's it is one of the same 16. The robot reads the number of
    what is said to it, and of what it can choose from: which it does as a player
    who has a good memory would. What Guybrush hasn't learnt isn't on offer."""

    INSULT, WHO, KIND = 239, 287, 284          # KIND: 3 by turns, 2 the Sword Master's
    MORE_INSULTS, FROM_INSULT, MORE_REPLIES, FROM_REPLY, LIST = 307, 237, 308, 238, 309
    LEFT, RIGHT = 109, 110                      # verbs that scroll the choice
    COMEBACKS = {33: (16, 4), 21: (5, 16), 19: (3, 11), 25: (9, 14)}

    def __init__(self, r):
        self.r = r
        self.insults, self.comebacks, self.tried = set(), set(), {}
        self.won = self.lost = 0

    def choose(self, wanted, count, first):
        """take the choice with that number, scrolling to it"""
        r = self.r
        for _ in range(40):
            r.until(r.answering, 3000)
            n, top = r.variable(count), r.variable(first)
            numbers = [r.variable(self.LIST + i) for i in range(n)]
            at = numbers.index(wanted)
            if top <= at < top + 6:
                if not r.until(lambda: 120 + at - top in r.verbs(), 300):
                    raise robot.Stuck(f"no choice {at - top} of {numbers} from {top}: {r.verbs()}")
                x, y, _text = r.verbs()[120 + at - top]
                r.tap(x * 8 + 12, y * 8 + 4, 0)
                r.until(lambda: not r.answers(), 600)
                return
            arrow = self.LEFT if at < top else self.RIGHT
            if not r.until(lambda: arrow in r.verbs(), 300):
                raise robot.Stuck(f"no arrow to choice {at} of {numbers}, from {top}: {r.verbs()}")
            r.tap_verb(arrow, 30)
        raise robot.Stuck(f"can't get to choice {wanted}")

    def options(self, count):
        return [self.r.variable(self.LIST + i) for i in range(self.r.variable(count))]

    def fight(self, over):
        """until over() is true"""
        r, now = self.r, {}                      # (now: used in this fight: no one wins with the same few)
        while not over():
            if not r.until(lambda: r.answering() or over(), 9000, 5):
                raise robot.Stuck("the fight has stopped")
            if over():
                break
            r.run(20)
            texts = r.answers()
            if self.listed() and r.variable(self.KIND) == 3 and r.variable(self.WHO) == robot.GUYBRUSH:
                mine = [n for n in self.options(self.MORE_INSULTS) if n < 34]
                self.insults |= set(mine)
                # (to hear a comeback he doesn't know; of those, the one used least)
                pick = min(mine, key=lambda n: (now.get(n, 0) // 2, n in self.comebacks, self.tried.get(n, 0), n)) if mine else \
                    self.options(self.MORE_INSULTS)[0]
                self.tried[pick] = self.tried.get(pick, 0) + 1
                now[pick] = now.get(pick, 0) + 1
                self.choose(pick, self.MORE_INSULTS, self.FROM_INSULT)
            elif self.listed():
                can = self.options(self.MORE_REPLIES)
                self.comebacks |= {n for n in can if n < 17}
                said = r.variable(self.INSULT)
                good = [n for n in self.COMEBACKS.get(said, (said if said < 17 else said - 16,))
                        if n in can]
                pick = good[0] if good else next((n for n in can if n not in (20, 21)), can[0])
                self.choose(pick, self.MORE_REPLIES, self.FROM_REPLY)
            else:
                raise robot.Stuck(f"what is this? {texts}")

    def listed(self):
        """are the choices on show those of a fight?"""
        return any(v[0] == 2 for n, v in self.r.verbs().items() if n in robot.ANSWERS)


def fencing(r):
    """pirates on the road, till Guybrush knows enough insults and comebacks"""
    duel = Duel(r)

    def meet():
        r.until(r.answering, 3000)
        r.tap_answer("Prepare to die")
        duel.fight(lambda: r.room() != robot.ROAD)
        print(f"  {r.m.frame}: knows {len(duel.insults)} insults, {len(duel.comebacks)} comebacks", flush=True)

    r.meet = meet
    r.go(595, 85)
    for turn in range(60):
        if len(duel.comebacks) > (13 if turn < 25 else 11):   # (some are heard once in a blue moon)
            break
        # (he waits where they come by: the road from the fork to the lookout)
        r.tap(72, 102 + r.byte("_v3_screen_top"))
        r.until(lambda: r.room() == robot.ROAD, 6000)
        if r.room() == robot.ROAD:
            meet()
            r.until(lambda: r.room() != robot.ROAD, 3000)
            r.run(200)
    if len(duel.comebacks) < 12:
        raise robot.Stuck("a slow learner")
    r.keep("a swordfighter")


def master(r):
    """the Sword Master"""
    r.go(866, 218)
    # (209's way out needs its bridge: the sign is its lever)
    for path, place in ((666, 215), (666, 203), (668, 202), (668, 205), (669, 217), (666, 209)):
        r.go(path, place)
    r.do("push", 662)
    r.go(668, 61)
    for _ in range(6):                          # (she may win)
        if r.owner(721) == robot.GUYBRUSH:
            break
        if _:
            r.go(719, 85)
            r.go(994, 61)
        r.do("talk", 720, wait=False)
        r.until(r.answering, 9000)
        duel, said = Duel(r), set()
        while not r.free():
            if duel.listed():
                r.keep("en garde")
                duel.fight(lambda: r.room() == 61)
                r.settle()
            elif r.answering():
                r.run(60)
                words = next(t for w in ("kill you", "beg your", "") for t in r.answers().values()
                             if w in t and t not in said)
                said.add(words)
                print(f"  {r.m.frame}: \"{words}\"", flush=True)
                r.tap_answer(words)
            else:
                r.run(20)
    has(r, 721)
    r.keep("fought")


def kidnapped(r):
    """back to the town, where something has happened"""
    r.go(719, 85)
    r.go(872, 83)
    r.keep("the dock")
    r.talk("Where did they go", "see her again", "crew and a ship")
    r.settle(30000)
    r.keep("after")
    has(r, 940)


TICKLE = 19
MUGS = (373, 374, 375, 376, 377)


def grog(r):
    """grog for the prisoner's lock, from mug to mug before each melts"""
    r.go(863, 33)
    r.go(437, 28, opened=True)
    for mug in MUGS:
        r.do("pick", mug)
    r.keep("mugs")
    r.go(323, 41, opened=True)
    r.do("use", MUGS[0], 380)
    full = 0
    ways = ((894, 28, True), (322, 33, True), (436, 35, False), (459, 34, False), (443, 31, False))
    for thing, room, opened in ways:
        r.go(thing, room, opened=opened)
        if room in (33, 35, 34) and full < 4:
            r.do("use", MUGS[full], MUGS[full + 1])
            full += 1
            r.keep(f"mug {full}")
    r.do("use", MUGS[full], 414, wait=False)
    r.run(600)
    r.settle(20000)
    r.keep("free")


def chicken(r):
    """the voodoo lady's rubber chicken with a pulley in the middle"""
    r.go(413, 34)
    r.go(442, 35)
    r.go(452, 29, opened=True)
    r.do("pick", 391)
    r.keep("the chicken")
    has(r, 391)
    r.go(381, 35, opened=True)


def credit(r):
    """the note of credit in the shopkeeper's safe"""
    r.go(459, 34)
    r.go(446, 30, opened=True)
    try:
        r.do("talk", 408, wait=False)
    except robot.Stuck:
        r.do("push", 932)
        if not r.answers():
            r.do("talk", 408, wait=False)
    r.talk("note of credit", "of course I do", "foul-smelling", "browse")
    # (he has turned the handle for all to see: that often one way, that often the other)
    turns = [r.variable(220 + k) for k in range(4)]
    r.keep("seen")
    r.do("talk", 408, wait=False)
    r.talk("Sword Master", "browse")
    r.until(lambda: r.free(), 9000)
    r.settle()
    r.keep("he is away")
    for k, n in enumerate(turns):
        for _ in range(n):
            r.do("push" if k % 2 else "pull", 404)
    r.until(lambda: r.owner(411) == robot.GUYBRUSH, 3000)
    r.settle()
    r.keep("the safe")
    has(r, 411)


def carla(r):
    """the Sword Master, for the crew"""
    r.go(401, 34, opened=True)
    r.go(442, 35)
    r.go(458, 33)
    r.go(435, 38)
    r.go(496, 85)
    r.go(994, 61)
    r.do("talk", 720, wait=False)
    r.talk("KIDNAPPED", "leave you alone")
    r.keep("Carla")


def meathook(r):
    """down the cable on a chicken, and Meathook's fearsome beast"""
    r.go(719, 85)
    r.go(865, 48)
    r.do("use", 391, 602, wait=False)
    r.run(600)
    r.settle()
    r.keep("across")
    r.go(596, 37, opened=True)
    r.talk("crew", "scared", "")
    r.keep("Meathook")
    r.do("open", 486, wait=False)
    # (other verbs for the occasion: he has to touch it)
    if not r.until(lambda: TICKLE in r.verbs(), 30000):
        raise robot.Stuck("no beast")
    r.until(lambda: r.room() == 37 and r.lit(), 3000, 50)
    r.run(600)
    r.keep("the beast")
    r.tap_verb(TICKLE)
    r.point(486)
    r.until(lambda: r.room() == 48 and r.free(), 30000)
    r.settle()
    r.keep("one of the crew")



def stan(r):
    """back over the water, and a ship from Stan, on credit"""
    r.do("use", 391, 602, wait=False)
    r.run(600)
    r.settle()
    r.go(597, 85)
    r.go(870, 59)
    # (what to say, in the order to say it; the numbers: how often)
    want = [("much to spend", 1), ("see that cheap one", 9), ("credit from the storekeeper", 1),
            ("Let's talk extras", 1), ("live without that", 7), ("Enough about extras", 1),
            ("make you an offer", 99), ("like to pay 2000", 1), ("How does 3000", 1),
            ("Okay, okay.  4000", 1), ("5000!  But that's", 1), ("FINAL final", 9),
            ("I don't need this boat", 9), ("maybe you're right", 9)]
    left = dict(want)
    since = r.m.frame
    while r.owner(800) != robot.GUYBRUSH:
        if r.m.frame > since + 60000:
            raise robot.Stuck("no sale")
        if not r.until(r.answering, 9000):
            break
        r.run(60)
        offer = r.answers()
        words = next((w for w, _ in want if left[w] and any(w in t for t in offer.values())),
                     min(offer.values(), key=len))
        if words in left:
            left[words] -= 1
        # (now and then he makes as if to go, and the price comes down)
        if words == "make you an offer" and left["5000!  But that's"] == 0 and left[words] % 2:
            words = "I don't need this boat"
        print(f"  {r.m.frame}: \"{words}\"; Stan would take {r.variable(201)}", flush=True)
        r.tap_answer(words)
    r.settle()
    r.keep("a ship")
    has(r, 800)


def sail(r):
    """the crew at the dock, and part two"""
    r.go(679, 85)
    r.tap(*r.spot(872))
    r.until(lambda: r.room() == 83, 6000)
    since, last = r.m.frame, None
    while r.m.frame < since + 60000:            # (a long scene, on the dock and at sea)
        r.run(100)
        if r.answering():
            r.talk("")
        if r.room() != last:
            last = r.room()
            r.run(400)
            r.keep("")
        if r.free() and r.room() not in (83, 0):
            break
    r.settle()
    r.keep("at sea")


def stores(r):
    """all over the ship, for a recipe and what goes in it"""
    r.do("open", 89)
    r.do("pick", 81)
    r.do("pick", 88)
    r.go(90, 19, opened=True)
    r.go(266, 17)
    r.do("pick", 251)
    r.go(250, 19)
    r.go(262, 9, opened=True)
    r.go(111, 14, opened=True)
    r.do("open", 181)
    r.do("pick", 969)                           # (one of the boxes: 182)
    r.do("open", 182)
    r.keep("a prize")
    has(r, 175)
    r.go(184, 9)
    r.go(110, 8, opened=True)
    r.do("open", 94)                            # (the gunpowder in them: 105)
    r.do("pick", 95)
    r.do("open", 96)
    r.do("look", 96)
    r.keep("the hold")
    r.go(93, 9)
    r.go(109, 19)
    r.go(261, 7, opened=True)
    r.do("use", 175, 85)
    r.do("pick", 87)
    r.do("open", 83)
    r.do("look", 83, wait=False)
    r.until(lambda: r.owner(904) == robot.GUYBRUSH, 6000)
    r.settle()
    r.do("look", 91, wait=False)
    r.until(lambda: r.room() == 84 and r.lit(), 3000)
    r.run(400)
    r.keep("the recipe")
    r.tap(160, 80)
    r.settle()
    for thing in STEW:
        has(r, thing)


STEW = (904, 409, 251, 88, 108, 391, 105, 182)


def cook(r):
    """the stew, and where it takes them"""
    r.go(90, 19, opened=True)
    r.go(262, 9, opened=True)
    r.go(111, 14, opened=True)
    for thing in STEW:
        r.do("use", thing, 176)
        r.keep(r.objects[thing]["name"])
    r.until(lambda: r.room() != 14, 20000)
    last = 14
    for _ in range(300):
        r.run(200)
        if r.room() != last:
            last = r.room()
            r.run(300)
            r.keep("")
        if r.free() and r.lit():
            break
    r.settle(60000)
    r.keep("Monkey Island")


def cannon(r):
    """out of the ship's cannon, and on to Monkey Island"""
    r.walk(150, 134, 300)                       # (the first click only gets him up)
    r.do("use", 81, 179)                        # (the feather pen in the fire: 951)
    has(r, 951)
    r.do("pick", 183)
    has(r, 183)
    r.go(184, 9)
    r.go(110, 8, opened=True)
    r.do("open", 94)
    has(r, 105)
    r.go(93, 9)
    r.go(109, 19)
    r.do("use", 95, 264)
    r.do("use", 105, 265)
    r.keep("loaded")
    runs = lambda n: any(number == n for _, number, _ in r.scripts())
    r.do("use", 951, 260, wait=False)           # (scripts: 251 the fuse, 104 into the
    r.until(lambda: runs(251), 3000, 5)         #  cannon, 2, 4, 9 and 12 the last order's)
    r.until(lambda: not any(map(runs, (2, 4, 9, 12))), 600, 5)
    while runs(251) and r.free():
        r.do("use", 265, wait=False)            # (he has a pot for his head: 183)
        r.until(lambda: not r.free(), 600, 5)
    r.keep("lit")
    if not r.until(lambda: r.room() == 87, 20000):
        raise robot.Stuck("still on the ship")
    r.run(300)
    r.keep("up")
    r.until(lambda: r.room() == 20, 40000)
    r.settle()
    r.keep("Monkey Island")


def fort(r):
    """the fort, for a rope, a spyglass, gunpowder and a cannon ball"""
    r.walk(r.left() + 200, 110, 400)            # (the first click only gets him up)
    r.settle()
    r.go(269, 2)
    r.go(24, 3)
    r.go(44, 80)
    r.do("pick", 842)
    r.do("pick", 843)
    r.do("push", 844)
    r.do("pick", 848)                           # (a handful of it: 845)
    r.do("pick", 846)
    r.keep("what was in the cannon")
    for thing in (842, 843, 845, 846):
        has(r, thing)
    r.go(847, 3)


def dam(r):
    """a flint, a cannon ball and gunpowder: the dam breaks, and gives a rope"""
    r.go(36, 4)
    r.go(52, 15)
    r.do("look", 163)
    r.do("pick", 163)
    has(r, 163)
    r.do("use", 845, 192)
    r.keep("powder on the dam")
    r.do("use", 163, 846, wait=False)
    r.until(lambda: r.room() == 4, 20000)
    r.settle()
    r.keep("the river runs again")
    r.go(61, 40)
    r.do("pick", 582)
    has(r, 582)
    r.go(575, 4)


def oars(r):
    """down two ropes into the crack"""
    r.go(47, 2)
    r.go(32, 18)
    r.do("use", 842, 256)
    r.keep("one rope")
    r.walk(129, 80)
    r.settle()
    r.do("use", 582, 257)
    r.keep("two ropes")
    r.do("pick", 253)
    has(r, 253)
    r.go(252, 2)


def catapult(r):
    """a rock from the lookout, into the banana tree"""
    r.go(25, 4)
    r.go(52, 15)
    r.go(185, 16)
    r.do("push", 248)
    r.do("push", 248)
    r.keep("aimed")
    r.go(246, 11)
    r.do("push", 123)
    r.settle()
    r.keep("one in a zillion")
    r.go(122, 16)
    r.go(247, 15)
    r.go(186, 4)
    r.go(47, 2)
    r.go(26, 20)
    r.do("pick", 278)
    for thing in (273, 274, 275):
        has(r, thing)


def row(r):
    """round the island in the rowboat"""
    r.do("use", 253, 271, wait=False)
    r.until(lambda: r.room() == 2, 6000)
    r.settle()
    r.keep("afloat")
    r.go(30, 5)
    r.go(65, 6)
    r.go(77, 132)
    r.go(17, 6)
    r.go(78, 25)
    r.keep("the village")


def village(r):
    """the cannibals' bananas, their guest hut, and out through the floor"""
    r.do("pick", 309)
    has(r, 298)
    has(r, 299)
    for _ in range(4):                          # (they wait on the way out)
        r.walk(r.left() + 310, 130)
        if r.until(lambda: not r.free(), 900):
            break
    r.talk("mighty")
    r.keep("caught")
    r.until(lambda: r.room() == 27 and r.free(), 30000)
    r.settle()
    r.keep("the guest hut")
    r.do("pick", 317)
    r.do("open", 316)
    r.go(316, 6)
    r.go(77, 132)
    r.do("use", 18, wait=False)
    r.until(lambda: r.room() == 6, 3000)
    r.settle()
    r.go(76, 5)
    r.go(66, 2)
    r.go(26, 20)
    r.go(269, 2)


def monkey(r):
    """five bananas for a friend, and the second biggest monkey head ever seen"""
    for _ in range(12):
        x, y = r.ego(2)
        r.tap(x, y - 3)
        if r.until(lambda: r.room() == 21, 600):
            break
    r.settle()
    r.keep("the monkey")
    for thing in (273, 274, 275, 298, 299):
        r.until(lambda: r.free(), 3000)
        r.do("give", thing, 2)
        if r.owner(thing) == robot.GUYBRUSH:
            r.run(1200)
            r.do("give", thing, 2)
    r.keep("fed")
    r.go(279, 2)
    r.go(25, 4)
    r.go(48, 5)
    r.go(64, 12)
    r.keep("the clearing")


def idol2(r):
    """the monkey holds the nose; the wimpiest of the idols"""
    r.do("pull", 149, wait=False)
    r.run(1500)
    r.settle()
    r.keep("the gate is open")
    r.go(160, 69)
    r.do("pick", 738)
    has(r, 738)
    r.go(733, 12)


def trade(r):
    """an idol for the natives, a picker for Herman, a leaflet for a head"""
    r.go(139, 5)
    r.go(69, 40)
    r.go(575, 4)
    r.go(47, 2)
    r.go(26, 20)
    r.go(271, 2)
    r.go(30, 5)
    r.go(65, 6)
    r.go(77, 132)
    r.go(17, 6)
    r.go(78, 25)
    # (they wait till he has been to the left, and comes back)
    for x in (100, 230):
        r.walk(x, 140)
        r.settle()
    for _ in range(4):
        r.walk(r.left() + 310, 140)
        if r.until(lambda: not r.free(), 900):
            break
    r.talk("mighty")
    r.keep("caught again")
    r.do("give", 738, 972)
    r.settle(60000)
    r.keep("friends")
    r.go(303, 27, opened=True)
    r.do("pick", 321)
    has(r, 321)
    r.go(314, 25, opened=True)
    r.keep("Herman")
    r.do("give", 321, 164)
    has(r, 277)
    r.talk()
    r.settle(60000)
    r.go(308, 6)                                # (they are back when he comes back)
    r.go(78, 25)
    r.until(lambda: not r.free(), 3000)
    r.talk()
    r.settle(60000)
    r.keep("a serious discussion")
    r.do("give", 860, 310)
    r.until(lambda: r.owner(311) == robot.GUYBRUSH, 20000)
    r.settle(60000)
    r.keep("a head")
    has(r, 311)


def catacombs(r):
    """through the monkey's mouth, and where the head looks, to the ghost ship"""
    r.go(308, 6)
    r.go(77, 132)
    r.do("use", 18, wait=False)
    r.until(lambda: r.room() == 6, 3000)
    r.settle()
    r.go(76, 5)
    r.go(42, 131)
    r.go(17, 5)
    r.go(64, 12)
    if not r.state(147):
        r.do("pull", 149, wait=False)
        r.run(1500)
        r.settle()
    r.go(160, 69)
    r.do("use", 277, 744, wait=False)
    r.until(lambda: r.room() == 12 and r.free(), 20000)
    r.settle()
    r.keep("open wide")
    r.go(138, 65)
    r.go(732, 39)
    for turn in range(40):
        if r.room() != 39:
            break
        if not any(n == 109 for _, n, _ in r.scripts()):       # (the head isn't out)
            r.do("use", 311, wait=False)
        r.until(lambda: r.variable(V_GOAL) and r.variable(V_LOOKS) < 4, 6000)
        r.run(200)
        goal = r.variable(V_GOAL)               # (what the head looks at)
        r.keep(f"to {r.name(goal)} {goal}")
        try:
            r.do("walk", goal, wait=False)
        except robot.Stuck:
            if r.room() == 39:                  # (else he was there already)
                r.tap(160, 70, 400)             # behind the rock: out of there, and again
                continue
        r.until(lambda: r.room() != 39, 4000)
        r.until(lambda: r.room() in (39, 65, 70), 3000)
        r.until(lambda: r.free() and r.lit(), 6000)
        r.settle()
    if r.room() != 70:
        raise robot.Stuck("lost in the catacombs")
    r.keep("the ghost ship")


def necklace(r):
    """asking nicely, and aboard unseen: LeChuck's key"""
    r.settle()
    for _ in range(5):
        r.do("talk", 311, wait=False)
        if r.until(lambda: r.answers() or not r.free(), 600):
            break
    r.talk("necklace", "please")
    r.settle()
    if not r.until(lambda: r.owner(312) == robot.GUYBRUSH, 6000):
        raise robot.Stuck("no necklace")
    r.settle()
    r.keep("asked nicely")
    r.do("use", 312)
    r.go(746, 77)
    r.go(801, 72, opened=True)
    r.do("use", 800, 759)
    r.keep("the key and the compass")
    has(r, 759)
    r.go(754, 77, opened=True)


def grease(r):
    """a feather for a pirate's feet, his grog for the rats, their grease"""
    r.go(804, 73)
    r.go(760, 75, opened=True)
    r.do("pick", 780)
    has(r, 780)
    r.do("use", 759, 784)
    r.go(782, 73, opened=True)
    while not r.state(762):                     # (the second time he drops it)
        r.do("use", 780, 764)
    r.do("pick", 762)
    r.keep("tickled")
    has(r, 762)
    r.go(760, 75, opened=True)
    r.go(784, 74, opened=True)
    r.do("use", 762, 767)
    r.keep("drunken rats")
    r.do("pick", 766)
    has(r, 775)


def root(r):
    """a door that doesn't squeak, tools for the crate, and the voodoo root"""
    r.go(771, 75)
    r.go(782, 73, opened=True)
    r.go(761, 77)
    r.do("use", 775, 803)
    r.go(803, 71, opened=True)
    r.do("pick", 749)
    has(r, 749)
    r.go(750, 77, opened=True)
    r.go(804, 73)
    r.go(760, 75, opened=True)
    r.do("use", 749, 781)
    r.keep("the crate")
    for verb in ("look", "open", "use"):
        if r.owner(783) == robot.GUYBRUSH or r.room() != 75:
            break
        r.do(verb, 781)
    r.keep("the root")
    has(r, 783)


def seltzer(r):
    """the root to the cannibals, who make a drink of it; LeChuck is gone"""
    r.go(782, 73, opened=True)
    r.go(761, 77)
    r.go(818, 70)
    r.go(745, 25)
    r.talk("root")
    r.settle(60000)
    r.keep("a magic seltzer bottle")
    r.near(308)
    r.tap_verb(robot.VERBS["walk"])
    r.point(308)
    r.until(lambda: r.room() == 70 and r.lit(), 6000)
    r.run(300)
    r.keep("the ship has sailed")               # (a ghost left behind tells where to)
    for _ in range(12):
        r.until(lambda: r.room() == 83 or r.answering(), 20000)
        if r.room() == 83:
            break
        r.talk()
    r.settle(90000)
    r.keep("part four")


def haunted(r, thing, room, opened=False):
    """go, with a word for every ghost that is in the way (the last answers are
    the ones that work)"""
    for _ in range(8):
        try:
            return r.go(thing, room, opened)
        except robot.Stuck:
            if not r.until(r.answering, 3000):
                raise
            r.talk("swill", "root beer")
            r.settle(60000)
            if r.room() == room:
                return


def wedding(r):
    """past the ghosts, and just in time at the church"""
    haunted(r, 863, 35)
    haunted(r, 459, 34)
    r.keep("no more ghosts")
    haunted(r, 447, 78, opened=True)
    r.until(lambda: r.room() == 45, 30000)
    r.until(lambda: r.answering(), 60000)
    r.keep("if any man knows why")


def ending(r):
    """LeChuck's fists, from the church to the ship yard, and the root beer"""
    seen = 0
    for _ in range(1200):                       # (a trip all over the island)
        r.run(100)
        if r.answering():
            r.tap(12, r.verbs()[min(r.answers())][1] * 8 + 4, 200)
        if r.room() != seen and r.lit():
            seen = r.room()
            r.keep("")
        if r.room() == 59 and r.free():
            break
    r.settle(60000)
    r.keep("Stan's")
    for _ in range(8):                          # (between one punch and the next)
        try:
            r.do("pick", 907)
        except robot.Stuck:
            r.run(200)
        if r.owner(907) == robot.GUYBRUSH:
            break
    has(r, 907)
    runs = lambda n: any(number == n for _, number, _ in r.scripts())
    for _ in range(20):                         # (between one punch and the next)
        if not r.until(lambda: r.free() or runs(129), 6000, 5) or runs(129):
            break
        r.tap_verb(robot.VERBS["use"])
        r.item(907)
        if r.until(lambda: r.variable(robot.V_WITH), 100, 5):
            r.cursor(*r.spot(924))
            if r.until(lambda: r.variable(robot.V_SECOND) == 924, 240, 5):
                r.tap(*r.spot(924))
                r.until(lambda: runs(129), 400, 5)
    r.keep("root beer")
    if not runs(129):
        raise robot.Stuck("LeChuck still stands")
    last, page, still, pages = 0, None, 0, 0
    for turn in range(900):                     # (the fireworks, the credits and after)
        r.run(100)
        if r.answering():
            r.tap(12, r.verbs()[min(r.answers())][1] * 8 + 4, 100)
        if r.room():
            if r.room() != last and r.lit():
                last = r.room()
                r.keep("")
            continue
        now = r.picture().tobytes()
        still = still + 1 if now == page else 0
        page = now
        if still == 1 and r.lit():
            pages += 1
            r.keep("credits")
        if still > 40 and pages:                # (it says: turn your computer off)
            break
    if pages < 6:
        raise robot.Stuck("no credits to be seen")
    r.keep("the end")


if __name__ == "__main__":
    robot.play([start, leaders, kitchen, fish, dock, circus, town, shop, treasure, prisoner, poodles, idol, under, smirk, fencing, master, kidnapped, grog, chicken, credit, carla, meathook, stan, sail, stores, cook, cannon, fort, dam, oars, catapult, row, village, monkey, idol2, trade, catacombs, necklace, grease, root, seltzer, wedding, ending], __doc__)
