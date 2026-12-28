/* SPUTM-CoCo - SCUMM adventure game engine for the Tandy Color Computer 3
 * Copyright (C) 2026 dan-pi and contributors.
 *
 * SPDX-License-Identifier: GPL-3.0-only
 */

/* the headless CoCo 3 harness's fast core (used by fastsim.py)
 *
 * The same machine as coco3sim.py's Machine and Sim: a 6809 with the
 * datasheet's cycle counts, 512K behind the GIME's MMU, its timer, vertical
 * border interrupt and palette, the PIAs' keyboard and joysticks, and a
 * Speech/Sound Cartridge that is busy for a while after each byte. In C it
 * runs hundreds of times faster than the Python one, so a whole game can be
 * played through. tests/coco3/test_fastsim.py compares the two.
 *
 * A MIDI Maestro (6850 at $FF6E) can be fitted: fs_midi; and a SuperSprite
 * FM+ or an OPL2 (at $FF50): fs_fm. Their registers only, as a log: no sound.
 * Not here (use coco3sim.py): RAM past 512K, the GMC and SID devices and the
 * other sound logs, and the 6309.
 *
 * One machine, in `m`: fastsim.py reads and writes it, and copies it whole
 * for a snapshot, so its struct there must match.
 */
#include <stdint.h>
#include <string.h>
typedef uint8_t u8;
typedef uint16_t u16;
typedef uint32_t u32;
typedef int64_t i64;
#define CPF cpf
static int cpf = 1789773 / 60; /* cycles a frame */
/* A PAL machine: 312 lines, and no horizontal sync in 50 of them (as MAME has it).
 * Only then are the PIA's sync flags there. */
static int pal, pal_hs, pal_vs, pal_line = -1;
static i64 hoff_line[2][320]; /* where $FF9F was written: how often on each line, for 0 and for the rest */
typedef struct {
  u8 ram[512 * 1024];
  u8 mmu[8];
  u8 io[256];
  i64 cyc, next_vsync, ssc_until;
  i64 frame;
  int tv, tc, slow;
  u16 pc, x, y, u, s;
  u8 a, b, dp, cc;
  u8 init0, irqm, irqp, firqm, firqp, fast;
  u8 pal[16];
  u8 keys[8];
  u8 buttons;
  u8 an[4]; /* rx ry lx ly */
  int bad;
  u16 w;      /* 6309 W (E:F) */
  u8 md;      /* 6309 mode register (bit 0 = native mode) */
  u8 cpu6309; /* 1 = HD6309, 0 = MC6809 */
} M;
static M m;
static u8 hook[65536];
static int base_[768];
static u32 wlo = 1, whi = 0;
static u32 wlog[4096][3];
static int wn;
static int midi_on;
/* Tandy's Hi-Res Joystick Interface in the right port: the cassette output
 * (the DAC) going low starts a ramp that passes the mouse's voltage after so
 * many cycles for each axis. */
static int hires_on;
static u32 hires_cycles[2];
static unsigned long long hires_start;
void fs_hires(int on, u32 x, u32 y) {
  hires_on = on;
  hires_cycles[0] = x;
  hires_cycles[1] = y;
}
static u32 midi_log[65536]; /* frame << 8 | byte, the last 65,536 */
static u32 midi_n;
static int fm; /* 1: a SuperSprite FM+, 2: an OPL2 */
static u8 fm_reg, ssg_reg, ssg[256], opl_timer;
static i64 opl_start;
static u32 fm_log[1 << 20][2]; /* frame, register << 8 | value */
static u32 fm_n;
/* hook[address]: 1 stops there (outside the code banks), else the block that must be at $2000.
 * base_[page * 256 + opcode]: cycles, 0 for no such opcode (coco3sim.py's table) */
