# Shanghai: Triple Threat for the Casio Loopy

A homebrew port of Sunsoft/Activision's **Shanghai: Triple Threat** (Sega
Saturn, 1995) to the Casio Loopy.

**No Sunsoft, Activision or Sega assets live in this repository.** All art,
tile layouts, game tables, music and sound data are extracted at build time
from a Saturn disc image you provide, verified by SHA-1:

| Disc | Track 1 SHA-1 |
|---|---|
| `Shanghai - Triple-Threat (USA)` (Redump bin/cue, T-13001 v1.002) | `37f249e407a8fe2d53c1e43a709f83df58ccb098` |

The image is identified by hash; filenames do not matter. Only the data
track is read. Shanghai is a trademark of Activision; this project is an
unofficial fan port, and you must own the original game to build it.

## The rules of the port

The port is driven by the original's code. Every gameplay behaviour, timing,
animation and table is traced to the SH-2 routine or data structure it came
from, cited in the source comment (as `sub_06XXXXXX` addresses) and the
commit that introduced it. Emulator observation only ever verifies a result
derived from the disassembly; it is never the source. Whatever cannot be
traced stays unported. A comment's "RE notes <name>" cites a section of the
author's reverse-engineering notes, working notes kept outside this
repository; what a player sees differently from the Saturn is listed in
`docs/Saturn-changes.md`.

Where the Loopy forces a deviation it is a build switch that ships at the
chosen default (the two-player modes, all simultaneous on the Saturn, are
not ported: one controller port):

| Switch | Default | What it does |
|---|---|---|
| `HFIT=crop` | crop | The Saturn draws 320 px wide, the Loopy 256. Every pixel of art keeps its size; the HUD and margins are re-laid out. `scale` resamples instead. |
| `SFX=gestures` | gestures | The synth has no PCM. The disc's ADPCM effects become short MIDI gestures; `none` drops them. |

## Building

Requires the [Wonderful Toolchain](https://wonderful.asie.pl/) `sh-elf` GCC
(Linux; WSL2 on Windows), python3 and make. `scripts/setup-toolchain.sh`
installs the toolchain; `scripts/build.sh` builds (using a WSL-native work
directory when the tree lives on a Windows drive).

```sh
export SHANGHAI_SATURN_DIR=/path/to/your/disc   # the .cue and .bin files
scripts/build.sh
```

Outputs: `LoopyShanghai.bin` (LoopyMSE, Floopy Drive) and
`LoopyShanghai-byteswapped.bin` (word-swapped flashers). The host build of
the hardware-free game core, with sanitisers, is `make -f Makefile.host
check`; `scripts/check.sh` runs everything a commit must pass.

## Layout

```
boot/        SH-1 startup + vector table (Kasami's loopy-homebrew-template lineage)
include/     Loopy hardware and BIOS headers (template lineage)
platform/    Casio Loopy backend (video, input, clock, save, ...) and the sound
             library (lps_*: MIDI driver, sequencer, effect engine)
src/         the game core -- hardware-free, host-buildable
host/        native harness for the core (sanitisers, replay tests)
tools/       disc reader, extractor, SH-2 disassembler, linker scripts
assets/      our own data: the instrument map, HUD layout, crop windows
test/        goldens (hashes only) and replay inputs
docs/        Saturn-changes.md: what differs from the Saturn original, for players
```

## Licence

GPL-2.0-or-later. See `LICENSE` and `NOTICE.md`.
