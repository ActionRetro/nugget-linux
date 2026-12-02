local classic = manager.machine.system.name == "macclasc"
local install_target = dofile("mame/ensc-target.lua")
assert(loadfile("mame/boot-linux.lua"))(function(space)
	install_target(space, classic)
end)

local next_check = 0
local type_at
ensc_shell_sub = emu.add_machine_frame_notifier(function()
	local now = manager.machine.time:as_double()
	if now < next_check then return end
	next_check = now + 1
	local log = io.open(assert(os.getenv("MACPLUS_CONSOLE")), "r")
	if not log then return end
	local output = log:read("a")
	log:close()
	if output:find("press Enter for a shell", 1, true) then
		local keyboard = manager.machine.natkeyboard
		-- Wait for the console login shell and its input driver to settle.
		if not type_at then type_at = now + 5 end
		if now < type_at then return end
		keyboard:post("eth-up 192.0.2.2 && ifconfig eth0 down && ifconfig eth0 up" ..
			" && ping -c 2 -s 512 192.0.2.1 >/dev/ttyS0" ..
			" && echo nugget-ensc-''ok > /dev/ttyS0\n")
		ensc_shell_sub:unsubscribe()
	end
end)
