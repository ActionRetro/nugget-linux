-- The peer lives entirely inside the emulator. Reply to ARP and ICMP
-- echo requests for 192.0.2.1, the address used by ensc-test.sh.
local mac = string.char(2, 0, 0, 0, 0, 1)
local ip = string.char(192, 0, 2, 1)

local function checksum(data)
	local sum = 0
	if #data % 2 ~= 0 then data = data .. "\0" end
	for i = 1, #data, 2 do
		sum = sum + string.unpack(">I2", data, i)
	end
	while sum > 0xffff do sum = (sum & 0xffff) + (sum >> 16) end
	return ~sum & 0xffff
end

return function(frame)
	local from = frame:sub(7, 12)
	local kind = frame:sub(13, 14)
	local payload = frame:sub(15)
	local reply
	if kind == "\x08\x06" and payload:sub(1, 8) == "\0\1\x08\0\6\4\0\1" and
	   payload:sub(25, 28) == ip then
		reply = payload:sub(1, 7) .. "\2" .. mac .. ip .. payload:sub(9, 18)
	elseif kind == "\x08\0" and #payload >= 28 and payload:byte(1) == 0x45 and
	       payload:byte(10) == 1 and payload:sub(17, 20) == ip and
	       payload:byte(21) == 8 and checksum(payload:sub(1, 20)) == 0 then
		local length = string.unpack(">I2", payload, 3)
		if length < 28 or length > #payload then return end
		local request = payload:sub(21, length)
		if checksum(request) ~= 0 then return end
		local echoed = "\0\0\0\0" .. request:sub(5)
		reply = payload:sub(1, 12) .. ip .. payload:sub(13, 16) ..
			"\0\0" .. string.pack(">I2", checksum(echoed)) .. echoed:sub(5)
	end
	if reply then
		local result = from .. mac .. kind .. reply
		return result .. string.rep("\0", math.max(0, 60 - #result))
	end
end
