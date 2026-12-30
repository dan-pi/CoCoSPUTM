-- CoCoSPUTM - SCUMM adventure game engine for the Tandy Color Computer 3
-- Copyright (C) 2026 dan-pi and contributors.
--
-- SPDX-License-Identifier: GPL-3.0-only

-- boot the engine in MAME and follow the game.
--
-- Boots disk 1 of a set made by `make m5disks`, runs LOADM"SPUTM":EXEC,
-- swaps disks whenever the engine asks, and prints each room change with
-- the frame it happened at ("room NN at frame F"). Saves a snapshot a few
-- seconds into each room when SNAPS is set. Stops after SECONDS of game
-- time, or at a fatal engine error. Addresses from build/coco3/m5:
--   LOADER_STATE (SPUTM.map), ROOMVAR (vm_state + 784), ERROR
--   (engine_error), WANTED (gamedisk_wanted), both from engine.map.
--
-- CLICKS="F:X:Y,..." clicks joystick button 1 at screen position X,Y, F frames
-- after the engine started (CURX/CURY: input_cursor_x/y in engine.map); the
-- cursor is moved there 2 s before and held until the button is up. For Maniac Mansion's kid
-- selection, for example.
--
-- Disk BASIC sometimes fails to boot headless ("boot failed"); run again.

local disks = {}
for p in string.gmatch(os.getenv("DISKS"), "[^,]+") do table.insert(disks, p) end
local a_loader = tonumber(os.getenv("LOADER_STATE"), 16)
local a_room = tonumber(os.getenv("ROOMVAR"), 16)
local a_error = tonumber(os.getenv("ERROR"), 16)
local a_wanted = tonumber(os.getenv("WANTED"), 16)
local a_stage = tonumber(os.getenv("STAGE") or "0", 16)
local boot_name = os.getenv("BOOT") or "SPUTM"
local seconds = tonumber(os.getenv("SECONDS") or "300")
local clicks = {}
for f, x, y in string.gmatch(os.getenv("CLICKS") or "", "(%d+):(%d+):(%d+)") do
  table.insert(clicks, {tonumber(f), tonumber(x), tonumber(y)})
end
-- KEYS="F:PORT:FIELD,..." presses a key F frames after the engine started,
-- e.g. 30000:row4:5  % (F5 on the CoCo: the save screen); SAVEDISK is the
-- image to insert when the engine asks for the save disk.
local keys = {}
for f, port, field in string.gmatch(os.getenv("KEYS") or "", "(%d+):(%w+):([^,]+)") do
  table.insert(keys, {tonumber(f), port, field})
end
local savedisk = os.getenv("SAVEDISK")
local a_curx = tonumber(os.getenv("CURX") or "0", 16)
local a_cury = tonumber(os.getenv("CURY") or "0", 16)
local snaps = os.getenv("SNAPS") ~= nil
-- MMUTAP=1: report writes to the MMU slots the engine never changes once
-- running (0, 3, 7), with the PC and the last bank calls (FARTRACE=addr)
mmu_tap = nil
mmu_taps = 0
-- CACHE=_diskio_cache_hits from engine.map: room changes also show the
-- resource cache's hits and misses (disk reads) so far.
local a_cache = tonumber(os.getenv("CACHE") or "0", 16)
function cache_stats()
  if a_cache == 0 then return "" end
  local mem = manager.machine.devices[":maincpu"].spaces["program"]
  return string.format(" (cache %d hits, %d reads)", mem:read_u16(a_cache), mem:read_u16(a_cache + 2))
end
local mem = manager.machine.devices[":maincpu"].spaces["program"]
local ports = manager.machine.ioport.ports
local enter = ports[":row6"].fields["ENTER"]
local button = ports[":joystick_buttons"].fields["Right Button 1"]
local drive = manager.machine.images[":ext:fdc:wd17xx:0:525dd"]
           or manager.machine.images[":ext:fdc:wd17xx:0:525qd"]
           or manager.machine.images[":ext:multi:slot4:fdc:wd17xx:0:525dd"]
           or manager.machine.images[":ext:multi:slot4:fdc:wd17xx:0:525qd"]  -- (80-track: 525qd)
local n, ef, launched, started, swapped, room, snap_at = 0, 0, nil, nil, 1, -1, nil

local function press() enter:set_value(1); ef = 4 end

