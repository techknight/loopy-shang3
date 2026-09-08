-- board_dump.lua: drive the original into a Classic stage game, find the
-- Classic task's record in the Eve arena, and dump its face grid, the RNG
-- state and the stage globals, so the port's deal can be checked against
-- a real board (host: shhost dealcheck). Verification only.
--
--   scripts/run-bizhawk.ps1 -Lua bizhawk/board_dump.lua -Wait
--
-- The button schedule below is a list of {frame, button}; screenshots every
-- 150 frames go to out/bd_NNNNN.png so the schedule can be adjusted by
-- looking. Buttons: A B C X Y Z L R Start Up Down Left Right (BizHawk's
-- Saturn pad names, "P1 " prefix).

local script_dir = debug.getinfo(1, "S").source:match("^@?(.*[\\/])") or "./"
local sat = dofile(script_dir .. "satlib.lua")
sat.outdir = script_dir .. "out/"
if not sat.init() then client.exit() end

local ARENA_LO, ARENA_HI = 0x0608E254, 0x0609E254
local CLASSIC_FN = 0x0603EDB0
local FACEGRID_OFF, FACEGRID_LEN = 0x2E0B, 0xB6C

-- {frame, button}: press for 3 frames at that frame.
local schedule = {
	{ 700, "A" },       -- backup RAM choice
	-- The sequence bizhawk/menu_probe.lua showed to work: Start every 150
	-- frames through the title's intro; the press near 4200 reaches the
	-- menu (scene 0, TitleMain + logos + MenuCur live) and the one near
	-- 4500 takes menu item 0, the free mode (0x0609E5B0 = 1, scene 2).
	{ 3900, "Start" }, { 4050, "Start" }, { 4200, "Start" }, { 4350, "Start" }, { 4500, "Start" },
}

-- The five pool descriptors (docs/eve.md): +4 first record, +8 end.
local POOLS = { 0x0609E520, 0x0609E52C, 0x0609E538, 0x0609E544, 0x0609E550 }

local function walk(fn)
	for _, d in ipairs(POOLS) do
		local a, hi, n = sat.read32(d + 4), sat.read32(d + 8), 0
		-- A pool that is not set up yet holds zeros or garbage here.
		if a < 0x06000000 or a >= 0x06100000 or hi < a or hi > 0x06100000 then a = hi end
		while a < hi and n < 400 do
			local size = sat.read32(a)
			if size == 0 or size > 0x10000 then break end
			if fn(d, a, sat.read32(a + 4)) then return a end
			a = a + size
			n = n + 1
		end
	end
	return nil
end

-- Only a player's game counts: scene 2 (GameMain) with the free-mode flag
-- set by menu item 0. The attract demo (scene 3, two players) also runs a
-- Classic task, on a board it does not deal with the RNG.
local function find_classic()
	if sat.read32(0x0609E5A4) ~= 2 or sat.read32(0x0609E5B0) ~= 1 then return nil end
	return walk(function(d, a, f) return f == CLASSIC_FN end)
end

