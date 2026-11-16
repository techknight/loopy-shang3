// Shanghai: Triple Threat for the Casio Loopy
// Copyright (C) 2026 Derek Quenneville
// SPDX-License-Identifier: GPL-2.0-or-later
//
// The title screen: TitleMain (sub_0602B22C / body 0x0602B428, scene 0)
// with its sprite tasks -- BanriLogo (TRIPLE THREAT,
// flipping up from edge-on), ShanLogo (SHANGHAI:), Menu, MenuCur, SunLogo
// (ACTIVISION), Copyright1 / Copyright3 (the tickers) -- over the Great
// Wall photograph the original pans on NBG0. The port's frame is the
// photograph (LP_FbBackdropWrap + the scroll) with the sprites drawn over
// it; the logic runs at 60 Hz on the millisecond clock, like the map.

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
#include "cursor.h"
#include "rng.h"
#include "sh_assets.h"
#include "sh_game.h"
#include "sh_title.h"

int LP_SoundUp(void);

#define CROP_X SH_TITLE_CROP_X

// The sprite ids (the definitions of sh_title_def).
enum {
	DEF_TICKER = 0, DEF_JTB = 1, DEF_ACTIVISION_1995 = 2,
	DEF_LINE_FIRST = 3,             // 3..9: the widening line
	DEF_TRIPLE = 10,
	DEF_ARCADE = 11, DEF_OPTIONS = 13, DEF_ORIGINAL = 15,   // lit; +1 = unlit
	DEF_PRESS_START = 17, DEF_SHANGHAI = 18, DEF_CURSOR = 19, DEF_ACTIVISION = 20
};

static uint8_t spr_pix[SH_TITLE_RAW];
static uint8_t bm_pix[SH_TITLE_BM_W * SH_TITLE_BM_H];
static uint16_t cur_pal[256];
static int off_a[3], off_b[3];                     // colour offsets: A everything, B the photograph (NBG0)
static lp_colramp_t fade_a, fade_b;
static uint32_t frames;                            // 0x0609E5C8: the frame counter the blink reads

// BanriLogo's sequence 0x060720F4: {id, frames}, the 0-frame entry shows
// once and ends (sub_060293DA).
static const uint8_t banri_seq[9][2] = {
	{ 3, 2 }, { 4, 2 }, { 5, 2 }, { 6, 2 }, { 7, 2 }, { 8, 2 }, { 9, 2 }, { 10, 1 }, { 10, 0 }
};

// TitleMain's record (work 0x30) and the sprite tasks it registers.
static struct {
	uint8_t exiting;         // +0x0E: sub_0602745A's fade is running
	int next;                // +0x10: the scene after the fade
	uint16_t t1, t2, t3;     // +0x14 frames, +0x16 idle frames, +0x18 the tickers' clock
	int16_t item;            // +0x1A: 0 ORIGINAL MODE, 1 ARCADE MODE, 2 OPTIONS
	uint8_t skip;            // +0x1C: the logos placed at once (Start during the intro / a return)
	int8_t state;            // +0x1D: 0 the intro, 1 PRESS START, 2 the menu, -1 returning
	uint8_t from;            // +0x1E: 0 from power-on, n = back from item n - 1
	int16_t held;            // +0x2C: Up/Down hold frames, -1 none
	int scroll;              // 0x060A0E8C: NBG0's y
	// the sprite tasks (pool E544)
	uint8_t banri_on, shan_on, menu_on, sun_on, cur_on, copy1_on, copy3_on;
	uint8_t baked;           // the port: the three logos composed into the photograph once still
	int16_t banri_id;        // BanriLogo +0x22: -1 none yet
	int16_t banri_state;     // +0x64: 0 the sequence, 1 the flip
	int8_t seq_i, seq_left;  // sub_060293CC's index and counter
	int32_t banri_angle;     // +0x4C: the tilt about X, 16.16 (256.0 a turn), -64 = edge-on
	int32_t copy1_x, copy3_x;   // 16.16
} tm;

static void PalSet(unsigned i, uint16_t c)
{
	cur_pal[i] = c;
	LP_PalSet(i, c);
}

