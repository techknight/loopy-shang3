-- nbg2_dump.lua: drive the original into the Classic free mode (the same
-- schedule as board_dump.lua) and, once the board is up, dump what the
-- port's NBG2/CRAM reading has to match: the NBG2 pattern-name table, the
-- colour RAM, the library's register shadow block, the stage globals and
-- a screenshot. Verification only.
--
--   scripts/run-bizhawk.ps1 -Lua bizhawk/nbg2_dump.lua -Wait
--
-- Outputs (out/): nbg2_pn.bin (0x25E18000 + 0x2000: PN rows 0..31 of 64
-- u32), nbg2_cells.bin (0x25E00000 + 0x8000: the cell area), cram.bin
-- (0x25F00000 + 0x1000), vdp2_shadow.bin (0x060A36C4 + 0x80), cram_shadow.bin
-- (0x0609FD26 + 0x1000), globals in log.txt, nbg2.png.

local script_dir = debug.getinfo(1, "S").source:match("^@?(.*[\\/])") or "./"
local sat = dofile(script_dir .. "satlib.lua")
sat.outdir = script_dir .. "out/"
if not sat.init() then client.exit() end

local schedule = {
	{ 700, "A" },
	{ 3900, "Start" }, { 4050, "Start" }, { 4200, "Start" }, { 4350, "Start" }, { 4500, "Start" },
}
local DUMP_AT = 5400

local function press(name)
	joypad.set({ [name] = true }, 1)
end

local done = false
while not done do
	local f = emu.framecount()
	for _, s in ipairs(schedule) do
		if f >= s[1] and f < s[1] + 10 then press(s[2]) end
	end
	if f % 300 == 0 then
		client.screenshot(sat.outdir .. string.format("nb_%05d.png", f))
		sat.log(string.format("f%d scene=%X free=%X stage=%X style=%X",
			f, sat.read32(0x0609E5A4), sat.read32(0x0609E5B0),
			sat.read32(0x0609E5B8), sat.read32(0x0609E5A0)))
	end
	if f == DUMP_AT then
		client.screenshot(sat.outdir .. "nbg2.png")
		sat.log(string.format("dump at f%d scene=%X free=%X stage=%X style=%X mode=%X",
			f, sat.read32(0x0609E5A4), sat.read32(0x0609E5B0),
			sat.read32(0x0609E5B8), sat.read32(0x0609E5A0), sat.read32(0x0609E5A8)))
		sat.dump(0x25E18000, 0x2000, "nbg2_pn.bin")
		sat.dump(0x25E00000, 0x8000, "nbg2_cells.bin")
		sat.dump(0x25F00000, 0x1000, "cram.bin")
		sat.dump(0x060A36C4, 0x80, "vdp2_shadow.bin")
		sat.dump(0x0609FD26, 0x1000, "cram_shadow.bin")
		sat.dump(0x060A27C4, 0x120, "vdp2_regs_shadow.bin")
		sat.dump(0x25E20000, 0x13000, "rbg0_bitmap.bin")
		sat.dump(0x0609ECE0, 0x40, "fade_records.bin")
		sat.dump(0x060A0E40, 0x40, "options.bin")
		sat.dump(0x0609ED26, 0x1000, "cram_shadow_in.bin")
		done = true
	end
	emu.frameadvance()
end
client.exit()
