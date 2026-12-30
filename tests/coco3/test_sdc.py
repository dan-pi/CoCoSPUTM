#!/usr/bin/env python3
# CoCoSPUTM - SCUMM adventure game engine for the Tandy Color Computer 3
# Copyright (C) 2026 dan-pi and contributors.
#
# SPDX-License-Identifier: GPL-3.0-only

"""CoCoSDC single-image LBA sector reads (_sdc_read_run in fdc_asm.asm)
against a register-level model of CoCoSDC Command Mode ($FF40-$FF4B).
Needs lwasm and lwlink; no game files.

    python3 tests/coco3/test_sdc.py
"""
import os
import re
import subprocess
import sys
import tempfile
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import sim6809  # noqa: E402

SOURCE = os.path.join(HERE, "..", "..", "src", "platform", "coco3", "fdc_asm.asm")
STUB = """        SECTION code
_cpu_is_6309    EXPORT
_cpu_is_6309    FCB     0
        ENDSECTION
"""


def build(tmp):
    stub = os.path.join(tmp, "stub.asm")
    with open(stub, "w") as f:
        f.write(STUB)
    script = os.path.join(tmp, "ld")
    with open(script, "w") as f:
        f.write("section code load 2000\nsection bss\n")
    objs = []
    for name, path in (("fdc", SOURCE), ("stub", stub)):
        objs.append(os.path.join(tmp, name + ".o"))
        subprocess.check_call(["lwasm", "--format=obj", "--define=COCOSDC_SD=1",
                               "-o", objs[-1], path])
    out = os.path.join(tmp, "out")
    subprocess.check_call(["lwlink", "--format=raw", "--script=" + script, "--map=" + out + ".map",
                           "-o", out] + objs)
    with open(out + ".map") as f:
        sym = {m[1]: int(m[2], 16) for m in re.finditer(r"Symbol: (\w+) \(.*\) = (\w+)", f.read())}
    with open(out, "rb") as f:
        return f.read(), sym


class CoCoSDCMachine:
    def __init__(self, code, sym, sector_fn, fail_lsn=None):
        self.sym = sym
        self.sector_fn = sector_fn
        self.fail_lsn = fail_lsn
        self.cpu = c = sim6809.CPU()
        c.m[0x2000:0x2000 + len(code)] = code
        self.ram = bytearray(0x40 * 0x2000)
        self.mmu4 = 0x10
        self.cmd_mode = False
        self.regs = [0] * 16
        self.buf = b""
        self.pos = 0
        self.status = 0
        self.poll_left = 0
        self.history = []

        c.read_hook = None
        orig_rd, orig_wr = c.rd, c.wr

        def rd(addr):
            v = self._read(addr)
            return orig_rd(addr) if v is None else v

        def wr(addr, val):
            if not self._write(addr, val):
                orig_wr(addr, val)

        c.rd, c.wr = rd, wr

    def _read(self, addr):
        if addr == 0xFFA4:
            return self.mmu4
        if 0x8000 <= addr < 0xA000:
            return self.ram[self.mmu4 * 0x2000 + (addr - 0x8000)]
        if addr == 0xFF48:
            if not self.cmd_mode:
                return 0x80
            if self.poll_left > 0:
                self.poll_left -= 1
                return 0x01  # BUSY
            return self.status
        if addr in (0xFF4A, 0xFF4B) and self.cmd_mode and self.pos < len(self.buf):
            b = self.buf[self.pos]
            self.pos += 1
            if self.pos >= len(self.buf):
                self.status = 0x00
            return b
        return None

    def _write(self, addr, val):
        val &= 0xFF
        if addr == 0xFFA4:
            self.mmu4 = val & 0x3F
            return True
        if 0x8000 <= addr < 0xA000:
            self.ram[self.mmu4 * 0x2000 + (addr - 0x8000)] = val
            return True
        if addr == 0xFF40:
            self.cmd_mode = (val == 0x43)
            self.history.append(("FF40", val))
            if not self.cmd_mode:
                self.status = 0
            return True
        if 0xFF48 <= addr <= 0xFF4B:
            self.regs[addr - 0xFF40] = val
            if addr == 0xFF48 and self.cmd_mode:
                assert val == 0x80, f"unexpected SDC cmd ${val:02X}"
                lsn = (self.regs[9] << 16) | (self.regs[10] << 8) | self.regs[11]
                self.history.append(("READ", lsn))
                if self.fail_lsn is not None and lsn == self.fail_lsn:
                    self.status = 0x80  # FAILED
                    self.buf = b""
                else:
                    self.buf = self.sector_fn(lsn)
                    assert len(self.buf) == 256
                    self.pos = 0
                    self.poll_left = 1
                    self.status = 0x02  # READY
            return True
        return False

    def call_sdc_read_run(self, lsn_lo, lsn_hi, count, block, offset):
        c = self.cpu
        s = 0x1800
        for val in (offset, block, count, lsn_hi, lsn_lo, 0xFFF0):
            s -= 2
            c.m[s] = val >> 8
            c.m[s + 1] = val & 0xFF
        c.s = s
        c.pc = self.sym["_sdc_read_run"]
        steps = 0
        while c.pc != 0xFFF0:
            c.step()
            steps += 1
            if steps > 500000:
                raise RuntimeError("sdc_read_run timed out")
        return c.b


class TestCoCoSDC(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.tmp = tempfile.TemporaryDirectory()
        cls.code, cls.sym = build(cls.tmp.name)

    @classmethod
    def tearDownClass(cls):
        cls.tmp.cleanup()

    @staticmethod
    def _pattern(lsn):
        return bytes(((lsn >> 16) ^ (lsn >> 8) ^ lsn ^ i) & 0xFF for i in range(256))

    def test_single_sector_and_cmd_mode_lifecycle(self):
        m = CoCoSDCMachine(self.code, self.sym, self._pattern)
        rc = m.call_sdc_read_run(18, 0, 1, 0x22, 0x1F00)
        self.assertEqual(rc, 0)
        self.assertFalse(m.cmd_mode)
        self.assertEqual(m.mmu4, 0x10)
        self.assertEqual(m.history, [("FF40", 0x43), ("READ", 18), ("FF40", 0x00)])
        got = bytes(m.ram[0x22 * 0x2000 + 0x1F00:0x22 * 0x2000 + 0x2000])
        self.assertEqual(got, self._pattern(18))

    def test_multi_sector_block_crossing_and_24bit_lsn_carry(self):
        m = CoCoSDCMachine(self.code, self.sym, self._pattern)
        # Start near end of 24-bit low word (0x00FFFE) and cross 8 KiB block boundary
        rc = m.call_sdc_read_run(0xFFFE, 0x00, 6, 0x25, 0x1E00)
        self.assertEqual(rc, 0)
        reads = [x[1] for x in m.history if x[0] == "READ"]
        self.assertEqual(reads, [0x00FFFE, 0x00FFFF, 0x010000, 0x010001, 0x010002, 0x010003])
        for k, lsn in enumerate(reads):
            base = 0x25 * 0x2000 + 0x1E00 + k * 256
            self.assertEqual(bytes(m.ram[base:base + 256]), self._pattern(lsn))

    def test_failed_sector_returns_error_and_exits_cmd_mode(self):
        m = CoCoSDCMachine(self.code, self.sym, self._pattern, fail_lsn=1261)
        rc = m.call_sdc_read_run(1260, 0, 3, 0x20, 0x0000)
        self.assertEqual(rc, 1)
        self.assertFalse(m.cmd_mode)
        self.assertEqual(m.mmu4, 0x10)


if __name__ == "__main__":
    unittest.main()
