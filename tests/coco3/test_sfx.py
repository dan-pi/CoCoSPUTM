#!/usr/bin/env python3
# SPUTM-CoCo - SCUMM adventure game engine for the Tandy Color Computer 3
# Copyright (C) 2026 dan-pi and contributors.
#
# SPDX-License-Identifier: GPL-3.0-only

"""The AdLib effects overlay (sfx_ovl.c, DRV_SFX.BIN), run by sim6809, against
ScummVM's own player_ad.cpp built for this machine: the same effects, starts
and stops must give the same OPL register writes. Then its YM2413 mapping.

  python3 tests/coco3/test_sfx.py DRV_SFX.BIN player_ad.cpp [GAMEDIR ...]
(player_ad.cpp from ScummVM's engines/scumm/players; GAMEDIR: a v3 game's
files, for its real effects as well as made-up ones; for Monkey Island's or
the Passport's DRV_SFX.BIN, from an eng-monkey folder, a v4 game's.)
"""
import glob, os, random, re, struct, subprocess, sys, tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import sim6809  # noqa: E402

FUNCS = """allocateHWChannel freeHWChannel writeReg readReg setupChannel setupOperator
allocateSfxSlot startSfx stopSfx updateSfx clearChannel updateChannel parseSlot updateSlot
parseNote processNote noteOffOn writeRegisterSpecial readRegisterSpecial
setupNoteEnvelopeState processNoteEnvelope getRnd""".split()
TABLES = """_operatorOffsetToChannel _operatorOffsetTable _noteBiasTable _numStepsTable
_noteAdjustScaleTable _noteAdjustTable _useOperatorTable _channelOffsetTable
_channelOperatorOffsetTable _baseRegisterTable _registerMaskTable _registerShiftTable""".split()

HARNESS = r'''
#include <cstdio>
#include <cstdlib>
#include <cstdint>
#include <cassert>
typedef uint8_t byte; typedef uint8_t uint8; typedef uint32_t uint32; typedef unsigned uint;
#define ARRAYSIZE(a) ((int)(sizeof(a)/sizeof((a)[0])))
#define ABS(x) ((x) < 0 ? -(x) : (x))
#define error(...) exit(3)
enum { DEBUG_SOUND = 0 }; static inline void debugC(...) {}
namespace Audio { struct Mixer { static const int kMaxChannelVolume = 255; }; }
struct Opl { void writeReg(int r, int v) { printf("%%02x %%02x\n", r, v & 0xFF); } };
struct Res { void unlock(int, int) {} };
struct Vm { Res *_res; }; static const int rtSound = 0;
struct Player_AD {
  Res res; Vm vm{&res}; Vm *_vm = &vm; Opl opl; Opl *_opl2 = &opl;
  int _musicVolume = 255, _sfxVolume = 255; bool _isSeeking = false;
  struct SfxSlot;
  struct HardwareChannel { bool allocated; int priority; SfxSlot *sfxOwner; } _hwChannels[9] = {};
  int _numHWChannels = 9;
  uint8 _registerBackUpTable[256] = {};
  int _sfxTimer = 4; uint8 _rndSeed = 1;
%(decls)s
  int allocateHWChannel(int priority, SfxSlot *owner);
  void freeHWChannel(int channel);
  void writeReg(int r, int v); uint8 readReg(int r) const;
  void setupChannel(const uint channel, const byte *instrOffset);
  void setupOperator(const uint opr, const byte *&instrOffset);
  SfxSlot *allocateSfxSlot(int priority);
  bool startSfx(SfxSlot *sfx, const byte *resource);
  void stopSfx(SfxSlot *sfx); void updateSfx();
  void clearChannel(const Channel &channel); void updateChannel(Channel *channel);
  void parseSlot(Channel *channel); void updateSlot(Channel *channel);
  void parseNote(Note *note, const Channel &channel, const byte *offset);
  bool processNote(Note *note, const Channel &channel, const byte *offset);
  void noteOffOn(int channel);
  void writeRegisterSpecial(int channel, uint8 value, int offset);
  uint8 readRegisterSpecial(int channel, uint8 defaultValue, int offset);
  void setupNoteEnvelopeState(Note *note, int steps, int adjust);
  bool processNoteEnvelope(Note *note); uint8 getRnd();
  static const int _operatorOffsetToChannel[22], _operatorOffsetTable[18];
  static const uint _noteBiasTable[7], _numStepsTable[16], _noteAdjustScaleTable[7], _noteAdjustTable[16];
  static const bool _useOperatorTable[7];
  static const uint _channelOffsetTable[11], _channelOperatorOffsetTable[7], _baseRegisterTable[7],
    _registerMaskTable[7], _registerShiftTable[7];
};
%(code)s
int main() {
  static Player_AD p;
  static byte res[256][400]; static int used[256];
  for (int i = 0; i < 3; ++i) { p._sfx[i].resource = -1;
    for (int j = 0; j < 3; ++j) p._sfx[i].channels[j].hardwareChannel = -1; }
  char op; int id, n;
  while (scanf(" %%c %%d", &op, &id) == 2) {
    puts("--");
    if (op == 's') {
      scanf("%%d", &n);
      for (int i = 0; i < 400; ++i) res[id][i] = 0xFF;
      for (int i = 0; i < n; ++i) { int b; scanf("%%x", &b); res[id][i] = b; }
      for (int i = 0; i < 3; ++i) if (p._sfx[i].resource == id) p.stopSfx(&p._sfx[i]);
      Player_AD::SfxSlot *s = p.allocateSfxSlot(res[id][0]);
      if (!s) continue;
      s->resource = id; s->priority = res[id][0];
      if (!p.startSfx(s, res[id])) {
        s->resource = -1;
        for (int i = 0; i < 3; ++i) { s->channels[i].state = 0;
          if (s->channels[i].hardwareChannel != -1) { p.freeHWChannel(s->channels[i].hardwareChannel);
            s->channels[i].hardwareChannel = -1; } }
      }
    } else if (op == 'x') {
      for (int i = 0; i < 3; ++i) if (p._sfx[i].resource == id) p.stopSfx(&p._sfx[i]);
    } else {
      for (int i = 0; i < 8; ++i) p.updateSfx();
    }
  }
}
'''


