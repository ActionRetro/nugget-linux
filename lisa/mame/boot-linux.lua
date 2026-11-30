-- MAME autoboot script for the Lisa: stand in for the floppy loader.
-- Lets the boot ROM test and set up the machine (its MMU mapping included)
-- and boot ../build/waitboot.dc42 (give it with -flop), then copies a raw
-- kernel image (kernel + ROMfs, from mkimage.sh) into RAM at 0x1000 and
-- tells the boot block to jump to it.
--
-- Environment: LISA_IMAGE (the image), LISA_BOOT_AT (seconds: after the
-- self-test, ~40 s)

local image = os.getenv("LISA_IMAGE") or "image.bin"
local boot_at = tonumber(os.getenv("LISA_BOOT_AT") or "45")
local load_addr = 0x1000
local done = false
print("[boot-linux] armed, image=" .. image .. " at " .. boot_at .. "s")

local function load_and_go()
	local f = assert(io.open(image, "rb"))
	local data = f:read("a")
	f:close()

	local cpu = manager.machine.devices[":maincpu"]
	-- (the CPU's addresses go through the Lisa's MMU: write the RAM itself)
	local mem = manager.machine.devices[":mmu"].spaces["ram"]
	local n = #data
	local i = 1
	while i + 3 <= n do
		local a, b, c, d = data:byte(i, i + 3)
		mem:write_u32(load_addr + i - 1, ((a << 24) | (b << 16) | (c << 8) | d))
		i = i + 4
	end
	while i <= n do
		mem:write_u8(load_addr + i - 1, data:byte(i))
		i = i + 1
	end
	-- (setting the PC crashes MAME's Lisa: waitboot.S, booted from a
	-- floppy, waits for this word and jumps)
	mem:write_u32(0x800, 0x474f2121)
	print(string.format("[boot-linux] loaded %d bytes at 0x%x, go", n, load_addr))
end

lisa_boot_sub = emu.add_machine_frame_notifier(function()
	if not done and manager.machine.time.seconds >= boot_at then
		done = true
		local ok, err = pcall(load_and_go)
		if not ok then print("[boot-linux] error: " .. tostring(err)) end
	end
end)

-- LISA_TRACE=1: the PC once a second
if os.getenv("LISA_TRACE") then
	local last = -1
	lisa_trace_sub = emu.add_machine_frame_notifier(function()
		local s = manager.machine.time.seconds
		if s ~= last then
			last = s
			local cpu = manager.machine.devices[":maincpu"]
			print(string.format("[trace] t=%ds pc=%06x sr=%04x", s,
				cpu.state["PC"].value, cpu.state["SR"].value))
		end
	end)
end

-- screenshots too (LISA_SHOTS)
dofile("shot.lua")
