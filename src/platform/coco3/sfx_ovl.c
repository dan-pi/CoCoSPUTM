/* CoCoSPUTM - SCUMM adventure game engine for the Tandy Color Computer 3
 * Copyright (C) 2026 dan-pi and contributors.
 *
 * SPDX-License-Identifier: GPL-3.0-only
 */

/* the v3 games' AdLib sound effects (DRV_SFX.BIN): a port of the
 * effect half of ScummVM's engines/scumm/players/player_ad.cpp (Copyright the
 * ScummVM developers, GPL-3 or later).
 *
 * The effects are not the music's MIDI-like tracks: they are instrument and
 * note records whose envelopes rewrite OPL registers 118 times a second. On a
 * real OPL2/3 the writes go to the chip as ScummVM makes them. On the
 * SuperSprite FM+'s YM2413 they are mapped: pitch and volume follow exactly,
 * but there is only one user instrument, so an effect's channels share it
 * (whichever wrote last), and it has no additive connection.
 *
 * An overlay of its own at $9000, linked without the engine: its one entry is
 * sfx_entry, reached through sound_asm.asm's sfx_call with interrupts off.
 * The music driver leaves alone the voices named in *shared.
 */
#include <stdint.h>

#define SFX_SLOTS   2
#define SFX_RES_MAX 144
#ifdef SFX_V4_AT
#define SFX_PACK_CACHE 1
#ifdef GAME_PASS
#define SFX_LO_BYTES   0u
#define SFX_HI_BYTES   0u
#else
#define SFX_LO_BYTES   0u
#define SFX_HI_OFF     0x1C40u
#define SFX_HI_BYTES   0x03C0u
#endif
#define SFX_EXT_OFF    0x1480u
#define SFX_EXT_BYTES  0x0980u
#endif
#define NONE        0xFF

enum { OP_INIT, OP_START, OP_STOP, OP_PLAYING, OP_TICK };
enum { ST_PREINIT, ST_ATTACK, ST_DECAY, ST_SUSTAIN, ST_RELEASE, ST_OFF };
enum { CH_OFF, CH_PARSE, CH_PLAY };

/* (ovl_sfx.asm goes by these offsets) */
struct note {
  uint8_t state, bias, preinc;
  int16_t value, adjust;
  uint16_t playtime, sustain;
  uint16_t stepinc, step, counter, timer;
};
struct chan {
  uint8_t state, hw;
  uint8_t cur, start;                    /* offsets into the slot's resource */
  uint8_t instr[7];
  struct note notes[2];
};
struct slot {
  uint8_t id, priority;                  /* id NONE: free */
  struct chan ch[3];
  uint8_t res[SFX_RES_MAX];
};
/* shared with the music driver (engine's sfx_shared) */
struct sfx_share {
  uint16_t voices;                       /* bit v: voice v is an effect's */
  uint8_t top;                           /* the highest voice effects may take */
  uint8_t dirty;                         /* the YM2413's user instrument changed */
};

void sfx_reg(uint8_t reg, uint8_t value);   /* the chip's write (ovl_sfx.asm) */

struct slot sfx_slots[SFX_SLOTS];
#define slots sfx_slots

#ifdef SFX_PACK_CACHE
#if SFX_LO_BYTES > 0
static uint8_t cache_lo[SFX_LO_BYTES];
static uint16_t lo_used;
#endif
#if SFX_HI_BYTES > 0
static uint16_t hi_used;
#endif
static uint16_t ext_used;
static uint8_t ext_ok;

#define SLOT5 (*(volatile uint8_t *)0xFFA5)

static uint16_t pool_find(const uint8_t *pool, uint16_t used, uint8_t id)
{
  uint16_t at = 0;
  while (at < used) {
    uint8_t len = pool[at + 1];
    if (pool[at] == id) return at + 1;
    at += (uint16_t)len + 2;
  }
  return 0;
}

