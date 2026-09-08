-- satlib.lua: helpers for VERIFYING the port against the original under
-- BizHawk's Saturn core (Saturnus / Mednafen ss). Verification only: nothing
-- in this directory ships, and nothing observed here is a source for the
-- port (docs/assets.md "Methodology").
--
--   local sat = dofile(script_dir .. "satlib.lua")
--   sat.read32(0x06010000)            -- any Saturn address the domains cover
--   sat.dump(0x06010000, 0x100, path) -- bytes to a file under bizhawk/out/
--   sat.watch{{"frame", 0x0602xxxx, 4}, ...}  -- print each frame
--
-- Addresses are the SH-2's own (0x06xxxxxx high work RAM, 0x002xxxxx low,
-- 0x25Cxxxxx VDP1, ...); the library maps them onto BizHawk's memory
-- domains, whose names it prints once so a rename in a new BizHawk shows
-- up immediately.

local sat = {}

sat.outdir = nil  -- set by the caller (script_dir .. "out/")

-- Everything printed also goes to out/log.txt: the Lua console is gone
-- once the script calls client.exit(), and the launcher cannot read it.
local logf = nil
function sat.log(msg)
	print(msg)
	if not logf and sat.outdir then
		logf = io.open(sat.outdir .. "log.txt", "a")
	end
	if logf then
		logf:write(msg, "\n")
		logf:flush()
	end
end

-- Saturn address ranges -> BizHawk domain names, filled by sat.init().
local maps = {}

local function find_domain(names)
	local have = memory.getmemorydomainlist()
	for _, want in ipairs(names) do
		for _, d in pairs(have) do
			if d == want then return d end
		end
	end
	return nil
end

function sat.init()
	local have = memory.getmemorydomainlist()
	local list = {}
	for _, d in pairs(have) do
		list[#list + 1] = string.format("%s(%d)", d, memory.getmemorydomainsize(d))
	end
	sat.log("domains: " .. table.concat(list, " "))
	local hi = find_domain({"Work Ram High", "Work RAM High"})
	local lo = find_domain({"Work Ram Low", "Work RAM Low"})
	local bup = find_domain({"Backup Ram", "Backup RAM"})
	local vdp1 = find_domain({"VDP1 Ram", "VDP1 RAM"})
	local vdp2 = find_domain({"VDP2 Ram", "VDP2 RAM"})
	local cram = find_domain({"VDP2 CRam", "VDP2 CRAM"})
	local snd = find_domain({"Sound Ram", "Sound RAM"})
	maps = {}
	if hi then maps[#maps + 1] = {0x06000000, 0x06100000, hi} end
	if lo then maps[#maps + 1] = {0x00200000, 0x00300000, lo} end
	if bup then maps[#maps + 1] = {0x00180000, 0x00190000, bup} end
	if vdp1 then maps[#maps + 1] = {0x25C00000, 0x25C80000, vdp1} end
	if vdp2 then maps[#maps + 1] = {0x25E00000, 0x25E80000, vdp2} end
	if snd then maps[#maps + 1] = {0x25A00000, 0x25A80000, snd} end
	if cram then maps[#maps + 1] = {0x25F00000, 0x25F01000, cram} end
	for _, m in ipairs(maps) do
		sat.log(string.format("  %08X-%08X -> %s", m[1], m[2] - 1, m[3]))
	end
	return #maps > 0
end

local function locate(addr)
	for _, m in ipairs(maps) do
		if addr >= m[1] and addr < m[2] then return m[3], addr - m[1] end
	end
	error(string.format("satlib: no domain covers %08X", addr))
end

function sat.read8(addr)
	local d, o = locate(addr)
	return memory.read_u8(o, d)
end

function sat.read16(addr)
	local d, o = locate(addr)
	return memory.read_u16_be(o, d)
end

function sat.read32(addr)
	local d, o = locate(addr)
	return memory.read_u32_be(o, d)
end

function sat.write16(addr, v)
	local d, o = locate(addr)
	memory.write_u16_be(o, v, d)
end

function sat.write8(addr, v)
	local d, o = locate(addr)
	memory.write_u8(o, v, d)
end

-- Byte by byte: read_bytes_as_array came back all zeros for a range
-- read_u32_be showed populated (2026-09-08), so it is not trusted.
function sat.readbytes(addr, n)
	local d, o = locate(addr)
	local t = {}
	for i = 1, n do
		t[i] = memory.read_u8(o + i - 1, d)
	end
	return t
end

-- Bytes to a file under sat.outdir (created by the caller's script).
function sat.dump(addr, n, name)
	local bytes = sat.readbytes(addr, n)
	local f = assert(io.open(sat.outdir .. name, "wb"))
	local t = {}
	for i = 1, #bytes do t[i] = string.char(bytes[i]) end
	f:write(table.concat(t))
	f:close()
	sat.log(string.format("dumped %08X+%X -> %s", addr, n, name))
end

-- Print the named values each time it is called (once a frame, usually).
-- spec: { {label, addr, size}, ... }
function sat.watch(spec)
	local t = {}
	for _, w in ipairs(spec) do
		local v
		if w[3] == 1 then v = sat.read8(w[2])
		elseif w[3] == 2 then v = sat.read16(w[2])
		else v = sat.read32(w[2]) end
		t[#t + 1] = string.format("%s=%X", w[1], v)
	end
	sat.log(string.format("f%d %s", emu.framecount(), table.concat(t, " ")))
end

-- FNV-1a over a range, for "did this change" checks without a dump.
function sat.hash(addr, n)
	local b = sat.readbytes(addr, n)
	local h = 2166136261
	for i = 1, #b do
		h = (h ~ b[i]) * 16777619 % 4294967296
	end
	return h
end

return sat
