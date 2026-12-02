-- boot-linux.lua, plus keys typed on the Lisa's keyboard: LISA_KEYS (MAME's
-- natural keyboard, coded: {ENTER} and the like) at LISA_KEYS_AT seconds
dofile("boot-linux.lua")
local at = tonumber(os.getenv("LISA_KEYS_AT") or "100")
local keys = os.getenv("LISA_KEYS") or "ATI{ENTER}"
local done = false
emu.register_frame_done(function()
  if not done and manager.machine.time.seconds >= at then
    done = true
    manager.machine.natkeyboard:post_coded(keys)
    print("[keys] posted " .. keys)
  end
end)
