# Loopy Shanghai

[![Part of Sticker Shock](docs/badge-event.svg)](https://loopystickershock.com/)

A port of **Shanghai: Triple Threat** (Sega Saturn, 1995) to the Casio
Loopy: the USA release's three solitaires, Classic, Great Wall and
Beijing, each in the arcade mode's stages and in the free mode.

![The arcade mode's map at stage 1](docs/map.png) ![A Classic layout partly cleared](docs/gameplay.png)

The ROM this builds boots as the Saturn does -- the logos, the title,
ORIGINAL MODE, ARCADE MODE and OPTIONS -- and runs the game's own deals,
rules, timers and screens from there: the map and its passwords, the
stage clears and the bonus game, the rankings, the ending. The music
plays on the Loopy's synth, and the options, the rankings and the
furthest stages reached are kept in the cartridge's battery RAM. On the host,
the game core is built and run under the sanitisers, and its deals are
compared tile for tile with the original's under emulation.

Nothing from the game is in this repository: no code, art, tile layouts,
tables, music or sound, apart from the two screenshots of the port
running above. Everything is extracted at build time from a disc image
you supply.

## What is different

The Loopy draws 256 pixels across to the Saturn's 320 and has one
controller port, one palette per screen and no sampled sound, so:

- **The picture is cropped, not squeezed.** Every pixel of art keeps its
  size; the screen shows the middle 256 columns and the interface is
  re-laid out to fit.
- **One player.** The Saturn's two-player modes are simultaneous, two
  cursors on one board. The select screen shows them as the Saturn does
  with one pad plugged in: Golden Tile greyed out, 2 PLAYERS unavailable.
- **Synth sound.** Each of the 84 sampled effects is stood in for by a
  short synth gesture written for the port; the music is the original's
  sequences on the Loopy's built-in instruments.
- **Dissolves for blends.** The Saturn's colour-blended fades become dot
  dissolves over the same number of frames.

The XN-110 mouse plays the game as the Saturn's Shuttle Mouse does, and
the port adds one screen of its own, the Sticker Shock screen at
power-on. [docs/Saturn-changes.md](docs/Saturn-changes.md) lists every
difference a player can see.

## What you need

- Your own disc image of **Shanghai: Triple Threat (USA)** for the Sega
  Saturn, as bin/cue. The build checks the data track by SHA-1 and reads
  nothing else:

  | Disc | Track 1 SHA-1 |
  |---|---|
  | Shanghai - Triple-Threat (USA) (Redump, T-13001 v1.002) | `37f249e407a8fe2d53c1e43a709f83df58ccb098` |

  Put the image in `../saturn` (beside this repository), or point
  `SHANGHAI_SATURN_DIR` at the directory that holds it; from WSL a
  Windows drive works as it is (`/mnt/d/Games/Shanghai`). File names do
  not matter. A mounted disc, or a directory of its files, works too:
  every file is then checked against `tools/disc_manifest.json`, and
  `python3 tools/saturn_disc.py --info` confirms what was found.
- Linux (x86-64 or AArch64), WSL2, or an Apple Silicon Mac on macOS 26 or
  later, with GNU make 4.3+, Python 3.11+ (3.8-3.10 with `tomli`), curl,
  rsync and a native C compiler (`cc`; `scripts/check.sh` builds the host
  tests with it under the address and undefined-behaviour sanitisers).
  On Ubuntu or Debian, `sudo apt install build-essential python3 curl
  rsync`; on macOS, `brew install make python` (Apple's make is too old;
  the scripts use `gmake`). On Windows, clone and build from a WSL2
  shell: Wonderful's Windows (MSYS2) packages carry no `sh-elf-gcc`, so
  there is no native Windows build.
- The [Wonderful Toolchain](https://wonderful.asie.pl/)'s `sh-elf-gcc`;
  `scripts/setup-toolchain.sh` installs it (into `~/wonderful` on Linux
  and WSL, `WONDERFUL_TOOLCHAIN=/opt/wonderful` for a system-wide copy;
  through Wonderful's own installer on macOS). The releases are built with
  its gcc 13.1.0; another version builds a ROM that plays the same but
  with another checksum, and the build says so.
- Optional, none needed for the build: `Pillow` for PNG dumps of the
  extracted art, `numpy` to speed up the ADPCM analysis, `capstone` for
  the disassembler tools.

## Building

    scripts/build.sh

produces

- `LoopyShanghai.bin`: native big-endian, for LoopyMSE and the Floopy Drive
- `LoopyShanghai-little-endian.bin`: each 16-bit word swapped, for MAME
- `obj/LoopyShanghai.elf`: the same with DWARF, for debugging

and, as a release build (no arguments), files the two ROMs under
`release/` by the No-Intro convention, the version taken from the newest
`v*` tag (the one the splash shows):

- `release/Shanghai - Triple-Threat (USA) (v1.0) (Aftermarket) (Unl).bin`
- `release/LittleEndian-for-MAME/`, the same name, little-endian

A release build ends by saying whether its ROM is byte-identical to the
released one of that version (`tools/sh_releases.txt` lists their
SHA-1s). A build with any switch is a test build and leaves `release/`
alone.

The first build extracts and converts the disc's assets, about a minute;
later builds are incremental. Arguments go on to make
(`scripts/build.sh HFIT=scale`; the switches are below). A tree on a
Windows drive (`/mnt/...`) is built from a copy in
`~/.cache/loopy-shang3-build`, because compiling on the Windows drive is
slow; the ROMs are copied back.

`scripts/build.sh PROFILE=1` builds a profiling ROM: every frame is timed
by phase and logged to the cartridge's save (128 KB in that build). Play
it on the console, dump the save and read it with
`python3 tools/shprof.py SAVE`. Under LoopyMSE add `PROFFINE=0`.

`scripts/build.sh AUTOPILOT=1` builds a ROM that plays by itself from
power-on with no controller: a board of each of ORIGINAL MODE's three
games in the default tile set (switched through the game's own menu),
then ARCADE MODE's Classic, Great Wall and Beijing, each through its 30
stages, bonus
games, ending and name entry. Each screen's own input code reads the
presses, so it runs the same on the console (for a capture card) as in
LoopyMSE. Classic and Great Wall follow their deal's removal order;
Beijing is planned on the console a little each frame
(`src/bjplan.c`). A full run takes about four and a half hours.
`scripts/record_run.ps1` runs it in LoopyMSE and, given an OBS control
script, records the emulator's window and sound.

`scripts/check.sh` runs everything that must pass before a commit: the
game core under the sanitisers, the goldens, the decoders against the
disc, the audio bake and the tree guard. `scripts/setup-hooks.sh`
installs the pre-commit guard that keeps disc-derived bytes and
screenshots out of the repository.

## Playing

Write the ROM in `release/` to a Floopy Drive, or open it in
[LoopyMSE](https://github.com/PSI-Rockin/LoopyMSE) (LoopyMSE and the
Loopy BIOS images it needs are not part of this repository; put the
emulator in `emu/` beside this repository or set `LOOPYMSE_PATH`, then
`scripts/run-emu.sh LoopyShanghai.bin`). For MAME, take the copy in
`release/LittleEndian-for-MAME/`. The game saves to the cartridge's
battery RAM; the ROM's header declares 8 KB of it.

The pad plays the whole game, and so does the XN-110 mouse: on the board
it moves the hand, the left button picks and the right button cancels a
selection (with nothing selected it is Start: the pause, the free mode's
menu); on every other screen an arrow points at the items, a left click
picks and a right click backs out. The HELP and BACK boxes on the board
are worked by moving the hand onto them, as on the Saturn. With the
original's default control setup:

| Loopy | What it does |
|---|---|
| A or C | pick a tile, a box or a menu item |
| B | cancel the selection; back |
| L, R | move the cursor faster (both: fastest) |
| Start | pause the stage; the free mode's menu |
| L + R + D | on the options screen, the reset gesture (the Saturn's X) |

OPTIONS > CONTROL SETUP offers the Saturn's other five button layouts.
The mouse's buttons keep their meanings whichever layout is chosen.
[docs/Saturn-changes.md](docs/Saturn-changes.md) has the rest of the
mouse's screens.

## The rules of this port

- **The port is driven by the original's code.** Every behaviour, timing,
  animation and table is traced to the SH-2 routine or data structure it
  came from in the Saturn game, and cited where it is implemented
  (`sub_06XXXXXX` addresses). Emulator observation only ever verifies a
  result derived from the disassembly; it is never the source. Whatever
  cannot be traced stays unported.
- **Every deviation is declared** in
  [docs/Saturn-changes.md](docs/Saturn-changes.md). Where the Loopy forces
  one, it is a build switch shipped at the chosen default:

  | Switch | Default | What it does |
  |---|---|---|
  | `HFIT` | `crop` | The middle 256 of the Saturn's 320 columns, every pixel of art kept at its size and the interface re-laid out; `scale` resamples instead. |
  | `SFX` | `gestures` | The disc's ADPCM effects as short synth gestures; `none` drops them. |
  | `SPLASH` | `1` | The Sticker Shock screen at power-on; `0` leaves it out. |

- **One player.** The Loopy has one controller port; the Saturn's
  two-player modes, all simultaneous, are not ported, and the select
  screen greys them out as the Saturn does without a second pad.
- **The pad or the XN-110 mouse.** Every screen works with either.

## Layout

    boot/       SH-1 startup and vector table (loopy-homebrew-template)
    include/    Loopy hardware and BIOS headers
    platform/   the Loopy backend: video, input, clock, save, the scenes
    platform/lps_*  the sound library: MIDI driver, sequencer, effects
    src/        the game core, free of hardware dependencies
    src/sh_*.h  generated from your disc at build time; never committed
    host/       native harness for the core (sanitisers, replay tests)
    tools/      disc reader, extractor, SH-2 disassembler, linker scripts
    assets/     hand-made inputs only (instrument map, HUD layout, crops)
    test/       goldens: hashes only, and replay inputs
    docs/       what differs from the Saturn; the badge and screenshots
    scripts/    build, check, emulator run and capture, hooks

## Licence

GPL-2.0-or-later; see [LICENSE](LICENSE) and [NOTICE.md](NOTICE.md) for the
third-party parts: the start-up code and hardware headers are Kasami's
loopy-homebrew-template (zlib), and the music sequencer is adapted from
LoopyDOOM (GPL). Shanghai is a trademark of Activision; Shanghai: Triple
Threat is Sunsoft's and Activision's. This project is not affiliated with
or endorsed by Activision, Sunsoft, Sega or Casio.
