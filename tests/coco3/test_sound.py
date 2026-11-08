#!/usr/bin/env python3
"""M9 sound checks, with made-up sounds (no game data needed).

1. The converter's pieces: the Paula model plays at the right pitch, the
   ScummVM recipe port runs, and an effect with a long pitch sweep turns
   into a small synth script rather than a long recording.
2. The CoCo player: a hand-made bank is put in the simulated CoCo's RAM,
   build/coco3/m9/SPUTM.BIN plays its sounds, and the bytes written to the
   DAC are compared with gamesound.play_script, the Python model of the
   player. Covered: the straight copy path across an 8K block boundary,
   the synth path with a fractional rate, a volume and a loop, and a
   one-shot synth sample that ends by itself.

Run with: make -f Makefile.coco3 test
"""

import os
import random
import re
import struct
import sys
import zlib

import numpy as np

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
sys.path.insert(0, os.path.join(ROOT, "tools", "coco3"))

import coco3sim  # noqa: E402
import gamesound as gs  # noqa: E402
import paula  # noqa: E402
import v2a_recipes  # noqa: E402

BUILD = os.path.join(ROOT, "build", "coco3", "m9")
RATE = gs.DEFAULT_RATE
BANK_BLOCK = 0x08

failures = 0


def check(cond, message):
    global failures
    print(("ok   " if cond else "FAIL ") + message)
    if not cond:
        failures += 1


def symbols(map_path):
    out = {}
    pat = re.compile(r"^Symbol: (_\w+) \([^)]*\) = ([0-9A-F]{4})$")
    with open(map_path, encoding="latin-1") as f:
        for line in f:
            m = pat.match(line.strip())
            if m:
                out[m.group(1)] = int(m.group(2), 16)
    return out


# ---- 1. converter ------------------------------------------------------------

def fake_resource(code, sample, priority=10):
    """A sound resource as on the Amiga: header, 68000 code, signed sample."""
    body = bytes(code) + bytes(sample)
    size = 10 + len(body)
    return struct.pack("<HBBBB", size, 0, 0, priority, 0) + struct.pack(">HH", len(sample), len(code)) + body


def converter_checks():
    # Paula model pitch: a 32-byte square wave at period 124 is
    # 3,579,545 / 124 / 32 = 902 Hz
    square = bytes([0x60] * 16 + [0xA0] * 16)
    ch = paula.Channel(square, v2a_recipes.rate(124), 256, 0, 32)
    x, _ = ch.render(RATE, RATE)
    crossings = np.count_nonzero(np.diff(np.sign(x)) > 0)
    check(abs(crossings - 902) <= 2, f"Paula model plays a 902 Hz square at 902 Hz (got {crossings})")

    # A made-up pitch-sweep effect, registered as a recipe under its code's CRC
    code = b"\x4E\x75" + bytes(range(40))
    wave = bytes((int(100 * np.sin(2 * np.pi * i / 32)) & 0xFF) for i in range(32))
    res = fake_resource(code, wave)
    crc = zlib.crc32(code)
    v2a_recipes.RECIPES[crc] = ("Special_ZakAirplane", (10 + len(code), 32, 0x0113, 0x0227))
    script, samples, how = gs.convert_effect(res, RATE)
    size = len(script.code) + sum(len(m.data) for m in samples)
    check(how.startswith("Special_ZakAirplane: script"), f"long sweep becomes a synth script ({how})")
    check(size < 4000, f"and stays small ({size} bytes for about 22 seconds)")
    del v2a_recipes.RECIPES[crc]

    # A steady two-note drone becomes a looped recording
    v2a_recipes.RECIPES[crc] = ("MultiLooped", (10 + len(code), 32, 0x80, 0x3F, 0x90, 0x3F))
    script, samples, how = gs.convert_effect(res, RATE)
    check("loop of 1 tick" in how and samples[0].looped != gs.NO_LOOP,
          f"steady chord becomes a short looped recording ({how})")
    del v2a_recipes.RECIPES[crc]


# ---- 2. the CoCo player ------------------------------------------------------

