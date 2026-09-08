//
// Shanghai: Triple Threat for the Casio Loopy
//
// SCENE=classic: the Classic free-mode board on the Loopy with the
// original's art (src/sh_gen/sh_game.h), driven by the core
// (src/classic.c) at one game frame per V-blank.
//
// Composition (the original's layers, docs/gfx_engine.md section 4):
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

#ifdef LP_SCENE_classic

#include <string.h>

#include "loopy.h"

#include "lp_platform.h"
#include "lp_clock.h"
#include "lp_input.h"
#include "lp_video.h"
#include "lp_lz.h"
#include "lp_pad.h"
#include "lp_palfx.h"
#include "lp_sfx.h"
#include "lps.h"
#include "lps_seq.h"
#if __has_include("sh_audio.h")
#include "sh_audio.h"
#endif
int LP_SoundUp(void);

#include "classic.h"
#include "sh_layouts.h"
#include "sh_assets.h"
#include "sh_game.h"

static sh_classic_t game;

// Unpacked art.
static uint8_t pic[SH_ST_W * SH_ST_H];             // the photograph, 320x240
static uint8_t tiles[65536];                       // the tile style's sheet
static uint8_t cursor_cells[58752];                // the cursor frames
static uint8_t frame_cells[25984];                 // the NBG2 8x8 cells
static uint8_t delfx_pix[SH_DELFX_RAW_MAX];        // the style's removal-burst frames
static uint8_t shadow_pix[SH_SHADOW_RAW];          // the shadow pieces
static uint8_t msg_pix[SH_MSG_RAW];                // the Message task's sprites
#ifdef LP_MODE_stage
static uint8_t garc_bar[64];                       // CG_GARC definition 31, the timer bar's cell
// StageBoard's art: the plate (definition 0x2D, 224x64), the stage's glyphs
// (32x32 each, up to five), STAGE (0x40, 40x16) and two digits (0x35.., 8x16)
// -- unpacked from the per-definition GARC blobs for the intro only.
static uint8_t board_plate[224 * 64];
static uint8_t board_glyph[5][32 * 32];
static uint8_t board_word[40 * 16];
static uint8_t board_digit[2][8 * 16];

static uint8_t scorefx_pix[SH_SCOREFX_RAW];        // ScoreEffect's numbers
// The stage game's HUD records (docs/hud_timer.md, docs/hud_score.md) and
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
} lp_scorefx_t;
#define SCOREFX_MAX 8
static lp_scorefx_t scorefx[SCOREFX_MAX];
static uint8_t mask_colour;    // the entry nearest CRAM 0x21F: the track, the boards' backdrop
static void HudCells(void);
static void StageBoardFrame(void);
static void PauseBoardOpen(void);
static int PauseBoardFrame(const sh_cursor_in_t *in);
static void PauseBoardDraw(void);
#define STAGE_MODE 1
#else
#define STAGE_MODE 0
#endif
// The composed board: photo + text + tiles, the framebuffer's restore image.
static uint8_t board_img[LP_FB_W * LP_FB_H];

static int style;      // the tile style 0x0609E5A0
static int stage;      // the stage 0x0609E5B8 - 1 mod 30
static int pic_index;  // the picture: the free mode's table entry 0x060A0E61

