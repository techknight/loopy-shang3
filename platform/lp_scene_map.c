// Shanghai: Triple Threat for the Casio Loopy
// Copyright (C) 2026 Derek Quenneville
// SPDX-License-Identifier: GPL-2.0-or-later
//
// MapMain (sub_0602FA88 / 0x0602FBEC) and its tasks Point, Road, Flag,
// Password and the map's Message: the 640x208 map scrolled
// under the mode's frame between stages, the wall built along the road as
// far as the player has come, the flag on the stage about to be played,
// STAGE and PASSWORD in the glyph font. Every number below is the
// original's; the port's crop is the one deviation.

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
#include "lp_game.h"
#include "lps.h"
#if __has_include("sh_audio.h")
#include "sh_audio.h"
#endif
#include "sh_assets.h"
#include "sh_game.h"
#include "sh_map.h"

int LP_SoundUp(void);

// The port's window on the original's 320-wide view: the middle 256
// columns (32 lost each side, under and beside the frame), the frame's
// own columns 2..5 and 34..37 dropped so its ornament stays at the
// edges. Map-anchored sprites lose MAP_CROP_X;
// frame-anchored text keeps the original's x.
#define MAP_CROP_X 32
// NBG0's bitmap holds the map from row 24 (0x25E46000 at a 1024-byte
// stride: FUN_060250C8); the frame's 28 cell rows show from screen row 8
// (bizhawk/map_probe.lua: rows 0..7 and 232..239 stay black).
#define MAP_Y 24
#define FRAME_Y 8
// The VDP2 back screen is one colour, 0x0000, from the boot's VDP2 setup
// (sub_06024A0E: sub_060A5198(0x25E7FFFE, 1, {0})), and nothing in the map
// scene shows it: the map has no index-0 pixel and the frame's cells leave
// none open in rows 8..23, the only rows outside the map they cover. So
// the frame image's index 0 (black) stands for it.
// The title row STAGE n / PASSWORD / code runs x 23..296 of 320, wider
// than the port's window; the port keeps STAGE n where it is and puts
// PASSWORD and the code on a second row 20 px lower, at the left.
#define MAP_PASSWORD_X 23
#define MAP_CODE_X 119
#define MAP_PASSWORD_DY 20

static uint8_t map_pix[SH_MAP_W * SH_MAP_H];
static uint8_t spr_pix[SH_MAP_SPR_RAW];
static uint8_t cell_pix[SH_MAP_CELLS * 64];
static uint8_t frame_img[LP_FB_W * LP_FB_H];     // the frame composed, 0 where it is open
static uint16_t gap_a[LP_FB_H], gap_b[LP_FB_H];   // each row's widest frame-free run [a, b)
static uint16_t cur_pal[256];
static lp_colramp_t fade;                        // colour offset set A: the scene's fade in and out
static int off_a[3];

// MapMain's work (0x48 bytes)
static struct {
	uint16_t counter;      // +0x0E
	uint8_t leaving;       // +0x10
	uint8_t selecting;     // +0x1C: the stage select is on (Start with a stage reached, re-entered)
	uint8_t done;          // +0x1D
	uint8_t phase;         // +0x1E: 0 panning left, 1 panning right, 2 arrived
	int16_t wait;          // +0x20: frames to wait (-1 = leaving)
	int32_t target;        // +0x24: the stage's x on the map (16.16)
	int32_t x, y;          // +0x28 / +0x2C: the scroll (16.16)
	int32_t vx;            // +0x30: the pan's velocity (16.16)
	int16_t ease_x0, ease_y0, ease_dx, ease_dy;  // +0x38..+0x3E: the select's 60-frame ease
	int16_t ease_n, ease_left;                   // +0x40 / +0x42
	int16_t held;          // +0x46: frames a direction is held (-1 none)
	int leave_next;        // what the fade leads to
} mm;
static uint16_t flag_frame, flag_left;           // the flag's animation (sub_060293CC over 0x06072118)
// The map on the VDP's second bitmap layer (lp_video.h LP_VideoAux*): a
// ring of 256 columns refilled as the view moves, scrolled by the
// hardware; the framebuffer over it holds the frame (its backdrop, drawn
// once) and the sprites. aux_s is the map column at the ring's left edge,
// -1 before the first fill.
static int aux_s = -1;
static uint32_t frames;                          // 0x0609E5C8: the frame counter the blinks read

