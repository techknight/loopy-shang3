// Shanghai: Triple Threat for the Casio Loopy
// Copyright (C) 2026 Derek Quenneville
// SPDX-License-Identifier: GPL-2.0-or-later
//
// SCENE=classic: the Classic free-mode board on the Loopy with the
// original's art (src/sh_gen/sh_game.h), driven by the core
// (src/classic.c) at one game frame per V-blank.
//
// Composition (the original's layers):
//   RBG0  the stage photograph          -> the board image's base
//   NBG2  the "tiles left" text         -> drawn into the board image
//         (Classic draws no frame there: sub_0603948A is BeijingFrame's)
//   VDP1  the tiles                     -> drawn into the board image
//                                          back to front; a change redraws
//                                          only the rectangle it touches
//   NBG0  the cursor frame              -> drawn over it every frame
// The board image is the framebuffer's restore image (LP_FbBackdrop), so
// a frame costs the cursor's rectangle and whatever the board changed.
//
// Draw points: a tile's is its cell position (sub_0603FED0: originX +
// col*8 - layer*4, originY + row*10 - layer*4) and the face definition's
// hot spot is (-8, -12); the cursor frame's is (-2, -2) from the cursor
// position, which is also the hit point.
//

// Compiled into every build: the title reaches it (SCENE=classic only picks the boot scene).

#include <string.h>

#include "loopy.h"

#include "lp_platform.h"
#include "lp_clock.h"
#include "lp_input.h"
#include "lp_video.h"
#include "lp_lz.h"
#include "lp_pad.h"
#include "lp_palfx.h"
#include "lp_prof.h"
#include "lp_ptr.h"
#include "lp_sfx.h"
#include "lps.h"
#include "lps_seq.h"
#if __has_include("sh_audio.h")
#include "sh_audio.h"
#endif
int LP_SoundUp(void);

#include "classic.h"
#include "sh_layouts.h"
#include "lp_game.h"
#include "sh_assets.h"
#include "sh_game.h"
#include "bonus.h"
#include "sh_bonus.h"
#include "greatwall.h"
#include "beijing.h"
#include "lp_winbox.h"
#ifdef LP_AUTOPILOT
#include "autoplay.h"
#endif

static sh_classic_t game;

// Unpacked art.
static uint8_t pic[SH_ST_W * SH_ST_H];             // the photograph, 320x240
static uint8_t tiles[65536];                       // the tile style's sheet
static uint8_t cursor_cells[58752];                // the cursor frames
static uint8_t frame_cells[25984];                 // the NBG2 8x8 cells
static uint8_t delfx_pix[SH_DELFX_RAW_MAX];        // the style's removal-burst frames
static uint8_t hit_pix[SH_HIT_RAW];                // the Hit mark's particles
static uint8_t shadow_pix[SH_SHADOW_RAW];          // the shadow pieces
static uint8_t msg_pix[SH_MSG_RAW];                // the Message task's sprites
static uint8_t mask_colour;    // the entry nearest CRAM 0x21F: the track, the boards' backdrop
static uint8_t garc_bar[64];                       // CG_GARC definition 31, the timer bar's cell
// StageBoard's art: the plate (definition 0x2D, 224x64), the stage's glyphs
// (32x32 each, up to five), STAGE (0x40, 40x16) and two digits (0x35.., 8x16)
// -- unpacked from the per-definition GARC blobs for the intro only.
static uint8_t board_plate[224 * 64];
static uint8_t board_glyph[5][32 * 32];
static uint8_t board_word[40 * 16];
static uint8_t board_digit[2][8 * 16];

static uint8_t scorefx_pix[SH_SCOREFX_RAW];        // ScoreEffect's numbers
// The stage game's HUD records and
// the face table the core reads points and time bonuses from.
static sh_timer_t timer;
static sh_score_t score;
static sh_topscore_t top;
static sh_face_info_t faces[148];
typedef struct {
	uint8_t active;
	uint8_t def;        // sh_scorefx_def index
	int16_t frames;
	int32_t x, y;       // 16.16
	uint8_t mul1, mul2; // the multiplier sprites' definitions (x2..x9: 18..25), 0 none
} lp_scorefx_t;
#define SCOREFX_MAX 8
static lp_scorefx_t scorefx[SCOREFX_MAX];
// The stage clear: the Scroll's banner reveal, the
// Stamp's flight and bounce, the exit fade. Frames count from T0+91, the
// mode task's sub_06032F6A (t = 1 in its frame).
//
// GameMain (another pool) acts on the clear one frame after its count
// says: under BizHawk sub_060331CC turns the HUD layers off 51 frames
// after sub_06032F6A and sub_06033202 registers Scroll 59 frames after it
// (bizhawk/waitexec_probe.lua), so t 52 and t 60 here.
#define CLEAR_HUD_OFF 52
#define CLEAR_S 60
static struct {
	uint8_t active;
	uint16_t t;              // frames since sub_06032F6A
	uint8_t hud_gone;        // GameMain +0x66: the HUD layers off
	// Scroll (registered at t = CLEAR_S = S; frames k since)
	int32_t banner_x;        // 16.16, the original's screen x less BANNER_DX
	int32_t wipe_y;          // +0x4C, 16.16
	uint8_t scroll_state;    // 0 slide, 1 wipe, 2 done
	uint8_t wipe_on;         // +0x40 == 0: the strip and mask drawn
	// Stamp (the real one: registered at S+185, flies 10, then bounces)
	uint8_t stamp_state;     // 0 not yet, 1 flying, 2 landed, 3 still
	int16_t stamp_frames;
	int32_t sx, sy;          // 16.16 position
	int32_t ax, ay, cx, cy;  // 16.16 corners A and C relative to (sx, sy)
	int32_t bounce_angle;    // 16.16, 256.0 = a turn
	int32_t bounce_amp;      // 16.16, from 4.0
	int32_t bounce_last;     // the picture's scroll, one frame behind
	uint8_t exit_on;         // sub_06033270 ran: fade to black
	uint8_t banner[SH_BANNER_W * SH_BANNER_H];
	uint8_t strip[40 * 8];
	uint8_t stamp[104 * 32];
} clear;
// The banner (x 265..304 of 320) and the stamp's rest (x 12..114) sit in
// the margins the 34 px crop removes, so the port re-lays them: the banner
// 30 px left (the same 15 px from the right edge), the stamp 34 px right
// (the same 12 px from the left edge).
#define BANNER_DX (-30)
#define STAMP_DX 34
static void ClearStart(void);
static void ClearFrame(const sh_cursor_in_t *in);
static void ExitStart(void);
static void BonusStart(void);
static void BonusFrame(const sh_cursor_in_t *in);
static void BonusCompose(void);
static void ClearDraw(void);
static void ClearCompose(void);
#ifdef LP_DEBUG_FRAME
extern uint32_t dbg_ms_dissolve, dbg_ms_rest;
#endif
static void HudCells(void);
static void HudFrame(void);
static void HudBarCompose(void);
static void PauseButtonCompose(void);
static void StageBoardFrame(void);
static void StageBoardMask(void);
static void MessageCompose(void);
// The mode at run time (0x0609E5B0 == 0): the stage game from the title's
// ARCADE MODE / SelMain, or the free game (ORIGINAL MODE). Both are
// compiled into every build; MODE= only picks the SCENE=classic boot.
static uint8_t stage_mode;
#define STAGE_MODE stage_mode
static void MenuOpen(int kind);
static int MenuFrame(const sh_cursor_in_t *in);
static void MenuDraw(void);
static void OverStart(void);
static void OverFrame(void);
static void OverPlate(void);
static void OverMask(int x0, int y0, int w, int h);
static void OverDraw(void);
// The composed board: photo + text + tiles, the framebuffer's restore image.
static uint8_t board_img[LP_FB_W * LP_FB_H];

static int style;      // the tile style 0x0609E5A0

// DemoMain's record (work 0x1C): the attract over this
// scene, and DemoMess's blinking PUSH START.
static struct {
	uint16_t t;            // +0x0E
	uint8_t exiting;       // +0x10
	int next;              // +0x14: the callback
	uint16_t t2;           // +0x18: frames with the cursor on screen
	uint8_t msg_on;        // GameMain +0x6C: the deal has started (the message shows)
} demo;
static uint8_t demo_msg[144 * 16];   // GARC definition 0x21
static int stage;      // the stage 0x0609E5B8 - 1 mod 30
static int leave_next; // the free-mode menu's scene change (LP_NEXT_*), once the fade is done
static uint8_t prev_hidden;   // the core's +0x59 last frame (a flight hides the board)
static int pic_index;  // the picture: the free mode's table entry 0x060A0E61
static uint8_t bonus_stage;    // sh_stage_pic < 0: a bonus stage (CG_BNS)
static uint8_t bonus_pal_on;   // the tile region holds the bonus sprites' colours
static uint8_t bonus_totals_on; // BonusTotal is up: the boxes' cells show again

// The picture's tint: the offsets applied to
// the photograph's palette entries, and the ramp that changes them.
static lp_colramp_t ramp;
static int tint_off[3];
// The scene's colour-offset fades (VDP2 COxR):
// set A over the sprites and NBGs (every entry but the photograph's), set
// B over RBG0 (the photograph). Both start at -31 (the scene comes up
// black) and ramp to 0 on GameMain's clock.
static lp_colramp_t fade_a, fade_b;
static int off_a[3] = { -31, -31, -31 }, off_b[3] = { -31, -31, -31 };
static uint32_t gm_frame;      // GameMain +0x16
static int hud_on;             // sub_06032A40 has run: LeftPai draws
static uint8_t stage_board_on; // StageBoard is up (GameMain frames 3..140 of the stage game)
static int16_t board_ratio;    // its fade's dissolve level applied (0 opaque .. 32), frames 110..140
static int16_t board_y0, board_y1;   // the rows it covers
// The selection tint: a tinted face is drawn through
// the reserve [SH_PAL_TINT_BASE, +SH_PAL_TINT_N) -- each of its colours
// gets a copy with the flat offset (the mean of the gouraud table's four
// keys, minus 16) -- via a LUT over the tile region. The copies are kept
// while any tinted tile is on screen and dropped when none is.
// The current palette, and the shadow LUT over it: the
// original's shadow pieces halve what lies beneath (VDP1 shadow mode);
// the port maps each entry to the entry nearest half its colour.
static uint16_t cur_pal[256];
static uint8_t half_lut[256];

static void PalSet(unsigned i, uint16_t c)
{
	cur_pal[i] = c;
	LP_PalSet(i, c);
}

static void ShadowLutBuild(void)
{
	unsigned i, j;

#if !LP_SHADOWS
	return;                             // no shadows drawn: no table to build
#endif
	LP_ProfSubBegin();
	half_lut[0] = 0;
	for (i = 1; i < 256; ++i) {
		int r = ((cur_pal[i] >> 10) & 31) / 2, g = ((cur_pal[i] >> 5) & 31) / 2, b = (cur_pal[i] & 31) / 2;
		unsigned best = 0, bestd = ~0u;
		// the candidates: a photograph entry's shadow stays among the
		// photograph's colours (the nearest half over the whole palette
		// was a HUD black on the console, 2026-09-13); the rest may use
		// any entry
		unsigned j0 = i >= SH_PAL_PHOTO_BASE ? SH_PAL_PHOTO_BASE : 1;
		unsigned j1 = i >= SH_PAL_PHOTO_BASE ? 256 : SH_PAL_PHOTO_BASE;

		for (j = j0; j < j1; ++j) {
			int dr = ((cur_pal[j] >> 10) & 31) - r, dg = ((cur_pal[j] >> 5) & 31) - g, db = (cur_pal[j] & 31) - b;
			unsigned d = (unsigned) (dr * dr + dg * dg + db * db);

			if (d < bestd) {
				bestd = d;
				best = j;
			}
		}
		half_lut[i] = (uint8_t) best;
	}
	LP_ProfSubEnd(LP_PH_PALETTE);
}

static uint8_t tint_lut[256];   // tile index -> reserve entry (0 = unassigned)
static unsigned tint_used;      // copies assigned
static int tint_off[3];         // the current table's flat offset
static uint16_t reserve_base[SH_PAL_TINT_N];   // each copy's colour before offset A
// The last reserve entry is white (the debug overlays); the tint copies
// use the rest.
#define PAL_WHITE (SH_PAL_TINT_BASE + SH_PAL_TINT_N - 1)
#define TINT_COPIES (SH_PAL_TINT_N - 1)

// The boards' backdrop: the monitor layer NBG3 (its blank cell, colour 1
// of the monitor palette = (r 0, g 0, b 15) under BizHawk) at the game
// scene's colour-calc ratio 0x10 -- a half blend of dark blue over the
// tiles (bizhawk/out/go_cont_*.png). Each palette entry maps to the
// entry nearest that mix (the nearest-colour rule of the shadows).
static uint8_t panel_lut[256];
static unsigned pal_gen, panel_lut_gen = ~0u;   // the LUT follows the palette lazily (a board open)

// The selection tint's reserve: its entries are handed out and recoloured
// as tiles are selected, without a palette generation, so a darkening
// table must not map onto them -- the photograph under the reset board
// came out in tile-tint greens and yellows (Beijing, 2026-11-16 photo).
static int TintReserve(unsigned j)
{
	return j >= SH_PAL_TINT_BASE && j < SH_PAL_TINT_BASE + SH_PAL_TINT_N;
}

static void PanelLutBuild(void)
{
	unsigned i, j;

	panel_lut[0] = 0;
	for (i = 1; i < 256; ++i) {
		int r = ((cur_pal[i] >> 10) & 31) / 2, g = ((cur_pal[i] >> 5) & 31) / 2, b = ((cur_pal[i] & 31) + 15) / 2;
		unsigned best = 0, bestd = ~0u;

		for (j = 1; j < 256; ++j) {
			int dr = ((cur_pal[j] >> 10) & 31) - r, dg = ((cur_pal[j] >> 5) & 31) - g, db = (cur_pal[j] & 31) - b;
			unsigned d = (unsigned) (dr * dr + dg * dg + db * db);

			if (TintReserve(j))
				continue;
			if (d < bestd) {
				bestd = d;
				best = j;
			}
		}
		panel_lut[i] = (uint8_t) best;
	}
}

static uint16_t cur_pal_base(unsigned i)
{
	if (i >= SH_PAL_TINT_BASE && i < SH_PAL_TINT_BASE + SH_PAL_TINT_N)
		return reserve_base[i - SH_PAL_TINT_BASE];
	if (bonus_pal_on && i >= SH_PAL_TILE_BASE && i < SH_PAL_TILE_BASE + SH_BONUS_COLOURS)
		return sh_bonus_pal[i - SH_PAL_TILE_BASE];
	return sh_game_pal[style][pic_index][i];
}

// The photograph's entries: the CRAM tint, then colour offset B.
static void PhotoPalette(void)
{
	unsigned i;

	++pal_gen;

	LP_ProfSubBegin();
	for (i = SH_PAL_PHOTO_BASE; i < 256; ++i) {
		uint16_t c = LP_ColOffset(sh_game_pal[style][pic_index][i], tint_off[0], tint_off[1], tint_off[2]);

		PalSet(i, LP_ColOffset(c, off_b[0], off_b[1], off_b[2]));
	}
	LP_ProfSubEnd(LP_PH_PALETTE);
}

// Everything else: colour offset A over the palette (the tint reserve's
// copies included, from their untinted sources).
static void LayerPalette(void)
{
	unsigned i;

	++pal_gen;

	LP_ProfSubBegin();
	for (i = 1; i < SH_PAL_PHOTO_BASE; ++i) {
		uint16_t c = cur_pal_base(i);

		PalSet(i, LP_ColOffset(c, off_a[0], off_a[1], off_a[2]));
	}
	LP_ProfSubEnd(LP_PH_PALETTE);
}

// HFIT=crop: the 320-wide screen shown from x = 34.
// The board's faces span 264 px on 32-column layouts (cells at
// originX + col*8, faces 8 left of that), so those lose 4 px a side.
// The original's 320 columns shown from crop_x: 34 for Classic and Great
// Wall; Beijing's board runs 27..283 (its faces) and 291 (its bevels),
// so its scene shows from 27 to keep every face whole and loses the
// last column's bevels and the cell frame's right edge.
static int crop_x = 34;
#define CROP_X crop_x

// The clip rectangle every board-image draw honours: the whole screen for
// a full composition, the changed rectangle for an update.
static int clip_x0, clip_y0, clip_x1, clip_y1;

static void ClipAll(void)
{
	clip_x0 = 0;
	clip_y0 = 0;
	clip_x1 = LP_FB_W;
	clip_y1 = LP_FB_H;
}

static void ClipRect(int x, int y, int w, int h)
{
	clip_x0 = x < 0 ? 0 : x;
	clip_y0 = y < 0 ? 0 : y;
	clip_x1 = x + w > LP_FB_W ? LP_FB_W : x + w;
	clip_y1 = y + h > LP_FB_H ? LP_FB_H : y + h;
}

// --- blitters -----------------------------------------------------------------

// An 8bpp sprite with index 0 transparent into the board image, clipped.
LP_RAMLEAF
static void Blit(const uint8_t *src, int w, int h, int x, int y)
{
	int x0 = x < clip_x0 ? clip_x0 - x : 0, y0 = y < clip_y0 ? clip_y0 - y : 0;
	int x1 = x + w > clip_x1 ? clip_x1 - x : w;
	int y1 = y + h > clip_y1 ? clip_y1 - y : h;
	int r, c;

	for (r = y0; r < y1; ++r) {
		const uint8_t *s = src + r * w + x0;
		uint8_t *d = board_img + (y + r) * LP_FB_W + x + x0;

		for (c = x0; c < x1; ++c, ++s, ++d)
			if (*s)
				*d = *s;
	}
}

static void BlitDef(const uint8_t *blob, const sh_def_t *d, int x, int y)
{
	Blit(blob + d->off, d->w, d->h, x + d->hx, y + d->hy);
}

// A tile-region colour's tinted copy in the reserve: assigned on first
// use; past the reserve, the nearest copy already assigned.
static int tint_table = -1;     // the table the reserve's copies were made with

static uint8_t TintEntry(uint8_t v)
{
	uint16_t base = sh_game_pal[style][pic_index][v];
	uint16_t want;
	unsigned i, best = 0, bestd = ~0u;

	if (tint_lut[v])
		return tint_lut[v];
	want = LP_ColOffset(base, tint_off[0], tint_off[1], tint_off[2]);
	if (tint_used < TINT_COPIES) {
		uint8_t e = (uint8_t) (SH_PAL_TINT_BASE + tint_used++);

		reserve_base[e - SH_PAL_TINT_BASE] = want;
		PalSet(e, LP_ColOffset(want, off_a[0], off_a[1], off_a[2]));
		tint_lut[v] = e;
		return e;
	}
	for (i = 1; i < 256; ++i)
		if (tint_lut[i]) {
			uint16_t have = LP_ColOffset(sh_game_pal[style][pic_index][i], tint_off[0], tint_off[1], tint_off[2]);
			int dr = ((have >> 10) & 31) - ((want >> 10) & 31);
			int dg = ((have >> 5) & 31) - ((want >> 5) & 31);
			int db = (have & 31) - (want & 31);
			unsigned d = (unsigned) (dr * dr + dg * dg + db * db);

			if (d < bestd) {
				bestd = d;
				best = tint_lut[i];
			}
		}
	tint_lut[v] = (uint8_t) best;
	return (uint8_t) best;
}

// A shadow piece: where the sprite is opaque, the pixel beneath goes to
// the entry nearest half its colour. SHADOWS=0 (the default for now, a
// 2026-11-15 decision) draws none: the console's trials -- every pixel,
// a checkerboard, single and two-pixel columns -- are not settled.
static void BlitShadow(const sh_def_t *d, int x, int y)
{
#if LP_SHADOWS
	const uint8_t *src = shadow_pix + d->off;
	int w = d->w, h = d->h;
	int sx = x + d->hx, sy = y + d->hy;
	int x0 = sx < clip_x0 ? clip_x0 - sx : 0, y0 = sy < clip_y0 ? clip_y0 - sy : 0;
	int x1 = sx + w > clip_x1 ? clip_x1 - sx : w;
	int y1 = sy + h > clip_y1 ? clip_y1 - sy : h;
	int r, c;

	for (r = y0; r < y1; ++r) {
		const uint8_t *s = src + r * w + x0;
		uint8_t *dst = board_img + (sy + r) * LP_FB_W + sx + x0;

		for (c = x0; c < x1; ++c, ++s, ++dst)
			if (*s)
				*dst = half_lut[*dst];
	}
#else
	(void) d;
	(void) x;
	(void) y;
#endif
}

// The tinted face: gouraud table `table`'s flat offset.
static void BlitDefTinted(const uint8_t *blob, const sh_def_t *d, int x, int y, int table)
{
	const uint8_t *src = blob + d->off;
	int w = d->w, h = d->h;
	int sx = x + d->hx, sy = y + d->hy;
	int x0 = sx < clip_x0 ? clip_x0 - sx : 0, y0 = sy < clip_y0 ? clip_y0 - sy : 0;
	int x1 = sx + w > clip_x1 ? clip_x1 - sx : w;
	int y1 = sy + h > clip_y1 ? clip_y1 - sy : h;
	int r, c, k;

	// One reserve, one table at a time: the hints' two tables and the
	// selection's share the 16 copies, so a second table in the same
	// composition falls to the nearest copies of the first.
	if (tint_table < 0)
		tint_table = table;
	table = tint_table;
	for (k = 0; k < 3; ++k)
		tint_off[k] = (sh_gouraud[table][0][k] + sh_gouraud[table][1][k] +
		               sh_gouraud[table][2][k] + sh_gouraud[table][3][k] + 2) / 4 - 16;
	for (r = y0; r < y1; ++r) {
		const uint8_t *s = src + r * w + x0;
		uint8_t *dst = board_img + (sy + r) * LP_FB_W + sx + x0;

		for (c = x0; c < x1; ++c, ++s, ++dst)
			if (*s)
				*dst = TintEntry(*s);
	}
}

static void TintReset(void)
{
	memset(tint_lut, 0, sizeof tint_lut);
	tint_used = 0;
	tint_table = -1;
}

// --- the backdrop: photograph and text ---------------------------------------

// The photograph, cropped, within the clip.
static void Photo(void)
{
	int y;

	for (y = clip_y0; y < clip_y1; ++y)
		memcpy(board_img + y * LP_FB_W + clip_x0, pic + y * SH_ST_W + CROP_X + clip_x0,
		       (size_t) (clip_x1 - clip_x0));
}

// One NBG2 cell (8x8, 64 bytes) at pattern-name coordinates. The writers
// store the GKEEP word + 2 (the cells sit from character number 2, in
// 32-byte units, so an 8bpp cell is two): cell = word / 2. NBG2's rows
// are 64 cells; the port shows the screen from x = CROP_X.
static void Cell(unsigned pn_word, int cx, int cy)
{
	unsigned cell = (pn_word & 0x7FFF) / 2;

	if (cell < SH_GAME_CELLS)
		Blit(frame_cells + cell * 64, 8, 8, cx * 8 - CROP_X, cy * 8);
}

// A cell definition (a w x h rectangle of pattern names, the writer
// sub_06026E1C) at cell coordinates.
static void CellRect(int def, int cx, int cy)
{
	const sh_def_t *d = &sh_game_cell_def[def];
	unsigned i, j;

	for (j = 0; j < d->h / 8; ++j)
		for (i = 0; i < d->w / 8; ++i)
			Cell(sh_game_gkeep[d->off / 4 + j * (d->w / 8) + i], cx + (int) i, cy + (int) j);
}

// The NBG2 text writer sub_06028978(col, row, str, font, base): glyph c
// is the GKEEP word at definition (18 + font).off + (c - 0x10) * 4.
static void Text(int font, int cx, int cy, const char *s)
{
	const sh_def_t *d = &sh_game_cell_def[18 + font];

	for (; *s; ++s, ++cx) {
		unsigned c = (unsigned) (unsigned char) *s;

		if (c >= 0x10)
			Cell(sh_game_gkeep[d->off / 4 + (c - 0x10)], cx, cy);
	}
}

// LeftPai (0x06035948): the count as three digits (sub_06028886(3, n))
// at column 0x12, row 2, font 0.
#define LEFT_COL 0x12
#define LEFT_ROW 2
static void TilesLeft(void)
{
	char buf[4];
	unsigned n = game.board.left;

	if (!hud_on || STAGE_MODE)
		return;
	buf[0] = (char) ('0' + n / 100);
	buf[1] = (char) ('0' + (n / 10) % 10);
	buf[2] = (char) ('0' + n % 10);
	buf[3] = 0;
	Text(0, LEFT_COL, LEFT_ROW, buf);
}

// --- the tiles (sub_0603F962's output per tile) -----------------

