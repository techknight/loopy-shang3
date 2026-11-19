// Shanghai: Triple Threat for the Casio Loopy
// Copyright (C) 2026 Derek Quenneville
// SPDX-License-Identifier: GPL-2.0-or-later
//
// The ending after the last stage: EndMain (sub_06030A84 / body
// 0x06030B70, scene 7) -- the congratulation over the
// last stage's photograph, the temple hall, the two credits crawls, then
// the finale: the candles lit and the room brightening, the doors swinging
// open, the FIN mark zooming in -- with its tasks Candle (0x0603119C),
// Door (0x0603140C) and Fin (0x060316C4). Then the ranking.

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
#include "lp_game.h"
#include "lps.h"
#if __has_include("sh_audio.h")
#include "sh_audio.h"
#endif
#include "cursor.h"
#include "sh_assets.h"
#include "sh_game.h"
#include "sh_end.h"
#include "lp_prof.h"

int LP_SoundUp(void);

#define CROP_X SH_END_CROP_X
#define LINE_RING 16                       // the NBG2 map's 64 rows: 16 lines of two rows
#define LINE_BYTES (SH_END_LINE_W * SH_END_LINE_H)

enum { DEF_CANDLE_0 = 0, DEF_DOOR = 5, DEF_FIN = 6 };

// Two picture-sized buffers: A holds the stage photograph (320 wide), then
// the hall; B the congratulation picture, then the credits' line ring.
static uint8_t buf_a[SH_ST_W * SH_ST_H];
static uint8_t buf_b[SH_ST_W * SH_ST_H] __attribute__((aligned(4)));   // BlitLine reads words
static uint8_t layer[LP_FB_W * LP_FB_H];           // the composed background the frame restores from
static uint8_t spr_pix[SH_END_RAW];
static uint16_t cur_pal[256];
static int off_a[3], off_b[3];                     // colour offsets: A the sprites and NBGs, B the picture (RBG0)
static int dark_spr, dark_pic;                     // the colour-RAM offsets of the finale (-10 -> 0)
static lp_colramp_t fade_a, fade_b, light;
static uint32_t frames;
static const uint8_t bayer4[16] = { 0, 8, 2, 10, 12, 4, 14, 6, 3, 11, 1, 9, 15, 7, 13, 5 };

// EndMain's record (work 0x20) and its tasks.
static struct {
	uint16_t t;              // +0x0E
	int16_t t2;              // +0x10: the second clock
	uint8_t exiting;         // +0x12
	uint8_t state;           // +0x18: 0 the congratulation, 1 the hall, 2 / 3 the crawls, 4 the finale
	uint8_t go;              // +0x1A: the finale
	uint8_t fin_done;        // +0x1B: Fin at 240 -- a button leaves
	uint8_t candle_done;     // +0x1C: Candle at 1800 -- the ending leaves
	int level_pic1;          // the congratulation's dissolve (0..32)
	int level_hall;          // the hall's dissolve over it (0..32)
	int scroll;              // 0x060A0EA0's y: t / 2 (& 0x1FF)
	int line_def[LINE_RING]; // the ring's lines (-1 none): definition, and their pixel rows
	int line_row[LINE_RING];
	int line_n;              // lines placed so far in the current crawl
	int cred_level;          // the credits layer's dissolve (0..32)
	// Candle (work 0x50): the sequence over sh_end_candle_seq, looping
	uint8_t candle_state; int16_t candle_t; int8_t seq_i, seq_left; int candle_id;
	// Door (work 0x60): the tilt about y, 16.16 (256.0 a turn)
	uint8_t door_state; int16_t door_t; int32_t door_angle;
	// Fin (work 0x60)
	uint8_t fin_state; int16_t fin_t; int32_t fin_z; int fin_id;
	int next;
} em;

static void PalSet(unsigned i, uint16_t c)
{
	cur_pal[i] = c;
	LP_PalSet(i, c);
}

