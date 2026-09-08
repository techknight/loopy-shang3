-- gameover_probe.lua: drive the original into the Classic stage game
-- (stage_probe.lua's schedule), let the timer run out, let the
-- ContinueBoard's countdown expire (result 2 = give up) and screenshot the
-- GameOver sequence (sub_06033148: the letters, the NBG3 plate, the tint
-- fade) every few frames, so the port's version can be compared.
-- Verification only.
--
--   scripts/run-bizhawk.ps1 -Lua bizhawk/gameover_probe.lua -Wait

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
local UNTIL = 24000

local function press(name)
	joypad.set({ [name] = true }, 1)
end

local over_at = -1
local board_seen = false
local last_state = -1

local function step()
	local f = emu.framecount()
	for _, s in ipairs(schedule) do
		if f >= s[1] and f < s[1] + 10 then press(s[2]) end
	end
	if f >= 5400 and f % 30 == 0 then
		local g = sat.read32(0x0609E530)
		if g ~= 0 and g >= 0x06000000 and g < 0x06100000 then
			local cont = sat.read8(g + 0x6A)
			local over = sat.read8(g + 0x67)
			local mode = sat.read32(g + 0x18)
			local st = -1
			if mode ~= 0 and mode >= 0x06000000 and mode < 0x06100000 then st = sat.read8(mode + 0x52) end
			if st ~= last_state then
				sat.log(string.format("f%d mode state %d (cont %d over %d)", f, st, cont, over))
				last_state = st
			end
			if cont == 1 and not board_seen then
				board_seen = true
				sat.log(string.format("f%d ContinueBoard up", f))
			end
			if cont == 1 and f % 120 == 0 then
				client.screenshot(sat.outdir .. string.format("go_cont_%05d.png", f))
			end
			if over == 1 and over_at < 0 then
				over_at = f
				sat.log(string.format("f%d game over flag set", f))
			end
		end
	end
	if f % 600 == 0 then sat.log(string.format("f%d", f)) end
	if over_at >= 0 then
		local d = f - over_at
		if d <= 400 and d % 5 == 0 then
			client.screenshot(sat.outdir .. string.format("go_%03d.png", d))
		end
		if d > 400 then return false end
	end
	if f > UNTIL then return false end
	return true
end

while true do
	local ok, more = pcall(step)
	if not ok then
		sat.log("error: " .. tostring(more))
		break
	end
	if not more then break end
	emu.frameadvance()
end
client.exit()
