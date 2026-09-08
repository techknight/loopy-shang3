-- menu_probe.lua: find the presses that reach a real game. Press a button
-- from the schedule and log the scene id (0x0609E5A4), the hold counter it
-- produced and the live task functions right after, with a screenshot, so
-- the sequence can be read off. Verification only.
--
--   scripts/run-bizhawk.ps1 -Lua bizhawk/menu_probe.lua -Wait

local script_dir = debug.getinfo(1, "S").source:match("^@?(.*[\\/])") or "./"
local sat = dofile(script_dir .. "satlib.lua")
sat.outdir = script_dir .. "out/"
if not sat.init() then client.exit() end

local POOLS = { 0x0609E520, 0x0609E52C, 0x0609E538, 0x0609E544, 0x0609E550 }
local function live()
	local t = {}
	for _, d in ipairs(POOLS) do
		local a, hi, n = sat.read32(d + 4), sat.read32(d + 8), 0
		if a < 0x06000000 or a >= 0x06100000 or hi < a or hi > 0x06100000 then a = hi end
		while a < hi and n < 400 do
			local size = sat.read32(a)
			if size == 0 or size > 0x10000 then break end
			local f = sat.read32(a + 4)
			if f ~= 0 then t[#t + 1] = string.format("%X", f) end
			a = a + size
			n = n + 1
		end
	end
	return table.concat(t, " ")
end

-- {frame, button, hold}
local schedule = {}
local f = 700
schedule[#schedule + 1] = { 700, "A", 10 }
for k = 0, 14 do schedule[#schedule + 1] = { 3900 + k * 150, "Start", 10 } end
for k = 0, 9 do schedule[#schedule + 1] = { 6200 + k * 200, "A", 10 } end

local last = 0
for frame = 1, 8400 do
	local press = {}
	for _, s in ipairs(schedule) do
		if frame >= s[1] and frame < s[1] + s[3] then press[s[2]] = true end
		if frame == s[1] + 40 then
			sat.log(string.format("f%d after %s: scene=%d players=%d 5B0=%d live: %s",
				frame, s[2], sat.read32(0x0609E5A4), sat.read8(0x060A0D94),
				sat.read32(0x0609E5B0), live()))
			client.screenshot(string.format("%smp_%05d.png", sat.outdir, frame))
		end
	end
	joypad.set(press, 1)
	emu.frameadvance()
	if frame % 30 == 0 then
		client.screenshot(string.format("%smp_%05d.png", sat.outdir, frame))
	end
end
sat.log("menu_probe: done")
client.exit()
