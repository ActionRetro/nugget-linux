dofile("boot-linux.lua")
local state = 0
macplus_tr_sub = emu.add_machine_frame_notifier(function()
	local dbg = manager.machine.debugger
	if not dbg then return end
	local t = manager.machine.time.seconds
	if state == 0 and t >= 20 then dbg:command("trace trace2.log,0,noloop"); state = 1
	elseif state == 1 then dbg:command("trace off"); state = 2 end
end)
