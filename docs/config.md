# The options screen (ConfMain, scene 1)

OPTIONS on the title menu (docs/title.md) loads `CG_CONF.BIN` and runs
ConfMain: thirteen items over the Great Wall at night, a second page
for the two pads' button assignments, a BGM and an SE test, and a
hidden reset-to-defaults gesture. Traced from the Ghidra export and the
tracer listing (`sub_0602C56C` .. `sub_0602D45C`); verified under
BizHawk with `bizhawk/conf_probe.lua` (ConfMain's work and the option
bytes logged, a screenshot every 20 frames; every sprite's position
matched against the shots by masking the known background out). Port:
`platform/lp_scene_config.c`; art and tables through `tools/sh_conf.py`.

## 1. The scene (loader `sub_0602C56C`, VDP2 setup 0x0602C4E8)

`CG_CONF.BIN` (102,336 bytes) into 0x02180000: 73 definitions of the
16-colour set (0x06070544, 4bpp pieces from file +0; CMDCOLR = the
definition's bank << 4, banks 0..3 of the sprite palette at +0x185C0),
the NBG0 picture (320x240 8bpp at +0x59C0, palette +0x18DC0) on
0x25E60000. docs/gfx_engine.md section 5 has the descriptor rows.

Definitions: 0 / 1 the right- and left-pointing arrows (16x16, art in
the top 11 rows), 2 the footer PRESS BUTTONS L+X+Y+Z TO RESET SETTINGS
(264x8), 3 the armed footer (224x8), 4 OPTIONS (104x24), 5 CONTROL SETUP
(200x24), 6..17 / 23 / 36 / 39..41 / 45 the item labels, 18..22 the
difficulty gauge, 24..33 the digits 0..9 (8x8), 34 / 35 ON / OFF, 8 / 9
STEREO / MONO, 13..15 the cursor styles, 42..44 the tile sets, 46..51
the time limits, 37 / 38 PLAYER 1 / 2, 52 the key-config panel (96x152),
53 the highlight bank's reference (8x8, bank 1), 54..61 the function
words (SELECT, CANCEL, HELP, BACK, RESET, SPEED) and L / R, 62..67 the
letters A..F, 68 TYPE, 69..71 X / Y / Z, 72 a solid 8x8 tile (the
panels' shadow).

## 2. ConfMain_reg `sub_0602C586(pad)` (work 0x58, pool E52C)

Scene 1; `sub_06021F70` (the previous scene's teardown), the mouse
threshold `sub_06023AE6(0, 0xC4)`, **BGM 0x0F**, both cursors' input
flags on, the request at +0x10 (type 0, bucket 0), +0x40 = 0
(exiting), +0x4A = 0 (t), +0x4C = 0 (the page: 0 options, 0xFF key
config), **+0x4E = 0x060A0ED8** (the item, kept across visits), +0x54
= 0 (the reset gesture armed), two ConfBoardShadow tasks at (40, 68)
and (184, 68), `sub_060273D2` (colour offset A from -31 over 0x1E).

## 3. The frame 0x0602C73C

```
t += 1 (& 0x7FFF)
if not armed:
    item 11 (CONTROL SETUP) and (pick or B): page = ~page; SFX 0xC
    item 7 (MUSIC TEST): pick: PauseAll(0); BGM-on forced while PlayBgm(opt[7]) ; B: FadeBgm(0xF)
    item 8 (SOUND TEST): pick: SE-on forced while PlaySe(opt[8])
if t > 30 and (Start, or item 12 (EXIT MENU) and (pick or B)) and not exiting:
    exiting = 1; SFX 0xC; sub_0602745A (A to -31 over 0x28, the BGM fade);
    callback = sub_0602D230 = TitleMain_reg(3, pad); sub_0602B1FC (CG_TITLE)
if not exiting:
    page 0: sub_0602C91A (input), sub_0602CC74 (draw)
    page 1: sub_0602CBA0(0), sub_0602CBA0(1), sub_0602CF64 (draw)
exiting and the fade done (0x0609ECE0): 0x060A0ED8 = item; pools E550 / E544 freed; the callback
```

Nothing is submitted while exiting, so the last frame's sprites stay on
the VDP1 framebuffer through the fade (the shots show the text dimming
with the picture).

### The input `sub_0602C91A` (page 0)

The pad's hold counters (0x060A0D26 for pad 0, docs/input.md).

- **The reset gesture**: X, Y, Z and L all held with one of them just
  pressed: armed = 1, the pad's cursor flags off (picks and cancels
  ignored). Armed and no longer all four: A or C pressed:
  `sub_0602292C` (every saved area to the defaults, docs/save.md), SFX
  0xE, disarmed; B pressed: disarmed. The footer shows definition 3
  while armed.
- Not armed: the Up / Down counter +0x50 = -1 unless one is held, else
  += 1; acts at 0 or above 12 every 4th frame: Up: item = item == 0 ?
  12 : item - 1; Down: item == 12 ? 0 : item + 1; SFX 6.
- Neither Up nor Down held and the item has values (table 0x0606633C:
  {label def, count, value words}): the Left / Right counter +0x52 the
  same way; Left: value = value == 0 ? count - 1 : value - 1; Right:
  value == count - 1 ? 0 : value + 1 (the value is the option byte
  0x060A0D95 + item); SFX 7 except on items 7 and 8; item 6:
  `sub_06021286(stereo ^ 1)`; item 4: `PauseAll(BGM-on ^ 1)`.

| item | option | label | values |
|---|---|---|---|
| 0 | 0x060A0D95 shuffle strength | DIFFICULTY | 5 gauges (defs 18..22) |
| 1 | 96 time limit | TIME | 6 (46..51: 3:00, 4:00, ... , none) |
| 2 | 97 tile animations | TILE ANIM | ON / OFF |
| 3 | 98 the boxes | PICKUPS | ON / OFF |
| 4 | 99 BGM | MUSIC | ON / OFF |
| 5 | 9A SE | SOUNDS | ON / OFF |
| 6 | 9B stereo | AUDIO | STEREO (0) / MONO (1) |
| 7 | 9C song | MUSIC TEST | 1..29 (a number) |
| 8 | 9D effect | SOUND TEST | 1..83 (a number) |
| 9 | 9E tile set | TILE SET | 3 (42..44: MAH-JONGG, ZODIAC, ...) |
| 10 | 9F cursor style | CURSOR | 3 (13..15: HAND, POINTER, ...) |
| 11 | -- | CONTROL SETUP | (the page) |
| 12 | -- | EXIT MENU | |

### The key config input `sub_0602CBA0(pad)` (page 1)

Per pad, over its own Left / Right counter (+0x50 / +0x52): Left:
config = config == 0 ? 5 : config - 1; Right: config == 5 ? 0 : config +
1 (0x060A0DA0 + pad); SFX 7. Up / Down do nothing on this page; the
item stays 11, so a pick or B returns to the options page.

The configurations (0x06065E4C, docs/cursor.md) pick the counters the
pick and cancel tests read: 0 = A / C pick, B cancel; 1 = B pick, A / C
cancel; 2 = A pick, B / C cancel; 3 = C pick, A / B cancel; 4 = A / B
pick, C cancel; 5 = B / C pick, A cancel. Their rows (0x060663A4) list
the button letter and the function word for A, B, C, X (HELP), Y
(BACK), Z (RESET), L and R (SPEED).

## 4. The draws

All through the work's request (type 0 normal sprite; the vertex
offset +0x1C / +0x1E = the top-left corner relative to x, y). CMDCOLR =
the definition's bank << 4, or definition 53's bank (1, orange) for the
selected item and the headers.

**Page 0 `sub_0602CC74`**: OPTIONS (def 4) at (160, 20) through its hot
spot (108, 8). Rows at y = 42 + 14 i, i = 0..12: the label with values
right-aligned to x 160 (its corner (0, hy): top-left (160 - w, y - 4));
a label without values (11, 12) centred through its hot spot. The value
at x 168 (top-left (168, y - 4)): the word `values[option]`; items 7
and 8 print `option + 1` as two space-padded digits (defs 24..33, 8 px
apart, `sub_06028886` / `sub_0602890E`). The footer: definition 2, or 3
while armed, at (160, 226) through its hot spot (28, 222).

**Page 1 `sub_0602CF64` / `sub_0602D040(pad)`**: CONTROL SETUP (def 5)
at (160, 20) -> (60, 8); PLAYER 1 / 2 (37 / 38) top-left at (56, 52) /
(200, 52) in the highlight bank; per pad (x0 = 40 / 184): the panel
(52) top-left at (x0, 72); TYPE (68) at (x0 + 24, 72); the letter 62 +
config at (x0 + 64, 72); eight rows at (x0 + 16, 88 + 16 k): the button
def and, 16 px right, the function def from the configuration's row;
the arrows at y 140: def 1 (left) at x0 - 16 and def 0 (right) at x0 +
100, top-left, shown while `frames & 0x18 != 0` (24 of every 32
frames).

**ConfBoardShadow** (reg `sub_0602D284(work, pos)`, body 0x0602D438,
work 0x44, pool E544): a distorted sprite of definition 72 (the solid
tile) over the panel's quad (0, 0)..(95, 151) at its position, bucket
7, CMDCOLR = 0xE00 | bank 1 << 4: colour-calc ratio 7 with colour 7 of
bank 1 (0x3865, a dark blue): the picture under the panels darkened as
(25 picture + 7 blue) / 32 (measured); drawn only while the page is the
key config. The shadow sits 4 px above the panel (68..219 against
72..223).

Measured under BizHawk: the fade-in over 30 frames; Down moves the
item on the press frame; a Right on TIME changes the option byte on the
press frame; CONTROL SETUP's pick flips +0x4C to 0xFF; EXIT MENU's pick
sets exiting with the callback 0x0602D230, the title 88 frames later.

## 5. The port

- The picture cropped to columns 32..287 as the backdrop; the sprites
  as nibbles through a 16-entry table per bank (`sh_conf_bank`), the
  selected item through bank 1's; the panels' shadow through a palette
  table of the blend (`sh_conf_shadow`).
- The footer (264 px) is scaled to 256 columns; the key config page's
  outer arrows (x 24 and 284, outside the cropped columns) are not
  drawn (docs/assets.md 1).
- The reset gesture on the Loopy pad (no X / Y / Z): **L + R + D**
  held, then A or C to reset, B to cancel (docs/assets.md 1).
- The BGM on/off item pauses / resumes the song (`LPS_MusicPause`); the
  stereo item has no effect on the Loopy's mono synth.
- Only pad 1's column of the key config page can change; pad 2's shows
  its configuration as the original does with no second pad.
- The options take effect through `lp_game.option` (docs/save.md): the
  classic scene reads the shuffle strength, the time limit, the tile set
  and the boxes option; `LP_PadCursorIn` reads the key configuration;
  the sound players honour the BGM / SE switches; the cursor style
  sets the classic scene's cursor. The tile animations option is stored
  but not read yet (the special tiles' sequences are not played).

## Open

- `sub_06021F70`, `sub_06029526`, `sub_060507A0`, `sub_0602791C`,
  `sub_060216E4`, `sub_06025424` in the registration: engine
  housekeeping, not traced.
- The VDP2 colour-calc ratio register behind the shadow's ratio 7 (the
  25/32 is measured, not read).
