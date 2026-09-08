# The select screen (SelMain, scene 5)

ARCADE MODE from the title. A 2x2 grid of the four games over CG_SEL's
picture; a pick shows the game's rules, the next opens 1 PLAYER / 2
PLAYERS, the next START / PASSWORD; START goes to the map at stage 0, a
matching password to its stage. Traced from the Ghidra export and the
tracer listing; verified under BizHawk with `bizhawk/select_probe.lua`
(the work bytes logged as they change, shots every 10 frames). Port:
`platform/lp_scene_select.c`; art through `tools/sh_sel.py`.

## 1. The scene (loader 0x0602E800, files 0x0602E8B8)

`CG_SEL.BIN` (345,472 bytes) into 0x02370000: 63 definitions of the
256-colour set at +0 (0x06070EB4; the palette at +0x54180) and the NBG0
picture at +0x41580 (320x240 8bpp, palette +0x54380). Priorities: sprite
group 1 = 7, NBG3 (the monitor) 6, sprite groups 2..7 = 4, 0x1D = 3; no
colour calculation. The requests carry the default corners: every sprite
draws with its top-left at the request's point except the hint, which
goes through its hot spot (centred at x 160).

| def | size | use |
|---|---|---|
| 0 | 32x32 | (unused here) |
| 1 | 24x24 | the password cursor |
| 2..5 | 120x104 | Classic / Great Wall / Beijing / Golden Tile lit |
| 6 | 120x104 | Golden Tile greyed (no second pad) |
| 7..45 | 16x16 | the symbols 0-9 A-Z ? ! . |
| 46 | 16x16 | END |
| 47..50 | 264x88 | the rules texts per mode |
| 51 / 52 / 53 | 104x16 | Choose a game / Choose a mode / Enter password |
| 54 | 208x176 | the password panel |
| 55 | 160x88 | the 1 PLAYER / 2 PLAYERS plate |
| 56 / 57 / 58 | 144x32 | 1 PLAYER lit / 2 PLAYERS lit / 2 PLAYERS greyed |
| 59 | 160x48 | 2 PLAYERS in the red frame (no second pad) |
| 60 | 160x88 | the START / PASSWORD plate |
| 61 / 62 | 144x32 | START lit / PASSWORD lit |

The mode table 0x06066720, 12 bytes a mode: {picture def, x, y, text
def, x, y} = Classic {2, 48, 16, 47, 24, 112}, Great Wall {3, 152, 16,
48, 24, 112}, Beijing {4, 48, 104, 49, 24, 16}, Golden Tile {5, 152,
104, 50, 24, 16}; 0x06066746 = (152, 104) for the greyed Golden Tile.

## 2. SelMain_reg `sub_0602E8D2` (work 0x6C, pool E52C)

Scene 5; the scene change; **BGM 0xD**; the pads; the work zeroed; the
select's globals 0x0609E2A4.. zeroed; the cursor input flags on; the
record's request (bucket 6, type 0, id 2, no gouraud); `0x0609E5B8 = 0`
(the stage), `0x0609E5A8 = 0` (the mode); `sub_060273D2` (colour offset
A from -31 to 0 over 0x1E).

Work: +0x40 t, +0x42 the blink clock (reset by a move), +0x44 exiting,
+0x45 SelSetPads done, +0x48 the exit's callback, +0x4C confirmed (the
rules shown), +0x4D the players select, +0x4E the stage select, +0x4F
"start picked", +0x50 the password entry, +0x51 which pad picked, +0x56
the players item, +0x58 the stage item, +0x5A the password cursor's
hold frames, +0x5C the cursor (0..39, 39 = END), +0x5E..+0x64 the
entered symbols' definitions (0 = none), +0x66 their count, +0x68 the
hint (0 / 1 / 2, 0xFF none).

## 3. The frame 0x0602EAE0

```
t += 1; blink += 1 (& 0x7FFF)
if not exiting: if not password: SelModeInput (sub_0602EB48) else SelPassword (sub_0602F10C)
sub_0602F504 (the draw)
exiting and the fade record 0x0609ECE0 done: sub_0602F8EE (pools freed) and the callback +0x48
```

**SelModeInput**: with nothing open, Left / Right / Up / Down (either
pad's counter == 0) move the mode in the 2x2 (1 <-> 0, 3 <-> 2 and 2
<-> 0, 3 <-> 1), SFX 6 and blink = 0 on a change. In the players select
(+0x4D, not +0x4E): Up = 1 PLAYER, Down = 2 PLAYERS, SFX 6 on a change;
in the stage select: Up = START, Down = PASSWORD. The pick
(`sub_06023BE6(2, 1)` == 0: A, C or Start on either pad):

