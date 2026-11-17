#!/usr/bin/env python3
"""SPUTM-CoCo - the C64 SCUMM v1 sound driver, in Python

A line-by-line port of ScummVM's Player_SID (engines/scumm/players/
player_sid.cpp, itself a reconstruction of the C64 games' 6502 driver; the
$xxxx notes are its addresses). It is the reference for the CoCo's own port
(xSID): run a sound for some ticks and get the SID register writes of each
tick (60 a second, NTSC).

Pointers into a resource are (key, offset) pairs: key is a sound id, or
3, 4, 5 for the driver's three channel buffers.

  python3 sidplayer.py DISK1.d64 DISK2.d64 SOUND [--ticks N]

This program is free software: you can redistribute it and/or modify
it under the terms of the GNU General Public License as published by
the Free Software Foundation, either version 3 of the License, or
(at your option) any later version.
"""

import argparse
import sys

BITMASK = [0x01, 0x02, 0x04, 0x08, 0x10, 0x20, 0x40]
BITMASK_INV = [0xFE, 0xFD, 0xFB, 0xF7, 0xEF, 0xDF, 0xBF]
SID_REG_OFFSET = [0, 7, 14, 21, 2, 9, 16]
FREQ_TBL = [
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
    0xFD2E]
SONG_CHANNEL_OFFSET = [6, 8, 10]
RES_ID_CHANNEL = [3, 4, 5]

CHAN_BUFFER = [
    [0x00, 0x00, 0x00, 0x00, 0x7f, 0x01, 0x19, 0x00, 0x00, 0x00, 0x2d, 0x00, 0x00, 0x00, 0x00, 0x00,
     0x00, 0x00, 0xf0, 0x40, 0x10, 0x04, 0x00, 0x00, 0x00, 0x04, 0x27, 0x03, 0xff, 0xff, 0x01, 0x00,
     0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00],
    [0x00, 0x00, 0x00, 0x00, 0x7f, 0x01, 0x19, 0x00, 0x00, 0x00, 0x2d, 0x00, 0x00, 0x00, 0x00, 0x00,
     0x00, 0x00, 0xf0, 0x20, 0x10, 0x04, 0x00, 0x00, 0x00, 0x04, 0x27, 0x03, 0xff, 0xff, 0x02, 0x00,
     0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00],
    [0x00, 0x00, 0x00, 0x00, 0x7f, 0x01, 0x19, 0x00, 0x00, 0x00, 0x2d, 0x00, 0x00, 0x00, 0x00, 0x00,
     0x00, 0x00, 0xf0, 0x20, 0x10, 0x04, 0x00, 0x00, 0x00, 0x04, 0x27, 0x03, 0xff, 0xff, 0x02, 0x00,
     0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00]]


def u16(m, p):
    return m[p] | m[p + 1] << 8


