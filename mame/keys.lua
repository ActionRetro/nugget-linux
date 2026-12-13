-- MACPLUS_KEYS="T:text|T:text": typed at emulated time T on the Plus's own
-- keyboard, through MAME's natural keyboard (\n is Return) -- guitest.lua's,
-- for the SCSI disk's tests too
local keys = {}
for t, s in (os.getenv("MACPLUS_KEYS") or ""):gmatch("([%d.]+):([^|]*)") do
	keys[#keys + 1] = { t = tonumber(t), s = s:gsub("\\n", "\n") }
end
local ki = 1
macplus_keys2_sub = emu.add_machine_frame_notifier(function()
	local k = keys[ki]
	if k and manager.machine.time:as_double() >= k.t then
		manager.machine.natkeyboard:post(k.s)
		ki = ki + 1
	end
end)
