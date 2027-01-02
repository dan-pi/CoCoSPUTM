# CoCoSPUTM - SCUMM adventure game engine for the Tandy Color Computer 3
# Copyright (C) 2026 dan-pi and contributors.
#
# SPDX-License-Identifier: GPL-3.0-only

"""MAME backend compatible with fastsim.FastEngine for playtest/robot.py."""
import glob
import json
import os
import re
import shutil
import subprocess
import tempfile


def _parse_map(path):
    syms = {}
    with open(path, "r", encoding="utf-8", errors="replace") as f:
        for line in f:
            m = re.match(r"Symbol:\s+(\S+)\s+\(.*?\)\s+=\s+([0-9A-Fa-f]+)", line)
            if m:
                syms[m.group(1)] = int(m.group(2), 16)
    return syms


class _RamProxy:
    def __init__(self, eng):
        self._eng = eng

    def __getitem__(self, key):
        if isinstance(key, slice):
            start = key.start or 0
            stop = key.stop
            if stop is None or key.step not in (None, 1):
                raise ValueError("slice must have explicit stop and step 1")
            return self._eng._read_bytes(start, stop - start)
        return self._eng._read_bytes(key, 1)[0]

    def __setitem__(self, key, value):
        if isinstance(key, slice):
            start = key.start or 0
            self._eng._write_bytes(start, bytes(value))
        else:
            self._eng._write_bytes(key, bytes([value & 0xFF]))


class _MachineProxy:
    def __init__(self, eng):
        self._eng = eng
        self.ram = _RamProxy(eng)
        self.frame = 0
        self._buttons = 0

    @property
    def buttons(self):
        return self._buttons

    @buttons.setter
    def buttons(self, value):
        self._buttons = 1 if value else 0
        self._eng._cmd(f"B {self._buttons}")


