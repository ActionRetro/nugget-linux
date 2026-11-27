-- With -debug: at emulated time MACPLUS_DBG_AT (default 100, after boot),
-- issue the debugger commands in MACPLUS_DBG_SCRIPT. Breakpoint actions that
-- log with logerror land in error.log (run MAME with -log); printf output is
-- lost with -debugger none. Used by mame/cycles.sh.
dofile("boot-linux.lua")
-- MACPLUS_FLOP1 / MACPLUS_FLOP2: floppies inserted after boot (fd.lua)
if os.getenv("MACPLUS_FLOP1") or os.getenv("MACPLUS_FLOP2") then
	macplus_gui = true
	dofile("fd.lua")
end
local at = tonumber(os.getenv("MACPLUS_DBG_AT") or "100")
local done = false
macplus_dbgarm_sub = emu.add_machine_frame_notifier(function()
	if done or manager.machine.time:as_double() < at then return end
	done = true
	local dbg = manager.machine.debugger
	if not dbg then print("[dbg] no debugger: run MAME with -debug"); return end
	for line in io.lines(os.getenv("MACPLUS_DBG_SCRIPT")) do dbg:command(line) end
	print("[dbg] armed")
end)
