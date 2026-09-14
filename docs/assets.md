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
     and the widest layouts use all 32 half-columns = 256 px of faces
     (x 30..294), so the 320 px screen is shown from x = 34 (CROP_X in
     `platform/lp_scene_classic.c`): the board's origin lands at x = 4 and
     such layouts lose 4 px of face at each side, plus the rightmost
     tiles' 3D edges and shadows. The count text moves with the screen.
   - **The stage HUD** (2026-09-09): the original's P1 label and digits
     (NBG2 row 2, cells 1..9) and the HELP / BACK boxes (cells 1..7 of
     rows 26 / 27) start at x = 8, which the crop puts off the left
     edge, so the port draws them at x = 2 with the same internal
     spacing (digits 24 px after the label, pips 32 px after); TOP, the
     TIME panel, its lamp, the bar and the messages keep the original's
     positions less the crop.
   - **Height**: the original runs 320 x 240 (TVMD 0x8010,
     docs/disasm.md) and the Loopy's VDP has a 240-line mode (MODE bit 1,
     `VIDEO_HEIGHT_240P`), so the port shows all 240 lines (`VRES=240`,
     the default; `VRES=224` restores the reference layout's 224). Seen
     under LoopyMSE 2026-09-08; hardware in M8.
   - **The cursor's screen clamp** (2026-09-09): PlCur's draw keeps the
     hand's 32x24 box within columns 0..319 (docs/cursor.md, +0x51); the
     port clamps to its visible columns 34..289 (`sh_cursor_screen`), so
     the hand cannot leave the screen through the cropped margins. The
     one place this changes a position the original chooses: after a
     TryAgain restart the board's close slides the cursor to its record's
     zeroed saved position (0, 0), which the clamp turns into the top-left
     corner of the visible screen (36, 26) instead of the original's
     (2, 26). Seen under LoopyMSE 2026-09-09.
   - **The bonus game** (2026-09-09, docs/bonus.md): the six columns of
     cards span x 32..297 of 320 (the shadows included), so the crop
     loses the leftmost card's outer column and 7 px of the rightmost
     card's drop shadow; the cards themselves keep the original's
     positions and pick rectangles. MISS moves from x = 12 to 2 like the
     boxes. The totals' PLAYER 1 label (x 32..111) loses its first two
     columns; the PLAYER 2 label and its "2" fit.
   - **The title** (2026-09-09, docs/title.md): the photograph is
     cropped to columns 32..287; the SHANGHAI: logo (280 px centred on
     160) is **scaled to 256 columns** by nearest sampling (the user's
     call, 2026-09-10: a crop cut its first and last letters), the
     tickers scroll across the narrower screen, everything else fits.
   - **The options screen** (2026-09-10, docs/config.md): the picture
     is cropped to columns 32..287; the footer PRESS BUTTONS L+X+Y+Z TO
     RESET SETTINGS (264 px) is **scaled to 256 columns**; the key
     config page's outer arrows (at x 24 and 284, outside the cropped
     columns) are not drawn, the inner pair blinks as the original's.
     The reset gesture is **L + R + D** (the Loopy pad has no X / Y /
     Z; the footer still names the Saturn's buttons); the MUSIC switch
     pauses and resumes the song through the sound library; the AUDIO
     item has no effect (a mono synth).
   - **Great Wall** (2026-09-10, docs/greatwall.md): the wall's bounce
     on a landing shifts the whole display for a frame or two (the
     original offsets the tiles alone).
   - **Beijing** (2026-09-10, docs/beijing.md): the Saturn's X / Y / Z
     shortcuts to the hint, undo and reset boxes have no Loopy buttons.
   - **The select screen** (2026-09-09, docs/select.md): the picture is
     cropped to columns 32..287 (its dragon borders lose 32 px each);
     the password panel (208 px from x 104) is drawn 24 px further left
     so its right border shows; the rules texts (264 px from x 24) lose
     their first 8 columns of blank margin.
   - **The ranking screen** (2026-09-09, docs/rank.md): the 304-px
     picture loses 24 columns of its border at each side; the naming's
     seconds (x 280..292) sit 8 px further left so both digits show.
   - **The ending** (2026-09-09, docs/ending.md): the hall is cropped to
     columns 32..287; the congratulation certificate (its text runs edge
     to edge) and the credits lines (296 px from x 16) are **scaled to
     256 columns** by nearest sampling, the two places the port resamples
     text: a crop would cut the certificate's lines, the years or the
     names (the user's call, 2026-09-10).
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
   screen's HUD art (CG_GAME's sprites, the cursor, the NBG2 cells, the
   banners, CG_GARC) shares 96 entries quantised from its 150 colours
   (mean 0.11 of a step); its tiles are exact; its picture keeps 64
   entries, and the play-time tint (the CRAM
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
   A photograph entry's shadow is chosen among the photograph's own
   entries, and the piece darkens two-pixel-wide columns, every other
   pair, leaving the rest -- the TV's composite output blends the two
   (2026-09-13: the nearest half over the whole palette on every pixel
   landed on a HUD black on the console and read as solid black; a
   checkerboard shimmered on a CRT, single columns were the next try).

8. **The stage clear's fades** (`docs/stage_clear.md`): the original
   ramps the HUD's colour-calculation ratio to fully transparent over 50
   frames and, for the ghost stamps, blends five copies at ratios 10..30
   as the real one flies in. A palette framebuffer has no per-pixel
   blend, so the port dissolves the HUD with a 4x4 ordered dither over
   the same 50 frames (the picture beneath shows through in a growing
   pattern) and draws only the real stamp's flight: the five ghosts are
   omitted. The stamp's quad is drawn axis-aligned with nearest
   sampling (its corners are symmetric in the original). The bonus
   game's registration ramps (the cards' shadows from frame 20, the
   miss count from frame 0, 50 frames each) are the same dissolve; the
   totals' NBG2 ramp back to opaque (the boxes' return) is a cut. The
   ending's NBG2 ramps (the congratulation in over 180 frames and out
   over 180 as the hall replaces the photograph, the credits in over 60)
   are the same dissolve.