// Great Wall: a tile at (row, col) draws at (originX
// + col * 8, originY + row * 20), a falling one 5 px lower a sub-step, a
// sliding one 2 px aside a sub-step; the board's bounce goes through the
// display shift.
// The SH-1 divides in software, a constant divisor included (no 32-bit
// multiply-high to turn it into a multiply): the board loops, which know
// the row and column, pass them, and only the callers with a bare cell
// index pay GW_ROW / GW_COL's two divisions (2026-11-15 profile: a
// redraw of the wall cost 49 ms a frame on the console).
static void GwPosRC(unsigned c, int row, int col, int *x, int *y)
{
	const sh_board_t *b = &game.board;
	uint8_t s = b->cell[c].state;

	*x = b->origin_x + col * 8 - CROP_X;
	*y = b->origin_y + row * 20;
	if ((s & 0x38) == GW_ST_FALL)
		*y += (s & 3) * 5;
	else if ((s & 0x38) == GW_ST_SLIDE_L)
		*x -= (s & 3) * 2;
	else if ((s & 0x38) == GW_ST_SLIDE_R)
		*x += (s & 3) * 2;
}

static void GwCellPos(unsigned c, int *x, int *y)
{
	GwPosRC(c, GW_ROW(c), GW_COL(c), x, y);
}

// Beijing: a tile at (row, col) draws at (originX +
// col * 16, originY + row * 20), a sliding one 16/12 or 20/12 px a
// sub-step along its way.
// As GwPosRC: the board loop passes the row and column (BJ_ROW / BJ_COL
// divide in software).
static void BjPosRC(unsigned c, int row, int col, int *x, int *y)
{
	const sh_board_t *b = &game.board;
	int dx, dy;

	sh_beijing_offset(b->cell[c].state, game.bj_sub[c], &dx, &dy);
	*x = b->origin_x + col * 16 + dx - CROP_X;
	*y = b->origin_y + row * 20 + dy;
}

static void BjCellPos(unsigned c, int *x, int *y)
{
	BjPosRC(c, BJ_ROW(c), BJ_COL(c), x, y);
}

static void CellPos(unsigned c, int *x, int *y)
{
	const sh_board_t *b = &game.board;
	int layer;

	if (game.mode == 1) {
		GwCellPos(c, x, y);
		return;
	}
	if (game.mode == 2) {
		BjCellPos(c, x, y);
		return;
	}
	layer = (int) ((c - SH_GRID_ORIGIN) / SH_GRID_LAYER);
	int row = (int) (((c - SH_GRID_ORIGIN) % SH_GRID_LAYER) / SH_GRID_COLS);
	int col = (int) ((c - SH_GRID_ORIGIN) % SH_GRID_COLS);

	*x = b->origin_x + col * 8 - layer * 4 - CROP_X;
	*y = b->origin_y + row * 10 - layer * 4;
}

static const sh_def_t *ShadowDef(unsigned id)
{
	unsigned k;

	for (k = 0; k < SH_SHADOW_N; ++k)
		if (sh_shadow_id[k] == id)
			return &sh_shadow_def[k];
	return &sh_shadow_def[0];
}

static void Tile(unsigned c, int x, int y)
{
	const sh_board_t *b = &game.board;
	const sh_cell_t *k = &b->cell[c];
	const sh_tile_t *t = &b->tile[k->face - 1];
	unsigned vis = t->vis;
	int cell = game.face_down ? sh_tile_face[style][147].cell : sh_tile_face[style][k->face].cell;
	int e;

	if (t->playing && (vis & 0x10)) {
		// the removal sequence's frame in the face's place (ids 44..163 of
		// the tile sheet, the same 16x24 hot spot), untinted
		int si = sh_tile_face[style][k->face].seq;

		BlitDef(tiles, &sh_tile_def_a[sh_tile_seq[style][si][t->seq_index][0]], x, y);
	} else if (vis & 0x10) {
		// The drawer's gouraud table by state bits 7-6:
		// 2 = selected by P1 -> table 0; 1 = hint-lit -> table 2 when
		// the state is exactly 0x40, else 3; 0 = none.
		int table = -1;

		if ((k->state & 0xC0) == SH_ST_SEL_P1)
			table = 0;
		else if ((k->state & 0xC0) == SH_ST_HINT)
			table = k->state == SH_ST_HINT ? 2 : 3;
		if (table >= 0)
			BlitDefTinted(tiles, &sh_tile_def_a[cell], x, y, table);
		else
			BlitDef(tiles, &sh_tile_def_a[cell], x, y);
	}
	e = sh_tile_edge[style][game.face_down][0][(vis & 0xC) >> 2];
	if ((vis & 0xC) && e)
		BlitDef(tiles, &sh_tile_def_a[e], x, y);
	e = sh_tile_edge[style][game.face_down][1][vis & 3];
	if ((vis & 3) && e)
		BlitDef(tiles, &sh_tile_def_a[e], x, y);
	// 4. the shadow pieces (sprite ids sh_game_edge, the normal pass).
	if (vis & 0xC)
		BlitShadow(ShadowDef(sh_game_edge[0][(vis & 0xC) >> 2]), x, y);
	if (vis & 3)
		BlitShadow(ShadowDef(sh_game_edge[1][vis & 3]), x, y);
}

// Great Wall's tile (sub_06042A58): the face from sheet B (the wall and
// the face-down back = record 147's), the selection's tint, the removal
// sequence's frame; then the two bevels above and left of it (0x9A /
// 0x98, or the walls' 0x9B / 0x99, for every tile face down).
static void GwTile(unsigned c, int row, int col)
{
	const sh_board_t *b = &game.board;
	const sh_cell_t *k = &b->cell[c];
	int wall = k->face == GW_WALL;
	const sh_tile_t *t = wall ? 0 : &b->tile[k->face - 1];
	int cell = (game.face_down || wall) ? sh_tile_face[style][147].cell : sh_tile_face[style][k->face].cell;
	unsigned edge_r = (wall || game.face_down) ? 0x9B : 0x9A;
	unsigned edge_b = (wall || game.face_down) ? 0x99 : 0x98;
	int x, y, drawn = 0;

	GwPosRC(c, row, col, &x, &y);
	if (x + 12 <= clip_x0 || x - 12 >= clip_x1 || y + 8 <= clip_y0 || y - 16 >= clip_y1)
		return;
	// The drawer submits the face then the bevels into LIFO bucket 6
	// (sub_0604288C's request +0x0A): on screen the bevels lie behind
	// the face, whose left 4 px cover 0x9A's overlap.
	BlitDef(tiles, &sh_tile_def_b[edge_b], x, y);
	BlitDef(tiles, &sh_tile_def_b[edge_r], x, y);
	if (t && t->playing && !game.face_down) {
		int si = sh_tile_face[style][k->face].seq;
		unsigned id = sh_tile_seq[style][si][t->seq_index][0];

		if (id < 156) {
			BlitDef(tiles, &sh_tile_def_b[id], x, y);
			drawn = 1;
		}
	}
	if (!drawn) {
		int table = -1;

		if ((k->state & 0xC0) == SH_ST_SEL_P1)
			table = 0;
		else if ((k->state & 0xC0) == SH_ST_HINT)
			table = k->state == SH_ST_HINT ? 2 : 3;
		if (table >= 0 && !game.face_down)
			BlitDefTinted(tiles, &sh_tile_def_b[cell], x, y, table);
		else
			BlitDef(tiles, &sh_tile_def_b[cell], x, y);
	}
}

// Beijing's slot marker (sub_06045EDC's last sprite, sheet A's 24x24
// piece 182 under the player's gouraud): at an empty cell a slide
// reserved, and at a sliding tile's own cell when the cell behind it
// is not sliding the same way.
static void BjSlot(int row, int col, unsigned bits)
{
	const sh_board_t *b = &game.board;
	int x = b->origin_x + col * 16 - CROP_X, y = b->origin_y + row * 20;

	BlitDefTinted(tiles, &sh_tile_def_a[182], x, y, bits == 0xC0 ? 1 : 0);
}

// Beijing's cell (sub_06045EDC): the face at its slide offset (the back
// for a wall or face down; the selection's or hint's tint; a removal
// sequence's frame), then -- unless the cells to its right, below and
// below-right all hold resting tiles -- the right and bottom edge pieces
// (175 / 166, the walls' and face-down 178 / 169) and the shadow pieces
// 0x85 / 0x82; the slot marker last.
static void BjTile(unsigned c, int row, int col)
{
	const sh_board_t *b = &game.board;
	const sh_cell_t *k = &b->cell[c];
	int x, y, marker = 0;

	if (k->face == 0) {
		// an empty cell reserved by a slide, unless a neighbour slides into it
		if (k->state == 0)
			return;
		if (!(b->cell[c + BJ_STRIDE].face && (b->cell[c + BJ_STRIDE].state & 0x38) == BJ_ST_UP) &&
		    !(b->cell[c - BJ_STRIDE].face && (b->cell[c - BJ_STRIDE].state & 0x38) == BJ_ST_DOWN) &&
		    !(b->cell[c + 1].face && (b->cell[c + 1].state & 0x38) == BJ_ST_LEFT) &&
		    !(b->cell[c - 1].face && (b->cell[c - 1].state & 0x38) == BJ_ST_RIGHT))
			BjSlot(row, col, k->state & 0xC0);
		return;
	}
	{
		int wall = k->face == BJ_WALL;
		const sh_tile_t *t = wall ? 0 : &b->tile[k->face - 1];
		int cell = (game.face_down || wall) ? sh_tile_face[style][147].cell : sh_tile_face[style][k->face].cell;
		unsigned edge_r = (wall || game.face_down) ? 178 : 175;
		unsigned edge_b = (wall || game.face_down) ? 169 : 166;
		unsigned around = 0;
		int drawn = 0;

		BjPosRC(c, row, col, &x, &y);
		if (x + 20 <= clip_x0 || x - 8 >= clip_x1 || y + 16 <= clip_y0 || y - 12 >= clip_y1)
			return;
		// The drawer submits the face, the edges, the shadows, then the
		// slot marker into a LIFO bucket: drawn back to front that is the
		// marker, the shadows, the edges, then the face over them all.
		switch (k->state & 0x38) {
		case BJ_ST_UP:
			marker = b->cell[c + BJ_STRIDE].face == 0 || (b->cell[c + BJ_STRIDE].state & 0x38) != BJ_ST_UP;
			break;
		case BJ_ST_DOWN:
			marker = b->cell[c - BJ_STRIDE].face == 0 || (b->cell[c - BJ_STRIDE].state & 0x38) != BJ_ST_DOWN;
			break;
		case BJ_ST_LEFT:
			marker = b->cell[c + 1].face == 0 || (b->cell[c + 1].state & 0x38) != BJ_ST_LEFT;
			break;
		case BJ_ST_RIGHT:
			marker = b->cell[c - 1].face == 0 || (b->cell[c - 1].state & 0x38) != BJ_ST_RIGHT;
			break;
		default:
			break;
		}
		if (marker)
			BjSlot(row, col, k->state & 0xC0);
		if (!(k->state & 0x20)) {
			if (b->cell[c + 1].face && !(b->cell[c + 1].state & 0x20))
				around |= 1;
			if (b->cell[c + BJ_STRIDE].face && !(b->cell[c + BJ_STRIDE].state & 0x20))
				around |= 2;
			if (b->cell[c + BJ_STRIDE + 1].face && !(b->cell[c + BJ_STRIDE + 1].state & 0x20))
				around |= 4;
		}
		if (around != 7) {
			BlitShadow(ShadowDef(0x82), x, y);
			BlitShadow(ShadowDef(0x85), x, y);
			BlitDef(tiles, &sh_tile_def_a[edge_b], x, y);
			BlitDef(tiles, &sh_tile_def_a[edge_r], x, y);
		}
		if (t && t->playing && !game.face_down) {
			int si = sh_tile_face[style][k->face].seq;

			BlitDef(tiles, &sh_tile_def_a[sh_tile_seq[style][si][t->seq_index][0]], x, y);
			drawn = 1;
		}
		if (!drawn) {
			int table = -1;

			if ((k->state & 0xC0) == SH_ST_SEL_P1)
				table = 0;
			else if ((k->state & 0xC0) == SH_ST_SEL_P2)
				table = 1;
			else if ((k->state & 0xC0) == SH_ST_HINT)
				table = k->state == SH_ST_HINT ? 2 : 3;
			if (table >= 0 && !game.face_down)
				BlitDefTinted(tiles, &sh_tile_def_a[cell], x, y, table);
			else
				BlitDef(tiles, &sh_tile_def_a[cell], x, y);
		}
	}
}

// sub_06045D4A's order: the anti-diagonals row + col from 22 down to 0,
// rows downward within one; a tile sliding right is drawn from the
// cell above-right of it (before that cell's own), one sliding left
// from the cell below-left (after it).
static void BjBoard(void)
{
	const sh_board_t *b = &game.board;
	int d, row;

	// sub_06045D4A submits in that order into a LIFO bucket, so the
	// screen shows it reversed: diagonal 0 at the back, 22 in front, rows
	// upward within one, and per cell the above-right slider, the cell,
	// the below-left slider -- the tiles below and to the right cover the
	// edges of those above and left, and a block shows its bevel only on
	// its open sides (drawn in submission order, every tile's edge lay
	// over its neighbour: a staircase; a 2026-11-16 console report with a
	// Saturn screenshot to compare)
	for (d = 0; d <= 22; ++d)
		for (row = (d < BJ_ROWS - 1 ? d : BJ_ROWS - 1); row >= 0; --row) {
			int col = d - row;
			unsigned c, a;

			if (col >= BJ_COLS)
				continue;
			c = (unsigned) BJ_CELL(row, col);
			a = c - BJ_STRIDE + 1;                              // above-right
			if (b->cell[a].face && (b->cell[a].state & 0x38) == BJ_ST_LEFT)
				BjTile(a, row - 1, col + 1);
			if ((b->cell[c].face || b->cell[c].state) &&
			    (row == 0 || (b->cell[c].state & 0x38) != BJ_ST_RIGHT) &&
			    (row == 7 || (b->cell[c].state & 0x38) != BJ_ST_LEFT))
				BjTile(c, row, col);
			a = c + BJ_STRIDE - 1;                              // below-left
			if (b->cell[a].face && (b->cell[a].state & 0x38) == BJ_ST_RIGHT)
				BjTile(a, row + 1, col - 1);
		}
}

// BeijingFrame's cell frame (sub_0603948A): definitions 2..9 (10..17
// lit) as the corners and edges of a 33 x 21 cell rectangle from cell
// (3, 4).
static void BjFrame(void)
{
	int base = game.bj_border ? 10 : 2, i;

	if (game.bj_border == 2)                 // sub_0603948A(-1): no frame during a shuffle
		return;
	CellRect(base, 3, 4);
	for (i = 1; i < 32; ++i)
		CellRect(base + 1, 3 + i, 4);
	CellRect(base + 2, 35, 4);
	for (i = 1; i < 20; ++i) {
		CellRect(base + 3, 3, 4 + i);
		CellRect(base + 4, 35, 4 + i);
	}
	CellRect(base + 5, 3, 24);
	for (i = 1; i < 32; ++i)
		CellRect(base + 6, 3 + i, 24);
	CellRect(base + 7, 35, 24);
}

// sub_0604288C's order: along the anti-diagonals col + 2 * row, so a
// lower row's bevels cover the row above and a right neighbour's the
// tile to its left; a tile in the middle of a fall is drawn one step
// later (from the cell to its right).
static void GwBoard(void)
{
	const sh_board_t *b = &game.board;
	int d, row, rlo = 0, rhi = GW_ROWS;

	// the rows a tile of which can reach the clip (GwTile's test, a fall's
	// 15 px included): a recompose of a few tiles skips the rest
	while (rlo < GW_ROWS && b->origin_y + rlo * 20 + 15 + 8 <= clip_y0)
		++rlo;
	while (rhi > rlo && b->origin_y + (rhi - 1) * 20 - 16 >= clip_y1)
		--rhi;
	// sub_0604288C submits diagonal 0 to 47, rows downward, into LIFO
	// bucket 6: the screen shows it reversed -- 47 at the back, rows
	// upward, and the falling tile drawn from its right-hand cell before
	// that cell's own. A tile's upper and left neighbours then cover its
	// bevels, which show only on the wall's open sides (the port drew in
	// submission order until 2026-11-16, as Beijing's did).
	for (d = 32 + 2 * 8 - 1; d >= 0; --d)
		for (row = rhi - 1; row >= rlo; --row) {
			int col = d - 2 * row;
			unsigned c;

			if (col < 0 || col >= GW_COLS)
				continue;
			c = GW_CELL(row, col);
			if (col >= 1 && b->cell[c - 1].face && gw_falling_moving(b->cell[c - 1].state))
				GwTile(c - 1, row, col - 1);
			if (b->cell[c].face && !gw_falling_moving(b->cell[c].state))
				GwTile(c, row, col);
		}
}

// Back to front: layers 0..4, rows top to bottom, columns left to right,
// so a tile's right and bottom edges are covered by the tiles beside and
// below it and a higher layer covers a lower. Only the cells whose pieces
// can reach the clip are visited: a tile at (layer, row, col) spans
// x in [cx - 8, cx + 20) and y in [cy - 12, cy + 24) around its point
// (face, edges, shadows; the burst is not part of the image). The
// visibility bits are the core's, recomputed by the scene when the
// board changes (sh_board_visibility), not per composition.
static void Board(void)
{
	const sh_board_t *b = &game.board;
	int layer;

	if (game.board_hidden)                   // +0x59 = 0: a flight shows the tiles
		return;
	if (game.mode == 1) {
		GwBoard();
		return;
	}
	if (game.mode == 2) {
		BjBoard();
		return;
	}
	for (layer = 0; layer < SH_LAYERS; ++layer) {
		int ox = b->origin_x - layer * 4 - CROP_X, oy = b->origin_y - layer * 4;
		// cx = ox + col*8: pieces reach x in [cx-8, cx+20) -> cols with
		// ox + col*8 + 20 > clip_x0 and ox + col*8 - 8 < clip_x1.
		int c0 = (clip_x0 - ox - 20) / 8 - 1, c1 = (clip_x1 - ox + 8) / 8 + 1;
		int r0 = (clip_y0 - oy - 24) / 10 - 1, r1 = (clip_y1 - oy + 12) / 10 + 1;
		int row, col;

		if (c0 < 0) c0 = 0;
		if (r0 < 0) r0 = 0;
		if (c1 > SH_LAYOUT_COLS) c1 = SH_LAYOUT_COLS;
		if (r1 > SH_LAYOUT_ROWS) r1 = SH_LAYOUT_ROWS;
		for (row = r0; row < r1; ++row)
			for (col = c0; col < c1; ++col) {
				unsigned c = SH_CELL(layer, row, col);

				if (b->cell[c].face)
					Tile(c, ox + col * 8, oy + row * 10);   // CellPos's, without its divisions
			}
	}
}

// Everything within the clip, in layer order.
#ifdef LP_DEBUG_INPUT
static unsigned dbg_composes;
#endif
static void ComposeClip(void)
{
#ifdef LP_DEBUG_INPUT
	++dbg_composes;
#endif
	LP_PROF_FLAG(LP_PF_COMPOSE);
	LP_ProfSubBegin();
	Photo();
	TilesLeft();
	HudFrame();
	Board();
	// NBG2 lies over the tile sprites: the original's Great Wall floor
	// ends in rows 208..209 under HELP's pips (BizHawk, the arcade's
	// Great Wall); composed before the board, the floor covered them
	// (2026-11-16 report)
	HudCells();
	MessageCompose();                        // bucket 6, over the tiles
	if (!STAGE_MODE && !lp_game.demo)
		LP_WinBoxCompose(board_img, clip_x0, clip_y0, clip_x1, clip_y1);   // the free-mode menu, over the tiles
	BonusCompose();                          // the bonus game: buckets 6 and 0
	StageBoardFrame();                       // bucket 0, on top, while it is up
	StageBoardMask();                        // ... less what its fade has dissolved
	MenuDraw();                              // the boards, bucket 0
	HudBarCompose();                         // the timer's bar, under NBG3's plate
	PauseButtonCompose();                    // the mouse's PAUSE (the port's)
	OverPlate();                             // NBG3's plate over all of it
	ClearCompose();
	LP_ProfSubEnd(LP_PH_COMPOSE);
}

static void ComposeAll(void)
{
	if (game.mode == 0)
		sh_board_visibility(&game.board);
	ClipAll();
	ComposeClip();
	LP_FbBackdrop(board_img);
}

// Recompose a rectangle of the board image and have the framebuffer
// restore it on the next clear.
static void ComposeRect(int x, int y, int w, int h)
{
	ClipRect(x, y, w, h);
	if (clip_x1 <= clip_x0 || clip_y1 <= clip_y0)
		return;
	ComposeClip();
	// Only this rectangle of the backdrop changed: its bands go to both
	// pages and the clear restores it. LP_FbBackdrop declared the whole
	// image new, a full restore and blit after every recompose (12.4 +
	// 9.3 ms on the console, 2026-11-15 profile).
	LP_FbBackdropMark(clip_x0, clip_y0, clip_x1 - clip_x0, clip_y1 - clip_y0);
	LP_FbTouch(clip_x0, clip_y0, clip_x1 - clip_x0, clip_y1 - clip_y0);
}

// The rectangle a tile at cell c can affect: its face (16x20 at (-8,-12)),
// its edges (4 px right and below), and the edges of its neighbours that
// it covers or uncovers (within its own area). 8 px of margin all round.
static void ComposeTile(unsigned c)
{
	int px, py;

	CellPos(c, &px, &py);
	if (game.mode == 1) {
		// the face and bevels (-12..+12, -16..+8) plus a fall's 15 px or a
		// slide's 6 px since the last frame, 8 px of margin
		ComposeRect(px - 12 - 6 - 8, py - 16 - 8, 24 + 12 + 16, 24 + 15 + 16);
		return;
	}
	if (game.mode == 2) {
		// the face, edges and slot (-8..+16, -12..+16) plus a slide's 10 px
		// since the last frame either way, 8 px of margin
		ComposeRect(px - 8 - 10 - 8, py - 12 - 10 - 8, 24 + 20 + 16, 28 + 20 + 16);
		return;
	}
	ComposeRect(px - 8 - 8, py - 12 - 8, 16 + 4 + 16, 20 + 4 + 16);
}

// --- PaiDelEffect: the removal burst ------------------------------

// One task per removed tile: the sequence player sub_060293DA over the
// style's {id, frames} table, drawn at the tile's draw point with the
// character's hot spot. Style 0's is 30 frames plus the terminator's one.
typedef struct {
	uint8_t active;
	int16_t counter;      // +0x40: 0x7FFF at start, -1 when done
	int16_t index;        // +0x42
	int16_t x, y;         // the tile's draw point (screen, before the crop)
} lp_delfx_t;
#define DELFX_MAX 8
static lp_delfx_t delfx[DELFX_MAX];

static void DelFxStart(int x, int y)
{
	int i;

	for (i = 0; i < DELFX_MAX; ++i)
		if (!delfx[i].active) {
			delfx[i].active = 1;
			delfx[i].counter = 0x7FFF;
			delfx[i].index = 0;
			delfx[i].x = (int16_t) x;
			delfx[i].y = (int16_t) y;
			return;
		}
}

// sub_060293DA: step the sequence, return the entry to show.
#ifndef LP_DEBUG_FXSLOW
#define LP_DEBUG_FXSLOW 1   // >1 stretches every entry's frames, to look at the burst
#endif
static int SeqStep(int16_t *counter, int16_t *index, const uint8_t seq[][2])
{
	if (*counter >= 0) {
		if (*counter + 1 == seq[*index][1] * LP_DEBUG_FXSLOW) {
			*index += 1;
			*counter = seq[*index][1] ? 0 : -1;
		} else {
			*counter = (int16_t) ((*counter + 1) & 0x7FFF);
		}
	}
	return *index;
}

// The task's frame: one sprite request per effect, then the kill when
// the counter has gone negative (the terminator entry drew once).
static void DelFxFrame(void)
{
	int i;

	for (i = 0; i < DELFX_MAX; ++i) {
		lp_delfx_t *e = &delfx[i];
		int entry, id;
		const sh_def_t *d;
		int sx, sy;

		if (!e->active)
			continue;
		entry = SeqStep(&e->counter, &e->index, sh_delfx_seq[style]);
		id = sh_delfx_seq[style][entry][0];
		d = &sh_delfx_def[style][id - sh_delfx_first[style]];
		sx = e->x - CROP_X + d->hx;
		sy = e->y + d->hy;
		{
			int x0 = sx < 0 ? -sx : 0, y0 = sy < 0 ? -sy : 0;
			int x1 = sx + d->w > LP_FB_W ? LP_FB_W - sx : d->w;
			int y1 = sy + d->h > LP_FB_H ? LP_FB_H - sy : d->h;
			int r, c;
			uint8_t *fb = LP_Fb();

			for (r = y0; r < y1; ++r) {
				const uint8_t *src = delfx_pix + d->off + r * d->w + x0;
				uint8_t *dst = fb + (sy + r) * LP_FB_W + sx + x0;

				for (c = x0; c < x1; ++c, ++src, ++dst)
					if (*src)
						*dst = *src;
			}
		}
		LP_FbTouch(sx, sy, d->w, d->h);
		if (e->counter < 0)
			e->active = 0;
	}
}

