# Audio: the reduction to loopy-soundlib

How the Saturn's music and effects become tables for the Loopy's uPD937
synth.  The engine side (commands, call sites, the ADPCM stream pump) is
docs/audio_engine.md; the 68000 driver's sequence and tone-bank formats are
docs/audio_seq.md.  This document is the port: the pipeline, what it keeps,
what it drops and why, the two hand-made assets, and what is still open.

## The pipeline in one picture

```
disc  BGM.SND block 4 --sat_seq.py--> 29 event lists (notes, programs, bends, CCs)
disc  BGM.SND block 2 --sh_audio.py --bank--> the 14 programs' zones (for the map)
disc  SE.SND          --sat_adpcm.py--> build/se/seNN.wav + features (for the designs)
assets/audio/instruments.toml   Saturn program -> uPD937 preset (hand-made)
assets/audio/sfx.toml           effect id -> gesture design (hand-made)
                       --sh_audio.py--> src/sh_gen/sh_audio.h (stamped, gitignored)
                                        sh_song[29], sh_sfx_bank, sh_sfx_index[84]
platform/lp_sfx.c      PlayBgm / PlaySe -> LPS_MusicPlay / LPS_SfxPlay
```

Nothing derived from the disc is committed: the header carries the
generated-file stamp the pre-commit hook refuses, the WAVs live under
build/, and `test/golden/audio_bake_sha1.txt` holds only SHA-1s of the
baked tables.

## Running it

```
python3 tools/sat_adpcm.py --verify --wav --features   # decode SE.SND, print the numbers
python3 tools/sat_adpcm.py --dump 0x13                 # one effect's envelope
python3 tools/sh_audio.py --bank                       # the tone bank as the map reads it
python3 tools/sh_audio.py --report                     # bake, and say what was dropped
python3 tools/sh_audio.py --check                      # note-offs, drones, gesture limits, wire budget
python3 tools/sh_audio.py --selftest                   # against test/golden/audio_bake_sha1.txt
python3 tools/sh_audio.py --write-golden               # after a deliberate change
```

`sh_audio.py` writes `src/sh_gen/sh_audio.h` on every run (`--no-write`
to skip).  The Makefile does not call it yet (Open); `platform/lp_sfx.c`
already compiles either way through `__has_include("sh_audio.h")` and
`SH_HAVE_AUDIO`.

## The constraints that shape everything

The synth (third_party/loopy-soundlib/README.md, lps_inst.h): four MIDI
channels with 6/4/2/4-note polyphony, halved for the twelve layered
presets; notes 36..96, folded by octaves outside; binary velocity; no
volume, pan or expression; a program change silences its channel; about
500 bytes/s of wire.  The Saturn side had 32 SCSP voices, a 14-program
sample bank, per-note velocity, CC 7 volume and pan, and eight ADPCM
streams for effects.  So the port is a reduction, and the choices below
say where the loss goes.

Channel plan: music on channels 0, 1 and 3 (6, 4, 4 notes), every effect
on channel 2 (2 notes), exactly as the reference project (loopy-
puzzlebobble) does.  `sh_audio.h` exports `SH_AUDIO_MUSIC_MASK 0x0B` and
`SH_AUDIO_SFX_MASK 0x04` for `LPS_Init` (LPS_PLAN_CUSTOM); `platform/
lp_sound.c` still initialises with the library default (music 0 and 3,
effects 1 and 2) and has to switch (Open).

## Music

Each of the 29 sequences becomes one `lps_song_t`:

- **Instruments.** Every note carries its channel's current Saturn program
  (0..13; a note before any program change gets 0, the driver's default,
  and is reported).  The map `assets/audio/instruments.toml` turns the
  program into a preset; two programs on the same preset share a channel.
  The song's **three most-played presets** (by note count) take the three
  music channels, the one needing the most simultaneous notes on channel 0;
  every note on a fourth preset is **dropped**.  `--report` prints the
  count per song.  The worst cases are the tunes with many parts: SelMain
  (seq 13) loses 241 of 568 notes, seq 3 190 of 684, seq 27 (the title)
  202 of 1085, seq 11 176 of 805, seq 16 158 of 496; the stage tunes with
  four parts lose their fourth (46..120 notes each); seqs 10, 20 and 26
  lose nothing.
- **Polyphony.** Over a channel's cap the **oldest sounding note is
  released early** ("stolen") rather than the new one dropped, because the
  Saturn's 32 voices never made the composer economise and a late note is
  usually the melody.  A chord struck at one instant that overflows loses
  its newest (highest) member instead.  The same note struck twice at one
  instant (unison doubling across two Saturn channels) plays once.  A
  retrigger of a sounding note releases it first.  Numbers per song in
  `--report`; nothing is stolen in 21 of 29 songs, seq 10 loses 39 notes
  to it (854 notes on one preset, five at once).
