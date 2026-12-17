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

-- MAC030_FLOP="t:file": that floppy put in the internal drive at t (the ROM
-- ejects at startup a disk it can't start from: in after Linux is up)
local ft, ff = string.match(os.getenv("MAC030_FLOP") or "", "(%d+):(.+)")
local flopped = false
mac030_flop_sub = emu.add_machine_frame_notifier(function()
	if ft and not flopped and manager.machine.time.seconds >= tonumber(ft) then
		flopped = true
		for tag, img in pairs(manager.machine.images) do
			if string.find(tag, "fdc:0") then
				print("[flop] " .. tag .. " " .. tostring(img:load(ff)))
			end
		end
	end
end)

-- MAC030_MOUSE="t:dx:dy:b;...": the ADB mouse itself, as a hand's -- at
-- each emulated time t (seconds, fractions too), moved by dx, dy and its
-- button b (1 down, 0 up). The desktop's own script (NUGDESK_SCRIPT)
-- moves its pointer without the mouse; this goes the mouse's way, through
-- the kernel and /dev/input/mice.
local msteps = {}
for t, dx, dy, b in string.gmatch(os.getenv("MAC030_MOUSE") or "", "([%d%.]+):(-?%d+):(-?%d+):(%d)") do
	msteps[#msteps + 1] = { t = tonumber(t), dx = tonumber(dx), dy = tonumber(dy), b = tonumber(b) }
end
if #msteps > 0 then
	local function field(port)
		local p = manager.machine.ioport.ports[port]
		for name, f in pairs(p.fields) do
			if not name:find("Button 1") then return f end
		end
	end
	local fb, fx, fy = field(":macadb:MOUSE0"), field(":macadb:MOUSE1"), field(":macadb:MOUSE2")
	local mx, my, k = 0, 0, 1
	mac030_mouse_sub = emu.add_machine_frame_notifier(function()
		local s = manager.machine.time.seconds
		while k <= #msteps and s >= msteps[k].t do
			mx, my = mx + msteps[k].dx, my + msteps[k].dy
			fx:set_value(mx % 256)
			fy:set_value(my % 256)
			fb:set_value(msteps[k].b)
			k = k + 1
		end
	end)
end
