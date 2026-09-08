-- title_probe.lua: the original from power-on to the title: the Saturn
-- BIOS's licence screen, the backup-RAM message scene (8, ~53 s) and then
-- TitleMain (scene 0, frame ~4110): screenshots every 15 frames through
-- the logos, then Start, Down/Up presses on the menu, B (back to PRESS
-- START), Start and A, with TitleMain's work bytes logged whenever they
-- change, so the items, the cursor and the timings can be read off.
-- Verification only.
--
--   scripts/run-bizhawk.ps1 -Lua bizhawk/title_probe.lua -Wait

local script_dir = debug.getinfo(1, "S").source:match("^@?(.*[\\/])") or "./"
local sat = dofile(script_dir .. "satlib.lua")
sat.outdir = script_dir .. "out/"
if not sat.init() then client.exit() end

local TITLE_BODY = 0x0602B428
local T0 = 4110
local presses = { { 4700, "Start" }, { 4800, "Down" }, { 4900, "Down" }, { 5000, "Down" }, { 5100, "Up" },
	{ 5200, "B" }, { 5300, "Start" }, { 5400, "Start" }, { 5550, "A" } }
local last_scene = -1
local last_state = ""

for frame = 1, 5900 do
	local press = {}
	for _, s in ipairs(presses) do
		if frame >= s[1] and frame < s[1] + 4 then press[s[2]] = true end
	end
	joypad.set(press, 1)
	local scene = sat.read32(0x0609E5A4)
	if scene ~= last_scene then
		sat.log(string.format("f%d scene %d", frame, scene))
		last_scene = scene
	end
	if scene == 0 and frame > 4100 then
		local d = 0x0609E52C
		local a, hi, n = sat.read32(d + 4), sat.read32(d + 8), 0
		while a >= 0x06000000 and a < hi and n < 16 do
			local size = sat.read32(a)
			if size == 0 or size > 0x10000 then break end
			if sat.read32(a + 4) == TITLE_BODY then
				local st = string.format("0E=%02X 10=%08X 14=%d 16=%d 18=%d 1A=%d 1C=%02X 1D=%02X 1E=%02X 1F=%02X 2C=%d scroll=%d",
					sat.read8(a + 0x0E), sat.read32(a + 0x10), sat.read16(a + 0x14), sat.read16(a + 0x16), sat.read16(a + 0x18),
					sat.read16(a + 0x1A), sat.read8(a + 0x1C), sat.read8(a + 0x1D), sat.read8(a + 0x1E), sat.read8(a + 0x1F),
					sat.read16(a + 0x2C), math.floor(sat.read32(0x060A0E8C) / 65536))
				local key = string.gsub(st, "14=%d+ 16=%d+ 18=%d+", "")
				key = string.gsub(key, "scroll=%d+", "")
				key = string.gsub(key, "2C=%-?%d+", "")
				if key ~= last_state then
					sat.log(string.format("f%d title: %s", frame, st))
					last_state = key
				end
				break
			end
			a = a + size
			n = n + 1
		end
	end
	if frame >= 4100 and frame % 15 == 0 then
		client.screenshot(string.format("%stp_%05d.png", sat.outdir, frame - T0))
	end
	emu.frameadvance()
end
sat.log("title_probe: done")
client.exit()
