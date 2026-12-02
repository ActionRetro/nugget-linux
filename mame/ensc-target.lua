-- Minimal NCR 5380 / EN/SC model for the driver regression test. Stock
-- MAME has no EN/SC target. Install only when Linux takes over so the ROM
-- still boots with MAME's normal SCSI controller and devices.
local ethernet_reply = dofile("mame/ensc-peer.lua")
local station = string.char(0, 0, 0x94, 0, 0, 2)
local identity = string.rep("\0", 0x100) .. station .. string.rep("\0", 0x150 - 0x106) ..
	"\x19Asante Technologies, Inc."
identity = identity .. string.rep("\0", 512 - #identity)

return function(space, classic)
	local BASE = 0x580000
	local write_mask = classic and 0xff00 or 0xff
	local write_shift = classic and 8 or 0
	local dma_read = BASE + (classic and 0x260 or 0x200)
	local dma_write = BASE + 0x200
	local mode_reg, target_command_reg = 2, 3
	local send_start, receive_start = 5, 7
	local dma_mode = 0x02
	local regs, nic, page1, ram = {}, {}, {}, {}
	local phase, request, command, data_in, pos, finish
	local isr = 0x80
	local selected_id = 0x40 -- target 6

	local function begin(phase_code, bytes, after)
		phase, request, data_in, pos, finish = phase_code, phase_code ~= nil, bytes, 1, after
	end

	local function receive(frame)
		local current = page1[7]
		local start, stop = nic[1], nic[2]
		local next_page = current + (#frame + 8 + 255) // 256
		if next_page >= stop then next_page = next_page - stop + start end
		local packet = string.pack("<BBI2", 1, next_page, #frame + 4) .. frame
		local addr = current * 256
		for i = 1, #packet do
			ram[addr] = packet:byte(i)
			addr = addr + 1
			if addr == stop * 256 then addr = start * 256 end
		end
		page1[7], isr = next_page, isr | 1
	end

	local function nic_write(reg, value)
		if reg == 0 then
			nic[0] = value
			if (value & 1) ~= 0 then isr = isr | 0x80 end
			if (value & 4) ~= 0 then
				local addr = (nic[4] or 0) * 256
				local length = (nic[5] or 0) + (nic[6] or 0) * 256
				local bytes = {}
				for i = 1, length do bytes[i] = string.char(ram[addr + i - 1] or 0) end
				local reply = ethernet_reply(table.concat(bytes))
				if reply then receive(reply) end
				isr = isr | 2
			end
		elseif ((nic[0] or 0) & 0x40) ~= 0 then
			page1[reg] = value
		elseif reg == 7 then
			isr = isr & ~value
		else
			nic[reg] = value
		end
	end

	local function nic_read(reg)
		if reg == 0 then return nic[0] or 0x21 end
		if ((nic[0] or 0) & 0x40) ~= 0 then return page1[reg] or 0 end
		if reg == 7 then return isr end
		return 0
	end

	local function status()
		begin(3, "\0", function() begin(7, "\0", function() begin(nil) end) end)
	end

	local function start_dma()
		local addr = nic[8] + 256 * nic[9]
		local remaining = nic[10] + 256 * nic[11]
		local advance = function()
			remaining, addr = remaining - 1, addr + 1
			if remaining == 0 then
				isr = isr | 0x40
				begin(nil)
			end
		end
		if phase == 1 then
			local bytes = {}
			for i = 1, remaining do bytes[i] = string.char(ram[addr + i - 1] or 0) end
			data_in = table.concat(bytes)
			return advance
		end
		return function(value)
			ram[addr] = value
			advance()
		end
	end

	local dma, dma_start_reg
	local function dma_ready()
		return dma and request and (regs[mode_reg] & dma_mode) ~= 0
	end

	local function command_byte(value)
		command[#command + 1] = value
		local opcode = command[1]
		if (opcode & 0xf0) == 0xc0 then
			begin(0, nil, function(v) nic_write(15 - (opcode & 15), v); begin(nil) end)
		elseif (opcode & 0xf0) == 0xd0 then
			begin(1, string.char(nic_read(15 - (opcode & 15))), function() begin(nil) end)
		elseif opcode == 0xe0 or opcode == 0xe8 then
			begin(opcode == 0xe8 and 1 or 0)
			dma_start_reg = opcode == 0xe8 and receive_start or send_start
		elseif #command == 6 then
			assert(opcode == 0x08, string.format("unexpected SCSI opcode %02x", opcode))
			begin(1, identity, status)
		end
	end

	local function clock_byte()
		if phase == 2 then
			command_byte(regs[0])
		elseif phase == 0 then
			finish(regs[0])
		elseif data_in and pos == #data_in then
			finish()
		else
			pos = pos + 1
		end
	end

	local function write_icr(value, previous)
		if (value & 0x80) ~= 0 then
			begin(nil)
			nic, page1, ram, isr = {}, {}, {}, 0x80
			dma, dma_start_reg = nil, nil
		elseif value == 5 and (regs[0] & 0x7f) == selected_id then
			command = {}
			dma, dma_start_reg = nil, nil
			begin(2)
		elseif (value & 0x10) ~= 0 then
			request = false
		elseif phase ~= nil and (previous & 0x10) ~= 0 then
			clock_byte()
			request = phase ~= nil
		end
	end

	local function write(offset, data, mask)
		assert(mask == write_mask, "wrong NCR 5380 write byte lane")
		local value = (data >> write_shift) & 0xff
		if offset == dma_write then
			assert(dma_ready() and phase == 0, "unexpected EN/SC DMA write")
			dma(value)
			return 0
		end
		local reg = (offset - BASE) >> 4
		local previous = regs[reg] or 0
		regs[reg] = value
		if reg == 1 then
			write_icr(value, previous)
		elseif reg == mode_reg and (value & dma_mode) == 0 then
			dma = nil
		elseif reg == dma_start_reg and request and
		       ((regs[mode_reg] or 0) & dma_mode) ~= 0 and regs[target_command_reg] == phase then
			dma = start_dma()
			dma_start_reg = nil
		end
		return 0
	end

	local function read(offset, data, mask)
		assert(mask == 0xff00, "wrong NCR 5380 read byte lane")
		if offset == dma_read then
			assert(dma_ready() and phase == 1, "unexpected EN/SC DMA read")
			local byte = data_in:byte(pos)
			pos = pos + 1
			dma()
			return byte << 8
		end
		local reg = (offset - BASE) >> 4
		if reg == 0 then return ((data_in and data_in:byte(pos) or 0) << 8) end
		if reg == 1 then return (((regs[2] or 0) & 1) ~= 0 and 0x4000 or 0) end
		if reg == 4 then
			return phase and ((0x40 | (request and 0x20 or 0) | (phase << 2)) << 8) or 0
		end
		if reg == 5 then return dma_ready() and 0x4000 or 0 end
		error(string.format("unexpected NCR 5380 read at %06x", offset))
	end

	-- Keep the native controller idle. In particular, the Classic helper
	-- can halt the CPU waiting for DMA if it sees the guest's mode writes.
	ensc_read_tap = space:install_read_tap(BASE, BASE + 0x261, "ensc-test-read", read)
	ensc_write_tap = space:install_write_tap(BASE, BASE + 0x261, "ensc-test-write", write)
end
