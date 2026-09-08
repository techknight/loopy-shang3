# The ending (EndMain, scene 7)

Clearing stage 30 runs `sub_060333B2` (the stage advanced to 30 = 0x1E,
`EndMain_reg`) instead of the map: a congratulation over the last
stage's photograph, the temple hall, two credits crawls, then the finale
-- the candles lit, the doors swinging open on the Great Wall, the FIN
mark -- and the ranking (the score ranks with the stage "ALL").
Traced from the Ghidra export and the tracer listing; verified under
BizHawk with `bizhawk/end_probe.lua` (the stage poked to 29, the board
emptied; EndMain's, Candle's, Door's and Fin's work logged, shots
through the crawls and the finale). Port: `platform/lp_scene_end.c`; art
through `tools/sh_end.py`.

## 1. The scene (loader 0x060309F4, files `sub_06030A42`)

Scene 7 keeps the game's VDP2 state (no VRAM clear, no screen config:
the stage photograph stays on RBG0). `CG_END.BIN` (203,444 bytes) into
0x024F0000: 7 definitions of the 256-colour set at +0 (0x060718A4,
palette +0x306B4): the candles (0 unlit, 1..4 lit, 64x40, hot spot -32,
-20), the door leaf (5, 56x144, hot spot 0, -72: hinged on its left
edge), the FIN mark (6, 152x168, -76, -76). EndMain loads the rest
itself through three descriptors:

| descriptor | what | where |
|---|---|---|
| 0x06071D54 | the congratulation: 734 8x8 8bpp cells at +0xB540, a 40x30 map of u32 pattern names at +0x2AEA0 (the cell in 32-byte units, bit 30 a horizontal flip), palette +0x308B4 | NBG2 (cells 0x25E00040, map 0x25E18000) |
| 0x06071D94 | the hall, a 320x240 8bpp bitmap at +0x16AC0, the same palette | RBG0 at 0x25E20000 (from t 480) |
| 0x06071DD4 | the credits: 191 4bpp cells at +0x296C0 (expanded to 8bpp by `sub_06026C42`), 61 line blocks at +0x2C164 (definitions 0x06071984, 296x16 or 288x16: 37 or 36 columns by 2 rows of u32 names), palette +0x30AB4 (16 colours) | NBG2 from t 660 |

Priorities: NBG3 7, NBG2 0 (then 6), sprites 0 (then 5), NBG0 4?, NBG1 3,
RBG0 2. 0x060A0EB0 ^= 0x1000000 at registration: the word is NBG3's y in
the scroll triples 0x060A0E88.. (NBG0, NBG1, NBG2, NBG3, RBG0, 12 bytes
each, published by `sub_060218E8`), so the monitor layer scrolls by 256
lines onto the empty half of its 512-line map -- whatever the game left
on it stays hidden. The debug monitor's key toggles the same word
(0x060297B0). Nothing for the port, which draws no monitor cells here.

## 2. EndMain_reg `sub_06030A84` (work 0x20, pool E52C)

The scene change, the pads, +0x12 = 0 (exiting), +0x1A / +0x1B / +0x1C
= 0 (the finale, Fin done, Candle done); Candle_reg, Door_reg, Fin_reg;
then `sub_06030C2C`: NBG2 priority 0, its cell base 0x25E00040, the
palette 0x10 from +0x308B4, the congratulation's cells and map,
`AutoColMixSet(0x10, 0xB4, -1, 0)` (NBG2 from transparent to opaque
over 180 frames), NBG2 priority 6, **BGM 0x1C**; +0x0E = 0 (t), +0x18 =
0 (the state).

## 3. The frame 0x06030B70

t (+0x0E) += 1, t2 (+0x10) += 1 (both & 0x7FFF); the state handler
(0x060669F4[+0x18]); then, not exiting: +0x1C set (the candles' 1800
frames) -> the exit; else +0x1B set (Fin at 240) and a pick
(`sub_06023BE6(2, 1)`: A, C, Start) or B (`sub_06023F22(2)`) -> the
exit: `sub_0602745A` / `sub_0602749C` (both colour offsets to -31 over
0x28, the sound fade), the callback `sub_0603108A` = `sub_0603336E` (the
scores saved, the ranking updated, RankMain with the naming), CG_RANK
loaded.

