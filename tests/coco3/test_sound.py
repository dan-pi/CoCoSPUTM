#!/usr/bin/env python3
# SPUTM-CoCo - SCUMM adventure game engine for the Tandy Color Computer 3
# Copyright (C) 2026 dan-pi and contributors.
#
# SPDX-License-Identifier: GPL-3.0-only

"""M9 sound checks, with made-up sounds (no game data needed).

1. Music: aymusic.py's pitch finding and stream encoding, and a made-up
   stream played on the simulated CoCo by build/coco3/m9/SPUTM.BIN: the
   bytes the Speech/Sound Cartridge receives, the loop, the speaker
   switching to the cartridge and back, and silence when stopped.
2. FM music: fmmusic.py's note and volume maths, and with a SuperSprite
   FM+ in the simulated CoCo (built with SUPERSPRITE_VM=1, the default;
   set SUPERSPRITE_VM=0 for the test of a build without it): it is found, its YM2413 gets the FM stream
   with the pauses the chip needs, and stopping keys everything off.

Run with: make -f Makefile.coco3 test
"""

import os
import random
import re
import struct
import sys

import numpy as np

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
sys.path.insert(0, os.path.join(ROOT, "tools", "coco3"))

import aymusic  # noqa: E402
import fmmusic  # noqa: E402
import coco3sim  # noqa: E402
import gamesound as gs  # noqa: E402

BUILD = os.path.join(ROOT, os.environ.get("SPUTM_BUILD", os.path.join("build", "coco3")), "m9")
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


# ---- music ------------------------------------------------------------------

