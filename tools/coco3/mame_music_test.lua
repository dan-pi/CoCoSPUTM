-- SPUTM-CoCo - SCUMM adventure game engine for the Tandy Color Computer 3
-- Copyright (C) 2026 dan-pi and contributors.
--
-- SPDX-License-Identifier: GPL-3.0-only

-- play a music track from an M9 demo disk in MAME, with the
-- Speech/Sound Cartridge, and record it (verified 9 Nov 2026, MAME 0.264).
--
-- MAME needs coco3.rom and disk11.rom (coco3), and pic-7040-510.bin and
-- sp0256-al2.bin (coco_ssc) on its ROM path. Symbol addresses come from
-- build/coco3/m9/SPUTM.map; KEY is the letter that plays the track.
--
--   OK=5784 MUSIC_ON=6249 KEY=b mame coco3 -ext multi -ext:multi:slot4 fdc \
--       -ext:multi:slot1 ssc -flop1 M9A.DSK -video none -sound none \
--       -wavwrite music.wav -nothrottle -autoboot_script mame_music_test.lua
--
-- Prints "music_on=1" once the track runs, records about 15 seconds of it
-- and exits. Disk BASIC sometimes fails to boot headless ("boot failed");
-- run it again.

local ok_addr = tonumber(os.getenv("OK"), 16)
local music_addr = tonumber(os.getenv("MUSIC_ON"), 16)
local key = os.getenv("KEY") or "b"
local n, ef, started = 0, 0, nil
local ports = manager.machine.ioport.ports
local enter = ports[":row6"].fields["ENTER"]
local letter = string.byte(key:lower()) - string.byte("a") + 1
local row = ports[":row" .. (letter // 8)]
local field
for name, f in pairs(row.fields) do
  if name:sub(1, 1) == key:lower() then field = f end
end
local mem = manager.machine.devices[":maincpu"].spaces["program"]

emu.register_frame_done(function()
  n = n + 1
  if n == 2 then ports[":screen_config"].fields["Monitor Type"]:set_value(1) end
  if started then
    local s = n - started
    if s == 180 then field:set_value(1) end
    if s == 184 then field:clear_value() end
    if s == 300 then print("music_on=" .. mem:read_u8(music_addr)) end
    if s >= 180 + 900 then manager.machine:exit() end
    return
  end
  if n == 400 and mem:read_u8(0x0400) ~= 0x44 then print("boot failed"); manager.machine:exit() return end
  if n == 420 then manager.machine.natkeyboard:post("RUN\"PLAY\"") end
  if ef > 0 then ef = ef - 1; if ef == 0 then enter:clear_value() end end
  -- the typed newline is unreliable headless: press ENTER while the
  -- command line is still on screen (line 6)
  if n > 440 and n < 1200 and n % 60 == 0 and not manager.machine.natkeyboard.is_posting
      and mem:read_u16(0x0400 + 6 * 32) == 0x5255 then
    enter:set_value(1); ef = 4
  end
  if mem:read_u8(ok_addr) == 1 then started = n; print("demo started at frame " .. n) end
  if n >= 4000 and not started then print("demo did not start"); manager.machine:exit() end
end)
