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
-- screenshots every PROBE_SHOT frames. nmi.csv also has each tick's wait
-- for sprite 0 as the budget runs out ("wait") and looks at it ("polls").
-- And with:
--   PROBE_SPLIT=1      the writes to the PPU in lines 150-239, by line and
--                      dot (split.txt); PROBE_EXEC=ADDR there too;
--                      PROBE_SPLIT_FROM/_TO other lines (-1 to 261),
--                      PROBE_SPLIT_REG/_REG_TO (hex) those registers alone,
--                      PROBE_SPLIT_PC=LO-HI (hex) the writes from there;
--                      PROBE_STATUS=1 the reads of PPUSTATUS from line 240
--                      (or PROBE_STATUS_FROM) to 241's dot 9: one on the
--                      dot the vblank begins takes the frame's NMI away
--   PROBE_IRQ=IN,OUT   the cycles a tick from IN to OUT ("irq", "irq_sl")
--   PROBE_COUNTER=IRQ  the MMC3's counter at the NMI, the work, the IRQ and
--                      each write to PPUADDR or PPUDATA (counter.txt);
--                      PROBE_COUNTER_PPU=1 the writes to PPUCTRL, PPUADDR
--                      and PPUDATA alone, for whole runs
--   PROBE_LIVES=FRAME  both players' lives to 0 at that frame
--   PROBE_CONTINUE=1   Start now and then with both players' lives gone
--   PROBE_SKIP=N       Start, then Select, every N ticks of play (the
--                      debug build's skip to the next stage)
--   PROBE_PEEK=ADDR    a byte at each tick's read ("peek")
--   PROBE_PROFILE_FROM, PROBE_PROFILE_TO: the ticks PROBE_PROFILE counts

OUT = os.getenv("PROBE_OUT") or "."
LAST = tonumber(os.getenv("PROBE_LAST") or "6000")
SHOT = tonumber(os.getenv("PROBE_SHOT") or "1000")
SHOTS = {}                              -- PROBE_SHOTS=F1,F2,...: those frames' too
for f in string.gmatch(os.getenv("PROBE_SHOTS") or "", "%d+") do SHOTS[tonumber(f)] = true end
STAGE = tonumber(os.getenv("PROBE_STAGE") or "-1")
DUMP_FROM = tonumber(os.getenv("PROBE_DUMP_FROM") or "")
DUMP_TO = tonumber(os.getenv("PROBE_DUMP_TO") or "")
frame = 1

local function ram(a) return emu.read(a, emu.memType.nesInternalRam) end

local BITS = {a = 0x01, b = 0x02, select = 0x04, start = 0x08,
              up = 0x10, down = 0x20, left = 0x40, right = 0x80}

-- The title by tick (player 1): the Konami code, Select, Start. The title
-- is up from about frame 150; its demo starts at about 290.
-- PROBE_PLAYERS (1 or 2, default 2), PROBE_KONAMI (0 for none),
-- PROBE_PAUSE (1: player 1 pauses for a second every 1500 ticks),
-- PROBE_IDLE (1: press nothing at all: the title and its demo).
local PLAYERS = tonumber(os.getenv("PROBE_PLAYERS") or "2")
local KONAMI = os.getenv("PROBE_KONAMI") ~= "0"
local PAUSE = os.getenv("PROBE_PAUSE") == "1"
local IDLE = os.getenv("PROBE_IDLE") == "1"
local CONTINUE = os.getenv("PROBE_CONTINUE") == "1"
local SKIP = tonumber(os.getenv("PROBE_SKIP") or "")
local T0 = 140
local title = {}
if KONAMI then
  for i, k in ipairs({"up","up","down","down","left","right","left","right","b","a"}) do
    title[T0 + i * 8] = k
  end
end
-- With no presses the demo starts some 240 ticks from power-on; a press
-- on the title puts it off.
local t1 = KONAMI and T0 + 100 or T0 + 20
if PLAYERS == 2 then title[t1] = "select" end
title[t1 + 30] = "start"
local PLAY = T0 + 300

-- Play: B and A on alternate ticks, up and down, forward and back; player
-- 2 the mirror. They die often and keep no power-ups. After a game over,
-- Start now and then for the screens after it.
function held(t, port)
  local b = {}
  if IDLE or (PLAYERS == 1 and port == 1) then return b end
  if t < PLAY then
    if port == 0 then
      for s, k in pairs(title) do if t >= s and t < s + 3 then b[k] = true end end
    end
    return b
  end
  if port == 0 and ((PAUSE and t % 1500 < 3) or (PAUSE and t % 1500 >= 60 and t % 1500 < 63)) then
    b.start = true
    return b
  end
  if port == 0 and t % 400 < 3 and ram(0x18) ~= 5 then b.start = true; return b end
  -- PROBE_SKIP=N: every N ticks of play, Start, then Select in the pause:
  -- the debug build's skip to the next stage (make debug).
  if SKIP and port == 0 and ram(0x18) == 5 then
    local k = t % SKIP
    if k < 3 then b.start = true; return b end
    if k >= 20 and k < 23 then b.select = true; return b end
  end
  -- PROBE_CONTINUE=1: Start now and then once both players' lives are gone
  -- (the CONTINUE screen's, or the pause in a last life's play).
  if CONTINUE and port == 0 and t % 200 < 3 and ram(0x34) == 0 and ram(0x35) == 0 then
    b.start = true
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
-- PROBE_POWER=1: both ships powered up, as fully as they can be: before
-- each A press of play (every 4 ticks) the power meter ($78, $79) is put
-- at missile, laser, option four times and speed twice, so the press takes
-- each in turn; and again every 150 ticks, as deaths take them away.
local POWER = os.getenv("PROBE_POWER") == "1"
local SCHEDULE = {2, 4, 5, 5, 5, 5, 1, 1}
local ticks = 0
emu.addMemoryCallback(function()
  ticks = ticks + 1
  if POWER and ticks >= PLAY then
    local k = ((ticks - PLAY) % 150) // 4
    if k < #SCHEDULE then
      emu.write(0x78, SCHEDULE[k + 1], emu.memType.nesInternalRam)
      emu.write(0x79, SCHEDULE[k + 1], emu.memType.nesInternalRam)
    end
  end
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
-- PROBE_PEEK=ADDR (hex): the byte at ADDR (PRG RAM too) at each tick's
-- controller read, in "peek".
local peek_at = tonumber(os.getenv("PROBE_PEEK") or "", 16)
if peek_at then
  emu.addMemoryCallback(function()
    if rec then rec.peek = emu.read(peek_at, emu.memType.nesMemory) end
  end, emu.callbackType.exec, 0xE7B4)
end
mark(0xE7B4, "pad")      -- the controller read: where the exchange would go
mark(0xE7BD, "work")     -- the game's work done
mark(0xE849, "split")    -- the split at sprite 0 begins
mark(0xE7CC, "done")     -- the handler's end
mark(0xE7D2, "lag")      -- the lag frame's path

-- The work's wait for sprite 0, when its budget runs out before the hit
-- (SPLIT_WAIT from the work, to the split): cycles a tick, in "wait"; and
-- SPLIT_IF_HIT_2's calls from the work, in "polls".
local wait_from
emu.addMemoryCallback(function()
  if rec and not rec.work then wait_from = emu.getCpuCycleCount() end
end, emu.callbackType.exec, 0xE826)
emu.addMemoryCallback(function()
  if rec and wait_from then
    rec.wait = (rec.wait or 0) + emu.getCpuCycleCount() - wait_from
    rec.wait_sl = emu.getState()["ppu.scanline"]
  end
  wait_from = nil
end, emu.callbackType.exec, 0xE849)
emu.addMemoryCallback(function()
  if rec and not rec.work then rec.polls = (rec.polls or 0) + 1 end
end, emu.callbackType.exec, 0xE817)

-- The game's RAM at each tick's start, less the stack, the sound engine's
-- ($E0-$FF, $0600-$06FF), the main loop's stir ($2D) and the split's
-- budget ($50), BANK_LAST ($27, which nothing reads; net/music.inc moves
-- a switch), and bit 0 of each sprite's tile (net/split.inc turns it
-- over): the same game on two builds has the same sums.
local tick = 0
emu.addMemoryCallback(function()
  if not rec then return end
  local h = 0
  for a = 0x0000, 0x05FF do
    if (a < 0xE0 and a ~= 0x50 and a ~= 0x2D and a ~= 0x27) or a >= 0x200 then
      local v = ram(a)
      if a < 0x300 and a % 4 == 1 then v = v & 0xFE end  -- a tile's bit 0, turned over for the IRQ's split
      h = (h * 31 + v) % 1000000007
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

-- PROBE_IRQ=IN,OUT (hex): cycles a tick from IN to OUT (the netplay's IRQ
-- for the split, net/split.inc: net_irq to net_irq_leave), in "irq", and the
-- line it ends on.
local irq_in, irq_out = (os.getenv("PROBE_IRQ") or ""):match("(%x+),(%x+)")
if irq_in then
  local from
  emu.addMemoryCallback(function() from = emu.getCpuCycleCount() end, emu.callbackType.exec, tonumber(irq_in, 16))
  emu.addMemoryCallback(function()
    if rec and from then
      rec.irq = (rec.irq or 0) + emu.getCpuCycleCount() - from
      rec.irq_sl = emu.getState()["ppu.scanline"]
    end
    from = nil
  end, emu.callbackType.exec, tonumber(irq_out, 16))
end

-- PROBE_COUNTER=IRQ (hex, net_irq's address): the MMC3's counter of lines
-- at each NMI, work's start, IRQ and access to PPUADDR/PPUDATA, to
-- counter.txt.
local counter_at = tonumber(os.getenv("PROBE_COUNTER") or "", 16)
local counterlog = {}
-- PROBE_COUNTER_PPU=1: the writes to PPUCTRL, PPUADDR and PPUDATA alone.
local PPU_ONLY = os.getenv("PROBE_COUNTER_PPU") == "1"
local COUNTER_MAX = PPU_ONLY and 4000000 or 300000
if counter_at then
  local function note(tag)
    return function(a, v)
      local st = emu.getState()
      if #counterlog < COUNTER_MAX then
        counterlog[#counterlog + 1] = string.format("%d %s %d %d %d %s %s %s %04X %d", frame, tag,
          st["ppu.scanline"], st["ppu.cycle"], st["mapper.irqCounter"], tostring(st["mapper.irqReload"]),
          tostring(st["mapper.irqEnabled"]), v and string.format("%02X", v) or "", st["cpu.pc"], st["mapper.chrMode"])
      end
    end
  end
  if not PPU_ONLY then
    emu.addMemoryCallback(note("nmi"), emu.callbackType.exec, 0xE76B)
    emu.addMemoryCallback(note("work"), emu.callbackType.exec, 0xE7B7)
    emu.addMemoryCallback(note("irq"), emu.callbackType.exec, counter_at)
    emu.addMemoryCallback(note("wC001"), emu.callbackType.write, 0xC001)
    emu.addMemoryCallback(note("w8000"), emu.callbackType.write, 0x8000)
  end
  emu.addMemoryCallback(note("w2000"), emu.callbackType.write, 0x2000)
  emu.addMemoryCallback(note("w2006"), emu.callbackType.write, 0x2006)
  emu.addMemoryCallback(note("w2007"), emu.callbackType.write, 0x2007)
end

-- PROBE_CHR=1: each write to PPUCTRL in lines 150-239 (the split's), and
-- each write to the MMC3's $8000 in lines 150-260, with the CHR mode as it
-- stands (1 the halves swapped), to chr.txt: the status bar's table is
-- $0000 with the halves swapped and $1000 without, or it shows the
-- sprites' tiles.
local CHRLOG = os.getenv("PROBE_CHR") == "1"
local chrlog = {}
if CHRLOG then
  local function note(tag, lo, hi)
    return function(a, v)
      local st = emu.getState()
      local sl = st["ppu.scanline"]
      if sl >= lo and sl <= hi and #chrlog < 400000 then
        chrlog[#chrlog + 1] = string.format("%d %s %d %d %02X %d %04X %d", frame, tag, sl, st["ppu.cycle"],
          v, st["mapper.chrMode"], st["cpu.pc"], ram(0x18))
      end
    end
  end
  emu.addMemoryCallback(note("ctrl", 150, 239), emu.callbackType.write, 0x2000)
  emu.addMemoryCallback(note("mmc3", 150, 260), emu.callbackType.write, 0x8000)
end

-- PROBE_SPLIT=1: each write to the PPU's registers in lines 150-239 (the
-- split's), by frame, line and dot, to split.txt.
local SPLITLOG = os.getenv("PROBE_SPLIT") == "1"
local splitlog = {}
-- PROBE_SPLIT_FROM, PROBE_SPLIT_TO: the lines logged (default 150-239)
local SPLIT_FROM = tonumber(os.getenv("PROBE_SPLIT_FROM") or "150")
local SPLIT_TO = tonumber(os.getenv("PROBE_SPLIT_TO") or "239")
-- PROBE_SPLIT_PC=LO-HI (hex): only the writes made from there;
-- PROBE_SPLIT_REG=2006 (hex): only the writes to that register and up
local SPLIT_PC_LO, SPLIT_PC_HI = string.match(os.getenv("PROBE_SPLIT_PC") or "0-FFFF", "(%x+)%-(%x+)")
SPLIT_PC_LO, SPLIT_PC_HI = tonumber(SPLIT_PC_LO, 16), tonumber(SPLIT_PC_HI, 16)
if SPLITLOG then
  emu.addMemoryCallback(function(a, v)
    local st = emu.getState()
    local sl = st["ppu.scanline"]
    local pc = st["cpu.pc"]
    if sl >= SPLIT_FROM and sl <= SPLIT_TO and pc >= SPLIT_PC_LO and pc <= SPLIT_PC_HI and #splitlog < 400000 then
      splitlog[#splitlog + 1] = string.format("%d %d %d %04X %02X %d %04X %02X", frame, sl, st["ppu.cycle"], a, v, ram(0x40), st["cpu.pc"], 0)
    end
  end, emu.callbackType.write, tonumber(os.getenv("PROBE_SPLIT_REG") or "2000", 16), tonumber(os.getenv("PROBE_SPLIT_REG_TO") or "2007", 16))
  -- PROBE_STATUS=1: each read of PPUSTATUS from line 240 to 241's dot 9,
  -- where a read on the dot the vblank begins takes the frame's NMI away
  if os.getenv("PROBE_STATUS") == "1" then
    emu.addMemoryCallback(function()
      local st = emu.getState()
      local sl, dot = st["ppu.scanline"], st["ppu.cycle"]
      if (sl == 240 or (sl == 241 and dot < 10)) and #splitlog < 400000 then
        splitlog[#splitlog + 1] = string.format("%d %d %d STATUS %04X %d", frame, sl, dot, st["cpu.pc"], ram(0x40))
      end
    end, emu.callbackType.read, 0x2002, 0x2002)
  end
  -- PROBE_EXEC=ADDR (hex): where in the frame the code at ADDR runs, too.
  local at = tonumber(os.getenv("PROBE_EXEC") or "", 16)
  if at then
    emu.addMemoryCallback(function()
      local st = emu.getState()
      if #splitlog < 200000 then
        local sp = st["cpu.sp"]
        local t = {}
        for k = 1, 10 do t[#t + 1] = string.format("%02X", emu.read(0x100 + ((sp + k) & 0xFF), emu.memType.nesMemory)) end
        splitlog[#splitlog + 1] = string.format("%d %d %d EXEC %04X %d %s", frame, st["ppu.scanline"], st["ppu.cycle"], at, ram(0x40), table.concat(t, ""))
      end
    end, emu.callbackType.exec, at)
  end
end

-- PROBE_PROFILE=1: the cycles of each tick's work (NMI_WORK to the work's
-- end, $E7BD) in play, by the bank and address of the instruction they
-- went to (a lag's NMI breaking in among them; the PRG RAM's code counted
-- as bank 7's), to profile.txt: probes/profile.py puts them by routine.
local PROFILE = os.getenv("PROBE_PROFILE") == "1"
local cost, pbank, inwork, last_pc, last_cyc = {}, 0, false, nil, 0
if PROFILE then
  emu.addMemoryCallback(function(a, v) pbank = v & 7 end, emu.callbackType.write, 0x8000, 0xFFFF)
  local pfrom = tonumber(os.getenv("PROBE_PROFILE_FROM") or "0")
  local pto = tonumber(os.getenv("PROBE_PROFILE_TO") or "1000000")
  emu.addMemoryCallback(function()
    if ram(0x18) == 5 and tick >= pfrom and tick <= pto then inwork, last_pc = true, nil end
  end, emu.callbackType.exec, 0xE7B7)
  emu.addMemoryCallback(function()
    if inwork and last_pc then cost[last_pc] = (cost[last_pc] or 0) + emu.getCpuCycleCount() - last_cyc end
    inwork = false
  end, emu.callbackType.exec, 0xE7BD)
  emu.addMemoryCallback(function(a)
    if not inwork then return end
    local now = emu.getCpuCycleCount()
    if last_pc then cost[last_pc] = (cost[last_pc] or 0) + now - last_cyc end
    last_pc, last_cyc = ((a >= 0xC000 or a < 0x8000) and 7 or pbank) * 0x10000 + a, now
  end, emu.callbackType.exec, 0x6000, 0xFFFF)
end

-- PROBE_CALLERS=ADDR (hex): each call of the routine at ADDR in the fixed
-- bank, by where it returns to, to callers.txt.
local CALLED = tonumber(os.getenv("PROBE_CALLERS") or "", 16)
local callers = {}
if CALLED then
  emu.addMemoryCallback(function()
    local sp = emu.getState()["cpu.sp"]
    local ret = emu.read(0x101 + sp, emu.memType.nesMemory) + 256 * emu.read(0x102 + sp, emu.memType.nesMemory) + 1
    local key = string.format("%d:%04X", ret >= 0xC000 and 7 or pbank, ret)
    callers[key] = (callers[key] or 0) + 1
  end, emu.callbackType.exec, CALLED)
  if not PROFILE then
    emu.addMemoryCallback(function(a, v) pbank = v & 7 end, emu.callbackType.write, 0x8000, 0xFFFF)
  end
end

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

-- PROBE_TRACE=1: every instruction run in ROM, by bank, to seen.txt
-- (tools/trace.py). The bank is the last written to $8000-$FFFF.
local TRACE = os.getenv("PROBE_TRACE") == "1"
local seen, bank = {}, 0
local used = {}             -- RAM read or written from frame 10 on (past the reset's clear)
if TRACE then
  local function use(a) if frame >= 10 then used[a] = true end end
  emu.addMemoryCallback(use, emu.callbackType.read, 0x0000, 0x07FF)
  emu.addMemoryCallback(use, emu.callbackType.write, 0x0000, 0x07FF)
  emu.addMemoryCallback(function(a, v) bank = v & 7 end, emu.callbackType.write, 0x8000, 0xFFFF)
  emu.addMemoryCallback(function(a)
    seen[(a >= 0xC000 and 7 or bank) * 0x10000 + a] = true
  end, emu.callbackType.exec, 0x8000, 0xFFFF)
end

-- The sample channel: any write to $4010-$4013, or $4015 with bit 4.
local apu = {}
emu.addMemoryCallback(function(a, v)
  table.insert(apu, string.format("%d %04X %02X", frame, a, v))
end, emu.callbackType.write, 0x4010, 0x4013)
emu.addMemoryCallback(function(a, v)
  if (v & 0x10) ~= 0 then table.insert(apu, string.format("%d 4015 %02X", frame, v)) end
end, emu.callbackType.write, 0x4015)

-- PROBE_LIVES=FRAME: both players' lives ($34, $35) to 0 at that frame,
-- for the game over and the CONTINUE screen soon after.
local LIVES_AT = tonumber(os.getenv("PROBE_LIVES") or "")
emu.addEventCallback(function()
  if LIVES_AT and frame == LIVES_AT then
    emu.write(0x34, 0, emu.memType.nesInternalRam)
    emu.write(0x35, 0, emu.memType.nesInternalRam)
  end
end, emu.eventType.endFrame)

emu.addEventCallback(function()
  if STAGE >= 0 and ram(0x18) ~= 5 and frame > T0 + 131 and frame < PLAY then
    emu.write(0x30, STAGE, emu.memType.nesInternalRam)
  end
  if frame % SHOT == 0 or SHOTS[frame] then save("shot-" .. frame .. ".png", emu.takeScreenshot()) end
  if frame >= LAST then
    local keys = {"frame","stage","mode","twop","pad","pad_sl","work","work_sl",
                  "split","split_sl","done","done_sl","lag","sum","wait","wait_sl","polls","irq","irq_sl","peek"}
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
    if counter_at then save("counter.txt", table.concat(counterlog, "\n") .. "\n") end
    if CHRLOG then save("chr.txt", table.concat(chrlog, "\n") .. "\n") end
    if SPLITLOG then save("split.txt", table.concat(splitlog, "\n") .. "\n") end
    if CALLED then
      local t = {}
      for k, c in pairs(callers) do t[#t + 1] = string.format("%s %d", k, c) end
      save("callers.txt", table.concat(t, "\n") .. "\n")
    end
    if PROFILE then
      local t = {}
      for k, c in pairs(cost) do t[#t + 1] = string.format("%d %d %d", k >> 16, k & 0xFFFF, c) end
      save("profile.txt", table.concat(t, "\n") .. "\n")
    end
    if TRACE then
      local t = {}
      for k, _ in pairs(seen) do t[#t + 1] = string.format("%d %d", k >> 16, k & 0xFFFF) end
      table.sort(t)
      save("seen.txt", table.concat(t, "\n") .. "\n")
      save("ramuse.txt", ranges(used) .. "\n")
    end
    emu.stop(0)
  end
  frame = frame + 1
end, emu.eventType.endFrame)