- **One-shots.** Programs 4 and 5 and the drum kit have no loop and
  release rate 0: on the SCSP the sample rings out however short the gate
  (the plucked lead's mean gate is 38 ticks = 40 ms).  The map's `hold_ms`
  lengthens those gates (250 / 280 / 150 ms) so the synth's envelope is
  not cut off at the pluck.
- **Range.** Notes fold into 36..96 by octaves.  Program 8 reaches 103 and
  program 4 100 (folded down); program 11 goes to 35 (folded up).
- **Timing.** Ticks go through the driver's tempo map (480 ppqn, one tempo
  per tune, docs/audio_seq.md section 3) to milliseconds, summed without
  intermediate rounding; the stream is delta-encoded, offs before ons at
  one instant, `LPS_META_NOP` spacers for gaps over 65535 ms (none occur).
- **Loops.** The first 0x82 becomes an `LPS_META_LOOP` marker at its tick
  and `loop_event` points at the event after it -- whose delta is then
  measured from the loop point, which is what `LPS_SeqTick`'s rewind
  assumes; the second 0x82 becomes `LPS_META_END` with `LPS_SONG_LOOPS`.
  Notes starting at or after the end tick are cut (the loop restarts them);
  notes sounding across it are silenced by the END, as the library does.
  A song that bent its pitch gets a centre bend after the marker so a loop
  restarts un-bent.  Jingles (20, 22, 23, 27, 28) end where the driver's
  last note-off falls.
- **Bends** pass through as `LPS_CTRL_BEND` with the Saturn's 7-bit MSB;
  both machines bend two semitones over the sweep.  Bends on the kit or on
  a dropped preset are dropped (5 in the title).
- **Dropped outright:** velocity, CC 7 volume, CC 10 pan, CC 64 sustain
  (always 0), CC 1 modulation (inert on the Saturn too), CC 16/32/91 mixer
  and bank selects.  The library's fade is a thinning, not a ramp; the
  original's 4-second SetSeqVol fades (docs/audio_engine.md) map to
  `LPS_MusicFadeOut` if the port calls it.

`--check` pairs every on with its off statically (a retrigger without a
release, an off without an on, a note held over 12 s are failures), then
plays every song through the library's byte-exact driver model
(`third_party/loopy-soundlib/tools/lps_model.py`, one pass and most of a
second so the loop's rewind is exercised) and fails on a dropped note-off
or anything left sounding after a stop.  Result: no drops, queue high-water
34 of 64 (seq 10), the busiest song 160 bytes/s of the 500 the wire
carries (seq 28), most under 100.

## Instruments

The map's rationale is in `assets/audio/instruments.toml` itself, entry by
entry.  The evidence it is built from (`sh_audio.py --bank`, which also
corrects docs/audio_seq.md's "LPCTL 0 everywhere": bit 5 of the zone's
register image is set for programs 1-3 and 6-13):

| Prog | Zone | Loop | Sample | Envelope | LFO | Base key -> loop pitch | Centroid | Use (notes, keys, mean gate) | Preset |
|---|---|---|---|---|---|---|---|---|---|
| 0 | 16 (kit) | shot | 40..600 ms | AR 31, RR 0 | | GM layout: 36 kick, 38 snare, 42/44/46 hats, 49 crash, 51 ride, 54 tambourine, 60/62 bongo/conga | 0.7..17 kHz | 3578, 36-62, 30 | **39** kit, slots by sample length |
| 1 | 1 | loop 337 = 2 periods | 294 ms | held, RR 19 | | 72 -> C4 (-12) | 0.7 x (sine-like) | 247, 40-60, 381 | **87** synth bass |
| 2 | 1 | same sample as 1 | 294 ms | D1R 10 DL 8 D2R 7: decays | | 72 -> C4 | 0.7 x | 1952, 38-64, 235 | **19** bass |
| 3 | 1 | loop | 114 ms | slight decay then held | vibrato | 96 -> C6 (-12) | 0.7 x | 537, 64-88, 278 | **90** bowed pad (soft lead) |
| 4 | 1 | **shot** | 302 ms | AR 31, RR 0: rings out | | 84 (-12) | 1.3 x | 5309, 46-100, 38 | **96** kalimba, hold 250 ms |
| 5 | 1 | **shot** | 332 ms | rings out | | 84 (-12) | 1.8 x | 570, 55-88, 105 | **1** piano, hold 280 ms |
| 6 | 1 | loop | 276 ms | 220 ms attack, held | vibrato | 72 -> C5 (0) | 3.6 x (bright) | 466, 57-88, 325 | **108** synth |
| 7 | 1 | loop | 322 ms | held, RR 15 | | 84 (-12) | 1.3 x | 188, 66-83, 244 | **16** organ |
| 8 | 1 | loop | 320 ms | AR 15: 190 ms attack | vibrato | 84 (-12) | 1.3 x | 1825, 43-103, 323 | **100** strings |
| 9 | 1 | loop | 82 ms | held, RR 17 | vibrato | 84 (+12) | 2.1 x | 86, 52-88, 274 | **64** brass (layered; part is 2-voice) |
| 10 | 1 | loop | 160 ms | held, RR 31 | | 72 (+12) | 8.2 x (buzz) | 498, 47-71, 247 | **4** guitar (distorted) |
| 11 | 1 | loop 190 | 68 ms | D1R 12 DL 5: decays | vibrato | 60 | 8.1 x | 86, 35-72, 313 | **1** piano |
| 12 | 1 | loop 1265 | 91 ms | fast decay | | 72 -> C4 | 1.3 x | 43, 40-47, 20 | **41** bass |
| 13 | 1 | loop 169 = 1 period | 25 ms | decays | | 60 -> C4 (0) | 1.2 x | 128, 52-64, 20 | **2** music box (layered; monophonic part) |

"Loop pitch" is the autocorrelation of the loop segment played at 44.1
kHz, i.e. what the base key sounds like: most melodic samples sound an
octave *below* their base key (the composer wrote them an octave up), which
is why the map has a `transpose` field (unused so far: the presets' own
registers are the unknown that decides it, by ear).  "Centroid" is the
loop's spectral centroid over its fundamental: a brightness number.

The preset side has only names (lps_inst.h's provisional by-ear list:
piano 1, music box 2, guitar 4, organ 16, basses 19/41/87, brass 64,
bowed pad 90, kalimba 96, strings 100, synths 105/108, kit 39) plus
programs.json's structure (single-cycle loops = synth waves, long looped
samples = strings, one-shots = the kit).  Two constraints were honoured:
never put a layered preset on a part that needs more than the halved
polyphony, and keep the most-played programs on non-layered presets so
channel 0's six voices are real.

