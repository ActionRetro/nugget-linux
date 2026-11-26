-- MACPLUS_DISK2=path: when the disk in flop1 is ejected, insert this one
-- (after MACPLUS_SWAP_DELAY emulated seconds, default 3), like a user would.
local disk2 = os.getenv("MACPLUS_DISK2")
local delay = tonumber(os.getenv("MACPLUS_SWAP_DELAY") or "3")
local ejected_at, done
macplus_swap_sub = emu.add_machine_frame_notifier(function()
	if not disk2 or done then return end
	local img = manager.machine.images["flop1"]
	if not img then
		for tag, i in pairs(manager.machine.images) do
			if i.brief_instance_name == "flop1" then img = i end
		end
	end
	if not img then return end
	local t = manager.machine.time.seconds
	if not img.exists then
		ejected_at = ejected_at or t
		if t - ejected_at >= delay then
			img:load(disk2)
			done = true
			print(string.format("[swap] t=%d disk 1 ejected at %d, inserted %s", t, ejected_at, disk2))
		end
	end
end)