static void pool_put(uint8_t *pool, uint16_t *used, uint8_t id, const uint8_t *p, uint8_t len)
{
  uint16_t at = *used;
  uint8_t i;
  pool[at++] = id;
  pool[at++] = len;
  for (i = 0; i < len; ++i) pool[at + i] = p[i];
  *used = at + len;
}

static void cache_put(uint8_t id, const uint8_t *p, uint8_t len)
{
  uint16_t need = (uint16_t)len + 2;
#if SFX_LO_BYTES > 0
  if (pool_find(cache_lo, lo_used, id)) return;
#endif
#if SFX_HI_BYTES > 0
  if (pool_find((const uint8_t *)(0x8000u + SFX_HI_OFF), hi_used, id)) return;
#endif
  if (ext_ok) {
    uint8_t saved = SLOT5 & 0x3F;
    uint16_t hit;
    SLOT5 = SFX_V4_BLK;
    hit = pool_find((const uint8_t *)(0xA000u + SFX_EXT_OFF), ext_used, id);
    SLOT5 = saved;
    if (hit) return;
  }
#if SFX_LO_BYTES > 0
  if (lo_used + need <= SFX_LO_BYTES) {
    pool_put(cache_lo, &lo_used, id, p, len);
    return;
  }
#endif
#if SFX_HI_BYTES > 0
  if (hi_used + need <= SFX_HI_BYTES) {
    pool_put((uint8_t *)(0x8000u + SFX_HI_OFF), &hi_used, id, p, len);
    return;
  }
#endif
  if (ext_ok) {
    uint8_t saved = SLOT5 & 0x3F;
    SLOT5 = SFX_V4_BLK;
    if (ext_used + need > SFX_EXT_BYTES) ext_used = 0;
    pool_put((uint8_t *)(0xA000u + SFX_EXT_OFF), &ext_used, id, p, len);
    SLOT5 = saved;
  }
#if SFX_HI_BYTES > 0
  else {
    hi_used = 0;
    pool_put((uint8_t *)(0x8000u + SFX_HI_OFF), &hi_used, id, p, len);
  }
#endif
}

static uint8_t start(uint8_t id, const uint8_t *p, uint8_t len);

static uint8_t cache_start(uint8_t id)
{
  uint16_t at;
#if SFX_LO_BYTES > 0
  at = pool_find(cache_lo, lo_used, id);
  if (at) {
    return start(id, &cache_lo[at + 1], cache_lo[at]);
  }
#endif
#if SFX_HI_BYTES > 0
  {
    const uint8_t *hi = (const uint8_t *)(0x8000u + SFX_HI_OFF);
    at = pool_find(hi, hi_used, id);
    if (at) {
      return start(id, hi + at + 1, hi[at]);
    }
  }
#endif
  if (ext_ok) {
    uint8_t saved = SLOT5 & 0x3F, r = 0;
    const uint8_t *ext = (const uint8_t *)(0xA000u + SFX_EXT_OFF);
    SLOT5 = SFX_V4_BLK;
    at = pool_find(ext, ext_used, id);
    if (at) r = start(id, ext + at + 1, ext[at]);
    SLOT5 = saved;
    return r;
  }
  return 0;
}
#endif
uint8_t sfx_regs[256];
#define regs sfx_regs
/* (sfx_regs: what an OPL2 would hold) */
static uint8_t voice_prio[9];
static uint8_t voice_slot[9];            /* NONE: free */
struct sfx_share *sfx_shared_at;
#define shared sfx_shared_at
uint8_t sfx_opll;                        /* 1: the YM2413 (ovl_sfx.asm too) */
#define opll sfx_opll
uint8_t sfx_vinst[9];                    /* YM2413 instrument per voice (0 = user, 1-15 ROM) */
static uint8_t sfx_user_hw;              /* voice owning YM2413 user instrument 0 */
static uint8_t rnd_seed;
static uint8_t quarter;

