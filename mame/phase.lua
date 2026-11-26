-- print once per emulated second whether we're in stage 2 (0x3C....) or the kernel
local last = -1
macplus_phase_sub = emu.add_machine_frame_notifier(function()
	local s = manager.machine.time.seconds
	if s ~= last then
		last = s
		local cpu = manager.machine.devices[":maincpu"]
		local mem = cpu.spaces["program"]
		print(string.format("[phase] t=%d pc=%06x mark=%02x", s, cpu.state["PC"].value, mem:read_u8(0x400000 - 0x5900)))
	end
end)
