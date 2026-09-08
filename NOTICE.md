# Notices and attribution

This port is licensed **GPL-2.0-or-later**; the full text is in `LICENSE`.

Nothing from Shanghai: Triple Threat -- code, art, layouts, tables, music or
sound -- is in this repository. Every such thing is extracted at build time
from a Saturn disc image the user supplies (see README.md).

## Provenance

| Path | Origin | Licence |
|---|---|---|
| `boot/`, `include/`, `tools/*.ld`, `tools/fixrom.py`, `platform/serial.c` | Kasami's loopy-homebrew-template, by way of loopy-sopwith, loopy-maniac, loopy-shamus and loopy-puzzlebobble | zlib (template); adaptations GPL-2.0-or-later |
| `platform/lp_*.c`, `platform/lp_*.h` | loopy-puzzlebobble's Casio Loopy backend (Derek Quenneville), same author as this port | GPL-2.0-or-later |
| `third_party/loopy-soundlib/` | loopy-soundlib, same author (see its `VENDORED.md`) | GPL-2.0-or-later |
| `tools/cited.py` | loopy-puzzlebobble | GPL-2.0-or-later |
| everything else | this port | GPL-2.0-or-later |

The Casio Loopy BIOS, the uPD937 sample ROM and the Sega Saturn BIOS are
proprietary and are never vendored or redistributed. The emulators used for
verification (LoopyMSE, BizHawk) are separate projects with their own
licences and are not part of this repository.
