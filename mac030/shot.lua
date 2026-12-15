-- MAC030_SHOTS="5,10,...": MAME's own snapshot of the screen at those
-- emulated seconds, into the snapshot directory (run-mame.sh's OUT), as
-- shot-<t>.png
local times = {}
for t in string.gmatch(os.getenv("MAC030_SHOTS") or "", "[^,]+") do times[tonumber(t)] = true end
local taken = {}
mac030_shot_sub = emu.add_machine_frame_notifier(function()
	local s = manager.machine.time.seconds
	if times[s] and not taken[s] then
		taken[s] = true
		manager.machine.video:snapshot()
		print("[shot] t=" .. s)
	end
end)

-- MAC030_KEYS="t:text;t:text": typed at those emulated seconds (MAME's
-- natural keyboard: through the ADB keyboard, as a person's), \r Return
local keys = {}
for t, s in string.gmatch(os.getenv("MAC030_KEYS") or "", "(%d+):([^;]*)") do
	keys[tonumber(t)] = s:gsub("\\r", "\r")
end
local typed = {}
mac030_key_sub = emu.add_machine_frame_notifier(function()
	local s = manager.machine.time.seconds
	if keys[s] and not typed[s] then
		typed[s] = true
		manager.machine.natkeyboard:post(keys[s])
		print("[keys] t=" .. s)
	end
end)
