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
  table at 0x060A27C4 and published from there. TVMD = 0x8000: 320x224,
  non-interlaced.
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
