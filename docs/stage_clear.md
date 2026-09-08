# Stage clear: the picture reveal (Scroll + Stamp) and the exit to the map

Read from `build/a00.lst` (the bodies are pointer-called and absent from Ghidra's export)
and `build/decomp/all.c`. Conventions: `docs/disasm.md`; the draw request is `docs/present.md`
(record at work+0x10: +0x18 type, +0x1A bucket, +0x1C CMDCTRL, +0x1E CMDPMOD, +0x20 CMDCOLR,
+0x22 sprite id, +0x24/+0x28 x,y 16.16, +0x2C.. vertex offsets, +0x3C gouraud; `sub_06026108(req)`
submits; bucket 0 is the front, within a bucket the first request of a frame ends on top).
`memcpy_regs` = `sub_06052504(r1 dst, r2 src, r0 bytes)`; `sub_06052168(a, b)` = a / b (16.16).
The fades (colour offset sets A/B, `AutoColRamOffsetSet`, the tint `sub_06033B60`, `AutoColMixSet`)
are `docs/gfx_engine.md` "Fades". Sprite ids: CG_GAME 16-colour = 0x1D + def (`sh_game_def[id]`),
GARC = `u16 0x0609E498` (367) + def (`sh_garc_def`), the banner = `u16 0x0609E49A` (the stage
table's descA, 40x136, `sh_game_banner_lz`, definition 0x0606DE34 {40, 136, -20, -68, bank 1}).

**Sprite CMDCOLR** (VDP2 sprite type 7, `docs/present.md`): bits 14-12 = priority group 0..7
(PRISA..D: group 0 = 3, 1 = 7, 2..6 = 4, 7 = **0 = not displayed**), bits 11-9 = colour-calc group
0..7 (CCRSA..D, the `AutoColMixSet` masks 0x100 << group; ratio 0 = opaque, 0x1F = fully
transparent; the game's setup 0x06031D90 leaves groups 0..6 and NBG0/1/2 at 0x1F and group 7 at 0),
bits 8-0 = colour (bank << 4 | pixel). Colour calculation only applies to pixels whose CRAM colour
has bit 15 set (SPCCCS = 3), which is what lets a board drawn at ratio 0x1F stay opaque.

## Polarity of 0x0609E58E (corrects `docs/game.md`, `docs/rules.md` 270, `docs/gfx_engine.md` 394)

`sub_06032494` (GameMain_reg) at 0x06032646: `0x0609E58E = (0x0609E5B0 != 1 && mode != 3 &&
u32[0x06066C6C + stage*0x1C] == 0x0606EC24)` -- **1 = bonus stage** (the stage table's descA is
CG_BNS: stages 3, 6, 9, ... 27), **0 = a picture stage**. This matches the BizHawk dump (0 during
stage 1 with the picture tinted by entry 0 of 0x060671BE): `sub_06033B60` uses tint entry `mode`
when 0x0609E58E == 0 and entry 4 (5, -5, -15) when it is 1 (0x06033B88, source 0x060671D6).
Everything below that says "picture stage" is the 0x0609E58E == 0 branch.

## Timeline (1P Classic, picture stage; T0 = the frame `sub_06040786` returns 0 in state 1)

WaitExec/WaitEveExec fire when their counter, decremented once per run, is 0 on entry: n frames
after registration when the record lands after the registrant in the arena walk, n+1 when before
(first-fit, `docs/eve.md`) -- every "+n" below carries that +-1. S = the Scroll's registration frame.

| Frame | What happens |
|---|---|
| T0 | Classic `sub_0603EE34` state 1 -> 2, +0x50 = 0x5A; Message(5, 2) "Cleared"; BGM 0x14; both cursors' pick feedback (+0x14) = 0 |
| T0+91 | state 2 counter hits 0: state 8, `sub_06032F6A`, the mode task kills itself (+0x0D = 1). Timer stopped, cursors disabled + parked (20-frame slide), tint ramp 50 fr, colour-calc ramps 50 fr, Message cleared |
| T0+141 | `sub_060331CC`: GameMain +0x66 = 1 (Timer, TimerMask, Message stop drawing); NBG0, NBG1, NBG2 display off |
| T0+149 = S | `sub_06033202`: sprite CC group 0 ratio = 0; Scroll registered; WaitExec(360, `sub_06033270`) |
| S+1..S+20 | Scroll state 0: banner slides in from x 317.75 to 265.5 at y 24, only its top 11 px visible under the wipe mask |
| S+21..S+142 | Scroll state 1: the 40x8 strip and the mask move down 1 px/frame (y 31.5 -> 152.5): the banner is revealed top-down |
| S+142 | mask/strip stop; CC groups 3..7 = 10, 15, 20, 25, 30; six Stamp registrations scheduled |
| S+166, +170, +174, +178, +182 | Stamp ghosts (CC groups 7, 6, 5, 4, 3): each flies 10 frames from (256.5, 120.5) to (60.5, 208.5) shrinking from 500x254 to 104x32, then dies |
| S+186 | the real Stamp (CC group 0, opaque), same flight |
| S+196 | it lands: SFX 0x3D; S+197..S+220 the picture (RBG0 scroll) and the stamp bounce (sin, 3/2/1 px) |
| S+360 = T0+509 | `sub_06033270`: GameMain +0x0E = 1; colour offset A and B ramp to -31 over 0x28 frames, BGM fades 0x28; CG_MAP.BIN loads meanwhile |
| T0+549 | screen black; GameMain tears the pools down and jumps to `sub_0603339E`: stage += 1, `sub_0602FA88` (MapMain, BGM 0x15) |

The "Cleared" message (mode 2 = 128 frames, blanked 48..63 and 112..127) is cut at T0+91 by
`Message(-1, 0)`. Nothing has to vanish from the board: a clear means every tile is gone.

## 1. Classic state 2 (`sub_0603EE34`, 0x0603EE34)

`+0x52` state, `+0x50` counter. State 1 -> 2 at T0 sets +0x50 = 0x5A and every frame after does
`c = +0x50; +0x50 = c - 1; if c == 0 -> state 8, sub_06032F6A(), +0x0D = 1` -- the call is on the
91st frame after T0. (No moves / time-out use the same pattern with 300 and state 3.)

## 2. `sub_06032F6A` (0x06032F6A, T0+91)

```
if debug 0x0609E599 and hold counter u16 0x060A0D3C >= 0: stage 0x0609E5B8 = 0x1D   ; jump to the ending
if mode 0x0609E5A8 == 3: 0x0609E5C0 += 1; sub_06033270(); return                   ; Qingdao: no reveal
g = GameMain 0x0609E530; g+0x65 = 0xFF; g+0x0F = 1
if 0x0609E58E == 0:                                   ; picture stage only
    sub_0604FFEC(2, 4, 0)                             ; both cursors: input off
    sub_0604FFEC(2, 6, 0x14)                          ; slide duration 20
    sub_0604FFEC(2, 7)                                ; park off-screen
sub_06033B60(0, 0x32)                                 ; tint -> 0 over 50 frames (AutoColRamOffsetSet on RBG0's 256 entries)
if 0x0609E58E == 0:
    AutoColMixSet(0x11C, 0x32, -1, 0x1F)              ; sprite CC group 0 + NBG0/1/2: current -> 0x1F in 50 frames
    AutoColMixSet(0x200, 0x32, -1, 0x1F)              ; CC group 1
    AutoColMixSet(0x400, 0x32, -1, 0x1F)              ; CC group 2
else:
    AutoColMixSet(0x110, 0x32, -1, 0x1F)              ; bonus: CC group 0 + NBG2
sub_0603443A(0, 5, 0)                                 ; Timer stop (Qingdao also (1, 5, 0))
sub_06033F56(-1, 0)                                   ; Message off
WaitEveExec(0x32, sub_060331CC, g)
```

No BGM change here: the clear jingle 0x14 keeps playing (until the exit's sound fade). The tint
ramp is `sub_06033B60(0, frames)` = `AutoColRamOffsetSet((RBG0 bank & 0x7F) << 9, 0x100, frames, -1,
-1, from = tint[mode], to = 0, 0, 0)` -- the only call on the stage-clear path; the free mode calls
the same thing (section 8).

## 3. `sub_060331CC` (T0+141) and `sub_06033202` (T0+149)

`sub_060331CC(g)`: `g+0x66 = 1`; if picture stage: `sub_06025584 / 060255AC / 060255BA` (NBG0, NBG1,
NBG2 off: byte 0 of the SCL config structs 0x060A2164 / 21B0 / 21FC = 0 (0xFF = shown) and
`sub_060A5968(4 / 8 / 0x10, cfg)` -- the cursor
bitmap layers and the NBG2 frame/help/undo cells go dark; the sprite HUD stays); then
`WaitEveExec(8, sub_06033202, g)`.

`sub_06033202(g)`: `sub_06027FE4(0x100, 0)` (sprite CC group 0 back to ratio 0 = opaque, for the
Scroll/Stamp art); picture stage: `Scroll_reg()` then `WaitExec(360, sub_06033270)`; bonus stage:
`g+0x50 = BonusGame_reg()` (its own end calls `sub_06033270`, `docs/rules.md`).

## 4. Scroll (reg `sub_06035A3C` 0x06035A3C, body 0x06035B04, pool E544, work 0x4A8)

Work area (offsets from the record):

| Offset | Type | Meaning |
|---|---|---|
| +0x10 | request | type 0, bucket 7, CMDCTRL 0, CMDPMOD 0, CMDCOLR `(u16 0x0606DE3C = bank 1) << 4 \| 0x1000` = 0x1010 at reg; +0x22 = u16 0x0609E49A (banner); x, y = 0; +0x2C..+0x2F = 4 bytes from 0x0609E418 (bss, never written: (0, 0), so the banner's top-left is (x, y)); gouraud -1 |
| +0x40 | u8 | 0 = wipe running (draws 2 and 3 on), 1 = done |
| +0x42 | s16 | state -> 0x0606725C: 0 `sub_06035C38`, 1 `sub_06035C9A`, 2 `sub_06035D24` |
| +0x44 | s16 | state-2 frame counter (& 0x7FFF, unused) |
| +0x4C | s32 16.16 | wipe y: strip and mask position, 30.5 at reg |
| +0x54 | s32 16.16 | wipe end = 152.5 (24.5 + 128) |
| +0x49C | s16 | state-0 counter, 0x14 |
| +0x4A0 / +0x4A4 | s32 16.16 | state-0 steps: (265 - 320) / 20 = -2.75 px, (24 - 24) / 20 = 0 |

`sub_06035BD4` (reg): `+0x42 = 0; +0x49C = 20; x = 320.0; +0x4A0 = (0x1090000 - 0x1400000) / 20; x += 0.5;
y = 24.0; +0x4A4 = 0; y += 0.5; +0x4C = y + 6.0 = 30.5; +0x54 = y + 128.0 = 152.5`. Then `+0x40 = 0`.

Per frame (body 0x06035B04):

```
state[+0x42](w)                                   ; below; every state first writes y = 24.0
CMDCOLR &= 0x8FFF (-> 0x0010: priority group 0); id = banner; bucket = 7; submit    ; draw 1
if +0x40 == 0:
    id = GARC + 0x42; bucket = 6; y = +0x4C; submit                                 ; draw 2 (x unchanged)
    type = 1 (scaled); id = 0x41; bucket = 5; CMDCOLR |= 0x7000 (priority group 7)
    (+0x2C,+0x2E) = (0, 5); (+0x30,+0x32) = (40, 136); submit                       ; draw 3, at (x, +0x4C)
    type = 0; +0x2C..+0x32 = 0
state 0 (sub_06035C38): y = 24.0; +0x49C -= 1; x += +0x4A0; y += +0x4A4; if +0x49C == 0: +0x42 = 1
state 1 (sub_06035C9A): y = 24.0; +0x4C += 1.0; if +0x4C == +0x54:
        +0x40 = 1; +0x42 = 2; +0x44 = 0
        sub_06027FE4(0x800, 10); (0x1000, 15); (0x2000, 20); (0x4000, 25); (0x8000, 30)   ; CC groups 3..7
        WaitExec(0x18, sub_06035D6C) (0x1C, D72) (0x20, D78) (0x24, D7E) (0x28, D84) (0x2C, D8A)
state 2 (sub_06035D24): +0x44 = (+0x44 + 1) & 0x7FFF; y = 24.0
```

The step is added before the draw, so the banner is at x = 320.5 - 2.75k on Scroll frame k
(k = 1..20: 317.75 .. 265.5; VDP1 gets the integer part), then stays at 265.5 (x 265..304);
y = 24 (24..159). Draw 3 is the wipe mask: an 8x8 solid cell (`sh_game_def[0x41]`) scaled to the
rectangle (x, +0x4C + 5) .. (x + 40, +0x4C + 136); it overwrites the banner pixels in the VDP1
framebuffer and, being priority group 7 (priority 0), VDP2 shows the picture through it -- the port
should simply not draw the banner below `+0x4C + 5`. Draw 2 is the 40x8 GARC piece 0x42 (bank 1,
hot spot 0, 0: the wipe's edge highlight) at (x, +0x4C): fixed at y 30.5 during state 0, then
31.5 .. 152.5 during state 1's 122 frames (the last 2.5 banner rows stay covered until state 2
drops both draws). Scroll never kills itself; the scene teardown frees it.

Draw list:

| id | x, y | bucket | CMDCOLR | condition |
|---|---|---|---|---|
| banner u16 0x0609E49A (40x136) | x, 24 (+ 0x0609E418's 4 bytes = (0, 0)) | 7 | 0x0010 (pri group 0, bank 1) | always |
| GARC + 0x42 (40x8) | x, +0x4C | 6 | 0x0010 | +0x40 == 0 |
| 0x41 scaled, corners (0, 5) .. (40, 136) | x, +0x4C | 5 | 0x7010 (pri group 7 = invisible mask) | +0x40 == 0 |

## 5. Stamp (reg `sub_06035D90(bucket, cc)` 0x06035D90, body 0x06035EB8, pool E544, work 0xBC)

The six WaitExec thunks call `sub_06035D90(r4, r5)` with (7, 7), (6, 6), (5, 5), (4, 4), (3, 3) and
(2, 0): bucket = r4, colour-calc group = r5, `+0xB0 = r5` (0 = the real stamp). Work area:

| Offset | Type | Meaning |
|---|---|---|
| +0x10 | request | type 2 (distorted), bucket r4, CMDCTRL 0, CMDPMOD 0, CMDCOLR `r5 << 9 \| (u16 0x06069C9C = bank 9) << 4 \| 0x1000` (priority group 1, CC group r5); +0x22 = GARC + 0x22 (104x32, `sh_garc_def[0x22]`, hot spot -48, -12); +0x2C..+0x3B = 4 bytes each from 0x0609E418 +0/+4/+8/+0xC at reg (overwritten every frame); gouraud -1 |
| +0x40 | s16 | state -> 0x060672B8: 0 `sub_060360BE` (flight), 1 `sub_0603616A` (landed) |
| +0x42 | s16 | frame counter in state 1 |
| +0x44 | s16 | flight counter, 10 |
| +0x48 / +0x4C | s32 16.16 | position steps: (60 - 256) / 10 = -19.6, (208 - 120) / 10 = 8.8 |
| +0x50..+0x6C | 4 x (x, y) 16.16 | vertices A, B, C, D relative to (x, y): start (-250, -127) (250, -127) (250, 127) (-250, 127), each + 0.5 |
| +0x70..+0x8C | 4 x (x, y) 16.16 | vertex targets from the definition: (hx, hy) (hx + w - 1, hy) (hx + w - 1, hy + h - 1) (hx, hy + h - 1) = (-48, -12) (55, -12) (55, 19) (-48, 19) |
| +0x90..+0xAC | 4 x (x, y) 16.16 | vertex steps = (target - start) / 10 |
| +0xB0 | s16 | r5: 0 = the real stamp (survives), else a ghost |
| +0xB4 | s32 16.16 | bounce angle (256.0 = a full turn) |
| +0xB8 | s32 16.16 | last bounce offset (fed to RBG0 one frame late) |

Reg (`sub_06035F24`): `+0x40 = 0; +0x44 = 10; x = 256.0 + 0.5; y = 120.0 + 0.5`, the vertices,
targets and steps above, then the global bounce amplitude `0x0609E338 = u32 0x060672C4 = 4.0`.

Per frame:

```
state[+0x40](w)
for i in 0..3: (+0x2C + 4i, +0x2E + 4i) = (int(+0x50 + 8i), int(+0x54 + 8i))   ; 16.16 -> s16 (floor)
submit(+0x10)
state 0 (sub_060360BE): +0x44 -= 1; x += +0x48; y += +0x4C; every vertex += its step
    if +0x44 == 0: if +0xB0 != 0: +0x0D = 1 (ghost dies)
                   else: SFX sub_06022078(0x3D); +0x40 = 1; +0x42 = 0; +0xB4 = 0; +0xB8 = 0
state 1 (sub_0603616A): if 0x0609E338 == 0: return              ; still
    +0x42 += 1; +0xB4 += 4.0 (u32 0x060672C0)
    0x0609E338 += -0.125 (u32 0x060672C8); if < 0: = 0
    r = sin(+0xB4) * int(0x0609E338)                            ; sub_06010CA4: 16.16 sine, 1.0 = 0x10000
    ScrollRbg0 0x060A0EB8 = {0, +0xB8, 0}; +0xB8 = r            ; RBG0 scrolls by the previous frame's r
    y = 0xD0FFFF - r                                            ; 208.99 - r
```

Flight frame j (1..10, the first drawn frame is j = 1): position (256.5 - 19.6j, 120.5 + 8.8j),
vertex A (-249.5 + 20.2j, -126.5 + 11.5j), B (249.5 - 19.5j, same y), C (249.5 - 19.5j,
126.5 - 10.8j), D (-249.5 + 20.2j, same y). At j = 10 the floor gives A (-48, -12), B (54, -12),
C (54, 18), D (-48, 18) at (60, 208): the stamp rests at x 12..114, y 196..226 (one pixel short
of its 104x32 because of the +0.5 bias). Ghost k (k = 0..4, CC groups 7..3 = ratios 30, 25, 20, 15,
10) is registered 4k frames before the next, so up to three quads overlap on screen; the real one
(CC group 0, ratio 0) lands at S+196. Bounce: frames 1..8 amplitude 3, 9..16 = 2, 17..24 = 1,
then 0 forever (the amplitude underflows to 0 at frame 32 and the state exits early); angle
4.0/frame = 1/64 turn, so r = amp * sin(2*pi*k/64): the stamp and the whole picture move up by
r (max 3 px, the picture one frame behind).

Draw list (per Stamp task): GARC + 0x22 distorted to A..D at (x, y), bucket r4, CMDCOLR
`r5 << 9 | 0x1090`, every frame while alive.

## 6. The HUD meanwhile

- Timer (`docs/hud_timer.md`): stopped at T0+91 (op 5, +0x56 = 0); from T0+141 `if (0x0609E58E ==
  0 && g+0x66) return` -- frozen and not drawn (bar, digits, background). TimerMask the same.
- Message: hidden while g+0x66 (0x06033EB0) -- and cleared at T0+91 anyway.
- Score, TopScore, HelpBox, BackBox, TimerLamp: no +0x66 test; they keep drawing at their places
  (CC-group-0 art with CRAM bit 15 fades to transparent over T0+91..T0+141; the rest stays opaque).
- PlCur: input off and parked off-screen from T0+91 (20-frame slide); its NBG0/NBG1 layers are
  switched off at T0+141.
- RBG0 (the picture): tint ramps to 0 over T0+91..T0+141, i.e. the picture reaches full colour
  9 frames before the banner appears; the colour-offset set B stays 0 until the exit.
- The mode task is gone from T0+91 (its PaiMove records stay, drawing nothing).

## 7. `sub_06033270` (0x06033270): the next scene

```
g+0x0E = 1                                           ; GameMain: leave when fade A is idle
if stage 0x0609E5B8 == 0x1D:                         ; the ending
    AutoColMixSet(0xFF00, 0x1E, 0, 0x1F); WaitExec(0x1E, sub_06033366: 0x0609ECE0 = 0); 0x0609ECE0 = 1
else:
    sub_0602745A()                                   ; colour offset A (sprites + NBG0..3) current -> -31 in 0x28, BGM fade 0x28
    sub_0602749C()                                   ; colour offset B (RBG0) -> -31 in 0x28
if g+0x67 (game over):
    mode != 3 and g+0x6E == 0: g+0x10 = sub_0603336E (save scores sub_060336F8, ranking sub_0603360C, RankNaming sub_0602D9EC(1)); sub_0602D99C (load CG_RANK)
    else:                      g+0x10 = 0x06033380 (TitleMain_reg(0)); sub_0602B1FC (load the title)
elif mode == 3:                g+0x10 = sub_060333C6 (next Qingdao layout); sub_0603201C (reload CG_GAME)
elif stage == 0x1D:            g+0x10 = sub_060333B2 (stage += 1, EndMain_reg); sub_06030A42 (load CG_END)
else:                          g+0x10 = sub_0603339E; sub_0602FA58()      ; load CG_MAP.BIN to 0x02470000
```

`sub_0602FA58` reads the file synchronously, stepping a frame (`FUN_060216E4`: V-blank wait +
present) between CD polls while 0x0609ECE0 is active, so no task runs during the load: the last
submitted VDP1 list (banner, stamp, HUD over the picture) stays while the two colour offsets
step towards -31. GameMain's body (0x06032908) leaves when `+0x0E && 0x0609ECE0 == 0`, i.e. on the
first frame after the 0x28-frame fade A ends (0x0609ECE0 is cleared by the stepper), tears the
pools down (`sub_0603345E`) and jumps to `sub_0603339E`: `sub_060336F8` (scores, help and undo
counts to 0x060A24B4.. for the next stage), `0x0609E5B8 += 1`, `sub_0602FA88` (MapMain, BGM 0x15).
The last game frame is therefore black: both offsets at -31 = every channel minus 248. The port
stops at the map.

## 8. Free mode (`sub_0603F470`)

State 1 -> 2 with +0x50 = 0x78, Message(5, 2), BGM 0x14; 121 frames later (0x0603F6CA) state 4:
`Message(6, -1)` (136x16, until replaced) and `sub_06033B60(0, 0x32)` -- r5 = 0x32, so the reveal
ramp is the same 50 frames (Ghidra's `r2` is just the frame count 0x32). No HUD fade, no NBG
switch-off, no Scroll or Stamp: the picture untints under the empty board with the message and
LeftPai still shown. State 4 waits for Start on either pad (`sub_06023B04(0/1) == 0`; the debug
+0x56 flag instead returns to state 1 with Message(-1)); then state 5 = `sub_0603E8A4(2, pad)`:
WinBox(2) +0x15B = pad, the in-game menu opens (`docs/rules.md` "Free mode"), and its "next stage"
item does the stage change.

## Open

- Which HUD colours carry CRAM bit 15 (and so fade with the CC ramps) is not listed here; the
  StageBoard's intro fade uses the same mechanism, so the port's palette data already decides it.
- The colour-calc ratios 10..30 set for groups 3..7 at S+142 only matter for the ghost stamps
  (and the invisible mask); whether the ghosts read as a motion trail or as darker copies depends
  on bank 9's palette entries -- render GARC 0x22 with bank 9, CC groups 7..3 to check.
- GameMain +0x65 = 0xFF and +0x0F = 1 at T0+91 (also on the game-over path): readers not traced.
- Debug: 0x0609E599 with the hold counter u16 0x060A0D3C >= 0 forces stage 0x1D (the ending) at
  the clear; `docs/input.md` for which button that is.
- The bonus-stage branch (`sub_06032D34` sets SFCCMD bits 5-4 = 1 for NBG2 at "go"; `BonusGame_reg`
  after the clear) is not covered; `docs/rules.md`.
- The WaitExec +-1 frame: settle it by dumping the arena order once in BizHawk.
