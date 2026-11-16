// Shanghai: Triple Threat for the Casio Loopy
// Copyright (C) 2026 Derek Quenneville
// SPDX-License-Identifier: GPL-2.0-or-later
//
// The ranking screen after a game over: RankMain (sub_0602D9EC(1), body
// 0x0602DBBC, scene 4) showing the mode's five entries over
// CG_RANK's picture, and RankNaming (sub_0602E13C, body 0x0602E248) when
// the game's score entered the table: the name typed with Left / Right
// through the character list, A to set a letter, the fourth slot's < and
// >, a 61-second limit. Then the title from its intro.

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
#include "sh_rank.h"

int LP_SoundUp(void);

// The picture (304 x 224) sits at screen (8, 8) in the original; its
// cropped columns 24..279 are screen 32..287, its rows 8..231.
#define CROP_X 32
#define PIC_Y 8
// The seconds left sit at x 280..292 of 320: 8 px further left here so
// the last digit shows.
#define TIMER_DX (-8)

enum { DEF_TITLE_BEIJING = 0, DEF_TITLE_CLASSIC = 1, DEF_TITLE_GREATWALL = 2, DEF_DIGIT_FIRST = 3,
       DEF_NAME = 56, DEF_RANK = 57, DEF_SCORE = 58, DEF_STAGE = 59 };
enum { CH_FIRST = 1, CH_BACK = 0x28, CH_END = 0x29, CH_DOT = 0x26 };

static uint8_t spr_pix[SH_RANK_RAW];
static uint8_t pic_pix[SH_RANK_PIC_W * LP_FB_H];      // the screen: black, the picture from row PIC_Y
static uint16_t cur_pal[256];
static int off_a[3];
static lp_colramp_t fade;
static uint32_t frames;                            // 0x0609E5C8

// RankMain's record (work 0x50) and RankNaming's (0x58), player 1's.
static struct {
	uint8_t exiting;         // +0x40
	int next;                // +0x44
	uint16_t t;              // +0x4A: frames (held while a name is typed)
	uint8_t naming;          // +0x4C: names being typed
	int16_t timer;           // +0x4E: 3660 down; picks stop below 0 and the naming ends
	// RankNaming
	uint8_t nm_on;
	int16_t rank;            // +0x46: rank + 1
	int8_t ch[4];            // +0x4A..: the characters' codes (sh_rank_chars), 0 = none
	int16_t slot;            // +0x50: 0..3
	int16_t held;            // +0x52: Left / Right hold frames, -1 idle
} rm;

// What Draw last drew from: the table, the blink, the name being typed,
// the seconds (the loop redraws when it changes).
typedef struct {
	lp_rank_t table[5];
	uint8_t mode, new_rank, blink, nm_on, naming;
	int8_t ch[4];
	int16_t slot, rank, secs;
} shown_t;
static shown_t shown;
static uint8_t shown_ok;

static void PalSet(unsigned i, uint16_t c)
{
	cur_pal[i] = c;
	LP_PalSet(i, c);
}

static void Palette(void)
{
	unsigned i;

	for (i = 1; i < 256; ++i)
		PalSet(i, LP_ColOffset(sh_rank_pal[i], off_a[0], off_a[1], off_a[2]));
}

// A definition at the original's (x, y) through its hot spot, 0 skipped,
// the pixels through `lut` (a gouraud tint) when given.
LP_RAMFUNC static void Sprite(unsigned def, int x, int y, const uint8_t *lut)
{
	const sh_def_t *d = &sh_rank_def[def];
	int sx = x + d->hx - CROP_X, sy = y + d->hy;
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
				*dst = lut ? lut[*s] : *s;
	}
	LP_FbTouch(sx + x0, sy + y0, x1 - x0, y1 - y0);
}

