-- MAME autoboot script for debugging (with -debug -debugger none): the
-- usual boot, then the debugger commands in LISA_DBG_SCRIPT once it runs.
dofile("boot-linux.lua")
local done = false
lisa_dbg_sub = emu.add_machine_frame_notifier(function()
	if done then return end
	done = true
	local dbg = manager.machine.debugger
	if not dbg then print("[dbg] no debugger"); return end
	for line in io.lines(os.getenv("LISA_DBG_SCRIPT")) do
		print("[dbg] " .. line)
		dbg:command(line)
	end
end)