// The palette: the stage photograph's entries (the game palette's photo
// region) under colour offset B, the rest (the ending's own) under A;
// the finale's colour-RAM offsets darken the sprites and the hall.
static void Palette(void)
{
	unsigned i;
	int pic = sh_stage_pic[29] < 0 ? 0 : sh_stage_pic[29];

	for (i = 1; i < 256; ++i) {
		uint16_t c;

		if (i >= SH_PAL_PHOTO_BASE) {
			c = em.state == 0 ? sh_game_pal[0][pic][i] : 0;
			if (em.state == 0)
				c = LP_ColOffset(c, off_b[0], off_b[1], off_b[2]);
		} else {
			c = sh_end_pal[i];
			if (i >= SH_END_PHOTO_BASE) {
				c = LP_ColOffset(c, dark_pic, dark_pic, dark_pic);
				c = LP_ColOffset(c, off_b[0], off_b[1], off_b[2]);
			} else if (i <= SH_END_SPRITE_N) {
				c = LP_ColOffset(c, dark_spr, dark_spr, dark_spr);
				c = LP_ColOffset(c, off_a[0], off_a[1], off_a[2]);
			} else
				c = LP_ColOffset(c, off_a[0], off_a[1], off_a[2]);
		}
		PalSet(i, c);
	}
}

// --- blits -------------------------------------------------------------------------

// A picture's pixels dissolved into the layer: the dither cells whose value
// crosses [from, to) are written (a monotonic 4x4 ordered dissolve).
static void DissolveInto(const uint8_t *src, int src_w, int src_x0, int from, int to)
{
	int dy, dx, y, x;

	for (dy = 0; dy < 4; ++dy)
		for (dx = 0; dx < 4; ++dx) {
			int v = bayer4[dy * 4 + dx] * 2;

			if (v < from || v >= to)
				continue;
			for (y = dy; y < LP_FB_H; y += 4) {
				const uint8_t *s = src + y * src_w + src_x0;
				uint8_t *d = layer + y * LP_FB_W;

				for (x = dx; x < LP_FB_W; x += 4)
					if (s[x])
						d[x] = s[x];
			}
		}
	LP_FbBackdrop(layer);
}

// A sprite's pixels into the frame, 0 skipped, clipped.
LP_RAMFUNC static void Blit(const uint8_t *src, int w, int h, int sx, int sy)
{
	int x0 = sx < 0 ? -sx : 0, y0 = sy < 0 ? -sy : 0;
	int x1 = sx + w > LP_FB_W ? LP_FB_W - sx : w;
	int y1 = sy + h > LP_FB_H ? LP_FB_H - sy : h;
	int r, c;
	uint8_t *fb = LP_Fb();

	if (x0 >= x1 || y0 >= y1)
		return;
	for (r = y0; r < y1; ++r) {
		const uint8_t *s = src + r * w + x0;
		uint8_t *d = fb + (sy + r) * LP_FB_W + sx + x0;

		for (c = x0; c < x1; ++c, ++s, ++d)
			if (*s)
				*d = *s;
	}
	LP_FbTouch(sx + x0, sy + y0, x1 - x0, y1 - y0);
}

// A credits line (256 wide at column 0, 4-byte aligned rows) into the
// frame, 0 skipped: mostly blank, so a word of four zeros is passed in one
// read. The plain Blit's byte loop over the ~15 lines on screen was the
// bulk of the ending's 112 ms frames (2026-11-18 console profile).
LP_RAMFUNC static void BlitLine(const uint8_t *src, int sy)
{
	int y0 = sy < 0 ? -sy : 0;
	int y1 = sy + SH_END_LINE_H > LP_FB_H ? LP_FB_H - sy : SH_END_LINE_H;
	int r, c, top = -1, bot = -1;
	uint8_t *fb = LP_Fb();

	for (r = y0; r < y1; ++r) {
		const uint32_t *s = (const uint32_t *) (src + r * SH_END_LINE_W);
		uint8_t *d = fb + (sy + r) * LP_FB_W;

		for (c = 0; c < SH_END_LINE_W / 4; ++c) {
			uint32_t v = s[c];

			if (!v)
				continue;
			if (top < 0)
				top = r;
			bot = r;
			{
				const uint8_t *p = (const uint8_t *) &s[c];
				uint8_t *q = d + c * 4;

				if (p[0]) q[0] = p[0];
				if (p[1]) q[1] = p[1];
				if (p[2]) q[2] = p[2];
				if (p[3]) q[3] = p[3];
			}
		}
	}
	if (top >= 0)
		LP_FbTouch(0, sy + top, SH_END_LINE_W, bot - top + 1);
}

