# Rules per mode

The free-tile test, the match predicate, the selection flow and each
mode's special mechanic, read from the mode tasks (Classic 0x0603EDB0,
Greatwall 0x06041CA4, Beijing 0x06044E68, Qingdao 0x0604A5D8, BonusGame
0x0604D5DC). Data structures are in `docs/game.md`, the layouts in
`docs/layouts.md`. "inferred" marks a reading not confirmed twice.

## Common vocabulary

- **Kind** of a face f (1..144): `(f-1) >> 2`; two tiles match when their
  kinds are equal (`sub_06040D5C` 0x060412xx: `((face-1)>>2) == ((sel-1)>>2)`;
  the same test in Greatwall `sub_06043B0C`, Beijing `sub_06048708`, Qingdao
  `sub_0604C5A0`). Flowers (kind 34) and seasons (kind 35) therefore match
  within their group although their four pictures differ. With the debug
  flag 0x0609E599 set and the cancel button held, any two free tiles match.
- **Cell state byte** (cell +0): 0x80 selected by P1, 0xC0 by P2, 0x40
  hint-lit, 0x04 hint-lit under a selection, 0x08 dying (0x88/0xC8 keep the
  remover), bits 3..5 = motion states in Greatwall/Beijing.
- **Points / time** per tile from the face table `0x0606893C[tileset]`
  (`docs/game.md`): points 1 or 3, time 12/24/48. Score += points*100
  (Classic, Greatwall) via `sub_060356F8(player, 2, v)`, timer +=
  time*10 frames via `sub_0603443A(player, 3, v)`.
- **Buttons** (`docs/input.md`): pick = `sub_06023BE6(player, 0) == 0` (the
  configured A/C), cancel = `sub_06023F22(player) == 0`, Start =
  `sub_06023B04(player) == 0` (2 = either player). The HUD boxes are
  clicked by moving the cursor over them: HelpBox `sub_06034CF6(p, 4)`,
  BackBox `sub_06035272(p, 4)`, TimerMask `sub_060348BC(p, 0)`.

## Classic (mode 0)

### Free-tile test (`sub_06040D5C` 0x06040F14..; generation: `sub_06040480`)

For a tile whose top-left cell is (layer L, row r, col c):

1. Nothing above: L == 4, or the nine cells (L+1, r-1..r+1, c-1..c+1) are
   empty (offsets +0x87D..+0x995 from the cell: any tile whose top-left is
   there overlaps ours by at least a quarter).
2. Left side: blocked if any of (L, r-1, c-2), (L, r, c-2), (L, r+1, c-2)
   holds a tile that is not dying (offsets -0x8F, -7, +0x81; state bit 3
   clear). Right side: same with c+2 (offsets -0x7F, +9, +0x91).
3. Free = not (left blocked and right blocked). Half-row staggered
   neighbours count on both sides; a tile being removed does not block.

`sub_06040480` is the same test without the dying exception on the sides
and is used by the deal and by the no-move test.

### Selection flow (`sub_06040C5C` -> `sub_06040D5C`, once per player per frame)

Both player blocks are processed in the same frame:
`for i in 0..1: if ((1 << i) & 0x060A0D94) sub_06040C5C(work, work+0x9AD4+i*12)`
(0x0603EF1C region in both bodies). So a two-player stage game
(0x060A0D94 == 3, set by SelMain `sub_0602F878` when its 1P/2P choice
+0x56 is 1 or in Qingdao) is **simultaneous**: two cursors, two hold-counter
blocks, one shared board and timer, per-player scores and help/undo boxes.
There is no turn order in any mode; the port's hot-seat must be two live
cursors, not alternation.

1. Pick pressed, HUD boxes not hit (the boxes are tested only while no
   tile is dying, +0x9AF3 == 0; the tile pick itself is taken regardless
   -- `docs/hints_undo.md` 4): hit test (`docs/game.md`); no tile ->
   feedback +0x14 = 0.
2. Tile hit but not free, or already selected by anyone (state bit 7), or
   dying -> mismatch message `sub_06033F56(0,2)` + SFX 0x2E (a dying tile is
   silently ignored).
3. Player has no selection (+9 == 0): cell state = 0x80 (P1) / 0xC0 (P2),
   keeping bit 2 if it was hint-lit; +9 = face; SFX 0x13; +0x53 = 1 if
   hints are shown (re-light them).
