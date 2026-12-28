#!/usr/bin/env python3
# SPUTM-CoCo - SCUMM adventure game engine for the Tandy Color Computer 3
# Copyright (C) 2026 dan-pi and contributors.
#
# SPDX-License-Identifier: GPL-3.0-only

"""Where the 6809's time goes in a saved stage of a playtest: cycles by function, alone and
with what it calls, from the C emulator (fastsim.c), and how many times a second the picture is updated.

    tools/coco3/playtest/profile.py GAME-FILES BUILD STAGE.sav [--frames 600] [--top 25] [--game monkey]
"""
import argparse
import bisect
import contextlib
import io
import os
import pickle
import re
import sys

sys.path[:0] = [os.path.dirname(os.path.abspath(__file__)), os.path.join(os.path.dirname(os.path.abspath(__file__)), "..")]


def functions(engine, build, name):
    """[(place in RAM, function, file)], in order"""
    text = open(os.path.join(build, "m5", f"eng-{name}", "engine.map")).read()
    bank = {}
    for part, f, a, n in re.findall(r"Section: (\S+) \((\S+?)\) load at (\w+), length (\w+)", text):
        if int(n, 16) and part.startswith("code"):
            bank.setdefault(f, []).append((int(a, 16), int(a, 16) + int(n, 16), part))
    out = []
    for f, parts in bank.items():
        out += [(place(engine, a, part), f"[{f}]", f) for a, _, part in parts]
    for symbol, f, a in re.findall(r"Symbol: (\S+) \((\S+?)\) = (\w+)", text):
        a = int(a, 16)
        if symbol.startswith(("func", "\\02", "@", "L")) or "\\" in symbol:
            continue
        for lo, hi, part in bank.get(f, ()):
            if lo <= a < hi:
                out.append((place(engine, a, part), symbol.replace(".static.function.", ""), f))
    out += [(k * 0x2000, f"[block ${k:02X}: a sound driver?]", "driver") for k in (0x22, 0x2B, 0x2C, 0x34, 0x35, 0x3C, 0x3E)]
    return sorted(set(out))


def place(engine, a, part):
    b = re.search(r"_b(\d)", part)
    if b and 0x2000 <= a < 0x6000:
        return engine.bank_blocks[int(b[1])] * 0x2000 + a - 0x2000
    return (0x39 if a < 0x2000 else 0x3B if a < 0x8000 else 0x3F) * 0x2000 + a % 0x2000


def measure(r, table, frames):
    """({function: share of the time}, updates a second)"""
    n = [0]
    r.hook("_sound_handle_play_triggers_far", lambda: n.__setitem__(0, n[0] + 1) or False)
    r.core.fs_profile(1)
    r.run(frames)
    cycles = r.core.fs_profile(0).contents
    starts, spent = [t[0] for t in table], {}
    for at, c in enumerate(cycles):
        if c:
            k = bisect.bisect_right(starts, at) - 1
            spent[table[k][1:]] = spent.get(table[k][1:], 0) + c
    total = sum(spent.values())
    with_calls = {}
    names = dict((t[0], t[1]) for t in reversed(table))
    called = r.core.fs_profile_calls().contents
    for at, c in enumerate(r.core.fs_profile_all().contents):
        if c:
            with_calls[names.get(at) or f"{table[bisect.bisect_right(starts, at) - 1][1]}+"] = c / total, called[at]
    return {k: v / total for k, v in spent.items()}, with_calls, n[0] * 60 / frames


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("files")
    p.add_argument("build")
    p.add_argument("stage", nargs="+")
    p.add_argument("--frames", type=int, default=600)
    p.add_argument("--top", type=int, default=25)
    p.add_argument("--game", default="monkey")
    a = p.parse_args()
    with contextlib.redirect_stdout(io.StringIO()):
        if a.game in ("mm", "zak"):
            r = __import__("scumm2").make(a.game, a.build, a.files, {})
        else:
            r = __import__("indy3" if a.game == "indy3" else "robot").make(a.build, a.files)
    table = functions(r, a.build, a.game)
    for stage in a.stage:
        with open(stage, "rb") as f:
            saved = pickle.load(f)
        r.restore(saved[1] if a.game == "monkey" else saved)
        r.run(300)
        spent, with_calls, rate = measure(r, table, a.frames)
        print(f"{os.path.basename(stage)}: room {r.room()}, {rate:.1f} updates a second")
        for (name, f), share in sorted(spent.items(), key=lambda v: -v[1])[:a.top]:
            print(f"  {100 * share:5.1f}%  {name}  ({f})")
        print("  with what they call, and calls an update:")
        for name, (share, calls) in sorted(with_calls.items(), key=lambda v: -v[1][0])[:2 * a.top]:
            print(f"  {100 * share:5.1f}%  {calls / max(rate * a.frames / 60, 1):7.1f}  {name}")
        files = {}
        for (name, f), share in spent.items():
            files[f] = files.get(f, 0) + share
        print("  by file: " + ", ".join(f"{f.split('.')[0]} {100 * v:.0f}%" for f, v in
                                        sorted(files.items(), key=lambda v: -v[1]) if v >= .015))


if __name__ == "__main__":
    main()
