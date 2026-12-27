#!/usr/bin/env python3
"""Saved games (diskio_coco.c, savefs.c, savewrite.c), run on the 6809 in the
headless harness, with the floppy replaced by RS-DOS disk images that can be
made to fail; the files written are read back with tools/coco3/mkdsk.py.
Needs no game data:

    make -f Makefile.coco3 GAME=mm BUILD=<dir> <dir>/m5/eng-mm/img/images.json
    SPUTM_BUILD=<dir> GAME=mm python3 tests/coco3/test_save.py

With --state, for GAME=monkey, loom or indy3 (after m5lfldisks; needs the
game's disks, about ten minutes): the game is played into a room, saved,
restarted and loaded again, and everything a saved game keeps is compared.
STATE_FRAMES is when to save.

This program is free software: you can redistribute it and/or modify
it under the terms of the GNU General Public License as published by
the Free Software Foundation, either version 3 of the License, or
(at your option) any later version.
"""

import glob
import os
import random
import sys

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "tools", "coco3"))
import mkdsk      # noqa: E402
import simengine  # noqa: E402

# (DST in the heap's first block: the Passport build has code in the next)
STOP, STACK, SRC, DST = 0x0100, 0x05F0, 0xC000, 0x9000


SIZE = 35 * 18 * 256
INSERT = "Insert an RS-DOS save disk. Press a key"
ERROR = "Save disk error. Press a key"
NAMES = {"zak": "ZAK%02d.SAV", "mm": "MANIAC%02d.SAV",
         "loom": "LOOM%02d.SAV", "indy3": "INDY%02d.SAV", "monkey": "MONKEY%02d.SAV"}


def user_disk(files):
    """A DSKINI'd disk with the user's own files on it."""
    mkdsk.TRACKS, mkdsk.SIDES = 35, 1
    disk = mkdsk.Disk()
    mkdsk.format_decb(disk)
    for name, data in files.items():
        mkdsk.add_decb_file(disk, name, data)
    mkdsk.TRACKS, mkdsk.SIDES = 40, 2
    return bytearray(disk.data)


