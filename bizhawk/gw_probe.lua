-- gw_probe.lua: the original's Great Wall (mode 1) from power-on: a button
-- through the backup-RAM message, the title's ARCADE MODE, the select's
-- Great Wall (Right, A), 1 PLAYER (A), START (A), the map's stage (A),
-- then the game (scene 2): the Greatwall task's work is found through
-- GameMain's +0x18 and its cell grid (+0x67, 9 rows x 35 cells x 4 bytes),
-- header bytes and player blocks are dumped every 10 frames for the first
-- 900 frames (the deal, the build-up, the first collapse), with a
-- screenshot every 30. Then Start (the pause) and B, and a few picks at
-- the cursor's resting place. Verification only.
--
--   scripts/run-bizhawk.ps1 -Lua bizhawk/gw_probe.lua -Wait

local script_dir = debug.getinfo(1, "S").source:match("^@?(.*[\\/])") or "./"
local sat = dofile(script_dir .. "satlib.lua")
sat.outdir = script_dir .. "out/"
if not sat.init() then client.exit() end

local title_presses = { { 600, "Start" }, { 700, "Down" }, { 800, "A" } }
-- Right to Great Wall; the picks: the rules, the confirm (1 PLAYER), the players, START
local sel_presses = { { 150, "Right" }, { 300, "A" }, { 500, "A" }, { 700, "A" }, { 900, "A" }, { 1100, "A" } }
local map_presses = { { 700, "A" } }
local game_presses = { { 1000, "Start" }, { 1100, "B" }, { 1300, "A" }, { 1500, "Right" }, { 1600, "A" }, { 1800, "Down" }, { 1900, "A" } }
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
	if scene == 6 and m0 and (frame - m0) % 40 == 0 and frame - m0 <= 240 then
		client.screenshot(string.format("%sgwmap_%04d.png", sat.outdir, frame - m0))
	end
	if scene == 2 and g0 then
		local gm = sat.read32(0x0609E530)
		local gw = gm ~= 0 and sat.read32(gm + 0x18) or 0
		local rel = frame - g0
		if gw ~= 0 and gw >= 0x06000000 then
			local st = string.format("52=%02X 53=%02X 54=%02X 55=%02X 56=%02X 57=%02X 58=%02X 59=%02X 5A=%02X 50=%04X 4C=%04X 4E=%04X 639C=%04X 639E=%04X 63A3=%02X 63A5=%02X 63A8=%08X 63AC=%08X 63B0=%02X",
				sat.read8(gw + 0x52), sat.read8(gw + 0x53), sat.read8(gw + 0x54), sat.read8(gw + 0x55),
				sat.read8(gw + 0x56), sat.read8(gw + 0x57), sat.read8(gw + 0x58), sat.read8(gw + 0x59),
				sat.read8(gw + 0x5A), sat.read16(gw + 0x50), sat.read16(gw + 0x4C), sat.read16(gw + 0x4E),
				sat.read16(gw + 0x639C), sat.read16(gw + 0x639E), sat.read8(gw + 0x63A3), sat.read8(gw + 0x63A5),
				sat.read32(gw + 0x63A8), sat.read32(gw + 0x63AC), sat.read8(gw + 0x63B0))
			local key = string.gsub(st, "639C=%x+ 639E=%x+ ", "")
			key = string.gsub(key, "63A8=%x+ 63AC=%x+ ", "")
			if key ~= last_state then
				sat.log(string.format("f%d (g+%d) gw=%08X %s", frame, rel, gw, st))
				last_state = key
			end
			if rel % 10 == 0 and rel <= 900 then
				sat.dump(gw + 0x67, 9 * 0x8C, string.format("gw_grid_%04d.bin", rel))
			end
			if rel == 0 or rel == 300 then
				sat.dump(gw + 0x547, 9 * 35, string.format("gw_facegrid_%04d.bin", rel))
				sat.dump(gw + 0x684, 144 * 12, string.format("gw_records_%04d.bin", rel))
			end
		end
		-- the RNG (index at 0x060A0EDA, the 55 words from 0x060A0EDC) around
		-- GameMain's frame 100, where the mode task deals
		if rel == 0 or rel == 90 or rel == 110 or rel == 300 then
			sat.dump(0x060A0EDA, 2 + 56 * 4, string.format("gw_rng_%04d.bin", rel))
			if rel > 900 and rel % 60 == 0 and rel <= 2400 then
				sat.dump(gw + 0x67, 9 * 0x8C, string.format("gw_grid_%04d.bin", rel))
			end
		end
		if rel % 30 == 0 and rel <= 2400 then
			client.screenshot(string.format("%sgw_%05d.png", sat.outdir, rel))
		end
		if rel > 2400 then break end
	end
	emu.frameadvance()
end
sat.log("done")
client.exit()
