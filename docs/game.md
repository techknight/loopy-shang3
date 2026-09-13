# The game: board structures, the deal, GameMain

The data structures and algorithms behind a round of Shanghai: Triple
Threat, read from the Classic task (0x0603EDB0) and its helpers, with the
other modes' work areas summarised from their own analyses. Rules per mode
are in `docs/rules.md`, the layout tables in `docs/layouts.md`. Addresses
follow `docs/disasm.md`; "inferred" marks a reading not confirmed twice.

## Globals

| Address | Meaning | Where established |
|---|---|---|
| 0x0609E5A8 (u32) | mode: 0 Classic, 1 Greatwall, 2 Beijing, 3 Qingdao | registration calls 0x06032C34..0x06032C60; SelMain `sub_0602EB48` |
| 0x0609E5B8 (s16) | stage 0..29 | SelMain 0x0602EA3A, password 0x0602F494, clear `sub_0603339E` (+1) |
| 0x0609E5BC (s16) | Qingdao layout (1P: RNG*18>>16) | `sub_06032494` |
| 0x0609E5C0 (s16) | Qingdao round index (-1 = match over) | `sub_06032F6A`, `sub_06038722` |
| 0x0609E5B0 (u32) | 1 = the title's first item, the **free mode**: one cursor, no timer or score, an in-game menu (WinBox(2)); 0 = the stage game from SelMain (`docs/rules.md`, "Free mode") | TitleMain 0x0602B888; `sub_0603348E(3)` |
| 0x0609E59D (u8) | 1 = free mode re-entered: take mode/stage from 0x060A0E66 / 0x060A0E62 (`sub_06032494`) | TitleMain, `sub_0603348E` |
| 0x0609E59E (u8) | 1 = attract demo (no best-stage update, settings not copied) | `sub_0602D4BC` |
| 0x0609E58E (u8) | **1 = a bonus stage** (the stage table entry's descA == 0x0606EC24 = CG_BNS, 0x06032646); 0 = a picture stage. (Earlier notes had it inverted; `docs/stage_clear.md`.) | `sub_06032494` |
| 0x0609E599 (u8) | debug flag (Z+R, `docs/input.md`) enables cheats and the stage select | |
| 0x0609E59F / A0 / A1 (u8) | copies of options 0x060A0D97 / 9E / 9F at game start | `sub_06032494` |
| 0x060A0D95..A1 | the option bytes (defaults `sub_0602D45C`): 95 shuffle strength (2), 96 time limit (2 = 3 min; 5 = none), 97 special-tile animations (1), 98 help/undo boxes enabled (1), 99 BGM, 9A SFX, 9B stereo, 9E tile set 0..2, 9F ?, A0/A1 key config P1/P2 | `sub_0602D45C`, ConfMain |
| 0x060A0D94 (u8) | active-pad bits (1 = P1, 2 = P2): SelMain sets 3 for a two-player game or Qingdao, else the pad that pressed; decides how many cursors act | `sub_0602F878`, `sub_06032494` |
| 0x060A0E58 + mode*2 | best stage reached per mode (not in demo) | `sub_06032494` |
| 0x060A0E62 + mode | free mode: chosen stage per mode; 0x060A0E66 = its mode | `sub_06032494`, WinBox(2) 0x0603D4B2 |
| 0x060A0E61 (u8) | free mode: the picture, an index into the table 0x06066A20 (ST01..ST21, `docs/gfx_engine.md`); 0 at first, so the free mode opens on ST01 while its board is layout 29 | `sub_06032378` |
| 0x060A0DA4 + mode*0x3C | per-mode record block; first u32 = the top score shown by TopScore | `sub_0603EBC4` (+0x9AD0) |
| 0x0609E530 | the GameMain record (scene main); the mode task reads HUD pointers through it | `sub_060356F8` etc. |

## The Classic work area (record + 0x0E .. 0x9AF8 bytes; offsets from the record)

Registration `sub_0603EBC4(gameMain, originX, originY)`; GameMain passes
(0x26, 0x2D) for the stage game and (0x26, 0x35) for the free mode (0x06032C80 / 0x06032C30).

| Offset | Size | Meaning |
|---|---|---|
| +0x10..+0x3F | | sprite header used by the tile drawer (`sub_0603F962`): +0x1E shading/priority, +0x20 attribute, +0x22 sprite no., +0x24/+0x28 x/y 16.16, +0x3C -1 |
| +0x40 | u32 | GameMain record |
| +0x44 | u32 | PaiMove record while a tile flight runs (0 = none) |
| +0x48 | u32 | WinBox(2) record (free mode only, `sub_0603A470`) |
| +0x4C/+0x4E | s16 | board origin x/y in pixels |
| +0x50 | s16 | frame countdown of the current state |
| +0x52 | u8 | state (below) |
| +0x53 | u8 | hint request: 1 = recompute the hint marks, 2 = clear them |
| +0x54 | u8 | hint marks currently shown |
| +0x55 | u8 | board changed: re-run the no-move test |
| +0x56 | u8 | undo countdown (0x48 frames after the undo button) |
| +0x57 | u8 | undo depth (snapshots pushed) |
| +0x58 | u8 | 1 = draw tiles face-down (game over) |
| +0x59 | u8 | 1 = draw the board this frame |
| +0x5A | u8 | tiles on the board (LeftPai) |
| **+0x5B** | 0x2DB0 | **cell grid, 4 bytes per cell**: 34 cells x 17 rows x 5 layers + one guard row (0xB6C cells; `sub_06040204`). The layout origin is cell 36 = row 1, col 2, so the addresses used everywhere are `work + 0xEB + 4*i` with `i = layer*0x242 + row*0x22 + col`, row 0..14, col 0..31 (`sub_0604026C` 0x060402F2..). Unused border cells stay zero and act as "empty" for every neighbour test. |
| cell +0 | u8 | state: 0x80 selected by P1, 0xC0 by P2, 0x40 hint-lit, 0x04 hint-lit under a selection, 0x08 dying (0x88 / 0xC8 with the owner) |
| cell +1 | u8 | face 1..144 (0 = empty). During the deal it briefly holds a sequential id |
| cell +2/+3 | u8 | previous state / face, kept by the drawer for the "dying" animation |
| +0x2E0B | 0xB6C | **face grid, 1 byte per cell**, same indexing with origin +0x2E2F: the dealt board. It survives a restart, so "try again" replays the same deal (`sub_0604045C` clears only the 4-byte grid) |
| +0x3978 | 0x90 x 8 | draw/hit list built by `sub_0603FED0`: {u16 cell index, s16 x, s16 y, s16 layer} for every dealt tile, ordered layer 4..0 and by decreasing col+row (topmost / bottom-right first) |
| **+0x3DF8** | 144 x 12 | **tile records** indexed by face-1: +0 s16 death-animation counter (0..11, -1 = removed), +8 s16 cell index (-1 = off board), +10 u8 visibility bits (`sub_0603FF8C`: 0x10 top face visible, 0x08/0x04 upper/lower half of the right edge visible, 0x02/0x01 left/right half of the bottom edge visible), +11 u8 score value (1 or 3) once matched |
| +0x44B8 | 300 x N | undo snapshots (`sub_06040A30`): 144 x u16 cell index per face (-1 = not on board or dying), +0x120/+0x124 scores P1/P2, +0x128 TopScore; the same area holds the deal's pair list |
| +0x9918 | u16[145] | free-tile cell list, -1 terminated (`sub_06040480`) |
| +0x9A38 | 144 | face list from `sub_060396F0`; during play, per-kind free counts (36 bytes) |
| +0x9AC8/+0x9ACC | u32 | scores P1/P2 at stage start; +0x9AD0 top score |
| **+0x9AD4** / **+0x9AE0** | 12 | **player blocks** P1 / P2: +0 input struct (0x0609E4A4 / 0x0609E4C0), +4 hold counters (0x060A0D26 / 0x060A0D40), +8 player index, +9 selected face (0 = none) |
| +0x9AEC/+0x9AEE/+0x9AF0 | u16 | build-up cursor col/row/layer (state 0) |
| +0x9AF2 | u8 | timer rate (1; +1 per ResetBoard restart up to 16; a ContinueBoard restart sets it back to 1) |
| +0x9AF3 | u8 | a tile is animating (blocks picks and the timer) |
| +0x9AF5 | u8 | visibility bits stale, recompute (`sub_0603F8D4`) |

The player input struct (0x0609E4A4 / 0x0609E4C0, 0x1C apart): +0 x and +4
y as 16.16 fixed point (`sub_06040D5C` 0x06040E60), +0x12 device kind
(`docs/input.md`), +0x14 = pick feedback written by the mode task (1 =
accepted, 0 = rejected; the cursor animates on it -- inferred).

### Coordinates and the hit test

Cell = 8 x 10 px, tile = 2 x 2 cells = 16 x 20 px, layer offset (-4, -4)
px per layer (`docs/layouts.md`). The pick (`sub_06040D5C`, 0x06040E60..):

```
rx = cursor.x - originX + 0x18 ; ry = cursor.y - originY + 0x1C
for layer = 4 down to 0:
    if rx < 0 or ry < 0: stop
    if rx < 256 and ry < 170:
        c = rx / 8 ; r = ry / 10                 ; sub_06052168 = signed divide r1/r0
        cell = layer*0x242 + r*0x22 + c
        try cell, cell-1, cell-0x23, cell-0x22   ; the four cells whose 2x2 tile covers (r,c)
        first with face != 0 -> hit
    rx -= 4 ; ry -= 4                            ; undo the layer offset
```

### PaiMove (0x06039A00, registration `sub_06039928(list, frames)`, work 0x14FC)

Not the board: a tile *flight* animation used by the shuffle and the
debug stage jumps. The list is {u16 face, s16 x0, y0, layer0, x1, y1,
layer1} x N (0 face = end); the work holds N x 0x1C entries (+0 face,
+2..+6 current x/y/layer, +8..+0xC target, +0x10/+0x14/+0x18 the 16.16
position), +0x14F4 = duration in frames, +0x14F6 frame counter, +0x14F8
count, +0x14FA done flag. Each frame it interpolates every entry
(`pos = from + (to-from)*t/duration`), sorts by depth (`sub_06039D2C`, key
= y + x - layer term) and draws them with the tile sprite of the face
(`0x0606893C[tileset][face*12+4] + 0xB8`). `sub_060398AA(list, frames)`
re-targets a running PaiMove; `sub_06039E74(1)` polls "done", `(2)` kills it.

Read further for the port (2026-09-13, `src/paimove.c`): the step is
`sin((counter << 22) / duration)` (sub_06010CA4 over the 0x06010CD4 table, a
quarter turn = 1.0), `pos = (from << 16) + (to - from) * k + 0x8000`; the sort
key is `-(layer * 1024 + x + y)` (Great Wall: `x + y - layer * 1024 - 1024`)
ascending, the first submitted ending on top; each entry draws at (x - z, y - z)
(Great Wall (x + z, y + z)) the face's sprite and its two full edge pieces
(0xAF / 0xA6; 0xB5 / 0xAC for faces 0x91 and 0x92; 0xB2 / 0xA9 for 0x93; sheet
B 0x9A / 0x98, walls 0x9B / 0x99). The free mode's shuffle (`sub_060412F4`,
"Show what's left") flies every tile to its kind's pile -- nine a row at
x = kind % 9 * 32 + 36, y = kind / 9 * 40 + 64 (Great Wall 28, 40), stacked 4
px a tile; Great Wall's and Beijing's walls fly outward to the 220 x 200 box
around (160, 120) instead -- over 0x28 frames, waits for a button and flies
them home; the scatter (`sub_0604158C`, "Shuffle tiles") clears every cell's
state, trades each record's place with a random on-board record's
(`Random() * N >> 16`, sub_06041730) and flies the tiles, eight passes of 9,
12, .. 30 frames. Beijing snapshots before its scatter (sub_060481C8) and runs
its auto-removal scan after (sub_06046B9E), dropping the snapshot when nothing
was removed.