// The same through the dither at `ratio` (0..32).
static void BlitDither(const uint8_t *src, int w, int h, int sx, int sy, int ratio)
{
	int x0 = sx < 0 ? -sx : 0, y0 = sy < 0 ? -sy : 0;
	int x1 = sx + w > LP_FB_W ? LP_FB_W - sx : w;
	int y1 = sy + h > LP_FB_H ? LP_FB_H - sy : h;
	int r, c;
	uint8_t *fb = LP_Fb();

	if (ratio >= 32) {
		Blit(src, w, h, sx, sy);
		return;
	}
	if (ratio <= 0 || x0 >= x1 || y0 >= y1)
		return;
	for (r = y0; r < y1; ++r) {
		const uint8_t *s = src + r * w + x0;
		uint8_t *d = fb + (sy + r) * LP_FB_W + sx + x0;
		const uint8_t *row = bayer4 + ((sy + r) & 3) * 4;

		for (c = x0; c < x1; ++c, ++s, ++d)
			if (*s && row[(sx + c) & 3] * 2 < ratio)
				*d = *s;
	}
	LP_FbTouch(sx + x0, sy + y0, x1 - x0, y1 - y0);
}

// A definition scaled over the rectangle (X0, Y0)..(X1, Y1) inclusive,
// nearest sampled (the FIN mark's zoom).
static void Scaled(unsigned def, int X0, int Y0, int X1, int Y1)
{
	const sh_def_t *d = &sh_end_def[def];
	const uint8_t *src = spr_pix + d->off;
	int W = X1 - X0 + 1, H = Y1 - Y0 + 1, dy, sy = 0, acc = 0;
	uint8_t *fb = LP_Fb();
	int cx0 = X0 < 0 ? 0 : X0, cx1 = X1 >= LP_FB_W ? LP_FB_W - 1 : X1;
	int cy0 = Y0 < 0 ? 0 : Y0, cy1 = Y1 >= LP_FB_H ? LP_FB_H - 1 : Y1;

	if (W <= 0 || H <= 0 || cx0 > cx1 || cy0 > cy1)
		return;
	for (dy = Y0; dy <= cy1; ++dy) {
		if (dy >= cy0) {
			const uint8_t *row = src + sy * d->w;
			uint8_t *dst = fb + dy * LP_FB_W;
			int x, sx = 0, ex = 0;

			for (x = X0; x <= X1; ++x) {
				if (x >= cx0 && x <= cx1 && row[sx])
					dst[x] = row[sx];
				ex += d->w;
				while (ex >= W) {
					ex -= W;
					++sx;
				}
				if (sx >= d->w)
					sx = d->w - 1;
			}
		}
		acc += d->h;
		while (acc >= H) {
			acc -= H;
			++sy;
		}
		if (sy >= d->h)
			sy = d->h - 1;
	}
	LP_FbTouch(cx0, cy0, cx1 - cx0 + 1, cy1 - cy0 + 1);
}

