dofile("mame/boot-linux.lua")

local source = assert(os.getenv("NUGGET_TEST_SOURCE"))
local target = assert(os.getenv("NUGGET_TEST_TARGET"))
local console = assert(os.getenv("MACPLUS_CONSOLE"))
local phase = 0
local next_check = 0
local images = {}
local machine = manager.machine
local keyboard = machine.natkeyboard

classic_floppy_sub = emu.add_machine_frame_notifier(function()
	local now = machine.time:as_double()
	if now < next_check then return end
	next_check = now + 1
	local log = io.open(console, "r")
	if not log then return end
	local output = log:read("a"):gsub("\r", "")
	log:close()

	if phase == 0 and output:find("press Enter for a shell", 1, true) then
		for _, img in pairs(machine.images) do
			images[img.brief_instance_name] = img
		end
		assert(not images.flop1:load(source))
		assert(not images.flop2:load(target))
		keyboard:post("exec >/dev/ttyS0 2>&1; fdcopy 0 1 Test && eject /dev/fd1 && echo clone-''ejected || { dmesg | tail -20; echo clone-''failed; }\n")
		phase = 1
	elseif phase == 1 and output:find("\nclone-ejected\n", 1, true) and not images.flop2.exists then
		assert(not images.flop2:load(target))
		keyboard:post("dd if=/dev/fd0 of=/tmp/source bs=4096 && cmp /tmp/source /dev/fd1 && echo clone-''reopened || echo clone-''failed\n")
		phase = 2
	elseif output:find("\nclone-failed\n", 1, true) or
	       (phase == 2 and output:find("\nclone-reopened\n", 1, true)) then
		machine:exit()
	end
end)