## The deal (`sub_0604026C`, 0x0604026C) -- exact algorithm

Called from the registration and from "new deal" (try-again board result
2). All randomness is `sub_06024188` (the 55-element subtractive generator,
value & 0xFFFF; scaled as `(r * n) >> 16`).
Two compiler helpers appear everywhere here: `sub_06052168` is the signed
divide (r0 = r1 / r0, quotient in r0, tail 0x060521FC) and **`sub_060522C4`
is the signed modulo: r0 = r1 % r0**, the remainder with the dividend's sign
(fix-up 0x0605235A..0x0605236C); both write the error code 0x44E to
0x060A24D8 and return 0 on a zero divisor. The deal never uses the modulo
(it scales by `>> 16`); the scatter (`sub_060412F4`: x = Random() % k * 32
+ 36), the bonus cards and the option wrap-around do.

```
clear face grid (0x2E0B, 0xB6C bytes), cell grid, tile records; 0x9AEC/EE/F0 = 0; +0x5A = 0
restart:
  stage = 0x0609E5B8 (free mode: stage-1 mod 30); words = 0x06072B44 + stage*300
  id = 0; for layer 0..4, row 0..14, col 0..31: if bit: cell(+1) = ++id      ; N = id (144)
  pairsLeft = N/2 ; pairs = work+0x44B8
  while pairsLeft > 0:
      n = sub_06040480()                     ; free-tile list at 0x9918 in scan order (below)
      if n < 2: goto restart                 ; dead end: rebuild from scratch
      a = RNG()*n >> 16                      ; call 1
      b = RNG()*(n-1) >> 16 ; if b == a: b += 1    ; call 2
      pairs[k++] = list[a] ; cell(list[a]).id = 0
      pairs[k++] = list[b] ; cell(list[b]).id = 0
      pairsLeft -= 1
  sub_060396F0(work+0x9A38, N)               ; the face list (below)
  for i in 0..N-1: faceGrid[pairs[i]] = faceList[i]
```

