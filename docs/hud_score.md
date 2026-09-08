# The score HUD: Score, TopScore, ScoreEffect

Read from the listing (`build/a00.lst`; Ghidra loses the r7 argument and
the `sub_06052444` copies in these routines) with the definitions and
glyphs checked on the disc (`tools/sh_sprites.py`). Conventions of
`docs/disasm.md`; task records `docs/eve.md`; draw requests
`docs/present.md`; the VDP2 text writer `docs/gfx_engine.md` section 6.

## Overview

- The score line is **not sprites**: Score and TopScore write 8x8 cells
  into NBG2's pattern-name table through `sub_06028978(col, row, str,
  font, 0x02320000)` (row 2 = pixel y 16, col*8 = pixel x; NBG2 scroll is
  0 in the game, `sub_06026988`). Nothing is redrawn while the value is
  unchanged; the cells persist. Layout (columns of 8 px):
  `P1` at col 1, P1's six digits at cols 4..9, `TOP` at col 15, its six
  digits at cols 19..24, `P2` at col 30, its digits at cols 33..38.
- `sub_06028886(6, value, buf)` formats six characters, **space-padded**
  (powers of ten at 0x060728F0): 0 -> `"     0"`, 1200 -> `"  1200"`.
  Every character of the string is a cell: the glyph of `c` is GKEEP word
  `font.off/4 + (c - 0x10)` `| 0x20000002`, so spaces are the font's blank
  cell, not skipped. Fonts 1 (P1), 2 (P2) and 0 (TOP) are the three
  128x56 cell fonts (definitions 18..20 of 0x0606F890: GKEEP offsets
  0x48, 0x208, 0x3C8).
- The only sprite part is ScoreEffect: 16x8 pre-rendered number sprites
  (`10`..`90`, `100`..`900`, `x2`..`x9`, one set per player) floating up
  from a removed tile for 60 frames.
- `0x060A0D94` (u8) is the active-player mask (bit 0 = P1, bit 1 = P2;
  1 at boot `sub_06021CE4`, changed by PlCurPortChange `sub_0604FEE8`).
  A player whose bit is clear has the label and digits blanked.
- Mode 0x0609E5A8 (0 Classic, 1 Greatwall, 2 Beijing, 3 Qingdao); free
  mode 0x0609E5B0 != 0; GameMain record pointer 0x0609E530 (`docs/game.md`).

## Score (task 0x06035618, work 0x1C, pool 0x0609E544)

Registration `Score_reg sub_06035584(player)`: returns 3 without
registering in Qingdao (mode 3; the caller stores that 3 into
GameMain+0x40/+0x44, harmless because the API checks the mode first).
Called twice from `sub_06032A40` (0x06032B64/0x06032B70) for players 0 and
1, results in GameMain+0x40/+0x44 -- only on the stage-game path. In the
free mode `sub_06032A40` branches at 0x06032A70 to LeftPai_reg instead, so
**no Score/TopScore task exists in the free mode of any mode**, and
GameMain+0x40..+0x48 stay 0 (zeroed by `sub_06032494`).

| Offset | Type | Meaning |
|---|---|---|
| +0x0E | u16 | player 0/1 |
| +0x10 | s32 | the score (the real value) |
| +0x14 | s32 | the value last written to NBG2; -1 at registration so the first frame draws |
| +0x18 | u8 | redraw request; 1 at registration |

API `sub_060356F8(player, op, v)` (41 callers): returns 0 immediately when
`mode != 2 && (free || mode == 3)`, i.e. it works in Classic/Greatwall/
Beijing stage games and in Beijing's free mode, never in Qingdao; then
returns 0 if the record pointer is 0 (the free mode). op 0 get; 1 `+0x10 =
v`; 2 `+0x10 += v`, clamped to 0 when negative; 3 `+0x18 = 1` (a forced
rewrite, no visual flash -- PlCurPortChange uses it in Beijing after the
player mask changes so the labels appear/vanish). Always returns +0x10.

Per frame (there is **no chase**: the display jumps to the value):

```
if (+0x14 != +0x10) +0x18 = 1
if (+0x18 == 0) return
+0x14 = +0x10; +0x18 = 0
m = *0x060A0D94
if (player == 0)
    if (m & 1): text(1, 2, "P1", font 1); fmt6(+0x10, buf); text(4, 2, buf, font 1)
    else:       text(1, 2, "         ", font 1)          ; 9 spaces: cols 1..9
else
    if (m & 2): text(30, 2, "P2", font 2); fmt6(+0x10, buf); text(33, 2, buf, font 2)
    else:       text(30, 2, "         ", font 2)         ; cols 30..38
