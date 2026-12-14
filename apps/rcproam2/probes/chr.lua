-- Every write to the pattern tables (CHR RAM): in chr.csv the frame, the
-- code that made it (pc), the PPU's address, $0440 (the car whose picture
-- the race's NMI writes) and $0443; once a frame for each page of code and
-- 128 bytes of tiles. The cars' tiles are $0000-$01FF: the netplay ROM
-- skips a picture they have (net/fast.inc, net_car_tiles), so anything
-- else writing there has to forget it. NETROM=1 as probes/attrs.lua.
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
local log = assert(io.open(OUT .. "/chr.csv", "w"))
log:write("frame,pc,addr,slot,mode0443,mask\n")
local seen = {}
emu.addMemoryCallback(function()
  local s = emu.getState()
  local v = s["ppu.videoRamAddr"] & 0x3FFF
  if v >= 0x2000 then return end
  local pc = s["cpu.pc"]
  local key = frame .. ":" .. string.format("%04X", pc & 0xFF00) .. ":" .. string.format("%03X", v & 0xF80)
  if seen[key] then return end
  seen[key] = true
  log:write(string.format("%d,%04X,%04X,%d,%d,%02X\n", frame, pc, v,
    emu.read(0x0440, emu.memType.nesInternalRam), emu.read(0x0443, emu.memType.nesInternalRam),
    s["ppu.mask"] or 0))
end, emu.callbackType.write, 0x2007)
count_frames(LAST, function() log:close() end)
