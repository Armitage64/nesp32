-- The netplay ROM only: where in the picture the race's split to the
-- playfield comes, net_split's line and dot (SPLIT, its address in the
-- .dbg), after where the NMI turned the picture on, in split.csv. Line 8 or
-- 9 is under the status bar; in the vblank (241-260), the status bar's
-- lines show the playfield. NETROM=1 ROM=build/rcproam2_net.nes.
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
local log = assert(io.open(OUT .. "/split.csv", "w"))
log:write("frame,on_line,on_dot,split_line,split_dot\n")
local on = nil
emu.addMemoryCallback(function(a, v)
  local s = emu.getState()
  if v ~= 0 and (v & 0x18) ~= 0 then on = {s["ppu.scanline"], s["ppu.cycle"]} end
end, emu.callbackType.write, 0x2001)
-- net_split (SPLIT, its address in the netplay ROM's .dbg), as it runs.
local SPLIT = tonumber(os.getenv("SPLIT") or "0xFE93")
emu.addMemoryCallback(function()
  if on == nil then return end
  local s = emu.getState()
  log:write(string.format("%d,%d,%d,%d,%d\n", frame, on[1], on[2], s["ppu.scanline"], s["ppu.cycle"]))
  on = nil
end, emu.callbackType.exec, SPLIT)
count_frames(LAST, function() log:close() end)