`sub_06040480` (generation-time free test, also the play-time no-move test):
a cell with an id, state not 0x88/0xC8, and (layer 4 or the 3 x 3 cells
above it -- rows r-1..r+1, cols c-1..c+1 of layer+1 -- all empty) and
(the three cells at col-2, rows r-1..r+1 all empty **or** the three at
col+2 all empty). The list is filled in layer 0..4, row, col order.

`sub_060396F0(buf, N)` (0x060396F0), shared by all four modes:

```
for k in 0..35: kind = 0x060689F8[k]; buf[4k+j] = kind*4 + j + 1  (j = 0..3)
kinds table 0x060689F8 = 0,8,9,17,18,26,27,28,29,30,31,32,33,34,35, 1,2,3,4,5,6,7, 10..16, 19..25
if N > 3:
    nq = N/4
    100 times: a = RNG()*nq>>16 ; b = RNG()*(nq-1)>>16 ; if a==b: b++ ; swap quads a,b (4 bytes)
    np = N/2
    (25 * option 0x060A0D95) times: a = RNG()*np>>16 ; b = RNG()*(np-1)>>16 ; if a==b: b++ ; swap pairs a,b (2 bytes)
```

Consecutive faces of the list are therefore always the two halves of a
quad (same kind), and pair i of the removal order gets faces 2i, 2i+1 --
every generated pair is a match, so the board is solvable by
construction (play the removal order backwards). Faces are 1..144:
`kind = (face-1) >> 2`, variant `(face-1) & 3`. Kinds 0..35 follow the
face table order: the first 15 kinds of the table above (0, 8, 9, 17, 18,
26..35) are the "3-point" tiles (dragons, winds, flowers, seasons --
inferred from the animation pointers), kinds 34 (faces 137..140) and 35
(141..144) are the flowers and seasons whose four variants have four
different pictures.

