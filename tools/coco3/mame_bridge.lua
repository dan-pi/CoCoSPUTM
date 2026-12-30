-- CoCoSPUTM - SCUMM adventure game engine for the Tandy Color Computer 3
-- Copyright (C) 2026 dan-pi and contributors.
--
-- SPDX-License-Identifier: GPL-3.0-only

-- Live bridge between MAME (coco3/coco3h) and Python (mamesim.py).
-- Boots SPUTM.BIN, handles disk swaps, and serves memory/input/run commands
-- over named FIFOs (BRIDGE_IN, BRIDGE_OUT).

local disks = {}
for p in string.gmatch(os.getenv("DISKS") or "", "[^,]+") do
  table.insert(disks, p)
end
local a_loader = tonumber(os.getenv("LOADER_STATE"), 16)
local a_error  = tonumber(os.getenv("ERROR"), 16)
local a_wanted = tonumber(os.getenv("WANTED"), 16)
local boot_name = os.getenv("BOOT") or "SPUTM"
local in_path  = os.getenv("BRIDGE_IN")
local out_path = os.getenv("BRIDGE_OUT")

local mem    = manager.machine.devices[":maincpu"].spaces["program"]
local ports  = manager.machine.ioport.ports
local enter  = ports[":row6"].fields["ENTER"]
local button = ports[":joystick_buttons"].fields["Right Button 1"]
local drive  = manager.machine.images[":ext:fdc:wd17xx:0:525dd"]
            or manager.machine.images[":ext:fdc:wd17xx:0:525qd"]
            or manager.machine.images[":ext:multi:slot4:fdc:wd17xx:0:525dd"]
            or manager.machine.images[":ext:multi:slot4:fdc:wd17xx:0:525qd"]

local n, ef, launched, started, swapped = 0, 0, nil, nil, 1
local run_left, in_f, out_f, ready_sent = 0, nil, nil, false

local function press_enter()
  enter:set_value(1)
  ef = 4
end

-- Read/write 512K physical RAM by temporarily mapping MMU slot 4 ($FFA4 -> $8000-$9FFF).
local function phys_read(phys, len)
  local saved = mem:read_u8(0xFFA4)
  local out = {}
  for i = 0, len - 1 do
    local p = phys + i
    mem:write_u8(0xFFA4, (p >> 13) & 0x3F)
    out[#out + 1] = string.format("%02X", mem:read_u8(0x8000 + (p & 0x1FFF)))
  end
  mem:write_u8(0xFFA4, saved)
  return table.concat(out)
end

local function phys_write(phys, hex)
  local saved = mem:read_u8(0xFFA4)
  for i = 0, (#hex // 2) - 1 do
    local p = phys + i
    local b = tonumber(hex:sub(i * 2 + 1, i * 2 + 2), 16)
    mem:write_u8(0xFFA4, (p >> 13) & 0x3F)
    mem:write_u8(0x8000 + (p & 0x1FFF), b)
  end
  mem:write_u8(0xFFA4, saved)
end

local function reply(msg)
  out_f:write(msg .. "\n")
  out_f:flush()
end

local function check_swap()
  local want = mem:read_u8(a_wanted)
  if want ~= 0 and want <= #disks and want ~= swapped and ef == 0 then
    swapped = want
    drive:load(disks[want])
    press_enter()
  elseif want ~= 0 and want == swapped and ef == 0 and n % 120 == 0 then
    press_enter()
  end
end

emu.register_frame_done(function()
  n = n + 1
  if ef > 0 then
    ef = ef - 1
    if ef == 0 then enter:clear_value() end
  end
  if n % 60 == 2 and (ports[":screen_config"]:read() & 1) == 0 then
    ports[":screen_config"].fields["Monitor Type"]:set_value(1)
  end

  if not launched then
    if n == 400 and mem:read_u8(0x0400) ~= 0x44 then
      print("boot failed")
      manager.machine:exit()
      return
    end
    if n == 420 then
      manager.machine.natkeyboard:post('LOADM"' .. boot_name .. '":EXEC')
    end
    if n > 440 and n % 60 == 0 and ef == 0 and not manager.machine.natkeyboard.is_posting
        and mem:read_u16(0x0400 + 6 * 32) == 0x4C4F then
      press_enter()
      launched = n
    end
    return
  end

  if not started then
    local st = mem:read_u8(a_loader)
    if st >= 3 and st < 10 then
      print("loader stopped, state " .. st)
      manager.machine:exit()
      return
    end
    if st == 2 then
      started = n
    end
    if n > launched + 3600 then
      print("loader timed out, state " .. st)
      manager.machine:exit()
      return
    end
    return
  end

  if n < started + 30 then
    return
  end

  check_swap()

  local err = mem:read_u8(a_error)
  if err ~= 0 then
    if out_f then
      reply(string.format("ERR %d %d", err, n))
    end
    run_left = 0
  elseif run_left > 0 then
    run_left = run_left - 1
    if run_left > 0 then
      return
    end
    reply(string.format("OK %d", n))
  end

  if not ready_sent then
    out_f = assert(io.open(out_path, "w"))
    in_f  = assert(io.open(in_path, "r"))
    ready_sent = true
    reply(string.format("READY %d", n))
  end

  while run_left == 0 do
    local line = in_f:read("*l")
    if not line then
      manager.machine:exit()
      return
    end
    local cmd, rest = line:match("^(%S+)%s*(.*)$")
    if cmd == "R" then
      local a, l = rest:match("^(%x+)%s+(%d+)$")
      reply(phys_read(tonumber(a, 16), tonumber(l)))
    elseif cmd == "W" then
      local a, hex = rest:match("^(%x+)%s+(%x+)$")
      phys_write(tonumber(a, 16), hex)
      reply("OK")
    elseif cmd == "B" then
      if tonumber(rest) ~= 0 then button:set_value(1) else button:clear_value() end
      reply("OK")
    elseif cmd == "KEY" then
      local code = tonumber(rest)
      if code == 13 then
        press_enter()
      elseif code >= 32 and code < 127 then
        manager.machine.natkeyboard:post(string.char(code))
      end
      reply("OK")
    elseif cmd == "RUN" then
      local cnt = tonumber(rest)
      if cnt <= 0 then
        reply(string.format("OK %d", n))
      else
        run_left = cnt
      end
    elseif cmd == "SNAP" then
      manager.machine:save(rest)
      reply("OK")
    elseif cmd == "LOAD" then
      manager.machine:load(rest)
      reply("OK")
    elseif cmd == "SHOT" then
      manager.machine.video:snapshot()
      reply("OK")
    elseif cmd == "QUIT" then
      reply("OK")
      manager.machine:exit()
      return
    else
      reply("ERR_CMD")
    end
  end
end)
