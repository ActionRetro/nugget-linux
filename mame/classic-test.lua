dofile("mame/boot-linux.lua")
if os.getenv("MACPLUS_DISK2") then dofile("mame/swap.lua") end

local next_check = 0
classic_shell_sub = emu.add_machine_frame_notifier(function()
	local now = manager.machine.time:as_double()
	if now < next_check then return end
	next_check = now + 1
	local log = io.open(assert(os.getenv("MACPLUS_CONSOLE")), "r")
	if not log then return end
	local output = log:read("a")
	log:close()
	if output:find("press Enter for a shell", 1, true) and
	   output:find("Apple Macintosh Classic, 68000 without MMU", 1, true) then
		-- Split the marker so keyboard echo cannot satisfy the test.
		manager.machine.natkeyboard:post("echo nugget-adb-''shell-ok > /dev/ttyS0\n")
		classic_shell_sub:unsubscribe()
	end
end)
