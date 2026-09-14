# HUD messages and boards: Message, HelpBox/BackBox, StageBoard, Pause/Continue/TryAgain, WinBox

Read from `build/a00.lst` (the bodies are pointer-called and absent from Ghidra's export) and
`build/decomp/all.c` (registrations, helpers). Sprite art was rendered from the disc to name the
pieces; wording marked "inferred" was read off the pixels. Conventions: `docs/disasm.md`; the draw
request is `docs/present.md` (record at work+0x10: +0x18 type, +0x1A bucket, +0x1C CMDCTRL, +0x1E
CMDPMOD, +0x20 CMDCOLR, +0x22 sprite id, +0x24/+0x28 x,y 16.16, +0x2C.. vertex offsets, +0x3C
gouraud); `sub_06026108(req)` submits. `memcpy_regs` = `sub_06052504(r1 dst, r2 src, r0 bytes)`:
every board copies **4 bytes** from `def+4` (hx, hy) into +0x2C/+0x2E, so a normal sprite is drawn
at (x + hx, y + hy) = centred art.

## Overview

| Set | Definitions (16 B: w, h, hx, hy, bank, 0, off) | Sprite id | Used by |
|---|---|---|---|
| CG_GAME 16-colour | 0x060690C4 (155) | 0x1D + def | Message |
| GARC (`CG_GARC`, loaded by 0x06032278) | 0x06069A74 (67) | `u16 0x0609E498` + def (the next free id at load) | StageBoard, boards |
| GORG (`CG_GORG`) | 0x0606E1F4 (19, 256-col) / 0x0606E324 (124, 16-col) | `u16 0x0609E4A0` / `0x0609E4A2` + def | WinBox(2) |
| NBG2 cells | 0x0606F884 (56; w, h in px, `off` into CG_GKEEP pattern names) | -- | HelpBox, BackBox |

CMDCOLR for a 16-colour piece is `def.bank << 4 | K`, K = 0x1000 (Message, pause/continue/try-again)
or 0x0E00 (StageBoard): the 16-colour palette number inside the sprite CRAM bank
(`docs/gfx_engine.md` 2). Buckets: Message 6, the boards 0 (the front), WinBox 1 and the WinBox(2)
menu 3/4; within a bucket the list is LIFO, so the first request of a frame ends on top.

Input (`docs/input.md`, `docs/cursor.md`): hold counters 0x060A0D26 (P1) / 0x060A0D40 (P2), +4 Down,
+6 Up; a counter of **0 = pressed this frame**. `sub_06023BE6(pad, s)` = the pick buttons (A/C, plus
Start when s = 1), `sub_06023F22(pad)` = the cancel buttons, `sub_06023B04(pad)` = Start; pad 2 =
either pad; all return the smallest counter, so `== 0` is "pressed now", > 0 held, -1 not held.
Cursor API `sub_0604FFEC(player, cmd, ...)`: 2 = both cursors, cmd 3 slide to (x, y), 4 enable flag,
6 slide duration, 7 park off-screen.

Every board returns its result in its record's **+0x48** (s8: 0 = still open, n = item n+1 chosen,
-1 = cancelled) and clears its "open" byte in GameMain (+0x68 pause, +0x69 reset, +0x6A continue,
+0x6B try-again) before setting its own kill byte (+0x0D). GameMain reads +0x48 through
`sub_060368FC` (pause, +0x54), `sub_06036BF2` (reset, +0x58), `sub_06037038` (continue, +0x5C),
`sub_06037328` (try-again, +0x60); all return -1 (continue: 0) when the record is absent or
0x0609E5B0 != 0.

## 1. Message (`sub_06033F56(msg, mode)`; task 0x06033EA6, reg `sub_06033D9C(gameMain)`, work 0x4C)

| Offset | Type | Meaning |
|---|---|---|
| +0x10 | request | type 0, bucket **6**, CMDCTRL 0, CMDPMOD 0, CMDCOLR `u16 0x0606931C (= 0xB) << 4 \| 0x1000` = **0x10B0**, x = **160**, y = **226** (stage game) / **220** (free mode, 0x0609E5B0) / **188** (Qingdao); +0x2C..+0x2F from 0x0609E418 (4 bytes, overwritten per draw); gouraud -1 |
| +0x40 | u32 | GameMain record |
| +0x44 | s16 | message id, -1 = none |
| +0x46 | s16 | frame counter (reset by the API) |
| +0x48 | s16 | time in 64-frame units, -1 = until replaced |

API: `+0x44 = msg; +0x46 = 0; +0x48 = mode`. Body, per frame:

```
g = +0x40; if g+0x66 (cleared) or g+0x67 (game over): return      ; hidden, counter frozen
if msg == -1: return
if time != -1 and (counter & 0x3F) == 0:
    time -= 1; if time < 0: msg = -1; time = 0; return
if (counter & 0x30) != 0x30:                                        ; shown 48 of every 64 frames
    +0x22 = 0x42 + msg; (+0x2C,+0x2E) = def[0x25 + msg].(hx, hy); submit(+0x10)
counter = (counter + 1) & 0x7FFF
```

So mode n shows the message for exactly 64n frames (n = 2: frames 0..127, blanked at 48..63 and
112..127), mode 0 shows nothing, mode -1 stays until another call. The sprite is `0x42 + msg` drawn
at (160 + hx, y + hy):

