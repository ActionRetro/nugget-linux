-- MACPLUS_JIFFIES=addr: print the kernel's jiffies (at that address) every
-- 10 emulated seconds, to compare the kernel's clock with emulated time.
local addr = tonumber(os.getenv("MACPLUS_JIFFIES"), 16)
local next_t = 120
macplus_jiffies_sub = emu.add_machine_frame_notifier(function()
	local t = manager.machine.time:as_double()
	if t >= next_t then
		local mem = manager.machine.devices[":maincpu"].spaces["program"]
		print(string.format("[jiffies] t=%.2f jiffies=%d", t, mem:read_u32(addr)))
		next_t = next_t + 10
	end
end)