static void Palette(void)
{
	unsigned i;

	for (i = 1; i < 256; ++i) {
		uint16_t c = sh_title_pal[i];

		if (i >= SH_TITLE_PHOTO_BASE)
			c = LP_ColOffset(c, off_b[0], off_b[1], off_b[2]);
		PalSet(i, LP_ColOffset(c, off_a[0], off_a[1], off_a[2]));
	}
}

// A sprite with its top-left at (sx, sy), port screen pixels, 0 skipped.
LP_RAMFUNC static void SpriteAt(unsigned def, int sx, int sy)
{
	const sh_def_t *d = &sh_title_def[def];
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
	LP_FbTouch(sx + x0, sy + y0, x1 - x0, y1 - y0);
}

// The port: once the pan is done and TRIPLE THREAT lies flat, the three
// logos never move again, so they are composed into the photograph's top
// rows (the backdrop at scroll 0) and no longer redrawn every frame --
// the per-frame restore and blit of some 40 KB was what made the tickers
// stutter on the SH-1. Their palette entries are the sprites' own, so
// colour offset A still tints them as before.
static void BakeInto(uint8_t *img, unsigned def, int x, int y)
{
	const sh_def_t *d = &sh_title_def[def];
	int sx = x + d->hx - CROP_X, sy = y + d->hy;
	int r, c;

	for (r = 0; r < d->h; ++r) {
		const uint8_t *s = spr_pix + d->off + r * d->w;
		uint8_t *dst = img + (sy + r) * SH_TITLE_BM_W;

		if (sy + r < 0 || sy + r >= LP_FB_H)
			continue;
		for (c = 0; c < d->w; ++c)
			if (s[c] && sx + c >= 0 && sx + c < SH_TITLE_BM_W)
				dst[sx + c] = s[c];
	}
}

// The photograph is the VDP's second bitmap layer (lp_video.h
// LP_VideoAux*): a ring of 256 rows holding photograph rows s .. s + 255
// at ring rows r & 255, refilled with the rows that enter as the pan
// moves (all 256 at the start, after a jump, or once the logos are baked
// into it), the layer's vertical scroll following. The framebuffer above
// is transparent but for the sprites. Before 2026-09-13 the pan was a
// whole-surface restore and blit a frame.
static int ring_s = -1;

static void PhotoRow(int r)
{
	LP_VideoAuxRow((unsigned) r & 255, bm_pix + ((unsigned) r % SH_TITLE_BM_H) * SH_TITLE_BM_W);
}

static void PhotoScroll(void)
{
	int s = tm.scroll, r;

	if (ring_s < 0 || s - ring_s >= 256 || ring_s - s >= 256) {
		for (r = s; r < s + 256; ++r)
			PhotoRow(r);
	} else if (s < ring_s) {
		for (r = s; r < ring_s; ++r)
			PhotoRow(r);
	} else {
		for (r = ring_s + 256; r < s + 256; ++r)
			PhotoRow(r);
	}
	ring_s = s;
	LP_VideoAuxScrollY((unsigned) s);
}

static void BakeLogos(void)
{
	BakeInto(bm_pix, DEF_ACTIVISION, 160, 151);
	BakeInto(bm_pix, DEF_SHANGHAI, 160, 48);
	BakeInto(bm_pix, DEF_TRIPLE, 160, 132);
	tm.baked = 1;
	ring_s = -1;                            // the ring refilled with the logos in the photograph
	PhotoScroll();
}

// The same at the original's (x, y) through the definition's hot spot.
static void Sprite(unsigned def, int x, int y)
{
	const sh_def_t *d = &sh_title_def[def];

	SpriteAt(def, x + d->hx - CROP_X, y + d->hy);
}

