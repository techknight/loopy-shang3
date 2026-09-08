# The disc: container formats

How `tools/saturn_disc.py` reads the user's image, and the layout of every
file on it. Nothing from the disc is in this repository; the numbers here
are structure, not content.

## The image

Redump `Shanghai - Triple-Threat (USA)`: a cue sheet and two `.bin` files.

| Track | Mode | Sectors | Holds |
|---|---|---|---|
| 1 | MODE1/2352 | 3170 | the ISO9660 filesystem (6.5 MB of user data) |
| 2 | AUDIO | 451 (150 of pregap) | a 3.3 s CD-DA clip, mapped into the filesystem as `CDDA.SND` at LBA 3320 = 3170 + 150; **never referenced by the program** (no `CDDA` string in A00.BIN) |

MODE1/2352 sectors carry 16 bytes of sync and header, 2048 bytes of user
data, then EDC/ECC: user data for LBA *n* is at file offset
`n * 2352 + 16`. The reader also accepts MODE1/2048 (cooked) images.

The data track is identified by SHA-1 (`KNOWN` in `saturn_disc.py`); the
manifest `tools/disc_manifest.json` then pins every file's LBA, size and
SHA-1 and is checked on every open.

## IP.BIN (sectors 0-15)

| Offset | Field | Value |
|---|---|---|
| 0x20 | product | `T-13001` |
| 0x2A | version | `V1.002` |
| 0x30 | release | `19950727` |
| 0x40 | area | `UE` |
| 0x50 | peripherals | `JAMT` -- pad, analog, **mouse**, multitap |
| 0x60 | title | `UE:SHANGHAI: TRIPLE THREAT` / `J:SHANGHAI GREATWALL` |
| 0xE0 | IP size | 0x1800 |
| 0xF0 | 1st read address | **0x06010000** |
| 0xF4 | 1st read size | 0 = the whole first file |

The IPL loads the first file in the root directory, `A00.BIN`, at
0x06010000 and jumps to its start. There is no 1st-read filename field on
the Saturn; being first in the directory (LBA 22, right after the
directory at LBA 20) is what selects it.

## Root directory (LBA 20, 4096 bytes)

Flat, 44 files: `A00.BIN`, `BGM.SND`, `SE.SND`, `CDDA.SND`, and forty
`CG_*.BIN` graphics files. `saturn_disc.py --list` prints them.

## A00.BIN (682,300 bytes)

The SH-2 program; see `docs/disasm.md`. Its first 0x14 bytes are the
C-runtime stub: `[0x0C]` = entry 0x06010014, `[0x10]` = initial SP
0x06100000. It embeds one copy of Sega's 68000 sound driver (v1.27,
file offset 0x458B8) and the file-name table (0x43DD8-0x4428C).

## CG_*.BIN: graphics

Headerless, uncompressed 8-bit-per-pixel indexed images with a
**256-entry 15-bit colour palette in the last 512 bytes**, big-endian
words in the Saturn's own `0BBBBBGGGGGRRRRR` order (`tools/sh_gfx.py`
decodes; `docs/gfx.md` has the census and the Loopy conversion).

| File(s) | Size | Layout |
|---|---|---|
| `CG_ST01`..`CG_ST21` | 82,080 | 160-byte prefix, **320 x 248** image (79,360), 32 zero, two 16-colour sub-palettes (64), 1,952 zero, 512 palette |
| `CG_PAIA1`..`3` | 66,752 | **16 x 24 cells** (384 bytes; art in the top 20 rows), 172 cells + a half cell, 512 palette |
| `CG_PAIB1`..`3` | 59,648 | 154 cells of the same shape, 512 palette; all six PAI files share one palette |
| `CG_MAP` | 211,972 | 640 px wide |
| `CG_RANK` | 102,656 | 304 px wide |
| `CG_TITLE` | 386,688 | ~640 px wide, several sub-images |
| `CG_SEL`, `CG_TEST`, `CG_GAME`, `CG_END`, `CG_CONF`, `CG_BNS`, `CG_GORG`, `CG_GARC`, `CG_MESS` | various | sprite sheets; their sub-rectangles are given by the program's sprite definitions (M2) |
| `CG_GKEEP` | 2,640 | **not an image**: 660 big-endian u32 values |

## BGM.SND (439,386 bytes): the Sega standard sound driver bank

A container of 16-byte records `{u32 offset, u32 length, u16 index, u16
pad, u32 pad, u32 pad}`, zero-terminated, followed by the blocks:

| Block | Offset | Length | Contents |
|---|---|---|---|
| 0 | 0x80 | 20,552 | 68000 driver (` ver1.29 95/01/24SATURN(S)`), vector table first: SSP 0xA000, PC 0x1000 |
| 1 | 0x50C8 | 50 | SCSP RAM area map, six `{u8 tag, u24 dest, u32 size}` entries |
| 2 | 0x50FA | 362,520 | tone bank: 16-bit big-endian PCM waveforms and their voice tables |
| 3 | 0x5D912 | 1,344 | mixer/effect bank (`global.EXB`) |
| 4 | 0x5DE52 | 54,792 | sequence bank: `u16 count = 29`, 29 big-endian u32 offsets, then the sequences (480 ppqn) |

The sequence and tone formats are read from the driver in M6
(`docs/audio.md`).

## SE.SND (494,665 bytes): the sound effects

`"$extpcm/"`, `u16 count = 84`, 6 bytes of padding, then 84 records
`{u32 offset, u32 rate * 8, u32 frames, u32 loop}` and the data. Rates
are 24,000 or 44,100 Hz. Each frame is 15 bytes (one header byte and
fourteen bytes of 4-bit residuals = 28 samples): 4-bit ADPCM. Decoded for
listening only (`tools/sat_adpcm.py`, M6); the Loopy cannot play PCM.