// sub_0602890E over the font 0x060664E4: a 16x16 glyph a character, 16
// apart (a character without a glyph leaves a gap).
static void Text(int x, int y, const char *s, const uint8_t *lut)
{
	for (; *s; ++s, x += 16) {
		unsigned c = (unsigned) (unsigned char) *s;

		if (c < 96 && sh_rank_font[c] >= 0)
			Sprite((unsigned) sh_rank_font[c], x, y, lut);
	}
}

// sub_06028886(n, v, buf): n characters, right-aligned, space-padded.
static void Fmt(int n, uint32_t v, char *buf)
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

// sub_0602DC8C: the mode's title at (160, 49); RANK (48, 78), SCORE (112,
// 78), NAME (200, 78), STAGE (264, 78); the five rows at y = 102 + 24 i:
// the rank at x 48, the score (8 characters) from 40, the name from 184,
// the stage (ALL at 248, one digit at 264, two at 256); the new entry's
// row through player 1's gouraud table, flickering on the frame
// counter's bit 1 once its name is written; the naming's characters over
// its row (the current slot alternating the two tables); the seconds
// left at (280, 57) in the small digits.
static void Draw(void)
{
	const lp_rank_t *table = lp_game.rank[lp_game.mode < 3 ? lp_game.mode : 0];
	unsigned title = lp_game.mode == 1 ? DEF_TITLE_GREATWALL : lp_game.mode == 2 ? DEF_TITLE_BEIJING : DEF_TITLE_CLASSIC;
	char buf[12];
	int i;

	Sprite(title, 160, 49, 0);
	Sprite(DEF_RANK, 48, 78, 0);
	Sprite(DEF_SCORE, 112, 78, 0);
	Sprite(DEF_NAME, 200, 78, 0);
	Sprite(DEF_STAGE, 264, 78, 0);
	for (i = 0; i < 5; ++i) {
		const lp_rank_t *e = &table[i];
		const uint8_t *lut = 0;
		int y = 102 + 24 * i;

		if (lp_game.new_rank == i + 1 && !(e->name[0] != 0 && (frames & 2)))
			lut = sh_rank_tint[0];
		Fmt(1, (uint32_t) (i + 1), buf);
		Text(48, y, buf, lut);
		Fmt(8, e->score, buf);
		Text(40, y, buf, lut);
		Text(184, y, e->name, lut);
		if (e->stage == 0x1F)
			Text(248, y, "ALL", lut);
		else if (e->stage < 10) {
			Fmt(1, e->stage, buf);
			Text(264, y, buf, lut);
		} else {
			Fmt(2, e->stage, buf);
			Text(256, y, buf, lut);
		}
	}
	if (rm.nm_on) {
		int y = 102 + 24 * (rm.rank - 1);

		for (i = 0; i < 4; ++i) {
			char s[2];
			int t = i == rm.slot ? (int) ((frames & 2) >> 1) : 0;

			s[0] = sh_rank_chars[(unsigned char) rm.ch[i]];
			s[1] = 0;
			Text(184 + 16 * i, y, s, sh_rank_tint[t]);
		}
	}
	if (rm.timer >= 0 && rm.naming) {
		int secs = rm.timer / 60;

		if (secs >= 10)
			Sprite((unsigned) (DEF_DIGIT_FIRST + secs / 10), 280 + TIMER_DX, 57, 0);
		Sprite((unsigned) (DEF_DIGIT_FIRST + secs % 10), 280 + 9 + TIMER_DX, 57, 0);
	}
}

