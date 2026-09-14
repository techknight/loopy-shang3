// Shanghai: Triple Threat for the Casio Loopy
// Copyright (C) 2026 Derek Quenneville
// SPDX-License-Identifier: GPL-2.0-or-later
//
// An input diagnostic for hardware runs (build with
// CFLAGS_EXTRA=-DLP_DEBUG_INPUT): the raw pad and mouse registers, the
// sampler's state and the hold counters printed at the top left of the
// title and the stage game every frame, in the debug monitor's font.

#ifdef LP_DEBUG_INPUT

#include <stdint.h>
#include <string.h>
#include "loopy.h"
#include "lp_platform.h"
#include "lp_input.h"
#include "lp_pad.h"
#include "lp_video.h"
#include "sh_assets.h"
#include "sh_game.h"

#define DBG_ENTRY 255

static void Glyph(uint8_t *fb, int x, int y, unsigned c)
{
	const uint8_t *g = sh_mon_font[c & 127];
	int r, k;

	for (r = 0; r < 8; ++r) {
		uint8_t *dst = fb + (y + r) * LP_FB_W + x;

		for (k = 0; k < 8; ++k)
			dst[k] = (uint8_t) ((g[r] << k) & 0x80 ? DBG_ENTRY : 0);
	}
}

static int Text(uint8_t *fb, int x, int y, const char *s)
{
	for (; *s; ++s, x += 8)
		Glyph(fb, x, y, (unsigned) *s);
	return x;
}

static int Hex(uint8_t *fb, int x, int y, unsigned v, int digits)
{
	static const char h[] = "0123456789ABCDEF";
	int k;

	for (k = digits - 1; k >= 0; --k)
		Glyph(fb, x + (digits - 1 - k) * 8, y, (unsigned) h[(v >> (4 * k)) & 15]);
	return x + digits * 8;
}

static int Dec(uint8_t *fb, int x, int y, int v)
{
	char buf[8];
	int n = 0, neg = v < 0;
	unsigned u = (unsigned) (neg ? -v : v);

	do {
		buf[n++] = (char) ('0' + u % 10);
		u /= 10;
	} while (u && n < 6);
	if (neg)
		Glyph(fb, x, y, '-'), x += 8;
	while (n--)
		Glyph(fb, x, y, (unsigned) buf[n]), x += 8;
	return x;
}

static int cur_x, cur_y, cur_state, cur_enabled, cur_active, cur_picking, cur_dx;

void LP_InputDebugCursor(int x, int y, int state, int enabled, int active, int picking, int dx)
{
	cur_x = x;
	cur_y = y;
	cur_state = state;
	cur_enabled = enabled;
	cur_active = active;
	cur_picking = picking;
	cur_dx = dx;
}

void LP_InputDebugDraw(void)
{
	lp_input_debug_t d;
	uint8_t *fb = LP_Fb();
	int x;

	// centred: the block is 29 glyphs (232 px) by 5 rows, on a black box
	// clear of the TV's overscan
	const int X0 = (LP_FB_W - 232) / 2, Y0 = (LP_FB_H - 40) / 2;
	int r;

	LP_InputDebug(&d);
	LP_PalSet(DBG_ENTRY, 0x7FFF);
	for (r = Y0 - 4; r < Y0 + 44; ++r)
		memset(fb + r * LP_FB_W + X0 - 4, 0, 240);
	x = Text(fb, X0, Y0 + 32, "CX "); x = Dec(fb, x, Y0 + 32, cur_x);
	x = Text(fb, x, Y0 + 32, " CY "); x = Dec(fb, x, Y0 + 32, cur_y);
	x = Text(fb, x, Y0 + 32, " S"); x = Dec(fb, x, Y0 + 32, cur_state);
	x = Text(fb, x, Y0 + 32, " E"); x = Dec(fb, x, Y0 + 32, cur_enabled);
	x = Text(fb, x, Y0 + 32, " A"); x = Dec(fb, x, Y0 + 32, cur_active);
	x = Text(fb, x, Y0 + 32, " P"); x = Dec(fb, x, Y0 + 32, cur_picking);
	x = Text(fb, x, Y0 + 32, " DX"); x = Dec(fb, x, Y0 + 32, cur_dx);
	x = Text(fb, X0, Y0 + 0, "G0 "); x = Hex(fb, x, Y0 + 0, d.gamepad[0], 4);
	x = Text(fb, x, Y0 + 0, " G1 "); x = Hex(fb, x, Y0 + 0, d.gamepad[1], 4);
	x = Text(fb, x, Y0 + 0, " G2 "); x = Hex(fb, x, Y0 + 0, d.gamepad[2], 4);
	x = Text(fb, X0, Y0 + 8, "MX "); x = Hex(fb, x, Y0 + 8, d.mouse_x, 4);
	x = Text(fb, x, Y0 + 8, " MY "); x = Hex(fb, x, Y0 + 8, d.mouse_y, 4);
	x = Text(fb, x, Y0 + 8, " MP "); x = Dec(fb, x, Y0 + 8, d.mouse_present);
	x = Text(fb, x, Y0 + 8, " MH "); x = Hex(fb, x, Y0 + 8, d.mouse_held, 4);
	x = Text(fb, X0, Y0 + 16, "PH "); x = Hex(fb, x, Y0 + 16, d.pad_held, 4);
	x = Text(fb, x, Y0 + 16, " DX "); x = Dec(fb, x, Y0 + 16, d.mouse_dx);
	x = Text(fb, x, Y0 + 16, " DY "); x = Dec(fb, x, Y0 + 16, d.mouse_dy);
	// the hold counters as 16-bit hex: 8000 = long released, 0 = pressed
	// this frame, small = held that many frames
	x = Text(fb, X0, Y0 + 24, "U"); x = Hex(fb, x, Y0 + 24, (uint16_t) LP_PadHold(LP_HOLD_UP), 4);
	x = Text(fb, x, Y0 + 24, " D"); x = Hex(fb, x, Y0 + 24, (uint16_t) LP_PadHold(LP_HOLD_DOWN), 4);
	x = Text(fb, x, Y0 + 24, " L"); x = Hex(fb, x, Y0 + 24, (uint16_t) LP_PadHold(LP_HOLD_LEFT), 4);
	x = Text(fb, x, Y0 + 24, " R"); x = Hex(fb, x, Y0 + 24, (uint16_t) LP_PadHold(LP_HOLD_RIGHT), 4);
	x = Text(fb, x, Y0 + 24, " A"); x = Hex(fb, x, Y0 + 24, (uint16_t) LP_PadHold(LP_HOLD_A), 4);
	(void) x;
	LP_FbTouch(0, Y0 - 4, LP_FB_W, 48);
}

#endif
