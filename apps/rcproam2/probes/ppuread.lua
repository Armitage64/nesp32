-- Reads of the PPU's registers at their mirrors ($2008-$3FFF), which no
-- code means to make: the row's builder reading past a track's map lands
-- there (README.md, "To do", the tiles read from the PPU). In ppuread.csv
-- each read: the frame, the code (pc), the address, the value the CPU got,
-- the PPU's line and dot, and the race ($0750). NETROM=1 as attrs.lua.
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
local log = assert(io.open(OUT .. "/ppuread.csv", "w"))
log:write("frame,pc,addr,value,line,dot,race\n")
emu.addMemoryCallback(function(a, v)
  local s = emu.getState()
  log:write(string.format("%d,%04X,%04X,%02X,%d,%d,%d\n", frame, s["cpu.pc"], a, v,
    s["ppu.scanline"], s["ppu.cycle"], emu.read(0x0750, emu.memType.nesInternalRam)))
end, emu.callbackType.read, 0x2008, 0x3FFF)
count_frames(LAST, function() log:close() end)