### Face -> sprite ("ChrPai") -- `0x0606893C[tileset]`, 12 bytes per face

Three tables (tile set 0x0609E5A0 = option 0x060A0D9E): 0x0606746C,
0x06067B5C, 0x0606824C, entries 0..148:

| +0 | u32 | animation sequence (0 for plain tiles; the special kinds point at 0x06072318.. and are played when removed if option 0x060A0D97 is set, `sub_0603F962`; `sh_tile_seq` / the record's `seq` index in the port, docs/rules.md) |
| +4 | u16 | sprite cell: 0..41 (`+ 0xB8` = the VDP1 sprite number of the face; flowers 34..37, seasons 38..41, wall 42 for face 147, 43 = Qingdao goal faces 145/146) |
| +6 | u8 | points: 1, or 3 for the special kinds (score = points*100 in Classic/Greatwall, *10 in Beijing) |
| +7 | u8 | time bonus: 12, 24 or 48 (flowers/seasons) -> `*10` frames added to the timer per match |
| +8 | u8 | sound/animation id (0xFF none) |

Entry 148 (`+0x6E8`) is the face-down back used while `+0x58` is set.
Side faces come from 0x06068948 (right edge) and 0x06068950 (bottom edge),
indexed by tile set and the visibility bits.

### Build-up and redraw

State 0 (`sub_06040660`) places one tile per frame from the face grid in
scan order (sound 0x2D every 4th), writing cell +1 and record +8, and
raising +0x9AF5. `sub_0603F8D4` then recomputes the visibility bits
(`sub_0603FF8C`) and draws every tile of the list at +0x3978 whose cell is
occupied, with the 3D edges chosen by the bits (`sub_0603F962`).

### Verified against the original (2026-09-08)

`bizhawk/board_dump.lua` drives the disc into the free mode (Start on the
title, Start on menu item 0) and dumps the Classic record's face grid, pair
list, face list and RNG state. The port's `sh_board_deal` (src/board.c)
reproduces that board cell for cell from seed 0 advanced 376 draws with
shuffle option 2: the deal's first attempt dead-ends after 71 pairs (142
draws), the restart at draw 518 succeeds (draws 518..661), the face list
takes draws 662..911 (100 quad swaps, 50 pair swaps: 0x060A0D95 = 2 in the
free mode), and the RNG index ends at 27 as dumped (`shhost dealcheck 29
board_facegrid.bin 2`; `test/golden/rng.txt` pins the grid's hash).

Two things the measurement showed that the code does not say: the deal's
394 draws land 4-8 per BizHawk frame over some 40 frames while the main
loop keeps running (the record appears at frame 4745, the pair list is
final at 4765, the face grid at 4785) -- the free-list scans are slow and
the call does not block the frame loop, which points at the slave SH-2
running it (inferred; the Classic body 0x0603EE34 is to be read for the
hand-off). And the attract demo's Classic board is NOT dealt this way (4
draws in its frame): it is a canned board (to read: DemoMain 0x0602D5A8).