static void PalSet(unsigned i, uint16_t c)
{
	cur_pal[i] = c;
	LP_PalSet(i, c);
}

static void Palette(void)
{
	unsigned i;

	const uint16_t *pal = sh_map_pal[sh_map_pal_of_mode[lp_game.mode]];

	for (i = 1; i < 256; ++i)
		PalSet(i, LP_ColOffset(pal[i], off_a[0], off_a[1], off_a[2]));
}

// A sprite (definition d of sh_map_def) with its top-left at (sx, sy),
// screen pixels of the port, transparent 0 skipped, clipped.
LP_RAMFUNC static void SpriteAt(unsigned def, int sx, int sy)
{
	const sh_def_t *d = &sh_map_def[def];
	int x0 = sx < 0 ? -sx : 0, y0 = sy < 0 ? -sy : 0;
	int x1 = sx + d->w > LP_FB_W ? LP_FB_W - sx : d->w;
	int y1 = sy + d->h > LP_FB_H ? LP_FB_H - sy : d->h;
	int r, c;
	uint8_t *fb = LP_Fb();

	if (x0 >= x1 || y0 >= y1)
		return;
	for (r = y0; r < y1; ++r) {
		const uint8_t *s = spr_pix + d->off + r * d->w + x0;
		uint8_t *dst = fb + (sy + r) * LP_FB_W + sx + x0;

		for (c = x0; c < x1; ++c, ++s, ++dst)
			if (*s)
				*dst = *s;
	}
	// the frame lies above the map's sprites (the flag crossed its edge
	// on the console, 2026-09-13): its opaque pixels back over them
	for (r = y0; r < y1; ++r) {
		const uint8_t *f = frame_img + (sy + r) * LP_FB_W + sx + x0;
		uint8_t *dst = fb + (sy + r) * LP_FB_W + sx + x0;

		if (sx + x0 >= gap_a[sy + r] && sx + x1 <= gap_b[sy + r])
			continue;                    // no frame pixel under this row
		for (c = x0; c < x1; ++c, ++f, ++dst)
			if (*f)
				*dst = *f;
	}
	LP_FbTouch(sx + x0, sy + y0, x1 - x0, y1 - y0);   // declared: only the sprites' bands go to VRAM now
}

// The same through the definition's hot spot. Under BizHawk the flag
// alone draws through its hot spot (its banner top 44 rows above its
// point); the dots, the wall pieces, the glyphs and the plate draw with
// their top-left at the request's point -- seen, not explained.
static void Sprite(unsigned def, int x, int y)
{
	const sh_def_t *d = &sh_map_def[def];

	SpriteAt(def, x + d->hx, y + d->hy);
}

// sub_0602890E(font, req, base, x, y, spacing, str): one glyph sprite a
// character (the font 0x06066788 gives the definition, -1 = a gap).
static void Text(int x, int y, int spacing, const char *s)
{
	for (; *s; ++s, x += spacing) {
		int g = sh_map_glyph[(unsigned char) *s & 127];

		if (g >= 0)
			SpriteAt((unsigned) g, x, y);
	}
}

