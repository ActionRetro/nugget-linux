-- A ProFile for MAME's Lisa, which has none (its parallel port device is a
-- stub). It sits on the built-in port's VIA (I/O space 0xD900-0xD97F,
-- registers 8 apart), watching what the Lisa writes and answering its
-- reads, and keeps the disk in an ESProFile-style image: 532-byte blocks
-- (20 tag bytes, then 512 of data), block N at N * 532.
--
-- The drive's side of the protocol (see ../pf.h for the Lisa's): CMD
-- asserted -> BSY low and a handshake byte on the bus ($01 for a command,
-- then $02 read / $03 write, $06 write data received); the Lisa answers
-- $55 and releases CMD -> the drive does that phase, BSY high. Data moves
-- a byte per strobe (an access to ORA, which pulses CA2).
--
-- Environment: LISA_PROFILE (the image), LISA_PFLOG (a log of commands)

local image = os.getenv("LISA_PROFILE")
if not image then return end
local disk = assert(io.open(image, "r+b"))
local blocks = disk:seek("end") // 532
local log = os.getenv("LISA_PFLOG") and assert(io.open(os.getenv("LISA_PFLOG"), "w"))
if log then log:setvbuf("line") end
print(string.format("[profile] %s: %d blocks", image, blocks))

local function t() return manager.machine.time:as_double() end
local function note(fmt, ...)
	if log then log:write(string.format("%.4f " .. fmt .. "\n", t(), ...)) end
end

-- The spare table (block $FFFFFF), as the ESProFile gives it: a 5 MB ProFile
local spare = { 0x50, 0x52, 0x4F, 0x46, 0x49, 0x4C, 0x45, 0x20, 0x20, 0x20, 0x20, 0x20,
	0x20, 0x00, 0x00, 0x00, 0x03, 0x98, 0x00, 0x26, 0x00, 0x02, 0x14, 0x20, 0x00, 0x00,
	0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF }

local bsy = true          -- BSY high: ready
local cmd_line = 1        -- the Lisa's CMD (0: asserted)
local bus = 0             -- the handshake byte presented
local ack                 -- what the Lisa answered
local state = "idle"      -- what the next handshake is for
local inbuf, inwant = {}, 0
local outbuf, outpos = {}, 1
local command = {}

local function block_no() return (command[2] << 16) | (command[3] << 8) | command[4] end

local function do_read()
	local b = block_no()
	outbuf, outpos = { 0, 0, 0, 0 }, 1
	if b == 0xFFFFFF then
		for i = 1, 532 do outbuf[4 + i] = spare[i] or 0xFF end
	elseif b < blocks then
		disk:seek("set", b * 532)
		local d = disk:read(532)
		for i = 1, 532 do outbuf[4 + i] = d:byte(i) end
	else
		outbuf[1] = 0x01 -- (some error bit)
		for i = 1, 532 do outbuf[4 + i] = 0 end
	end
	note("read %06x", b)
end

local function do_write()
	local b = block_no()
	outbuf, outpos = { 0, 0, 0, 0 }, 1
	if b < blocks then
		local s = {}
		for i = 1, 532 do s[i] = string.char(inbuf[i] or 0) end
		disk:seek("set", b * 532)
		disk:write(table.concat(s))
		disk:flush()
	else
		outbuf[1] = 0x01
	end
	note("write %06x", b)
end

-- CMD asserted: present the handshake byte for what comes next
local function cmd_down()
	if state == "got_command" then
		local c = command[1]
		if c == 0 then bus, state = 0x02, "read"
		elseif c == 1 or c == 2 or c == 3 then bus, state = c + 2, "write_data"
		else bus, state = 0x55, "idle" end
	elseif state == "got_data" then
		bus, state = 0x06, "write"
	else
		bus, state = 0x01, "command"
	end
	ack, bsy = nil, false
	note("handshake %02x", bus)
end

-- CMD released: if the Lisa said $55, do that phase
local function cmd_up()
	if ack ~= 0x55 then
		note("no $55 (%s)", tostring(ack))
		state = "idle"
	elseif state == "command" then
		inbuf, inwant, state = {}, 6, "rx_command"
	elseif state == "read" then
		do_read() state = "idle"
	elseif state == "write_data" then
		inbuf, inwant, state = {}, 532, "rx_data"
	elseif state == "write" then
		do_write() state = "idle"
	end
	bsy = true
end

local function received(v)
	if inwant == 0 then return end
	inbuf[#inbuf + 1] = v
	if #inbuf == inwant then
		inwant = 0
		if state == "rx_command" then
			command = inbuf
			state = "got_command"
			note("command %02x %02x%02x%02x %02x %02x", table.unpack(command))
		elseif state == "rx_data" then
			state = "got_data"
		end
	end
end

local io_space = manager.machine.devices[":mmu"].spaces["io"]
lisa_pf_rtap = io_space:install_read_tap(0xd900, 0xd97f, "profile-r", function(off, data, mask)
	local reg = (off - 0xd900) // 8
	if reg == 0 then           -- port B: PB0 0 (a drive), PB1 BSY
		return (data & 0xfffc) | (bsy and 2 or 0)
	elseif reg == 15 then      -- port A, no strobe: the handshake byte
		return (data & 0xff00) | bus
	elseif reg == 1 then       -- port A, strobed: the next byte out
		local v = outbuf[outpos] or 0
		outpos = outpos + 1
		return (data & 0xff00) | v
	end
end)
lisa_pf_wtap = io_space:install_write_tap(0xd900, 0xd97f, "profile-w", function(off, data, mask)
	local reg = (off - 0xd900) // 8
	local v = data & 0xff
	if reg == 0 then
		local c = (v >> 4) & 1
		if c ~= cmd_line then
			cmd_line = c
			if c == 0 then cmd_down() else cmd_up() end
		end
	elseif reg == 15 then
		if not bsy then ack = v end
	elseif reg == 1 then
		received(v)
	end
end)
