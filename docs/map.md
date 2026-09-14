# The map between stages (MapMain `sub_0602FA88` / 0x0602FBEC)

`sub_06033270` (docs/game.md) runs it after a cleared stage: `sub_0603339E`
raises the stage 0x0609E5B8 and loads CG_MAP; the map's exit registers a
new GameMain (`sub_06032494`, the continuation stub 0x0603005C). Read
from the listing; the timings and positions below were checked against
BizHawk with `bizhawk/map_probe.lua` (the stage poked to 7 on the map's
first frame; `bizhawk/out/mp_*.png`, the scroll 0x060A0E88 logged).

## The scene (FUN_060250C8, 0x0609E5C2 = 4)

| Layer | Content |
|---|---|
| NBG0 | 8bpp bitmap 1024x256 at 0x25E40000; the 640x208 map copied to row 24 (0x25E46000, a 1024-byte stride), so the map shows at screen rows 24..231; scrolled horizontally by MapMain (0x060A0E88 = {x, 0, 0}) |
| NBG2 | 8bpp cells 8x8 (235 at CG_MAP+0x2C4C0); the mode's frame from the three 40x28 pattern-name maps at +0x2FF80 (definitions 1..3 of 0x060717E4, loaded by `FUN_06026E1C(variant, 0x06071864, 1, 0, 0x25E18100, base)`: the character numbers are VDP2's 32-byte units, an 8bpp cell being two; bits 30 / 31 flip). Shown from screen row 8: rows 0..7 and 232..239 stay black |
| NBG3 | the monitor |
| sprites | CG_MAP+0: 70 8bpp definitions (0x06071334), ids 0..69 |
| CRAM | one bank: four 256-entry palettes at CG_MAP+0x33404, alike from entry 16 and differing in their first 16 (the third is the one Classic shows); the frame's cells and the map index it directly, the sprites too |
| back screen | dark green, (0, 5, 0) as read from the shot -- the frame's open cells above and below the map show it (open: the setup tables) |

The mode picks the frame: definition 2 for Classic (the green frame with
the CLASSIC SHANGHAI plaque), 3 for Greatwall, 1 for Beijing
(`docs/gfx_engine.md` 5; only Classic seen).

The definitions: 0..6 the flag's seven frames (72x48, hot spot (-9, -44)),
7 "PRESS START BUTTON TO SELECT STAGE" (272x8), 8 "SELECT STAGE" (96x8),
9 / 10 the stage dot and the lit dot (8x8), 0xB..0x1D nineteen pieces of
the Great Wall (16x24 .. 32x16: the orange road built over the black one),
0x1E..0x44 the glyph font (16x16: 0-9, A-Z, ? ! . through the table
0x06066788, s16 per ASCII code, -1 = a gap), 0x45 the PASSWORD plate
(88x16).

## The tables

- 0x06066890: eleven cities {u16 x, u16 y}, one every three stages (entry
  10 for stage 0x1D): (448, 92), (404, 100), (362, 94), (330, 120),
  (304, 156), (272, 179), (241, 156), (214, 193), (182, 156), (148, 139),
  (132, 120) -- x on the map, y on the screen (the map at row 24).
- 0x060668BC: nineteen stages between cities {x, y}: (424, 88), (408, 96),
  (384, 88), (368, 80), ...; stage s (not a city) is entry
  `n = s - s/3 - 1`.
- 0x060729DC: 30 x 3 pointers to the three-character passwords (stage,
  mode).
- The animation 0x06072118: {definition, frames} x 7 = the flag's frames
  0..6, six frames each, looping (sub_060293CC / sub_06029436).

