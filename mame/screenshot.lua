-- MACPLUS_SHOTS="60,120,..." : at those emulated seconds, write the Plus
-- screen (512x342x1 at 0x3FA700) to shot-<t>.pbm in the current directory.
local times = {}
for t in string.gmatch(os.getenv("MACPLUS_SHOTS") or "", "[^,]+") do times[tonumber(t)] = true end
local taken = {}
macplus_shot_sub = emu.add_machine_frame_notifier(function()
	local s = manager.machine.time.seconds
	if times[s] and not taken[s] then
		taken[s] = true
		local mem = manager.machine.devices[":maincpu"].spaces["program"]
		local f = io.open(string.format("shot-%d.pbm", s), "wb")
		f:write("P4\n512 342\n")
		local row = {}
		for i = 0, 342 * 64 - 1 do
			row[#row + 1] = string.char(mem:read_u8(0x3FA700 + i))
			if #row == 64 then f:write(table.concat(row)); row = {} end
		end
		f:close()
		print("[shot] t=" .. s)
	end
end)
-- MACPLUS_SHOTS_FAST="FROM:TO:N" : from emulated second FROM to TO, a
-- screenshot every N frames, to shot-f<frame>.pbm (only when the screen
-- changed since the last one), to watch drawing happen.
local fast = os.getenv("MACPLUS_SHOTS_FAST")
if fast then
	local from, to, every = fast:match("([%d.]+):([%d.]+):(%d+)")
	from, to, every = tonumber(from), tonumber(to), tonumber(every)
	local frame, last = 0, nil
	macplus_fast_sub = emu.add_machine_frame_notifier(function()
		local t = manager.machine.time:as_double()
		if t < from or t > to then return end
		frame = frame + 1
		if frame % every ~= 0 then return end
		local mem = manager.machine.devices[":maincpu"].spaces["program"]
		local row = {}
		for i = 0, 342 * 64 - 1 do row[#row + 1] = string.char(mem:read_u8(0x3FA700 + i)) end
		local data = table.concat(row)
		if data == last then return end
		last = data
		local f = io.open(string.format("shot-f%05d.pbm", math.floor(t * 60 + 0.5)), "wb")
		f:write("P4\n512 342\n", data)
		f:close()
	end)
end
-- MACPLUS_SNAPS="t,t,...": at those emulated seconds, MAME's own snapshot of
-- the screen as shown (the page the video's showing: a game's page flipping,
-- the main buffer above reads the one being drawn half the time), to
-- snap/ (MAME's snapshot directory)
local snaps = {}
for t in string.gmatch(os.getenv("MACPLUS_SNAPS") or "", "[^,]+") do snaps[tonumber(t)] = true end
local snapped = {}
macplus_snap_sub = emu.add_machine_frame_notifier(function()
	local s = manager.machine.time.seconds
	if snaps[s] and not snapped[s] then
		snapped[s] = true
		manager.machine.video:snapshot()
		print("[snap] t=" .. s)
	end
end)
