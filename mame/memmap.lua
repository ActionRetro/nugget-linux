-- At MEMMAP_AT seconds (the loader reading, Mac OS still up), print the
-- Mac OS low-memory globals that say where its memory is.
local at = tonumber(os.getenv("MEMMAP_AT") or "30")
local done = false
memmap_sub = emu.add_machine_frame_notifier(function()
	if done or manager.machine.time.seconds < at then return end
	done = true
	local m = manager.machine.devices[":maincpu"].spaces["program"]
	local function L(a) return m:read_u32(a) end
	for _, g in ipairs({{"MemTop",0x108},{"BufPtr",0x10C},{"HeapEnd",0x114},{"TheZone",0x118},
		{"ApplLimit",0x130},{"SysZone",0x2A6},{"ApplZone",0x2AA},{"CurrentA5",0x904},
		{"CurStackBase",0x908},{"ScrnBase",0x824}}) do
		print(string.format("[mm] %-12s %08x", g[1], L(g[2])))
	end
	print(string.format("[mm] SysZone bkLim %08x  ApplZone bkLim %08x  sp %08x",
		L(L(0x2A6)), L(L(0x2AA)), manager.machine.devices[":maincpu"].state["SP"].value))
	-- which 64 KB pieces between 0x40000 and 0x3A0000 aren't all one byte
	local s = ""
	for a = 0x40000, 0x39FFFF, 0x10000 do
		local first, same = m:read_u8(a), true
		for b = a, a + 0xFFFF, 64 do if m:read_u8(b) ~= first then same = false break end end
		s = s .. (same and "." or "#")
	end
	print("[mm] 64K map from 0x40000: " .. s)
end)