def make_bank():
    """Three sounds: a: a 10,000-byte recording; b: a looped waveform at rate
    1.5 and volume 20, forever; c: a one-shot sample at rate 0.75."""
    rng = random.Random(9)
    entries = [None] * gs.NUM_SOUNDS
    scripts, samples = [], []

    rec = gs.Sample(bytes(((rng.randrange(64)) << 2) | 2 for _ in range(10000)), gs.NO_LOOP)
    sa = gs.Script(5)
    sa.play(rec)
    sa.op(gs.OP_END)

    wave = gs.Sample(bytes(((32 + int(31 * np.sin(2 * np.pi * i / 37))) << 2) | 2 for i in range(37)), 0)
    wave.window = True
    sb = gs.Script(5)
    sb.op(gs.OP_RATE, 0x01, 0x80)
    sb.op(gs.OP_VOL, 20)
    sb.play(wave)
    here = len(sb.code)
    sb.op(gs.OP_WAIT, 255)
    sb.op(gs.OP_JUMP, *struct.pack(">H", here))

    one = gs.Sample(bytes(((rng.randrange(64)) << 2) | 2 for _ in range(700)), gs.NO_LOOP)
    one.window = True
    sc = gs.Script(5)
    sc.op(gs.OP_RATE, 0x00, 0xC0)
    sc.play(one)
    sc.op(gs.OP_END)

    for sid, (s, smps) in enumerate(((sa, [rec]), (sb, [wave]), (sc, [one]))):
        entries[sid] = (s, sid)
        scripts.append(s)
        samples += smps
    bank = gs.assemble(entries, scripts, samples, RATE)
    return bank, rec


def play_on_coco(bank, sym, letter, frames):
    m = coco3sim.Machine()
    m.analog["rx"] = m.analog["ry"] = 32.5
    base = BANK_BLOCK * 0x2000
    m.ram[base:base + len(bank)] = bank
    sim = coco3sim.Sim(m)
    sim.boot_like_disk_basic()
    with open(os.path.join(BUILD, "SPUTM.BIN"), "rb") as f:
        _segs, exec_addr = sim.loadm(f.read())
    sim.start(exec_addr)
    sim.run_frames(150)
    k = ord(letter) - ord("a") + 1
    m.dac_log = []
    m.keys_down = {(k // 8, k % 8)}
    sim.run_frames(2)
    m.keys_down = set()
    sim.run_frames(frames)
    out = bytes(v for _t, v, audible in m.dac_log if audible)
    start = next((i for i, v in enumerate(out) if v != 0x82), len(out))
    return m, out[start:]


def from_first_sound(b):
    start = next((i for i, v in enumerate(b) if v != 0x82), len(b))
    return b[start:]


def player_checks():
    sym = symbols(os.path.join(BUILD, "SPUTM.map"))
    bank, rec = make_bank()
    check(len(bank) > 0x2000 and any(s for s in [bank]), f"test bank is {len(bank)} bytes")

    m, got = play_on_coco(bank, sym, "a", 110)
    check(m.read_byte(sym["_m9_bank_ok"]) == 1, "player accepts the bank")
    check(m.read_byte(sym["_m9_num_available"]) == 3, "three sounds available")
    want = from_first_sound(gs.play_script(bank, 0, RATE))
    check(got[:len(want)] == want, f"recording played exactly across the block boundary ({len(want)} bytes)")
    check(m.read_byte(sym["_sound_state"]) == 0, "player idle after the recording")

    m, got = play_on_coco(bank, sym, "b", 40)
    want = from_first_sound(gs.play_script(bank, 1, RATE, max_ticks=60))
    n = 3000
    check(len(got) >= n and got[:n] == want[:n],
          f"synth voice at rate 1.5, volume 20, looping: first {n} bytes exact")
    check(m.read_byte(sym["_sound_state"]) == 1, "looping sound still playing")

    m, got = play_on_coco(bank, sym, "c", 40)
    want = from_first_sound(gs.play_script(bank, 2, RATE))
    check(got[:len(want)] == want and len(want) > 900,
          f"one-shot synth sample at rate 0.75 played exactly ({len(want)} bytes)")
    check(m.read_byte(sym["_sound_state"]) == 0, "player idle after the one-shot sample")


def main():
    converter_checks()
    player_checks()
    print(f"{failures} failure(s)")
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
