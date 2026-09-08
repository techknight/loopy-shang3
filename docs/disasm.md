# Disassembly notes: A00.BIN

The ground truth for the port. Every routine the port reproduces is
described here with its address; `tools/cited.py` diffs this file (and the
other docs) against the disassembler's coverage report, so a routine the
trace reached but no document cites is the work queue.

## The program

- `A00.BIN`, 682,300 bytes, the first file in the ISO root (LBA 22). The
  Saturn IPL loads it whole at the IP header's first-read address
  **0x06010000** (first-read size 0 = the whole file).
- Entry **0x06010014** (`_start`): BSS clear, data copy, `JSR main`.
  Initial stack pointer 0x06100000 (top of high work RAM).
- Not SGL, not SBL: a Sunsoft in-house engine that writes VDP1, VDP2, SMPC,
  SCU and the CD block directly. VDP2 registers are staged in a shadow
  table at 0x060A27C8 and published from there (`docs/present.md`). TVMD =
  **0x8010: 320 x 240**, non-interlaced (the shadow read under BizHawk,
  bizhawk/vdp2_watch.lua 2026-09-08, on the title and the demo; the
  survey's 0x8000 at 0x0609652E is an init value). So the original draws
  240 lines; the Loopy's 240-line mode matters for HFIT (docs/assets.md).
- IP header peripherals `JAMT`: pad, analog, **mouse**, multitap.

## Boot (0x06010000)

- `0x06010000`: the IPL's landing. `mov.l @(0x0C,pc)` fetches the initial
  SP 0x06100000 (top of high work RAM) from `0x06010010`, then jumps to
  the entry from `0x0601000C`: **0x06010014**.
- `0x06010014` (`_start`): `bsr 0x0601002A` (the C runtime), clears one
  byte flag at 0x060A24D8, `jsr main` (0x060219B4, from the pool at
  0x06010064), then spins.
- `0x0601002A` (C runtime): reads five linker symbols at
  0x06053494..0x060534A4 (values 0x0605483C, 0x060A40A8, 0x060A40A8,
  0x0607CFCC, 0x060A24DC) and (1) zeroes **.bss = 0x0607CFCC..0x060A24DC**,
  (2) copies .data from 0x0605483C to 0x060A40A8 until the destination
  reaches 0x060A40A8 -- an empty copy: **initialised data is used in
  place from 0x0605483C**. So [0x06010000, 0x0605483C) is code and rodata
  (strings from ~0x06052668, the file-name table at 0x06053DD8), and the
  image continues past .bss to 0x060B693C with uninitialised variables
  (the VDP2 shadow table at 0x060A27C4 is one).
- `main` (0x060219B4): sets two flags (0x0609E598, 0x060A0EC8), calls
  0x060A411C(0x060D0000, 0x10000), then runs the backup-RAM device
  selection (0x06021DE4 in a loop until it returns >= 0; the "Select
  type of Backup RAM to save game" screen BizHawk shows first), waits on
  0x06020CD4(0x280000) (the CD block), then 0x06021CE4, 0x060240B4(0),
  0x06021F5C, and enters the frame loop (0x06022038, 0x06029DA8,
  0x0602907C ...). Read in full in "Main loop" once the Eve scheduler is
  documented.

## Random numbers

Knuth's subtractive generator (the "ran3" of Numerical Recipes): a
state of 55 longwords at 0x060A0EDC (indices 1..55; 0x060A0EDA is the
index, u16), seeded by `sub_060240B4(seed)` -- `main` calls it with 0
at boot -- which scatters `seed - k` terms through the table at
positions `sub_060522C4()` returns (to read) and then runs the three
warm-up passes (x[1..24] -= x[32..55]; x[25..55] -= x[1..31]).
`sub_06024188()` draws one value: with i the index, x[i] -= x[i+31]
when i < 25 else x[i] -= x[i-24]; i advances and wraps 55 -> 1; the
result is x[i] & 0xFFFF of the *new* index. Draw sites (Ghidra
callers): the demo (0x0602D4BC), GameMain's random stage for mode 3
(`(r * 18) >> 16`, 0x06032494), the deals (0x060396F0, 0x0604026C,
0x06041730, 0x06042FC4, 0x0604492C, 0x06046724, 0x06049F8C, 0x0604B930,
0x0604CFA4, 0x0604D288, 0x0604D400). The port's `src/rng.c` is this
table and these two routines; `test/golden/rng_sha1.txt` pins the
stream from seed 0 (M2 verification).

## The stage table (0x06066C6C)

28 bytes per stage, in play order; a bonus stage (`CG_BNS.BIN`) follows
every third picture stage (entries 3, 6, 9, ...):

```
+0x00  u32  descriptor A: the 40x68 8bpp block that opens the file (2,720 bytes)
+0x04  u32  virtual address of the file's CRAM tail (size - 2,560)
+0x08  u32  0
+0x0C  u32  descriptor B: the 320x240 picture (76,800 bytes at file + 0xAA0)
+0x10  u32  virtual address of the 256-colour palette (tail + 0x800)
+0x14  u32  virtual address of the file (CG_ST01 = 0x02900000, the files
            laid end to end: CG_ST02 = 0x029140A0; CG_BNS = 0x025F0000)
+0x18  char *filename
```

A descriptor is 32 bytes, chained until a zero count: `{u32 defs, u32
count << 16, u32 src_vaddr, u32 src_size, u32 pn_vaddr, u32 pn_size, u32
cram_vaddr, u32 cram_size}`; a definition record is 16 bytes `{u16 w, u16
h, s16 hot_x, s16 hot_y, u16 bank, u16 0, u32 offset}`. Stage 0: descA
defines one 40x136 4-bit sprite (the file's 2,720-byte prefix, 40*136/2),
descB is the 320x240 photograph, which the game shows as a **VDP2 RBG0
bitmap** at VRAM 0x25E20000, its 256 colours from the file's tail (a CRAM
image: two 16-colour palettes at +32, the 256-colour one at +2,048). The
"virtual addresses" are per-file base constants; every file is read whole
into 0x00200000 and consumers relocate. `docs/gfx_engine.md` has the
definers, the loader, the draw queue and the full descriptor catalogue.

## Conventions

- Addresses are the loaded virtual addresses (file offset + 0x06010000).
- `sub_06XXXXXX` is a routine the tracer reached; `loc_06XXXXXX` a label
  inside one. Names from the game's own strings (the Eve task names) are
  used where they are certain and listed in `tools/sh2_names.txt`.

## Sections (filled in as the milestones land)

- Boot, init and the main loop
- The Eve task scheduler (`docs/eve.md`)
- V-blank and frame pacing
- Input: SMPC INTBACK, the peripheral ID test, the pad and the mouse
- The CD file loader and the file table
- Sprite definitions (`SprDefine*`) and the VDP1 command builder
- VDP2 screens and the shadow register table
- Palette fades (`AutoCol*`)
- The sound command layer
- The random number generator
- The tile layouts (`docs/layouts.md`)
- Rules per mode (`docs/rules.md`)
- The save record (`docs/save.md`)
