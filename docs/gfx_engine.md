# The graphics engine: loader, sprite definitions, draw list, VDP2

How A00.BIN gets pixels from the CD to the screen. Read from Ghidra's
decompilation (`build/decomp/all.c`) and the listing (`build/a00.lst`);
addresses follow `docs/disasm.md`. Established facts from the other docs are
cited, not re-derived. "inferred" marks a reading that the code supports
but does not prove; "Open" at the end lists what was not found.

The engine is Sunsoft's own on top of three Sega libraries in the segment
after .bss (0x060A40A8..): a VDP1 sprite library (SPR: sprite table, VRAM
allocator, command builder), a VDP2 library (SCL: register image, screen
config, CRAM allocator, priorities) and the CD file system (GFS). Their
entry points are named here by what they do; the library segment is
Sega's, so its names are inferred from behaviour.

## 1. Files: the virtual address space and the loader

### The media flag 0x0609E59A

`main` (0x060219B4) sets the build flag 0x0609E598 = 1 and then, because it
is nonzero, **0x0609E59A = 1**. The flag selects where a file's bytes live:

| 0x0609E59A | Meaning | Who |
|---|---|---|
| 0 | the file is already at its virtual address (a development cartridge) | every consumer uses the vaddr directly |
| -1 | the files sit at their vaddr in a cartridge; `FUN_06021F26(vaddr,size)` `memcpy`s the file to 0x00200000 | dev build |
| 1 | **retail: the file is read from the CD into 0x00200000** (low work RAM) | `FUN_06021E34` / `FUN_06021EF4` |

Every consumer that touches file bytes relocates the same way when the flag
is nonzero: `ram = vaddr - file_base + 0x00200000` (the definers
0x060257BA/0x060259F0/0x06025AF8/0x06025D2E/0x06025EFE, the VDP2 copiers
0x06026FD8/0x060270AC/0x06026BB6/0x06026C42/0x06026E1C, the palette loader
0x06027374, the text writer 0x06028978, the stage loader 0x06032378). So a
"virtual address" is simply a per-file base constant; only one file is in
RAM at a time and it is always at **0x00200000**, a scratch buffer of at
most 0x80000 bytes (the size passed to the read; CG_TITLE, 386,688 bytes,
is the largest). Nothing is cached: each definer copies what it needs out
of the buffer into VDP1/VDP2 VRAM or CRAM at once, and the next load
overwrites the buffer.

### The virtual address map (from the load call sites)

There is no table; each scene's loader passes the constant. `FUN_06021F26`
is a no-op on the retail path but still documents the vaddr and a 0x64000
"size" (a cartridge window, unused on CD).

| File | vaddr | Size | Load site |
|---|---|---|---|
| `CG_TITLE.BIN` | 0x02100000 | 386,688 | 0602B1FC |
| `CG_CONF.BIN` | 0x02180000 | 102,336 | 0602C56C |
| `CG_GAME.BIN` | 0x021B0000 | 184,928 | 0603201C |
| `CG_PAIA1.BIN` | 0x02230000 | 66,752 | 060320F2 / 0603380A |
| `CG_PAIA2.BIN` | 0x02250000 | 66,752 | 060320F2 / 0603380A |
| `CG_PAIA3.BIN` | 0x02270000 | 66,752 | 060320F2 / 0603380A |
| `CG_PAIB1.BIN` | 0x02290000 | 59,648 | 060321AE / 0603380A |
| `CG_PAIB2.BIN` | 0x022B0000 | 59,648 | 060321AE / 0603380A |
| `CG_PAIB3.BIN` | 0x022D0000 | 59,648 | 060321AE / 0603380A |
| `CG_GARC.BIN` | 0x022F0000 | 44,832 | 06032278 |
| `CG_GORG.BIN` | 0x02300000 | 146,752 | 060322FC |
| `CG_GKEEP.BIN` | 0x02320000 | 2,640 | 06032460 |
| `CG_RANK.BIN` | 0x02330000 | 102,656 | 0602D99C |
| `CG_SEL.BIN` | 0x02370000 | 345,472 | 0602E8B8 |
| `CG_MAP.BIN` | 0x02470000 | 211,972 | 0602FA58 |
| `CG_END.BIN` | 0x024F0000 | 203,444 | 06030A42 / 06033270 |
| `CG_BNS.BIN` | 0x025F0000 | 106,848 | 060322CC / stage table |
| `CG_MESS.BIN` | 0x02670000 | 44,320 | 06031826 |
| `BGM.SND` | 0x02800000 | 439,386 | 06020CD4 (sound RAM, not 0x200000) |
| `SE.SND` | 0x02880000 | 494,665 | 06020CD4 |
| `CG_ST01.BIN` | 0x02900000 | 82,080 | 06032378 via the stage table |
| `CG_ST02..21.BIN` | 0x029140A0 + (n-2)*0x140A0 | 82,080 each | 06032378 |