## The other modes' work areas (details in their sections of `docs/rules.md`)

- **Greatwall** (0x63B4, `sub_06041AD0`): same header (+0x40..+0x5A); grid
  at +0x5B of 9 rows x 35 cells x 4 bytes, origin +0x67 (cell 3), row pitch
  0x8C, one layer, cell = 8 px, tile = 2 cells; row 8 is a hidden floor of
  walls (face 0x93); face grid +0x547; tile records +0x684 (144 x 12);
  undo snapshots +0xD68 (300 each); free list +0x61C8; face list +0x62E8;
  player blocks +0x6384 / +0x6390 (12 bytes as Classic); +0x63A2 timer
  rate, +0x63A3 collapse pending, +0x63A8/+0x63AC board bounce.
- **Beijing** (0x6638, `sub_06044C88`): grid +0x5B of 17 x 10 cells x 5
  bytes (state, slide progress, face, prev state, 0x93 = outside), origin
  +0xB5, playable 16 x 8, cell = a whole tile 16 x 20; face grid +0x3AD;
  records +0x458 (144 x 16: +8 cell, +10 col, +11 row, +12 points, +13
  chain); undo +0xD88; face list +0x6308; player blocks +0x65E4 / +0x6608
  of 0x24 bytes (+0x18 picked cell, +0x1A slide direction, +0x1D requested
  direction, +0x1E phase, +0x1F distance, +0x21 selected face).
