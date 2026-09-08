# Tile layouts

Where each mode's board shapes live in A00.BIN, their record formats, how a
stage number selects one, and decoded examples. Addresses are loaded
virtual addresses (`docs/disasm.md`); every table is in the rodata that
follows the code (0x0605483C.. is used in place, never copied). "inferred"
marks a reading not yet confirmed by a second route.

## Summary

| Mode | Table | Entry | Count | Selected by |
|---|---|---|---|---|
| Classic (mode 0) | 0x06072B44 | 300 bytes: 5 layers x 15 rows x u32 column bits | 30 (0x06072B44..0x06074E6C) | stage 0x0609E5B8 (free mode 0x0609E5B0 == 1: stage-1, wrapping to 29) |
| Greatwall (1) | 0x06074E6C | 32 bytes: 8 rows x u32 bit-stream (2 bits per tile) | 30 (entries 30.. are zero) | stage 0x0609E5B8 |
| Beijing (2) | 0x0607576C | 128 bytes: 8 rows x 16 cells, one byte per cell | 30 (entries 30/31 zero) | stage, or stage*2+1 when 0x0609E5B0 == 1 |
| Qingdao (3) | 0x06077B6C | 300 bytes, same format as Classic, left 16 columns only | >= 22 look valid; 1P picks 0..17 | 0x0609E5BC = RNG*18>>16 (sub_06032494) or 0x060A0E62[3] |

The stage table at 0x06066C6C (28 bytes per stage, `docs/disasm.md`) only
describes the stage's *picture* (CG_STnn / CG_BNS); the board shape is the
layout entry above with the same index.

## Classic: 0x06072B44, 30 layouts of 300 bytes

Read by the deal routine `sub_0604026C` (0x060402CA..0x06040352):

```
stage = 0x0609E5B8;  if (0x0609E5B0 == 1) { stage -= 1; if (stage < 0) stage = 29; }   ; 0x060402CA
words = 0x06072B44 + (stage * 2400 / 32) * 4       ; = stage * 300 bytes   ; 0x060402DE..0x060402EE
for layer in 0..4: for row in 0..14: w = *words++ ; for col in 0..31: bit 31-col set -> a tile
```