M *fs_machine(void) { return &m; }
u8 *fs_hooks(void) { return hook; }
int *fs_cycles(void) { return base_; }
int fs_size(void) { return sizeof m; }
/* note every write to RAM lo..hi-1: (pc and code bank << 16, address, value) */
void fs_watch(u32 lo, u32 hi) {
  wlo = lo;
  whi = hi;
  wn = 0;
}
int fs_watched(void) { return wn; }
/* fit (1) or remove a MIDI Maestro, its log emptied */
/* an xSID in Multi-Pak slot 1 (and no Speech/Sound Cartridge): what is written, counted */
static int sid, mpak_set, gmc;
static u32 sid_n, sid_lfsr = 0x7FFFF8, ssc_n, gmc_n;
static u32 ssc_log[1 << 18][2]; /* frame, byte */
static u32 gmc_log[1 << 18][2]; /* frame, byte */
void fs_cpu6309(int on) { m.cpu6309 = !!on; }
void fs_sid(int on) {
  sid = on;
  mpak_set = 0;
}
void fs_gmc(int on) {
  gmc = on;
  gmc_n = 0;
}
u32 fs_sid_count(void) { return sid_n; }
u32 fs_ssc_count(void) { return ssc_n; }
u32 *fs_ssc_log(void) { return (u32 *)ssc_log; }
u32 fs_gmc_count(void) { return gmc_n; }
u32 *fs_gmc_log(void) { return (u32 *)gmc_log; }
void fs_midi(int on) {
  midi_on = on;
  midi_n = 0;
}
/* fit a SuperSprite FM+ (1) or an OPL2 (2), or neither (0), its log emptied */
void fs_fm(int kind) {
  fm = kind;
  fm_n = 0;
}
u32 fs_fm_count(void) { return fm_n; }
u32 *fs_fm_log(void) { return (u32 *)fm_log; }
static void fm_write(u8 v) {
  u32 *e = fm_log[fm_n++ & ((1 << 20) - 1)];
  e[0] = (u32)m.frame;
  e[1] = (u32)fm_reg << 8 | v;
}
u32 fs_midi_count(void) { return midi_n; }
u32 *fs_midi_log(void) { return midi_log; }
u32 *fs_writes(void) { return (u32 *)wlog; }
static const u8 boot[8] = {0x38, 0x39, 0x3a, 0x3b, 0x3c, 0x3d, 0x3e, 0x3f};
static inline u32 ph(u16 a) {
  if ((a >> 8) == 0xFE && (m.init0 & 8))
    return 0x7E000 + (a & 0x1FFF);
  int s = a >> 13;
  u8 b = (m.init0 & 0x40) ? m.mmu[s] : boot[s];
  return (b & 0x3f) * 0x2000u + (a & 0x1fff);
}
static u8 rio(u16 a) {
  u8 v;
  if (a >= 0xFFF0)
    return m.ram[0x7E000 + (a & 0x1fff)];
  if (a == 0xFF92) {
    v = m.irqp & m.irqm;
    m.irqp = 0;
    return v;
  }
  if (a == 0xFF93) {
    v = m.firqp & m.firqm;
    m.firqp = 0;
    return v;
  }
  if (a >= 0xFF90 && a <= 0xFF9F)
    return 0xFF;
  if (a >= 0xFFA0 && a <= 0xFFA7)
    return m.mmu[a - 0xFFA0] | 0xC0;
  if (pal && a == 0xFF01)
    return (m.io[1] & 0x7F) | (pal_hs ? 0x80 : 0);
  if (a == 0xFF03)
    return (m.io[3] & 0x7F) | (pal_vs ? 0x80 : 0);
  if (a == 0xFF02) {
    pal_vs = 0;
    return m.io[2];
  }
  if (a == 0xFF00) {
    pal_hs = 0;
    u8 st = m.io[2], r = 0x7f;
    for (int c = 0; c < 8; c++)
      if (!(st >> c & 1))
        r &= ~m.keys[c];
    r &= ~m.buttons & 0x7f;
    int ax = ((m.io[3] & 8) ? 2 : 0) + ((m.io[1] & 8) ? 1 : 0);
    if (hires_on && ax < 2)
      return r | (m.io[0x20] < 0x80 && m.cyc - hires_start >= hires_cycles[ax] ? 0x80 : 0);
    return r | (m.an[ax] > (m.io[0x20] >> 2) ? 0x80 : 0);
  }
  if (a == 0xFF20 || a == 0xFF22)
    return 0xFF;
  if (a == 0xFF6E && midi_on)
    return 0x02; /* (never busy) */
  if (a == 0xFF50 && fm == 2) /* timer 1, at its fastest, runs out in 80 us */
    return (opl_timer & 0x41) == 1 && m.cyc - opl_start > 144 ? 0xC0 : 0;
  if (a == 0xFF7F && sid)                       /* (starts at the controller's slot, 4) */
    return m.io[0x7F] | (mpak_set ? 0 : 0x33);
  if (a == 0xFF7D)
    return fm == 1 ? ssg[ssg_reg] : 0xFF;
  if (a == 0xFF7E && (fm == 1 || sid))
    return 0;
  if (a == 0xFF5B && sid && !(m.io[0x7F] & 3)) {
    sid_lfsr = sid_lfsr << 1 | ((sid_lfsr >> 22 ^ sid_lfsr >> 17) & 1);
    return (u8)sid_lfsr;
  }
  if (a == 0xFF7E)
    return m.cyc < m.ssc_until ? 0x7F : 0xFF;
  return m.io[a & 0xff];
}
static inline u8 rd(u16 a) { return a >= 0xFF00 ? rio(a) : m.ram[ph(a)]; }
static void wio(u16 a, u8 v) {
  if (a == 0xFF20 && v < 0x80 && m.io[0x20] >= 0x80)
    hires_start = m.cyc;
  m.io[a & 0xff] = v;
  if (a == 0xFF9F) {
    int ln = (int)((m.cyc - (m.next_vsync - CPF)) * 2 / 227);
    if (ln >= 0 && ln < 320) ++hoff_line[v != 0x80][ln];
  }
  if (a == 0xFF7F)
    mpak_set = 1;
  if (sid && a >= 0xFF40 && a <= 0xFF58 && !(m.io[0x7F] & 3))
    ++sid_n;
  if (gmc && a == 0xFF41 && !(m.io[0x7F] & 3)) {
    u32 *e = gmc_log[gmc_n++ & ((1 << 18) - 1)];
    e[0] = (u32)m.frame;
    e[1] = v;
  }
  switch (a) {
  case 0xFF90: m.init0 = v; break;
  case 0xFF91: m.fast = (v & 0x20) != 0; break;
  case 0xFF92: m.irqm = v; break;
  case 0xFF93:                                  /* as MAME: disabling acknowledges, and enabling the timer's */
    m.firqp &= v;                               /*  interrupt while the timer is 0 raises it at once */
    if (!m.tv && (v & ~m.firqm & 0x20))
      m.firqp |= 0x20;
    m.firqm = v;
    break;
  case 0xFF94:                                  /* the high byte's write starts the count, the low one's doesn't */
    m.tv = ((m.io[0x94] & 15) << 8) | m.io[0x95];
    m.tc = m.tv + 1;                            /* (as a 1987 GIME: one more than asked) */
    break;
  case 0xFF6F:
    if (midi_on)
      midi_log[midi_n++ & 65535] = (u32)m.frame << 8 | v;
    break;
  case 0xFF76:
  case 0xFF50: fm_reg = v; break;
  case 0xFF77:
    if (fm == 1)
      fm_write(v);
    break;
  case 0xFF51:
    if (fm == 2) {
      if (fm_reg == 4) {
        opl_timer = v & 0x80 ? 0 : v;
        opl_start = m.cyc;
      }
      fm_write(v);
    }
    break;
  case 0xFF7C: ssg_reg = v; break;
  case 0xFF7D: ssg[ssg_reg] = v; break;
  case 0xFF7E:
    m.ssc_until = m.cyc + 470;
    {
      u32 *e = ssc_log[ssc_n++ & ((1 << 18) - 1)];
      e[0] = (u32)m.frame;
      e[1] = v;
    }
    break;
  default:
    if (a >= 0xFFA0 && a <= 0xFFA7)
      m.mmu[a - 0xFFA0] = v & 0x3f;
    else if (a >= 0xFFB0 && a <= 0xFFBF)
      m.pal[a - 0xFFB0] = v & 0x3f;
  }
}
static inline void wr(u16 a, u8 v) {
  if (a >= 0xFF00) {
    wio(a, v);
    return;
  }
  u32 p = ph(a);
  if (p >= wlo && p < whi && wn < 4096) {
    wlog[wn][0] = m.pc | (m.mmu[1] << 16);
    wlog[wn][1] = p;
    wlog[wn][2] = v;
    wn++;
  }
  m.ram[p] = v;
}
static inline u16 rw(u16 a) {
  u8 h = rd(a);
  return h << 8 | rd(a + 1);
}
static inline void ww(u16 a, u16 v) {
  wr(a, v >> 8);
  wr(a + 1, v);
}
#define C 1
#define V 2
#define Z 4
#define N 8
#define I 16
#define H 32
#define F 64
#define E 128
#define SF(mask, val) (m.cc = (m.cc & ~(mask)) | (val))
static inline u8 nz8(u8 v) { return (v & 0x80 ? N : 0) | (v ? 0 : Z); }
static inline u8 nz16(u16 v) { return (v & 0x8000 ? N : 0) | (v ? 0 : Z); }
static u8 add8(u8 a, u8 b, int c) {
  int r = a + b + c;
  u8 q = r;
  SF(H | N | Z | V | C, nz8(q) | (((a ^ b ^ q) & 0x10) ? H : 0) |
                            (((a ^ q) & (b ^ q) & 0x80) ? V : 0) | (r > 255 ? C : 0));
  return q;
}
static u8 sub8(u8 a, u8 b, int c) {
  int r = a - b - c;
  u8 q = r;
  SF(N | Z | V | C, nz8(q) | (((a ^ b) & (a ^ q) & 0x80) ? V : 0) | (r < 0 ? C : 0));
  return q;
}
static u16 add16(u16 a, u16 b) {
  u32 r = a + b;
  u16 q = r;
  SF(N | Z | V | C, nz16(q) | (((a ^ q) & (b ^ q) & 0x8000) ? V : 0) | (r > 65535 ? C : 0));
  return q;
}
static u16 sub16(u16 a, u16 b) {
  int r = a - b;
  u16 q = r;
  SF(N | Z | V | C, nz16(q) | (((a ^ b) & (a ^ q) & 0x8000) ? V : 0) | (r < 0 ? C : 0));
  return q;
}
static inline u8 lg(u8 v) {
  SF(N | Z | V, nz8(v));
  return v;
}
static inline u16 lg16(u16 v) {
  SF(N | Z | V, nz16(v));
  return v;
}
static inline u8 im(void) { return rd(m.pc++); }
static inline u16 im16(void) {
  u16 v = rw(m.pc);
  m.pc += 2;
  return v;
}
#define D ((u16)(m.a << 8 | m.b))
static inline void sd(u16 v) {
  m.a = v >> 8;
  m.b = v;
}
#define E_REG ((u8)(m.w >> 8))
#define F_REG ((u8)(m.w & 0xff))
static inline void se(u8 v) { m.w = (m.w & 0x00ff) | ((u16)v << 8); }
static inline void sf(u8 v) { m.w = (m.w & 0xff00) | v; }
#define Q ((u32)((u32)D << 16 | m.w))
static inline void sq(u32 v) { sd(v >> 16); m.w = v; }
static inline u8 nz32(u32 v) { return (v & 0x80000000u ? N : 0) | (v ? 0 : Z); }
static inline u32 lg32(u32 v) { SF(N | Z | V, nz32(v)); return v; }
static int ex;
static u16 idx(void) {
  u8 p = im();
  u16 *r[4] = {&m.x, &m.y, &m.u, &m.s};
  u16 *R = r[p >> 5 & 3];
  u16 a = 0;
  if (!(p & 0x80)) {
    ex += 1;
    int o = p & 31;
    if (o & 16)
      o -= 32;
    return *R + o;
  }
  int in = p & 16;
  if (m.cpu6309 && ((p & 0x9F) == 0x8F || (p & 0x9F) == 0x90)) {
    in = (p & 0x9F) == 0x90;
    switch ((p >> 5) & 3) {
    case 0: a = m.w; ex += in ? 3 : 0; break;
    case 1: a = m.w + im16(); ex += in ? 7 : 4; break;
    case 2: a = m.w; m.w += 2; ex += in ? 6 : 3; break;
    case 3: m.w -= 2; a = m.w; ex += in ? 6 : 3; break;
    }
    if (in) a = rw(a);
    return a;
  }
  switch (p & 15) {
  case 0:
    a = *R;
    *R += 1;
    ex += in ? 0 : 2;
    break;
  case 1:
    a = *R;
    *R += 2;
    ex += in ? 6 : 3;
    break;
  case 2:
    *R -= 1;
    a = *R;
    ex += in ? 0 : 2;
    break;
  case 3:
    *R -= 2;
    a = *R;
    ex += in ? 6 : 3;
    break;
  case 4:
    a = *R;
    ex += in ? 3 : 0;
    break;
  case 5:
    a = *R + (int8_t)m.b;
    ex += in ? 4 : 1;
    break;
  case 6:
    a = *R + (int8_t)m.a;
    ex += in ? 4 : 1;
    break;
  case 7:
    if (!m.cpu6309) { m.bad = 1; break; }
    a = *R + (int8_t)E_REG;
    ex += in ? 4 : 1;
    break;
  case 8: {
    int8_t o = im();
    a = *R + o;
    ex += in ? 4 : 1;
    break;
  }
  case 9: {
    u16 o = im16();
    a = *R + o;
    ex += in ? 7 : 4;
    break;
  }
  case 10:
    if (!m.cpu6309) { m.bad = 1; break; }
    a = *R + (int8_t)F_REG;
    ex += in ? 4 : 1;
    break;
  case 11:
    a = *R + D;
    ex += in ? 7 : 4;
    break;
  case 12: {
    int8_t o = im();
    a = m.pc + o;
    ex += in ? 4 : 1;
    break;
  }
  case 13: {
    u16 o = im16();
    a = m.pc + o;
    ex += in ? 8 : 5;
    break;
  }
  case 14:
    if (!m.cpu6309) { m.bad = 1; break; }
    a = *R + m.w;
    ex += in ? 7 : 4;
    break;
  case 15:
    a = im16();
    ex += 5;
    break;
  default: m.bad = 1;
  }
  if (in)
    a = rw(a);
  return a;
}
static u16 ea(int mode) {
  if (mode == 1) {
    return m.dp << 8 | im();
  }
  if (mode == 2)
    return idx();
  return im16();
}
static void psh(u16 *s, u16 o, u8 p) {
  if (p & 0x80) {
    *s -= 2;
    ww(*s, m.pc);
  }
  if (p & 0x40) {
    *s -= 2;
    ww(*s, o);
  }
  if (p & 0x20) {
    *s -= 2;
    ww(*s, m.y);
  }
  if (p & 0x10) {
    *s -= 2;
    ww(*s, m.x);
  }
  if (p & 8)
    wr(--*s, m.dp);
  if (p & 4)
    wr(--*s, m.b);
  if (p & 2)
    wr(--*s, m.a);
  if (p & 1)
    wr(--*s, m.cc);
}
static void pul(u16 *s, u16 *o, u8 p) {
  if (p & 1)
    m.cc = rd((*s)++);
  if (p & 2)
    m.a = rd((*s)++);
  if (p & 4)
    m.b = rd((*s)++);
  if (p & 8)
    m.dp = rd((*s)++);
  if (p & 0x10) {
    m.x = rw(*s);
    *s += 2;
  }
  if (p & 0x20) {
    m.y = rw(*s);
    *s += 2;
  }
  if (p & 0x40) {
    *o = rw(*s);
    *s += 2;
  }
  if (p & 0x80) {
    m.pc = rw(*s);
    *s += 2;
  }
}
static u16 gr(int r) {
  switch (r) {
  case 0: return D;
  case 1: return m.x;
  case 2: return m.y;
  case 3: return m.u;
  case 4: return m.s;
  case 5: return m.pc;
  case 6: return m.cpu6309 ? m.w : 0xffff;
  case 7: return m.cpu6309 ? 0 : 0xffff;
  case 8: return 0xff00 | m.a;
  case 9: return 0xff00 | m.b;
  case 10: return 0xff00 | m.cc;
  case 11: return 0xff00 | m.dp;
  case 12:
  case 13: return m.cpu6309 ? 0 : 0xffff;
  case 14: return m.cpu6309 ? (0xff00 | E_REG) : 0xffff;
  case 15: return m.cpu6309 ? (0xff00 | F_REG) : 0xffff;
  }
  return 0xffff;
}
static void srg(int r, u16 v) {
  switch (r) {
  case 0: sd(v); break;
  case 1: m.x = v; break;
  case 2: m.y = v; break;
  case 3: m.u = v; break;
  case 4: m.s = v; break;
  case 5: m.pc = v; break;
  case 6: if (m.cpu6309) m.w = v; break;
  case 8: m.a = v; break;
  case 9: m.b = v; break;
  case 10: m.cc = v; break;
  case 11: m.dp = v; break;
  case 14: if (m.cpu6309) se(v); break;
  case 15: if (m.cpu6309) sf(v); break;
  }
}
static int cond(int c) {
  u8 f = m.cc;
  int n = !!(f & N), v = !!(f & V), z = !!(f & Z), k = f & C;
  int r;
  switch (c >> 1) {
  case 0: r = 1; break;
  case 1: r = !(k || z); break;
  case 2: r = !k; break;
  case 3: r = !z; break;
  case 4: r = !v; break;
  case 5: r = !n; break;
  case 6: r = n == v; break;
  default: r = !z && n == v;
  }
  return (c & 1) ? !r : r;
}
static u8 rmw(int o, u8 v) {
  u8 r, c = m.cc & C;
  switch (o) {
  case 0:
    r = -v;
    SF(N | Z | V | C, nz8(r) | (v == 0x80 ? V : 0) | (v ? C : 0));
    return r;
  case 3:
    r = ~v;
    SF(N | Z | V | C, nz8(r) | C);
    return r;
  case 4:
    r = v >> 1;
    SF(N | Z | C, nz8(r) | (v & 1));
    return r;
  case 6:
    r = v >> 1 | c << 7;
    SF(N | Z | C, nz8(r) | (v & 1));
    return r;
  case 7:
    r = v >> 1 | (v & 0x80);
    SF(N | Z | C, nz8(r) | (v & 1));
    return r;
  case 8:
    r = v << 1;
    SF(N | Z | V | C, nz8(r) | ((v ^ r) & 0x80 ? V : 0) | (v >> 7));
    return r;
  case 9:
    r = v << 1 | c;
    SF(N | Z | V | C, nz8(r) | ((v ^ r) & 0x80 ? V : 0) | (v >> 7));
    return r;
  case 10:
    r = v - 1;
    SF(N | Z | V, nz8(r) | (v == 0x80 ? V : 0));
    return r;
  case 12:
    r = v + 1;
    SF(N | Z | V, nz8(r) | (v == 0x7f ? V : 0));
    return r;
  case 13: SF(N | Z | V, nz8(v)); return v;
  case 15: SF(N | Z | V | C, Z); return 0;
  }
  m.bad = 2;
  return v;
}
static void timer(int c) {
  if (pal) {
    int ln = (int)((m.cyc - (m.next_vsync - CPF)) / 114);
    if (ln != pal_line) {
      pal_line = ln;
      if (!((ln >= 24 && ln < 49) || (ln >= 62 && ln < 87))) pal_hs = 1;
    }
  }
  { /* the horizontal border, once a line */
    static i64 line;
    i64 now = (m.cyc - m.next_vsync) * 2 / 227;
    if (now != line) {
      line = now;
      if (m.firqm & 0x10) m.firqp |= 0x10;
    }
  }
  if (!m.tv)
    return;
  int t = 0;
  if (m.fast)
    t = c * 2;
  else {
    m.slow += c;
    t = m.slow / 114;
    m.slow %= 114;
  }
  while (t > 0) {
    if (t < m.tc) {
      m.tc -= t;
      break;
    }
    t -= m.tc;
    m.tv = ((m.io[0x94] & 15) << 8) | m.io[0x95];
    m.tc = m.tv + 1;
    m.firqp |= 0x20;
    m.irqp |= 0x20;
  }
}
static u16 rmw16(int o, u16 v) {
  u16 r, c = m.cc & C;
  switch (o) {
  case 0:
    r = -v;
    SF(N | Z | V | C, nz16(r) | (v == 0x8000 ? V : 0) | (v ? C : 0));
    return r;
  case 3:
    r = ~v;
    SF(N | Z | V | C, nz16(r) | C);
    return r;
  case 4:
    r = v >> 1;
    SF(N | Z | C, nz16(r) | (v & 1));
    return r;
  case 6:
    r = v >> 1 | c << 15;
    SF(N | Z | C, nz16(r) | (v & 1));
    return r;
  case 7:
    r = v >> 1 | (v & 0x8000);
    SF(N | Z | C, nz16(r) | (v & 1));
    return r;
  case 8:
    r = v << 1;
    SF(N | Z | V | C, nz16(r) | ((v ^ r) & 0x8000 ? V : 0) | (v >> 15));
    return r;
  case 9:
    r = v << 1 | c;
    SF(N | Z | V | C, nz16(r) | ((v ^ r) & 0x8000 ? V : 0) | (v >> 15));
    return r;
  case 10:
    r = v - 1;
    SF(N | Z | V, nz16(r) | (v == 0x8000 ? V : 0));
    return r;
  case 12:
    r = v + 1;
    SF(N | Z | V, nz16(r) | (v == 0x7fff ? V : 0));
    return r;
  case 13: SF(N | Z | V, nz16(v)); return v;
  case 15: SF(N | Z | V | C, Z); return 0;
  }
  m.bad = 2;
  return v;
}
static int step6309(int pg, u8 op, int *cyc) {
  int hi = op >> 4, lo = op & 15;
  if (pg == 0) {
    if ((hi == 0 || hi == 6 || hi == 7) && (lo == 1 || lo == 2 || lo == 5 || lo == 11)) {
      u8 imm = im();
      u16 a = ea(hi == 0 ? 1 : hi == 6 ? 2 : 3);
      u8 v = rd(a);
      if (lo == 1) wr(a, lg(v | imm));
      else if (lo == 2) wr(a, lg(v & imm));
      else if (lo == 5) wr(a, lg(v ^ imm));
      else lg(v & imm);
      *cyc = (hi == 0 ? 6 : hi == 6 ? 7 : 7);
      return 1;
    }
    if (op == 0x14) { /* SEXW */
      sd((m.w & 0x8000) ? 0xffff : 0);
      SF(N | Z, nz32(Q));
      *cyc = 4;
      return 1;
    }
    if (op == 0xCD) { /* LDQ #imm32 */
      u32 v = ((u32)im16() << 16) | im16();
      sq(lg32(v));
      *cyc = 5;
      return 1;
    }
    return 0;
  }
  if (pg == 1) {
    if (op >= 0x30 && op <= 0x37) { /* ADDR..CMPR */
      u8 p = im();
      int r1 = p >> 4, r2 = p & 15;
      u16 v1 = gr(r1), v2 = gr(r2);
      if (r2 < 8) {
        u16 r = v2;
        switch (op & 7) {
        case 0: r = add16(v2, v1); break;
        case 1: { u32 t = (u32)v2 + v1 + (m.cc & C); r = t; SF(N|Z|V|C, nz16(r) | (((v2^r)&(v1^r)&0x8000)?V:0) | (t>65535?C:0)); break; }
        case 2: r = sub16(v2, v1); break;
        case 3: { int t = (int)v2 - (int)v1 - (m.cc & C); r = t; SF(N|Z|V|C, nz16(r) | (((v2^v1)&(v2^r)&0x8000)?V:0) | (t<0?C:0)); break; }
        case 4: r = lg16(v2 & v1); break;
        case 5: r = lg16(v2 | v1); break;
        case 6: r = lg16(v2 ^ v1); break;
        case 7: sub16(v2, v1); break;
        }
        if ((op & 7) != 7) srg(r2, r);
      } else {
        u8 b1 = v1 & 0xff, b2 = v2 & 0xff, r = b2;
        switch (op & 7) {
        case 0: r = add8(b2, b1, 0); break;
        case 1: r = add8(b2, b1, m.cc & C); break;
        case 2: r = sub8(b2, b1, 0); break;
        case 3: r = sub8(b2, b1, m.cc & C); break;
        case 4: r = lg(b2 & b1); break;
        case 5: r = lg(b2 | b1); break;
        case 6: r = lg(b2 ^ b1); break;
        case 7: sub8(b2, b1, 0); break;
        }
        if ((op & 7) != 7) srg(r2, r);
      }
      *cyc = 4;
      return 1;
    }
    if (op == 0x38) { wr(--m.s, F_REG); wr(--m.s, E_REG); *cyc = 6; return 1; } /* PSHSW */
    if (op == 0x39) { se(rd(m.s++)); sf(rd(m.s++)); *cyc = 6; return 1; } /* PULSW */
    if (op == 0x3A) { wr(--m.u, F_REG); wr(--m.u, E_REG); *cyc = 6; return 1; } /* PSHUW */
    if (op == 0x3B) { se(rd(m.u++)); sf(rd(m.u++)); *cyc = 6; return 1; } /* PULUW */
    if (hi == 4) { sd(rmw16(lo, D)); *cyc = 3; return 1; }
    if (hi == 5) { m.w = rmw16(lo, m.w); *cyc = 3; return 1; }
    if (hi >= 8 && hi <= 11 && (lo == 0 || lo == 1 || lo == 6 || lo == 7 || lo == 11)) {
      int mode = hi & 3;
      if (mode == 0 && lo == 7) return 0;
      u16 a = 0, w = 0;
      if (mode == 0) w = im16();
      else { a = ea(mode); if (lo != 7) w = rw(a); }
      switch (lo) {
      case 0: m.w = sub16(m.w, w); break;
      case 1: sub16(m.w, w); break;
      case 6: m.w = lg16(w); break;
      case 7: ww(a, lg16(m.w)); break;
      case 11: m.w = add16(m.w, w); break;
      }
      *cyc = mode == 0 ? 5 : 6;
      return 1;
    }
    if ((hi == 13 || hi == 14 || hi == 15) && (lo == 12 || lo == 13)) { /* LDQ / STQ */
      int mode = hi - 12;
      u16 a = ea(mode);
      if (lo == 12) {
        u32 v = ((u32)rw(a) << 16) | rw(a + 2);
        sq(lg32(v));
        *cyc = 8;
      } else {
        ww(a, D);
        ww(a + 2, m.w);
        lg32(Q);
        *cyc = 8;
      }
      return 1;
    }
    return 0;
  }
  if (pg == 2) {
    if (op >= 0x38 && op <= 0x3B) { /* TFM */
      u8 p = im();
      int r0 = p >> 4, r1 = p & 15;
      u16 src = gr(r0), dst = gr(r1), n = m.w;
      int ds = (op == 0x39) ? -1 : 1;
      int dd = (op == 0x39) ? -1 : (op == 0x3A) ? 0 : 1;
      if (op == 0x3B) ds = 0;
      u32 count = n;
      while (n--) {
        wr(dst, rd(src));
        src += ds;
        dst += dd;
      }
      m.w = 0;
      srg(r0, src);
      srg(r1, dst);
      *cyc = 6 + 3 * (int)count;
      return 1;
    }
    if (op == 0x3C) { /* BITMD */
      u8 v = im() & (m.md & 0xC0);
      SF(Z, v ? 0 : Z);
      m.md &= ~0xC0;
      *cyc = 4;
      return 1;
    }
    if (op == 0x3D) { /* LDMD */
      m.md = (m.md & 0x02) | (im() & 0xC1);
      *cyc = 5;
      return 1;
    }
    if (hi == 4) { se(rmw(lo, E_REG)); *cyc = 3; return 1; }
    if (hi == 5) { sf(rmw(lo, F_REG)); *cyc = 3; return 1; }
    if (hi >= 8 && hi <= 15 && (lo == 0 || lo == 1 || lo == 6 || lo == 7 || lo == 11)) {
      int mode = hi & 3, is_f = hi >= 12;
      if (mode == 0 && lo == 7) return 0;
      u16 a = 0;
      u8 v = 0, r = is_f ? F_REG : E_REG;
      if (mode == 0) v = im();
      else { a = ea(mode); if (lo != 7) v = rd(a); }
      switch (lo) {
      case 0: r = sub8(r, v, 0); break;
      case 1: sub8(r, v, 0); break;
      case 6: r = lg(v); break;
      case 7: wr(a, lg(r)); break;
      case 11: r = add8(r, v, 0); break;
      }
      if (lo != 1 && lo != 7) { if (is_f) sf(r); else se(r); }
      *cyc = mode == 0 ? 3 : 4;
      return 1;
    }
    return 0;
  }
  return 0;
}
static void step(void) {
  u16 pc0 = m.pc;
  u8 op = im();
  int pg = 0;
  ex = 0;
  if (op == 0x10 || op == 0x11) {
    int pp = op == 0x10 ? 1 : 2;
    u8 next = rd(m.pc);
    if (base_[pp * 256 + next] == 0) {
      if (m.cpu6309) {
        int cyc = 0;
        im();
        if (step6309(pp, next, &cyc)) {
          m.cyc += cyc + ex;
          timer(cyc + ex);
          return;
        }
        m.pc = pc0 + 1;
      }
      step();
      m.cyc += 1;
      timer(1);
      return;
    }
    pg = pp;
    op = im();
  }
  if (m.cpu6309) {
    int cyc = 0;
    if (step6309(pg, op, &cyc)) {
      m.cyc += cyc + ex;
      timer(cyc + ex);
      return;
    }
  }
  int b = base_[pg * 256 + op];
  if (!b) {
    m.bad = 0x1000 | pg << 8 | op;
    m.pc = pc0;
    return;
  }
  int hi = op >> 4, lo = op & 15;
  if (pg == 1 && hi == 2) {
    u16 o = im16();
    if (cond(lo)) {
      m.pc += o;
      ex += 1;
    }
  } else if (hi == 0 || hi == 6 || hi == 7) {
    u16 a = ea(hi == 0 ? 1 : hi == 6 ? 2 : 3);
    if (lo == 14)
      m.pc = a;
    else {
      u8 v = lo == 15 ? 0 : rd(a);
      u8 r = rmw(lo, v);
      if (lo != 13)
        wr(a, r);
    }
  } else if (hi == 4)
    m.a = rmw(lo, m.a);
  else if (hi == 5)
    m.b = rmw(lo, m.b);
  else if (hi == 2) {
    int8_t o = im();
    if (cond(lo))
      m.pc += o;
  } else if (hi == 1)
    switch (lo) {
    case 2: break;
    case 3: m.bad = 3; break;
    case 6: {
      u16 o = im16();
      m.pc += o;
      break;
    }
    case 7: {
      u16 o = im16();
      m.s -= 2;
      ww(m.s, m.pc);
      m.pc += o;
      break;
    }
    case 9: {
      int c = 0;
      if ((m.a & 15) > 9 || m.cc & H)
        c |= 6;
      if ((m.a >> 4) > 9 || m.cc & C || ((m.a >> 4) > 8 && (m.a & 15) > 9))
        c |= 0x60;
      int r = m.a + c;
      m.a = r;
      SF(N | Z, nz8(m.a)); /* (V is undefined: left, as MC6809 does) */
      if (r > 255)
        m.cc |= C;
      break;
    }
    case 10: m.cc |= im(); break;
    case 12: m.cc &= im(); break;
    case 13:
      m.a = m.b & 0x80 ? 0xff : 0;
      SF(N | Z, nz16(D));
      break;
    case 14: {
      u8 p = im();
      u16 x = gr(p >> 4), y = gr(p & 15);
      srg(p >> 4, y);
      srg(p & 15, x);
      break;
    }
    case 15: {
      u8 p = im();
      srg(p & 15, gr(p >> 4));
      break;
    }
    default: m.bad = 4;
    }
  else if (hi == 3)
    switch (lo) {
    case 0:
      m.x = idx();
      SF(Z, m.x ? 0 : Z);
      break;
    case 1:
      m.y = idx();
      SF(Z, m.y ? 0 : Z);
      break;
    case 2: m.s = idx(); break;
    case 3: m.u = idx(); break;
    case 4:
    case 5:
    case 6:
    case 7: {
      u8 p = im();
      for (int i = 0; i < 8; i++)
        if (p >> i & 1)
          ex += i > 3 ? 2 : 1;
      if (lo == 4)
        psh(&m.s, m.u, p);
      else if (lo == 5)
        pul(&m.s, &m.u, p);
      else if (lo == 6)
        psh(&m.u, m.s, p);
      else
        pul(&m.u, &m.s, p);
      break;
    }
    case 9:
      m.pc = rw(m.s);
      m.s += 2;
      break;
    case 10: m.x += m.b; break;
    case 11: {
      pul(&m.s, &m.u, 1);
      if (m.cc & E) {
        pul(&m.s, &m.u, 0x06); /* A, B */
        if (m.cpu6309 && (m.md & 1)) {
          se(rd(m.s++));
          sf(rd(m.s++));
        }
        pul(&m.s, &m.u, 0xf8); /* DP, X, Y, U, PC */
        b = (m.cpu6309 && (m.md & 1)) ? 17 : 15;
      } else
        pul(&m.s, &m.u, 0x80);
      break;
    }
    case 13: {
      u16 r = m.a * m.b;
      sd(r);
      SF(Z | C, (r ? 0 : Z) | (r & 0x80 ? C : 0));
      break;
    }
    default: m.bad = 5;
    }
  else {
    int mode = hi & 3, B = hi & 4;
    u8 *R = B ? &m.b : &m.a;
    int wide = lo == 3 || lo >= 12;
    u16 a = 0, w = 0;
    u8 v = 0;
    if (mode == 0) {
      if (lo == 13 && !B) {
        int8_t o = im();
        m.s -= 2;
        ww(m.s, m.pc);
        m.pc += o;
        goto done;
      }
      if (wide)
        w = im16();
      else
        v = im();
    } else {
      a = ea(mode);
      if (lo == 7 || lo == 13 || lo == 15) {
      } else if (wide)
        w = rw(a);
      else
        v = rd(a);
    }
    switch (lo) {
    case 0: *R = sub8(*R, v, 0); break;
    case 1: sub8(*R, v, 0); break;
    case 2: *R = sub8(*R, v, m.cc & C); break;
    case 3:
      if (pg == 1)
        sub16(D, w);
      else if (pg == 2)
        sub16(m.u, w);
      else if (B)
        sd(add16(D, w));
      else
        sd(sub16(D, w));
      break;
    case 4: *R = lg(*R & v); break;
    case 5: lg(*R & v); break;
    case 6: *R = lg(v); break;
    case 7: wr(a, lg(*R)); break;
    case 8: *R = lg(*R ^ v); break;
    case 9: *R = add8(*R, v, m.cc & C); break;
    case 10: *R = lg(*R | v); break;
    case 11: *R = add8(*R, v, 0); break;
    case 12:
      if (B)
        sd(lg16(w));
      else if (pg == 1)
        sub16(m.y, w);
      else if (pg == 2)
        sub16(m.s, w);
      else
        sub16(m.x, w);
      break;
    case 13:
      if (B)
        ww(a, lg16(D));
      else {
        m.s -= 2;
        ww(m.s, m.pc);
        m.pc = a;
      }
      break;
    case 14: {
      u16 *q = B ? (pg == 1 ? &m.s : &m.u) : (pg == 1 ? &m.y : &m.x);
      *q = lg16(w);
      break;
    }
    case 15: {
      u16 *q = B ? (pg == 1 ? &m.s : &m.u) : (pg == 1 ? &m.y : &m.x);
      ww(a, lg16(*q));
      break;
    }
    }
  }
done:
  m.cyc += b + ex;
  timer(b + ex);
}
/* Where the time goes: cycles by the code's place in RAM, while prof_on (profile.py). */
static u32 prof[0x80 * 0x2000];
static int prof_on;
/* and with what each function called, by its first instruction: a call is an
 * instruction that leaves its successor's address on the stack; it is over when
 * the stack is higher again. */