// The picture's tint (docs/gfx_engine.md "Fades"): the offsets applied to
// the photograph's palette entries, and the ramp that changes them.
static lp_colramp_t ramp;
static int tint_off[3];
// The scene's colour-offset fades (VDP2 COxR, docs/gfx_engine.md "Fades"):
// set A over the sprites and NBGs (every entry but the photograph's), set
// B over RBG0 (the photograph). Both start at -31 (the scene comes up
// black) and ramp to 0 on GameMain's clock (docs/game.md "GameMain").
static lp_colramp_t fade_a, fade_b;
static int off_a[3] = { -31, -31, -31 }, off_b[3] = { -31, -31, -31 };
static uint32_t gm_frame;      // GameMain +0x16
static int hud_on;             // sub_06032A40 has run: LeftPai draws
static uint8_t stage_board_on; // StageBoard is up (GameMain frames 3..140 of the stage game)
// The selection tint (docs/assets.md 6): a tinted face is drawn through
// the reserve [SH_PAL_TINT_BASE, +SH_PAL_TINT_N) -- each of its colours
// gets a copy with the flat offset (the mean of the gouraud table's four
// keys, minus 16) -- via a LUT over the tile region. The copies are kept
// while any tinted tile is on screen and dropped when none is.
// The current palette, and the shadow LUT over it (docs/assets.md 7): the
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

	half_lut[0] = 0;
	for (i = 1; i < 256; ++i) {
		int r = ((cur_pal[i] >> 10) & 31) / 2, g = ((cur_pal[i] >> 5) & 31) / 2, b = (cur_pal[i] & 31) / 2;
		unsigned best = 0, bestd = ~0u;

		for (j = 1; j < 256; ++j) {
			int dr = ((cur_pal[j] >> 10) & 31) - r, dg = ((cur_pal[j] >> 5) & 31) - g, db = (cur_pal[j] & 31) - b;
			unsigned d = (unsigned) (dr * dr + dg * dg + db * db);

			if (d < bestd) {
				bestd = d;
				best = j;
			}
		}
		half_lut[i] = (uint8_t) best;
	}
}

static uint8_t tint_lut[256];   // tile index -> reserve entry (0 = unassigned)
static unsigned tint_used;      // copies assigned
static int tint_off[3];         // the current table's flat offset
static uint16_t reserve_base[SH_PAL_TINT_N];   // each copy's colour before offset A

static uint16_t cur_pal_base(unsigned i)
{
	if (i >= SH_PAL_TINT_BASE && i < SH_PAL_TINT_BASE + SH_PAL_TINT_N)
		return reserve_base[i - SH_PAL_TINT_BASE];
	return sh_game_pal[style][pic_index][i];
}

// The photograph's entries: the CRAM tint, then colour offset B.
static void PhotoPalette(void)
{
	unsigned i;

	for (i = SH_PAL_PHOTO_BASE; i < 256; ++i) {
		uint16_t c = LP_ColOffset(sh_game_pal[style][pic_index][i], tint_off[0], tint_off[1], tint_off[2]);

		PalSet(i, LP_ColOffset(c, off_b[0], off_b[1], off_b[2]));
	}
}

// Everything else: colour offset A over the palette (the tint reserve's
// copies included, from their untinted sources).
static void LayerPalette(void)
{
	unsigned i;

	for (i = 1; i < SH_PAL_PHOTO_BASE; ++i) {
		uint16_t c = cur_pal_base(i);

		PalSet(i, LP_ColOffset(c, off_a[0], off_a[1], off_a[2]));
	}
}

