local mem = manager.machine.devices[":maincpu"].spaces["program"]
local n, t0, tl = 0, nil, nil
macplus_tx_tap = mem:install_write_tap(0xBFFFFE, 0xBFFFFF, "txtime", function(o, d, m)
	if (m & 0xff) == 0 then return end
	local t = manager.machine.time:as_double()
	n = n + 1
	if n == 50 then t0 = t end
	if n == 550 then print(string.format("[txtime] %.1f us/char -> ~%.0f baud", (t - t0) / 500 * 1e6, 10 / ((t - t0) / 500))) end
end)