// --- the Hit mark (task 0x0603E9D8) ---------------------------
//
// Three particle pairs from the hit point: pair k rises along a parabola
// to 11 / 16 / 21 px over 15 frames (h - m * (t - 14)^2 / 196, never
// below 0, m = 12 / 18 / 24), one each side of the point -- sideways
// with the flag, else up and down -- each showing its sequence's cell
// (8x8 cells 1..8, 10..15, 17..22 of the game sheet, 1-2 frames an
// entry); killed after the 15th frame (bucket 5).
typedef struct {
	uint8_t active;
	uint8_t flag;
	int16_t t;
	int16_t x, y;
	int16_t counter[3], index[3];
} lp_hitfx_t;
#define HITFX_MAX 8
static lp_hitfx_t hitfx[HITFX_MAX];

static void HitFxStart(int x, int y, int flag)
{
	int i, k;

	for (i = 0; i < HITFX_MAX; ++i)
		if (!hitfx[i].active) {
			hitfx[i].active = 1;
			hitfx[i].flag = (uint8_t) flag;
			hitfx[i].t = 0;
			hitfx[i].x = (int16_t) x;
			hitfx[i].y = (int16_t) y;
			for (k = 0; k < 3; ++k) {
				hitfx[i].counter[k] = 0x7FFF;
				hitfx[i].index[k] = 0;
			}
			return;
		}
}

static void HitFxBlit(const sh_def_t *d, int sx, int sy)
{
	int x0 = sx < 0 ? -sx : 0, y0 = sy < 0 ? -sy : 0;
	int x1 = sx + d->w > LP_FB_W ? LP_FB_W - sx : d->w;
	int y1 = sy + d->h > LP_FB_H ? LP_FB_H - sy : d->h;
	int r, c;
	uint8_t *fb = LP_Fb();

	for (r = y0; r < y1; ++r) {
		const uint8_t *src = hit_pix + d->off + r * d->w + x0;
		uint8_t *dst = fb + (sy + r) * LP_FB_W + sx + x0;

		for (c = x0; c < x1; ++c, ++src, ++dst)
			if (*src)
				*dst = *src;
	}
	LP_FbTouch(sx, sy, d->w, d->h);
}

static void HitFxFrame(void)
{
	static const int height[3] = { 11, 16, 21 }, slope[3] = { 12, 18, 24 };
	int i, k;

	for (i = 0; i < HITFX_MAX; ++i) {
		lp_hitfx_t *e = &hitfx[i];
		int dt = e->t - 14, sq = dt * dt;

		if (!e->active)
			continue;
		for (k = 0; k < 3; ++k) {
			int off = height[k] - slope[k] * sq / 196, entry, id;
			const sh_def_t *d;

			if (off < 0)
				off = 0;
			if (e->counter[k] < 0)
				continue;
			entry = SeqStep(&e->counter[k], &e->index[k], sh_hit_seq[k]);
			id = sh_hit_seq[k][entry][0];
			d = &sh_hit_def[id - 1];
			if (e->flag) {
				HitFxBlit(d, e->x + off - CROP_X + d->hx, e->y + d->hy);
				HitFxBlit(d, e->x - off - CROP_X + d->hx, e->y + d->hy);
			} else {
				HitFxBlit(d, e->x - CROP_X + d->hx, e->y + off + d->hy);
				HitFxBlit(d, e->x - CROP_X + d->hx, e->y - off + d->hy);
			}
		}
		if (++e->t > 14)
			e->active = 0;
	}
}

// --- the stage game's HUD -------------------

// NBG2 cell text at a pixel position (the port's re-laid HUD).
static void TextAt(int font, int px, int py, const char *str)
{
	const sh_def_t *d = &sh_game_cell_def[18 + font];

	for (; *str; ++str, px += 8) {
		unsigned c = (unsigned) (unsigned char) *str;
		unsigned cell;

		if (c < 0x10)
			continue;
		cell = (sh_game_gkeep[d->off / 4 + (c - 0x10)] & 0x7FFF) / 2;
		if (cell < SH_GAME_CELLS)
			Blit(frame_cells + cell * 64, 8, 8, px, py);
	}
}

// The original's row 2 (y 16): P1 at col 1 and its digits at 4..9 (font 1),
// TOP at col 15 and its digits at 19..24 (font 0). The 34 px crop would put
// P1 off the left edge, so P1 moves to x = 2 (digits at 26); TOP keeps its
// place (120 - 34 = 86, digits at 118).
#define HUD_P1_X 2
#define HUD_TOP_X 86
#define HUD_ROW_Y 16
// The Timer's panel: cell definition 0x1E (24x4 cells) at cell (8, 25); the
// lamp definitions 0x1F..0x24 at cell (11, 27); the bar and its track at
// (88, 212) -- all in the original's pixels, shown from CROP_X.
#define BAR_X (88 - CROP_X)
#define BAR_Y 212

// HelpBox / BackBox: NBG2 cells, the labels 0x15 /
// 0x16 (4 cells) at cell (1, 26) / (1, 27) and the pips (0x18 filled,
// 0x17 empty, `max` = 3 of them) from cell 5. The 34 px crop puts cell 1
// off the left edge, so the port draws them at x = 2 with the pips 32 px
// right of the label, as the original spaces them.
#define HELP_X 2
#define HELP_Y 208
#define BACK_Y 216
#define help_count (game.help)
#define back_count (game.back)

static void HudBoxes(void)
{
	int i;

	for (i = 0; i < 4; ++i) {
		const sh_def_t *dh = &sh_game_cell_def[0x15], *db = &sh_game_cell_def[0x16];
		unsigned ch = (sh_game_gkeep[dh->off / 4 + i] & 0x7FFF) / 2;
		unsigned cb = (sh_game_gkeep[db->off / 4 + i] & 0x7FFF) / 2;

		if (ch < SH_GAME_CELLS)
			Blit(frame_cells + ch * 64, 8, 8, HELP_X + i * 8, HELP_Y);
		if (cb < SH_GAME_CELLS)
			Blit(frame_cells + cb * 64, 8, 8, HELP_X + i * 8, BACK_Y);
	}
	for (i = 0; i < 3; ++i) {
		unsigned ph = (sh_game_gkeep[sh_game_cell_def[i < help_count ? 0x18 : 0x17].off / 4] & 0x7FFF) / 2;
		unsigned pb = (sh_game_gkeep[sh_game_cell_def[i < back_count ? 0x18 : 0x17].off / 4] & 0x7FFF) / 2;

		if (ph < SH_GAME_CELLS)
			Blit(frame_cells + ph * 64, 8, 8, HELP_X + 32 + i * 8, HELP_Y);
		if (pb < SH_GAME_CELLS)
			Blit(frame_cells + pb * 64, 8, 8, HELP_X + 32 + i * 8, BACK_Y);
	}
}

// The HUD's cells shown now, and the clip reaching them: the HUD lives in
// rows 16..24 (the score row) and 200..232 (the panel and boxes); a
// tile's recompose in between need not visit its cells.
static int HudShown(void)
{
	if (!STAGE_MODE || !hud_on || (clear.hud_gone && !bonus_pal_on))      // NBG0/1/2 off from T0+141 of the clear
		return 0;
	return !(clip_y0 >= HUD_ROW_Y + 8 && clip_y1 <= 200);
}

// Beijing's frame, under the tiles: on the Saturn its line shows only
// beside an empty cell (BizHawk, the arcade's Beijing).
static void HudFrame(void)
{
	if (game.mode == 2 && HudShown())
		BjFrame();
}

// The rest, over the tiles (ComposeClip).
static void HudCells(void)
{
	char buf[7];

	if (!HudShown())
		return;
	// The bonus game shows the score row and the timer's cells without
	// the boxes; the totals bring the boxes back (BonusEnd_reg's NBG2
	// ramp, seen under BizHawk).
	CellRect(0x1E, 8, 25);                  // the TIME panel (Timer_reg)
	CellRect(0x1F, 11, 27);                 // the idle lamp (TimerLamp entry 0x1F)
	if (!bonus_pal_on || bonus_totals_on)
		HudBoxes();
	TextAt(1, HUD_P1_X, HUD_ROW_Y, "P1");
	sh_format6(score.shown < 0 ? 0 : score.shown, buf);
	TextAt(1, HUD_P1_X + 24, HUD_ROW_Y, buf);
	TextAt(0, HUD_TOP_X, HUD_ROW_Y, "TOP");
	sh_format6(top.shown < 0 ? top.value : top.shown, buf);
	TextAt(0, HUD_TOP_X + 32, HUD_ROW_Y, buf);
}


// --- The boards ----------------------------------------------------------------
//
// PauseBoard (sub_06033098 / task 0x060366B4), ResetBoard (sub_06036942 /
// 0x06036A14), ContinueBoard (sub_060330F0 / 0x06036CF8) and TryAgainBoard
// (0x06033116 / 0x06037136) share one body: the dark backdrop (nine lines
// of the monitor layer's blank cell: 128x72 at cell (12, 10) = px (96, 80),
// or 192x72 at cell (8, 10) for TryAgain), the plate (GARC 0xC 144x88, or
// 0xD 208x88) at (160, 116), the title at y - 20, two or three items, the
// selected one flashing through palette bank 9 (16 frames on, 16 off,
// restarting on a move). Frame 0 after the registration takes no input.
// The cursors slide off-screen in 15 frames while a parking board is up
// and back to where they were when the close restores them; TryAgain
// registers with the cursors already parked by ContinueBoard and saves
// nothing, and its close slides them to its record's +0x4C/+0x4E. EveEntry
// does not clear a record's work, and TryAgain's lands on the
// ContinueBoard just freed: the place it reads is ContinueBoard's saved
// one, the hand's place before the stop (BizHawk: (200.59, 148) before,
// a slide to (200, 148) after; bizhawk/tryagain_probe.lua).
enum { MENU_NONE, MENU_PAUSE, MENU_RESET, MENU_CONTINUE, MENU_TRYAGAIN };
static struct {
	uint8_t kind, up, wide, nitems;
	uint8_t pick_start;      // sub_06023BE6(2, 1): Start also picks
	uint8_t music_paused;
	int16_t sel;
	int16_t counter;
	int16_t countdown;       // ContinueBoard +0x54: 960 frames
	int16_t saved_x, saved_y;
	int8_t close_in;         // TryAgain: frames until the close after a pick (-1 none)
	const uint8_t *item_def;
	const int8_t *item_dy;
	uint8_t plate_def, title_def;
	uint8_t plate[208 * 88];
	uint8_t title[72 * 16];
	uint8_t item[3][112 * 8];        // RESUME (48x8), QUIT (32x8), ORIGINAL MODE (104x8); YES / NO (24x8); SAME / NEW PATTERN (112x8)
	uint8_t item_hi[3][112 * 8];     // the same through bank 9
	uint8_t digit[10][8 * 16];       // ContinueBoard's seconds, defs 0xE..0x17
} menu;
// The items' y from the plate's: sub_06037358 adds each item's dy to the
// request's y as the title left it (y0 - 20), so the pause board's 16,
// 13, 13 land at y0 - 4, 9, 22 and the two-item boards' 22, 16 at y0 + 2,
// 18 (measured on the original's continue board).
static const uint8_t pause_item_def[3] = { 7, 6, 4 };
static const int8_t pause_item_dy[3] = { -4, 9, 22 };
static const uint8_t yesno_item_def[2] = { 0xB, 3 };
static const uint8_t again_item_def[2] = { 9, 2 };
static const int8_t two_item_dy[2] = { 2, 18 };
#define PAUSE_X 160
#define PAUSE_Y0 116
#define BACKDROP_Y 80
#define BACKDROP_H 72

static int GarcHiIndex(int def)
{
	int k;

	for (k = 0; k < SH_GARC_HI_N; ++k)
		if (sh_garc_hi_id[k] == def)
			return k;
	return -1;
}

// sub_0603443A(0, 0) > 0: time left on the stage game's timer (the API
// returns 0 in the free mode).
static int MenuTimeLeft(void)
{
	return STAGE_MODE && sh_timer_op(&timer, 0, 0) > 0;
}

// The registration: the work, the art (unpacked on each open: the four
// boards share the buffers), sub_060373C8(rec, kind, park).
static void MenuOpen(int kind)
{
	int k, park = kind != MENU_TRYAGAIN;

	menu.kind = (uint8_t) kind;
	menu.up = 1;
	menu.sel = 0;
	menu.counter = -1;
	menu.close_in = -1;
	menu.wide = (uint8_t) (kind == MENU_TRYAGAIN);
	menu.music_paused = 0;
	switch (kind) {
	case MENU_PAUSE:
		menu.plate_def = 0xC; menu.title_def = 5;
		menu.item_def = pause_item_def; menu.item_dy = pause_item_dy; menu.nitems = 3;
		menu.pick_start = 0;
		break;
	case MENU_RESET:
		menu.plate_def = 0xC; menu.title_def = 8;
		menu.item_def = yesno_item_def; menu.item_dy = two_item_dy; menu.nitems = 2;
		menu.pick_start = 1;
		break;
	case MENU_CONTINUE:
		menu.plate_def = 0xC; menu.title_def = 0;
		menu.item_def = yesno_item_def; menu.item_dy = two_item_dy; menu.nitems = 2;
		menu.pick_start = 1;
		menu.countdown = 0x3C0;
		for (k = 0; k < 10; ++k)
			LP_LzUnpack(menu.digit[k], &sh_garc_lz[0xE + k]);
		break;
	default:
		menu.plate_def = 0xD; menu.title_def = 0xA;
		menu.item_def = again_item_def; menu.item_dy = two_item_dy; menu.nitems = 2;
		menu.pick_start = 1;
		break;
	}
	if (panel_lut_gen != pal_gen) {
		PanelLutBuild();
		panel_lut_gen = pal_gen;
	}
	LP_LzUnpack(menu.plate, &sh_garc_lz[menu.plate_def]);
	LP_LzUnpack(menu.title, &sh_garc_lz[menu.title_def]);
	for (k = 0; k < menu.nitems; ++k) {
		int hi = GarcHiIndex(menu.item_def[k]);

		LP_LzUnpack(menu.item[k], &sh_garc_lz[menu.item_def[k]]);
		if (hi >= 0)
			LP_LzUnpack(menu.item_hi[k], &sh_garc_hi_lz[hi]);
	}
	if (park) {
		// remember the cursor's position (or its slide target if it is
		// sliding), input off, slide off in 15
		menu.saved_x = (int16_t) (game.cursor.in.sliding ? (game.cursor.tx >> 16) : sh_cursor_px(&game.cursor));
		menu.saved_y = (int16_t) (game.cursor.in.sliding ? (game.cursor.ty >> 16) : sh_cursor_py(&game.cursor));
		sh_cursor_enable(&game.cursor, 0);
		sh_cursor_duration(&game.cursor, 15);
		sh_cursor_slide_off(&game.cursor);
	}
	// (TryAgain keeps ContinueBoard's saved place: see above.)
	if (kind == MENU_PAUSE) {
		// sub_06033098: the music paused (sub_060212AC(1)); SFX 2
		LP_SfxPlaySe(2);
#ifdef SH_HAVE_AUDIO
		if (LP_SoundUp()) {
			LPS_MusicPause(1);
			menu.music_paused = 1;
		}
#endif
	}
	ComposeAll();
}

// sub_06037514(rec, kind, restore): input on, slide back over 15 frames.
static void MenuClose(int restore)
{
	menu.up = 0;
	if (restore) {
		sh_cursor_enable(&game.cursor, 1);
		sh_cursor_duration(&game.cursor, -15);
		sh_cursor_slide_to(&game.cursor, menu.saved_x, menu.saved_y);
	}
#ifdef SH_HAVE_AUDIO
	if (menu.music_paused && LP_SoundUp())
		LPS_MusicPause(0);
#endif
	menu.music_paused = 0;
	ComposeAll();
}

// The task's frame; returns the board's result (0 while open).
static int MenuFrame(const sh_cursor_in_t *in)
{
	int old, result = 0;

	if (!menu.up)
		return 0;
	if (menu.close_in >= 0) {
		// TryAgain after its pick: drawn 4 more frames (WaitEveExec(4,
		// sub_0603730E)), then close(rec, 1, 1)
		if (menu.close_in-- == 0)
			MenuClose(1);
		return 0;
	}
	old = menu.sel;
	menu.counter = (int16_t) ((menu.counter + 1) & 0x7FFF);
	if (menu.kind == MENU_CONTINUE)
		menu.countdown--;
	if (menu.counter != 0) {
		if (in->pick == 0 || (menu.pick_start && in->start == 0)) {
			result = menu.sel + 1;
			switch (menu.kind) {
			case MENU_PAUSE:
				MenuClose(result != 2);         // QUIT leaves the cursors parked
				LP_SfxPlaySe(0xC);
				break;
			case MENU_RESET:
				MenuClose(1);
				LP_SfxPlaySe(0xC);
				break;
			case MENU_CONTINUE:
				// 0x06036D66: YES with time left (a no-moves stop) ->
				// TryAgain follows, the cursors stay parked, no sound;
				// YES after a time-out -> restored; NO -> parked (game over)
				if (result == 1 && MenuTimeLeft())
					MenuClose(0);
				else {
					MenuClose(result == 1);
					LP_SfxPlaySe(0xC);
				}
				break;
			default:
				menu.close_in = 4;
				LP_SfxPlaySe(0xC);
				break;
			}
			return result;
		}
		if (menu.kind == MENU_PAUSE ? (in->start == 0 || in->cancel == 0)
		    : menu.kind != MENU_CONTINUE && in->cancel == 0) {
			MenuClose(1);
			LP_SfxPlaySe(0xF);
			return -1;
		}
	}
	if (menu.kind == MENU_CONTINUE) {
		if (menu.countdown < 0) {
			MenuClose(0);                    // give up, the cursors parked
			return 2;
		}
		if (menu.countdown <= 600 && in->cancel == 0) {
			menu.countdown = (int16_t) (menu.countdown - 60);   // the cancel button skips a second
			LP_SfxPlaySe(9);
		} else if (menu.countdown % 60 == 59)
			LP_SfxPlaySe(9);                 // one tick a second
	}
	if (menu.kind == MENU_PAUSE) {
		if (in->up == 0 && menu.sel > 0)
			menu.sel--;
		if (in->down == 0 && menu.sel < 2)
			menu.sel++;
	} else {
		if (in->up == 0)
			menu.sel = 0;
		if (in->down == 0)
			menu.sel = 1;
	}
	if (menu.sel != old) {
		menu.counter = 0;
		LP_SfxPlaySe(6);
	}
	return 0;
}

// Drawn into the board image (bucket 0 over everything; the flash and the
// seconds recompose their rows).
static void MenuDraw(void)
{
	const sh_def_t *d;
	int k, r, bx0, bw, tx;

	if (!menu.up)
		return;
	// the backdrop: the monitor layer's blank cell at half ratio over
	// the composed image (PanelLutBuild)
	bx0 = (menu.wide ? 64 : 96) - CROP_X;
	bw = menu.wide ? 192 : 128;
	for (r = 0; r < BACKDROP_H; ++r) {
		int y = BACKDROP_Y + r;

		if (y >= clip_y0 && y < clip_y1) {
			int x0 = bx0, x1 = bx0 + bw, x;

			if (x0 < clip_x0) x0 = clip_x0;
			if (x1 > clip_x1) x1 = clip_x1;
			for (x = x0; x < x1; ++x)
				board_img[y * LP_FB_W + x] = panel_lut[board_img[y * LP_FB_W + x]];
		}
	}
	d = &sh_garc_def[menu.plate_def];
	Blit(menu.plate, d->w, d->h, PAUSE_X - CROP_X + d->hx, PAUSE_Y0 + d->hy);
	d = &sh_garc_def[menu.title_def];
	tx = menu.kind == MENU_CONTINUE ? 152 : PAUSE_X;    // CONTINUE sits left of its seconds
	Blit(menu.title, d->w, d->h, tx - CROP_X + d->hx, PAUSE_Y0 - 20 + d->hy);
	if (menu.kind == MENU_CONTINUE && menu.countdown >= 0) {
		int secs = menu.countdown / 60;

		d = &sh_garc_def[0xE];
		if (secs >= 10) {
			Blit(menu.digit[secs / 10], d->w, d->h, 195 - CROP_X + d->hx, PAUSE_Y0 - 20 + d->hy);
			Blit(menu.digit[secs % 10], d->w, d->h, 203 - CROP_X + d->hx, PAUSE_Y0 - 20 + d->hy);
		} else
			Blit(menu.digit[secs], d->w, d->h, 195 - CROP_X + d->hx, PAUSE_Y0 - 20 + d->hy);
	}
	for (k = 0; k < menu.nitems; ++k) {
		// the selected item flashes (16 frames lit, 16 not) -- except with
		// the XN-110, where it stays lit: under the pointer the flash looked
		// broken (a console request; the pad keeps the original's flash)
		int hi = menu.sel == k && ((menu.counter & 0x10) == 0 || LP_PadMouse()) &&
		         GarcHiIndex(menu.item_def[k]) >= 0;

		d = &sh_garc_def[menu.item_def[k]];
		Blit(hi ? menu.item_hi[k] : menu.item[k], d->w, d->h,
		     PAUSE_X - CROP_X + d->hx, PAUSE_Y0 + menu.item_dy[k] + d->hy);
	}
}

// The 4x4 ordered dither the colour-calc ramps dissolve through (the
// clear's HUD, the game over's plate).
static const uint8_t bayer4[16] = { 0, 8, 2, 10, 12, 4, 14, 6, 3, 11, 1, 9, 15, 7, 13, 5 };

// --- GameOver (sub_06033148: task 0x060376F0, eight GameOverSub 0x06037888) --
//
// sub_06033148: BGM 0x17, the picture tint to -31 over 300 frames
// (sub_06033B60(3, 300)), the monitor layer NBG3 filled with its font's
// glyph 3 two frames in (sub_0603318E -> sub_06027304(3, 0, 0x27, 0x1D):
// 40 x 30 cells of char 0xB83) and its colour-calc ratio ramped from 0x1F
// (transparent) to 0 (opaque) over 300 frames (AutoColMixSet(0x20, 300,
// 0x1F, 0)); 330 frames on, the next scene (sub_06033270: the ranking's
// name entry -- LP_NEXT_RANK once `done`).
// NBG3 sits above the tiles, the HUD and the cursor's layer and under the
// sprites of priority 7: the Message and the letters.
//
// The letters: eight GameOverSub records i = 0..7 (GARC definitions
// 0x06067428[i] = G A M E O V E R, 32x40, bank 11) at 3D positions x =
// 28i - 104 (i < 4) or 28i - 92, y = 0, z from 1.0, each waiting 10i
// frames; then per frame z += vz (3.53), vz -= 0.0197 to a floor of 0,
// and the 32x40 quad (-16, -20)..(15, 19) projected through sub_06024644
// / sub_06024874: screen = (160, 112) + corner * 320 / z (the SH-2 divider,
// 16.16), the quad collapsed to a point while its projected width exceeds
// 504 px. So each letter pops in some 16 times its size and shrinks to
// 1:1 with a decelerating zoom over 179 frames.
static const uint8_t over_letter_def[8] = { 26, 24, 27, 25, 28, 30, 25, 29 };
#define OVER_LETTER_W 32
#define OVER_LETTER_H 40
#define OVER_PIX(def) (menu.plate + ((def) - 24) * (OVER_LETTER_W * OVER_LETTER_H))
static struct {
	uint8_t active;
	uint8_t done;
	uint16_t t;               // frames since sub_06033148
	int32_t z[8], vz[8];      // +0x4C, +0x64 (16.16)
	int16_t x[8];             // +0x44
	int16_t level;            // the plate's dissolve level applied (0..32)
} over;

// The plate's pixel: black. Under BizHawk (bizhawk/gameover_probe.lua)
// every layer below the letters fades linearly to black over the 300
// frames -- a tile face (217, 210, 142) reads (145, 140, 95) at frame 100
// -- so whatever NBG3 shows for glyph 3 here, it is black; palette entry
// 0 is the port's black.
static uint8_t OverPlatePixel(int x, int y)
{
	(void) x;
	(void) y;
	return 0;
}

static void OverStart(void)
{
	int8_t from[3], to[3] = { -31, -31, -31 };
	int i;

	if (over.active)
		return;
	over.active = 1;
	over.done = 0;
	over.t = 0;
	over.level = 0;
	for (i = 0; i < 8; ++i) {
		over.z[i] = 1 << 16;
		over.vz[i] = 0x00038883;
		over.x[i] = (int16_t) (i < 4 ? 28 * i - 104 : 28 * i - 92);
	}
	// the letters' art into the boards' buffers (no board opens again)
	for (i = 24; i <= 30; ++i)
		LP_LzUnpack(OVER_PIX(i), &sh_garc_lz[i]);
	for (i = 0; i < 3; ++i)
		from[i] = (int8_t) tint_off[i];
	LP_ColRampStart(&ramp, 300, -1, -1, from, to);
}