4. Player has a selection: kinds equal -> `sub_06040A30` pushes an undo
   snapshot; both cells -> 0x88/0xC8; record +0 = 0, +11 = points; score
   += points*100 (P1/P2 by the picker); timer += time*10; +9 = 0; +0x53 = 2;
   SFX 0x13. Kinds differ -> mismatch (the first selection stays).
5. Cancel button (`sub_06041270`): clears the caller's own selection
   (state -> 0, or 0x40 if it was hint-lit), SFX 0x1B.

The other player cannot pick or complete a pair with a tile you have
selected (bit 7 blocks everyone), and your cancel never touches theirs.

### Removal (`sub_0603F962`, the drawer, per tile per frame)

A dying tile (state & 0x38 == 8) counts record +0 up to 11 (12 frames)
and is drawn unchanged meanwhile -- the face sprite with the usual edge
pieces from 0x06068948/0x06068950 (the earlier "shrinking" reading was
wrong: the counter only gates the removal); with option 0x0609E59F set and
an animation pointer in the face table the special tiles then play that
sequence (`sub_060293CC`) before vanishing, and the face's SE (+8 of its
record, `sub_06022078`) sounds. At the end: cell cleared, record +8 = -1,
+0x9AF5 = 1 (recompute edges), +0x55 = 1 (re-test moves), +0x5A -= 1,
`PaiDelEffect(kind, pos)` (`sub_06037C3E`, the burst) and, in the stage
game, `ScoreEffect(0, points*100, ...)` (`sub_0603805C`).

The sequence (started on the twelfth frame with `sub_060293CC`: counter
0x7FFF, index 0, the first id drawn that frame; stepped by
`sub_060293DA`: an entry shows for its frames, the frames == 0 entry
turns the counter negative and the tile is removed that same frame) is
one of ten per tile set, {tile-sheet id 44..163, frames} (0x06072318..,
`sh_tile_seq`); the face's SE (record +8) sounds as it starts. Both
only with the option; without it, or for a plain tile, the tile is
removed on the twelfth frame. The drawer is a later task in the game
pool than the body, so the pick's own frame is the first counted one and
a plain tile goes on the eleventh frame after the pick (verified frame
by frame in Great Wall, docs/greatwall.md 2). The port: `Animate` at the
end of the frame in src/classic.c and src/greatwall.c, the frame drawn
in the face's place by the scene.

### Hints and undo

- Hint (`sub_060408A0`, on +0x53 == 1): per-kind free counts over the free
  list; every free tile of a kind with >= 2 free tiles gets state 0x40
  (or bit 2 if it is selected); `sub_060409BC` clears them (+0x53 == 2).
  Requested by the HelpBox click (`sub_06034CF6(p,5)` consumes one; the
  box holds 2 at stage start, `sub_06034CF6(p,1,2)`, +1 per bonus reward).
- Undo (`sub_06040AF4`): the BackBox click sets +0x56 = 0x48; the snapshot
  at +0x44B8 + 300*(--+0x57) restores every tile's cell (face f back at
  its cell, records +8/+11), +0x5A, both scores (never above the snapshot)
  and the top score. A snapshot is pushed on every match (`sub_06040A30`).

### Win, no moves, time-out (`sub_06040786`, when +0x55 is set and nothing animates)

- Free list empty -> return 0 = **cleared**: state 2, 0x5A frames (0x78
  in the free mode), message 5, BGM 0x14, then `sub_06032F6A` (stage
  clear -> Scroll or bonus game, `docs/game.md`).
- Some kind has >= 2 free tiles -> -1 = playable.
- Otherwise 1 = **no moves**: state 3, 300 frames, message 3, BGM 0x17,
  then ContinueBoard (`sub_060330F0`, state 5).
- Timer reached 0 (`sub_0603443A(0,0) == 0`, checked every playing frame):
  state 3 with message 2, same continuation.
