-- A session of R.C. Pro-Am II between two Mesens, for tools/mesen_pair.py
-- (which gives SIDE, OUT, L, peek, frame, pad, shot, stop, at_stop):
--
--   tools/mesen_pair.py apps/rcproam2/build/rcproam2_net.nes \
--       apps/rcproam2/probes/session.lua --frames 5000 --out build/pair
--
-- Side 0 opens the menu and picks HOST GAME, Select (by address); side 1
-- JOIN GAME, Select and Start (the address filled in is the host's: one
-- computer). Each step waits for the screen before it, so the timing of
-- boot and menu does not matter. From the session's first frame (s = 0,
-- the initials screen comes up some 18 frames on):
--
--   SESSION_PLAY=initials (the default): player 1 taps Right every 20
--     frames on the initials screen, and nothing else: how soon the
--     screen takes the buttons and its letters move (the initials
--     screen's first seconds, 2026-12-05).
--   SESSION_PLAY=race: probes/common.lua's driving, its frame counted as
--     s + 500 (its initials screen): both players confirm, race 1, the
--     results and the shop, which comes at about s = 3,900.
--
-- Written in each side's folder:
--   frames.csv  each frame of the session: the NMI's mode, the tick,
--               stalls, lags, the delay, the line's rate and its tries,
--               player 1's and 2's place on the initials screen, the
--               letter's sprite tile, the buttons held
--   shop.txt    in the shop, as probes/shop.lua: each frame and the
--               writes that place its picture with their line and dot;
--               s-FRAME.png a screenshot of each (tools/shop_frames.py)
--   shot-S.png  every 15 frames for the session's first 600
--   race.csv    each race NMI ($83B2): the flags for a row and a column
--               of tiles, how many bytes of the playfield's colours on
--               screen are not the game's as the scroll is written (late
--               colours), and the line and dot the picture is turned on
--               at after the OAM DMA, which has to be before dot 280 of
--               line -1 (probes/attrs.lua has the same with no session)
--   trace-N.txt with SESSION_TRACE=1: every instruction (cycle, address)
--               from the shop's NMI to the first write of a picture's
--               part ($2006 = $10-$1F), three of them
-- The environment reaches both Mesens alike.

local PLAY = os.getenv("SESSION_PLAY") or "initials"
local TRACE = os.getenv("SESSION_TRACE") == "1"
local SHOP_FRAMES = tonumber(os.getenv("SHOP_FRAMES") or "600")
local MODE = 0x0755                    -- NMI_MODE_NUMBER
local TITLE, INITIALS, SHOP = 6, 3, 2
local MENU = SIDE == 0 and {"a", "select"} or {"down", "a", "select", "start"}


-- race.csv: see above.
local racelog = assert(io.open(OUT .. "/race.csv", "w"))
racelog:write("s,row,column,late,on_line,on_dot\n")
local race = nil
local s_now = -1
emu.addMemoryCallback(function()
  if emu.read(0x83B2, emu.memType.nesMemory) ~= 0xA9 or emu.read(0x83B3, emu.memType.nesMemory) ~= 0x04 then return end
  race = {row = peek(0x04DF), column = peek(0x04E0)}
end, emu.callbackType.exec, 0x83B2)
emu.addMemoryCallback(function()
  if race == nil or race.late then return end
  local n = 0
  for i = 0, 63 do
    if emu.read(0x3C0 + i, emu.memType.nesNametableRam) ~= peek(0x048F + i) then n = n + 1 end
  end
  race.late = n
end, emu.callbackType.write, 0x2005)
emu.addMemoryCallback(function()
  if race == nil or race.late == nil then return end
  local st = emu.getState()
  racelog:write(string.format("%d,%d,%d,%d,%d,%d\n", s_now, race.row, race.column, race.late,
    st["ppu.scanline"], st["ppu.cycle"]))
  race = nil
end, emu.callbackType.write, 0x2001)

local stage, wait, step = "boot", 0, 1
local s = -1                           -- the session's frame
local hold, held_name = 0, nil
local function press(name, n) hold, held_name = n, name end

