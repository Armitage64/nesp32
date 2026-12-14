-- What every probe of R.C. Pro-Am II has: two players' buttons by the
-- frame, controller 2 answered here, the AxROM bank, and the race poked in.
-- Loaded by each probe; run.sh says how.
--
-- Controller 2 is answered at $4017 here: a Mesen set up for nesp32.lua
-- has port 2 = None, and emu.setInput(b, 1) does not reach it then.
-- Player 2 joins by holding Start on the initials screen; a new Start
-- press there confirms its initials. B is the gas.

OUT = os.getenv("PROBE_OUT") or "."
RACE = tonumber(os.getenv("PROBE_RACE") or "0")   -- $0750: 0-39
frame = 1

local BITS = {a = 0x01, b = 0x02, select = 0x04, start = 0x08,
              up = 0x10, down = 0x20, left = 0x40, right = 0x80}

-- Power-on to a race for two at about frame 1400; gas from 1500, a little
-- steering so the cars go round; Start every 150 frames from 4000 for the
-- screens after a race (it pauses a race too).
function held(f, port)
  local b = {}
  local starts = port == 0 and {300, 500, 900, 1100} or {}
  for _, s in ipairs(starts) do
    if f >= s and f < s + 3 then b.start = true end
  end
  if port == 1 and ((f >= 560 and f < 568) or (f >= 600 and f < 608)) then b.start = true end
  if f >= 1500 then b.b = true end
  local k = (f // 90) % 4
  if f >= 1700 and k == 1 and f % 90 < 12 then b[port == 0 and "left" or "right"] = true end
  if f >= 1700 and k == 3 and f % 90 < 12 then b[port == 0 and "right" or "left"] = true end
  if f >= 4000 and f % 150 < 3 then b.start = true; b.b = nil end
  return b
end

local p2latch, p2shift, strobe = 0, 0, 0
emu.addMemoryCallback(function(a, v)
  if (v & 1) == 1 then strobe = 1
  elseif strobe == 1 then strobe = 0; p2shift = p2latch end
end, emu.callbackType.write, 0x4016)
emu.addMemoryCallback(function(a, v)
  local bit
  if strobe == 1 then bit = p2latch & 1
  else bit = p2shift & 1; p2shift = (p2shift >> 1) | 0x80000000 end
  return (v & 0xFE) | bit
end, emu.callbackType.read, 0x4017)
emu.addEventCallback(function()
  emu.setInput(held(frame, 0), 0)
  local p2 = 0
  for k, _ in pairs(held(frame, 1)) do p2 = p2 | BITS[k] end
  p2latch = p2
end, emu.eventType.inputPolled)

-- AxROM: any write to $8000-$FFFF picks the 32 KB bank. There is no fixed
-- bank: an exec callback at an address fires in all eight, so check `bank`.
bank = 0
emu.addMemoryCallback(function(a, v) bank = v & 7 end, emu.callbackType.write, 0x8000, 0xFFFF)

-- The byte of PRG ROM at a CPU address, in the bank mapped now.
function prg(a)
  return emu.read(bank * 0x8000 + (a - 0x8000), emu.memType.nesPrgRom)
end

function save(path, data)
  local f = assert(io.open(OUT .. "/" .. path, "wb"))
  f:write(data)
  f:close()
end

-- The race, poked in during the initials screen, before the track loads.
emu.addEventCallback(function()
  if frame == 600 and RACE ~= 0 then emu.write(0x0750, RACE, emu.memType.nesInternalRam) end
end, emu.eventType.endFrame)

-- Each probe's own endFrame callback goes first; this one counts frames.
function count_frames(last, done)
  emu.addEventCallback(function()
    if frame % 500 == 0 then save("shot-" .. frame .. ".png", emu.takeScreenshot()) end
    if frame >= last then
      if done then done() end
      emu.stop(0)
    end
    frame = frame + 1
  end, emu.eventType.endFrame)
end
