-- MAME autoboot script: stand in for a Mac-side loader.
-- Lets the Plus ROM initialize the machine, then copies a raw kernel image
-- into RAM at 0x1000 (CONFIG_KERNELBASE) and jumps to it with interrupts masked.
--
-- Environment: MACPLUS_IMAGE (path to image.bin), MACPLUS_BOOT_AT (seconds)
-- MACPLUS_NO_KERNEL=1: let the ROM boot the disk, with the same serial
-- logging below and, if given, MACPLUS_KEYS on the Mac's keyboard.

local image = os.getenv("MACPLUS_IMAGE") or "image.bin"
local boot_at = tonumber(os.getenv("MACPLUS_BOOT_AT") or "3")
local load_addr = 0x1000
local done = false

local function load_and_go()
	local f = assert(io.open(image, "rb"))
	local data = f:read("a")
	f:close()

	local cpu = manager.machine.devices[":maincpu"]
	local mem = cpu.spaces["program"]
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

	cpu.state["SR"].value = 0x2700
	cpu.state["PC"].value = load_addr
	print(string.format("[boot-linux] loaded %d bytes at 0x%x, jumping", n, load_addr))
end

if os.getenv("MACPLUS_NO_KERNEL") == "1" then
	if os.getenv("MACPLUS_KEYS") then dofile("keys.lua") end
else
	print("[boot-linux] armed, image=" .. image .. " at " .. boot_at .. "s")
	macplus_boot_sub = emu.add_machine_frame_notifier(function()
		if not done and manager.machine.time.seconds >= boot_at then
			done = true
			local ok, err = pcall(load_and_go)
			if not ok then print("[boot-linux] error: " .. tostring(err)) end
		end
	end)
end

-- MACPLUS_TRACE=1: print the PC and the screen marker byte once per second.
if os.getenv("MACPLUS_TRACE") then
	local last = -1
	macplus_trace_sub = emu.add_machine_frame_notifier(function()
		local s = manager.machine.time.seconds
		if s ~= last then
			last = s
			local cpu = manager.machine.devices[":maincpu"]
			local mem = cpu.spaces["program"]
			print(string.format("[trace] t=%ds pc=%06x sr=%04x mark=%02x", s,
				cpu.state["PC"].value, cpu.state["SR"].value, mem:read_u8(0x400000 - 0x5900)))
		end
	end)
end

-- MACPLUS_CONSOLE=file: log every byte written to SCC channel A data,
-- independent of baud rate settings.
local console_path = os.getenv("MACPLUS_CONSOLE")
if console_path then
	local out = assert(io.open(console_path, "wb"))
	out:setvbuf("no")
	local mem = manager.machine.devices[":maincpu"].spaces["program"]
	macplus_console_tap = mem:install_write_tap(0xBFFFFE, 0xBFFFFF, "scc-a-data",
		function(offset, data, mask)
			if (mask & 0xff) ~= 0 then out:write(string.char(data & 0xff)) end
		end)
end

-- MACPLUS_PRINTER=file: log every byte written to SCC channel B data
-- (the printer port).
local printer_path = os.getenv("MACPLUS_PRINTER")
if printer_path then
	local out = assert(io.open(printer_path, "wb"))
	out:setvbuf("no")
	local mem = manager.machine.devices[":maincpu"].spaces["program"]
	macplus_printer_tap = mem:install_write_tap(0xBFFFFC, 0xBFFFFD, "scc-b-data",
		function(offset, data, mask)
			if (mask & 0xff) ~= 0 then out:write(string.char(data & 0xff)) end
		end)
end

-- MACPLUS_SCCLOG=file: log SCC register accesses (from the first printer
-- port data write on, at most 4000 lines).
local scclog_path = os.getenv("MACPLUS_SCCLOG")
if scclog_path then
	local out = assert(io.open(scclog_path, "w"))
	local mem = manager.machine.devices[":maincpu"].spaces["program"]
	local on, n = false, 0
	local names = { [0] = "Bctl", "Actl", "Bdat", "Adat" }
	local function log(kind, addr, data)
		if n >= 4000 then return end
		n = n + 1
		out:write(string.format("%.6f %s %s %02x\n", manager.machine.time:as_double(), kind, names[addr], data & 0xff))
		out:flush()
	end
	macplus_scc_wtap = mem:install_write_tap(0xBFFFF8, 0xBFFFFF, "scc-log-w",
		function(offset, data, mask)
			local r = (offset - 0xBFFFF8) >> 1
			if r == 2 then on = true end
			if on then log("W", r, data) end
		end)
	macplus_scc_rtap = mem:install_read_tap(0x9FFFF8, 0x9FFFFF, "scc-log-r",
		function(offset, data, mask)
			local r = (offset - 0x9FFFF8) >> 1
			if on then log("R", r, (mask & 0xff00) ~= 0 and (data >> 8) or data) end
		end)
end

-- MACPLUS_PRINTER_RX=file: log every byte read from SCC channel B data.
local prx_path = os.getenv("MACPLUS_PRINTER_RX")
if prx_path then
	local out = assert(io.open(prx_path, "wb"))
	out:setvbuf("no")
	local mem = manager.machine.devices[":maincpu"].spaces["program"]
	macplus_printer_rtap = mem:install_read_tap(0x9FFFFC, 0x9FFFFD, "scc-b-rx",
		function(offset, data, mask)
			if (mask & 0xff00) ~= 0 then
				local cpu = manager.machine.devices[":maincpu"]
				out:write(string.format("%.6f %02x\n", manager.machine.time:as_double(), (data >> 8) & 0xff))
			end
		end)
end
