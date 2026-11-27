-- MACPLUS_PROFWIN="FROM:TO,FROM:TO..." (a PROF=1 build): run the kernel's
-- sampling profiler (prof.c) over those emulated seconds, then write its samples
-- to prof-win.txt in /proc/pcprof's format -- read from emulated memory, so
-- nothing goes over the slow serial port and no program runs on the Plus.
-- MACPLUS_PROFDUMP_AT=T instead: only write out what it has at T (when
-- something on the Plus turned it on and off, e.g. NXFILES_BENCH).
-- Addresses from System.map-set (prof_on, prof_n, prof; entries 26 bytes).
local wins = {}
local dump_at = tonumber(os.getenv("MACPLUS_PROFDUMP_AT") or "")
for a, b in (os.getenv("MACPLUS_PROFWIN") or ""):gmatch("([%d.]+):([%d.]+)") do
	wins[#wins + 1] = { tonumber(a), tonumber(b) }
end
local sym = {}
for l in io.lines("System.map-set") do
	local a, n = l:match("^(%x+) %a (%S+)$")
	if n == "prof_on" or n == "prof_n" or n == "prof" then sym[n] = tonumber(a, 16) end
end
local w, on = 1, false
macplus_profwin_sub = emu.add_machine_frame_notifier(function()
	if w > #wins and not dump_at then return end
	local t = manager.machine.time:as_double()
	local mem = manager.machine.devices[":maincpu"].spaces["program"]
	if dump_at then
		if t < dump_at then return end
		dump_at = nil
		w = #wins + 1
	elseif not on and t >= wins[w][1] then
		if w == 1 then mem:write_u32(sym.prof_n, 0) end
		mem:write_u8(sym.prof_on, 1)
		on = true
	elseif on and t >= wins[w][2] then
		mem:write_u8(sym.prof_on, 0)
		on = false
		w = w + 1
		if w <= #wins then return end
	else
		return
	end
	do
		local n = mem:read_u32(sym.prof_n)
		local f = io.open("prof-win.txt", "w")
		for i = 0, n - 1 do
			local e = sym.prof + i * 26
			local pc, base, sysno = mem:read_u32(e), mem:read_u32(e + 4), mem:read_i32(e + 8)
			local comm = {}
			for k = 0, 7 do
				local c = mem:read_u8(e + 16 + k)
				if c == 0 then break end
				comm[#comm + 1] = string.char(c)
			end
			local user = mem:read_u8(e + 24) ~= 0
			f:write(string.format("%d %s %s %08x %x %d\n", mem:read_i32(e + 12),
				table.concat(comm), user and "u" or "k", pc,
				user and (pc - base) & 0xffffffff or 0, user and -1 or sysno))
		end
		f:close()
		print(string.format("[prof] %d samples in %d windows", n, #wins))
	end
end)
