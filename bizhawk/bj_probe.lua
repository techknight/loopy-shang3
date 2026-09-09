-- bj_probe.lua: the original's Beijing (mode 2) from power-on: a button
-- through the backup-RAM message, the title's ARCADE MODE, the select's
-- Beijing (Down, A: the 2x2 grid's lower left), 1 PLAYER (A), START (A), then the map's
-- stage starts by itself and the game (scene 2): the Beijing task's work
-- is found through GameMain's +0x18; its cell grid (+0x5B, 10 rows x 17
-- cells x 5 bytes {state, sub-step, face, copy state, copy face}), header
-- bytes and player block are logged / dumped every 10 frames for the
-- first 900 frames (the deal, the spiral build-up, the auto-removals),
-- with a screenshot every 30; the RNG is dumped around GameMain's frame
-- 100 for the deal's replay; the records (+0x458, 144 x 16) and the hint
-- bytes (+0x63A4, 144 x 4) at 300 and 900. Verification only.
--
--   scripts/run-bizhawk.ps1 -Lua bizhawk/bj_probe.lua -Wait

local script_dir = debug.getinfo(1, "S").source:match("^@?(.*[\\/])") or "./"
local sat = dofile(script_dir .. "satlib.lua")
sat.outdir = script_dir .. "out/"
if not sat.init() then client.exit() end

local title_presses = { { 600, "Start" }, { 700, "Down" }, { 800, "A" } }
local sel_presses = { { 150, "Down" }, { 300, "A" }, { 500, "A" }, { 700, "A" }, { 900, "A" }, { 1100, "A" } }
local map_presses = { }
local game_presses = { { 1000, "Start" }, { 1100, "B" } }
local last_scene = -1
local t0, s0, m0, g0 = nil, nil, nil, nil
local seen8 = false
local last_state = ""

for frame = 1, 14000 do
	local press = {}
	local scene = sat.read32(0x0609E5A4)
	if scene ~= last_scene then
		sat.log(string.format("f%d scene %d mode %d stage %d", frame, scene, sat.read32(0x0609E5A8), sat.read16(0x0609E5B8)))
		last_scene = scene
		if scene == 8 then seen8 = true end
		if scene == 0 and seen8 and not t0 then t0 = frame end
		if scene == 5 and not s0 then s0 = frame end
		if scene == 6 and not m0 then m0 = frame end
		if scene == 2 and not g0 then g0 = frame end
	end
	if scene == 8 and frame % 300 == 0 then press["A"] = true end
	local function sched(list, base)
		if base then
			for _, s in ipairs(list) do
				if frame >= base + s[1] and frame < base + s[1] + 4 then press[s[2]] = true end
			end
		end
	end
	sched(title_presses, t0)
	sched(sel_presses, s0)
	sched(map_presses, m0)
	sched(game_presses, g0)
	joypad.set(press, 1)
	-- the map (scene 6): its screens for the mode's palette and frame
	if scene == 6 and m0 and (frame - m0) % 40 == 0 and frame - m0 <= 240 then
		client.screenshot(string.format("%sbjmap_%04d.png", sat.outdir, frame - m0))
	end
	if scene == 2 and g0 then
		local gm = sat.read32(0x0609E530)
		local bj = gm ~= 0 and sat.read32(gm + 0x18) or 0
		local rel = frame - g0
		if bj ~= 0 and bj >= 0x06000000 then
			local st = string.format("52=%02X 53=%02X 54=%02X 55=%02X 56=%02X 57=%02X 58=%02X 59=%02X 5A=%02X 50=%04X 4C=%04X 4E=%04X 662C=%04X 662E=%04X 6630=%04X 6632=%04X 6634=%02X 6635=%02X p0=%02X/%04X/%02X,%02X/%02X/%02X/%02X/%02X/%02X",
				sat.read8(bj + 0x52), sat.read8(bj + 0x53), sat.read8(bj + 0x54), sat.read8(bj + 0x55),
				sat.read8(bj + 0x56), sat.read8(bj + 0x57), sat.read8(bj + 0x58), sat.read8(bj + 0x59),
				sat.read8(bj + 0x5A), sat.read16(bj + 0x50), sat.read16(bj + 0x4C), sat.read16(bj + 0x4E),
				sat.read16(bj + 0x662C), sat.read16(bj + 0x662E), sat.read16(bj + 0x6630), sat.read16(bj + 0x6632),
				sat.read8(bj + 0x6634), sat.read8(bj + 0x6635),
				sat.read8(bj + 0x65E4 + 0x1A), sat.read16(bj + 0x65E4 + 0x18), sat.read8(bj + 0x65E4 + 0x1B), sat.read8(bj + 0x65E4 + 0x1C),
				sat.read8(bj + 0x65E4 + 0x1D), sat.read8(bj + 0x65E4 + 0x1E), sat.read8(bj + 0x65E4 + 0x1F), sat.read8(bj + 0x65E4 + 0x21), sat.read8(bj + 0x65E4 + 0x22))
			local key = string.gsub(st, "662C=%x+ 662E=%x+ 6630=%x+ 6632=%x+ ", "")
			if key ~= last_state then
				sat.log(string.format("f%d (g+%d) bj=%08X %s", frame, rel, bj, st))
				last_state = key
			end
			if rel % 10 == 0 and rel <= 900 then
				sat.dump(bj + 0x5B, 10 * 17 * 5, string.format("bj_grid_%04d.bin", rel))
			end
			if rel == 300 or rel == 900 then
				sat.dump(bj + 0x458, 144 * 16, string.format("bj_records_%04d.bin", rel))
				sat.dump(bj + 0x63A4, 144 * 4, string.format("bj_hints_%04d.bin", rel))
				sat.dump(bj + 0x6308, 0x90, string.format("bj_kinds_%04d.bin", rel))
			end
		end
		if rel == 0 or rel == 90 or rel == 110 or rel == 300 then
			sat.dump(0x060A0EDA, 2 + 56 * 4, string.format("bj_rng_%04d.bin", rel))
		end
		if rel % 30 == 0 and rel <= 1200 then
			client.screenshot(string.format("%sbj_%05d.png", sat.outdir, rel))
		end
		if rel > 1300 then break end
	end
	emu.frameadvance()
end
sat.log("done")
client.exit()
