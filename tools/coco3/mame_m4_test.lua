-- SPUTM-CoCo - SCUMM adventure game engine for the Tandy Color Computer 3
-- Copyright (C) 2026 dan-pi and contributors.
--
-- SPDX-License-Identifier: GPL-3.0-only

-- run the M4 room viewer's slideshow in MAME.
--
-- Boots disk 1 of a set made by `make m4disks`, runs LOADM"SPUTM":EXEC,
-- presses A for the slideshow, swaps disks whenever asked, saves a
-- snapshot of each room as it appears, and at the end prints each room's
-- strip checksum ("sum NN XXXX") to compare with tools/coco3/roomgfx.py.
-- Symbol addresses come from build/coco3/m4/SPUTM.map.
--
--   DISKS=ZAK1.DSK,ZAK2.DSK,ZAK3.DSK STATE=xxxx ROOMS=xxxx BAD=xxxx SUM=xxxx \
--   WANTED=xxxx mame coco3 -flop1 ZAK1.DSK -video none -sound none \
--       -nothrottle -snapshot_directory DIR -autoboot_script mame_m4_test.lua
--
-- Disk BASIC sometimes fails to boot headless ("boot failed"); run again.

local disks = {}
for p in string.gmatch(os.getenv("DISKS"), "[^,]+") do table.insert(disks, p) end
local a_state = tonumber(os.getenv("STATE"), 16)
local a_rooms = tonumber(os.getenv("ROOMS"), 16)
local a_bad = tonumber(os.getenv("BAD"), 16)
local a_sum = tonumber(os.getenv("SUM"), 16)
local a_wanted = tonumber(os.getenv("WANTED"), 16)
local snaps = os.getenv("SNAPS") ~= nil
local mem = manager.machine.devices[":maincpu"].spaces["program"]
local ports = manager.machine.ioport.ports
local enter = ports[":row6"].fields["ENTER"]
local key_a = ports[":row0"].fields["a  A"]
local drive = manager.machine.images[":ext:fdc:wd17xx:0:525dd"] or manager.machine.images[":ext:fdc:wd17xx:0:525qd"]
local n, ef, af, started, swapped, shown, swaps = 0, 0, 0, nil, 1, 0, 0

local launched = nil                          -- frame LOADM was entered

local function press() enter:set_value(1); ef = 4 end

emu.register_frame_done(function()
  n = n + 1
  if ef > 0 then ef = ef - 1; if ef == 0 then enter:clear_value() end end
  if af > 0 then af = af - 1; if af == 0 then key_a:clear_value() end end
  if n % 60 == 2 and (ports[":screen_config"]:read() & 1) == 0 then   -- RGB monitor
    ports[":screen_config"].fields["Monitor Type"]:set_value(1)
  end
  local want = mem:read_u8(a_wanted)
  local live = launched and n > launched + 600 and want <= #disks
  if live and want ~= 0 and want ~= swapped and ef == 0 then
    drive:load(disks[want])
    swapped = want
    swaps = swaps + 1
    press()
  elseif live and want ~= 0 and want == swapped and ef == 0 and n % 120 == 0 then
    press()                                   -- ENTER again if the first went unseen
  end
  if not started then
    if n == 400 and mem:read_u8(0x0400) ~= 0x44 then print("boot failed"); manager.machine:exit() return end
    if n == 420 then manager.machine.natkeyboard:post("LOADM\"SPUTM\":EXEC") end
    if n > 440 and n % 60 == 0 and ef == 0 and not manager.machine.natkeyboard.is_posting
        and mem:read_u16(0x0400 + 6 * 32) == 0x4C4F then press(); launched = launched or n end
    if n > 600 and mem:read_u8(a_state) == 1 then
      started = n
      print("viewer up at frame " .. n)
      if snaps then manager.machine.video:snapshot() end
      key_a:set_value(1); af = 4
    end
    if n > 6000 and not started then print("did not start, state " .. mem:read_u8(a_state)); manager.machine:exit() end
    return
  end
  local rooms = mem:read_u8(a_rooms)
  if rooms == 0 and mem:read_u8(a_state) == 1 and af == 0 and n % 120 == 0 then
    key_a:set_value(1); af = 6              -- A again until the slideshow starts
  end
  if rooms ~= shown then
    shown = rooms
    if snaps then manager.machine.video:snapshot() end
  end
  local state = mem:read_u8(a_state)
  if state == 2 then
    print(string.format("done at frame %d (%.1f s): %d rooms shown, %d failed, %d disk swaps",
      n, (n - started) / 60, rooms, mem:read_u8(a_bad), swaps))
    for r = 0, 99 do
      local s = mem:read_u16(a_sum + 2 * r)
      if s ~= 0 then print(string.format("sum %02d %04x", r, s)) end
    end
    manager.machine:exit()
  end
  if n - started > 60 * 60 * 30 then print("timed out, state " .. state); manager.machine:exit() end
end)
