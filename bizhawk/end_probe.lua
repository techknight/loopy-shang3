-- end_probe.lua: the original into the Classic stage game with the stage
-- poked to 29 (the last), the board emptied so the stage clear runs into
-- EndMain (scene 7): screenshots every 200 frames through the crawls and
-- every 20 from +4300 (the finale) for 7200 frames, and
-- EndMain's, Candle's, Door's and Fin's work bytes logged as they
-- change. No presses: the ending runs to its own end. Verification only.
--
--   scripts/run-bizhawk.ps1 -Lua bizhawk/end_probe.lua -Wait

local script_dir = debug.getinfo(1, "S").source:match("^@?(.*[\\/])") or "./"
local sat = dofile(script_dir .. "satlib.lua")
sat.outdir = script_dir .. "out/"
if not sat.init() then client.exit() end

local STAGE = 29
local schedule = {
	{ 700, "A" },
	{ 3900, "Start" }, { 4050, "Start" }, { 4200, "Start" }, { 4350, "Start" },
	{ 4420, "Down" }, { 4500, "Start" },
	{ 4700, "A" }, { 4850, "A" }, { 5000, "A" }, { 5150, "A" }, { 5300, "A" }, { 5450, "A" },
}
local END_BODY, CANDLE, DOOR, FIN = 0x06030B70, 0x0603119C, 0x0603140C, 0x060316C4
local poked, cleared = false, false
local game_at, end_at = -1, -1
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
	joypad.set(press, 1)
	local scene = sat.read32(0x0609E5A4)
	if scene ~= last_scene then
		sat.log(string.format("f%d scene %d stage %d", frame, scene, sat.read16(0x0609E5B8)))
		if scene == 2 and game_at < 0 then game_at = frame end
		if scene == 7 and end_at < 0 then end_at = frame end
		last_scene = scene
	end
	if scene == 6 and not poked then
		sat.write16(0x0609E5B8, STAGE)
		if frame % 3 == 0 then poked = true end
	end
	if scene == 2 and game_at >= 0 and frame == game_at + 600 and not cleared then
		local g = sat.read32(0x0609E530)
		local mode = sat.read32(g + 0x18)
		if mode >= 0x06000000 and mode < 0x06100000 then
			local base = mode + 0x5B
			for i = 0, 0xB6C * 4 - 1, 2 do sat.write16(base + i, 0) end
			sat.write8(mode + 0x55, 1)
		end
		cleared = true
	end
	if scene == 7 and end_at >= 0 then
		local e = walk(0x0609E52C, END_BODY)
		local c, d, f = walk(0x0609E544, CANDLE), walk(0x0609E544, DOOR), walk(0x0609E544, FIN)
		local st = ""
		if e then
			st = string.format("end: 0E=%d 10=%d 12=%02X 18=%d 1A=%02X 1B=%02X 1C=%02X", sat.read16(e + 0x0E), sat.read16(e + 0x10),
				sat.read8(e + 0x12), sat.read16(e + 0x18), sat.read8(e + 0x1A), sat.read8(e + 0x1B), sat.read8(e + 0x1C))
		end
		if c then st = st .. string.format(" candle: 4C=%d 4E=%d id=%d", sat.read16(c + 0x4C), sat.read16(c + 0x4E), sat.read16(c + 0x22)) end
		if d then st = st .. string.format(" door: 5C=%d 5E=%d ang=%d", sat.read16(d + 0x5C), sat.read16(d + 0x5E), math.floor(sat.read32(d + 0x50) / 65536)) end
		if f then st = st .. string.format(" fin: 5C=%d 5E=%d id=%d z=%d", sat.read16(f + 0x5C), sat.read16(f + 0x5E), sat.read16(f + 0x22), math.floor(sat.read32(f + 0x48) / 65536)) end
		local key = string.gsub(st, "0E=%d+ 10=%d+ ", "")
		key = string.gsub(key, "4C=%d+ ", "")
		key = string.gsub(key, "5C=%d+ ", "")
		key = string.gsub(key, "ang=%-?%d+", "")
		key = string.gsub(key, "z=%d+", "")
		if key ~= last_state then
			sat.log(string.format("f%d (+%d) %s", frame, frame - end_at, st))
			last_state = key
		end
		local rel = frame - end_at
		if (rel < 4300 and frame % 200 == 0 or rel >= 4300 and frame % 20 == 0) and shots < 260 then
			client.screenshot(string.format("%sen_%05d.png", sat.outdir, frame - end_at))
			shots = shots + 1
		end
	end
	if end_at >= 0 and frame > end_at + 7200 then break end
	emu.frameadvance()
end
sat.log("end_probe: done")
client.exit()
