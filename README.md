# Shanghai: Triple Threat for the Casio Loopy

[![Part of Sticker Shock](docs/badge-event.svg)](https://loopystickershock.com/)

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
traced stays unported. The author's reverse-engineering notes are working
notes kept outside this repository; what a player sees differently from the
Saturn is listed in `docs/Saturn-changes.md`.

Where the Loopy forces a deviation it is a build switch that ships at the
chosen default (the two-player modes, all simultaneous on the Saturn, are
not ported: one controller port):

| Switch | Default | What it does |
|---|---|---|
| `HFIT=crop` | crop | The Saturn draws 320 px wide, the Loopy 256. Every pixel of art keeps its size; the HUD and margins are re-laid out. `scale` resamples instead. |
| `SFX=gestures` | gestures | The synth has no PCM. The disc's ADPCM effects become short MIDI gestures; `none` drops them. |

## Getting started

### What you need

- **A host the toolchain supports.** Linux (x86-64 or AArch64), Windows 10/11
  through WSL2 (Ubuntu is what the port is developed on), or an Apple Silicon
  Mac running macOS 26 or later. Windows without WSL is not supported yet;
  see "Windows without WSL" below.
- **Your own disc image** of Shanghai: Triple Threat (USA) as bin/cue, the
  one in the table at the top.
- **GNU make 4.3 or newer, Python 3.11 or newer, curl, and a native C
  compiler** (for the host-side checks). Python 3.8 to 3.10 work with the
  `tomli` package installed.

  Ubuntu, Debian, or their WSL images:

  ```sh
  sudo apt install build-essential python3 curl rsync
  ```

  macOS with Homebrew (Apple's bundled make is 3.81, too old; the scripts use
  `gmake` when it is present):

  ```sh
  brew install make python
  ```

- Optional Python packages, none needed for the build: `Pillow` for PNG dumps
  of the extracted art, `numpy` to speed up the ADPCM analysis, `capstone`
  for the disassembler tools.

### 1. Install the SH-1 compiler

```sh
scripts/setup-toolchain.sh
```

Installs the [Wonderful Toolchain](https://wonderful.asie.pl/)'s `gcc-sh-elf`.
On Linux and WSL it goes into `~/wonderful` with no root needed (set
`WONDERFUL_TOOLCHAIN=/opt/wonderful` for a system-wide install). On macOS it
runs Wonderful's own installer, which signs the binaries and installs to
`/opt/wonderful`, then adds the compiler package.

### 2. Put the disc where the build can find it

The default is a `saturn/` directory beside this repository; anywhere else,
point `SHANGHAI_SATURN_DIR` at the directory holding the `.cue` and `.bin`.
File names do not matter; the data track is identified by its SHA-1. From
WSL a Windows drive works as it is: `/mnt/d/Games/Shanghai`.

The disc itself works too: point the variable at the mounted disc (or at a
directory holding its files) instead of an image. Every file is then checked
against the manifest shipped in `tools/disc_manifest.json`, which records
the size and SHA-1 of each file on the known disc; nothing else is accepted.

```sh
export SHANGHAI_SATURN_DIR=/path/to/your/disc
python3 tools/saturn_disc.py --info      # confirms the image is the known one
```

### 3. Build

```sh
scripts/build.sh
```

The first build extracts and converts the disc's assets (about a minute);
later builds are incremental. Switches go on the same line, for example
`scripts/build.sh HFIT=scale`. On WSL with the tree on a Windows drive the
compile runs in `~/.cache/loopy-shanghai-build` and copies the results back,
because the Windows filesystem is slow from Linux.

Outputs: `LoopyShanghai.bin` (native byte order: LoopyMSE, Floopy Drive) and
`LoopyShanghai-byteswapped.bin` (word-swapped flashers and mask ROMs).

### 4. Run it

- **Emulator:** [LoopyMSE](https://github.com/PSI-Rockin/LoopyMSE) with your
  own Loopy BIOS images named in its `loopymse.ini`. Put the emulator in
  `emu/` beside this repository or set `LOOPYMSE_PATH`, then
  `scripts/run-emu.sh LoopyShanghai.bin` (works from Linux and from WSL
  through Windows interop). On Windows, `scripts/capture.ps1` drives the
  emulator with scripted key presses and saves screenshots to
  `build/screenshots/`.
- **Hardware:** flash `LoopyShanghai.bin` to a Floopy Drive, or the
  byteswapped file to a flasher that expects word-swapped data. The cart's
  battery-backed RAM holds the rankings and the save record.

### Checks, and hooks for contributors

`scripts/check.sh` runs everything a commit must pass: the game core built
natively under the sanitisers (`make -f Makefile.host check`), the goldens,
the decoders against the disc, the audio bake and the tree guard.
`scripts/setup-hooks.sh` installs the pre-commit hook that refuses
disc-derived bytes and screenshots.

### Windows without WSL

Not supported today. Wonderful ships a Windows build of the toolchain that
runs inside an MSYS2 shell, and the build is bash, GNU make and Python, so a
port is feasible; it has not been done or tested. WSL2 is the supported route.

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
docs/        Saturn-changes.md: what differs from the Saturn original, for players;
             the Sticker Shock badge
```

## Licence

GPL-2.0-or-later. See `LICENSE` and `NOTICE.md`.
