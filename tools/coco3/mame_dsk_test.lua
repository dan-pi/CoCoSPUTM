-- SPUTM-CoCo - SCUMM adventure game engine for the Tandy Color Computer 3
-- Copyright (C) 2026 dan-pi and contributors.
--
-- SPDX-License-Identifier: GPL-3.0-only

-- boot a disk image in MAME's coco3 driver with Disk BASIC,
-- list the directory, LOADM and EXEC SPUTM.BIN, and save snapshots.
--
--   mame coco3 -rompath ROMS -flop1 build/coco3/m0/M0.DSK \
--        -autoboot_script tools/coco3/mame_dsk_test.lua -nothrottle \
--        -sound none -snapshot_directory snap
--
-- ROMS must hold coco3/coco3.rom and coco3/disk11.rom (your own dumps).
-- Snapshots: the DIR listing (frame 400), then the running program at
-- frames 1200 and 1220 (the M0 marker should move 40 pixels between them).
local n = 0
emu.register_frame_done(function()
  n = n + 1
  if n == 2 then
    manager.machine.ioport.ports[":screen_config"].fields["Monitor Type"]:set_value(1)
  end
  if n == 150 then manager.machine.natkeyboard:post("DIR\n") end
  if n == 400 then manager.machine.video:snapshot() end
  if n == 420 then manager.machine.natkeyboard:post("LOADM\"SPUTM\":EXEC\n") end
  if n == 1200 or n == 1220 then manager.machine.video:snapshot() end
  if n >= 1221 then manager.machine:exit() end
end)
