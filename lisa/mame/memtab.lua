-- boot-linux.lua, plus (debug) a table in RAM read out at LISA_TAB_AT
-- seconds: LISA_TAB (hex address), LISA_TAB_N entries of 3 words
dofile("boot-linux.lua")
local at = tonumber(os.getenv("LISA_TAB_AT"))
local done = false
lisa_tab_sub = emu.add_machine_frame_notifier(function()
  if done or manager.machine.time:as_double() < at then return end
  done = true
  local ram = manager.machine.devices[":mmu"].spaces["ram"]
  local a = tonumber(os.getenv("LISA_TAB"), 16)
  for i = 0, tonumber(os.getenv("LISA_TAB_N")) - 1 do
    print(string.format("[tab] %08x %d %d", ram:read_u32(a + i * 12), ram:read_u32(a + i * 12 + 4), ram:read_u32(a + i * 12 + 8)))
  end
end)
