-- boot_watch.lua: does the disc boot under BizHawk's Saturn core, and is
-- A00.BIN where the IP header says (0x06010000)? Prints the memory domains,
-- polls the load address until the program's stub appears, then dumps the
-- first 0x60 bytes and the vector table area for the disassembler's
-- selftest to compare against, screenshots, and exits.
--
--   scripts/run-bizhawk.ps1 -Lua bizhawk/boot_watch.lua -Wait
--
-- Verification only (docs/assets.md "Methodology").

local script_dir = debug.getinfo(1, "S").source:match("^@?(.*[\\/])") or "./"
local sat = dofile(script_dir .. "satlib.lua")
sat.outdir = script_dir .. "out/"
-- (the launcher creates out/)

if not sat.init() then
	sat.log("no usable memory domains; is this the Saturn core?")
	client.exit()
end

local loaded_at = nil
for frame = 1, 1800 do
	emu.frameadvance()
	if frame % 60 == 0 then
		local w0 = sat.read32(0x06010000)
		local w1 = sat.read32(0x0601000C)
		sat.log(string.format("f%d  [06010000]=%08X [0601000C]=%08X  vec[0]=%08X",
			emu.framecount(), w0, w1, sat.read32(0x06000000)))
		-- The C-runtime stub: D003 6F03 ... with [0x0C] = entry 0x06010014.
		if w0 == 0xD0036F03 and w1 == 0x06010014 and not loaded_at then
			loaded_at = emu.framecount()
			sat.log(string.format("A00.BIN present at 0x06010000 by frame %d", loaded_at))
			sat.dump(0x06010000, 0x100, "a00_head.bin")
			sat.dump(0x06000000, 0x400, "vectors.bin")
		end
	end
	if loaded_at and emu.framecount() > loaded_at + 600 then
		break
	end
end

client.screenshot(sat.outdir .. "boot.png")
sat.log(loaded_at and "boot_watch: OK" or "boot_watch: A00.BIN never appeared")
client.exit()