// A door leaf: the texture's columns from the hinge column (x = xh, rows
// yh0..yh1) to the free edge (x = xe, rows ye0..ye1), a column at a time,
// nearest sampled -- VDP1's distorted sprite for a quad turned about a
// vertical axis. `mirror` reads the texture right to left.
static void Leaf(int xh, int yh0, int yh1, int xe, int ye0, int ye1, int mirror)
{
	const sh_def_t *d = &sh_end_def[DEF_DOOR];
	const uint8_t *src = spr_pix + d->off;
	int step = xe >= xh ? 1 : -1, n = (xe - xh) * step, i;
	uint8_t *fb = LP_Fb();
	int tx0 = xh < xe ? xh : xe, tx1 = xh < xe ? xe : xh;

	// Closed (the angle 0, all through the credits): the leaf is the
	// door's art 1:1 -- the right leaf's mirror and its leftward step
	// cancel -- so the plain blit. Scaled column by column it was most of
	// the ending's frame (2026-11-18 profile: the credits at ~9 fps).
	if (n == d->w - 1 && ye0 == yh0 && ye1 == yh1 && yh1 - yh0 + 1 == d->h &&
	    (step > 0) == !mirror) {
		Blit(src, d->w, d->h, step > 0 ? xh : xh - n, yh0);
		return;
	}
	for (i = 0; i <= n; ++i) {
		int x = xh + i * step;
		int sx = n ? i * (d->w - 1) / n : 0;
		int y0 = yh0 + (n ? (ye0 - yh0) * i / n : 0);
		int y1 = yh1 + (n ? (ye1 - yh1) * i / n : 0);
		int h = y1 - y0 + 1, y, sy = 0, acc = 0;

		if (x < 0 || x >= LP_FB_W || h <= 0)
			continue;
		if (mirror)
			sx = d->w - 1 - sx;
		for (y = y0; y <= y1; ++y) {
			uint8_t v = src[sy * d->w + sx];

			if (y >= 0 && y < LP_FB_H && v)
				fb[y * LP_FB_W + x] = v;
			acc += d->h;
			while (acc >= h) {
				acc -= h;
				++sy;
			}
			if (sy >= d->h)
				sy = d->h - 1;
		}
	}
	LP_FbTouch(tx0, 0, tx1 - tx0 + 1, LP_FB_H);
}

// --- the tasks ---------------------------------------------------------------------

// Candle (reg sub_060310D4: bucket 5 at (128, 160), definition 0 unlit):
// state 0 waits for the finale, then the sequence {1, 4} {2, 4} {3, 4}
// {4, 4} looping; 20 frames in, the colour-RAM offsets of the sprites'
// and the picture's palettes ramp from -10 to 0 over 120 (the room
// brightens); at 1800 the ending leaves.
static void CandleFrame(void)
{
	if (em.candle_state == 0) {
		if (!em.go)
			return;
		em.candle_state = 1;
		em.candle_t = 0;
		em.seq_i = 0;
		em.seq_left = (int8_t) sh_end_candle_seq[1];
		return;
	}
	em.candle_t = (int16_t) ((em.candle_t + 1) & 0x7FFF);
	if (em.candle_t == 20) {
		int8_t from[3] = { -10, -10, -10 }, to[3] = { 0, 0, 0 };

		LP_ColRampStart(&light, 0x78, -1, -1, from, to);
	}
	if (em.candle_t == 1800)
		em.candle_done = 1;
	// sub_06029436: the looping sequence player
	em.candle_id = sh_end_candle_seq[em.seq_i * 2];
	if (--em.seq_left <= 0) {
		em.seq_i++;
		if (sh_end_candle_seq[em.seq_i * 2 + 1] == 0)
			em.seq_i = 0;
		em.seq_left = (int8_t) sh_end_candle_seq[em.seq_i * 2 + 1];
	}
}

