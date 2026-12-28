-- SPUTM-CoCo - SCUMM adventure game engine for the Tandy Color Computer 3
-- Copyright (C) 2026 dan-pi and contributors.
--
-- SPDX-License-Identifier: GPL-3.0-only

-- drive the M2 input test in MAME and report what it saw.
--
-- STATUS: not yet verified. An earlier version of this script ran in MAME
-- and confirmed keys, joystick, buttons and mouse mode; this version adds
-- the reset-and-retry loading logic and has not completed a run yet.
--
--   SPUTM_MAP=build/coco3/m2/SPUTM.map \
--   mame coco3 -rompath ROMS -flop1 build/coco3/m2/M2.DSK \
--        -autoboot_script tools/coco3/mame_m2_test.lua -nothrottle \
--        -sound none -snapshot_directory snap
--
-- ROMS must hold coco3/coco3.rom and coco3/disk11.rom (your own dumps).
-- Presses real keys in MAME's keyboard matrix, moves the right joystick and
-- presses its buttons, then prints the program's variables (read through
-- the addresses in the link map) and saves a snapshot.
--
-- Loading is made robust against two things seen in headless MAME 0.264:
-- the typed newline sometimes doesn't reach Disk BASIC (so the script
-- presses the real ENTER key until the program appears at $4000), and Disk
-- BASIC sometimes hangs at power-on (so the script resets the machine and
-- tries again, up to 5 times).

local map = {}
for line in io.lines(os.getenv("SPUTM_MAP")) do
  local name, addr = line:match("^Symbol: (_[%w_]+) %([^)]*%) = (%x%x%x%x)$")
  if name then map[name] = tonumber(addr, 16) end
end

local ports = manager.machine.ioport.ports
local function key(port, name) return ports[port].fields[name] end
local K = {
  right = key(":row3", "RIGHT"), up = key(":row3", "UP"),
  a = key(":row0", "a  A"), brk = key(":row6", "BREAK"), m = key(":row1", "m  M"),
  one = key(":row4", "1  !  |"), enter = key(":row6", "ENTER"),
}
local stick_x = ports[":joystick_rx"].fields["AD Stick X"]
local button1 = ports[":joystick_buttons"].fields["Right Button 1"]
local button2 = ports[":joystick_buttons"].fields["Right Button 2"]

local cpu = manager.machine.devices[":maincpu"]
local mem = cpu.spaces["program"]
local function u8(n) return mem:read_u8(map[n]) end
local function u16(n) return mem:read_u8(map[n]) * 256 + mem:read_u8(map[n] + 1) end
local function report(label)
  print(string.format("%-28s cursor=(%d,%d) key=0x%02X device=%d button=%d analog=(%d,%d) frames=%d",
    label, u16("_input_cursor_x"), u8("_input_cursor_y"), u8("_m2_last_key"),
    u8("_input_device"), u8("_input_button_pressed"), u8("_input_analog_x"),
    u8("_input_analog_y"), u16("_m2_frames")))
end
local function loaded() return mem:read_u8(0x4000) ~= 0xFF end

-- Steps after the program has loaded: frames since load -> action.
local steps = {
  [300] = function() report("started") end,
  [310] = function() K.right:set_value(1) end,
  [340] = function() K.right:clear_value(); report("after RIGHT x30 frames") end,
  [350] = function() K.up:set_value(1) end,
  [360] = function() K.up:clear_value(); report("after UP x10 frames") end,
  [370] = function() K.a:set_value(1) end,
  [373] = function() K.a:clear_value() end,
  [376] = function() report("after A") end,
  [380] = function() K.brk:set_value(1) end,
  [383] = function() K.brk:clear_value() end,
  [386] = function() report("after BREAK") end,
  [390] = function() K.one:set_value(1) end,
  [393] = function() K.one:clear_value() end,
  [396] = function() report("after 1") end,
  [400] = function() stick_x:set_value(1023) end,
  [410] = function() stick_x:set_value(512); report("after stick right x10") end,
  [420] = function() button1:set_value(1) end,
  [424] = function() report("button 1 held"); button1:clear_value() end,
  [430] = function() button2:set_value(1) end,
  [433] = function() button2:clear_value() end,
  [436] = function() report("after button 2") end,
  [440] = function() K.m:set_value(1) end,
  [443] = function() K.m:clear_value() end,
  [450] = function() stick_x:set_value(0) end,
  [456] = function() report("mouse mode, x at 0") end,
  [460] = function() stick_x:set_value(1023) end,
  [466] = function() report("mouse mode, x at max") end,
  [470] = function() manager.machine.video:snapshot() end,
  [471] = function() manager.machine:exit() end,
}

local n, boot_start, attempt, loaded_at, enter_frames = 0, 0, 1, nil, 0

emu.register_frame_done(function()
  n = n + 1
  local t = n - boot_start
  if loaded_at then
    local step = steps[n - loaded_at]
    if step then step() end
    return
  end
  if t == 2 then ports[":screen_config"].fields["Monitor Type"]:set_value(1) end
  if t == 420 then manager.machine.natkeyboard:post("LOADM\"SPUTM\":EXEC") end
  if enter_frames > 0 then
    enter_frames = enter_frames - 1
    if enter_frames == 0 then K.enter:clear_value() end
  end
  if t > 420 and not manager.machine.natkeyboard.is_posting and enter_frames == 0 and t % 60 == 0 then
    K.enter:set_value(1); enter_frames = 4
  end
  if t > 420 and loaded() then
    loaded_at = n
    print(string.format("loaded on attempt %d", attempt))
  elseif t >= 900 then
    if attempt >= 5 then print("program did not load after 5 attempts"); manager.machine:exit() return end
    attempt = attempt + 1
    boot_start = n
    manager.machine:hard_reset()
  end
end)
