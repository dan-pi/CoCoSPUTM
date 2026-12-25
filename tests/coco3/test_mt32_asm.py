#!/usr/bin/env python3
"""mt32_player.asm against rolandsound.py's Player, byte for byte, in sim6809:
the SysEx at init, then each track (made-up ones, and the game's when a
directory with its Roland files is given).

    python3 tests/coco3/test_mt32_asm.py [GAMEDIR]
"""
import os
import random
import re
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
sys.path.insert(0, os.path.join(HERE, "..", "..", "tools", "coco3"))
import rolandsound  # noqa: E402
import sim6809  # noqa: E402

ASM = os.path.join(HERE, "..", "..", "src", "platform", "coco3", "mt32_player.asm")


def build(tmp):
    obj, link = os.path.join(tmp, "p.o"), os.path.join(tmp, "l")
    out, mp = os.path.join(tmp, "a.bin"), os.path.join(tmp, "a.map")
    subprocess.run(["lwasm", "--format=obj", "-o", obj, ASM], check=True)
    open(link, "w").write("section code load 4000\n")
    subprocess.run(["lwlink", "--format=raw", "--script=" + link, "--map=" + mp, "-o", out, obj],
                   check=True)
    sym = {m.group(1): int(m.group(2), 16) for m in
           (re.match(r"Symbol: (\w+) \(.*\) = ([0-9A-F]+)", ln) for ln in open(mp)) if m}
    return open(out, "rb").read(), sym


class Acia(sim6809.CPU):
    """$FF6E always ready, $FF6F logged."""
    sent = bytearray()

    def rd(self, a):
        return 2 if a == 0xFF6E else super().rd(a)

    def wr(self, a, v):
        if a == 0xFF6F:
            self.sent.append(v & 0xFF)
        else:
            super().wr(a, v)


def made_up(rng):
    """A short track with channels 1, 5 and 9 among others."""
    t = bytearray()
    chans = rng.choice([[1, 2, 3], [0, 1, 4], [1, 0, 4, 8], [8, 0, 4], [2, 3, 8]])
    for _ in range(rng.randrange(1, 60)):
        c = rng.choice(chans)
        kind = rng.choice([0x90, 0x90, 0x80, 0xB0, 0xC0])
        t += bytes([kind | c, rng.randrange(128)])
        if kind != 0xC0:
            t.append(rng.randrange(128))
        t += bytes([0xF0, rng.randrange(1, 30)])
    t.append(0)
    return bytes(t)


def main():
    with tempfile.TemporaryDirectory() as tmp:
        code, sym = build(tmp)
    c = Acia()
    c.m[0x4000:0x4000 + len(code)] = code

    def call(name, **regs):
        c.s = 0x7F00
        for k, v in regs.items():
            setattr(c, k, v)
        c.call(sym[name])

    call("midi_init")
    fails = c.sent != rolandsound.RESET
    rng = random.Random(1)
    tracks = [made_up(rng) for _ in range(200)]
    if len(sys.argv) > 1:
        for flag in (0, 1):
            tracks += [bytes(t) for t in rolandsound.load_roland(sys.argv[1], flag).values()]
    last = None
    for n, tr in enumerate(tracks):
        data = b"\0" + tr                          # (the loop byte)
        blocks = [bytearray(data[i:i + 8192].ljust(8192, b"\0")) for i in range(0, len(data), 8192)]
        c.blocks = dict(enumerate(blocks + [bytearray(8192), bytearray(8192)]))
        c.sent.clear()
        call("midi_begin", a=0, x=0, y=len(data))
        undo = rolandsound.Player(tr)
        want = bytearray()
        if last and last.map:                      # the last track's channel put back
            undo.assign(want, *{1: (8, 9), 2: (4, 5)}[last.map])
        ref, frames = rolandsound.Player(tr), 0
        while not ref.done and not ref.loops and frames < 60 * 900:
            want += bytes(ref.frame())
            call("midi_tick")
            frames += 1
        for _ in range(4):
            call("midi_drain")
        last = ref
        if c.sent != want:
            fails += 1
            i = next((i for i, (x, y) in enumerate(zip(c.sent, want)) if x != y), None)
            print("FAIL track", n, "at byte", i, len(c.sent), len(want))
            print(c.sent[:60].hex(" "))
            print(want[:60].hex(" "))
            print(tr[:30].hex(" "))
            break
    print("%d tracks, %d failure(s)" % (len(tracks), fails))
    return 1 if fails else 0


if __name__ == "__main__":
    sys.exit(main())
