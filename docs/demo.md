# The attract demo (DemoMain, scene 3)

The title left idle for 2100 frames (35 s) fades into the attract: the
stage game itself (GameMain under the demo flag) building a board while
PUSH START BUTTON blinks, then the ranking's table and the title again.
Traced from the Ghidra export and the tracer listing (`sub_0602D4BC`,
0x0602D5A8, `sub_0602D7CC`, 0x0602D8B4, `sub_0602D774`). Port: in
`platform/lp_scene_classic.c` (DemoFrame / DemoMessDraw) with
`LP_NEXT_DEMO` from the title.

## 1. DemoMain_reg `sub_0602D4BC` (work 0x1C, pool E52C)

The free mode off (0x0609E5B0 = 0), **the demo flag 0x0609E59E = 1**,
the stage 0x0609E5B8 = RNG * 9 >> 16 (0..8; Qingdao: 0x0609E5BC = RNG *
18 >> 16), then **GameMain_reg** (`sub_06032494`): the real game scene.
Then the task (scene 3), a DemoMess sprite task, +0x0E = 0 (t), +0x18
= 0 (t2), +0x10 = 0 (exiting).

Under the demo flag GameMain_reg skips the furthest-stage update and,
instead of copying the options, takes the tile animations on, the tile
set = (count / 4) % 3 and the cursor style = (count % 4) % 3 from the
demo count 0x0609E5A2; the pad reader `sub_0602374C` forces every
counter to the long-released state (the game and the cursor see no
input). TitleMain_reg sets the mode from the same count (count % 4:
the four games in turn) and clears the flag.

## 2. The frame 0x0602D5A8

```
t += 1
if 0 <= cursor x (0x0609E4A4, 16.16) < 320: t2 += 1
sub_0604FFEC(2, 4, 0)                         ; the cursor's input off, every frame
if t > 30 and not exiting:
    Start pressed on either pad (the second counter block 0x060A22E0 / 0x060A22FA, +8),
    or the debug flag's pick / cancel:
        exiting = 1; pad = (0x060A0D92 == 2); the fades sub_0602745A / sub_0602749C;
        callback = sub_0602D75C = TitleMain_reg(1, pad); sub_0602B1FC (CG_TITLE)
if not exiting and t2 == 180:
    exiting = 1; the fades; callback = sub_0602D76E = RankMain(0) (sub_0602D9EC(0): the
    table, no naming), CG_RANK loaded (Qingdao: the title instead)
exiting and the fade done (0x0609ECE0): 0x0609E5A2 += 1; sub_0602D774 (the flag off,
    pools E550 / E538 / E544 freed, the scene mains killed); the callback
```

**DemoMess** (reg `sub_0602D7CC`, body 0x0602D8B4, work 0x44, pool
E544): GARC definition 0x21 (PUSH START BUTTON, 144x16, its own bank)
at (160, 187) through its hot spot (171 in Qingdao); submitted while
GameMain's +0x6C is set (`sub_06032A40`, the frame the deal starts),
the frame counter's bit 4 is set (16 frames on, 16 off) and DemoMain is
not exiting.

Measured: the cursor leaves its parking place when the mode's build-up
ends and t2 starts counting as it enters the screen, so the demo lasts
the deal and build-up plus three seconds.

## 3. The port

- The title's idle clock at 2100 fades into `LP_NEXT_DEMO`; the main
  loop sets the flag, draws the stage and runs the classic scene, which
  handles DemoMain's frame after the game's and DemoMess after the
  cursor; at the exit the flag clears, the count advances and the
  ranking (no entry inserted, `new_rank` 0) or the title (from 1: the
  menu on ORIGINAL MODE) follows.
- The pad's counters are forced to the long-released state before the
  game sees them; DemoFrame reads Start from the hold counters itself.
- Only Classic is ported, so every demo shows Classic; the count still
  cycles the tile set and the cursor style as the original's does
  (docs/assets.md).
