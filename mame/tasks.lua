-- MACPLUS_TASKS_AT=T: at emulated second T, walk the kernel's task list in
-- emulated memory and write each task's pid, state, name and the kernel
-- text addresses on its saved stack (a rough backtrace) to tasks.txt --
-- where everything is blocked, with no kernel debugging built in.
-- Offsets from the kernel build (task_struct: tasks 528, pid 648, comm
-- 900, thread 1116; thread.ksp 0) and System.map-set (init_task, _stext,
-- _etext): rebuild them when the kernel's structures change.
local at = tonumber(os.getenv("MACPLUS_TASKS_AT"))
local sym = {}
for l in io.lines("System.map-set") do
	local a, n = l:match("^(%x+) %a (%S+)$")
	if n == "init_task" or n == "_stext" or n == "_etext" then sym[n] = tonumber(a, 16) end
end
local done = false
macplus_tasks_sub = emu.add_machine_frame_notifier(function()
	if done or manager.machine.time:as_double() < at then return end
	done = true
	local mem = manager.machine.devices[":maincpu"].spaces["program"]
	local f = io.open("tasks.txt", "w")
	local t = sym.init_task
	repeat
		local comm = {}
		for k = 0, 15 do
			local c = mem:read_u8(t + 900 + k)
			if c == 0 then break end
			comm[#comm + 1] = string.char(c)
		end
		local ksp = mem:read_u32(t + 1116)
		local trace = {}
		for k = 0, 255 do
			local w = mem:read_u32(ksp + 4 * k)
			if w >= sym._stext and w < sym._etext then trace[#trace + 1] = string.format("%x", w) end
		end
		f:write(string.format("%d %s state=%d ksp=%x %s\n", mem:read_i32(t + 648),
			table.concat(comm), mem:read_u32(t), ksp, table.concat(trace, " ")))
		t = mem:read_u32(t + 528) - 528
	until t == sym.init_task
	f:close()
	print("[tasks] written")
end)
