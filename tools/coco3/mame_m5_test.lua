-- SPUTM-CoCo: boot the engine in MAME and follow the game.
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
    if n == 420 then manager.machine.natkeyboard:post("LOADM\"SPUTM\":EXEC") end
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
  local err = mem:read_u8(a_error)
  if err ~= 0 then
    print(string.format("engine error %d at frame %d (room %d)", err, n, room))
    if snaps then manager.machine.video:snapshot() end
    manager.machine:exit() return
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
    -- COUNTBLK="B,..." (hex): nonzero bytes in those physical blocks
    for b in string.gmatch(os.getenv("COUNTBLK") or "", "%x+") do
      local old = mem:read_u8(0xFFA4); mem:write_u8(0xFFA4, tonumber(b, 16))
      local c = 0
      for a = 0x8000, 0x9FFF do if mem:read_u8(a) ~= 0 then c = c + 1 end end
      mem:write_u8(0xFFA4, old)
      print(string.format("block %s: %d nonzero", b, c))
    end
    print(string.format("PC = %04X", manager.machine.devices[":maincpu"].state["PC"].value))
    if snaps then manager.machine.video:snapshot() end
    manager.machine:exit()
  end
end)
