#!/usr/bin/env python3
"""The Secret of Monkey Island, played by the robot (robot.py, PLAYTESTING.md).

    make -f Makefile.coco3 m5lfldisks GAME=monkey BUILD=build/monkey V3_GAMEDIR=/path/to/monkey
    python3 tools/coco3/playtest/monkey.py /path/to/monkey build/monkey

It goes as far as the walkthrough below: so far, to the 478 pieces of eight from
the circus.
"""
import robot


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


if __name__ == "__main__":
    robot.play([start, leaders, kitchen, fish, dock, circus], __doc__)
