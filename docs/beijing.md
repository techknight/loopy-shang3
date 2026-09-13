# Beijing (mode 2: Beijing 0x06044E68, registration sub_06044C88)

The third game: one layer of 8 x 16 whole tiles that slide as blocks
and match by collision. It runs under the same GameMain as Classic
(docs/game.md): the same HUD, boxes, boards, stage pictures, map and
ranking; only the mode task and BeijingFrame's cell frame differ.
Traced from the Ghidra export (the 51 routines 0x06044C88..0x0604A288)
and the tracer listing where the export lost register arguments (the
hint table's writes, the drawer's offsets, the frame gate); verified
under BizHawk with `bizhawk/bj_probe.lua` (the work logged, the grid
dumped every 10 frames, the RNG dumped before the deal). Port:
`src/beijing.c` over the Classic record (`sh_classic_t`, its `mode`
field 2), drawn by `platform/lp_scene_classic.c` (BjCellPos / BjTile /
BjBoard / BjFrame).

## 1. The work (0x6638 bytes)

Classic's header (+0x40..+0x5A; +0x4C/+0x4E the origin (0x23, 0x2C)
in the stage game, +0x50 the countdown, +0x52 the state, +0x53 the hint
request, +0x54 hints lit (1 pairs, 2 slides), +0x55 the board changed,
+0x56 the undo request, +0x57 the snapshot count, +0x58 face down, +0x5A
tiles left). The grid at +0x5B: 10 rows of 17 cells of 5 bytes {state,
sub-step, face, the drawer's copies of state and face}; the playable
8 x 16 begins at +0xB5 (row 1, column 1), so a border of cells with
face 0 and the face copy 0x93 surrounds it: the walks stop at the
copy, the free test sees an empty neighbour. The face grid +0x3AD (the
dealt board, same indexing), the records +0x458 (144 x 16: +0 the
death / sequence counter, +2 the sequence index, +8 the cell (from
+0xB5), +10 / +11 the home column and row, +12 the ScoreEffect's value
in tens, +13 / +14 its two multipliers), the undo snapshots +0xD88 (300
bytes each: the 144 homes as cells, the two scores, the top score), the
face list +0x6308 (also the kind counts), the hint table +0x63A4 (144 x
4), the player blocks +0x65E4 / +0x6608 of 0x24 bytes (+0 the cursor,
+4 the pad, +8 / +0xC the drag, +0x18 the picked cell, +0x1A the slide
in progress (1 up, 2 right, 3 down, 4 left), +0x1B / +0x1C the picked
tile's cell, +0x1D the direction asked, +0x1E the phase, +0x1F the
speed, +0x20 the player, +0x21 the selected face, +0x22 moved), +0x662C
/ +0x662E the scans, +0x6630 the spiral's leg, +0x6632 its count,
+0x6634 the timer rate, **+0x6635 a removal in progress**.

Cell 16 px, row 20 px: a tile at (row, col) draws at (originX + col *
16, originY + row * 20) on sheet A (16x20 faces at (-8, -12)). The
stage pictures are Classic's table (0x06066C6C), the tint entry 2
(-6, -18, -6).

Cell states: bits 7..6 the selection (0x80 the player's, 0xC0 the
other's, 0x40 hint-lit), bit 2 a hint under a selection, bits 5..3
0x08 dying, 0x10 marked by a collision chain, 0x20 / 0x38 / 0x28 / 0x30
sliding up / right / down / left (the direction table 0x06068DB0: {cell
step -17, +1, +17, -1; dx, dy; state bits}). An empty cell carrying the
selection bits is reserved by a slide. The sub-step is twelfths of a
cell forward along the slide.

## 2. The deal `sub_06046724`

The cells (`sub_06046674`: every cell zeroed with the face copy 0x93,
the playable copies 0) and records (`sub_060466E0`) cleared, the scan
and count zeroed. `sub_06046836` writes the stage's 8 x 16 bytes (0
empty, 1 a tile with ids from 1, 0xFF a wall; the free mode's table
entry is 2 * stage + 1) into the cells; n tiles. **No reverse removal**:
`sub_060396F0(list, n)` as Classic (docs/game.md), then 30 * shuffle
option + 75 single swaps (a = RNG * n >> 16, b = RNG * (n - 1) >> 16,
b += (a == b)), and the face grid takes the list in the grid's order
(walls stay 0x93). Kinds can therefore be odd-counted; a kind's last
tile is removed as an orphan.

`bizhawk/bj_probe.lua`'s RNG dump 100 frames before the deal replays
into the dumped grid of stage 0 cell for cell once the spiral is done
(`shhost bjdeal 0 bj_rng_0110.bin bj_grid_0390.bin`: 128 tiles, 0 of
170 cells differ), and its removal phase (`shhost bjdeal ... 520` then
`tools/gw_compare.py ... bj`) finds the same chains in the same order
at the same frames; the original keeps the special kinds' tiles dying
longer because its animation option plays their sequences, which the
host harness has no face table for.

## 3. The build-up `sub_060469B4` and the removal phase `sub_06046B9E`

State 0: one face-grid tile a frame along a clockwise spiral from
(0, 0) -- leg 0 rightward along a row to column 15 - ring, leg 1 down
to row 7 - ring, leg 2 leftward to column ring, leg 3 up to row ring +
1, the ring = leg / 4 -- walls too; SFX 0x2D on the first placement and
every fourth; the record's cell and home set. Done at leg 15: state 1,
the countdown 10, the scan at (0, 0), hints and snapshots cleared.

State 1: every eleventh frame (the countdown from 10 past -1) the scan
runs in row order from its place to the first resting tile with a
collision chain (section 6; a count of 2 is taken as 3), running the
orphan pass after every tile it looks at, and scores points * ((chain
+ 1) / 2) tens (both players; the record's +12 for the ScoreEffect);
the countdown restarts. When the scan reaches the end and nothing is
dying: state 2, the board changed, the player blocks cleared, the
cursor's slide home, the timer started.

## 4. The frame (the stage body `sub_06044F5E`)

State 2, per frame: the timer runs (op 4) unless a removal is in
progress (op 5); Start with nothing dying or sliding opens the pause
(state 8, the tiles face down). Else per pad `sub_0604850E`, the
collision test `sub_06049632`, hints `sub_06047C5E`, undo
`sub_060482FC`, then the status `sub_060471E0` (when nothing dies or
slides and the board changed: `sub_0604723A` rebuilds the hint table;
-2 a slide match exists -> the plain frame, -1 direct pairs only ->
the lit frame (`sub_0603948A(1)`), 0 no tile -> cleared (state 3,
countdown 0x5A, message 5, BGM 0x14), 1 no move -> state 4 (300, then
ContinueBoard)), the time-up test. States 3..9 as Great Wall's 2..10
(docs/greatwall.md 4); a Continue with a slide in progress sends it
home (phase 2, speed 6).

**The task entry** (0x06044E68, before the body every frame): a player
whose block moved last frame (+0x22) has the cursor teleported to the
carried place +0x10 / +0x14 (`sub_0604FFEC(player, 1, x, y)`, the
integer parts; the command copies the place into the input struct at
once, docs/cursor.md), and +0x22 cleared. The carried place is the
cursor's pixel and a half whenever no direction is asked, and the
slide moves it 16 / 12 (20 / 12) of a pixel a sub-step, exact in
16.16 -- so the hand rides the pushed tile and the next frame's hit
test finds the tile's new cell.

**The pad** (`sub_0604850E`): nothing with an undo pending. With no
direction asked (+0x1D == 0) and phase 0: the pick button's press frame
with no slide in progress -> the pick; otherwise, while the cursor is
"picking" (+0x14), the button held -> the slide start, released -> the
release; a released button also tests the cancel button. Phase 2
(returning) asks the opposite direction each frame until the slide
ends (`sub_06048D1C`). Then, whenever a direction is asked, the slide
`sub_06048F94` runs -- and it stays asked until the block reaches a
cell boundary, so a slide once begun crosses its cell by itself.

**The pick** (`sub_06048708`): with nothing dying or sliding, the
boxes as Classic (help unless hints are lit; back and the reset lamp
once a snapshot exists). The hit test: rx = x - originX + 8, ry = y -
originY + 12 within 256 x 160, the cell (ry / 20, rx / 16); no tile ->
nothing. With no selection: a **free** tile (`sub_06048DD8`: not a
wall, at rest or hint-lit, a left or right neighbour cell open -- no
tile there that is not dying and no reservation; the border counts as
open) **or a slidable one** (`sub_06048E8E`: in some direction the
tiles in the way end at an empty cell before a wall, a dying tile or
the other player's selection) is picked (+0x18, +0x1B / +0x1C, SFX
0x13, the cursor picking); a dying tile is refused silently, anything
else with message 0 and SFX 0x2E. With a selection: a free tile of the
same kind matches: the snapshot, both 0x88, the picked tile's points
(the selected one's 0), score += points * 10, timer += time * 10, the
hints to clear, SFX 0x13; else the refusal.

**The slide start** (`sub_06048A44`, the button held): a selection
drops the pick. The picked column / row follow the cell under the
cursor; its slidable directions are read (with the pick lost unless
the cell is free). From the tenth held frame the cursor's travel
(PlCur's +0x08 / +0x0C) accumulates in +0x08 / +0x0C, a component
toward a blocked side zeroed; 2 px or more along an allowed direction
(horizontal first; a slide in progress restricts to its axis) asks
that direction (+0x1D) at the travel's speed (+0x1F, at most 6
sub-steps a frame), the travel and the pick cleared, the hints to
re-light.

**The release** (`sub_06048C5E`): no slide begun -> a free picked tile
is selected (0x80, +4 under a lit hint; its home = the cell under the
cursor); a slide in progress -> phase 1. **The cancel**
(`sub_06048688`): the selection back to 0 (or 0x40 under a hint), SFX
0x1B.

## 5. The slide `sub_06048F94`

The block is the picked tile and every tile ahead of it up to the
first empty cell, which is reserved (the selection bits, no face).
Forward (the direction asked is the slide's): the speed is cut so the
sub-step never passes 12. Sub-step 0: the block is marked (state = bit
2 | 0x80 | the direction bits; a tile new to the block takes its cell
as its home, a hint-lit one keeps bit 2) with the speed as its
sub-step, the cell ahead reserved. Otherwise the sub-steps advance by
the speed; reaching 12 moves every tile one cell (the front tile into
the reservation, from the front back; a dying tile stops the move), at
sub-step 0 and without the direction bits, the vacated cell behind
reserved, the picked column / row advanced, the request consumed -- so
the next frame's slide start asks again or not. Before that move, if
the cell past the reservation holds a tile whose run ends at a wall,
the Hit mark (`sub_0603E924`; not ported) and SFX 0x3C.

Backward (the opposite asked: the return of phase 2, or the player
pulling back): the speed is cut to the sub-step (0 counts as 12).
Aligned (12): the block and its front reservation move one cell back
at sub-step 12 - speed, the picked column / row retreat, the far cell
reserved. Mid-cell: the sub-step less the speed; reaching 0 settles
the block: every tile's direction bits and sub-step cleared, a tile at
its home loses the selection (0x40 again under a lit hint), a pushed
tile still away keeps it; the reservation ahead cleared; with every
tile home the slide ends (+0x1A = 0) and the orphan pass runs; a tile
behind the picked one sounds the hit (phase 2) or, if its run ends at
a wall, the Hit mark and SFX 0x3C. Hints lit ask a re-light.

The drawer offsets a sliding tile 16 / 12 px a sub-step sideways, 20 /
12 up or down (0x06046260, the divide of 20 * sub by 12).

Verified frame by frame: `bizhawk/bj_probe2.lua` steers the original's
cursor onto the tile at row 1 column 2 of the dumped deal, holds A,
pushes Right for forty frames and releases, dumping the grid, the
player block and the cursor every frame; `shhost bjdeal ... slide 1 1 60
20` drives the port's core the same way and `tools/gw_compare.py ...
bjs_grid 2 bj` finds 0 of 120 frames differing: the block's marking,
the five-frame crossings at speed 2 (the cursor at +2.67 px a frame:
66, 69, 71, 74, 77, 79, 82 ...), the four cells gathered on the way, the
release, the collision test's empty result and the return at speed 6
(8 px a frame) to the home cell. `bizhawk/bj_probe3.lua` pushes the
tile at row 0 column 9 two cells down into its kind (`shhost bjdeal ...
find` lists the pushes that end in a match; `... slide 2 1 60 20 0 9`
replays this one): the chain's marking on the release, the settle, the
four tiles dying and their removal eleven frames later agree in every
cell of 120 frames as well.

## 6. The collision `sub_06049632` -> `sub_06049764`

Once no direction is asked and the phase is 1: the snapshot, then
along the block from the picked tile every tile neither dying nor
marked runs the chain `sub_06046CEC`: its four orthogonal neighbours
of the same kind, not dying (and not the other player's selection
unless that player is returning), each counted and marked 0x10 with
the player's bits (its record reset), `sub_06046E40` continuing from
each in the three directions other than back while fewer than three
have been counted; more than two ends the search; a non-empty chain
marks the tile itself. The n-th tile of the block with a chain of c
scores c * n * ((points + 1) / 2) * 30 tens and adds time * c * n
tens; its record keeps the base (+12) and, for c < 2, (n, 0), else
(c, n) as the ScoreEffect's multipliers. No chain at all: the block
returns (phase 2, speed 6) and the snapshot is taken back. Else
(phase 3) the orphan pass `sub_06046F80` sets every marked tile, and
every tile that is the last of its kind (`sub_0604714E` counts the
tiles neither dying nor marked), dying (0x88 with the player's bits),
the block settles (`sub_0604993C`: every tile not dying or marked at
rest with its cell as its home, the reservation behind cleared, the
slide and selection over), and the hints clear.

**Dying** (`sub_06045EDC`, the drawer, after the body): eleven counted
frames, the special kinds' sequence and SE with the option, then the
removal: the cell cleared, the board changed, tiles left - 1, the
burst, and ScoreEffect(player, +12 * 10, +13, +14) for a record with
+12. The frame after a pick counts as the first (docs/rules.md
"Removal").

## 7. The tests `sub_0604723A` and hints

The hint table cleared, then `sub_06047412` (one pad; `sub_06047764`
with two) over every pair of a kind's tiles at their homes: on one row
(or column), a run of empty cells covering the distance between them
-> a slide match; on adjacent rows, a tile that can slide along its
row as far as the other's column (the empty cells up to the wall,
tiles in the way pushed) -> a slide match, the mirror for adjacent
columns. The bytes: under the tile met, bit 1 << direction for the
mover; a mover on an adjacent line also writes 0xF into its own byte.
Then `sub_060472C0`: 0 no tile on the board, 1 tiles, and both free (a
left or right neighbour cell without a face) pairs write 0x10 into
each other's bytes -> -1. A slide match makes the result -2.

The hint request 1 with nothing dying: not lit -> `sub_06047D1E` (the
tests; every tile with a byte -- the slide bits when a slide exists,
else the pair bit -- lights at its home, 0x40 or +4 under a
selection; +0x54 = 1 or 2); lit -> `sub_06047EA8` (every unselected
tile relit or unlit at its cell) and `sub_06047FC0` (against the
selection: a lit tile pairing with it directly, or by the slide's
direction while it slides, goes 0x44; a plain tile pairing directly
too). Request 2 with the hints lit -> `sub_06047E34` (0x40 / 0x44 ->
0, 0x84 -> 0x80). **Undo** (`sub_060482FC`): every non-wall cell
cleared, the snapped tiles back at their homes at rest, the scores
back if lower, the top score back, the hints off, the board changed,
the player blocks cleared.

## 8. The draw (`sub_06045D4A` / `sub_06045EDC`)

Along the anti-diagonals row + col from 22 down to 0, rows downward
within one; a tile sliding right is drawn from the cell above-right of
it (before that cell's own), one sliding left from the cell
below-left (after it). Per cell: an empty reserved cell shows the slot
marker (sheet A's 24x24 piece 182 at (-8, -12) under the player's
gouraud) unless a neighbour slides into it. A tile: the face at its
offset (the back for a wall or face down; the selection's or hint's
gouraud as Classic; a sequence's frame), then -- unless the cells to
its right, below and below-right all hold tiles that are not sliding
and it is not sliding itself -- the right edge piece (175 8x24 at
(8, -12); 178 for a wall or face down), the bottom piece (166 24x4 at
(-8, 8); 169), and the shadow pieces 0x85 and 0x82 (half
transparent); a sliding tile whose cell behind is not sliding the
same way draws the slot marker at its own cell last.

BeijingFrame (`sub_060393EC`, registered by GameMain) builds the cell
frame `sub_0603948A(0)` once: definitions 2..9 (10..17 lit) as the
corners and edges of a 33 x 21 cell rectangle from cell (3, 4) of
NBG2; the body recolours it with the status.

## 9. The port

- `sh_beijing_*` in src/beijing.c over `sh_classic_t` (the 170 cells
  in the Classic grid's array with the full-grid indexing, the
  sub-steps in `bj_sub`, the homes and multipliers in the records'
  spare bytes, the hint table `bj_hint`, the player block `bj`); the
  scene dispatches by `game.mode`, loads sheet A, composes the board in
  the drawer's order, recomposes the cells whose state, sub-step or
  face changed each frame (one rectangle past four), and draws the
  cell frame in the HUD cells by `bj_border`.
- The ScoreEffect shows the value and its multipliers (docs/hud_score.md);
  the Hit mark on a wall is the scene's HitFx (docs/greatwall.md 5) at
  the original's point: half a cell past the reservation on the way
  out, half a cell behind the picked tile on the way home.
- The Saturn's X / Y / Z shortcuts to the boxes (the pad handler's
  released-button branch) have no Loopy buttons.
- The free mode's Beijing body (`sub_06045742`) is not traced on its own:
  the port runs the shared free-mode states (docs/rules.md "Free mode")
  over the stage body, with the shuffle's frame-down (`sub_0603948A(-1)`),
  the scatter's snapshot and its auto-removal scan (sub_06049D98) --
  seen in the code, not yet under BizHawk.
- The select screen allows Beijing; the attract shows it when the
  demo count % 4 == 2.

## Open

- The collision scores and the ScoreEffect multipliers against the
  original's HUD (the probes dump the grid, not the score task).