// The frame: the mode's pattern-name map (40 x 28 cells) composed once,
// the port dropping columns 2..5 and 34..37.
static void FrameCompose(void)
{
	const uint16_t *pn = sh_map_pn[sh_map_frame_of_mode[lp_game.mode]];
	int col, row, r, c;

	memset(frame_img, 0, sizeof frame_img);
	for (row = 0; row < SH_MAP_FRAME_ROWS; ++row)
		for (col = 0; col < 32; ++col) {
			int src_col = col < 2 ? col : (col < 30 ? col + 4 : col + 8);
			uint16_t w = pn[row * SH_MAP_FRAME_COLS + src_col];
			unsigned cell = w & 0x3FFF;
			int hflip = (w >> 14) & 1, vflip = (w >> 15) & 1;
			const uint8_t *cp = cell_pix + cell * 64;
			int y = FRAME_Y + row * 8;

			if (cell >= SH_MAP_CELLS || y >= LP_FB_H)
				continue;
			for (r = 0; r < 8; ++r) {
				uint8_t *dst = frame_img + (y + r) * LP_FB_W + col * 8;
				const uint8_t *sp = cp + (vflip ? 7 - r : r) * 8;

				for (c = 0; c < 8; ++c) {
					uint8_t v = sp[hflip ? 7 - c : c];

					if (v)
						dst[c] = v;
				}
			}
		}
	// Each row's widest run with no frame pixel: a sprite row inside it
	// needs no frame laid back over it (the map's frame is mostly a
	// border; the pass over every sprite row was a large part of the
	// map's 16-19 ms of draws on the console, 2026-11-15 profile).
	for (r = 0; r < LP_FB_H; ++r) {
		const uint8_t *f = frame_img + r * LP_FB_W;
		int best_a = 0, best_b = 0, a = -1;

		for (c = 0; c <= LP_FB_W; ++c) {
			if (c < LP_FB_W && !f[c]) {
				if (a < 0)
					a = c;
				continue;
			}
			if (a >= 0 && c - a > best_b - best_a) {
				best_a = a;
				best_b = c;
			}
			a = -1;
		}
		gap_a[r] = (uint16_t) best_a;
		gap_b[r] = (uint16_t) best_b;
	}
}

// The map's window at the scroll: map columns s = scroll + MAP_CROP_X ..
// s + 255 on the screen's rows MAP_Y... The ring holds them at columns
// m & 255; a move writes the columns that entered (all 256 the first time
// or after a jump) and the scroll register follows.
static void MapScroll(void)
{
	int s = (mm.x >> 16) + MAP_CROP_X, rows = SH_MAP_H, m;

	if (s < 0)
		s = 0;
	if (s > SH_MAP_W - LP_FB_W)
		s = SH_MAP_W - LP_FB_W;
	if (MAP_Y + rows > LP_FB_H)
		rows = LP_FB_H - MAP_Y;
	if (aux_s < 0 || s - aux_s >= LP_FB_W || aux_s - s >= LP_FB_W) {
		for (m = s; m < s + LP_FB_W; ++m)
			LP_VideoAuxColumn((unsigned) m & 255, map_pix + m, SH_MAP_W, (unsigned) rows);
	} else if (s > aux_s) {
		for (m = aux_s + LP_FB_W; m < s + LP_FB_W; ++m)
			LP_VideoAuxColumn((unsigned) m & 255, map_pix + m, SH_MAP_W, (unsigned) rows);
	} else {
		for (m = s; m < aux_s; ++m)
			LP_VideoAuxColumn((unsigned) m & 255, map_pix + m, SH_MAP_W, (unsigned) rows);
	}
	aux_s = s;
	LP_VideoAuxScroll((unsigned) s & 255);
}

// --- the tasks' draws -----------------------------------------------------------

// The stage's point on the map (sub_0602FC7E..): the cities every three
// stages from 0x06066890 (entry 10 for stage 0x1D), the stages between
// from 0x060668BC less the wall piece's hot spot.
static int StageX(int stage)
{
	if (stage % 3 == 0 || stage == 0x1D) {
		int k = stage == 0x1D ? 10 : stage / 3;

		return sh_map_city[k][0];
	} else {
		int n = stage - stage / 3 - 1;

		return sh_map_dot[n][0] - sh_map_def[0x1D - n].hx;
	}
}

