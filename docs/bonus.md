# The bonus stage (BonusGame)

Every fourth stage of the Classic game (the stage table entries whose
descA is CG_BNS: stages 4, 8, 12, ... one-based; `sh_stage_pic < 0` in
the port) is a **12-card memory game** instead of a picture reveal. The
board is the stage's normal layout; once it is cleared, the stage-clear
sequence (`docs/stage_clear.md`) runs its bonus branch at T0+149:
`sub_06033202` registers `BonusGame_reg` in place of the Scroll. The
game's own end reaches `sub_06033270` (the fade to the map).

Traced from A00.BIN with the Ghidra export (`build/decomp/all.c`) and
the tracer listing; verified under BizHawk with `bizhawk/bonus_probe3.lua`
(the stage poked to 3, the board emptied, the cursor steered onto each
card by its input-struct position). Port: `src/bonus.c` (the rules) and
the bonus block of `platform/lp_scene_classic.c` (the tasks' timing and
draws); art through `tools/sh_bonus.py` -> `sh_bonus.h`.

## 1. Registration `sub_0604D400` (BonusGame_reg, work 0x80, pool E544)

```
+0x0E = 0; +0x4D = 1 (waiting: no picks while the instruction board is up); +0x4E = 0 (ended)
BonusBoard_reg(); BonusInstBoard_reg(g)
+0x10[12] = BonusPai_reg(g, i) for i in 0..11
+0x40[12] = 0xFF; for j in 0..11: repeat i = (RNG & 0xFFFF) * 12 >> 16 until +0x40[i] == 0xFF; +0x40[i] = j / 2
+0x50 / +0x54 = 0 (P1's two claimed cards), +0x58 help, +0x5A undo, +0x5C points, +0x5E misses, +0x60 out
(P2 the same at +0x64..+0x74); +0x4C = 0 (cards matched)
Message off; TimerLamp(0, 2), (1, 2) (reset); Timer(0, 2) refill; Timer(0, 5) stop
+0x78 = BonusMiss_reg(0); +0x7C = BonusMiss_reg(1)
AutoColMixSet_reg(0x800, 0x32, 0x1F, 0); (0x1000, .., 4); (0x2000, .., 0x14); (0x4000, .., 0x19); (0x8000, .., 0x1E)
```

The RNG is `sub_06024188` (the global generator, `docs/disasm.md`): six
kinds twice, each card drawn into an empty slot -- the only draws the
bonus stage makes. The five ramps take the sprite colour-calc groups
3..7 from transparent (0x1F) to opaque over 50 frames, starting 0, 4,
20, 25 and 30 frames in: the cards' shadows and the title's glow are
palette sprites in groups 5..7 (CMDCOLR 0x2A00 / 0x2C00 / 0x2E00), the
miss count in group 3 (0x2600).

## 2. The cards: BonusPai (reg `sub_0604DA94`, body 0x0604DB80, work 0x50)

Card i sits at **x = (i % 6 + 1) * 45, y = 102 + (i / 6) * 54** (16.16
in +0x24/+0x28), bucket 6, id = the 32k set's base + 5 (a placeholder;
the draw sets it). Work: +0x40 the game, +0x46 = i, +0x44 state, +0x48
counter, +0x4A claimed (0, or player + 1), +0x4C / +0x4D "hovered this
frame" per player.

States (`0x06068E68[state]`, run first each frame):

| state | meaning | handler |
|---|---|---|
| 0 | face down | nothing |
| 1 | matched | `+0x48 += 1`; at 60: state 3 |
| 2 | turned back | `+0x48 += 1`; at 60: `sub_0604DD12` -> state 0, claimed 0, hovers 0 |
| 3 | gone | nothing (and nothing drawn) |

Draw (0x0604DBD4..): if claimed: the reward face (32k set,
`0x06068DDC[kind]`), then 32k 12 (24x8 at hot 16 below: the bottom edge)
and 32k 13 (8x40 at hot +12: the right edge); then 32k 5 (the white
body, 24x32) with CMDPMOD gouraud (flag 4, table 0 for P1 / 1 for P2 --
the player's tint) if claimed, else 32k 6 (the gold back, 32x40, hot
spot -12, -16); last the 16-colour 22 (40x48 at -13, -17, CMDCOLR bank
| 0x2A00): the drop shadow. Bucket 6 is LIFO (`docs/gfx_engine.md`),
so the shadow is at the back and the face on top.

## 3. The frame `0x0604D5DC` (BonusGame)

