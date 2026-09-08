# Asset fidelity rule and audit

**Project rule (2026-09-08):** every visual asset, table, timing and
behaviour must be extracted from the user's Saturn disc at build time or
traced to the code on it, and reproduced accurately. Deviations are
permitted only where a specific Casio Loopy hardware constraint forces one,
and each such deviation is a build switch declared below.

The repository itself never contains disc-derived bytes (BYO-disc: the
extractor runs against the user's own image, hash-verified).

## Methodology (user directive, 2026-09-08)

Emulator capture, observation and measured reconstruction are not an
acceptable SOURCE for assets or behaviour. The SH-2 program (`A00.BIN`) is
to be disassembled and graphics, timing and logic pulled from the code and
the data structures it references; emulator runs (BizHawk's Saturn core,
LoopyMSE) may only VERIFY a result that was derived from the disassembly
first.

Every value and behaviour must be traced to code or data on the disc before
it is written, and the routine (`sub_06XXXXXX`) or table cited in the code
comment and the commit message. If it cannot be traced, it does not get
implemented: leave it unported, say so, and add it to the debt register
below.

## Declared deviations (hardware-constrained, user-approved 2026-09-08)

1. **Width** (`HFIT=crop`): 320 -> 256 px. Art keeps its pixel size; the HUD
   and background margins are re-laid out. Per-screen decisions are logged
   here as they are made:
   - **The Classic board** (2026-09-08): the original's origin is x = 0x26
     and the widest layouts use all 32 half-columns = 256 px, so the board
     is shown with its origin at x = 6 (the 320 px screen cropped 32 px
     from the left) and the rightmost tiles' 3D right-edge pieces of such
     layouts fall off the right edge by up to 6 px. The HUD boxes the
     original keeps in the side margins (HELP/BACK at the bottom corners,
     P1/TOP at the top) are re-laid out over the top and bottom rows
     (docs/gfx_engine.md's game catalogue) -- to be placed when the HUD
     lands. Height: the original runs 320 x 240 (TVMD
   0x8010, docs/disasm.md); the Loopy has a 240-line mode (VDP MODE bit
   1), so the port keeps all 240 lines rather than cropping to 224 --
   to be confirmed on hardware (M8).
2. **Players**: one controller port. The disassembly (docs/rules.md)
   shows every two-player mode is simultaneous -- both player blocks are
   polled in the same frame, two cursors on one shared board (Qingdao
   mirrors the halves) -- so there is nothing turn-based to keep.
   **User decision 2026-09-08: drop 2P, single player only.** SelMain's
   1P/2P toggle (0x060A0D94 = 3) is removed; the single-player game and the
   title's single-cursor free mode (0x0609E5B0 == 1) are ported in full.
   The Makefile's `PLAYERS` switch is gone with it.
3. **Sound effects** (`SFX=gestures`): the uPD937 has no PCM path. Each of
   the disc's 84 ADPCM effects is stood in for by a short MIDI gesture
   (`assets/audio/sfx.toml`).
4. **Music timbres**: the Saturn's tone bank samples do not exist on the
   Loopy. Each instrument is mapped to a uPD937 preset by hand
   (`assets/audio/instruments.toml`), the one hand-made asset. Polyphony
   and wire-budget losses are reported per track by the baker (M6).
5. **Palette**: the Saturn's VDP1 sprite palettes and VDP2 background
   palette are merged into the Loopy's one 256-entry palette per scene.
   The merge error is measured per scene in `docs/gfx.md`. The game
   screen's picture keeps 80 entries, and the play-time tint (the CRAM
   offset ramp of `docs/gfx_engine.md` "The picture tint", ported in
   `platform/lp_palfx.c`) is applied to those quantised entries at run
   time, so the tinted picture carries the quantisation error of the
   full-colour one (visible as speckling in smooth skies; debt below).

6. **Selection and hint tint**: the original draws a selected tile
   (and a hint-lit one) through a VDP1 gouraud table whose four vertex
   colours the ColorGour task rotates every 16 frames and eases between
   (`sh_gouraud`, `docs/rules.md`) -- a shimmering gradient across the
   face. The Loopy's palette framebuffer cannot add a per-pixel gradient
   to an 8bpp tile, so the port tints the face flat with the mean of the
   four keys (table 0: (-4, -4, +6) per channel; the mean does not change
   as the keys rotate), through 16 reserved palette entries
   (`docs/gfx.md`). The animation is lost; the colour is the average the
   original shows.

7. **Tile shadows**: the drawer's shadow pieces (`docs/rules.md` step
   4) are VDP1 sprites in shadow mode: where the piece is opaque, the
   pixel beneath (a lower tile, the photograph) is halved. With a
   palette framebuffer the port maps each entry to the palette entry
   nearest half its colour (a LUT rebuilt when the palette changes), so
   a shadow is as dark as the nearest existing colour allows -- exact
   over the tinted photograph's green ramp, approximate on tile faces.

## Additions (not in the original)

- Loopy XN-110 mouse support, standing in for the Saturn mouse the game
  declares in its IP header (`JAMT`); mapped through the original's own
  cursor path (M3, `docs/input.md`).

## Compliant today

Nothing yet: M0 is the bring-up ROM.

## Debt register

- **Picture quantisation** (M3, `tools/sh_pal.py`): 80 entries for a
  256-colour photograph (`docs/gfx.md`, error per stage). The ten
  outlier entries removed the speckles the play-time tint exposed; the
  remaining error is banding measured at a mean under half a step.
- **The initial tint ramp** (M3): the original ramps the picture from
  full colour to the tint during the scene's fade-in from black
  (`sub_0603355A`); the port starts tinted, with the fade-in still to
  come with the scene flow.
