-- boot-linux.lua, plus the MAME debugger commands in the file
-- LISA_DBG_SCRIPT, a line each, run at LISA_DBG_AT emulated seconds (with
-- -debug -debugger none; logerror output goes to error.log with -log, and
-- its formats are %d: %X logs nothing)
dofile("boot-linux.lua")
local at = tonumber(os.getenv("LISA_DBG_AT") or "0")
local file = os.getenv("LISA_DBG_SCRIPT")
local done = false
lisa_dbgat_sub = emu.add_machine_frame_notifier(function()
  if done or manager.machine.time:as_double() < at then return end
  done = true
  local dbg = manager.machine.debugger
  if not dbg then print("[dbgat] no debugger"); return end
  for c in io.lines(file) do
    print("[dbgat] " .. c)
    dbg:command(c)
  end
end)
