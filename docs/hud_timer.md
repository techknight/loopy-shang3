# The Timer family: Timer, TimerMask, TimerLamp

The stage clock of the 1P modes as three Eve tasks (pool 0x0609E544,
`docs/eve.md`), registered by GameMain's HUD step `sub_06032A40`
(0x06032B02..0x06032B26, `WaitEveExec(0x1E)` of state 0):

```
Timer_reg(gm, 0)      -> gm+0x20        sub_060340A0, body sub_060342BA, work 0x5C
TimerMask_reg(gm, 0)  (return dropped)  sub_060344E4, body sub_06034712, work 0x44
TimerLamp_reg(gm, 0)  -> gm+0x28        sub_06034754, body sub_0603480A, work 0x20
TimerLamp_reg(gm, 1)  -> gm+0x2C
```

Qingdao (mode 0x0609E5A8 == 3) registers TimerQingdao + two Timers and two
TimerMasks instead (0x06032B28) -- 2P, dropped for the port; its numbers are
noted where they differ. Read from `build/a00.lst` (Ghidra has no function
at 0x060342BA and drops the r4..r7 arguments of the helpers).

What the player sees: a fixed frame of NBG2 cells (the "TIME" panel),
under it a 145x4 dark track (TimerMask, a stretched sprite), on it a
144x3 bar (Timer, a stretched sprite) that shrinks from the right, blinks
in the last 15 seconds and beeps, and a 16x16 lamp at the panel's left
that plays a 14-frame flash when picked (the on-screen reset button).
There are no digits: the Timer never formats a number.

Shared helpers:

- `sub_06052168`: signed division, r1 / r0 -> r0 (all divisions below).
- `sub_06026E1C(def, 0x0606FD64, pal 0, 0, pn_addr, 0x02320000)`: copies
  the NBG2 definition `def` (16 bytes at 0x0606F884 + def*16: w, h, hx, hy,
  0, 0, 0, byte offset into CG_GKEEP) as a (w/8) x (h/8) rectangle of u32
  pattern-name words (GKEEP word + 2, pal 0 adds nothing) to VDP2 VRAM
  `pn_addr`, rows 0x100 bytes apart. NBG2's table starts at 0x25E18000
  with 64 cells per row, so cell (col, row) = 0x25E18000 + row*0x100 +
  col*4 and the pixel is (col*8, row*8) (NBG2 is not scrolled in the game).
  The port has these definitions as `sh_game_cell_def[56]`.
- `sub_06026108(request)`: queue a VDP1 request (`docs/present.md`).
- 0x0609E414: GameMain's frame counter (+1 per frame at 0x060328D6).
- 0x0609E58E: 1 = picture stage; GameMain +0x66: stage cleared.

## Timer (registration sub_060340A0(parent, player), body sub_060342BA)

### Work area

| Offset | Type | Meaning |
|---|---|---|
| +0x14..+0x43 | 0x30 | VDP1 request (fields below at request +0x08..+0x2C) |
| +0x1C | u16 | type 2 (distorted sprite) |
| +0x1E | u16 | bucket 6 |
| +0x20 / +0x22 | u16 | CMDCTRL 0 / CMDPMOD 0 |
| +0x24 | u16 | CMDCOLR = (bank 6 << 4) \| 0x400 = **0x460** (u16 0x06069C6C = the bank field of GARC definition 31) |
| +0x26 | s16 | character id, rewritten every frame: u16[0x0609E498] + 0x1F (= **398**; Greatwall 340 + 0x1F = 371) or -1 (skip). 0x0609E498 is the base id of the 67-definition CG_GARC chain (0x06031DCC: 367, mode 1: 340), so the bar texture is GARC definition 31 = 0x06069C64 {8, 8, -4, -4, bank 6, off 0x5F00}: an 8x8 16-colour cell stretched over the bar |
| +0x28 / +0x2C | s32 16.16 | x = 0x58 (88), y = 0xD4 (212). Qingdao: (0x20, 0xC4) P1, (0xC0, 0xC4) P2 |
| +0x30..+0x3F | 4 x (s16, s16) | vertex offsets A (0,0), B (w,0), C (w,2), D (0,2); B.x (+0x34) and C.x (+0x38) rewritten every frame, w = 0 at registration |
| +0x40 | u16 | gouraud 0xFFFF (none) |
| +0x44 | u32 | parent GameMain record |
| +0x48 | u16 | player |
| +0x4A | u16 | max = (option 0x060A0D96 + 1) * 3600 (option 0..5 -> 3600..21600 frames) |
| +0x4C | s16 | remaining frames (0 at registration) |
| +0x4E | s16 | displayed frames (0 at registration) |
| +0x50 | s16 | chase step = max / 80 (45 * (option + 1)) |
| +0x52 | u16 | rate, frames per frame (1) |
| +0x54 | u16 | bar width = 144 (0x90); Qingdao 96 (0x60) |
| +0x56 | u8 | running (0) |
| +0x58 | s16 | warning-tone countdown (0) |

