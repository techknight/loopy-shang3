# Graphics

Formats on the disc (`docs/disc.md`), what the port makes of them, and the
ROM budget. Nothing here is a byte of the game; every number is structure
or a measurement of the decoded data.

## Formats known from the files alone (M1)

Two layouts are fixed by their sizes and were confirmed by rendering
(`tools/sh_gfx.py --all build/gfx`, eyes only, gitignored):

- **Stage pictures** `CG_ST01..21`: a 320x240 8bpp photograph (the sea
  wall, the Longmen grottoes, ...) with its own 256-colour palette, and
  before it a 2,720-byte block (160-byte prefix + 2,560) that is *not*
  picture: laid out 40 bytes wide it is a 68-row table with values in a
  narrow range, different for 20 of the 21 stages. What the program does
  with it is an M2 question (the loader will say); it is not decoded yet.
  Two 16-colour sub-palettes with a magenta key follow the picture.
- **Tile sheets** `CG_PAIA1..3`, `CG_PAIB1..3`: 16x24 8bpp cells (384
  bytes each; 172 in the A sheets, 154 in B), holding the mahjong tile
  faces with their 3D edges, alternate face sets (bricks, birds,
  landscapes), the removal-effect frames and some cursor pieces. The
  three A sheets share one palette, the three B sheets another. Which
  cell is which tile kind comes from the program's tables (M2), not from
  the sheet order.

The other sheets (`CG_GAME`, `CG_TITLE`, `CG_SEL`, ...) are packed
sub-images of assorted widths; their rectangles are given by the
program's `SprDefine*` calls (M2) and are not guessed here.

## Colour

The Saturn packs a colour as `0BBBBBGGGGGRRRRR` (red low); the Loopy's
palette is `0RRRRRGGGGGBBBBB`. `sh_gfx.sat_to_loopy()` swaps the two
fields, losslessly. Each CG file uses up to all 256 entries (the census
is `sh_gfx.py --census`: 250-256 for the photographs, 60-90 for the tile
sheets), so a scene that shows a photograph *and* tiles will need a
merged palette; that merge and its error are measured when the first
such scene is built (M3), and declared in `docs/assets.md`.

## The asset store

`tools/extract_sh.py` writes `src/sh_gen/` (gitignored, stamped DO NOT
COMMIT): each picture and sheet as an LZSS blob (`tools/sh_lz.py`;
decoder `platform/lp_lz.c`, run from work RAM), pulled into the ROM by
`.incbin` from a generated assembler file, with the palettes and blob
tables in `sh_assets.h`. `test/golden/gfx_sha1.txt` holds SHA-1s of the
decoded pixels and converted palettes, so a decoder regression fails the
build without any disc bytes in the repository.

`SCENE=gallery` builds a viewer for the store (A/B next/previous, C
switches pictures and sheets, d-pad scrolls); verified in LoopyMSE
2026-09-08.

## ROM budget (measured 2026-09-08)

| Asset | Raw | LZSS | Note |
|---|---|---|---|
| 21 stage pictures (320x240) | 1,612,800 | ~1,370,000 | photographs compress 60-98%; cropping to 256 px (HFIT=crop) will take ~20% off |
| 6 tile sheets | 375,552 | ~88,000 | 22-26% |
| **store today** | | **1,461,827** | ROM 1,460 KB of 4 MB with the gallery build |

Still to add: the UI sheets' referenced rectangles (~2 MB raw, ~1 MB
packed, once M2 says which parts are used), the audio tables, the code.
The whole disc's graphics compress to 2.29 MB, so the cap holds even in
the worst case.

Work RAM: the gallery keeps one unpacked picture (76,800) and one sheet
(66,048); with the framebuffer machinery the build uses 211 KB of 504.

## The game scene's sprites and palette (M3, 2026-09-08)

Everything the Classic screen draws is now extracted by walking the
program's own tables (`tools/sh_sprites.py`; the addresses are section 5
of `docs/gfx_engine.md`) and emitted into `src/sh_gen/sh_game.h` with the
blobs beside it. No rectangle is hand-typed: each chain's 32-byte
descriptors and 16-byte definitions are read from A00.BIN, a virtual
address is resolved to a file by the base constants of section 1
(`--selftest` confirms all 39 of them against the stage table 0x06066C6C
and the catalogued source/palette ranges; only `CG_TEST.BIN`, which has no
load site, has no base), and the definers' height quirks are applied as
0x060257BA and 0x06025AF8 apply them.

What is extracted:

- **CG_GAME sprites by id 0..0xB7**: ids 0..28 the 32k_256 chain
  0x0606EAE4 (23 8x8 cells and the hidden-pass edge pieces), 29..183 the
  16-colour chain 0x0606EBA4 (boards, boxes, digits, cursor pieces, the
  shadow edges 128..133). 4bpp is two pixels a byte, high nibble first
  (the bytes go verbatim into VDP1 VRAM). `sh_game_def[id]` = {w, h, hx,
  hy, offset into the blob}, so the port cites the disassembly's ids.
