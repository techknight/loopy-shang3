# The sound engine: SH-2 side

How A00.BIN brings up the Sega sound driver, feeds it commands, plays the
ADPCM effects, and which song/effect every scene asks for. Read from Ghidra
(`build/decomp/all.c`), the listing (`build/a00.lst`) and the raw bytes;
nothing here disassembles the 68000 driver. Addresses follow
`docs/disasm.md`; names for the Sega library routines are inferred from
Sega's SND library API and marked so. `build/names_audio.txt` carries the
names for the listing.

## Layout in one picture

```
CD  BGM.SND --> low WRAM 0x00280000 (0x80000 buffer) --> sound RAM (blocks, once)
CD  SE.SND  --> low WRAM 0x00280000 (stays resident; 0x0607D4CC points at it)
SH-2 decodes ADPCM per frame  --> sound RAM 0x7C000 + slot*0x800 (8 rings of 2 KB)
SH-2 commands                 --> sound RAM 0x700: 8 slots x 16 bytes (the ring)
68000 driver (BGM.SND block 0, v1.29) plays sequences (slot 7 = BGM) and PCM streams
```

## 1. Bring-up

### main

- `main` 0x060219B4: `0x0609E59A = (0x0609E598 == 0) ? byte@0x02000000 : 1`.
  Value 1 = "load the sound files from CD"; anything else copies them from a
  development cartridge (0x02800000 / 0x02880000, 0x80000 each), see below.
- `main` calls `sub_06020CD4(0x00280000)`: the buffer for both files is low
  work RAM 0x00280000..0x00300000.
- `sub_06021CE4` (main init): SE pitch 0x060A0ECE = 0x100, SE level
  0x060A0ED0 = 5 (the monitor's `SePitch`/`SeVol` fields, strings
  0x06053D28/0x06053D34).

### sub_06020CD4(buf) -- SoundInit

1. Zeroes the 8 PCM slot records at 0x0607D4D4 (0x18 bytes each: +0 slot
   number, +0x14 = -1 "idle"), 0x06065D80 = 0 (no SE active),
   0x0607D4D0 = 0 (next slot), 0x0607D4CC = buf.
2. Loads `BGM.SND` into buf (`sub_0602138C(name, buf)` = CD library
   `sub_060ADF20` open + `sub_060AE2C2(h, 0, buf, -1)` read all), or
   `memcpy(buf, 0x02800000, 0x80000)` in cartridge mode.
3. `sub_060213F0(0xC000, 0x8040, 0x6000)`: fills sound RAM 0xC000..0x14040
   (the area-map "tag 30" region) with the 16-bit value 0x6000.
4. `sub_06020DD2(buf)`: uploads the blocks (next section).
5. Sends command 0x87 (0, 0) and command 0x82 (0x0F) and waits for each.
6. Loads `SE.SND` into the same buffer (or copies 0x02880000); it stays there
   for the whole run.

### sub_06020DD2(buf) -- block upload, driven by the record table

For each of the up to 8 records `{u32 off, u32 len, u16 type, u16 bank}`
(the field docs/disc.md calls "index" is the **type**; the u16 after it is the
bank number, 0 for every block):

| type | block | what happens |
|---|---|---|
| 0 | driver | `sub_060AB0AC` SND_Init with `{src, u16 0x6000, map 0x06065DA2, u16 0x22}` |
| 1 | area map | `sub_060213CC(src, 0xA000, len)`: 16-bit copy to **sound RAM 0xA000**, then `sub_060AB258(0)` = map change 0 |
| 2 | tone bank | `sub_060AB222(src, (len+3)&~3, type 0, bank)` = MoveData, then command 0x87 (0, 0) |
| 3 | effect bank (EXB) | MoveData type 2, then command 0x83 (0) |
| 4 | sequence bank | MoveData type 1, no command |