// The XN-110 on the map (lp_ptr.h): the left button is the pick (skip,
// confirm) as it reads already; where Start would open the stage select
// (a stage reached, the game re-entered) the right button does that
// instead of skipping; in the select a click on a reached stage's point
// takes that stage (the map eases there), a second click -- or a click
// off the points -- confirms.
static uint8_t message_on;
static void EaseStart(void);

static void MapPointer(sh_cursor_in_t *in)
{
	int sx = mm.x >> 16, s, over = -1;

	if (!mm.selecting) {
		if (!mm.done && message_on && in->cancel == 0) {
			in->cancel = -1;
			in->start = 0;
		}
		return;
	}
	if (mm.done || in->pick != 0)
		return;
	for (s = 0; s <= lp_game.furthest[lp_game.mode] && s < 30; ++s) {
		int px, py;

		if (s % 3 == 0 || s == 0x1D) {
			int k = s == 0x1D ? 10 : s / 3;

			px = sh_map_city[k][0];
			py = sh_map_city[k][1];
		} else {
			int n = s - s / 3 - 1;

			px = sh_map_dot[n][0];
			py = sh_map_dot[n][1];
		}
		if (LP_PtrIn(px - sx - MAP_CROP_X - 10, py - 14, 20, 20))
			over = s;
	}
	if (over >= 0 && over != lp_game.stage) {
		lp_game.stage = (uint16_t) over;
		EaseStart();
		LP_SfxPlaySe(6);
		in->pick = -1;                   // the first click takes the stage
	}
}

// Point (0x06030160): the cities reached, the current one lit every other
// 16 frames; a second pass in the select mode for the furthest stage.
static void PointDraw(void)
{
	int pass, passes = mm.selecting ? 2 : 1;
	int sx = mm.x >> 16;

	for (pass = 0; pass < passes; ++pass) {
		int stage = pass == 0 ? lp_game.stage : lp_game.furthest[lp_game.mode];
		int last = stage / 3 + (stage == 0x1D ? 1 : 0);
		int k;

		for (k = 0; k <= last; ++k) {
			unsigned def = 9;

			if (pass == 0 && (k == stage / 3 && stage % 3 == 0) && !(frames & 0x10))
				def = 10;
			if (pass == 0 && stage == 0x1D && k == 10 && !(frames & 0x10))
				def = 10;
			SpriteAt(def, sh_map_city[k][0] - sx - MAP_CROP_X, sh_map_city[k][1] - 8);
		}
	}
}

// Road (0x06030308): the wall pieces on the stages between cities: for
// the n + 1 stages passed, the piece on road point i (0..n) is definition
// 0x1D - i, its own segment's shape (the loop's k from 0 draws point
// n - k with 0x1D + k - n), the last lit every other 16 frames.
static void RoadDraw(void)
{
	int pass, passes = mm.selecting ? 2 : 1;
	int sx = mm.x >> 16;

	for (pass = 0; pass < passes; ++pass) {
		int stage = pass == 0 ? lp_game.stage : lp_game.furthest[lp_game.mode];
		int n = stage - stage / 3 - 1;
		int i;

		if (n < 0)
			continue;
		for (i = 0; i <= n; ++i) {
			int lit = pass == 0 && i == n && stage % 3 != 0 && (frames & 0x10);

			if (i == n && pass == 0 && stage % 3 != 0 && !lit)
				continue;              // the current piece blinks
			SpriteAt((unsigned) (0x1D - i), sh_map_dot[i][0] - sx - MAP_CROP_X, sh_map_dot[i][1] - 8);
		}
	}
}

