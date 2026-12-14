-- Where a session's race loses its frames, measured in Mesen on the
-- netplay ROM, as a player plays it: run in a Script Window of its own
-- beside nesp32.lua (which is the link). `make measure` writes it, with the
-- ROM's addresses, to build/rcproam2_measure.lua (tools/measure.py puts the
-- table L before this).
--
-- For each race NMI: its cycles, from the NMI to the write that turns the
-- NMI on again at its end (NMI_TAIL: a frame is 29,780); how many frames
-- after it had no NMI; whether it caught up (an exchange before the
-- decision, net_decide_catch), stalled, or left its exchange out; where the
-- track was ($04D2-$04D5); and how many sprites were on the screen (the
-- other cars, the track's objects).
--
-- Written as it goes to measure-<time>.csv in this script's data folder
-- (the log says where), one line an NMI; and to the log and
-- measure-<time>.txt beside it, at each race's end and every 10 seconds,
-- the race's sum: its frames, the NMIs, those that ran long (into the next
-- frame: the frames after them with no NMI are the dropped ones; an NMI
-- left off by a pause is not counted), stalls, catch-ups and exchanges
-- left out. With MEASURE_LOCAL true, a local game's races too (no
-- session).

local MEASURE_LOCAL = false

local FRAME = 29780
local OVERRUN = FRAME - 300   -- an NMI this long ends past the next vblank
local MODE, RACE = 0x0755, 0x0750
local SCROLL = 0x04D2
local OAM = 0x0200
local RACE_MODE = 0

local CPU = emu.memType.nesMemory or emu.memType.cpu
local RAM = emu.memType.nesInternalRam or emu.memType.cpu

local cycles
if emu.getCpuCycleCount then
  cycles = emu.getCpuCycleCount
else
  cycles = function() return emu.getState()["cpu.cycleCount"] end
end

local function peek(address)
  if address < 0x0800 then return emu.read(address, RAM) end
  return emu.read(address, CPU)
end

local function inRace()
  if peek(MODE) ~= RACE_MODE then return false end
  return MEASURE_LOCAL or (peek(L.net_session) & 0x80) ~= 0
end

local folder = emu.getScriptDataFolder and emu.getScriptDataFolder() or "."
local path = folder .. "/measure-" .. os.date("%Y%m%d-%H%M%S") .. ".csv"
local out = io.open(path, "w")
if out == nil then
  emu.log("MEASURE: cannot write " .. path)
else
  out:write("race,frame,cycles,dropped_after,catch_up,stall,left_out,across,down,sprites,"
            .. "nmi_line,black_top,split_line,split_dot,split_by_irq,sprite0_y,"
            .. "irq_armed,on_line,on_dot,irqs\n")
  emu.log("MEASURE: writing " .. path)
end

local frame = 0
local nmi = nil              -- the NMI under way, or the last
local open = false           -- its end not seen yet
local stalls, skips = 0, 0
local sum = nil

local function newSum(race)
  return {race = race, frames = 0, nmis = 0, long = 0, dropped = 0, stalls = 0,
          catches = 0, skips = 0, over = {}}
end

local sums = io.open((path:gsub("%.csv$", ".txt")), "w")

local function report(s, why)
  if s == nil or s.nmis == 0 then return end
  local line = string.format(
    "MEASURE race %d %s: %d frames, %d NMIs, %d long, %d dropped (%.1f in 100), " ..
    "%d stalls, %d catch-ups, %d left out; long NMIs by thousands over the frame: %s",
    s.race + 1, why, s.frames, s.nmis, s.long, s.dropped, 100 * s.dropped / math.max(s.frames, 1),
    s.stalls, s.catches, s.skips, table.concat(s.over, " "))
  emu.log(line)
  if sums then
    sums:write(line, "\n")
    sums:flush()
  end
end