-- The button names this core exposes, once, so a press can be spelt the way
-- it wants (a press that registers changes the scene id logged below).
do
	local names = {}
	for k, _ in pairs(joypad.get(1)) do names[#names + 1] = k end
	table.sort(names)
	sat.log("joypad.get(1) keys: " .. table.concat(names, " "))
	names = {}
	for k, _ in pairs(joypad.get()) do names[#names + 1] = k end
	table.sort(names)
	sat.log("joypad.get() keys: " .. table.concat(names, " "))
end

local found = nil
local found_at = nil
local dealt = nil
local ring = {}
-- The RNG state (index + 56 words) at the end of the previous frame: when
-- the Classic record appears, the deal ran inside that frame, so this is
-- the pre-deal state (bar draws earlier in the same frame; the host check
-- tries a few offsets).
local rng_prev = nil
local function rng_snapshot()
	local t = { sat.read16(0x060A0EDA) }
	for k = 0, 55 do t[#t + 1] = sat.read32(0x060A0EDC + k * 4) end
	return t
end
local function write_rng(t, name)
	local f = assert(io.open(sat.outdir .. name, "wb"))
	f:write(string.char((t[1] >> 8) & 0xFF, t[1] & 0xFF))
	for k = 2, #t do
		local v = t[k]
		f:write(string.char((v >> 24) & 0xFF, (v >> 16) & 0xFF, (v >> 8) & 0xFF, v & 0xFF))
	end
	f:close()
end
for frame = 1, 9000 do
	local press = {}
	for _, s in ipairs(schedule) do
		if frame >= s[1] and frame < s[1] + 10 then press[s[2]] = true end
		-- Log the scene id right before and 60 frames after each press: a
		-- press that registered changes something; a demo running on its
		-- own is not evidence.
		if frame == s[1] - 1 or frame == s[1] + 60 then
			sat.log(string.format("f%d %s %s: scene=%d flag5B0=%d players=%d", frame,
				frame < s[1] and "before" or "after", s[2],
				sat.read32(0x0609E5A4), sat.read32(0x0609E5B0), sat.read8(0x060A0D94)))
		end
	end
	joypad.set(press, 1)
	emu.frameadvance()
	if frame % 30 == 0 then
		client.screenshot(string.format("%sbd_%05d.png", sat.outdir, frame))
		local live = {}
		walk(function(d, a, f)
			if f ~= 0 then live[#live + 1] = string.format("%X:%X", d & 0xFF, f) end
			return false
		end)
		sat.log(string.format("f%d live: %s", frame, table.concat(live, " ")))
	end
	if not found then
		found = find_classic()
		if found then
			found_at = frame
			sat.log(string.format("Classic record at %08X, frame %d", found, frame))
		end
	end
	-- The deal is not necessarily in the registration frame: watch the
	-- face grid fill, and keep the RNG state of the frame before it did.
	if found and not dealt then
		local filled = 0
		for k = 0, FACEGRID_LEN - 1, 7 do
			if sat.read8(found + FACEGRID_OFF + k) ~= 0 then filled = filled + 1 end
		end
		if filled > 0 then
			dealt = frame
			sat.log(string.format("face grid filled at frame %d (%d sampled cells)", frame, filled))
			-- The deal can straddle frames (its free-list scans are slow), so
			-- keep the last eight frames' states: pre1 is the frame before,
			-- pre2 two before, ...
			for k = 1, #ring do write_rng(ring[k], string.format("board_rng_pre%d.bin", k)) end
			write_rng(rng_snapshot(), "board_rng_at.bin")
			-- The deal's own outputs, still intact right after it: the pair
			-- list (+0x44B8, 144 u16 cell offsets), the face list (+0x9A38),
			-- the last free list (+0x9918) and the face grid.
			sat.dump(found + 0x44B8, 144 * 2, "board_pairs.bin")
			sat.dump(found + 0x9A38, 144, "board_facelist.bin")
			sat.dump(found + 0x9918, 145 * 2, "board_freelist.bin")
			sat.dump(found + FACEGRID_OFF, FACEGRID_LEN, "board_facegrid_deal.bin")
		else
			table.insert(ring, 1, rng_snapshot())
			if #ring > 8 then table.remove(ring) end
		end
	elseif not found then
		rng_prev = rng_snapshot()
	end
	-- Let the build-up finish (one tile per frame, 144 frames) before dumping.
	if dealt and frame >= dealt + 300 then
		sat.log(string.format("mode=%d stage=%d free=%d players=%d rng.index=%d",
			sat.read32(0x0609E5A8), sat.read16(0x0609E5B8), sat.read32(0x0609E5B0),
			sat.read8(0x060A0D94), sat.read16(0x060A0EDA)))
		sat.log(string.format("origin=%d,%d left=%d state=%d",
			sat.read16(found + 0x4C), sat.read16(found + 0x4E), sat.read8(found + 0x5A),
			sat.read8(found + 0x52)))
		sat.dump(found + FACEGRID_OFF, FACEGRID_LEN, "board_facegrid.bin")
		sat.dump(0x060A0EDA, 2 + 56 * 4, "board_rng.bin")
		client.screenshot(sat.outdir .. "board.png")
		sat.log("board_dump: OK")
		client.exit()
	end
end
sat.log("board_dump: no Classic record found; adjust the schedule from the screenshots")
client.exit()
