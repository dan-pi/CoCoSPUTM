-- SPUTM-CoCo - SCUMM adventure game engine for the Tandy Color Computer 3
-- Copyright (C) 2026 dan-pi and contributors.
--
-- SPDX-License-Identifier: GPL-3.0-only

-- load a cassette image in MAME's coco3 driver, run it, and
-- save a snapshot once it has been running for a while. RGB monitor.
--
--   mame coco3 -rompath ROMS -ext "" -cass build/coco3/m0/SPUTM.CAS \
--        -autoboot_script tools/coco3/mame_cas_test.lua -nothrottle \
--        -sound none -snapshot_directory snap
--
-- ROMS must hold coco3/coco3.rom (your own dump). Loading 9 KB from
-- cassette takes about 6,800 frames, so the snapshot is at frame 7,000.
local n = 0
emu.register_frame_done(function()
  n = n + 1
  if n == 2 then
    manager.machine.ioport.ports[":screen_config"].fields["Monitor Type"]:set_value(1)
  end
  if n == 150 then manager.machine.natkeyboard:post("CLOADM:EXEC\n") end
  if n == 7000 then manager.machine.video:snapshot() end
  if n >= 7001 then manager.machine:exit() end
end)
