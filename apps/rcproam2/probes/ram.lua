-- Which of the console's 2 KB the game leaves alone, from power-on to
-- PROBE_TO (12000: title, initials, a race for two, the shop, two more
-- races). For each address, from frame 120 (after the reset's clear):
--
--   read     whether the game reads it at all
--   written  whether it writes it
--   live     how often its next access after an exchange point is a read:
--            0 means the session may use it while it exchanges and leave
--            anything in it
--
-- The exchange points are where each NMI mode's controller read returns,
-- and in the race the status bar's split ($840F) instead: in bank 0 only.
-- Also the lowest stack pointer seen at them, and anywhere.
--
-- Mesen counts the dummy read of an indexed store (STA abs,X and the like)
-- as a read: those are left out by the opcode before the reported PC, which
-- is the next instruction's.

local LAST = tonumber(os.getenv("PROBE_TO") or "12000")
local POINTS = {0x8052, 0x840f, 0x8e95, 0xd363, 0xd383, 0xd3a0, 0xd414, 0xd46f, 0xd5ea}

local cp = 0
local seen, live, why, R, W = {}, {}, {}, {}, {}
local spmin, spmin_at = {}, 256

for _, p in ipairs(POINTS) do
  emu.addMemoryCallback(function(a)
    if frame > 120 and bank == 0 then
      cp = cp + 1
      local sp = emu.getState()["cpu.sp"]
      if sp < (spmin[a] or 256) then spmin[a] = sp end
    end
  end, emu.callbackType.exec, p)
end

local STORES3 = {[0x9D] = true, [0x99] = true, [0x9E] = true}
local STORES2 = {[0x91] = true, [0x95] = true, [0x96] = true, [0x94] = true}

emu.addMemoryCallback(function(a, v)
  if frame <= 120 then return end
  if (seen[a] or -1) < cp then
    local pc = emu.getState()["cpu.pc"]
    local o3 = pc >= 0x8003 and prg(pc - 3) or 0
    local o2 = pc >= 0x8002 and prg(pc - 2) or 0
    if STORES3[o3] or STORES2[o2] then return end     -- a dummy read
    live[a] = (live[a] or 0) + 1
    why[a] = why[a] or string.format("%d:%04x f%d", bank, pc, frame)
  end
  seen[a] = cp
  R[a] = true
end, emu.callbackType.read, 0x0000, 0x07FF)

emu.addMemoryCallback(function(a, v)
  if frame <= 120 then return end
  seen[a] = cp
  W[a] = true
  if a >= 0x100 and a <= 0x1FF then
    local sp = emu.getState()["cpu.sp"]
    if sp < spmin_at then spmin_at = sp end
  end
end, emu.callbackType.write, 0x0000, 0x07FF)

local function report()
  local f = assert(io.open(OUT .. "/ram.txt", "w"))
  f:write(string.format("race %d, frames 120-%d. address read written live first-live-reader\n", RACE, LAST))
  for a = 0, 0x7FF do
    f:write(string.format("%03x %s %s %d %s\n", a, R[a] and "r" or "-", W[a] and "w" or "-",
      live[a] or 0, why[a] or ""))
  end
  f:write(string.format("\nlowest SP at a write to page 1: %02x\n", spmin_at))
  for _, p in ipairs(POINTS) do
    if spmin[p] then f:write(string.format("lowest SP at %04x: %02x\n", p, spmin[p])) end
  end
  f:close()
end

count_frames(LAST, report)