- **The tile sheets** A1..A3 and B1..B3 as the definer trims them: 16x20
  cells (definitions 0..163 of A, 0..151 of B -- `docs/gfx_engine.md` says
  0..171; 164..172 are the 16x8/24x8 bottom edges, defined 4 rows tall),
  8-wide right edges, one 24x24 piece. `sh_tile_def_a/b` (the three files
  of a family share one definition table).
- **Face -> sprite** (`sh_tile_face[style][face]` from PTR_DAT_0606893C ->
  0x0606746C / 0x06067B5C / 0x0606824C): {anim, cell, points, time, se},
  148 records indexed by face; record 0 is empty; the face-down back the
  drawer reads at +0x6E8 is record 147's cell (the wall; `docs/game.md`
  calls it "entry 148"). Every record 1..147 has points 1 or 3, time 12,
  24 or 48, cell 0..43.
- **The edge tables** decoded from the drawer 0x0603F962:
  `sh_tile_edge[style][face-down][right|bottom][vis]` (0x06068948; the
  doc's 0x06068950 is its bottom-edge half, the strides are style 0x30,
  variant 0x10, kind 8), `sh_game_edge_hidden` (0x060689D8/E0, raw sprite
  ids 23..28 used by the half-transparent pass -- no +0x1D, unlike the doc)
  and `sh_game_edge` (0x060689E8/F0 + 0x1D = ids 128..133, single-colour
  shadow pieces the normal pass draws with the CMDCOLR override 0x2210).
  That override addresses a palette by absolute CRAM colour, which the
  extractor cannot resolve without the CRAM mode; the pieces are cut with
  their definition's own bank (1, colour 0x0842) and the port's drawer
  will have to settle it (open).
- **The cursor frames**: the 82 cells of 0x0606FDA4 that FUN_06032094
  lays into eight 24-row strips of the NBG0/NBG1 bitmap are the two
  players' cursors (hand, hand with 1/2, arrow, wand -- 11/11/11/8 frames
  each, 32x24 and 24x24), not "back-BG strips" as `docs/gfx_engine.md`
  reads them: NBG0 and NBG1 are one bitmap with two scrolls at priority 5,
  which is how PlCur draws without a sprite id (the doc's open item).
  `sh_game_bg_lz` + `sh_game_bg_def` + `sh_game_bg_strip`.
- **The NBG2 frame**: the 406 8x8 cells of 0x0606FD64 and `CG_GKEEP` (660
  pattern-name words) with the 56 definitions, which are rectangles of
  pattern names (w, h, byte offset into GKEEP), not pixels. The frame
  builder 0x0603948A uses definitions 0..17 and the text writer
  0x06028978 the three 128x56 fonts 18..20; those 240 cells keep every
  colour, the other modes' cells are nearest-colour.
- **The stage banners**: the stage table's `descA`, a 40x136 4bpp sprite
  per picture, drawn with palette bank 1 of the sprite CRAM bank = the
  CG_GAME 16-colour set's palette 1 (the ST file's own sub-palette 1
  differs from it only in entries 0 and 15; the banner uses nibble 15).
- **The photographs**, remapped (below).

### The merge policy (`tools/sh_pal.py`; docs/assets.md deviation 5)

One 256-entry palette per (tile style, stage picture), `sh_game_pal[3][21]`,
laid out so the blobs are shared:

