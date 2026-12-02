-- boot-linux.lua, plus a checksum of the screen's RAM (the kernel's
-- framebuffer, LISA_FB_AT, default 0x1f8000: 720 x 364 at 90 bytes a
-- row) each emulated second from LISA_FBSUM_FROM: is what's drawn there
-- what MAME shows? ("[fbsum] t sum", and jiffies, given LISA_JIFFIES_AT)
dofile("boot-linux.lua")
local from = tonumber(os.getenv("LISA_FBSUM_FROM") or "0")
local at = tonumber(os.getenv("LISA_FB_AT") or "1f8000", 16)
local next_t = from
lisa_fbsum_sub = emu.add_machine_frame_notifier(function()
  local now = manager.machine.time:as_double()
  if now < next_t then return end
  next_t = now + 1
  local ram = manager.machine.devices[":mmu"].spaces["ram"]
  local s = 0
  for a = at, at + 90 * 364 - 4, 4 do
    s = (s * 31 + ram:read_u32(a)) % 4294967296
  end
  local j = os.getenv("LISA_JIFFIES_AT")
  print(string.format("[fbsum] %.1f %08x%s", now, s,
    j and string.format(" jiffies %d", ram:read_u32(tonumber(j, 16))) or ""))
end)