class PlayerSID:
    def __init__(self, sounds):
        """sounds: {id: bytes} - each sound resource as the game loads it
        (its 2-byte length first)."""
        # (padded: the driver reads a little past some resources, into
        # whatever followed them in the C64's memory)
        self.sounds = {k: bytearray(v) + bytes(64) for k, v in sounds.items()}
        self.chan_buffer = [bytearray(b) for b in CHAN_BUFFER]
        self.log = []                      # this tick's (register, value)
        self.overrun = False               # read past a resource (undefined on a C64)
        self.resID_song = 0
        self.statusBits1A = self.statusBits1B = self.busyChannelBits = 0
        self.SIDReg23 = self.SIDReg23Stuff = self.SIDReg24 = 0
        self.bgSoundResID = self.freeChannelCount = self.usedChannelBits = 0
        self.var481A = 0
        self.songChannelBits = 0
        self.SIDReg24_HiNibble = 0
        self.chansWithLowerPrioCount = self.minChanPrio = self.minChanPrioIndex = 0
        self._music = None
        self.songFileOrChanBufData = None
        self.actSongFileData = None
        self.initializing = self._soundInQueue = self.isVoiceChannel = False
        self.isMusicPlaying = self.swapVarLoaded = self.bgSoundActive = False
        self.filterUsed = self.pulseWidthSwapped = self.swapPrepared = False
        self.filterSwapped = self.keepSwapVars = self.actFilterHasLowerPrio = False
        self.chanFileData = [None] * 3
        self.chanDataOffset = [0] * 3
        self.songPosPtr = [None] * 7
        self.freqReg = [0] * 7
        self.vec6 = [0] * 7
        self.songFileOrChanBufOffset = [0] * 7
        self.freqDelta = [0] * 7
        self.freqDeltaCounter = [0] * 7
        self.swapSongPosPtr = [None] * 3
        self.swapVec8 = [0] * 3
        self.swapVec10 = [0] * 3
        self.swapFreqReg = [0] * 3
        self.swapVec11 = [0] * 3
        self.vec20 = [None] * 7
        self.swapVec20 = [None] * 3
        self.resStatus = [0] * 256
        self.attackReg = [0] * 3
        self.sustainReg = [0] * 3
        self.phaseBit = [0] * 3
        self.releasePhase = [False] * 3
        self._soundQueue = [-1] * 7
        self.channelMap = [0] * 7
        self.songPosUpdateCounter = [0] * 7
        self.chanPrio = [0] * 7
        self.waveCtrlReg = [0] * 7
        self.swapAttack = [0] * 2
        self.swapSustain = [0] * 2
        self.swapSongPrio = [0] * 3
        self.swapVec479C = [0] * 3
        self.swapSongPosUpdateCounter = [0] * 3
        self.swapWaveCtrlReg = [0] * 3
        self.stepTbl = [0] * 33
        self._music_timer = 0
        # initSID: synchronise the waveform generators
        for r, v in ((4, 8), (11, 8), (18, 8), (4, 0), (11, 0), (18, 0)):
            self.SID_Write(r, v)
        self.resetSID()

    # ---- memory -------------------------------------------------------
    def mem(self, key):
        if key in (3, 4, 5):
            return self.chan_buffer[key - 3]
        return self.sounds[key]

    def rd(self, ptr, i=0):
        m = self.mem(ptr[0])
        p = ptr[1] + i
        if not 0 <= p < len(m):
            self.overrun = True
            return 0
        return m[p]

    def rd16(self, ptr, i=0):
        return u16(self.mem(ptr[0]), ptr[1] + i)

    def getResource(self, resID):
        if resID == 0:
            return None
        if resID in (3, 4, 5):
            return (resID, 0)
        return (resID, 0) if resID in self.sounds else None

    def SID_Write(self, reg, data):
        self.log.append((reg, data & 0xFF))

    # ---- the driver -----------------------------------------------------
    def handleMusicBuffer(self):  # $33cd
        channel = 2
        while channel >= 0:
            if (self.statusBits1A & BITMASK[channel]) == 0 or (self.busyChannelBits & BITMASK[channel]) != 0:
                channel -= 1
                continue
            if self.setupSongFileData() == 1:
                return
            p = self.chanFileData[channel]
            l_freq = 0
            l_keepFreq = False
            y = 0
            cur = self.rd(p, y); y += 1
            if cur == 0:
                self.func_3674(channel)
                if not self.isMusicPlaying:
                    return
                continue
            elif cur == 0xFF:
                l_keepFreq = True
            else:
                l_freq = FREQ_TBL[cur]
            local1 = 0
            cur = self.rd(p, y); y += 1
            isLast = (cur & 0x80) != 0
            curStepSum = self.stepTbl[cur & 0x7f]
            i = 0
            while not isLast and i < 2:
                cur = self.rd(p, y); y += 1
                isLast = (cur & 0x80) != 0
                if cur & 0x40:
                    self._music_timer = cur & 0x3f
                else:
                    local1 = cur & 0x3f
                i += 1
            self.chanFileData[channel] = (p[0], p[1] + y)
            self.chanDataOffset[channel] = (self.chanDataOffset[channel] + y) & 0xFFFF
            buf = self.mem(RES_ID_CHANNEL[channel])
            if local1 != 0:
                song = self.mem(self.actSongFileData[0])
                off = u16(song, self.actSongFileData[1] + local1 * 2 + 12)
                q = self.actSongFileData[1] + off
                for i in range(5):
                    buf[15 + i] = song[q + i]
                self.phaseBit[channel] = song[q + 4]
                for i in range(17):
                    buf[25 + i] = song[q + 5 + i]
            if l_keepFreq:
                if not self.releasePhase[channel]:
                    buf[10] &= 0xfe
                self.releasePhase[channel] = True
            else:
                if self.releasePhase[channel]:
                    buf[19] = self.phaseBit[channel]
                    buf[10] |= 0x01
                buf[11] = l_freq & 0xFF
                buf[12] = l_freq >> 8
                self.releasePhase[channel] = False
            buf[13] = curStepSum & 0xFF
            buf[14] = (curStepSum >> 8) & 0xFF
            self._soundQueue[channel] = RES_ID_CHANNEL[channel]
            self.processSongData(channel)
            self._soundQueue[channel + 4] = RES_ID_CHANNEL[channel]
            self.processSongData(channel + 4)
            channel -= 1

    def setupSongFileData(self):  # $36cb
        if self._music is None:
            for i in (2, 1, 0):
                if self.songChannelBits & BITMASK[i]:
                    self.func_3674(i)
            return 1
        self.songFileOrChanBufData = self._music
        if self._music == self.actSongFileData:
            return 0
        self.actSongFileData = self._music
        for i in range(3):
            self.chanFileData[i] = (self._music[0], self._music[1] + self.chanDataOffset[i])
        return -1

    def func_3674(self, channel):  # $3674
        self.statusBits1B &= BITMASK_INV[channel]
        if self.statusBits1B == 0:
            self.isMusicPlaying = False
            self.unlockCodeLocation()
            self.safeUnlockResource(self.resID_song)
            for i in range(3):
                self.safeUnlockResource(RES_ID_CHANNEL[i])
        self.chanPrio[channel] = 2
        self.statusBits1A &= BITMASK_INV[channel]
        self.phaseBit[channel] = 0
        self.func_4F45(channel)

    def resetPlayerState(self):  # $48f7
        for i in range(6, -1, -1):
            self.releaseChannel(i)
        self.isMusicPlaying = False
        self.unlockCodeLocation()
        self.statusBits1B = 0
        self.statusBits1A = 0
        self.freeChannelCount = 3
        self.swapPrepared = False
        self.filterSwapped = False
        self.pulseWidthSwapped = False

    def resetSID(self):  # $48D8
        self.SIDReg24 = 0x0f
        for r, v in ((4, 0), (11, 0), (18, 0), (23, 0), (21, 0), (22, 0), (24, self.SIDReg24)):
            self.SID_Write(r, v)
        self.resetPlayerState()

    def onTimer(self):  # $481B
        if self.initializing:
            return
        if self._soundInQueue:
            for i in range(6, -1, -1):
                if self._soundQueue[i] != -1:
                    self.processSongData(i)
            self._soundInQueue = False
        if self.busyChannelBits == 0:
            return
        for i in range(6, -1, -1):
            if self.busyChannelBits & BITMASK[i]:
                self.updateFreq(i)
        if self.swapPrepared:
            self.swapVars(0, 0)
            self.swapVarLoaded = True
            self.updateFreq(0)
            self.swapVars(0, 0)
            if self.pulseWidthSwapped:
                self.swapVars(4, 1)
                self.updateFreq(4)
                self.swapVars(4, 1)
            self.swapVarLoaded = False
        for i in range(6, -1, -1):
            if self.busyChannelBits & BITMASK[i]:
                self.setSIDWaveCtrlReg(i)
        if self.isMusicPlaying:
            self.handleMusicBuffer()

    def processSongData(self, channel):  # $4939
        self.channelMap[channel] = self._soundQueue[channel]
        self._soundQueue[channel] = -1
        self.songPosUpdateCounter[channel] = 0
        self.isVoiceChannel = channel < 3
        self.songFileOrChanBufOffset[channel] = self.vec6[channel]
        self.setupSongPtr(channel)
        if self.songFileOrChanBufData is None:
            self.releaseResourceUnk(channel)
            return
        self.vec20[channel] = self.songFileOrChanBufData
        d = self.songFileOrChanBufData
        self.songPosPtr[channel] = (d[0], d[1] + self.songFileOrChanBufOffset[channel])
        ptr1 = self.songPosPtr[channel]
        y = -1
        if channel < 4:
            y += 1
            if channel == 3:
                y = self.readSetSIDFilterAndProps(y, ptr1)
            elif self.statusBits1A & BITMASK[channel]:
                y += 1
            else:
                self.waveCtrlReg[channel] = self.rd(ptr1, y)
                y += 1
                if self.rd(ptr1, y) & 0x0f:
                    self.SIDReg23 |= BITMASK[channel]
                else:
                    self.SIDReg23 &= BITMASK_INV[channel]
                self.SID_Write(23, self.SIDReg23)
        self.saveSongPos(y, channel)
        self.busyChannelBits |= BITMASK[channel]
        self.readSongChunk(channel)

    def readSetSIDFilterAndProps(self, y, ptr):  # $49e7
        self.SIDReg23 |= self.rd(ptr, y)
        self.SID_Write(23, self.SIDReg23)
        y += 1
        self.SIDReg24 = self.rd(ptr, y)
        self.SID_Write(24, self.SIDReg24)
        return y

    def saveSongPos(self, y, channel):
        y += 1
        p = self.songPosPtr[channel]
        self.songPosPtr[channel] = (p[0], p[1] + y)
        self.songFileOrChanBufOffset[channel] = (self.songFileOrChanBufOffset[channel] + y) & 0xFFFF

    def updateFreq(self, channel):
        self.isVoiceChannel = channel < 3
        self.freqDeltaCounter[channel] -= 1
        if self.freqDeltaCounter[channel] < 0:
            self.readSongChunk(channel)
        else:
            self.freqReg[channel] = (self.freqReg[channel] + self.freqDelta[channel]) & 0xFFFF
        self.setSIDFreqAS(channel)

    def resetFreqDelta(self, channel):
        self.freqDeltaCounter[channel] = 0
        self.freqDelta[channel] = 0

    def readSongChunk(self, channel):  # $4a6b
        while True:
            if self.setupSongPtr(channel) == 1:
                self.releaseResourceUnk(1)
                return
            ptr1 = self.songPosPtr[channel]
            cmd = self.rd(ptr1, 0)
            if cmd == 0:
                self.songPosUpdateCounter[channel] = 0
                self.var481A = -1
                self.releaseChannel(channel)
                return
            if self.isVoiceChannel:
                if cmd & 1:
                    self.waveCtrlReg[channel] |= 0x01
                else:
                    self.waveCtrlReg[channel] &= 0xfe
            if cmd & 2:
                self.var481A = -1
                self.releaseChannel(channel)
                return
            y = 0
            if cmd & 4:
                y += 2
                self.freqReg[channel] = self.rd16(ptr1, y - 1)
                if not cmd & 0x40:
                    y += 2
                    self.freqDeltaCounter[channel] = self.rd16(ptr1, y - 1)
                    y += 2
                    self.freqDelta[channel] = self.rd16(ptr1, y - 1)
                else:
                    self.resetFreqDelta(channel)
            else:
                self.resetFreqDelta(channel)
            if self.isVoiceChannel and cmd & 8:
                self.waveCtrlReg[channel] &= 0xfe
                self.setSIDWaveCtrlReg(channel)
                y += 1
                self.attackReg[channel] = self.rd(ptr1, y)
                y += 1
                self.sustainReg[channel] = self.rd(ptr1, y)
                self.waveCtrlReg[channel] |= cmd & 0x01
            if cmd & 0x10:
                y += 1
                cur = self.rd(ptr1, y)
                if self.isVoiceChannel and cur & 1:
                    reg = SID_REG_OFFSET[channel + 4]
                    y += 2
                    self.SID_Write(reg, self.rd(ptr1, y - 1))
                    self.SID_Write(reg + 1, self.rd(ptr1, y))
                if cur & 2:
                    y += 1
                    y = self.readSetSIDFilterAndProps(y, ptr1)
                    y += 2
                    self.SID_Write(21, self.rd(ptr1, y - 1))
                    self.SID_Write(22, self.rd(ptr1, y))
                if cur & 4:
                    self.resetFreqDelta(channel)
                    y += 2
                    self.freqDeltaCounter[channel] = self.rd16(ptr1, y - 1)
            if cmd & 0x20:
                y += 1
                self.waveCtrlReg[channel] = (self.waveCtrlReg[channel] & 0x0f) | self.rd(ptr1, y)
            if cmd & 0x80:
                if self.songPosUpdateCounter[channel] == 1:
                    y += 2
                    self.songPosUpdateCounter[channel] -= 1
                    self.saveSongPos(y, channel)
                else:
                    y += 1
                    back = self.rd(ptr1, y)
                    p = self.songPosPtr[channel]
                    self.songPosPtr[channel] = (p[0], p[1] - back)
                    self.songFileOrChanBufOffset[channel] = (self.songFileOrChanBufOffset[channel] - back) & 0xFFFF
                    y += 1
                    if self.songPosUpdateCounter[channel] == 0:
                        self.songPosUpdateCounter[channel] = self.rd(ptr1, y)
                    else:
                        self.songPosUpdateCounter[channel] = (self.songPosUpdateCounter[channel] - 1) & 0xFF
            else:
                self.saveSongPos(y, channel)
                return

    def setSIDFreqAS(self, channel):  # $4be6
        if self.swapVarLoaded:
            return
        reg = SID_REG_OFFSET[channel]
        self.SID_Write(reg, self.freqReg[channel] & 0xFF)
        self.SID_Write(reg + 1, self.freqReg[channel] >> 8)
        if channel < 3:
            self.SID_Write(reg + 5, self.attackReg[channel])
            self.SID_Write(reg + 6, self.sustainReg[channel])

    def setSIDWaveCtrlReg(self, channel):  # $4C0D
        if channel < 3:
            self.SID_Write(SID_REG_OFFSET[channel] + 4, self.waveCtrlReg[channel])

    def setupSongPtr(self, channel):  # $4C1C
        resID = self.channelMap[channel]
        if self.getResource(resID) is None:
            self.releaseResourceUnk(resID)
            if resID == self.bgSoundResID:
                self.bgSoundResID = 0
                self.bgSoundActive = False
                self.swapPrepared = False
                self.pulseWidthSwapped = False
            return 1
        self.songFileOrChanBufData = self.getResource(resID)
        if self.songFileOrChanBufData == self.vec20[channel]:
            return 0
        self.vec20[channel] = self.songFileOrChanBufData
        d = self.songFileOrChanBufData
        self.songPosPtr[channel] = (d[0], d[1] + self.songFileOrChanBufOffset[channel])
        return -1

    def unlockResource(self, i):  # $4CDA
        if self.resStatus[i] & 0x7F:
            self.resStatus[i] -= 1

    def countFreeChannels(self):  # $4f26
        self.freeChannelCount = sum(1 for i in range(3) if not self.usedChannelBits & (1 << i))

    def func_4F45(self, channel):  # $4F45
        if self.swapVarLoaded:
            if channel == 0:
                self.swapPrepared = False
                self.resetSwapVars()
            self.pulseWidthSwapped = False
        else:
            if channel == 3:
                self.filterUsed = False
            if self.chanPrio[channel] == 1:
                if self.var481A == 1:
                    self.prepareSwapVars(channel)
                elif channel < 3:
                    self.clearSIDWaveform(channel)
            elif channel < 3 and self.bgSoundActive and self.swapPrepared and \
                    not (self.filterSwapped and self.filterUsed):
                self.busyChannelBits |= BITMASK[channel]
                self.useSwapVars(channel)
                self.waveCtrlReg[channel] |= 0x01
                self.setSIDWaveCtrlReg(channel)
                self.safeUnlockResource(self.channelMap[channel])
                return
            self.chanPrio[channel] = 0
            self.usedChannelBits &= BITMASK_INV[channel]
            self.countFreeChannels()
        resIndex = self.channelMap[channel]
        self.channelMap[channel] = 0
        self.safeUnlockResource(resIndex)

    def safeUnlockResource(self, i):  # $4FEA
        if not self.isMusicPlaying:
            self.unlockResource(i)

    def releaseResource(self, resIndex):  # $5031
        self.releaseResChannels(resIndex)
        if resIndex == self.bgSoundResID and self.var481A == -1:
            self.safeUnlockResource(resIndex)
            self.bgSoundResID = 0
            self.bgSoundActive = False
            self.swapPrepared = False
            self.pulseWidthSwapped = False
            self.resetSwapVars()

    def releaseResChannels(self, resIndex):  # $5070
        for i in (3, 2, 1, 0):
            if resIndex == self.channelMap[i]:
                self.releaseChannel(i)

    def stopSound_intern(self, soundResID):  # $5093
        for i in range(7):
            if soundResID == self._soundQueue[i]:
                self._soundQueue[i] = -1
        self.var481A = -1
        self.releaseResource(soundResID)

    def stopMusic_intern(self):  # $4CAA
        self.statusBits1B = 0
        self.isMusicPlaying = False
        if self.resID_song != 0:
            self.unlockResource(self.resID_song)
        self.chanPrio[0:3] = [2, 2, 2]
        self.statusBits1A = 0
        self.phaseBit = [0, 0, 0]

    def releaseResourceUnk(self, resIndex):  # $50A4
        self.var481A = -1
        self.releaseResource(resIndex)

    def releaseChannel(self, channel):
        self.stopChannel(channel)
        if channel >= 4:
            return
        if channel < 3:
            self.SIDReg23Stuff = self.SIDReg23
            self.clearSIDWaveform(channel)
        self.func_4F45(channel)
        if channel >= 3:
            return
        if self.SIDReg23 != self.SIDReg23Stuff and (self.SIDReg23 & 0x07) == 0:
            if self.filterUsed:
                self.func_4F45(3)
                self.stopChannel(3)
        self.stopChannel(channel + 4)

    def clearSIDWaveform(self, channel):
        if not self.isMusicPlaying and self.var481A == -1:
            self.waveCtrlReg[channel] &= 0x0e
            self.setSIDWaveCtrlReg(channel)

    def stopChannel(self, channel):
        self.songPosUpdateCounter[channel] = 0
        self.busyChannelBits &= BITMASK_INV[channel]
        if channel >= 4:
            self.channelMap[channel] = 0

    _SWAPS = [("chanPrio", "swapSongPrio"), ("channelMap", "swapVec479C"),
              ("songPosUpdateCounter", "swapSongPosUpdateCounter"), ("waveCtrlReg", "swapWaveCtrlReg"),
              ("songPosPtr", "swapSongPosPtr"), ("freqReg", "swapFreqReg"),
              ("freqDeltaCounter", "swapVec11"), ("freqDelta", "swapVec10"), ("vec20", "swapVec20"),
              ("songFileOrChanBufOffset", "swapVec8")]

    def swapVars(self, channel, swapIndex):  # $51a5
        if channel < 3:
            self.attackReg[channel], self.swapAttack[swapIndex] = self.swapAttack[swapIndex], self.attackReg[channel]
            self.sustainReg[channel], self.swapSustain[swapIndex] = self.swapSustain[swapIndex], self.sustainReg[channel]
        for a, b in self._SWAPS:
            A, B = getattr(self, a), getattr(self, b)
            A[channel], B[swapIndex] = B[swapIndex], A[channel]

    def resetSwapVars(self):  # $52d0
        self.swapAttack = [0, 0]
        self.swapSustain = [0, 0]
        self.swapSongPrio = [0] * 3
        self.swapVec479C = [0] * 3
        self.swapSongPosUpdateCounter = [0] * 3
        self.swapWaveCtrlReg = [0] * 3
        self.swapSongPosPtr = [None] * 3
        self.swapFreqReg = [0] * 3
        self.swapVec11 = [0] * 3
        self.swapVec10 = [0] * 3
        self.swapVec20 = [None] * 3
        self.swapVec8 = [0] * 3

    def prepareSwapVars(self, channel):  # $52E5
        if channel >= 4:
            return
        if channel < 3:
            if not self.keepSwapVars:
                self.resetSwapVars()
            self.swapVars(channel, 0)
            if self.busyChannelBits & BITMASK[channel + 4]:
                self.swapVars(channel + 4, 1)
                self.pulseWidthSwapped = True
        elif channel == 3:
            self.SIDReg24_HiNibble = self.SIDReg24 & 0x70
            self.resetSwapVars()
            self.keepSwapVars = True
            self.swapVars(3, 2)
            self.filterSwapped = True
        self.swapPrepared = True

    def useSwapVars(self, channel):  # $5342
        if channel >= 3:
            return
        self.swapVars(channel, 0)
        self.setSIDFreqAS(channel)
        if self.pulseWidthSwapped:
            self.swapVars(channel + 4, 1)
            self.setSIDFreqAS(channel + 4)
        if self.filterSwapped:
            self.swapVars(3, 2)
            self.SIDReg23 = (self.SIDReg23Stuff & 0xf0) | BITMASK[channel]
            self.SID_Write(23, self.SIDReg23)
            self.SIDReg24 = (self.SIDReg24 & 0x0f) | self.SIDReg24_HiNibble
            self.SID_Write(24, self.SIDReg24)
            self.SID_Write(21, self.freqReg[3] & 0xFF)
            self.SID_Write(22, self.freqReg[3] >> 8)
        else:
            self.SIDReg23 = self.SIDReg23Stuff & BITMASK_INV[channel]
            self.SID_Write(23, self.SIDReg23)
        self.swapPrepared = False
        self.pulseWidthSwapped = False
        self.keepSwapVars = False
        self.SIDReg24_HiNibble = 0
        self.filterSwapped = False

    def lockResource(self, i):  # $4ff4
        if not self.isMusicPlaying:
            self.resStatus[i] += 1

    def reserveChannel(self, channel, prioValue, chanResIndex):  # $4ffe
        if channel == 3:
            self.filterUsed = True
        elif channel < 3:
            self.usedChannelBits |= BITMASK[channel]
            self.countFreeChannels()
        self.chanPrio[channel] = prioValue
        self.lockResource(chanResIndex)

    def unlockCodeLocation(self):  # $513e
        self.resStatus[1] &= 0x80
        self.resStatus[2] &= 0x80

    def lockCodeLocation(self):  # $514f
        self.resStatus[1] |= 0x01
        self.resStatus[2] |= 0x01

    def initMusic(self, songResIndex):  # $7de6
        self.unlockResource(self.resID_song)
        self.resID_song = songResIndex
        self._music = self.getResource(songResIndex)
        if self._music is None:
            return
        song = self.mem(songResIndex)
        self.actSongFileData = self._music
        self.initializing = True
        self._soundInQueue = False
        self.isMusicPlaying = False
        self.unlockCodeLocation()
        self.resetPlayerState()
        self.lockResource(songResIndex)
        self.buildStepTbl(song[5])
        self.songChannelBits = song[4]
        for i in (2, 1, 0):
            if self.songChannelBits & BITMASK[i]:
                self.func_7eae(i, song)
        self.isMusicPlaying = True
        self.lockCodeLocation()
        self.SIDReg23 &= 0xf0
        self.SID_Write(23, self.SIDReg23)
        self.handleMusicBuffer()
        self.initializing = False
        self._soundInQueue = True

    def func_7eae(self, channel, song):
        self.chanDataOffset[channel] = u16(song, SONG_CHANNEL_OFFSET[channel])
        self.chanFileData[channel] = (self._music[0], self.chanDataOffset[channel])
        self.vec6[channel + 4] = 0x0019
        self.vec6[channel] = 0x0008
        self.func_819b(channel)
        self.waveCtrlReg[channel] = 0

    def func_819b(self, channel):
        self.reserveChannel(channel, 127, RES_ID_CHANNEL[channel])
        self.statusBits1B |= BITMASK[channel]
        self.statusBits1A |= BITMASK[channel]

    def buildStepTbl(self, step):  # $82B4
        self.stepTbl[0] = 0
        self.stepTbl[1] = (step - 2) & 0xFFFF
        for i in range(2, 33):
            self.stepTbl[i] = (self.stepTbl[i - 1] + step) & 0xFFFF

    def reserveSoundFilter(self, value, chanResIndex):  # $4ED0
        self.reserveChannel(3, value, chanResIndex)
        return 3

    def reserveSoundVoice(self, value, chanResIndex):  # $4EB8
        for i in (2, 1, 0):
            if not self.usedChannelBits & BITMASK[i]:
                self.reserveChannel(i, value, chanResIndex)
                return i
        return 0

    def findLessPrioChannels(self, soundPrio):  # $4ED8
        self.minChanPrio = 127
        self.chansWithLowerPrioCount = 0
        for i in (2, 1, 0):
            if self.usedChannelBits & BITMASK[i]:
                if self.chanPrio[i] < soundPrio:
                    self.chansWithLowerPrioCount += 1
                if self.chanPrio[i] < self.minChanPrio:
                    self.minChanPrio = self.chanPrio[i]
                    self.minChanPrioIndex = i
        if self.chansWithLowerPrioCount == 0:
            return
        self.actFilterHasLowerPrio = soundPrio >= self.chanPrio[3]

    def releaseResourceBySound(self, resID):  # $5088
        self.var481A = 1
        self.releaseResource(resID)

    def readVec6Data(self, x, y, song, chanResID):  # $4E99
        self.vec6[x] = u16(song, y)
        self._soundQueue[x] = chanResID
        return y + 2

    def initSound(self, soundResID):  # $4D0A
        self.initializing = True
        if self.isMusicPlaying and (self.statusBits1A & 0x07) == 0x07:
            self.initializing = False
            return -2
        if self.getResource(soundResID) is None:
            self.initializing = False
            return 1
        song = self.mem(soundResID)
        soundPrio = song[4]
        if soundPrio == 1:
            self.bgSoundResID = soundResID
            self.bgSoundActive = True
        requested = 0
        if (song[5] & 0x40) == 0:
            requested += 1
            if song[5] & 0x02:
                requested += 1
            if song[5] & 0x08:
                requested += 1
        filterNeeded = (song[5] & 0x20) != 0
        filterBlocked = self.filterUsed and filterNeeded
        if filterBlocked or self.freeChannelCount < requested:
            self.findLessPrioChannels(soundPrio)
            if (self.freeChannelCount + self.chansWithLowerPrioCount < requested) or \
                    (filterBlocked and not self.actFilterHasLowerPrio):
                self.initializing = False
                return -1
            if filterBlocked:
                if soundPrio < self.chanPrio[3]:
                    self.initializing = False
                    return -1
                self.releaseResourceBySound(self.channelMap[3])
            while self.freeChannelCount < requested or (filterNeeded and self.filterUsed):
                self.findLessPrioChannels(soundPrio)
                if self.minChanPrio >= soundPrio:
                    self.initializing = False
                    return -1
                self.releaseResourceBySound(self.channelMap[self.minChanPrioIndex])
        b5 = song[5]
        x = self.reserveSoundFilter(soundPrio, soundResID) if b5 & 0x40 else \
            self.reserveSoundVoice(soundPrio, soundResID)
        first = x
        y = 6
        if b5 & 0x01:
            x += 4
            y = self.readVec6Data(x, y, song, soundResID)
        if b5 & 0x02:
            x = self.reserveSoundVoice(soundPrio, soundResID)
            y = self.readVec6Data(x, y, song, soundResID)
        if b5 & 0x04:
            x += 4
            y = self.readVec6Data(x, y, song, soundResID)
        if b5 & 0x08:
            x = self.reserveSoundVoice(soundPrio, soundResID)
            y = self.readVec6Data(x, y, song, soundResID)
        if b5 & 0x10:
            x += 4
            y = self.readVec6Data(x, y, song, soundResID)
        if b5 & 0x20:
            x = self.reserveSoundFilter(soundPrio, soundResID)
            y = self.readVec6Data(x, y, song, soundResID)
        self.vec6[first] = y
        self._soundQueue[first] = soundResID
        self.initializing = False
        self._soundInQueue = True
        return soundResID

    # ---- the engine's calls -------------------------------------------
    def startSound(self, nr):
        if nr not in self.sounds:
            return
        if self.sounds[nr][4] == 0x07:     # music: all three channels
            self.initMusic(nr)
        else:
            self.stopSound_intern(nr)
            self.initSound(nr)

    def stopSound(self, nr):
        self.stopSound_intern(nr)

    def stopAllSounds(self):
        self.resetPlayerState()

    def getSoundStatus(self, nr):
        if self.resID_song == nr and self.isMusicPlaying:
            return 1
        return int(any(nr == self._soundQueue[i] or nr == self.channelMap[i] for i in range(4)))

    def tick(self):
        """One 60 Hz tick: the SID writes it made."""
        self.onTimer()
        out, self.log = self.log, []
        return out


def main():
    sys.path.insert(0, __import__("os").path.dirname(__file__))
    import c64data
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("disk1")
    ap.add_argument("disk2")
    ap.add_argument("sound", type=int)
    ap.add_argument("--ticks", type=int, default=600)
    a = ap.parse_args()
    g = c64data.C64Game(a.disk1, a.disk2)
    sounds = {i: g.sound(i) for i in range(len(g.sounds)) if g.sound(i)}
    p = PlayerSID(sounds)
    p.log = []
    p.startSound(a.sound)
    writes = 0
    for t in range(a.ticks):
        w = p.tick()
        writes += len(w)
        if t < 5:
            print(t, w)
        if not p.getSoundStatus(a.sound):
            print(f"ended after {t + 1} ticks")
            break
    print(f"{writes} writes")


if __name__ == "__main__":
    sys.exit(main())
