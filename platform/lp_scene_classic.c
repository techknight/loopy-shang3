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
// The composed board: photo + text + tiles, the framebuffer's restore image.
static uint8_t board_img[LP_FB_W * LP_FB_H];

static int style;      // the tile style 0x0609E5A0
static int stage;      // the stage 0x0609E5B8 - 1 mod 30
static int pic_index;  // the picture: the free mode's table entry 0x060A0E61

// The picture's tint (docs/gfx_engine.md "Fades"): the offsets applied to
// the photograph's palette entries, and the ramp that changes them.
static lp_colramp_t ramp;
static int tint_off[3];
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

static void PhotoPalette(void)
{
	unsigned i;

	for (i = SH_PAL_PHOTO_BASE; i < 256; ++i)
		PalSet(i, LP_ColOffset(sh_game_pal[style][pic_index][i],
		                       tint_off[0], tint_off[1], tint_off[2]));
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

		PalSet(e, want);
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
		if (k->state & SH_ST_SEL)
			BlitDefTinted(tiles, &sh_tile_def_a[cell], x, y, 0);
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
// below it and a higher layer covers a lower.
static void Board(void)
{
	int layer, row, col;

	sh_board_visibility(&game.board);
	for (layer = 0; layer < SH_LAYERS; ++layer)
		for (row = 0; row < SH_LAYOUT_ROWS; ++row)
			for (col = 0; col < SH_LAYOUT_COLS; ++col) {
				unsigned c = SH_CELL(layer, row, col);

				if (game.board.cell[c].face)
					Tile(c);
			}
}

// Everything within the clip, in layer order.
static void ComposeClip(void)
{
	Photo();
	TilesLeft();
	Board();
}

static void ComposeAll(void)
{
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
	uint8_t prev_left, prev_sel;
	int16_t prev_cell[SH_TILES];

	style = 0;
	// The free mode with 0x0609E5B8 = 0: stage (0 - 1) mod 30 = 29, the
	// board bizhawk/board_dump.lua verified (docs/game.md); its picture is
	// the free-mode table's entry 0x060A0E61 = 0 (ST01, verified by the
	// CRAM dump of bizhawk/nbg2_dump.lua).
	stage = 29;
	pic_index = sh_free_pic[0];
	for (i = 0; i < 256; ++i)
		PalSet(i, sh_game_pal[style][pic_index][i]);
	TintReset();
	// The play-time tint, sh_tint[mode] in the free mode (sub_06033B60(1)
	// at GameMain frame 0x1E, under the fade-in from black -- the port
	// starts tinted; the fade-in comes with the scene flow).
	for (i = 0; i < 3; ++i)
		tint_off[i] = sh_tint[0][i];
	PhotoPalette();
	ramp.active = 0;
	ShadowLutBuild();
	LP_LzUnpack(pic, &sh_st_lz[pic_index]);
	LP_LzUnpack(tiles, &sh_tile_lz[style]);
	LP_LzUnpack(cursor_cells, &sh_game_bg_lz);
	LP_LzUnpack(frame_cells, &sh_game_cells_lz);
	LP_LzUnpack(delfx_pix, &sh_delfx_lz[style]);
	LP_LzUnpack(shadow_pix, &sh_shadow_lz);
	memset(delfx, 0, sizeof delfx);

	LP_PadHoldInit();
	// Seed 0 as main does, advanced LP_SCENE_FROM draws (376 reproduces
	// the board verified under BizHawk, docs/game.md).
	sh_rng_seed(&rng, 0);
	{
		int n;

		for (n = 0; n < LP_SCENE_FROM; ++n)
			(void) sh_rng_next(&rng);
	}
	sh_classic_start(&game, sh_layout_classic[stage], &rng, 2, 1);
	ComposeAll();
	prev_left = game.board.left;
	prev_sel = game.board.player[0].selected;
	for (i = 0; i < SH_TILES; ++i)
		prev_cell[i] = game.board.tile[i].cell;

	for (;;) {
		uint8_t sel;

		LP_PadHoldFrame();
		LP_PadCursorIn(&in);
		game.cursor.in.device = (uint8_t) (LP_PadMouse() ? 1 : 0);
		sh_classic_frame(&game, &in, frame++);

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
		if (ramp.active && LP_ColRampFrame(&ramp, tint_off)) {
			PhotoPalette();
			if (!ramp.active) {
				ShadowLutBuild();
				ComposeAll();
			}
		}

		// What changed on the board this frame, and the rectangles it
		// touches: a tile placed (the build-up) or removed (a match's
		// 12-frame death ended) is a tile whose cell changed; a selection
		// made or cleared is that tile. A dying tile is drawn unchanged
		// (docs/rules.md), so nothing happens until its removal.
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
		sel = game.board.player[0].selected;
		if (sel != prev_sel) {
			if (!sel)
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

		LP_FbClear();
		// The burst (bucket 2) lies under the cursor (NBG0 above the sprites).
		DelFxFrame();
		Cursor();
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
