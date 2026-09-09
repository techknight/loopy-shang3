# Great Wall (mode 1: Greatwall 0x06041CA4, registration sub_06041AD0)

The second game: a single-layer brick wall of up to 8 rows whose tiles
fall and slide into place when the tiles under them are taken. It runs
under the same GameMain as Classic (docs/game.md): the same HUD, boxes,
boards, stage pictures, bonus stages, map and ranking; only the mode
task differs. Traced from the Ghidra export and the tracer listing
(the 29 routines 0x06041AD0..0x06044B00; docs/rules.md "Greatwall" has
the first pass); verified under BizHawk with `bizhawk/gw_probe.lua`
(the work logged, the cell grid dumped every 10 frames, the RNG dumped
before the deal). Port: `src/greatwall.c` over the Classic record
(`sh_classic_t`, its `mode` field), drawn by `platform/lp_scene_classic.c`
(GwCellPos / GwTile / GwBoard).

## 1. The work (0x63B4 bytes, docs/game.md)

Classic's header (+0x40..+0x5A: the GameMain link, +0x4C/+0x4E the
origin, +0x50 the countdown, +0x52 the state, +0x53 the hint request,
+0x54 hints lit, +0x55 the board changed, +0x56 the undo request, +0x57
the snapshot count, +0x58 face down, +0x59 draw, +0x5A tiles left).
The grid at +0x5B: 9 rows of 35 cells of 4 bytes {state, face, the
drawer's copies of both}; cell 0 of row 0 is at +0x67, so three padding
cells precede the grid and three follow each row -- the neighbour
lookups at c - 3 .. c + 3 never leave the array. A tile occupies two
cells and is recorded in the left one (its right cell keeps face 0); a
wall's face is 0x93 (record 147, the back). Row 8 is a hidden floor of
sixteen walls at the even columns. The face grid +0x547 (the dealt
board, same indexing), the records +0x684 (144 x 12: +0 the death /
sequence counter, +2 the sequence index, +8 the cell, +10 the points),
the undo snapshots +0xD68 (300 bytes each: 144 cells, the two scores,
the top score; the deal's pair list lives there first), the free list
+0x61C8 (also the deal's id -> face map), the face list +0x62E8, the
player blocks +0x6384 / +0x6390, +0x63A2 the timer rate, **+0x63A3 a
removal in progress**, **+0x63A5 something moved in the last collapse
pass**, +0x63A6 the pass's result, +0x63A8 / +0x63AC the bounce's speed
and offset (16.16), +0x63B0 landings this frame, +0x639C / +0x639E the
build-up's and the clear's scan position, +0x63A0 the build-up's count.

Origins (GameMain 0x06032C3E / 0x06032C8E): the stage game (0x28,
0x2B), the free mode (0x28, 0x2F). Cell 8 px, row 20 px: a tile at
(row, col) draws at (originX + col * 8, originY + row * 20) on sheet B
(CG_PAIB1..3: 16x20 faces, the bevels 0x9A / 0x98 left of and above
the face, 0x9B / 0x99 the walls' -- docs/gfx_engine.md 5). The stage
pictures are Classic's table (0x06066C6C by the stage, bonus stages at
every fourth: the loader `sub_06032378` reads the mode only for
Qingdao).

## 2. The deal `sub_06042FC4`

The face grid zeroed, the cells zeroed (`sub_06042F32`), the floor
walls, the records reset (`sub_06042F90`), the scan at (0, 8). Then:

```
restart:
  n = Layout()                                   ; sub_060431E8: the rows' bit streams, tiles 1..n, walls 0x93
  for k in 0 .. n/2 - 1:
     free = FreeList()                           ; sub_060432B6
     if free < 2: goto restart                   ; the wall jammed: the whole deal again (the RNG moved on)
     a = RNG * free >> 16 ; b = RNG * (free - 1) >> 16 ; if a == b: b += 1
     pairs[2k], pairs[2k+1] = the ids at free[a], free[b]; both cells emptied
     do: every cell's copies = its state and face ; while Collapse()   ; gravity to rest
  FaceList(n)                                    ; sub_060396F0 as Classic (docs/game.md)
  Layout() ; map[pairs[i]] = facelist[i] for i < n ; facegrid = the cells' faces through map (walls stay)
  the cells zeroed
```

The free test: a tile (not a wall, not dying) whose cell c - 2 or c + 2
is empty, in row then column order. `bizhawk/gw_probe.lua`'s RNG dump
30 frames before the deal replays into the dumped face grid of stage 0
cell for cell (`shhost gwdeal 0 gw_rng_0110.bin gw_facegrid_0300.bin`),
which checks the layout reader, the pair draws, the collapse and the
face map together. `shhost gwpairs` lists that wall's free pairs;
`bizhawk/gw_probe2.lua` drives the original's cursor to one of them
(faces 54 and 55) and dumps the grid every frame from the match, and
`tools/gw_compare.py` diffs those dumps against `shhost gwsim`'s
frames of the same two picks: the death count, the removal and the
collapse's every sub-step, cell by cell. Result (offset 2, the dump in
which the original's press registered): every cell agrees from the pick
through the removal eleven frames later and the falls that follow;
pick to the last tile settled is 36 frames in both. Three dumps in the
middle hold one sliding tile a frame behind, at the frame whose dump
shows the pass's "moved" flag set with its result flag clear -- a
combination the pass never leaves behind, so those dumps were taken
mid-pass (the emulator's frame boundary against the game's main loop),
not a rule difference: the collapse code (`sub_0604402E`) advances a
slide's sub-step every pass unconditionally. The comparison also caught
the port counting a dying tile's frames from the frame after the pick:
the drawer is a later task in the same pool and runs after the body, so
the pick's own frame is the first of the eleven (fixed in both modes).

## 3. The collapse `sub_06043F74` -> `sub_0604402E`

Every playing frame (and inside the deal), rows 7..0, columns 15..0
then 16..31, for every tile that is not a wall. The tests read the
drawer's copies (+2 / +3: last frame's state and face), so a frame's
moves see the board as it was drawn.

- Falling (0x28 + sub-step 0..3): sub-step 0 takes the rest test;
  1..2 -> the next sub-step; 3 -> the tile moves one row down at
  sub-step 0 (the drawer offsets it 5 px a sub-step).
- Sliding left 0x30 / right 0x38 + sub-step: at 3 the tile moves one
  cell (the drawer offsets it 2 px a sub-step).
- Selected (0x80 / 0xC0): with a face in any of the three cells under
  it (row + 1, c - 1 .. c + 1) it keeps its selection unless tiles at
  rest now sit on both sides (c - 2 and c + 2, neither falling nor
  dying), then it is deselected; with nothing under it the selection
  drops and the rest test runs.
- Dying and hint-lit tiles keep still.
- The rest test: nothing in the three cells under it, no tile sliding
  toward the space from (row + 1, c - 2) rightward or (row + 1, c + 2)
  leftward -> 0x29, the fall begins. Else: a fall that ends counts a
  landing (+0x63B0). On the brick pattern ((row ^ col) & 1 == 0) the
  tile rests (0). Off it: a neighbour at rest three cells to the left
  (c - 3) and none to the right -> slide left (0x31); the mirror ->
  slide right (0x39); with none or both: on the left half walk left
  over tiles at rest (a tile in mid-fall stops the walk: blocked) --
  an empty cell ends the walk with a slide left, the edge with a slide
  right unless the tile at c + 2 blocks it (present and not sliding
  right); the right half mirrored; blocked -> rest.

Landings: the drawer `sub_0604288C` sets the bounce speed 3.0 - 2.0 /
landings and sounds SFX 0x3C; each frame the offset += the speed; while
it stays above zero the speed -= 2.0, else both are zeroed. Every tile
draws that many pixels lower.

## 4. The frame (the stage body `sub_06041D28`)

States as Classic's (docs/rules.md): 0 the build-up (`sub_0604336C`:
one face-grid tile a frame from (0, 8), row 8 left to right, row 7
right to left and so on, walls too; SFX 0x2D on the first and every
fourth placement; done past row 0: LeftPai(3, tiles), then play with
the cursor's slide home and the timer's start); 1 play; 2 cleared (the
countdown 0x5A, then `sub_06043482` takes one tile a frame in row order
from (0, 0), walls too, then the stage clear); 3 no moves / time up
(300, then ContinueBoard); 4 ResetBoard; 5 ContinueBoard; 6
TryAgainBoard (1 = the same deal: `sub_06043294`, the face grid kept;
2 = a new deal); 7 PauseBoard; 8 / 9 the free mode's scatter and
shuffle flights (PaiMove); 10 done.

Play, per frame: the timer runs (op 4) unless a removal is in progress
or something moved in the last pass (op 5); Start then opens the pause
(the tiles face down). Per pad `sub_06043A04`: a pick -> `sub_06043B0C`,
else a cancel -> `sub_06043F00`. Hints `sub_060435B6`, undo
`sub_0604386C`, the status `sub_060434FC` (when the board changed and
nothing moves or dies: **no free tile = cleared**, walls or not; free
tiles but no pair among them = no moves), the time-up test, then the
collapse pass.

**The pick** (`sub_06043B0C`): with nothing moving or dying, the boxes
first as Classic (help unless hints are lit; back and the reset lamp
once a snapshot exists). The hit test: rx = x - originX + 8, ry = y -
originY + 12 within 256 x 160, the cell (ry / 20, rx / 8) or the one
to its left. A free tile (c - 2 or c + 2 empty of tiles not dying), not
a wall, not selected, at rest: the first pick selects it (0x80, +4
under a lit hint; the hint re-lights); the second, if nothing moves or
dies and the kinds match: the undo snapshot (`sub_0604379E`), both
dying (0x88, counters 0), the second tile's points from the face table
(the first's 0: one ScoreEffect a pair), score += points * 100, timer
+= time * 10, the hints to clear, the removal pending; SFX 0x13 either
way. Anything else refuses (message 0, SFX 0x2E); a moving tile does
nothing. The cancel: the selection back to 0 (or 0x40 with the hint
re-lit), SFX 0x1B.

**Dying** (`sub_06042A58`): as Classic's drawer: eleven counted frames,
then the special kinds' sequence and SE with the option, then the
removal (the cell cleared, the board changed, tiles left - 1, the
burst at the tile's point, ScoreEffect for the points in the stage
game). The drawer's state copies hold the state without bits 3..5
during the count.

**Hints** (`sub_06043616`): the kinds with two or more free tiles light
their free tiles (0x40; +4 for the selection's kind; a selected tile
gains 4); the clear `sub_06043732` as Classic's. **Undo**
(`sub_0604386C`): a snapshot back = every non-wall cell cleared, the
snapped tiles back at rest (state 0, the copies 0 / face), the scores
back if lower, the top score back, the hints off, the selection dropped.

## 5. The draw (`sub_0604288C` / `sub_06042A58`)

Along the anti-diagonals col + 2 * row (0..47), so a lower row's bevels
cover the row above and a right neighbour's the tile to its left; a
tile in the middle of a fall (0x28 with a sub-step) is drawn one step
later, from the cell to its right. Per tile: the face (the back for
every tile while face down), the selection's gouraud tint as Classic,
or the sequence's frame; then bevel 0x9A / 0x9B (8x24 at (-12, -16))
and 0x98 / 0x99 (24x8 at (-12, -16)). A landing spot gets the Hit mark
`sub_0603E924(x, y + 6, 1)` (task 0x0603E9D8, 0x60 bytes: three
sequence players over the game sheet's 8x8 cells 1..8, 10..15 and
17..22 (0x060722BC / E0 / FC, 1-2 frames an entry); each frame t =
0..14 the three particle pairs sit h - m * (t - 14)^2 / 196 px from
the point (h = 11, 16, 21; m = 12, 18, 24; never below 0), one each
side -- left and right with the flag, else above and below -- in
bucket 5; the task dies after the 15th frame). Ported as the scene's
HitFx (the event SH_EV_HITMARK carries the point and the flag).

## 6. The port

- `sh_greatwall_*` in src/greatwall.c over `sh_classic_t` (the cells
  in the Classic grid's array with Great Wall's indexing, the same
  records, snapshots, HUD hooks and events); the scene dispatches by
  `game.mode`, loads sheet B, composes the wall in the drawer's order
  and recomposes moving tiles every frame.
- The bounce shifts the whole display (`LP_FbDisplayShift`) rather
  than recomposing the wall: the HUD moves with it for a frame or two
  (docs/assets.md 1).
- The stage game only: the free mode's Great Wall is reached through
  the WinBox menu in the original (not ported).
- The select screen allows Great Wall; the attract shows it when the
  demo count % 4 == 1.

The stage picture is Classic's for the stage, seen through the mode's
tint (`sh_tint[1]` = (-15, -11, -4), docs/gfx_engine.md): the probe's
stage 0 is the Great Wall by day turned to night.

## Open

- The free mode's scatter and shuffle (states 8 / 9, PaiMove flights).