static const uint8_t op_offset[18] =
  { 0,3,1,4,2,5,8,11,9,12,10,13,16,19,17,20,18,21 };
static const uint8_t bias_table[7] = { 0,0,0x3F,0,0x3F,0,0 };
static const uint16_t num_steps[16] =
  { 1,4,6,8,10,14,18,24,36,64,100,160,240,340,600,1200 };
static const uint8_t adjust_scale[7] = { 255,7,63,15,63,15,63 };
static const uint8_t chan_op[7] = { 0,0,1,1,0,0,0 };
static const uint8_t base_reg[7] = { 0xA0,0xC0,0x40,0x20,0x40,0x20,0x00 };
static const uint8_t reg_mask[7] = { 0xFF,0x0E,0x3F,0x0F,0x3F,0x0F,0x00 };

/* -- the chip -------------------------------------------------------------- */

/* voice v's F-number, block and key on the YM2413 (half the OPL's F-number,
 * the same block) */
static void opll_pitch(uint8_t v)
{
  uint8_t lo = regs[0xA0 + v], hi = regs[0xB0 + v];
  uint8_t flo = (uint8_t)((lo >> 1) | (hi << 7));
  uint8_t r = (uint8_t)(((hi >> 1) & 1) | (((hi >> 2) & 7) << 1));
  if (hi & 0x20) {
    r |= 0x10;
  }
  sfx_reg((uint8_t)(0x10 + v), flo);
  sfx_reg((uint8_t)(0x20 + v), r);
}

/* OPL register r of voice v, part `op` (0 the modulator, 1 the carrier), as
 * the YM2413's user instrument and volume */
static void opll_operator(uint8_t r, uint8_t v, uint8_t op, uint8_t value)
{
  uint8_t group = r & 0xE0, m = op_offset[(uint8_t)(v << 1)];
  uint8_t inst = sfx_vinst[v];
  if (group == 0x40 && op) {
    sfx_reg((uint8_t)(0x30 + v), (uint8_t)((inst << 4) | ((value & 0x3F) >> 2)));
    if (!inst) {
      sfx_reg(3, (uint8_t)((regs[3 + 0x40 + m] & 0xC0) | ((regs[0xE0 + 3 + m] & 1) << 4)
                           | ((regs[0xE0 + m] & 1) << 3) | ((regs[0xC0 + v] >> 1) & 7)));
      shared->dirty = 1;
    }
    return;
  }
  if (inst) {
    return;                              /* ROM instrument: leave user patch 0..7 alone */
  }
  shared->dirty = 1;
  if (group == 0x20) {
    sfx_reg(op, value);
  }
  else if (group == 0x40) {
    if ((regs[0xC0 + v] & 1) && (value & 0x3F) < 0x24) {
      value = (uint8_t)((value & 0xC0) | 0x24);
    }
    sfx_reg(2, value);
  }
  else if (group == 0x60) {
    sfx_reg((uint8_t)(4 + op), value);
  }
  else if (group == 0x80) {
    sfx_reg((uint8_t)(6 + op), value);
  }
  else {                                 /* a waveform or C0: register 3 */
    sfx_reg(3, (uint8_t)((regs[0x40 + 3 + m] & 0xC0) | ((regs[0xE0 + 3 + m] & 1) << 4)
                         | ((regs[0xE0 + m] & 1) << 3) | ((regs[0xC0 + v] >> 1) & 7)));
  }
}

/* one write of the player's, for voice v (op: which operator, if one's) */
static void write_reg(uint8_t r, uint8_t value, uint8_t v, uint8_t op)
{
  regs[r] = value;
  if (!opll) {
    sfx_reg(r, value);
  }
  else if ((r & 0xF0) == 0xA0 || (r & 0xF0) == 0xB0) {
    if (r != 0xBD) {
      opll_pitch(v);
    }
  }
  else {
    opll_operator(r, v, op, value);
  }
}

/* -- voices and slots ------------------------------------------------------ */