- ContinueBoard (`sub_06037038`): 1 = continue; if the timer is not empty
  (a no-moves stop) -> TryAgainBoard (state 6): -1 back to ContinueBoard,
  1 = **same deal** (`sub_0604045C` + state 0's rebuild from the kept face
  grid), 2 = **new deal** (`sub_0604026C`, state 0); if the timer ran out
  -> play goes on (state 1) on the same board. All three restarts share
  one tail (0x0603F1B2, 0x0603F27E, 0x0603F300): the timer's rate
  +0x9AF2 back to **1**, refilled and stopped; both boxes refilled to
  their max (op 2 -> 3, not the stage start's 2); the message off; the
  stage's song again (`sub_06033D20`); both scores set to 0 (+0x9AC8/CC
  are zeroed first) and the top score back to +0x9AD0 (the stage-start
  value); +0x58 = 0. 2 = give up -> game over (`sub_06033148`).
- The HUD's reset button (TimerMask `sub_060348BC(p,0)`) opens ResetBoard
  (state 4): 1 = the undo rewind (+0x56 = 0x48: one snapshot a frame back
  to the deal) with the timer refilled at rate +0x9AF2 **+ 1** (max 16:
  the clock runs faster after every reset), stopped until play resumes;
  -1 / 2 = back to play. The free-mode body (`sub_0603F470`) has no
  ContinueBoard states: its stuck board waits for Start (message 6).
- Start opens PauseBoard (state 7, `sub_06033098`): 1 resume, 2 quit to the
  game-over sequence, 3 = free-mode restart (`sub_0603348E(3)`).

There is no "shuffle" in the stage game; the shuffle (`sub_060412F4`:
random re-placement of the surviving tiles with a PaiMove flight) and the
"scatter" (`sub_0604158C`) belong to the free mode's menu.

### Free mode (0x0609E5B0 == 1, title menu item 0)

Not a versus mode. One cursor (0x060A0D94 = the pad that pressed at the
title, 0x0602B888); Classic body `sub_0603F470`; no timer, score, help or
undo boxes, only LeftPai (tiles left, `sub_060359DC`); the layout is entry
stage-1 (`docs/layouts.md`). Start opens WinBox(2) (`sub_0603A470`, body
0x0603A5E0), an in-game menu: game list (restart, next stage
`sub_0603A022`, back to SelMain/title), help list (hint, undo, scatter,
shuffle), settings (shuffle strength 0x060A0D95, BGM, stage list writing
0x060A0E62[mode]). A cleared or dead board just waits for Start. The
pause menu's item 3 re-enters it (`sub_0603348E(3)`). The body's states:
0 build-up, 1 play (Start -> `sub_0603E8A4(2, p)`, state 5), 2 cleared
(0x78 frames, then message 6, the reveal, state 4), 3 no moves (0x78
frames, then state 4; the message stays, the music too), 4 wait (Start
-> state 5; the menu's undo (+0x56) -> state 1), 5 the menu (poll
`sub_0603E8A4(0)`; gone -> the board re-tested: state 1 or 4), 6 / 7 the
shuffle's flights, 8 the scatter's (docs/game.md "PaiMove"). Ported
2026-09-13 as `sh_free_state` (src/classic.c) for all three modes.

## Greatwall (mode 1)

The full trace and the port are in docs/greatwall.md; this is the first pass.

Single-layer brick wall, 8 rows of 16 tile slots (`docs/layouts.md`), cell
8 px, tile 2 cells, row 20 px; fixed wall tiles (face 0x93) never move and
never match; a hidden floor row 8 of walls supports the bottom row.

- Deal `sub_06042FC4`: Classic's reverse removal (free test
  `sub_060432B6`: not a wall, not dying, left cell c-2 empty or right cell
  c+2 empty -- no layers), two RNG calls per pair, **but gravity
  (`sub_06043F74`) is run to rest after every removal**, so the recorded
  order is valid under the collapse. Faces from `sub_060396F0` as Classic;
  nq = tiles/4 quads are used, so a 106-tile board uses the first 27 kinds
  of the kinds table.
- Free (`sub_06043B0C`): tile at rest ((state & 0x38) == 0), not a wall,
  not selected; free unless both the left (c-2) and right (c+2) cells hold
  non-dying tiles. Hit test: rx = x - originX + 8, ry = y - originY + 12,
  0..255 x 0..159, col = rx/8, row = ry/20, the cell or the one to its left.
- Selection as Classic (0x80/0xC0, undo push `sub_0604379E`, dying
  0x88/0xC8, score points*100, timer time*10, SFX 0x13/0x2E/0x1B); picks
  are refused while anything falls or dies (+0x63A3, +0x63A5).