```
+0x0E += 1; if +0x4E (ended): return
sub_0604D6B0(g, 0); sub_0604D6B0(g, 1)                ; the resolves
sub_0604D802(g)                                       ; the picks
BonusMiss(0, 1, +0x5E); BonusMiss(1, 1, +0x72)         ; the counts shown
if +0x4C == 12 or every active player (0x060A0D94) is out (+0x60 / +0x74):
    WaitEveExec(0x1E, BonusEnd_reg, g); +0x4E = 1
elif Timer(0, 0) == 0:
    WaitEveExec(0x3C, BonusEnd_reg, g); +0x4E = 1; Message(2, 2)      ; TIME UP
```

**The picks** `sub_0604D802`: nothing while `+0x4D` (the instruction
board). For each unclaimed card and each connected player whose pick
counter (`sub_06023BE6(p)`, the larger of the A and C hold counters) is
**0 -- the press frame** -- and who is not out: the card is hovered when
the cursor (input struct +0x00/+0x04) lies in `x + hx .. x + hx + w - 4`
by `y + hy .. y + hy + h - 4` of 32k definition 6 (32x40 at -12, -16): a
29x37 rectangle. A hovered card on the press frame is claimed (+0x4A =
p + 1) into the player's first empty slot (+0x50 / +0x54), **SFX 0x13**.
The input struct's +0x14 ("pick in progress") mirrors whether a hover
was found.

**The resolve** `sub_0604D6B0(g, p)`: with both slots filled, the kinds
(+0x40[+0x46]) are compared. Equal: both cards state 1 (counter 0), the
reward from `0x06068DDC[kind]` = {7, 8, 10, 11, 3, 4} -- the 32k
definition of the face: **7 / 8 = BACK +1 / +2 (undo +0x5A), 10 / 11 =
HELP +1 / +2 (+0x58), 3 / 4 = 300 / 500 points (+0x5C)** -- and +0x4C
+= 2. Different: both state 2 (they turn back after 60 frames),
misses (+0x5E) += 1; **three misses set +0x60 (out)**. Either way the
slots clear. So the second card shows face-up for one frame before the
resolve on the next.

## 4. BonusBoard (reg `sub_0604DD92`, body 0x0604DE5C)

Bucket 0. Each frame: 32k 1 (BONUS, 64x16) at (128, 49) and 32k 2
(STAGE) at (192, 49), both distorted quads with the gouraud flag (the
rainbow), then 32k 0 (the frame, 160x32) at (160, 49), all with hot
spots; then the game scene's sprite 0x41 (8x8, hot -4, -4; bank from
its definition 0x06069304) at (161, 50), (162, 51), (163, 52), (164, 53)
with CMDCOLR groups 0x2A00, 0x2C00, 0x2E00, 0x2E00 -- a blended glow on
the frame's corner.

## 5. BonusInstBoard (reg `sub_0604E060`, body 0x0604E19C)

Registration: bucket 0, the 16-colour definition 2 (the plate, 248x88
with the text baked in) at (160, 120), hot spot applied; `DbgPrint(5,
10 + i, 0x06054584)` for rows 10..19 -- 30 blank cells (spaces) from
column 5 of the monitor layer NBG3: the dark panel behind the plate;
the cursors' input off (`sub_0604FFEC(2, 4, 0)` three calls); +0x44 = 0.