static void clear_channel(struct chan *c)
{
  write_reg((uint8_t)(0xA0 + c->hw), 0, c->hw, 0);
  write_reg((uint8_t)(0xB0 + c->hw), 0, c->hw, 0);
}

static void free_voice(uint8_t v)
{
  voice_slot[v] = NONE;
  sfx_vinst[v] = 0;
  if (sfx_user_hw == v) {
    sfx_user_hw = NONE;
  }
  shared->voices &= (uint16_t)~(1u << v);
}

void sfx_stop_slot(struct slot *s)
{
  uint8_t i;
  if (s->id == NONE) {
    return;
  }
  for (i = 0; i < 3; ++i) {
    struct chan *c = &s->ch[i];
    if (c->state != CH_OFF) {
      clear_channel(c);
      c->state = CH_OFF;
    }
    if (c->hw != NONE) {
      free_voice(c->hw);
      c->hw = NONE;
    }
  }
  s->id = NONE;
}

/* a free voice from the top down, else the lowest priority's (not our own) */
static uint8_t take_voice(uint8_t priority, uint8_t owner)
{
  uint8_t v = shared->top, found = NONE, least = priority;
  for (;;) {
    if (voice_slot[v] == NONE) {
      found = v;
      break;
    }
    if (voice_prio[v] <= least && voice_slot[v] != owner) {
      least = voice_prio[v];
      found = v;
    }
    if (!v) {
      break;
    }
    --v;
  }
  if (found != NONE) {
    if (voice_slot[found] != NONE) {
      sfx_stop_slot(&slots[voice_slot[found]]);
    }
    voice_slot[found] = owner;
    voice_prio[found] = priority;
    shared->voices |= (uint16_t)(1u << found);
    if (opll) {
      sfx_reg((uint8_t)(0x20 + found), 0);   /* (a music note on it: off) */
    }
  }
  return found;
}

static uint8_t open_channel(struct slot *s, uint8_t n, uint8_t at, uint8_t owner)
{
  struct chan *c = &s->ch[n];
  c->hw = take_voice(s->priority, owner);
  if (c->hw == NONE) {
    return 0;
  }
  c->cur = c->start = at;
  c->state = CH_PARSE;
  return 1;
}

/* `res` is the resource from its priority byte, `len` bytes of it */
static uint8_t start(uint8_t id, const uint8_t *res, uint8_t len)
{
  struct slot *s = 0;
  uint8_t i, k, n, at, least = res[0];
  for (i = 0; i < SFX_SLOTS; ++i) {      /* a free slot, else the least one */
    if (slots[i].id == NONE) {
      s = &slots[i];
      k = i;
      break;
    }
    if (slots[i].priority <= least) {
      least = slots[i].priority;
      s = &slots[i];
      k = i;
    }
  }
  if (!s || len > SFX_RES_MAX) {
    return 0;
  }
  sfx_stop_slot(s);
  for (i = 0; i < len; ++i) {
    s->res[i] = res[i];
  }
  for (; i < SFX_RES_MAX; ++i) {
    s->res[i] = 0xFF;
  }
  for (i = 0; i < 3; ++i) {
    s->ch[i].state = CH_OFF;
    s->ch[i].hw = NONE;
  }
  s->id = id;
  s->priority = res[0];
  if (!open_channel(s, 0, 2, k)) {
    s->id = NONE;
    return 0;
  }
  n = 1;
  for (at = 2; at < SFX_RES_MAX && (i = s->res[at]) != 0xFF;) {
    if (i == 1) {
      at = (uint8_t)(at + 15);
    }
    else if (i == 2) {
      at = (uint8_t)(at + 11);
    }
    else if (i == 0x80) {
      ++at;
    }
    else {
      ++at;                              /* another channel's start */
      if (n >= 3 || !open_channel(s, n, at, k)) {
        sfx_stop_slot(s);
        return 0;
      }
      ++n;
    }
  }
  return 1;
}

