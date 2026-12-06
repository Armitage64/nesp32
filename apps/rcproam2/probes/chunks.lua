-- The netplay ROM's row and column builders (net/fast.inc), at each chunk's
-- first tile: the chunk's address ($8C) and the map's byte that chose it.
-- A chunk below $8000 is past the track's table of chunks (a map byte of
-- $FF): in chunks.csv each such one, and in chunks-count.txt how many
-- chunks were read in all. ENTRIES: the tiles' entry addresses, from the
-- .dbg (net_row_tileN, net_col_tileN). NETROM=1 as attrs.lua.
local LAST = tonumber(os.getenv("LAST") or "4000")
if os.getenv("NETROM") then
  local own = held
  held = function(f, port)
    if f < 520 then return own(f, port) end
    local b = {}
    if port == 0 and ((f >= 650 and f < 653) or (f >= 680 and f < 683)) then b.down = true end
    if port == 0 and f >= 710 and f < 713 then b.a = true end
    if f < 800 then return b end
    return own(f - 300, port)
  end
  LAST = LAST + 300
  emu.addEventCallback(function()
    if frame == 900 and RACE ~= 0 then emu.write(0x0750, RACE, emu.memType.nesInternalRam) end
  end, emu.eventType.endFrame)
end
local log = assert(io.open(OUT .. "/chunks.csv", "w"))
log:write("frame,pc,chunk,y,map_at,map_byte,table\n")
local n, past = 0, 0
local function r(a) return emu.read(a, emu.memType.nesInternalRam) end
for a in string.gmatch(os.getenv("ENTRIES") or "", "%S+") do
  emu.addMemoryCallback(function()
    n = n + 1
    local s = emu.getState()
    local chunk = r(0x8C) | r(0x8D) << 8
    if chunk < 0x8000 then
      past = past + 1
      local map = r(0x8A) | r(0x8B) << 8
      log:write(string.format("%d,%04X,%04X,%d,%04X,%02X,%04X\n", frame, s["cpu.pc"], chunk, s["cpu.y"],
        map, emu.read(map + r(0x91), emu.memType.nesMemory), r(0x0448) | r(0x0449) << 8))
    end
  end, emu.callbackType.exec, tonumber(a))
end
count_frames(LAST, function()
  log:close()
  local c = assert(io.open(OUT .. "/chunks-count.txt", "w"))
  c:write(string.format("%d chunks, %d past the table\n", n, past))
  c:close()
end)
