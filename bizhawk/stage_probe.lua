-- stage_probe.lua: drive the original from the title into the Classic
-- stage game (menu item 1 = the stage game: SelMain, then the map, then
-- GameMain) and screenshot every 60 frames, so the stage HUD (timer bar,
-- panel, P1 / TOP row, StageBoard) can be compared with the port's
-- MODE=stage build. The presses below are a first guess from
-- bizhawk/board_dump.lua's schedule (Start x5 reaches the free mode from
-- item 0); this probe adds a Down before the last Start and then presses
-- A every 150 frames to get through SelMain and the map. Adjust from the
-- shots. Verification only.
--
--   scripts/run-bizhawk.ps1 -Lua bizhawk/stage_probe.lua -Wait

local script_dir = debug.getinfo(1, "S").source:match("^@?(.*[\\/])") or "./"
local sat = dofile(script_dir .. "satlib.lua")
sat.outdir = script_dir .. "out/"
if not sat.init() then client.exit() end

local schedule = {
	{ 700, "A" },
	{ 3900, "Start" }, { 4050, "Start" }, { 4200, "Start" }, { 4350, "Start" },
	{ 4420, "Down" }, { 4500, "Start" },
	{ 4700, "A" }, { 4850, "A" }, { 5000, "A" }, { 5150, "A" }, { 5300, "A" }, { 5450, "A" },
}
local UNTIL = 6600

local function press(name)
	joypad.set({ [name] = true }, 1)
end

while true do
	local f = emu.framecount()
	for _, s in ipairs(schedule) do
		if f >= s[1] and f < s[1] + 10 then press(s[2]) end
	end
	if f >= 4400 and f % 60 == 0 then
		client.screenshot(sat.outdir .. string.format("sg_%05d.png", f))
		sat.log(string.format("f%d scene=%X free=%X mode=%X stage=%X", f,
			sat.read32(0x0609E5A4), sat.read32(0x0609E5B0), sat.read32(0x0609E5A8), sat.read32(0x0609E5B8)))
	end
	if f == 6000 then
		-- the stage game's palette banks, for the picture tint (docs/gfx_engine.md)
		sat.dump(0x0609ED26, 0x1000, "sg_cram_shadow_in.bin")
		sat.dump(0x0609FD26, 0x1000, "sg_cram_shadow.bin")
		sat.dump(0x060A0D90, 0x40, "sg_options.bin")
		sat.log(string.format("f%d picflag=%X", f, sat.read8(0x0609E58E)))
	end
	if f > UNTIL then break end
	emu.frameadvance()
end
client.exit()
