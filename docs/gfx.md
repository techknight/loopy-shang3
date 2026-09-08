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