// RankNaming's frame (0x0602E248).
static void NamingFrame(const sh_cursor_in_t *in)
{
	int8_t *ch = rm.ch;
	int pick;

	if (in->left < 0 && in->right < 0)
		rm.held = -1;
	else
		rm.held++;
	if (rm.held == 0 || (rm.held > 12 && (rm.held & 3) == 0)) {
		if (rm.slot != 3) {
			if (in->left >= 0) {
				ch[rm.slot] = (int8_t) (ch[rm.slot] == CH_FIRST ? CH_END : ch[rm.slot] - 1);
				LP_SfxPlaySe(7);
			}
			if (in->right >= 0) {
				ch[rm.slot] = (int8_t) (ch[rm.slot] == CH_END ? CH_FIRST : ch[rm.slot] + 1);
				LP_SfxPlaySe(7);
			}
		} else if (in->left >= 0 || in->right >= 0) {
			ch[3] = (int8_t) (ch[3] == CH_BACK ? CH_END : CH_BACK);
			LP_SfxPlaySe(7);
		}
	}
	// the pick, or every frame once the limit has passed
	pick = in->pick == 0 || rm.timer < 0;
	if (pick && (ch[rm.slot] == CH_END || rm.timer < 0)) {
		lp_rank_t *e = &lp_game.rank[lp_game.mode < 3 ? lp_game.mode : 0][rm.rank - 1];
		int i;

		if (ch[rm.slot] == CH_END || ch[rm.slot] == CH_BACK)
			ch[rm.slot] = 0;
		if (rm.slot == 0 && ch[0] == CH_FIRST && rm.timer >= 0)
			ch[0] = ch[1] = ch[2] = CH_DOT;          // nothing typed: "..."
		if (ch[0] == 0x13 && ch[1] == 0x05 && ch[2] == 0x18)
			ch[1] = 6;                                // the program's own censor
		for (i = 0; i < 3; ++i)
			e->name[i] = sh_rank_chars[(unsigned char) ch[i]];
		e->name[3] = 0;
		if (rm.timer > 0)
			LP_SfxPlaySe(0xC);
		rm.naming--;
		rm.nm_on = 0;
		return;
	}
	if (pick) {
		if (ch[rm.slot] == CH_BACK) {
			if (rm.slot != 0) {
				ch[rm.slot] = 0;
				rm.slot--;
				LP_SfxPlaySe(9);
			}
		} else {
			rm.slot++;
			if (rm.slot == 3)
				ch[3] = CH_END;
			if (ch[rm.slot] == 0)
				ch[rm.slot] = CH_FIRST;
			LP_SfxPlaySe(8);
		}
	}
	if (in->cancel == 0 && rm.slot != 0) {
		ch[rm.slot] = 0;
		rm.slot--;
		LP_SfxPlaySe(9);
	}
}

// sub_0602745A then TitleMain_reg(0, 0).
static void Leave(void)
{
	int8_t from[3], black[3] = { -31, -31, -31 };
	int k;

	if (rm.exiting)
		return;
	for (k = 0; k < 3; ++k)
		from[k] = (int8_t) off_a[k];
	LP_ColRampStart(&fade, 0x28, -1, -1, from, black);
	rm.exiting = 1;
	rm.next = LP_NEXT_TITLE;
	lp_game.title_from = 0;
#ifdef SH_HAVE_AUDIO
	if (LP_SoundUp())
		LPS_MusicFadeOut(0x28 * 1000 / 60);
#endif
}

#ifdef LP_AUTOPILOT
// AUTOPILOT=1 (lp_pad.h): the name entry types CPU (each letter stepped
// to with Right or Left, taken with A, then END); leaving the ranking
// ends the arcade part (the last part: the run).
static uint16_t RankAuto(void)
{
	static const int8_t want[3] = { 3, 16, 21 };   // sh_rank_chars: C, P, U
	static uint8_t left;

	if (rm.exiting) {
		if (!left && lp_auto_run >= LP_AUTO_ORIGINAL) {
			left = 1;
			LP_AutoNext();
		}
		return 0;
	}
	left = 0;
	if (!rm.nm_on || rm.t < 0x3C)
		return 0;
	if (rm.slot < 3 && rm.ch[rm.slot] != want[rm.slot])
		return LP_AutoPulse(rm.ch[rm.slot] < want[rm.slot] ? GAMEPAD_BTN_RIGHT : GAMEPAD_BTN_LEFT);
	return LP_AutoPulse(GAMEPAD_BTN_A);
}
#endif

