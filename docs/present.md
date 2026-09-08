# Present: VDP2 registers, CRAM, and the VDP1 command list

How a built frame reaches the hardware: the VDP2 register shadow and its
flush, the palette copy, the colour-offset steppers, and the VDP1
command-list flush at frame end. Read from Ghidra (`build/decomp/all.c`)
and the listing (`build/a00.lst`); pointer tables in the library segment
were read from the image (`saturn_disc`). Conventions of `docs/disasm.md`;
the frame loop and V-blank handlers are `docs/frame.md`.

The segment after .bss (0x060A40A8..) is two Sega SBL libraries
(inferred from the API shapes and data layout; no name strings survive):
**SPR** (VDP1: 0x060A4130..0x060A4FDC, 0x060AF2D0..0x060AF5D4) and **SCL**
(VDP2: 0x060A5198..0x060AAxxx). Names below are the SBL ones where the
match is clear, marked inferred.

## 1. VDP2

### The shadow

- `0x060A27C4` = pointer to the register base 0x25F80000, and the shadow
  `0x060A27C8` = TVMD is initialised by the SCL init at 0x060A651C
  (called from `sub_060A64B0`, itself from the game's VDP2 setup
  `sub_06024A0E`): TVMD 0x8000, EXTEN 0, VRSIZE 0, RAMCTL 0x2000, then
  the rest.
- `0x060A27C8 + reg` mirrors registers 0x00..0xDF (TVMD .. LWTA1L).
  0x060A28A8 / 0x060A2928 are the rotation parameter tables A/B (0x80
  bytes each; `sub_060A66EC` ids 1/2 write their +0x44/+0x48).
- Registers 0xE0..0x11F are shadowed separately at 0x060A36C4..0x060A3703
  (SPCTL at 0x060A36C4, PRISA 0x060A36D4, PRINA 0x060A36DC, CCRSA
  0x060A36E2, CCRNA 0x060A36EA, CLOFEN 0x060A36F2, COAR 0x060A36F6 ..
  COBB 0x060A3700) with a dirty byte `0x060A3704` (bits 0x80, 0x40, 0x20,
  0x10, 0x08, 0x04 per group, set through the bit-field helper
  0x06052100).
- The whole-table dirty flag `0x060A24E8` (0/1/2) is set to 1 by
  `sub_060A66D0` (SCL_Close, after every SCL_Open/MoveTo), by
  `sub_060AA610` (SetWindow), `sub_060A6C0C` (colour RAM mode) and
  `sub_060A5214` (TV mode).

### Who writes it, and when

The tracer's `SmpcIntback` (**`sub_060AA460`, called from V-blank-IN**) is
not the SMPC poll: it is the SPR/SCL V-blank routine. It is a state
machine on `0x060A2508` (u16), which the SCL init sets to **0** through
`sub_060AA418` (also 0x060A250C = 1, 0x060A2510 = 0x060A2514 = 0x060A2518
= 0x060A251C = 0x060A2520 = 0x060A3DB4 = 0). Only the test scene changes
it (`sub_060AA210` from 0x06031CF8). In mode 0 it does exactly:
`sub_060A6B56(); 0x060A2518 = 0` (0x060AA4BE). (Modes 2/3 flush only when
0x060A2518 is set, mode 3 also writes TVMR |= 8 and FBCR |= 3 for a
manual frame change; mode 1 counts 0x060A2514 against 0x060A2510.)