| Indices | Content | Same in |
|---|---|---|
| 0 | transparent / black | all |
| 1..96 | the HUD art of every context -- the CG_GAME sprites, the cursor frames, the NBG2 cells, the 21 banners and CG_GARC (the stage game's HUD) -- 150 distinct colours quantised to 96 by the weighted median cut (the 16-colour sets are full of near-duplicates: mean error 0.11 of a step, worst 4.2, 35 colours off by more than 2; `docs/assets.md` 5) | all 63 palettes |
| 97..175 | the tile style's colours (its A and B sheets minus the fixed ones: 74 / 76 / 79 for styles 0..2; the B sheets add nothing) | every stage of a style |
| 176..191 | reserve: the platform's run-time copies of a tinted face's colours (the selection and hint tint, `docs/assets.md`); a face uses at most 21 colours, 16 covers 90% of them and the rest fall to the nearest copy | set at run time |
| 192..255 | the photograph, quantised to 64 entries | one stage |

So the sprite, cursor, frame and banner blobs are remapped once, the tile
blobs once per style, the photo blobs once per stage; a stage's palette is
fixed + style + photo, and switching the tile style mid-game (0x0603380A)
changes 79 entries and the tile blob only. The photograph loses colours:
weighted median cut over its used colours (it is already 8bpp, so at most
256), the colours already in the fixed region taken as free, eight Lloyd
iterations with the fixed colours as immovable centroids, then a
nearest-colour remap over the fixed and photo entries (never the style
slots, so one photo blob serves every style). Everything is sorted and
tie-broken, so the goldens (`test/golden/gfx_sha1.txt`, the `game.*`
keys) are stable. Why not one palette for all three styles: the three A
sheets together use 177 colours (220 with the HUD), which would leave the
photo 30 entries.

Measured error of the photographs (distance in 5-bit RGB units, over all
320x240 pixels; `extract_sh.py --report`):

| Stage | colours | entries used | mean | rms | max |
|---|---|---|---|---|---|
| ST01 | 253 | 64 | 0.45 | 0.74 | 4.47 |
| ST02 | 256 | 64 | 0.64 | 0.92 | 4.58 |
| ST03 | 255 | 63 | 0.50 | 0.73 | 1.41 |
| ST04 | 252 | 64 | 0.38 | 0.71 | 5.39 |
| ST05 | 255 | 64 | 0.59 | 0.91 | 3.74 |
| ST06 | 253 | 63 | 0.47 | 0.75 | 2.45 |
| ST07 | 253 | 62 | 0.60 | 0.86 | 2.45 |
| ST08 | 255 | 62 | 0.50 | 0.73 | 1.73 |
| ST09 | 253 | 64 | 0.52 | 0.95 | 7.48 |
| ST10 | 256 | 64 | 0.46 | 0.78 | 4.24 |
| ST11 | 255 | 64 | 0.50 | 0.75 | 2.24 |
| ST12 | 253 | 64 | 0.41 | 0.79 | 5.92 |
| ST13 | 255 | 64 | 0.43 | 0.71 | 4.36 |
| ST14 | 255 | 64 | 0.64 | 1.02 | 6.40 |
| ST15 | 254 | 64 | 0.67 | 1.08 | 6.00 |
| ST16 | 255 | 64 | 0.54 | 0.90 | 6.78 |
| ST17 | 250 | 64 | 0.70 | 1.09 | 5.83 |
| ST18 | 255 | 63 | 0.51 | 0.75 | 2.24 |
| ST19 | 254 | 64 | 0.47 | 0.74 | 3.46 |
| ST20 | 254 | 63 | 0.56 | 0.86 | 3.74 |
| ST21 | 254 | 63 | 0.37 | 0.70 | 5.00 |

A mean of 0.4-0.7 of a 5-bit step over 64 entries (the photographs'
250-odd colours cluster tightly; 16 entries went to the tint reserve,
which cost about 0.1 of a step) with a worst pixel 1.4-7.5 steps off: the last ten entries of
the budget go to the colours a weighted cut would strand (before that
the worst pixel was 5-10 steps off), and a photo pixel never shares an
entry with the fixed region, because the game tints the picture's CRAM
bank on its own during play (`docs/gfx_engine.md` "The picture tint")
and a shared entry would escape the port's tint (it did: white speckles
in the sky, 2026-09-08); side by side with the original
(`build/sprites/remap_st01.png`) the difference is not visible at 1:1.
The sprites and tiles are exact by construction (`sh_sprites.py
--selftest` checks every colour is in the palette). Not reproduced by a
palette: the VDP1 gouraud brightening of selected / hint-lit tiles (mode 4,
tables 0..3: a flat tint through the 16-entry reserve, `docs/assets.md`
6), the shadow pieces (VDP1 shadow mode halves the pixel beneath: a
nearest-half LUT, deviation 7) and the half-transparent hidden-tile pass
(open).

### Sizes (LZSS, `extract_sh.py --report`)

| Blob | Raw | Packed |
|---|---|---|
| 21 photographs, remapped (`sh_st_lz`, replacing the originals; the gallery shows them with `sh_pal_st` = the style-0 palette) | 1,612,800 | 1,155,797 (better than the originals' ~1,370,000: fewer colours) |
| 6 raw tile sheets (`sh_tiles_lz`, kept for the gallery) | 375,552 | 87,907 |
| CG_GAME sprites 0..0xB7 (`sh_game_spr_lz`) | 186,304 | 35,789 |
| 6 trimmed tile sheets (`sh_tile_lz`) | 312,864 | 80,057 |
| cursor frames (`sh_game_bg_lz`) | 58,752 | 9,407 |
| NBG2 cells (`sh_game_cells_lz`) | 25,984 | 6,739 |
| 21 banners (`sh_game_banner_lz`) | 114,240 | 28,173 |
| palettes `sh_game_pal[3][21][256]` | 32,256 | (uncompressed) |
| **blobs total** | | **1,403,869** |

ROM with the gallery build: 1,400 KB of 4 MB (`scripts/build.sh
SCENE=gallery`, 2026-09-08). The two 8bpp copies of the tile sheets cost
80 KB; the raw one goes when the gallery learns the trimmed form.
