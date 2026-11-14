/* SPUTM-CoCo - the C64 games' sound driver, for an xSID
 *
 * A port of ScummVM's Player_SID (engines/scumm/players/player_sid.cpp,
 * itself a reconstruction of the C64 releases' 6502 driver; the $xxxx notes
 * are its addresses), by way of tools/coco3/sidplayer.py, the reference the
 * tests compare against. It plays the C64 versions' own sound resources
 * (music and effects, which take voices from each other by priority) on a
 * SID: the 60 Hz tick runs it and it writes the SID's registers.
 *
 * The C64 sounds are one blob (tools/coco3/c64data.py blob), loaded into
 * the first blocks of the sound area: 128 big-endian offsets (0 = no such
 * sound), then each sound as the game loads it (its 2-byte length first),
 * padded with 32 zero bytes (the driver reads a little past some). The
 * driver's "pointers" are 16-bit addresses: blob offsets, or CHAN_BUF and
 * up for its three channel buffers, which live here.
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 */

#include "sound.h"
#include "memmap.h"
#include "sid_player.h"

#if XSID

#define SID      ((volatile uint8_t *)XSID_BASE)
#define MPAK_SEL (*(volatile uint8_t *)0xFF7F)
#define GIME_MMU6 (*(volatile uint8_t *)0xFFA6)
#define WIN      ((uint8_t *)0xC000)     /* blob blocks, through slot 6 */

#define CHAN_BUF 0xFE00u                  /* channel buffer c at CHAN_BUF + 64 c */
#define NONE     0u

static const uint8_t BITMASK[7] = { 0x01, 0x02, 0x04, 0x08, 0x10, 0x20, 0x40 };
static const uint8_t SID_REG_OFFSET[7] = { 0, 7, 14, 21, 2, 9, 16 };
static const uint16_t FREQ_TBL[97] = {
  0x0000, 0x010C, 0x011C, 0x012D, 0x013E, 0x0151, 0x0166, 0x017B,
  0x0191, 0x01A9, 0x01C3, 0x01DD, 0x01FA, 0x0218, 0x0238, 0x025A,
  0x027D, 0x02A3, 0x02CC, 0x02F6, 0x0323, 0x0353, 0x0386, 0x03BB,
  0x03F4, 0x0430, 0x0470, 0x04B4, 0x04FB, 0x0547, 0x0598, 0x05ED,
  0x0647, 0x06A7, 0x070C, 0x0777, 0x07E9, 0x0861, 0x08E1, 0x0968,
  0x09F7, 0x0A8F, 0x0B30, 0x0BDA, 0x0C8F, 0x0D4E, 0x0E18, 0x0EEF,
  0x0FD2, 0x10C3, 0x11C3, 0x12D1, 0x13EF, 0x151F, 0x1660, 0x17B5,
  0x191E, 0x1A9C, 0x1C31, 0x1DDF, 0x1FA5, 0x2187, 0x2386, 0x25A2,
  0x27DF, 0x2A3E, 0x2CC1, 0x2F6B, 0x323C, 0x3539, 0x3863, 0x3BBE,
  0x3F4B, 0x430F, 0x470C, 0x4B45, 0x4FBF, 0x547D, 0x5983, 0x5ED6,
  0x6479, 0x6A73, 0x70C7, 0x777C, 0x7E97, 0x861E, 0x8E18, 0x968B,
  0x9F7E, 0xA8FA, 0xB306, 0xBDAC, 0xC8F3, 0xD4E6, 0xE18F, 0xEEF8,
  0xFD2E
};
static const uint8_t CHAN_INIT[3][45] = {
  { 0x00,0x00,0x00,0x00,0x7f,0x01,0x19,0x00,0x00,0x00,0x2d,0x00,0x00,0x00,0x00,0x00,
    0x00,0x00,0xf0,0x40,0x10,0x04,0x00,0x00,0x00,0x04,0x27,0x03,0xff,0xff,0x01,0x00,
    0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00 },
  { 0x00,0x00,0x00,0x00,0x7f,0x01,0x19,0x00,0x00,0x00,0x2d,0x00,0x00,0x00,0x00,0x00,
    0x00,0x00,0xf0,0x20,0x10,0x04,0x00,0x00,0x00,0x04,0x27,0x03,0xff,0xff,0x02,0x00,
    0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00 },
  { 0x00,0x00,0x00,0x00,0x7f,0x01,0x19,0x00,0x00,0x00,0x2d,0x00,0x00,0x00,0x00,0x00,
    0x00,0x00,0xf0,0x20,0x10,0x04,0x00,0x00,0x00,0x04,0x27,0x03,0xff,0xff,0x02,0x00,
    0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00 }
};

