# The Eve task scheduler

The engine's cooperative task system ("Eve" in its own strings: `EveEntry`,
`EveExec`, `EveGrp`, `EveScope`). Everything on screen is an Eve task: a
record in a pool, holding a function pointer and a work area, run once a
frame by the pool's exec routine. Read from Ghidra's decompilation of the
routines named below; addresses are `docs/disasm.md` conventions.

## Pools (groups)

A pool is a 12-byte descriptor `{u32 ?, u32 first, u32 end}` over an
arena of records. `sub_0602907C` sets up the main arena: first =
0x0608E254, end = 0x0609E254 (64 KB), one free record of size 0x10000.
The registration sites name five pools:

| Descriptor | Used by | Registrations |
|---|---|---|
| 0x0609E520 | the main arena above (`sub_0602907C`) | 1 |
| 0x0609E52C | the **scene mains**: TitleMain, ConfMain, DemoMain, SelMain, EndMain, MessMain, TestMain, GameMain | 8 |
| 0x0609E538 | `PlCur`, the player cursor | 1 |
| 0x0609E544 | every **game object**: logos, boards, boxes, timers, effects, the mode tasks (Classic, Greatwall, Beijing, Qingdao, BonusGame) | 63 |
| 0x0609E550 | the palette effects `AutoColRamOffsetSet`, `AutoColMixSet` | 2 |

## The record

```
+0x00  u32   size of this record including the header (next = this + size)
+0x04  u32   task function, 0 = free record
+0x08  u32   previous record
+0x0C  u8    paused: exec skips the task while set
+0x0D  u8    kill request: sub_06029140 frees the record after the call
+0x0E  ...   the task's work area, size - 14 bytes
```

Callers write their state straight into the work area (TitleMain uses
+0x0E, +0x10, +0x14..+0x1F of its 0x30 bytes).

## Routines

