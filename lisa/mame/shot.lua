-- screenshots at the times in LISA_SHOTS (seconds, comma-separated)
local times = {}
for t in string.gmatch(os.getenv("LISA_SHOTS") or "10", "[^,]+") do times[#times + 1] = tonumber(t) end
local i = 1
emu.register_periodic(function()
  local now = manager.machine.time.seconds
  if i <= #times and now >= times[i] then
    manager.machine.video:snapshot()
    print("[shot] t=" .. times[i])
    i = i + 1
  end
end)