- **Collapse** (`sub_06043F74` -> `sub_0604402E`, every playing frame and
  inside the deal). Pass rows 7..0, cols 15..0 then 16..31. A resting tile
  with nothing in the three cells under it (row+1, c-1..c+1) starts
  falling (state 0x28 + 2-bit sub-step); after 4 frames it moves one row
  down and re-checks; landing counts +0x63B0 (SFX 0x3C, board bounce
  +0x63A8). A resting tile whose column parity differs from its row
  parity is off the brick pattern and slides half a tile (states 0x30 left
  / 0x38 right, 4 frames per cell): toward the side that has exactly one
  resting neighbour at c-3 / c+3; with none or both, on the left half walk
  left over consecutive resting tiles -- a gap slides it left, the edge
  slides it right unless blocked (mirrored on the right half); blocked both
  ways it stays. Selected tiles that move are deselected.
- Win / no moves (`sub_060434FC`, when nothing moves): as Classic (0 ->
  state 2 cleared, `sub_06043482` sweeps the walls; 1 -> no moves ->
  ContinueBoard; timer 0 -> message 2). Free mode extras: shuffle
  `sub_06044460`, scatter `sub_0604479C`.
- Two players: simultaneous, the same loop over 0x060A0D94 in both bodies
  (`sub_06041D28` 0x06041E92, `sub_0604240E` 0x060425BA).

## Beijing (mode 2)

The full reading, verified and ported, is docs/beijing.md; this is the
first pass. Single layer, 8 x 16 whole-tile cells (16 x 20 px), no
stagger; walls (face 0xFF in the layout, 0x93 in play) are immovable.
BeijingFrame (0x0603947A) only counts frames; `sub_0603948A(-1/0/1)`
recolours the VDP2 border around the board (tile 2 normal, 10 lit =
only direct pairs remain, no sliding match).

- Deal `sub_06046724`: **no reverse removal**. `sub_060396F0` builds the
  144-face list (same swaps), then Beijing adds `30*0x060A0D95 + 75`
  single-face swaps over the first N faces (a = RNG*N>>16, b =
  RNG*(N-1)>>16, b += (a==b)); faces are then written to the tile cells in
  row-major order. Only N (120..128) of 144 faces are used, so kinds can
  be odd-counted: a kind with exactly one tile left is removed
  automatically (`sub_06046F80`). Solvability rests on sliding (inferred).
- Build-up: one tile per frame in a clockwise spiral from (0,0)
  (`sub_060469B4`), then `sub_06046B9E` every 10 frames removes every
  pre-adjacent same-kind pair and orphan, crediting both players.
- Free (`sub_06048DD8`): not empty/wall, state 0 or 0x40; blocked left /
  right when the neighbour cell holds a non-dying tile (or an empty cell
  reserved by a slide); free unless both. Hit: rel = cursor - origin +
  (8, 12), col = rel.x/16, row = rel.y/20.
- Pick (`sub_06048708`): a tile may be picked if free **or slidable**
  (`sub_06048E8E`: in each direction, walk over occupied cells until an
  empty cell -> allowed; a wall, a dying tile or the other player's
  selection -> not). Holding the button >= 10 frames and moving the cursor
  >= 2 px in an allowed direction turns the pick into a **slide**
  (`sub_06048A44`): the tile and every tile ahead of it move as a block
  at the travel's speed (+0x1F, at most 6 sub-steps a frame), 12
  sub-steps per cell (`sub_06048F94`), the cursor carried along by the
  task entry; hitting a wall fires the Hit mark task (`sub_0603E924`) +
  SFX 0x3C. Releasing without a slide selects (0x80/0xC0). A second pick
  on a free same-kind tile removes the pair: score += points*10, timer +=
  time*10, undo push `sub_060481C8`. (docs/beijing.md 4-5, verified.)