```

Draw list (NBG2 cells, 8x8, row 2 = y 16):

| Text | col (x px) | font | Condition |
|---|---|---|---|
| `P1` (0x0605430C) | 1 (8) | 1 | player 0, mask bit 0 |
| 6 digits, space-padded | 4..9 (32..79) | 1 | player 0, mask bit 0 |
| 9 spaces (0x06054310) | 1..9 | 1 | player 0, mask bit 0 clear |
| `P2` (0x0605431C) | 30 (240) | 2 | player 1, mask bit 1 |
| 6 digits | 33..38 (264..311) | 2 | player 1, mask bit 1 |
| 9 spaces | 30..38 | 2 | player 1, mask bit 1 clear |

Who sets it: the mode tasks at stage start (`sub_0603EE34` etc.: op 1
with the work area's +0x9AC8/+0x9ACC, restored from 0x060A24B4/BC by
`sub_0603376E` on entry), matches (op 2 with points*100 in Classic/
Greatwall, points*10 for a Beijing pair, `chain*k*((points+1)>>1)*300` for
a Beijing collision `sub_06049764`), undo (`sub_06040AF4` op 1 from the
snapshot's +0x120/+0x124), and the game-over path (`sub_0603360C`, op 0).

Per mode: Classic/Greatwall stage game: as above. Beijing: the same, and
the API also answers in the free mode -- but with no task registered
there it returns 0, so Beijing's free mode shows and keeps no score.
Qingdao: no task, API returns 0; `sub_06039324` instead writes the static
labels `P1` (col 16, font 1), `VS` (0x06054414, col 19, font 0), `P2`
(col 22, font 2) on row 2 at HUD setup. Free mode (all modes): nothing.

## TopScore (task 0x06035814, work 0x18)

Registration `TopScore_reg sub_06035774()` (0x06032B78, result in
GameMain+0x48): returns at once in Qingdao; otherwise +0x10 = 0, +0x14 =
-1 and writes `TOP` (0x0605432C) once at **col 15 (x 120), row 2, font 0**
-- the label is never rewritten, the task only maintains the digits.

| Offset | Type | Meaning |
|---|---|---|
| +0x10 | s32 | the top score |
| +0x14 | s32 | the value last written; -1 initially |

API `sub_060358A4(op, v)` (same mode/free guard as Score, then
GameMain+0x48 == 0 -> 0): op 1 `+0x10 = v`; anything else get. Returns +0x10.

Per frame:

```
if (mask & 1) { s = Score[P1]->+0x10; if (s >= +0x10) +0x10 = s }   ; reads the record, not the API
if (mask & 2) { s = Score[P2]->+0x10; if (s >= +0x10) +0x10 = s }
if (+0x10 == +0x14) return
+0x14 = +0x10; fmt6(+0x10, buf); text(19, 2, buf, font 0)          ; cols 19..24 = x 152..199
```

So the top follows either player's score the same frame it passes it
(`>=`, so equal scores also refresh). Source of the initial value: the
mode task's registration (`sub_0603EBC4` +0x9AD0, Greatwall/Beijing the
same) reads `*(u32 *)(0x060A0DA4 + mode*0x3C)` = the first entry of the
mode's 5-entry ranking table (12 bytes each: +0 u32 score, +8 s16
stage+1, +10 u8 player / 0xFF, read by RankNaming `sub_0602DC8C`), and
the stage-start code calls op 1 with it (Classic `sub_0603EE34` 0x0603F220/2E8/36A, Greatwall `sub_06041D28`, Beijing `sub_06044F5E`);
`sub_0603376E` re-applies the carried value 0x060A24C4 (set from the same
table by `sub_06032494` when 0x0609E59D is set, and saved by
`sub_060336F8` at stage end). The table itself is updated only at game
over: `sub_0603360C` (from 0x06033374 in `sub_0603336E`, the game-over branch of the next-scene routine) builds
{score = Score op 0, 0, stage+1, player} per active player and
`sub_0602E5EA(entry, mode)` insertion-sorts it into the five (descending,
`>=` keeps the older entry ahead), writing the table back. Between
stages the top therefore only ever grows by the chase above.

## ScoreEffect (registration `sub_0603805C`, task 0x06038200, work 0x58)

Signature (r4..r7 + one stack word): `ScoreEffect_reg(player, points,
mul1, mul2, xy)` -- `xy` points at two s32 16.16 (the tile's draw point:
the drawer's work+0x24). Ghidra shows only four arguments. Callers:

| Caller | Args | Condition |
|---|---|---|
| Classic drawer `sub_0603F962` 0x0603FC28 | (0, rec.points*100, 0, 0, work+0x24) | tile counter went < 0 (removed), not the free mode, points != 0 |
| Greatwall `sub_06042A58` 0x06042D08 | (player, rec.points*100, 0, 0, work+0x24) | same |
| Beijing `sub_06045EDC` 0x06046232 | (player, rec+0xC * 10, rec+0xD, rec+0xE, work+0x24) | removed tile, **also in the free mode**; rec = +0x458 + (face-1)*16 |

It is spawned right after PaiDelEffect for the same tile, so the number
rises from the burst. In Beijing `sub_06049764` stores per chained tile
+0xC = ((points+1)>>1)*30 (30 or 60), +0xD = chain k (or |slide cells| when
>= 2), +0xE = k when the slide was >= 2 cells, else 0; a plain pair leaves
+0xC = the kind's points (1/3), +0xD/+0xE = 0.

| Offset | Type | Meaning |
|---|---|---|
| +0x10..+0x3F | req | one draw request: type 2 (distorted), bucket 0, CMDCTRL 0, CMDPMOD 0, gouraud -1; CMDCOLR = `(def[base].bank << 4) | 0x1000` = **0x10C0** (bank 0xC for every set) |
| +0x40 | u8 | big = points >= 100 |
| +0x42 | s16 | definition index of the value sprite (below) |
| +0x44/+0x46 | s16 | mul1, mul2 |
| +0x48/+0x4A | s16 | definition indices of the multiplier sprites: mul + 0x3F (P1) / + 0x59 (P2) |
| +0x4C/+0x50 | s32 | x, y 16.16, copied from `xy` |
| +0x54 | s16 | frame counter, 0 |

Value sprite (`sub_06052168` is r1/r0, signed): not big -> `points/10 +
0x2E` (P1) / `+ 0x48` (P2); big -> `points/100 + 0x37` / `+ 0x51`.
Sprite id = definition + 0x1D. The CG_GAME 16-colour definitions (all
16x8, `sh_game_def`):

| Definitions (sprite ids) | Glyphs | hx, hy |
|---|---|---|
| 0x2F..0x37 (0x4C..0x54) | P1 `10`,`20`..`90` (right-aligned, 2 digits) | -11, -3 |
| 0x38..0x40 (0x55..0x5D) | P1 `100`..`900` | -8, -3 |
| 0x41..0x48 (0x5E..0x65) | P1 `x2`..`x9` | -4, -3 |
| 0x49..0x51 (0x66..0x6E) | P2 `10`..`90` (P2 palette) | -11, -3 |
| 0x52..0x5A (0x6F..0x77) | P2 `100`..`900` | -8, -3 |
| 0x5B..0x62 (0x78..0x7F) | P2 `x2`..`x9` | -4, -3 |

So Classic/Greatwall show `100` or `300`; Beijing pairs `10`/`30`, a
collision `300`/`600` followed by `xk` (and a second `xk` for slides of
two or more cells). Values outside 10..90 / 100..900 index past the sets
(none occur in the callers).

Per frame (task 0x06038200; `def` = 0x060690C4 + index*16):

```
+0x54 = (+0x54 + 1) & 0x7FFF
+0x50 -= 0x4000                                  ; y -= 0.25 px, before the first draw
submit(+0x42):                                   ; req.id = idx + 0x1D
    v0 = (hx, hy)  v1 = (hx+w-1, hy)  v2 = (hx+w-1, hy+h-1)  v3 = (hx, hy+h-1)
    req.x/y = +0x4C/+0x50 (8-byte copy, sub_06052444); sub_06026108(req)
