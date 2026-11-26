print("lua alive", emu.app_version())
emu.add_machine_frame_notifier(function() if manager.machine.time.seconds > 1 and not X then X=1 print("frame ok", manager.machine.time.seconds) end end)
