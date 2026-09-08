//
// Shanghai: Triple Threat for the Casio Loopy
//
// SCENE=classic: the Classic free-mode board on the Loopy, driven by the
// core (src/classic.c) at one game frame per V-blank. Until the sprite
// store lands, tiles are drawn as coloured boxes (a kind per hue) with a
// darker right/bottom edge, and the cursor as a frame -- enough to run
// the deal, the cursor, the hit test, picks and removals on the machine.
//

#ifdef LP_SCENE_classic

#include <string.h>

#include "loopy.h"

#include "lp_platform.h"
#include "lp_clock.h"
#include "lp_input.h"
#include "lp_video.h"
#include "lp_pad.h"

#include "classic.h"
#include "sh_layouts.h"

static sh_classic_t game;

// A stand-in for the original's table-driven trig until sh_tables.h
// carries the table: quarter-wave, 65 entries, the rest by symmetry.
static const uint16_t quarter[65] = {
	0, 402, 804, 1206, 1608, 2009, 2410, 2811, 3212, 3612, 4011, 4410, 4808, 5205,
	5602, 5998, 6393, 6786, 7179, 7571, 7962, 8351, 8739, 9126, 9512, 9896, 10278,
	10659, 11039, 11417, 11793, 12167, 12539, 12910, 13279, 13645, 14010, 14372,
	14732, 15090, 15446, 15800, 16151, 16499, 16846, 17189, 17530, 17869, 18204,
	18537, 18868, 19195, 19519, 19841, 20159, 20475, 20787, 21097, 21403, 21706,
	22005, 22301, 22594, 22884, 23170
};
int32_t sh_trig_sin(uint32_t a)
{
	uint32_t q = (a >> 16) & 0xFF;      // 256 steps per turn
	int neg = q >= 128;
	int32_t v;

	q &= 127;
	if (q > 64)
		q = 128 - q;
	v = (int32_t) quarter[q] * 16384 / 23170 * 4;
	return neg ? -v : v;
}
int32_t sh_trig_cos(uint32_t a)
{
	return sh_trig_sin(a + 0x400000);
}

// The Loopy palette for the placeholder: 36 kinds -> 36 hues from index 32.
#define PAL_KIND 32
#define PAL_EDGE 80
#define PAL_SEL 81
#define PAL_CURSOR 82
#define PAL_BOARD 83

static void Palette(void)
{
	unsigned k;

	for (k = 0; k < SH_KINDS; ++k) {
		unsigned r = 8 + (k * 7) % 24, g = 8 + (k * 11) % 24, b = 8 + (k * 5) % 24;

		LP_PalSet(PAL_KIND + k, RGB555(r, g, b));
	}
	LP_PalSet(PAL_EDGE, RGB555(4, 3, 2));
	LP_PalSet(PAL_SEL, RGB555(31, 31, 8));
	LP_PalSet(PAL_CURSOR, RGB555(31, 31, 31));
	LP_PalSet(PAL_BOARD, RGB555(2, 6, 4));
}

static void Box(int x, int y, int w, int h, uint8_t c)
{
	uint8_t *fb = LP_Fb();
	int r;

	if (x < 0) { w += x; x = 0; }
	if (y < 0) { h += y; y = 0; }
	if (x + w > LP_FB_W) w = LP_FB_W - x;
	if (y + h > LP_FB_H) h = LP_FB_H - y;
	if (w <= 0 || h <= 0)
		return;
	for (r = 0; r < h; ++r)
		memset(fb + (y + r) * LP_FB_W + x, c, (size_t) w);
	LP_FbTouch(x, y, w, h);
}

// HFIT=crop: the original's 320-wide screen shown 32 px in on the Loopy's
// 256 (docs/assets.md 1); the board origin 0x26 becomes 6.
#define CROP_X 32

static void DrawBoard(void)
{
	const sh_board_t *b = &game.board;
	int layer, row, col;

	for (layer = 0; layer < SH_LAYERS; ++layer)
		for (row = 0; row < SH_LAYOUT_ROWS; ++row)
			for (col = 0; col < SH_LAYOUT_COLS; ++col) {
				unsigned c = SH_CELL(layer, row, col);
				const sh_cell_t *k = &b->cell[c];
				int x, y;

				if (!k->face)
					continue;
				x = b->origin_x + col * 8 - layer * 4 - CROP_X;
				y = b->origin_y + row * 10 - layer * 4;
				Box(x + 16, y + 2, 2, 20, PAL_EDGE);
				Box(x + 2, y + 20, 16, 2, PAL_EDGE);
				Box(x, y, 16, 20, (uint8_t) (PAL_KIND + sh_kind(k->face)));
				if (k->state & SH_ST_SEL) {
					Box(x, y, 16, 1, PAL_SEL);
					Box(x, y + 19, 16, 1, PAL_SEL);
					Box(x, y, 1, 20, PAL_SEL);
					Box(x + 15, y, 1, 20, PAL_SEL);
				}
			}
}

static void DrawCursor(void)
{
	int x = sh_cursor_px(&game.cursor) - CROP_X;
	int y = sh_cursor_py(&game.cursor);

	// The hit point is 0x18/0x1C from the position (docs/game.md): mark
	// the position with a 3x3 dot and the hit point with a small cross.
	Box(x - 1, y - 1, 3, 3, PAL_CURSOR);
	Box(x + 0x18 - 3, y + 0x1C, 7, 1, PAL_CURSOR);
	Box(x + 0x18, y + 0x1C - 3, 1, 7, PAL_CURSOR);
}

void LP_SceneClassic(void)
{
	sh_rng_t rng;
	sh_cursor_in_t in;
	uint32_t frame = 0;

	Palette();
	LP_PadHoldInit();
	// Seed 0 as main does, advanced LP_SCENE_FROM draws (376 reproduces
	// the board verified under BizHawk, docs/game.md).
	sh_rng_seed(&rng, 0);
	{
		int n;

		for (n = 0; n < LP_SCENE_FROM; ++n)
			(void) sh_rng_next(&rng);
	}
	sh_classic_start(&game, sh_layout_classic[29], &rng, 2, 1);

	for (;;) {
		LP_PadHoldFrame();
		LP_PadCursorIn(&in);
		game.cursor.in.device = (uint8_t) (LP_PadMouse() ? 1 : 0);
		sh_classic_frame(&game, &in, frame++);

		LP_FbClear();
		Box(0, 0, LP_FB_W, LP_FB_H, PAL_BOARD);
		DrawBoard();
		DrawCursor();
		LP_VideoPresent();
	}
}

#endif
