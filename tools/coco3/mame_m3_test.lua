-- SPUTM-CoCo - SCUMM adventure game engine for the Tandy Color Computer 3
-- Copyright (C) 2026 dan-pi and contributors.
--
-- SPDX-License-Identifier: GPL-3.0-only

-- run the M3 disk test in MAME, swapping disks when asked.
--
-- Boots disk 1 of a set made by `make m3disks`, runs LOADM"SPUTM":EXEC,
-- and whenever the program asks for another disk, loads that image into
-- drive 0 and presses ENTER. Prints how many rooms loaded and checked.
-- Symbol addresses come from build/coco3/m3/SPUTM.map.
--
--   DISKS=ZAK1.DSK,ZAK2.DSK,ZAK3.DSK STATE=xxxx OK=xxxx BAD=xxxx WANTED=xxxx \
--   mame coco3 -flop1 ZAK1.DSK -video none -sound none -nothrottle \
--       -autoboot_script mame_m3_test.lua
--
-- Disk BASIC sometimes fails to boot headless ("boot failed"); run again.

local disks = {}
for p in string.gmatch(os.getenv("DISKS"), "[^,]+") do table.insert(disks, p) end
local a_state = tonumber(os.getenv("STATE"), 16)
local a_ok = tonumber(os.getenv("OK"), 16)
local a_bad = tonumber(os.getenv("BAD"), 16)
local a_wanted = tonumber(os.getenv("WANTED"), 16)
local mem = manager.machine.devices[":maincpu"].spaces["program"]
local ports = manager.machine.ioport.ports
local enter = ports[":row6"].fields["ENTER"]
local drive = manager.machine.images[":ext:fdc:wd17xx:0:525dd"] or manager.machine.images[":ext:fdc:wd17xx:0:525qd"]  -- (80-track: 525qd)
local n, ef, started, swapped, last_report = 0, 0, nil, 0, 0

local function press() enter:set_value(1); ef = 4 end

emu.register_frame_done(function()
  n = n + 1
  if ef > 0 then ef = ef - 1; if ef == 0 then enter:clear_value() end end
  if n == 2 then ports[":screen_config"].fields["Monitor Type"]:set_value(1) end
  if not started then
    if n == 400 and mem:read_u8(0x0400) ~= 0x44 then print("boot failed"); manager.machine:exit() return end
    if n == 420 then manager.machine.natkeyboard:post("LOADM\"SPUTM\":EXEC") end
    if n > 440 and n % 60 == 0 and ef == 0 and not manager.machine.natkeyboard.is_posting
        and mem:read_u16(0x0400 + 6 * 32) == 0x4C4F then press() end
    if n > 600 and mem:read_u8(a_state) == 1 then started = n; print("loading started at frame " .. n) end
    if n > 3000 and not started then print("did not start, state " .. mem:read_u8(a_state)); manager.machine:exit() end
    return
  end
  local want = mem:read_u8(a_wanted)
  if want ~= 0 and want ~= swapped and ef == 0 then
    print(string.format("frame %d: disk %d wanted (%d ok, %d bad so far)", n, want, mem:read_u16(a_ok), mem:read_u16(a_bad)))
    drive:load(disks[want])
    swapped = want
    press()
  elseif want ~= 0 and want == swapped and ef == 0 and n % 120 == 0 then
    press()                                   -- ENTER again if the first went unseen
  end
  local state = mem:read_u8(a_state)
  if state == 2 then
    print(string.format("done at frame %d (%.1f s): %d resources ok (rooms, costumes, scripts), %d bad", n, (n - started) / 60,
      mem:read_u16(a_ok), mem:read_u16(a_bad)))
    manager.machine:exit()
  end
  if n - started > 60 * 60 * 20 then print("timed out, state " .. state); manager.machine:exit() end
end)
