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
3. Music: aymusic.py's pitch finding and stream encoding, and a made-up
   stream played on the simulated CoCo: the bytes the Speech/Sound
   Cartridge receives, the loop, the speaker switching to the DAC for an
   effect and back, and silence when stopped.
4. FM music: fmmusic.py's note and volume maths, and with a SuperSprite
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
import zlib

import numpy as np

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
sys.path.insert(0, os.path.join(ROOT, "tools", "coco3"))

import aymusic  # noqa: E402
import fmmusic  # noqa: E402
import coco3sim  # noqa: E402
import gamesound as gs  # noqa: E402
import paula  # noqa: E402
import v2a_recipes  # noqa: E402

BUILD = os.path.join(ROOT, os.environ.get("SPUTM_BUILD", os.path.join("build", "coco3")), "m9")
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
    sim.run_frames(300)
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


# ---- 3. music ------------------------------------------------------------------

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
    """a: a short recording; b: a looping music stream."""
    entries = [None] * gs.NUM_SOUNDS
    rec = gs.Sample(bytes(((i * 7) % 64) << 2 | 2 for i in range(3000)), gs.NO_LOOP)
    sa = gs.Script(5)
    sa.play(rec)
    sa.op(gs.OP_END)
    body = bytes([2, 7, 0xFE, 8, 15]) + bytes([0x83]) + bytes([1, 0, 0xAC]) + bytes([0x82]) + bytes([0xFF])
    ay = gs.Stream(bytes([5, 1]) + struct.pack(">H", 4) + body)
    fm_body = bytes([3, 0x30, 0x40, 0x10, 0x20, 0x20, 0x18]) + bytes([0x84]) + bytes([1, 0x20, 0x08]) + bytes([0xFF])
    fm = gs.Stream(bytes([5, 1]) + struct.pack(">H", 4) + fm_body)
    sid_body = bytes([3, 0x00, 0x25, 0x01, 0x1C, 0x04, 0x11]) + bytes([0x83]) + bytes([1, 0x04, 0x10]) + bytes([0xFF])
    sid = gs.Stream(bytes([5, 1]) + struct.pack(">H", 4) + sid_body)
    music = gs.Music(5, ay, fm, None, sid)
    entries[0] = (sa, 0)
    entries[1] = (music, 1)
    bank = gs.assemble(entries, [sa, music, ay, fm, sid], [rec], RATE)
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
        m.keys_down = {(0, 2)}                  # 'b': music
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
    press(2)                                    # 'b': music
    sim.run_frames(40)
    got = bytes(v for _t, v in m.ssc_log)
    passes = len(got) // len(pass_bytes)
    check(passes >= 6 and got[:passes * len(pass_bytes)] == pass_bytes * passes,
          f"cartridge gets the stream's writes, looping ({passes} passes)")
    check(byte("_sound_music_on") == 1 and byte("_sound_mux") == 1 and m.io[0x03] & 0x08,
          "speaker on the cartridge while music plays")
    gaps = [b - a for (a, _), (b, _) in zip(m.ssc_log, m.ssc_log[1:])]
    check(min(gaps) >= m.ssc_busy_cycles, f"never writes while the cartridge is busy (gap {min(gaps)} cycles)")

    press(1)                                    # 'a': an effect over the music
    sim.run_frames(2)
    check(byte("_sound_mux") == 0 and not m.io[0x03] & 0x08, "speaker on the DAC during the effect")
    n = len(m.ssc_log)
    sim.run_frames(40)
    check(byte("_sound_state") == 0 and byte("_sound_mux") == 1 and m.io[0x03] & 0x08,
          "back on the cartridge after the effect")
    check(len(m.ssc_log) > n, "music kept going during the effect")

    m.keys_down = {(6, 2)}                      # BREAK
    sim.run_frames(2)
    m.keys_down = set()
    sim.run_frames(10)
    tail = bytes(v for _t, v in m.ssc_log[-6:])
    check(byte("_sound_music_on") == 0 and tail == bytes([8, 0, 9, 0, 10, 0]),
          "stopping silences all three AY channels")
    check(byte("_sound_mux") == 0, "speaker back on the DAC")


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
    m.keys_down = {(0, 2)}                      # 'b': music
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
    converter_checks()
    player_checks()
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