uint8_t psid_blob_block;                  /* first block of the blob, 0 = none */
static uint8_t chan_buf[3][64];

/* ---- memory ------------------------------------------------------------ */

static uint8_t rd(uint16_t p)
{
  uint8_t blk;
  if (p >= CHAN_BUF) {
    return chan_buf[(p - CHAN_BUF) >> 6][(p - CHAN_BUF) & 63];
  }
  blk = (uint8_t)(psid_blob_block + (p >> 13));
  if (GIME_MMU6 != blk) {
    GIME_MMU6 = blk;
  }
  return WIN[p & 0x1FFF];
}

static uint16_t rd16(uint16_t p)
{
  return rd(p) | ((uint16_t)rd((uint16_t)(p + 1)) << 8);   /* little-endian */
}

static void wr_chan(uint8_t c, uint8_t i, uint8_t v)
{
  chan_buf[c][i] = v;
}

static uint16_t getResource(int16_t resID)
{
  uint16_t off;
  if (resID <= 0) {
    return NONE;
  }
  if (resID >= 3 && resID <= 5) {
    return (uint16_t)(CHAN_BUF + ((uint16_t)(resID - 3) << 6));
  }
  if (resID >= 128 || !psid_blob_block) {
    return NONE;
  }
  off = ((uint16_t)rd((uint16_t)(resID * 2)) << 8) | rd((uint16_t)(resID * 2 + 1));
  return off;
}

static void SID_Write(uint8_t reg, uint8_t data)
{
  SID[reg] = data;
}

/* ---- driver state -------------------------------------------------------- */

static int16_t  resID_song;
static uint8_t  statusBits1A, statusBits1B, busyChannelBits;
static uint8_t  SIDReg23, SIDReg23Stuff, SIDReg24;
static uint8_t  bgSoundResID, freeChannelCount, usedChannelBits;
static uint8_t  var481A;               /* 0xFF for the original's -1 */
static uint8_t  songChannelBits, SIDReg24_HiNibble;
static uint8_t  chansWithLowerPrioCount, minChanPrio, minChanPrioIndex;
static uint16_t _music, songFileOrChanBufData, actSongFileData;
static uint8_t  initializing, _soundInQueue, isVoiceChannel, isMusicPlaying;
static uint8_t  swapVarLoaded, bgSoundActive, filterUsed, pulseWidthSwapped;
static uint8_t  swapPrepared, filterSwapped, keepSwapVars, actFilterHasLowerPrio;
static uint16_t chanFileData[3], chanDataOffset[3];
static uint16_t songPosPtr[7], freqReg[7], vec6[7], songFileOrChanBufOffset[7], freqDelta[7];
static int32_t  freqDeltaCounter[7];   /* (0-65535 from the data, then -1) */
static uint16_t vec20[7];
static uint8_t  attackReg[3], sustainReg[3], phaseBit[3], releasePhase[3];
static int16_t  _soundQueue[7], channelMap[7];
static uint8_t  songPosUpdateCounter[7], chanPrio[7], waveCtrlReg[7];
static uint16_t stepTbl[33];
/* the swap set: what a background sound keeps while its voice is lent */
static uint8_t  swapAttack[2], swapSustain[2];
static uint8_t  swapSongPrio[3], swapSongPosUpdateCounter[3], swapWaveCtrlReg[3];
static int16_t  swapVec479C[3];
static int32_t  swapVec11[3];
static uint16_t swapSongPosPtr[3], swapFreqReg[3], swapVec10[3], swapVec20[3], swapVec8[3];
uint8_t psid_music_timer;

static void readSongChunk(uint8_t channel);
static void releaseChannel(uint8_t channel);
static void releaseResourceUnk(int16_t resIndex);
static void func_4F45(uint8_t channel);
static void setSIDWaveCtrlReg(uint8_t channel);
static void setSIDFreqAS(uint8_t channel);
static void processSongData(uint8_t channel);
static int8_t setupSongPtr(uint8_t channel);

/* ---- the driver ------------------------------------------------------------ */

static int8_t setupSongFileData(void)  /* $36cb */
{
  uint8_t i;
  if (_music == NONE) {
    return 1;                             /* (ScummVM: never) */
  }
  songFileOrChanBufData = _music;
  if (_music == actSongFileData) {
    return 0;
  }
  actSongFileData = _music;
  for (i = 0; i < 3; ++i) {
    chanFileData[i] = _music + chanDataOffset[i];
  }
  return -1;
}

