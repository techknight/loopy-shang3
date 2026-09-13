# Notices and attribution

This port is licensed **GPL-2.0-or-later**; the full text is in `LICENSE`.

Nothing from Shanghai: Triple Threat -- code, art, layouts, tables, music or
sound -- is in this repository. Every such thing is extracted at build time
from a Saturn disc image the user supplies (see README.md).

## Third-party code

| Path | Origin | Licence |
|---|---|---|
| `boot/`, `include/`, `tools/*.ld`, `tools/fixrom.py`, `platform/serial.c`, the SCI1 setup in `third_party/loopy-soundlib/lps/lps_port.h` | [Kasami's loopy-homebrew-template](https://github.com/kasamikona/loopy-homebrew-template), altered for this port | zlib (notice in `LICENSE-loopy-template.txt`); alterations GPL-2.0-or-later |
| the event-stream sequencer and sounding-note bitmaps in `third_party/loopy-soundlib/lps/lps_seq.*` and `lps_midi.*` | adapted from [LoopyDOOM](https://github.com/ThroatyMumbo/LoopyDOOM)'s `platform/i_music_loopy.c` | GPL-2.0-or-later |

Everything else, including `third_party/loopy-soundlib/` (the author's own
sound library), is this port's own work, GPL-2.0-or-later.

The Casio Loopy BIOS, the uPD937 sample ROM and the Sega Saturn BIOS are
proprietary and are never vendored or redistributed. The emulators used for
verification (LoopyMSE, BizHawk) are separate projects with their own
licences and are not part of this repository.