// Door (reg sub_060312EC: type 2 bucket 6 at (160, 120), definition 5, the
// 3D state at z 320 with y 8.0): state 0 counts to 60 and waits for the
// finale; state 1 counts 30 frames, then the angle about y falls half a
// degree-unit a frame to -62.0. Two leaves: the left at x -56 with the
// angle, the right at +56 mirrored with the angle negated.
static void DoorFrame(void)
{
	if (em.door_state == 0) {
		if (em.door_t < 60)
			em.door_t++;
		if (em.go) {
			em.door_t = 0;
			em.door_state = 1;
		}
	} else {
		if (em.door_t < 30) {
			em.door_t++;
			return;
		}
		if (em.door_angle > -(62 << 16))
			em.door_angle -= 0x8000;
	}
}

// Fin (reg sub_060315A4: type 2 bucket 0 at (168, 104), no definition yet,
// z 320): state 0 counts to 90 and waits for the finale, then z = 5120;
// state 1 shows the mark (6) at 60, flags the ending at 240, and brings
// z down 30.0 a frame to 320.
static void FinFrame(void)
{
	if (em.fin_state == 0) {
		if (em.fin_t < 90)
			em.fin_t++;
		if (em.go) {
			em.fin_z = 5120 << 16;
			em.fin_id = -1;
			em.fin_t = 0;
			em.fin_state = 1;
		}
	} else {
		em.fin_t = (int16_t) ((em.fin_t + 1) & 0x7FFF);
		if (em.fin_t >= 60)
			em.fin_id = DEF_FIN;
		if (em.fin_t == 240)
			em.fin_done = 1;
		if (em.fin_z > (320 << 16))
			em.fin_z -= 30 << 16;
		else
			em.fin_z = 320 << 16;
	}
}

// --- EndMain -----------------------------------------------------------------------

// A credits line placed (sub_06026EE4 into the NBG2 map at row 32 + 2 n,
// column 2): unpacked into the ring, its pixel row kept.
static void LinePlace(int def)
{
	int slot = em.line_n % LINE_RING;

	if (def > 0)
		LP_LzUnpack(buf_b + slot * LINE_BYTES, &sh_end_line_lz[def]);
	em.line_def[slot] = def;
	em.line_row[slot] = ((2 * em.line_n + 32) & 63) * 8;
	em.line_n++;
}

static void CrawlClear(void)
{
	int k;

	for (k = 0; k < LINE_RING; ++k)
		em.line_def[k] = -1;
	em.line_n = 0;
}

// The crawl: the scroll a half pixel a frame; every 32 frames the table's
// next line (0 = blank, -1 = the end) into the map below the screen.
static int Crawl(const int8_t *table, int n)
{
	int k = em.t / 32;

	em.scroll = (em.t / 2) & 0x1FF;
	if ((em.t & 0x1F) == 0) {
		if (k >= n || table[k] < 0)
			return 1;
		LinePlace(table[k]);
	}
	return 0;
}

