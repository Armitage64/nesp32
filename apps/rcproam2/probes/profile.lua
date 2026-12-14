-- Where the race's NMI spends its cycles: a call-stack profile, by JSR and
-- RTS, of frames PROBE_FROM to PROBE_TO (1500-3900: a race for two).
--
-- profile.txt: each routine (bank:address, x: for the $FF80 stub in every
-- bank) per frame: inclusive cycles, exclusive, calls; the same over the
-- NMIs of more than 26500 cycles only; and caller>callee edges.
-- perframe.txt: frame, NMI cycles, then the scroll builders ($D305), the
-- controllers ($CF20), the cars ($B492), the sprite pass (5:$A40E) and the
-- track objects ($E17A), inclusive.

local P0 = tonumber(os.getenv("PROBE_FROM") or "1500")
local P1 = tonumber(os.getenv("PROBE_TO") or "3900")
local HEAVY = 26500

local on = false
local pf = assert(io.open(OUT .. "/perframe.txt", "w"))
local stack = {}
local pending = nil
local incl, excl, calls, edge = {}, {}, {}, {}
local fr, frex = {}, {}
local heavy, hexcl, heavyN = {}, {}, 0

local function cyc() return emu.getState()["cpu.cycleCount"] end

local function close(e, now)
  local t = now - e.start
  local n = e.name or "?"
  incl[n] = (incl[n] or 0) + t
  excl[n] = (excl[n] or 0) + t - e.child
  calls[n] = (calls[n] or 0) + 1
  fr[n] = (fr[n] or 0) + t
  frex[n] = (frex[n] or 0) + t - e.child
  local p = stack[#stack]
  if p then
    p.child = p.child + t
    local k = (p.name or "?") .. ">" .. n
    edge[k] = (edge[k] or 0) + t
  end
  if e.nmi then
    pf:write(string.format("%d %d %d %d %d %d %d\n", frame, t, fr["0:d305"] or 0, fr["0:cf20"] or 0,
      fr["0:b492"] or 0, fr["5:a40e"] or 0, fr["0:e17a"] or 0))
    if t > HEAVY then
      heavyN = heavyN + 1
      for k, v in pairs(fr) do heavy[k] = (heavy[k] or 0) + v end
      for k, v in pairs(frex) do hexcl[k] = (hexcl[k] or 0) + v end
    end
    fr, frex = {}, {}
  end
end

emu.addMemoryCallback(function(a)
  if not on then return end
  if pending and a ~= 0xffbf then           -- $FFBF: the stub's JMP ($A8)
    pending.name = a >= 0xff80 and string.format("x:%04x", a) or string.format("%d:%04x", bank, a)
    pending = nil
  end
  local op = prg(a)
  if a == 0xff89 then                        -- the NMI's entry, in every bank
    stack[#stack + 1] = {name = "NMI", start = cyc(), child = 0, nmi = true}
  elseif op == 0x20 then                     -- JSR
    local e = {start = cyc(), child = 0}
    stack[#stack + 1] = e
    pending = e
  elseif op == 0x60 or op == 0x40 then       -- RTS, RTI
    local e = table.remove(stack)
    if e then close(e, cyc() + 6) end
  end
end, emu.callbackType.exec, 0x8000, 0xFFFF)

local function report()
  pf:close()
  local frames = P1 - P0
  local f = assert(io.open(OUT .. "/profile.txt", "w"))
  local t = {}
  for n in pairs(incl) do t[#t + 1] = n end
  table.sort(t, function(x, y) return incl[x] > incl[y] end)
  f:write(string.format("race %d, frames %d-%d; per frame: incl excl calls\n", RACE, P0, P1))
  for _, n in ipairs(t) do
    f:write(string.format("%-8s %7.0f %7.0f %6.1f\n", n, incl[n] / frames, excl[n] / frames, calls[n] / frames))
  end
  f:write(string.format("\nNMIs over %d cycles: %d; per such frame incl excl, and incl over all\n", HEAVY, heavyN))
  local h = {}
  for n in pairs(heavy) do h[#h + 1] = n end
  table.sort(h, function(x, y) return heavy[x] > heavy[y] end)
  for i = 1, math.min(60, #h) do
    local n = h[i]
    f:write(string.format("%-8s %7.0f %7.0f  all %7.0f\n", n, heavy[n] / heavyN, (hexcl[n] or 0) / heavyN, incl[n] / frames))
  end
  f:write("\ncaller>callee, inclusive, per frame\n")
  local es = {}
  for k in pairs(edge) do es[#es + 1] = k end
  table.sort(es, function(x, y) return edge[x] > edge[y] end)
  for i = 1, math.min(120, #es) do f:write(string.format("%-20s %7.0f\n", es[i], edge[es[i]] / frames)) end
  f:close()
end

emu.addEventCallback(function()
  if frame == P0 then on = true; stack = {} end
  if frame == P1 then on = false end
end, emu.eventType.endFrame)
count_frames(P1 + 1, report)
