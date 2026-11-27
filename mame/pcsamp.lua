-- MACPLUS_PCSAMP="FROM:TO": the CPU's PC every 3rd frame from emulated
-- second FROM to TO, into pcsamp.txt (one hex PC a line) -- where the time
-- goes, with no profiler in the kernel (it costs memory: for testing
-- low-memory stalls). Map kernel PCs with System.map-set.
local from, to = os.getenv("MACPLUS_PCSAMP"):match("([%d.]+):([%d.]+)")
from, to = tonumber(from), tonumber(to)
local f, n = nil, 0
macplus_pcsamp_sub = emu.add_machine_frame_notifier(function()
	local t = manager.machine.time:as_double()
	if t < from or t > to then
		if f and t > to then f:close(); f = nil end
		return
	end
	n = n + 1
	if n % 3 ~= 0 then return end
	if not f then f = io.open("pcsamp.txt", "w") end
	f:write(string.format("%06x\n", manager.machine.devices[":maincpu"].state["PC"].value))
end)
