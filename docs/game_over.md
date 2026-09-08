# The game over (`sub_06033148`; GameOver 0x060376F0, GameOverSub 0x06037888)

Reached from the mode task's state 5 (ContinueBoard result 2: NO, or the
countdown expired) and state 7 (PauseBoard result 2: QUIT), 0x0603F244 /
0x0603F3EA; also from the other modes' bodies (0x060388CE..). Read from
the listing; the original's sequence was watched under BizHawk with
`bizhawk/gameover_probe.lua` (the stage timer left to run out, the
ContinueBoard's 960 frames left to expire).

## `sub_06033148` (0x06033148)

```
sub_0602204E(0x17)                       ; BGM 0x17
g = [0x0609E530]; g+0x67 = 1 (game over); g+0x65 = -1
g+0x0F = GameOver_reg()                  ; the task below
sub_06033B60(3, 300)                     ; the picture tint -> -31 over 300 frames (docs/gfx_engine.md 4)
AutoColMixSet_reg(0x20, 300, 0x1F, 0)    ; NBG3's colour-calc ratio 0x1F (transparent) -> 0 (opaque) in 300 frames
WaitExec_reg(2, sub_0603318E)            ; two frames on: sub_06027304(3, 0, 0x27, 0x1D)
WaitExec_reg(330, loc_06033270)          ; 330 frames on: the next scene (docs/game.md: RankNaming or the title)
```

`sub_06027304(char, col0, col1, row0, row1)` fills NBG3's pattern-name
table (0x25E1C000, row pitch 0x100) with `char + 0xB80` over cells (0..0x27,
0..0x1D): the whole 320x240 screen shows the monitor font's glyph 3. The
font is the 1bpp 8x8 set at 0x06053560 (`sh_mon_font` in sh_game.h),
rendered by FUN_06026CD4 as colour 2 where a bit is set and 1 elsewhere;
the monitor palette (CRAM 0..15, `bizhawk/out/sg_cram_shadow.bin`) has
entry 1 = (r 0, g 0, b 15) dark blue and entry 2 = white, and glyph 3 is
a small pictogram (rows E0 80 EA 8A E4 0A 0A 00).

**Seen (bizhawk/out/go_*.png):** the plate is plain black. Every layer
below the letters fades linearly to black over the 300 frames -- a tile
face (217, 210, 142) reads (145, 140, 95) at frame 100 and (72, 70, 47)
at 200, the picture's tint ramp on top of that -- with no blue and no
pattern, so whatever NBG3 shows for cell 0xB83 in the game scene is
black (open: the boards' blank cell 0x20 does show as dark blue at the
scene's ratio 0x10, docs/hud_boxes.md 4). NBG3's priority is 6: above
the tiles, the HUD (NBG2) and the cursor (NBG0), under the priority-7
letters. The Message task draws nothing once g+0x67 is set (0x06033EB0):
the "No more time !" sprite disappears with the game over.

## GameOver (registration 0x06037612, work 0x1C)

`sub_0602204E(0x16)` (a sound), 0x0608E250 = 0, then eight GameOverSub
registrations for i = 7 down to 0, chained through +0x10 of each record
(the list head in the GameOver record's +0x10). The body (0x060376F0):
`+0x18 = (+0x18 + 1) & 0x7FFF`, then every sub's function in list order.

## GameOverSub (registration 0x06037728(i), work 0x6C)

| Offset | Value at registration | Meaning |
|---|---|---|
| +0x14.. | a VDP1 request: +0x1C type 2 (distorted), +0x24 CMDCOLR `(bank 11 << 4) \| 0x1000` = priority group 1, +0x26 char = `0x0609E498 + 0x06067428[i]`, +0x28/+0x2C (160.0, 112.0) the draw point, +0x30.. the four vertex offsets, +0x40 gouraud -1 | one letter |
| +0x44 | x = 28i - 104 (i < 4) or 28i - 92 (16.16) | the letter's 3D x: G A M E at -104..-20, O V E R at 20..104 |
| +0x48 | 0 | y |
| +0x4C | 1.0 | z |
| +0x50/+0x54/+0x58 | 0 | rotation angles (identity) |
| +0x5C | i | |
| +0x5E | 10i | frames to wait before the first move |
| +0x64 | 0x00038883 (3.533) | z velocity |
| +0x68 | -1290 (-0.0197) | z velocity's change a frame |

`0x06067428` = {26, 24, 27, 25, 28, 30, 25, 29}: GARC definitions 0x1A G,
0x18 A, 0x1B M, 0x19 E, 0x1C O, 0x1E V, 0x19 E, 0x1D R -- 32x40 each, hot
spot (-16, -20), bank 11 (the record at 0x06069C14 = GARC def 0x1A's).

Per frame (0x06037888): while +0x5E > 0: decrement, return (nothing
drawn). Then `z += vz; vz += -0.0197, floored at 0`, the quad's four
vertices set from the definition -- (-16, -20), (15, -20), (15, 19),
(-16, 19) -- and `sub_06024644(quad, quad, &pos)`: with the identity
rotation each vertex (sx, sy) becomes (X, Y, Z) = (x + sx, y + sy, z) and
`sub_06024874` projects it: screen offset = `floor(X * (320.0 / Z))`,
the division through the SH-2's divider (`sub_060AA990`, 16.16). The
request then draws the letter's texture over the quad at (160, 112) +
offsets. If the projected width (vertex 1 x - vertex 0 x) exceeds 504 the
four vertices collapse to (160, 120): the letter is not seen while it
would be over 16 times its size.

So z runs 1.0 -> ~317 with a decelerating zoom (`z(n) = 1 + 3.533 n -
0.00985 n^2`, vz reaching 0 after 179 frames): each letter pops in about
16 times its size (z ~ 20, some 14 frames after its delay) and shrinks to
1:1 at the screen's centre row, the eight letters staggered 10 frames.
Final centres: x = 56, 84, 112, 140 and 180, 208, 236, 264; y = 112.

## The port

`platform/lp_scene_classic.c`, OverStart / OverFrame / OverDraw: the
letters as nearest-sampled scaled blits over the projected rectangle
(source-driven: 32 samples a row, runs of the destination), drawn after
the cursor (priority 7); the plate as a 4x4 ordered dissolve of the
board image to black, the same frame mapping as the clear's HUD ramps
(docs/assets.md 8); the timer's bar masked by the same dither; the
message hidden; the picture tint ramped to -31 over 300 frames. At frame 330
the port stays on the frame: the ranking's name entry and the title are
not ported yet (docs/assets.md debt).
