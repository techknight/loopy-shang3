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
