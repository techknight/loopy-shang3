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
   here as they are made. Height: the original runs 320 x 240 (TVMD
   0x8010, docs/disasm.md); the Loopy has a 240-line mode (VDP MODE bit
   1), so the port keeps all 240 lines rather than cropping to 224 --
   to be confirmed on hardware (M8).
2. **Players** (`PLAYERS=hotseat`): one controller port. The disassembly
   (docs/rules.md, 2026-09-08) shows every two-player mode is
   simultaneous: both player blocks are polled in the same frame, two
   cursors on one shared board (Qingdao mirrors the halves). There is no
   turn-based mode for hot-seat to keep, so under the standing decision
   the two-player game (SelMain's 1P/2P toggle, 0x060A0D94 = 3) is not
   ported and the toggle is removed; the single-player game and the
   title's single-cursor free mode (0x0609E5B0 == 1) are. **Open for the
   user**: whether a turn-alternating adaptation of 2P Classic/Qingdao is
   wanted instead (a deviation, not in the original).
3. **Sound effects** (`SFX=gestures`): the uPD937 has no PCM path. Each of
   the disc's 84 ADPCM effects is stood in for by a short MIDI gesture
   (`assets/audio/sfx.toml`).
4. **Music timbres**: the Saturn's tone bank samples do not exist on the
   Loopy. Each instrument is mapped to a uPD937 preset by hand
   (`assets/audio/instruments.toml`), the one hand-made asset. Polyphony
   and wire-budget losses are reported per track by the baker (M6).
5. **Palette**: the Saturn's VDP1 sprite palettes and VDP2 background
   palette are merged into the Loopy's one 256-entry palette per scene.
   The merge error is measured per scene in `docs/gfx.md`.

## Additions (not in the original)

- Loopy XN-110 mouse support, standing in for the Saturn mouse the game
  declares in its IP header (`JAMT`); mapped through the original's own
  cursor path (M3, `docs/input.md`).

## Compliant today

Nothing yet: M0 is the bring-up ROM.

## Debt register

Empty. Nothing measured has shipped.
