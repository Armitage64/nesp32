-- The race's attributes (the colours of each 16x16 square), NMI by NMI:
-- in attrs.csv a line for each NMI that comes to $83B2 (the race's tiles,
-- then $939F its attributes), with the flags for a row ($04DF) and a
-- column ($04E0) of tiles, the rows of attributes sent ($04CF at $939F)
-- and those left for later ($04D0 after $F17D), the cycles the
-- attributes took, and the place of the last write to $2007 and of the
-- scroll's first write after, as scanline,dot: what is left of the vblank.
-- A row of attributes is queued whole (all 8 rows, $04D0 = 8) when the
-- builder in bank 1, 3 or 6 has made one; "queued" is that frame's count.
--
-- "differ" is how many of the 64 bytes on the screen ($23C0-$23FF, the
-- console's first nametable) are not the game's ($048F-$04CE) as the
-- picture begins (at the scroll's write): colours a frame late. Only the
-- original's queue (or the netplay ROM's when it queues the whole) leaves
-- any.
--
-- at_line,at_dot: where the NMI reached $83B2 (from there each case costs
-- the same; what came before is what varies). crow,ccol: the netplay ROM's
-- row and column of colours due (net_attr_row, net_attr_col; bit 7).
-- LATE_SHOTS=1: late-F.png, the picture drawn with colours late, and
-- next-F.png, the one after.
--
-- Run by probes/run.sh attrs [RACE], or NETROM=1 ROM=build/rcproam2_net.nes
-- probes/run.sh attrs for the netplay ROM with no session (its menu's LOCAL
-- GAME first); LAST is the frame to stop at (4000).

local LAST = tonumber(os.getenv("LAST") or "4000")

-- The netplay ROM (NETROM=1): Start on the title (frame 500) opens its
-- menu; Down, Down, A is LOCAL GAME, back to the initials screen, and the
-- original's presses from then on, 300 frames later.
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
  -- The race poked in on the initials screen, as common.lua does at 600
  -- on the original.
  emu.addEventCallback(function()
    if frame == 900 and RACE ~= 0 then emu.write(0x0750, RACE, emu.memType.nesInternalRam) end
  end, emu.eventType.endFrame)
end
local log = assert(io.open(OUT .. "/attrs.csv", "w"))
log:write("frame,df,e0,sent,left,attr_cycles,last2007_line,last2007_dot,scroll_line,scroll_dot,queued,differ,on_line,on_dot,at_line,at_dot,crow,ccol\n")

local function st() return emu.getState() end
local cur = nil
local queued = 0
local last2007 = {0, 0}
local shoot = nil

-- By the CPU's view, which is the bank mapped now on either cartridge.
local function ours(a, bytes)
  for i, b in ipairs(bytes) do
    if emu.read(a + i - 1, emu.memType.nesMemory) ~= b then return false end
  end
  return true
end

local function differ()
  local n = 0
  for i = 0, 63 do
    if emu.read(0x3C0 + i, emu.memType.nesNametableRam) ~= emu.read(0x048F + i, emu.memType.nesInternalRam) then
      n = n + 1
    end
  end
  return n
end

-- $83B2: lda #$04 / sta $04E1
emu.addMemoryCallback(function()
  if not ours(0x83B2, {0xA9, 0x04, 0x8D, 0xE1, 0x04}) then return end
  cur = {df = emu.read(0x04DF, emu.memType.nesInternalRam),
         e0 = emu.read(0x04E0, emu.memType.nesInternalRam), sent = 0, left = -1}
  local s = st()
  cur.at = {s["ppu.scanline"], s["ppu.cycle"]}
  -- The netplay ROM's colours due (net/fast.inc, net_attr_row/col)
  cur.crow = emu.read(0x6029, emu.memType.nesMemory)
  cur.ccol = emu.read(0x602A, emu.memType.nesMemory)
end, emu.callbackType.exec, 0x83B2)

-- $91FF: after $F17D, $04CF is this NMI's rows, $04D0 what is left.
emu.addMemoryCallback(function()
  if cur == nil or not ours(0x91FF, {0xAD, 0xDF, 0x04}) then return end
  cur.sent = emu.read(0x04CF, emu.memType.nesInternalRam)
  cur.left = emu.read(0x04D0, emu.memType.nesInternalRam)
end, emu.callbackType.exec, 0x91FF)

emu.addMemoryCallback(function()
  if cur == nil or not ours(0x939F, {0xAD, 0xCF, 0x04}) then return end
  cur.a0 = st()["cpu.cycleCount"]
end, emu.callbackType.exec, 0x939F)

emu.addMemoryCallback(function()
  if cur == nil then return end
  local s = st()
  last2007 = {s["ppu.scanline"], s["ppu.cycle"]}
end, emu.callbackType.write, 0x2007)

emu.addMemoryCallback(function()
  if cur == nil or cur.scroll then return end
  local s = st()
  cur.scroll = {s["ppu.scanline"], s["ppu.cycle"]}
  cur.ac = cur.a0 and (s["cpu.cycleCount"] - cur.a0) or -1
  cur.differ = differ()
end, emu.callbackType.write, 0x2005)

emu.addMemoryCallback(function()
  if cur == nil or cur.scroll == nil then return end
  local s = st()
  log:write(string.format("%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d\n", frame, cur.df, cur.e0,
    cur.sent, cur.left, cur.ac, last2007[1], last2007[2], cur.scroll[1], cur.scroll[2], queued,
    cur.differ, s["ppu.scanline"], s["ppu.cycle"], cur.at[1], cur.at[2], cur.crow, cur.ccol))
  if cur.differ > 0 and os.getenv("LATE_SHOTS") then shoot = {frame, 2} end
  queued = 0
  cur = nil
end, emu.callbackType.write, 0x2001)

-- LATE_SHOTS=1: the picture drawn with colours late, and the one after it.
emu.addEventCallback(function()
  if shoot == nil then return end
  save((shoot[2] == 2 and "late-" or "next-") .. shoot[1] .. ".png", emu.takeScreenshot())
  shoot[2] = shoot[2] - 1
  if shoot[2] == 0 then shoot = nil end
end, emu.callbackType and emu.eventType.endFrame)

-- The builders' "lda #$08 / sta $04D0".
emu.addMemoryCallback(function(a, v)
  if v == 8 then queued = queued + 1 end
end, emu.callbackType.write, 0x04D0)

count_frames(LAST, function() log:close() end)
