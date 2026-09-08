# The ranking screen (RankMain, RankNaming; scene 4)

After a game over in the stage game (not the free mode, not Qingdao),
`sub_06033270`'s game-over branch `sub_0603336E` saves the carried
scores (`sub_060336F8`), updates the mode's ranking (`sub_0603360C`) and
runs RankMain with the naming (`sub_0602D9EC(1)`): the five entries over
CG_RANK's picture, the new entry's name typed by the player, then the
title from its intro. Traced from the Ghidra export and the tracer
listing; verified under BizHawk with `bizhawk/rank_probe.lua` (the score
and the timer poked, the naming scripted, the work logged). Port:
`platform/lp_scene_rank.c`, `LP_GameRankInsert` (platform/lp_game.c);
art through `tools/sh_rank.py`.

## 1. The scene (loader 0x0602D8F4, files `sub_0602D99C`)

`CG_RANK.BIN` (102,656 bytes) into 0x02330000: 60 definitions of the
32k_256 set at +0 (0x06070A64; the palette at +0x18D00, converted to RGB
by the loader) and the NBG0 picture at +0x8300 (304x224 8bpp, palette
+0x18F00) placed at screen (8, 8). Priorities: NBG3 7, NBG2 6, sprites
5, NBG0 4, NBG1 3, RBG0 2. Gouraud tables 0 and 1 from 0x0606660E
(player 1: an offset of about -8 red, -8 green, +15 blue) and 0x06066616
(player 2: +10, -4, +6) (`sub_0602D9B2`).

| def | size | use |
|---|---|---|
| 0 / 1 / 2 | 128x32, 208x32, 224x32 | BEIJING / CLASSIC SHANGHAI / THE GREAT WALL |
| 3..12 | 8x16 | the small digits (the seconds) |
| 13..22 | 16x16 | the text font's 0..9 |
| 23..48 | 16x16 | A..Z |
| 49 / 50 / 51 | 16x16 | ? / ! / . |
| 52 / 53 | 16x16 | END (>) / backspace (<) |
| 54 / 55 | 32x16 | 1P / 2P |
| 56 / 57 / 58 / 59 | 32..48x16 | NAME / RANK / SCORE / STAGE |

The text font 0x060664E4 maps an ASCII code to a definition ('0'..'9'
-> 13.., 'A'..'Z' -> 23.., '!' 50, '.' 51, '<' 53, '>' 52, '?' 49); the
name map 0x060665E4 is the naming's character list: code 0 = ' ', 1..26
= A..Z, 27..36 = 0..9, 37 !, 38 ?, 39 ., 40 = <, 41 = >.

## 2. The ranking update `sub_0603360C`

The mode's table (0x060A0DA4 + mode * 0x3C, five 12-byte entries {u32
score, char name[4], s16 stage + 1, u8 player}) has every entry's
player byte set to 0xFF; per active pad an entry {Score(p), "", stage +
1, p} is insertion-sorted in (`sub_0602E5EA`: from the end, past the
entries with a smaller score, so below equal scores); then
`sub_0602E734(p, mode)` finds the entry carrying player p, marks it 0xFF
and returns its rank + 1 into the input struct's +0x17 (0x0609E4BB /
0x0609E4D7): 0 = the score did not rank. The name bytes stay zero
until RankNaming writes them.

## 3. RankMain_reg `sub_0602D9EC(naming)` (work 0x50, pool E52C)

Scene 4; the scene change; **BGM 0x13**; +0x40 = 0 (exiting), +0x4A = 0
(the clock), +0x4C = 0 (names being typed), **+0x4E = 3660** (the
limit, 61 seconds); the request: definition 0x06066544 = 13 (a
placeholder). With `naming`: RankNaming_reg(work, 0, rank + 1) for
player 1 when 0x0609E4BB != 0 (+0x4C += 1), the same for player 2
(0x0609E4D7); if any: **+0x4A = 60**. The pads on; `sub_060273D2`
(colour offset A from -31 over 0x1E).

