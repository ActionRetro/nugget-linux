-- boot-linux.lua, plus a sampling profiler: the 68000's PC and SR at every
-- video frame from LISA_PROF_FROM to LISA_PROF_TO (emulated seconds), to
-- LISA_PROF_OUT ("time pc sr" a line)
dofile("boot-linux.lua")
local from = tonumber(os.getenv("LISA_PROF_FROM") or "0")
local to = tonumber(os.getenv("LISA_PROF_TO") or "1e9")
local out = assert(io.open(os.getenv("LISA_PROF_OUT") or "prof.txt", "w"))
emu.register_frame_done(function()
  local t = manager.machine.time.seconds
  if t < from or t > to then return end
  local cpu = manager.machine.devices[":maincpu"]
  out:write(string.format("%.4f %06x %04x\n", t, cpu.state["PC"].value, cpu.state["SR"].value))
  out:flush()
end)