static u32 prof_all[0x80 * 0x2000], prof_calls[0x80 * 0x2000];
static struct { u32 at; i64 from; u16 s; } prof_stack[256];
static int prof_depth;
#define PLACE(pc) (((pc) >= 0xFE00 ? 0x3F : m.mmu[(pc) >> 13] & 0x7f) * 0x2000 + ((pc) & 0x1fff))
u32 *fs_profile_all(void) { return prof_all; }
u32 *fs_profile_calls(void) { return prof_calls; }
u32 *fs_profile(int on) {
  if (on > 0) {
    memset(prof, 0, sizeof prof);
    memset(prof_all, 0, sizeof prof_all);
    memset(prof_calls, 0, sizeof prof_calls);
    prof_depth = 0;
  }
  if (on >= 0) prof_on = on;
  return prof;
}
void fs_pal(int on) {
  pal = on;
  cpf = on ? 114 * 312 : 1789773 / 60;
  pal_hs = pal_vs = 0;
  pal_line = -1;
  memset(hoff_line, 0, sizeof hoff_line);
}
i64 *fs_hoff(void) { return hoff_line[0]; }
/* one instruction, for the test */
void fs_step(void) { step(); }
/* Run to the end of the frame (1), a hook (2) or an opcode that isn't there (3).
 * `skip`: not the hook at the pc */
