-- MACPLUS_PRINTER_BAUD=19200: set the printer-port null modem's baud rate.
local want = os.getenv("MACPLUS_PRINTER_BAUD")
local done = false
macplus_baud_sub = emu.add_machine_frame_notifier(function()
	if done or not want then return end
	done = true
	for tag, port in pairs(manager.machine.ioport.ports) do
		if tag:find("printer") and (tag:find("RS232_TXBAUD") or tag:find("RS232_RXBAUD")) then
			for name, field in pairs(port.fields) do
				for value, label in pairs(field.settings) do
					if label == want then
						field.user_value = value
						print(string.format("[baud] %s = %s", tag, label))
					end
				end
			end
		end
	end
end)