// Flag (0x06030500): the waving flag on the stage's point, +4 / -16 from
// it (a city) or over its wall piece.
static void FlagDraw(void)
{
	int stage = lp_game.stage, sx = mm.x >> 16;
	int x, y;

	if (stage % 3 == 0 || stage == 0x1D) {
		int k = stage == 0x1D ? 10 : stage / 3;

		x = sh_map_city[k][0] + 4;
		y = sh_map_city[k][1] - 12;
	} else {
		int n = stage - stage / 3 - 1;
		const sh_def_t *d = &sh_map_def[0x1D - n];

		x = sh_map_dot[n][0] - d->hx;
		y = sh_map_dot[n][1] - d->hy - 16;
	}
	Sprite(flag_frame, x - sx - MAP_CROP_X, y);
}

// Password (0x060306D8): STAGE n twice, 2 px apart (a shadow), and from
// stage 2 the PASSWORD plate and the code.
static void PasswordDraw(void)
{
	char num[3];
	int st = lp_game.stage;

	num[0] = (char) (st + 1 >= 10 ? '0' + (st + 1) / 10 : ' ');
	num[1] = (char) ('0' + (st + 1) % 10);
	num[2] = 0;
	// the shadow copy (+0x1E = 2, drawn 2 px to the lower right) first
	Text(0x19, 0x1E, 16, "STAGE");
	Text(0x6D, 0x1E, 16, num);
	Text(0x17, 0x1C, 16, "STAGE");
	Text(0x6B, 0x1C, 16, num);
	if (st != 0) {
		const char *code = sh_password[st][lp_game.mode];

		SpriteAt(0x45, MAP_PASSWORD_X + 2, 30 + MAP_PASSWORD_DY);
		Text(MAP_CODE_X + 2, 0x1E + MAP_PASSWORD_DY, 16, code);
		SpriteAt(0x45, MAP_PASSWORD_X, 28 + MAP_PASSWORD_DY);
		Text(MAP_CODE_X, 0x1C + MAP_PASSWORD_DY, 16, code);
	}
}

// The map's Message (0x06030954): PRESS START BUTTON TO SELECT STAGE
// (definition 7) while the select is off, SELECT STAGE (8) blinking
// while it is on, at (160, 197). Registered only with a stage reached
// and the free mode re-entered (0x0609E59D).
static uint8_t message_on;

// The messages at the original's (160, 197), in the port's columns (the
// map's crop taken off, as for every other sprite here; it was missing
// and the message sat 32 px right, its end off the screen -- a console
// report, 2026-11-15). Definition 7, PRESS START BUTTON TO SELECT STAGE,
// is 272 px, 34 characters of 8, and the frame leaves the port 228
// (x 14..241): it is drawn without BUTTON and its space, characters 12..18
// -- PRESS START TO SELECT STAGE, 216 px, centred.
#define MSG_CUT0 12
#define MSG_CUT1 18
static void MessageDraw(void)
{
	const sh_def_t *d = &sh_map_def[7];
	int ch, x, w, r, c;
	uint8_t *fb = LP_Fb();

	if (!message_on)
		return;
	if (mm.selecting && !(mm.counter & 0x10))
		return;
	if (mm.selecting) {
		Sprite(8, 160 - MAP_CROP_X, 197);
		return;
	}
	w = d->w - (MSG_CUT1 - MSG_CUT0 + 1) * 8;
	x = (LP_FB_W - w) / 2;
	for (ch = 0; ch < d->w / 8; ++ch) {
		if (ch >= MSG_CUT0 && ch <= MSG_CUT1)
			continue;
		for (r = 0; r < d->h; ++r) {
			const uint8_t *s = spr_pix + d->off + r * d->w + ch * 8;
			uint8_t *dst = fb + (197 + d->hy + r) * LP_FB_W + x;

			for (c = 0; c < 8; ++c)
				if (s[c])
					dst[c] = s[c];
		}
		x += 8;
	}
	// the frame above it, as SpriteAt puts it over every sprite here
	x = (LP_FB_W - w) / 2;
	for (r = 0; r < d->h; ++r) {
		const uint8_t *f = frame_img + (197 + d->hy + r) * LP_FB_W + x;
		uint8_t *dst = fb + (197 + d->hy + r) * LP_FB_W + x;

		if (x >= gap_a[197 + d->hy + r] && x + w <= gap_b[197 + d->hy + r])
			continue;
		for (c = 0; c < w; ++c)
			if (f[c])
				dst[c] = f[c];
	}
	LP_FbTouch(x, 197 + d->hy, w, d->h);
}