- **Collision matching** (`sub_06049632` after a slide stops): every moved
  tile checks its four orthogonal neighbours for the same kind (not
  dying, not the other player's selection), chaining up to 3 more
  (`sub_06046E40`); all chained tiles die (0x88 | player<<6). Score for the
  k-th chained tile = chain * k * ((points+1)>>1) * 300, timer += time *
  chain * k * 10 (`sub_06049764`, docs/beijing.md 6).
- Win / no moves (`sub_060471E0` -> `sub_0604723A`): a same-kind pair with
  a straight or one-turn empty corridor between them (`sub_06047412`,
  `sub_06047764`) -> playable (border lit); else a free same-kind pair ->
  playable; board empty -> win (state 3, message 5, BGM 0x14, 90 frames
  1P / 120 2P); tiles but no pair -> no moves (state 4, message 3, 300
  frames -> ContinueBoard). Timer 0 -> as no moves.
- Two players: simultaneous (`sub_06044F5E` state 2 / `sub_06045742` case
  2 loop over 0x060A0D94); a tile the other player holds blocks picks and
  slides; scores are per player and stay live even in the free mode.

## Qingdao (mode 3, the race)

Two mirrored 16-column half boards (`docs/layouts.md`), 146 tiles: 72
pairs + one **goal tile** per half (faces 0x91 left / 0x92 right, sprite
43). Registration forces 0x060A0D94 = 3 (both pads act; with one pad the
second cursor simply never presses -- Open: no CPU player was found).

- Deal `sub_0604B930`: one random layer-0 tile (RNG*count>>16 in scan
  order) becomes the goal; reverse removal as Classic with a twist: each
  step first draws RNG; if `(r >> 12) == 0` (1/16) or only one tile is
  free, a single tile a = RNG*n>>16 is removed and recorded with its mirror
  (a, a+18) -- a **cross-board pair**; otherwise a and b as Classic,
  recorded as (a, b, a+18, b+18). RNG order per step: the 1/16 test, a, b.
  Faces from `sub_060396F0(count*2)`; goal faces written last. Cross-board
  pairs can only be matched using the opponent's half.
- Free and hit test: Classic's, with 16 rows per layer (cell index
  layer*0x220 + row*0x22 + col; above cells +0x7F5..+0x90D).
- Pick (`sub_0604C5A0`): the opponent's goal is ignored; your own goal
  (0x91 for P1, 0x92 for P2), picked with nothing selected and free, ends
  the round: state 2 (P1 wins, message 7) / 3 (P2, message 8), 0xB4
  frames, both timers stopped. Otherwise Classic's flow; a match adds
  time*10 frames to **the picker's own timer** (`sub_0603443A(player,3)`);
  there is no score (`sub_060356F8` returns 0 in mode 3). Either player may
  take tiles from either half. Hints count the goal as two.
- Timers: TimerQingdao (`sub_06033F80`) owns two Timer tasks (P1/P2), max
  (0x060A0D96+1)*3600 frames; a player's timer pauses while that player's
  removal animates (+0x9646/+0x9652). Round end (state 1): no moves
  (`sub_0604C06C` == 1, message 3) or either timer at 0 (message 2) ->
  state 5, 0x78 frames: P1 timer > 0 & P2 == 0 -> P1 wins; P2 > 0 & P1 == 0
  -> P2 wins; otherwise a draw (state 4, message 1).
- QingdaoJudge (`sub_0603856A`, body 0x06038722): the result (0/1/2) goes
  to 0x060A24A0[round 0x0609E5C0]; it shows FinalJudgeMark marks and the
  message, BGM 0x17; the match is final after round 2 or when a player has
  2 wins (**best of three**) or at once in the free mode; on A/C
  `sub_06032F6A` starts the next round (0x0609E5C0 += 1, a new random
  layout) or ends the match (0x0609E5C0 = -1, 0x0609E59D = 2 -> continue /
  try-again boards).
- Two players: simultaneous (`sub_0604C4A6` called for +0x963C then
  +0x9648 every frame, 0x0604A65C state 1).

## Bonus game (every 4th stage: the CG_BNS entries of 0x06066C6C)

Entered from the stage-clear sequence when 0x0609E58E == 0
(`sub_06033202` 0x06033230). A **12-card memory game**, both players at once:

- `sub_0604D400`: 12 BonusPai cards (face-down; kind slots +0x40[12] = -1,
  then for j in 0..11 draw RNG*12>>16 until an empty slot, slot = j/2 ->
  6 kinds x 2 cards; the RNG is consumed only by these draws), BonusBoard,
  BonusInstBoard, BonusMiss(0/1), timer refilled and running.