def music_converter_checks():
    sine = bytes((int(90 * np.sin(2 * np.pi * i / 40)) & 0xFF) for i in range(4000))
    inst = aymusic.Instrument(sine, (0, 0))
    check(inst.tonal and abs(inst.cycle - 40) < 0.5, f"a 40-sample sine has a 40-sample cycle ({inst.cycle:.2f})")
    rng = random.Random(3)
    noise = bytes(rng.randrange(256) for _ in range(4000))
    check(not aymusic.Instrument(noise, (0, 0)).tonal, "random bytes count as noise")
    wave = bytes((int(90 * np.sin(2 * np.pi * i / 32)) & 0xFF) for i in range(64))
    inst = aymusic.Instrument(wave, (32, 64))
    check(inst.tonal and abs(inst.cycle - 32) < 0.5, "a short looped waveform is measured on its loop")
    check(aymusic.tone_period(261.6) == 428, "middle C is AY tone period 428")
    check(aymusic.ay_level(1.0) == 15 and aymusic.ay_level(0.5) == 13 and aymusic.ay_level(0) == 0,
          "AY volume levels are 3 dB apart")
    frames = [[0] * 14 for _ in range(6)]
    for f in frames:
        f[7] = 0xFF
    frames[2][8], frames[2][0], frames[2][7] = 15, 0xAC, 0xFE
    frames[3] = list(frames[2])
    stream = aymusic.encode(frames, 7, loop_at=1)
    check(stream[0] == 7 and stream[1] == 1, "stream header: priority and loop flag")
    stream = aymusic.encode(frames, 7)
    regs, pos, replay = [0] * 14, 4, []
    while stream[pos] != aymusic.END:
        b = stream[pos]
        pos += 1
        if b & aymusic.WAIT:
            replay += [list(regs)] * (b & 0x7F)
            continue
        for _ in range(b):
            regs[stream[pos]] = stream[pos + 1]
            pos += 2
        replay.append(list(regs))
    def audible(f):
        """The registers that matter: mixer, noise, volumes, and the tone of
        any channel with volume (a silent channel's tone is left alone)."""
        return [v for r, v in enumerate(f[:11]) if r >= 6 or f[8 + r // 2]]
    check([audible(f) for f in replay] == [audible(f) for f in frames],
          "replaying the stream gives back every frame (all that can be heard)")
    check(aymusic.busiest_tick(stream) == 5, "first tick sets the mixer, noise and volumes; later ticks only changes")


def make_music_bank():
    """a: a looping music stream."""
    entries = [None] * gs.NUM_SOUNDS
    body = bytes([2, 7, 0xFE, 8, 15]) + bytes([0x83]) + bytes([1, 0, 0xAC]) + bytes([0x82]) + bytes([0xFF])
    ay = gs.Stream(bytes([5, 1]) + struct.pack(">H", 4) + body)
    fm_body = bytes([3, 0x30, 0x40, 0x10, 0x20, 0x20, 0x18]) + bytes([0x84]) + bytes([1, 0x20, 0x08]) + bytes([0xFF])
    fm = gs.Stream(bytes([5, 1]) + struct.pack(">H", 4) + fm_body)
    sid_body = bytes([3, 0x00, 0x25, 0x01, 0x1C, 0x04, 0x11]) + bytes([0x83]) + bytes([1, 0x04, 0x10]) + bytes([0xFF])
    sid = gs.Stream(bytes([5, 1]) + struct.pack(">H", 4) + sid_body)
    music = gs.Music(5, ay, fm, sid)
    entries[0] = (music, 0)
    bank = gs.assemble(entries, [music, ay, fm, sid])
    # the bytes the cartridge should get over one pass of the loop, and when
    pass_bytes = bytes([7, 0xFE, 8, 15, 0, 0xAC])
    return bank, pass_bytes


FM_PASS = [(0x30, 0x40), (0x10, 0x20), (0x20, 0x18), (0x20, 0x08)]
SID_PASS = [(0x00, 0x25), (0x01, 0x1C), (0x04, 0x11), (0x04, 0x10)]


def sid_player_checks():
    """Built with XSID=1 (and XSID_BASE): a SID there is found and gets the
    SID stream; with none, the other device plays."""
    base_addr = int(os.environ.get("XSID_BASE", "0xFF40"), 16)
    sym = symbols(os.path.join(BUILD, "SPUTM.map"))
    bank, _ = make_music_bank()
    for fitted in (True, False):
        m = coco3sim.Machine()
        m.fm_present = True
        m.io[0x7F] = 0x33                      # Multi-Pak: the floppy's slot 4
        if fitted:
            m.sid_base = base_addr
        m.analog["rx"] = m.analog["ry"] = 32.5
        base = BANK_BLOCK * 0x2000
        m.ram[base:base + len(bank)] = bank
        sim = coco3sim.Sim(m)
        sim.boot_like_disk_basic()
        with open(os.path.join(BUILD, "SPUTM.BIN"), "rb") as f:
            _segs, exec_addr = sim.loadm(f.read())
        sim.start(exec_addr)
        sim.run_frames(300)
        dev = m.read_byte(sym["_sound_music_device"])
        if not fitted:
            check(dev == 2, "no SID fitted: the SuperSprite FM+ is used")
            continue
        check(dev == 3, "xSID found")
        init = {(r, v) for _t, r, v in m.sid_log}
        check(all((r, 0) in init for r in range(25)), "SID silenced at start-up")
        m.sid_log = []
        m.fm_log = []
        m.keys_down = {(0, 1)}                  # 'a': music
        sim.run_frames(2)
        m.keys_down = set()
        sim.run_frames(40)
        got = [(r, v) for _t, r, v in m.sid_log]
        passes = len(got) // len(SID_PASS)
        check(passes >= 6 and got[:passes * len(SID_PASS)] == SID_PASS * passes,
              f"the SID gets the SID stream, looping ({passes} passes)")
        check(not m.fm_log, "nothing to the YM2413 while the SID plays")
        m.keys_down = {(6, 2)}                  # BREAK
        sim.run_frames(2)
        m.keys_down = set()
        sim.run_frames(4)
        tail = {(r, v) for _t, r, v in m.sid_log[-4:]}
        check(tail == {(0x04, 0), (0x0B, 0), (0x12, 0), (0x18, 0)}, "stopping: gates off, volume 0")
        check(m.sid_off_slot == 0, "the SID only touched with its Multi-Pak slot picked")
        check(m.io[0x7F] == 0x33, "the Multi-Pak's slot put back")


def music_player_checks():
    sym = symbols(os.path.join(BUILD, "SPUTM.map"))
    bank, pass_bytes = make_music_bank()
    m = coco3sim.Machine()
    m.analog["rx"] = m.analog["ry"] = 32.5
    base = BANK_BLOCK * 0x2000
    m.ram[base:base + len(bank)] = bank
    sim = coco3sim.Sim(m)
    sim.boot_like_disk_basic()
    with open(os.path.join(BUILD, "SPUTM.BIN"), "rb") as f:
        _segs, exec_addr = sim.loadm(f.read())
    sim.start(exec_addr)
    sim.run_frames(300)
    check(m.read_byte(sym["_m9_bank_ok"]) == 1 and m.read_byte(sym["_m9_num_available"]) == 1,
          "player accepts the bank: one track available")
    init = bytes(v for _t, v in m.ssc_log)
    check(m.ssc_resets == 1 and init == bytes([0xAF, 7, 0xFF, 8, 0, 9, 0, 10, 0]),
          f"cartridge reset, direct sound-chip mode, all silent ({init.hex(' ')})")
    if os.environ.get("SSC_MUSIC", "0") != "1":
        check(m.read_byte(sym["_sound_music_device"]) == 1, "the cartridge is the sound device without an FM+")
        return

    def press(k):
        m.keys_down = {(k // 8, k % 8)}
        sim.run_frames(2)
        m.keys_down = set()

    def byte(name):
        return m.read_byte(sym[name])

    m.ssc_log = []
    press(1)                                    # 'a': music
    sim.run_frames(40)
    got = bytes(v for _t, v in m.ssc_log)
    passes = len(got) // len(pass_bytes)
    check(passes >= 6 and got[:passes * len(pass_bytes)] == pass_bytes * passes,
          f"cartridge gets the stream's writes, looping ({passes} passes)")
    check(byte("_sound_music_on") == 1 and byte("_sound_mux") == 1 and m.io[0x03] & 0x08,
          "speaker on the cartridge while music plays")
    gaps = [b - a for (a, _), (b, _) in zip(m.ssc_log, m.ssc_log[1:])]
    check(min(gaps) >= m.ssc_busy_cycles, f"never writes while the cartridge is busy (gap {min(gaps)} cycles)")

    m.keys_down = {(6, 2)}                      # BREAK
    sim.run_frames(2)
    m.keys_down = set()
    sim.run_frames(10)
    tail = bytes(v for _t, v in m.ssc_log[-6:])
    check(byte("_sound_music_on") == 0 and tail == bytes([8, 0, 9, 0, 10, 0]),
          "stopping silences all three AY channels")
    check(byte("_sound_mux") == 0, "speaker off the cartridge")


def fm_converter_checks():
    f, block = fmmusic.fnum_block(440.0)
    got = f * fmmusic.SAMPLE_HZ / (1 << (19 - block))
    check(f < 512 and abs(got - 440) < 1, f"A4 is F-number {f}, block {block} ({got:.1f} Hz)")
    check(fmmusic.attenuation(1.0) == 0 and fmmusic.attenuation(0.5) == 2 and fmmusic.attenuation(0) == 15,
          "YM2413 attenuation in 3 dB steps")


def fm_player_checks():
    sym = symbols(os.path.join(BUILD, "SPUTM.map"))
    bank, _ = make_music_bank()
    m = coco3sim.Machine()
    m.fm_present = True
    m.analog["rx"] = m.analog["ry"] = 32.5
    base = BANK_BLOCK * 0x2000
    m.ram[base:base + len(bank)] = bank
    sim = coco3sim.Sim(m)
    sim.boot_like_disk_basic()
    with open(os.path.join(BUILD, "SPUTM.BIN"), "rb") as f:
        _segs, exec_addr = sim.loadm(f.read())
    sim.start(exec_addr)
    sim.run_frames(300)
    if os.environ.get("SUPERSPRITE_VM", "1") != "1":
        # built without SuperSprite support: a fitted one is left alone
        check(m.read_byte(sym["_sound_music_device"]) != 2, "SuperSprite FM+ ignored (SUPERSPRITE_VM=0)")
        check(not m.fm_log, "nothing written to the YM2413")
        return
    check(m.read_byte(sym["_sound_music_device"]) == 2, "SuperSprite FM+ found")
    check(not m.ssc_log, "nothing sent to the Speech/Sound Cartridge's port")
    init = [(r, v) for _t, r, v, _g in m.fm_log]
    check((0x0E, 0) in init and all((0x20 + ch, 0) in init for ch in range(9)), "YM2413 silenced at start-up")
    m.fm_log = []
    m.keys_down = {(0, 1)}                      # 'a': music
    sim.run_frames(2)
    m.keys_down = set()
    sim.run_frames(40)
    got = [(r, v) for _t, r, v, _g in m.fm_log]
    passes = len(got) // len(FM_PASS)
    check(passes >= 6 and got[:passes * len(FM_PASS)] == FM_PASS * passes,
          f"YM2413 gets the FM stream, looping ({passes} passes)")
    check(min(g for *_, g in m.fm_log) >= 6, "register number held at least 3.4 us before the value")
    gaps = [b[0] - a[0] for a, b in zip(m.fm_log, m.fm_log[1:])]
    check(min(gaps) >= 42, f"at least 23.5 us after each value ({min(gaps)} cycles)")
    check(m.read_byte(sym["_sound_mux"]) == 1, "speaker on the cartridge")
    m.keys_down = {(6, 2)}                      # BREAK
    sim.run_frames(2)
    m.keys_down = set()
    sim.run_frames(5)
    tail = [(r, v) for _t, r, v, _g in m.fm_log[-10:]]
    check(tail == [(0x0E, 0)] + [(0x20 + ch, 0) for ch in range(9)], "stopping keys every channel off")


def main():
    music_converter_checks()
    music_player_checks()
    fm_converter_checks()
    fm_player_checks()
    if os.environ.get("XSID", "0") == "1":
        sid_player_checks()
    print(f"{failures} failure(s)")
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