The stage's point: a city's x, or for a stage between,
`dot[n].x - def[0x1D - n].hx` (the wall piece's hot spot compensated).

## MapMain (work 0x48)

Registration (`sub_0602FA88`): scene 6; `0x060A0E58[mode]` (the furthest
stage reached) raised to the stage; the tasks Point, Road, Flag, Password
and -- with a stage reached and the free mode re-entered (0x0609E59D) --
the map's Message; BGM 0x15 (`sub_0602204E`); both pads' flags 0x060A0D8E
/ 0x060A0D90 set; +0x20 wait = 0x3C, +0x28 scroll = 320.0, +0x30 velocity
= -1.0; colour offset A from -31 (`sub_060273D2`: the fade-in over 0x1E).

Per frame (0x0602FBEC):

```
+0x0E++ (& 0x7FFF)
if not leaving (+0x14 == 0) and selecting (+0x1C) and not done (+0x1D):    ; the stage select
   held = a direction held on either pad ? held + 1 : -1
   if held == 0 or (held > 12 and even): right -> stage-- (>= 0); left -> stage++ (<= furthest)
target (+0x24) = the stage's point (above)
if the stage changed: ease from the scroll to target - 148 over 0x3C frames (below); SFX 6
if wait (+0x20) != 0:
   wait--; when it reaches 0 with +0x1E == 2 (arrived): done = 1, wait = -1, sub_0602745A (fade out), leaving -> GameMain
elif not done:
   if not selecting: scroll += velocity                         ; 1 px a frame west
      if scroll <= 0 and +0x1E == 0: +0x1E = 1, velocity = +1.0, wait = 0x3C     ; 60 frames at the west end
      if +0x1E != 0 and scroll >= target - 148: +0x1E = 2, wait = 0x78          ; 120 frames on the stage
   elif the ease runs: scroll = x0 + dx * cos(left * (quarter turn / 0x3C))
0x060A0E88 = scroll & 0xFFFF0000
buttons (from frame 0x1E on, not leaving, not done):
   pick (A / C) or cancel (B) outside the select: SFX 0xC, sub_0602745A, leaving -> GameMain
   Start with a stage reached, re-entered, outside the select: selecting = 1, the ease
   Start in the select: leave to GameMain
   pick / cancel in the select: done = 1, +0x1E = 2, wait = 0x3C, scroll = target - 148 (snap)
if leaving and the fade stepper 0x0609ECE0 is done: the pools cleared, the continuation
```

Seen: the scroll 320 -> 0 over 320 frames, 60 held, 0 -> target - 148
(197 for stage 7: dot 4 at 336 less the piece's -9) at a pixel a frame,
120 held, then the fade and GameMain (18 frames later in the trace; the
port leaves when its 0x28-frame fade ends).

## The tasks

All draw one request each through `sub_06026108` (docs/gfx_engine.md 3)
with the request's point (x, y) and the scroll subtracted from map x.
**Seen:** the dots, the wall pieces, the glyphs and the PASSWORD plate
draw with their top-left at the point (the S of STAGE from x 24, the
plate from 152, the lit dot at 128..136 x 84..92 for city 0 at scroll
320); the flag draws through its definition's hot spot (its banner top 44
rows above its point). Why the flag differs is open (every task copies
the same 4 bytes 0x0609E418 into its request's first vertex offset).

- **Point** (0x06030160, bucket 6): for the stage (and, in the select, a
  second pass for the furthest stage): cities 0..stage/3 (plus the last
  for stage 0x1D) at (city.x - scroll, city.y - 8), definition 9; the
  current city (stage a multiple of 3, or 0x1D) definition 10 while bit 4
  of the frame counter 0x0609E5C8 is clear.
- **Road** (0x06030308, bucket 6): `n = stage - stage/3 - 1`; pieces i =
  0..n at (dot[i].x - scroll, dot[i].y - 8) with definition `0x1D - (n -
  i)`; the last (the current stage's) shown only while bit 4 of the frame
  counter is set, and not at all for a city stage.
- **Flag** (0x06030500, bucket 5): the animation's frame at
  (city.x + 4, city.y - 12) or (dot[n].x - piece.hx, dot[n].y - piece.hy
  - 16).
- **Password** (0x060306D8, bucket 0): the glyph text (`sub_0602890E(font,
  req, base, x, y, spacing, str)`: a request per character, 16 apart)
  "STAGE" at (23, 28) and the stage number (two characters, space
  padded, `sub_06028886`) at (107, 28), then both again at +2, +2 with
  +0x1E = 2 (the shadow). From stage 2: the plate 0x45 at (152, 28) and
  the password at (248, 28), likewise doubled.
- **Message** (0x06030954, bucket 0): definition 7 at (160, 197), or 8
  blinking (bit 4 of the counter) in the select.

## The port (`platform/lp_scene_map.c`, `tools/sh_map.py`)

The whole 320-wide view is 32 columns wider than the Loopy's screen, so
the port shows the view's middle 256 columns (map-anchored sprites lose
32) and keeps the frame's ornament at its own edges by dropping the
frame's cell columns 2..5 and 34..37 (the plaques stay centred). The
title row would run to x 296: STAGE n stays where it is, PASSWORD and
the code go on a second row 20 px lower at the left (docs/assets.md 10).
The map is the VDP's second bitmap layer (BM1, `LP_VideoAux*` in
platform/lp_video.c): a ring of 256 columns in VRAM -- column m of the
map at ring column m mod 256 -- refilled with the columns that enter
the view as it moves (all 256 at the start or after a jump), scrolled by
the layer's register; the framebuffer above it runs single-paged with the
composed frame as its restore image (its open cells are index 0, which
the VDP shows through) and redraws the road, points, flag, texts and
message each frame, the frame's opaque pixels put back over the
map-anchored sprites (the frame lies above them) (docs/assets.md 10,
2026-09-13). The
select mode is coded; its strip shows on the map after a cleared stage
(2026-09-13; the title sets the re-entry flag 0x0609E59D), the select
itself is not yet exercised.
