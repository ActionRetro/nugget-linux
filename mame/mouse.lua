-- Move the Plus mouse in a repeating pattern, for testing the mouse driver:
-- every 10 s from MACPLUS_MOUSE_AT (default 30): right, down, left, up (one
-- second each, a second apart), then the button held for a second.
-- MACPLUS_MOUSE_AXES=x or y: move only along that axis.
dofile("boot-linux.lua")
local at = tonumber(os.getenv("MACPLUS_MOUSE_AT") or "30")
local function field(port, n)
	local p = manager.machine.ioport.ports[port]
	for name, f in pairs(p.fields) do return f end
end
local fx, fy, fb = field(":MOUSE1"), field(":MOUSE2"), field(":MOUSE0")
for _, p in ipairs({":MOUSE0", ":MOUSE1", ":MOUSE2"}) do
	for name, f in pairs(manager.machine.ioport.ports[p].fields) do
		print(string.format("[mouse] %s field %q", p, name))
	end
end
local x, y = 0, 0
local speed = tonumber(os.getenv("MACPLUS_MOUSE_SPEED") or "2")
local axes = os.getenv("MACPLUS_MOUSE_AXES") or "xy"
macplus_mouse_sub = emu.add_machine_frame_notifier(function()
	local t = manager.machine.time.seconds
	if t < at then return end
	local ph = (t - at) % 10
	local mx, my = axes:find("x"), axes:find("y")
	if ph < 1 then if mx then x = x + speed end
	elseif ph >= 2 and ph < 3 then if my then y = y + speed end
	elseif ph >= 4 and ph < 5 then if mx then x = x - speed end
	elseif ph >= 6 and ph < 7 then if my then y = y - speed end end
	fx:set_value(x % 256)
	fy:set_value(y % 256)
	fb:set_value((ph >= 8 and ph < 9) and 1 or 0)
end)
