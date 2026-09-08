-- gw_probe2.lua: the original's Great Wall stage 0 with one match removed:
-- as gw_probe.lua to the game, then from the built wall the cursor is
-- driven (2 px a frame) from its home (120, 108) to the tile at row 2
-- column 12 (click 140, 83) and picked, then to row 1 column 17 (click
-- 180, 63) and picked -- faces 54 and 55 of the deal shhost gwpairs lists
-- for the dumped RNG -- and the cell grid is dumped every frame for 200
-- frames from the second pick, with a screenshot every 10, to diff
-- against `shhost gwsim 0 gw_rng_0110.bin 85 55 200`. Verification only.
--
--   scripts/run-bizhawk.ps1 -Lua bizhawk/gw_probe2.lua -Wait

local script_dir = debug.getinfo(1, "S").source:match("^@?(.*[\\/])") or "./"
local sat = dofile(script_dir .. "satlib.lua")
sat.outdir = script_dir .. "out/"
if not sat.init() then client.exit() end

local title_presses = { { 600, "Start" }, { 700, "Down" }, { 800, "A" } }
local sel_presses = { { 150, "Right" }, { 300, "A" }, { 500, "A" }, { 700, "A" }, { 900, "A" }, { 1100, "A" } }
local map_presses = { }        -- the stage game starts from the map by itself; a press here would land in the game
-- relative to the game's first frame: {start, frames, key}
local game_holds = { { 450, 10, "Right" }, { 460, 12, "Up" }, { 480, 4, "A" },
	{ 500, 20, "Right" }, { 520, 10, "Up" }, { 540, 4, "A" } }
local PICK2 = 540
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
	if g0 then
		for _, h in ipairs(game_holds) do
			if frame >= g0 + h[1] and frame < g0 + h[1] + h[2] then press[h[3]] = true end
		end
	end
	joypad.set(press, 1)
	if scene == 2 and g0 then
		local gm = sat.read32(0x0609E530)
		local gw = gm ~= 0 and sat.read32(gm + 0x18) or 0
		local rel = frame - g0
		if gw ~= 0 and gw >= 0x06000000 then
			local cx, cy = sat.read32(0x0609E4A4), sat.read32(0x0609E4A8)
			local st = string.format("52=%02X 53=%02X 54=%02X 55=%02X 5A=%02X 63A3=%02X 63A5=%02X 63A6=%02X 63B0=%02X 63AC=%08X sel=%02X cur=%d,%d",
				sat.read8(gw + 0x52), sat.read8(gw + 0x53), sat.read8(gw + 0x54), sat.read8(gw + 0x55),
				sat.read8(gw + 0x5A), sat.read8(gw + 0x63A3), sat.read8(gw + 0x63A5), sat.read8(gw + 0x63A6),
				sat.read8(gw + 0x63B0), sat.read32(gw + 0x63AC), sat.read8(gw + 0x638D),
				math.floor(cx / 65536), math.floor(cy / 65536))
			if st ~= last_state and rel >= 440 then
				sat.log(string.format("f%d (g+%d) gw: %s", frame, rel, st))
				last_state = st
			end
			if rel >= PICK2 and rel < PICK2 + 200 then
				sat.dump(gw + 0x67, 9 * 0x8C, string.format("gw2_grid_%04d.bin", rel - PICK2))
			end
			if rel == 110 then
				sat.dump(0x060A0EDA, 2 + 56 * 4, "gw2_rng_0110.bin")
			end
		end
		if rel >= PICK2 - 20 and rel < PICK2 + 200 and rel % 10 == 0 then
			client.screenshot(string.format("%sgw2_%05d.png", sat.outdir, rel - PICK2 + 20))
		end
		if rel > PICK2 + 200 then break end
	end
	emu.frameadvance()
end
sat.log("done")
client.exit()