Frame (0x0602DBBC): if +0x4C == 0: +0x4A += 1 (& 0x7FFF). +0x4E -= 1.
The draw. If +0x4A > 30 and +0x4C == 0 and a pick (`sub_06023BE6(2,
1)`: A, C or Start) and not exiting: exiting, `sub_0602745A` (the fade
and the sound fade), the callback = TitleMain_reg(0, 0), CG_TITLE
loaded. If not exiting and +0x4A == 300: the same. When the fade record
ends: the pools freed, the callback. So the table shows for 300 frames
(240 after a naming), or until a pick after 30.

## 4. The draw `sub_0602DC8C` (hot spots applied)

The mode's title (Classic 1, Great Wall 2, Beijing 0) at (160, 49);
RANK at (48, 78), SCORE (112, 78), NAME (200, 78), STAGE (264, 78); for
i in 0..4 at y = 102 + 24 i: the rank (`fmt(1, i + 1)`) at x 48, the
score (`fmt(8)`) from 40, the name (entry + 4) from 184, the stage: 0x1F
-> "ALL" at 248, < 10 one digit at 264, else two from 256; the text
through `sub_0602890E` with the font, 16 px apart. The row whose rank is
a player's new entry draws with CMDPMOD's gouraud bit and that player's
table (0 / 1); once the entry's name is written the bit is cleared on
the frames with 0x0609E5C8 bit 1 set (a 2-frame flicker). With +0x4E >= 0
and +0x4C: the seconds (+0x4E / 60) in the small digits at (280, 57)
(the tens) and (289, 57).

## 5. RankNaming (reg `sub_0602E13C(main, player, rank + 1)`, body 0x0602E248, work 0x58)

+0x4A..+0x4D the four slots' codes (slot 0 starts at 1 = A, the rest
0), +0x50 the slot, +0x52 the hold counter. Frame, on the player's pad
(0x060A0D26 / 0x060A0D40):

```
Left and Right both idle: held = -1; else held += 1
held == 0, or held > 12 and held % 4 == 0:
    slot != 3: Left: code = (code == 1 ? 41 : code - 1); Right: code = (code == 41 ? 1 : code + 1); SFX 7
    slot == 3: Left or Right: code = (code == 40 ? 41 : 40); SFX 7            ; < and > toggle
pick (sub_06023BE6(player, 0) == 0), or every frame once the limit +0x4E < 0:
    code == 41 (>) or the limit passed: the finish --
        a < or > in the slot becomes 0; slot 0 still at its A with time left: the name "..." (code 38 x3);
        {S, E, X} -> {S, F, X}; entry name[i] = map[code[i]] for i < 3, name[3] = 0;
        SFX 0xC if the limit > 0; RankMain's +0x4C -= 1; the task ends
    code == 40 (<): slot != 0: code[slot] = 0, slot -= 1, SFX 9
    else: slot += 1; slot == 3: code[3] = 41 (>); a slot at 0 becomes 1 (A); SFX 8
B (sub_06023F22): slot != 0: code[slot] = 0, slot -= 1, SFX 9
```

Draw: the four slots' glyphs (the font over the map) at (184 + 16 i,
102 + 24 (rank - 1)) with the gouraud bit; the current slot's table
alternates 0 / 1 on 0x0609E5C8 bit 1 (a blue / red flicker), the others
use the player's.

## 6. The port

- `LP_GameRankInsert` at the game over (the classic scene's `over.done`):
  the entry into `lp_game.rank[mode]`, `lp_game.new_rank` the rank + 1.
  The tables come from the cartridge SRAM at power-on (the program's
  defaults on a fresh cartridge) and go back to it at the title's entry
  (docs/save.md).
- `LP_SceneRank`: the picture as the backdrop (rows 8..231 of the
  screen, cropped to columns 24..279), every sprite drawn each frame,
  the gouraud tints as palette copies of the letters' colours
  (`sh_rank_tint`), the logic on the 60 Hz clock. One pad: player 1's
  naming only.
- Deviations (docs/assets.md 1): the picture loses 24 columns each side
  (its border), the seconds sit 8 px further left.
- The debug build's R tap (the two-second timer) also adds 20000 to the
  score, so the naming can be reached.

## Open

- The demo's use of the same scene (`sub_0602D9EC(0)` after DemoMain:
  the table without a naming) -- the attract is not ported.
- `sub_060336F8`'s carried values (0x060A24B4..).