So the destinations are **not hard-coded**: MoveData (`sub_060AB222` ->
`sub_060AC038`) walks the driver's map table in sound RAM (pointer
0x060A3DD0 = driver header +8 = **0x500**), 8-byte entries
`{u32 tag<<24|dest, u32 size}` (0x0FFFFF = dest, 0x0F000000 = bank,
0x70000000 = type, 0x80000000 = "loaded", set after the copy), finds the
entry with the wanted type and bank, and copies there (`sub_060AC0E0`, the
SCU DMA helpers `sub_060AFDCC`/`sub_060AFEFC`, polled until done). SND_Init
installs the built-in map at 0x06065DA2 (`20:0xB000/0x1000, 30:0xC000/
0x10040, 00:0x1C040/0x40000, 10:0x5C040/0x8000`) into 0x500; the game then
copies BGM.SND's own map (block 1: `20:0xB000, 30:0xC000/0x8040, 10:0x14040/
0xE000, 00:0x22040/0x59FC0, 01:0x7C000, 02:0x7E000`) to 0xA000 and asks the
driver for map 0. Inferred: the driver copies map 0 from the list at 0xA000
into 0x500 (the built-in map's tone area, 0x40000, is smaller than the tone
bank, 0x58818, so the BGM.SND map must be the one in effect). The "tone
banks" 01/02 at 0x7C000..0x80000 are in fact the SE stream rings (section 3).

### sub_060AB0AC -- SND_Init (library segment)

SMPC **SNDOFF**: wait SF (0x20100063) clear, SF = 1, COMREG 0x2010001F =
**7**, wait; SCSP control 0x25B00400 = 0x0200 (MEM4MB); memset sound RAM
0..0xB000 = 0 (`sub_060AC01E` -> `sub_060532B0`); copy 0x6000 bytes of the
driver to sound RAM 0; read the driver header at sound RAM **0x400**
(BGM.SND: `+0 0x440, +4 0x700, +8 0x500, +C 0x600, +14 0x480`) into the
library's variables: 0x060A3DC8 = 0x25A00400, 0x060A3DCC = command ring
(**0x25A00700**), 0x060A3DD0 = map table (0x25A00500), 0x060A3DE8 = current
ring slot, 0x060A3DD4/DD8/DDC/DE0/DE4 = status areas at ring+0x80/0x90/0x94/
0xA0/0xB0 (never read by the game); copy the init map to 0x500; SMPC
**SNDON** (COMREG = **6**). The embedded driver copy at 0x060558B8 (v1.27)
is never referenced; the driver that runs is BGM.SND block 0 (v1.29).

## 2. The command layer

### The ring (sound RAM 0x700)

Eight 16-byte slots at 0x25A00700..0x25A0077F. Byte 0 = command number,
byte 1 = 0 (the library writes both as one big-endian u16 `cmd<<8`), bytes
2.. = arguments. The driver zeroes byte 0 when it has taken the command
(inferred from the library's free-slot search): `sub_060AC0FA` advances
0x060A3DE8 to the next slot with byte 0 == 0 within base..base+0x70 and
returns 1 when found; every wrapper returns 1 = "ring full, retry" and the
game spins `do {} while (== 1)` on each send. `sub_06021460` (the game's
"wait until the driver has consumed everything") spins while any byte 0 of
the eight slots is nonzero.

### Library wrappers (inferred Sega SND names)

| Routine | Command bytes written | Inferred name |
|---|---|---|
| `sub_060AB67E(seq, bank, song, pri)` | `01 00 seq bank song pri` | SND_StartSeq |
| `sub_060AB720(seq)` | `02 00 seq` | SND_StopSeq |
| `sub_060AB78E(seq)` | `03 00 seq` | SND_PauseSeq |
| `sub_060AB804(seq)` | `04 00 seq` | SND_ContSeq |
| `sub_060AB87C(seq, vol, fade)` | `05 00 seq vol fade` | SND_SetSeqVol (vol 0..127) |
| `sub_060AB910(seq, x)` | `07 00 seq ?? ?? x` | tempo/pan class; **no callers** |
| `sub_060AB5B8()` / `sub_060AB616()` | `0C 00` / `0D 00` | all-stop / reset (inferred) |
| `sub_060AB258(map)` | 0C, 0D, then `08 00 map` sent twice, each awaited | SND_ChgMap |
| `sub_060AB30C(x)` | `82 00 x` | mixer select (0x0F at bring-up; inferred) |
| `sub_060AB37A(x)` | `83 00 x` | effect (DSP) change (0 after the EXB; inferred) |
| `sub_060AB3F4(a, b)` | `87 00 a b` | sent (0,0) after the tone bank and at the end; unknown |
| `sub_060ABAFC(p1, p2)` | `85 00 [2]=p1.mode\|ch [3]=level<<5\|pan [4-5]=addr>>4 [6-7]=size [8-9]=pitch [10]=p2[6]<<3\|p2[7] [11]=p2[8]<<3\|p2[9] [13]=0` | SND_StartPcm |
| `sub_060ABC2C(ch)` | `86 00 ch` | SND_StopPcm |
| `sub_060AB222(src, len, type, bank)` | none (copies, sets bit 31 in the map entry) | SND_MoveData |
| `sub_060AB0AC(SndIniDt*)` | SMPC 7 / 6 | SND_Init |

Pan encoding `sub_060AC0B0`: negative -> `0x10 + |pan|` (5-bit sign-magnitude).

### Game-level wrappers

| Routine | Does | Callers |
|---|---|---|
| **PlayBgm** `sub_0602204E(song)` (body `loc_06020F04`) | if config BGM-on 0x060A0D99 and song < 29: StopSeq(7); wait ring; SetSeqVol(7, VOLTAB[song], 0); StartSeq(seq **7**, bank 0, song, pri 0); wait ring; SetSeqVol again. VOLTAB 0x06065D84 = 29 x 0x7F. Returns -0x80 for song >= 29 | 25 sites, section 4 |
| **StopBgm** `sub_06020FAA` | StopSeq(7) + wait | `sub_06021B9C` (main's reset), `sub_06021F70` (scene teardown, skipped when 0x0609E5A4 == 7) |
| **FadeBgm** `sub_06020F88(fade)` | SetSeqVol(7, 0, fade) | only `sub_0602745A`: screen fade + BGM fade **0x28** (SelMain x3, RankNaming, MessMain `sub_060319AE`, `sub_06033270` 0x14A frames after game over, `sub_0603348E`) |
| **PauseAll** `sub_060212AC(p)` | p != 0: PauseSeq for seq 0..7; p == 0: ContSeq 0..7 | ConfMain item 4 (BGM on/off -> `Pause(!on)`), `sub_06033098` GameMain pause (`Pause(1)` before PauseBoard), ConfMain sound test `Cont` |
| **PlaySe** `sub_06022078(id)` | if config SE-on 0x060A0D9A: `sub_06021028(id, pitch 0x060A0ECE, level 0x060A0ED0)` | 46 sites, section 4 |
| **StopAllSe** `sub_06020FC0` | StopPcm(0..7), every slot +0x14 = -1, 0x06065D80 = 0 | `sub_06021B9C`, `sub_06021F70` |
| **SePump** `sub_0602123C` | per frame, section 3 | V-blank-OUT handler at 0x0602188C |
| `sub_06021286(stereo)` | stereo == 0: sound RAM byte 0x483 \|= 0x80, else &= 0x7F (driver parameter block 0x480 = header +0x14; inferred mono flag) | config item 6 (0x060A0D9B, default = 0x060A0ECC) in ConfMain and `sub_0602D45C` (config defaults) |

There is no master-volume wrapper: the only volume paths are SetSeqVol on
slot 7 (BGM) and the per-SE level 0..7. Pan is never used by the game
(always 0). The config items (0x060A0D95 + index, counts at 0x0606633E +
index*8 byte 1): 2 = tile animation+voice (-> 0x0609E59F), 4 = BGM on/off,
5 = SE on/off, 6 = mono/stereo, **7 = BGM test (29 values)**, **8 = SE test
(83 values, 0..82)**; pressing the button on 7/8 plays the value
(0x0602C7C2 PlayBgm(item 7); 0x0602C804 PlaySe(item 8), forcing the on-flags
for the call).

## 3. Sound effects: SH-2 ADPCM decode, streamed to the SCSP

SE.SND stays in main RAM; the **SH-2 decodes** it and the driver only plays a
looping 16-bit PCM ring per voice. Nothing is uploaded to sound RAM whole.

### sub_06021028(id, pitch, level) -- SeStart

1. `memcmp(file, "$extpcm/", 8)`; id < 84 and < the file's count; record
   offset != 0 (else -0x81/-0x82/-0x7E).
2. slot = 0x0607D4D0 (round robin 0..7): StopPcm(slot), wait ring.
3. Slot record: +4 = rate_field * pitch >> 8; +8 = ticks = 0; +0xC = frames
   done = 0; +0x10 = frames left = record.frames; +0x14 = silence tail =
   (rate8 / 26880 + 1) * 4 frames.
4. Decoder state (`sub_060214CC`): dest **0x25A7C000 + slot*0x800**, src =
   file + record.offset, mask 0x7FE, prev samples 0.
5. Two pump calls to pre-fill (~2 ticks of audio), then StartPcm with
   p1 = `{mode 0, 0, u16 (0x7C000 + slot*0x800) >> 4, u16 0x400}`,
   p2 = `{slot, level, pan 0, u16 pitch, 0...}`, pitch = OCT | FNS:
   base = 0xAC440 (705,600 = 44,100 x 16); while rate8 < base: base >>= 1,
   OCT -= 1; FNS = (rate8 - base) * 1024 / base (`sub_0605221C` is the
   division helper; the decompiler drops its r0/r1 arguments).
6. 0x06065D80 = 1, next slot = (slot + 1) & 7.

Consequence: the SCSP plays at `rate_field / 16` Hz -- **12,000 Hz** for the
83 effects whose field is 192,000 and 22,050 Hz for SE 83 -- and the pump
below consumes at the same rate (rate_field / 960 samples per 60 Hz tick).
docs/disc.md reads the field as "rate x 8" (24,000 / 44,100 Hz); the code
treats it as Hz x 16. Which is right is a listening test (Open).

### The pump: sub_0602123C (V-blank-OUT) -> sub_060212FE(slot)

Only while 0x06065D80 != 0. For each of the 8 slots: if +0x14 < 0 the slot
gets a StopPcm **every frame** (a quirk: idle slots keep receiving stop
commands until StopAllSe clears 0x06065D80). Otherwise: ticks++;
pos = ticks * rate8 / 26880 (28-sample frames); delta = pos - done;
decode min(delta, left) frames (`sub_060214E6`), fill the rest with zero
frames (`sub_060215D6`), left -= decoded; once left == 0 the tail counter
+0x14 -= delta, and when it goes negative the slot is stopped next frame.
Open-loop: the SH-2 never reads the SCSP play position; it stays ~2 ticks
(33 ms) ahead in a 1,024-sample ring.

### sub_060214E6(slot, nframes) -- the ADPCM decoder

15-byte frame: header h, then 14 bytes = 28 nibbles, **high nibble first**.
shift = h & 0xF (applied as >>1, >>2, >>4, >>8 per bit, i.e. `>> shift`);
filter = (h >> 4) & 3; `s = (nibble << 12 >> shift) + c1*prev1/256 +
c2*prev2/256`, clamped to 16 bits. c1 (0x06021618) = {0, 240, 460, 392},
c2 (0x06021620) = {0, 0, -208, -220}: the CD-XA / PlayStation ADPCM filter
set (0, 60/64, 115/64 & -52/64, 98/64 & -55/64). Samples go to
`dest[(pos & 0x7FE)]`; when pos & mask == mask the sample is also written at
index 0 (loop-point duplicate). Reference decoder: `tools/sat_adpcm.py`.

### Dead code: Sega's PCM/AIFF library

The library segment 0x060AC1A0..0x060B0xxx is Sega's PCM streaming library
("PCM system is not initialized." 0x060A2558, "APCM"/"COMMSSND" 0x060B5240,
"AIFF" 0x060598C4). It is reached only from two unreferenced hooks:
`sub_06010B64` (called from `sub_06010830`, itself a tracer orphan; mode byte
0x0607D4C8 == 1 streams a "FORM" AIFF at 0x0607D2B4 into sound RAM 0x20000;
== 2 plays SE 0x53 at pitch 0x100, level 7) and `sub_06010C18` (a V-blank
variant, pointed to only from data at 0x06010348). 0x0607D4C8 has no writer.
Sunsoft replaced the AIFF path with the `$extpcm` decoder above.

## 4. Call sites

### PlayBgm(song) -- every site

| Song | Site | Scene / event |
|---|---|---|
| 0x1B 27 | 0x0602B30E | TitleMain registration (`sub_0602B22C`) |
| 0x0F 15 | 0x0602C61C | ConfMain registration (`sub_0602C586`) |
| item 7 | 0x0602C7C2 | ConfMain: BGM test play (song = config value 0..28) |
| 0x0D 13 | 0x0602E958 | SelMain registration (`sub_0602E8D2`) |
| 0x13 19 | 0x0602DA72 | "RankMain" ranking screen (`loc_0602DA60`, in `sub_0602D9C6`) |
| 0x15 21 | 0x0602FB24 | "MapMain" stage map (`loc_0602FB1C`, in `sub_0602FA6E`) |
| 0x1C 28 | 0x06030C8C | Ending part 1 (`sub_06030C2C`, from EndMain) |
| 0x11 17 | 0x06030E46 | Ending part 2 (`loc_06030DFA`, after a FrameSync) |
| 0x1A 26 | 0x060330F4 | `sub_060330F0`: continue prompt (creates ContinueBoard) |
| 0x17 23 | 0x0603314A | `sub_06033148`: game-over transition (then calls `sub_06037612`) |
| 0x16 22 | 0x06037692 | GameOver registration `sub_06037612` |
| 0x14 20 | 0x0603EFE4, 0x0603F668, 0x06041EF4, 0x0604261A, 0x060451F4, 0x06045A66 | board cleared (Classic/Greatwall/Beijing; 0x5A- or 0x78-frame state with `sub_06033F56(5,2)`) |
| 0x17 23 | 0x0603F01C, 0x0603F0AA, 0x06041F34, 0x06041FA4, 0x06045234, 0x06045294 + state-8/10 sites | no moves left / time up (300-frame state, `sub_0603443A(0,5)`) |
| 0x02 2 | 0x0604E20C | Bonus game (`loc_0604E1D2`, BonusInstBoard region) |
| table | 0x06033D38, 0x06033D68, 0x06033D76 | **StageBgm** `sub_06033D20(n)` below |

`sub_06033D20(n)` -- the scene->song table at **0x060671AC** (17 bytes):
`00 | 01 02 03 04 05 07 08 09 0A 0C 12 19 | 10 | 06 0B 0E`.

- demo/attract (0x0609E5B0 != 0, set by TitleMain/DemoMain): song = tbl[n]
- mode 0x0609E5A8 == 3 (Qingdao): song = tbl[14 + n], n = level 0x0609E5C0 (0..2) -> 6, 11, 14
- n == 0: song 0; n == 0x1D: song 0x10 (16); otherwise song = **tbl[1 + n % 12]**
  (`sub_0605238C` = modulo helper; not random).

Callers: GameMain registration `sub_06032494` (n = 0x060A0E60 after a win box,
0x0609E5C0 for Qingdao, else the stage 0x0609E5B8), the mode tasks after a
reset/retry (`sub_06033F56(-1,0)` then StageBgm(stage)), `sub_0603A022`.

### PlaySe(id) -- every site (event names inferred from context)

| Id | Sites | Event |
|---|---|---|
| 2 | 0x060373C8 | TryAgainBoard choice confirmed |
| 6 | SelMain 0x0602EB48 x3, ConfMain 0x0602C91A, MapMain 0x0602FD72 | cursor moved (mode / item / map) |
| 7 | ConfMain 0x0602C91A & `sub_0602CBA0`, RankNaming 0x0602F10C, menu 0x0604EFD6/0x0604F034 | value changed / letter cursor / menu scroll |
| 8 | RankNaming 0x0602F10C; menu 0x0604EACC, 0x0604ECD8, 0x0604EEC0, 0x0604EF64 | letter entered / menu item opened |
| 9 | RankNaming 0x0602F10C | letter deleted |
| 0xB | HelpBox 0x060348BC, BackBox 0x06034CF6 | box opens |
| 0xC | SelMain x5, RankNaming, MapMain 0x0602FF08, WinBox2 0x0603AA9A/0x0603B5A2, ConfMain 0x0602C792 | confirm |
| 0xD | menu 0x0604EC80 (after BackBox), 0x0604EE68 (after PauseBoard) | box closed |
| 0xE | ConfMain 0x0602C91A (reset to defaults `sub_0602292C`), PauseBoard 0x06035272 | pause / reset |
| 0xF | SelMain x4 (back to title), RankNaming, WinBox2 0x0603B758/0x0603B79C | cancel / back |
| 0x13 | Classic 0x06040D5C, Greatwall 0x06043B0C, Beijing 0x06048708, Qingdao 0x0604C5A0, BonusPai 0x0604D802 x2 | pair matched and removed (score + time bonus) |
| 0x15 / 0x1D | PaiDelEffect `sub_06037C3E` | tile-removal effect: 0x15 for tile set 0, 0x1D for sets 1-2 |
| 0x1B | Classic 0x06041270, Greatwall 0x06043F00, Beijing 0x06048688, Qingdao 0x0604CAEC | selected tile deselected |
| 0x2D | Classic 0x06040660, Greatwall 0x0604336C, Beijing 0x060469B4 (every 4th), Qingdao 0x0604BE08 (every 8th) | board dealing tick |
| 0x2E | Classic 0x06041238, Greatwall 0x06043ECC, Beijing 0x06048A22, Qingdao 0x0604CACE; SelMain x2 | invalid pick / denied (SelMain: `sub_06023AA4(2)` == 0) |
| 0x32 | HelpBox, BackBox, PauseBoard | box closes |
| 0x34 | RankNaming 0x0602F10C (+0x48 == 0) | name entry done / new record |
| 0x3C | Greatwall 0x0604288C (wall shift), Beijing 0x06048F94 x3 (hit mark) | tiles slide / hit |
| 0x3D | `loc_06036146` (StageBoard helper) | stage board appears |
| 0x51 / 0x52 | pad routine `sub_0602374C` 0x0602386E / 0x06023844 | debug toggle of 0x0609E599 with Z held and R pressed (on / off) |
| 0x53 | dead hook `sub_06010B64` | -- |
| item 8 | 0x0602C804 | ConfMain SE test (any 0..82) |
| 54..71 | tile drawers Classic `sub_0603F962`, Greatwall `sub_06042A58`, Beijing `sub_06045EDC`, Qingdao `sub_0604AFF4` | tile animation voice: byte +8 of the 12-byte tile entry in the tile-set table `0x0606893C[set 0x0609E5A0]` (sets 0x0606746C / 0x06067B5C / 0x0606824C -> ids {69,71} / {63,66} / {54,59}, -1 = none), only when config item 2 (0x0609E59F) is on and the tile has an animation script (+0) |

The menu sites 0x0604EACC..0x0604F034 are in `sub_0604EA20` (a tracer orphan
reached through a state pointer, before the PlCur registration).

## 5. Music vs jingles

| Sequence | Role | Evidence |
|---|---|---|
| 0, 1-5, 7-10, 12, 18, 25 | stage music | StageBgm table, 2-track, 1.1-3.8 KB |
| 6, 11, 14 | Qingdao level music | table |
| 16 | stage 0x1D music | table |
| 2 | also the bonus game | 0x0604E20C |
| 13, 15, 27 | select / config / title | 27 is 1-track, 4,256 bytes |
| 17, 19, 21, 28 | ending 2 / ranking / stage map / ending 1 | |
| 20, 22, 23, 26 | jingles: cleared / game over / game-over transition / continue | shortest (452-874 bytes); 20, 22, 23 are 1-track |
| 24 | **unreferenced** (only reachable from the BGM test) | |

## 6. Timing

- Tempo is the driver's alone: the SH-2 never sends a tempo (0x06/0x07)
  command (`sub_060AB910` has no callers) and never reads the status areas.
- The only per-frame sound work is `sub_0602123C` from the V-blank-OUT
  handler (0x0602188C), the SE stream pump; the frame loop itself (docs/
  frame.md) has no sound call. Every command send busy-waits on the ring,
  and PlayBgm waits twice for the ring to drain.
- Fades: the driver performs them (SetSeqVol with fade 0x28); the SH-2
  just issues the command together with the palette fade.

## Open

- The meaning of commands 0x82 (0x0F), 0x83 (0), 0x87 (0,0), 0x0C, 0x0D and
  the fade unit of 0x05: need the 68000 driver.
- Whether the driver really copies map 0 from 0xA000 to 0x500 on command
  0x08 (inferred above), and the purpose of the 0x6000 fill at 0xC000.
- The true SE sample rate (12 kHz per the code's pitch math vs 24 kHz per
  the field reading) -- decide by listening.
- The u16 0x400 size field of StartPcm: samples (matching the 0x800-byte
  ring) or another unit.
- Sequence 24's use, if any; the exact scene names behind "RankMain" and
  "MapMain" (DbgPrint names, not in docs/eve.md's Eve table).
- What 0x0609E599 (SE 0x51/0x52 toggle) enables.
