-- The Mac's keyboard, read while MAME's window has the focus, made what a
-- terminal sends and appended to LISA_KEYS_FILE, which lisa/keys.py sends
-- on to the Lisa's Serial B (lisa/demo.sh: MAME's own Lisa keyboard gives
-- a key each 1.5 s). Shift for the shifted characters; Control or Command
-- with a letter, its control character (the Lisa's Command keys); Option
-- (Alt) with a key, Escape first (the desktop's Option keys); the arrows
-- as ESC [ A..D; held, a key repeats (after 0.5 s, 20 a second).
-- LISA_MOUSE_LOG: once a second, how far MAME saw the Mac's mouse move.
-- LISA_HOSTMOUSE: the Mac's mouse moves the Lisa's (and its button): in a
-- window, MAME saw it move, but its own mapping never reached the Lisa's
-- quadrature mouse -- set here as LISA_MOUSE does, a pixel a count.

local out = os.getenv("LISA_KEYS_FILE")
if not out then return end
local f = assert(io.open(out, "ab"))
local inp = manager.machine.input

local keys = {}		-- { code, plain, shifted }
local function key(tok, plain, shifted)
	local c = inp:code_from_token("KEYCODE_" .. tok)
	if c then keys[#keys + 1] = { code = c, plain = plain, shifted = shifted or plain } end
end
for i = 0, 25 do
	local l = string.char(97 + i)
	key(string.upper(l), l, string.upper(l))
end
local digits = { ["0"] = ")", ["1"] = "!", ["2"] = "@", ["3"] = "#", ["4"] = "$",
	["5"] = "%", ["6"] = "^", ["7"] = "&", ["8"] = "*", ["9"] = "(" }
for d, s in pairs(digits) do key(d, d, s) end
key("SPACE", " ")
key("ENTER", "\r")
key("ENTERPAD", "\r")
key("BACKSPACE", "\127")
key("TAB", "\t")
key("ESC", "\27")
key("MINUS", "-", "_")
key("EQUALS", "=", "+")
key("OPENBRACE", "[", "{")
key("CLOSEBRACE", "]", "}")
key("BACKSLASH", "\\", "|")
key("COLON", ";", ":")
key("QUOTE", "'", "\"")
key("TILDE", "`", "~")
key("COMMA", ",", "<")
key("STOP", ".", ">")
key("SLASH", "/", "?")
key("UP", "\27[A")
key("DOWN", "\27[B")
key("RIGHT", "\27[C")
key("LEFT", "\27[D")
key("DEL", "\27[3~")

local function mod(...)
	local cs = {}
	for _, t in ipairs({ ... }) do
		local c = inp:code_from_token("KEYCODE_" .. t)
		if c then cs[#cs + 1] = c end
	end
	return function()
		for _, c in ipairs(cs) do if inp:code_pressed(c) then return true end end
		return false
	end
end
local shift = mod("LSHIFT", "RSHIFT")
local control = mod("LCONTROL", "RCONTROL", "LWIN", "RWIN")	-- (Command too)
local option = mod("LALT", "RALT")

local function text(k)
	local s = shift() and k.shifted or k.plain
	if control() and #s == 1 and s:match("%a") then
		s = string.char(string.byte(string.upper(s)) - 64)
	end
	if option() then s = "\27" .. s end
	return s
end

local down, next_at = {}, {}
local mx, my, mlast = 0, 0, 0
local mlog = os.getenv("LISA_MOUSE_LOG") and io.open(os.getenv("LISA_MOUSE_LOG"), "a")
local cx = inp:code_from_token("MOUSECODE_1_XAXIS")
local cy = inp:code_from_token("MOUSECODE_1_YAXIS")

-- the Lisa's mouse: its two axes and its button
local qx, qy, qb, vx, vy, rx, ry = nil, nil, nil, 0, 0, 0, 0
if os.getenv("LISA_HOSTMOUSE") then
	local tx = manager.machine.ioport:token_to_input_type("P1_MOUSE_X")
	local ty = manager.machine.ioport:token_to_input_type("P1_MOUSE_Y")
	for _, port in pairs(manager.machine.ioport.ports) do
		for name, fl in pairs(port.fields) do
			if fl.type == tx then qx = fl elseif fl.type == ty then qy = fl
			elseif name == "Mouse Button 1" then qb = fl end
		end
	end
	print("[mackeys] the Mac's mouse to the Lisa's: " .. tostring(qx ~= nil and qy ~= nil))
end
local cb = inp:code_from_token("MOUSECODE_1_BUTTON1")

lisa_keys_frame = emu.add_machine_frame_notifier(function()
	local now = manager.machine.time:as_double()
	local sent = false
	for i, k in ipairs(keys) do
		if inp:code_pressed(k.code) then
			if not down[i] then
				down[i] = true
				next_at[i] = now + 0.5
				f:write(text(k))
				sent = true
			elseif now >= next_at[i] then
				next_at[i] = now + 0.05
				f:write(text(k))
				sent = true
			end
		else
			down[i] = false
		end
	end
	if sent then f:flush() end
	if qx and qy and cx and cy then		-- (512 a pixel: the rest kept)
		rx = rx + inp:code_value(cx)
		ry = ry + inp:code_value(cy)
		local dx, dy = rx // 512, ry // 512
		rx, ry = rx - dx * 512, ry - dy * 512
		if dx ~= 0 then vx = vx + dx; qx:set_value(vx & 0xfff) end
		if dy ~= 0 then vy = vy + dy; qy:set_value(vy & 0xfff) end
		if qb and cb then qb:set_value(inp:code_pressed(cb) and 1 or 0) end
	end
	if mlog and cx and cy then
		mx = mx + math.abs(inp:code_value(cx)) // 512
		my = my + math.abs(inp:code_value(cy)) // 512
		if now - mlast >= 1 then
			mlog:write(string.format("%.0f mouse %d %d\n", now, mx, my))
			mlog:flush()
			mx, my, mlast = 0, 0, now
		end
	end
end)
print("[mackeys] the Mac's keys to " .. out)