So an entry is 75 big-endian u32 words: `word[layer*15 + row]`, bit
`31 - col` = a tile whose *top-left half-cell* is (row, col) of that layer.
Every one of the 30 entries has exactly 144 bits set (dump over the whole
table; the word after the last entry, 0x06074E6C, is Greatwall's table).
Per-layer counts of the 30 layouts:

```
 0: 76/38/24/4/2   1: 78/44/22/0/0   2: 76/43/16/9/0   3: 74/46/24/0/0   4: 67/43/24/9/1
 5: 80/48/14/2/0   6: 74/37/19/14/0  7: 72/42/16/8/6   8: 65/43/28/8/0   9: 62/47/29/6/0
10: 60/54/25/5/0  11: 62/49/27/6/0  12: 60/44/23/15/2 13: 73/44/21/6/0  14: 74/45/18/5/2
15: 69/52/20/3/0  16: 73/53/18/0/0  17: 72/52/20/0/0  18: 72/38/20/10/4 19: 76/45/17/6/0
20: 70/45/21/6/2  21: 66/46/23/8/1  22: 70/52/15/7/0  23: 70/44/20/10/0 24: 81/49/14/0/0
25: 73/53/18/0/0  26: 71/45/22/6/0  27: 72/42/22/8/0  28: 74/46/24/0/0  29: 87/36/16/4/1
```

(29 = 87/36/16/4/1 is the classic "turtle"; it is also the layout the
debug key forces with `0x0609E5B8 = 0x1D` in `sub_06032F6A`.)

### Cell geometry

A layout cell is half a tile: 8 x 10 px. A tile occupies 2 x 2 cells
(16 x 20 px) and is stored only at its top-left cell; the bit grid is
32 x 15 cells = 16 x 7.5 tiles, so odd columns/rows are the half-tile
staggers. Screen position of a tile at (layer, row, col)
(`sub_0603FED0`, 0x0603FED0):

```
x = originX + col*8 - layer*4        ; originX = work+0x4C  (0x26 for Classic 1P: GameMain 0x06032C82)
y = originY + row*10 - layer*4       ; originY = work+0x4E  (0x2D; 0x35 in the free mode)
```

so every layer up is shifted 4 px up and left (the 3D edge). In
`docs/game.md` the same (layer,row,col) indexes the work-area grids.

### Layout 0 decoded (`#` = a tile's top-left cell; each tile also covers the cell to its right and the row below)

```
layer 0 (76)                          layer 1 (38)
................................      ................................
.#.#....#.#.........#.#....#.#..      ................................
............#.#.#.#.............      ..#......#...#.#.#...#......#...
.#.#....#.#.........#.#....#.#..      ................................
............#.#.#.#.............      ..#......#...#.#.#...#......#...
.#.#....#.#.........#.#....#.#..      ................................
............#.#.#.#.............      .........#...#.#.#...#..........
........#.#.........#.#.........      ................................
............#.#.#.#.............      .........#...#.#.#...#..........
.#.#....#.#.........#.#....#.#..      ................................
............#.#.#.#.............      ..#......#...#.#.#...#......#...
.#.#....#.#.........#.#....#.#..      ................................
............#.#.#.#.............      ..#......#...#.#.#...#......#...
.#.#....#.#.........#.#....#.#..      ................................
................................      ................................
layer 2 (24)                          layer 3 (4)            layer 4 (2)
................................      row 4:  col 15         row 5: col 15
................................      row 6:  col 15         row 9: col 15
................................      row 8:  col 15
..#......#....#.#....#......#...      row 10: col 15
................................
.........#....#.#....#..........
................................
.........#....#.#....#..........
................................
.........#....#.#....#..........
................................
..#......#....#.#....#......#...
................................
................................
................................
```

### Stage selection (SelMain 0x0602EAE0, registration sub_0602E8D2)

- `sub_0602E8D2` starts every game at stage 0, mode 0 (0x0602EA3A:
  `0x0609E5B8 = 0`, `0x0609E5A8 = 0`).
- Mode select `sub_0602EB48`: a 2 x 2 grid; left/right toggle 0<->1 and
  2<->3, up/down toggle 0<->2 and 1<->3, sound 6 on change. Modes:
  0 Classic, 1 Greatwall, 2 Beijing, 3 Qingdao (the order of the
  registration calls at 0x06032C34..0x06032C60 and the task names).
- Password entry `sub_0602F10C`: a cursor over 30 symbols (`+0x5C`, +-1
  left/right, +-10 up/down, 0x27 = "end"), three picks (`+0x5E..+0x62`)
  from the symbol table 0x06066748 (`0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ?!.`).
  The three symbols are compared with the password table at
  **0x060729DC**: `ptr = *(u32*)(0x060729DC + stage*12 + mode*4)`,
  30 stages x 3 modes (Qingdao has none), each pointing at a 3-char
  string in 0x060546D4.. (`A00 B11 C22 D33 E44 F55 G66 H77 188 J99 K0A
  L1B ...` for Classic stages 0..29; Greatwall's start at `B11`,
  Beijing's at `C22`: each mode's list is the same sequence shifted by one).
  A match sets `0x0609E5B8 = stage` (0x0602F494) and starts the game
  (`sub_0602FA58`: the map, then `GameMain_reg`).
- Demo (`sub_0602D4BC`): stage = RNG*9>>16 (0..8), Qingdao RNG*18>>16.
- After a clear, `sub_0603339E` (0x060333A4) does `0x0609E5B8 += 1` and
  goes to the map; stage 29 clears into the ending (`sub_060333B2`).
  The stage table's CG_BNS entries (every 4th stage: 3, 7, 11, ...) give
  the memory-card bonus game instead of a picture reveal (`docs/rules.md`).

## Greatwall: 0x06074E6C, 30 layouts of 32 bytes

Read by `sub_060431E8`: `words = 0x06074E6C + stage*32`, one u32 per row,
8 rows, MSB first, as a bit stream over 32 half-cells: bit 0 = one empty
cell (consumes 1 bit); bit 1 = a tile 2 cells wide, and the *next* bit says
0 = normal tile (sequential id) / 1 = a fixed wall tile (face 0x93). No
stagger, no layers: the board is 8 rows of up to 16 tiles, cell 8 px, row
20 px, plus a hidden floor row 8 of walls (`sub_06042FC4`). Tile counts of
the 30 entries (tiles/walls):

```
0 106/0  1 84/16  2 96/0   3 84/16  4 90/0   5 86/10  6 98/0   7 100/13 8 114/0  9 92/10
10 98/0  11 82/18 12 88/0  13 94/15 14 108/0 15 88/26 16 88/0  17 76/22 18 96/0  19 78/18
20 94/0  21 84/16 22 64/0  23 102/6 24 108/0 25 88/10 26 106/0 27 88/14 28 102/0 29 124/0
```

Odd-numbered entries have walls (inferred: the free-mode variants, as in Beijing).
Entries 30..33 are all zero, so 30 (inferred). Layout 0 (`#` tile, `W` wall,
2 cells each):

```
..# # # # # # # # # # # # # # ..
.# # # # # # # ..# # # # # # # .
# # # # # # # ....# # # # # # #
.# # # # # # ......# # # # # # .
..# # # # # ........# # # # # ..
.# # # # # # ......# # # # # # .
# # # # # # # # # # # # # # # #
.# # # # # # # ..# # # # # # # .
```

## Beijing: 0x0607576C, 30 layouts of 128 bytes

`sub_06046836`: `bytes = 0x0607576C + index*128`, index = stage (1P) or
stage*2+1 (0x0609E5B0 == 1); 8 rows x 16 columns, one byte per cell: 0
empty, 1 tile, 0xFF fixed wall (face 0x93). Cell = a full tile (16 x 20
px), single layer. Even entries are full 128-tile boards; odd entries carry
2..8 walls (1: 126/2, 3: 126/2, 5: 124/4, 7: 124/4, 9: 124/4, 11: 126/2,
13: 122/6, 15: 120/8, 17: 120/8, 19: 122/6, 21: 124/4, 23: 124/4, 25:
126/2, 27: 124/4, 29: 120/8). Entries 30/31 are zero; 0x0607676C..
0x06077B6C holds further 128-byte grids (entries 32, 33 are full boards) --
Open: what uses them. Layout 1:

```
###############W
################   (6 more full rows)
W###############
```

## Qingdao: 0x06077B6C, 300-byte entries, left half only

`sub_0604B930`: `words = 0x06077B6C + (stage*2400/32)*4` with stage =
0x0609E5BC (same idiom as Classic, 0x060402DE). Same 5 x 15 x 32-bit format
but only bits 31..16 (columns 0..15) are set: 73 tiles per entry (36
pairs + the goal tile); at build time every tile is mirrored to column
+16 (cell +18 in the guarded grid) so the board is two 16-column halves
of 73 tiles = 146 tiles, one of which per half is the goal (faces 0x91 /
0x92). Entries 0..21 all have 73 tiles; `sub_06032494` draws 0..17 for a
1P game, so at least 18 are meant to be used (Open: the true count; the
table would end at 0x06079084 for 18 entries). Layout 0, left half:

```
layer 0 (32)       layer 1 (23)       layer 2 (14)      layer 3 (4)
....#.#.........   .....#..........   ................  ................
................   ................   .....#..........  ................
#.#.#.#.#.#.....   .#.#.#.#.#......   ................  .....#..........
................   ................   ...#.#.#........  ................
..#.#.#.#.......   ...#.#.#........   ................  .....#..........
................   ................   ...#.#.#........  ................
#.#.#.#.#.#.....   .#.#.#.#.#......   ................  ....#.#.........
................   ................   .#.#.#.#.#......  ................
#.#.#.#.#.#.....   .#.#.#.#.#......   ................  (rows 8..14 empty)
................   ................   .#.......#......
#.#.....#.#.....   .#.......#......   ................
................   ................   (rows 11..14 empty)
#.#.....#.#.....   .#.......#......
................   ................
................   ................
```

## Open

- Why the free mode (0x0609E5B0 == 1) uses Classic entry stage-1 (entry
  29 for stage 0) -- see "Free mode" in `docs/rules.md`.
- The 5376 bytes between the Beijing and Qingdao tables.
- The exact Qingdao entry count (the free mode uses 0x060A0E62[3], which can
  exceed 17).
