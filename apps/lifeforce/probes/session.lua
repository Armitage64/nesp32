-- A session of Life Force between two Mesens, for tools/mesen_pair.py
-- (which gives SIDE, OUT, L, peek, frame, pad, shot, stop, at_stop):
--
--   tools/mesen_pair.py apps/lifeforce/build/lifeforce_net.nes \
--       apps/lifeforce/probes/session.lua --frames 6000 --out build/pair
--
-- After R.C. Pro-Am II's (apps/rcproam2/probes/session.lua). Each side
-- picks 2 PLAYERS on the title and Start, the menu; side 0 then HOST GAME
-- and Select (by address), side 1 JOIN GAME, Select and Start (the address
-- filled in is the host's: one computer). Each step waits for the screen
-- before it. From the session's first frame (s = 0) each side's player
-- fires (B and A by turns), weaves up and down and drifts forward and
-- back, by the frame, player 2 the mirror of player 1.
--
-- Written in each side's folder:
--   frames.csv  each frame of the session: MODE, the tick, whether this
--               frame's NMI was a tick, a stall or a lag, the delay and
--               the delay advised, the line's rate, its tries and misses,
--               and the line the status bar's split was made at (blank:
--               none in this frame)
--   ticks.csv   each tick's work: its number in the session (from 0), and
--               a sum of the game's RAM as it begins, less the bytes that
--               are each console's own (tests/netplay.py's NOT_GAME):
--               the two sides' are to be alike tick by tick
--   shot-S.png  every 300 frames of the session

-- SESSION_STAGE=N (0-5): the stage, and the Konami code's 30 lives each
-- ($07EF), put in while the game starts (MODE 3 and 4), before the stage
-- loads: the same on both sides by then, though not at the same tick, so
-- ticks.csv may differ for those few ticks.
local STAGE = tonumber(os.getenv("SESSION_STAGE") or "-1")
-- SESSION_POWER=1: both ships powered up as probes/frame.lua's
-- PROBE_POWER does it, by the tick's number in the session, at its work's
-- start: the same on both sides.
local POWER = os.getenv("SESSION_POWER") == "1"
local SCHEDULE = {2, 4, 5, 5, 5, 5, 1, 1}
local MODE = 0x18
local NMI_WORK, NMI_LAG, SPLIT = 0xE7B7, 0xE7D2, 0xE853
local SELF = {}
for _, r in ipairs({{0x07, 0x07}, {0x27, 0x27}, {0x50, 0x50}, {0xE0, 0xF0}, {0xF3, 0xF4},
                    {0xF7, 0xFB}, {0x100, 0x1FF}, {0x600, 0x6FF}}) do
  for a = r[1], r[2] do SELF[a] = true end
end
local MENU = SIDE == 0 and {"a", "select"} or {"down", "a", "select", "start"}

local stage, wait, step = "boot", 0, 1
local s = -1
local hold, held_name = 0, nil
local function press(name, n) hold, held_name = n, name end

local function driving(f, port)
  local b = {}
  if f % 4 < 2 then b.b = true else b.a = true end
  local k = (f // 60) % 4
  if k == 0 then b.up = true elseif k == 2 then b.down = true end
  if ((f // 150) % 2 == 0) == (port == 0) then b.right = true else b.left = true end
  return b
end

local csv = assert(io.open(OUT .. "/frames.csv", "w"))
csv:write("s,mode,tick,kind,delay,want,fast,rate_tries,rate_misses,split_line,splits,irq_line\n")
local ticks = assert(io.open(OUT .. "/ticks.csv", "w"))
ticks:write("n,sum\n")
at_stop(function() csv:close(); ticks:close() end)

local kind, split_line = "", ""
local splits, irq_line = 0, ""
local n = 0
emu.addMemoryCallback(function()
  if stage ~= "session" then return end
  kind = "tick"
  if POWER and peek(MODE) == 5 then
    local k = (n % 150) // 4
    if k < #SCHEDULE then
      emu.write(0x78, SCHEDULE[k + 1], emu.memType.nesInternalRam)
      emu.write(0x79, SCHEDULE[k + 1], emu.memType.nesInternalRam)
    end
  end
  local h = 0
  for a = 0, 0x7FF do
    if not SELF[a] then h = (h * 31 + emu.read(a, emu.memType.nesInternalRam)) % 1000000007 end
  end
  ticks:write(string.format("%d,%d\n", n, h))
  n = n + 1
end, emu.callbackType.exec, NMI_WORK)
emu.addMemoryCallback(function() if kind == "" then kind = "lag" end end,
  emu.callbackType.exec, NMI_LAG)
emu.addMemoryCallback(function()
  if kind == "" then kind = "stall" end
end, emu.callbackType.exec, L.net_stall_end)
local callers = {}
local function split_at()
  local st = emu.getState()
  split_line = tostring(st["ppu.scanline"])
  splits = splits + 1
  if splits == 2 then
    local sp = st["cpu.sp"]
    local t = {}
    for k = 1, 12 do t[#t + 1] = string.format("%02X", emu.read(0x100 + ((sp + k) & 0xFF), emu.memType.nesMemory)) end
    callers[#callers + 1] = table.concat(t, " ")
  end
end
at_stop(function()
  local f = io.open(OUT .. "/callers.txt", "w")
  f:write(table.concat(callers, "\n") .. "\n")
  f:close()
end)
if L.net_irq then                       -- the split's IRQ: the line it comes on
  emu.addMemoryCallback(function()
    irq_line = tostring(emu.getState()["ppu.scanline"])
  end, emu.callbackType.exec, L.net_irq)
end
emu.addMemoryCallback(split_at, emu.callbackType.exec, SPLIT)
if L.net_split then                     -- the IRQ's split (net/split.inc)
  emu.addMemoryCallback(split_at, emu.callbackType.exec, L.net_split)
end

emu.addEventCallback(function()
  if hold > 0 then
    pad = {[held_name] = true}
    hold = hold - 1
  elseif s >= 0 then
    pad = driving(s, SIDE)
  else
    pad = {}
  end

  if stage == "boot" then
    if frame == 170 then press("select", 3) end
    if frame == 200 then press("start", 3) end
    if frame > 210 and peek(L.net_menu) == 0x80 then
      stage, wait = "menu", 90 + SIDE * 60         -- the host first
    end
  elseif stage == "menu" then
    wait = wait - 1
    if wait <= 0 and hold == 0 and step <= #MENU then
      press(MENU[step], 3)
      step, wait = step + 1, 40
    end
    if peek(L.net_mode) ~= 0 then stage, s = "session", 0 end
  end
  if frame > 3000 and stage ~= "session" then
    print("no session by frame 3000: stage " .. stage)
    stop(3)
    return
  end
  if stage ~= "session" then return end
  if STAGE >= 0 and (peek(MODE) == 3 or peek(MODE) == 4) then
    emu.write(0x30, STAGE, emu.memType.nesInternalRam)
    emu.write(0x7EF, 1, emu.memType.nesInternalRam)
  end

  csv:write(string.format("%d,%d,%d,%s,%d,%d,%d,%d,%d,%s,%d,%s\n", s, peek(MODE), peek(L.net_tick),
    kind, peek(L.net_delay), peek(L.net_want), peek(L.nesp_fast), peek(L.net_rate_tries),
    peek(L.net_rate_misses), split_line, splits, irq_line))
  kind, split_line = "", ""
  splits, irq_line = 0, ""
  if s % 300 == 0 then shot(string.format("shot-%d.png", s)) end
  s = s + 1
end, emu.eventType.endFrame)