static void func_3674(uint8_t channel)  /* $3674 */
{
  statusBits1B &= (uint8_t)~BITMASK[channel];
  if (statusBits1B == 0) {
    isMusicPlaying = 0;
  }
  chanPrio[channel] = 2;
  statusBits1A &= (uint8_t)~BITMASK[channel];
  phaseBit[channel] = 0;
  func_4F45(channel);
}

static void handleMusicBuffer(void)  /* $33cd */
{
  int8_t channel = 2;
  while (channel >= 0) {
    uint16_t p, l_freq = 0, curStepSum;
    uint8_t l_keepFreq = 0, y = 0, cur, local1 = 0, isLast, i, c;
    if ((statusBits1A & BITMASK[channel]) == 0 || (busyChannelBits & BITMASK[channel]) != 0) {
      --channel;
      continue;
    }
    if (setupSongFileData() == 1) {
      return;
    }
    p = chanFileData[channel];
    cur = rd(p + y++);
    if (cur == 0) {
      func_3674((uint8_t)channel);
      if (!isMusicPlaying) {
        return;
      }
      continue;
    }
    else if (cur == 0xFF) {
      l_keepFreq = 1;
    }
    else {
      l_freq = FREQ_TBL[cur];
    }
    cur = rd(p + y++);
    isLast = cur & 0x80;
    curStepSum = stepTbl[cur & 0x7f];
    for (i = 0; !isLast && i < 2; ++i) {
      cur = rd(p + y++);
      isLast = cur & 0x80;
      if (cur & 0x40) {
        psid_music_timer = cur & 0x3f;
      }
      else {
        local1 = cur & 0x3f;
      }
    }
    chanFileData[channel] += y;
    chanDataOffset[channel] += y;
    c = (uint8_t)channel;
    if (local1 != 0) {
      uint16_t q = actSongFileData + rd16(actSongFileData + local1 * 2 + 12);
      for (i = 0; i < 5; ++i) {
        wr_chan(c, (uint8_t)(15 + i), rd(q + i));
      }
      phaseBit[c] = rd(q + 4);
      for (i = 0; i < 17; ++i) {
        wr_chan(c, (uint8_t)(25 + i), rd(q + 5 + i));
      }
    }
    if (l_keepFreq) {
      if (!releasePhase[c]) {
        chan_buf[c][10] &= 0xfe;
      }
      releasePhase[c] = 1;
    }
    else {
      if (releasePhase[c]) {
        chan_buf[c][19] = phaseBit[c];
        chan_buf[c][10] |= 0x01;
      }
      chan_buf[c][11] = (uint8_t)l_freq;
      chan_buf[c][12] = (uint8_t)(l_freq >> 8);
      releasePhase[c] = 0;
    }
    chan_buf[c][13] = (uint8_t)curStepSum;
    chan_buf[c][14] = (uint8_t)(curStepSum >> 8);
    _soundQueue[c] = 3 + c;
    processSongData(c);
    _soundQueue[c + 4] = 3 + c;
    processSongData((uint8_t)(c + 4));
    --channel;
  }
}

static void resetPlayerState(void)  /* $48f7 */
{
  int8_t i;
  for (i = 6; i >= 0; --i) {
    releaseChannel((uint8_t)i);
  }
  isMusicPlaying = 0;
  statusBits1B = 0;
  statusBits1A = 0;
  freeChannelCount = 3;
  swapPrepared = 0;
  filterSwapped = 0;
  pulseWidthSwapped = 0;
}

static void resetSID(void)  /* $48D8 */
{
  SIDReg24 = 0x0f;
  SID_Write(4, 0);
  SID_Write(11, 0);
  SID_Write(18, 0);
  SID_Write(23, 0);
  SID_Write(21, 0);
  SID_Write(22, 0);
  SID_Write(24, SIDReg24);
  resetPlayerState();
}

static void readSetSIDFilterAndProps(uint8_t *y, uint16_t p)  /* $49e7 */
{
  SIDReg23 |= rd(p + *y);
  SID_Write(23, SIDReg23);
  ++*y;
  SIDReg24 = rd(p + *y);
  SID_Write(24, SIDReg24);
}

static void saveSongPos(int8_t y, uint8_t channel)
{
  ++y;
  songPosPtr[channel] += y;
  songFileOrChanBufOffset[channel] += y;
}