| state | handler | what |
|---|---|---|
| 0 | `sub_06030CA8` | at t 480: the sprite palette (+0x306B4) and RBG0's (+0x308B4) loaded, the hall bitmap onto RBG0, NBG2 to transparent over 180 (`AutoColMixSet(0x10, 0xB4, -1, 0x1F)`), sprites priority 5, their colour calc off, the colour-RAM offsets of the sprites' bank and RBG0's set to -10 (`sub_06027844`: the room dark); t = 0, state 1 |
| 1 | `sub_06030DE8` | at t 180: the credits palette (+0x30AB4), the cells (`sub_06026C42`), NBG2 back over 60 frames, the map cleared (`sub_0602728E(0, 0, 0x27, 0x3F)`), **BGM 0x11**; t = 0, state 2 |
| 2 | `sub_06030E8C` | the history crawl over 0x06066908 (48 entries) |
| 3 | `sub_06030F78` | the staff crawl over 0x06066968 (70 entries); at its end t2 = -1, state 4 |
| 4 | `sub_06031036` | the scroll goes on; at t2 >= 16: +0x1A = 1 (the finale) |

A crawl: NBG2's scroll y = t / 2 (& 0x1FF: the map is 64 rows); every
32 frames (t & 0x1F == 0) the table's entry t / 32: -1 ends the crawl
(the map cleared, t = 0), 0 is a blank line, else `sub_06026EE4` writes
that line's two rows into the map at row (2 (t / 32) + 32) mod 64,
column 2 (x 16) -- a line every 16 px, entering below the screen and
rising half a pixel a frame.

## 4. The tasks (pool E544)

- **Candle** (reg `sub_060310D4`, body 0x0603119C, work 0x50): bucket 5
  at (128, 160), definition 0. State 0 waits for +0x1A, then the
  sequence 0x060728C8 = {1, 4} {2, 4} {3, 4} {4, 4} {4, 0} through the
  looping player `sub_06029436` (the flames flicker, four frames a
  frame). State 1: +0x4C counts; at 20 two `AutoColRamOffsetSet` ramps
  bring the sprites' bank and RBG0's from -10 to 0 over 120 frames (the
  room brightens); at **1800** EndMain's +0x1C = 1.
- **Door** (reg `sub_060312EC`, body 0x0603140C, work 0x60): type 2
  bucket 6 at (160, 120), definition 5, the 3D state (0, 8.0, z 320.0),
  angles 0. State 0: +0x5C to 60, waits for +0x1A. State 1: 30 frames,
  then the angle about y (+0x50) -= 0.5 a frame while above -62.0. Each
  frame two leaves through `sub_06024644`: the left with x -56.0 and the
  angle, the right with x +56.0 mirrored and the angle negated -- each
  hinged at its jamb, its free edge swinging toward the viewer.
- **Fin** (reg `sub_060315A4`, body 0x060316C4, work 0x60): type 2
  bucket 0 at (168, 104), no definition, z 320. State 0: +0x5C to 90,
  waits for +0x1A, then z = 5120.0. State 1: at 60 the definition 6
  shows; at 240 EndMain's +0x1B = 1; z -= 30.0 a frame down to 320: the
  mark zooms from a sixteenth to full size over 160 frames.

Measured under BizHawk: state 1 at +493, state 2 at +675, state 3 at
+2182, state 4 at +4391, the finale at +4407, the FIN mark from +4467,
the doors fully open at about +4565, the exit at +6207, the ranking at
+6250.

## 5. The port

- The last stage's photograph (`sh_st_lz[sh_stage_pic[29]]`, the game
  palette's photo entries 191..255) as the background layer; the
  congratulation dissolves in over it (a 4x4 ordered dissolve over 180
  frames for the colour-calc ramp), the hall dissolves in over that at
  480 (the congratulation's fade-out), the credits lines fade in over
  60. The palette carries the sprites, the credits' 15 colours and the
  two pictures' colours (quantised together) in entries 1..190.
- The crawl: each line is its own blob, unpacked into a 16-line ring as
  it enters, drawn each frame at its scrolled row above the sprites.
  The lines (296 px from x 16) and the congratulation certificate are
  scaled to 256 columns; the hall is cropped to columns 32..287
  (docs/assets.md 1).
- The doors as column-wise scaled blits (a quad turned about a vertical
  axis keeps its columns vertical), the FIN mark as a scaled blit, the
  candles' sequence, the room's offsets (-10 to 0) as palette offsets.
- The exit goes to the ranking with the score inserted (stage + 1 = 31 =
  "ALL").

## Open

- The exact `sub_06027844` /
  `AutoColRamOffsetSet` arguments (the -10 and the 120 frames are read
  from the register setup and the ramp's count; the from/to values are
  inferred from the picture brightening).
- The hall's NBG0/NBG1 priorities after the ending's own `FUN_060A6FFC`
  calls (the doc's table has them at 4 and 3).