| msg | id | size | callers -> (msg, mode) | meaning |
|---|---|---|---|---|
| 0 | 0x42 | 144x16 | shuffle/scatter done: Classic 0x06041232, Greatwall 0x06043EC6, Beijing 0x06048A1C, Qingdao 0x0604CAC8 (0, 2) | 128 frames after a shuffle |
| 1 | 0x43 | 80x16 | QingdaoJudge 0x0603888C (1, 0) | 5 glyphs ("RACE!", inferred); mode 0 -> never visible as coded (Open) |
| 2 | 0x44 | 96x16 | time out: Classic 0x0603F0A4, Greatwall 0x06041F9E, Beijing 0x0604529A (2, -1) | "Time up" |
| 3 | 0x45 | 104x16 | no moves: Classic 0x0603F016, Greatwall 0x06041F2E, Beijing 0x06045A9A / 0x0604522E, Qingdao 0x0604A3B0 / 0x0604AC40 (3, -1) | "No moves" |
| 4 | 0x46 | 8x8 blank | none | unused |
| 5 | 0x47 | 88x16 | cleared: free-mode Classic 0x0603F662, Greatwall 0x06041EEE / 0x06042614, Beijing 0x06045A60 / 0x060451EE (5, 2); stage Classic 0x0603EFDE (5, r2 -- Open) | "Cleared" |
| 6 | 0x48 | 136x16 | free mode, dead board: Classic 0x0603F6D2, Greatwall 0x060426CC, Beijing 0x06045B1C, Qingdao 0x0604AE1C (6, -1) | until Start |
| 7 / 8 | 0x49 / 0x4A | 104x16 | QingdaoJudge 0x0603883E (7, 1) / 0x06038878 (8, 1); Qingdao 0x0604C902 / 0x0604C922 (7/8, -1) | player 1 / player 2 wins (the art differs by one glyph) |
| -1 | | | GameMain 0x06033058, WinBox(2) x6, every continue/restart path (-1, 0) | clear |

The script-font wording of 0, 2, 3, 5, 6 was not transcribed (Open); the port can show its own text
of the same size at the same place.

