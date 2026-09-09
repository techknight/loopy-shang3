# The player cursor (PlCur)

The two on-screen cursors of the game scene: the Eve task `PlCur`
(0x0604F308, work 0x74 bytes, pool 0x0609E538), its command API
`sub_0604FFEC`, and the per-player input struct the mode tasks read.
Read from the listing (`build/a00.lst`, the task bodies are bare labels)
and Ghidra (`build/decomp/all.c`). Conventions of `docs/disasm.md`; the
pad hold counters are `docs/input.md` (0 = pressed this frame, n = held,
negative = released).

Summary: the cursor is a **free pixel position in 16.16 fixed point**,
moved every frame a direction counter is >= 0 (no initial delay, no
repeat rate) by 2 px/frame (3/4/6 with R/L/L+R), or by the raw mouse
delta / 3. It is **not a VDP1 sprite**: it is drawn by scrolling VDP2
NBG0 (player 1) / NBG1 (player 2) and clipping them with VDP2 window
0 / 1 to the cursor's box. A pick is a handshake through the input
struct: the mode task detects the press and sets `+0x14`; PlCur plays
the click animation and counts `+0x10`; the mode clears `+0x14`.

## Registration and the Player scope

- `sub_06032494` (GameMain's registration) calls **`sub_0604F0A8`**, the
  only creator. It allocates a 0x228-byte record from the *main* pool
  through `sub_060291A0(&0x0609E538, 0x228, Player)` (EveScopeEntry: the
  record's body from +0x10 becomes the arena of pool 0x0609E538, whose
  descriptor is set to {record, record+0x10, record+0x228}); prints
  `EveScopeEntryOver! Player` on failure. Then:
  - `sub_060AA610(0, 0, 4, 4, 0,0,0,0)` and `(1, 0, 8, 8, 0,0,0,0)`: VDP2
    window 0 on screen 4 and window 1 on screen 8, empty (see Drawing).
  - for both input structs: `+0x10 = 0`, `+0x13 = 1`, `+0x14 = 0`,
    `+0x15 = 0`, `+0x16 = 0` (0x0609E4B4.. and 0x0609E4D0..).
  - `sub_0604F24C(0)` -> stored at scope+0x210, `sub_0604F24C(1)` -> +0x214.
  - `sub_0604FFEC(2, 6, -22)`: slide duration -22 frames for both;
    `sub_0604FFEC(2, 4, 0)`: input disabled for both.
- **Player** (0x0604F1C8, the scope task, runs from the main pool): with
  the debug flag 0x0609E599 set, Y held (0x060A0D3A >= 0) with A, B, C
  released and Left pressed this frame (0x060A0D28 == 0) cycles the
  cursor style `0x060A0D9F = (0x060A0D9F + 1) % 3` and issues
  `sub_0604FFEC(2, 5, style)`. Then `sub_06029140(&0x0609E538)`
  (EveExecKill) runs the pool: **both PlCur run inside Player, at
  Player's position in the main pool order** (see Open).
- **`sub_0604F24C(player)`** (PlCur_reg): `sub_060291E8(&0x0609E538, 0x74,
  PlCur)`; `+0x46 = player`, `+0x44 = 0`, `+0x48 = 0x060A0D26 +
  player*0x1A` (hold counters), `+0x4C = 0x0609E4A4 + player*0x1C` (input
  struct), `+0x50 = 0`; then `sub_0604FB08` (idle init) and `sub_0604FA56`
  (off-screen start, state 0).

## The input struct (0x0609E4A4 player 1, 0x0609E4C0 player 2; 0x1C bytes)

| Offset | Type | Meaning |
|---|---|---|
| +0x00 | s32 16.16 | cursor x (PlCur writes it at the end of every run, 0x0604FA32) |
| +0x04 | s32 16.16 | cursor y |
| +0x08 | s32 16.16 | dx this frame (PlCur writes; pad or mouse) |
| +0x0C | s32 16.16 | dy |
| +0x10 | s16 | pick counter: -1 none, 0 = the pick frame, n = frames since (see States) |
| +0x12 | u8 | device kind 0 pad / 1 mouse / 0xFF none (`docs/input.md`) |
| +0x13 | u8 | active: 1 = visible, reads the pad, can pick (init 1; 0 hides the cursor and blocks picks: 0x0604F51C, 0x0604F870, 0x0604FC38) |
| +0x14 | u8 | pick in progress, owned by the mode task: while set PlCur does not apply the velocity (0x0604F61A) and, in state 1, watches the pick button (0x0604FBFA) |
| +0x15 | u8 | input enabled (cmd 4): 0 skips movement entirely (0x0604F50C) |
| +0x16 | u8 | sliding to +0x5C/+0x60 (set by cmd 0/3/7/8, cleared on arrival 0x0604F472) |
| +0x17..+0x1B | | not referenced |

`sub_06023AA4(player)` tests `+0x12 != 0xFF` (player 2 = both).

## The work area (offsets from the record)

| Offset | Type | Meaning |
|---|---|---|
| +0x0E..+0x21 | | not referenced |
| +0x22 | u16 | animation frame (source column of the cursor graphic) |
| +0x24 | s32 16.16 | x |
| +0x28 | s32 16.16 | y |
| +0x2C | s16 | hotspot x (box left relative to x); negated for player 2 (0x0604FB70) |
| +0x2E | s16 | hotspot y |
| +0x30..+0x3F | | not referenced |
| +0x40 | u32 | state 0..3 (jump table 0x06068E90: 0x0604FABE, 0x0604FBA0, 0x0604FC8E, 0x0604FE16) |
| +0x44 | s16 | state frame counter |
| +0x46 | s16 | player 0/1 |
| +0x48 | ptr | hold counters 0x060A0D26 + player*0x1A |
| +0x4C | ptr | input struct |
| +0x50 | u8 | re-init request (cmd 5): next run calls sub_0604FB08 (0x0604F342) |
| +0x51 | u8 | clamp the box to the screen (set when a slide ends on-screen 0x0604F49C; cleared by init and cmd 7) |
| +0x52 | u8 | bounds enable (cmd 9) |
| +0x54/+0x56/+0x58/+0x5A | s16 | bounds xmin, ymin, xmax, ymax (cmd 10; applied 0x0604F644..0x0604F69A) |
| +0x5C/+0x60 | s32 16.16 | slide target x, y |
| +0x64 | s16 | slide duration in frames, sign = easing direction (cmd 6; -22 from sub_0604F0A8) |
| +0x66/+0x68 | s16 | slide start x, y |
| +0x6A/+0x6C | s16 | slide delta x, y |
| +0x6E | s16 | slide steps = abs(+0x64) |
| +0x70 | s16 | slide frames remaining |
| +0x72 | u8 | 1 = x is the major (eased) axis (abs dy <= abs dx) |
| +0x73 | u8 | 1 = +0x64 >= 0 (ease-in), 0 (ease-out) |

## One run of PlCur (0x0604F308)

1. Call the state handler (`+0x40`) with the record.
2. If `+0x50`: clear it, `sub_0604FB08` (re-init to state 1).
3. If `input+0x16` (sliding): `+0x70 -= 1`; factor f from the cosine
   table (`sub_06010CB4(a)` = `0x06010CD4[(a>>8)+0x4000 & 0xFFFE] * 4`,
   0x1000000 = full turn, so f is 0..0x10000): `+0x73 == 0`: f =
   cos(90deg * remaining/steps) (fast start); else f = 1 - sin(...)
   (slow start) (0x0604F37A / 0x0604F3A8). The major axis moves
   `start + delta * f`, the minor axis linearly `delta * (steps -
   remaining) / steps` (0x0604F3CA..0x0604F444; `sub_06052168` = signed
   divide). When x and y equal the target: `input+0x16 = 0`,
   `0x060A0D8E[p] = 0x060A0D90[p] = 1`, and `+0x51 = 1` if the target is
   on-screen (`sub_0604FEC6`: 0..320 x 0..240) (0x0604F446). If the
   target is off-screen but the current position is on-screen the two
   flags are set without ending the slide (0x0604F4A6).
4. Else, if state != 0 and `input+0x15`: if `input+0x13`, compute the
   velocity (below) into `input+0x08/+0x0C`; then if `input+0x14 == 0`:
   `+0x24 += input+0x08`, `+0x28 += input+0x0C` (0x0604F61A).
5. If `+0x52`: clamp x to [+0x54, +0x58], y to [+0x56, +0x5A]
   (integer part compared, whole value replaced).
6. Draw (below), then `input+0x00/+0x04 = +0x24/+0x28`.

### The velocity (0x0604F51C..0x0604F5E0)

Pad (`input+0x12 == 0`): step = 6 if R and L are both held (counters
0x10 and 0x18 of the block >= 0), else 4 if L held, else 3 if R held,
else **2** (0x0604F536..0x0604F56E). `dx = (Right >= 0 ? +step : 0) +
(Left >= 0 ? -step : 0)`, `dy = (Down >= 0 ? +step : 0) + (Up >= 0 ?
-step : 0)`; both stored << 16. So a held direction moves the cursor
every frame from the press frame on: **no initial delay, no repeat
rate, 2 px per frame** (120 px/s at 60 Hz). Opposite directions cancel.

Mouse (`input+0x12 != 0`, 0x0604F5E6): `dx = 0x060A2348[player].x / 3`,
`dy = 0x060A2348[player].y / 3` (s16 pair, 4 bytes per player; filled
once a frame by the hold-counter routines `sub_0602374C` /
`sub_0602394C` at 0x060237F2 from the parser's last delta
0x060A235C/0x060A235E, `docs/input.md`). The direction counters are not
read at all for a mouse, so the mouse-to-d-pad conversion of
`docs/input.md` only matters for menus; the cursor itself moves freely
by delta/3 pixels, no snapping.

## Drawing (0x0604F69C..0x0604FA30)

Style `0x0609E5A1` (0 game, 1, 2 = magic-wand; set by cmd 5 from
0x060A0D9F). Box size (w-1, h-1) and graphic source (sx, sy):

| Style | box | sx | sy |
|---|---|---|---|
| 0 | 32 x 24 | frame*32 | 0, or 0x18 when both ports are connected (0x060A0D94 == 3) |
| 1 | 24 x 24 | frame*24 | 0x30 |
| 2 | 32 x 24 | frame*32 | 0x48 |

Player 2 adds 0x60 to sy (0x0604F9D0). Hotspot: `sub_0604FB08` copies
the 4 bytes at `0x0606F364 + 16*idx + 4` into +0x2C/+0x2E with `idx =
0x06068E88[style]` (0, 0x16, 0x2C) or `0x06068E8A[style]` (0x16, 0x2C,
0x42) when both ports are connected; every entry read holds (-2, -2)
(the 16-byte entries {0x20, 0x18, -2, -2, 0, 0, 0, n*0x300} look like
sprite definitions -- inferred). Box left = x + hotspot (player 1) or
x + hotspot - w (player 2: the box extends to the left, 0x0604F778);
top = y + hotspot y.

With `+0x51`: x is clamped so the box stays in 0..319, y so it stays in
0x18..0xF3 (0x0604F780..0x0604F7F4). The window is hidden (rect
0,0,0,0) when the box is entirely off-screen (left+w < 0, left > 319,
top+h < 0x18, top > 0xEF) or `input+0x13 == 0` (0x0604F838..0x0604F87C);
otherwise it is clipped to x 0..319, y 0x18..0xEF (0x0604F88A..
0x0604F900) and set with `sub_060AA610(win, 0, mask, mask, x0, y0, x1,
y1)`: win 0 / mask 4 for player 1, win 1 / mask 8 for player 2. Then the
layer scroll is staged: `0x060A0E88 = {(sx - left) << 16, (sy - top) <<
16, 0}` (player 1) / `0x060A0E94` (player 2), so that graphic pixel
(sx, sy) lands on screen (left, top).

The screen ids: `sub_060A66EC` (SCL_MoveTo-like) writes shadow +0x70
(SCXIN0) for id 4 and +0x80 (SCXIN1) for id 8, so **id 4 = NBG0, 8 =
NBG1** (0x10 = NBG2, 0x20 = NBG3, 1/2 = the rotation parameter tables).
`sub_060218E8` publishes the five scroll triples 0x060A0E88.. through
`sub_060A66BC(id)` / `sub_060A66EC(x,y,z)` / `sub_060A66D0()` at every
V-blank-IN while `0x0609E590` is set (`docs/present.md`; 0x0609E590 = 1
in `sub_06032494`, 0 in `sub_0602B22C`). `sub_060AA610` stores the
rectangle into the WPSX/WPSY/WPEX/WPEY shadow (x doubled in 320-wide
modes) and sets the window enable/area bits for the masked screens
through 0x060AF970 (inferred: display inside the rectangle). Where the
cursor graphic sits in NBG0/NBG1 VRAM is not traced here (Open).

## States and the pick

`sub_0604FB08` (idle init): state 1, frame 0, `input+0x10 = -1`, hotspot.
`sub_0604FA56` (start): x,y = (-0x30, 0xB0) or (0x160, 0x6C) for player 1
when port 1 is / is not connected (0x060A0D94 bit 0), (0x170, 0xB0) or
(-0x20, 0x6C) for player 2 (bit 1); `+0x51 = +0x52 = 0`, state 0.

- **0** (0x0604FABE, sliding in): when x,y equal +0x5C/+0x60 ->
  `sub_0604FB08` and `sub_0604FFEC(player, 4, 1)` (enable input).
- **1** (0x0604FBA0, idle): style 0 advances the frame `(f+1) % 7` every
  8th game frame (`0x0609E5C8 & 7 == 0`); style 2 `(f+1) & 3` every 6th
  (`0x0609E5C8 % 6 == 0`); style 1 static. If `input+0x14 != 0` and the
  pick button is pressed this frame (`sub_06023BE6(player, 0) == 0`) ->
  0x0604FC38: unless `input+0x13 == 0`: state 2, counter 0, `+0x10 =
  -1`, frame 7 / 1 / 4 (style 0/1/2).
- **2** (0x0604FC8E, click): style 0: counter 0,1 (frame 7); from
  counter 2: `input+0x10 += 1` every frame (so +0x10 == 0 two frames
  after the press), frame 8; counter stops at 8. Style 1: frame `(f+1) %
  10` each frame, +0x10 counts from counter 9. Style 2: frames 5 then 6,
  +0x10 counts from counter 4, and when it reaches 0 spawns
  `WandEffect` at the cursor (0x06038408 with &+0x24). Once counting,
  the state ends only when `input+0x10 >= 0` and **the mode has cleared
  `input+0x14`** (0x0604FD9E): then `+0x10 = -1`, state 3, counter 0,
  frame 9 (style 0) / 7 (style 2); `input+0x13 == 0` returns instead.
- **3** (0x0604FE16, release): a new press with `+0x14` set restarts the
  click (0x0604FC38). Otherwise style 0: 2 frames, then frame 10, until
  counter 8 -> `sub_0604FB08`; style 1: `sub_0604FB08` at once; style 2:
  1 frame then `sub_0604FB08`.

The pick button: `sub_06023BE6(player, with_start)` returns the larger
hold counter of the two buttons selected by the configuration
`0x060A0DA0[player]` through the table 0x06065E4C (8 bytes per config:
counter indices of {pick1, pick2, alt1, alt2}; config 0 = {A, C, B, B},
1 = {B, B, A, C}, 2 = {A, A, B, C}, 3 = {C, C, A, B}, 4 = {A, B, C, C},
5 = {B, C, A, A}), also Start when `with_start`; `-0x8000` when
`0x060A0D8E[player] == 0`; player 2 = the better of both players and
sets bits in 0x060A0D92. `sub_06023F22(player)` is the same for
{alt1, alt2} gated by 0x060A0D90 (config 0: B). Both return `-0x8000`
while the debug flag 0x0609E599 is set with X/Y/Z held.

Delivery to the mode task: the mode calls `sub_06023BE6(player, 0)`
itself; on the press frame it hit-tests the cursor position
(`input+0x00/+0x04`, or the pointer it keeps: Classic at work+0x9AD4 /
+0x9AE0, `sub_06040C5C` -> `sub_06040D5C`; BonusGame `sub_0604D802`
reads 0x0609E4A4/0x0609E4A8 directly) and sets `input+0x14 = 1` when a
tile was hit; Classic clears +0x14 on every other frame (0x06040C5C).
PlCur, run after the mode in the same frame (see Open), then plays the
click and counts `+0x10`; the mode's clearing of +0x14 releases it. The
mode does not read +0x10 in the sites read here; it is the cursor's own
"frames since the press" (0 = pick frame) for anything that wants it.

## The API `sub_0604FFEC(player, cmd, ...)` (46 call sites)

`player` 0, 1, or 2 = both; args on the stack.

| cmd | args | effect |
|---|---|---|
| 0 | | slide home: target (0x78, 0x6C) p1 / (0xC8, 0x6C) p2, only if the port is connected (`(1<<p) & 0x060A0D94`); clears 0x060A0D8E/0x060A0D90[p], sets `input+0x16` and +0x66..+0x73 from the current position and +0x64 |
| 1 | x, y | teleport: +0x24/+0x28 = x,y << 16, then both copied into `input+0x00/+0x04` at once (`sub_06052444`, 8 bytes: the mode reads the new place the same frame -- Beijing's slides carry the cursor this way, docs/beijing.md 5) |
| 2 | short *x, short *y | read the slide target +0x5C/+0x60 |
| 3 | x, y | slide to (x, y) |
| 4 | flag | `0x060A0D8E[p] = 0x060A0D90[p] = input+0x15 = flag` (input enable) |
| 5 | style | `+0x50 = 1`, `0x060A0D9F = 0x0609E5A1 = style` (the port keeps a cursor still sliding in (state 0) out of the re-init: its slide's end is what enables the input, and an idle re-init before it left the pad and mouse dead -- the 2026-09-10 hardware report) |
| 6 | n | `+0x64 = n` slide duration (signed) |
| 7 | | slide off-screen to (-0x30, 0xB0) p1 / (0x170, 0xB0) p2, `+0x51 = 0`, input disabled |
| 8 | | slide to (0x78, 0x82) / (0xC8, 0x82) if the port is connected |
| 9 | flag | `+0x52 = flag` |
| 10 | x0, y0, x1, y1 | bounds +0x54..+0x5A |

Seen in the listing: cmd 4 with 0/1 (DemoMain, GameMain, the boards,
Greatwall/Beijing 0x0604196A, 0x06044B40), cmd 6 with -6/-8 (the boards
0x060349FC, 0x06034EE4, 0x0603548C, 0x0603D580), cmd 9 (0x0603D178,
0x0603D470, 0x0603D520), cmd 3 and cmd 2 (`sub_060373C8` reads x,y when
not sliding, else cmd 2).

## `sub_06023AE6(a, b)` (called `(0, 0x60)` by TitleMain's registration)

`if (a == 0) 0x060A236C = (s16) b; return a` (0x06023AE6..0x06023AF8).
So the second argument is the mouse motion threshold of `docs/input.md`
(0x60 = 96 counts per virtual d-pad press) and the first is a selector
of which threshold to set, of which only 0 exists: any other value
changes nothing. Called from 0x0602B22C, 0x0602C586, 0x0602EB48,
0x0602F10C. The literal 0x0609E4A4 in its pool (0x06023AFC) belongs to
the neighbouring `sub_06023AA4`.

## Open

- Main-pool order of the Player scope versus the scene's mode task
  (both are created by GameMain's registration): the +0x14 handshake
  needs PlCur to run after the mode in the same frame. Inferred from
  first-fit allocation order; not verified.
- Where the cursor graphic lives in NBG0/NBG1 VRAM and which scene
  loader writes it (`sub_06026988`'s per-scene callbacks).
- The sprite-definition table at 0x0606F364 (the 8th word n*0x300) and
  its relation to the VDP1 character table.
- `0x060A0D8E` / `0x060A0D90` beyond gating `sub_06023BE6` / `sub_06023F22`.
- The exact VDP2 window area semantics chosen by `0x060AF970`.
