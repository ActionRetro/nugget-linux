-- MACPLUS_PCSAMP="FROM:TO": the CPU's PC at random times, 5 to 25 ms apart,
-- from emulated second FROM to TO, into pcsamp.txt (one hex PC a line) --
-- where the time goes, with no profiler in the kernel (it costs memory: for
-- testing low-memory stalls). Map kernel PCs with System.map-set. (Random:
-- every 3rd frame, as this was, is always the same moment after a blank --
-- a game locked to the blanks came out as whatever runs then; the kernel's
-- own profiler, at its 25 ticks a second, falls into step the same way.)
local from, to = os.getenv("MACPLUS_PCSAMP"):match("([%d.]+):([%d.]+)")
from, to = tonumber(from), tonumber(to)
local f
math.randomseed(1)
macplus_pcsamp_co = coroutine.create(function()
	while true do
		emu.wait(0.005 + math.random() * 0.020)
		local t = manager.machine.time:as_double()
		if t >= from and t <= to then
			if not f then f = io.open("pcsamp.txt", "w") end
			f:write(string.format("%06x\n", manager.machine.devices[":maincpu"].state["PC"].value))
		elseif f and t > to then
			f:close(); f = nil
		end
	end
end)
local started = false
macplus_pcsamp_sub = emu.add_machine_frame_notifier(function()
	if started then return end
	started = true
	coroutine.resume(macplus_pcsamp_co)
end)