// A definition's texture over the trapezoid with top edge (xt0..xt1, yt)
// and bottom edge (xb0..xb1, yb), inclusive port pixels -- VDP1's
// distorted sprite for a quad rotated about the screen's x axis, nearest
// sampled, 0 skipped.
static void Trapezoid(unsigned def, int xt0, int xt1, int yt, int xb0, int xb1, int yb)
{
	const sh_def_t *d = &sh_title_def[def];
	const uint8_t *src = spr_pix + d->off;
	int rows = yb - yt + 1, row;
	int cy0 = yt < 0 ? 0 : yt, cy1 = yb >= LP_FB_H ? LP_FB_H - 1 : yb;
	int tx0 = LP_FB_W, tx1 = -1;
	uint8_t *fb = LP_Fb();

	if (rows <= 0)
		return;
	for (row = cy0; row <= cy1; ++row) {
		int t = row - yt;
		int sy = rows > 1 ? t * d->h / rows : 0;
		int x0 = xt0 + (rows > 1 ? (xb0 - xt0) * t / (rows - 1) : 0);
		int x1 = xt1 + (rows > 1 ? (xb1 - xt1) * t / (rows - 1) : 0);
		int w = x1 - x0 + 1, c, sx = 0, ex = 0;
		const uint8_t *s = src + sy * d->w;
		uint8_t *dst = fb + row * LP_FB_W;

		if (w <= 0)
			continue;
		if (x0 < tx0) tx0 = x0;
		if (x1 > tx1) tx1 = x1;
		for (c = 0; c < w; ++c) {
			int x = x0 + c;

			if (x >= 0 && x < LP_FB_W && s[sx])
				dst[x] = s[sx];
			ex += d->w;
			while (ex >= w) {
				ex -= w;
				++sx;
			}
			if (sx >= d->w)
				sx = d->w - 1;
		}
	}
	if (tx1 >= tx0)
		LP_FbTouch(tx0, cy0, tx1 - tx0 + 1, cy1 - cy0 + 1);
}

// --- the sprite tasks ---------------------------------------------------------

// BanriLogo_reg (sub_0602BC56): bucket 7 type 2 at (160, 132), no id yet,
// the 3D state {0, 0, z 320.0} with the tilt -64.0 (a quarter turn about
// x: edge-on), the sequence 0x060720F4.
static void BanriStart(void)
{
	tm.banri_on = 1;
	tm.banri_id = -1;
	tm.banri_state = 0;
	tm.seq_i = 0;
	tm.seq_left = banri_seq[0][1];
	tm.banri_angle = -(64 << 16);
}

// BanriLogo (0x0602BD9C): the state (0x06066308), then the skip flag
// zeroes the tilt, then the quad through sub_06024644.
static void BanriFrame(void)
{
	if (!tm.banri_on)
		return;
	if (tm.banri_state == 0) {
		// sub_0602BE6C: the skip flag jumps to the logo; else the sequence
		// player (sub_060293DA): the entry's id, its frames counted down,
		// the 0-frame entry shown once and the state advanced
		if (tm.skip) {
			tm.banri_id = DEF_TRIPLE;
			tm.banri_state = 1;
		} else {
			tm.banri_id = banri_seq[tm.seq_i][0];
			if (banri_seq[tm.seq_i][1] == 0) {
				tm.banri_state = 1;
			} else if (--tm.seq_left <= 0) {
				++tm.seq_i;
				tm.seq_left = banri_seq[tm.seq_i][1];
			}
		}
	} else {
		// sub_0602BEB8: the tilt back to flat, 4.0 a frame
		if (tm.banri_angle < 0)
			tm.banri_angle += 4 << 16;
	}
	if (tm.skip)
		tm.banri_angle = 0;
}