int fs_run(int skip) {
  while (m.cyc < m.next_vsync) {
    if (!skip && hook[m.pc] && (m.pc >= 0x6000 || m.pc < 0x2000 || hook[m.pc] == (m.mmu[1] & 0x7f)))
      return 2;
    skip = 0;
    if (prof_on) {
      u32 at = PLACE(m.pc);
      u16 pc = m.pc, sp = m.s;
      i64 was = m.cyc;
      step();
      prof[at] += (u32)(m.cyc - was);
      while (prof_depth && m.s > prof_stack[prof_depth - 1].s) {
        int i, again = 0;
        --prof_depth;
        for (i = 0; i < prof_depth; ++i) again |= prof_stack[i].at == prof_stack[prof_depth].at;
        if (!again) prof_all[prof_stack[prof_depth].at] += (u32)(m.cyc - prof_stack[prof_depth].from);
      }
      if (m.s == (u16)(sp - 2) && prof_depth < 256) {
        u16 back = rw(m.s);
        if (back > pc && back <= pc + 5 && m.pc != back) {
          prof_stack[prof_depth].at = PLACE(m.pc);
          prof_stack[prof_depth].from = was;
          prof_stack[prof_depth++].s = m.s;
          ++prof_calls[PLACE(m.pc)];
        }
      }
    } else
      step();
    if (m.bad)
      return 3;
    if ((m.firqp & m.firqm) && (m.init0 & 0x10) && !(m.cc & F)) {
      m.cc &= ~E;
      m.s -= 2;
      ww(m.s, m.pc);
      wr(--m.s, m.cc);
      m.cc |= F | I;
      m.pc = rw(0xFFF6);
      m.cyc += 10;
    } else if ((m.irqp & m.irqm & 8) && (m.init0 & 0x20) && !(m.cc & I)) {
      m.cc |= E;
      if (m.cpu6309 && (m.md & 1)) {
        psh(&m.s, m.u, 0xf8); /* PC, U, Y, X, DP */
        wr(--m.s, F_REG);
        wr(--m.s, E_REG);
        psh(&m.s, m.u, 0x07); /* B, A, CC */
        m.cyc += 21;
      } else {
        psh(&m.s, m.u, 0xff);
        m.cyc += 19;
      }
      m.cc |= I;
      m.pc = rw(0xFFF8);
    }
  }
  m.next_vsync += CPF;
  m.frame++;
  pal_vs = 1;
  m.irqp |= 8;
  if (m.firqm & 8) m.firqp |= 8;
  return 1;
}
