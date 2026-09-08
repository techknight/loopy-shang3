# Vendored: loopy-soundlib

Copied from loopy-puzzlebobble's `third_party/loopy-soundlib` on 2026-09-08
(itself a pinned copy of `G:\LoopySoundlib\loopy-soundlib`, 2026-08-10).
Only `lps/` (the library), `tools/lps_model.py` (the byte-exact driver model
the audio baker simulates the wire with) and `tools/programs.json` (the
preset table) are vendored; the library's host harness, docs and example
ROM are not needed to build against it.

## Licence

loopy-soundlib was written by this port's author. It is GPL-2.0-or-later like
the rest of this repository and carries no obligations beyond the licence.
(An earlier copy's NOTICE.md described a GPL-3 compliance pass and an
outreach obligation before public release; that was a misconception that
was never corrected upstream, and it does not apply. User statement,
2026-09-08.)

## Integration

The port's headers are the `loopy-homebrew-template` lineage the library
expects, so `LPS_PORT_NO_TEMPLATE` is not used. ITU1 already runs at 500 Hz
for input and timing (`platform/lp_clock.c`), so `use_internal_clock` is 0
and `LPS_Tick()` is called from `platform/lp_sound.c`.
