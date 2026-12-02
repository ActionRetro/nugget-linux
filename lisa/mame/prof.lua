-- boot-linux.lua, plus a sampling profiler: the 68000's PC and SR from
-- LISA_PROF_FROM to LISA_PROF_TO (emulated seconds), to LISA_PROF_OUT
-- ("time pc sr" a line).
--
-- Sampled at random times, 5 to 25 ms apart (a machine timer: emu.wait in
-- a coroutine). Sampling at each video frame's end, as this did first,
-- isn't random: 60 frames to the kernel's 25 ticks a second puts every
-- sample at one of five points after a tick, and an idle prompt came out
-- 57% busy (/proc/stat: ~15%). LISA_PROF_FRAMES=1 samples at frames.
dofile("boot-linux.lua")
local from = tonumber(os.getenv("LISA_PROF_FROM") or "0")
local to = tonumber(os.getenv("LISA_PROF_TO") or "1e9")
local out = assert(io.open(os.getenv("LISA_PROF_OUT") or "prof.txt", "w"))

local function sample()
  local t = manager.machine.time.seconds
  if t < from or t > to then return end
  local cpu = manager.machine.devices[":maincpu"]
  out:write(string.format("%.4f %06x %04x\n", t, cpu.state["PC"].value, cpu.state["SR"].value))
  out:flush()
end

if os.getenv("LISA_PROF_FRAMES") then
  emu.register_frame_done(sample)
else
  math.randomseed(1)
  local started = false
  emu.register_frame_done(function()
    if started then return end
    started = true
    local co = coroutine.create(function()
      while true do
        emu.wait(0.005 + math.random() * 0.020)
        sample()
      end
    end)
    coroutine.resume(co)
  end)
end