if (+0x44 >= 2): req.x += (big ? 12 : 9) << 16; submit(+0x48)
if (+0x46 >= 2): req.x += 9 << 16;              submit(+0x4A)
if (+0x54 == 60) kill (+0x0D = 1)                ; freed after this call: 60 drawn frames
```

Draw list (all bucket 0, type 2 with the vertex quad above -- i.e. the
sprite at its natural size with its top-left at (x + hx, y + hy), 4bpp
bank 0x10C0, no flip, no gouraud; x, y = the tile's draw point, y at
frame n = y0 - n/4 px, n = 1..60):

| Sprite | x | Condition |
|---|---|---|
| value (+0x42 + 0x1D) | x0 | always |
| `xk` (+0x48 + 0x1D) | x0 + 9, or + 12 when big | mul1 >= 2 |
| `xk` (+0x4A + 0x1D) | previous + 9 | mul2 >= 2 |

Beijing draws the effect in the free mode too (the mask has no effect on
it); Classic/Greatwall skip it there. The registration zeroes +0x18..+0x3B
individually (Ghidra's list), then copies `xy` into +0x4C.

## Open

- The sprite CMDCOLR 0x10C0 vs. the definer's `bank << 4` (0xC0): the
  0x1000 selects the CG_GAME 16-colour palette set (`docs/gfx_engine.md`
  section 5, palette set +0x2BE60, 0x1000 bytes); the port must resolve
  it to the same 16 colours as the box/number sprites that use bank 0xC.
- The GKEEP font cells (definitions 18..20) hold the exact digit art;
  the writer's `| 0x20000002` (special priority, cell base +2) is per
  `docs/gfx_engine.md` and not re-verified here.
- `sub_06028886` with a value >= 1,000,000 (seven digits) overruns the
  six-cell field; not reachable in practice.
- The ranking entry bytes +4..+7 (zeroed by `sub_0603360C`) and the name
  slot marked 0xFF by `sub_0602E734` are RankNaming's; not read here.