Registration also paints the panel: `sub_06026E1C(0x1E, .., 0x25E19920)`,
definition 0x1E = 192x32 = 24x4 cells (GKEEP +0x630) at cell (8, 25) =
pixels (64..255, 200..231). Qingdao: definition 0x37 (144x32) at
0x25E19704 = cell (1, 23) P1 and 0x25E19754 = cell (21, 23) P2. +0x0E..+0x13
are unused.

### Per frame

```
if (0x0609E58E && parent->+0x66) return          // picture stage cleared: frozen, nothing drawn
if (rem > disp) {                                // refill sweep (80 frames from empty to full)
    disp += step; if (disp > rem) disp = rem;
} else if (running && option 0x060A0D96 != 5) {  // option 5: never counts
    rem -= rate; if (rem < 0) rem = 0; disp = rem;
}
if (disp <= 0) return                            // empty: no bar, no tone
w = (barw * disp - 1) / max                      // 0..143; full bar = 144 px, 1 frame = 1 px
B.x = C.x = w
char = (rem >= 900 || (0x0609E414 & 4)) ? base + 0x1F : -1   // below 900: 4 frames on, 4 off
sub_06026108(request)                            // bucket 6, pixels x..x+w, y..y+2 (inclusive)
if (!running || rem > 900) return
tone -= rate
if (tone > 0) return
tone = 100 - (900 - rem) / 17                    // 100 frames at 900 .. 48 at 0
sub_060AB910(7, (900 - rem) * 3)                 // driver command 07: seq 7, x = 0..2700
```

The blink and the tone use the remaining value, the bar length the
displayed one. `sub_060AB910` is the sound driver's `07 00 seq .. x`
command (`docs/audio_engine.md` lists it as caller-less: this tail-jump at
0x06034410 is the caller); the first beep is on the first running frame
with rem <= 900 (+0x58 starts at 0 and is never reset by the API).

### API `sub_0603443A(player, op, v)` (22 callers)

Record = GameMain(0x0609E530)+0x20 (Qingdao: +0x24 -> TimerQingdao's
+0x18/+0x1C by player). Returns 0 before doing anything when there is no
record or in the free mode (0x0609E5B0 != 0); otherwise applies the op and
returns rem (s16):

| op | effect |
|---|---|
| 0 | none (get) |
| 1 | rate = v |
| 2 | rem = max (disp is left alone, so the bar sweeps up over 80 frames) |
| 3 | rem += v, clamped to max (no clamp at 0) |
| 4 / 5 | running = 1 / 0 |

Use by the 1P mode tasks (Classic 0x0603EE34, Greatwall, Beijing, same
pattern): stage start `op 1 (rate = work+0x9AF2: 1, +1 per continue)`,
`op 2`, `op 5`; GameMain's go step `sub_06032D34` (`WaitEveExec(0x32)`)
`op 2` again then +0x6F = 1; the mode task `op 4` once the deal is done
and the cursors are live (Classic 0x0603EF22 / 0x0603EF3E, after +0x6F 1 -> 2); `op 5` while a tile
animates, a board is open or the stage ends; `op 3 v = bonus * 10` per
match (bonus 12/24/48, `docs/game.md`); `op 0` polled each frame: 0 ->
time up = mode state 3 for 300 frames, `op 5`, Message 2, BGM 0x17, then
the continue / game-over flow. The Timer itself does nothing at 0 beyond
drawing no bar.