static void processSongData(uint8_t channel)  /* $4939 */
{
  uint16_t ptr1;
  int8_t y = -1;
  channelMap[channel] = _soundQueue[channel];
  _soundQueue[channel] = -1;
  songPosUpdateCounter[channel] = 0;
  isVoiceChannel = channel < 3;
  songFileOrChanBufOffset[channel] = vec6[channel];
  setupSongPtr(channel);
  if (songFileOrChanBufData == NONE) {
    releaseResourceUnk(channel);
    return;
  }
  vec20[channel] = songFileOrChanBufData;
  songPosPtr[channel] = songFileOrChanBufData + songFileOrChanBufOffset[channel];
  ptr1 = songPosPtr[channel];
  if (channel < 4) {
    ++y;
    if (channel == 3) {
      uint8_t yy = (uint8_t)y;
      readSetSIDFilterAndProps(&yy, ptr1);
      y = (int8_t)yy;
    }
    else if (statusBits1A & BITMASK[channel]) {
      ++y;
    }
    else {
      waveCtrlReg[channel] = rd(ptr1 + y);
      ++y;
      if (rd(ptr1 + y) & 0x0f) {
        SIDReg23 |= BITMASK[channel];
      }
      else {
        SIDReg23 &= (uint8_t)~BITMASK[channel];
      }
      SID_Write(23, SIDReg23);
    }
  }
  saveSongPos(y, channel);
  busyChannelBits |= BITMASK[channel];
  readSongChunk(channel);
}

static void resetFreqDelta(uint8_t channel)
{
  freqDeltaCounter[channel] = 0;
  freqDelta[channel] = 0;
}

static void updateFreq(uint8_t channel)
{
  int32_t c;
  isVoiceChannel = channel < 3;
  c = freqDeltaCounter[channel] - 1;
  freqDeltaCounter[channel] = c;
  if (c < 0) {
    readSongChunk(channel);
  }
  else {
    freqReg[channel] += freqDelta[channel];
  }
  setSIDFreqAS(channel);
}

static void readSongChunk(uint8_t channel)  /* $4a6b */
{
  for (;;) {
    uint16_t ptr1;
    uint8_t cmd, y = 0, cur;
    if (setupSongPtr(channel) == 1) {
      releaseResourceUnk(1);
      return;
    }
    ptr1 = songPosPtr[channel];
    cmd = rd(ptr1);
    if (cmd == 0) {
      songPosUpdateCounter[channel] = 0;
      var481A = 0xFF;
      releaseChannel(channel);
      return;
    }
    if (isVoiceChannel) {
      if (cmd & 1) {
        waveCtrlReg[channel] |= 0x01;
      }
      else {
        waveCtrlReg[channel] &= 0xfe;
      }
    }
    if (cmd & 2) {
      var481A = 0xFF;
      releaseChannel(channel);
      return;
    }
    if (cmd & 4) {
      y += 2;
      freqReg[channel] = rd16(ptr1 + y - 1);
      if (!(cmd & 0x40)) {
        y += 2;
        freqDeltaCounter[channel] = rd16(ptr1 + y - 1);
        y += 2;
        freqDelta[channel] = rd16(ptr1 + y - 1);
      }
      else {
        resetFreqDelta(channel);
      }
    }
    else {
      resetFreqDelta(channel);
    }
    if (isVoiceChannel && (cmd & 8)) {
      waveCtrlReg[channel] &= 0xfe;
      setSIDWaveCtrlReg(channel);
      ++y;
      attackReg[channel] = rd(ptr1 + y);
      ++y;
      sustainReg[channel] = rd(ptr1 + y);
      waveCtrlReg[channel] |= cmd & 0x01;
    }
    if (cmd & 0x10) {
      ++y;
      cur = rd(ptr1 + y);
      if (isVoiceChannel && (cur & 1)) {
        uint8_t reg = SID_REG_OFFSET[channel + 4];
        y += 2;
        SID_Write(reg, rd(ptr1 + y - 1));
        SID_Write((uint8_t)(reg + 1), rd(ptr1 + y));
      }
      if (cur & 2) {
        ++y;
        readSetSIDFilterAndProps(&y, ptr1);
        y += 2;
        SID_Write(21, rd(ptr1 + y - 1));
        SID_Write(22, rd(ptr1 + y));
      }
      if (cur & 4) {
        resetFreqDelta(channel);
        y += 2;
        freqDeltaCounter[channel] = rd16(ptr1 + y - 1);
      }
    }
    if (cmd & 0x20) {
      ++y;
      waveCtrlReg[channel] = (waveCtrlReg[channel] & 0x0f) | rd(ptr1 + y);
    }
    if (cmd & 0x80) {
      if (songPosUpdateCounter[channel] == 1) {
        y += 2;
        --songPosUpdateCounter[channel];
        saveSongPos((int8_t)y, channel);
      }
      else {
        uint8_t back;
        ++y;
        back = rd(ptr1 + y);
        songPosPtr[channel] -= back;
        songFileOrChanBufOffset[channel] -= back;
        ++y;
        if (songPosUpdateCounter[channel] == 0) {
          songPosUpdateCounter[channel] = rd(ptr1 + y);
        }
        else {
          --songPosUpdateCounter[channel];
        }
      }
    }
    else {
      saveSongPos((int8_t)y, channel);
      return;
    }
  }
}

