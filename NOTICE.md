# Notices and attribution

This port is licensed **GPL-2.0-or-later**; the full text is in `LICENSE`.

Nothing from Shanghai: Triple Threat -- code, art, layouts, tables, music or
sound -- is in this repository, apart from two screenshots of the port
running (`docs/map.png`, `docs/gameplay.png`), shown to illustrate it. Every
such thing is extracted at build time from a Saturn disc image the user
supplies (see README.md).

Shanghai is a trademark of Activision; Shanghai: Triple Threat is Sunsoft's
and Activision's. Sega Saturn is a trademark of Sega; Loopy is a trademark
of Casio Computer Co., Ltd. This port is not affiliated with or endorsed by
any of them.

## Third-party code

| Path | Origin | Licence |
|---|---|---|
| `boot/`, `include/`, `tools/*.ld`, `tools/fixrom.py`, `platform/serial.c`, the SCI1 setup in `platform/lps_port.h` | [Kasami's loopy-homebrew-template](https://github.com/kasamikona/loopy-homebrew-template), altered for this port | zlib (notice in `LICENSE-loopy-template.txt`); alterations GPL-2.0-or-later |
| the event-stream sequencer and sounding-note bitmaps in `platform/lps_seq.*` and `platform/lps_midi.*` | adapted from [LoopyDOOM](https://github.com/ThroatyMumbo/LoopyDOOM)'s `platform/i_music_loopy.c` | GPL-2.0-or-later |
| the splash's lettering in `platform/lp_splash_art.h` | [Home Video](https://ggbot.itch.io/home-video-font) and [Public Pixel](https://ggbot.itch.io/public-pixel-font) by GGBotNet | CC0 1.0 |
| the Sticker Shock mark (`platform/lp_splash_art.h`) and badge (`docs/badge-event.svg`) | the author's Sticker Shock event (loopystickershock.com) | the author's own |

Everything else, the sound library (`platform/lps_*`, `tools/lps_model.py`,
`tools/programs.json`) included, is this port's own work, GPL-2.0-or-later.

The Casio Loopy BIOS, the uPD937 sample ROM and the Sega Saturn BIOS are
proprietary and are never vendored or redistributed. The emulators used for
verification (LoopyMSE, BizHawk) are separate projects with their own
licences and are not part of this repository.