static void EndFrame(const sh_cursor_in_t *in)
{
	em.t = (uint16_t) ((em.t + 1) & 0x7FFF);
	em.t2 = (int16_t) ((em.t2 + 1) & 0x7FFF);
	switch (em.state) {
	case 0:
		// the congratulation (NBG2) from transparent to opaque over 180
		// frames; at 480 the hall replaces the photograph and the
		// congratulation fades out over 180, the sprites and the hall
		// darkened by 10
		if (em.t <= 180) {
			int level = em.t * 32 / 180;

			if (level != em.level_pic1) {
				DissolveInto(buf_b, LP_FB_W, 0, em.level_pic1, level);
				em.level_pic1 = level;
			}
		}
		if (em.t == 480) {
			LP_LzUnpack(buf_a, &sh_end_hall_lz);
			em.state = 1;
			em.t = 0;
			dark_spr = dark_pic = -10;
			Palette();
		}
		break;
	case 1:
		if (em.t <= 180) {
			int level = em.t * 32 / 180;

			if (level != em.level_hall) {
				DissolveInto(buf_a, LP_FB_W, 0, em.level_hall, level);
				em.level_hall = level;
			}
		}
		if (em.t == 180) {
			// the credits' cells, the map cleared, NBG2 back over 60 frames,
			// BGM 0x11 (part 2)
			CrawlClear();
			em.cred_level = 0;
			LP_SfxPlayBgm(0x11);
			em.state = 2;
			em.t = 0;
		}
		break;
	case 2:
		if (em.t <= 60)
			em.cred_level = em.t * 32 / 60;
		if (Crawl(sh_end_crawl1, SH_END_CRAWL1_N)) {
			CrawlClear();
			em.state = 3;
			em.t = 0;
		}
		break;
	case 3:
		if (Crawl(sh_end_crawl2, SH_END_CRAWL2_N)) {
			CrawlClear();
			em.t2 = -1;
			em.state = 4;
		}
		break;
	default:
		em.scroll = (em.t / 2) & 0x1FF;
		if (em.t2 >= 16)
			em.go = 1;
		break;
	}
	CandleFrame();
	DoorFrame();
	FinFrame();
	// the exit (0x06030BA0): the candles' end, or the FIN's 240 frames and
	// a pick or B: colour offsets A and B to -31 over 0x28 with the sound
	// fade, then the ranking (sub_0603336E)
	if (!em.exiting && (em.candle_done || (em.fin_done && (in->pick == 0 || in->start == 0 || in->cancel == 0)))) {
		int8_t from_a[3], from_b[3], black[3] = { -31, -31, -31 };
		int k;

		for (k = 0; k < 3; ++k) {
			from_a[k] = (int8_t) off_a[k];
			from_b[k] = (int8_t) off_b[k];
		}
		LP_ColRampStart(&fade_a, 0x28, -1, -1, from_a, black);
		LP_ColRampStart(&fade_b, 0x28, -1, -1, from_b, black);
		em.exiting = 1;
#ifdef SH_HAVE_AUDIO
		if (LP_SoundUp())
			LPS_MusicFadeOut(0x28 * 1000 / 60);
#endif
	}
}

// The frame: the candles (bucket 5), the doors (6), the FIN mark (bucket
// 0, on top of the sprites), then the credits lines at their scrolled
// rows -- NBG2 (priority 6) lies above the sprites (5).
static void Draw(void)
{
	int k;

	if (em.state >= 1) {
		const sh_def_t *d = &sh_end_def[em.candle_id];

		Blit(spr_pix + d->off, d->w, d->h, 128 + d->hx - CROP_X, 160 + d->hy);
	}
	if (em.state >= 1) {
		// the leaves: the hinge at x +-56 stays 1:1; the free edge (56
		// columns out) at x' = 56 cos a, z' = 320 + 56 sin a, its rows
		// scaled by 320 / z' (sub_06024744 / sub_06024874)
		int32_t cs = sh_trig_cos((uint32_t) em.door_angle), sn = sh_trig_sin((uint32_t) em.door_angle);
		int32_t z = (320 << 16) + (int32_t) (((int64_t) 55 * sn));
		int64_t k2 = ((int64_t) 320 << 32) / z;
		int ex = (int) (((int64_t) 55 * cs) >> 16);          // the free edge's x offset from the hinge
		int ye0 = 120 + (int) ((((int64_t) (8 - 72) << 16) * k2) >> 32);
		int ye1 = 120 + (int) ((((int64_t) (8 + 71) << 16) * k2) >> 32);
		int xe = 160 - 56 + (int) (((int64_t) ex * k2) >> 16);

		Leaf(160 - 56 - CROP_X, 120 + 8 - 72, 120 + 8 + 71, xe - CROP_X, ye0, ye1, 0);
		Leaf(160 + 56 - CROP_X, 120 + 8 - 72, 120 + 8 + 71, 2 * 160 - xe - CROP_X, ye0, ye1, 1);
	}
	if (em.fin_id >= 0) {
		const sh_def_t *d = &sh_end_def[DEF_FIN];
		int64_t k2 = ((int64_t) 320 << 32) / em.fin_z;
		int X0 = 168 + (int) ((((int64_t) d->hx << 16) * k2) >> 32);
		int X1 = 168 + (int) ((((int64_t) (d->hx + d->w - 1) << 16) * k2) >> 32);
		int Y0 = 104 + (int) ((((int64_t) d->hy << 16) * k2) >> 32);
		int Y1 = 104 + (int) ((((int64_t) (d->hy + d->h - 1) << 16) * k2) >> 32);

		Scaled(DEF_FIN, X0 - CROP_X, Y0, X1 - CROP_X, Y1);
	}
	LP_ProfMark(LP_PH_DRAW);
	if (em.state >= 2) {
		for (k = 0; k < LINE_RING; ++k) {
			int y;

			if (em.line_def[k] <= 0)
				continue;
			y = (em.line_row[k] - em.scroll) & 0x1FF;
			if (y < LP_FB_H && em.cred_level >= 32)
				BlitLine(buf_b + k * LINE_BYTES, y);
			else if (y < LP_FB_H)
				BlitDither(buf_b + k * LINE_BYTES, SH_END_LINE_W, SH_END_LINE_H, 0, y, em.cred_level);
		}
	}
	LP_ProfMark(LP_PH_SCROLL);           // the profile's S column: the credits
}

