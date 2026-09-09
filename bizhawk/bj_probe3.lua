-- bj_probe3.lua: the original's Beijing stage 0 with a slide that ends in a
-- collision match (shhost bjdeal ... find: the tile at row 0 column 9,
-- face 66, pushed down two cells meets its kind; four tiles die): as
-- bj_probe.lua into the game, then once play begins (state 2, nothing
-- dying) the cursor is steered (2 px a frame) onto the tile at row 1
-- column 2 (screen 67, 64: face 20 of the dumped deal, slidable to the
-- right per shhost bjdeal ... slide 1), A is held 20 frames, then Right
-- with it for 40 frames, then both released; from the A press the grid
-- (+0x5B, 850 bytes), the player block and the cursor are dumped /
-- logged every frame for 200 frames, with a screenshot every 5. Answers
-- whether the cursor follows the pushed tile and gives the slide's
-- frame-by-frame states to diff against `shhost bjdeal ... slide`.
-- Verification only.
--
--   scripts/run-bizhawk.ps1 -Lua bizhawk/bj_probe2.lua -Wait

local script_dir = debug.getinfo(1, "S").source:match("^@?(.*[\\/])") or "./"
local sat = dofile(script_dir .. "satlib.lua")
sat.outdir = script_dir .. "out/"
if not sat.init() then client.exit() end

local title_presses = { { 600, "Start" }, { 700, "Down" }, { 800, "A" } }
local sel_presses = { { 150, "Down" }, { 300, "A" }, { 500, "A" }, { 700, "A" }, { 900, "A" }, { 1100, "A" } }
local TX, TY = 179, 44
local last_scene = -1
local t0, s0, g0 = nil, nil, nil
local seen8 = false
local play0 = nil          -- the frame play was seen
local press0 = nil         -- the frame A went down
local last_state = ""

for frame = 1, 20000 do
	local press = {}
	local scene = sat.read32(0x0609E5A4)
	if scene ~= last_scene then
		sat.log(string.format("f%d scene %d mode %d stage %d", frame, scene, sat.read32(0x0609E5A8), sat.read16(0x0609E5B8)))
		last_scene = scene
		if scene == 8 then seen8 = true end
		if scene == 0 and seen8 and not t0 then t0 = frame end
		if scene == 5 and not s0 then s0 = frame end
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
	local bj = 0
	if scene == 2 and g0 then
		local gm = sat.read32(0x0609E530)
		bj = gm ~= 0 and sat.read32(gm + 0x18) or 0
		if bj < 0x06000000 then bj = 0 end
	end
	if bj ~= 0 then
		local st = sat.read8(bj + 0x52)
		local cx, cy = math.floor(sat.read32(0x0609E4A4) / 65536), math.floor(sat.read32(0x0609E4A8) / 65536)
		if st == 2 and sat.read8(bj + 0x6635) == 0 and not play0 then play0 = frame; sat.log(string.format("f%d play", frame)) end
		if not press0 and frame % 60 == 0 then
			sat.log(string.format("f%d st=%02X 6635=%02X cur=%d,%d play0=%s", frame, st, sat.read8(bj + 0x6635), cx, cy, tostring(play0)))
		end
		if play0 and not press0 and frame - play0 > 3000 then break end
		if play0 and not press0 then
			-- steer the cursor onto the tile, then press
			if frame - play0 > 90 then
				if cx > TX + 1 then press["Left"] = true elseif cx < TX - 1 then press["Right"] = true end
				if cy > TY + 1 then press["Up"] = true elseif cy < TY - 1 then press["Down"] = true end
				if math.abs(cx - TX) <= 2 and math.abs(cy - TY) <= 2 then press0 = frame end
			end
		end
		if press0 then
			local rel = frame - press0
			if rel < 60 then press["A"] = true end
			if rel >= 20 and rel < 60 then press["Down"] = true end
			local p = bj + 0x65E4
			local s = string.format("52=%02X 55=%02X 5A=%02X 6635=%02X cur=%d,%d picking=%02X | picked=%04X dir=%02X col=%02X row=%02X req=%02X phase=%02X speed=%02X sel=%02X moved=%02X drag=%08X",
				st, sat.read8(bj + 0x55), sat.read8(bj + 0x5A), sat.read8(bj + 0x6635), cx, cy, sat.read8(0x0609E4A4 + 0x14),
				sat.read16(p + 0x18), sat.read8(p + 0x1A), sat.read8(p + 0x1B), sat.read8(p + 0x1C), sat.read8(p + 0x1D),
				sat.read8(p + 0x1E), sat.read8(p + 0x1F), sat.read8(p + 0x21), sat.read8(p + 0x22), sat.read32(p + 8))
			if s ~= last_state then
				sat.log(string.format("f%d (p+%d) %s", frame, rel, s))
				last_state = s
			end
			if rel < 260 then
				sat.dump(bj + 0x5B, 10 * 17 * 5, string.format("bjm_grid_%04d.bin", rel))
				if rel % 5 == 0 then client.screenshot(string.format("%sbjm_%04d.png", sat.outdir, rel)) end
			else
				break
			end
		end
	end
	joypad.set(press, 1)
	emu.frameadvance()
end
sat.log("done")
client.exit()
