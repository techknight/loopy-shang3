-- rank_probe.lua: the original into the Classic stage game, the score
-- poked to 20000 and the timer to two seconds so the time-out, the
-- ContinueBoard's give-up and the GameOver reach RankMain (scene 4) with
-- a ranking entry to name; then a scripted name entry (Right x3, A,
-- Left, A, Right, A, then the 4th slot's < and >). RankMain's and
-- RankNaming's work bytes logged as they change, shots every 10 frames
-- from the scene's start. Verification only.
--
--   scripts/run-bizhawk.ps1 -Lua bizhawk/rank_probe.lua -Wait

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
local naming = { { 120, "Right" }, { 180, "Right" }, { 240, "Right" }, { 320, "A" }, { 400, "Left" }, { 460, "A" },
	{ 540, "Right" }, { 600, "A" }, { 700, "Left" }, { 760, "A" }, { 840, "Right" }, { 900, "A" },
	{ 980, "Right" }, { 1040, "A" } }
local RANK_BODY, NAMING_BODY = 0x0602DBBC, 0x0602E248
local game_at, rank_at = -1, -1
local poked = false
local last_scene, last_state = -1, ""
local shots = 0

local function walk(pool, func)
	local a, hi, n = sat.read32(pool + 4), sat.read32(pool + 8), 0
	while a >= 0x06000000 and a < hi and n < 64 do
		local size = sat.read32(a)
		if size == 0 or size > 0x10000 then return nil end
		if sat.read32(a + 4) == func then return a end
		a = a + size
		n = n + 1
	end
	return nil
end

for frame = 1, 30000 do
	local press = {}
	for _, s in ipairs(schedule) do
		if frame >= s[1] and frame < s[1] + 10 then press[s[2]] = true end
	end
	if rank_at >= 0 then
		for _, s in ipairs(naming) do
			if frame >= rank_at + s[1] and frame < rank_at + s[1] + 4 then press[s[2]] = true end
		end
	end
	joypad.set(press, 1)
	local scene = sat.read32(0x0609E5A4)
	if scene ~= last_scene then
		sat.log(string.format("f%d scene %d", frame, scene))
		if scene == 2 and game_at < 0 then game_at = frame end
		if scene == 4 and rank_at < 0 then rank_at = frame end
		last_scene = scene
	end
	if game_at >= 0 and frame == game_at + 900 and not poked then
		local g = sat.read32(0x0609E530)
		local score = sat.read32(g + 0x40)
		local timer = sat.read32(g + 0x20)
		sat.log(string.format("f%d g %08X score task %08X timer task %08X", frame, g, score, timer))
		if score >= 0x06000000 and score < 0x06100000 then
			sat.write16(score + 0x10, 0)
			sat.write16(score + 0x12, 20000)
		end
		if timer >= 0x06000000 and timer < 0x06100000 then sat.write16(timer + 0x4C, 120) end
		poked = true
	end
	if scene == 4 and rank_at >= 0 then
		local r = walk(0x0609E52C, RANK_BODY)
		local n = walk(0x0609E544, NAMING_BODY)
		local st = ""
		if r then
			st = string.format("rank: 40=%02X 4A=%d 4C=%d 4E=%d P1rank=%d", sat.read8(r + 0x40), sat.read16(r + 0x4A),
				sat.read8(r + 0x4C), sat.read16(r + 0x4E), sat.read8(0x0609E4BB))
		end
		if n then
			st = st .. string.format(" naming: 44=%d 46=%d chars=%d,%d,%d,%d slot=%d held=%d", sat.read16(n + 0x44), sat.read16(n + 0x46),
				sat.read8(n + 0x4A), sat.read8(n + 0x4B), sat.read8(n + 0x4C), sat.read8(n + 0x4D), sat.read16(n + 0x50), sat.read16(n + 0x52))
		end
		local key = string.gsub(st, "4A=%d+ ", "")
		key = string.gsub(key, "4E=%-?%d+ ", "")
		key = string.gsub(key, "held=%-?%d+", "")
		if key ~= last_state then
			sat.log(string.format("f%d (+%d) %s", frame, frame - rank_at, st))
			last_state = key
		end
		if frame % 10 == 0 and shots < 220 then
			client.screenshot(string.format("%srk_%05d.png", sat.outdir, frame - rank_at))
			shots = shots + 1
		end
	end
	if rank_at >= 0 and frame > rank_at + 1700 then break end
	emu.frameadvance()
end
sat.log("rank_probe: done")
client.exit()