static void setSIDFreqAS(uint8_t channel)  /* $4be6 */
{
  uint8_t reg;
  if (swapVarLoaded) {
    return;
  }
  reg = SID_REG_OFFSET[channel];
  SID_Write(reg, (uint8_t)freqReg[channel]);
  SID_Write((uint8_t)(reg + 1), (uint8_t)(freqReg[channel] >> 8));
  if (channel < 3) {
    SID_Write((uint8_t)(reg + 5), attackReg[channel]);
    SID_Write((uint8_t)(reg + 6), sustainReg[channel]);
  }
}

static void setSIDWaveCtrlReg(uint8_t channel)  /* $4C0D */
{
  if (channel < 3) {
    SID_Write((uint8_t)(SID_REG_OFFSET[channel] + 4), waveCtrlReg[channel]);
  }
}

static int8_t setupSongPtr(uint8_t channel)  /* $4C1C */
{
  int16_t resID = channelMap[channel];
  uint16_t r = getResource(resID);
  if (r == NONE) {
    releaseResourceUnk(resID);
    if (resID == bgSoundResID) {
      bgSoundResID = 0;
      bgSoundActive = 0;
      swapPrepared = 0;
      pulseWidthSwapped = 0;
    }
    return 1;
  }
  songFileOrChanBufData = r;
  if (r == vec20[channel]) {
    return 0;
  }
  vec20[channel] = r;
  songPosPtr[channel] = r + songFileOrChanBufOffset[channel];
  return -1;
}

static void countFreeChannels(void)  /* $4f26 */
{
  uint8_t i;
  freeChannelCount = 0;
  for (i = 0; i < 3; ++i) {
    if (!(usedChannelBits & BITMASK[i])) {
      ++freeChannelCount;
    }
  }
}

static void swapVars(uint8_t channel, uint8_t s)  /* $51a5 */
{
#define SWAP8(a, b) { uint8_t t_ = (a); (a) = (b); (b) = t_; }
#define SWAP16(a, b) { uint16_t t_ = (uint16_t)(a); (a) = (b); (b) = t_; }
  if (channel < 3) {
    SWAP8(attackReg[channel], swapAttack[s]);
    SWAP8(sustainReg[channel], swapSustain[s]);
  }
  SWAP8(chanPrio[channel], swapSongPrio[s]);
  SWAP16(channelMap[channel], swapVec479C[s]);
  SWAP8(songPosUpdateCounter[channel], swapSongPosUpdateCounter[s]);
  SWAP8(waveCtrlReg[channel], swapWaveCtrlReg[s]);
  SWAP16(songPosPtr[channel], swapSongPosPtr[s]);
  SWAP16(freqReg[channel], swapFreqReg[s]);
  { int32_t t_ = freqDeltaCounter[channel]; freqDeltaCounter[channel] = swapVec11[s]; swapVec11[s] = t_; }
  SWAP16(freqDelta[channel], swapVec10[s]);
  SWAP16(vec20[channel], swapVec20[s]);
  SWAP16(songFileOrChanBufOffset[channel], swapVec8[s]);
}

static void resetSwapVars(void)  /* $52d0 */
{
  uint8_t i;
  for (i = 0; i < 2; ++i) {
    swapAttack[i] = swapSustain[i] = 0;
  }
  for (i = 0; i < 3; ++i) {
    swapSongPrio[i] = 0;
    swapVec479C[i] = 0;
    swapSongPosUpdateCounter[i] = 0;
    swapWaveCtrlReg[i] = 0;
    swapSongPosPtr[i] = NONE;
    swapFreqReg[i] = 0;
    swapVec11[i] = 0;
    swapVec10[i] = 0;
    swapVec20[i] = NONE;
    swapVec8[i] = 0;
  }
}

static void prepareSwapVars(uint8_t channel)  /* $52E5 */
{
  if (channel >= 4) {
    return;
  }
  if (channel < 3) {
    if (!keepSwapVars) {
      resetSwapVars();
    }
    swapVars(channel, 0);
    if (busyChannelBits & BITMASK[channel + 4]) {
      swapVars((uint8_t)(channel + 4), 1);
      pulseWidthSwapped = 1;
    }
  }
  else {
    SIDReg24_HiNibble = SIDReg24 & 0x70;
    resetSwapVars();
    keepSwapVars = 1;
    swapVars(3, 2);
    filterSwapped = 1;
  }
  swapPrepared = 1;
}