// The plate's dither cells with values in [from, to) join the board image
// and the framebuffer (the colour-calc ratio's linear blend as an ordered
// dissolve).
static void OverDissolve(int from, int to)
{
	int dy, dx, y, x, any = 0;
	uint8_t *fb = LP_Fb();

	for (dy = 0; dy < 4; ++dy)
		for (dx = 0; dx < 4; ++dx) {
			int v = bayer4[dy * 4 + dx] * 2;

			if (v < from || v >= to)
				continue;
			any = 1;
			for (y = dy; y < LP_FB_H; y += 4) {
				uint8_t *img = board_img + y * LP_FB_W;
				uint8_t *dst = fb + y * LP_FB_W;

				for (x = dx; x < LP_FB_W; x += 4)
					img[x] = dst[x] = OverPlatePixel(x, y);
			}
		}
	if (any)
		LP_FbTouch(0, 0, LP_FB_W, LP_FB_H);
}

// The same, over the clip, for a recomposition while the plate is up.
static void OverPlate(void)
{
	int y, x;

	if (!over.active || over.level <= 0)
		return;
	for (y = clip_y0; y < clip_y1; ++y) {
		uint8_t *img = board_img + y * LP_FB_W;

		for (x = clip_x0; x < clip_x1; ++x)
			if (bayer4[(y & 3) * 4 + (x & 3)] * 2 < over.level)
				img[x] = OverPlatePixel(x, y);
	}
}

// The plate over a sprite drawn beneath it this frame (the timer's bar).
static void OverMask(int x0, int y0, int w, int h)
{
	int y, x;
	uint8_t *fb = LP_Fb();

	if (!over.active || over.level <= 0)
		return;
	for (y = y0; y < y0 + h; ++y)
		for (x = x0; x < x0 + w; ++x)
			if (bayer4[(y & 3) * 4 + (x & 3)] * 2 < over.level)
				fb[y * LP_FB_W + x] = OverPlatePixel(x, y);
}

static void OverFrame(void)
{
	int i, level;

	if (!over.active || over.done)
		return;
	over.t++;
	if (over.t >= 330) {
		over.done = 1;         // sub_06033270 would load the next scene
		return;
	}
	// AutoColMixSet(0x20, 300, 0x1F, 0): the ratio a frame, as the HUD's
	// dissolve maps it (the clear's ramps)
	level = over.t >= 300 ? 32 : over.t * 31 / 300 + 1;
	if (level != over.level) {
		OverDissolve(over.level, level);
		over.level = (int16_t) level;
	}
	for (i = 0; i < 8; ++i) {
		if (over.t <= 10 * i)
			continue;
		over.z[i] += over.vz[i];
		over.vz[i] -= 1290;
		if (over.vz[i] < 0)
			over.vz[i] = 0;
	}
}

// A letter's 32x40 texture over the quad (X0, Y0)..(X1, Y1) inclusive,
// nearest sampled (VDP1's distorted sprite), transparent 0 skipped.
static void OverLetter(const uint8_t *src, int X0, int Y0, int X1, int Y1)
{
	int W = X1 - X0 + 1, H = Y1 - Y0 + 1;
	int ex[OVER_LETTER_W + 1], s, dy, sy = 0, acc = 0;
	int cx0, cy0, cx1, cy1;
	uint8_t *fb = LP_Fb();

	if (W <= 0 || H <= 0)
		return;
	for (s = 0; s <= OVER_LETTER_W; ++s)
		ex[s] = X0 + ((s * W) >> 5);
	cx0 = X0 < 0 ? 0 : X0;
	cx1 = X1 >= LP_FB_W ? LP_FB_W - 1 : X1;
	cy0 = Y0 < 0 ? 0 : Y0;
	cy1 = Y1 >= LP_FB_H ? LP_FB_H - 1 : Y1;
	if (cx0 > cx1 || cy0 > cy1)
		return;
	for (dy = Y0; dy < cy0; ++dy) {
		acc += OVER_LETTER_H;
		while (acc >= H) {
			acc -= H;
			++sy;
		}
	}
	for (dy = cy0; dy <= cy1; ++dy) {
		const uint8_t *row = src + sy * OVER_LETTER_W;
		uint8_t *dst = fb + dy * LP_FB_W;

		for (s = 0; s < OVER_LETTER_W; ++s) {
			uint8_t v = row[s];
			int a, b, e = s;

			if (!v)
				continue;
			// the source pixels of one colour in a row as one run, filled
			// by memset (word stores): the byte loop, from the cartridge's
			// ROM, made the letters 62 ms a frame on the console
			// (2026-11-15 profile)
			while (e + 1 < OVER_LETTER_W && row[e + 1] == v)
				++e;
			a = ex[s];
			b = ex[e + 1];
			s = e;
			if (a < cx0)
				a = cx0;
			if (b > cx1 + 1)
				b = cx1 + 1;
			if (b > a)
				memset(dst + a, v, (size_t) (b - a));
		}
		acc += OVER_LETTER_H;
		while (acc >= H) {
			acc -= H;
			++sy;
		}
	}
	LP_FbTouch(cx0, cy0, cx1 - cx0 + 1, cy1 - cy0 + 1);
}

static void OverDraw(void)
{
	int i;

	if (!over.active)
		return;
	for (i = 0; i < 8; ++i) {
		uint32_t k;
		int X0, X1, Y0, Y1;

		if (over.t <= 10 * i)
			continue;
		// 320.0 / z as 16.16 (z >= 1.0)
		k = ((160u << 24) / (uint32_t) (over.z[i] >> 8)) << 1;
		X0 = 160 + (int) (((int64_t) (over.x[i] - 16) * (int32_t) k) >> 16);
		X1 = 160 + (int) (((int64_t) (over.x[i] + 15) * (int32_t) k) >> 16);
		Y0 = 112 + (int) (((int64_t) (-20) * (int32_t) k) >> 16);
		Y1 = 112 + (int) (((int64_t) 19 * (int32_t) k) >> 16);
		if (X1 - X0 > 504)
			continue;              // sub_06024644: collapsed to a point
		OverLetter(OVER_PIX(over_letter_def[i]), X0 - CROP_X, Y0, X1 - CROP_X, Y1);
	}
}

// StageBoard, GameMain frames 3..140: the glyphs
// spread over 160 px from x = 0x50, the plate at (0xA0, 0x6F), STAGE and
// the stage number at y = 0x90; bucket 0 (top), drawn into the framebuffer
// each frame while the fades run beneath.
static void StageBoardInit(void)
{
	int n = 0, i;

	while (n < 5 && sh_stage_words[stage][n])
		++n;
	for (i = 0; i < n; ++i)
		LP_LzUnpack(board_glyph[i], &sh_garc_lz[sh_stage_words[stage][i]]);
	LP_LzUnpack(board_plate, &sh_garc_lz[0x2D]);
	LP_LzUnpack(board_word, &sh_garc_lz[0x40]);
	LP_LzUnpack(board_digit[0], &sh_garc_lz[0x35 + ((stage + 1) / 10) % 10]);
	LP_LzUnpack(board_digit[1], &sh_garc_lz[0x35 + (stage + 1) % 10]);
	// the rows from the plate's top (or a glyph's) to STAGE's bottom
	board_y0 = (int16_t) (0x6F + sh_garc_def[0x2D].hy);
	for (i = 0; i < n; ++i)
		if (0x70 + sh_garc_def[sh_stage_words[stage][i]].hy < board_y0)
			board_y0 = (int16_t) (0x70 + sh_garc_def[sh_stage_words[stage][i]].hy);
	board_y1 = (int16_t) (0x90 + sh_garc_def[0x40].hy + sh_garc_def[0x40].h);
	if (board_y0 < 0)
		board_y0 = 0;
	if (board_y1 > LP_FB_H)
		board_y1 = LP_FB_H;
	board_ratio = 0;
}

// The board's fade (the stage game's AutoColMixSet(0x8000, 0x1E, -1, 0x1F)
// at GameMain frame 0x6E: sprite colour-calc group 7, the board's CMDCOLR
// 0x0E00, from opaque to transparent over the 30 frames before it kills
// itself; SPCTL's SPCCCS 2 / SPCCN 0 blends every sprite pixel) as the
// HUD's dissolve: a dither cell is gone once its value * 2 < the ratio, and
// the photograph -- all that lies beneath before the HUD and the deal --
// shows through. Only the phases crossing this frame are visited.
static void StageBoardDissolve(int from, int to)
{
	int dy, dx, y, x, any = 0;
	uint8_t *fb = LP_Fb();

	for (dy = 0; dy < 4; ++dy)
		for (dx = 0; dx < 4; ++dx) {
			int v = bayer4[dy * 4 + dx] * 2;

			if (v < from || v >= to)
				continue;
			any = 1;
			for (y = board_y0 + ((dy - board_y0) & 3); y < board_y1; y += 4) {
				uint8_t *img = board_img + y * LP_FB_W;
				uint8_t *dst = fb + y * LP_FB_W;
				const uint8_t *under = pic + y * SH_ST_W + CROP_X;

				for (x = dx; x < LP_FB_W; x += 4)
					if (img[x] != under[x])
						img[x] = dst[x] = under[x];
			}
		}
	if (any)
		LP_FbTouch(0, board_y0, LP_FB_W, board_y1 - board_y0);
}

// The same over the clip, for a recomposition while the board fades.
static void StageBoardMask(void)
{
	int y, x, y0 = clip_y0 > board_y0 ? clip_y0 : board_y0;
	int y1 = clip_y1 < board_y1 ? clip_y1 : board_y1;

	if (!stage_board_on || board_ratio <= 0)
		return;
	for (y = y0; y < y1; ++y) {
		uint8_t *img = board_img + y * LP_FB_W;
		const uint8_t *under = pic + y * SH_ST_W + CROP_X;

		for (x = clip_x0; x < clip_x1; ++x)
			if (bayer4[(y & 3) * 4 + (x & 3)] * 2 < board_ratio)
				img[x] = under[x];
	}
}

// The board is static while it is up, so it is part of the board image
// (composed in, recomposed away at frame 140) rather than blitted every
// frame: 20,000 pixels a frame was 38 ms on the SH-1.
#define BlitFb Blit

static void StageBoardFrame(void)
{
	int n = 0, i, slot, x, big;
	const sh_def_t *d;

	if (!stage_board_on)
		return;
	while (n < 5 && sh_stage_words[stage][n])
		++n;
	// Bucket 0 is drawn last in first out: STAGE and the digits first (they
	// lie under the plate where they overlap), then the plate, then the words.
	big = stage + 1 >= 10;
	d = &sh_garc_def[0x40];
	BlitFb(board_word, d->w, d->h, 0x98 - 4 * big - CROP_X + d->hx, 0x90 + d->hy);
	x = 0x98 - 4 * big + 0x20;
	d = &sh_garc_def[0x35];
	if (big) {
		BlitFb(board_digit[0], d->w, d->h, x - CROP_X + d->hx, 0x90 + d->hy);
		x += 8;
	}
	BlitFb(board_digit[1], d->w, d->h, x - CROP_X + d->hx, 0x90 + d->hy);
	d = &sh_garc_def[0x2D];
	BlitFb(board_plate, d->w, d->h, 0xA0 - CROP_X + d->hx, 0x6F + d->hy);
	if (n) {
		slot = 160 / n;
		x = 0x50 + slot / 2;
		for (i = 0; i < n; ++i) {
			d = &sh_garc_def[sh_stage_words[stage][i]];
			BlitFb(board_glyph[i], d->w, d->h, x - CROP_X + d->hx, 0x70 + d->hy);
			x += slot;
		}
	}
}

// The port's PAUSE button for the XN-110, which has no Start (a console
// request, 2026-11-16): the pause board's own title (GARC definition 5,
// 40 x 16) at the lower right while a mouse is present in the stage
// game, where the hand reaches (its clamp keeps it above row 0xDB); a
// click with the hand on it is Start. The right button with nothing
// selected does the same (BoardPointer).
// It sits in a button of its own: a near-black face (the boards'
// backdrop colour) inside a one-pixel gold bevel, light on the top and
// left, dark on the bottom and right, 3 px around the word (a console
// request: the bare word looked printed at random).
#define PB_X 212
#define PB_Y 206
#define PB_PAD 3
#define PB_BX (PB_X - PB_PAD)
#define PB_BY (PB_Y - PB_PAD)
#define PB_BW (40 + 2 * PB_PAD)
#define PB_BH (16 + 2 * PB_PAD)
static uint8_t pause_pix[40 * 16];
static uint8_t pb_light, pb_dark;   // the bevel's entries, nearest gold in the fixed colours
static uint8_t pb_ink0, pb_ink1 = 16;   // the word's first and past-last inked rows in its art

static void PauseButtonCompose(void)
{
	int x, y;

	if (!STAGE_MODE || !hud_on || !LP_PadMouse() || clear.active)   // the bonus game follows a clear
		return;
	for (y = PB_BY; y < PB_BY + PB_BH; ++y) {
		if (y < clip_y0 || y >= clip_y1)
			continue;
		for (x = PB_BX; x < PB_BX + PB_BW; ++x) {
			uint8_t c = mask_colour;

			if (x < clip_x0 || x >= clip_x1)
				continue;
			if (y == PB_BY || x == PB_BX)
				c = pb_light;
			else if (y == PB_BY + PB_BH - 1 || x == PB_BX + PB_BW - 1)
				c = pb_dark;
			board_img[y * LP_FB_W + x] = c;
		}
	}
	// the word's inked rows centred in the button (the art's 16 rows are
	// not: the letters sat high)
	Blit(pause_pix + pb_ink0 * 40, 40, pb_ink1 - pb_ink0,
	     PB_X, PB_BY + (PB_BH - (pb_ink1 - pb_ink0)) / 2);
}

// The timer's bar: the track (TimerMask: character 65, an 8x8 cell,
// stretched to 145x4 with CMDCOLR 0x2210 -- CRAM entry 0x21F, near black)
// and the bar (Timer: GARC definition 31 stretched to (w+1) x 3). Nearest
// sampling stands in for VDP1's distorted-sprite walk. Composed into the
// board image within the clip and recomposed when the bar changes, about
// once a second: drawn into the frame every frame it cost 4 ms or more on
// the console (2026-11-15). The SH-1 divides in software (hundreds of
// cycles), so the source cells are stepped with accumulators, not 8c / w.
static void HudBarCompose(void)
{
	int r, c, w, sx, ex;
	static const uint8_t rows[3] = { 0, 2, 5 };   // 8r / 3

	if (!STAGE_MODE || !hud_on || timer.frozen)
		return;
	for (r = BAR_Y; r < BAR_Y + 4; ++r) {
		if (r < clip_y0 || r >= clip_y1)
			continue;
		for (c = BAR_X; c < BAR_X + 145; ++c)
			if (c >= clip_x0 && c < clip_x1)
				board_img[r * LP_FB_W + c] = mask_colour;
	}
	if (timer.bar_w < 0 || !timer.bar_on)
		return;
	w = timer.bar_w + 1;
	for (r = 0; r < 3; ++r) {
		const uint8_t *src = garc_bar + rows[r] * 8;
		uint8_t *dst = board_img + (BAR_Y + r) * LP_FB_W + BAR_X;

		if (BAR_Y + r < clip_y0 || BAR_Y + r >= clip_y1)
			continue;
		for (c = 0, sx = 0, ex = 0; c < w; ++c) {
			if (src[sx] && BAR_X + c >= clip_x0 && BAR_X + c < clip_x1)
				dst[c] = src[sx];
			ex += 8;
			while (ex >= w) {
				ex -= w;
				++sx;
			}
		}
	}
}

// ScoreEffect (task 0x06038200): the value sprite rising a quarter pixel
// a frame for 60 frames from the tile's draw point.
static void ScoreFxStartValue(int v, int x, int y, int a, int b)
{
	int i;

	for (i = 0; i < SCOREFX_MAX; ++i)
		if (!scorefx[i].active) {
			// the multipliers (mul1, mul2 >= 2): sprites 0x5E.. = "x2".."x9"
			scorefx[i].mul1 = (uint8_t) (a >= 2 && a <= 9 ? 18 + a - 2 : 0);
			scorefx[i].mul2 = (uint8_t) (b >= 2 && b <= 9 ? 18 + b - 2 : 0);
			scorefx[i].active = 1;
			// definition points/10 + 0x2E (10..90) or points/100 + 0x37
			// (100..900), less 0x2E for this table
			scorefx[i].def = (uint8_t) (v >= 100 ? v / 100 + 9 - 1 : v / 10 - 1);
			scorefx[i].frames = 0;
			scorefx[i].x = x << 16;
			scorefx[i].y = y << 16;
			return;
		}
}

static void ScoreFxStart(int points, int x, int y)
{
	ScoreFxStartValue(points * 100, x, y, 0, 0);
}

static void ScoreFxBlit(const sh_def_t *d, int sx, int sy)
{
	uint8_t *fb = LP_Fb();
	int r, c;

	for (r = 0; r < d->h; ++r) {
		if (sy + r < 0 || sy + r >= LP_FB_H)
			continue;
		for (c = 0; c < d->w; ++c) {
			uint8_t v = scorefx_pix[d->off + r * d->w + c];

			if (v && sx + c >= 0 && sx + c < LP_FB_W)
				fb[(sy + r) * LP_FB_W + sx + c] = v;
		}
	}
	LP_FbTouch(sx, sy, d->w, d->h);
}

static void ScoreFxFrame(void)
{
	int i;

	for (i = 0; i < SCOREFX_MAX; ++i) {
		lp_scorefx_t *e = &scorefx[i];
		const sh_def_t *d;
		int sx, sy;

		if (!e->active)
			continue;
		e->frames++;
		e->y -= 0x4000;
		d = &sh_scorefx_def[e->def];
		sx = (e->x >> 16) - CROP_X;
		sy = (e->y >> 16);
		ScoreFxBlit(d, sx + d->hx, sy + d->hy);
		// the multipliers 9 px on (12 past a hundreds value), then 9 more
		if (e->mul1) {
			sx += e->def >= 9 ? 12 : 9;
			d = &sh_scorefx_def[e->mul1];
			ScoreFxBlit(d, sx + d->hx, sy + d->hy);
		}
		if (e->mul2) {
			sx += 9;
			d = &sh_scorefx_def[e->mul2];
			ScoreFxBlit(d, sx + d->hx, sy + d->hy);
		}
		if (e->frames == 60)
			e->active = 0;
	}
}

// --- Message ---------------------------------------------------

// sub_06033F56(msg, mode): sprite 0x42 + msg at (160, y), y = 226 in the
// stage game and 220 in the free mode, shown 48 of every 64 frames for
// 64 * mode frames (-1: until replaced), bucket 6; hidden once the stage
// is cleared or the game over (GameMain +0x66 / +0x67).
static struct {
	int16_t msg;        // +0x44, -1 none
	int16_t counter;    // +0x46
	int16_t time;       // +0x48, 64-frame units
	uint8_t hidden;     // GameMain +0x66 / +0x67
} message = { -1, 0, 0, 0 };

static void MessageSet(int msg, int mode)
{
	message.msg = (int16_t) msg;
	message.counter = 0;
	message.time = (int16_t) mode;
}

// The message is composed into the board image (bucket 6: over the
// tiles, under the menu) and recomposed only when what shows changes:
// the id, the 48-of-64 blink, the clear's hide -- a frame with it up costs
// nothing (2026-09-13: drawing it every frame slowed the console's frame).
static int MessageVisible(void)
{
	if (message.hidden || message.msg < 0 || over.active)
		return 0;
	return (message.counter & 0x30) != 0x30;
}

static void MessageCompose(void)
{
	const sh_def_t *d;

	if (!MessageVisible())
		return;
	d = &sh_msg_def[message.msg];
	Blit(msg_pix + d->off, d->w, d->h, 160 - CROP_X + d->hx, (STAGE_MODE ? 226 : 220) + d->hy);
}

static void MessageFrame(void)
{
	static int8_t shown_vis = -1;
	static int16_t shown_msg = -1;
	int vis;

	// 0x06033EB0: the counter runs only while the clear (+0x66) or the
	// game over (+0x67) leave it drawn
	if (!(message.hidden || message.msg < 0 || over.active)) {
		if (message.time != -1 && (message.counter & 0x3F) == 0) {
			if (--message.time < 0) {
				message.msg = -1;
				message.time = 0;
			}
		}
	}
	vis = MessageVisible();
	if (vis != shown_vis || (vis && message.msg != shown_msg)) {
		shown_vis = (int8_t) vis;
		shown_msg = message.msg;
		// the widest message is 136 x 16 at (160 + hx, y + hy)
		ComposeRect(160 - CROP_X - 72, (STAGE_MODE ? 226 : 220) - 12, 144, 24);
	}
	if (!(message.hidden || message.msg < 0 || over.active))
		message.counter = (int16_t) ((message.counter + 1) & 0x7FFF);
}

// --- the stage clear --------------------------------------------

// sub_06032F6A (T0+91): the cursors parked (20-frame slide, input off),
// the tint ramp (started by the core's event), the HUD's colour-calc
// ramps to transparent over 50 frames, the timer stopped, the message
// off. The ramps are a dither dissolve here.
static void ClearStart(void)
{
	memset(&clear, 0, sizeof clear);
	clear.active = 1;
	LP_LzUnpack(clear.banner, &sh_game_banner_lz[pic_index]);
	LP_LzUnpack(clear.strip, &sh_garc_lz[0x42]);
	LP_LzUnpack(clear.stamp, &sh_garc_lz[0x22]);
	sh_cursor_enable(&game.cursor, 0);
	sh_cursor_duration(&game.cursor, 20);
	sh_cursor_slide_off(&game.cursor);
	MessageSet(-1, 0);
}

// 4x4 ordered dither: the pixel survives a ratio r (0..31) when its cell
// value * 2 >= r.

// The dissolve is monotonic, so the pixels a frame newly uncovers (the
// dither cells whose value crosses the ratio this frame) are written into
// the board image for good, and the frame only visits those cells.
// Only the dither phases crossing this frame are visited (one phase is a
// sixteenth of the cells: a whole-band scan cost 35 ms on the SH-1).
static void HudDissolveRows(int y0, int y1, int from, int to)
{
	int dy, dx, y, x;
	uint8_t *fb = LP_Fb();
	int any = 0;

	for (dy = 0; dy < 4; ++dy)
		for (dx = 0; dx < 4; ++dx) {
			int v = bayer4[dy * 4 + dx] * 2;

			if (v < from || v >= to)
				continue;
			any = 1;
			for (y = y0 + ((dy - y0) & 3); y < y1; y += 4) {
				uint8_t *img = board_img + y * LP_FB_W;
				uint8_t *dst = fb + y * LP_FB_W;
				const uint8_t *under = pic + y * SH_ST_W + CROP_X;

				for (x = dx; x < LP_FB_W; x += 4)
					if (img[x] != under[x])
						img[x] = dst[x] = under[x];
			}
		}
	if (any)
		LP_FbTouch(0, y0, LP_FB_W, y1 - y0);
}

static void HudDissolve(int ratio, int prev_ratio)
{
	HudDissolveRows(HUD_ROW_Y, HUD_ROW_Y + 8, prev_ratio, ratio);
	HudDissolveRows(200, LP_FB_H, prev_ratio, ratio);
}

// Scroll_reg (S = t CLEAR_S): the banner from x 320.5 at y 24, 20 frames of
// -2.75 px, the wipe from y 30.5 to 152.5 a pixel a frame, then the
// stamps. Stamp_reg: from (256.5, 120.5) shrinking from 500x254 over 10
// frames to (60.5, 208.5) at 104x32, then the 24-frame bounce.
static void ScrollStart(void)
{
	clear.scroll_state = 0;
	clear.wipe_on = 1;
	clear.banner_x = (320 << 16) + 0x8000;
	clear.wipe_y = (30 << 16) + 0x8000;
}

static void StampStart(void)
{
	clear.stamp_state = 1;
	clear.stamp_frames = 10;
	clear.sx = (256 << 16) + 0x8000;
	clear.sy = (120 << 16) + 0x8000;
	clear.ax = (-250 << 16) + 0x8000;
	clear.ay = (-127 << 16) + 0x8000;
	clear.cx = (250 << 16) + 0x8000;
	clear.cy = (127 << 16) + 0x8000;
}

// sub_06033270: both colour offsets to -31 over 0x28 frames, the sound
// fade; then the map (LP_NEXT_MAP once the fades end).
static void ExitStart(void)
{
	static const int8_t black[3] = { -31, -31, -31 };
	int8_t from_a[3], from_b[3];
	int k;

	for (k = 0; k < 3; ++k) {
		from_a[k] = (int8_t) off_a[k];
		from_b[k] = (int8_t) off_b[k];
	}
	LP_ColRampStart(&fade_a, 0x28, -1, -1, from_a, black);
	LP_ColRampStart(&fade_b, 0x28, -1, -1, from_b, black);
	clear.exit_on = 1;
#ifdef SH_HAVE_AUDIO
	if (LP_SoundUp())
		LPS_MusicFadeOut(0x28 * 1000 / 60);
#endif
}

