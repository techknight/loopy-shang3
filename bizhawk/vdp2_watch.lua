-- vdp2_watch.lua: print the VDP2 register shadow (0x060A27C8, docs/present.md)
-- every 5 seconds for a minute, to settle what TVMD and the layer setup are
-- on the screens the game shows unattended (backup select, title, demo).
-- Verification only.
--
--   scripts/run-bizhawk.ps1 -Lua bizhawk/vdp2_watch.lua -Wait

local script_dir = debug.getinfo(1, "S").source:match("^@?(.*[\\/])") or "./"
local sat = dofile(script_dir .. "satlib.lua")
sat.outdir = script_dir .. "out/"
if not sat.init() then client.exit() end

local SHADOW = 0x060A27C8
local names = { [0x00] = "TVMD", [0x02] = "EXTEN", [0x06] = "VRSIZE", [0x0E] = "RAMCTL",
	[0x20] = "BGON", [0x28] = "CHCTLA", [0x2A] = "CHCTLB", [0x3C] = "MPOFN", [0x3E] = "MPOFR",
	[0xF8] = "PRINA", [0xFA] = "PRINB", [0xFC] = "PRIR", [0x100] = "CCRSA", [0x108] = "CCRNA",
	[0x10A] = "CCRNB", [0x10C] = "CCRR", [0x110] = "CLOFEN", [0x112] = "CLOFSL" }

for frame = 1, 3600 do
	emu.frameadvance()
	if frame % 300 == 0 then
		local t = {}
		for off, nm in pairs(names) do
			t[#t + 1] = string.format("%s=%04X", nm, sat.read16(SHADOW + off))
		end
		table.sort(t)
		sat.log(string.format("f%d %s", emu.framecount(), table.concat(t, " ")))
		-- Start on the title after a while, to see the title/select setups.
		if frame == 1800 then joypad.set({ Start = true }, 1) end
	end
end
sat.log("vdp2_watch: done")
client.exit()