static void useSwapVars(uint8_t channel)  /* $5342 */
{
  if (channel >= 3) {
    return;
  }
  swapVars(channel, 0);
  setSIDFreqAS(channel);
  if (pulseWidthSwapped) {
    swapVars((uint8_t)(channel + 4), 1);
    setSIDFreqAS((uint8_t)(channel + 4));
  }
  if (filterSwapped) {
    swapVars(3, 2);
    SIDReg23 = (SIDReg23Stuff & 0xf0) | BITMASK[channel];
    SID_Write(23, SIDReg23);
    SIDReg24 = (SIDReg24 & 0x0f) | SIDReg24_HiNibble;
    SID_Write(24, SIDReg24);
    SID_Write(21, (uint8_t)freqReg[3]);
    SID_Write(22, (uint8_t)(freqReg[3] >> 8));
  }
  else {
    SIDReg23 = SIDReg23Stuff & (uint8_t)~BITMASK[channel];
    SID_Write(23, SIDReg23);
  }
  swapPrepared = 0;
  pulseWidthSwapped = 0;
  keepSwapVars = 0;
  SIDReg24_HiNibble = 0;
  filterSwapped = 0;
}

static void clearSIDWaveform(uint8_t channel)
{
  if (!isMusicPlaying && var481A == 0xFF) {
    waveCtrlReg[channel] &= 0x0e;
    setSIDWaveCtrlReg(channel);
  }
}

static void func_4F45(uint8_t channel)  /* $4F45 */
{
  if (swapVarLoaded) {
    if (channel == 0) {
      swapPrepared = 0;
      resetSwapVars();
    }
    pulseWidthSwapped = 0;
  }
  else {
    if (channel == 3) {
      filterUsed = 0;
    }
    if (chanPrio[channel] == 1) {
      if (var481A == 1) {
        prepareSwapVars(channel);
      }
      else if (channel < 3) {
        clearSIDWaveform(channel);
      }
    }
    else if (channel < 3 && bgSoundActive && swapPrepared && !(filterSwapped && filterUsed)) {
      busyChannelBits |= BITMASK[channel];
      useSwapVars(channel);
      waveCtrlReg[channel] |= 0x01;
      setSIDWaveCtrlReg(channel);
      return;
    }
    chanPrio[channel] = 0;
    usedChannelBits &= (uint8_t)~BITMASK[channel];
    countFreeChannels();
  }
  channelMap[channel] = 0;
}

static void stopChannel(uint8_t channel)
{
  songPosUpdateCounter[channel] = 0;
  busyChannelBits &= (uint8_t)~BITMASK[channel];
  if (channel >= 4) {
    channelMap[channel] = 0;
  }
}

static void releaseChannel(uint8_t channel)
{
  stopChannel(channel);
  if (channel >= 4) {
    return;
  }
  if (channel < 3) {
    SIDReg23Stuff = SIDReg23;
    clearSIDWaveform(channel);
  }
  func_4F45(channel);
  if (channel >= 3) {
    return;
  }
  if (SIDReg23 != SIDReg23Stuff && (SIDReg23 & 0x07) == 0) {
    if (filterUsed) {
      func_4F45(3);
      stopChannel(3);
    }
  }
  stopChannel((uint8_t)(channel + 4));
}

static void releaseResChannels(int16_t resIndex)  /* $5070 */
{
  int8_t i;
  for (i = 3; i >= 0; --i) {
    if (resIndex == channelMap[i]) {
      releaseChannel((uint8_t)i);
    }
  }
}

static void releaseResource(int16_t resIndex)  /* $5031 */
{
  releaseResChannels(resIndex);
  if (resIndex == bgSoundResID && var481A == 0xFF) {
    bgSoundResID = 0;
    bgSoundActive = 0;
    swapPrepared = 0;
    pulseWidthSwapped = 0;
    resetSwapVars();
  }
}

static void releaseResourceUnk(int16_t resIndex)  /* $50A4 */
{
  var481A = 0xFF;
  releaseResource(resIndex);
}

static void stopSound_intern(int16_t soundResID)  /* $5093 */
{
  uint8_t i;
  for (i = 0; i < 7; ++i) {
    if (soundResID == _soundQueue[i]) {
      _soundQueue[i] = -1;
    }
  }
  var481A = 0xFF;
  releaseResource(soundResID);
}

static void reserveChannel(uint8_t channel, uint8_t prio)  /* $4ffe */
{
  if (channel == 3) {
    filterUsed = 1;
  }
  else if (channel < 3) {
    usedChannelBits |= BITMASK[channel];
    countFreeChannels();
  }
  chanPrio[channel] = prio;
}