static void ClearFrame(const sh_cursor_in_t *in)
{
	const sh_def_t *sd = &sh_garc_def[0x22];

	if (!clear.active)
		return;
	clear.t++;
	if (clear.t == CLEAR_HUD_OFF) {
		// sub_060331CC: +0x66 -- Timer and TimerMask frozen, NBG0/1/2 off.
		clear.hud_gone = 1;
		timer.frozen = 1;
		ComposeAll();
	}
	if (clear.t == CLEAR_S) {
		if (bonus_stage)
			BonusStart();          // sub_06033202's bonus branch: BonusGame_reg
		else
			ScrollStart();
	}
	if (bonus_stage) {
		BonusFrame(in);
		return;
	}
	if (clear.t >= CLEAR_S && clear.scroll_state == 0) {
		// state 0: 20 frames of slide, S..S+19 (the step lands before the
		// draw; Scroll runs in its registration frame), the 20th ending it
		// at x 265.5; the wipe's first step is S+20, its last S+141
		// (BizHawk: the stamp's WaitExecs registered 141 frames after S).
		clear.banner_x += ((265 - 320) << 16) / 20;
		if (clear.t - CLEAR_S >= 19) {
			// the wipe: the rows above the mask, drawn per frame so far,
			// join the board image where the wipe adds to them
			int bx = (clear.banner_x >> 16) + BANNER_DX - CROP_X;

			clear.scroll_state = 1;
			ComposeRect(bx, 24, SH_BANNER_W, (clear.wipe_y >> 16) + 5 - 24);
		}
	} else if (clear.scroll_state == 1) {
		int bx = (clear.banner_x >> 16) + BANNER_DX - CROP_X;

		clear.wipe_y += 1 << 16;
		// the row the mask just uncovered joins the board image
		ComposeRect(bx, (clear.wipe_y >> 16) + 4, SH_BANNER_W, 2);
		if (clear.wipe_y == (152 << 16) + 0x8000) {
			clear.scroll_state = 2;
			clear.wipe_on = 0;
			ComposeRect(bx, 24, SH_BANNER_W, SH_BANNER_H);
		}
	}
	// The real stamp registers 44 frames after the wipe ends (S+141+44):
	// its WaitExec(0x2C) record lands after the registrant in the arena
	// walk, so it fires n frames on, and the Stamp task runs its first
	// flight step in that frame (both seen under BizHawk).
	if (clear.scroll_state == 2 && clear.stamp_state == 0 && clear.t == CLEAR_S + 141 + 44)
		StampStart();
	if (clear.stamp_state == 1) {
		clear.stamp_frames--;
		clear.sx += ((60 - 256) << 16) / 10;
		clear.sy += ((208 - 120) << 16) / 10;
		// the corners step from the 500x254 quad to the definition's own
		clear.ax += ((sd->hx << 16) - ((-250 << 16) + 0x8000)) / 10;
		clear.ay += ((sd->hy << 16) - ((-127 << 16) + 0x8000)) / 10;
		clear.cx += (((sd->hx + sd->w - 1) << 16) - ((250 << 16) + 0x8000)) / 10;
		clear.cy += (((sd->hy + sd->h - 1) << 16) - ((127 << 16) + 0x8000)) / 10;
		if (clear.stamp_frames == 0) {
			int x = (clear.sx >> 16) + STAMP_DX - CROP_X, y = clear.sy >> 16;

			clear.stamp_state = 2;
			clear.bounce_angle = 0;
			clear.bounce_amp = 4 << 16;
			clear.bounce_last = 0;
			LP_SfxPlaySe(0x3D);
			// landed: into the board image (it bounces with the picture)
			ComposeRect(x + (clear.ax >> 16), y + (clear.ay >> 16), 104, 32);
		}
	} else if (clear.stamp_state == 2) {
		int32_t r;

		if (clear.bounce_amp == 0) {
			clear.stamp_state = 3;
			LP_FbDisplayShift(0);
		} else {
			clear.bounce_angle += 4 << 16;
			clear.bounce_amp -= 0x2000;
			if (clear.bounce_amp < 0)
				clear.bounce_amp = 0;
			// sub_06010CA4's angle is 16.16 with 256.0 a turn: as a raw
			// integer that is exactly the 0x1000000-turn unit of the table.
			r = sh_trig_sin((uint32_t) clear.bounce_angle) * (clear.bounce_amp >> 16);
			// RBG0 scrolls by the previous frame's r: the picture moves up
			// (the display starts r rows later; the bitmap scroll register).
			LP_FbDisplayShift(clear.bounce_last >> 16);
			clear.bounce_last = r;
			// the stamp's own y (208.99 - r) moves with the picture here:
			// composed in, it shares the display shift
		}
	}
	// WaitExec(360, sub_06033270), registered at S: its record lands
	// before the registrant in the arena walk (BizHawk: the counter still
	// 360 at the end of S), so it fires at S+361
	if (clear.t == CLEAR_S + 361)
		ExitStart();
}

// A nearest-sampled scaled blit of the stamp to the corners' rectangle,
// stepping the source with accumulators (no divisions); big frames are
// drawn in 2x2 blocks to fit the frame.
static void StampBlit(int x0, int y0, int x1, int y1)
{
	int w = x1 - x0 + 1, h = y1 - y0 + 1;
	int block = (w > 208) ? 2 : 1;
	int sy = 0, ey = 0, r, c;
	uint8_t *fb = LP_Fb();

	if (w <= 0 || h <= 0)
		return;
	for (r = 0; r < h; r += block) {
		const uint8_t *src = clear.stamp + sy * 104;
		int sx = 0, ex = 0;
		int y = y0 + r;

		if (y >= 0 && y < LP_FB_H) {
			for (c = 0; c < w; c += block) {
				uint8_t v = src[sx];
				int x = x0 + c;

				if (v && x >= 0 && x < LP_FB_W) {
					fb[y * LP_FB_W + x] = v;
					if (block == 2) {
						if (x + 1 < LP_FB_W)
							fb[y * LP_FB_W + x + 1] = v;
						if (y + 1 < LP_FB_H) {
							fb[(y + 1) * LP_FB_W + x] = v;
							if (x + 1 < LP_FB_W)
								fb[(y + 1) * LP_FB_W + x + 1] = v;
						}
					}
				}
				ex += 104 * block;
				while (ex >= w) {
					ex -= w;
					++sx;
				}
				if (sx > 103)
					sx = 103;
			}
		}
		ey += 32 * block;
		while (ey >= h) {
			ey -= h;
			++sy;
		}
		if (sy > 31)
			sy = 31;
	}
	LP_FbTouch(x0, y0, w, h);
}

#ifdef LP_DEBUG_FRAME
uint32_t dbg_ms_dissolve, dbg_ms_rest;
#endif
// The banner's revealed rows and the landed stamp are static: part of
// the board image (composed within the clip), not redrawn each frame.
static void ClearCompose(void)
{
	int bx, rows;

	if (!clear.active || clear.t < CLEAR_S)
		return;
	if (clear.scroll_state >= 1) {
		bx = (clear.banner_x >> 16) + BANNER_DX - CROP_X;
		rows = clear.wipe_on ? (clear.wipe_y >> 16) + 5 - 24 : SH_BANNER_H;
		if (rows > SH_BANNER_H)
			rows = SH_BANNER_H;
		if (rows > 0)
			Blit(clear.banner, SH_BANNER_W, rows, bx, 24);
	}
	if (clear.stamp_state >= 2) {
		const sh_def_t *d = &sh_garc_def[0x22];
		int x = (clear.sx >> 16) + STAMP_DX - CROP_X, y = clear.sy >> 16;

		Blit(clear.stamp, d->w, d->h, x + (clear.ax >> 16), y + (clear.ay >> 16));
	}
}

static void ClearDraw(void)
{
	int bx, by, rows, r, c;
	uint8_t *fb = LP_Fb();
#ifdef LP_DEBUG_FRAME
	uint32_t t0 = LP_ClockMS(), t1;
#endif

	if (!clear.active)
		return;
	// T0+91..141: the HUD's colour-calc groups ramp to transparent.
	if (clear.t <= 50)
		HudDissolve(clear.t * 31 / 50 + 1, (clear.t - 1) * 31 / 50 + 1);
#ifdef LP_DEBUG_FRAME
	t1 = LP_ClockMS();
	dbg_ms_dissolve = t1 - t0;
#endif
	if (clear.t >= CLEAR_S && clear.scroll_state == 0) {
		// sliding in: the top rows above the mask, into the framebuffer
		bx = (clear.banner_x >> 16) + BANNER_DX - CROP_X;
		by = 24;
		rows = (clear.wipe_y >> 16) + 5 - by;
		for (r = 0; r < rows; ++r)
			for (c = 0; c < SH_BANNER_W; ++c) {
				uint8_t v = clear.banner[r * SH_BANNER_W + c];

				if (v && bx + c >= 0 && bx + c < LP_FB_W)
					fb[(by + r) * LP_FB_W + bx + c] = v;
			}
		LP_FbTouch(bx, by, SH_BANNER_W, rows);
	}
	if (clear.t >= CLEAR_S && clear.wipe_on) {
		// the wipe's edge strip, moving a pixel a frame
		int wy = clear.wipe_y >> 16;

		bx = (clear.banner_x >> 16) + BANNER_DX - CROP_X;
		for (r = 0; r < 8; ++r)
			for (c = 0; c < 40; ++c) {
				uint8_t v = clear.strip[r * 40 + c];

				if (v && bx + c >= 0 && bx + c < LP_FB_W && wy + r >= 0 && wy + r < LP_FB_H)
					fb[(wy + r) * LP_FB_W + bx + c] = v;
			}
		LP_FbTouch(bx, wy, 40, 8);
	}
	if (clear.stamp_state == 1) {
		int x = (clear.sx >> 16) + STAMP_DX - CROP_X, y = clear.sy >> 16;

		StampBlit(x + (clear.ax >> 16), y + (clear.ay >> 16), x + (clear.cx >> 16), y + (clear.cy >> 16));
	}
#ifdef LP_DEBUG_FRAME
	dbg_ms_rest = LP_ClockMS() - t1;
#endif
}

// --- the bonus game ------------------------------------------
//
// A bonus stage (the stage table's descA is CG_BNS: sh_stage_pic < 0)
// runs BonusGame_reg (sub_0604D400) at the clear's T0+149 in place of the
// Scroll: twelve face-down cards (src/bonus.c), the title (BonusBoard
// 0x0604DE5C), the instruction plate (BonusInstBoard 0x0604E19C), the
// miss count (BonusMiss 0x0604E32E) and, at the end, the totals
// (BonusEnd_reg 0x0604E458 / BonusTotal 0x0604E5BC), whose WaitExec(300)
// reaches sub_06033270's fade to the map. The sprites (CG_BNS through
// tools/sh_bonus.py) are unpacked into the tile sheet's buffer -- the
// board is empty by now -- and their colours take the tile region of the
// palette (cur_pal_base).
#define BONUS_PIX_BASE (SH_PAL_TILE_BASE - 1)
#define BONUS_DEF32(n) (&sh_bonus_def[SH_BONUS_DEFS16 + (n)])
#define MISS_X 2                 // the original's 12 lies in the cropped margin
static uint8_t *bonus_pix;       // = tiles
static struct {
	uint8_t active;          // BonusGame registered
	uint8_t inst_up;         // BonusInstBoard is up (the game's +0x4D: no picks yet)
	int16_t inst_t;          // BonusInstBoard +0x44
	uint16_t t;              // frames since the registration
	uint8_t miss_on;         // BonusMiss alive
	int16_t end_in;          // WaitEveExec to BonusEnd_reg: frames left, -1 none
	uint8_t totals;          // BonusTotal is up
	int16_t tot_pre;         // BonusTotal +0x46: 50 frames before anything shows
	int16_t tot_c;           // +0x48: the totals' clock
	int16_t tot_shown;       // +0x4A: the total counted up so far
	int16_t tot_total;       // +0x4C
	uint8_t tot_done;        // +0x52
	int16_t exit_in;         // WaitExec(300, sub_06033270): frames left, -1 none
	uint8_t prev_state[SH_BONUS_CARDS], prev_claimed[SH_BONUS_CARDS];
	uint16_t prev_misses;
	sh_bonus_t game;
} bonus;

// Blit through the 4x4 dither: a pixel shows when its cell's value * 2 is
// below `ratio` (0 none .. 32 all) -- the colour-calc ramps of the
// registration (AutoColMixSet 0x1F -> 0 over 50 frames) as a dissolve.
static void BlitDither(const uint8_t *src, int w, int h, int x, int y, int ratio)
{
	int x0, y0, x1, y1, r, c;

	if (ratio >= 32) {
		Blit(src, w, h, x, y);
		return;
	}
	if (ratio <= 0)
		return;
	x0 = x < clip_x0 ? clip_x0 - x : 0;
	y0 = y < clip_y0 ? clip_y0 - y : 0;
	x1 = x + w > clip_x1 ? clip_x1 - x : w;
	y1 = y + h > clip_y1 ? clip_y1 - y : h;
	for (r = y0; r < y1; ++r) {
		const uint8_t *s = src + r * w + x0;
		uint8_t *d = board_img + (y + r) * LP_FB_W + x + x0;
		const uint8_t *row = bayer4 + ((y + r) & 3) * 4;

		for (c = x0; c < x1; ++c, ++s, ++d)
			if (*s && row[(x + c) & 3] * 2 < ratio)
				*d = *s;
	}
}

static void BlitDefDither(const sh_def_t *d, int x, int y, int ratio)
{
	BlitDither(bonus_pix + d->off, d->w, d->h, x + d->hx, y + d->hy, ratio);
}

// The monitor layer's dark cells over a rectangle of the composed image:
// the blank cell (the boards' backdrop, PanelLutBuild: a dark-blue half
// blend) or char 3 (the bonus totals' panel: a half blend with black,
// measured on the select screen).
static uint8_t black_lut[256];
static unsigned black_lut_gen = ~0u;

static void BlackLutBuild(void)
{
	unsigned i, j;

	black_lut[0] = 0;
	for (i = 1; i < 256; ++i) {
		int r = ((cur_pal[i] >> 10) & 31) / 2, g = ((cur_pal[i] >> 5) & 31) / 2, b = (cur_pal[i] & 31) / 2;
		unsigned best = 0, bestd = ~0u;

		for (j = 1; j < 256; ++j) {
			int dr = ((cur_pal[j] >> 10) & 31) - r, dg = ((cur_pal[j] >> 5) & 31) - g, db = (cur_pal[j] & 31) - b;
			unsigned d = (unsigned) (dr * dr + dg * dg + db * db);

			if (TintReserve(j))
				continue;               // reassigned in play: see PanelLutBuild
			if (d < bestd) {
				bestd = d;
				best = j;
			}
		}
		black_lut[i] = (uint8_t) best;
	}
}

static void PanelRectLut(int x0, int y0, int w, int h, const uint8_t *lut)
{
	int r;

	for (r = 0; r < h; ++r) {
		int y = y0 + r;

		if (y >= clip_y0 && y < clip_y1) {
			int xa = x0, xb = x0 + w, x;

			if (xa < clip_x0) xa = clip_x0;
			if (xb > clip_x1) xb = clip_x1;
			for (x = xa; x < xb; ++x)
				board_img[y * LP_FB_W + x] = lut[board_img[y * LP_FB_W + x]];
		}
	}
}

static void PanelRect(int x0, int y0, int w, int h)
{
	if (panel_lut_gen != pal_gen) {
		PanelLutBuild();
		panel_lut_gen = pal_gen;
	}
	PanelRectLut(x0, y0, w, h, panel_lut);
}

static void PanelRectBlack(int x0, int y0, int w, int h)
{
	if (black_lut_gen != pal_gen) {
		BlackLutBuild();
		black_lut_gen = pal_gen;
	}
	PanelRectLut(x0, y0, w, h, black_lut);
}

// sub_06028886(n, v, buf): n characters, right-aligned, space-padded.
static void BonusFmt(int n, int v, char *buf)
{
	int k;

	buf[n] = 0;
	for (k = n - 1; k >= 0; --k) {
		if (v > 0 || k == n - 1) {
			buf[k] = (char) ('0' + v % 10);
			v /= 10;
		} else
			buf[k] = ' ';
	}
}

// The sprite text sub_0602890E over the totals' font 0x06068DE8: one
// glyph (16x24, hot spot -8, -12) per character, `advance` apart, in the
// original's screen coordinates.
static void BonusText(int x, int y, int advance, const char *s)
{
	for (; *s; ++s, x += advance) {
		unsigned c = (unsigned) (unsigned char) *s;
		int def;

		if (c >= 64)
			continue;
		def = sh_bonus_glyph[c];
		if (def >= 0)
			BlitDef(bonus_pix, &sh_bonus_def[def], x - CROP_X, y);
	}
}

// BonusTotal's draw (0x0604E5F6..): the labels, then the lines as the
// clock reaches them (sub_0604EA20). Player 2's column shows its labels
// (the original draws them for an absent player too) and no numbers.
static void TotalsCompose(void)
{
	const sh_bonus_player_t *p = &bonus.game.player[0];
	int c = bonus.tot_c;
	char buf[8];

	// BonusEnd_reg: rows 9..23 from column 3 of the monitor layer, 34 cells
	PanelRectBlack(24 - CROP_X, 72, 34 * 8, 15 * 8);   // char 3: the half-black blend
	if (bonus.tot_pre <= 0x32)
		return;
	BlitDef(bonus_pix, &sh_bonus_def[20], 72 - CROP_X, 84);     // PLAYER
	BlitDef(bonus_pix, &sh_bonus_def[18], 120 - CROP_X, 84);    // 1
	BlitDef(bonus_pix, &sh_bonus_def[20], 232 - CROP_X, 84);
	BlitDef(bonus_pix, &sh_bonus_def[19], 280 - CROP_X, 84);    // 2
	BlitDef(bonus_pix, &sh_bonus_def[1], 160 - CROP_X, 109);    // HELP
	BlitDef(bonus_pix, &sh_bonus_def[0], 160 - CROP_X, 132);    // BACK
	BlitDef(bonus_pix, &sh_bonus_def[23], 160 - CROP_X, 155);   // SCORE
	BlitDef(bonus_pix, &sh_bonus_def[24], 160 - CROP_X, 182);   // TOTAL
	// The count lines are "+n" (the digit formatted after the '+'); the
	// four-digit lines are formatted over the '+' (sub_0604EA20 passes the
	// buffer's start), so no sign shows (seen: bizhawk/bonus_probe3.lua).
	if (c >= 150) {
		BonusFmt(4, p->help * 100, buf);
		BonusText(64, 110, 16, buf);
	} else if (c >= 60) {
		buf[0] = '+';
		BonusFmt(1, p->help, buf + 1);
		BonusText(96, 110, 16, buf);
	}
	if (c >= 180) {
		BonusFmt(4, p->undo * 100, buf);
		BonusText(64, 133, 16, buf);
	} else if (c >= 90) {
		buf[0] = '+';
		BonusFmt(1, p->undo, buf + 1);
		BonusText(96, 133, 16, buf);
	}
	if (c >= 120) {
		BonusFmt(4, p->points, buf);
		BonusText(64, 156, 16, buf);
	}
	if (c >= 210) {
		BonusFmt(4, bonus.tot_shown, buf);
		BonusText(64, 183, 16, buf);
	}
}

// The bonus game's sprites into the composed image: bucket 6 (the cards,
// under the title's bucket 0). The colour-calc ramps of the registration
// (group 5 = the cards' shadows, 0x1F -> 0 over 50 frames from frame 20;
// group 3 = the miss count, from frame 0) are dissolves here.
static void BonusCompose(void)
{
	unsigned i;
	int r;

	if (!bonus.active)
		return;
	r = bonus.t < 20 ? 0 : ((int) bonus.t - 20) * 32 / 50;
	if (r > 32)
		r = 32;
	for (i = 0; i < SH_BONUS_CARDS; ++i) {
		const sh_bonus_card_t *cd = &bonus.game.card[i];
		int x = sh_bonus_card_x(i) - CROP_X, y = sh_bonus_card_y(i);

		if (cd->state == 3)
			continue;
		// BonusPai 0x0604DB80, its bucket LIFO: the shadow (16-colour 22,
		// submitted last) at the back; a face-up card is the white body
		// (32k 5, gouraud table 0 = flat here), its bottom and right edges
		// (12, 13) and the reward's face; face down, the gold back (6).
		BlitDefDither(&sh_bonus_def[22], x, y, r);
		if (cd->claimed) {
			BlitDefDither(BONUS_DEF32(5), x, y, r);
			BlitDefDither(BONUS_DEF32(12), x, y, r);
			BlitDefDither(BONUS_DEF32(13), x, y, r);
			BlitDefDither(BONUS_DEF32(sh_bonus_reward[cd->kind]), x, y, r);
		} else
			BlitDefDither(BONUS_DEF32(6), x, y, r);
	}
	// BonusBoard (bucket 0): the frame (32k 0) at (160, 49), BONUS (1) at
	// (128, 49) and STAGE (2) at (192, 49) as gouraud quads (flat here);
	// the four glow sprites (game sprite 0x41 through colour-calc groups
	// 5..7) are not drawn.
	BlitDef(bonus_pix, BONUS_DEF32(0), 160 - CROP_X, 49);
	BlitDef(bonus_pix, BONUS_DEF32(1), 128 - CROP_X, 49);
	BlitDef(bonus_pix, BONUS_DEF32(2), 192 - CROP_X, 49);
	if (bonus.inst_up) {
		// BonusInstBoard: rows 10..19 from column 5 of the monitor layer
		// (30 blank cells), the plate (16-colour 2, 248x88) at (160, 120)
		PanelRect(40 - CROP_X, 80, 30 * 8, 10 * 8);
		BlitDef(bonus_pix, &sh_bonus_def[2], 160 - CROP_X, 120);
	}
	if (bonus.miss_on) {
		// BonusMiss: MISS (3) at (12, 208) and the count's face (4 + n) 32
		// to its right, no hot spot; MISS_X here
		const sh_def_t *dm = &sh_bonus_def[3], *df = &sh_bonus_def[4 + bonus.game.player[0].misses];

		r = (int) bonus.t * 32 / 50;
		if (r > 32)
			r = 32;
		BlitDither(bonus_pix + dm->off, dm->w, dm->h, MISS_X, 208, r);
		BlitDither(bonus_pix + df->off, df->w, df->h, MISS_X + 32, 208, r);
	}
	if (bonus.totals)
		TotalsCompose();
}

// BonusGame_reg (sub_0604D400): the cards dealt from the generator, the
// boards, the timer refilled and stopped, the message off; the layers'
// colour-calc ramps (the dissolves above).
static void BonusStart(void)
{
	unsigned i;

	memset(&bonus, 0, sizeof bonus);
	bonus.active = 1;
	bonus.inst_up = 1;
	bonus.miss_on = 1;
	bonus.end_in = -1;
	bonus.exit_in = -1;
	bonus_pix = tiles;
	LP_LzUnpack(bonus_pix, &sh_bonus_lz);
	for (i = 0; i < SH_BONUS_RAW; ++i)
		if (bonus_pix[i])
			bonus_pix[i] = (uint8_t) (bonus_pix[i] + BONUS_PIX_BASE);
	sh_bonus_start(&bonus.game, &lp_game.rng, 1);
	for (i = 0; i < SH_BONUS_CARDS; ++i) {
		bonus.prev_state[i] = bonus.game.card[i].state;
		bonus.prev_claimed[i] = bonus.game.card[i].claimed;
	}
	MessageSet(-1, 0);
	sh_timer_op(&timer, 2, 0);
	sh_timer_op(&timer, 5, 0);
	timer.frozen = 0;                 // the bar shows again (the TIME cells stay off)
	bonus_pal_on = 1;
	LayerPalette();
	ComposeAll();
}

// BonusEnd_reg (0x0604E458): the totals' registration -- the cursors
// parked, the timer stopped, the miss counts killed, NBG2 ramped opaque,
// the panel rows 9..23, the totals (sub_0604E9B2).
static void BonusTotalsStart(void)
{
	bonus.totals = 1;
	bonus_totals_on = 1;
	bonus.tot_pre = 0;
	bonus.tot_c = 0;
	bonus.tot_shown = 0;
	bonus.tot_total = (int16_t) sh_bonus_total(&bonus.game.player[0]);
	bonus.tot_done = 0;
	bonus.miss_on = 0;
	sh_cursor_enable(&game.cursor, 0);
	sh_cursor_duration(&game.cursor, 20);
	sh_cursor_slide_off(&game.cursor);
	sh_timer_op(&timer, 5, 0);
	ComposeAll();
}

