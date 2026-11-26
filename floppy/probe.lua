-- Print PC and the share of black screen bytes once per second.
local last = -1
probe_sub = emu.add_machine_frame_notifier(function()
	local s = manager.machine.time.seconds
	if s == last then return end
	last = s
	local cpu = manager.machine.devices[":maincpu"]
	local mem = cpu.spaces["program"]
	local base = 0x400000 - 0x5900
	local black = 0
	for i = 0, 21887, 64 do if mem:read_u8(base + i) == 0xff then black = black + 1 end end
	print(string.format("[probe] t=%ds pc=%06x black=%d/342", s, cpu.state["PC"].value, black))
end)
