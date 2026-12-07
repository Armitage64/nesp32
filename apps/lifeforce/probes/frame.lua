-- Life Force in Mesen with no window: a game for two, and where each NMI's
-- time goes. run.sh says how to run it.
--
-- Both controllers are answered here, by the tick (counted where the NMI
-- goes to read them, $EE2F), not by the frame: a build that lags more
-- still plays the same game, so two builds' lags can be compared. The
-- Konami code gives each player 30 lives; Select then picks 2 PLAYERS.
-- $30 (the stage, 0-5) is poked in before the stage loads.
--
-- Out, in PROBE_OUT: nmi.csv (an NMI a line: cycles from the NMI to the
-- controller read, to the end of the game's work, to the split, and a sum
-- of the game's RAM at the tick's start), apu.txt (the sample channel's
-- writes, if any), sound.txt (the RAM the sound engine writes), dumps.txt
-- (the RAM at each tick from PROBE_DUMP_FROM to PROBE_DUMP_TO) and
-- screenshots every PROBE_SHOT frames.

OUT = os.getenv("PROBE_OUT") or "."
LAST = tonumber(os.getenv("PROBE_LAST") or "6000")
SHOT = tonumber(os.getenv("PROBE_SHOT") or "1000")
STAGE = tonumber(os.getenv("PROBE_STAGE") or "-1")
DUMP_FROM = tonumber(os.getenv("PROBE_DUMP_FROM") or "")
DUMP_TO = tonumber(os.getenv("PROBE_DUMP_TO") or "")
frame = 1

local function ram(a) return emu.read(a, emu.memType.nesInternalRam) end

local BITS = {a = 0x01, b = 0x02, select = 0x04, start = 0x08,
              up = 0x10, down = 0x20, left = 0x40, right = 0x80}

-- The title by tick (player 1): the Konami code, Select, Start. The title
-- is up from about frame 150; its demo starts at about 290.
local T0 = 140
local title = {}
for i, k in ipairs({"up","up","down","down","left","right","left","right","b","a"}) do
  title[T0 + i * 8] = k
end
title[T0 + 100] = "select"
title[T0 + 130] = "start"
local PLAY = T0 + 300

