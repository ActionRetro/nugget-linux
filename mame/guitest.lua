-- GUI test (guitest.sh): boot image.bin, take screenshots (screenshot.lua)
-- and play a mouse script: MACPLUS_MOUSE_SCRIPT="T:DX:DY:B ..." means at
-- emulated second T, move DX,DY mouse steps (spread over frames, at most
-- 3 a frame) and then set the button to B (1 = down).
dofile("boot-linux.lua")
dofile("screenshot.lua")
-- MACPLUS_PEEK_AT: the CPU state a few times from then (pcpeek.lua)
if os.getenv("MACPLUS_PEEK_AT") then dofile("pcpeek.lua") end
-- MACPLUS_JIFFIES=addr: the kernel clock against emulated time (jiffies.lua)
if os.getenv("MACPLUS_JIFFIES") then dofile("jiffies.lua") end
-- MACPLUS_PROFWIN="FROM:TO": the kernel profiler over that time (profwin.lua)
-- MACPLUS_PCSAMP="FROM:TO": PC samples into pcsamp.txt (pcsamp.lua)
-- MACPLUS_TASKS_AT=T: every task's state and stack then (tasks.lua)
if os.getenv("MACPLUS_TASKS_AT") then dofile("tasks.lua") end
if os.getenv("MACPLUS_PCSAMP") then dofile("pcsamp.lua") end
-- MACPLUS_IWMWATCH=1: the floppy controller's motor-on and drive commands (iwmwatch.lua)
if os.getenv("MACPLUS_IWMWATCH") then dofile("iwmwatch.lua") end
if os.getenv("MACPLUS_PROFWIN") or os.getenv("MACPLUS_PROFDUMP_AT") then dofile("profwin.lua") end
-- MACPLUS_FLOP1 / MACPLUS_FLOP2: floppies inserted after boot (fd.lua)
if os.getenv("MACPLUS_FLOP1") or os.getenv("MACPLUS_FLOP2") then
	macplus_gui = true
	dofile("fd.lua")
end
local function field(port)
	for name, f in pairs(manager.machine.ioport.ports[port].fields) do return f end
end
local fx, fy, fb = field(":MOUSE1"), field(":MOUSE2"), field(":MOUSE0")
local steps = {}
for t, dx, dy, b in (os.getenv("MACPLUS_MOUSE_SCRIPT") or ""):gmatch("([%d.]+):(-?%d+):(-?%d+):(%d)") do
	steps[#steps + 1] = { t = tonumber(t), dx = tonumber(dx), dy = tonumber(dy), b = tonumber(b) }
end
local x, y, i, cur = 0, 0, 1, nil
local function clamp(v) return math.max(-3, math.min(3, v)) end
macplus_gui_sub = emu.add_machine_frame_notifier(function()
	local t = manager.machine.time:as_double()
	if not cur and steps[i] and t >= steps[i].t then
		cur = { dx = steps[i].dx, dy = steps[i].dy, b = steps[i].b }
		i = i + 1
	end
	if cur then
		local sx, sy = clamp(cur.dx), clamp(cur.dy)
		x, y = x + sx, y + sy
		cur.dx, cur.dy = cur.dx - sx, cur.dy - sy
		if cur.dx == 0 and cur.dy == 0 then
			fb:set_value(cur.b)
			print(string.format("[gui] t=%.1f moved, button %d", t, cur.b))
			cur = nil
		end
	end
	fx:set_value(x % 256)
	fy:set_value(y % 256)
end)
-- MACPLUS_KEYS="T:text|T:text": typed at emulated time T, through MAME's
-- natural keyboard (\n is Return)
local keys = {}
for t, s in (os.getenv("MACPLUS_KEYS") or ""):gmatch("([%d.]+):([^|]*)") do
	keys[#keys + 1] = { t = tonumber(t), s = s:gsub("\\n", "\n") }
end
local ki = 1
macplus_keys_sub = emu.add_machine_frame_notifier(function()
	local k = keys[ki]
	if k and manager.machine.time:as_double() >= k.t then
		manager.machine.natkeyboard:post(k.s)
		print(string.format("[gui] t=%.1f typed %q", k.t, k.s))
		ki = ki + 1
	end
end)

-- MACPLUS_DBG_CMDS="cmd|cmd": debugger commands once it runs (with
-- MACPLUS_MAME_EXTRA="-debug -debugger none"), and its console's lines
-- printed as they come ("[dbgcon] ..."): a bp's action can print the
-- history (e.g. "bp 800000,1,{history 0,40; go}")
if os.getenv("MACPLUS_DBG_CMDS") then
	local started, seen = false, 0
	macplus_dbgcmd_sub = emu.add_machine_frame_notifier(function()
		local dbg = manager.machine.debugger
		if not dbg then return end
		if not started then
			started = true
			for c in os.getenv("MACPLUS_DBG_CMDS"):gmatch("[^|]+") do dbg:command(c) end
		end
		local log = dbg.consolelog
		while seen < #log do
			seen = seen + 1
			print("[dbgcon] " .. log[seen])
		end
	end)
end