def body(src, start):
    """from `start` to the brace that closes the first one after it, and ';'"""
    i = src.index("{", start)
    depth = 0
    while True:
        depth += {"{": 1, "}": -1}.get(src[i], 0)
        i += 1
        if not depth:
            break
    if src[i:i + 1] == ";":
        i += 1
    return src[start:i]


def build_reference(cpp, header, out):
    src, hdr = open(cpp).read(), open(header).read()
    a = hdr.index("enum {\n\t\tkNoteStatePreInit")
    b = hdr.index("} _sfx[3];") + len("} _sfx[3];")
    code = []
    for t in TABLES:
        m = re.search(r"^const [\w ]+ Player_AD::%s\[\d+\] = " % t, src, re.M)
        code.append(body(src, m.start()))
    for f in FUNCS:
        m = re.search(r"^[\w:<> \*]+?\*?Player_AD::%s\(" % f, src, re.M)
        code.append(body(src, m.start()))
    text = "\n".join(code)
    # voices from the top down, as the overlay takes them; no BD write
    loop = "for (int i = 0; i < _numHWChannels; ++i) {"
    assert loop in text
    text = text.replace(loop, "for (int i = _numHWChannels - 1; i >= 0; --i) {", 1)
    text = text.replace("writeReg(0xBD, 0x00);", "")
    with open(out + ".cpp", "w") as f:
        f.write(HARNESS % {"decls": hdr[a:b], "code": text})
    subprocess.check_call(["g++", "-w", "-O2", "-o", out, out + ".cpp"])


class Overlay:
    def __init__(self, binf, opll):
        sym = {}
        for ln in open(binf + ".map"):
            m = re.match(r"Symbol: (\w+) \(.*\) = ([0-9A-Fa-f]+)", ln)
            if m:
                sym[m.group(1)] = int(m.group(2), 16)
        fmw = int(re.search(r"fm_write_AT EQU \$([0-9A-F]+)",
                            open(os.path.join(os.path.dirname(binf), "ovl", "syms.inc")).read()).group(1), 16)
        self.log = []
        self.opll = opll
        self.v4 = "eng-monkey" in os.path.abspath(binf)
        self.addr = 0
        self.cpu = sim6809.CPU({fmw: lambda c: self.log.append((c.a, c.b))})
        code = open(binf, "rb").read()
        self.cpu.m[0x8000:0x8000 + len(code)] = code
        if not opll:                       # catch the OPL's ports
            wr = self.cpu.wr

            def port(a, v):
                if a == 0xFF50:
                    self.addr = v
                elif a == 0xFF51:
                    self.log.append((self.addr, v))
                else:
                    wr(a, v)
            self.cpu.wr = port
        self.shared = 0x7000
        self.call(0, int(opll), self.shared)

    def call(self, op, arg, p=0):
        c = self.cpu
        c.s = 0x7F00
        for v in (p, arg, op):
            c.s -= 2
            c.wr16(c.s, v)
        c.call(0x8000)
        return c.b

    def start(self, sid, res):
        if self.v4:                        # (sfx_ovl.c's SFX_V4_AT)
            block = struct.pack("<I2s", len(res) + 6, b"AD") + res
            self.cpu.blk(0x30)[0x1E00:0x1E00 + len(block)] = block
            return self.call(1, sid, 0x30)
        block = struct.pack("<H", 4) + b"\0\0" + struct.pack("<H", len(res) + 4) + b"\0\0" + res
        blk = self.cpu.blk(0x30)
        blk[:len(block)] = block
        return self.call(1, sid, 0x30)