-- probes/common.lua's buttons, by its frame, for this side's player.
local function driving(f, port)
  local b = {}
  if port == 0 then
    for _, at in ipairs({900, 1100}) do
      if f >= at and f < at + 3 then b.start = true end
    end
  elseif f >= 600 and f < 608 then
    b.start = true
  end
  if f >= 1500 then b.b = true end
  local k = (f // 90) % 4
  if f >= 1700 and k == 1 and f % 90 < 12 then b[port == 0 and "left" or "right"] = true end
  if f >= 1700 and k == 3 and f % 90 < 12 then b[port == 0 and "right" or "left"] = true end
  if f >= 4000 and f % 150 < 3 then b.start = true; b.b = nil end
  return b
end

local csv = assert(io.open(OUT .. "/frames.csv", "w"))
csv:write("s,mode,tick,stalls,lags,delay,want,fast,rate_tries,rate_misses,p1,p2,letter,held\n")
local shoplog = assert(io.open(OUT .. "/shop.txt", "w"))
at_stop(function() csv:close(); shoplog:close() end)

-- The shop's writes that place its picture, with their line and dot.
local inshop, shopframes = false, 0
local function where()
  local st = emu.getState()
  return st["ppu.scanline"], st["ppu.cycle"]
end
for _, r in ipairs({{0x2000, "2000"}, {0x2001, "2001"}, {0x2005, "2005"}, {0x2006, "2006"},
                    {0x5105, "5105"}, {0x512B, "512B"}, {0x5127, "5127"},
                    {0x5203, "5203"}, {0x5204, "5204"}}) do
  emu.addMemoryCallback(function(a, v)
    if inshop then
      local line, dot = where()
      shoplog:write(string.format("  %s=%02X @%d,%d\n", r[2], v, line, dot))
    end
  end, emu.callbackType.write, r[1])
end
emu.addEventCallback(function()
  if inshop then
    local line, dot = where()
    shoplog:write(string.format("  NMI @%d,%d\n", line, dot))
  end
end, emu.eventType.nmi)

-- SESSION_TRACE: the shop's NMI to its picture's part, instruction by
-- instruction.
if TRACE then
  local kept, tracing, buf, t0 = 0, false, nil, 0
  local cycles = emu.getCpuCycleCount
  emu.addEventCallback(function()
    if kept < 3 and peek(MODE) == SHOP then tracing, buf, t0 = true, {}, cycles() end
  end, emu.eventType.nmi)
  emu.addMemoryCallback(function(a)
    if tracing then buf[#buf + 1] = string.format("%d %04X", cycles() - t0, a) end
  end, emu.callbackType.exec, 0x0000, 0xFFFF)
  emu.addMemoryCallback(function(a, v)
    if not tracing then return end
    tracing = false
    if v >= 0x10 and v <= 0x1F then
      kept = kept + 1
      buf[#buf + 1] = string.format("%d 2006=%02X", cycles() - t0, v)
      local f = assert(io.open(OUT .. "/trace-" .. kept .. ".txt", "w"))
      f:write(table.concat(buf, "\n"), "\n")
      f:close()
    end
  end, emu.callbackType.write, 0x2006)
end

emu.addEventCallback(function()
  local mode = peek(MODE)
  local name = ""
  if hold > 0 then
    pad = {[held_name] = true}
    name = held_name
    hold = hold - 1
  elseif s >= 0 and PLAY == "race" then
    pad = driving(s + 500, SIDE)
    for k, _ in pairs(pad) do name = name .. k end
  else
    pad = {}
  end

  if stage == "boot" then
    if frame == 300 then press("start", 3) end     -- Rare's screens cut short
    if frame > 310 and mode == TITLE then stage, wait = "title", 60 end
  elseif stage == "title" then
    wait = wait - 1
    if wait == 0 then press("start", 3) end        -- the menu
    if wait < -10 and peek(L.net_menu) == 0x80 then
      stage, wait = "menu", 90 + SIDE * 60         -- the host first
    end
  elseif stage == "menu" then
    wait = wait - 1
    if wait <= 0 and hold == 0 and step <= #MENU then
      press(MENU[step], 3)
      step, wait = step + 1, 40
    end
    if (peek(L.net_session) & 0x80) ~= 0 and peek(L.net_mode) ~= 0 then
      stage, s = "session", 0
    end
  end
  if frame > 6000 and stage ~= "session" then
    print("no session by frame 6000: stage " .. stage)
    stop(3)
    return
  end
  if stage ~= "session" then return end

  if PLAY == "initials" and SIDE == 0 and mode == INITIALS and s > 0 and s % 20 == 0 then
    press("right", 3)
  end
  csv:write(string.format("%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%s\n", s, mode,
    peek(L.net_tick), peek(L.net_stalls), peek(L.net_lags), peek(L.net_delay), peek(L.net_want),
    peek(L.nesp_fast), peek(L.net_rate_tries), peek(L.net_rate_misses),
    peek(0x90), peek(0x91), peek(0x201), name))
  if s % 15 == 0 and s <= 600 then shot(string.format("shot-%d.png", s)) end
  -- The writes after "F n" are those of the frame after n's end.
  if mode == SHOP and shopframes < SHOP_FRAMES then
    inshop = true
    shopframes = shopframes + 1
    shoplog:write(string.format("F %d shop %d tick %d stalls %d lags %d\n", s, shopframes,
      peek(L.net_tick), peek(L.net_stalls), peek(L.net_lags)))
    shot(string.format("s-%05d.png", s))
  else
    if inshop then shoplog:write(string.format("F %d left the shop, mode %d\n", s, mode)) end
    inshop = false
  end
  s = s + 1
  s_now = s
end, emu.eventType.endFrame)