### Draw list

| sprite | x, y | bucket | flags | condition |
|---|---|---|---|---|
| char 398 (GARC def 31, 8x8, Greatwall 371), distorted to (w+1) x 3, CMDCOLR 0x460, gouraud none | 88, 212 (vertices (0,0) (w,0) (w,2) (0,2)) | 6 | ctrl 0, pmod 0 | disp > 0 and (rem >= 900 or frame & 4) and not (picture stage and cleared) |
| NBG2 cells: def 0x1E, 24x4 cells | cell (8, 25) = px (64, 200) | -- | -- | once, at registration (and by TimerLamp op 2) |

## TimerMask (registration sub_060344E4(parent, player), body sub_06034712)

The track behind the bar. Work: +0x10..+0x3F the request, +0x40 parent.

| Request field | Value |
|---|---|
| +0x18 type / +0x1A bucket | 2 (distorted) / **7** |
| +0x1C ctrl / +0x1E pmod | 0 / 0 |
| +0x20 CMDCOLR | **0x2210** (written last, all modes) |
| +0x22 char | **0x41** = 0x1D + 36: the 16-colour chain's definition 36, an 8x8 cell (`sh_game_def[65]` = {8, 8, -4, -4}) |
| +0x24 / +0x28 x, y | 0x58, 0xD4 = (88, 212); Qingdao (0x20, 0xC4) P1 / (0xC0, 0xC4) P2 |
| +0x2C.. vertices | (0,0) (144,0) (144,3) (0,3) -> pixels 88..232 x 212..215; Qingdao width 96 |
| +0x3C gouraud | 0xFFFF |

Per frame: `if (0x0609E58E && parent->+0x66) return; sub_06026108(work+0x10)`.
Nothing animates; the registration's return value is discarded by
`sub_06032A40`, so nothing addresses this task afterwards.

| sprite | x, y | bucket | flags | condition |
|---|---|---|---|---|
| char 65 distorted to 145 x 4, CMDCOLR 0x2210 | 88, 212 | 7 (bottom-most) | ctrl 0, pmod 0 | not (picture stage and cleared) |

## TimerLamp (registration sub_06034754(parent, player), body sub_0603480A)