// BonusTotal's clock (sub_0604EA20, once +0x46 passes 50): the HELP line
// at 60 (the box credited, SFX 0xD), its points at 150 (SFX 8); BACK at
// 90 / 180; the points at 120; the total counted up by 10 a frame from
// 210 into the score (SFX 7) -- then WaitExec(300, sub_06033270).
static void BonusTotalsFrame(void)
{
	const sh_bonus_player_t *p = &bonus.game.player[0];
	int c, redraw = 0;

	if (++bonus.tot_pre <= 0x32)
		return;
	if (bonus.tot_pre == 0x33)
		redraw = 1;
	c = ++bonus.tot_c;
	if (c == 60) {
		// HelpBox (0, 3, help): clamped to the box, its own SFX 0xB
		game.help = (uint8_t) (game.help + p->help > game.box_max ? game.box_max : game.help + p->help);
		LP_SfxPlaySe(0xB);
		if (p->help)
			LP_SfxPlaySe(0xD);
	}
	if (c == 90) {
		game.back = (uint8_t) (game.back + p->undo > game.box_max ? game.box_max : game.back + p->undo);
		LP_SfxPlaySe(0xE);
		if (p->undo)
			LP_SfxPlaySe(0xD);
	}
	if ((c == 150 && p->help) || (c == 180 && p->undo) || (c == 120 && p->points) || (c == 210 && bonus.tot_total))
		LP_SfxPlaySe(8);
	if (c == 60 || c == 90 || c == 120 || c == 150 || c == 180 || c == 210)
		redraw = 1;
	if (c >= 210 && bonus.tot_shown < bonus.tot_total) {
		bonus.tot_shown = (int16_t) (bonus.tot_shown + 10);
		LP_SfxPlaySe(7);
		sh_score_op(&score, 2, 10);
		redraw = 1;
	}
	if (!bonus.tot_done && bonus.tot_shown == bonus.tot_total) {
		bonus.tot_done = 1;
		bonus.exit_in = 300;
	}
	if (redraw)
		ComposeRect(0, 72, LP_FB_W, 15 * 8);
}

// The bonus game's frame (BonusGame 0x0604D5DC, then the boards' tasks in
// pool order): the resolves and the pick, the end tests, the instruction
// board's wait, the timers to the totals and the exit.
static void BonusFrame(const sh_cursor_in_t *in)
{
	unsigned i;
	int changed = 0;

	if (!bonus.active)
		return;
	++bonus.t;
	if (bonus.t <= 70 + 1)
		changed = 1;                        // the dissolves: frames 0..70 recompose
	// the game (BonusGame's frame; after its end the cards' own tasks
	// still turn the last pair back)
	sh_bonus_frame(&bonus.game, sh_timer_op(&timer, 0, 0) == 0);
	if (!bonus.totals) {
		// sub_0604D802: the press frame (sub_06023BE6(0) == 0) of an active
		// cursor over a face-down card claims it, unless the instruction
		// board still holds the game (+0x4D)
		if (!bonus.inst_up && in->pick == 0 && game.cursor.in.active)
			sh_bonus_pick(&bonus.game, 0, sh_cursor_px(&game.cursor), sh_cursor_py(&game.cursor));
		for (i = 0; i < bonus.game.nevents; ++i) {
			int type = bonus.game.events[i * 2], arg = bonus.game.events[i * 2 + 1];

			if (type == SH_BONUS_EV_SE)
				LP_SfxPlaySe((unsigned) arg);
			else if (type == SH_BONUS_EV_END) {
				// WaitEveExec(0x1E, BonusEnd_reg); the timer's end: 0x3C
				// and Message(2, 2)
				bonus.end_in = (int16_t) (arg ? 0x3C : 0x1E);
				if (arg)
					MessageSet(2, 2);
			}
		}
		if (bonus.game.player[0].misses != bonus.prev_misses) {
			bonus.prev_misses = bonus.game.player[0].misses;
			ComposeRect(MISS_X, 208, 48, 16);
		}
	}
	for (i = 0; i < SH_BONUS_CARDS; ++i)
		if (bonus.game.card[i].state != bonus.prev_state[i] || bonus.game.card[i].claimed != bonus.prev_claimed[i]) {
			bonus.prev_state[i] = bonus.game.card[i].state;
			bonus.prev_claimed[i] = bonus.game.card[i].claimed;
			changed = 1;
		}
	if (bonus.inst_up) {
		// BonusInstBoard: a pick (sub_06023BE6(2)) or 180 frames: the panel
		// cleared, the game released, the timer started, both cursors'
		// input on, BGM 0x18
		++bonus.inst_t;
		if (in->pick == 0 || bonus.inst_t == 180) {
			bonus.inst_up = 0;
			sh_timer_op(&timer, 4, 0);
			sh_cursor_enable(&game.cursor, 1);
			sh_cursor_slide_home(&game.cursor);
			LP_SfxPlayBgm(0x18);
			ComposeRect(0, 76, LP_FB_W, 88);
		}
	}
	if (changed) {
		// the cards' rows (102 - 17 .. 156 + 31); while the instruction
		// plate covers them, the dissolve is composed on the strip below
		// it alone (a full recompose a frame costs ~100 ms on the SH-1;
		// the plate's exit recomposes the rest)
		if (bonus.inst_up && bonus.t <= 70 + 1)
			ComposeRect(0, 164, LP_FB_W, 24);
		else
			ComposeRect(0, 85, LP_FB_W, 103);
	}
	if (bonus.miss_on && bonus.t <= 50 + 1)
		ComposeRect(MISS_X, 208, 48, 16);    // its own dissolve
	if (bonus.end_in >= 0 && --bonus.end_in < 0) {
		bonus.end_in = -1;
		BonusTotalsStart();
	}
	if (bonus.totals)
		BonusTotalsFrame();
	if (bonus.exit_in >= 0 && --bonus.exit_in < 0) {
		bonus.exit_in = -1;
		ExitStart();
	}
}

// --- the cursor (PlCur's NBG0 frame) -----------------------------------------------

static void Cursor(void)
{
	unsigned strip = game.cursor.style;
	unsigned first = sh_game_bg_strip[strip][0];
	unsigned last = sh_game_bg_strip[strip][1];
	unsigned f = first + game.cursor.frame;
	const sh_def_t *d;
	int x = sh_cursor_px(&game.cursor) - CROP_X, y = sh_cursor_py(&game.cursor);
	int sx, sy;

	if (f > last)
		f = last;
	d = &sh_game_bg_def[f];
	sx = x + d->hx;
	sy = y + d->hy;
	{
		// Into the framebuffer, clipped to the screen.
		int x0 = sx < 0 ? -sx : 0, y0 = sy < 0 ? -sy : 0;
		int x1 = sx + d->w > LP_FB_W ? LP_FB_W - sx : d->w;
		int y1 = sy + d->h > LP_FB_H ? LP_FB_H - sy : d->h;
		int r, cc;
		uint8_t *fb = LP_Fb();

		for (r = y0; r < y1; ++r) {
			const uint8_t *s = cursor_cells + d->off + r * d->w + x0;
			uint8_t *dst = fb + (sy + r) * LP_FB_W + sx + x0;

			for (cc = x0; cc < x1; ++cc, ++s, ++dst)
				if (*s)
					*dst = *s;
		}
	}
	LP_FbTouch(sx, sy, d->w, d->h);
}

// --- DemoMain (0x0602D5A8) and DemoMess (0x0602D8B4) -------------------------------

// Per frame after GameMain: t; t2 while the cursor's x is on screen
// (0..319); the cursor's input off (sub_0604FFEC(2, 4, 0)); past 30
// frames Start (either pad's, read from the second counter block) ends
// the demo for the title's menu; t2 == 180 ends it for the ranking's
// table. Both through sub_0602745A / sub_0602749C (the fades).
static void DemoFrame(void)
{
	int cx = sh_cursor_px(&game.cursor);

	demo.t = (uint16_t) ((demo.t + 1) & 0x7FFF);
	if (cx >= 0 && cx < 320)
		demo.t2++;
	sh_cursor_enable(&game.cursor, 0);
	// the XN-110 has no Start: either button leaves the demo
	if (demo.t > 30 && !demo.exiting &&
	    (LP_PadHold(LP_HOLD_START) == 0 ||
	     (LP_PadMouse() && (LP_PadMouseButton(0) == 0 || LP_PadMouseButton(1) == 0)))) {
		demo.exiting = 1;
		demo.next = LP_NEXT_TITLE;
		lp_game.title_from = 1;             // TitleMain_reg(1, pad): the menu, item 0
		ExitStart();
	}
	if (!demo.exiting && demo.t2 == 180) {
		demo.exiting = 1;
		demo.next = LP_NEXT_RANK;           // sub_0602D76E: RankMain(0), no naming
		ExitStart();
	}
}

// GARC definition 0x21 (PUSH START BUTTON, 144x16) at (160, 187) through
// its hot spot, on the frame counter's bit 4, once the deal has started
// and until the exit.
static void DemoMessDraw(void)
{
	const sh_def_t *d = &sh_garc_def[0x21];
	int sx = 160 + d->hx - CROP_X, sy = 187 + d->hy;
	int r, c;
	uint8_t *fb = LP_Fb();

	if (!demo.msg_on || !(demo.t & 0x10) || demo.exiting)
		return;
	for (r = 0; r < d->h; ++r) {
		const uint8_t *s = demo_msg + r * d->w;
		uint8_t *dst = fb + (sy + r) * LP_FB_W + sx;

		for (c = 0; c < d->w; ++c, ++s, ++dst)
			if (*s && sx + c >= 0 && sx + c < LP_FB_W)
				*dst = *s;
	}
	LP_FbTouch(sx < 0 ? 0 : sx, sy, d->w, d->h);
}

// --- the scene ---------------------------------------------------------------------

// --- WinBox(2), the free-mode menu (platform/lp_winbox.c), and PaiMove's draw -------

// The fixed region's entry nearest a Saturn RGB555 word (0BBBBBGGGGGRRRRR),
// from the palette's untinted sources (the fades apply on top).
uint8_t LP_WinBoxColour(uint16_t sat)
{
	int r = sat & 31, g = (sat >> 5) & 31, b = (sat >> 10) & 31;
	unsigned i, best = 1, bestd = ~0u;

	for (i = 1; i <= SH_PAL_FIXED_N; ++i) {
		uint16_t c = cur_pal_base(i);
		int dr = ((c >> 10) & 31) - r, dg = ((c >> 5) & 31) - g, db = (c & 31) - b;
		unsigned d = (unsigned) (dr * dr + dg * dg + db * db);

		if (d < bestd) {
			bestd = d;
			best = i;
		}
	}
	return (uint8_t) best;
}

uint8_t LP_WinBoxFixed(uint8_t i)
{
	uint16_t c = cur_pal_base(i);

	if (i >= 1 && i <= SH_PAL_FIXED_N)
		return i;
	return LP_WinBoxColour((uint16_t) (((c >> 10) & 31) | (((c >> 5) & 31) << 5) | ((c & 31) << 10)));
}

// The free mode's layout entry for 0x0609E5B8 = n, each mode its own rule:
// Classic's deal (sub_0604026C) takes entry n - 1 mod 30, Great Wall's
// (0x060431E8) entry n as in the stage game, Beijing's (sub_06046836)
// entry 2n + 1 when 0x0609E5B0 == 1. (Seen for Beijing under BizHawk:
// free stage 0 deals entry 1, bizhawk/bj_probe5.lua.)
static int FreeLayoutIndex(int n)
{
	if (lp_game.mode == 1)
		return n % 30;
	if (lp_game.mode == 2)
		return (2 * n + 1) % 30;
	return (n + 29) % 30;
}

static const void *FreeLayout(int n)
{
	int k = FreeLayoutIndex(n);

	if (lp_game.mode == 1)
		return sh_layout_greatwall[k];
	if (lp_game.mode == 2)
		return sh_layout_beijing[k];
	return sh_layout_classic[k];
}

// sub_0603348E: the scene change behind the menu's game list and mode
// list -- the fades (sub_0602745A / sub_0602749C) and the next scene once
// they are done.
static void MenuLeave(int next)
{
	static const int8_t black[3] = { -31, -31, -31 };
	int8_t from_a[3], from_b[3];
	int k;

	for (k = 0; k < 3; ++k) {
		from_a[k] = (int8_t) off_a[k];
		from_b[k] = (int8_t) off_b[k];
	}
	LP_ColRampStart(&fade_a, 0x28, -1, -1, from_a, black);
	LP_ColRampStart(&fade_b, 0x28, -1, -1, from_b, black);
	leave_next = next;
#ifdef SH_HAVE_AUDIO
	if (LP_SoundUp())
		LPS_MusicFadeOut(0x28 * 1000 / 60);
#endif
}

// The face table's sequences and sounds for the current tile set
// (0x0606893C[style]: the special kinds' removal sequences).
static void FacesBuild(void)
{
	unsigned i;

	for (i = 0; i < 148; ++i) {
		int si = sh_tile_face[style][i].seq;

		faces[i].se = sh_tile_face[style][i].se;
		faces[i].seq = si >= 0 ? sh_tile_seq[style][si] : 0;
	}
}

// sub_0603380A(1, s): the tile set switched (0x060A0D9E, 0x0609E5A0, the
// sheet reloaded); the port rebuilds the palette and the board image.
static void TileSetSwitch(int s)
{
	style = s;
	FacesBuild();
	LP_LzUnpack(tiles, &sh_tile_lz[lp_game.mode == 1 ? 3 + style : style]);
	LP_LzUnpack(delfx_pix, &sh_delfx_lz[style]);
	TintReset();
	LayerPalette();
	PhotoPalette();
	ShadowLutBuild();
	ComposeAll();
}

// sub_060339C2(1) -> sub_06033A04: the free mode's picture 0x060A0E61
// loaded, tinted as a stage's is (sub_06033B60(1, 1)); an empty board's
// dealt count is dropped so a restart does not tint it twice
// (LeftPai(3, 0) when LeftPai(0) == 0).
static void PictureSwitch(int n)
{
	int k;

	pic_index = sh_free_pic[n < 21 ? n : 0];
	LP_LzUnpack(pic, &sh_st_lz[pic_index]);
	for (k = 0; k < 3; ++k)
		tint_off[k] = sh_tint[lp_game.mode][k];
	ramp.active = 0;
	TintReset();
	LayerPalette();
	PhotoPalette();
	ShadowLutBuild();
	ComposeAll();
	if (game.board.left == 0)
		game.placed = 0;
}

void LP_WinBoxEffect(int what, int arg)
{
	switch (what) {
	case LP_WB_HINT:
		sh_classic_menu_hint(&game);
		break;
	case LP_WB_UNDO:
		sh_classic_menu_undo(&game);
		break;
	case LP_WB_SCATTER:
		sh_classic_menu_action(&game, SH_ACT_SCATTER, 0x18, NULL);
		break;
	case LP_WB_SHUFFLE:
		sh_classic_menu_action(&game, SH_ACT_SHUFFLE, 0x10, NULL);
		break;
	case LP_WB_RESTART_STAGE:
		// sub_0603A022(n): the chosen BGM, 0x0609E5B8 = n, the new deal
		// in 0x20 frames
		if (lp_game.bgm_choice >= 0)
			LP_SfxPlayBgm(LP_SfxStageSong((unsigned) lp_game.bgm_choice));
		lp_game.stage = (uint16_t) arg;
		stage = FreeLayoutIndex(arg);
		sh_classic_menu_action(&game, SH_ACT_RESTART_NEW, 0x20, FreeLayout(arg));
		break;
	case LP_WB_RESTART_SAME:
		if (lp_game.bgm_choice >= 0)
			LP_SfxPlayBgm(LP_SfxStageSong((unsigned) lp_game.bgm_choice));
		sh_classic_menu_action(&game, SH_ACT_RESTART_SAME, 0x1C, NULL);
		break;
	case LP_WB_TILESET:
		TileSetSwitch(arg);
		break;
	case LP_WB_PICTURE:
		PictureSwitch(arg);
		break;
	case LP_WB_CURSOR_STYLE:
		sh_cursor_style(&game.cursor, arg);
		break;
	case LP_WB_BGM:
		LP_SfxPlayBgm(LP_SfxStageSong((unsigned) arg));
		break;
	case LP_WB_MODE:
		MenuLeave(LP_NEXT_CLASSIC);          // sub_0603348E(0): GameMain again, the free mode kept
		break;
	case LP_WB_SELECT:
		lp_game.free_mode = 0;               // sub_0603348E(1): 0x0609E5B0 = 0, 0x0609E59D = 1
		lp_game.reentered = 1;
		MenuLeave(LP_NEXT_SELECT);
		break;
	case LP_WB_TITLE:
		lp_game.title_from = 1;              // sub_0603348E(2): the title's menu at item 0
		MenuLeave(LP_NEXT_TITLE);
		break;
	case LP_WB_MESSAGE_OFF:
		MessageSet(-1, 0);
		break;
	default:
		break;
	}
}

// An 8bpp sprite with index 0 transparent into the framebuffer, clipped
// to the screen; the caller touches. A 16-wide row without a transparent
// pixel (the tile faces, bar a few corner pixels) is copied as four words.
LP_RAMLEAF
static void FbBlitDef(const uint8_t *blob, const sh_def_t *d, int x, int y)
{
	uint8_t *fb = LP_Fb();
	int sx = x + d->hx, sy = y + d->hy;
	int x0 = sx < 0 ? -sx : 0, y0 = sy < 0 ? -sy : 0;
	int x1 = sx + d->w > LP_FB_W ? LP_FB_W - sx : d->w;
	int y1 = sy + d->h > LP_FB_H ? LP_FB_H - sy : d->h;
	int r, c;

	for (r = y0; r < y1; ++r) {
		const uint8_t *s = blob + d->off + r * d->w + x0;
		uint8_t *dst = fb + (sy + r) * LP_FB_W + sx + x0;

		if (x1 - x0 == 16 && (((uintptr_t) s | (uintptr_t) dst) & 3) == 0) {
			const uint32_t *sw = (const uint32_t *) s;
			uint32_t *dw = (uint32_t *) dst;
			uint32_t w0 = sw[0], w1 = sw[1], w2 = sw[2], w3 = sw[3];

			// any zero byte in the four words? (the has-zero trick)
#define HASZERO(v) ((((v) - 0x01010101u) & ~(v) & 0x80808080u) != 0)
			if (!(HASZERO(w0) || HASZERO(w1) || HASZERO(w2) || HASZERO(w3))) {
				dw[0] = w0;
				dw[1] = w1;
				dw[2] = w2;
				dw[3] = w3;
				continue;
			}
#undef HASZERO
		}
		for (c = x0; c < x1; ++c, ++s, ++dst)
			if (*s)
				*dst = *s;
	}
}

// PaiMove's draw (0x06039BCC..): every flying tile back to front, the
// face's sprite and its two full edge pieces.
static void FlightDraw(void)
{
	uint8_t order[SH_FLIGHT_MAX];
	unsigned n, i;

	if (!game.flight.active)
		return;
	n = sh_flight_order(&game.flight, game.mode, order);
	LP_FbTouch(0, 0, LP_FB_W, LP_FB_H);              // the tiles may fly anywhere (the walls reach the edges)
	for (i = 0; i < n; ++i) {
		const sh_flight_tile_t *t = &game.flight.t[order[i]];
		unsigned face = t->face < 148 ? t->face : 147;
		int x, y;

		sh_flight_point(&game.flight, order[i], game.mode, &x, &y);
		x -= CROP_X;
		// PaiMove submits the face then the two edges (LIFO): the edges
		// lie behind the face, which matters where they overlap it
		// (Great Wall's 0x9A covers the face's left 4 px)
		if (game.mode == 1) {
			int wall = face == GW_WALL;

			FbBlitDef(tiles, &sh_tile_def_b[wall ? 0x99 : 0x98], x, y);
			FbBlitDef(tiles, &sh_tile_def_b[wall ? 0x9B : 0x9A], x, y);
			FbBlitDef(tiles, &sh_tile_def_b[wall ? sh_tile_face[style][147].cell : sh_tile_face[style][face].cell], x, y);
		} else {
			// the edge sets: 1 for the wall face 0x93 (0xB2 / 0xA9), 2 for
			// 0x91 and 0x92 (0xB5 / 0xAC), else 0 (0xAF / 0xA6)
			int set = face == 0x93 ? 1 : (face == 0x91 || face == 0x92) ? 2 : 0;

			FbBlitDef(tiles, &sh_tile_def_a[sh_tile_edge[style][set][1][3]], x, y);
			FbBlitDef(tiles, &sh_tile_def_a[sh_tile_edge[style][set][0][3]], x, y);
			FbBlitDef(tiles, &sh_tile_def_a[sh_tile_face[style][face].cell], x, y);
		}
	}
}

#ifdef LP_AUTOPILOT
// AUTOPILOT=1 in the game scene (lp_pad.h): the boards are played by
// src/autoplay.c, whose buttons become the pad's; here the rest -- the
// bonus game (two face-down cards of one kind, read from the cards: a
// player would have to remember them; the run never misses), the
// continue and try-again boards (YES, then NEW PATTERN), and in the free
// mode the menu that sets each board's game and tile set (ORIGINAL MODE's
// parts) and at the end takes the run to the title.
static struct {
	uint8_t phase;          // the bonus game: 0 choose and slide to the first; 1 pick it; 2 slide to the second; 3 pick it
	uint8_t wait;
	int16_t x1, y1;         // the second card's point
	int8_t card;            // the first card
	uint8_t was_wait;       // the free mode: this board's end counted
	uint8_t step, nsteps, sub;   // the free mode: the menu script's step and its phase
	int8_t script[12];      // the menu script: col * 16 + row a click, -1 the cancel
	sh_auto_t board;
} ap;

// The hand's slide to a card or menu row: frames, and the frames after it
// before the press, and after a press.
#define AUTO_SLIDE 14
#define AUTO_SETTLE 3
#define AUTO_AFTER 6
#define AUTO_MENU_GAP 24        // between two menu clicks (the column opening)
#define AUTO_CANCEL (-1)
#define AUTO_CLICK(col, row) ((col) * 16 + (row))

static int AutoTarget(int *x0, int *y0, int *x1, int *y1)
{
	if (bonus.active) {
		unsigned i, j;

		if (bonus.inst_up || bonus.game.ended || bonus.totals)
			return 0;
		// the last pair resolves first (turned back, or matched and gone:
		// a gone card, state 3, may keep its claim)
		for (i = 0; i < SH_BONUS_CARDS; ++i) {
			const sh_bonus_card_t *k = &bonus.game.card[i];

			if (k->state == 1 || k->state == 2 || (k->state == 0 && k->claimed))
				return 0;
		}
		for (i = 0; i < SH_BONUS_CARDS; ++i) {
			const sh_bonus_card_t *a = &bonus.game.card[i];

			if (a->state != 0 || a->claimed)
				continue;
			for (j = i + 1; j < SH_BONUS_CARDS; ++j) {
				const sh_bonus_card_t *b = &bonus.game.card[j];

				if (b->state == 0 && !b->claimed && b->kind == a->kind) {
					ap.card = (int8_t) i;
					*x0 = sh_bonus_card_x(i);
					*y0 = sh_bonus_card_y(i);
					*x1 = sh_bonus_card_x(j);
					*y1 = sh_bonus_card_y(j);
					return 1;
				}
			}
		}
		return 0;
	}
	return 0;
}

static void AutoSlide(int x, int y)
{
	sh_cursor_t *c = &game.cursor;
	int16_t keep = c->duration;

	// the slide takes its length now; the game's own slides keep theirs
	sh_cursor_duration(c, AUTO_SLIDE);
	sh_cursor_slide_to(c, x, y);
	sh_cursor_duration(c, keep);
	ap.wait = AUTO_SLIDE + AUTO_SETTLE;
}

// The bonus game's pad bits for this tick.
static uint16_t AutoBonus(void)
{
	sh_cursor_t *c = &game.cursor;
	int x0, y0, x1, y1;

	if (c->in.sliding || !c->in.enabled || !c->in.active || c->in.picking)
		return 0;
	switch (ap.phase) {
	case 0:
		if (!AutoTarget(&x0, &y0, &x1, &y1))
			return 0;
		ap.x1 = (int16_t) x1;
		ap.y1 = (int16_t) y1;
		AutoSlide(x0, y0);
		ap.phase = 1;
		return 0;
	case 2:
		// the first card not claimed: choose again
		if (!bonus.game.card[ap.card].claimed) {
			ap.phase = 0;
			return 0;
		}
		AutoSlide(ap.x1, ap.y1);
		ap.phase = 3;
		return 0;
	default:
		ap.phase = (uint8_t) (ap.phase == 1 ? 2 : 0);
		ap.wait = AUTO_AFTER;
		return GAMEPAD_BTN_A;            // the hand arrived: the pick
	}
}

// The free mode's part: its game, and the default tile set (a cartridge
// whose save holds another is set back).
static int AutoWantGame(void)
{
	return lp_auto_run;
}

static int AutoWantTiles(void)
{
	return 0;
}

