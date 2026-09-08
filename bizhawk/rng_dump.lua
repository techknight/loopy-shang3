-- rng_dump.lua: dump the original's RNG state (docs/disasm.md "Random
-- numbers": 56 longwords at 0x060A0EDC, the index at 0x060A0EDA) once the
-- program has booted and seeded it, and again every 300 frames, so the
-- port's src/rng.c can be checked against the real table. Verification
-- only.
--
--   scripts/run-bizhawk.ps1 -Lua bizhawk/rng_dump.lua -Wait

local script_dir = debug.getinfo(1, "S").source:match("^@?(.*[\\/])") or "./"
local sat = dofile(script_dir .. "satlib.lua")
sat.outdir = script_dir .. "out/"

if not sat.init() then
	sat.log("no usable memory domains")
	client.exit()
end

local seen_program = false
local dumps = 0
for frame = 1, 3600 do
	emu.frameadvance()
	if not seen_program and frame % 30 == 0 then
		if sat.read32(0x06010000) == 0xD0036F03 then
			seen_program = true
			sat.log(string.format("program present at frame %d", emu.framecount()))
		end
	end
	if seen_program and frame % 300 == 0 then
		local idx = sat.read16(0x060A0EDA)
		sat.log(string.format("f%d rng index=%d x[1..4]=%08X %08X %08X %08X",
			emu.framecount(), idx, sat.read32(0x060A0EE0), sat.read32(0x060A0EE4),
			sat.read32(0x060A0EE8), sat.read32(0x060A0EEC)))
		sat.dump(0x060A0EDA, 2 + 56 * 4, string.format("rng_f%05d.bin", emu.framecount()))
		dumps = dumps + 1
		if dumps >= 6 then break end
	end
end
sat.log("rng_dump: done")
client.exit()
