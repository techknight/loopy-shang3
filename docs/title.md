# The title screen (TitleMain, scene 0)

Power-on runs the Saturn BIOS (its licence screen), then the program's
backup-RAM message scene (MessMain, scene 8: "Select type of Backup RAM
to save game", left on a button) and TitleMain. The title pans up the
Great Wall photograph, flips in the logos, and offers ORIGINAL MODE
(the free mode, `docs/rules.md`), ARCADE MODE (SelMain) and OPTIONS
(ConfMain). Traced from the Ghidra export and the tracer listing;
verified under BizHawk with `bizhawk/title_probe.lua` (TitleMain's work
bytes logged as they change, shots every 15 frames). Port:
`platform/lp_scene_title.c`; art through `tools/sh_title.py`.

## 1. The scene (loader 0x0602B168, files 0x0602B1FC)

`CG_TITLE.BIN` (386,688 bytes) into 0x02100000: 21 definitions of the
256-colour set at +0 (0x06070364; 0xE480 bytes; the palette at +0x5E480)
and the NBG0 bitmap at +0xE480, **320 x 512 15-bit RGB** (`docs/gfx_engine.md`:
the title is the one scene whose NBG0 is an RGB bitmap; no other screen).
Priorities: sprites 7, NBG0 6.

| def | size | hot spot | use |
|---|---|---|---|
| 0 | 456x16 | 0, 0 | the trademark line (Copyright1's ticker) |
| 1 | 88x16 | 0, 0 | "Photographs by JTB Photo" (480 px behind it) |
| 2 | 160x16 | 0, 0 | "(c)1995 Activision" (Copyright3) |
| 3..9 | 16..208 x 8 | -w/2, -6 | the widening line before TRIPLE THREAT |
| 10 | 232x56 | -112, -54 | TRIPLE THREAT |
| 11 / 12 | 88x16 | -44, -8 | ARCADE MODE lit / unlit |
| 13 / 14 | 56x16 | -28, -8 | OPTIONS lit / unlit |
| 15 / 16 | 104x16 | -52, -8 | ORIGINAL MODE lit / unlit |
| 17 | 144x16 | -72, -8 | PRESS START BUTTON |
| 18 | 280x56 | -140, -28 | SHANGHAI: |
| 19 | 32x8 | -15, -2 | the menu cursor (a pair) |
| 20 | 112x24 | -56, -12 | ACTIVISION |

## 2. TitleMain_reg `sub_0602B22C(from, pad)` (work 0x30, pool E52C)

`0x0609E59D = 1`, `0x0609E590 = 0`, `0x0609E59E = 0`, scene 0, the free
mode 0x0609E5B0 = 0, the mode 0x0609E5A8 from the save (clamped to 3);
the scene change (`FUN_06021F70`), the pads, the mouse threshold
`sub_06023AE6(0, 0x60)`, **BGM 0x1B**; +0x14/+0x16/+0x18 = 0 (the
clocks), +0x1C = 0 (skip), +0x0E = 0 (exiting), +0x10 = 0 (the exit's
callback); the score records cleared (0x0609E5B4 = 0x0609E5AC = -1,
0x0609E5BA = 0x0609E5BE = -1); `sub_060273D2` (colour offset A from -31
to 0 over 0x1E). `from == 0` (power-on): state +0x1D = 0, item +0x1A =
0, NBG0's scroll 0x060A0E88 = (0, **272**, 0). Else (back from item
`from - 1`): item = from - 1, state = -1, scroll 0, colour offset A
ramped from the current to 0 over 12 frames, set B (NBG0) set to -31 and
ramped to -4 over 12.

Work: +0x0E exiting, +0x10 the scene after the fade, +0x14 t1 (frames),
+0x16 t2 (idle frames: reset by the menu, 2100 -> DemoMain), +0x18 t3
(the tickers' clock, counting from state 1), +0x1A the item, +0x1C skip,
+0x1D state (0 intro, 1 PRESS START, 2 menu, -1 returning), +0x1E from,
+0x1F the pad that pressed Start, +0x20/+0x28 the Copyright records,
+0x2C the Up/Down hold counter.

## 3. The frame 0x0602B428

```
t1 += 1 (& 0x7FFF); if state != 2: t2 += 1; if state != 0: t3 += 1 (each capped at 0x7FFF)
sub_06024188()                                    ; the RNG drawn once a frame
if state == 0:
    t1 == 390: BanriLogo_reg(w)                   ; TRIPLE THREAT
    t1 == 450: state = 1; Menu_reg; SunLogo_reg; MenuCur_reg; ShanLogo_reg;
               colour offset B: NBG0 = 0 then ramped to -4 over 12 frames (sub_060274D2 / sub_06027548)
    60 <= t1 <= 332: scroll y = 332 - t1          ; the pan, a pixel a frame, 272 -> 0
t3 == 50: +0x20 = Copyright1_reg; t3 == 658: +0x28 = Copyright3_reg; t3 == 1238: both killed; t3 == 1298: t3 = 0
menu (exiting == 0, state == 2; the pad +0x1F's counters 0x060A0D26 + pad * 0x1A):
    Up or Down held: +0x2C += 1 else -1; act when +0x2C == 0 or (> 12 and & 3 == 0):
        Up: item -= 1 (floor 0, SFX 6 when it moved); Down: item += 1 (cap 2, SFX 6); t2 = 0
    pick (sub_06023BE6(2, 0) == 0, or the C counter == 0): SFX 0xC (if no exit is set); exiting = sub_0602745A(1)
        (colour offset A to -31 over 0x28 + the sound fade), sub_0602749C (set B the same);
        item 0: 0x0609E5B0 = 1 (the free mode), pads = the one that pressed (0x060A0D92 & 1 ? 1 : 2),
                stage 0x0609E5B8 = 0, sub_0603201C (the game's files), +0x10 = GameMain_reg
        item 1: 0x0609E5B0 = 0, sub_0602E8B8 (CG_SEL), +0x10 = SelMain_reg
        item 2: sub_0602C56C (CG_CONF), +0x10 = ConfMain_reg(pad)
    (the debug flag 0x0609E599: the Test / End / Ending entries)
PRESS START (exiting == 0, t1 > 30, state == 1): Start (sub_06023B04(2) == 0) -> +0x1F = the pad, state = 2, SFX 1
menu cancel (state == 2): sub_06023F22(pad) == 0 (B) -> t2 = 0, state = 1, SFX 0xF
state == -1, or state == 0 with Start pressed: state = (from == 0 ? 1 : 2); EveDelAll(E544);
    skip = 1; BanriLogo, ShanLogo, Menu, SunLogo, MenuCur re-registered; scroll = 0;
    from == 0: the NBG0 dim as at t1 == 450
idle: t2 == 2100 -> the fade, +0x10 = DemoMain_reg (the attract)
exiting: when the fade record 0x0609ECE0 is done: sub_0602BB70 (pools E550/E544 freed, the
    task killed, 0x0609E55C = 1) and the callback +0x10
```

## 4. The sprite tasks (pool E544, bucket 7 -- LIFO: later registrations draw beneath)

- **BanriLogo** (reg `sub_0602BC56`, body 0x0602BD9C, work 0x68): type 2
  (a distorted quad) at (160, 132), id -1; the 3D state at +0x40: (0, 0,
  z **320.0**), the angles (+0x4C, +0x50, +0x54) = (**-64.0**, 0, 0):
  a quarter turn about the screen's x axis, edge-on; the sequence
  `sub_060293CC(+0x58, 0x060720F4)` = {3,2} {4,2} {5,2} {6,2} {7,2} {8,2}
  {9,2} {10,1} {10,0}: the seven line strips two frames each, then the
  logo, the 0-frame entry shown once and ending the sequence. States
  (0x06066308): 0 = the sequence (`sub_0602BE6C`; TitleMain's skip flag
  puts id 10 at once), then 1 = the angle += 4.0 a frame while negative
  (`sub_0602BEB8`). The skip flag zeroes the angle. Each frame the
  definition's corners go through `sub_06024644` (the rotation matrix of
  `sub_06024744` from the angles, then `sub_06024874`: screen = corner *
  320 / z', the request's (160, 132) added by the flush; wider than 504
  or taller than 255 collapses the quad). So: a line widening for 14
  frames at y 132, then TRIPLE THREAT hinging up from edge-on over 16
  frames.
- **ShanLogo** (`sub_0602BB9A`): definition 18 at (160, 48).
- **SunLogo** (`sub_0602BEEC`): definition 20 at (160, 151).
- **Menu** (`sub_0602BFB8`, body 0x0602C070): state != 2: PRESS START
  BUTTON (17) at (160, 187) unless the frame counter 0x0609E5C8 has bit
  4 set (a 16-frame blink) or TitleMain is exiting; state 2: ORIGINAL
  MODE at (160, 174), ARCADE MODE at (160, 189), OPTIONS at (160, 204),
  the item's definition the lit one (15 / 11 / 13), the others unlit.
- **MenuCur** (`sub_0602C1A0`, body 0x0602C254): in state 2, definition
  19 at (86, 176 + 15 * item) and (231, the same).
- **Copyright1** (`sub_0602C2A6`, body 0x0602C354): definition 0 from
  (320, 216) a pixel left a frame, definition 1 drawn 480 px to its
  right. **Copyright3** (`sub_0602C3D0`): definition 2 the same way. No
  hot spots.

## 5. The port

- Since 2026-09-13 the photograph is the VDP's second bitmap layer
  (`LP_VideoAux*`, platform/lp_video.c): a ring of 256 rows in the
  canvas's upper half (the split mode wraps each half on its own),
  refilled with the rows that enter as the pan moves and scrolled by the
  layer's register; the framebuffer above it holds the sprites over
  transparency, and the baked logos go into the photograph's rows and
  the ring. The pan had been a whole-surface restore and blit a frame.
- `LP_SceneTitle`: the photograph (cropped to 256 columns, quantised to
  209 entries after the sprites' 45; `tools/sh_title.py`) is the
  framebuffer's backdrop with the pan as `LP_FbBackdropScroll`; the
  sprites draw over it each frame; the logic runs at 60 Hz on the
  millisecond clock as the map does (a whole-screen restore a frame
  while the pan moves). TRIPLE THREAT's hinge is a trapezoid blit of the
  projected top and bottom edges (a rotation about x keeps rows
  horizontal). Colour offset A tints every entry, B the photograph's.
- Power-on boots into the title (`SCENE=` unset); `SCENE=classic` and
  `SCENE=gallery` still boot straight into those.
- The entry runs `sub_06022B00`: the backup record written when it
  changed (docs/save.md).
- Not ported: the backup-RAM message scene (the Loopy has one save
  device); DemoMain (the attract after 2100 idle frames) is
  docs/demo.md, ConfMain docs/config.md, SelMain docs/select.md. The
  title's mode from the demo count (count % 4) stays Classic in the
  port. The SHANGHAI: logo is
  280 px wide: `tools/sh_title.py` scales it to the 256-px screen
  (docs/assets.md 1).

- The port composes the three logos into the photograph's top rows once
  the pan is done and TRIPLE THREAT lies flat, and stops redrawing them:
  restoring and blitting them every frame made the tickers stutter on
  the SH-1. Their entries stay the sprites' (colour offset A).
- The XN-110 mouse has no Start button (the Saturn mouse has): a click
  on PRESS START, or during the intro, counts as Start (docs/assets.md).

## Open

- Which button confirms besides A and C: the C counter is tested
  separately at 0x0602B6BC (the pad's config table may map it); Start
  does not (`with_start` = 0), seen: Start in the menu did nothing in
  the probe until A was pressed.
- The mode 0x0609E5A8 read at registration (`sub_060522C4` on
  0x0609E5A2: the save's last mode?) -- SelMain's business.