Frame: +0x44 += 1; on a pick press (`sub_06023BE6(2) == 0`, either
player) or at +0x44 == 180: the rows printed with 0x060545A4 (30 x
char 1: cleared), the game's +0x4D = 0, **Timer(0, 4) start**, the
cursors' input on (`(2, 4, 1)`), **BGM 0x18**, the task ends; else the
plate is drawn. (The cursor's slide home -- it was parked off-screen by
the clear -- is seen in the probe's shots after the plate leaves.)

## 6. BonusMiss (reg `sub_0604E258(p)`, body 0x0604E32E, API `sub_0604E40A(p, op, v)`)

+0x40 = the player, or -1 if that pad is not active (nothing drawn);
+0x42 the count shown, +0x44 the kill flag. API: op 1 sets +0x42, op 2
kills. Draw: the 16-colour 3 (MISS, 32x16) at (12, 208) for P1 / (260,
208) for P2 (no hot spot: the registration's default corners), CMDCOLR
bank | 0x2600; then the face 4 + count (16x16) 32 px to the right.

## 7. The end: BonusEnd_reg `sub_0604E458` and BonusTotal 0x0604E5BC (work 0x54)

`BonusEnd_reg(g)` (30 frames after the last match / the last player
out, 60 after the timer's end): type 2 bucket 0, corners from the
default 0x0609E418, gouraud -1; +0x46 = 0; the cursors: input off,
duration 20, parked off-screen (`(2, 4, 0)`, `(2, 6, 0x14)`, `(2, 7)`);
Timer(0, 5) stop; BonusMiss(0, 2), (1, 2) killed; **AutoColMixSet_reg(0x10,
0x32, -1, 0)**: NBG2 back to opaque over 50 frames (the HELP / BACK
boxes show again); `DbgPrint(3, 9 + i, 0x060545C4)` for rows 9..23: 34
cells of char 3 from column 3 (the totals' dark panel, x 24..295, y
72..191); `sub_0604E9B2`: +0x44 = +0x48 = +0x4A = 0, **+0x4C = undo * 100
+ help * 100 + points** (P1), +0x4E = 0 / +0x50 the same for P2, +0x52 = 0.

BonusTotal's frame: +0x46 += 1; nothing until it passes 0x32. Then the
handler 0x06068E80[+0x44] = `sub_0604EA20` (+0x44 stays 0), then the
labels: PLAYER (16-colour 20, 80x24) at (72, 84), "1" (18) at (120, 84),
PLAYER at (232, 84), "2" (19) at (280, 84) -- both columns whatever the
player count -- HELP (1) at (160, 109), BACK (0) at (160, 132), SCORE
(23) at (160, 155), TOTAL (24) at (160, 182); all with hot spots,
CMDCOLR bank | 0x1000.

`sub_0604EA20` (c = +0x48, incremented first; the text through
`sub_0602890E` with the font 0x06068DE8 -- '+' = definition 21, '0'..'9'
= 8..17, 16x24 glyphs, advance 16; numbers by `sub_06028886(n, v,
buf)`, n characters space-padded):

| c | P1 (P2 at x + 160) |
|---|---|
| >= 60 | `"+" + fmt(1, help)` at (96, 110) |
| == 60 | HelpBox(0, 3, help) (its own SFX 0xB); **SFX 0xD** if help (either player) != 0 |
| >= 150 | `fmt(4, help * 100)` at (64, 110) -- formatted over the '+', so no sign |
| == 150 | SFX 8 if help != 0 |
| >= 90 | `"+" + fmt(1, undo)` at (96, 133); == 90: BackBox(0, 3, undo), SFX 0xD if undo != 0 |
| >= 180 | `fmt(4, undo * 100)` at (64, 133); == 180: SFX 8 if undo != 0 |
| >= 120 | `fmt(4, points)` at (64, 156); == 120: SFX 8 if points != 0 |
| >= 210 | `fmt(4, shown +0x4A)` at (64, 183); == 210: SFX 8 if the total != 0; each frame shown < total: **shown += 10, SFX 7, Score(0, 2, 10)** |

When +0x52 == 0 and both players' shown == total: +0x52 = 1,
`WaitExec(300, sub_06033270)` -- 300 frames later the fade to black (both
colour offsets to -31 over 0x28 frames, the music fade) and the map
(`docs/map.md`). A total of 0 ends at once.

## 8. The port

- `src/bonus.c`: the deal, the pick test, the resolve and the states; the
  events (SFX 0x13, the end with its cause).
- `platform/lp_scene_classic.c`: `BonusStart` at the clear's t = 58 (T0+149)
  instead of `ScrollStart`; `BonusFrame` runs the game, the instruction
  board's 180 frames, the WaitEveExec to `BonusTotalsStart`, the totals'
  clock (`BonusTotalsFrame`) and the 300-frame wait to `ExitStart`.
  `BonusCompose` draws into the board image (the cards under the title,
  plate, miss count and totals); the HUD keeps the score row and the
  timer's cells, the boxes come back with the totals (seen in the probe:
  the bonus game shows P1 / TOP and the TIME panel, no boxes; the totals
  show the boxes).
- The picture is CG_BNS's own (the pipeline's picture 21, palette
  +0x19F60) with tint entry 4 (`docs/stage_clear.md`); the sprites' 53
  colours occupy the tile region of the palette (the tiles are gone).
- Deviations (`docs/assets.md` 1, 8, 11): the crop clips the rightmost
  cards' shadows and one column of the leftmost card, MISS moves from
  x = 12 to 2; the colour-calc ramps are dissolves; the gouraud (the
  title's rainbow through table 4, the face-up card's P1 tint through
  table 0: the registration's +0x3C) is baked into the sprites by
  tools/sh_bonus.py, its shaded colours quantised into the tile region's
  spare slots (2026-09-13); the title's glow sprites are not drawn. The totals' char 3 panel is the half blend
  with black measured on the select screen (docs/select.md), the
  instruction board's blank cells the boards' dark-blue blend.

## Open

- The gouraud tables are the game scene's ColorGour descriptors
  0x060671DC (docs/gfx_engine.md), baked in since 2026-09-13; VDP1's
  per-row interpolation is assumed linear down both edges and across.
- `sub_06032D34`'s SFCCMD write for NBG2 at "go" and which layer the
  score row's cells live on (they stay visible while NBG2 is faded) were
  not traced; the port follows the probe's shots.
- Where the cursor's slide home is issued after the instruction board
  (the probe shows it at (120, 108) once the plate leaves).