class MameEngine:
    """Drop-in replacement for fastsim.FastEngine backed by live MAME."""

    def __init__(self, disks, cpu="coco3h", midi=False, fm=0, pal=False, sid=False, **_kw):
        gmc_slot = os.environ.get("SPUTM_MAME_GMC_SLOT")
        if gmc_slot is not None and gmc_slot not in ("1", "2", "3"):
            raise ValueError("SPUTM_MAME_GMC_SLOT must be 1, 2, or 3")
        build = os.environ["SPUTM_BUILD"]
        game = os.environ.get("GAME", "monkey")
        m5 = os.path.join(build, "m5")
        eng_dir = os.path.join(m5, f"eng-{game}")
        sputm_syms = _parse_map(os.path.join(m5, "SPUTM.map"))
        self.sym = _parse_map(os.path.join(eng_dir, "engine.map"))
        with open(os.path.join(eng_dir, "img", "images.json"), encoding="utf-8") as f:
            images = json.load(f)["images"]
        self.bank_blocks = {
            int(os.path.basename(i["file"])[4]): i["block"]
            for i in images
            if os.path.basename(i["file"]).startswith("bank")
        }

        self.m = _MachineProxy(self)
        self.pictures = []
        self._tmp = tempfile.mkdtemp(prefix="mamesim_")
        self._snap_dir = os.path.join(self._tmp, "snap")
        os.makedirs(self._snap_dir, exist_ok=True)
        in_fifo = os.path.join(self._tmp, "in.fifo")
        out_fifo = os.path.join(self._tmp, "out.fifo")
        os.mkfifo(in_fifo)
        os.mkfifo(out_fifo)

        boot_name = "PASS" if os.path.basename(disks[0]).startswith("lfl-disk-") else game.upper()
        env = os.environ.copy()
        env.update({
            "DISKS": ",".join(disks),
            "BOOT": os.environ.get("BOOT", boot_name),
            "LOADER_STATE": f"{sputm_syms['_loader_state']:X}",
            "ERROR": f"{self.sym['_engine_error']:X}",
            "WANTED": f"{self.sym['_gamedisk_wanted']:X}",
            "BRIDGE_IN": in_fifo,
            "BRIDGE_OUT": out_fifo,
        })
        bridge_lua = os.path.join(os.path.dirname(os.path.abspath(__file__)), "mame_bridge.lua")
        if gmc_slot:
            audio = ["-sound", "auto", "-throttle", "-speed", "1.0"]
            cartridges = [
                "-ext", "multi", f"-ext:multi:slot{gmc_slot}", "gmc",
                "-ext:multi:slot4", "fdc",
                "-ext:multi:slot4:fdc:wd17xx:0", "525qd",
            ]
        else:
            audio = ["-sound", "none", "-nothrottle"]
            cartridges = ["-ext:fdc:wd17xx:0", "525qd"]
        cmd = [
            "mame", cpu, "-video", "none", *audio,
            "-snapshot_directory", self._snap_dir,
            "-state_directory", self._tmp,
            *cartridges, "-flop1", disks[0],
            "-autoboot_script", bridge_lua,
        ]
        self._proc = subprocess.Popen(cmd, env=env, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        # Open in the matching order to avoid deadlock: Lua opens out_fifo ("w") then in_fifo ("r").
        self._rsp = open(out_fifo, "r", encoding="utf-8")
        self._req = open(in_fifo, "w", encoding="utf-8")
        ready = self._rsp.readline().strip()
        if not ready.startswith("READY"):
            self.close()
            raise RuntimeError(f"MAME bridge failed to boot: {ready!r}")
        self.m.frame = int(ready.split()[1])

    def _cmd(self, line):
        self._req.write(line + "\n")
        self._req.flush()
        ans = self._rsp.readline().strip()
        if not ans:
            raise RuntimeError("MAME bridge closed unexpectedly")
        return ans

    def _read_bytes(self, phys, count):
        out = bytearray()
        while count > 0:
            chunk = min(count, 256)
            ans = self._cmd(f"R {phys:X} {chunk}")
            out.extend(bytes.fromhex(ans))
            phys += chunk
            count -= chunk
        return bytes(out)

    def _write_bytes(self, phys, data):
        for off in range(0, len(data), 128):
            chunk = data[off:off + 128]
            ans = self._cmd(f"W {phys + off:X} {chunk.hex()}")
            if ans != "OK":
                raise RuntimeError(f"MAME write failed: {ans}")

    def at(self, name, bank=None, off=0):
        a = self.sym[name] + off
        if a < 0x2000:
            return 0x39 * 0x2000 + a
        if a < 0x6000:
            return self.bank_blocks[bank] * 0x2000 + a - 0x2000
        return (0x3B if a < 0x8000 else 0x3F) * 0x2000 + a % 0x2000

    def byte(self, name, off=0, bank=None):
        return self.m.ram[self.at(name, bank, off)]

    def put(self, name, value, off=0, bank=None):
        self.m.ram[self.at(name, bank, off)] = value

    def variable(self, n):
        objects = 1000 if os.environ.get("GAME", "zak") in ("loom", "indy3", "monkey") else 780
        a = self.at("_vm_state", off=objects)
        return self.m.ram[a + n] | self.m.ram[a + 256 + n] << 8

    def run(self, frames):
        ans = self._cmd(f"RUN {frames}")
        parts = ans.split()
        if parts[0] == "ERR":
            raise RuntimeError(f"engine error {parts[1]} at frame {parts[2]}")
        if parts[0] != "OK":
            raise RuntimeError(f"unexpected RUN reply: {ans}")
        self.m.frame = int(parts[1])

    def key(self, code):
        c = code if isinstance(code, int) else ord(code)
        self._cmd(f"KEY {c}")
        self.put("_input_key_pressed", c)

    def cursor(self, x, y):
        self.put("_input_cursor_x", x >> 8)
        self.put("_input_cursor_x", x & 0xFF, 1)
        self.put("_input_cursor_y", y)

    def snapshot(self):
        name = f"s{self.m.frame}"
        self._cmd(f"SNAP {name}")
        return name

    def restore(self, snap):
        self._cmd(f"LOAD {snap}")

    def picture(self):
        from PIL import Image
        before = set(glob.glob(os.path.join(self._snap_dir, "**", "*.png"), recursive=True))
        self._cmd("SHOT")
        after = set(glob.glob(os.path.join(self._snap_dir, "**", "*.png"), recursive=True))
        new = sorted(after - before)
        if not new:
            return Image.new("RGB", (320, 200))
        img = Image.open(new[-1]).convert("RGB")
        return img.resize((320, 200)) if img.size != (320, 200) else img

    def keep(self, note=""):
        self.pictures.append((f"{self.m.frame}: room {self.variable(4)} {note}", self.picture()))

    def sheet(self, path, columns=4):
        from PIL import Image, ImageDraw
        if not self.pictures:
            return
        w, h = 324, self.pictures[0][1].height + 16
        rows = (len(self.pictures) + columns - 1) // columns
        out = Image.new("RGB", (columns * w, rows * h), (60, 60, 60))
        draw = ImageDraw.Draw(out)
        for i, (text, image) in enumerate(self.pictures):
            x, y = i % columns * w, i // columns * h
            draw.text((x + 2, y), text, fill=(255, 255, 0))
            out.paste(image, (x, y + 12))
        out.save(path)
        self.pictures = []

    def close(self):
        try:
            if hasattr(self, "_req") and not self._req.closed:
                self._req.write("QUIT\n")
                self._req.flush()
                self._req.close()
        except OSError:
            pass
        for h in ("_rsp", "_proc"):
            obj = getattr(self, h, None)
            if obj is not None:
                try:
                    obj.close() if h == "_rsp" else obj.wait(timeout=3)
                except Exception:
                    pass
        shutil.rmtree(self._tmp, ignore_errors=True)