The 16x16 lamp at the panel's left (P1) or right (P2), drawn as NBG2 cells,
not sprites, by a {id, frames} sequence (`sub_060293CC` init /
`sub_060293DA` step, the player of `docs/game.md`'s PaiDelEffect).

| Offset | Type | Meaning |
|---|---|---|
| +0x10 | s16 | sequence counter: 0x7FFF after init, 0 on an entry's first frame, -1 = finished |
| +0x12 | s16 | sequence index |
| +0x14 | u32 | sequence table = 0x0607229C |
| +0x18 | u32 | parent GameMain |
| +0x1C | s16 | player, or -1 when that pad is not active (0x060A0D94 bit 1 << player): the task then does nothing |
| +0x1E | u8 | restart request (0) |
| +0x1F | u8 | enabled (1) |

Sequence 0x0607229C (s16 pairs): {0x1F,2} {0x20,2} {0x21,2} {0x22,2}
{0x23,2} {0x24,3} {0x1F,1} {0x1F,0 = end}: an entry shows for `frames`
frames, so the flash is 14 frames and ends on 0x1F, the idle lamp. The
cells are definitions 0x1F..0x24 (P1) / 0x25..0x2A (P2), each 16x16 = 2x2
cells, GKEEP +0x7B0 + 0x10*n / +0x810 + 0x10*n.

```
if (player < 0 || !enabled) return
if (restart) { restart = 0; counter = 0x7FFF; index = 0 }
if (counter == -1) return
id = step()          // counter 0x7FFF -> 0 (first frame); entry ends when frames == counter + 1
if (counter != 0) return                       // cells written only on an entry's first frame
P1: sub_06026E1C(id,     .., 0x25E19B2C)       // cell (11, 27) = px (88..103, 216..231)
P2: sub_06026E1C(id + 6, .., 0x25E19B6C)       // cell (27, 27) = px (216..231, 216..231)
```

Both cell blocks lie inside the panel rectangle of definition 0x1E, which
is why op 2 below repaints the panel to erase them.

### API `sub_060348BC(player, op)` (11 callers; `docs/game.md` calls it TimerMask, it addresses the TimerLamp)

Record = the scene main (0x0609E52C+4 = GameMain) +0x28 / +0x2C by player.
Returns 0 at once when there is no record or in the free mode.

| op | effect | return |
|---|---|---|
| 0 | cursor over the lamp: input = 0x0609E4A4 + player*0x1C (`docs/cursor.md`), cx = (x / 8) >> 16, cy = (y / 8) >> 16 (16.16 -> cell); P1: 11 <= cx <= 12 and 27 <= cy <= 28; P2: 27 <= cx <= 28 and same rows. When over: SFX 0xB (`sub_06022078`) | 1 / 0 |
| 1 | restart = 1 (the flash plays from the next frame) | op |
| 2 | enabled = 0, then `sub_06026E1C(0x1E, .., 0x25E19920)` repaints the panel (lamp erased) | op |
| 3 | `sub_0604FFEC(2, 6, -6)` (slide duration -6, both cursors) then `sub_0604FFEC(player, 3, x, y)` slide to (0x5F, 0xE4) P1 / (0xE0, 0xE4) P2, SFX 0x32 | op |

Callers: the pick handlers (Classic 0x06040D5C, Greatwall 0x06043B0C,
Beijing 0x06048708, Qingdao 0x0604D400): a pick with the cursor over the
lamp -> `op 1`, `sub_060330BE` (ResetBoard_reg: the retry board), mode
state 4, Timer `op 5`, both cursors' pick flags cleared. The debug
auto-play (0x0609E599) uses `op 3` to walk the cursor onto it. The
board-reset routine (all.c 25181) issues `op 2` for both lamps, Timer
`op 2` and `op 5`.

| cells | position | condition |
|---|---|---|
| def id (P1) / id + 6 (P2), 2x2 cells | cell (11, 27) / (27, 27) | first frame of each sequence entry, pad active, enabled |

## Free mode (0x0609E5B0 == 1)

`sub_06032A40` tests 0x0609E5B0 at 0x06032A66 and jumps to loc_06032BB4:
no Timer, TimerMask, TimerLamp (nor HelpBox/BackBox/Score/TopScore --
LeftPai instead, Beijing keeps BeijingFrame + two Scores); the panel
cells of definition 0x1E are never painted. Both APIs return 0 before
applying any op, so the mode tasks' `op 1/2/4/5` calls are no-ops and
their `op 0` polls read 0 (the free-mode branch of each mode task must not
treat that as time-up).

## Open

- `sub_060AB910(7, x)`: what driver command 07 does with seq 7 and x
  (`docs/audio_engine.md` calls it a tempo/pan class) -- the beep's actual
  sound and pitch law need a driver read or an emulator capture.
- CMDCOLR 0x2210 of the mask against the 16-colour bank convention
  (bank << 4 | 0x400 elsewhere): which CRAM entries the 8x8 cell 65 maps
  to, i.e. the track's colour; and the palette entries of GARC bank 6 for
  the bar (CG_GAME palette set +0x2BE60). Capture both from CRAM.
- Which bucket maps to which VDP2 sprite priority group (bucket 7 is
  emitted first; `docs/present.md` Open).
- Greatwall: 0x0609E498 = 340 is "next free after tile sheet B"; confirm
  GARC (67 definitions) is the chain loaded there so definition 31 is
  the same bar cell.
- Qingdao's GameMain +0x28/+0x2C: `sub_06032A40` discards both
  TimerMask_reg returns; what TimerQingdao_reg stores there (2P, dropped).
- Whether NBG2 has a non-zero scroll in the game scene (assumed 0: the
  op 0 cell test uses screen pixels / 8 and matches the cell addresses).