/* -- the envelopes --------------------------------------------------------- */

static uint8_t get_rnd(void)
{
  if (rnd_seed & 1) {
    rnd_seed = (uint8_t)((rnd_seed >> 1) ^ 0xB8);
  }
  else {
    rnd_seed >>= 1;
  }
  return rnd_seed;
}

static uint8_t reg_of(uint8_t v, uint8_t param)
{
  if (param >= 2) {
    return (uint8_t)(base_reg[param] + op_offset[(uint8_t)(chan_op[param] + (v << 1))]);
  }
  return (uint8_t)(base_reg[param] + v);
}

static uint8_t read_param(uint8_t v, uint8_t instead, uint8_t param)
{
  uint8_t x;
  if (param >= 6) {
    return 0;
  }
  x = instead ? instead : regs[reg_of(v, param)];
  x &= reg_mask[param];
  return param == 1 ? (uint8_t)(x >> 1) : x;
}

static void set_envelope(struct note *n, uint16_t steps, int16_t adjust)
{
  uint16_t mag = (uint16_t)(adjust < 0 ? -adjust : adjust);
  n->preinc = 0;
  if (mag > steps) {
    int16_t q = (int16_t)(mag / steps);
    n->preinc = 1;
    n->adjust = adjust < 0 ? (int16_t)-q : q;
    n->stepinc = (uint16_t)(mag % steps);
  }
  else {
    n->adjust = adjust;
    n->stepinc = mag;
  }
  n->step = steps;
  n->counter = 0;
  n->timer = steps;
}

/* the note's next state; 1 when it is over. `p`: its 5 bytes */
static uint8_t next_state(struct note *n, struct chan *c, const uint8_t *p)
{
  uint8_t param = p[0] & 7, value, t1, t2;
  uint16_t steps, level, product;
  if (++n->state == ST_OFF) {
    return 1;
  }
  n->bias = bias_table[param];
  value = read_param(c->hw, n->state == ST_ATTACK ? c->instr[param] : 0, param);
  if (n->bias) {
    value = (uint8_t)(n->bias - value);
  }
  n->value = value;
  if (n->state == ST_SUSTAIN) {
    steps = num_steps[p[3] >> 4];
    if (p[0] & 0x40) {                   /* (rnd * steps >> 8) + 1 */
      uint8_t r = get_rnd();
      steps = (uint16_t)(r * (steps >> 8) + ((r * (steps & 0xFF)) >> 8) + 1);
    }
    n->sustain = steps;
    return 0;
  }
  if (n->state == ST_RELEASE) {
    t1 = p[3] & 0x0F;
    t2 = 0;
  }
  else {
    t1 = p[n->state] >> 4;               /* attack p[1], decay p[2] */
    t2 = p[n->state] & 0x0F;
  }
  product = (uint16_t)((uint16_t)t2 * adjust_scale[param]);
  level = 0;
  if (product) {
    level = (uint16_t)((product - 1) / 15);
  }   /* t2 * 4369 * scale >> 16 */
  set_envelope(n, num_steps[t1], (int16_t)((int16_t)level - value));
  return 0;
}

static void note_off_on(uint8_t v)
{
  uint8_t x = regs[0xB0 + v];
  write_reg((uint8_t)(0xB0 + v), x & 0xDF, v, 0);
  write_reg((uint8_t)(0xB0 + v), x | 0x20, v, 0);
}

static void first_note(struct note *n, struct chan *c, const uint8_t *p)
{
  if (p[0] & 0x80) {
    n->state = ST_PREINIT;
    next_state(n, c, p);
    n->playtime = 0;
    if (p[0] & 0x20) {
      n->playtime = (uint16_t)((uint16_t)(p[4] >> 4) * 118 + ((p[4] & 0x0F) << 3));
    }
  }
}

