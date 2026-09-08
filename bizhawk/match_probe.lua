-- match_probe.lua: drive the original's free mode through the first
-- playable pair of the verified board (layout 29, seed 0 + 376 draws,
-- option 2: `shhost pairs 29 376 1` -> tiles at (222,153) and (186,169))
-- with the pad, and screenshot every frame from the matching press on,
-- so the port's death animation and PaiDelEffect burst can be compared
-- frame by frame (docs/game.md). Verification only.
--
--   scripts/run-bizhawk.ps1 -Lua bizhawk/match_probe.lua -Wait
--
-- The cursor starts at its home (120,108) and moves 2 px a frame on the
-- pad (docs/cursor.md): Right 51 frames, Down 20 -> (222,148); A; Left 18,
-- Down 8 -> (186,164); A.

local script_dir = debug.getinfo(1, "S").source:match("^@?(.*[\\/])") or "./"
local sat = dofile(script_dir .. "satlib.lua")
sat.outdir = script_dir .. "out/"
if not sat.init() then client.exit() end

local schedule = {
	{ 700, "A" },
	{ 3900, "Start" }, { 4050, "Start" }, { 4200, "Start" }, { 4350, "Start" }, { 4500, "Start" },
}
-- Frame the board is up and the cursor home (the free mode starts near
-- 4600; the build-up is 144 frames plus the slide).
local T0 = 5400
local moves = {
	{ T0, T0 + 51, "Right" }, { T0 + 60, T0 + 80, "Down" }, { T0 + 90, T0 + 93, "A" },
	{ T0 + 110, T0 + 128, "Left" }, { T0 + 135, T0 + 143, "Down" }, { T0 + 150, T0 + 153, "A" },
}
local SHOT_FROM, SHOT_TO = T0 + 148, T0 + 200

local function press(name)
	joypad.set({ [name] = true }, 1)
end

while true do
	local f = emu.framecount()
	for _, s in ipairs(schedule) do
		if f >= s[1] and f < s[1] + 10 then press(s[2]) end
	end
	for _, m in ipairs(moves) do
		if f >= m[1] and f < m[2] then press(m[3]) end
	end
	if f >= SHOT_FROM and f <= SHOT_TO then
		client.screenshot(sat.outdir .. string.format("mt_%05d.png", f))
	end
	if f % 300 == 0 or f == T0 then
		sat.log(string.format("f%d scene=%X free=%X", f, sat.read32(0x0609E5A4), sat.read32(0x0609E5B0)))
	end
	if f > SHOT_TO then break end
	emu.frameadvance()
end
client.exit()