// The menu script for the part under way (the menu's rows, lp_winbox.c):
// the tile set (settings, tile set, the set; out with two cancels), then
// the game (game, the game list, the game: a new deal of it) or a new deal
// (game, new game); past ORIGINAL MODE's parts, the title (game, title).
static void AutoScript(void)
{
	int n = 0;

	if (lp_auto_run >= LP_AUTO_ORIGINAL) {
		ap.script[n++] = AUTO_CLICK(0, 1);
		ap.script[n++] = AUTO_CLICK(1, 4);
	} else {
		if (lp_game.option[LP_OPT_TILESET] != AutoWantTiles()) {
			ap.script[n++] = AUTO_CLICK(0, 0);
			ap.script[n++] = AUTO_CLICK(1, 4);
			ap.script[n++] = (int8_t) AUTO_CLICK(2, AutoWantTiles());
			ap.script[n++] = AUTO_CANCEL;
			ap.script[n++] = AUTO_CANCEL;
		}
		ap.script[n++] = AUTO_CLICK(0, 1);
		if (lp_game.mode != AutoWantGame()) {
			ap.script[n++] = AUTO_CLICK(1, 2);
			ap.script[n++] = (int8_t) AUTO_CLICK(2, AutoWantGame());
		} else {
			ap.script[n++] = AUTO_CLICK(1, 0);
		}
	}
	ap.nsteps = (uint8_t) n;
	ap.step = 0;
	ap.sub = 0;
}

// One tick of the menu script: wait for the step's column to be the
// deepest open, slide to the row, click it (or press the cancel).
static uint16_t AutoMenu(void)
{
	int s, x, y;

	if (ap.step >= ap.nsteps)
		return 0;
	s = ap.script[ap.step];
	if (s == AUTO_CANCEL) {
		if (LP_WinBoxDeepest() < 1)
			return 0;
		++ap.step;
		ap.wait = AUTO_MENU_GAP;
		return GAMEPAD_BTN_B;
	}
	// the menu reopens with the columns it closed on: back out to the
	// step's column first
	if (ap.sub == 0 && LP_WinBoxDeepest() > s / 16) {
		ap.wait = AUTO_MENU_GAP;
		return GAMEPAD_BTN_B;
	}
	if (LP_WinBoxDeepest() != s / 16)
		return 0;
	if (ap.sub == 0) {
		if (!LP_WinBoxRowPoint(s / 16, s % 16, &x, &y))
			return 0;
		AutoSlide(x, y);
		ap.sub = 1;
		return 0;
	}
	ap.sub = 0;
	++ap.step;
	ap.wait = AUTO_MENU_GAP;
	return GAMEPAD_BTN_A;
}

// The free mode's part under way: opens the menu (Start) on a board of
// another game or tile set, or once a board is done (its wait, which
// counts the part); then runs the script; else plays.
static uint16_t AutoFree(void)
{
	if (game.state == SH_CL_MENU)
		return ap.nsteps ? AutoMenu() : 0;
	ap.nsteps = 0;
	// a menu action still to come (a new deal 0x20 frames after the click:
	// the board waits meanwhile) or the menu still closing: no Start, which
	// would open the menu again under the new deal and leave the hand
	// fenced in it
	if (game.pending || LP_WinBoxBusy() || leave_next)
		return 0;
	if (game.state == SH_CL_WAIT) {
		if (!ap.was_wait) {
			ap.was_wait = 1;
			LP_AutoNext();
		}
		AutoScript();
		return LP_AutoPulse(GAMEPAD_BTN_START);
	}
	if (game.state != SH_CL_PLAY)
		return 0;
	ap.was_wait = 0;
	if (lp_auto_run >= LP_AUTO_ORIGINAL || lp_game.mode != AutoWantGame() ||
	    lp_game.option[LP_OPT_TILESET] != AutoWantTiles()) {
		if (game.animating || game.board.player[0].selected || game.cursor.in.picking)
			return 0;
		AutoScript();
		return LP_AutoPulse(GAMEPAD_BTN_START);
	}
	return ~0;                           // play
}

// The pad bits for this tick (lp_auto_pad).
static uint16_t AutoBoard(void)
{
	sh_auto_out_t o;
	uint16_t bits;

	if (lp_game.demo)
		return 0;
	if (ap.wait) {
		--ap.wait;
		return 0;
	}
	if (menu.up) {
		// the continue board: YES; the try-again board: NEW PATTERN
		if (menu.kind == MENU_CONTINUE)
			return menu.sel == 0 ? LP_AutoPulse(GAMEPAD_BTN_A) : LP_AutoPulse(GAMEPAD_BTN_UP);
		if (menu.kind == MENU_TRYAGAIN)
			return menu.sel == 1 ? LP_AutoPulse(GAMEPAD_BTN_A) : LP_AutoPulse(GAMEPAD_BTN_DOWN);
		return 0;
	}
	if (bonus.active)
		return AutoBonus();
	if (game.state == SH_CL_BUILDUP)
		sh_auto_reset(&ap.board);        // a new deal
	if (lp_game.free_mode) {
		bits = AutoFree();
		if (bits != (uint16_t) ~0)
			return bits;
	}
	sh_auto_board(&ap.board, &game, &o);
	bits = o.pick ? GAMEPAD_BTN_A : 0;
	if (o.dir >= 0)
		bits |= o.dir == 0 ? GAMEPAD_BTN_UP : o.dir == 1 ? GAMEPAD_BTN_RIGHT : o.dir == 2 ? GAMEPAD_BTN_DOWN : GAMEPAD_BTN_LEFT;
	return bits;
}
#endif

// The XN-110 on the board (lp_pad.c, lp_ptr.h). The hand is the
// original's mouse cursor; the XN-110 has no Start, so the right button
// with nothing selected is Start (the pause, the free mode's menu, a
// cleared board's wait) -- with a selection it is the cancel. On the
// pause, continue and TryAgain boards, which park the hand, the pointer
// works the items: the one under it is the item (a move lights it, a
// click picks it), a click off them does nothing.
static void BoardPointer(sh_cursor_in_t *in)
{
	if (menu.up) {
		int k, over = -1;

		for (k = 0; k < menu.nitems; ++k)
			if (LP_PtrIn(PAUSE_X - 56 - CROP_X, PAUSE_Y0 + menu.item_dy[k] - 7, 112, 14))
				over = k;
		if (over >= 0 && (LP_PtrMoved() || in->pick == 0) && over != menu.sel) {
			menu.sel = (int16_t) over;
			menu.counter = 0;
			LP_SfxPlaySe(6);
		}
		if (over < 0 && in->pick == 0)
			in->pick = -1;
		return;
	}
	if (LP_PadMouseButton(1) == 0 && !game.board.player[0].selected && !LP_WinBoxBusy() &&
	    (game.state == SH_CL_PLAY || game.state == SH_CL_WAIT)) {
		in->cancel = -1;
		in->start = 0;
	}
	// the PAUSE button under the hand (its test point, as the boxes')
	if (STAGE_MODE && hud_on && in->pick == 0 && game.state == SH_CL_PLAY) {
		int hx = (game.cursor.x >> 16) - CROP_X, hy = game.cursor.y >> 16;

		if (hx >= PB_BX && hx < PB_BX + PB_BW && hy >= PB_BY && hy < PB_BY + PB_BH) {
			in->pick = -1;
			in->start = 0;
		}
	}
}

