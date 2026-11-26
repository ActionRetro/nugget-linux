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
