-- guitest.lua (mouse script, screenshots) with -debug: the commands in
-- MACPLUS_DBG_SCRIPT issued once the machine runs (as dbg.lua does)
dofile("guitest.lua")
local dbg_done = false
macplus_guidbg_sub = emu.add_machine_frame_notifier(function()
	if dbg_done then return end
	dbg_done = true
	local dbg = manager.machine.debugger
	if not dbg then print("[dbg] no debugger"); return end
	for line in io.lines(os.getenv("MACPLUS_DBG_SCRIPT")) do
		dbg:command(line)
	end
end)