/* an instrument record: 15 bytes from the 1 */
static void instrument(struct chan *c, const uint8_t *p)
{
  uint8_t v = c->hw, k, r;
  if (opll) {
    if (sfx_user_hw == NONE || sfx_user_hw == v) {
      sfx_user_hw = v;
      sfx_vinst[v] = 0;
    }
    else {
      sfx_vinst[v] = (p[2] & 1) ? 4 : ((p[3] & 15) > (p[8] & 15) ? 11 : 3);
    }
  }
  c->instr[0] = p[0];
  c->instr[1] = p[2];
  c->instr[2] = p[9];
  c->instr[3] = p[8];
  c->instr[4] = p[4];
  c->instr[5] = p[3];
  c->instr[6] = 0;
  write_reg((uint8_t)(0xC0 + v), p[2], v, 0);
  p += 3;
  for (k = 0; k < 2; ++k) {
    r = op_offset[(uint8_t)((v << 1) + k)];
    write_reg((uint8_t)(0x20 + r), *p++, v, k);
    write_reg((uint8_t)(0x40 + r), *p++, v, k);
    write_reg((uint8_t)(0x60 + r), *p++, v, k);
    write_reg((uint8_t)(0x80 + r), *p++, v, k);
    write_reg((uint8_t)(0xE0 + r), *p++, v, k);
  }
}

void sfx_parse(struct slot *s, struct chan *c)
{
  uint8_t guard = 0;
  while (++guard < 32) {                 /* (a loop with no note in it ends) */
    const uint8_t *p = &s->res[c->cur];
    if (p[0] == 1) {
      ++p;
      instrument(c, p);
      write_reg((uint8_t)(0xA0 + c->hw), p[0], c->hw, 0);
      write_reg((uint8_t)(0xB0 + c->hw), p[1] & 0xDF, c->hw, 0);
      c->cur = (uint8_t)(c->cur + 15);
    }
    else if (p[0] == 2) {
      ++p;
      c->state = CH_PLAY;
      note_off_on(c->hw);
      first_note(&c->notes[0], c, p);
      first_note(&c->notes[1], c, p + 5);
      return;
    }
    else if (p[0] == 0x80) {
      c->cur = c->start;
    }
    else {
      break;                             /* the next channel's start: done */
    }
  }
  clear_channel(c);
  c->state = CH_OFF;
}

/* The envelopes themselves are in ovl_sfx.asm, by the offsets of the structs
 * above: compiled from C, three channels took longer than a frame. It calls
 * these. */

/* a note's phase has ended: the next, or the next record */
void sfx_note_done(struct chan *c, struct note *n, const uint8_t *p)
{
  if (next_state(n, c, p)) {
    if (!(p[0] & 0x08)) {
      c->cur = (uint8_t)(c->cur + 11);
      c->state = CH_PARSE;
      n->state = ST_OFF;                 /* (the caller's sign: no more of it) */
      return;
    }
    if (p[0] & 0x10) {
      note_off_on(c->hw);
    }
    n->state = ST_PREINIT;
    next_state(n, c, p);
  }
}

/* one of ScummVM's effect updates (every 4th of its 472 Hz callbacks) */
void sfx_update(void);

#ifndef SLOT5
#define SLOT5 (*(volatile uint8_t *)0xFFA5)
#endif
#ifdef SFX_V4_AT
/* Monkey Island and the Passport: only the sound's "AD" block is loaded, at
 * SFX_V4_AT in block `blk` (memmap.h's SFX_LOAD_AT): u32 size, "AD", then as
 * below from the priority. 0 if it is too long, or music. */
