// Shanghai: Triple Threat for the Casio Loopy
// Copyright (C) 2026 Derek Quenneville
// SPDX-License-Identifier: GPL-2.0-or-later
//
// The XN-110's pointer (lp_ptr.h). The shaping is loopy-pbob's: half a
// count a pixel with the remainder carried, so slow motion is not lost,
// no acceleration, clamped to the screen; it starts centred and keeps its
// place from screen to screen.
//

#include <stdint.h>

#include "loopy.h"

#include "lp_platform.h"
#include "lp_input.h"
#include "lp_pad.h"
#include "lp_ptr.h"
#include "lp_video.h"

#define PTR_DIV 2

static struct {
	int x, y;          // the tip
	int32_t rx, ry;    // counts not yet a pixel
	int moved;
} ptr = { LP_FB_W / 2, LP_FB_H / 2, 0, 0, 0 };

// The arrow, 9 x 13: '#' the outline (the palette's darkest entry),
// 'o' the fill (its lightest), the tip at the top left.
static const char *const arrow[13] = {
	"#        ",
	"##       ",
	"#o#      ",
	"#oo#     ",
	"#ooo#    ",
	"#oooo#   ",
	"#ooooo#  ",
	"#oooooo# ",
	"#ooooooo#",
	"#oooo####",
	"#o##o#   ",
	"##  #o#  ",
	"     ##  ",
};

int LP_PtrOn(void)
{
	return LP_PadMouse();
}

void LP_PtrFrame(void)
{
	int32_t dx, dy;
	int ox = ptr.x, oy = ptr.y;

	if (!LP_PadMouse()) {
		ptr.moved = 0;
		ptr.rx = ptr.ry = 0;
		return;
	}
	LP_PadMouseDelta(&dx, &dy);
	ptr.rx += dx;
	ptr.ry += dy;
	ptr.x += (int) (ptr.rx / PTR_DIV);
	ptr.y += (int) (ptr.ry / PTR_DIV);
	ptr.rx %= PTR_DIV;
	ptr.ry %= PTR_DIV;
	if (ptr.x < 0)
		ptr.x = 0;
	if (ptr.x > LP_FB_W - 1)
		ptr.x = LP_FB_W - 1;
	if (ptr.y < 0)
		ptr.y = 0;
	if (ptr.y > LP_FB_H - 1)
		ptr.y = LP_FB_H - 1;
	ptr.moved = ptr.x != ox || ptr.y != oy;
}

int LP_PtrX(void)
{
	return ptr.x;
}

int LP_PtrY(void)
{
	return ptr.y;
}

int LP_PtrMoved(void)
{
	return ptr.moved;
}

int LP_PtrIn(int x, int y, int w, int h)
{
	return ptr.x >= x && ptr.x < x + w && ptr.y >= y && ptr.y < y + h;
}

// The palette's lightest and darkest entries (by r + g + b), found again
// whenever the palette has changed (a scene's own colours, its fades).
static uint8_t c_light = 1, c_dark = 1;
static uint32_t c_gen = ~0u;

static void Colours(void)
{
	unsigned i, best_l = 0, best_d = 3 * 31 + 1;

	if (c_gen == LP_PalGeneration())
		return;
	c_gen = LP_PalGeneration();
	for (i = 1; i < 256; ++i) {
		uint16_t v = LP_PalGet(i);
		unsigned s = (v & 31u) + ((v >> 5) & 31u) + ((v >> 10) & 31u);

		if (s > best_l || (s == best_l && i == 1)) {
			best_l = s;
			c_light = (uint8_t) i;
		}
		if (s < best_d) {
			best_d = s;
			c_dark = (uint8_t) i;
		}
	}
}

// The pixels under the arrow where it was last drawn, for a screen that
// keeps its picture and moves only the pointer (LP_PtrMove).
static uint8_t under[13][9];
static int under_x = -1, under_y;

void LP_PtrDraw(void)
{
	uint8_t *fb;
	int r, c;

	if (!LP_PadMouse())
		return;
	Colours();
	fb = LP_Fb();
	under_x = ptr.x;
	under_y = ptr.y;
	for (r = 0; r < 13; ++r) {
		int y = ptr.y + r;

		if (y >= LP_FB_H)
			break;
		for (c = 0; c < 9; ++c) {
			int x = ptr.x + c;
			char k = arrow[r][c];

			if (x >= LP_FB_W)
				break;
			under[r][c] = fb[y * LP_FB_W + x];
			if (k == '#')
				fb[y * LP_FB_W + x] = c_dark;
			else if (k == 'o')
				fb[y * LP_FB_W + x] = c_light;
		}
	}
	LP_FbTouch(ptr.x, ptr.y, 9, 13);
}

void LP_PtrForget(void)
{
	under_x = -1;
}

int LP_PtrDrawnAt(void)
{
	return under_x < 0 ? -1 : under_y * LP_FB_W + under_x;
}

void LP_PtrMove(void)
{
	uint8_t *fb = LP_Fb();
	int r, c;

	if (under_x >= 0) {
		for (r = 0; r < 13 && under_y + r < LP_FB_H; ++r)
			for (c = 0; c < 9 && under_x + c < LP_FB_W; ++c)
				fb[(under_y + r) * LP_FB_W + under_x + c] = under[r][c];
		LP_FbTouch(under_x, under_y, 9, 13);
		under_x = -1;
	}
	LP_PtrDraw();
}
