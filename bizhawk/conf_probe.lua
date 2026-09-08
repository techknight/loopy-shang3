-- conf_probe.lua: the original's OPTIONS screen (ConfMain, scene 1). The
-- schedule keys off the scene changes: a button through the backup-RAM
-- message (scene 8), then from the title's first frame Start, Down, Down,
-- A (OPTIONS); from ConfMain's first frame Down / Right / Left / A / B
-- presses through the items, the BGM and SE tests, the key config page
-- and EXIT. ConfMain's work bytes and the option bytes are logged whenever
-- they change and a screenshot is taken every 20 frames while the scene
-- is up, so the items, the cursor, the value words and the timings can be
-- read off. Verification only.
--
--   scripts/run-bizhawk.ps1 -Lua bizhawk/conf_probe.lua -Wait

local script_dir = debug.getinfo(1, "S").source:match("^@?(.*[\\/])") or "./"
local sat = dofile(script_dir .. "satlib.lua")
sat.outdir = script_dir .. "out/"
if not sat.init() then client.exit() end

local CONF_BODY = 0x0602C73C
-- relative to the title's first frame
local title_presses = { { 600, "Start" }, { 700, "Down" }, { 800, "Down" }, { 900, "A" } }
-- relative to ConfMain's first frame
local conf_presses = { { 200, "Down" }, { 300, "Right" }, { 400, "Left" }, { 500, "Down" }, { 600, "Right" },
	{ 700, "Right" }, { 800, "Down" }, { 900, "Down" }, { 1000, "Down" }, { 1100, "Down" }, { 1200, "Right" },
	{ 1300, "Down" }, { 1400, "Right" }, { 1500, "A" }, { 1600, "Down" }, { 1700, "A" }, { 1800, "Down" },
	{ 1900, "Right" }, { 2000, "Down" }, { 2100, "Right" }, { 2200, "Down" }, { 2300, "A" }, { 2500, "Right" },
	{ 2600, "Right" }, { 2700, "B" }, { 2800, "Down" }, { 2900, "A" } }
local last_scene = -1
local last_state = ""
local t0, c0 = nil, nil
local seen8 = false

for frame = 1, 12000 do
	local press = {}
	local scene = sat.read32(0x0609E5A4)
	if scene ~= last_scene then
		sat.log(string.format("f%d scene %d", frame, scene))
		last_scene = scene
		if scene == 8 then seen8 = true end
		if scene == 0 and seen8 and not t0 then t0 = frame end
		if scene == 1 and not c0 then c0 = frame end
	end
	if scene == 8 and frame % 300 == 0 then press["A"] = true end
	if t0 then
		for _, s in ipairs(title_presses) do
			if frame >= t0 + s[1] and frame < t0 + s[1] + 4 then press[s[2]] = true end
		end
	end
	if c0 then
		for _, s in ipairs(conf_presses) do
			if frame >= c0 + s[1] and frame < c0 + s[1] + 4 then press[s[2]] = true end
		end
	end
	joypad.set(press, 1)
	if scene == 1 then
		local d = 0x0609E52C
		local a, hi, n = sat.read32(d + 4), sat.read32(d + 8), 0
		while a >= 0x06000000 and a < hi and n < 16 do
			local size = sat.read32(a)
			if size == 0 or size > 0x10000 then break end
			if sat.read32(a + 4) == CONF_BODY then
				local parts = {}
				for _, off in ipairs({ 0x40, 0x44, 0x48, 0x4A, 0x4C, 0x4E, 0x50, 0x52, 0x54 }) do
					parts[#parts + 1] = string.format("%02X=%04X", off, sat.read16(a + off))
				end
				local opts = {}
				for i = 0, 12 do opts[#opts + 1] = string.format("%02X", sat.read8(0x060A0D95 + i)) end
				local st = table.concat(parts, " ") .. " opt=" .. table.concat(opts, "") ..
					string.format(" flags5C8=%08X", sat.read32(0x0609E5C8))
				local key = string.gsub(st, "4A=%x+ ", "")
				if key ~= last_state then
					sat.log(string.format("f%d (c+%d) conf: %s", frame, frame - c0, st))
					last_state = key
				end
				break
			end
			a = a + size
			n = n + 1
		end
		if frame % 20 == 0 then
			client.screenshot(string.format("%scf_%05d.png", sat.outdir, frame - c0))
		end
	end
	if c0 and scene ~= 1 and frame > c0 + 3200 then break end
	emu.frameadvance()
end
sat.log("done")
client.exit()