int LP_SceneEnd(void)
{
	sh_cursor_in_t in;
	int pic = sh_stage_pic[29] < 0 ? 0 : sh_stage_pic[29];
	int k, y;
	uint32_t t_start, ticks = 0;

	// EndMain_reg (sub_06030A84): scene 7 with the picture kept, the
	// tasks, then sub_06030C2C: the congratulation's cells and map, NBG2
	// from transparent to opaque over 180, BGM 0x1C
	LP_LzUnpack(spr_pix, &sh_end_lz);
	LP_LzUnpack(buf_a, &sh_st_lz[pic]);
	LP_LzUnpack(buf_b, &sh_end_pic1_lz);
	memset(&em, 0, sizeof em);
	em.candle_id = DEF_CANDLE_0;
	em.fin_id = -1;
	em.next = LP_NEXT_RANK;
	CrawlClear();
	for (y = 0; y < LP_FB_H; ++y)
		memcpy(layer + y * LP_FB_W, buf_a + y * SH_ST_W + CROP_X, LP_FB_W);
	for (k = 0; k < 3; ++k) {
		off_a[k] = 0;
		off_b[k] = 0;
	}
	dark_spr = dark_pic = 0;
	fade_a.active = fade_b.active = light.active = 0;
	PalSet(0, 0);
	Palette();
	LP_FbBackdrop(layer);
	LP_PadHoldInit();
	LP_SfxInit();
	LP_SfxPlayBgm(0x1C);

	t_start = LP_ClockMS();
	for (;;) {
		uint32_t due = (LP_ClockMS() - t_start) * 3 / 50;
		int pal_dirty = 0;

		if (due <= ticks)
			due = ticks + 1;
		if (due > ticks + 8)
			due = ticks + 8;
		while (ticks < due) {
			int lt[3];

			++ticks;
			++frames;
			LP_ProfStep();
			LP_PadHoldFrame();
			LP_PadCursorIn(&in);
			EndFrame(&in);
			if (fade_a.active && LP_ColRampFrame(&fade_a, off_a))
				pal_dirty = 1;
			if (fade_b.active && LP_ColRampFrame(&fade_b, off_b))
				pal_dirty = 1;
			if (light.active && LP_ColRampFrame(&light, lt)) {
				dark_spr = dark_pic = lt[0];
				pal_dirty = 1;
			}
		}
		if (pal_dirty)
			Palette();
		LP_ProfMark(LP_PH_LOGIC);
		LP_FbClear();
		LP_ProfMark(LP_PH_CLEAR);
		Draw();
		LP_VideoPresent();
		if (em.exiting && !fade_a.active && !fade_b.active) {
			// sub_0603336E: the ranking with the score (the stage 0x1F = ALL)
			LP_GameRankInsert();
			return em.next;
		}
	}
}
