-- boot-linux.lua (with LISA_PROFILE: nugget-cputest.image), then the CPU
-- test's checksums (lisa/cputest.c: 24 groups, two longs each at $1000,
-- then "CPUT") once it's done: "[cputest] g hi lo"; till then, every 20 s,
-- the first few and the PC ("[cputest-wait]")
dofile("boot-linux.lua")
local told = false
local next_t = 20
lisa_cputest_sub = emu.add_machine_frame_notifier(function()
  if told then return end
  local ram = manager.machine.devices[":mmu"].spaces["ram"]
  local now = manager.machine.time:as_double()
  if ram:read_u32(0x1000 + 24 * 8) ~= 0x43505554 then
    if now >= next_t then
      next_t = now + 20
      local cpu = manager.machine.devices[":maincpu"]
      local sp = cpu.state["SP"].value
      print(string.format("[cputest-wait] %.0f pc %08x sp %08x %08x %08x %08x", now,
        cpu.state["PC"].value, sp, ram:read_u32(0x1000), ram:read_u32(0x1004), ram:read_u32(0x10c0)))
      if os.getenv("CPUTEST_STACK") then
        local t = {}
        for k = 0, 31 do t[#t + 1] = string.format("%08x", ram:read_u32(sp + k * 4)) end
        print("[cputest-stack] " .. table.concat(t, " "))
      end
    end
    return
  end
  told = true
  for g = 0, 23 do
    print(string.format("[cputest] %d %08x %08x", g, ram:read_u32(0x1000 + g * 8), ram:read_u32(0x1004 + g * 8)))
  end
  for c = 0, 7 do
    local b = 0x1200 + c * 16
    print(string.format("[cputest-micro] %d %08x %08x sr %04x %04x", c, ram:read_u32(b), ram:read_u32(b + 4),
      ram:read_u32(b + 8) & 0xffff, ram:read_u32(b + 12) & 0xffff))
    print(string.format("[cputest-micro2] %d %08x %08x g_neg %08x %08x", c, ram:read_u32(b + 0x80),
      ram:read_u32(b + 0x84), ram:read_u32(b + 0x88), ram:read_u32(b + 0x8c)))
  end
  manager.machine:exit()
end)
