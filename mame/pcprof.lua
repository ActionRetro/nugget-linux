-- Boot like boot-linux.lua, and from emulated second PROF_FROM to PROF_TO
-- sample the 68000 PC every frame into pcprof.txt: "pc sr w0 w1 ... w15",
-- the w's being the 16 longwords at the supervisor stack pointer (for callers).
dofile("boot-linux.lua")
local from = tonumber(os.getenv("PROF_FROM") or "90")
local to = tonumber(os.getenv("PROF_TO") or "200")
local out = io.open("pcprof.txt", "w")
pcprof_sub = emu.add_machine_frame_notifier(function()
	local s = manager.machine.time.seconds
	if s >= from and s < to then
		local cpu = manager.machine.devices[":maincpu"]
		local st = cpu.state
		local sp = st["SP"].value
		local mem = cpu.spaces["program"]
		local w = {}
		for i = 0, 15 do w[#w + 1] = string.format("%x", mem:read_u32(sp + 4 * i)) end
		out:write(string.format("%x %x %s\n", st["PC"].value, st["SR"].value, table.concat(w, " ")))
	elseif s >= to and out then
		out:close(); out = nil
	end
end)
