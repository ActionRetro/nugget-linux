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
-- (MACPLUS_PCSAMP_MS=N: about every N ms instead, N/2 to 3N/2 -- for a
-- short moment, dense)
local ms = tonumber(os.getenv("MACPLUS_PCSAMP_MS") or "")
local ms_lo, ms_span = 0.005, 0.020
if ms then ms_lo, ms_span = ms / 2000, ms / 1000 end
math.randomseed(1)
macplus_pcsamp_co = coroutine.create(function()
	while true do
		emu.wait(ms_lo + math.random() * ms_span)
		local t = manager.machine.time:as_double()
		if t >= from and t <= to then
			if not f then f = io.open("pcsamp.txt", "w") end
			if os.getenv("MACPLUS_PCSAMP_T") then	-- (with the time: a timeline)
				f:write(string.format("%06x %.4f\n", manager.machine.devices[":maincpu"].state["PC"].value, t))
			else
				f:write(string.format("%06x\n", manager.machine.devices[":maincpu"].state["PC"].value))
			end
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
