# The sound driver's sequence and tone formats

What the 68000 driver in BGM.SND (Sega standard sound driver "ver1.29
95/01/24 SATURN(S)isoda00", block 0) does with a sequence bank, a tone bank
and the host's commands, read from its disassembly (`tools/dis_m68k.py` ->
`build/m68k.lst`). `tools/sat_seq.py` decodes the 29 sequences with the rules
below and `test/golden/audio_sha1.txt` pins the result. Addresses are 68000
addresses = offsets inside the driver blob; the blob sits at BGM.SND file
offset **0x80**, so file offset = 0x80 + address. The driver is loaded at
sound RAM 0, the SCSP registers are at 0x100000 (`a5`), its work area at
0x6000 (`a6`). The SH-2 side (commands, call sites) is docs/audio_engine.md;
this document corrects three of its inferences (marked *corrects*).

## 1. Where the code is

| Address | File offset | What | Evidence |
|---|---|---|---|
| 0x0000-0x03FF | 0x0080 | 68000 vectors: reset PC 0x1000, IRQ level 2 (vector 0x68) = 0x139C, everything else 0x1614 (sets an error bit, resets) | vector table |
| 0x0400 | 0x0480 | driver header read by the SH-2 library: `+0 0x440 +4 0x700 (command ring) +8 0x500 (map table) +C 0x600 +14 0x480` | docs/audio_engine.md |
| 0x0440 | 0x04C0 | `0x1000 0x5000 0xA000 0x1000 0x6000 0x4000`; **0x450 = 0x6000** is the work-area base the sequencer module reads through `movea.l $450.w` | 0x4A38, 0x49D4 |
| 0x1000 | 0x1080 | reset: clears registers, `scsp_init_slots` 0x34E2, `scsp_init_regs` 0x3576, then the main loop 0x106A | |
| 0x106A | | main loop: on SCSP timer A (0x420 bit 6, reload 0x418 = 0xA7: 89 samples = 495.5 Hz) -> `host_cmd_dispatch` via 0x11A6, voice service 0x1134 (8 of 32 voices per pass), pan/mono refresh 0x1480 | |
| 0x11A6 | | host ring poll: 8 slots x 16 bytes at sound RAM 0x700; a slot with byte 0 != 0 is copied to the log at 0x800 (u16 tick 0x1838 stamped after it), dispatched, then its first word is zeroed (the "taken" signal the SH-2 library waits for) | 0x11AA-0x1202 |
| 0x1696 | | **host command dispatch**: command byte 0x00-0x10 -> `host_cmd_table` 0x1716; 0x80-0x8F -> `host_cmd80_table` 0x16B2 (0x91+ ignored) | |
| 0x139C | | **IRQ level 2 = SCSP timer B** (reload 0x41A = 0x1D4: TBCTL 1, 88 samples = **501.1 Hz**): 0x181A += 0xA0, 0x1838++, then `seq_tick` 0x4256 with a6 = 0x7F00 | |
| 0x219C | | MIDI-message consumer: 4-byte messages from the queue 0x7A00 (`{class, chan\|flag<<4\|slot<<5, data1, data2}`, write index 0x7840, read index 0x7842) -> class table 0x21E2 | |
| 0x2C14 / 0x323E | | note on / note off | |
| 0x2202 | | control change: controller -> 128-entry table 0x2216..0x2456; every unsupported controller lands in a stub that posts error `0x22 \| cc<<8` to the status word 0x416 (0x1672) | |
| 0x2B76 | | pitch bend | |
| 0x2EEA | | zone record -> SCSP slot registers | |
| 0x3106 | | note/bend -> OCT/FNS (tables 0x35C2, 0x3682) | |
| 0x4060-0x5048 | 0x40E0-0x50C8 | the **sequencer module**: work area `*0x450 + 0x2000` = **0x8000** (a4), 8 slot records of 0x60 at 0x8100 (a6), 32 note-off timers of 12 bytes at 0x8400 (a5), parser state 8 x 32 bytes at 0x4CB6 (inside the code) | 0x4A38 |
| 0x4C54 | 0x4CD4 | **the sequence parser** `seq_parse(d0 = mode, d1 = slot)`; 0x4C70 reads one event, 0x4DE2 dispatches bytes >= 0x80 through the 128-entry word table **0x4DF2** | |

