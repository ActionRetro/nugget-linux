-- boot-linux.lua, plus the kernel's jiffies (LISA_JIFFIES_AT: its address,
-- hex, from System.map) each emulated second from LISA_JIFFIES_FROM: does
-- the tick keep up with the clock? ("[jiffies] t j")
dofile("boot-linux.lua")
local from = tonumber(os.getenv("LISA_JIFFIES_FROM") or "0")
local at = tonumber(os.getenv("LISA_JIFFIES_AT"), 16)
local next_t = from
lisa_jiffies_sub = emu.add_machine_frame_notifier(function()
  local now = manager.machine.time:as_double()
  if now < next_t then return end
  next_t = now + 1
  local ram = manager.machine.devices[":mmu"].spaces["ram"]
  print(string.format("[jiffies] %.1f %d", now, ram:read_u32(at)))
end)