| state | effect |
|---|---|
| nothing open | +0x4C = 1; the rules text's 9 panel rows printed (`DbgPrint(x/8 + 1, y/8 + 1 + i, 31 x char 3)`); SFX 0xC |
| +0x4C, mode != 3 | +0x4D = 1, +0x4C = 0, hint 1 (Choose a mode); 9 rows again; SFX 0xC |
| +0x4C, mode == 3 (Golden Tile) | `sub_06023AA4(2)` == 0 (one pad): SFX 0x2E; else SFX 0xC, the exit to GameMain (no map) |
| +0x4D, not +0x4E | 2 PLAYERS with one pad: SFX 0x2E; else +0x4E = 1, +0x51 = P1 picked, SFX 0xC |
| +0x4E, START (+0x58 == 0), t >= 0x1F | SFX 0xC, +0x4F = 1, the fade (`sub_0602745A`), CG_MAP loaded, callback = MapMain_reg, SelSetPads |
| +0x4E, PASSWORD | hint 2, +0x50 = 1, cursor 0, entries cleared; 20 panel rows (`DbgPrint(14, 5 + i, 24 x char 3)`); SFX 0xC; mouse threshold 0x40 |

The cancel (`sub_06023F22(2)` == 0: B): +0x4C -> 0 (hint 0, SFX 0xF);
+0x4D without +0x4E -> 0 (hint 0); +0x4E -> 0 (hint 1); nothing open ->
SFX 0xF, the fade, CG_TITLE loaded, callback = TitleMain_reg(2, pad).
A 2 PLAYERS selection whose second pad disappears drops back (SFX 0x2E).

**SelSetPads** (`sub_0602F878`): 0x060A0D94 = 3 for Golden Tile or 2
PLAYERS, else the pad that picked (`sub_0605255C`).

**SelPassword**: the hold counter +0x5A over the four directions (both
pads): -1 idle, else += 1; the cursor moves when it is 0 or > 12 and a
multiple of 4 (and the stage is still 0): Left if cursor % 10 != 0,
Right if cursor % 10 != 9, Up if >= 10 (-10), Down if < 30 (+10); a
move resets the blink and plays SFX 7. B: no symbols -> the panel
closes (+0x50 = 0, hint 1, the 20 rows cleared, SFX 0xF, threshold
0x60); else the last symbol is removed (SFX 9). A / C (`sub_06023BE6(2,
0)`): fewer than three symbols and not on END -> the cursor's symbol
(definition cursor + 7) is appended, the third parks the cursor on END,
SFX 8; on END with t > 0x1E: the three symbols (0x06066750[cursor])
against the codes 0x060729DC[stage * 12 + mode * 4] for the 30 stages;
a match sets the stage, SFX 0xC and starts as START does; none: SFX
0x34.

## 4. The draw `sub_0602F504` (one record, bucket 6, LIFO: later submissions beneath)

In submission order: the password (when +0x50): the entered symbols at
(232 + 16 i, 56) with CMDCOLR 0x1000, the cursor (1) at (126 + 16 (c %
10), 94 + 24 (c / 10)) when `(-blink & 0x18) != 0` (24 frames lit in
32), the panel (54) at (104, 32); the players select: 56 / 57 (58 greyed
when 2 PLAYERS without a second pad) at (40, 24 + 40 item), 59 at (32,
56) without a second pad, the plate 55 at (32, 16); the stage select:
61 / 62 at (40, 128 + 40 item), the plate 60 at (32, 120); the rules text
(the mode's) at its table position when +0x4C; the lit picture at its
table position when +0x4C or +0x4D or the blink; the greyed Golden Tile
(6) at (152, 104) without a second pad; the hint 51 + n at (160, 216)
through its hot spot when `frames & 0x30` (48 lit in 64) and not
exiting.

The char-3 panel rows are a **half blend with black** (measured: the
picture's colours halved under them), unlike the boards' blank cell
(the dark-blue blend, docs/hud_boxes.md).

## 5. The port

- One controller port: 2 PLAYERS is greyed and denied, Golden Tile
  greyed and denied (docs/assets.md 2). Classic and Great Wall are
  ported (docs/greatwall.md); Beijing is denied at the first pick (SFX 0x2E) -- the debt
  register.
- The static parts (plates, panels, texts, the lit picture once
  confirmed) are composed into a layer the framebuffer restores from;
  the blinking parts draw each frame. The four rules texts are separate
  blobs unpacked on demand (23 KB each; the scene's RAM).
- The password panel sits 24 px further left than the original's x 104
  so its 208 px fit the 256-px screen (docs/assets.md 1).
- START and a matched password go to the map with the stage (docs/map.md);
  B from the grid returns to the title's ARCADE MODE.

## Open

- The scene's monitor rows at 0x0609E2A4.. (zeroed at registration) and
  `sub_06029526` were not traced; they carry no visible state.
- Who prints the char-3 rows the grid shows dimmed under BizHawk from the
  rules panel: the 9 rows are the text's, as read; the picture itself is
  not dimmed (measured).