- **Qingdao** (0x965C, `sub_0604A408`): Classic's structure with 16 rows
  per layer (cell index = layer*0x220 + row*0x22 + col), cells +0xEB, face
  grid +0x2B87, draw list +0x3626 (0x92 tiles), records +0x3AB8 (146 x
  12), undo +0x419C, free list +0x93BC, face list +0x94E0, two goal-tile
  sparkle blocks +0x9574/+0x95D8, player blocks +0x963C / +0x9648.

## GameMain (0x060328D0, registration `sub_06032494`, work 0x74)

The scene main of a stage. Its record (pointer in 0x0609E530) is the hub
every HUD API goes through:

| Offset | Meaning |
|---|---|
| +0x0E | leave-scene flag; +0x10 = the continuation to jump to (`sub_0603345E` tears the game pools down first) |
| +0x14 | state -> jump table 0x06067254: 0 `sub_0603294C`, 1 `sub_06032D82`. (The table continues at 0x0606725C with Scroll's own three states `sub_06035C38/C9A/D24`.) |
| +0x16 | frame counter |
| +0x18 | the mode task; +0x1C Message; +0x20 Timer (Qingdao: +0x24 TimerQingdao with two Timers at its +0x18/+0x1C); +0x28/+0x2C TimerLamp (Qingdao: TimerMask P1/P2); +0x30/+0x34 HelpBox P1/P2; +0x38/+0x3C BackBox; +0x40/+0x44 Score; +0x48 TopScore; +0x4C LeftPai (free mode); +0x50 BonusGame; +0x54 PauseBoard; +0x58 ResetBoard; +0x5C ContinueBoard; +0x60 TryAgainBoard |
| +0x65..+0x70 | flags: +0x66 stage cleared, +0x67 game over, +0x68..+0x6B a board is open, +0x6F "play" (1 = go: the mode task waits for it, 2 = running), +0x70 back-picture printed |

State 0 (`sub_0603294C`) is a frame-counted intro on +0x16 (0 at
registration; PlCur is registered with GameMain but parked off-screen
with input disabled -- it slides home only when the mode's build-up
ends, see below): frame 3 loads the palettes/back picture
(`sub_06032032`, StageBoard for 1P) and starts the layers' fade-in
(`sub_060273D2`: colour offset set A, sprites + NBGs, -31 -> 0 over
0x1E frames); frame 0x1E `sub_0603355A(0x32)`: set B (RBG0, the picture)
-31 -> 0 over 0x32 frames and `sub_06033B60(1, 1)`, the picture tint
applied in one frame; then the stage game at frame 0x6E
`AutoColMixSet(0x8000, 0x1E, -1, 0x1F)` and `WaitEveExec(0x1E,
sub_06032A40)` (0x50 with the build flag 0x0609E598 set), the free mode
`sub_06032A40` directly at frame 0x64 (0x46 with the build flag: its
`sub_0603355A(0x32)` moves to frame 3).
`sub_06032A40` registers the HUD (Timer + TimerMask + 2 TimerLamps, or
TimerQingdao + 2 TimerMasks; HelpBox/BackBox x2 if option 0x060A0D98;
Score x2 + TopScore; in the free mode LeftPai instead; BeijingFrame for mode 2;
Message; 5 ColorGour), restores carried-over scores/help/undo counts from
0x060A24B4.. (`sub_0603376E`), then the mode task, then
`WaitEveExec(0x32, sub_06032D34)` which refills the timer and sets +0x6F =
1 (go) 50 frames later. The mode task deals at its registration and
builds up from its first frame regardless; when the build-up ends
(0x0603EF00 / 0x0603F5xx) it clears +0x53/+0x54/+0x57 and, if +0x6F is
1, sets it to 2, issues `sub_0604FFEC(2, cmd)` with r5 as `sub_06040660`
left it -- 0, the slide home (0x0603EF0A..; the hand appears only after
the build-up in `bizhawk/board_dump.lua`'s and `stage_probe.lua`'s
frames; the slide's end enables input, PlCur state 0) -- and in the
stage game starts the timer (`sub_0603443A(0, 4)`); the free mode
calls `sub_0603E8A4(1, ..)` (a WinBox flag) instead. Free mode timeline:
black at 0, layers fade 3..33, picture fade 30..80 (tinted from 31),
LeftPai and the Classic task at 100 (deal, build-up 100..244), go at
150 (`sh_classic_register` / `sh_classic_go` in the port). State 1 is empty: the mode task drives the stage; with the debug
flag `sub_06032DA0` gives a left/right stage select.

### Scene flow

- Stage cleared: the mode task calls `sub_06032F6A` -> fade + BGM, then
  `sub_060331CC` (+0x66 = 1) -> `sub_06033202`: picture stage (0x0609E58E)
  -> Scroll (the picture reveal) and 360 frames later `sub_06033270`;
  bonus stage -> `BonusGame_reg` (its end calls `sub_06033270`).
- `sub_06033270` (next scene): game over (+0x67) -> RankNaming
  (`sub_0602D99C`, CG_RANK) or title; Qingdao -> the next round
  (CG_GAME again, 0x0609E5C0 counts); stage 29 -> ending (CG_END,
  `sub_060333B2`, docs/ending.md); otherwise `sub_0603339E`: `0x0609E5B8 += 1`, the map
  (`sub_0602FA88`, CG_MAP with the Point/Road/Flag tasks) and a new
  GameMain.
- Game over: `sub_06033148` (GameOver task, fade 300 frames, then
  `sub_06033270`).
- `sub_0603348E(n)`: 0/3 -> CG_GAME (3 = re-enter the free mode with 0x0609E5B0 = 1),
  1 -> SelMain, 2 -> TitleMain.

### Score, timer, HUD APIs (all keyed on 0x0609E530)

- `sub_060356F8(player, op, v)` Score: op 0 get, 1 set, 2 add (clamped >= 0),
  3 flash. Returns 0 (no score) in the free mode except Beijing, and always in Qingdao.
  The Score task (0x06035618, work 0x1C: +0x0E player, +0x10 value, +0x14
  displayed, +0x18 redraw) draws "P1"/"P2" and the number; TopScore
  (`sub_060358A4`, op 1 set) shows 0x060A0DA4[mode].
- `sub_0603443A(player, op, v)` Timer: op 0 get remaining, 1 set the rate
  (+0x52, frames per frame), 2 refill (+0x4C = +0x4A), 3 add v clamped to
  the max, 4 start (+0x56 = 1), 5 stop. Timer (0x060342BA): max +0x4A =
  (option 0x060A0D96 + 1) * 3600 frames; option 5 = never counts; the
  displayed value +0x4E chases +0x4C; below 900 frames a warning tone
  (`sub_060AB910`). Returns 0 (no timer) in the free mode.
- `sub_06034CF6(player, op, v)` HelpBox (hints), `sub_06035272` BackBox
  (undo): op 0 get count, 1 set (clamped to max +0x14), 2 refill, 3 add
  (sound 0xB / 0xE), 4 = cursor is over the box, 5 = consume one (sound
  0x32). `sub_060348BC` TimerMask: op 0 cursor over it, 1 open, 2 reset.
- `sub_06033F56(msg, mode)` Message; `sub_0602204E(n)` BGM; `sub_06022078(n)`
  SFX; `sub_06033D20(stage)` stage BGM from 0x060671AC..
- ScoreEffect `sub_0603805C(player, points, x, y)` floats the points;
  PaiDelEffect `sub_06037C3E(player, pos)` the removal burst (below);
  Point (0x06030160) is the map's marker.
- PaiDelEffect (registration `sub_06037C3E(player, pos)`, task
  0x06037DB8, pool 0x0609E544, record 0x4C; the drawer calls it with
  `((state & 0xC0) >> 6) - 2` = the removing player and the work area's
  +0x24 = the tile's (x, y) in 16.16): a sprite request at +0x10 (type 0,
  bucket 2, gouraud none) whose character is `0x1D + id` from the tile
  style's sequence -- 0x06072138 (style 0: 0x71 x2 frames, 0x72..0x78 x4
  each), 0x0607215C (style 1: 0x79..0x84, 3/2/3/2/3/2/3/4/5/6/7/8),
  0x06072190 (style 2: 0x85..0x91, 2/4/2/2/2/2/2/3/4/5/6/7/8) --
  stepped by the sequence player `sub_060293DA` (+0x40: counter, index,
  table; a {id, frames} entry shows for `frames` runs, the `frames == 0`
  terminator shows once and ends the task) at the tile's position with
  the character's own hot spot (the 16-colour definition's (hx, hy)),
  CMDCOLR = the definition's bank << 4 for player 1 (bank 12) or
  0x060693AC << 4 (bank 9) for player 2, and SE 0x15 (style 0) / 0x1D
  (styles 1-2) at registration. Greatwall with style 2 flips the sprite
  (CMDCTRL 0x30, offsets mirrored); style 2 also registers
  PaiDelEffectSub (0x06037E88) at its 16th frame -- both open.
  Verified frame by frame (`bizhawk/match_probe.lua`, 2026-09-08): the
  matching press registers at frame P, both tiles stay drawn with the
  selection tint through P+1..P+11, the burst's first frame shows at
  P+12 and its entries last 2, 4, 4, 4, ... frames -- the port's Animate
  (12 death counts, then the removal and SH_EV_DELFX) does the same.


