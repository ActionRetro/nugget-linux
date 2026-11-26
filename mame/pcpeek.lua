-- MACPLUS_PEEK_AT=t: print the CPU state a few times from then on.
local at = tonumber(os.getenv("MACPLUS_PEEK_AT") or "180")
local n = 0
macplus_peek_sub = emu.add_machine_frame_notifier(function()
	local t = manager.machine.time.seconds
	if t >= at and n < 8 then
		n = n + 1
		local st = manager.machine.devices[":maincpu"].state
		print(string.format("[peek] t=%.2f PC=%06x SP=%06x A0=%06x A1=%06x D0=%08x D1=%08x A2=%06x A3=%06x A4=%06x D2=%08x D3=%08x D4=%08x D5=%08x D6=%08x D7=%08x", t,
			st["PC"].value, st["SP"].value, st["A0"].value, st["A1"].value, st["D0"].value, st["D1"].value, st["A2"].value, st["A3"].value, st["A4"].value, st["D2"].value, st["D3"].value, st["D4"].value, st["D5"].value, st["D6"].value, st["D7"].value))
	end
end)
local dumped
macplus_peek2 = emu.add_machine_frame_notifier(function()
	if dumped or manager.machine.time.seconds < at then return end
	dumped = true
	local mem = manager.machine.devices[":maincpu"].spaces["program"]
	local s = ""
	for a = 0x3dffb0, 0x3e0000 - 4, 4 do s = s .. string.format("%06x:%08x ", a, mem:read_u32(a)) end
	print("[stack] " .. s)
	s = ""
	for a = 0x3a0000, 0x3a0040 - 4, 4 do s = s .. string.format("%08x ", mem:read_u32(a)) end
	print("[heap] " .. s)
end)
