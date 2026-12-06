-- The upgrades' shop (NMI mode 2), frame by frame: a screenshot a frame,
-- s-FRAME.png, and in shop.txt the writes that place its picture ($2000,
-- $2001, $2005, $2006, and on the netplay ROM's MMC5 $5105, $512B, $5127,
-- $5203, $5204), each with its scanline and dot, and each NMI's start.
-- tools/shop_frames.py reads them: the frames that differ from the one
-- before (a jump is the whole picture, for a frame or a few), and how near
-- the pre-render line's copy of the vertical scroll the picture is turned on.
--
-- probes/common.lua's driving finishes race 1 and comes to the shop at
-- about frame 4,400 on the original. Run by probes/run.sh shop; LAST is
-- the frame to stop at (6,500), SHOP_FRAMES how many shop frames to keep
-- (600).

local MODE = 0x0755
local SHOP_MODE = 2
local LAST = tonumber(os.getenv("LAST") or "6500")
local SHOP_FRAMES = tonumber(os.getenv("SHOP_FRAMES") or "600")
local log = assert(io.open(OUT .. "/shop.txt", "w"))
local shopframes = 0
local inshop = false

local function where()
  local s = emu.getState()
  return s["ppu.scanline"], s["ppu.cycle"]
end

local function logged(name)
  return function(a, v)
    if inshop then
      local line, dot = where()
      log:write(string.format("  %s=%02X @%d,%d\n", name, v, line, dot))
    end
  end
end

for _, r in ipairs({{0x2000, "2000"}, {0x2001, "2001"}, {0x2005, "2005"}, {0x2006, "2006"},
                    {0x5105, "5105"}, {0x512B, "512B"}, {0x5127, "5127"},
                    {0x5203, "5203"}, {0x5204, "5204"}}) do
  emu.addMemoryCallback(logged(r[2]), emu.callbackType.write, r[1])
end

emu.addEventCallback(function()
  if inshop then
    local line, dot = where()
    log:write(string.format("  NMI @%d,%d\n", line, dot))
  end
end, emu.eventType.nmi)

-- The writes logged after "F n" are those of the frame after n's end.
emu.addEventCallback(function()
  local mode = emu.read(MODE, emu.memType.nesInternalRam)
  if mode == SHOP_MODE and shopframes < SHOP_FRAMES then
    inshop = true
    shopframes = shopframes + 1
    log:write(string.format("F %d shop %d%s\n", frame, shopframes,
                            held(frame, 0).start and " start" or ""))
    save(string.format("s-%05d.png", frame), emu.takeScreenshot())
  else
    if inshop then log:write(string.format("F %d left the shop, mode %d\n", frame, mode)) end
    inshop = false
  end
end, emu.eventType.endFrame)

count_frames(LAST, function() log:close() end)