class Save:
    def __init__(self):
        blank = os.path.join(simengine.BUILD, "img", "_blank")
        open(blank, "wb").close()
        self.e = simengine.Engine([blank])
        self.m, self.cpu, self.sym = self.e.m, self.e.sim.cpu, self.e.sym
        self.drives, self.drive = [bytearray(mkdsk.blank_rsdos()), None], 0
        self.prompts, self.writes, self.fail_write, self.fail_reads = [], 0, None, {}
        self.protected, self.on_prompt = False, None
        self.hooks = {self.sym["_fdc_read"]: self.read, self.sym["_fdc_write"]: self.write,
                      self.sym["_fdc_motor_off"]: lambda: self.ret(0),
                      self.sym["_fdc_select"]: self.select,
                      self.sym["_fdc_ready"]: lambda: self.ret(self.drives[self.drive] is not None),
                      self.sym.get("_engine_prompt_far", self.sym["_engine_prompt"]): self.prompt}
        self.m.write_byte(self.sym["_gamedisk_current"], 1)        # a game disk is in

    @property
    def disk(self):
        return self.drives[0]

    @disk.setter
    def disk(self, image):
        self.drives[0] = image

    def select(self):
        self.drive = self.arg(0) & 1
        self.m.write_byte(self.sym["_fdc_drive"], self.drive)
        self.ret(0)

    def arg(self, k):
        return self.m.read_word(self.cpu.system_stack_pointer.value + 2 + 2 * k)

    def ret(self, value):
        self.e.ret(value)

    def transfer(self):
        track, side, sector, block = (self.arg(k) & 0xFF for k in range(4))
        at = ((track * 18 + sector - 1) * 256 if side == 0 and track < 35 else None)
        return at, block * 0x2000 + self.arg(4)

    def read(self):
        at, ram = self.transfer()
        disk = self.drives[self.drive]
        if at is None or disk is None:
            return self.ret(0x10)
        if self.fail_reads.get(at // 256, 0):
            self.fail_reads[at // 256] -= 1
            return self.ret(8)
        self.m.ram[ram:ram + 256] = disk[at:at + 256]
        self.ret(0)

    def write(self):
        at, ram = self.transfer()
        assert at is not None, "a write off the disk"
        self.writes += 1
        status = 0x40 if self.protected else 8 if self.writes == self.fail_write else 0
        self.m.write_byte(self.sym["_fdc_last"], status)
        if not status:
            self.drives[self.drive][at:at + 256] = bytes(self.m.ram[ram:ram + 256])
        self.ret(status)

    def prompt(self):
        a, s = self.arg(0), ""
        while self.m.read_byte(a):
            s += chr(self.m.read_byte(a))
            a += 1
        self.prompts.append(s)
        assert len(self.prompts) < 40, self.prompts[-3:]
        if self.on_prompt:
            self.on_prompt(s)
        self.ret(0)

    def call(self, name, *args):
        sp = STACK - 2 * len(args) - 2
        self.m.write_word(sp, STOP)
        for k, v in enumerate(args):
            self.m.write_word(sp + 2 + 2 * k, v)
        self.cpu.system_stack_pointer.set(sp)
        self.cpu.program_counter.set(self.sym[name + "_far"])
        for _ in range(20_000_000):
            pc = self.cpu.program_counter.value
            if pc == STOP:
                return self.cpu.accu_d.value
            if pc in self.hooks:
                self.hooks[pc]()
            else:
                self.e.sim.step()
        raise AssertionError(name + " did not return")

    def put(self, at, data):
        for i, b in enumerate(data):
            self.m.write_byte(at + i, b)

    def save(self, slot, data, fail_write=None):
        self.writes, self.fail_write = 0, fail_write
        self.m.write_byte(self.sym["_diskio_save_slot"], slot)
        self.call("_diskio_open_for_writing")
        for off in range(0, len(data), 700):     # (through a buffer: RAM is small)
            self.put(SRC, data[off:off + 700])
            self.call("_diskio_write", SRC, len(data[off:off + 700]))
        self.call("_diskio_close_for_writing", SRC, 0)
        self.fail_write = None

    def load(self, slot, glitch=False):
        self.put(SRC - 16, b"MM.SAV.%c\0" % (48 + slot))
        self.call("_diskio_open_for_reading", SRC - 16, 0)
        got = bytearray()

        def take(n):
            self.call("_diskio_read", DST, n)
            got.extend(self.m.read_byte(DST + i) for i in range(n))

        take(8)
        if self.call("_diskio_verify_save") & 0xFF:
            return None
        length = self.m.read_word(self.sym["_s_len"])
        if glitch:                      # one read fails after the check
            g = self.m.read_byte(self.sym["_sv_chain"])
            sector = (g // 2 + (g // 2 >= 17)) * 18 + g % 2 * 9
            self.fail_reads = {sector + 1: 1}
        while len(got) < length:
            take(min(700, length - len(got)))
        return bytes(got)

    def exists(self, slot):
        self.put(SRC - 16, b"MM.SAV.%c\0" % (48 + slot))
        return self.call("_diskio_file_exists", SRC - 16) & 0xFF

    def files(self, drive=0):
        return mkdsk.read_decb(bytes(self.drives[drive]))


def check(ok, what):
    print(("ok   " if ok else "FAIL ") + what)
    if not ok:
        check.failed = True


class Game:
    """The whole engine running a v3 or v4 game, with a save disk."""

    def __init__(self):
        import glob
        self.name = os.environ["GAME"]
        d = os.path.join(simengine.BUILD, "..", self.name)
        disks = sorted(glob.glob(os.path.join(d, "lfl-disk-*.dsk")))   # the Passport's
        self.e = simengine.Engine(disks or [os.path.join(d, "lfl-boot.dsk")] +
                                  sorted(glob.glob(os.path.join(d, "lfl-data-*.dsk"))))
        self.m, self.cpu, self.sym = self.e.m, self.e.sim.cpu, self.e.sym
        self.disk = bytearray(mkdsk.blank_rsdos())
        self.save_in = False
        self.e.hooks[self.sym["_fdc_read"]] = lambda: self.sector(False)
        self.e.hooks[self.sym["_fdc_write"]] = lambda: self.sector(True)
        self.e.hooks[self.sym["_engine_prompt_far"]] = self.prompt

    def prompt(self):
        a = self.m.read_word(self.cpu.system_stack_pointer.value + 2)
        text = bytearray()
        while self.m.read_byte(a):
            text.append(self.m.read_byte(a))
            a += 1
        self.save_in = b"save disk" in text
        self.e.ret(0)

    def sector(self, write):
        if not self.save_in:
            self.e.sim.step()                  # a game disk: the engine's own way
            return
        arg = lambda k: self.m.read_word(self.cpu.system_stack_pointer.value + 2 + 2 * k)
        track, side, sector, block = (arg(k) & 0xFF for k in range(4))
        at, ram = (track * 18 + sector - 1) * 256, block * 0x2000 + arg(4)
        if side or track >= 35:
            assert not write
            return self.e.ret(0x10)
        if write:
            self.disk[at:at + 256] = bytes(self.m.ram[ram:ram + 256])
        else:
            self.m.ram[ram:ram + 256] = self.disk[at:at + 256]
        self.e.ret(0)

    def run(self, frames=None, until=None, skip=True):
        sim, m, cpu = self.e.sim, self.m, self.cpu
        target = None if frames is None else sim.frame + frames
        while target is None or sim.frame < target:
            while cpu.cycles < sim.next_vsync:
                pc = cpu.program_counter.value
                if pc == until:
                    return
                hook = self.e.hooks.get(pc)
                if hook and (pc >= 0x6000 or pc < 0x2000):
                    hook()
                    cpu.cycles += 200
                    continue
                sim.step()
                if m.firq_pending & m.firq_mask and m.init0 & 0x10 and not cpu.F:
                    sim.take_firq()
                elif m.irq_pending & m.irq_mask & 0x08 and m.init0 & 0x20 and not cpu.I:
                    sim.take_irq()
            sim.next_vsync += simengine.coco3sim.CYCLES_PER_FRAME
            sim.frame += 1
            m.irq_pending |= 0x08
            wanted = m.read_byte(self.sym["_gamedisk_wanted"])
            if wanted and wanted <= len(self.e.disks):
                self.e.current = wanted - 1
                self.save_in = False
                m.write_byte(self.sym["_input_key_pressed"], 13)
            elif skip and frames and sim.frame % 400 == 0:      # skip the cut scenes
                m.write_byte(self.sym["_input_key_pressed"], 27)
            if self.e.byte("_engine_error"):
                raise AssertionError("engine error %d" % self.e.byte("_engine_error"))

    def call(self, name, arg, save_disk=True):
        """Between two cycles of the main loop, call a function of vm.c."""
        here = self.sym["_script_run_cycle_far"]
        self.run(until=here)
        sp = self.cpu.system_stack_pointer.value
        self.m.write_word(sp - 4, STOP)
        self.m.write_word(sp - 2, arg)
        self.cpu.system_stack_pointer.set(sp - 4)
        self.cpu.program_counter.set(self.sym[name + "_far"])
        if save_disk:
            self.save_in = True
            self.m.write_byte(self.sym["_gamedisk_current"], 0xFF)   # the save disk is in
        self.run(until=STOP)
        value = self.cpu.accu_d.value & 0xFF
        self.cpu.system_stack_pointer.set(sp)
        self.cpu.program_counter.set(here)
        return value

    def at(self, name, bank=None, off=0):
        """Where a symbol is in RAM, whatever is mapped now."""
        a = self.sym[name] + off
        if a < 0x2000:
            return 0x39 * 0x2000 + a
        if a < 0x6000:
            return (0x18 + 2 * bank) * 0x2000 + a - 0x2000
        return (0x3B if a < 0x8000 else 0x3F) * 0x2000 + a % 0x2000

    def regions(self):
        """name: (RAM address, length) of what a saved game must keep."""
        r = {"object mirror": (self.at("_vm_state"), 1000),
             "variables 0-255": (self.at("_vm_state", off=1000), 512),
             "object table": (0x3E * 0x2000, 4000),
             "script locals": (self.at("_v3_locals", 1), 20 * 32),
             "actors": (self.at("_actors"), 676),
             "local actors": (self.at("_local_actors"), 20),
             "actor animation": (self.at("_local_actors", off=30), 1030),
             "walk state": (self.at("_walk_v3", 2), 250),
             "sentences": (self.at("_sentence_stack"), 1),
             "userput": (self.at("_v3_userput"), 1),
             "interface state": (self.at("_ui_state"), 1),
             "room colours": (self.at("_pal_src"), 16),
             "screen top and bottom": (self.at("_v3_screen_top"), 1),
             "screen bottom": (self.at("_v3_screen_bottom"), 1),
             "camera target": (self.at("_camera_target"), 2)}
        # (Monkey Island's names are past its variables: memmap.h, V4_NAMES_AT)
        r["new names"] = (self.at("_new_names", 0), {"indy3": 12 * 20, "loom": 8 * 16}[self.name]) \
            if self.name != "monkey" else \
            (0x34 * 0x2000 + 0x1C40, 256 if "_v3_text_under" in self.sym else 960)
        if self.name == "monkey":
            r["variables 256-799"] = (0x34 * 0x2000 + 0x1800, 544 * 2)
            r["box scales"] = (self.at("_walk_scale_slots"), 12)
            r["bit variables"] = (self.at("_v3_bitvars", 1), 256)
        return r

    def press(self, key, frames=120):
        self.m.write_byte(self.sym["_input_key_pressed"], key if isinstance(key, int) else ord(key))
        self.run(frames, skip=False)

    def objects(self):
        """Where the room's objects are: drawObject moves them."""
        ram, got = self.m.ram, b""
        for i in range(self.m.ram[self.at("_num_objects")]):
            page = ram[self.at("_obj_page", off=i)]
            o = 0x22 * 0x2000 + page * 256 + ram[self.at("_obj_offset", off=i)]
            got += bytes(ram[o + 7:o + 9])
        return got

    def playing(self):
        """The music, or else the PCjr effect, that is sounding."""
        ram = self.m.ram
        music, effect = ram[self.at("_music_id")], ram[self.at("_effect_id")]
        if ram[self.at("_sound_music_on")] and music != 0xFF:
            return music
        return effect if ram[self.at("_pcjr_fx_on", 4)] else 0xFF

    def heap_text(self, pointer):
        a, s = 0x39 * 0x2000 + pointer, b""
        while self.m.ram[a]:
            s += bytes([self.m.ram[a]])
            a += 1
        return s

    def snapshot(self):
        ram = self.m.ram
        word = lambda a: ram[a] * 256 + ram[a + 1]
        got = {k: bytes(ram[a:a + n]) for k, (a, n) in self.regions().items()}
        tab = self.at("_v3_str_tab")
        strings = []
        for i in range(14):
            p = word(tab + 4 * i + 2)
            if p:
                a = 0x39 * 0x2000 + p
                strings.append((ram[tab + 4 * i], bytes(ram[a:a + ram[tab + 4 * i + 1] + 3])))
        got["strings"] = sorted(strings)
        names = self.at("_vm_state", off=self.verb_names)
        got["verb names"] = [word(names + 2 * i) and self.heap_text(word(names + 2 * i))
                             for i in range(self.max_verbs)]
        got["moved objects"] = self.objects()
        return got


def game_state():
    import re
    g = Game()
    root = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "src")
    header = open(os.path.join(root, "vm.h")).read()
    counts = re.findall(r"define MAX_VERBS\s+(\d+)", header)
    g.max_verbs = int(counts[("monkey", "indy3", "loom").index(g.name)])
    # struct vm: objects, variables, 3 bytes, 6 slot arrays, pc, timers,
    # 7 cutscene bytes, then the verbs' 13 byte arrays before their names
    g.verb_names = 1000 + 512 + 3 + 6 * 20 + 40 + 80 + 7 + 13 * g.max_verbs
    g.run(int(os.environ.get("STATE_FRAMES", 9000 if g.name == "monkey" else 6000)))
    ram = g.m.ram
    for k, (a, n) in g.regions().items():      # something to lose, where nothing looks
        if k == "object table":
            ram[a + 3600:a + 3608] = b"\x5a\x01\x80\x21\x33\x44\x55\x66"
        elif k == "variables 256-799":
            ram[a + 2:a + 4] = b"\x12\x34"
            ram[a + n - 2:a + n] = b"\xbe\xef"
        elif k == "bit variables":
            ram[a + 250:a + 256] = b"\x81\x42\x24\x18\xff\x01"
        elif k == "script locals":
            ram[a + n - 4:a + n] = b"\xca\xfe\x12\x34"
        elif k == "new names":
            if g.name == "monkey":
                ram[a:a + n] = b"".join(bytes([3, i]) + b"object %d\0" % i
                                        for i in range(1, n // 13)).ljust(n, b"\0")
            else:
                size = n // (8 if g.name == "loom" else 12)
                ram[a + n - size:a + n] = bytes([9, 9]) + b"x" * (size - 3) + b"\0"
    ram[g.at("_pal_src", off=3)] = 12          # setPalColor, screen(), a pan
    ram[g.at("_v3_screen_bottom")] -= 8
    ram[g.at("_camera_target", off=1)] += 8
    if g.name == "monkey":
        a = g.at("_walk_scale_slots")
        ram[a:a + 4] = b"\x40\x20\x80\x60"
    count = ram[g.at("_num_objects")]
    for i in (0, count - 1):                   # drawObject
        page = ram[g.at("_obj_page", off=i)]
        o = 0x22 * 0x2000 + page * 256 + ram[g.at("_obj_offset", off=i)]
        ram[o + 7] ^= 3
    for i in range(1, 100):                     # and something sounding, for longer
        g.call("_sound_play", i, save_disk=False)   # than the game takes to save
        g.run(300, skip=False)
        if g.playing() == i:
            break
    sound = g.playing()
    check(sound != 0xFF, "a sound is playing")
    print("    sound playing: %d, objects in the room: %d" % (sound, count))
    check(g.call("_vm_save_game", 1) == 0, "the game saves")
    for name, data in mkdsk.read_decb(bytes(g.disk)).items():
        print("    %s: %d bytes written" % (name, len(data)))
    before = g.snapshot()
    g.m.write_byte(g.sym["_vm_flags"], g.m.read_byte(g.sym["_vm_flags"]) | 1)
    g.run(1500)
    after = g.snapshot()
    check(g.playing() != sound, "restart stops the sound (%d)" % g.playing())
    for k in ("object table", "variables 256-799", "bit variables", "new names",
              "room colours", "screen bottom", "box scales"):
        if k in before:
            check(after[k] != before[k], "restart clears the " + k)
    check(g.call("_vm_load_game", 1) == 0, "the game loads")
    loaded = g.snapshot()
    again = g.playing()                        # (an effect may be over within a second)
    for _ in range(12):
        g.run(5, skip=False)
        again = sound if sound in (again, g.playing()) else g.playing()
    check(again == sound, "the sound plays again (%d, was %d)" % (again, sound))
    for k in before:
        same = loaded[k] == before[k]
        check(same, "kept: " + k)
        if not same and isinstance(before[k], bytes):
            diff = [i for i in range(len(before[k])) if before[k][i] != loaded[k][i]]
            print("    %d bytes differ, first at %s" % (len(diff), diff[:8]))
        elif not same:
            print("    ", before[k], "\n    ", loaded[k])
    g.run(600)
    check(not g.e.byte("_engine_error"), "and runs on")
    if g.name == "monkey" and g.m.ram[g.at("_vm_state", off=1050)] | g.m.ram[g.at("_vm_state", off=1306)]:
        menu_state(g)          # (not on the Passport's selection screen: no menu)
    png = os.environ.get("STATE_PNG")
    if png:
        simengine.coco3sim.save_png(g.m, png)


def menu_state(g):
    """Monkey's F1 menu, by the keys: save, load, restart."""
    ram = g.m.ram
    marker = 0x34 * 0x2000 + 0x1800 + 2 * 500
    shot = os.environ.get("MENU_PNG")

    def picture(n):
        if shot:
            simengine.coco3sim.save_png(g.m, "%s%d.png" % (shot, n))

    def put(value):
        ram[marker:marker + 2] = bytes(value)

    def get():
        return bytes(ram[marker:marker + 2])

    g.save_in = True
    g.m.write_byte(g.sym["_gamedisk_current"], 0xFF)
    put(b"\x11\x22")
    g.press(0x90)                              # F1
    picture(1)
    g.press("x")
    check(get() == b"\x11\x22", "menu: another key goes back")
    g.press(0x90)
    g.press("s")
    picture(2)
    g.press("2", 600)
    picture(3)
    g.press("y", 600)                          # (slot 2 is free: any key)
    put(b"\x33\x44")
    g.press(0x90)
    g.press("l")
    picture(4)
    g.press("2", 900)
    picture(5)
    check(get() == b"\x11\x22", "menu: save then load brings the game back (%r)" % get())
    check(not g.e.byte("_engine_error"), "menu: no engine error")
    g.press(0x90)
    g.press("r")
    picture(6)
    g.press("y", 900)
    picture(7)
    check(get() == b"\0\0", "menu: restart starts again (%r)" % get())
    check(not g.e.byte("_engine_error"), "menu: and runs on")


def main():
    if "--state" in sys.argv:
        game_state()
        sys.exit(1 if getattr(check, "failed", False) else 0)
    rng = random.Random(1)
    game = os.environ.get("GAME", "mm")
    if game == "monkey" and glob.glob(os.path.join(os.environ.get("SPUTM_BUILD", ""), "m5", game, "lfl-disk-*.dsk")):
        NAMES[game] = "PASSPT%02d.SAV"            # the Passport sampler
    name = lambda slot: NAMES[game] % slot
    data = lambda n=3000: bytes(rng.randrange(256) for _ in range(n))
    theirs = {"HELLO.BAS": data(700), "BIG.BIN": data(20000), "A.TXT": data(1), "FULL.DAT": data(2304)}

    def intact(s, drive=0):
        files = s.files(drive)          # (checks the whole file system)
        return all(files.get(k) == v for k, v in theirs.items())

    s = Save()
    s.disk = user_disk(theirs)
    a, b = data(), data()
    check(not s.exists(1), "no save yet")
    s.save(1, a)
    check(s.load(1) == a and s.exists(1) and not s.prompts, "a save loads back")
    f = s.files()
    check(len(f[name(1)]) == len(a) + 2 and f[name(1)][:-2] == a and
          f[name(1)][-2:] == (sum(a) & 0xFFFF).to_bytes(2, "big"),
          "%s in the directory: the stream and its sum, %d bytes" % (name(1), len(a) + 2))
    s.save(1, b)
    check(s.load(1) == b and len(s.files()) == 5 and intact(s), "saving over it; the user's files intact")
    free = lambda: s.disk[(17 * 18 + 1) * 256:(17 * 18 + 1) * 256 + 68].count(0xFF)
    before = free()
    for i in range(20):
        s.save(1, a)
    check(free() == before and intact(s), "no granules lost saving again and again")

    for n in (254, 255, 256, 257, 2302, 2303, 2304, 2305, 4606):
        d = data(n)
        s.save(2, d)
        check(s.load(2) == d and s.files()[name(2)][:-2] == d, "length %d" % n)

    s.save(1, b)
    good = bytes(s.disk)
    s.save(1, a)
    total = s.writes
    for n in range(1, total + 1):
        s.disk = bytearray(good)
        s.prompts = []
        s.save(1, a, fail_write=n)
        if n < total:                  # (the last write only frees the old chain)
            ok = s.files()[name(1)][:-2] == b and s.prompts == [ERROR]
            check(ok and intact(s), "write %d of %d fails: the old save stays" % (n, total))
        else:
            check(s.files()[name(1)][:-2] == a and not s.prompts and intact(s),
                  "the freeing write fails: the new save is there")

    s.disk, s.prompts = bytearray(good), []
    check(s.load(1, glitch=True) == b and s.prompts == [ERROR],
          "a passing read error is retried, not loaded as zeros")
    s.fail_reads = {}
    at = s.disk.find(b[512:768])
    s.disk[at + 9] ^= 1
    check(s.load(1) is None, "a changed byte is rejected")
    s.disk = bytearray(good)
    s.fail_reads = {at // 256: 99}
    check(s.load(1) is None, "an unreadable sector is rejected")
    s.fail_reads = {}

    s.disk, s.prompts, s.protected = bytearray(good), [], True
    s.save(1, a)
    s.protected = False
    check(s.prompts == ["Save disk write-protected. Press a key"] and s.disk == good, "write-protected")

    # disk full: two granules free
    full = dict(theirs, **{"FILL.BIN": data((68 - 1 - 9 - 1 - 1 - 2) * 2304)})
    s.disk, s.prompts = user_disk(full), []
    s.save(1, b)                                   # takes both
    check(s.load(1) == b and not s.prompts, "a save that just fits")
    was = s.files()
    s.save(1, data(2000))
    check(s.prompts == ["Save disk full. Press a key"] and s.files() == was, "disk full: nothing changed")
    s.prompts = []
    s.save(3, data(9000))
    check(s.prompts == ["Save disk full. Press a key"] and s.files() == was, "disk full midway: nothing changed")

    # every granule taken, by 68 small files: full (Disk BASIC's 72-entry
    # directory cannot fill before its 68 granules do)
    s.disk, s.prompts = user_disk({"F%d" % i: b"x" for i in range(68)}), []
    was = bytes(s.disk)
    s.save(1, b"q")
    check(s.prompts == ["Save disk full. Press a key"] and s.disk == was, "no granule free")
    s.disk, s.prompts = user_disk({"F%d" % i: b"x" for i in range(67)}), []
    s.save(1, b"q" * 100)                          # the last granule
    check(s.load(1) == b"q" * 100 and not s.prompts and len(s.files()) == 68, "the last granule is used")

    # disks that must not be written
    def refused(image, what):
        s.disk, s.prompts = bytearray(image), []
        fresh = user_disk(theirs)
        s.on_prompt = lambda text: s.drives.__setitem__(0, fresh)
        s.writes = 0
        was = bytes(image)
        held = s.disk
        s.save(1, a)
        s.on_prompt = None
        check(s.prompts == [INSERT] and bytes(held) == was and s.load(1) == a and intact(s),
              "refused: " + what)

    fat = (17 * 18 + 1) * 256
    dirs = fat + 256
    refused(data(SIZE), "random data")
    refused(bytes(SIZE), "an unformatted image of zeros")
    for what, offset, value in (("a FAT byte out of range", fat + 40, 0x90),
                                ("a chain into a free granule", fat + 0, 67),
                                ("two files in one granule", dirs + 32 + 13, 0),
                                ("an entry's first granule past the disk", dirs + 13, 200)):
        image = user_disk(theirs)
        image[offset] = value
        refused(image, what)
    image = user_disk({})
    image[0:7] = b"SPUTM\2Z"
    refused(image, "a game data disk whose track 17 looks blank")
    refused(user_disk({"SPUTM.DAT": b"x" * 100}), "a game boot disk")

    # two drives: the game disk in 0, the save disk in 1
    s = Save()
    s.drives = [bytearray(b"SPUTM" + bytes(SIZE - 5)), user_disk(theirs)]
    s.call("_gamedisk_forget")
    s.save(1, a)
    ok = s.load(1) == a and not s.prompts
    s.m.write_byte(s.sym["_gamedisk_current"], 1)   # a game disk was read again
    s.drive = 0
    s.m.write_byte(s.sym["_fdc_drive"], 0)
    s.save(1, b)
    check(ok and s.load(1) == b and not s.prompts and intact(s, 1), "the save disk in drive 1, twice, no prompt")

    s = Save()
    s.disk = user_disk({})
    kept = {}
    for slot in range(14):
        kept[slot] = data(rng.randrange(100, 3000))
        s.save(slot, kept[slot])
    check(all(s.load(k) == v for k, v in kept.items()) and
          sorted(s.files()) == sorted(name(k) for k in range(14)), "all 14 slots")
    s.disk = user_disk({})
    big = data(99 * 256 - 2)
    s.save(5, big)
    check(s.load(5) == big and s.files()[name(5)][:-2] == big, "a save of the largest size")
    sys.exit(1 if getattr(check, "failed", False) else 0)


if __name__ == "__main__":
    main()
