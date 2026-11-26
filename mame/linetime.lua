dofile("boot-linux.lua")
-- timestamp each console line written to SCC channel A data
local mem = manager.machine.devices[":maincpu"].spaces["program"]
local line = {}
macplus_linetime_tap = mem:install_write_tap(0xBFFFFE, 0xBFFFFF, "linetime",
	function(offset, data, mask)
		if (mask & 0xff) == 0 then return end
		local c = data & 0xff
		if c == 10 then
			print(string.format("[%7.2f] %s", manager.machine.time:as_double(), table.concat(line)))
			line = {}
		elseif c ~= 13 then
			line[#line + 1] = string.char(c)
		end
	end)