static void initMusic(int16_t songResIndex)  /* $7de6 */
{
  int8_t i;
  uint16_t song;
  resID_song = songResIndex;
  _music = getResource(songResIndex);
  if (_music == NONE) {
    return;
  }
  song = _music;
  actSongFileData = _music;
  initializing = 1;
  _soundInQueue = 0;
  isMusicPlaying = 0;
  resetPlayerState();
  /* buildStepTbl($82B4) */
  {
    uint8_t step = rd(song + 5), k;
    stepTbl[0] = 0;
    stepTbl[1] = (uint16_t)(step - 2);
    for (k = 2; k < 33; ++k) {
      stepTbl[k] = stepTbl[k - 1] + step;
    }
  }
  songChannelBits = rd(song + 4);
  for (i = 2; i >= 0; --i) {
    if (songChannelBits & BITMASK[i]) {
      /* func_7eae, func_819b */
      chanDataOffset[i] = rd16(song + 6 + 2 * i);
      chanFileData[i] = song + chanDataOffset[i];
      vec6[i + 4] = 0x0019;
      vec6[i] = 0x0008;
      reserveChannel((uint8_t)i, 127);
      statusBits1B |= BITMASK[i];
      statusBits1A |= BITMASK[i];
      waveCtrlReg[i] = 0;
    }
  }
  isMusicPlaying = 1;
  SIDReg23 &= 0xf0;
  SID_Write(23, SIDReg23);
  handleMusicBuffer();
  initializing = 0;
  _soundInQueue = 1;
}

static uint8_t reserveSoundVoice(uint8_t prio)  /* $4EB8 */
{
  int8_t i;
  for (i = 2; i >= 0; --i) {
    if (!(usedChannelBits & BITMASK[i])) {
      reserveChannel((uint8_t)i, prio);
      return (uint8_t)i;
    }
  }
  return 0;
}

static void findLessPrioChannels(uint8_t soundPrio)  /* $4ED8 */
{
  int8_t i;
  minChanPrio = 127;
  chansWithLowerPrioCount = 0;
  for (i = 2; i >= 0; --i) {
    if (usedChannelBits & BITMASK[i]) {
      if (chanPrio[i] < soundPrio) {
        ++chansWithLowerPrioCount;
      }
      if (chanPrio[i] < minChanPrio) {
        minChanPrio = chanPrio[i];
        minChanPrioIndex = (uint8_t)i;
      }
    }
  }
  if (chansWithLowerPrioCount == 0) {
    return;
  }
  actFilterHasLowerPrio = soundPrio >= chanPrio[3];
}

static void releaseResourceBySound(int16_t resID)  /* $5088 */
{
  var481A = 1;
  releaseResource(resID);
}

static uint8_t readVec6Data(uint8_t x, uint8_t y, uint16_t song, int16_t id)  /* $4E99 */
{
  vec6[x] = rd16(song + y);
  _soundQueue[x] = id;
  return (uint8_t)(y + 2);
}

static void initSound(int16_t id)  /* $4D0A */
{
  uint16_t song;
  uint8_t prio, b5, requested = 0, filterNeeded, filterBlocked, x, first, y;
  initializing = 1;
  if (isMusicPlaying && (statusBits1A & 0x07) == 0x07) {
    initializing = 0;
    return;
  }
  song = getResource(id);
  if (song == NONE) {
    initializing = 0;
    return;
  }
  prio = rd(song + 4);
  b5 = rd(song + 5);
  if (prio == 1) {
    bgSoundResID = (uint8_t)id;
    bgSoundActive = 1;
  }
  if (!(b5 & 0x40)) {
    ++requested;
    if (b5 & 0x02) ++requested;
    if (b5 & 0x08) ++requested;
  }
  filterNeeded = (b5 & 0x20) != 0;
  filterBlocked = filterUsed && filterNeeded;
  if (filterBlocked || freeChannelCount < requested) {
    findLessPrioChannels(prio);
    if (freeChannelCount + chansWithLowerPrioCount < requested ||
        (filterBlocked && !actFilterHasLowerPrio)) {
      initializing = 0;
      return;
    }
    if (filterBlocked) {
      if (prio < chanPrio[3]) {
        initializing = 0;
        return;
      }
      releaseResourceBySound(channelMap[3]);
    }
    while (freeChannelCount < requested || (filterNeeded && filterUsed)) {
      findLessPrioChannels(prio);
      if (minChanPrio >= prio) {
        initializing = 0;
        return;
      }
      releaseResourceBySound(channelMap[minChanPrioIndex]);
    }
  }
  if (b5 & 0x40) {
    reserveChannel(3, prio);
    x = 3;
  }
  else {
    x = reserveSoundVoice(prio);
  }
  first = x;
  y = 6;
  if (b5 & 0x01) { x += 4; y = readVec6Data(x, y, song, id); }
  if (b5 & 0x02) { x = reserveSoundVoice(prio); y = readVec6Data(x, y, song, id); }
  if (b5 & 0x04) { x += 4; y = readVec6Data(x, y, song, id); }
  if (b5 & 0x08) { x = reserveSoundVoice(prio); y = readVec6Data(x, y, song, id); }
  if (b5 & 0x10) { x += 4; y = readVec6Data(x, y, song, id); }
  if (b5 & 0x20) { reserveChannel(3, prio); x = 3; y = readVec6Data(x, y, song, id); }
  vec6[first] = y;
  _soundQueue[first] = id;
  initializing = 0;
  _soundInQueue = 1;
}

