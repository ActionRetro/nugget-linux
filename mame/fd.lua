-- Floppies for driver tests, inserted after Linux is loaded (a disk in the
-- drive at power-on would be booted, or ejected by the ROM if not bootable).
--   MACPLUS_FLOP1="a.dsk b.dsk ..."  internal drive: a at MACPLUS_FLOP_AT
--                                    seconds (default 4), then each time Linux
--                                    ejects a disk, the next one 3 s later
--   MACPLUS_FLOP2="c.dsk ..."        external drive, the same way
-- After the soft reset below, MAME runs this script again: then don't load
-- the kernel (the ROM boots the disk) and don't reset again.
local marker = "fdtest/.reset-done"
local f = io.open(marker, "r")
macplus_after_reset = f ~= nil
if f then f:close() end
-- MACPLUS_NO_KERNEL=1: the Mac boots a floppy in flop1 by itself (fdtest.sh
-- MACPLUS_BOOT_FLOP) instead of having the kernel loaded into RAM.
if not macplus_after_reset and os.getenv("MACPLUS_NO_KERNEL") ~= "1" and not macplus_gui then dofile("boot-linux.lua") end

local at = tonumber(os.getenv("MACPLUS_FLOP_AT") or "4")

local function words(s)
	local t = {}
	for w in (s or ""):gmatch("%S+") do t[#t + 1] = w end
	return t
end

local function image(name)
	for tag, i in pairs(manager.machine.images) do
		if i.brief_instance_name == name then return i end
	end
end

local drives = {
	{ name = "flop1", list = words(os.getenv("MACPLUS_FLOP1")), n = 0 },
	{ name = "flop2", list = words(os.getenv("MACPLUS_FLOP2")), n = 0 },
}

macplus_fd_sub = emu.add_machine_frame_notifier(function()
	local t = manager.machine.time.seconds
	if t < at or macplus_after_reset then return end
	for _, d in ipairs(drives) do
		local img = image(d.name)
		if img and d.n < #d.list then
			if img.exists then
				d.out_at = nil
			else
				d.out_at = d.out_at or t
				if d.n == 0 or t - d.out_at >= 3 then
					d.n = d.n + 1
					img:load(d.list[d.n])
					print(string.format("[fd] t=%.1f %s <- %s", t, d.name, d.list[d.n]))
				end
			end
		elseif img and not img.exists and not d.gone then
			d.gone = true
			print(string.format("[fd] t=%.1f %s ejected, no more disks", t, d.name))
		end
	end
end)

-- MACPLUS_RESET_AT=seconds: soft-reset the Mac then (the disks stay in, as
-- written, without a round trip through the image file), to boot a copy.
local reset_at = not macplus_after_reset and tonumber(os.getenv("MACPLUS_RESET_AT") or "")
macplus_reset_sub = emu.add_machine_frame_notifier(function()
	if reset_at and manager.machine.time.seconds >= reset_at then
		reset_at = nil
		io.open(marker, "w"):close()
		print(string.format("[fd] t=%.1f soft reset", manager.machine.time.seconds))
		manager.machine:soft_reset()
	end
end)
