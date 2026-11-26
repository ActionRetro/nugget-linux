dofile("boot-linux.lua")
-- With -debug: issue the commands in MACPLUS_DBG_SCRIPT once the machine runs.
local done = false
macplus_dbg_sub = emu.add_machine_frame_notifier(function()
	if done then return end
	done = true
	local dbg = manager.machine.debugger
	if not dbg then print("[dbg] no debugger"); return end
	for line in io.lines(os.getenv("MACPLUS_DBG_SCRIPT") or "dbg.txt") do
		print("[dbg] " .. line)
		dbg:command(line)
	end
end)