9. **The banner and the stamp** sit in the margins the crop removes
   (x 265..304 and 12..114 of 320), so the port keeps their distance to
   the nearest edge: the banner 30 px left, the stamp 34 px right of the
   original's positions (deviation 1). Their motion, the wipe and the
   bounce keep the original's frame counts (the bounce shifts the whole
   display through the bitmap scroll register, as RBG0's scroll did).
   The port stops on the black frame where the map screen would load.

10. **The map screen** (2026-09-09, docs/map.md): the original's view is
    320 wide with the frame's ornament 16 px deep at each side. The port
    shows the middle 256 columns of that view (the map's edges under and
    beside the frame are lost) and drops the frame's cell columns 2..5
    and 34..37 so the ornament stays at the screen's edges and the
    plaques stay centred. The title row STAGE n PASSWORD code (x 23..296)
    cannot fit: STAGE n keeps its place, PASSWORD and the code move to a
    second row 20 px lower at the left. The back screen's green behind
    the frame is a colour read from the BizHawk shot, not from the setup
    tables (open).
    During the opening pan -- west to the edge, its pause there, east to
    the stage -- the frame, the STAGE / PASSWORD texts and the message
    strip are not drawn and only the map's rows go to VRAM; the flag,
    point and road blinks hold (the point and piece lit) whenever the map
    moves. Everything returns once the pan arrives (2026-09-13, a
    console report of a choppy pan).

