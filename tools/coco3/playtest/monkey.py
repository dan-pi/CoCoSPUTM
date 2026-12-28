#!/usr/bin/env python3
"""The Secret of Monkey Island, played by the robot (robot.py, PLAYTESTING.md).

    make -f Makefile.coco3 m5lfldisks GAME=monkey BUILD=build/monkey V3_GAMEDIR=/path/to/monkey
    python3 tools/coco3/playtest/monkey.py /path/to/monkey build/monkey

It goes as far as the walkthrough below: so far, to the end of
the three trials.
"""
import robot

V_MONEY = 194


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
        r = self.r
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
                # (the one used least: the reply to it may be new)
                pick = min(mine, key=lambda n: (self.tried.get(n, 0), n)) if mine else \
                    self.options(self.MORE_INSULTS)[0]
                self.tried[pick] = self.tried.get(pick, 0) + 1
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
    for _ in range(60):
        if len(duel.comebacks) > 13:
            break
        # (he waits where they come by: the road from the fork to the lookout)
        r.tap(72, 102 + r.byte("_v3_screen_top"))
        r.until(lambda: r.room() == robot.ROAD, 6000)
        if r.room() == robot.ROAD:
            meet()
            r.until(lambda: r.room() != robot.ROAD, 3000)
            r.run(200)
    r.keep("a swordfighter")


def master(r):
    """the Sword Master"""
    r.go(866, 218)
    # (209's way out needs its bridge: the sign is its lever)
    for path, place in ((666, 215), (666, 203), (668, 202), (668, 205), (669, 217), (666, 209)):
        r.go(path, place)
    r.do("push", 662)
    r.go(668, 61)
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


if __name__ == "__main__":
    robot.play([start, leaders, kitchen, fish, dock, circus, town, shop, treasure, prisoner, poodles, idol, under, smirk, fencing, master], __doc__)