The port composes the message into the board image and recomposes its
rectangle only when what shows changes (the id, the 48-of-64 blink, the
clear's hide), so a frame with the message up costs nothing extra
(2026-09-13: drawing it every frame slowed the console's frame).

## 2. HelpBox (`sub_06034CF6`, task 0x06034BE8, reg `sub_06034A74(p)`) and BackBox (`sub_06035272`, 0x06035164, `sub_06034FF0(p)`), work 0x1C

Not sprites: **NBG2 cells** written with `sub_06026E1C(def, 0x0606FD64, 0, 1, vram, 0x02320000)`,
which copies the def's (w/8) x (h/8) pattern-name words from CG_GKEEP + off into VRAM (row pitch
0x100 = 64 cells), each `(pn | 0x10000000) + 2`. Cell (col, row) is at `0x25E18000 + row*0x100 +
col*4` (`docs/gfx_engine.md` 6); pixel = (col*8, row*8) at NBG2 scroll 0.

| Offset | Type | Meaning |
|---|---|---|
| +0x0E | s16 | player 0/1; **-1** when bit (1 << p) of 0x060A0D94 is clear -> the task draws nothing |
| +0x10 | s16 | count |
| +0x12 | s16 | count last drawn (-1) |
| +0x14 | s16 | max = `u16 0x060A24AA` (help) / `0x060A24AE` (back), both **3** (`sub_06021CE4` at boot) |
| +0x16 | s16 | max last drawn (-1) |
| +0x18 | u32 | VRAM address of the first count pip |

Registration writes the label once, then per frame: `if p < 0 or (count == +0x12 and max == +0x16)
return; remember; for i < count: pip(filled) at +0x18 + dir*4*i; for i in count..max-1: pip(empty)`.
P1 uses defs 0x18 filled / 0x17 empty with dir = +1 (rightwards); P2 uses 0x1C / 0x1B with dir = -1.
Labels are 32x8 (4 cells): 0x15 help P1, 0x19 help P2, 0x16 back P1, 0x1A back P2 (P2 variants
mirrored). Both bodies are identical code.

| Box | Mode | P1 label (col,row) | P1 pips from | P2 label | P2 pips from (leftwards) |
|---|---|---|---|---|---|
| Help | 0-2 | 0x25E19A04 (1, 26) | 0x25E19A14 (5, 26) | 0x25E19A8C (35, 26) | 0x25E19A88 (34, 26) |
| Help | Qingdao | 0x25E19B08 (2, 27) | 0x25E19B18 (6, 27) | 0x25E19B88 (34, 27) | 0x25E19B84 (33, 27) |
| Back | 0-2 | 0x25E19B04 (1, 27) | 0x25E19B14 (5, 27) | 0x25E19B8C (35, 27) | 0x25E19B88 (34, 27) |
| Back | Qingdao | 0x25E19B2C (11, 27) | 0x25E19B3C (15, 27) | 0x25E19B64 (25, 27) | 0x25E19B60 (24, 27) |

API `(p, op, v)`, keyed on GameMain +0x30/+0x34 (help) or +0x38/+0x3C (back); returns 0 when the
record is missing, in the free mode (0x0609E5B0) or with option 0x060A0D98 == 0:

- 0 get; 1 set `min(v, max)`; 2 refill `= max` (ops 0..2 return the count).
- 3 add v, clamped 0..max, **SFX 0xB** (help) / **0xE** (back). The mode tasks consume with `(p, 3,
  -1)` (Classic `sub_06040D5C` 0x06040DC0, after `(p, 4)` and `(p, 0) > 0`; an empty box gives SFX
  0x2E).
- 4 cursor over the box: `cx = (cursor.x >> 16) / 8`, `cy = (cursor.y >> 16) / 8` from the input
  struct 0x0609E4A4 / 0x0609E4C0 (+0 x, +4 y): help P1 `1 <= cx < 8, cy == 26`, P2 `32 <= cx < 39,
  cy == 26`; Qingdao P1 `2 <= cx < 9, cy == 27`, P2 `31 <= cx < 38, cy == 27`. Back P1 `1 <= cx < 8,
  cy == 27`, P2 `32 <= cx < 39, cy == 27`; Qingdao P1 `11 <= cx < 18`, P2 `22 <= cx < 29`, cy == 27.
  (The label's 4 cells plus the 3 pips.)
- 5 "take one" animation (count != 0): `sub_0604FFEC(2, 6, -6)`, then `sub_0604FFEC(p, 3, x, y)`
  slides the cursor onto the last filled pip, **SFX 0x32**. (x, y): help P1 `((count+4)*8+4, 211)`,
  P2 `((36-count)*8-5, 211)`; Qingdao P1 `((count+5)*8+4, 219)`, P2 `((35-count)*8-5, 219)`. Back P1
  `((count+4)*8+4, 219)`, P2 `((36-count)*8-5, 219)`; Qingdao P1 `((count+14)*8+4, 219)`, P2
  `((26-count)*8-5, 219)`. Called by Classic 0x06040CE2 / 0x06040CF8 on the click flags of the pick
  routine.

No refill animation exists: op 2 just sets the count and the pips redraw next frame. Stage start:
`sub_0603376E` restores `(p, 1, v)` from 0x060A24B4..; BonusGame rewards `(p, 3, n)` (0x0604EC4A /
0x0604EC62).

## 3. StageBoard (task 0x060362E6, reg `sub_060361F2(gameMain)`, work 0x50)

Registered by GameMain state 0 at frame 3 (0x060329B2, right after `sub_06032032` loads the stage
art). No input. Killed by the task itself when GameMain +0x64 != 0, which `sub_06032A40` (the HUD
registration, frame 0x6E + 0x1E = 140; free mode 130; build flag 0x50 + 0x1E) sets, so it is on
screen for frames 3..~140 of the intro. The 40x136 banner is **not** this task's (its id `u16
0x0609E49A` is drawn by Scroll, 0x06035AA4).

| Offset | Meaning |
|---|---|
| +0x10 | request: type 0, bucket **0**, CMDCOLR at reg = def[0x2D].bank << 4, gouraud -1 |
| +0x40 | GameMain; +0x44 frame counter (& 0x7FFF, unused) |
| +0x48 | word table: 0x060672CC (10 bytes = 5 u16 per stage, 0-terminated) or 0x060673F8 (Qingdao, per round) |
| +0x4C | index: stage 0x0609E5B8 or round 0x0609E5C0 |

Per frame (all GARC ids = `0x0609E498 + def`, CMDCOLR = `bank << 4 | 0x0E00`):

```
n = words in entry (stop at 0, max 5); slot = 160 / n; x = 0x50 + slot/2
for i < n: draw def w[i] (32x32 glyph) at (x, 0x70); x += slot
draw def 0x2D (224x64 plate, bank 14) at (0xA0, 0x6F)
big = (index+1 >= 10); draw def 0x40 "STAGE" (Qingdao: 0x3F "ROUND"; 40x16) at (0x98 - 4*big, 0x90)
x = 0x98 - 4*big + 0x20; if big: draw def 0x35 + (index+1)/10 at (x, 0x90); x += 8
draw def 0x35 + (index+1) % 10 at (x, 0x90)                          ; 8x16 digits 0x35..0x3E
if gameMain+0x64: kill
```

Entries (def indices): stage 1 = `52 47 46 35 49`, stages 2..10 = `46 (35+k) 49`, 11..19 = `46 44
(35+k) 49`, 20 = `46 36 44 49`, 21..29 = `46 36 44 (35+k) 49`, 30 = `48 51 49`; Qingdao rounds `46
35 50`, `46 36 50`, `48 51 50`. So 35..44 are the numerals 1..10, 46 the ordinal prefix, 49 the
"stage" suffix, 50 the "round" suffix, 48+51 "final" (CJK glyphs, inferred). Draw order in bucket 0
is LIFO: words above the plate; STAGE and the digits (y 136..152) are queued after the plate (y
79..143) and so lie beneath its bottom rows where they overlap (Open: check the plate's alpha).

## 4. PauseBoard (task 0x060366B4, reg `sub_060365E4(g)`, work 0x54) and ResetBoard (0x06036A14, `sub_06036942`)

Opened by `sub_06033098`: `sub_060212AC(1)` (BGM pause), g+0x68 = 1, g+0x54 = record. Work: +0x10
request (zeroed, gouraud -1, bucket 0), +0x40 sel = 0, +0x44 GameMain, +0x48 result 0, +0x4A counter
= -1, +0x4C.. saved cursor (x, y) x 2. Registration ends with `sub_060373C8(rec, 0, 1)` and SFX 2.

**Backdrop `sub_060373C8(rec, kind, park)`**: 9 lines of the monitor text layer (NBG3,
`sub_06028EEC(xcell, line, str)`, `docs/eve.md`): kind 0 = 16 spaces (0x06054428) at x cell 12, kind
1 = 24 spaces (0x0605443C) at x cell 8, lines 10..18 (9..17 in Qingdao) -- a 128x72 (192x72) block
of the monitor's ' ' cell (char 0xBA0), i.e. the panel behind every board: colour 1 of the monitor
palette, (0, 0, 15) dark blue, shown at NBG3's colour-calc ratio 0x10 -- a half blend, the tiles
visible through it (seen under BizHawk, `bizhawk/out/go_cont_*.png`). `park`: per player,
if input+0x16 == 0 save (x >> 16, y >> 16) at +0x4C+4p, else `sub_0604FFEC(p, 2, &x, &y)`; then
`sub_0604FFEC(2, 4, 0)` (input off), `(2, 6, 15)`, `(2, 7)` (both cursors slide off-screen in 15
frames). **Close `sub_06037514(rec, kind, restore)`**: the same block rewritten with char 0x01
(0x06054458 / 0x0605446C); restore: `(2, 4, 1)`, `(2, 6, -15)`, `(0, 3, x0, y0)`, `(1, 3, x1, y1)`.

Per frame:

```
counter = (counter + 1) & 0x7FFF
if counter != 0:                                    ; frame 0 after registration takes no input
  if sub_06023BE6(2, 0) == 0:                       ; pick
     g+0x68 = 0; result = sel + 1
     if result == 2: g+0x6E = 1; close(rec, 0, 0)               ; QUIT: cursors stay parked
     else: g+0x6E = 0; if result != 3: close(rec, 0, 1)         ; RESUME restores the cursors
     SFX 0xC; if result == 3: sub_0603348E(3) else sub_060212AC(0)   ; ORIGINAL MODE -> free mode
     kill; return
  if sub_06023B04(2) == 0 or sub_06023F22(2) == 0:  ; Start or cancel
     g+0x68 = 0; result = -1; close(rec, 0, 1); sub_060212AC(0); SFX 0xF; kill; return
old = sel; if Up(P1) == 0 or Up(P2) == 0: sel = max(sel-1, 0)
if Down(P1) == 0 or Down(P2) == 0: sel = min(sel+1, 2)
if sel != old: counter = 0; SFX 6
draw (below)
```

Draw list (x = 160, y0 = 116, or 108 in Qingdao; ids `0x0609E498 + def`, CMDCOLR `bank << 4 |
0x1000`, bucket 0, hot spot from the def):

| def | art | (x, y) | condition |
|---|---|---|---|
| 0xC | 144x88 plate (bank 6) | (160, y0) | always |
| 5 | 40x16 "PAUSE" (bank 3) | (160, y0 - 20) | always |
| 7 | 48x8 RESUME | (160, y0 - 4) | item 0 |
| 6 | 32x8 QUIT | (160, y0 + 9) | item 1 |
| 4 | 104x8 ORIGINAL MODE | (160, y0 + 22) | item 2 |

Items go through `sub_06037358(rec, def, i, dy)`: `y += dy` **on the request's y as the title
left it** (y0 - 20; the dy arguments are 16, 13, 13, so the items sit 4 above and 9 and 22
below the plate's centre -- the port had them 20 lower until 2026-09-10, when the continue
board's YES/NO were measured against the original at y0 + 2 / y0 + 18), CMDCOLR bank = `def 1's bank (9)` when
`sel == i and (counter & 0x10) == 0`, else the item's own bank (10) -- the selected item flashes
between palettes 16 frames on / 16 off, restarting on every move. Poll `sub_060368FC`: 1 resume, 2
quit, 3 original mode, -1 cancel.

ResetBoard is the same body with: pick = `sub_06023BE6(2, 1)` (Start also picks), cancel =
`sub_06023F22(2)` only; two items, Up -> sel 0, Down -> sel 1; on pick g+0x69 = 0, result = sel + 1,
`sub_060AB910(7, 0)`, close(0, 1), SFX 0xC; cancel: result -1, SFX 0xF. Draw: plate 0xC, title def 8
(48x16 "RESET", bank 3) at y0 - 20, def 0xB YES at y0 + 2 (dy 22 from the title's y), def 3 NO
at y0 + 18 (dy 16).

## 5. ContinueBoard (task 0x06036CF8, reg `sub_06036C20(g)`, work 0x58)

Opened by `sub_060330F0`: BGM 0x1A, g+0x6A = 1, g+0x5C = record; work as PauseBoard plus **+0x54
countdown = 0x3C0** (960 frames). Per frame:

```
counter++ ; countdown--
if counter != 0 and sub_06023BE6(2, 1) == 0:          ; pick or Start
   g+0x6A = 0; result = sel + 1                        ; 1 = YES, 2 = NO
   if mode != 3 and result == 1:
      if Timer(0,0) > 0: close(rec, 0, 0)               ; a no-moves stop: TryAgain follows, cursors stay parked, no sound
      else: close(rec, 0, 1); SFX 0xC                   ; a time-out continue: the cursors come back
   else: close(rec, 0, 0); SFX 0xC                      ; give up (or Qingdao): the cursors stay parked
   kill; return
if countdown < 0: g+0x6A = 0; result = 2; close(rec, 0, 0); kill; return   ; no sound
if countdown <= 600 and sub_06023F22(2) == 0: countdown -= 60; SFX 9     ; cancel skips a second
elif countdown % 60 == 59: SFX 9                                           ; one tick per second
old = sel; if Up == 0 (either pad): sel = 0; if Down == 0: sel = 1; if changed: counter = 0, SFX 6
```

Draw (y0 = 116 / 108): plate def 0xC at (160, y0); title def 0 (72x16 "CONTINUE", bank 3) at
(**152**, y0 - 20); seconds `s = countdown / 60`: if s >= 10 def `0xE + s/10` (8x16 digits
0xE..0x17, bank 4) at (195, y0 - 20) and def `0xE + s%10` at (203, y0 - 20), else only `0xE + s` at
(195, y0 - 20); then x = 160, def 0xB YES at y0 + 2 (item 0, dy 22 from the title's y), def 3 NO
at y0 + 18 (item 1, dy 16),
flashing as in section 4. Poll `sub_06037038`: 1 continue, 2 give up (0 = open, also when no board).

## 6. TryAgainBoard (task 0x06037136, reg `sub_0603705E(g)`, work 0x54)

Registration: `sub_060373C8(rec, 1, 0)` -- the **wide** backdrop (24 x 9 cells at x cell 8) and no
cursor parking (ContinueBoard left them parked). Per frame:

```
counter++
if counter != 0:
  if sub_06023BE6(2, 1) == 0: g+0x6B = 0; result = 1 (sel 0) or 2 (sel 1)
      WaitEveExec(4, sub_0603730E, rec)     ; 4 frames later: close(rec, 1, 1) and kill
      SFX 0xC; return                        ; the board stays drawn for those 4 frames
  if sub_06023F22(2) == 0: g+0x6B = 0; result = -1; close(rec, 1, 1); SFX 0xF; kill; return
Up -> sel 0, Down -> sel 1 (either pad); change: counter = 0, SFX 6
```

Draw (y0 = 116 / 108): plate def 0xD (208x88, bank 6) at (160, y0); title def 0xA (72x16, bank 3) at
(160, y0 - 20); item 0 def 9 (112x8 "SAME PATTERN", inferred) at y0 + 2 (dy 22 from the title's
y); item 1 def 2 (112x8 "NEW PATTERN") at y0 + 18 (dy 16); flashing as above. Poll `sub_06037328`: 1 = same deal, 2 = new deal
(`docs/rules.md`).

## 7. WinBox (task 0x0603A210, reg `sub_0603A150(quadA, quadB, dir, frames)`, work 0x74)

The "afterimage" panel animation of the free-mode menu (39 registration sites in WinBox(2)). Work:
+0x10 request (type **3** polygon, bucket **1**, gouraud -1); +0x40 quad A, +0x52 quad B (8 s16
vertices + u16 RGB colour at +0x50 / +0x62, copied by memcpy_regs); +0x64 frames & ~1; +0x68 half =
frames / 2; +0x6C index (0, or frames - 1 when dir); +0x70 dir. Per frame:

```
for i in 0 .. half-1:
   if not (i <= index < i + half): continue
   k = 0x10000 - cos(i * 90deg / (half - 1))       ; sub_06010CB4((i << 22) / (half-1)): 16.16 cosine
   for v in 0..3: vert = A[v] + ((B[v] - A[v]) * k >> 16)
   colour = per 5:5:5 channel A + ((B - A) * k >> 16), | 0x8000; submit
index += dir ? -1 : +1; frames -= 1; if frames == 0: kill
```

dir 0 draws a trail of nested quads: frame 0 one quad at A, frame `half-1` all `half` quads from A
to B, then the tail collapses onto B until frame `2*half-2`, and the last frame is blank. dir 1
plays the same frames backwards: `half` blank frames, then the trail retreats from B to A. The ease
is 1 - cos (slow start).

## 8. WinBox(2) (task 0x0603A5E0, reg `sub_0603A470(classic)`, work 0x15C) -- the free-mode menu

| Offset | Type | Meaning |
|---|---|---|
| +0x10 | request | scratch for every draw helper |
| +0x52 | quad | quad B scratch (bbox of the list being opened/closed; colour +0x62 = 0xA908 opening, 0xB908 closing) |
| +0x64/+0x66 | s16 | cursor (x, y) when the menu opened (restored on cancel) |
| +0x68, +0x7E, +0x94 | column | 0x16 B: +0 quad A (`sub_0603E588(q, x, y, w, h)`), +0x10 u16 colour (0xFE10 P1 / 0xC21F P2), +0x12 s16 counter (-1 closed, 0..12 opening, 12 open, 9..-1 closing), +0x14 u8 open = 1 + list index, +0x15 open last frame |
| +0xAA | 3 x 9 x {s16 x, s16 y, u8 valid, pad} | remembered cursor per (column, list): `0xAA + 0x36*col + 6*list` |
| +0x14C/+0x14E, +0x150/+0x152, +0x154/+0x156 | s16, s8 | scroll px and velocity of the BGM, picture and stage lists |
| +0x158 / +0x159 / +0x15A / +0x15B | u8, s8, u8, s8 | suspended; player driving the menu; busy (menu shown); open request = player, -1 none |

API `sub_0603E8A4(op, v)` (GameMain+0x18 -> classic+0x48): op 0 returns 1 while busy or any column
counter >= 0; op 1 sets +0x158; op 2 sets +0x15B = v. The mode tasks (Classic 0x0603F470, Greatwall
0x0604240E, Beijing 0x06045742, Qingdao 0x0604AA78) in state 1: Start on pad p (`sub_06023B04(p) ==
0`) -> `sub_0603E8A4(2, p)`, state 5, which waits for op 0 to return 0. Registration sets `s8
0x060A0E60 = -1` (chosen BGM: none) when `0x060A0D99` (BGM on) is 0. Tables, 9 u32 per column:
sprite lists **0x06068CD8**, handlers **0x06068D44** (verified):

| Column | Sprite list (x, y) | Handler |
|---|---|---|
| 0 | 0x06068A1C (64, 32): 256-col plates 0, 1, 2 at (64, 32 + 16i), bucket 4; bbox (24, 24, 79, 47) | 0x0603AB88 |
| 1 | 0x06068A40 / ABE / B0A (128, 56): title 16-col def 3 / 14 / 20 over plate 256-col 3 at (128, 40), row plates 4.. at (128, 56 + 16i), 10 / 5 / 5 rows, bucket 4; bbox (88, 32, 79, 175 / 95 / 95) | 0x0603AED4 settings, 0x0603B43C game, 0x0603B8B0 help |
| 2 | 0x06068B56, B7A, BB2, BD6, C0E, C32, C60, C84, CC6 (table below) | 0x0603BE4C BGM, C4AC tile set, C79C picture, CE34 cursor style, D0D8 stage list, D80C player count, DBD8 shuffle strength, DF10 mode, E284 rules |

Sprite list = `{s16 x, y; {s16 def, dx, dy, bucket, set}..; -1}`: each item adds (dx, dy) to a
running position that starts at (x, y), so the title (dy -16) and the first plate (dy 0) of every
column-1/2 list share a row and the row plates follow; set 0 = GORG 256-colour defs 0x0606E1F4
(CMDCOLR 0), set 1 = 16-colour defs 0x0606E324 (CMDCOLR = bank << 4); drawn by `sub_0603E5D0(rec,
list)`; `sub_0603E4DE(list, &x, &y, &w, &h)` = the union of the pieces (w, h = extent - 1) = the
column's **bbox**. 256-colour set: 0..13 = 80x16 button plates (hx -40, hy -8), 14 = 88x152 list
panel, 15 = 88x96 inner panel, 16/17 = 88x16, 18 = 224x88. Word rows: `sub_0603E7A0(rec, x, y,
firstDef, bucket, hlDef, count)` draws 16-colour defs firstDef.. at (x, y + 16i) with CMDCOLR =
(hlDef >= 0 ? hlDef : def)'s bank << 4 -- def 0x3F's bank 8 is the grey palette, 0x3E's bank 7 the
lit one; def 0x2A (16x16) is the "current" marker. Bar: `sub_0603E6EC(rec, x, y, w, h, gouraud,
bucket)` = type-4 polygon, CMDPMOD 7, colour 0xC210, gouraud table = player. Cursor: `p = +0x159`,
input struct `0x0609E4A4 + 0x1C*p` (+0 x, +4 y 16.16, **+0x14 pick pending**), `cx = x >> 16`, `cy =
y >> 16`; `pick = sub_06023BE6(p, 0)`: -1 not held, 0 pressed this frame, n held n frames. A press
arms input+0x14 only when the hovered item would change something (else nothing, or SFX 0x2E
"refused"); the effect fires on the first not-held frame with the flag set, which clears it.
**fence** = `cursor(p, 10, x, y, x+w, y+h); cursor(p, 9, 1)` (`sub_0604FFEC`: cmd 10 bounds
rectangle, 9 bounds enable) on the column's bbox.

### Body (per frame)

```
if +0x158: return
if !+0x15A: goto idle
top = -1
for col = 2 down to 0:
  c = column[col]
  if !c.open: if c.counter >= 0: c.counter -= 1; continue        ; closing countdown
  c.openLast = c.open; list = lists[col][c.open-1]; bbox(list) -> x,y,w,h
  if top < 0: top = col
  if c.counter < 0:                                              ; first frame of this column
     if any inner column k < col has counter < 12: continue      ; wait for it to finish opening
     c.counter = 0; c.colour = p ? 0xC21F : 0xFE10
     quadB = (x, y, w, h); +0x62 = 0xA908; WinBox_reg(c.quad, quadB, 0, 14)
     slot = +0xAA + 0x36*col + 6*(c.open-1); if !slot.valid: slot = {x + w/2, y + 8, 1}
     if top == col: cursor(p, 6, 12); cursor(p, 3, slot.x, slot.y); cursor(p, 9, 0)
  elif c.counter < 12: c.counter += 1                            ; 12 frames: only the WinBox trail shows
  else: handlers[col][c.open-1](rec)                             ; draws and takes input
idle (+0x15A == 0, loc_0603A8C2):
for col = 2 down to 0 with c.open:
  if c.counter != 12: if c.counter >= 0: c.counter -= 1; continue
  if any outer column k > col has counter >= 0: handler(rec); continue   ; keep drawing until it is gone
  quadB = bbox; +0x62 = 0xB908; WinBox_reg(c.quad, quadB, 1, 8); c.counter = 9
  if col == 0: sub_06022B00()                                            ; save the option block to backup RAM
if any column counter >= 0: return
req = +0x15B; +0x15B = -1; if req < 0: return
PlaySe(0xC); +0x15A = 1; +0x159 = req; column0.open = 1; column0.counter = -1
bbox(list0) -> x,y,w,h; column0.quad = (x + w/2 - 2, y + h/2 - 2, 4, 4)  ; grows from a 4x4 point at the centre
column0.colour = req ? 0xC21F : 0xFE10; +0x64/+0x66 = cursor (x, y) >> 16; input[0..1].+0x14 = 0
```

Timing: request -> 14-frame trail from the centre point to the box (24..103 x 24..71) while the
counter runs 0..12 -> column 0 content from frame 13. A child column opens with quad A = the chosen
row `(x+1, y+16i+1, w-2, 13)` and the same 14-frame trail. Cancel inside a handler: the content
vanishes at once, 14-frame reverse trail (7 blank + 7 shrinking onto the row), counter 9..-1 (10
frames). Start (`+0x15A = 0`): the idle path closes the columns outermost first with 8-frame reverse
trails, 10 frames apart; `sub_0603E8A4(0)` stays 1 until every counter is -1.

### Handlers (all take `rec` in r4, return nothing; the column's list bbox is (x, y, w, h))

Shared shape. If the child column is open (`child.open || child.counter >= 0`) only draw, with the
row that opened it highlighted (column 0: `column1.openLast - 1`; column 1: `column2.openLast + 2 /
- 6 / - 5` for settings / game / help). Else fence; hover row by cy only (the fence does x): column
0 `hl = (y <= cy <= y+h) ? (cy - y)/16 : -1`; columns 1, 2 `row = (y+16 <= cy <= y+h) ? (cy - y)/16
- 1 : -1`. Click -> SFX 0xC + effect (settings toggles, help, game, column 2). **Start**
(`sub_06023B04(p) == 0`): SFX 0xF, +0x15A = 0, slot = (cx, cy), cursor(p, 9, 0). **Cancel**
(`sub_06023F22(p) == 0`): SFX 0xF, slot = (cx, cy), this column open = 0, counter = 9, quadB = bbox,
+0x62 = 0xB908, WinBox_reg(this quad, quadB, 1, **14**), cursor(p, 6, -8), cursor(p, 3, parent slot)
(8-frame slide back: column 0 -> +0x64/+0x66, column 1 -> slot(0,0) = +0xAA, column 2 -> +0xE0 /
+0xE6 / +0xEC for children 0..6 / 7 / 8), cursor(p, 9, 0); column 0 also `sub_06022B00()`. **Open
child** k: slot = (cx, cy); child.open = k + 1; child.counter = -1; child.quad = (x+1, y + 16*row +
1 (column 0) or + 17 (column 1), w-2, 13); child.colour by p; game and help also `sub_06033F56(-1,
0)`. **Draw**, in order: word rows; current value / marks; bar `(x+1, y + 16*row + 1 or + 17, w-2,
13, gouraud p, bucket 4)` when a row is hovered; then the list (LIFO: words over the bar over the
plates). Slots: column 0 +0xAA; column 1 +0xE0 settings, +0xE6 game, +0xEC help; column 2 +0x116 +
6k.

Column 0 (0x0603AB88): words 16-col defs 0, 1, 2 (64x16, 48x16, 32x16: settings / game / help,
wording inferred) at (64, 32 + 16i) bucket 4; bbox (24, 24, 79, 47); click on row i opens column 1
list i.

| Column 1 list | Row | Word def | Effect on click |
|---|---|---|---|
| settings (title 3, 10 rows) | 0..2 | 4, 5, 6 + state mark `0x2C - flag` (16x16: 0x2B on / 0x2C off) at (157, 56 + 16i) for `0x0609E59F`, `0x060A0D9A`, `0x060A0D99` | 0: `0x060A0D97 ^= 1; 0x0609E59F = 0x060A0D97` (tile animation); 1: `0x060A0D9A ^= 1` (SFX on/off); 2: `0x060A0D99 ^= 1; sub_060212AC(1 ^ new)` (BGM on/off) |
| | 3 | 7, grey (hlDef 0x3F) unless `0x060A0D99` | refused (0x2E) when BGM off; else child 0 (BGM) |
| | 4..7 | 8, 9, 10, 11 | children 1..4 (tile set, picture, cursor style, stage list) |
| | 8 | 0xC, grey when mode 3 | refused in Qingdao; else child 5 (player count) |
| | 9 | 0xD | child 6 (shuffle strength) |
| game (title 14, 5 rows) | 0..4 | 0xF..0x13 | 0: `sub_0603A022(u16 0x0609E5B8)` (re-enter the current stage); 1: `sub_0603A022(-1)` (same layout again); 2: child 7 (mode); 3: `sub_0603348E(1)` (select screen); 4: `sub_0603348E(2)` (title). 0, 1, 3, 4 also: +0x15A = 0, slot, cursor(p, 9, 0), `sub_06033F56(-1, 0)`, cursor(p, 4, 0) |
| help (title 20, 5 rows) | 0..4 | 0x15..0x19; with L0 = `sub_060359DC(0)`, L2 = `sub_060359DC(2)` (LeftPai +0x0E / +0x12): rows 1..3 grey when L0 == 0, row 1 also when L0 == L2 | 0: `sub_06039EBA()` hint; 1: `sub_06039F08()` undo; 2: `WaitExec_reg(0x18, sub_06039F3A)` scatter after 24 frames; 3: `WaitExec_reg(0x10, sub_06039FA8)` shuffle after 16 frames; 4: child 8 (rules). Grey rows refuse (0x2E); 0..3 also +0x15A = 0, slot, cursor(p, 9, 0); 2, 3 also cursor(2, 4, 0) |

`sub_06039FA8` (shuffle) dispatches on mode 0x0609E5A8: Classic `sub_060412F4`, Greatwall
**`sub_06044460`**, Beijing `sub_06049A70`, Qingdao `sub_0604CB70`; `sub_06039F3A` (scatter):
`sub_0604158C`, **`sub_0604479C`**, `sub_06049D98`, `sub_0604CE00`; both then `sub_0604FFEC(2,
...)`. `sub_0603A022(n)`: `sub_06033D20(0x060A0E60)` if a BGM was chosen, then n < 0:
`WaitExec_reg(0x1C Classic / 0x18, restart-in-place 0x060419C0 / 0x06044B80 / 0x0604A1FC /
0x0604D220)`; n >= 0: `0x0609E5B8 = n` (Qingdao `0x0609E5BC`), `WaitExec_reg(0x20, 0x06041942 /
0x06044B18 / 0x0604A170 / 0x0604D1A2)`. `sub_0603A0EA(k)` (player-count change): `sub_0604FEE8()`
then `sub_06041A28 / sub_06044BE8 / sub_0604A288 (k)`. SFX in the menu: 0xC accept, 0xF back /
Start, 0x13 scroll step, 7 auto-repeat step, 0x2E refused, 6/none on hover.

| # | Column 2 handler | List, bbox | Items and effects |
|---|---|---|---|
| 0 | 0x0603BE4C BGM | 0x06068B56: title 16-col 26 (40x16) at (192, 48) b3; panel 256-col 14 (88x152) at (192, 116) b3; 15 (88x96) at (192, 116) b4; bbox (148, 40, 87, 151) | 10 titles = 16-col defs 0x40..0x49 in a 5-row window at (192, y + 56 - (scroll & 15) + 16i) b4, 6 rows while scrolling; scroll `+0x14C` px 0..0x50, velocity `+0x14E` = +-2 px/frame (a row per 8 frames; input is skipped while `scroll & 15`). Hit: `x+3 <= cx <= x+w-3` and `y+48 <= cy <= y+h-3`; cy < y+128 -> row `(cy-y-48)/16`; cy >= y+136 -> up lamp (cx <= x + w/2) / down lamp, except the gap `x+40 <= cx < x+46`. Row click when `0x060A0E60 != scroll/16 + row`: SFX 0xC, `0x060A0E60 = n`, `sub_06033D20(n)`. Lamp press: SFX 0x13 and velocity -2 / +2 (0x2E at either end); held > 12 frames repeats with SFX 7. Current title at (192, 71) b3 when 0x060A0E60 >= 0; lamps 8x8 defs 0x3E (lit) / 0x3F at (170, 184), (214, 184) b3. Bars: rows `(x+1, y+48+16r, w-2, 14, p, 4)`, lamps `(x+3 / x+47, y+137, 37, 11, p, 3)` |
| 1 | 0x0603C4AC tile set | 0x06068B7A: title 16-col 27 (32x16) at (192, 48); title plate 3, row plates 4..6 at (192, 64 + 16i), b4; bbox (152, 40, 79, 63) | names 16-col 0x1C..0x1F at (192, 64 + 16i) (only 0..2 are on plates and reachable); marker 0x2A at (160, 64 + 16 * s8 0x0609E5A0). Click when `0x0609E5A0 != row`: `sub_0603380A(1, row)` (TileSetSwitch) |
| 2 | 0x0603C79C picture | 0x06068BB2: title 16-col 31 (72x16) at (192, 48) b3; panels 14/15 as BGM | as BGM with scroll `+0x150/+0x152`, selection `s8 0x060A0E61`, names 16-col 0x4A..0x53, current name at (192, 70). A row arms only if `sub_060339C2(0) == 0` (no picture load in flight); click: `0x060A0E61 = n`, `sub_060339C2(1)` (GameMain+0x70 = 1, loader `sub_06033A04`), then `if sub_060359DC(0) == 0: sub_060359DC(3, 0)` |
| 3 | 0x0603CE34 cursor style | 0x06068BD6: title 16-col 0x20 (48x16) at (192, 48); title plate 3, row plates 4..6 at (192, 64 + 16i), b4; bbox (152, 40, 79, 63) | words 0x21, 0x22, 0x23 at (192, 64/80/96); marker 0x2A at (160, 64 + 16 * s8 0x060A0D9F). Rows 0..2. **On press** when `0x060A0D9F != row`: SFX 0xC, `sub_0604FFEC(2, 5, row)` (both cursors restyled at once, `docs/cursor.md`); the list stays open |
| 4 | 0x0603D0D8 stage list | 0x06068C0E: title 16-col 0x24 (48x16) at (192, 48) b3; panels 14/15 at (192, 116); bbox (148, 40, 87, 151) | as BGM with scroll `+0x154/+0x156`, selection `s8 0x060A0E62[mode]`, 10 stage names per mode: 16-col base 0x5E Classic, 0x68 Greatwall, 0x54 Beijing, 0x72 Qingdao, rows at (**197**, y + 56 - (scroll & 15) + 16i) b4, current name at (197, 71) b3; arrows are 24x16 words 0x2E at (170, 184) (lit while scroll != 0) and 0x2F at (214, 184) (grey at scroll == 0x50), b3. Click on row n != current: `0x060A0E62[mode] = n`, `sub_0603A022(n)`, +0x15A = 0, slot, cursor(p, 9, 0), `sub_06033F56(-1, 0)`. Row bar `(117, y+48+16r, 85, 14)` -- x is the list's y + 1 (original bug; intent 149) |
| 5 | 0x0603D80C player count | 0x06068C32: title 16-col 0x25 (48x16) at (192, 48) over plate 3; row plates 4, 5 at (192, 64/80), b4; bbox (152, 40, 79, 47) | words 0x26 (1P) at (192, 64), 0x27 (2P) at (192, 80) grey unless `sub_06023AA4(2)` (both pads present); marker 0x2A at (160, 64) when `0x060A0D94 != 3`, else (160, 80). Row 0 arms only in a 2P game: click `sub_0603A0EA(p)` (the picking player leaves). Row 1 arms in a 1P game with two pads (else 0x2E): click `sub_0603A0EA(2)`. No SFX 0xC, the list stays open. Moot for the port (2P dropped): row 0 marked, row 1 grey |
| 6 | 0x0603DBD8 shuffle strength | 0x06068C60: title 16-col 0x28 (56x16) at (196, 48) over plate 256-col 0x10 (88x16); row plate 0x11 at (196, 64), b4; bbox (152, 40, 87, 31) | `s = u8 0x060A0D95` (0..4). Hit: `y+16 <= cy <= y+h`; left half (cx <= x + w/2) = "-", right = "+". Refused (0x2E) at 0 / 4; click: s -= 1 / += 1. Draw: tick def 0x29 (8x8) at (196, 64); five pips def 0x2D (8x16) at (180 + 8i, 64), lit (hlDef 0x3E) while `s >= i`, else grey; bar `(153, 57, 85, 13, p, 4)` while hovering |
| 7 | 0x0603DF10 mode | 0x06068C84: title 16-col 0x30 (64x16) at (192, 48); title plate 3, row plates 4..7 at (192, 64 + 16i); bbox (152, 40, 79, 79) | names 16-col 0x31, 0x32, 0x33 at (192, 64/80/96), 0x34 (Qingdao, 72x16) at (192, 112) grey unless `sub_06023AA4(2)`; marker 0x2A at (160, 64 + 16 * mode). Rows 0..3. Press does nothing when row == mode; row 3 without two pads: 0x2E. Click: `0x0609E5A8 = row; u8 0x060A0E66 = row; u16 0x0609E5B8 = 0; u16 0x0609E5BC = 0; sub_0603348E(0)` (reload the game scene); cursor(p, 4, 0); `sub_06022B00()` |
| 8 | 0x0603E284 rules | 0x06068CC6: 256-col def 0x12 (224x88) at (160, 120); bbox (48, 76, 223, 87) | no items (a press clears input+0x14). Draw `sub_0603E7A0(rec, 162, 84, 0x35 + 2*mode, 4, -1, 2)` = title def 0x35/0x37/0x39/0x3B (128/96/80/96 x16) at y 84 and the rules text block 0x36/0x38/0x3A/0x3C (216x72 / 200x72 / 184x72 / 200x72) at y 100; then the plate |

### The port (2026-09-13: platform/lp_winbox.c, src/classic.c, src/paimove.c)

WinBox(2) and WinBox are `platform/lp_winbox.c`; the free-mode body's states 4..8
(the wait, the menu poll, the shuffle and scatter flights) are `sh_free_state` /
`sh_free_tail` in `src/classic.c`, shared by the three modes' frames, with PaiMove in
`src/paimove.c`. What the port does differently:

- **The menu sits 10 px right** of the original (`LP_WINBOX_DX`): column 0's box at
  x 24..103 would lose 10 px to the crop (docs/assets.md 13). Slots, fences and hit
  tests shift with it.
- **Composed, not resubmitted**: the handlers' draw requests are collected per frame
  and compared with the last frame's; the menu is painted into the board image only
  when they differ (`LP_WinBoxDirty` / `LP_WinBoxCompose`), buckets 4, 3, 1 back to
  front and LIFO within a bucket, so a frame with the hand merely moving costs
  nothing. The trails and the hover bar recompose their rectangle.
- **The bar** (`sub_0603E6EC`) is a flat rectangle of the fixed entry nearest 0xC210:
  its gouraud table is untraced (Open below).
- **The 16-colour words** are packed nibbles drawn through per-bank LUTs
  (`sh_gorg_bank_lut`: a word's own bank, 7 lit, 8 grey), the 256-colour plates the
  nearest fixed entries (docs/gfx.md); both straight from ROM.
- **The scrolling lists** clip their rows to the five-row window (y + 56 .. + 136);
  the original's clipping of the sixth row while scrolling was not traced. The BGM
  and picture lamps light like the stage list's arrows (up while scrolled, down
  until the end), an assumption.
- **Reopening**: a Start-close leaves every column's `open` byte as it was (the
  listing at 0x0603A9C8 writes only the counter), so the next request reopens the
  same nested path with its remembered slots; only a cancel clears a column.
- **The flights** (docs/game.md "PaiMove") redraw every tile a frame: their logic
  runs at 60 Hz by the millisecond clock and a frame is drawn when it has caught up
  (`lp_scene_classic.c`), so a 40-frame flight lasts 0.67 s and shows what the
  console can draw of it.
- **Players**: one pad (docs/assets.md 2): row 0 is marked and inert, row 1 grey.
- The help list's "Shuffle tiles" is the scatter (`sub_0604158C`: eight random
  re-placements) and "Show what's left" the shuffle (`sub_060412F4`: the kind
  piles, flown back on a button) -- the words were read off the port's screen.

## Open

- Message: the wording of ids 0, 2, 3, 5, 6 (script font; only 7/8 and 1 were read); the stage
  Classic's mode at 0x0603EFDE (register r2); whether QingdaoJudge's `(1, 0)` is ever visible; y =
  226 sits on rows 218..233 -- fine at 240 lines, clipped at 224 (`docs/present.md` Open).
- HelpBox/BackBox: the GKEEP pattern words of cell defs 0x15..0x1C (only their VRAM placement is
  given); NBG2's scroll during play (assumed 0); what input+0x16 ("sliding") means for parking.
- StageBoard: the plate/text overlap order; the glyph meanings 47, 52, 48, 51; whether 2P/Qingdao
  ever registers it (the call is unconditional at frame 3).
- Boards: the exact hot spots are the defs' (given); `sub_060AB910(7, 0)` in ResetBoard; the monitor
  font's ' ' vs 0x01 cells as a panel (inferred from the writes, not seen).
- WinBox(2): the wording of the GORG 16-colour words (defs 0..0x7B were not rendered; the row ->
  function mapping is from the code); `sub_0603E6EC`'s gouraud table (index = player); the tile-set
  list's 4th name (def 0x1F) has no plate and is unreachable; releases use the row under the cursor
  at release time without re-validating it.