emu.register_frame_done(function()
  n = n + 1
  if ef > 0 then ef = ef - 1; if ef == 0 then enter:clear_value() end end
  if n % 60 == 2 and (ports[":screen_config"]:read() & 1) == 0 then   -- RGB monitor
    ports[":screen_config"].fields["Monitor Type"]:set_value(1)
  end
  if not launched then
    if n == 400 and mem:read_u8(0x0400) ~= 0x44 then print("boot failed"); manager.machine:exit() return end
    if n == 420 then manager.machine.natkeyboard:post('LOADM"' .. boot_name .. '":EXEC') end
    if n > 440 and n % 60 == 0 and ef == 0 and not manager.machine.natkeyboard.is_posting
        and mem:read_u16(0x0400 + 6 * 32) == 0x4C4F then press(); launched = n end
    return
  end
  if not started then
    local st = mem:read_u8(a_loader)
    if st >= 3 and st < 10 then print("loader stopped, state " .. st); manager.machine:exit() return end
    if st == 2 then started = n; print("engine started at frame " .. n) end
    if n > launched + 3600 then print("loader timed out, state " .. st); manager.machine:exit() end
    return
  end
  if n < started + 30 then return end           -- let the engine set up its memory map
  -- WTAP=ADDR (hex): report writes to that byte with the PC (first 4)
  if os.getenv("WTAP") and not w_tap then
    local cpu = manager.machine.devices[":maincpu"]
    local wa = tonumber(os.getenv("WTAP"), 16)
    w_n = 0
    w_tap = mem:install_write_tap(wa, wa, "wtap", function(offset, data, mask)
      if w_n < 4 then
        w_n = w_n + 1
        print(string.format("write %02X to %04X at PC %04X (MMU slot 3 = %02X)", data & 0xFF, offset,
          cpu.state["PC"].value, mem:read_u8(0xFFA3)))
      end
      return data
    end)
  end
  -- LOADLOG=ADDR (gamedisk_last): print each directory entry loaded, once
  if os.getenv("LOADLOG") and not load_tap then
    local la = tonumber(os.getenv("LOADLOG"), 16)
    load_seen = {}
    load_tap = mem:install_write_tap(la + 1, la + 1, "loadlog", function(offset, data, mask)
      local e = mem:read_u8(la) * 256 + (data & 0xFF)
      if not load_seen[e] then
        load_seen[e] = true
        print(string.format("load entry %d", e))
      end
      return data
    end)
  end
  -- SOUNDLOG=ADDR (sound_coco_wanted): print each sound id asked for, once
  if os.getenv("SOUNDLOG") and not sound_tap then
    local sa = tonumber(os.getenv("SOUNDLOG"), 16)
    sound_seen = {}
    sound_tap = mem:install_write_tap(sa, sa, "soundlog", function(offset, data, mask)
      local id = data & 0xFF
      if not sound_seen[id] then
        sound_seen[id] = true
        print(string.format("sound %d", id))
      end
      return data
    end)
  end
  if os.getenv("MMUTAP") and not mmu_tap then
    local cpu = manager.machine.devices[":maincpu"]
    mmu_tap = mem:install_write_tap(0xFFA0, 0xFFA7, "mmutap", function(offset, data, mask)
      local slot = offset - 0xFFA0
      if (slot == 0 or slot == 3 or slot == 7) and mmu_taps < 6 then
        mmu_taps = mmu_taps + 1
        local pc = cpu.state["PC"].value
        local s = cpu.state["S"].value
        local t = {}
        for i = 0, 15 do t[#t + 1] = string.format("%02X", mem:read_u8(s + i)) end
        if mmu_taps == 1 and os.getenv("FARTRACE") then
          local a = tonumber(os.getenv("FARTRACE"), 16)
          local at = mem:read_u8(a)
          local u = {}
          for i = 1, 16 do
            local k = (at + i) % 16
            u[#u + 1] = string.format("%04X", mem:read_u16(a + 1 + 2 * k))
          end
          print("bank calls, oldest first: " .. table.concat(u, " "))
        end
        print(string.format("frame %d: MMU slot %d <- %02X at PC %04X, S %04X: %s", manager.machine.screens[":screen"]:frame_number(),
          slot, data & 0xFF, pc, s, table.concat(t, " ")))
      end
      return data
    end)
  end
  for _, c in ipairs(clicks) do
    -- the cursor goes there 2 s before the press: the engine samples it once
    -- per script cycle, which takes several frames on the CoCo
    local t = n - started - c[1]
    if t >= -120 and t < 20 then
      mem:write_u16(a_curx, c[2]); mem:write_u8(a_cury, c[3])
      if t == 0 then button:set_value(1) end
      if t == 12 then button:clear_value() end
    end
    if snaps and t == 90 then manager.machine.video:snapshot() end
  end
  for _, k in ipairs(keys) do
    local t = n - started - k[1]
    local fld = ports[":" .. k[2]].fields[k[3]]
    if t == 0 then fld:set_value(1) end
    if t == 6 then fld:clear_value() end
    if snaps and t == 120 then manager.machine.video:snapshot() end
  end
  local want = mem:read_u8(a_wanted)
  if want == 255 and savedisk and swapped ~= 255 and ef == 0 then
    print(string.format("frame %d: save disk wanted", n))
    drive:load(savedisk); swapped = 255; press()
  elseif want ~= 0 and want <= #disks and want ~= swapped and ef == 0 then
    print(string.format("frame %d: disk %d wanted", n, want))
    drive:load(disks[want]); swapped = want; press()
  elseif want ~= 0 and want == swapped and ef == 0 and n % 120 == 0 then
    press()
  end
  -- TRACE="F1:F2:FILE": trace instructions from frame F1 to F2 (needs -debug)
  if os.getenv("TRACE") then
    local f1, f2, file = string.match(os.getenv("TRACE"), "(%d+):(%d+):(.+)")
    if n == tonumber(f1) then manager.machine.debugger:command("trace " .. file .. ",maincpu,noloop,{tracelog \"%02X \",b@ffa1}") end
    if n == tonumber(f2) then manager.machine.debugger:command("trace off,maincpu") end
  end
  -- WATCH=ADDR (hex): report each change of that byte, with DUMP
  if os.getenv("WATCH") then
    local w = mem:read_u8(tonumber(os.getenv("WATCH"), 16))
    if watch_last and w ~= watch_last then
      print(string.format("frame %d: watched byte %02X -> %02X, PC %04X", n, watch_last, w,
        manager.machine.devices[":maincpu"].state["PC"].value))
      for a, l in string.gmatch(os.getenv("DUMP") or "", "(%x+):(%d+)") do
        local t = {}
        for i = 0, tonumber(l) - 1 do t[#t + 1] = string.format("%02X", mem:read_u8(tonumber(a, 16) + i)) end
        print(a .. ": " .. table.concat(t, " "))
      end
    end
    watch_last = w
  end
  local err = mem:read_u8(a_error)
  if err ~= 0 then
    print(string.format("engine error %d at frame %d (room %d)", err, n, room))
    if snaps then manager.machine.video:snapshot() end
    manager.machine:exit() return
  end
  -- POINT="F:X:Y": hold the cursor at X,Y from frame F (after the engine
  -- started) for 10 seconds, without clicking
  for f, x, y in string.gmatch(os.getenv("POINT") or "", "(%d+):(%d+):(%d+)") do
    local t = n - started - tonumber(f)
    if t >= 0 and t < 600 then mem:write_u16(a_curx, tonumber(x)); mem:write_u8(a_cury, tonumber(y)) end
  end
  -- BENCH="ROOM:DELAY:X:Y:LEN": DELAY frames after first entering ROOM,
  -- click at X,Y (to walk there), then count screen flips over LEN frames
  if os.getenv("BENCH") then
    local br, bd, bx, by, bl = string.match(os.getenv("BENCH"), "(%d+):(%d+):(%d+):(%d+):(%d+)")
    br, bd, bx, by, bl = tonumber(br), tonumber(bd), tonumber(bx), tonumber(by), tonumber(bl)
    local rr = mem:read_u8(a_room)
    if rr == br and not bench_t0 then bench_t0 = n end
    if bench_t0 then
      local t = n - bench_t0 - bd
      if t == -120 or (t > -120 and t < 20) then mem:write_u16(a_curx, bx); mem:write_u8(a_cury, by) end
      if t == 0 then button:set_value(1) end
      if t == 8 then button:clear_value() end
      if t == 10 and not bench_tap then
        bench_flips = 0
        bench_tap = mem:install_write_tap(0xFF9D, 0xFF9D, "bench", function(o, d, m) bench_flips = bench_flips + 1; return d end)
        -- IDLE="ADDR,..." (hex): count reads of those bytes (busy-wait loops)
        bench_idle = 0
        bench_itaps = {}
        for a in string.gmatch(os.getenv("IDLE") or "", "%x+") do
          local ad = tonumber(a, 16)
          bench_itaps[#bench_itaps + 1] = mem:install_read_tap(ad, ad, "idle" .. a, function(o, d, m) bench_idle = bench_idle + 1; return d end)
        end
      end
      if t == 10 + bl and bench_tap then
        print(string.format("bench: %d flips in %d frames (%.1f per second), %d idle reads", bench_flips, bl, bench_flips * 60 / bl, bench_idle))
        for _, t in ipairs(bench_itaps) do t:remove() end
        bench_tap:remove(); bench_tap = nil; bench_done = true
        if snaps then manager.machine.video:snapshot() end
      end
    end
  end
  -- PHYSWATCH="BLK:F" (hex, decimal): from frame F, report the first writes
  -- to physical block BLK through slots 1-6, with the PC
  if os.getenv("PHYSWATCH") and started and not phys_tap then
    local pb, pf = string.match(os.getenv("PHYSWATCH"), "(%x+):(%d+)")
    pb, pf = tonumber(pb, 16), tonumber(pf)
    if n - started >= pf then
      phys_n = 0
      phys_tap = mem:install_write_tap(0x2000, 0xDFFF, "phys", function(o, d, m)
        local slot = o >> 13
        if slot ~= 3 and phys_n < 6 and (mem:read_u8(0xFFA0 + slot) & 0x3F) == pb then
          phys_n = phys_n + 1
          local sp = manager.machine.devices[":maincpu"].state["S"].value
          local t = {}
          for i = 0, 23 do t[#t + 1] = string.format("%02X", mem:read_u8(sp + i)) end
          print(string.format("write %04X=%02X blk %02X frame %d PC %04X S %04X: %s", o, d, pb, n - started,
            manager.machine.devices[":maincpu"].state["PC"].value, sp, table.concat(t, " ")))
        end
        return d
      end)
    end
  end
  -- PROFILE="F1:F2": sample the PC (and the bank in slot 1) every frame
  -- from F1 to F2 after the engine started; printed at the end
  if os.getenv("PROFILE") and started then
    local p1, p2 = string.match(os.getenv("PROFILE"), "(%d+):(%d+)")
    local t = n - started
    if t >= tonumber(p1) and t < tonumber(p2) then
      prof = prof or {}
      local pc = manager.machine.devices[":maincpu"].state["PC"].value
      local key = string.format("%02X:%04X", mem:read_u8(0xFFA1) & 0x3F, pc)
      prof[#prof + 1] = key
    end
  end
  -- SNAPAT="F,..." snapshots F frames after the engine started
  for f in string.gmatch(os.getenv("SNAPAT") or "", "%d+") do
    if n - started == tonumber(f) then manager.machine.video:snapshot() end
  end
  local r = mem:read_u8(a_room)
  if r ~= room then
    room = r
    print(string.format("room %d at frame %d", r, n) .. cache_stats())
    snap_at = n + 180
  end
  if snaps and snap_at and n == snap_at then manager.machine.video:snapshot() end
  if n - started > seconds * 60 then
    print(string.format("stopped after %d s in room %d (start-up stage %d)", seconds, room,
      a_stage ~= 0 and mem:read_u8(a_stage) or -1) .. cache_stats())
    -- PEEK="ADDR,..." (hex): print those bytes and the PC at the end
    for a in string.gmatch(os.getenv("PEEK") or "", "%x+") do
      print(string.format("%s = %02X", a, mem:read_u8(tonumber(a, 16))))
    end
    -- DUMP="ADDR:LEN,..." (hex, decimal): those bytes in hex
    for a, l in string.gmatch(os.getenv("DUMP") or "", "(%x+):(%d+)") do
      local t = {}
      for i = 0, tonumber(l) - 1 do t[#t + 1] = string.format("%02X", mem:read_u8(tonumber(a, 16) + i)) end
      print(a .. ": " .. table.concat(t, " "))
    end
    -- DUMPBLK="B:OFF:LEN,..." (hex, hex, decimal): bytes of a physical block
    for b, o, l in string.gmatch(os.getenv("DUMPBLK") or "", "(%x+):(%x+):(%d+)") do
      local old = mem:read_u8(0xFFA4); mem:write_u8(0xFFA4, tonumber(b, 16))
      local t = {}
      for i = 0, tonumber(l) - 1 do t[#t + 1] = string.format("%02X", mem:read_u8(0x8000 + tonumber(o, 16) + i)) end
      mem:write_u8(0xFFA4, old)
      print("blk " .. b .. ":" .. o .. " " .. table.concat(t, " "))
    end
    -- COUNTBLK="B,..." (hex): nonzero bytes in those physical blocks
    for b in string.gmatch(os.getenv("COUNTBLK") or "", "%x+") do
      local old = mem:read_u8(0xFFA4); mem:write_u8(0xFFA4, tonumber(b, 16))
      local c = 0
      for a = 0x8000, 0x9FFF do if mem:read_u8(a) ~= 0 then c = c + 1 end end
      mem:write_u8(0xFFA4, old)
      print(string.format("block %s: %d nonzero", b, c))
    end
    print(string.format("PC = %04X", manager.machine.devices[":maincpu"].state["PC"].value))
    if prof then print("PROFILE " .. table.concat(prof, " ")) end
    if os.getenv("STACK") then
      local sp = manager.machine.devices[":maincpu"].state["S"].value
      local t = {}
      for i = 0, 47 do t[#t + 1] = string.format("%02X", mem:read_u8(sp + i)) end
      print(string.format("S = %04X: ", sp) .. table.concat(t, " "))
      local m = {}
      for i = 0, 7 do m[#m + 1] = string.format("%02X", mem:read_u8(0xFFA0 + i) & 0x3F) end
      print("MMU " .. table.concat(m, " "))
    end
    if snaps then manager.machine.video:snapshot() end
    manager.machine:exit()
  end
end)
