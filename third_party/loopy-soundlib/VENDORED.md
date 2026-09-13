# Vendored: loopy-soundlib

Copied from loopy-puzzlebobble's `third_party/loopy-soundlib` on 2026-09-08
(itself a pinned copy of `G:\LoopySoundlib\loopy-soundlib`, 2026-08-10).
Only `lps/` (the library), `tools/lps_model.py` (the byte-exact driver model
the audio baker simulates the wire with) and `tools/programs.json` (the
preset table) are vendored; the library's host harness, docs and example
ROM are not needed to build against it.

## Licence

loopy-soundlib is this port's author's own library, GPL-2.0-or-later like the
rest of this repository. Its only third-party parts are credited in the
repository's `NOTICE.md`: the sequencer's event stream and the sounding-note
bitmaps, adapted from LoopyDOOM (GPL-2.0-or-later), and the SCI1 register
setup, from Kasami's loopy-homebrew-template (zlib).

## Integration

The port's headers are the `loopy-homebrew-template` lineage the library
expects, so `LPS_PORT_NO_TEMPLATE` is not used. ITU1 already runs at 500 Hz
for input and timing (`platform/lp_clock.c`), so `use_internal_clock` is 0
and `LPS_Tick()` is called from `platform/lp_sound.c`.