// --- MapMain ------------------------------------------------------------------------

// The target scroll for the stage: its point at screen x 148 (0x0602FCC0..).
static void TargetSet(void)
{
	mm.target = StageX(lp_game.stage) << 16;
}

// A 60-frame cosine ease of the scroll to the target (0x0602FD3C..).
static void EaseStart(void)
{
	mm.ease_x0 = (int16_t) (mm.x >> 16);
	mm.ease_y0 = 0;
	mm.ease_dx = (int16_t) ((mm.target >> 16) - mm.ease_x0 - 148);
	mm.ease_dy = 0;
	mm.ease_n = 0x3C;
	mm.ease_left = 0x3C;
}

static void Leave(int next)
{
	int8_t from[3], to[3] = { -31, -31, -31 };
	int k;

	if (mm.leaving)
		return;
	mm.leaving = 1;
	mm.leave_next = next;
	// sub_0602745A: colour offset A to -31 over 0x28 frames, the BGM faded
	for (k = 0; k < 3; ++k)
		from[k] = (int8_t) off_a[k];
	LP_ColRampStart(&fade, 0x28, -1, -1, from, to);
#ifdef SH_HAVE_AUDIO
	if (LP_SoundUp())
		LPS_MusicFadeOut(0x28 * 1000 / 60);
#endif
}

