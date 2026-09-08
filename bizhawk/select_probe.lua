-- select_probe.lua: the original into SelMain (scene 5) from the title's
-- ARCADE MODE, then a scripted walk: the mode grid, the mode confirmed,
-- the players select, the stage select, the password entry (symbols
-- picked and deleted, a wrong code submitted), B back out to the title.
-- Screenshots every 10 frames from the scene's start; SelMain's work
-- bytes (+0x40..+0x68, the mode 0x0609E5A8, the stage) logged when
-- they change. Verification only.
--
--   scripts/run-bizhawk.ps1 -Lua bizhawk/select_probe.lua -Wait

local script_dir = debug.getinfo(1, "S").source:match("^@?(.*[\\/])") or "./"
local sat = dofile(script_dir .. "satlib.lua")
sat.outdir = script_dir .. "out/"
if not sat.init() then client.exit() end

local SEL_BODY = 0x0602EAE0
-- absolute presses up to the title, then relative to the select's start
local boot = { { 3000, "Start" } }
local title = { { 600, "Start" }, { 700, "Down" }, { 800, "A" } }
local sel = { { 120, "Right" }, { 240, "Down" }, { 360, "Left" }, { 480, "A" }, { 640, "A" }, { 760, "Down" }, { 880, "Up" },
	{ 1000, "A" }, { 1120, "Down" }, { 1240, "A" }, { 1400, "Right" }, { 1460, "Right" }, { 1520, "A" }, { 1600, "Down" },
	{ 1660, "A" }, { 1740, "A" }, { 1860, "A" }, { 2000, "B" }, { 2080, "B" }, { 2160, "B" }, { 2240, "B" },
	{ 2360, "B" }, { 2480, "B" }, { 2600, "B" }, { 2720, "B" } }
local title_at, sel_at = -1, -1
local last_scene, last_state = -1, ""
local shots = 0

for frame = 1, 9000 do
	local press = {}
	for _, s in ipairs(boot) do
		if frame >= s[1] and frame < s[1] + 4 then press[s[2]] = true end
	end
	if title_at >= 0 then
		for _, s in ipairs(title) do
			if frame >= title_at + s[1] and frame < title_at + s[1] + 4 then press[s[2]] = true end
		end
	end
	if sel_at >= 0 then
		for _, s in ipairs(sel) do
			if frame >= sel_at + s[1] and frame < sel_at + s[1] + 4 then press[s[2]] = true end
		end
	end
	joypad.set(press, 1)
	local scene = sat.read32(0x0609E5A4)
	if scene ~= last_scene then
		sat.log(string.format("f%d scene %d", frame, scene))
		if scene == 0 and frame > 2000 and title_at < 0 then title_at = frame end
		if scene == 5 and sel_at < 0 then sel_at = frame end
		last_scene = scene
	end
	if scene == 5 and sel_at >= 0 then
		local d = 0x0609E52C
		local a, hi, n = sat.read32(d + 4), sat.read32(d + 8), 0
		while a >= 0x06000000 and a < hi and n < 16 do
			local size = sat.read32(a)
			if size == 0 or size > 0x10000 then break end
			if sat.read32(a + 4) == SEL_BODY then
				local st = string.format("mode=%d stage=%d 42=%d 44=%02X 45=%02X 48=%08X 4C=%02X 4D=%02X 4E=%02X 4F=%02X 50=%02X 51=%02X 56=%d 58=%d 5A=%d 5C=%d 5E=%d,%d,%d,%d 66=%d 68=%02X pads=%02X",
					sat.read32(0x0609E5A8), sat.read16(0x0609E5B8), sat.read16(a + 0x42), sat.read8(a + 0x44), sat.read8(a + 0x45),
					sat.read32(a + 0x48), sat.read8(a + 0x4C), sat.read8(a + 0x4D), sat.read8(a + 0x4E), sat.read8(a + 0x4F),
					sat.read8(a + 0x50), sat.read8(a + 0x51), sat.read16(a + 0x56), sat.read16(a + 0x58), sat.read16(a + 0x5A),
					sat.read16(a + 0x5C), sat.read16(a + 0x5E), sat.read16(a + 0x60), sat.read16(a + 0x62), sat.read16(a + 0x64),
					sat.read16(a + 0x66), sat.read8(a + 0x68), sat.read8(0x060A0D94))
				local key = string.gsub(st, "42=%d+ ", "")
				key = string.gsub(key, "5A=%-?%d+ ", "")
				if key ~= last_state then
					sat.log(string.format("f%d (+%d) sel: %s", frame, frame - sel_at, st))
					last_state = key
				end
				break
			end
			a = a + size
			n = n + 1
		end
	end
	if sel_at >= 0 and frame % 10 == 0 and shots < 300 then
		client.screenshot(string.format("%ssp_%05d.png", sat.outdir, frame - sel_at))
		shots = shots + 1
	end
	if sel_at >= 0 and frame > sel_at + 3000 then break end
	emu.frameadvance()
end
sat.log("select_probe: done")
client.exit()