static void BanriDraw(void)
{
	const sh_def_t *d;
	int32_t cs, sn;
	int64_t kt, kb;
	int32_t zt, zb, yt, yb;
	int xt0, xt1, xb0, xb1, syt, syb;

	if (!tm.banri_on || tm.banri_id < 0)
		return;
	d = &sh_title_def[tm.banri_id];
	// the corners (hx, hy) .. (hx + w - 1, hy + h - 1) rotated about x by
	// the angle: y' = y cos a, z' = 320 + y sin a; screen = (160, 132) +
	// (x, y') * 320 / z' (sub_06024744 / sub_06024874)
	cs = sh_trig_cos((uint32_t) tm.banri_angle);
	sn = sh_trig_sin((uint32_t) tm.banri_angle);
	yt = d->hy;
	yb = d->hy + d->h - 1;
	zt = (320 << 16) + (int32_t) (((int64_t) yt * sn));
	zb = (320 << 16) + (int32_t) (((int64_t) yb * sn));
	if (zt <= 0 || zb <= 0)
		return;
	kt = ((int64_t) 320 << 32) / zt;      // 320 / z' in 16.16
	kb = ((int64_t) 320 << 32) / zb;
	xt0 = 160 + (int) ((d->hx * kt) >> 16);
	xt1 = 160 + (int) (((d->hx + d->w - 1) * kt) >> 16);
	xb0 = 160 + (int) ((d->hx * kb) >> 16);
	xb1 = 160 + (int) (((d->hx + d->w - 1) * kb) >> 16);
	syt = 132 + (int) ((((int64_t) yt * cs >> 16) * kt) >> 16);
	syb = 132 + (int) ((((int64_t) yb * cs >> 16) * kb) >> 16);
	// sub_06024644: wider than 504 or taller than 255, the quad collapses
	if (xt1 - xt0 > 504 || xb1 - xb0 > 504 || syb - syt > 255)
		return;
	if (syb < syt)
		syb = syt;
	Trapezoid((unsigned) tm.banri_id, xt0 - CROP_X, xt1 - CROP_X, syt, xb0 - CROP_X, xb1 - CROP_X, syb);
}

// Copyright1 (0x0602C354): the trademark line from x 320 at y 216, a
// pixel left a frame, the JTB credit 480 px behind it. Copyright3
// (0x0602C47A): the 1995 line the same way. No hot spots (their
// definitions' are zero).
static void TickersFrame(void)
{
	if (tm.copy1_on)
		tm.copy1_x -= 1 << 16;
	if (tm.copy3_on)
		tm.copy3_x -= 1 << 16;
}

static void TickersDraw(void)
{
	if (tm.copy1_on) {
		SpriteAt(DEF_TICKER, (tm.copy1_x >> 16) - CROP_X, 216);
		SpriteAt(DEF_JTB, (tm.copy1_x >> 16) + 480 - CROP_X, 216);
	}
	if (tm.copy3_on)
		SpriteAt(DEF_ACTIVISION_1995, (tm.copy3_x >> 16) - CROP_X, 216);
}

// Menu (0x0602C070): PRESS START BUTTON at (160, 187), blinking on the
// frame counter's bit 4, until the menu; then ORIGINAL MODE (160, 174),
// ARCADE MODE (160, 189), OPTIONS (160, 204), the item lit. MenuCur
// (0x0602C254): the cursor pair at x 86 and 231, y 176 + 15 * item.
static void MenuDraw(void)
{
	if (tm.menu_on) {
		if (tm.state != 2) {
			if (!(frames & 0x10) && !tm.exiting)
				Sprite(DEF_PRESS_START, 160, 187);
		} else {
			// the first definition of each pair is the lit one (0x0602C0E0..)
			Sprite(DEF_ORIGINAL + (tm.item != 0), 160, 174);
			Sprite(DEF_ARCADE + (tm.item != 1), 160, 189);
			Sprite(DEF_OPTIONS + (tm.item != 2), 160, 204);
		}
	}
	if (tm.cur_on && tm.state == 2) {
		Sprite(DEF_CURSOR, 86, 176 + 15 * tm.item);
		Sprite(DEF_CURSOR, 231, 176 + 15 * tm.item);
	}
}

// --- TitleMain ---------------------------------------------------------------------

// The menu's tasks at t1 == 450 (0x0602B4F6..): ShanLogo, Menu, SunLogo,
// MenuCur -- BanriLogo was registered at 390 and keeps its sequence; the
// skip path (0x0602BA34..) re-registers all five after EveDelAll.
static void MenuTasksStart(void)
{
	tm.shan_on = 1;
	tm.menu_on = 1;
	tm.sun_on = 1;
	tm.cur_on = 1;
}