int LP_SceneMap(void)
{
	sh_cursor_in_t in;
	int8_t black[3] = { -31, -31, -31 }, zero[3] = { 0, 0, 0 };
	int k;
	uint32_t t_start, ticks = 0;

	// sub_0602FA88: scene 6, the furthest stage of the mode raised to this
	// one, the tasks, BGM 0x15, the pad flags, the scroll at 320 (the
	// map's east half), the pan westward at a pixel a frame, colour
	// offset A from -31 (sub_060273D2).
	if (lp_game.furthest[lp_game.mode] < lp_game.stage)
		lp_game.furthest[lp_game.mode] = lp_game.stage;
	LP_LzUnpack(map_pix, &sh_map_lz);
	LP_LzUnpack(spr_pix, &sh_map_spr_lz);
	LP_LzUnpack(cell_pix, &sh_map_cells_lz);
	FrameCompose();
	memset(&mm, 0, sizeof mm);
	mm.wait = 0x3C;
	mm.x = 320 << 16;
	mm.vx = -(1 << 16);
	mm.held = -1;
	TargetSet();
	message_on = (uint8_t) (lp_game.furthest[lp_game.mode] != 0 && lp_game.reentered);
	flag_frame = 0;
	flag_left = 6;
	for (k = 0; k < 3; ++k)
		off_a[k] = -31;
	PalSet(0, 0);
	Palette();
	LP_ColRampStart(&fade, 0x1E, -1, -1, black, zero);
	// the frame is the framebuffer's restore image; the map shows through
	// its open cells (index 0) from the layer beneath
	LP_FbBackdrop(frame_img);
	LP_VideoAuxOpen(MAP_Y, SH_MAP_H);
	aux_s = -1;
	MapScroll();
	LP_PadHoldInit();
	LP_SfxInit();
	LP_SfxPlayBgm(0x15);

	// The original's frame is 1/60 s; the port's takes longer here (a
	// 256x208 window copied and the whole screen sent every frame),
	// so the logic runs as many 60 Hz steps as the
	// clock owes before each drawn frame -- the pan's timing is the
	// original's, its frame rate what the console manages.
	t_start = LP_ClockMS();
	for (;;) {
		uint32_t due = (LP_ClockMS() - t_start) * 3 / 50;   // 60 Hz ticks since the start
		int steps = 0;

		if (due <= ticks)
			due = ticks + 1;
		if (due > ticks + 8)
			due = ticks + 8;
		while (ticks < due && !(mm.leaving && !fade.active)) {
		int stage_before = lp_game.stage;

		++ticks;
		++steps;
		LP_ProfStep();
		LP_PadHoldFrame();
		LP_PadCursorIn(&in);
		LP_PtrFrame();
		if (LP_PtrOn() && !mm.leaving)
			MapPointer(&in);
		frames++;
		mm.counter = (uint16_t) ((mm.counter + 1) & 0x7FFF);

		// The stage select (0x0602FC1C..): left / right on either pad move
		// the stage between 0 and the furthest reached, at once and then
		// every other frame after 12.
		if (!mm.leaving && mm.selecting && !mm.done) {
			int dir = in.right == 0 || in.right > 0 ? 1 : (in.left == 0 || in.left > 0 ? -1 : 0);

			if (in.right >= 0 || in.left >= 0)
				mm.held++;
			else
				mm.held = -1;
			if (mm.held == 0 || (mm.held > 12 && (mm.held & 1) == 0)) {
				if (dir == 1 && lp_game.stage > 0)
					lp_game.stage--;
				if (dir == -1 && lp_game.stage < lp_game.furthest[lp_game.mode])
					lp_game.stage++;
			}
		}
		TargetSet();
		if (lp_game.stage != stage_before) {
			EaseStart();
			LP_SfxPlaySe(6);
		}
		if (mm.wait != 0) {
			// the waits: 60 frames at the west end, 120 at the stage
			if (mm.wait > 0 && --mm.wait == 0 && mm.phase == 2 && !mm.leaving) {
				mm.done = 1;
				mm.wait = -1;
				Leave(LP_NEXT_CLASSIC);
			}
		} else if (!mm.done) {
			if (!mm.selecting) {
				// the pan: west to x 0, then east to the stage's point
				mm.x += mm.vx;
				if (mm.x <= 0 && mm.phase == 0) {
					mm.phase = 1;
					mm.vx = -mm.vx;
					mm.wait = 0x3C;
				}
				if (mm.phase != 0 && (mm.x >> 16) >= (mm.target >> 16) - 148) {
					mm.phase = 2;
					mm.wait = 0x78;
				}
			} else if (mm.ease_left != 0) {
				// the select's ease: x = x0 + dx * cos(left / n of a quarter turn)
				int32_t a, c;

				mm.ease_left--;
				a = (0x400000 / mm.ease_n) * mm.ease_left;
				c = sh_trig_cos((uint32_t) a);
				mm.x = ((int32_t) mm.ease_x0 << 16) + (int32_t) (((int64_t) mm.ease_dx * c) >> 0);
				mm.y = ((int32_t) mm.ease_y0 << 16) + (int32_t) (((int64_t) mm.ease_dy * c) >> 0);
			}
		}
		// the buttons (0x0602FEAC..): a pick or cancel after 30 frames
		// skips to the game; Start (with a stage reached, re-entered)
		// opens the select, Start again leaves; in the select a pick
		// snaps the map to the stage and leaves 60 frames later
		if (!mm.leaving && mm.counter > 0x1E && !mm.done && !mm.selecting &&
		    (in.pick == 0 || in.cancel == 0)) {
			LP_SfxPlaySe(0xC);
			Leave(LP_NEXT_CLASSIC);
		} else if (!mm.leaving && mm.selecting && in.start == 0) {
			LP_SfxPlaySe(0xC);
			Leave(LP_NEXT_CLASSIC);
		} else if (!mm.leaving && !mm.done && lp_game.furthest[lp_game.mode] != 0 &&
		           lp_game.reentered && in.start == 0 && !mm.selecting) {
			mm.wait = 0;
			mm.selecting = 1;
			EaseStart();
		} else if (!mm.leaving && !mm.done && mm.selecting && (in.pick == 0 || in.cancel == 0)) {
			mm.done = 1;
			mm.phase = 2;
			mm.wait = 0x3C;
			mm.x = mm.target - (148 << 16);
		}
		if (mm.x < 0)
			mm.x = 0;
		if (mm.x > (320 << 16))
			mm.x = 320 << 16;

		// the flag's animation: seven frames of six -- held while the map
		// pans (2026-09-13: the console's pan is the copy's cost; the flag
		// redraw on top of it is spared)
		if (--flag_left == 0) {
			flag_left = 6;
			flag_frame = (uint16_t) (flag_frame + 1 == 7 ? 0 : flag_frame + 1);
		}
		if (fade.active && LP_ColRampFrame(&fade, off_a))
			Palette();
		}
		(void) steps;

#ifdef LP_DEBUG_FRAME
		{
			// bars at the top left, 4 px a ms: the loop, the map copy, the
			// frame + sprites, the present
			static uint32_t last_ms, t_map, t_draw, t_present, t_flip, t_dmas;
			uint32_t now = LP_ClockMS(), t0, t1, t2;
			uint8_t *fb;
			int k, n;

			LP_FbClear();
			fb = LP_Fb();
			n = last_ms ? (int) (now - last_ms) * 4 : 0;
			// in the palette's entry 1 (the frame's lightest)
			for (k = 0; k < n && k < LP_FB_W; ++k) fb[2 * LP_FB_W + k] = 1;
			for (k = 0; k < (int) t_map * 4 && k < LP_FB_W; ++k) fb[4 * LP_FB_W + k] = 1;
			for (k = 0; k < (int) t_draw * 4 && k < LP_FB_W; ++k) fb[6 * LP_FB_W + k] = 1;
			for (k = 0; k < (int) t_present * 4 && k < LP_FB_W; ++k) fb[8 * LP_FB_W + k] = 1;
			for (k = 0; k < (int) t_flip * 4 && k < LP_FB_W; ++k) fb[10 * LP_FB_W + k] = 1;
			for (k = 0; k < (int) t_dmas * 4 && k < LP_FB_W; ++k) fb[12 * LP_FB_W + k] = 1;
			last_ms = now;
			t0 = LP_ClockMS();
			MapScroll();
			t1 = LP_ClockMS();
			RoadDraw();
			PointDraw();
			FlagDraw();
			PasswordDraw();
			MessageDraw();
			t2 = LP_ClockMS();
			LP_VideoBlit();
			t_present = LP_ClockMS() - t2;
			{
				uint32_t st[5];

				LP_VideoStats(st);
				t_dmas = st[4];
			}
			t2 = LP_ClockMS();
			LP_VideoFlip();
			t_flip = LP_ClockMS() - t2;
			t_map = t1 - t0;
			t_draw = t2 - t1 - t_present;
		}
#else
		// the map pans on its own layer (MapScroll: a column and a scroll
		// register a frame); the framebuffer carries the frame as its
		// backdrop and redraws the sprites and texts over it
#ifdef LP_PROFILE
		{
			static int32_t prof_x = -1;

			if (fade.active)
				LP_PROF_FLAG(LP_PF_FADE);
			if (mm.x != prof_x)
				LP_PROF_FLAG(LP_PF_SCROLL);
			prof_x = mm.x;
		}
#endif
		LP_ProfMark(LP_PH_LOGIC);
		LP_FbClear();
		LP_ProfMark(LP_PH_CLEAR);
		MapScroll();
		LP_ProfMark(LP_PH_SCROLL);
		RoadDraw();
		PointDraw();
		FlagDraw();
		PasswordDraw();
		MessageDraw();
		if (mm.selecting)
			LP_PtrDraw();                    // the stages' points take the mouse
		LP_VideoPresent();
#endif

		if (mm.leaving && !fade.active) {
			LP_VideoAuxClose();
			LP_FbBackdrop(0);
			return mm.leave_next;
		}
	}
}
