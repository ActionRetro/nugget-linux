-- MACPLUS_ABS="FROM:TO": the pointer as Snow moves it (its absolute mouse:
-- MTemp written, CrsrNew set), swept left and right across y 200, a
-- second each way, from emulated second FROM to TO.
local from, to = (os.getenv("MACPLUS_ABS") or "0:0"):match("([%d.]+):([%d.]+)")
from, to = tonumber(from), tonumber(to)
macplus_abs_sub = emu.add_machine_frame_notifier(function()
	local t = manager.machine.time:as_double()
	if t < from or t > to then return end
	local per = tonumber(os.getenv("MACPLUS_ABS_PER") or "1")
	local s = ((t - from) % (2 * per)) / per
	local x = math.floor(s < 1 and 60 + 390 * s or 450 - 390 * (s - 1))
	local mem = manager.machine.devices[":maincpu"].spaces["program"]
	local ydiag = tonumber(os.getenv("MACPLUS_ABS_DIAG") or "0")
	local yy = 200
	if ydiag > 0 then	-- (up and down too, at another pace: nearer and further)
		local u = ((t - from) % (2 * ydiag)) / ydiag
		yy = math.floor(u < 1 and 120 + 200 * u or 320 - 200 * (u - 1))
	end
	mem:write_u16(0x828, yy)
	mem:write_u16(0x82A, x)
	mem:write_u8(0x8CE, 1)
end)

-- MACPLUS_ABS_AT="T:X:Y ...": the pointer put at X, Y at emulated second T
-- (as Snow puts it), for clicks on the menus while a game's paused.
local at = {}
for t, x, y in (os.getenv("MACPLUS_ABS_AT") or ""):gmatch("([%d.]+):(%d+):(%d+)") do
	at[#at + 1] = { t = tonumber(t), x = tonumber(x), y = tonumber(y) }
end
local ai = 1
macplus_absat_sub = emu.add_machine_frame_notifier(function()
	local t = manager.machine.time:as_double()
	if at[ai] and t >= at[ai].t then
		local mem = manager.machine.devices[":maincpu"].spaces["program"]
		mem:write_u16(0x828, at[ai].y)
		mem:write_u16(0x82A, at[ai].x)
		mem:write_u8(0x8CE, 1)
		ai = ai + 1
	end
end)