- **EveEntry `sub_060291E8(pool, size, func)`**: first-fit allocation.
  Walks from `pool->first`; a record with func == 0 and size >= wanted is
  taken, split if the remainder exceeds 16 bytes (the tail becomes a free
  record whose successor's back-link is fixed up), func set, both flags
  cleared. Returns the record, or 0 when the arena is full -- every
  caller then prints `EveEntryOver!` and the task's name through the
  debug printer `sub_06028FB4` / `sub_06028EEC` and gives up.
- **EveExec `sub_0602909C`**: for the pool at 0x0609E524/0x0609E528
  (the main arena): every record with a function and paused == 0 is
  called with the record as its argument; a counter at 0x0609E264 counts
  them. With the debug flag 0x0609E27C set it writes a colour to VDP2
  CRAM entry 0x25F0001E before each task -- the original's on-screen
  task profiler. Ends with `sub_06029358` (arena statistics: used/free
  bytes and the largest of each, into 0x0609E268..0x0609E278; the
  `EvUseTot/Max`, `EvFreTot/Max` monitor fields).
- **`sub_06029140(pool)`**: the same walk with the kill flag honoured:
  after a task runs, kill != 0 frees it (`sub_060292E2`); a global at
  0x0609E55C set by a task stops the walk early.
- **`sub_060292A8(pool)`**: free every live record (a scene teardown).
- **`sub_060292E2`**: EveDel, the free (to read: merges neighbours).
- **`sub_06029252`**: a nesting mechanism over 0x0608E24C/0x0608E250 (a
  "current" pointer and a depth) using the record's +0x10 as a link --
  the `EveScope` of the strings; to read.

## Every task (registration site -> task function, pool, work size)

From the 76 `EveEntry` call sites (Ghidra, `all.c`), the name being the
string each site prints on failure. `tools/sh2_names.txt` carries the
task-function names for the listing.

| Name | Registers at | Task function | Pool | Size |
|---|---|---|---|---|
| Backup | 0x06022120 | 0x060223F8 | E544 | 0xB4 |
| AutoColRamOffsetSet | 0x06027990 | 0x06027AF8 | E550 | 0x28 |
| AutoColMixSet | 0x060285B4 | 0x060287AC | E550 | 0x18 |
| ChrTest | 0x0602A528 | 0x0602A5E8 | E544 | 0x7C |
| TitleMain | 0x0602B22C | 0x0602B428 | E52C | 0x30 |
| ShanLogo | 0x0602BB9A | 0x0602BC4A | E544 | 0x40 |
| BanriLogo | 0x0602BC56 | 0x0602BD9C | E544 | 0x68 |
| SunLogo | 0x0602BEEC | 0x0602BFAC | E544 | 0x44 |
| (name at 0x06053E30) | 0x0602BFB8 | 0x0602C070 | E544 | 0x48 |
| MenuCur | 0x0602C1A0 | 0x0602C254 | E544 | 0x44 |
| Copyright1 | 0x0602C2A6 | 0x0602C354 | E544 | 0x40 |
| Copyright3 | 0x0602C3D0 | 0x0602C47A | E544 | 0x40 |
| ConfMain | 0x0602C586 | 0x0602C73C | E52C | 0x58 |
| ConfBoardShadow | 0x0602D284 | 0x0602D438 | E544 | 0x44 |
| DemoMain | 0x0602D4BC | 0x0602D5A8 | E52C | 0x1C |
| DemoMess | 0x0602D7CC | 0x0602D8B4 | E544 | 0x44 |
| RankNaming | 0x0602E13C | 0x0602E248 | E544 | 0x58 |
| SelMain | 0x0602E8D2 | 0x0602EAE0 | E52C | 0x6C |
| Point | 0x060300A6 | 0x06030160 | E544 | 0x44 |
| (name at 0x06053FC4) | 0x06030280 | 0x06030308 | E544 | 0x44 |
| (name at 0x06053FCC) | 0x06030438 | 0x06030500 | E544 | 0x4C |
| Password | 0x06030620 | 0x060306D8 | E544 | 0x40 |
| Message | 0x060308E4 | 0x06030954 | E544 | 0x44 |
| EndMain | 0x06030A84 | 0x06030B70 | E52C | 0x20 |
| Candle | 0x060310D4 | 0x0603119C | E544 | 0x50 |
| (name at 0x0605406C) | 0x060312EC | 0x0603140C | E544 | 0x60 |
| (name at 0x06054074) | 0x060315A4 | 0x060316C4 | E544 | 0x60 |
| MessMain | 0x06031898 | 0x06031970 | E52C | 0x18 |
| TestMain | 0x06031B3C | 0x06031C02 | E52C | 0x1C |
| GameMain | 0x06032494 | 0x060328D0 | E52C | 0x74 |
| GameBackBgPrint | 0x06033A04 | 0x06033A84 | E544 | 0x18 |
| Message | 0x06033D9C | 0x06033EA6 | E544 | 0x4C |
| TimerQingdao | 0x06033F80 | 0x0603407A | E544 | 0x20 |
| Timer | 0x060340A0 | 0x060342BA | E544 | 0x5C |
| TimerMask | 0x060344E4 | 0x06034712 | E544 | 0x44 |
| TimerLamp | 0x06034754 | 0x0603480A | E544 | 0x20 |
| HelpBox | 0x06034A74 | 0x06034BE8 | E544 | 0x1C |
| BackBox | 0x06034FF0 | 0x06035164 | E544 | 0x1C |
| Score | 0x06035584 | 0x06035618 | E544 | 0x1C |
| TopScore | 0x06035774 | 0x06035814 | E544 | 0x18 |
| LeftPai | 0x060358E4 | 0x06035948 | E544 | 0x14 |
| Scroll | 0x06035A3C | 0x06035B04 | E544 | 0x4A8 |
| StageBoard | 0x060361F2 | 0x060362E6 | E544 | 0x50 |
| PauseBoard | 0x060365E4 | 0x060366B4 | E544 | 0x54 |
| ResetBoard | 0x06036942 | 0x06036A14 | E544 | 0x54 |
| ContinueBoard | 0x06036C20 | 0x06036CF8 | E544 | 0x58 |
| TryAgainBoard | 0x0603705E | 0x06037136 | E544 | 0x54 |
| GameOver | 0x06037612 | 0x060376F0 | E544 | 0x1C |
| GameOverSub | 0x06037728 | 0x06037888 | E544 | 0x6C |
| ColorGour | 0x06037978 | 0x06037A54 | E544 | 0x80 |
| PaiDelEffect | 0x06037C3E | 0x06037DB8 | E544 | 0x4C |
| PaiDelEffectSub | 0x06037E88 | 0x06037FB0 | E544 | 0x48 |
| ScoreEffect | 0x0603805C | 0x06038200 | E544 | 0x58 |
| WandEffect | 0x06038408 | 0x06038524 | E544 | 0x48 |
| QingdaoJudge | 0x0603856A | 0x06038722 | E544 | 0x1C |
| FinalJudgeMark | 0x060389BA | 0x06038B34 | E544 | 0x74 |
| ResultMark | 0x06038F94 | 0x06039130 | E544 | 0x70 |
| BeijingFrame | 0x060393EC | 0x0603947A | E544 | 0x18 |
| PaiMove | 0x06039928 | 0x06039A00 | E544 | 0x14FC |
| WinBox | 0x0603A150 | 0x0603A210 | E544 | 0x74 |
| WinBox (2) | 0x0603A470 | 0x0603A5E0 | E544 | 0x15C |
| Hit mark | 0x0603E924 | 0x0603E9D8 | E544 | 0x60 |
| Classic | 0x0603EBC4 | 0x0603EDB0 | E544 | 0x9AF8 |
| Greatwall | 0x06041AD0 | 0x06041CA4 | E544 | 0x63B4 |
| Beijing | 0x06044C88 | 0x06044E68 | E544 | 0x6638 |
| Qingdao | 0x0604A408 | 0x0604A5D8 | E544 | 0x965C |
| BonusGame | 0x0604D400 | 0x0604D5DC | E544 | 0x80 |
| BonusPai | 0x0604DA94 | 0x0604DB80 | E544 | 0x50 |
| BonusBoard | 0x0604DD92 | 0x0604DE5C | E544 | 0x44 |
| BonusInstBoard | 0x0604E060 | 0x0604E19C | E544 | 0x48 |
| BonusMiss | 0x0604E258 | 0x0604E32E | E544 | 0x48 |
| PlCur | 0x0604F24C | 0x0604F308 | E538 | 0x74 |
| WaitExec | 0x0605090C | 0x06050962 | E544 | 0x14 |
| WaitEveExec | 0x060509B4 | 0x06050A30 | E544 | 0x18 |

The four mode tasks carry their whole state in the work area: Classic
0x9AF8 bytes, Greatwall 0x63B4, Beijing 0x6638, Qingdao 0x965C; PaiMove
(the board and its tiles) 0x14FC. Those layouts are the port's core data
structures (M3) and are read from the mode tasks themselves.

Debug printer: `sub_06028EEC(row, col, str)` writes the string into VDP2
VRAM at 0x25E1C000 + col*0x100 + row*4 through `sub_06027188` -- the
monitor's text layer.