`CG_STnn` are consecutive (each +82,080 = its size), matching the stage
table's `file_vaddr` column (0x06066C6C, `docs` brief). `CG_TEST.BIN`
(string 0x0605409D) has no load site in the decompile (the TestMain scene
loads nothing; scene 9's setup 0x06031A5C is VDP2-only).

### The two load routines

- **`FUN_06021E34(name, ofs)`** (asynchronous, used by most scenes): on
  the retail path `gfs = GFS_Open(GFS_NameToId(name))`
  (0x060ADF20 / 0x060ADFD0), `GFS_GetFileSize(gfs, &sctsize, &nsct,
  &lastsize)` (0x060AE1F4), then `GFS_NwFread(gfs, nsct, 0x00200000 + ofs,
  0x80000)` (0x060AE49C) retried until it accepts, then spins on
  `GFS_NwExecOne(gfs)` (0x060AE70A) until it returns 0 -- and **inside that
  spin it calls the frame sync 0x060216E4 whenever the fade flag
  0x0609ECE0 is set**, so a colour-offset fade keeps stepping while the CD
  reads (the fade is stepped from V-blank-IN, `docs/frame.md`). Then
  `GFS_Close` (0x060AE060), 0x060A2160 = 0, and one more frame sync. All
  callers pass `ofs = 0`. The whole file is requested in one read (nsct =
  the file's sector count); the sector size and the CD-block command
  sequence are inside the GFS library (Open).
- **`FUN_06021EF4(name, ofs)`** (synchronous): `GFS_Load(GFS_NameToId(name),
  0, 0x00200000 + ofs, -1)` (0x060AE2C2, -1 = whole file); the return is
  kept in 0x060A2160. Used by the game scene's loaders (GORG, GKEEP, BNS,
  MESS, the tile sheets on a mid-game set change 0x0603380A) and the stage
  loader.

`FUN_06020CD4(0x280000)` (main) loads `BGM.SND`/`SE.SND` through
`FUN_0602138C` on the CD path (sound RAM; `docs/audio.md`).

### Scene setup order (`FUN_06021F70`)

The scene-change routine (called with the scene id in 0x0609E5A4) runs:
`FUN_0602880C` (zero both CRAM shadows) -> `FUN_0602165C` (V-blank wait)
-> `FUN_0602882C` (CRAM shadow to hardware: black) -> an empty VDP1 frame
(`FUN_0602617C`/`FUN_060261E4`) -> three frame syncs -> `FUN_0602726C`
(zero all 0x80000 bytes of VDP2 VRAM) -> `FUN_06024A0E` (VDP2 screen
config, section 4) -> **`FUN_06025600`** (VDP1/sprite reset and the
scene's loader) -> `FUN_06026988` (VDP2 cell pointer, scroll reset, the
monitor font) -> sound (`FUN_06020FAA`/`FUN_06020FC0`) -> `FUN_06026B64`
(CRAM shadow copy, colour offset set to black, section 4). Scene 7 (the
ending) skips the VDP2 clear and VDP2 config (its picture stays up).

`FUN_06025600`: VDP1 VRAM reserved for the command tables
0x060802A4 = **0x134A0**; SPR library init `FUN_060A4184(0x06065EFC)`
(config: 0x44C commands per list, 8 gouraud tables, 0x100 CLUTs, 600
sprite-table slots at 0x0607D9FC, VRAM free list at 0x0607F16C); VRAM
used 0x0609E57C = 0; **next sprite id 0x0607D9FA = 0**; erase mode
`FUN_060AF38C(0, 1, 0)` (TVMR mode 0, resolution index 1 = 320x240, no
double interlace) and `FUN_060A438C(0)` (erase colour 0 over the whole
320x240); bucket flags 0x0607D9F8 = 0; the descriptor list pointer
0x0609E4DC = 0x0609E4E0; then the per-scene loader by 0x0609E5A4: 0
title 0x0602B168, 1 conf 0x0602C4AC, 2/3 game 0x06031D90, 4 demo/rank
0x0602D8F4, 5 select 0x0602E800, 6 map 0x0602F930, 7 end 0x060309F4, 8
message 0x06031804, 9 test 0x06031A5C; then two frames are flushed
(`FUN_0602573A` twice). Those loaders set VDP2 priorities and colour
calculation (section 4) and call the scene's file loader + definer set
(section 5). The game scene's files are loaded across frames by GameMain
(0x060328D0; `FUN_06033270` chains 0x0602B1FC/0x0602D99C/0x0603201C/
0x0602FA58 with the fade `FUN_060285B4(0xFF00, 0x1E, 0, 0x1F)`).

## 2. Descriptors, definitions and the definers

### Descriptor (32 bytes, chained until `count == 0`)

```
+0x00 u32 defs        pointer to `count` 16-byte definitions
+0x04 u16 count       (the u32 is count<<16)
+0x08 u32 src_vaddr   pixel data in the file (vaddr)
+0x0C u32 src_size
+0x10 u32 pn_vaddr    pattern-name data (only the VDP2 cell descriptors 0x0606FD64, 0x06071864)
+0x14 u32 pn_size
+0x18 u32 cram_vaddr  the palette block in the file (vaddr)
+0x1C u32 cram_size   0x200 (one 256-colour palette), 0x800/0x1000 (16-colour palette sets)
```

Every definer loops `for (; desc->count; desc += 32)`, so one call can
register several blocks; in practice each chain has one descriptor
(section 5 lists them all).

### Definition (16 bytes)

```
+0x00 u16 w        pixels
+0x02 u16 h        pixels
+0x04 s16 hx       hot spot: offset from the draw point to the sprite's left (-w/2 for centred art)
+0x06 s16 hy       hot spot y (-h/2)
+0x08 u16 bank     palette selector (meaning per definer, below)
+0x0A u16 0        unused (0 in all 1,700 definitions)
+0x0C u32 off      byte offset of the pixels from src_vaddr
```

The hot spot is not consumed by the engine: tasks read their scene's
definition table directly (e.g. ConfMain's drawer 0x0602CC74 reads
`def.hy` at 0x0607054A and `def.bank` at 0x0607054C and puts them in the
draw request), so it is a convention for the tasks. Rows are packed
(w bytes per row for 8bpp, w/2 for 4bpp), no padding.

### The definers ("SprDefine*")

All take `(first_id, desc, file_base)` (0x060257BA has an extra `colmode`
before the base), return `first_id + count`, and the caller stores the
result back into **0x0607D9FA (the next free sprite id)**: sprite ids are
allocated in load order. Each pushes `desc` onto the list at 0x0609E4E0
(pointer 0x0609E4DC; read only by the ChrTest debug viewer 0x060507A0).
Before each definition they check `used + bytes > 0x80000 - 0x134A0`
(0x0609E57C, 0x060802A4) and on overflow print the string at (1, 0x1B)
through `sub_06028EEC`, flush the monitor (`FUN_060271F8`) and stop.

| Definer | Pixel format in the file | VDP1 colour mode (CMDPMOD bits 3-5) | `bank` -> CMDCOLR / palette | Extra |
|---|---|---|---|---|
| `SprDefine16` 0x060257BA | 4bpp, w*h/2 bytes | `colmode` arg: 0 = 16-colour bank (all callers), 8 = CLUT | CMDCOLR = (bank & 0xFFF) << 4 (CRAM 16-colour palette number) | with colmode 8, 16 CLUTs of 16 colours from `cram` (`| 0x8000`) into the VDP1 CLUT area via 0x060A43EE. Defs 0x63..0x65 of the CG_GAME 16-colour set get h-4. |
| `SprDefine256` 0x060259F0 | 8bpp, w*h bytes | 0x20 (256-colour bank) | CMDCOLR = (bank & 0xFF) << 8 | copies straight from the load buffer |
| `SprDefine32k_256` 0x06025AF8 | 8bpp + a 256-colour palette at `cram + bank*0x200` | 0x28 (RGB 15-bit) | none: pixels are converted to 15-bit RGB, palette entry `| 0x8000`, index 0 -> 0 (transparent) | via a heap buffer (0x060A4130 malloc / 0x060A40A8 free; heap 0x060D0000, 64 KB, from `main`). **Height quirk**: h-4 for CG_GAME defs 0x17..0x19, for CG_PAIA* defs with w >= 16 and index < 0xB6, for CG_PAIB* defs with w >= 16 (the tile art is 16x20 in a 16x24 cell). |
| 0x06025D2E | same as 0x06025AF8 | 0x28 | same | no list push, no overflow check: the mid-game tile-set switch (0x0603380A) redefines the sheet at id 0xB8 |
| `SprDefine32k_16` 0x06025EFE | 4bpp + a 16-colour palette at `cram + bank*0x20` | 0x28 | converted to RGB | used for CG_BNS (0x0606EC64) |

The library define `FUN_060A4428(id, colmode, colr, w, h, src)`: sprite
table entry `id` (10 bytes: `{u16 vram/8, u16 CMDSIZE = (w/8)<<8|h, u16
colmode, u16 colr, u16 alloc_units}`, 600 entries at 0x0607D9FC, pointer
0x060A2728) gets VDP1 VRAM from the allocator `FUN_060A4FC6` (free list at
0x060A27A0; base pointer 0x060A2758 = 0x25C00000 set by 0x060AF2D0) and
`src` is `memcpy`ed (0x06052750) into it. Sizes: 4bpp w*h/2, 8bpp w*h,
RGB w*h*2, rounded to 32 bytes. So **a sprite id is an index into that
table**, and a scene's ids are: CG_GAME sprites 0..0xB7, tile sheet from
0xB8, then whatever loads next (section 5).

### Palettes

`FUN_06027374(screen_mask, cram_vaddr, file_base)`: 512 bytes (256
colours) into the **CRAM shadow** at 0x0609ED26 + bank*0x200 and the
output copy 0x0609FD26 + bank*0x200, where `bank = FUN_060A6F3C(mask)` is
the CRAM offset the SCL allocator gave that screen (`FUN_060A6E20(mask,
colours, 0)` in the scene setups: e.g. the game allocates 256 colours each
for sprites (0x100), NBG0 (4)/NBG1 (8), NBG2 (0x10) and RBG0 (1)). The
stage loader 0x06032378 does the same by hand for RBG0's bank. Screen
masks in this library: 1 = RBG0, 2/4 = NBG0, 8/0x80 = NBG1, 0x10 = NBG2,
0x20 = NBG3, 0x100..0x8000 = sprite priority groups 0..7 (from the
CRAOFA/CRAOFB decoding in 0x060A6F3C and the CCRxx writes in 0x06027FE4).
The shadow reaches hardware in `FUN_0602882C` (V-blank-IN, 2048 words from
0x0609FD26 to 0x25F00000, `docs/frame.md`'s `sub_0602882C`) and at scene
start (`FUN_06026B64`: 0x0609ED26 -> 0x0609FD26, 4 KB). Only the first
0x200 bytes of a file's palette block are loaded even when `cram_size`
is 0x800/0x1000 (the 16-colour sprites address palettes inside that
256-colour bank with `bank<<4`). CRAM entry 0..15 = the monitor palette
(0x06065E7C, `FUN_06024A0E`); 0x25F0001E is the profiler colour
(`docs/eve.md`).

## 3. The per-frame draw

### The draw request (0x30 bytes; tasks keep one at work+0x10)

```
+0x00 u32 link (FIFO chain)     +0x04 u32 link (LIFO chain)   -- filled by the submit
+0x08 u16 type   0 normal sprite, 1 scaled, 2 distorted, 3 polygon, 4 polyline
+0x0A u16 bucket 0..7 (0 = front, 7 = back)
+0x0C u16 CMDCTRL flip/zoom-point bits (0x10 h-flip, 0x20 v-flip; zoom point in bits 8-11 for type 1)
+0x0E u16 CMDPMOD flags: colour-calc bits 0-2 (3 half-transparent, 4 gouraud), 0x100 mesh; the flush ORs 0x80 (end-code disable)
+0x10 u16 CMDCOLR override, 0xFFFF = the definition's bank (or RGB colour for polygons)
+0x12 s16 sprite id; negative = do not draw
+0x14 s32 x  16.16          +0x18 s32 y  16.16
+0x1C s16 dx0,dy0  +0x20 dx1,dy1  +0x24 dx2,dy2  +0x28 dx3,dy3   vertex offsets added to (x,y)
+0x2C s16 gouraud table id, 0xFFFF = none
```

**Submit `FUN_06026108(req)`**: copies the 0x30 bytes to the frame arena
(0x060802A8, pointer 0x0608D0E8, count 0x0609E57A; reset by the frame
begin 0x060260D4) and links it into bucket `req+0xA`: head list
0x0608D10C[b] (new record first) and first-in list 0x0608D0EC[b]. 15
direct callers (e.g. Classic's tile drawer 0x0603F962, ConfMain 0x0602CC74,
0x0602DC8C, 0x0602F504, the mode tasks 0x06042A58/0x06045EDC/0x0604AFF4)
plus the text drawer 0x0602890E.

**Frame begin `sub_0602617C`** (`docs/frame.md`): resets the buckets,
opens the command list (`FUN_060A46C4`: toggles the double buffer index
0x060A275C, command slot 4), system clip (0x13F, 0xEF), user clip
(0,0)-(0x13F,0xEF), **local coordinates (0,0)** -- the origin is the
top-left, so the -160,-120 hot spots of the full-screen definitions mean
"draw centred at (160,120)". The frame buffer is 320x240 (erase area
(0,0)-(319,239): EWLR 0, EWRR 0x50EF via 0x060AF45A); the VDP2 display is
320x224 (TVMD 0x8000), so rows 224..239 of the sprite frame exist but are
never shown (inferred from the two sizes).

**Flush `sub_0602623A`** (`docs/frame.md`): for b = 7 down to 0: if
bit b of 0x0607D9F8 is set walk 0x0608D0EC[b] (submission order) else
walk 0x0608D10C[b] (reverse submission order); for each record with
id >= 0 build one VDP1 command through the library: type 0
`FUN_060A4C40(0, CMDCTRL, CMDPMOD|0x80, COLR, id, &xy, gour)`, 1
`FUN_060A4D44` (2 points), 2 `FUN_060A4E84` (4 points), 3 `FUN_060A4AC8`
(polygon, mode |0xE8), 4 `FUN_060A4B7C` (polyline, |0xC0). VDP1 draws in
command order, so **bucket 7 is drawn first (the back) and bucket 0 last
(the front)**; within a default (LIFO) bucket the last-submitted sprite is
behind the earlier ones. The game scene sets 0x0607D9F8 |= 2 (bucket 1 in
submission order, 0x06031D90). The normal-sprite builder fills
CMDSRCA/CMDSIZE from the sprite table, `CMDPMOD = flags & ~0x38 |
table.colmode`, `CMDCOLR = override != 0xFFFF ? override : table.colr`
(CLUT mode: CLUT base + n*4), CMDXA/YA = xy, CMDGRDA = gouraud base + id*4.

**Frame end `sub_060261E4`** -> `sub_0602623A` -> `FUN_060A4768`: writes
the end command (0x8000); in erase-by-polygon mode (0x060A27A6 == 0xFFFF)
it fills slots 0..2 with local-coord (0,0), a polygon over the erase area
in colour 0x060A27A4, and a local-coord restore; then `FUN_060A48E0` ->
`FUN_060AF5D4` requests the frame change. The VDP1 registers are written
by the library's V-blank handlers (`docs/frame.md`'s "SMPC poll" is the
SBL system routine): V-blank-IN `sub_060AA460`: on request state 3 TVMR
(0x25D00000) = shadow 0x060A3EA0 | 8 (VBE); V-blank-OUT `sub_060AA544`:
FBCR (0x25D00002) = shadow 0x060A3EA2 | 3 (FCM+FCT: manual change and
erase each frame), or | 8 / | 0xC by TVSTAT's ODD bit when double
interlace 0x060A3EA4 is set. Shadows from `FUN_060AF38C`: TVMR 0
(16-bit 512x256 frame buffer), FBCR 0, EWDR 0. PTMR is not written by
name in the decompile (Open).

## 4. VDP2

### Register image and publish

The SCL init (`loc_060A651C`, from `FUN_060A64B0` in the scene's VDP2
setup) writes 0x060A27C4 = 0x25F80000 (the hardware pointer) and builds
the **register image at 0x060A27C8** (TVMD 0x8000 first). It is published
by `FUN_060A6B56`, called from the V-blank-IN handler `sub_060AA460` when
the display mode 0x060A2508 == 2 and VDP1 is idle (0x060A2518 == 0): two
word copies `FUN_060A6BF0(dst, src, len<<2)` with pointers
0x060A27B0/0x060A27B4 (len 0x060A24DC) and 0x060A27B8/0x060A27BC (len
0x060A24DE), then `FUN_060A6A70`. A second block at 0x060A36C4 carries
the priority/colour-calc/colour-offset registers (CRAOFA/B at +4/+6,
CCCTL +0xC, PRISA..PRISD +0x10.., PRINA +0x18, CLOFEN 0x060A3704, the
colour offsets at 0x060A36F6.. and 0x060A36FC..); its exact register
mapping is Open (the game's ratio writes at 0x060A36E2.. and the library's
priority writes at 0x060A36D4 disagree by 2 bytes).

### Screen configuration (`FUN_06024A0E` -> SCL `FUN_060A5968(mask, cfg)`)

Config bytes `{display, charsize, pnamesize, flip, platesize, coltype,
datatype, ?, bmpsize, ..., plate_addr[16]}` (SBL SclConfig, inferred).
Common to every scene but title and map (`FUN_06024B94`, 0x0609E5C2 = 0):

| Screen | Format | VRAM | Used for |
|---|---|---|---|
| NBG0 (mask 4) | 8bpp bitmap 512x256 | 0x25E60000 (B0) | the game's back-BG strips (`FUN_06032094`: 8 rows of 11 32x24 cells at +n*0x3000), CONF/SEL 320x240 pictures |
| NBG1 (8) | 8bpp bitmap 512x256 | 0x25E60000 (same bitmap, scrolled separately) | |
| NBG2 (0x10) | cells 8x8, 2-word pattern names, 256 colours, 2x1 planes | PN 0x25E18000, cells from 0x25E00040 | the game's frame/score cells (GKEEP), the map screen's cell map at 0x25E18100 |
| NBG3 (0x20) | cells 8x8, 2-word PN, 16 colours | PN 0x25E1C000, font 0x25E17000 | the debug monitor text (`sub_06028EEC`) |
| RBG0 (1) | 8bpp bitmap 512x256 | 0x25E20000 (A1) | **the stage photograph** (`FUN_06032378`: def[0] 320x240 rows copied with a 512-byte stride) |

Also: back colour table at 0x25E7FFFE (`FUN_060A5198`, black), a
line/rotation table at 0x25E7FF00 (`FUN_060A8F7C`, init) and 0x25E16F00
(game), VRAM bank mode bytes (1,1,0,3,1,0) via `FUN_060A53C8/53EC`.
Title (`FUN_06025014`, 0x0609E5C2 = 3, monitor off): NBG0 = **15-bit RGB
bitmap 512x512 at 0x25E00000** (`FUN_060270AC` copies 320x512 words with
a 1024-byte stride: the 0x50000-byte block covers all of VDP2 VRAM), no
other screen. Map (`FUN_060250C8`, 0x0609E5C2 = 4): NBG0 8bpp bitmap
1024x256 at 0x25E40000 (the 640x208 map copied at 0x25E46000 with a
1024-byte stride, `FUN_06026FD8(.., flag 1)`), NBG2 cells (PN 0x25E18000)
holding the road/points map (`FUN_06026E1C(variant, 0x06071864, pal 1, 0,
0x25E18100, base)`: 64-cell rows of u32 pattern names `| pal<<16 | +2`),
NBG3 monitor.

So the game itself is **VDP1 sprites over three VDP2 layers**: RBG0 (the
photo, colour-offset set B fades it independently), NBG0/NBG1 (the back
strips) and NBG2 (the cell frame drawn by `FUN_0603948A` from the 8x8 cell
definitions 0x0606FD64 whose pattern-name words are `CG_GKEEP.BIN` --
2,640 bytes = 660 u32, so GKEEP is a pattern-name table, not an image).
Cells: `FUN_06026BB6(desc, base)` copies the 8bpp cell bitmaps to the VDP2
cell pointer 0x0608D12C (= 0x25E00040 at scene start, `FUN_06026988`, so
the first cell number is 2); `FUN_06026C42` is the 4bpp->8bpp variant.

### Priorities and colour calculation per scene

`FUN_060A6FFC(mask, pri)` (SCL) sets PRIxx; `FUN_06027FE4(mask, ratio)`
sets the CCRxx ratio (ratio >= 0x20 disables that screen's colour calc)
and mirrors it in the byte array 0x0609ED18[0..12] (sprite groups 0-7,
NBG0, NBG1, NBG2, NBG3, RBG0) that `AutoColMixSet` starts from.

| Scene (setup) | Priorities (screen = pri) | Colour calc |
|---|---|---|
| title 0x0602B168 | sprites 0xFF00=7, NBG0=6, NBG1=5, NBG2=4, NBG3=3, RBG0=2 | -- |
| conf 0x0602C4AC | NBG3=7, sprites=6, 0x1D (RBG0,NBG0,NBG1,NBG2)=5 | sprite group 7 ratio 0x18 |
| game 0x06031D90 | spr1=7, NBG3=6, NBG0=5, NBG1=5, spr2..6=4, spr0=3 (mode 2: NBG2=4, spr0=3; else NBG2=4 and 3), spr7=0, RBG0 (arg lost) | 0xFF1C (all sprites, NBG0, NBG2, NBG3) = 0x1F; spr7 = 0; RBG0 = 0 |
| demo/rank 0x0602D8F4 | NBG3=7, NBG2=6, sprites=5, NBG0=?, NBG1=3, RBG0=2 | -- |
| select 0x0602E800 | spr1=7, NBG3=6, spr2..7=4, 0x1D=3 | -- |
| map 0x0602F930 | spr1=7, NBG2=5, spr2..7=4, NBG3=3, 0xD (RBG0,NBG0,NBG1)=2 | -- |
| end 0x060309F4 | NBG3=7, NBG2=0, sprites=0, NBG1=3, RBG0=2 | -- |
| message 0x06031804 | NBG3=7, 0xFF1D=6 | -- |
| test 0x06031A5C | NBG3=7, NBG2=6, sprites=5, NBG1=3, RBG0=2 | -- |

Every scene start also sets the monitor layer NBG3 to ratio 0x10
(`FUN_06026B64`).

### Fades

Two mechanisms, both stepped from V-blank-IN (`loc_0602767A` ->
`FUN_06027688` over the records 0x0609ECE0 (colour offset A) and
0x0609ECFC (B), `docs/frame.md`):

- **Colour offset** (VDP2 COAR/COAG/COAB and COBR/G/B, per screen mask):
  `FUN_060274D2(set, mask, r, g, b)` sets it at once (scene start:
  set A = -31 on 0x13C = sprites0+NBG0..3, set B = -31 on RBG0 -- the
  scene comes up black); `FUN_06027548(set, frames, frames_g, frames_b,
  from_r, from_g, from_b, to_r, to_g, to_b)` ramps it (0x7FFF = keep the
  current start, -1 = same frame count); `FUN_0602745A` = fade set A to
  -31 in 0x28 frames plus the sound fade `FUN_06020F88(0x28)`,
  `FUN_0602749C` the same for set B (the game's exit, `FUN_06033270`).
  Record: byte +0 active, +2 set, +4 mask, +6 frame counter, +8/+A/+C/+E
  frame counts, +0x10..+0x14 current values in 6.10 fixed point (+0x200
  bias), +0x16..+0x1A per-frame steps; `FUN_06027688` adds the steps and
  writes `(value >> 10) << 3` into the register shadow.
- **`AutoColRamOffsetSet`** (registration 0x06027990(cram_offset, count,
  frames, frames_g, frames_b, from_r, from_g, from_b, to_r, to_g, to_b),
  task 0x06027AF8, pool 0x0609E550, record 0x28): frames_g/b of -1 mean
  `frames`; +0x1C..+0x20 = from << 10 (+0x200 bias after the steps are
  taken), +0x22..+0x26 = ((to - from) << 10) / frames per channel
  (`sub_06052168`), +0x10 = the largest frame count. Each frame the task
  counts +0x0E up, adds a channel's step while the count is within its
  frames, and calls `FUN_06027844(offset, count, cur_r >> 10, cur_g >> 10,
  cur_b >> 10)`, which rewrites `count` CRAM entries of the output shadow
  0x0609FD26 from the source 0x0609ED26 with each 5-bit channel offset
  and clamped to 0..31 -- a palette fade that the V-blank CRAM copy then
  shows; at +0x10 frames the task kills itself and the last offsets stay.
  Ported as `platform/lp_palfx.c`.
- **The picture tint** (`sub_06033B60(what, frames)`): the stage picture
  is shown through this ramp on RBG0's bank (`(bank & 0x7F) << 9`, 256
  entries) with the offsets of the table **0x060671BE** (6 x {r, g, b}
  s16; `sh_tint` in sh_game.h): entry = the mode 0x0609E5A8 for a
  picture stage (0x0609E58E == 0) -- Classic (-15, -4, -15), Greatwall
  (-15, -11, -4), Beijing (-6, -18, -6), Qingdao (-4, -9, -17) -- and
  entry 4 (5, -5, -15) for a bonus stage (0x0609E58E == 1; the flag's
  polarity per `docs/stage_clear.md`). `what`: 0 = from
  the tint to 0 (the reveal: the mode tasks on a clear, 0x32 frames);
  1 = from 0 to the tint (`sub_0603355A`, the scene's fade-in at
  GameMain frame 0x1E; the frame count is whatever r5 holds, the
  fade-in's 0x32 -- open); 2 = -31 to 0; 3 = the tint to -31 (the fade
  out: 300 frames on the continue/game-over paths, 10 for
  GameBackBgPrint); 4 = -31 to 0; 5 = -31 to the tint. Verified: the free
  mode's CRAM bank 4 (RBG0) under BizHawk is ST01's palette with exactly
  (-15, -4, -15) applied (`bizhawk/nbg2_dump.lua`, cram_shadow_in vs
  cram_shadow).
- **`AutoColMixSet`** (0x060285B4(mask, frames, from_ratio (-1 = current
  from 0x0609ED18), to_ratio), task 0x060287AC): ramps the colour-calc
  ratio through `FUN_06027FE4` every frame.

## 5. Catalogue: what each scene defines

Notation: `desc` = descriptor address, `defs` = the definition table, ids
= the sprite ids they get when loaded in the scene's order (the counter
0x0607D9FA restarts at 0 per scene). Full dumps of every definition were
produced from these addresses with the format in section 2 (a 16-byte
record per entry); `tools/extract_sh.py` can walk the same chains.

| Scene | Descriptor (desc -> defs, n) | Definer | Source | ids | Notes |
|---|---|---|---|---|---|
| Title (0x0602B19C) | 0x060704B4 -> 0x06070364, 21 | 256 | CG_TITLE+0 (0xE480) | 0..20 | menu words (456x16, 88x16, ...), 232x56 / 280x56 logos, digits 16..208 x 8 |
| | 0x06070504 -> 0x060704F4, 1 | VDP2 RGB `FUN_060270AC` | +0xE480 (320x512, 0x50000) | -- | NBG0 RGB bitmap; palette +0x5E480 -> sprite bank |
| Conf (0x0602C4E8) | 0x060709D4 -> 0x06070544, 73 | 16 (colmode 0) | CG_CONF+0 (0x59C0) | 0..72 | ids 13..23 word strips 32..88 x 8, 24..33 8x8 digits, 34.. |
| | 0x06070A24 -> 0x06070A14, 1 | VDP2 8bpp `FUN_06026FD8` -> 0x25E60000 | +0x59C0 (320x240) | -- | palettes: sprites +0x185C0, NBG0 +0x18DC0 |
| Demo/Rank (0x0602D932) | 0x06070E24 -> 0x06070A64, 60 | 32k_256 | CG_RANK+0 (0x8300) | 0..59 | palette +0x18D00 |
| | 0x06070E74 -> 0x06070E64, 1 | VDP2 8bpp -> 0x25E61008 | +0x8300 (304x224) | -- | NBG0, palette +0x18F00; gouraud tables 0x0606660E/0x06066616 (`FUN_0602D9B2`) |
| Select (0x0602E83E) | 0x060712A4 -> 0x06070EB4, 63 | 256 | CG_SEL+0 (0x41580) | 0..62 | |
| | 0x060712F4 -> 0x060712E4, 1 | VDP2 8bpp -> 0x25E60000 | +0x41580 (320x240) | -- | palettes: sprites +0x54180, NBG0 +0x54380 |
| Map (0x0602F990) | 0x06071794 -> 0x06071334, 70 | 32k_256 | CG_MAP+0 (0xBCC0) | 0..69 | palette +0x33404 (0x400: two) |
| | 0x06071824 -> 0x060717D4, 1 | VDP2 8bpp (stride 1024) -> 0x25E46000 | +0xBCC0 (640x208) | -- | NBG0 |
| | 0x06071864 -> 0x060717E4, 4 | `FUN_06026BB6` cells + `FUN_06026E1C` PN | cells +0x2C4C0 (0x3AC0), PN +0x2FF80 (0x3484) | -- | def 1..3 = three 320x224 maps (mode 0 -> 2, 1 -> 3, 2 -> 1), def 0 the 8x8 cell |
| End (0x06030A28) | 0x06071914 -> 0x060718A4, 7 | 256 | CG_END+0 (0xB540) | 0..6 | five 64x40 frames, 56x144, 152x168; palette +0x306B4 |
| Message (0x06031826) | 0x060720B4 -> 0x06071EE4, 29 | 16 | CG_MESS+0 (0xA520) | 0..28 | palette +0xA520 (0x800) |
| **Game** (0x06031F28) | 0x0606EAE4 -> 0x06068EF4, 29 | 32k_256 | CG_GAME+0 (0x940) | 0..28 | 23 8x8 cells + edge pieces; palette +0x2BC60 |
| | 0x0606EBA4 -> 0x060690C4, 155 | 16 | CG_GAME+0x940 (0x16820) | 29..183 (0xB7) | boards, boxes, digits; palette set +0x2BE60 (0x1000) |
| | 0x0606FDA4 -> 0x0606F364, 82 | VDP2 8bpp via `FUN_06032094` | CG_GAME+0x17160 (0xE580) | -- | 82 32x24 cells; 8 strips of 11 into 0x25E60000+n*0x3000; palette +0x2CE60 |
| | 0x0606FD64 -> 0x0606F884, 56 | `FUN_06026BB6` cells | CG_GAME+0x256E0 (0x6580); PN = CG_GKEEP (0xA50) | -- | 8x8 cells (+ 16x16, 144x32) for NBG2; `FUN_0603948A` builds the frame, `FUN_06028978` writes text; palette +0x2D060 |
| Tile sheet A (modes 0,2,3) | 0x0606F1E4/0x0606F224/0x0606F264 -> 0x06069EA4/0x0606AA14/0x0606B584, 183 | 32k_256 at id **0xB8** | CG_PAIA1/2/3 (0x102C0) | 0xB8..0x16E | see below |
| Tile sheet B (mode 1) | 0x0606F2A4/0x0606F2E4/0x0606F324 -> 0x0606C0F4/0x0606CAB4/0x0606D474, 156 | 32k_256 at id 0xB8 | CG_PAIB1/2/3 (0xE700) | 0xB8..0x153 | |
| GARC (0x06032278) | 0x0606EBE4 -> 0x06069A74, 67 | 16 | CG_GARC+0 (0xAF20) | next free | palette = CG_GAME's (+0x2BE60) |
| GORG (0x060322FC) | 0x0606EB24 -> 0x0606E1F4, 19; 0x0606EB64 -> 0x0606E324, 124 | 32k_256; 16 | CG_GORG+0 (0xF340); +0xF340 (0x13800) | next free | palettes +0x22B40; CG_GAME's |
| Stage (0x06032378) | `descA` -> 0x0606DE34.., 1 | 16 | CG_STnn+0 (0xAA0) | next free | **40x136 4bpp** (bank 1), hot spot (-20,-68): the stage banner |
| | `descB` -> 0x0606FC04.., 1 | VDP2 8bpp -> 0x25E20000 | +0xAA0 (320x240) | -- | RBG0; palette = table's `pal_vaddr` into RBG0's CRAM bank and its fade copy |
| Bonus (table entry CG_BNS) | 0x0606EC24 -> 0x0606DF84, 25 | 16 | CG_BNS+0 (0x4AE0) | | 64x24, 248x88, 16x16/16x24 pieces (bank 3..7); skipped when 0x0609E5B0 == 1 |
| | 0x0606FE24 -> 0x0606FD54, 1 | VDP2 8bpp | +0x6B60 (320x240) | -- | palette +0x19F60 |
| Bonus sprites (0x060322CC) | 0x0606EC64 -> 0x0606E114, 14 | 32k_16 | CG_BNS+0x4AE0 (0x2080) | next free | 160x32, 64x16, 24x32 ... palettes +0x19760 (0x800) |

Stage tables (28 bytes per entry `{descA, cram_vaddr, 0, descB,
pal_vaddr, file_vaddr, name}`): **0x06066C6C** 30 entries = ST01, ST02,
ST03, BNS, ST04, ST05, BNS, ST06, ST07, BNS, ... ST20, ST21, BNS (a bonus
after every two pictures from ST04 on), indexed by the stage number
0x0609E5B8; **0x06066FB4** (mode 3, index 0x0609E5BC) 18 entries ST02..
ST19; **0x06066A20** (the free mode, 0x0609E5B0 == 1, index byte
0x060A0E61 -- the picture chosen in its menu, 0 at first) 21 entries
ST01..ST21 (`sh_free_pic`). `cram_vaddr = file + 0x136A0` (the
two 16-colour sub-palettes, 0x800 declared), `pal_vaddr = file +
0x13EA0` (the 256-colour tail).

### The tile sheets ("ChrPai")

A `CG_PAIA*` file is a column of 16x24 8bpp cells (384 bytes each,
`docs/disc.md`). Definitions 0..171 are those cells in order
(`off = i*0x180`, hot spot (-8,-12)); 172..181 are 8-pixel-wide side
pieces (8x16 / 8x24, hot spot x = +8: the 3D right edge drawn beside a
tile) and 24x8 / 16x8 bottom edges; 182 is a 24x24 piece. All cells with
w >= 16 are defined **16x20** (h-4), so the art is the top 20 rows. B
sheets: 152 cells + 4 edge pieces (24x8, 8x24 at (-12,-16)). The three
files of a set are the three tile-face styles (0x0609E5A0 = 0..2; the
select screen's choice) and only one is resident: switching mid-game
reloads and redefines at id 0xB8 (0x0603380A, then GKEEP is reloaded).

Tile kind -> cell: `PTR_DAT_0606893C[0x0609E5A0]` = 0x0606746C /
0x06067B5C / 0x0606824C, 148 records of 12 bytes `{u32 anim_seq (0 =
static, e.g. 0x06072318), s16 cell, s16 ?, s8 se (-1 = none), ...}`;
Classic's tile drawer 0x0603F962 draws `id = 0xB8 + cell` (its "+0xb8"),
with gouraud mode 4 for the raised look (tables set by 0x06032494's
scene), half-transparency (mode 3) for the hidden-tile pass, and the
side/bottom edge pieces from the tables 0x06068948/0x06068950 (+0xB8) or
0x060689D8..0x060689F0 (+0x1D, CG_GAME ids) chosen by the tile's
neighbour bits.

## 6. Text

Three text paths:

- **Sprite text `FUN_0602890E(glyph_table, req, base_id, x, y, advance,
  str)`**: for each character `g = glyph_table[c]` (s16, -1 = skip);
  sets `req.id = base_id + g`, submits, advances `x` by `advance` pixels.
  The table 0x06066464 (128 s16) maps '0'..'9' -> 24..33, 'p'..'y' ->
  13..22, 'a' -> 50, 'n' -> 51, '|' -> 53, '~' -> 52, DEL -> 49 -- the
  CG_CONF 16-colour set (ids 24..33 are 8x8 digits, 13..22 word strips),
  used by ConfMain 0x0602CC74 and by 0x0602DC8C (rank naming) with an
  advance of 8. Numbers are formatted by `FUN_06028886(digits, value,
  buf)` (space-padded, powers of ten at 0x060728F0).
- **VDP2 cell text `FUN_06028978(col, row, str, font, base)`**: writes
  u32 pattern names into NBG2's table at 0x25E18000 + row*0x100 + col*4
  (64 cells per row); the glyph for `c` is the GKEEP word at
  `defs[font+0x12].off + (c-0x10)*4` (defs = 0x0606F890's table) `|
  0x20000002` (special-priority bit, char base +2). Cell art is the 8x8
  set from CG_GAME+0x256E0.
- **Debug monitor `sub_06028EEC(row, col, str)`** (`docs/eve.md`): queues
  the string (0x0608D134, up to 0x618 chars; `FUN_06027188`) for
  `FUN_060271F8`, which writes `char + 0xB80` into NBG3's table at
  0x25E1C000 + col*0x100 + row*4 unless 0x0609E5C2 == 3 (title). The 4bpp
  font is generated at 0x25E17000 by `FUN_06026CD4` from a 1bpp 8x8 font
  (128 glyphs; colours 1/2), palette CRAM 0..15.

## Open

- The CD-block command level (sector size, the 0x25890000 command
  sequence) is inside the GFS library; only the GFS calls are traced.
- PlCur (0x0604F308) draws through neither `FUN_06026108` nor
  `FUN_0602890E` directly; it uses a sine table (`FUN_06010CB4`, table
  0x06010CD4, 256 steps) and state functions at 0x06068E90. Its sprite
  ids and submitter are not identified.
- The exact register layout of the SCL block 0x060A36C4 (the 2-byte
  disagreement above) and which routine writes PTMR.
- The meaning of the SclConfig byte at +8 and of `FUN_060A727C(0,2)`,
  `FUN_060A6D7C(7,1)`, `FUN_060A6C0C(1)`, `FUN_060A6DFC(0x13F)` in the
  VDP2 init.
- Which modes load GARC vs GORG (the calls are in GameMain's state
  machine, not read here) and the ids they receive.
- The stage file's two 16-colour sub-palettes (`cram_vaddr`) are declared
  by `descA` but no loader copies them into CRAM in the paths read.