int LP_SceneRank(void)
{
	sh_cursor_in_t in;
	int8_t black[3] = { -31, -31, -31 }, zero[3] = { 0, 0, 0 };
	int k;
	uint32_t t_start, ticks = 0;

	// sub_0602D9EC(1): scene 4, BGM 0x13, the limit 3660 frames, RankNaming
	// for the player whose entry landed (0x0609E4BB), the clock at 60
	// while a name is typed, colour offset A from -31 (sub_060273D2)
	LP_LzUnpack(spr_pix, &sh_rank_lz);
	memset(pic_pix, 0, sizeof pic_pix);
	LP_LzUnpack(pic_pix + PIC_Y * SH_RANK_PIC_W, &sh_rank_pic_lz);
	memset(&rm, 0, sizeof rm);
	shown_ok = 0;
	rm.timer = 3660;
	if (lp_game.new_rank) {
		rm.nm_on = 1;
		rm.naming = 1;
		rm.rank = lp_game.new_rank;
		rm.ch[0] = CH_FIRST;
		rm.held = -1;
		rm.t = 0x3C;
	}
	for (k = 0; k < 3; ++k)
		off_a[k] = -31;
	PalSet(0, 0);
	Palette();
	LP_ColRampStart(&fade, 0x1E, -1, -1, black, zero);
	LP_FbBackdrop(pic_pix);
	LP_PadHoldInit();
	LP_SfxInit();
	LP_SfxPlayBgm(0x13);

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
#ifdef LP_AUTOPILOT
			lp_auto_pad = RankAuto();
#endif
			LP_PadHoldFrame();
			LP_PadCursorIn(&in);
			// RankMain (0x0602DBBC): the clock unless a name is typed, the
			// limit, the naming task, then a pick after 30 frames or the
			// clock at 300 leaves for the title
			if (!rm.naming)
				rm.t = (uint16_t) ((rm.t + 1) & 0x7FFF);
			rm.timer--;
			if (rm.nm_on && !rm.exiting && LP_PadMouse()) {
				// The XN-110 in the naming: 12 px of motion sideways is a
				// Left / Right (the letter), the left button the pick,
				// the right the cancel (lp_pad.c)
				static int32_t acc;
				int32_t dx, dy;

				LP_PadMouseDelta(&dx, &dy);
				acc += dx;
				if (acc >= 24) {
					in.right = 0;
					acc = 0;
				} else if (acc <= -24) {
					in.left = 0;
					acc = 0;
				}
			}
			if (rm.nm_on && !rm.exiting)
				NamingFrame(&in);
			if (rm.t > 0x1E && !rm.naming && (in.pick == 0 || in.start == 0))
				Leave();
			if (!rm.exiting && rm.t == 300)
				Leave();
			if (fade.active && LP_ColRampFrame(&fade, off_a))
				pal_dirty = 1;
		}
		if (pal_dirty)
			Palette();
		{
			// Redrawn only when what it shows changes: the table every
			// frame cost 69 ms on the console, three fields a frame
			// (2026-11-15 profile).
			shown_t now;
			unsigned m = lp_game.mode < 3 ? lp_game.mode : 0;

			memset(&now, 0, sizeof now);
			memcpy(now.table, lp_game.rank[m], sizeof now.table);
			now.mode = (uint8_t) m;
			now.new_rank = lp_game.new_rank;
			now.blink = (uint8_t) ((frames & 2) != 0);
			now.nm_on = rm.nm_on;
			now.naming = rm.naming;
			memcpy(now.ch, rm.ch, sizeof now.ch);
			now.slot = rm.slot;
			now.rank = rm.rank;
			now.secs = (int16_t) (rm.timer >= 0 && rm.naming ? rm.timer / 60 : -1);
			if (!lp_game.new_rank && !rm.nm_on)
				now.blink = 0;           // nothing blinks
			if (!shown_ok || memcmp(&now, &shown, sizeof now) != 0) {
				memcpy(&shown, &now, sizeof now);
				shown_ok = 1;
				LP_FbClear();
				Draw();
			}
		}
		LP_VideoPresent();
		if (rm.exiting && !fade.active)
			return rm.next;
	}
}