static void onTimer(void)  /* $481B */
{
  int8_t i;
  if (initializing) {
    return;
  }
  if (_soundInQueue) {
    for (i = 6; i >= 0; --i) {
      if (_soundQueue[i] != -1) {
        processSongData((uint8_t)i);
      }
    }
    _soundInQueue = 0;
  }
  if (busyChannelBits == 0) {
    return;
  }
  for (i = 6; i >= 0; --i) {
    if (busyChannelBits & BITMASK[i]) {
      updateFreq((uint8_t)i);
    }
  }
  if (swapPrepared) {
    swapVars(0, 0);
    swapVarLoaded = 1;
    updateFreq(0);
    swapVars(0, 0);
    if (pulseWidthSwapped) {
      swapVars(4, 1);
      updateFreq(4);
      swapVars(4, 1);
    }
    swapVarLoaded = 0;
  }
  for (i = 6; i >= 0; --i) {
    if (busyChannelBits & BITMASK[i]) {
      setSIDWaveCtrlReg((uint8_t)i);
    }
  }
  if (isMusicPlaying) {
    handleMusicBuffer();
  }
}

/* ---- the engine's calls ---------------------------------------------------- */

static uint8_t saved_sel, saved_mmu6;

static void enter(void)
{
  saved_sel = MPAK_SEL;
  MPAK_SEL = (uint8_t)((saved_sel & 0xFC) | XSID_SLOT);
  saved_mmu6 = GIME_MMU6 & 0x3F;
}

static void leave(void)
{
  GIME_MMU6 = saved_mmu6;
  MPAK_SEL = saved_sel;
}

void psid_init(void)
{
  uint8_t c, i;
  for (c = 0; c < 3; ++c) {
    for (i = 0; i < 45; ++i) {
      chan_buf[c][i] = CHAN_INIT[c][i];
    }
  }
  for (i = 0; i < 7; ++i) {
    _soundQueue[i] = -1;
  }
  enter();
  SID_Write(4, 8);                        /* sync the waveform generators */
  SID_Write(11, 8);
  SID_Write(18, 8);
  SID_Write(4, 0);
  SID_Write(11, 0);
  SID_Write(18, 0);
  resetSID();
  leave();
}

uint8_t psid_has(uint8_t id)
{
  uint16_t r;
  enter();
  r = getResource(id);
  leave();
  return r != NONE;
}

void psid_start(uint8_t id)
{
  enter();
  if (getResource(id) != NONE) {
    if (rd(getResource(id) + 4) == 0x07) {   /* music: all three voices */
      initMusic(id);
    }
    else {
      stopSound_intern(id);
      initSound(id);
    }
  }
  leave();
}

void psid_stop(uint8_t id)
{
  enter();
  stopSound_intern(id);
  leave();
}

void psid_stop_music(void)  /* stopMusic_intern ($4CAA) and its voices */
{
  enter();
  statusBits1B = 0;
  isMusicPlaying = 0;
  chanPrio[0] = chanPrio[1] = chanPrio[2] = 2;
  statusBits1A = 0;
  phaseBit[0] = phaseBit[1] = phaseBit[2] = 0;
  var481A = 0xFF;
  releaseResChannels(3);
  releaseResChannels(4);
  releaseResChannels(5);
  leave();
}

void psid_stop_all(void)
{
  enter();
  resetPlayerState();
  leave();
}

uint8_t psid_playing(uint8_t id)
{
  uint8_t i;
  if (resID_song == id && isMusicPlaying) {
    return 1;
  }
  for (i = 0; i < 4; ++i) {
    if (id == _soundQueue[i] || id == channelMap[i]) {
      return 1;
    }
  }
  return 0;
}

uint8_t psid_music_playing(void)
{
  return isMusicPlaying;
}

void psid_tick(void)
{
  enter();
  onTimer();
  leave();
}

#endif /* XSID */