- LeftPai (0x06035948, free mode only; API `sub_060359DC(op, v)`: 0 get
  the count +0x0E, 1 set, 2/3 get/set +0x12): whenever the count changes
  it formats it as three digits (`sub_06028886(3, n, buf)`) and writes
  them as NBG2 cell text at column 0x12, row 2 (row 3 in Qingdao) through
  `sub_06028978(0x12, row, buf, 0, base 0x02320000)` -- so the free mode's
  "tiles left" is frame-layer text, not a sprite. Classic writes nothing
  else into NBG2 (verified: `bizhawk/nbg2_dump.lua`'s pattern-name dump
  of the free mode holds exactly the three digit cells at row 2, columns
  0x12..0x14, words 0x2000004E/0x20000054/0x20000054). The cell frame
  builder `sub_0603948A(p)` -- definitions 2..9 (p = 0, player 1) or
  10..17 (p = 1) as corner/edge cells around a 33 x 21 cell rectangle at
  NBG2 PN 0x25E1840C (free mode 0x25E1850C), -1 clears with definition 0
  -- belongs to BeijingFrame (`sub_060393EC`, mode 2) and the Greatwall
  and Qingdao tasks, not to Classic.

## Open

- +0x9AF3's writer other than the drawer; +0x9ADC/+0x9AE8 (per-player
  byte 8 = player index) usage by PlCur.
- The exact draw order VDP1 uses for the +0x3978 list (topmost first in
  the list; the flush order is `docs/frame.md`'s open item).
- The Scroll task's three states (0x06035C38..) and the Stamp task
  (0x06035EB8): the picture reveal choreography.