The second driver copy in A00.BIN (v1.27, "ver1.27 94/11/21") is never run
by the game. File offset 0x458B8 (VA 0x060558B8) is its *code* start, i.e.
driver address 0x1000 -- the copy has no vector table; `dis_m68k.py --a00`
pads it into place (3205 instructions traced from 0x1000; its one `rte` is
at 0x13A2, so the timer handler lies just before it and needs `--entry`).
Only 1,097 of the 16,456 code bytes agree with v1.29 at the same address:
the routines moved, so nothing in this document should be assumed to hold
for it.

## 2. Host commands, as the driver implements them

Command byte = ring slot byte 0; arguments follow from byte 2. Table 0x1716
(0x00-0x10) and 0x16B2 (0x80-0x8F):

| Cmd | Handler | Arguments and effect |
|---|---|---|
| 0x01 | 0x1756 `cmd01_start_seq` | `seq bank song pri x`: `find_sequence` 0x1DF6 walks the map table 0x500 for type 0x10 (sequence bank) with that bank, checks `song < u16 count`, takes `u32 offset[song]` -> `seq_cmd_start` 0x4060: slot record state 1 (2 while fading), `seq_start` 0x438E reads the header, tempo entry 0 and the first event |
| 0x02 | 0x1776 -> 0x406A | `seq`: stop (state 0), all its voices keyed off through `seq_kill_notes` 0x4A54 |
| 0x03 / 0x04 | 0x1786 / 0x1792 | `seq`: pause (flag bit 6, state 3/4) / continue (state 1/2) |
| 0x05 | 0x179E -> 0x4088 | `seq vol fade`: target attenuation `+0x22 = 127 - vol`; fade != 0 -> step `+0x26 = (\|target - current\| << 8) / fade` applied every 50 ticks of the 500 Hz IRQ = **every 100 ms** (0x472C-0x479C), i.e. `fade` is in units of 100 ms (the game's 0x28 = 4 s); reaching attenuation 0x7F00 stops the sequence (0x477C) |
| 0x06 | 0x17AE -> 0x4344 | stop all 8 sequence slots |
| 0x07 | 0x17BA -> 0x42F8 | `seq ? ? s16`: tempo scale: tick increment = nominal x (0x1000 + s)/0x1000 (s >= 0) or / (0x1000 - s) (s < 0); unused by the game |
| 0x08 | 0x14D0 `cmd08_chg_map` | `map`: zero the 32 x 8-byte map table at 0x500, the tone-bank pointers (+4) of the 256 channel records at 0x6000, the state bytes of the 32 voice records (0x7000, 0x40 each); copy map `map` (the list at 0xA000, entries end with a byte >= 0x80) to 0x500; clear the ring. *Confirms* docs/audio_engine.md's inference |
| 0x09 | 0x17CA | `u32`: push one raw 4-byte MIDI message into the 0x7A00 queue (see section 6); unused by the game |
| 0x0A / 0x0B | 0x17F2 / 0x17FC | set / clear bit 7 of work byte 0x8002: enables the once-per-8-ticks status export 0x4956 (DSP peak meters -> status area) |
| 0x0C | 0x1806 | clear the command log 0x800-0xBFF ("all stop" in the library's naming; it stops nothing) |
| 0x0D | 0x1818 | re-run `scsp_init_slots`/`scsp_init_regs`: silence every slot |
| 0x0E | 0x184E | `u16 slot<<8 \| ?, pan`: force the pan of all 16 channels of sequence slot `slot` (pan byte negative = release the override) |
| 0x80 / 0x81 | 0x18CE / 0x1912 | effect-send level / pan of SCSP slots 16 and 17 (the CD-DA inputs) |
| 0x82 | 0x1956 | `v`: **SCSP master volume** `0x400 low nibble = v & 0xF`; the game's 0x82 (0x0F) = full volume. *Corrects* "mixer select" |
| 0x83 | 0x1962 -> 0x2A52 | `n` (< 0x10): load DSP effect program `n` from the effect bank (map type 0x20): copies 0x500 bytes to 0x100700 (COEF/MADRS/MPRO), sets the ring buffer register 0x402 and clears the ring buffer; also installs the bank's 18 mixer bytes. *Confirms* "effect change" |
| 0x85 / 0x86 | 0x196C / 0x1BEC | StartPcm / StopPcm (the SE streams) as in docs/audio_engine.md |
| 0x87 | 0x1C30 | `slot level`: byte `level` -> mixer byte `0x787E[slot]` and SCSP slot register 0x17 (EFSDL/EFPAN) of slot `slot` (< 18). The game's (0, 0) zeroes slot 0's effect send |
| 0x88 | 0x1C4E | `i j`: write 8 bytes from the table 0x415E + j*8 into DSP COEF at 0x100700 + hdr[5] + i*8 (effect parameter) |
| 0x8A | 0x1C6A | `n`: hardware tests (RAM check 0x1CA4/0x1CA8, register check 0x1D14, test tone left/both/right 0x1D7A/0x1D80/0x1D86) |
| others | 0x1710 | no-op |

Status: 0x416 = last error (`0x22 | cc << 8` for an unsupported controller,
0x1C/0x1D/0x1E for MIDI classes 0xA/0xD/0xF, 0x03 for bad PCM channel...),
0x418 test results, 0x420-0x423 flag bytes, status area at 0x404-relative
offsets 0x80 (per-slot state/error written by `seq_post_status` 0x4AEE),
0x90-0x9E (DSP meters), 0xA0 (8 x u16 mixer level readbacks), 0xB0 (8 x u16
elapsed 100-ms counters, 0x47B2). The game reads none of it.

## 3. The sequence bank and a sequence

The bank (BGM.SND block 4, file offset 0x5DE52, 54,792 bytes; sound RAM
0x14040 through map type 0x10): `u16 count` then `count` x `u32 offset`
from the bank start (`find_sequence` 0x1E5E-0x1E6C: `cmp.w (a2), song;
adda.l 2(a2, song*4)`).

A sequence (`seq_start` 0x43EA-0x4464, `seq_parse` modes 1 and 2 at
0x4FD2/0x4FEA):

| Offset | Size | Meaning | Evidence |
|---|---|---|---|
| +0 | u16 | **ppqn**, checked `0x18 <= ppqn < 0x3C1` (24..960); all 29 use **480** | 0x43EA-0x43F8 |
| +2 | u16 | number of tempo-map entries (2 for the looping stage tunes, 1 for the jingles/title) | implied by +4 = 8 + 8*n |
| +4 | u16 | offset of the event stream (0x18 / 0x10) | 0x4FD2 `adda.w $4(a0), a0`, also the base for 0x81 macros (+0xC of the parser state) |
| +6 | u16 | offset of the tempo-map entry to loop to when the map ends, 0 = hold the last tempo | 0x4FFC-0x5006, 0x5020-0x5038 |
| +8 | 8*n | tempo map: `{u32 ticks, u32 microseconds per quarter note}`; tempo must be 200,000..1,500,000 us (40..300 bpm) else the slot posts error 0x83 | 0x442A-0x443A, 0x46E6 |
| +track | ... | the event stream, one per sequence (there are **no tracks**; docs/audio_engine.md's "2-track" counts tempo entries) | |

Sequence slot record (0x60 bytes at 0x8100 + slot*0x60; `seq_start`
0x438E-0x44CC, `seq_slot_tick` 0x469A): `+0 flags (bit 7 playing, 6 paused,
4 fading, 0 stream ended), +1 slot, +2 state (0 idle, 1 playing, 2 playing
while fading, 3/4 paused), +3 last error, +4 priority, +5 flag, +6 ppqn,
+8 u32 us/quarter, +C u32 tempo-entry ticks, +10 sequence address, +14 tick
increment (8.8), +18 delta countdown (8.8), +1C tempo-entry countdown (8.8),
+20 active note count, +22 target attenuation, +24 current attenuation,
+26 fade step, +28 gate << 8 of the pending event, +2C..+2F pending event
{flag, status\|channel, data1, data2}, +30 nominal tick increment (for
command 0x07), +34/+35 100-ms counters, +38/+3C status pointers`.

Timing: on each 500 Hz IRQ a slot advances by `+0x14 = 0x7D000 /
(us_per_quarter / ppqn)` ticks in 8.8 fixed point (0x7D000 = 512000 =
2000 us << 8, so the driver assumes a 2.000 ms IRQ; the real period is
88/44100 s = 1.9955 ms, music runs 0.23 % fast). The tempo map is walked by
ticks: entry `i` lasts `ticks_i`, then the next entry (or the loop entry) is
loaded (0x46AA-0x4720). In the data every entry of a map carries the same
tempo; entry 0 lasts 59 ticks (the CC preamble) and entry 1 exactly the
loop body, so a tempo change never happens.

## 4. The event stream

Read by `seq_parse_event` 0x4C70 and the byte table 0x4DF2 (entry
`(byte - 0x80) * 2` = a 16-bit offset from 0x4DF2). Registers d0-d6 are
zeroed before every parse (0x4C62), which makes the 0x4C7E-0x4C8A
arithmetic significant (see the note event). Every event ends with a
**delta** byte: the number of ticks the sequencer waits *before* the event
fires (`+0x18` countdown, 0x47CE-0x47DE); several prefix bytes and the
note's own high bits add to the delta and to the gate before the event.

| First byte | Bytes | Meaning | Handler |
|---|---|---|---|
| **0x00-0x7F** `g d c c c c c` | `b0 note vel gate delta` | **note on** on channel `b0 & 0x1F`; `gate += gate_byte + (bit 6 of b0) * 256`, `delta += delta_byte + (bit 5 of b0) * 256`. The note-off is scheduled `gate` ticks after the note-on (`seq_schedule_noteoff` 0x4B18, the 32 timers at a5, `seq_noteoff_tick` 0x48E8 emits 0x8n note velocity). Velocity 0 would be a note-off (0x2C16); none occurs | 0x4C70-0x4C9C; bit 6 through d3's high byte (`move.w d7,d3` of b0*4 then `move.b (a0)+,d3`), bit 5 through d7's high byte |
| 0x80 | 1 | error 0xFF (stops the slot with status 0xFF) | 0x4FB8 |
| **0x81** | `81 hi lo n` | **macro**: continue at `track_base + hi:lo`; after `n` events (each note/CC/program/bend counts, prefixes do not) jump back to the byte after the macro; `n` = 0 never returns. One return slot only (parser state +8, +0x18) | 0x4EF2, count at 0x4DB6 |
| **0x82** | `82 delta` | **loop marker**: `delta` is added; the first occurrence records the position after it (state +4), every later one jumps there -- an infinite loop. All stage tunes end with `82 xx 83`, the jingles/title with `83` alone | 0x4F0E |
| **0x83** | 1 | **end**: the slot sets flag bit 0 and stops once its scheduled note-offs are done (0x4836, 0x4930-0x4950) | 0x4F30 |
| 0x84-0x87 | | error 0xFF | |
| 0x88 / 0x89 / 0x8A / 0x8B | 1 | gate += 0x200 / 0x800 / 0x1000 / 0x2000 | 0x4F84, table 0x4F98 |
| 0x8C / 0x8D / 0x8E / 0x8F | 1 | delta += 0x100 / 0x200 / 0x800 / 0x1000 | 0x4F8E, table 0x4F98 |
| 0x90-0x9F | | error 0xFF | |
| **0xA0-0xBF** | `sn d1 d2 delta` | 3-byte MIDI message, status `s`, channel `n \| (bit 7 of d1) << 4`, `d1 &= 0x7F`. **0xBn = control change** (controller d1, value d2); 0xAn (poly aftertouch) is rejected by the consumer (error 0x1C) | 0x4F4C |
| **0xC0-0xDF** | `sn d1 delta` | 2-byte message: **0xCn = program change** d1; 0xDn rejected (0x1D) | 0x4F36 |
| **0xE0-0xEF** | `en v delta` | **pitch bend**: the consumer gets `{0xEn, 0, v}`, bend = `(v << 7) - 0x2000`, so `v` is the MSB: 0x40 = centre, 7-bit range | 0x4F40, 0x2B76 |
| 0xF0-0xFF | | error 0xFF | |

The parser returns `(status, channel | flag, data1, data2, delta, gate)`;
`seq_slot_tick` 0x469A stores the pending event at slot +0x2C..+0x2F, waits
its delta, emits it through `seq_emit_midi` 0x4B64 into the 0x7A00 queue
(consumed by 0x219C in the main loop) and immediately parses the next one,
emitting again while the accumulated delta stays <= 0 (0x4882-0x48B2).

What the 29 sequences use: notes on channels 1-11 (never 0; channel 6 or
the highest channel carries the drum kit, program 0); controllers **64
sustain** (always 0), **32 bank select** (always 0), **91 effect send**
(channel 1, value 0), **16 mixer preset** (channel 1, value 1), **7
volume**, **10 pan**, and **1 modulation** in sequence 16 only; program
changes to 0-13; pitch bend in 27 (title) and a few others. No 0xAn/0xDn
messages, no zero gates, no velocity-0 notes (`sat_seq.py --selftest`
checks these). `sat_seq.py --summary`:

```
seq  bytes   ticks  loop@   seconds  bpm     notes  (loop@ = tick of the first 0x82; ticks = second 0x82 or 0x83)
  0   2030   30779    59    34.98  110.0     731   loop body 30720 ticks = 16 bars, = tempo entry 1
  8   1996   31259   539    31.51  124.0     572   loop body 30720
 11   3728   40379  1979    38.83  130.0     805   loop body 38400 = 20 bars
 16   2528   26939  3899    24.58  137.0     496   loop body 23040 = 12 bars
 20    546    4860   ---     4.67  130.0      93   jingle, ends
 27   4256   46679   ---    46.68  125.0    1085   title, ends
```

(every loop body is a whole number of bars and equals the sequence's tempo
entry 1, which is how the decoding was validated).

## 5. Channel messages in the driver

Channel state: 16-byte records at 0x6000 + (slot*32 + channel)*16 (256 of
them; the record index is `0x180A = slot*0x200 + channel*16`, 0x21B6-0x21CC,
fields addressed as `n(a6, d0.w)`):
`+0 program, +1 pan (bit 7 = set by CC 10, bit 6 = forced by command 0x0E,
bits 4-0 = 5-bit sign-magnitude pan), +2 volume (0x7F default), +3 flags
(bit 7 = mono mode, bit 6 = sustain), +4 u32 tone-bank address, +8 s16 bend
in 1/256 semitone, +A/+B/+C last three notes (mono/legato), +D velocity, +E
s8 level offset (program header byte 3)`.

| Message | Handler | Effect |
|---|---|---|
| CC 32 bank | 0x157C `cc32_bank_select` | `find_tone_bank` 0x13F4 looks up map type 0x00 with bank = value & 0xF and stores the 20-bit address at +4, program := 0, volume := 0x7F (0x1584-0x1590). Bank 0 = sound RAM 0x22040 |
| program change | 0x159C | `program < (u16 bank[0] - 8) / 2` else error bit 5; channel +0 = program; +8 = 0 |
| note on | 0x2C14 `note_on` | program record = bank + `u16 bank[8 + program*2]`; collects every zone whose key range holds the note (up to 32) into the list 0x7900; allocates a free SCSP slot per zone (voice records 0x7000 + slot*0x40: +1 channel, +2 note, +3 velocity, +6 slot base, +8 zone pointer, +0x36 note level) and programs it (`voice_program` 0x2EEA), then keys on with KYONEX (0x2EAA) |
| note off | 0x323E | poly mode: every voice of (channel, note, slot) is keyed off (`(a5) = (v & 7) \| 0x10`, i.e. KYONB cleared + KYONEX) so the SCSP EG enters its release; if the channel's sustain bit is set the voice is only marked (+5 bit 1) and released when CC 64 turns off (0x29C6-0x2A1A) |
| CC 7 volume, CC 11 expression | 0x28DE (same handler) | channel +2 = value; every active voice with velocity sensitivity: `TL = ~((notelevel * (2*vol)) >> 16)` |
| CC 10 pan | 0x2936 | `p = value >> 2 - 16`; negative -> `0x10 \| -p`; written to DIPAN (register byte 0x16 low 5 bits) of the channel's voices; in mono mode (0x1831 bit 7, sound RAM byte 0x483 bit 7) pan is forced to 0 |
| CC 64 sustain | 0x29B2 | value bit 6 |
| CC 1 modulation | 0x2868 | for voices whose zone has +0xE bit 7: LFO register byte 0x13 = `zone[+0x15]` masked by `value * 2 & 0xE0`; the bank's zones have +0xE = 0, so **no effect here** |
| CC 16 | 0x1442 | mixer preset `value`: 18 bytes from the effect bank -> 0x787E and SCSP slot registers 0x17 (effect send per slot) |
| CC 91 | 0x283E | effect send level (bits 6-4 of the value) of SCSP *slot* `channel` (< 18) |
| pitch bend | 0x2B76 | 14-bit value - 0x2000, scaled by the program header's bend range nibble through the table 0x2BAC (nibble = range in semitones: 0 none, 1 >>5, 2 >>4, 3 >>4 + >>5, 4 >>3, ..., 12 >>1 + ...), stored at channel +8 in **1/256 semitone**; applied by the per-voice service (0x1154-0x116E adds it to the voice's pitch input) |
| CC 17 | 0x27FE | pan of mixer slot `channel` (< 18) |
| anything else | 0x1672 | error `0x22 \| cc << 8`, ignored |

Velocity -> level (0x2FB4-0x30C2, taken by every zone here because DISDL !=
0 at 0x2F98): `level = velocity` through velocity curve 0 (bank table at
bank+2: `0a 7f 7f ...` = mode 2, no breakpoints, identity), then
`notelevel = 2*vel * (255 - zone[+0xF])` (0x3080-0x308C), `TL = ~((notelevel
* (2*vol & 0xFF)) >> 16 +- channel[+E])` (0x3092-0x30C2). With zone level 0
and volume 127: `TL = 255 - (vel * 127 * 1020) >> 16` = 4 at velocity 127,
129 at velocity 64 (the SCSP TL step is 0.375 dB, so velocity 64 is -47 dB:
a steep, linear-amplitude-like curve).

Pitch (`voice_pitch` 0x3106, per voice, every 4th main-loop pass and at
note-on): `s = note + (zone[+0x1A] signed + bend + envelopes) / 256 - zone[+0x19]`
semitones; `T1 = 0x35C2[(s_int + 0x60) & 0xFF]` gives `OCT = T1 >> 4`
(signed, 0x10 per octave, T1[0x60] = 0) and semitone `T1 & 0xF`;
`FNS = 0x3682[semitone*128 + frac/2] + 0x100 * (index >= 0x1EF, 0x383,
0x4D9)` = `1024 * (2^(s/12) - 1)` within 1. So **zone byte +0x19 is the
MIDI note at which the sample plays at 44,100 Hz** (sample rate = 44100 x
2^((note - basekey)/12)), and +0x1A a fine tune in 1/256 semitone (0 in
this bank).

## 6. The tone bank (block 2, file offset 0x50FA, 362,520 bytes, sound RAM 0x22040)

Header: `+0 u16 size of the program table = 8 + 2*nprog (0x48: 32 entries),
+2 u16 offset of the velocity-curve table (0x6C; 6-byte records `{mode,
{threshold, ?, ?} x up to 3}`, one record here), +4 u16 offset of the
pitch-envelope table (0x76; unused, zone +0x1E indexes it, +2 bit 7 enables),
+6 u16 offset of the LFO table (0x80; 4-byte records, zone +0x1F indexes it,
+2 bit 6 enables), +8 u16 offset[nprog]`. Only programs **0-13** are real
(0x84..0x45B); entries 14-31 point 4 bytes apart into a padding pattern
(0x45C..0x4A3), and the sequences never select them. Sample data runs from
0x684 to the end of the block.

Program record: `+0 flags (bits 6-4 mode: 0 = poly, else mono/legato at
0x2CF6-0x2D04; bits 3-0 = pitch-bend range in semitones), +1 ?, +2 bits 6-0
= zones - 1 (bit 7 = error), +3 s8 level offset -> channel +E`, then
`zones` x 32-byte zone records. All 14 programs have `02 00 zz 00`: bend
range 2 semitones, poly, no offset; program 0 is a 16-zone drum kit (one key
per zone), programs 1-13 have one zone covering keys 0-127.

Zone record (32 bytes; register images are written verbatim by
`voice_program` 0x2EEA; SCSP slot register layout in the last column):

| Offset | Size | Meaning | Written to |
|---|---|---|---|
| +0 / +1 | u8 | low / high key of the zone (inclusive, 0x2CA2-0x2CAC) | |
| +2 | u32 | SCSP registers 0x00-0x03 image **+ bank address**: bits 31-16 = `KYONEX KYONB SBCTL(2) SSCTL(2) LPCTL(2) PCM8B - - - SA19-16`, bits 15-0 = SA low. Bits 13-12/6-4 of the top word double as driver flags (+2 bit 5: skip the velocity path; bit 6: LFO table; bit 7: pitch-envelope table). Here every zone has SSCTL 0 (PCM), **LPCTL 0 (no loop)**, PCM8B 0 (**16-bit**), flags 0 | 0x2F12-0x2F1A |
| +6 | u16, u16 | LSA loop start, LEA loop end, in samples from SA | regs 0x04/0x06 |
| +0xA | u16, u16 | EG: `D2R(5) D1R(5) EGHOLD AR(5)` and `LPSLNK KRS(4) DL(5) RR(5)` | regs 0x08/0x0A |
| +0xE | u8 | register byte 0x0C (STWINH/SDIR); its bit 7 also enables CC 1 | 0x2F38 |
| +0xF | u8 | zone level (attenuation, 0 = full) folded into TL | 0x3082 |
| +0x10 | u16 | register 0x0E (MDL/MDXSL/MDYSL; modulation sources resolved from +0x1B/+0x1C by 0x2E82-0x2EA0 when nonzero) | 0x2F1E |
| +0x14 | u16 | register 0x12 (LFO: LFORE LFOF(5) PLFOWS(2) PLFOS(3) ALFOWS(2) ALFOS(3)); masked with 0xFF18 when +0xE is negative | 0x2F34-0x2F42 |
| +0x16 | u16 | register 0x14 (ISEL/IMXL, DSP send) | 0x2F46 |
| +0x17 | u8 | low byte of the above; bits 2-0 also gate the velocity path | 0x2F8E |
| +0x18 | u8 | register byte 0x16: DISDL(3) direct level, DIPAN(5) default pan (overridden by the channel's pan when CC 10 was seen) | 0x2F4C-0x2F78 |
| +0x19 | u8 | **base key** (section 5) | 0x3122 |
| +0x1A | s8 | fine tune, 1/256 semitone | 0x310C |
| +0x1B / +0x1C | u8 | modulation source zone indexes (bit 7 = flag) | 0x2E88-0x2E9A |
| +0x1D | u8 | velocity curve index | 0x2FCE |
| +0x1E / +0x1F | u8 | pitch-envelope / LFO table indexes | 0x3200, 0x318A |

The samples: 16-bit big-endian signed PCM, `LEA` samples from `SA`
(bank-relative), tiling 0x684..0x5880A in program order. Because LPCTL is 0
everywhere the loop points are inert -- each note plays its sample once and
the EG shapes it (drum zones: AR 31, RR 0; pads: e.g. program 2 `3A9F 0116` =
AR 31, D1R 10, D2R 7, DL 8, RR 22). Programs 3, 6, 8, 9 and 11 carry a
pitch LFO in register 0x12 (`4E60` = LFOF 19, triangle, PLFOS 3: vibrato).
Sample rate per zone follows from the base key (a melodic zone with base key
0x54 = 84 plays its recording at 44.1 kHz for MIDI note 84, i.e. the
recording is pitched two octaves below where it sounds). `sat_seq.py` does
not decode the bank; the numbers above come from a one-off dump.

## 7. What this means for the Loopy port

- Music = one event stream per song, 480 ppqn, constant tempo, note
  on/off with gate, program per channel, CC 7/10, loop point from 0x82.
  `sat_seq.py` gives the note lists directly; nothing needs the SCSP.
- Channel -> instrument: program numbers 0-13 (0 = kit on the last used
  channel) map to uPD937 tones by ear; the base keys above tell the
  original pitch of each sample.
- Velocity to level is the driver's steep curve (section 5); the port can
  keep MIDI velocity and let the synth's own curve apply.
- Pitch bend (title, a few tunes) has a 2-semitone range with 7-bit
  resolution; fades are 100 ms x fade steps.

## Open

- Zone record bytes +0x12/+0x13 are never read by the code paths traced
  (0x2EEA writes +0x10 as one u16 and +0x14 as the next); their role, if any,
  is unknown (all zero in this bank).
- The per-voice software envelopes (`voice_service` 0x1134: bit 5 pitch
  envelope 0x1204, bit 6 volume/LFO envelope 0x12A6 stepping through the
  bank's +4/+6 tables) are not decoded beyond noting that no zone enables
  them.
- Program header byte +1 is not read anywhere traced.
- The 0x800-0xBFF command log format beyond `{u16 cmd, 12 bytes args, u16
  tick}` and the status area contents are not documented (the game never
  reads them).
- The drum-kit zones 14/15 (keys 0x3C/0x3E) share sample 0x4A98A with LEA
  0xF7F, which overlaps zone 2's sample at 0x4B90A; the SCSP simply plays
  through into the next sample. Whether that is intended is unknown.
- The velocity-curve record format (6 bytes, up to three
  `{threshold, add, shift}` triples through the mode table 0x3010) is only
  read as far as the single identity curve needs.
- The v1.27 driver in A00.BIN is not compared with v1.29.