static uint8_t start_block(uint8_t id, uint8_t blk)
{
  const uint8_t *q = (const uint8_t *)(0xA000u + SFX_V4_AT);
  uint8_t saved = SLOT5 & 0x3F, result = 0;
  SLOT5 = blk;
  if (!q[1] && q[0] >= 10 && q[0] <= SFX_RES_MAX + 6 && q[8] != 0x80) {
    uint8_t len = (uint8_t)(q[0] - 6), i;
    result = start(id, q + 6, len);
    if (result) {
      for (i = 0; i < SFX_SLOTS; ++i) {
        if (slots[i].id == id) {
          cache_put(id, slots[i].res, len);
          break;
        }
      }
    }
  }
  SLOT5 = saved;
  return result;
}
#else
/* The sound resource in 8K block `blk`, as loaded from the LFL file (the
 * PCjr block, whose first word is its size, then the AdLib block: size, 2
 * bytes, priority, channel, the records), read through slot 5. 0 if it has
 * no effect there. */
static uint8_t start_block(uint8_t id, uint8_t blk)
{
  const uint8_t *q;
  uint16_t pcjr, size;
  uint8_t saved = SLOT5 & 0x3F, result = 0;
  SLOT5 = blk;
  q = (const uint8_t *)0xA000u;
  pcjr = (uint16_t)(q[0] | ((uint16_t)q[1] << 8));
  if (pcjr < 0x1000u) {
    q += pcjr;
    size = (uint16_t)(q[0] | ((uint16_t)q[1] << 8));
    if (size >= 8 && size <= SFX_RES_MAX + 4 && q[6] != 0x80 && q[6] != 0x81) {
      result = start(id, q + 4, (uint8_t)(size - 4));
    }
  }
  SLOT5 = saved;
  return result;
}

#endif

/* The one entry. INIT: arg 1 = the YM2413, p = the shared block. START: arg
 * = id, p = the block the sound is loaded in. STOP: arg =
 * id, 0xFF all. PLAYING: arg = id. TICK: once a 60 Hz frame.
 * Returns START/PLAYING: 1 or 0; else 1 while any effect plays. */
uint8_t sfx_entry(uint8_t op, uint8_t arg, uint16_t p)
{
  uint8_t i, any = 0;
  struct slot *s;
  if (op == OP_INIT) {
    opll = arg & 1;
    shared = (struct sfx_share *)p;
    shared->voices = 0;
    shared->top = 8;
    shared->dirty = 0;
#ifdef SFX_PACK_CACHE
    ext_ok = !(arg & 2);
#endif
    sfx_user_hw = NONE;
    rnd_seed = 1;
    quarter = 0;
    for (i = 0; i < SFX_SLOTS; ++i) {
      slots[i].id = NONE;
    }
    for (i = 0; i < 9; ++i) {
      voice_slot[i] = NONE;
      sfx_vinst[i] = 0;
    }
#ifdef SFX_PACK_CACHE
#if SFX_LO_BYTES > 0
    lo_used = 0;
#endif
#if SFX_HI_BYTES > 0
    hi_used = 0;
#endif
    ext_used = 0;
#endif
    i = 0;
    do {
      regs[i] = 0;
    } while (++i);
    return 0;
  }
  if (op == OP_START) {
    for (s = slots; s < slots + SFX_SLOTS; ++s) {  /* (asked again: from the top) */
      if (s->id == arg) {
        sfx_stop_slot(s);
      }
    }
    if (!opll) {
      sfx_reg(0x01, 0x20);               /* waveform select on */
    }
#ifdef SFX_PACK_CACHE
    return p ? start_block(arg, (uint8_t)p) : cache_start(arg);
#else
    return start_block(arg, (uint8_t)p);
#endif
  }
  if (op == OP_TICK) {
    sfx_update();                        /* 118 a second: two a frame */
    sfx_update();
  }
  /* (by pointer: CMOC 0.1.102 miscompiles `arg == slots[i].id`, loading arg
   * over half of the index it then uses) */
  for (s = slots; s < slots + SFX_SLOTS; ++s) {
    if (s->id != NONE) {
      if (op == OP_STOP && (arg == 0xFF || arg == s->id)) {
        sfx_stop_slot(s);
        continue;
      }
      if (op == OP_PLAYING && arg == s->id) {
        return 1;
      }
      any = 1;
    }
  }
  return op == OP_PLAYING ? 0 : any;
}
