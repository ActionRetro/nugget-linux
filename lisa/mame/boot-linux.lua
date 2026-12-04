-- MAME autoboot script for the Lisa: stand in for the floppy loader.
-- Lets the boot ROM test and set up the machine (its MMU mapping included)
-- and boot ../build/waitboot.dc42 (give it with -flop), then copies a raw
-- kernel image (kernel + ROMfs, from mkimage.sh) into RAM at 0x1000 and
-- tells the boot block to jump to it.
--
-- Environment: LISA_IMAGE (the image), LISA_BOOT_AT (seconds: after the
-- self-test, ~40 s)

local image = os.getenv("LISA_IMAGE")
local boot_at = tonumber(os.getenv("LISA_BOOT_AT") or "45")
local load_addr = 0x1000
local done = false
if image then print("[boot-linux] armed, image=" .. image .. " at " .. boot_at .. "s") end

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
	if image and not done and manager.machine.time.seconds >= boot_at then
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

-- screenshots too (LISA_SHOTS), and a ProFile (LISA_PROFILE)
dofile("shot.lua")
dofile("profile.lua")
-- the Mac's keyboard, made a terminal's keys for Serial B (LISA_KEYS_FILE:
-- lisa/demo.sh)
dofile("mackeys.lua")

-- LISA_TYPE_AT=seconds LISA_TYPE=text: type it on the Lisa's keyboard
-- (MAME's natural keyboard; \n is Return)
local type_at = tonumber(os.getenv("LISA_TYPE_AT") or "0")
local type_text = os.getenv("LISA_TYPE")
if type_text and type_at > 0 then
	local typed = false
	lisa_type_sub = emu.add_machine_frame_notifier(function()
		if not typed and manager.machine.time.seconds >= type_at then
			typed = true
			manager.machine.natkeyboard:post(type_text:gsub("\\n", "\n"))
			print("[boot-linux] typed")
		end
	end)
end

-- LISA_VIALOG=file (from LISA_VIALOG_AT seconds): every access to the
-- keyboard VIA (I/O space 0xDD80-0xDD9F), with the time
local vialog = os.getenv("LISA_VIALOG")
if vialog then
	local out = assert(io.open(vialog, "w"))
	out:setvbuf("line")
	local from = tonumber(os.getenv("LISA_VIALOG_AT") or "0")
	local io_space = manager.machine.devices[":mmu"].spaces["io"]
	local function t() return manager.machine.time:as_double() end
	lisa_via_rtap = io_space:install_read_tap(0xdd80, 0xdd9f, "via0-r", function(off, data, mask)
		if t() >= from then out:write(string.format("%.4f R %02x %04x\n", t(), (off - 0xdd80) // 2, data)) end
	end)
	lisa_via_wtap = io_space:install_write_tap(0xdd80, 0xdd9f, "via0-w", function(off, data, mask)
		if t() >= from then out:write(string.format("%.4f W %02x %04x\n", t(), (off - 0xdd80) // 2, data)) end
	end)
end

-- LISA_KEYS_AT=seconds LISA_KEYS=text: type it key by key on the emulated
-- keyboard matrix (each key held ~0.15 s, ~0.3 s apart; \n is Return),
-- slower and surer than the natural keyboard
local keys_at = tonumber(os.getenv("LISA_KEYS_AT") or "0")
local keys_text = os.getenv("LISA_KEYS")
if keys_text and keys_at > 0 then
	keys_text = keys_text:gsub("\\n", "\n")
	local fields, shifted = {}, {}
	for _, port in pairs(manager.machine.ioport.ports) do
		for name, f in pairs(port.fields) do
			local a, b = name:match("^(.)  (.)$")
			if a then
				fields[a] = f
				fields[b] = f
				shifted[b] = (a ~= b)
			elseif name == "Space" then fields[" "] = f
			elseif name == "Return" then fields["\n"] = f
			elseif name == "Shift" then fields.shift = f
			end
		end
	end
	-- (MAME's labels for L and M are swapped)
	fields["l"], fields["m"], fields["L"], fields["M"] = fields["m"], fields["l"], fields["M"], fields["L"]
	local i, phase, next_t, held = 1, 0, keys_at, nil
	lisa_keys_sub = emu.add_machine_frame_notifier(function()
		local now = manager.machine.time:as_double()
		if i > #keys_text or now < next_t then return end
		local c = keys_text:sub(i, i)
		local f = fields[c]
		if not f then i = i + 1 return end
		if phase == 0 then
			if shifted[c] then fields.shift:set_value(1) end
			f:set_value(1)
			phase, next_t = 1, now + 0.15
		else
			f:set_value(0)
			if shifted[c] then fields.shift:set_value(0) end
			phase, next_t, i = 0, now + 0.3, i + 1
		end
	end)
end

-- LISA_FLOP2=image: when the floppy is ejected, insert this one (2 s later)
local flop2 = os.getenv("LISA_FLOP2")
if flop2 then
	local drive, out_at, inserted
	lisa_flop_sub = emu.add_machine_frame_notifier(function()
		if inserted then return end
		if not drive then
			for tag, img in pairs(manager.machine.images) do
				if img.exists then drive = img print("[boot-linux] floppy is " .. tag) end
			end
			return
		end
		local now = manager.machine.time:as_double()
		if not drive.exists then
			out_at = out_at or now
			if now - out_at >= 2 then
				drive:load(flop2)
				inserted = true
				print(string.format("[boot-linux] t=%.1f ejected at %.1f, inserted %s", now, out_at, flop2))
			end
		end
	end)
end

-- LISA_POKE=seconds:address:word (hex address and word): write a word to RAM
-- then (tests: e.g. 4afc, ILLEGAL, into a routine)
local poke = os.getenv("LISA_POKE")
if poke then
	local at, addr, word = poke:match("^([%d.]+):(%x+):(%x+)$")
	at, addr, word = tonumber(at), tonumber(addr, 16), tonumber(word, 16)
	local poked = false
	lisa_poke_sub = emu.add_machine_frame_notifier(function()
		if not poked and manager.machine.time:as_double() >= at then
			poked = true
			manager.machine.devices[":mmu"].spaces["ram"]:write_u16(addr, word)
			print(string.format("[boot-linux] poked %04x at %06x", word, addr))
		end
	end)
end

-- LISA_MOUSE=from,to: the real mouse (MAME's quadrature mouse, through
-- the COPS) swept left and right, from MAME second from to second to: 4
-- counts a frame, 2 s each way (not the desktop's script: its moves are
-- the desktop's own, and a game that reads /dev/input/mice itself, as
-- with nug_capture, needs the COPS's)
local mouse = os.getenv("LISA_MOUSE")
if mouse then
	local from, to = mouse:match("^(%d+),(%d+)$")
	from, to = tonumber(from), tonumber(to)
	local fx
	for tag, port in pairs(manager.machine.ioport.ports) do
		for name, f in pairs(port.fields) do
			if f.type == manager.machine.ioport:token_to_input_type("P1_MOUSE_X") then fx = f end
		end
	end
	if not fx then print("LISA_MOUSE: no mouse X field") end
	local v = 0
	lisa_mouse_sub = emu.add_machine_frame_notifier(function()
		local now = manager.machine.time:as_double()
		if not fx or now < from or now > to then return end
		local dir = (math.floor((now - from) / 2) % 2 == 0) and 4 or -4
		v = v + dir
		fx:set_value(v & 0xfff)
	end)
end