int LP_SceneClassic(void)
{
	sh_cursor_in_t in;
	uint32_t frame = 0;
	unsigned i;
	uint8_t prev_left, prev_sel, prev_hint = 0, prev_help = 0, prev_back = 0, hint_served = 0, restarted = 0;
	int16_t prev_cell[SH_TILES];
	static int16_t prev_seq[SH_TILES];      // a playing tile's sequence entry last frame, -1 none
	static uint16_t prev_bj[BJ_GRID];       // Beijing: each cell's state, sub-step and face last frame
	uint8_t prev_border = 0;
	uint8_t prev_face_down = 0;
	uint8_t prev_mouse = (uint8_t) LP_PadMouse();
	uint32_t prev_bar = ~0u;       // the timer bar's state last composed

	// 0x0609E5A0 = option 0x060A0D9E; the demo cycles the sets with its
	// count (sub_06032494: (count / 4) % 3)
	style = lp_game.demo ? (lp_game.demo_count / 4) % 3 : lp_game.option[LP_OPT_TILESET];
	crop_x = lp_game.mode == 2 ? 27 : 34;
	memset(&demo, 0, sizeof demo);
	if (lp_game.demo)
		LP_LzUnpack(demo_msg, &sh_garc_lz[0x21]);
	// The free mode with 0x0609E5B8 = 0: stage (0 - 1) mod 30 = 29, the
	// board bizhawk/board_dump.lua verified; its picture is
	// the free-mode table's entry 0x060A0E61 = 0 (ST01, verified by the
	// CRAM dump of bizhawk/nbg2_dump.lua).
	stage_mode = (uint8_t) !lp_game.free_mode;
	bonus_stage = 0;
	bonus_pal_on = 0;
	bonus_totals_on = 0;
	memset(&bonus, 0, sizeof bonus);
	memset(&clear, 0, sizeof clear);
	// The last game's message, game over and boards end with it: GameMain's
	// tasks die with the scene (2026-11-15 report: a stage game's "no more
	// time" kept blinking in the free mode played after it).
	MessageSet(-1, 0);
	message.hidden = 0;
	memset(&over, 0, sizeof over);
	menu.up = 0;
	menu.kind = MENU_NONE;
	menu.music_paused = 0;
	if (STAGE_MODE) {
	// The stage game at LP_STAGE (0x0609E5B8): the stage table's layout and
	// picture; a bonus stage (descA = CG_BNS) shows CG_BNS's picture, the
	// pipeline's 22nd, and runs the bonus game after the clear.
	stage = lp_game.stage;
	bonus_stage = (uint8_t) (sh_stage_pic[stage] < 0);
	pic_index = bonus_stage ? SH_ST_COUNT : sh_stage_pic[stage];
	sh_timer_init(&timer, lp_game.option[LP_OPT_TIME]);   // 0x060A0D96: 2 = three minutes
	sh_score_init(&score);
	// GameMain_reg (0x060327E8..): a game's first stage -- re-entered
	// (0x0609E59D, set by the title, the select and the pause's ORIGINAL
	// MODE, cleared below) -- starts the carried values afresh: the score
	// 0, HELP and BACK 3 each, the TOP score the mode's ranking table's
	// first entry. Each later stage takes what the last one left
	// (sub_060336F8 at its end, sub_0603376E after the registration).
	// The port never reset them: a new game began with the last one's
	// score, and the stocks went back to 2 each stage (2026-11-18 report).
	if (lp_game.reentered || !lp_game.carried) {
		lp_game.score = 0;
		lp_game.help = lp_game.back = 3;
		lp_game.top = (int32_t) lp_game.rank[lp_game.mode < 3 ? lp_game.mode : 0][0].score;
		lp_game.carried = 1;
	}
	score.value = lp_game.score;         // the carried score (sub_0603EBC4's registration)
	sh_topscore_init(&top, lp_game.top);
	for (i = 0; i < 148; ++i) {
		faces[i].points = sh_tile_face[style][i].points;
		faces[i].time = sh_tile_face[style][i].time;
	}
	} else {
	// sub_06032494 in the free mode: re-entered (0x0609E59D, which
	// TitleMain sets) takes the mode from 0x060A0E66, else records it
	// there; the stage is 0x060A0E62[mode] either way, and the layout
	// the mode's rule for it (FreeLayoutIndex); the picture 0x060A0E61's.
	if (lp_game.reentered)
		lp_game.mode = (uint8_t) (lp_game.free_sel < 3 ? lp_game.free_sel : 0);
	else
		lp_game.free_sel = lp_game.mode;
	lp_game.stage = lp_game.free_stage[lp_game.mode];
	stage = FreeLayoutIndex(lp_game.stage);
	pic_index = sh_free_pic[lp_game.free_pic < 21 ? lp_game.free_pic : 0];
	crop_x = lp_game.mode == 2 ? 27 : 34;
	}
	// GameMain_reg 0x06032850: the re-entered flag is spent on the game it
	// started (both modes) -- so the map after a stage, as the original's,
	// offers no stage select, and the next stage carries its values
	lp_game.reentered = 0;
	// The scene change the free mode's menu (or the pause's ORIGINAL
	// MODE) asked for belongs to the scene that asked: cleared in the
	// stage game too, or one started after "select" left on its first
	// frame, before its fade-in (a 2026-11-15 scan).
	leave_next = 0;
#ifdef LP_AUTOPILOT
	ap.card = -1;
	if (STAGE_MODE && !lp_game.demo)
		LP_TRACE(LP_AUTO_STAGE + lp_game.stage);
#endif
	TintReset();
	reserve_base[PAL_WHITE - SH_PAL_TINT_BASE] = 0x7FFF;
	// GameMain frame 0: black (colour offsets A and B at -31), no tint yet.
	for (i = 0; i < 3; ++i) {
		tint_off[i] = 0;
		// GameMain frame 0 is black: colour offsets A and B at -31 every
		// time, not only at power-on (2026-11-15 console report: after a
		// game that did not fade out, the next stage's picture showed at
		// full colour, then went black for the fade-in)
		off_a[i] = -31;
		off_b[i] = -31;
	}
	ramp.active = 0;
	fade_a.active = fade_b.active = 0;
	gm_frame = 0;
	hud_on = 0;
	PalSet(0, 0);
	LayerPalette();
	PhotoPalette();
	ShadowLutBuild();
	{
		// The timer's track: the fixed entry
		// nearest CRAM 0x21F (near black). The PAUSE button's bevel: the
		// entries nearest a light and a dark gold (the HUD's trim).
		static const uint8_t want[3][3] = { { 1, 0, 0 }, { 30, 26, 12 }, { 18, 12, 3 } };   // r, g, b of 31 (red high)
		uint8_t found[3];
		unsigned k;

		for (k = 0; k < 3; ++k) {
			unsigned best = 1, bestd = ~0u;

			for (i = 1; i < SH_PAL_TILE_BASE; ++i) {
				uint16_t c = sh_game_pal[style][pic_index][i];
				int dr = ((c >> 10) & 31) - want[k][0], dg = ((c >> 5) & 31) - want[k][1], db = (c & 31) - want[k][2];
				unsigned d = (unsigned) (dr * dr + dg * dg + db * db);

				if (d < bestd) {
					bestd = d;
					best = i;
				}
			}
			found[k] = (uint8_t) best;
		}
		mask_colour = found[0];
		pb_light = found[1];
		pb_dark = found[2];
	}
	LP_LzUnpack(pic, &sh_st_lz[pic_index]);
	LP_LzUnpack(tiles, &sh_tile_lz[lp_game.mode == 1 ? 3 + style : style]);   // sheet A, or B for Great Wall
	LP_LzUnpack(cursor_cells, &sh_game_bg_lz);
	LP_LzUnpack(frame_cells, &sh_game_cells_lz);
	LP_LzUnpack(delfx_pix, &sh_delfx_lz[style]);
	LP_LzUnpack(hit_pix, &sh_hit_lz);
	memset(hitfx, 0, sizeof hitfx);
	LP_LzUnpack(shadow_pix, &sh_shadow_lz);
	LP_LzUnpack(msg_pix, &sh_msg_lz);
	memset(delfx, 0, sizeof delfx);
	stage_board_on = 0;
	if (STAGE_MODE) {
		LP_LzUnpack(garc_bar, &sh_garc_lz[31]);
		LP_LzUnpack(pause_pix, &sh_garc_lz[5]);   // the mouse's PAUSE button
		{
			int r, c, any;

			pb_ink0 = 16;
			pb_ink1 = 0;
			for (r = 0; r < 16; ++r) {
				for (any = 0, c = 0; c < 40; ++c)
					any |= pause_pix[r * 40 + c];
				if (any) {
					if (r < pb_ink0)
						pb_ink0 = (uint8_t) r;
					pb_ink1 = (uint8_t) (r + 1);
				}
			}
			if (pb_ink1 <= pb_ink0) {
				pb_ink0 = 0;
				pb_ink1 = 16;
			}
		}
		StageBoardInit();
		LP_LzUnpack(scorefx_pix, &sh_scorefx_lz);
		memset(scorefx, 0, sizeof scorefx);
	}

	LP_PadHoldInit();
	// GameMain's registration (sub_06032494) starts the stage's song:
	// StageBgm(stage) -- the free mode plays for its stage 0x0609E5B8 = 0.
	LP_SfxInit();
	LP_SfxPlayBgm(LP_SfxStageSong(STAGE_MODE ? (unsigned) stage : 0));
	// GameMain's registration (frame 0): the cursor slides in; the Classic
	// task itself registers at sub_06032A40 (frame 100): the deal and the
	// build-up (sh_classic_register below).
	if (lp_game.mode == 1)
		sh_greatwall_start(&game, sh_layout_greatwall[stage], &lp_game.rng,
		                   lp_game.option[LP_OPT_SHUFFLE], !STAGE_MODE);
	else if (lp_game.mode == 2)
		sh_beijing_start(&game, sh_layout_beijing[stage], &lp_game.rng,
		                 lp_game.option[LP_OPT_SHUFFLE], !STAGE_MODE);
	else
		sh_classic_start(&game, sh_layout_classic[stage], &lp_game.rng,
		                 lp_game.option[LP_OPT_SHUFFLE], !STAGE_MODE);
	// No boxes in the free mode or with 0x060A0D98 = 0
	if (!lp_game.option[LP_OPT_BOXES])
		game.boxes_on = 0;
	if (!STAGE_MODE)
		LP_WinBoxInit(&game, CROP_X);     // sub_0603A470: the free mode's menu
#ifdef LP_DEBUG_MENU
	// CFLAGS_EXTRA=-DLP_DEBUG_MENU=ab: Start reopens column 1's list a - 1
	// and column 2's list b - 1 at once (0 = closed), for captures
	if (!STAGE_MODE)
		LP_WinBoxDebugPath(LP_DEBUG_MENU / 10 - 1, LP_DEBUG_MENU % 10 - 1);
#endif
	// the cursor style 0x0609E5A1 = option 0x060A0D9F; the demo's is its
	// count's (count % 4) % 3
	sh_cursor_style(&game.cursor, lp_game.demo ? (lp_game.demo_count % 4) % 3
	                              : lp_game.option[LP_OPT_CURSOR] < 3 ? lp_game.option[LP_OPT_CURSOR] : 0);
	// The box clamp: the left edge is the window's (the columns under the
	// crop are not there to pick), the right the original's 319 -- the
	// hand may hang off the window's right edge (the draw clips) so the
	// last column's tiles stay in reach (a 2026-09-13
	// hardware report).
	sh_cursor_screen(&game.cursor, CROP_X, 319);
	// every mode: the special kinds' removal sequences and sounds (the
	// drawer's, whatever the mode; the free mode's menu toggles the option
	// 0x060A0D97); 0x0609E59F = the option, or on in the demo. Was inside
	// the stage game's block until 2026-09-13 (a hardware report).
	FacesBuild();
	sh_classic_faces(&game, faces);
	game.anim_on = (uint8_t) (lp_game.demo ? 1 : lp_game.option[LP_OPT_ANIM]);
	if (STAGE_MODE) {
	sh_classic_hud(&game, &timer, &score, &top);
	{
		// The cursor-over rectangles in the original's screen pixels: the
		// boxes as the port lays them (x = 2 of the 256 screen = 36), the
		// reset lamp where the original has it (cells 11..12, rows 27..28).
		sh_rect_t help = { HELP_X + CROP_X, HELP_Y, HELP_X + CROP_X + 56, HELP_Y + 8 };
		sh_rect_t back = { HELP_X + CROP_X, BACK_Y, HELP_X + CROP_X + 56, BACK_Y + 8 };
		sh_rect_t lamp = { 88, 216, 104, 232 };

		sh_classic_boxes(&game, help, back, lamp);
	}
	}
	ComposeAll();
	prev_left = game.board.left;
	prev_sel = game.board.player[0].selected;
	prev_hidden = game.board_hidden;
	for (i = 0; i < SH_TILES; ++i) {
		prev_cell[i] = game.board.tile[i].cell;
		prev_seq[i] = -1;
	}
	for (i = 0; i < BJ_GRID; ++i)
		prev_bj[i] = (uint16_t) ((game.board.cell[i].state << 8) | game.bj_sub[i]) ^ (uint16_t) (game.board.cell[i].face << 4);

	for (;;) {
		uint8_t sel;
		// PaiMove's frames cost a whole-screen redraw each (144 tiles): the
		// logic keeps the original's 60 Hz by the millisecond clock and a
		// frame is drawn once it has caught up, so a flight lasts what it
		// should and shows as many frames as the console can draw.
		static uint32_t flight_ms;
		static int flight_skipped;

		LP_ProfStep();
#ifdef LP_DEBUG_FRAME
		uint32_t work_t0 = LP_ClockMS();
#endif
#ifdef LP_AUTOPILOT
		lp_auto_pad = AutoBoard();
#endif
		LP_PadHoldFrame();
		LP_PadCursorIn(&in);
		game.cursor.in.device = (uint8_t) (LP_PadMouse() ? 1 : 0);
		LP_PtrFrame();
		if (LP_PtrOn() && !lp_game.demo)
			BoardPointer(&in);
		if (lp_game.demo) {
			// sub_0602374C under the demo flag: the pads' counters forced
			// to a long-released state; DemoMain reads Start itself
			in.up = in.down = in.left = in.right = in.l = in.r = -0x8000;
			in.pick = in.start = in.cancel = -0x8000;
			in.mouse_dx = in.mouse_dy = 0;
		}

		// GameMain state 0's clock (sub_0603294C, the free mode with the
		// build flag 0x0609E598 clear): frame 3 the layers' fade-in
		// (sub_060273D2: set A -31 -> 0 over 0x1E), frame 0x1E the
		// photograph's (sub_0603355A(0x32): set B over 0x32, and the tint
		// applied in one frame), frame 0x64 sub_06032A40 (LeftPai, and the
		// Classic task: deal, build-up), frame 0x64 + 0x32 "go"
		// (WaitEveExec(0x32, sub_06032D34)), seen by the mode task when
		// its build-up ends.
		{
			static const int8_t black[3] = { -31, -31, -31 }, zero[3] = { 0, 0, 0 };
			int pal_dirty = 0;

			if (gm_frame == 3) {
				LP_ColRampStart(&fade_a, 0x1E, -1, -1, black, zero);
				if (STAGE_MODE) {
					stage_board_on = 1;      // StageBoard_reg, right after the load
					ComposeAll();
				}
			}
			if (gm_frame == 0x1E) {
				int8_t to[3];

				LP_ColRampStart(&fade_b, 0x32, -1, -1, black, zero);
				// sub_06033B60(1, 1): the tint's table entry is the mode's
				// (0) for a picture stage; entry 4 is a bonus stage's
				// (0x0609E58E == 1; the free mode and
				// stage 1 measured (-15, -4, -15) under BizHawk).
				for (i = 0; i < 3; ++i)
					to[i] = sh_tint[STAGE_MODE && bonus_stage ? 4 : lp_game.mode][i];   // the mode's tint (Great Wall's is the night)
				LP_ColRampStart(&ramp, 1, -1, -1, zero, to);
			}
			// The stage game reaches sub_06032A40 through WaitEveExec(0x1E)
			// from frame 0x6E; its AutoColMixSet(0x8000, 0x1E, -1, 0x1F)
			// fades the StageBoard over those 30 frames. The dither's last
			// phase goes on the last frame (32): the Saturn's ratio 31
			// leaves a thirty-second of the board, which does not show,
			// where a sixteenth of its pixels at full strength would.
			if (STAGE_MODE && stage_board_on && gm_frame >= 0x6E && gm_frame < 0x6E + 0x1E) {
				int r = (gm_frame - 0x6E + 1) * 32 / 0x1E;

				if (r != board_ratio) {
					StageBoardDissolve(board_ratio, r);
					board_ratio = (int16_t) r;
				}
			}
			if (gm_frame == (STAGE_MODE ? 0x6E + 0x1E : 0x64)) {
				hud_on = 1;
				stage_board_on = 0;              // GameMain +0x64: the board kills itself
				if (game.mode == 1)
					sh_greatwall_register(&game);
				else if (game.mode == 2)
					sh_beijing_register(&game);
				else
					sh_classic_register(&game);
				if (STAGE_MODE) {
					// sub_0603376E: the carried stocks over the boxes'
					// registration values
					game.help = lp_game.help < game.box_max ? lp_game.help : game.box_max;
					game.back = lp_game.back < game.box_max ? lp_game.back : game.box_max;
				}
				demo.msg_on = 1;                 // GameMain +0x6C (sub_06032A40)
			}
			if (gm_frame == (STAGE_MODE ? 0x6E + 0x1E : 0x64) + 0x32) {
				if (game.mode == 1)
					sh_greatwall_go(&game);
				else if (game.mode == 2)
					sh_beijing_go(&game);
				else
					sh_classic_go(&game);
			}
			if (fade_a.active && LP_ColRampFrame(&fade_a, off_a))
				pal_dirty |= 1;
			if (fade_b.active && LP_ColRampFrame(&fade_b, off_b))
				pal_dirty |= 2;
			if (ramp.active && LP_ColRampFrame(&ramp, tint_off)) {
				pal_dirty |= 2;
				if (!ramp.active)
					pal_dirty |= 4;
			}
			if (pal_dirty & 1)
				LayerPalette();
			if (pal_dirty & 2)
				PhotoPalette();
			if (pal_dirty & 4) {
				if (game.board.left)
					ShadowLutBuild();   // 65,000 searches: not for an empty board
				ComposeAll();
			}
			if (hud_on == 1) {
				hud_on = 2;
				if (STAGE_MODE)
					ComposeAll();
				else
					ComposeRect(LEFT_COL * 8 - CROP_X, LEFT_ROW * 8, 24, 8);
			}
			++gm_frame;
		}
		hint_served = game.hint_req == 1;      // a request pending: served by this frame
#ifdef LP_DEBUG_CLEAR
		// L clears the board at once, to reach the stage-clear sequence.
		// R leaves the timer two seconds, to reach the continue boards by
		// a time-out; held for a second it leaves one tile instead (a
		// no-moves stop with time left: the try-again path).
		if (in.l == 0 && game.state == SH_CL_PLAY) {
			if (game.mode == 1)
				sh_greatwall_debug_clear(&game);
			else if (game.mode == 2)
				sh_beijing_debug_clear(&game);
			else
				sh_classic_debug_clear(&game);
		}
		if (in.r == 60 && game.state == SH_CL_PLAY) {
			if (game.mode == 1)
				sh_greatwall_debug_stuck(&game);
			else if (game.mode == 2)
				sh_beijing_debug_stuck(&game);
			else
				sh_classic_debug_stuck(&game);
		}
		if (STAGE_MODE && in.r == 0 && game.state == SH_CL_PLAY && timer.rem > 120) {
			timer.rem = timer.disp = 120;
			sh_score_op(&score, 2, 20000);       // and a score that ranks (the naming)
		}
#endif
		if (game.mode == 1)
			sh_greatwall_frame(&game, &in, frame++);
		else if (game.mode == 2)
			sh_beijing_frame(&game, &in, frame++);
		else
			sh_classic_frame(&game, &in, frame++);
		if (lp_game.demo)
			DemoFrame();
		if (game.mode == 1) {
			// the board's bounce (sub_0604288C: the tiles' y): the display
			// shifted instead of the wall recomposed
			static int last_bounce;
			int dy = game.gw_bounce >> 16;

			if (dy != last_bounce) {
				LP_FbDisplayShift(dy);
				last_bounce = dy;
			}
		}

		if (STAGE_MODE) {
		// The HUD tasks' frames (Eve pool order: after the mode task).
		sh_timer_frame(&timer, gm_frame);
		if (timer.beep >= 0)
			LP_SfxBeep(timer.beep);
		{
			// the bar lives in the board image: its strip again when it changes
			uint32_t bar = ((uint32_t) (uint16_t) timer.bar_w << 16) | ((uint32_t) timer.bar_on << 8)
			             | ((uint32_t) timer.frozen << 4) | (uint32_t) (hud_on != 0);

			if (bar != prev_bar) {
				prev_bar = bar;
				ComposeRect(BAR_X, BAR_Y, 145, 4);
			}
		}
		sh_score_frame(&score);
		sh_topscore_frame(&top, &score);
		if (hud_on && (score.dirty || top.dirty))
			ComposeRect(0, HUD_ROW_Y, LP_FB_W, 8);
		for (i = 0; i < game.nevents; ++i)
			if (game.events[i].type == SH_EV_SCOREFX) {
				int x, y;

				CellPos((unsigned) game.events[i].cell, &x, &y);
				ScoreFxStart(game.events[i].arg, x + CROP_X, y);
			} else if (game.events[i].type == SH_EV_SCOREFX10) {
				// Beijing's ScoreEffect(player, tens * 10, a, b): the value
				// and its multipliers
				int x, y;

				CellPos((unsigned) game.events[i].cell, &x, &y);
				ScoreFxStartValue(game.events[i].arg * 10, x + CROP_X, y, game.events[i].a, game.events[i].b);
			}
		}
		// The boards' tasks (Eve pool order: after the mode, which polls
		// their result the next frame -- here the same frame), and the
		// selected item's flash / the seconds.
		if (menu.up) {
			// the selection the board image last showed: the pointer moves
			// it earlier in the frame (BoardPointer), so a snapshot taken
			// here missed the change and the new item lit only at the
			// blink's next turn -- a delay under the mouse (2026-11-18)
			static int16_t sel_drawn = -1;
			int16_t before = menu.counter, sel_before = sel_drawn;
			int16_t secs_before = (int16_t) (menu.countdown / 60);
			int result = MenuFrame(&in);

			if (result) {
				if (game.mode == 1)
					sh_greatwall_board_result(&game, result);
				else if (game.mode == 2)
					sh_beijing_board_result(&game, result);
				else
					sh_classic_board_result(&game, result);
			}
			if (result == 3) {
				// The pause board's ORIGINAL MODE (only it has a third
				// item): sub_0603348E(3) -- the free mode on (0x0609E5B0
				// = 1), re-entered (0x0609E59D = 1) with this game as its
				// mode (0x060A0E66 = 0x0609E5A8), then GameMain again
				// after the fade. The port's mode stopped here and the
				// scene never left (2026-11-15 scan for stuck hands).
				lp_game.free_mode = 1;
				lp_game.reentered = 1;
				lp_game.free_sel = lp_game.mode;
				MenuLeave(LP_NEXT_CLASSIC);
			}
			if (menu.up) {
				if (((before & 0x10) != (menu.counter & 0x10)) || sel_before != menu.sel) {
					// the items' rows: the pause board's at y0 - 8 .. + 25, the
					// two-item boards' at y0 - 2 .. + 21 (dy - 4 .. + 4 each;
					// 2026-09-13: the old rectangles missed the upper items,
					// which never showed their flash on the console)
					if (menu.kind == MENU_PAUSE)
						ComposeRect(PAUSE_X - CROP_X - 56, PAUSE_Y0 - 8, 112, 36);
					else
						ComposeRect(PAUSE_X - CROP_X - 56, PAUSE_Y0 - 2, 112, 24);
				}
				sel_drawn = menu.sel;
				if (menu.kind == MENU_CONTINUE && menu.countdown / 60 != secs_before)
					ComposeRect(195 - 4 - CROP_X, PAUSE_Y0 - 28, 16, 16);
			}
		}
		OverFrame();
		restarted = 0;
		for (i = 0; i < game.nevents; ++i) {
			const sh_event_t *e = &game.events[i];

			if (e->type == SH_EV_MESSAGE)
				MessageSet(e->arg, e->cell);
			else if (e->type == SH_EV_SE)
				LP_SfxPlaySe(e->arg);
			else if (e->type == SH_EV_BGM)
				LP_SfxPlayBgm(e->arg);
			else if (e->type == SH_EV_STAGE_BGM)
				LP_SfxPlayBgm(LP_SfxStageSong(STAGE_MODE ? (unsigned) stage : 0));
			else if (e->type == SH_EV_PAUSE)
				MenuOpen(MENU_PAUSE);
			else if (e->type == SH_EV_RESET)
				MenuOpen(MENU_RESET);
			else if (e->type == SH_EV_CONTINUE)
				MenuOpen(MENU_CONTINUE);
			else if (e->type == SH_EV_TRYAGAIN)
				MenuOpen(MENU_TRYAGAIN);
			else if (e->type == SH_EV_RESTART)
				restarted = 1;
			else if (e->type == SH_EV_GAMEOVER)
				OverStart();           // its BGM 0x17 arrived as the event before it
			else if (e->type == SH_EV_MENU)
				LP_WinBoxOpen(e->arg); // sub_0603E8A4(2, p)
			else if (e->type == SH_EV_TINT) {
				// sub_06033B60(1, n): the picture's tint back over n frames
				int8_t from[3], to[3];
				int k;

				for (k = 0; k < 3; ++k) {
					from[k] = (int8_t) tint_off[k];
					to[k] = sh_tint[lp_game.mode][k];
				}
				LP_ColRampStart(&ramp, e->arg, -1, -1, from, to);
			}
		}
		if (!STAGE_MODE && !lp_game.demo) {
			// WinBox(2) (a task after the mode's): its frame, and the
			// mode's state-5 poll (sub_0603E8A4(0)) once it is gone
			int mx, my, mw, mh;

			LP_WinBoxFrame(&in);
			if (game.menu_open && !LP_WinBoxBusy())
				sh_classic_menu_closed(&game);
			// its picture lives in the board image; recomposed when it changes
			if (LP_WinBoxDirty(&mx, &my, &mw, &mh))
				ComposeRect(mx, my, mw, mh);
		}
		if (game.board_hidden != prev_hidden) {
			// the drawer's +0x59: the board hidden for a flight, or back
			// (its cells may all have moved meanwhile)
			prev_hidden = game.board_hidden;
			restarted = 1;
		}
		if (LP_PadMouse() != prev_mouse) {
			// the PAUSE button comes and goes with the mouse
			prev_mouse = (uint8_t) LP_PadMouse();
			ComposeRect(PB_BX, PB_BY, PB_BW, PB_BH);
		}
		if (game.face_down != prev_face_down) {
			// Great Wall turns every tile over under its pause and
			// TryAgain boards; the board's close recomposes before its
			// result reaches the mode, so the turn back is drawn here
			// (2026-11-15 report: the wall stayed face down after RESUME)
			prev_face_down = game.face_down;
			ComposeAll();
		}
		for (i = 0; i < game.nevents; ++i)
			if (game.events[i].type == SH_EV_DELFX) {
				int x, y;

				CellPos((unsigned) game.events[i].cell, &x, &y);
				DelFxStart(x + CROP_X, y);
			} else if (game.events[i].type == SH_EV_HITMARK) {
				HitFxStart(game.events[i].cell, game.events[i].a, game.events[i].arg);
			}
		for (i = 0; i < game.nevents; ++i)
			if (game.events[i].type == SH_EV_REVEAL) {
				int8_t from[3], to[3] = { 0, 0, 0 };
				int k;

				for (k = 0; k < 3; ++k)
					from[k] = (int8_t) tint_off[k];
				LP_ColRampStart(&ramp, game.events[i].arg, -1, -1, from, to);
				if (STAGE_MODE)
					ClearStart();
			}
		ClearFrame(&in);

		// What changed on the board this frame, and the rectangles it
		// touches: a tile placed (the build-up) or removed (a match's
		// 12-frame death ended) is a tile whose cell changed; a selection
		// made or cleared is that tile. A dying tile is drawn unchanged, so
		// nothing happens until its removal.
		if (restarted) {
			// The board emptied for the rebuild (TryAgain): the image
			// recomposed once, the change tracking resynchronised.
			for (i = 0; i < SH_TILES; ++i)
				prev_cell[i] = game.board.tile[i].cell;
			prev_sel = 0;
			prev_hint = 0;
			TintReset();
			ComposeAll();
		}
		{
			// Many tiles moved at once (a scatter pass trades all their
			// places, the piles' return): one visibility pass over the
			// grid and one full recompose give the same image as a local
			// pass and a tile's recompose per tile, at a fraction of the
			// cost -- 288 of each made the scatter's frames a second
			// long on the console (2026-11-15 profile).
			unsigned moved = 0;

			for (i = 0; i < SH_TILES; ++i)
				if (game.board.tile[i].cell != prev_cell[i])
					++moved;
			if (moved > 8) {
				if (game.mode == 0)
					sh_board_visibility(&game.board);
				for (i = 0; i < SH_TILES; ++i)
					prev_cell[i] = game.board.tile[i].cell;
				ComposeAll();
			}
		}
		if (game.mode == 0)
			for (i = 0; i < SH_TILES; ++i)
				if (game.board.tile[i].cell != prev_cell[i]) {
					if (prev_cell[i] >= 0)
						sh_board_visibility_near(&game.board, (unsigned) prev_cell[i]);
					if (game.board.tile[i].cell >= 0)
						sh_board_visibility_near(&game.board, (unsigned) game.board.tile[i].cell);
				}
		{
			// The playing sequences: a tile recomposes on the frames its
			// entry changes (entries last several frames). Past twelve
			// changing in one frame (the debug clear's forty) one pass is
			// cheaper. Before 2026-11-16 any frame with over four playing
			// recomposed the whole board, every frame, whether an entry
			// changed or not: Beijing's opening removals cost 470 ms a
			// frame on the console.
			unsigned changing = 0;

			for (i = 0; i < SH_TILES; ++i)
				if (game.board.tile[i].cell >= 0 && game.board.tile[i].playing &&
				    game.board.tile[i].cell == prev_cell[i] && game.board.tile[i].seq_index != prev_seq[i])
					++changing;
			for (i = 0; i < SH_TILES; ++i) {
				int16_t c = game.board.tile[i].cell;
				int16_t seq_now = game.board.tile[i].playing ? game.board.tile[i].seq_index : -1;

				if (c != prev_cell[i]) {
					if (prev_cell[i] >= 0)
						ComposeTile((unsigned) prev_cell[i]);
					if (c >= 0)
						ComposeTile((unsigned) c);
					prev_cell[i] = c;
				} else if (c >= 0 && game.board.tile[i].playing && changing <= 12) {
					if (game.board.tile[i].seq_index != prev_seq[i])
						ComposeTile((unsigned) c);
				} else if (c >= 0 && game.mode == 1 && (game.board.cell[c].state & 0x38) >= GW_ST_FALL) {
					ComposeTile((unsigned) c);      // a fall or slide's sub-step
				}
				prev_seq[i] = seq_now;
			}
			if (changing > 12)
				ComposeAll();
		}
		if (game.mode == 2) {
			// the slides: every cell whose state, sub-step or face changed
			// (a block of tiles and the slots at its ends), as one
			// rectangle past a few
			int n = 0, x0 = 0, y0 = 0, x1 = 0, y1 = 0;

			for (i = 0; i < BJ_GRID; ++i) {
				uint16_t now = (uint16_t) ((game.board.cell[i].state << 8) | game.bj_sub[i]) ^ (uint16_t) (game.board.cell[i].face << 4);
				int px, py;

				if (now == prev_bj[i])
					continue;
				prev_bj[i] = now;
				if (BJ_ROW(i) < 0 || BJ_ROW(i) >= BJ_ROWS || BJ_COL(i) < 0 || BJ_COL(i) >= BJ_COLS)
					continue;
				BjCellPos(i, &px, &py);
				if (n == 0) {
					x0 = px;
					y0 = py;
					x1 = px;
					y1 = py;
				} else {
					if (px < x0) x0 = px;
					if (py < y0) y0 = py;
					if (px > x1) x1 = px;
					if (py > y1) y1 = py;
				}
				++n;
				if (n <= 4)
					ComposeTile(i);
			}
			if (n > 4)
				ComposeRect(x0 - 8 - 10 - 8, y0 - 12 - 10 - 8, x1 - x0 + 24 + 20 + 16, y1 - y0 + 28 + 20 + 16);
			if (game.bj_border != prev_border) {
				prev_border = game.bj_border;
				ComposeAll();
			}
		}
		// Hints lit or cleared, or the boxes' counts changed: the whole
		// board (many tiles change tint) or the box rows.
		if (game.hint_lit != prev_hint || (game.hint_lit && game.hint_req == 0 && hint_served)) {
			prev_hint = game.hint_lit;
			TintReset();
			ComposeAll();
		}
		hint_served = 0;
		if (STAGE_MODE && (game.help != prev_help || game.back != prev_back)) {
			prev_help = game.help;
			prev_back = game.back;
			ComposeRect(HELP_X, HELP_Y, 64, 16);
		}
		sel = game.board.player[0].selected;
		if (sel != prev_sel) {
			if (!sel && !game.hint_lit)
				TintReset();
			if (prev_sel && game.board.tile[prev_sel - 1].cell >= 0)
				ComposeTile((unsigned) game.board.tile[prev_sel - 1].cell);
			if (sel && game.board.tile[sel - 1].cell >= 0)
				ComposeTile((unsigned) game.board.tile[sel - 1].cell);
			prev_sel = sel;
		}
		if (game.board.left != prev_left) {
			// The count text: three cells at (LEFT_COL, LEFT_ROW).
			ComposeRect(LEFT_COL * 8 - CROP_X, LEFT_ROW * 8, 24, 8);
			prev_left = game.board.left;
		}

		// The game over's zooming letters are the same kind of frame (most
		// of the screen rewritten, 60 ms and more on the console, 2026-11-15
		// profile) and take no input: their 330 frames keep the clock too.
		if (game.flight.active || (over.active && !over.done)) {
			uint32_t now = LP_ClockMS();

			if (flight_ms == 0)
				flight_ms = now;
			flight_ms += (frame % 3) ? 17 : 16;
			if (flight_ms + 16 < now && flight_skipped < 7) {
				++flight_skipped;
				LP_PROF_FLAG(LP_PF_SKIP);
				continue;                    // behind: another logic frame before a draw
			}
			flight_skipped = 0;
		} else
			flight_ms = 0;

#ifdef LP_DEBUG_FRAME
		uint32_t work_t1 = LP_ClockMS();
#endif
		LP_ProfMark(LP_PH_LOGIC);
		LP_FbClear();
		LP_ProfMark(LP_PH_CLEAR);
#ifdef LP_DEBUG_FRAME
		uint32_t work_t2 = LP_ClockMS();
#endif
		// The burst (bucket 2) lies under the cursor (NBG0 above the sprites).
		DelFxFrame();
		HitFxFrame();
		if (STAGE_MODE)
			ScoreFxFrame();
#ifdef LP_DEBUG_CLEAR
		if (clear.active) {
			// the clear's frame counter as a bar (t / 4 px) at the top left
			uint8_t *dbg = LP_Fb();
			int k;

			for (k = 0; k < (int) (clear.t / 4) && k < LP_FB_W; ++k)
				dbg[2 * LP_FB_W + k] = dbg[3 * LP_FB_W + k] = PAL_WHITE;
			LP_FbTouch(0, 2, LP_FB_W, 2);
		}
#endif
		FlightDraw();                        // PaiMove's tiles, in the tiles' place
		// Bucket 6 (the Message) lives in the board image; its state runs here.
		MessageFrame();
		ClearDraw();
		Cursor();
		if (lp_game.demo)
			DemoMessDraw();
		OverDraw();                          // the letters: priority 7, above everything
		if (menu.up)
			LP_PtrDraw();                    // the boards park the hand: the pointer works them
#ifdef LP_DEBUG_INPUT
		// S = the mode's state, E = the menu busy, A = the board image's
		// compositions, P = the pick flag, DX = the frame counter
		LP_InputDebugCursor(game.cursor.x >> 16, game.cursor.y >> 16, (int) game.state, LP_WinBoxBusy(),
		                    (int) (dbg_composes & 0xFF), game.cursor.in.picking, (int) (frame & 0xFF));
		LP_InputDebugDraw();
#endif
#ifdef LP_DEBUG_FRAME
		// Two rows of 8 bits at the top left (build with
		// CFLAGS_EXTRA=-DLP_DEBUG_FRAME): ms per loop iteration and ms of
		// the game + compose section, each averaged over 16 iterations.
		{
			// Rows: ms per loop; ms of game + HUD logic (to the clear); ms of
			// the clear; ms of the draws after it (each averaged over 16).
			static uint32_t last_ms, acc[4], n, show[4];
			uint32_t now = LP_ClockMS();
			int k, bx, by, row;
			uint8_t *fb = LP_Fb();

			if (last_ms) {
				acc[0] += now - last_ms;
				acc[1] += work_t1 - work_t0;
				if (clear.active) {
					acc[2] += dbg_ms_dissolve;
					acc[3] += dbg_ms_rest;
				} else
				{
					acc[2] += work_t2 - work_t1;
					acc[3] += now - work_t2;
				}
				if (++n == 16) {
					for (row = 0; row < 4; ++row) {
						show[row] = acc[row] / 16;
						acc[row] = 0;
					}
					n = 0;
				}
			}
			last_ms = now;
			for (row = 0; row < 4; ++row)
				for (k = 0; k < 8; ++k)
					for (by = 0; by < 6; ++by)
						for (bx = 0; bx < 6; ++bx)
							fb[(row * 8 + by) * LP_FB_W + k * 8 + bx] = ((show[row] >> (7 - k)) & 1) ? 94 : 1;
			LP_FbTouch(0, 0, 64, 32);
		}
#endif
#ifdef LP_DEBUG_PICK
		{
			// Diagnostic blocks at the top left (build with
			// -DLP_DEBUG_PICK): pick pressed this frame, pick held, a
			// selection standing, the game state, and latches around the
			// press. Remember the emulator boots for several seconds: a
			// press before the build-up ends is ignored by design.
			uint8_t *fb = LP_Fb();
			int bx, by, k;
			static int seen_press, seen_hit, seen_pickres, seen_sel_ev, seen_cell, seen_free;
			static uint32_t press_frame;
			static int lost_after;
			int flags[10];

			if (in.pick == 0) {
				int cell = sh_board_hit(&game.board, game.cursor.in.x >> 16, game.cursor.in.y >> 16);

				seen_press = 1;
				if (cell >= 0) {
					seen_hit = 1;
					seen_cell = game.board.player[0].selected != 0;
					seen_free = game.nevents && game.events[0].type == SH_EV_SE && game.events[0].arg == 0x13;
					seen_sel_ev = game.nevents && game.events[0].type == SH_EV_MESSAGE;
				}
				seen_pickres = game.nevents != 0;
				press_frame = frame;
				lost_after = 0;
			}
			if (press_frame && !lost_after && game.board.player[0].selected == 0)
				lost_after = (int) (frame - press_frame);
			flags[7] = seen_sel_ev;
			flags[8] = seen_cell;
			flags[9] = seen_free;
			flags[0] = in.pick == 0;
			flags[1] = in.pick > 0;
			flags[2] = game.board.player[0].selected != 0;
			flags[3] = game.state == SH_CL_PLAY;
			flags[4] = seen_press;
			flags[5] = seen_hit;
			flags[6] = seen_pickres;
			for (k = 0; k < 10; ++k)
				for (by = 0; by < 8; ++by)
					for (bx = 0; bx < 8; ++bx)
						fb[by * LP_FB_W + k * 10 + bx] = flags[k] ? 1 : 2;
			// Second row: lost_after as 8 bits, MSB first.
			for (k = 0; k < 8; ++k)
				for (by = 10; by < 18; ++by)
					for (bx = 0; bx < 8; ++bx)
						fb[by * LP_FB_W + k * 10 + bx] = ((lost_after >> (7 - k)) & 1) ? 1 : 2;
			LP_FbTouch(0, 0, 100, 18);
		}
#endif
#ifdef LP_PROFILE
		{
			// What this frame was doing, for the profile's buckets.
			static int32_t prof_cx, prof_cy;

			if (game.cursor.x != prof_cx || game.cursor.y != prof_cy)
				LP_PROF_FLAG(LP_PF_MOVE);
			prof_cx = game.cursor.x;
			prof_cy = game.cursor.y;
			if (!(message.hidden || message.msg < 0 || over.active))
				LP_PROF_FLAG(LP_PF_MESSAGE);
			if (game.menu_open || game.state == SH_CL_MENU ||
			    (game.state >= SH_CL_RESET && game.state <= SH_CL_PAUSED))
				LP_PROF_FLAG(LP_PF_MENU);
			if (fade_a.active || fade_b.active)
				LP_PROF_FLAG(LP_PF_FADE);
			if (game.state == SH_CL_BUILDUP)
				LP_PROF_FLAG(LP_PF_BUILDUP);
			if (over.active)
				LP_PROF_FLAG(LP_PF_OVER);
			if (bonus.active)
				LP_PROF_FLAG(LP_PF_BONUS);
			if (clear.active)
				LP_PROF_FLAG(LP_PF_CLEAR);
			if (game.flight.active || game.state == SH_CL_SHUFFLE_OUT ||
			    game.state == SH_CL_SHUFFLE_BACK || game.state == SH_CL_SCATTER)
				LP_PROF_FLAG(LP_PF_FLIGHT);
		}
#endif
		LP_VideoPresent();
		if (lp_game.demo && demo.exiting && !fade_a.active && !fade_b.active) {
			// 0x0602D702: the count up, sub_0602D774 (the flag off), the
			// callback: the ranking's table (RankMain(0)) or the title
			lp_game.demo = 0;
			lp_game.demo_count++;
			lp_game.new_rank = 0;
			return demo.next;
		}
		if (leave_next && !fade_a.active && !fade_b.active)
			return leave_next;           // sub_0603348E from the free-mode menu, after its fade
		if (STAGE_MODE) {
		// sub_06033270 after the clear's exit fade: the score carried, the
		// stage advanced (sub_0603339E: 0x0609E5B8 += 1), the map next;
		// stage 29 the ending; the ranking's name entry after a game over.
		if (clear.exit_on && !fade_a.active && !fade_b.active) {
			// sub_060336F8: the score, the stocks and the TOP score
			// carried into the next stage
			lp_game.score = score.value;
			lp_game.help = game.help;
			lp_game.back = game.back;
			lp_game.top = top.value;
			lp_game.stage = (uint16_t) (stage + 1);
			// sub_060333B2: the stage advanced, the ending (EndMain_reg)
			return stage >= 29 ? LP_NEXT_END : LP_NEXT_MAP;
		}
		if (over.done) {
			// sub_0603336E: the scores saved, the ranking updated
			// (sub_0603360C), RankMain with the naming
			lp_game.score = score.value;
			LP_GameRankInsert();
			return LP_NEXT_RANK;
		}
		}
	}
}