- Card i at x = (i%6+1)*45, y = 102 + (i/6)*54 (`sub_0604DA94`); a card is
  hovered when the player's cursor is inside it; pick (`sub_06023BE6(p)`)
  on a face-down card by a player who is not out claims it (+0x4A =
  p+1, SFX 0x13) into that player's pair slots.
- Resolve (`sub_0604D6B0`): two claimed cards of the same kind -> matched;
  reward by kind from 0x06068DDC = {7,8,10,11,3,4} (the face's 32k
  definition): 7/8 = BACK +1/+2 (undos, +0x5A), 10/11 = HELP +1/+2
  (hints, +0x58), 3/4 = +300/+500 points. Different -> both flip back
  (+0x44 = 2, 60 frames) and the player's miss count rises; **3 misses put
  the player out**.
- End: all 12 matched, every active player out (30 frames), or the timer
  at 0 (60 frames, message 2) -> BonusTotal (`sub_0604E5BC`): the HELP
  line at its clock's 60 (HelpBox add), BACK at 90, the points at 120,
  the total = undo*100 + help*100 + points counted into the score by 10
  a frame from 210, then WaitExec(300, `sub_06033270`) to the map. The
  whole sequence: `docs/bonus.md`.

## Two players, per mode (the hot-seat decision)

| Mode | Two cursors in the same frame? | Board | Per-player state |
|---|---|---|---|
| Classic | yes (`sub_0603EE34` loop) | shared, one timer | score, hints, undo, selection |
| Greatwall | yes (`sub_06041D28`) | shared, one timer | as Classic |
| Beijing | yes (`sub_06044F5E`) | shared, one timer | score, selection, slide |
| Qingdao | yes (`sub_0604A65C`) | two mirrored halves, both open to both | own timer, selection |
| Bonus | yes (`sub_0604D802`) | shared cards | pair slots, misses, rewards |

No mode alternates turns; the port must sample both hold-counter blocks
every frame and run two cursors.

## Open

- The pixel divisors of Greatwall's fall/slide sub-steps (`sub_06042A58`)
  and Beijing's slide (`sub_06048F94`): 4 and 12 frames per cell are
  inferred.
- Beijing's chained-collision score formula (`sub_06049764`) needs a
  second reading; `sub_06047764`'s extra corridor cases.
- BonusTotal's crediting into Score/HelpBox/BackBox; what 0x060A24A4/A6
  accumulate in Qingdao.
- The exact text of the messages 0..8 (`sub_06033F56`) and the pause /
  continue / try-again board items (sprites, not strings).

### The drawer's output per tile (`sub_0603F962`, for the port's renderer)

For a tile at screen (x, y) with visibility bits `v` (record +10, from
`sub_0603FF8C`: 0x10 face, 0x08/0x04 right-edge halves, 0x02/0x01
bottom-edge halves) and tile set `t` = 0x0609E5A0, face-down flag `d` =
+0x58:

1. face (if v & 0x10): sprite 0xB8 + cell (or the back, record 148, when
   d), with the selection as a **gouraud tint**: state bits 7-6 = 0 none;
   1 (hint-lit 0x40) gouraud table 3, or 2 when the state is exactly 0x40;
   2 (selected by P1) table 0; 3 (P2) table 1; shading mode 4 when tinted.
2. right edge (if v & 0x0C): sprite 0xB8 + `u16 0x06068948[t*0x18 + d*8 +
   ((v & 0xC) >> 2)]` (a [set][facedown][4] table of cells; index 0 unused).
3. bottom edge (if v & 3): 0xB8 + `u16 0x06068950[t*0x18 + d*8 + (v & 3)]`.
4. the shadow pieces, CG_GAME ids: normal pass (last arg 0) attribute
   0x2210 with `0x1D + u16 0x060689E8[(v & 0xC) >> 2]` and `0x1D + u16
   0x060689F0[v & 3]`; the hidden pass (last arg 1) shading mode 3 with
   `u16 0x060689D8[..]` / `0x060689E0[..]` (no +0x1D).

Each piece is submitted at the tile's (x, y); the definitions' hot spots
place the edge pieces beside and below the face (docs/gfx_engine.md).
Back-to-front order for a software compositor: layers 0..4, rows top to
bottom, columns left to right (the visibility bits already remove the
edges a neighbour would cover).
