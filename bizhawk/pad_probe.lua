-- pad_probe.lua: does a scripted press reach the game? Hold Start on the
-- title (from frame 4000, 30 frames) and log the raw pad word 0x060A2358
-- (active low, docs/input.md) and the Start hold counter 0x060A0D2E every
-- frame around it. Verification only.
--
--   scripts/run-bizhawk.ps1 -Lua bizhawk/pad_probe.lua -Wait

local script_dir = debug.getinfo(1, "S").source:match("^@?(.*[\\/])") or "./"
local sat = dofile(script_dir .. "satlib.lua")
sat.outdir = script_dir .. "out/"
if not sat.init() then client.exit() end

for frame = 1, 4100 do
	local press = {}
	if frame >= 4000 and frame < 4030 then press.Start = true end
	joypad.set(press, 1)
	emu.frameadvance()
	if frame >= 3995 and frame <= 4045 and frame % 5 == 0 then
		local j = joypad.get(1)
		sat.log(string.format("f%d start=%s raw=%04X hold[Start]=%d scene=%d", frame,
			tostring(j.Start), sat.read16(0x060A2358), sat.read16(0x060A0D2E) & 0xFFFF,
			sat.read32(0x0609E5A4)))
		client.screenshot(string.format("%spp_%05d.png", sat.outdir, frame))
	end
end
sat.log("pad_probe: done")
client.exit()
