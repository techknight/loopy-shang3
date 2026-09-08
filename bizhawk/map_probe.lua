-- map_probe.lua: drive the original from the title into the Classic
-- stage game as stage_probe.lua does, but poke the stage index
-- 0x0609E5B8 to STAGE before the map loads, so the map screen (MapMain,
-- docs/map.md) shows a later stage: the wall pieces, the flag on a
-- stage between cities, the STAGE / PASSWORD texts. Screenshots every 15
-- frames through the map, and the map's scroll (0x060A0E88) logged every
-- 5 frames. Verification only.
--
--   scripts/run-bizhawk.ps1 -Lua bizhawk/map_probe.lua -Wait

local script_dir = debug.getinfo(1, "S").source:match("^@?(.*[\\/])") or "./"
local sat = dofile(script_dir .. "satlib.lua")
sat.outdir = script_dir .. "out/"
if not sat.init() then client.exit() end

local STAGE = 7
local schedule = {
	{ 700, "A" },
	{ 3900, "Start" }, { 4050, "Start" }, { 4200, "Start" }, { 4350, "Start" },
	{ 4420, "Down" }, { 4500, "Start" },
	{ 4700, "A" }, { 4850, "A" }, { 5000, "A" }, { 5150, "A" },
}
local UNTIL = 6600

local function press(name)
	joypad.set({ [name] = true }, 1)
end

local poked = false
local last_scene = -1

local function step()
	local f = emu.framecount()
	for _, s in ipairs(schedule) do
		if f >= s[1] and f < s[1] + 10 then press(s[2]) end
	end
	local scene = sat.read32(0x0609E5A4)
	if scene ~= last_scene then
		sat.log(string.format("f%d scene %d stage %d", f, scene, sat.read16(0x0609E5B8)))
		last_scene = scene
	end
	-- SelMain (scene 5) writes the stage as it leaves: poke on the map's
	-- (scene 6) first frames instead (its registration has read it for
	-- the furthest-stage word by then; the tasks read it every frame)
	if scene == 6 and not poked then
		sat.write16(0x0609E5B8, STAGE)
		if sat.read16(0x0609E5B8) == STAGE and f % 3 == 0 then poked = true end
		sat.log(string.format("f%d poked stage %d", f, STAGE))
	end
	if scene == 6 then
		if f % 5 == 0 then
			sat.log(string.format("f%d scroll %08X", f, sat.read32(0x060A0E88)))
		end
		if f % 15 == 0 then
			client.screenshot(sat.outdir .. string.format("mp_%05d.png", f))
		end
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
