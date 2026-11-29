-- MACPLUS_IWMWATCH=1 (guitest.lua): log the IWM's motor-on switch and its
-- LSTRB (phase 3 on: a drive command, such as a step or eject), with the
-- emulated time and the PC, at most one line a kind per 0.5 s. The drive's
-- status reads (a disk-in check) touch neither.
local cpu = manager.machine.devices[":maincpu"]
local mem = cpu.spaces["program"]
local last = {}
local names = { [7] = "LSTRB (drive command)", [9] = "motor on" }
local counts = {}
macplus_iwm_tap = mem:install_read_tap(0xDFE000, 0xDFFFFF, "iwmwatch", function(offset, data, mask)
	local n = (offset >> 9) & 15
	if names[n] then
		local t = manager.machine.time:as_double()
		counts[n] = (counts[n] or 0) + 1
		if not last[n] or t - last[n] > 0.5 then
			print(string.format("[iwm] t=%.2f %s pc=%06x (%d so far)", t, names[n], cpu.state["PC"].value, counts[n]))
		end
		last[n] = t
	end
end)
print("[iwm] watching")