11. **The bonus game's gouraud and glow** (2026-09-09, docs/bonus.md): the
    title's BONUS / STAGE quads and a face-up card's white body carry VDP1
    gouraud tables (the rainbow; the claiming player's tint), and the
    title's corner has four 8x8 glow sprites blended through colour-calc
    groups 5..7. The port bakes the tables' shading into the sprites at
    extraction (2026-09-13, docs/bonus.md) and omits the glow. The
    instruction plate's and the totals' backdrops (the monitor layer's
    blank cell and its char 3, 30 and 34 cells wide) are the boards'
    half-blend panel.

12. **The title's photograph** (2026-09-09, docs/title.md): the
    original's NBG0 is a 15-bit RGB bitmap; the port's is quantised to
    the 209 palette entries left after the title's 45 sprite colours
    (`tools/sh_title.py`, the stage pictures' median cut). The
    backup-RAM message scene before the title (MessMain, scene 8) is not
    shown: the Loopy has one save device.

13. **The free-mode menu's place** (2026-09-13, docs/hud_boxes.md 8): the
   original's WinBox(2) opens its first column at x 24..103 of the 320-wide
   screen, 10 px of which the crop (1) removes. The port draws the whole
   menu -- boxes, cursor slots and fences -- 10 px further right
   (`LP_WINBOX_DX`); the rules panel then ends at x 281, still inside the
   window. Its hover bar is a flat grey (the gouraud table is untraced).
   The WinBox afterimage trails and the columns' 12-frame opening wait are
   compiled out by default (`LP_WINBOX_TRAILS` restores them): each trail
   frame recomposed a column of the board image, too slow on the console
   (2026-09-13); the menu opens and closes at once, the cursor slides as
   before. The hand's box may hang off the window's right edge (the
   original's clamp at 319), so the last column's tiles stay in reach.

## Additions (not in the original)

- **A mouse click as Start on the title** (2026-09-10, docs/title.md):
  the XN-110 has no Start button, so PRESS START and the intro's skip
  accept the mouse's pick when a mouse is plugged.

- Loopy XN-110 mouse support, standing in for the Saturn mouse the game
  declares in its IP header (`JAMT`); mapped through the original's own
  cursor path (M3, `docs/input.md`).

## Compliant today

- **The backup record** (2026-09-10, docs/save.md): SHANG_TH_01's 210
  bytes (the CRC, the options, the ranking tables, the furthest stages,
  the free mode's choices) byte for byte in the cartridge SRAM, loaded
  at boot, written at the title's entry when changed, as the original.

## Debt register

- **The attract's fourth game** (M5, docs/demo.md): the original's
  demo cycles Classic, Great Wall, Beijing and Qingdao with its count;
  the port's shows Classic again for Qingdao's turn.
- **Golden Tile in the select** (M5, docs/select.md): needs two pads.
- **The hardware input report** (2026-09-10): the d-pad and the mouse
  not moving the hand was the cursor-style re-init at the game's start
  (docs/cursor.md cmd 5), reproduced in LoopyMSE with the input
  diagnostic and fixed; a hardware run is still to confirm it.
- **The bonus title's rainbow** (M7, resolved 2026-09-13): the
  BonusBoard quads' table 4 and the claimed card's table 0 are the
  scene's ColorGour descriptors 0x060671DC, baked into the sprites by
  tools/sh_bonus.py (docs/bonus.md).
- **The free mode's menu** (M4, ported 2026-09-13: docs/hud_boxes.md 8
  "The port"): WinBox(2), its trails, the shuffle and scatter flights
  (PaiMove) and the free body's wait states run in all three modes. Left
  open: the hover bar's gouraud table (a flat grey here), the scrolling
  lists' sixth-row clipping and lamp rule (assumed), the player-count
  list (one pad), and the flights' frame rate on the console (the logic
  keeps time; the draw shows what it can).
- **TryAgain's cursor target** (M3): the (0, 0) restore after a TryAgain
  restart is read from the code (the registration parks nothing and the
  Eve work is zeroed), not seen under BizHawk: reaching a no-moves stop
  in the original is not scripted yet.
- **The map's frame rate** (M8): a whole-screen frame (the 256x208
  window copied, the ring, the sprites, 30 band DMAs to VRAM) costs
  40-60 ms under LoopyMSE (a DMA there runs at about 0.3 us a byte; the
  console's bench in lp_video.c says 0.135), so the pan shows at some
  15 frames a second. The scene runs its logic at 60 Hz by the
  millisecond clock, so the pan's duration and positions are the
  original's; only the display lags. The fix is the VDP's bitmap scroll
  (BM_SCROLLX with a ring of columns) and a second layer for the frame,
  which the compositor does not offer yet.
- **The map's Message strip and stage select** (M5, reachable
  2026-09-13): TitleMain sets the re-entry flag 0x0609E59D, so the strip
  shows on the map once a stage is reached (seen in LoopyMSE after a
  cleared stage 1); the select itself is coded, not yet exercised. The modes' map frames and palettes
  are seen (2026-09-10: Classic; Great Wall's blue and Beijing's purple
  frames in bizhawk/gw_probe.lua's and bj_probe.lua's map shots match
  the port's).
- **After the game over** (M4, resolved 2026-09-09): the sequence
  (docs/game_over.md) ends at frame 330 where `sub_06033270` loads the
  ranking's name entry; the port goes to RankMain (docs/rank.md).
- **The boards' panel** (M3, resolved 2026-09-09): under BizHawk
  (`bizhawk/out/go_cont_*.png`) the panel is the monitor layer's blank
  cell -- colour 1 of the monitor palette, (0, 0, 15) dark blue -- at
  the game scene's colour-calc ratio 0x10: a half blend over the tiles,
  which stay visible through it. The port maps each palette entry to
  the entry nearest that mix (`PanelLutBuild`, the shadows' nearest-
  colour rule, deviation 7).
- **Picture quantisation** (M3, `tools/sh_pal.py`): 80 entries for a
  256-colour photograph (`docs/gfx.md`, error per stage). The ten
  outlier entries removed the speckles the play-time tint exposed; the
  remaining error is banding measured at a mean under half a step.