**`sub_060A6B56`** (SCL_DisplayFrame-like, inferred): if `0x060A24E8 == 2`
first copies two VRAM blocks (`0x060A24DC/DE` words from
0x060A27B4/0x060A27BC to *0x060A27B0/*0x060A27B8 -- pattern/cell copies,
inferred); if 1 or 2, **`sub_060A6A70`**, then `0x060A24E8 = 0`; always
**`sub_060A6C70`**. All copies are 16-bit word loops by CPU
(`sub_060A6BF0(dst, src, bytes)`), no DMA.

`sub_060A6A70` order of register writes (dst = *0x060A27C4):
1. optional NBG0/NBG1 table copies (`0x060A3680[0..1]` flags: line/cell
   scroll tables to VRAM, inferred);
2. if `0x060A24EE == 1`: 0x80 bytes 0x060A28A8 -> *0x060A369C (rotation
   table A to VRAM); == 2: 0x100 bytes (A and B); (0xFF = none, the
   image's initial value);
3. `0x00..0x27` TVMD, EXTEN, VRSIZE, RAMCTL, CYCA0..CYCB1, BGON, MZCTL,
   SFSEL, SFCODE (0x28 bytes from 0x060A27C8);
4. `0x28..0x6F` CHCTLA/B, BMPNA/B, PNCN0..PNCR, PLSZ, MPOFN/R, MPAB..
   (0x48 bytes from 0x060A27F0);
5. `0x70..0xAF` SCXIN0..SCYN3, ZMCTL, SCRCTL, VCSTA, LSTA, LCTA, BKTA
   (0x40 bytes from 0x060A2838);
6. `0xB0..0xBF` RPMD..RPTAL (0x10 bytes from 0x060A2878);
7. `0xC0..0xDF` WPSX0..LWTA1L (0x20 bytes from 0x060A2888).

`sub_060A6C70`: first `0x060A7B08` (a library auto-fade stepper, modes 1-3
over palette/colour-calc/scroll -- inferred, idle unless enabled), then
per dirty bit of 0x060A3704: 0x80 -> `0xE0..0xEF` SPCTL, SDCTL, CRAOFA/B,
LNCLEN, SFPRMD, CCCTL, SFCCMD; 0x40 -> `0xF0..0xF7` PRISA..PRISD; 0x20 ->
`0xF8..0xFD` PRINA, PRINB, PRIR; 0x10 -> `0x100..0x107` CCRSA..CCRSD; 0x08
-> `0x108..0x10F` CCRNA, CCRNB, CCRR, CCRLB; 0x04 -> `0x110..0x11F`
CLOFEN, CLOFSL, COAR, COAG, COAB, COBR, COBG, COBB. Each group is written
only when its bit is set (the bit is cleared through 0x06052100).

The game side of V-blank-IN (`sub_06021716`, run mode 0x0609E59C == 0):
- `0x060A2518` (busy: 1 from frame begin `sub_0602165C`) == 0: count
  0x0609E564, `sub_060AA460`, then `loc_0602767A` unless 0x0609E59B.
- busy != 0 and not paused (0x0609E588): if `0x0609E590` `sub_060218E8`
  (the cursor scroll triples -> SCL shadow, `docs/cursor.md`);
  `sub_060AA460` (register flush, busy = 0); `sub_060218E8` again if
  0x0609E590; unless `0x0609E59B` (1 during `sub_06021F70`'s setup):
  **`sub_0602882C`** then `loc_0602767A`.

So in this build the VDP2 registers are rewritten every V-blank-IN on
which an SCL setter ran, and the palette only on V-blank-INs that follow
a completed game frame.

### CRAM

- Mode: `sub_06024A0E` calls `sub_060A6C0C(1)`: RAMCTL = (RAMCTL & 0xFFF)
  | 0x1000, CRMD = 1 (RGB 5:5:5, 2048 entries), dirty.
- Per frame: **`sub_0602882C`** copies 0x800 words (4 KB, the whole
  CRAM) from the palette shadow `0x0609FD26` to 0x25F00000 with a CPU
  word loop (0x06028830). The shadow is written by 0x06026B64,
  0x06027374, 0x06027844 (the `AutoCol*` fades), 0x0602880C, 0x06032378.
- Scene time: `sub_060A6E20(id, count, flag)` (11 callers, e.g.
  `sub_06024A0E(0x20, 0x10, 0)`) allocates palette slots in a table
  0x060A370C and returns their CRAM address (base 0x25F00000, slot size
  0x400/0x800 by mode) -- inferred SCL colour-RAM allocator; the writes
  go through 0x060AF770. Not on the frame path.

### Colour offsets `loc_0602767A` (V-blank-IN tail)

Two calls of `sub_06027688` over the steppers 0x0609ECE0 (offset A) and
0x0609ECFC (B), 0x1C bytes each: +0 active, +2 0 = A / else B, +6 frame
(pre-incremented), +8 total frames (+6 == +8 ends it), +0xA/+0xC/+0xE
per-channel end frames, +0x10/+0x12/+0x14 current R,G,B (s16, 6.10),
+0x16/+0x18/+0x1A per-frame deltas. It writes `(v >> 10) << 3` into
0x060A36F6.. (COAR, COAG, COAB) or 0x060A36FC.. (COBR, COBG, COBB) and
sets dirty bit 0x04, so a step computed at V-blank N is written by
`sub_060A6C70` at V-blank N+1. Set up by the `AutoColRamOffsetSet` task
family (0x06027990..).

### TV mode

`sub_06024A0E` -> `sub_060A5214(0, 1, 0)`: interlace 0 (TVMD &= 0xFF3F),
vertical 1 (TVMD |= 0x10: 240 lines, 0x060A24EC = 0xF0), horizontal 0
(HRESO 0: 320, 0x060A24EA = 0x140, and the BIOS clock call at 0x06000320
when *0x06000324 differs). So the shadow TVMD is **0x8010, 320 x 240**;
`docs/disasm.md` says 0x8000 (224 lines) -- see Open. `sub_060A6D7C(7, 1)`
sets SPCTL: sprite type 7, SPCLMD = 1, SPWINEN = 0.

### The other candidates

- `sub_0602123C` (V-blank-OUT): 8 channels of 0x18 bytes at 0x0607D4D4;
  `sub_060212FE` decodes nibble-packed samples (`sub_060214E6`) or
  silence (`sub_060215D6`) into ring buffers 0x0607D594 + ch*0x20, or
  `0x060ABC2C(ch)` posts a stop; gated by `0x06065D80`, set to 1 only in
  `sub_06021028` (CD streaming). A PCM streamer, not the present.
- `sub_060271F8` / `sub_06027178`: the monitor text layer (pattern names
  + 0xB80 into 0x0608DDBC lists), and `sub_06023028`: peripheral init.
- `sub_06027688` is the colour-offset stepper above; `sub_060218E8` the
  cursor scroll publish; `sub_0602882C` the CRAM copy.

## 2. VDP1

### Init (scene start, `sub_06025600`)

`sub_060A4184(&0x06065EFC)` (SPR_Initial, inferred) with the config
{0x44C commands per buffer, 8 gouraud tables, 0x100 CLUTs, 0x258
character slots, 1, 0, char table 0x0607D9FC (10 bytes each: CGadr>>3,
HVsize, colour-mode bits, default CMDCOLR, blocks), 0x0607F16C,
0x0608029C, 0xA0}. Its 0x060AF2D0 writes **TVMR = 0** (16 bpp, 512-wide
frame buffer), **FBCR = 0** (automatic 1-cycle change), **PTMR = 2**
(draw at frame change), EWDR 0x8000, EWLR 0, EWRR 0xFFFF, then
`sub_060AF45A(0x8000, 0, 0, 319, 239)`: EWLR = 0, EWRR = 0x50EF (erase
window 0,0..319,239), and sets 0x060A2758 = 0x25C00000, 0x060A2524 = 1.
`sub_060AF38C(0, 1, 0)` (SetTvMode): TVMR = 0, frame 320 x 240 (table
0x060A2538 entry 1 -> 0x060A3E98/0x060A3E9C), non-interlace
(0x060A3EA4 = 0). `sub_060A438C(0)` (FrameEraseData): erase colour 0 with
the same window. With mode 0x060A2508 == 0 the library's V-blank-OUT
`sub_060AA544` is idle, so the **frame-buffer swap is the VDP1's own
1-cycle mode**: change and erase every V-blank, draw started by PTMR = 2.

VDP1 VRAM layout (from `sub_060A4184`, inferred): command 0 at
0x25C00000 is a permanent jump; buffer A at 0x25C00020 (0x450 slots),
its 8 gouraud tables, buffer B, its tables, then 0x100 CLUTs of 0x20
bytes, then character data (allocator 0x060A4FC6, 32-byte blocks,
0x4000 - used). Commands are written **directly into VDP1 VRAM** as they
are queued; there is no separate copy at flush time.

### Frame begin `sub_0602617C`

`sub_060260D4`: 0x0609E57A = 0 (entry count), bump pointer 0x0608D0E8 =
0x060802A8, and the 16 list heads 0x0608D0EC[8] / 0x0608D10C[8] = 0. If
`0x0609E58C == 0`: set it and
- `0x060A46C4(0)` SPR_2OpenCommand: toggles the buffer (0x060A275C ^= 1),
  index 0x060A2734 = 4, write pointer 0x060A27A8 = buffer + 0x80, writes
  CMDCTRL 0x4000 (skip) there and advances (slot 4 is a placeholder;
  slots 1..3 are the reserved erase-polygon sequence, unused here);
- `0x060A4970(0, {0x13F, 0xEF})` SPR_2SysClip: CMDCTRL 9, XC/YC;
- `0x060A49C8(0, {0, 0, 0x13F, 0xEF})` SPR_2UserClip: CMDCTRL 8;
- `0x060A4924(0, {0, 0})` SPR_2LocalCoord: CMDCTRL 10, and 0x060A271C/
  0x060A2720 = (0, 0).
Each writes one 32-byte command at *0x060A27A8 and bumps 0x060A2734.

### The queue

`sub_06026108(entry)` (15 callers: the sprite-put routines 0x0602CC74,
0x0602D040, 0x0602DC8C, 0x0602F504, 0x0603F962, 0x06042A58, 0x06045EDC,
0x0604AFF4 ...) copies the caller's entry into a 0x30-byte node from the
bump allocator (0x0602612C) and links it into bucket `entry+0x0A`:
node[0] = newer, node[4] = older; `0x0608D10C[p]` = newest, `0x0608D0EC[p]`
= oldest. Capacity: the arena 0x060802A8..0x0608D0E8 is 0xCE40 bytes =
exactly **0x44C (1100) nodes**, the SPR config's commands per buffer;
0x0609E57A counts (no overflow check in `sub_06026108`).

| Offset | Meaning |
|---|---|
| +0x08 | type: 0 normal sprite, 1 scaled, 2 distorted, 3 polyline, 4 polygon |
| +0x0A | priority bucket 0..7 (0 = front) |
| +0x0C | CMDCTRL base (flip bits; 0 normally) |
| +0x0E | CMDPMOD base (the flush ORs 0x80 ECD; 0xE8 / 0xC0 for polyline / polygon) |
| +0x10 | CMDCOLR; 0xFFFF = the character's default (char table +6) |
| +0x12 | character id into 0x0607D9FC (< 0 = entry skipped) |
| +0x14, +0x18 | x, y 16.16 |
| +0x1C..+0x2A | four (dx, dy) s16 vertex offsets added to (x, y) |
| +0x2C | gouraud table index; 0xFFFF = none |

### The flush `sub_0602623A` (from `sub_060261E4` at frame end)

`sub_060261E4` copies the 8 bytes {0, 0xA0, 0, 0x78} (0x06065F14) to a
dead local, then if `0x0609E58C`: clear it, `sub_0602623A`, then
`0x060A4768` SPR_2CloseCommand.

Buckets are emitted **7 down to 0**, so bucket 0 is drawn last (on top).
Inside a bucket the order is chosen per bucket by `0x0607D9F8` (zeroed
in `sub_06025600`, bits set by 0x06031D90): bit clear -> walk from the
newest via +4 (reverse insertion: the **first queued entry ends on top**);
bit set -> from the oldest via +0 (insertion order, last queued on top).
Every entry with `+0x12 >= 0` becomes one command through the library,
vertices = (x>>16, y>>16) + offsets:

| type | call | command |
|---|---|---|
| 0 | `0x060A4C40(0, ctrl, pmod\|0x80, colr, char, xy, gour)` | CMDCTRL = ctrl (0 = normal sprite), CMDPMOD = pmod & 0xFFC7 \| char colour-mode bits, CMDCOLR (CLUT chars: 0x060A2774 base + colr*4), CMDSRCA/CMDSIZE from the char table, XA/YA, CMDGRDA = 0x060A27AC base + gour |
| 1 | `0x060A4D44` | CMDCTRL \|= 1 (scaled), XA/YA and XC/YC (or XB/YB with the 0xF00 zoom-point bits) |
| 2 | `0x060A4E84` | CMDCTRL \|= 2 (distorted), XA..YD |
| 3 | `0x060A4AC8(0, pmod\|0xE8, colr, xy, gour)` | CMDCTRL 5 (polyline), CMDPMOD as given, CMDCOLR |
| 4 | `0x060A4B7C(0, pmod\|0xC0, colr, xy, gour)` | CMDCTRL 4 (polygon) |

CMDLINK is never written (sequential). `SPR_2CloseCommand` (0x060A4768):
`sub_060A48E0` (pending gouraud copy, if any), writes CMDCTRL 0x8000 (END)
at the current slot, then retargets command 0: CMDCTRL 0x5000 (skip,
jump-assign) with CMDLINK = this buffer's first slot (+0x10 when the
erase polygon is off, i.e. 0x060A27A6 != 0xFFFF; otherwise it emits the
three erase commands first). That link rewrite is the whole
double-buffer switch; the hardware picks it up at the next automatic
frame change.

### `sub_0602617C`'s library calls

`0x060A46C4` OpenCommand, `0x060A4970` SysClip, `0x060A49C8` UserClip,
`0x060A4924` LocalCoord, `0x060A4768` CloseCommand, `0x060A4428`
SetChar(id, colourMode, colour, w, h, data) (used by the `SprDefine*`
loaders 0x060257BA / 0x060259F0 / 0x06025AF8 / 0x06025EFE), `0x060A43EE`
SetLookupTbl(idx, 16 words), `0x060A438C` FrameEraseData(colour),
`0x060A4184` Initial(config). These match Sega's SBL SPR library in
argument order and command words; the SCL half (`0x060A66BC` Open,
`0x060A66EC` MoveTo, `0x060A66D0` Close, `0x060A6944` Zoom, `0x060AA610`
SetWindow, `0x060A5214` TV mode, `0x060A6C0C` colour-RAM mode,
`0x060A6D7C` sprite mode) likewise. Not SGL.

## Open

- TVMD 0x8010 (240 lines) from the code versus 0x8000 in
  `docs/disasm.md`; the system clip is 0..0xEF and the cursor clamps to
  0xF3, consistent with 240. Needs an emulator register read.
- `docs/frame.md` names `sub_060AA460` the SMPC poll; it is the SPR/SCL
  V-blank-IN routine. The INTBACK path is 0x060AC6DC / 0x060ACB1A.
- The two VRAM block copies of `sub_060A6B56` mode 2 and the NBG0/NBG1
  table copies in `sub_060A6A70` (which SCL setters schedule them).
- `0x060A7B08`'s fade modes and whether any scene enables them.
- `0x0607D9F8` bits set by 0x06031D90 (which buckets draw in insertion
  order) and the exact arena end for the 0x30-byte nodes.
- Whether the VDP1 ever falls behind the 1-cycle change (EDSR is only
  polled by the game's V-blank-OUT for its counters).