// sub_060274D2(1, 4, 0, 0, 0) then sub_06027548(1, 0xC, .., -4): colour
// offset B on NBG0 from `from` to -4 over 12 frames.
static void PhotoDim(int from)
{
	int8_t a[3], b[3] = { -4, -4, -4 };
	int k;

	for (k = 0; k < 3; ++k) {
		off_b[k] = from;
		a[k] = (int8_t) from;
	}
	LP_ColRampStart(&fade_b, 0xC, -1, -1, a, b);
}

// sub_0602745A: colour offset A to -31 over 0x28 frames and the sound
// fade; the next scene when the ramp ends.
static void Leave(int next)
{
	int8_t from[3], black[3] = { -31, -31, -31 };
	int k;

	if (tm.exiting)
		return;
	for (k = 0; k < 3; ++k)
		from[k] = (int8_t) off_a[k];
	LP_ColRampStart(&fade_a, 0x28, -1, -1, from, black);
	tm.exiting = 1;
	tm.next = next;
#ifdef SH_HAVE_AUDIO
	if (LP_SoundUp())
		LPS_MusicFadeOut(0x28 * 1000 / 60);
#endif
}

// The item picked (0x0602B6E6..): ORIGINAL MODE = the free mode (one
// pad, stage 0) into GameMain; ARCADE MODE into SelMain; OPTIONS into
// ConfMain.
static void Pick(void)
{
	if (!tm.exiting)
		LP_SfxPlaySe(0xC);
	if (tm.item == 0) {
		lp_game.free_mode = 1;
		lp_game.stage = 0;
		Leave(LP_NEXT_CLASSIC);
	} else if (tm.item == 1) {
		lp_game.free_mode = 0;
		Leave(LP_NEXT_SELECT);
	} else {
		Leave(LP_NEXT_CONFIG);
	}
}

// TitleMain's frame (0x0602B428).
static void TitleFrame(const sh_cursor_in_t *in)
{
	int menu_input = !tm.exiting && tm.state == 2;

	tm.t1 = (uint16_t) ((tm.t1 + 1) & 0x7FFF);
	if (tm.state != 2 && tm.t2 < 0x7FFF)
		tm.t2++;
	if (tm.state != 0 && tm.t3 < 0x7FFF)
		tm.t3++;
	(void) sh_rng_next(&lp_game.rng);          // sub_06024188 once a frame
	if (tm.state == 0) {
		// the intro: BanriLogo at 390, ShanLogo and the menu's tasks at
		// 450 with the photograph dimmed for the menu; the pan from 60 to
		// 332 (NBG0's y from 272 to 0, a pixel a frame)
		if (tm.t1 == 390)
			BanriStart();
		if (tm.t1 == 450) {
			MenuTasksStart();
			tm.state = 1;
			PhotoDim(0);
		}
		if (tm.t1 >= 60 && tm.t1 <= 332)
			tm.scroll = 332 - tm.t1;
	}
	// the tickers' clock (+0x18, from state 1): Copyright1 at 50,
	// Copyright3 at 658, both killed at 1238, the clock reset at 1298
	if (tm.t3 == 0x32) {
		tm.copy1_on = 1;
		tm.copy1_x = 320 << 16;
	}
	if (tm.t3 == 658) {
		tm.copy3_on = 1;
		tm.copy3_x = 320 << 16;
	}
	if (tm.t3 == 1238)
		tm.copy1_on = tm.copy3_on = 0;
	if (tm.t3 == 1298)
		tm.t3 = 0;
	// the menu (0x0602B5C4..): Up / Down at once and every fourth frame
	// past twelve held; the item clamped; the idle clock reset
	if (menu_input) {
		int up = in->up >= 0, down = in->down >= 0;

		if (up || down)
			tm.held++;
		else
			tm.held = -1;
		if (tm.held == 0 || (tm.held > 12 && (tm.held & 3) == 0)) {
			if (up) {
				if (--tm.item < 0)
					tm.item = 0;
				else
					LP_SfxPlaySe(6);
				tm.t2 = 0;
			}
			if (down) {
				if (++tm.item > 2)
					tm.item = 2;
				else
					LP_SfxPlaySe(6);
				tm.t2 = 0;
			}
		}
		if (in->pick == 0)
			Pick();
	}
	// PRESS START (0x0602B8DA): Start after 30 frames opens the menu, SFX 1
	if (!tm.exiting && tm.t1 > 0x1E && tm.state == 1 &&
	    (in->start == 0 || (LP_PadMouse() && in->pick == 0))) {
		tm.state = 2;
		LP_SfxPlaySe(1);
	}
	// the menu's cancel (0x0602B9AA): back to PRESS START, SFX 0xF
	if (!tm.exiting && tm.state == 2 && in->cancel == 0) {
		tm.t2 = 0;
		tm.state = 1;
		LP_SfxPlaySe(0xF);
	}
	// 0x0602B9D4: a return (state -1), or Start during the intro: the
	// sprite tasks re-registered with the logos in place, the pan done
	if (tm.state == -1 || (tm.state == 0 && !tm.exiting &&
	                       (in->start == 0 || (LP_PadMouse() && in->pick == 0)))) {
		tm.state = (int8_t) (tm.from == 0 ? 1 : 2);
		tm.skip = 1;
		tm.copy1_on = tm.copy3_on = 0;         // EveDelAll(E544)
		BanriStart();
		MenuTasksStart();
		tm.scroll = 0;
		if (tm.from == 0)
			PhotoDim(0);
	}
	// the idle clock: +0x16 == 2100 -> the fade, DemoMain_reg (the
	// attract)
	if (tm.t2 == 2100)
		Leave(LP_NEXT_DEMO);
	BanriFrame();
	TickersFrame();
}