The kit: the Saturn's zones follow the GM drum map (the closed/pedal/open
hats are one 326 ms noise sample under three envelopes, 49 and 53 one
crash at two pitches).  The Loopy's kit (program 39, 16 slots at 36, 39,
43, 45, 49, 52, 56, 62, 65, 67, 69, 71, 73, 81, 87, 96) has no names in
the ROM; the slots were assigned by sample length (2k-sample slots for
hats and sticks, 4k for snare and congas, 7.5k / 10k for the open hat and
crash, the looped 10k slot 52 for the ride), keeping the reference's
identifications for 36 (kick), 39 (snare) and 62.

## Effects

The Loopy has no PCM path.  Each effect the port needs is a **gesture**:
a phrase of at most two notes on channel 2 on one preset, in 8 ms units,
that loopy-soundlib's effect engine plays (`lps_sfx.h`): a program change
clears the channel, then notes, layers (a second copy of a note = louder),
bends.  `assets/audio/sfx.toml` holds the designs, one entry per effect id
with `for` (the game event, from docs/audio_engine.md's PlaySe table) and
`why` (the numbers the design follows).

The numbers come from `tools/sat_adpcm.py`, the SH-2's ADPCM decoder
re-implemented (docs/audio_engine.md section 3; 15-byte frames of 28
nibbles, shift and filter in the header, the CD-XA filter set
{0, 240, 460, 392} / {0, 0, -208, -220} read back from A00.BIN by
`--verify`).  `--features` gives per effect the audible length (to -20
dB of the peak), the attack, the RMS envelope in 8 ms steps and an
autocorrelation pitch at 10 / 50 / 90 % of the audible span, with a
confidence.  **The playback rate is 12,000 Hz**, not the 24 kHz
docs/disc.md reads from the record field: the pump decodes
`field / 26880` frames per 60 Hz tick (26880 = 28 x 16 x 60, so `field /
16` samples per second) and SeStart programs the SCSP at that rate (OCT
-2, FNS 90 = 11,994 Hz for 192,000); a ring refilled at 200 samples a tick
can only be played at 12 kHz.  SE 83 (field 352,800) plays at 22,050 Hz.
That resolves docs/audio_engine.md's open question the code's way.

Designed (36 ids + one extra): the menus and boxes (2, 6, 7, 8, 9, 0xB,
0xC, 0xD, 0xE, 0xF, 0x32, 0x34), the board (0x13 pair matched, 0x15 /
0x1D the removal effects, 0x1B deselect, 0x2D the deal tick, 0x2E
denied, 0x3C slide/hit, 0x3D the board appears), the 18 tile-animation
voices 54..71, and `SH_SFX_BEEP` for the Timer's warning (its original
sound is open, docs/hud_timer.md).  Every other id is 0xFF in
`sh_sfx_index` and `LP_SfxPlaySe` stays silent for it.

