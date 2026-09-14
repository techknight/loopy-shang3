// Shanghai: Triple Threat for the Casio Loopy
// Copyright (C) 2026 Derek Quenneville
// SPDX-License-Identifier: GPL-2.0-or-later
//
// SCENE=gallery: page through the extracted art on the Loopy itself, to
// prove the asset store (extractor -> LZSS blobs -> unpack -> palette ->
// framebuffer) end to end before any of it is used by the game.
//
//   A / B        next / previous picture or sheet
//   C            switch between stage pictures and tile sheets
//   d-pad        scroll the 320x240 picture inside the 256x224 window,
//                or the tile sheet up and down
//
// Test fixture only; not part of the game.
//

#ifdef LP_SCENE_gallery

#include <string.h>

#include "loopy.h"

#include "lp_platform.h"
#include "lp_input.h"
#include "lp_video.h"
#include "lp_game.h"
#include "lp_lz.h"

#include "sh_assets.h"

static uint8_t pic[SH_ST_W * SH_ST_H];
static uint8_t cells[SH_TILE_CELLS_MAX * SH_CELL_BYTES];

#define CELLS_PER_ROW (LP_FB_W / SH_CELL_W)

static void SetPalette(const uint16_t *pal)
{
	unsigned i;

	for (i = 0; i < 256; ++i)
		LP_PalSet(i, pal[i]);
}

static void DrawPicture(int sx, int sy)
{
	uint8_t *fb = LP_Fb();
	int y;

	for (y = 0; y < LP_FB_H; ++y)
		LP_CopyEq(fb + y * LP_FB_W, pic + (sy + y) * SH_ST_W + sx, LP_FB_W);
	LP_FbTouchAll();
}

static void DrawCells(unsigned count, int first_row)
{
	uint8_t *fb = LP_Fb();
	unsigned i;
	int y;

	memset(fb, 0, LP_FB_W * LP_FB_H);
	for (i = (unsigned) first_row * CELLS_PER_ROW; i < count; ++i) {
		int cx = (int) (i % CELLS_PER_ROW) * SH_CELL_W;
		int cy = ((int) (i / CELLS_PER_ROW) - first_row) * SH_CELL_H;
		const uint8_t *c = cells + i * SH_CELL_BYTES;

		if (cy >= LP_FB_H)
			break;
		for (y = 0; y < SH_CELL_H && cy + y < LP_FB_H; ++y)
			LP_CopyEq(fb + (cy + y) * LP_FB_W + cx, c + y * SH_CELL_W,
			          SH_CELL_W);
	}
	LP_FbTouchAll();
}

int LP_SceneGallery(void)
{
	int mode = 0;          // 0 pictures, 1 tile sheets
	int idx = LP_SCENE_FROM;
	int sx = (SH_ST_W - LP_FB_W) / 2, sy = (SH_ST_H - LP_FB_H) / 2;
	int row = 0;
	int reload = 1;

	if (idx < 0 || idx >= SH_ST_COUNT)
		idx = 0;

	for (;;) {
		uint16_t held = LP_PadHeld();
		uint16_t edges = LP_PadEdges();
		int count = mode ? SH_TILE_SHEETS : SH_ST_COUNT;

		if (edges & GAMEPAD_BTN_C) {
			mode ^= 1;
			idx = 0;
			row = 0;
			reload = 1;
		}
		if (edges & GAMEPAD_BTN_A) {
			idx = (idx + 1) % count;
			reload = 1;
		}
		if (edges & GAMEPAD_BTN_B) {
			idx = (idx + count - 1) % count;
			reload = 1;
		}
		if (reload) {
			if (mode == 0) {
				LP_LzUnpack(pic, &sh_st_lz[idx]);
				SetPalette(sh_pal_st[idx]);
			} else {
				LP_LzUnpack(cells, &sh_tiles_lz[idx]);
				SetPalette(sh_pal_tiles[idx]);
			}
			reload = 0;
		}
		if (mode == 0) {
			if ((held & GAMEPAD_BTN_LEFT) && sx > 0) --sx;
			if ((held & GAMEPAD_BTN_RIGHT) && sx < SH_ST_W - LP_FB_W) ++sx;
			if ((held & GAMEPAD_BTN_UP) && sy > 0) --sy;
			if ((held & GAMEPAD_BTN_DOWN) && sy < SH_ST_H - LP_FB_H) ++sy;
			DrawPicture(sx, sy);
		} else {
			int rows = ((int) sh_tiles_cells[idx] + CELLS_PER_ROW - 1) / CELLS_PER_ROW;
			int vis = LP_FB_H / SH_CELL_H;

			if ((edges & GAMEPAD_BTN_UP) && row > 0) --row;
			if ((edges & GAMEPAD_BTN_DOWN) && row + vis < rows) ++row;
			DrawCells(sh_tiles_cells[idx], row);
		}
		LP_VideoPresent();
	}
	return LP_NEXT_HALT;
}

#endif