def made_up(rng):
    """a resource as the games' effects are laid out"""
    r = bytearray([rng.randint(0, 200), 0])
    channels = rng.choice([1, 1, 1, 2, 2, 3])
    for ch in range(channels):
        if ch:
            r.append(rng.randint(3, 0x7F))
        for _ in range(rng.randint(1, 2)):
            if rng.random() < 0.8:
                r.append(1)
                r += bytes(rng.randint(0, 255) for _ in range(14))
            r.append(2)
            for _ in range(2):
                on = 0x80 if rng.random() < 0.7 else 0
                flags = on | rng.choice([0, 0x20, 0x40, 0x08, 0x18]) | rng.randint(0, 6)
                r += bytes([flags, rng.randint(0, 0x7F), rng.randint(0, 0x7F), rng.randint(0, 0x7F),
                            rng.randint(1, 0x3F)])
        if rng.random() < 0.15:
            r.append(0x80)
        if len(r) > 100:
            break
    r.append(0xFF)
    # (cut short, a record would read past its end: not a resource)
    return bytes(r) if len(r) <= 139 else made_up(rng)


def real_v4(gamedir):
    sys.path.insert(0, os.path.join(HERE, "..", "..", "tools", "coco3"))
    import adlibsound
    out = []
    for path in sorted(glob.glob(gamedir + "/DISK0[1-4].LEC")):
        for a in adlibsound.load_adlib_v4(path).values():
            if a[6] != 0x80 and len(a) <= 148:       # (from its third byte)
                out.append(a[4:])
    return out


def real(gamedir):
    if os.path.exists(gamedir + "/000.LFL"):
        return real_v4(gamedir)
    load = lambda p: bytes(b ^ 0xFF for b in open(p, "rb").read())
    files = {int(os.path.basename(p)[:2]): load(p) for p in glob.glob(gamedir + "/[0-9][0-9].[lL][fF][lL]")}
    x = files[0]
    p = 4 + 4 * struct.unpack_from("<H", x, 2)[0]
    for _ in range(3):
        p += 1 + 3 * x[p]
    out = []
    for sid in range(x[p]):
        room, off = x[p + 1 + sid], struct.unpack_from("<H", x, p + 1 + x[p] + 2 * sid)[0]
        r = files.get(room)
        if not room or r is None:
            continue
        q = off + struct.unpack_from("<H", r, off)[0]
        if q + 8 > len(r):
            continue
        n = struct.unpack_from("<H", r, q)[0]
        if 8 <= n <= 148 and r[q + 6] not in (0x80, 0x81):
            out.append(r[q + 4:q + n])
    return out


def scenario(rng, pool, steps):
    for _ in range(steps):
        k = rng.random()
        sid = rng.randint(1, 8)
        if k < 0.12:
            yield ("s", sid, rng.choice(pool))
        elif k < 0.15:
            yield ("x", sid, None)
        else:
            yield ("t", 0, None)


def main():
    binf, cpp = sys.argv[1], sys.argv[2]
    header = cpp[:-4] + ".h"
    tmp = tempfile.mkdtemp()
    ref = os.path.join(tmp, "ref")
    build_reference(cpp, header, ref)
    games = [r for d in sys.argv[3:] for r in real(d)]
    rng = random.Random(11)
    bad = writes = 0
    runs = int(os.environ.get("RUNS", "60"))
    cases = [[("s", 1, r)] + [("t", 0, None)] * 150 for r in games]
    for i in range(runs):
        pool = games if games and i % 3 == 0 else [made_up(rng) for _ in range(5)]
        cases.append(list(scenario(rng, pool, 150)))
    for n, case in enumerate(cases):
        text = "".join(f"s {s} {len(r)} {' '.join('%x' % b for b in r)}\n" if op == "s" else f"{op} {s}\n"
                       for op, s, r in case)
        p = subprocess.run([ref], input=text, capture_output=True, text=True)
        if p.returncode:
            continue                       # (ScummVM gives up on this one)
        want = [[]]
        for ln in p.stdout.split("\n"):
            if ln == "--":
                want.append([])
            elif ln:
                want[-1].append(tuple(int(v, 16) for v in ln.split()))
        o = Overlay(binf, False)
        for step, ((op, sid, r), w) in enumerate(zip(case, want[1:])):
            o.log = []
            if op == "s":
                o.start(sid, r)
            elif op == "x":
                o.call(2, sid)
            else:
                o.call(4, 0)
            got = [x for x in o.log if x[0] != 1]
            writes += len(w)
            if got != w:
                bad += 1
                if bad <= 3:
                    k = next((j for j in range(min(len(got), len(w))) if got[j] != w[j]), min(len(got), len(w)))
                    print(f"case {n} step {step} {op}: write {k}: got {got[k:k+4]} want {w[k:k+4]}")
                break
    print(f"{len(cases)} cases ({len(games)} real effects), {writes} writes, {bad} bad")
    # the YM2413: every real effect ends, keys a voice and leaves it off
    silent = 0
    for r in games:
        o = Overlay(binf, True)
        o.start(1, r)
        for _ in range(600):
            if not o.call(4, 0):
                break
        keyed = any(0x20 <= a <= 0x28 and v & 0x10 for a, v in o.log)
        silent += not keyed
    print(f"YM2413: {len(games)} real effects, {silent} never key a note")
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