Design rules used: a tick or blip is one short note at the effect's pitch
on the kalimba (96); a sustained or swelling effect a note on strings
(100) or the synth (108) with bends following the contour; a descending
"back" or "close" a run of plucks; a thud or shatter kit slots, doubled
with a layer for loudness; the voices one- to three-note phrases on the
bowed pad (90) tracing the clip's pitch at start / middle / end and its
length, at **ambient** priority so every game sound talks over them.
Priorities: the deal tick is `beat` (anything overrides it), the
removal effects `ambient` so the score ding (0x13, `pickup`) always wins
the channel when the two fire together, menus `ui`, the fanfare
`pickup`, the beep `hazard`.

`--check` on gestures: onsets and lengths within 2,040 ms (255 x 8 ms), at
most two notes sounding (one on a layered preset), a layer only of a note
that is sounding, at most 16 steps, notes inside 36..96, bend MSBs 0..127.
A note with gate 0 (never released) is reported, not failed; none is used.

## What lp_sfx.c gets

```
#define SH_HAVE_AUDIO 1
#define SH_AUDIO_MUSIC_MASK 0x0B, SH_AUDIO_SFX_MASK 0x04, SH_SONG_COUNT 29
static const lps_ev_t   sh_song_ev_NN[];        29 delta-encoded streams
static const lps_song_t sh_song[29];            evs, n, loop_event, prog[4], chmask, flags
static const lps_sfxnote_t sh_sfx_notes[];      91 steps
static const lps_gesture_t sh_sfx_gestures[];   37 gestures
static const uint8_t sh_sfx_progsets[];         7 x 4
static const lps_sfxbank_t sh_sfx_bank;
static const uint8_t sh_sfx_index[84];          effect id -> gesture, 0xFF = none
#define SH_SFX_BEEP n, SH_SFX_GESTURES 37
```

About 950 KB of C text, 26 k events; a translation unit holding the
tables compiles clean under `-Wall -Wextra` with the port's sh-elf-gcc
and weighs 105 KB of ROM (`sh-elf-size`: 104,784 bytes of text).

## Testing

- `sat_adpcm.py --verify` checks the filter tables against A00.BIN; the
  decode's sanity is in its numbers (0.47 % of samples at full scale,
  first-difference energy well under white noise for every pitched
  effect, shift values 0..12).
- `sh_audio.py --check` as above.
- `sh_audio.py --selftest` pins the 29 event arrays and the effect bank to
  `test/golden/audio_bake_sha1.txt`; a change to either asset file or the
  baker changes the hashes, and `--write-golden` re-pins them
  deliberately.  scripts/check.sh does not run it yet (Open).

## Open

- **Listening.**  Every preset choice and every gesture is from numbers;
  none has been heard.  The WAVs under build/se/ are the brief for the
  effects; the instrument map's `transpose` and the kit slots are the
  first things to revise by ear.
- **The Makefile and lp_sound.c** (not touched here): a rule for
  `src/sh_gen/sh_audio.h` from `tools/sh_audio.py`, the two toml files and
  `tools/sat_seq.py`; `LPS_PLAN_CUSTOM` with the exported masks in
  `LP_SoundInit`; `--selftest` in scripts/check.sh.
- **The fourth part.**  The three-preset rule loses 42 % of SelMain and
  19 % of the title.  A borrowing scheme -- a channel whose kept preset is
  idle switches program for a phrase and back -- could recover much of it
  at the cost of a 6 ms silence per switch; or per-song overrides in the
  map (which preset to keep).
- **Fades.**  The original fades songs over 4 s (SetSeqVol) at scene
  changes; the port's callers should use `LPS_MusicFadeOut` there.
- **The pause**: `PauseAll` pauses the driver; `LPS_MusicPause` releases
  every note and resumes from the same position.  Fine for this game.
- **SE 83** (22,050 Hz, 2.1 s, the dead hook's sound) and the two-player
  and non-Classic ids have no designs; the ConfMain sound test will be
  silent for them.
- **The Timer beep** stands in for a driver command whose sound is unknown.
- docs/audio_seq.md section 6's "LPCTL 0 (no loop)" is wrong for programs
  1-3 and 6-13 (corrected above); sat_snd.py's `seconds` uses the 24 kHz
  reading.
