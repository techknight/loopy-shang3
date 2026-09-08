-- rng_count.lua: count the original's RNG draws per frame with a memory
-- write callback on the index (0x060A0EDA), from the title through the
-- free-mode deal, to see exactly in which frames the deal draws. Also
-- watches the Classic record's pair list (+0x44B8) and face grid (+0x2E0B)
-- so the pair and face-list phases can be placed. Verification only.
--
--   scripts/run-bizhawk.ps1 -Lua bizhawk/rng_count.lua -Wait

local script_dir = debug.getinfo(1, "S").source:match("^@?(.*[\\/])") or "./"
local sat = dofile(script_dir .. "satlib.lua")
sat.outdir = script_dir .. "out/"
if not sat.init() then client.exit() end

local draws = 0
local cb_ok = pcall(function()
	event.on_memory_write(function(addr, val, flags) draws = draws + 1 end, 0x000A0EDA, "Work Ram High")
end)
sat.log("memory write callback registered: " .. tostring(cb_ok))

local schedule = {
	{ 700, "A" },
	{ 3900, "Start" }, { 4050, "Start" }, { 4200, "Start" }, { 4350, "Start" }, { 4500, "Start" },
}
local POOLS = { 0x0609E520, 0x0609E52C, 0x0609E538, 0x0609E544, 0x0609E550 }
local function find_classic()
	for _, d in ipairs(POOLS) do
		local a, hi, n = sat.read32(d + 4), sat.read32(d + 8), 0
		if a < 0x06000000 or a >= 0x06100000 or hi < a or hi > 0x06100000 then a = hi end
		while a < hi and n < 400 do
			local size = sat.read32(a)
			if size == 0 or size > 0x10000 then break end
			if sat.read32(a + 4) == 0x0603EDB0 then return a end
			a = a + size
			n = n + 1
		end
	end
	return nil
end

-- Draws per frame from full-table snapshots (the callback API is not
-- available in this core): simulate from the previous snapshot until the
-- current one matches.
local M = 0xFFFFFFFF
local function snapshot()
	local t = { sat.read16(0x060A0EDA) }
	for k = 0, 55 do t[#t + 1] = sat.read32(0x060A0EDC + k * 4) end
	return t
end
local function draws_between(a, b)
	-- Before the program seeds the table the index is garbage.
	if a[1] < 1 or a[1] > 55 or b[1] < 1 or b[1] > 55 then return -1 end
	local i, x = a[1], {}
	for k = 2, #a do x[k - 1] = a[k] end   -- x[1..56] holds words 0..55
	for n = 0, 2000 do
		if i == b[1] then
			local same = true
			for k = 2, 56 do if x[k] ~= b[k + 1] then same = false; break end end
			if same then return n end
		end
		local w = i + 1                     -- word i lives at x[i+1]
		if i < 25 then x[w] = (x[w] - x[w + 31]) & M else x[w] = (x[w] - x[w - 24]) & M end
		i = i + 1
		if i > 55 then i = 1 end
	end
	return -1
end
local prev = snapshot()
local total = 0
local found = nil
for frame = 1, 5200 do
	local press = {}
	for _, s in ipairs(schedule) do
		if frame >= s[1] and frame < s[1] + 10 then press[s[2]] = true end
	end
	joypad.set(press, 1)
	emu.frameadvance()
	local cur = snapshot()
	local n = draws_between(prev, cur)
	prev = cur
	local idx = cur[1]
	if not found then found = find_classic() end
	local extra = ""
	if found then
		extra = string.format(" pairs[0..1]=%d,%d grid=%d,%d,%d", sat.read16(found + 0x44B8),
			sat.read16(found + 0x44BA), sat.read8(found + 0x2E0B + 400), sat.read8(found + 0x2E0B + 914),
			sat.read8(found + 0x2E0B + 1420))
	end
	if n > 0 then total = total + n end
	if n > 12 or (frame >= 4740 and frame <= 4800) then
		local live = {}
		for _, d in ipairs(POOLS) do
			local a, hi, m = sat.read32(d + 4), sat.read32(d + 8), 0
			if a < 0x06000000 or a >= 0x06100000 or hi < a or hi > 0x06100000 then a = hi end
			while a < hi and m < 400 do
				local size = sat.read32(a)
				if size == 0 or size > 0x10000 then break end
				local f = sat.read32(a + 4)
				if f ~= 0 then live[#live + 1] = string.format("%X", f) end
				a = a + size
				m = m + 1
			end
		end
		sat.log(string.format("f%d draws=%d total=%d index=%d scene=%d%s live: %s", frame, n, total, idx,
			sat.read32(0x0609E5A4), extra, table.concat(live, " ")))
	end
end
sat.log("rng_count: done, total draws " .. draws)
client.exit()