-- Play: B and A on alternate ticks, up and down, forward and back; player
-- 2 the mirror. They die often and keep no power-ups.
function held(t, port)
  local b = {}
  if t < PLAY then
    if port == 0 then
      for s, k in pairs(title) do if t >= s and t < s + 3 then b[k] = true end end
    end
    return b
  end
  if t % 4 < 2 then b.b = true else b.a = true end
  local k = (t // 60) % 4
  if k == 0 then b.up = true elseif k == 2 then b.down = true end
  if ((t // 150) % 2 == 0) == (port == 0) then b.right = true else b.left = true end
  return b
end

local latch, shift, strobe = {0, 0}, {0, 0}, 0
emu.addMemoryCallback(function(a, v)
  if (v & 1) == 1 then strobe = 1
  elseif strobe == 1 then strobe = 0; shift[1] = latch[1]; shift[2] = latch[2] end
end, emu.callbackType.write, 0x4016)
local function answer(p)
  return function(a, v)
    local bit
    if strobe == 1 then bit = latch[p] & 1
    else bit = shift[p] & 1; shift[p] = (shift[p] >> 1) | 0x80000000 end
    return (v & 0xFC) | bit
  end
end
emu.addMemoryCallback(answer(1), emu.callbackType.read, 0x4016)
emu.addMemoryCallback(answer(2), emu.callbackType.read, 0x4017)
local ticks = 0
emu.addMemoryCallback(function()
  ticks = ticks + 1
  for p = 1, 2 do
    local b = 0
    for k, _ in pairs(held(ticks, p - 1)) do b = b | BITS[k] end
    latch[p] = b
  end
end, emu.callbackType.exec, 0xEE2F)

function save(path, data)
  local f = assert(io.open(OUT .. "/" .. path, "wb"))
  f:write(data)
  f:close()
end

-- Each NMI: cycles from its start to points in the handler ($E76B).
local log, dumps = {}, {}
local nmi_cyc, rec = 0, nil
local function mark(addr, name)
  emu.addMemoryCallback(function()
    if rec then
      rec[name] = emu.getCpuCycleCount() - nmi_cyc
      rec[name .. "_sl"] = emu.getState()["ppu.scanline"]
    end
  end, emu.callbackType.exec, addr)
end
emu.addMemoryCallback(function()
  if rec then table.insert(log, rec) end
  nmi_cyc = emu.getCpuCycleCount()
  rec = {frame = frame, stage = ram(0x30), mode = ram(0x18), twop = ram(0x1D)}
end, emu.callbackType.exec, 0xE76B)
mark(0xE7B4, "pad")      -- the controller read: where the exchange would go
mark(0xE7BD, "work")     -- the game's work done
mark(0xE849, "split")    -- the split at sprite 0 begins
mark(0xE7CC, "done")     -- the handler's end
mark(0xE7D2, "lag")      -- the lag frame's path

-- The game's RAM at each tick's start, less the stack, the sound engine's
-- ($E0-$FF, $0600-$06FF), the main loop's stir ($2D) and the split's
-- budget ($50): the same game on two builds has the same sums.
local tick = 0
emu.addMemoryCallback(function()
  if not rec then return end
  local h = 0
  for a = 0x0000, 0x05FF do
    if (a < 0xE0 and a ~= 0x50 and a ~= 0x2D) or a >= 0x200 then
      h = (h * 31 + ram(a)) % 1000000007
    end
  end
  rec.sum = h
  tick = tick + 1
  if DUMP_FROM and tick >= DUMP_FROM and tick <= DUMP_TO then
    local t = {}
    for a = 0, 0x7FF do t[#t + 1] = string.format("%02x", ram(a)) end
    table.insert(dumps, string.format("%d %d %s", tick, frame, table.concat(t)))
  end
end, emu.callbackType.exec, 0xE7B4)

-- The RAM the sound engine writes (bank 3's $8001, from the NMI's two calls).
local insound, soundw = false, {}
for _, a in ipairs({0xE7B1, 0xE7F5}) do
  emu.addMemoryCallback(function() insound = true end, emu.callbackType.exec, a)
end
for _, a in ipairs({0xE7B4, 0xE7F8}) do
  emu.addMemoryCallback(function() insound = false end, emu.callbackType.exec, a)
end
emu.addMemoryCallback(function(a, v)
  if insound and (a < 0x100 or a >= 0x200) then soundw[a] = true end
end, emu.callbackType.write, 0x0000, 0x07FF)
local function ranges(set)
  local t, a = {}, 0
  while a < 0x800 do
    if set[a] then
      local b = a
      while set[b + 1] do b = b + 1 end
      t[#t + 1] = string.format("%03X-%03X", a, b)
      a = b + 1
    else a = a + 1 end
  end
  return table.concat(t, " ")
end

-- The sample channel: any write to $4010-$4013, or $4015 with bit 4.
local apu = {}
emu.addMemoryCallback(function(a, v)
  table.insert(apu, string.format("%d %04X %02X", frame, a, v))
end, emu.callbackType.write, 0x4010, 0x4013)
emu.addMemoryCallback(function(a, v)
  if (v & 0x10) ~= 0 then table.insert(apu, string.format("%d 4015 %02X", frame, v)) end
end, emu.callbackType.write, 0x4015)

emu.addEventCallback(function()
  if STAGE >= 0 and ram(0x18) ~= 5 and frame > T0 + 131 and frame < PLAY then
    emu.write(0x30, STAGE, emu.memType.nesInternalRam)
  end
  if frame % SHOT == 0 then save("shot-" .. frame .. ".png", emu.takeScreenshot()) end
  if frame >= LAST then
    local keys = {"frame","stage","mode","twop","pad","pad_sl","work","work_sl",
                  "split","split_sl","done","done_sl","lag","sum"}
    local lines = {table.concat(keys, ",")}
    for _, r in ipairs(log) do
      local t = {}
      for _, k in ipairs(keys) do t[#t + 1] = tostring(r[k] or "") end
      lines[#lines + 1] = table.concat(t, ",")
    end
    save("nmi.csv", table.concat(lines, "\n") .. "\n")
    save("apu.txt", table.concat(apu, "\n") .. "\n")
    save("dumps.txt", table.concat(dumps, "\n") .. "\n")
    save("sound.txt", ranges(soundw) .. "\n")
    emu.stop(0)
  end
  frame = frame + 1
end, emu.eventType.endFrame)