// HFIT=crop (docs/assets.md 1): the 320-wide screen shown from x = 34.
// The board's faces span 264 px on 32-column layouts (cells at
// originX + col*8, faces 8 left of that), so those lose 4 px a side.
#define CROP_X 34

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
	if (tint_used < SH_PAL_TINT_N) {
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
// the entry nearest half its colour (docs/assets.md 7).
static void BlitShadow(const sh_def_t *d, int x, int y)
{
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
}

// The tinted face: gouraud table `table`'s flat offset (docs/assets.md 6).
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
	// composition falls to the nearest copies of the first (docs/assets.md 6).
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

// --- the tiles (sub_0603F962's output per tile, docs/rules.md) -----------------

static void CellPos(unsigned c, int *x, int *y)
{
	const sh_board_t *b = &game.board;
	int layer = (int) ((c - SH_GRID_ORIGIN) / SH_GRID_LAYER);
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

static void Tile(unsigned c)
{
	const sh_board_t *b = &game.board;
	const sh_cell_t *k = &b->cell[c];
	const sh_tile_t *t = &b->tile[k->face - 1];
	unsigned vis = t->vis;
	int cell = game.face_down ? sh_tile_face[style][147].cell : sh_tile_face[style][k->face].cell;
	int x, y, e;

	CellPos(c, &x, &y);
	if (vis & 0x10) {
		// The drawer's gouraud table by state bits 7-6 (docs/hints_undo.md
		// 1): 2 = selected by P1 -> table 0; 1 = hint-lit -> table 2 when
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
					Tile(c);
			}
	}
}

// Everything within the clip, in layer order.
static void ComposeClip(void)
{
	Photo();
	TilesLeft();
#ifdef LP_MODE_stage
	HudCells();
#endif
	Board();
#ifdef LP_MODE_stage
	StageBoardFrame();                       // bucket 0, on top, while it is up
	PauseBoardDraw();
#endif
}

static void ComposeAll(void)
{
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
	LP_FbBackdrop(board_img);
	LP_FbTouch(clip_x0, clip_y0, clip_x1 - clip_x0, clip_y1 - clip_y0);
}

// The rectangle a tile at cell c can affect: its face (16x20 at (-8,-12)),
// its edges (4 px right and below), and the edges of its neighbours that
// it covers or uncovers (within its own area). 8 px of margin all round.
static void ComposeTile(unsigned c)
{
	int px, py;

	CellPos(c, &px, &py);
	ComposeRect(px - 8 - 8, py - 12 - 8, 16 + 4 + 16, 20 + 4 + 16);
}

// --- PaiDelEffect: the removal burst (docs/game.md) ------------------------------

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

#ifdef LP_MODE_stage
// --- the stage game's HUD (docs/hud_timer.md, docs/hud_score.md) -------------------

// NBG2 cell text at a pixel position (the port's re-laid HUD, docs/assets.md 1).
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

// HelpBox / BackBox (docs/hud_boxes.md 2): NBG2 cells, the labels 0x15 /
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

static void HudCells(void)
{
	char buf[7];

	if (!hud_on)
		return;
	// The HUD lives in rows 16..24 (the score row) and 200..232 (the panel
	// and boxes); a tile's recompose in between need not visit its cells.
	if (clip_y0 >= HUD_ROW_Y + 8 && clip_y1 <= 200)
		return;
	CellRect(0x1E, 8, 25);                  // the TIME panel (Timer_reg)
	CellRect(0x1F, 11, 27);                 // the idle lamp (TimerLamp entry 0x1F)
	HudBoxes();
	TextAt(1, HUD_P1_X, HUD_ROW_Y, "P1");
	sh_format6(score.shown < 0 ? 0 : score.shown, buf);
	TextAt(1, HUD_P1_X + 24, HUD_ROW_Y, buf);
	TextAt(0, HUD_TOP_X, HUD_ROW_Y, "TOP");
	sh_format6(top.shown < 0 ? top.value : top.shown, buf);
	TextAt(0, HUD_TOP_X + 32, HUD_ROW_Y, buf);
}

// --- PauseBoard (docs/hud_boxes.md 4) ----------------------------------------------

// sub_06033098 / task 0x060366B4: the dark backdrop (nine lines of the
// monitor layer's blank cell: 128x72 at cell (12, 10) = px (96, 80)),
// the plate (GARC 0xC, 144x88) at (160, 116), PAUSE (5) at y - 20, the
// items RESUME (7) / QUIT (6) / ORIGINAL MODE (4) at y + 16 / 29 / 42,
// the selected one flashing through palette bank 9 (16 frames on, 16
// off, restarting on a move). Pick -> result sel + 1; Start or cancel
// -> -1. The cursors slide off-screen in 15 frames while it is up and
// back to where they were on resume.
static struct {
	uint8_t up;
	int16_t sel;
	int16_t counter;
	int16_t saved_x, saved_y;
	uint8_t art_ok;
	uint8_t plate[144 * 88];
	uint8_t title[40 * 16];
	uint8_t item[3][104 * 8];       // RESUME (48x8), QUIT (32x8), ORIGINAL MODE (104x8)
	uint8_t item_hi[3][104 * 8];    // the same through bank 9
} pause;
static const uint8_t pause_item_def[3] = { 7, 6, 4 };
static const int8_t pause_item_dy[3] = { 16, 29, 42 };
#define PAUSE_X 160
#define PAUSE_Y0 116
#define BACKDROP_X 96
#define BACKDROP_Y 80
#define BACKDROP_W 128
#define BACKDROP_H 72

static int GarcHiIndex(int def)
{
	int k;

	for (k = 0; k < SH_GARC_HI_N; ++k)
		if (sh_garc_hi_id[k] == def)
			return k;
	return -1;
}

static void PauseBoardLoad(void)
{
	int k;

	if (pause.art_ok)
		return;
	LP_LzUnpack(pause.plate, &sh_garc_lz[0xC]);
	LP_LzUnpack(pause.title, &sh_garc_lz[5]);
	for (k = 0; k < 3; ++k) {
		int hi = GarcHiIndex(pause_item_def[k]);

		LP_LzUnpack(pause.item[k], &sh_garc_lz[pause_item_def[k]]);
		if (hi >= 0)
			LP_LzUnpack(pause.item_hi[k], &sh_garc_hi_lz[hi]);
	}
	pause.art_ok = 1;
}

static void PauseBoardOpen(void)
{
	PauseBoardLoad();
	pause.up = 1;
	pause.sel = 0;
	pause.counter = -1;
	// sub_060373C8(rec, 0, 1): park the cursor -- remember its position
	// (or its slide target if it is sliding), input off, slide off in 15.
	pause.saved_x = (int16_t) (game.cursor.in.sliding ? (game.cursor.tx >> 16) : sh_cursor_px(&game.cursor));
	pause.saved_y = (int16_t) (game.cursor.in.sliding ? (game.cursor.ty >> 16) : sh_cursor_py(&game.cursor));
	sh_cursor_enable(&game.cursor, 0);
	sh_cursor_duration(&game.cursor, 15);
	sh_cursor_slide_off(&game.cursor);
	LP_SfxPlaySe(2);
#ifdef SH_HAVE_AUDIO
	if (LP_SoundUp())
		LPS_MusicPause(1);
#endif
	ComposeAll();
}

// sub_06037514(rec, 0, restore): input on, slide back over 15 frames.
static void PauseBoardClose(int restore)
{
	pause.up = 0;
	if (restore) {
		sh_cursor_enable(&game.cursor, 1);
		sh_cursor_duration(&game.cursor, -15);
		sh_cursor_slide_to(&game.cursor, pause.saved_x, pause.saved_y);
	}
#ifdef SH_HAVE_AUDIO
	if (LP_SoundUp())
		LPS_MusicPause(0);
#endif
	ComposeAll();
}

// The task's frame; returns the board's result (0 while open).
static int PauseBoardFrame(const sh_cursor_in_t *in)
{
	int old = pause.sel, result = 0;

	if (!pause.up)
		return 0;
	pause.counter = (int16_t) ((pause.counter + 1) & 0x7FFF);
	if (pause.counter != 0) {
		if (in->pick == 0) {
			result = pause.sel + 1;
			PauseBoardClose(result != 2);      // QUIT leaves the cursors parked
			LP_SfxPlaySe(0xC);
			return result;
		}
		if (in->start == 0 || in->cancel == 0) {
			PauseBoardClose(1);
			LP_SfxPlaySe(0xF);
			return -1;
		}
	}
	if (in->up == 0 && pause.sel > 0)
		pause.sel--;
	if (in->down == 0 && pause.sel < 2)
		pause.sel++;
	if (pause.sel != old) {
		pause.counter = 0;
		LP_SfxPlaySe(6);
	}
	return 0;
}

// Drawn into the board image (bucket 0 over everything; the flash
// recomposes the items' rows).
static void PauseBoardDraw(void)
{
	const sh_def_t *d;
	int k, r;

	if (!pause.up)
		return;
	// the backdrop: the monitor layer's blank cell, a dark block (its
	// palette entry is the monitor's; near black here -- open)
	for (r = 0; r < BACKDROP_H; ++r) {
		int y = BACKDROP_Y + r;

		if (y >= clip_y0 && y < clip_y1) {
			int x0 = BACKDROP_X - CROP_X, x1 = x0 + BACKDROP_W, x;

			if (x0 < clip_x0) x0 = clip_x0;
			if (x1 > clip_x1) x1 = clip_x1;
			for (x = x0; x < x1; ++x)
				board_img[y * LP_FB_W + x] = mask_colour;
		}
	}
	d = &sh_garc_def[0xC];
	Blit(pause.plate, d->w, d->h, PAUSE_X - CROP_X + d->hx, PAUSE_Y0 + d->hy);
	d = &sh_garc_def[5];
	Blit(pause.title, d->w, d->h, PAUSE_X - CROP_X + d->hx, PAUSE_Y0 - 20 + d->hy);
	for (k = 0; k < 3; ++k) {
		int hi = pause.sel == k && (pause.counter & 0x10) == 0 && GarcHiIndex(pause_item_def[k]) >= 0;

		d = &sh_garc_def[pause_item_def[k]];
		Blit(hi ? pause.item_hi[k] : pause.item[k], d->w, d->h,
		     PAUSE_X - CROP_X + d->hx, PAUSE_Y0 + pause_item_dy[k] + d->hy);
	}
}

// The track (TimerMask: character 65, an 8x8 cell, stretched to 145x4 with
// CMDCOLR 0x2210 -- CRAM entry 0x21F, near black) and the bar (Timer:
// GARC definition 31 stretched to (w+1) x 3), into the framebuffer each
// frame. Nearest sampling stands in for VDP1's distorted-sprite walk.

// The SH-1 divides in software (hundreds of cycles), so the source
// columns are stepped with an accumulator instead of c*8/w per pixel.
static void Stretched(const uint8_t *cell8, int x, int y, int w, int h)
{
	uint8_t *fb = LP_Fb();
	int r, c;
	int x0 = x < 0 ? -x : 0, x1 = x + w > LP_FB_W ? LP_FB_W - x : w;
	int sy = 0, ey = 0;

	for (r = 0; r < h; ++r) {
		const uint8_t *src = cell8 + sy * 8;
		uint8_t *dst = fb + (y + r) * LP_FB_W + x;
		int sx = 0, ex = 0;

		if (y + r >= 0 && y + r < LP_FB_H) {
			for (c = 0; c < x1; ++c) {
				if (c >= x0 && src[sx])
					dst[c] = src[sx];
				ex += 8;
				while (ex >= w) {
					ex -= w;
					++sx;
				}
			}
		}
		ey += 8;
		while (ey >= h) {
			ey -= h;
			++sy;
		}
	}
	LP_FbTouch(x, y, w, h);
}

// StageBoard (docs/hud_boxes.md 3), GameMain frames 3..140: the glyphs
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

static void HudBar(void)
{
	static uint8_t solid[64];

	if (!hud_on || timer.frozen)
		return;
	if (!solid[0])
		memset(solid, mask_colour, sizeof solid);
	Stretched(solid, BAR_X, BAR_Y, 145, 4);
	if (timer.bar_w >= 0 && timer.bar_on)
		Stretched(garc_bar, BAR_X, BAR_Y, timer.bar_w + 1, 3);
}

// ScoreEffect (task 0x06038200): the value sprite rising a quarter pixel
// a frame for 60 frames from the tile's draw point.
static void ScoreFxStart(int points, int x, int y)
{
	int i;

	for (i = 0; i < SCOREFX_MAX; ++i)
		if (!scorefx[i].active) {
			int v = points * 100;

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

static void ScoreFxFrame(void)
{
	int i;

	for (i = 0; i < SCOREFX_MAX; ++i) {
		lp_scorefx_t *e = &scorefx[i];
		const sh_def_t *d;
		int sx, sy, r, c;
		uint8_t *fb = LP_Fb();

		if (!e->active)
			continue;
		e->frames++;
		e->y -= 0x4000;
		d = &sh_scorefx_def[e->def];
		sx = (e->x >> 16) - CROP_X + d->hx;
		sy = (e->y >> 16) + d->hy;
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
		if (e->frames == 60)
			e->active = 0;
	}
}
#endif

// --- Message (docs/hud_boxes.md 1) ---------------------------------------------------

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

static void MessageFrame(void)
{
	const sh_def_t *d;
	int sx, sy, r, c;
	uint8_t *fb = LP_Fb();

	if (message.hidden || message.msg < 0)
		return;
	if (message.time != -1 && (message.counter & 0x3F) == 0) {
		if (--message.time < 0) {
			message.msg = -1;
			message.time = 0;
			return;
		}
	}
	if ((message.counter & 0x30) != 0x30) {
		d = &sh_msg_def[message.msg];
		sx = 160 - CROP_X + d->hx;
		sy = (STAGE_MODE ? 226 : 220) + d->hy;
		for (r = 0; r < d->h; ++r) {
			if (sy + r < 0 || sy + r >= LP_FB_H)
				continue;
			for (c = 0; c < d->w; ++c) {
				uint8_t v = msg_pix[d->off + r * d->w + c];

				if (v && sx + c >= 0 && sx + c < LP_FB_W)
					fb[(sy + r) * LP_FB_W + sx + c] = v;
			}
		}
		LP_FbTouch(sx, sy, d->w, d->h);
	}
	message.counter = (int16_t) ((message.counter + 1) & 0x7FFF);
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

// --- the scene ---------------------------------------------------------------------

void LP_SceneClassic(void)
{
	sh_rng_t rng;
	sh_cursor_in_t in;
	uint32_t frame = 0;
	unsigned i;
	uint8_t prev_left, prev_sel, prev_hint = 0, prev_help = 0, prev_back = 0, hint_served = 0;
	int16_t prev_cell[SH_TILES];

	style = 0;
	// The free mode with 0x0609E5B8 = 0: stage (0 - 1) mod 30 = 29, the
	// board bizhawk/board_dump.lua verified (docs/game.md); its picture is
	// the free-mode table's entry 0x060A0E61 = 0 (ST01, verified by the
	// CRAM dump of bizhawk/nbg2_dump.lua).
#ifdef LP_MODE_stage
	// The stage game at LP_STAGE (0x0609E5B8): the stage table's layout and
	// picture (a bonus stage has none and is not ported: its picture falls
	// back to the first).
	stage = LP_STAGE;
	pic_index = sh_stage_pic[stage] < 0 ? 0 : sh_stage_pic[stage];
	sh_timer_init(&timer, 0);            // option 0x060A0D96 = 0: 3600 frames
	sh_score_init(&score);
	sh_topscore_init(&top, (int32_t) sh_rank_default[0][0].score);   // the mode's ranking table, entry 0
	for (i = 0; i < 148; ++i) {
		faces[i].points = sh_tile_face[style][i].points;
		faces[i].time = sh_tile_face[style][i].time;
	}
#else
	stage = 29;
	pic_index = sh_free_pic[0];
#endif
	TintReset();
	// GameMain frame 0: black (colour offsets A and B at -31), no tint yet.
	for (i = 0; i < 3; ++i)
		tint_off[i] = 0;
	ramp.active = 0;
	fade_a.active = fade_b.active = 0;
	gm_frame = 0;
	hud_on = 0;
	PalSet(0, 0);
	LayerPalette();
	PhotoPalette();
	ShadowLutBuild();
#ifdef LP_MODE_stage
	{
		unsigned best = 1, bestd = ~0u;

		for (i = 1; i < SH_PAL_TILE_BASE; ++i) {
			uint16_t c = sh_game_pal[style][pic_index][i];
			int dr = ((c >> 10) & 31) - 1, dg = (c >> 5) & 31, db = c & 31;
			unsigned d = (unsigned) (dr * dr + dg * dg + db * db);

			if (d < bestd) {
				bestd = d;
				best = i;
			}
		}
		mask_colour = (uint8_t) best;
	}
#endif
	LP_LzUnpack(pic, &sh_st_lz[pic_index]);
	LP_LzUnpack(tiles, &sh_tile_lz[style]);
	LP_LzUnpack(cursor_cells, &sh_game_bg_lz);
	LP_LzUnpack(frame_cells, &sh_game_cells_lz);
	LP_LzUnpack(delfx_pix, &sh_delfx_lz[style]);
	LP_LzUnpack(shadow_pix, &sh_shadow_lz);
	LP_LzUnpack(msg_pix, &sh_msg_lz);
	memset(delfx, 0, sizeof delfx);
#ifdef LP_MODE_stage
	LP_LzUnpack(garc_bar, &sh_garc_lz[31]);
	StageBoardInit();
	stage_board_on = 0;
	LP_LzUnpack(scorefx_pix, &sh_scorefx_lz);
	memset(scorefx, 0, sizeof scorefx);
#endif

	LP_PadHoldInit();
	// GameMain's registration (sub_06032494) starts the stage's song:
	// StageBgm(stage) -- the free mode plays for its stage 0x0609E5B8 = 0.
	LP_SfxInit();
	LP_SfxPlayBgm(LP_SfxStageSong(STAGE_MODE ? (unsigned) stage : 0));
	// Seed 0 as main does, advanced LP_SCENE_FROM draws (376 reproduces
	// the board verified under BizHawk, docs/game.md).
	sh_rng_seed(&rng, 0);
	{
		int n;

		for (n = 0; n < LP_SCENE_FROM; ++n)
			(void) sh_rng_next(&rng);
	}
	// GameMain's registration (frame 0): the cursor slides in; the Classic
	// task itself registers at sub_06032A40 (frame 100): the deal and the
	// build-up (sh_classic_register below).
	sh_classic_start(&game, sh_layout_classic[stage], &rng, 2, !STAGE_MODE);
#ifdef LP_MODE_stage
	sh_classic_hud(&game, &timer, &score, &top);
	sh_classic_faces(&game, faces);
	{
		// The cursor-over rectangles in the original's screen pixels: the
		// boxes as the port lays them (x = 2 of the 256 screen = 36), the
		// reset lamp where the original has it (cells 11..12, rows 27..28).
		sh_rect_t help = { HELP_X + CROP_X, HELP_Y, HELP_X + CROP_X + 56, HELP_Y + 8 };
		sh_rect_t back = { HELP_X + CROP_X, BACK_Y, HELP_X + CROP_X + 56, BACK_Y + 8 };
		sh_rect_t lamp = { 88, 216, 104, 232 };

		sh_classic_boxes(&game, help, back, lamp);
	}
#endif
	ComposeAll();
	prev_left = game.board.left;
	prev_sel = game.board.player[0].selected;
	for (i = 0; i < SH_TILES; ++i)
		prev_cell[i] = game.board.tile[i].cell;

	for (;;) {
		uint8_t sel;

#ifdef LP_DEBUG_FRAME
		uint32_t work_t0 = LP_ClockMS();
#endif
		LP_PadHoldFrame();
		LP_PadCursorIn(&in);
		game.cursor.in.device = (uint8_t) (LP_PadMouse() ? 1 : 0);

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
				// (0x0609E58E == 1, docs/stage_clear.md; the free mode and
				// stage 1 measured (-15, -4, -15) under BizHawk).
				for (i = 0; i < 3; ++i)
					to[i] = sh_tint[0][i];
				LP_ColRampStart(&ramp, 1, -1, -1, zero, to);
			}
			// The stage game reaches sub_06032A40 through WaitEveExec(0x1E)
			// from frame 0x6E (its AutoColMixSet(0x8000, 0x1E, -1, 0x1F)
			// ramps the StageBoard's sprite group, not ported yet).
			if (gm_frame == (STAGE_MODE ? 0x6E + 0x1E : 0x64)) {
				hud_on = 1;
				stage_board_on = 0;              // GameMain +0x64: the board kills itself
				sh_classic_register(&game);
			}
			if (gm_frame == (STAGE_MODE ? 0x6E + 0x1E : 0x64) + 0x32)
				sh_classic_go(&game);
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
				ShadowLutBuild();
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
		sh_classic_frame(&game, &in, frame++);

#ifdef LP_MODE_stage
		// The HUD tasks' frames (Eve pool order: after the mode task).
		sh_timer_frame(&timer, gm_frame);
		if (timer.beep >= 0)
			LP_SfxBeep(timer.beep);
		sh_score_frame(&score);
		sh_topscore_frame(&top, &score);
		if (hud_on && (score.dirty || top.dirty))
			ComposeRect(0, HUD_ROW_Y, LP_FB_W, 8);
		for (i = 0; i < game.nevents; ++i)
			if (game.events[i].type == SH_EV_SCOREFX) {
				int x, y;

				CellPos((unsigned) game.events[i].cell, &x, &y);
				ScoreFxStart(game.events[i].arg, x + CROP_X, y);
			}
#endif
#ifdef LP_MODE_stage
		// The pause board's task, and the selected item's flash.
		if (pause.up) {
			int16_t before = pause.counter, sel_before = pause.sel;
			int result = PauseBoardFrame(&in);

			if (result)
				sh_classic_unpause(&game, result);
			else if (((before & 0x10) != (pause.counter & 0x10)) || sel_before != pause.sel)
				ComposeRect(PAUSE_X - CROP_X - 56, PAUSE_Y0 + 12, 112, 36);
		}
#endif
		for (i = 0; i < game.nevents; ++i) {
			const sh_event_t *e = &game.events[i];

			if (e->type == SH_EV_MESSAGE)
				MessageSet(e->arg, e->cell);
			else if (e->type == SH_EV_SE)
				LP_SfxPlaySe(e->arg);
			else if (e->type == SH_EV_BGM)
				LP_SfxPlayBgm(e->arg);
#ifdef LP_MODE_stage
			else if (e->type == SH_EV_PAUSE)
				PauseBoardOpen();
#endif
		}
		for (i = 0; i < game.nevents; ++i)
			if (game.events[i].type == SH_EV_DELFX) {
				int x, y;

				CellPos((unsigned) game.events[i].cell, &x, &y);
				DelFxStart(x + CROP_X, y);
			}
		for (i = 0; i < game.nevents; ++i)
			if (game.events[i].type == SH_EV_REVEAL) {
				int8_t from[3], to[3] = { 0, 0, 0 };
				int k;

				for (k = 0; k < 3; ++k)
					from[k] = (int8_t) tint_off[k];
				LP_ColRampStart(&ramp, game.events[i].arg, -1, -1, from, to);
			}

		// What changed on the board this frame, and the rectangles it
		// touches: a tile placed (the build-up) or removed (a match's
		// 12-frame death ended) is a tile whose cell changed; a selection
		// made or cleared is that tile. A dying tile is drawn unchanged
		// (docs/rules.md), so nothing happens until its removal.
		for (i = 0; i < SH_TILES; ++i)
			if (game.board.tile[i].cell != prev_cell[i]) {
				if (prev_cell[i] >= 0)
					sh_board_visibility_near(&game.board, (unsigned) prev_cell[i]);
				if (game.board.tile[i].cell >= 0)
					sh_board_visibility_near(&game.board, (unsigned) game.board.tile[i].cell);
			}
		for (i = 0; i < SH_TILES; ++i) {
			int16_t c = game.board.tile[i].cell;

			if (c != prev_cell[i]) {
				if (prev_cell[i] >= 0)
					ComposeTile((unsigned) prev_cell[i]);
				if (c >= 0)
					ComposeTile((unsigned) c);
				prev_cell[i] = c;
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
#ifdef LP_MODE_stage
		if (game.help != prev_help || game.back != prev_back) {
			prev_help = game.help;
			prev_back = game.back;
			ComposeRect(HELP_X, HELP_Y, 64, 16);
		}
#endif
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

#ifdef LP_DEBUG_FRAME
		uint32_t work_t1 = LP_ClockMS();
#endif
		LP_FbClear();
#ifdef LP_DEBUG_FRAME
		uint32_t work_t2 = LP_ClockMS();
#endif
		// The burst (bucket 2) lies under the cursor (NBG0 above the sprites).
		DelFxFrame();
#ifdef LP_MODE_stage
		HudBar();
		ScoreFxFrame();
#endif
		// Bucket 6: above the tiles' buckets, under the cursor's NBG0.
		MessageFrame();
		Cursor();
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
				acc[2] += work_t2 - work_t1;
				acc[3] += now - work_t2;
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
		LP_VideoPresent();
	}
}

#endif
