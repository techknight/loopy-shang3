-- bonus_probe3.lua: as bonus_probe2.lua (the Classic stage game poked to
-- stage 3, the board emptied so the stage-clear runs into the BonusGame)
-- but the cursor is steered onto each card in turn by reading its
-- position back (the input struct 0x0609E4A4, docs/cursor.md) and holding
-- the pad until it lands, then A picks. Screenshots every 10 frames from
-- the game's start through the totals. Verification only.
--
--   scripts/run-bizhawk.ps1 -Lua bizhawk/bonus_probe3.lua -Wait

local script_dir = debug.getinfo(1, "S").source:match("^@?(.*[\\/])") or "./"
local sat = dofile(script_dir .. "satlib.lua")
sat.outdir = script_dir .. "out/"
if not sat.init() then client.exit() end

local STAGE = 3
local schedule = {
	{ 700, "A" },
	{ 3900, "Start" }, { 4050, "Start" }, { 4200, "Start" }, { 4350, "Start" },
	{ 4420, "Down" }, { 4500, "Start" },
	{ 4700, "A" }, { 4850, "A" }, { 5000, "A" }, { 5150, "A" }, { 5300, "A" }, { 5450, "A" },
}
local UNTIL = 16000

local function press(name)
	joypad.set({ [name] = true }, 1)
end

local poked = false
local cleared = false
local cleared_at = -1
local game_at = -1
local last_scene = -1
local shots = 0
-- the cards to pick, in order (card i at ((i % 6 + 1) * 45, 102 + (i / 6) * 54))
local order = { 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 0, 2, 4, 6, 8, 10, 1, 3, 5, 7, 9, 11 }
local pick_i = 1
local pick_wait = 0
local card_hit = {}

local function card_pos(i)
	return (i % 6 + 1) * 45 + 4, 102 + math.floor(i / 6) * 54 + 4
end

local function steer(f)
	if pick_i > #order then return end
	if pick_wait > 0 then
		pick_wait = pick_wait - 1
		return
	end
	local i = order[pick_i]
	local tx, ty = card_pos(i)
	local cx = sat.read32(0x0609E4A4)
	local cy = sat.read32(0x0609E4A8)
	if cx >= 0x80000000 then cx = cx - 0x100000000 end
	if cy >= 0x80000000 then cy = cy - 0x100000000 end
	cx = math.floor(cx / 65536)
	cy = math.floor(cy / 65536)
	local moved = false
	if cx < tx - 1 then press("Right"); moved = true
	elseif cx > tx + 1 then press("Left"); moved = true end
	if cy < ty - 1 then press("Down"); moved = true
	elseif cy > ty + 1 then press("Up"); moved = true end
	if not moved then
		press("A")
		sat.log(string.format("f%d pick card %d at (%d,%d) cursor (%d,%d)", f, i, tx, ty, cx, cy))
		pick_i = pick_i + 1
		-- the resolve's 60-frame flip-back before the next pair
		pick_wait = (pick_i % 2 == 1) and 90 or 40
	end
end

local function step()
	local f = emu.framecount()
	for _, s in ipairs(schedule) do
		if f >= s[1] and f < s[1] + 10 then press(s[2]) end
	end
	local scene = sat.read32(0x0609E5A4)
	if scene ~= last_scene then
		sat.log(string.format("f%d scene %d stage %d", f, scene, sat.read16(0x0609E5B8)))
		last_scene = scene
		if scene == 2 then game_at = f end
	end
	if scene == 6 and not poked then
		sat.write16(0x0609E5B8, STAGE)
		if f % 3 == 0 then poked = true end
	end
	if scene == 2 and game_at >= 0 and f == game_at + 600 and not cleared then
		local g = sat.read32(0x0609E530)
		local mode = sat.read32(g + 0x18)
		sat.log(string.format("f%d g %08X mode %08X picflag %d", f, g, mode, sat.read8(0x0609E58E)))
		if mode >= 0x06000000 and mode < 0x06100000 then
			local base = mode + 0x5B
			for i = 0, 0xB6C * 4 - 1, 2 do sat.write16(base + i, 0) end
			sat.write8(mode + 0x55, 1)
		end
		cleared = true
		cleared_at = f
	end
	-- the bonus game starts ~250 frames after the clear, its instruction
	-- board leaves 180 later: steer from +500
	if cleared_at >= 0 and f > cleared_at + 500 then steer(f) end
	if cleared_at >= 0 and f > cleared_at + 240 and f % 10 == 0 and shots < 300 then
		client.screenshot(sat.outdir .. string.format("bq_%05d.png", f))
		shots = shots + 1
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