-- An NMI done with, once the next has come: frames after it with no NMI
-- count as dropped only if it ran past the frame (a pause, or the race's
-- screen turned off, leaves the NMI off with no NMI running long).
local function finish(rec)
  if rec == nil then return end
  local length = rec.length or -1
  if rec.dropped > 0 and length < OVERRUN then
    rec.dropped = 0
  end
  if rec.dropped > 0 and sum ~= nil and sum.race == rec.race then
    sum.long = sum.long + 1
    sum.dropped = sum.dropped + rec.dropped
    sum.over[#sum.over + 1] = tostring(math.floor((length - FRAME) / 1000))
  end
  if out == nil then return end
  out:write(string.format("%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%s\n",
                          rec.race + 1, rec.frame, length, rec.dropped, rec.catch and 1 or 0,
                          rec.stall and 1 or 0, rec.skip and 1 or 0, rec.across, rec.down,
                          rec.sprites, rec.line or -1, rec.top or -1, rec.split_line or -1,
                          rec.split_dot or -1, rec.split_irq and 1 or 0, rec.s0y or -1,
                          rec.armed or -1, rec.on_line or -1, rec.on_dot or -1,
                          table.concat(rec.irqs or {}, " ")))
end

-- The PPU's line now: 241 as a vblank's NMI comes on time; later, the NMI
-- was turned on again within the vblank (the frame before ran into it).
local function scanline()
  local state = emu.getState()
  return state["ppu.scanline"] or -1
end

-- Rows at the top of the picture just drawn that are black all across
-- (x 8 to 255): the picture turned on late (the black bar above the
-- status bar; 9 in the original's race).
local function blackTop()
  local buffer = emu.getScreenBuffer()
  local black = 0
  for y = 0, 40 do
    for x = 8, 255 do
      if (buffer[y * 256 + x + 1] & 0xFFFFFF) ~= 0 then return black end
    end
    black = black + 1
  end
  return black
end

local function sprites()
  local count = 0
  for n = 0, 63 do
    if peek(OAM + 4 * n) < 0xEF then count = count + 1 end
  end
  return count
end

-- The NMI's end: the counters it moved.
local function ended()
  if nmi == nil or not open then return end
  open = false
  nmi.length = cycles() - nmi.start
  local s, k = peek(L.net_stalls), peek(L.net_skips)
  nmi.stall = s ~= stalls
  nmi.skip = k ~= skips
  stalls, skips = s, k
  if sum then
    if nmi.stall then sum.stalls = sum.stalls + 1 end
    if nmi.skip then sum.skips = sum.skips + 1 end
  end
end

emu.addEventCallback(function()
  if nmi ~= nil then
    ended()
    finish(nmi)
  end
  if not inRace() then
    if sum then report(sum, "over"); sum = nil end
    nmi = nil
    return
  end
  local race = peek(RACE)
  if sum == nil or sum.race ~= race then
    report(sum, "over")
    sum = newSum(race)
    stalls, skips = peek(L.net_stalls), peek(L.net_skips)
  end
  sum.nmis = sum.nmis + 1
  nmi = {race = race, frame = frame, start = cycles(), dropped = 0, catch = false,
         line = scanline(), s0y = peek(0x0200), armed = peek(L.net_irq_at),
         across = peek(SCROLL) | peek(SCROLL + 1) << 8,
         down = peek(SCROLL + 2) | peek(SCROLL + 3) << 8, sprites = sprites()}
  open = true
end, emu.eventType.nmi)

-- The split: the first write of the playfield's screen (NT_A, 0) to the
-- MMC5's $5105 after the NMI, in the picture: its line and dot, and
-- whether the split's IRQ made it (its handler is in the PRG RAM, $7000-
-- $72FF) or the NMI (net_split, after its wait for sprite 0's hit).
emu.addMemoryCallback(function(address, value)
  if value ~= 0 or nmi == nil or nmi.split_line ~= nil then return end
  local state = emu.getState()
  local line = state["ppu.scanline"] or -1
  if line < 0 or line > 239 then return end
  nmi.split_line = line
  nmi.split_dot = state["ppu.cycle"] or -1
  local pc = state["cpu.pc"] or 0
  nmi.split_irq = pc >= 0x7000 and pc < 0x7300
end, emu.callbackType.write, 0x5105)

-- The split's IRQ: each IRQ's line:dot in the NMI's frame (net_irq, the
-- PRG RAM's $7000); and the picture turned on (PPUMASK with it shown):
-- its line and dot. The MMC5 counts the lines from a frame's first drawn
-- one: a picture on late, past the pre-render line, may leave it no count.
emu.addMemoryCallback(function()
  if nmi == nil then return end
  local state = emu.getState()
  nmi.irqs = nmi.irqs or {}
  nmi.irqs[#nmi.irqs + 1] = (state["ppu.scanline"] or -1) .. ":" .. (state["ppu.cycle"] or -1)
end, emu.callbackType.exec, L.net_irq)
emu.addMemoryCallback(function(address, value)
  if nmi == nil or nmi.on_line ~= nil or (value & 0x18) == 0 then return end
  local state = emu.getState()
  nmi.on_line = state["ppu.scanline"] or -1
  nmi.on_dot = state["ppu.cycle"] or -1
end, emu.callbackType.write, 0x2001)

-- The NMI on again (NMI_TAIL's write of $90): this NMI's end.
emu.addMemoryCallback(function(address, value)
  if (value & 0x80) ~= 0 then ended() end
end, emu.callbackType.write, 0x2000)

emu.addMemoryCallback(function()
  if nmi ~= nil and open then
    nmi.catch = true
    if sum then sum.catches = sum.catches + 1 end
  end
end, emu.callbackType.exec, L.net_decide_catch)

local SHOTS = 20
local SHOTS_FROM = 600              -- frames into a race
local shots = {odd = 0, even = 0}
local lastNmiFrame = nil
local lastLog = 0
emu.addEventCallback(function()
  frame = frame + 1
  if nmi ~= nil and nmi.top == nil and nmi.frame == frame - 1 then
    nmi.top = blackTop()
    -- A picture of the first frames whose top has not the original's 9 black
    -- rows (more: the black bar grown; fewer: something drawn over it), past
    -- the race's start (its lights reach into the black), and of a few that
    -- have 9.
    local odd = nmi.top ~= 9
    local started = sum ~= nil and sum.frames > SHOTS_FROM
    if started and ((odd and shots.odd < SHOTS)
                    or (nmi.top == 9 and shots.even < 4 and frame % 300 == 0)) then
      local kind = odd and "odd" or "even"
      shots[kind] = shots[kind] + 1
      local png = emu.takeScreenshot()
      local f = io.open(string.format("%s-f%d-top%d.png", path:gsub("%.csv$", ""), frame, nmi.top), "wb")
      if f then f:write(png); f:close() end
    end
  end
  if sum == nil or nmi == nil then
    if frame - lastLog >= 600 then
      lastLog = frame
      emu.log(string.format("MEASURE: not in a session's race: mode %02X, session %02X",
                            peek(MODE), peek(L.net_session)))
    end
    return
  end
  sum.frames = sum.frames + 1
  -- A frame whose NMI did not come (finish decides whether the last ran
  -- into it).
  if nmi.frame < frame - 1 then
    nmi.dropped = nmi.dropped + 1
  end
  if frame - lastLog >= 600 then
    lastLog = frame
    report(sum, "so far")
    if out then out:flush() end
  end
end, emu.eventType.endFrame)

emu.addEventCallback(function()
  if nmi then finish(nmi) end
  report(sum, "when the script ended")
  if out then out:close() end
  if sums then sums:close() end
end, emu.eventType.scriptEnded)