#ifdef LP_AUTOPILOT
// AUTOPILOT=1 (lp_pad.h): the intro plays out, then Start, then ORIGINAL
// MODE for the run's first parts, ARCADE MODE after, picked with Up / Down
// and A.
static uint16_t TitleAuto(void)
{
	int want = lp_auto_run < LP_AUTO_ORIGINAL ? 0 : 1;

	if (tm.exiting || tm.state == 0)
		return 0;
	if (tm.state == 1)
		return LP_AutoPulse(GAMEPAD_BTN_START);
	if (tm.state != 2)
		return 0;
	if (tm.item != want)
		return LP_AutoPulse(tm.item < want ? GAMEPAD_BTN_DOWN : GAMEPAD_BTN_UP);
	return LP_AutoPulse(GAMEPAD_BTN_A);
}
#endif

int LP_SceneTitle(void)
{
	sh_cursor_in_t in;
	int8_t black[3] = { -31, -31, -31 }, zero[3] = { 0, 0, 0 };
	int k, last_scroll = -1;
	uint32_t t_start, ticks = 0;

	// TitleMain_reg (sub_0602B22C): the flags, scene 0, the free mode off,
	// the mouse threshold, BGM 0x1B, the pan at 272 (or 0 with the logos
	// in place when returning), colour offset A from -31 (sub_060273D2)
	LP_LzUnpack(spr_pix, &sh_title_lz);
	LP_LzUnpack(bm_pix, &sh_title_bm_lz);
	// sub_06022B00: the record written if anything in it changed
	LP_GameSaveStore();
	// 0x0609E5A8 = the demo count % 4: the attract's game (Classic, Great
	// Wall and Beijing here; Golden Tile falls back to Classic)
	lp_game.mode = (uint8_t) (lp_game.demo_count % 4 == 1 ? 1 : lp_game.demo_count % 4 == 2 ? 2 : 0);
	memset(&tm, 0, sizeof tm);
	tm.from = lp_game.title_from;
	tm.held = -1;
	tm.banri_id = -1;
	lp_game.free_mode = 0;
	lp_game.reentered = 1;
	for (k = 0; k < 3; ++k) {
		off_a[k] = -31;
		off_b[k] = 0;
	}
	fade_a.active = fade_b.active = 0;
	if (tm.from == 0) {
		tm.state = 0;
		tm.item = 0;
		tm.scroll = 272;
		LP_ColRampStart(&fade_a, 0x1E, -1, -1, black, zero);
	} else {
		int8_t dim[3] = { -4, -4, -4 };

		tm.state = -1;
		tm.item = (int16_t) (tm.from - 1);
		tm.scroll = 0;
		LP_ColRampStart(&fade_a, 0xC, -1, -1, black, zero);
		for (k = 0; k < 3; ++k)
			off_b[k] = -31;
		LP_ColRampStart(&fade_b, 0xC, -1, -1, black, dim);
	}
	PalSet(0, 0);
	Palette();
	LP_FbBackdrop(0);                        // the framebuffer: the sprites over transparency
	LP_VideoAuxOpen(0, LP_FB_H);
	ring_s = -1;
	PhotoScroll();
	LP_PadHoldInit();
	LP_SfxInit();
	LP_SfxPlayBgm(0x1B);

	t_start = LP_ClockMS();
	for (;;) {
		uint32_t due = (LP_ClockMS() - t_start) * 3 / 50;
		int pal_dirty = 0;

		if (due <= ticks)
			due = ticks + 1;
		if (due > ticks + 8)
			due = ticks + 8;
		while (ticks < due) {
			++ticks;
			++frames;
			LP_ProfStep();
#ifdef LP_AUTOPILOT
			lp_auto_pad = TitleAuto();
#endif
			LP_PadHoldFrame();
			LP_PadCursorIn(&in);
			LP_PtrFrame();
			if (LP_PtrOn() && tm.state == 2 && !tm.exiting) {
				// the XN-110 on the menu: an item under the pointer is the
				// item (a move lights it, a click picks it); a click off
				// the items does nothing
				int k, over = -1;

				for (k = 0; k < 3; ++k)
					if (LP_PtrIn(160 - 64 - CROP_X, 174 + 15 * k - 7, 128, 15))
						over = k;
				if (over >= 0 && (LP_PtrMoved() || in.pick == 0) && over != tm.item) {
					tm.item = (int16_t) over;
					tm.t2 = 0;
					LP_SfxPlaySe(6);
				}
				if (over < 0 && in.pick == 0)
					in.pick = -1;
			}
			TitleFrame(&in);
			if (fade_a.active && LP_ColRampFrame(&fade_a, off_a))
				pal_dirty = 1;
			if (fade_b.active && LP_ColRampFrame(&fade_b, off_b))
				pal_dirty = 1;
		}
		if (pal_dirty)
			Palette();
		if (fade_a.active || fade_b.active)
			LP_PROF_FLAG(LP_PF_FADE);
		LP_ProfMark(LP_PH_LOGIC);
		if (tm.scroll != last_scroll) {
			PhotoScroll();
			last_scroll = tm.scroll;
			LP_PROF_FLAG(LP_PF_SCROLL);
		}
		LP_ProfMark(LP_PH_SCROLL);
		if (!tm.baked && tm.state != 0 && tm.scroll == 0 && tm.shan_on && tm.sun_on &&
		    tm.banri_on && tm.banri_id == DEF_TRIPLE && tm.banri_angle == 0)
			BakeLogos();
		LP_ProfMark(LP_PH_DRAW);
		LP_FbClear();
		LP_ProfMark(LP_PH_CLEAR);
		// bucket 7, LIFO: the later-registered tasks draw beneath
		TickersDraw();
		if (tm.cur_on || tm.menu_on)
			MenuDraw();
		if (!tm.baked) {
			if (tm.sun_on)
				Sprite(DEF_ACTIVISION, 160, 151);
			if (tm.shan_on)
				Sprite(DEF_SHANGHAI, 160, 48);
			BanriDraw();
		}
#ifdef LP_DEBUG_INPUT
		LP_InputDebugDraw();
#endif
		if (tm.state == 2)
			LP_PtrDraw();                    // the menu's items take the mouse
		LP_VideoPresent();

		if (tm.exiting && !fade_a.active) {
			lp_game.title_from = 0;
			LP_VideoAuxClose();
			return tm.next;
		}
	}
}
