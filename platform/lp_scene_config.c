// Shanghai: Triple Threat for the Casio Loopy
// Copyright (C) 2026 Derek Quenneville
// SPDX-License-Identifier: GPL-2.0-or-later
//
// The options screen: ConfMain (sub_0602C586, body 0x0602C73C, scene 1):
// thirteen items over CG_CONF's picture, the key config
// page with the two pads' button assignments (ConfBoardShadow's blends
// behind its panels), the BGM and SE tests, the reset gesture; Start or
// EXIT MENU back to the title with the cursor on OPTIONS.

#include <string.h>

#include "loopy.h"
#include "lp_platform.h"
#include "lp_clock.h"
#include "lp_input.h"
#include "lp_video.h"
#include "lp_lz.h"
#include "lp_pad.h"
#include "lp_palfx.h"
#include "lp_ptr.h"
#include "lp_sfx.h"
#include "lp_game.h"
#include "lps.h"
#include "lps_seq.h"
#if __has_include("sh_audio.h")
#include "sh_audio.h"
#endif
#include "cursor.h"
#include "sh_assets.h"
#include "sh_game.h"
#include "sh_conf.h"

int LP_SoundUp(void);

#define CROP_X 32

enum { DEF_ARROW_R = 0, DEF_ARROW_L = 1, DEF_FOOTER = 2, DEF_FOOTER_ARMED = 3, DEF_OPTIONS = 4,
       DEF_CONTROL = 5, DEF_DIGIT0 = 24, DEF_PLAYER1 = 37, DEF_PANEL = 52, DEF_LETTER_A = 62, DEF_TYPE = 68 };
enum { ITEM_MUSIC = 4, ITEM_AUDIO = 6, ITEM_BGM_TEST = 7, ITEM_SE_TEST = 8, ITEM_KEYS = 11, ITEM_EXIT = 12 };
enum { AT_HOTSPOT, AT_LEFT, AT_TOPLEFT };

static uint8_t spr_pix[SH_CONF_RAW];                  // nibbles
static uint8_t pic_pix[SH_CONF_PIC_W * SH_CONF_PIC_H];
static uint16_t cur_pal[256];
static int off_a[3];
static lp_colramp_t fade;
static uint32_t frames;                               // 0x0609E5C8

// ConfMain's record (work 0x58).
static struct {
	uint8_t exiting;         // +0x40
	int next;                // +0x44
	uint16_t t;              // +0x4A
	uint8_t page;            // +0x4C: 0 the options, else the key config
	int16_t item;            // +0x4E: 0..12
	int16_t rep_ud;          // +0x50: the Up / Down repeat counter (the key config: pad 1's Left / Right)
	int16_t rep_lr;          // +0x52: the Left / Right repeat counter
	uint8_t armed;           // +0x54: the reset gesture armed
} cm;

// What the screen last drew from (the loop redraws when it changes).
typedef struct {
	uint8_t page, armed, blink, ptr_on;
	int16_t item;
	uint8_t option[sizeof lp_game.option];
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
		PalSet(i, LP_ColOffset(sh_conf_pal[i], off_a[0], off_a[1], off_a[2]));
}

// A definition through `bank`'s table: at the original's (x, y) through
// its hot spot, left-aligned at x with the hot spot's y, or top-left.
LP_RAMFUNC static void Sprite(unsigned def, int x, int y, unsigned bank, int at)
{
	const sh_conf_def_t *d = &sh_conf_def[def];
	const uint8_t *lut = sh_conf_bank[bank];
	int sx = x - CROP_X, sy = y;
	int x0, y0, x1, y1, r, c;
	uint8_t *fb = LP_Fb();

	if (at == AT_HOTSPOT) {
		sx += d->hx;
		sy += d->hy;
	} else if (at == AT_LEFT)
		sy += d->hy;
	x0 = sx < 0 ? -sx : 0;
	y0 = sy < 0 ? -sy : 0;
	x1 = sx + d->w > LP_FB_W ? LP_FB_W - sx : d->w;
	y1 = sy + d->h > LP_FB_H ? LP_FB_H - sy : d->h;
	if (x0 >= x1 || y0 >= y1)
		return;
	for (r = y0; r < y1; ++r) {
		const uint8_t *s = spr_pix + d->off + r * d->w + x0;
		uint8_t *dst = fb + (sy + r) * LP_FB_W + sx + x0;

		for (c = x0; c < x1; ++c, ++s, ++dst)
			if (*s)
				*dst = lut[*s];
	}
	LP_FbTouch(sx + x0, sy + y0, x1 - x0, y1 - y0);
}

// ConfBoardShadow: the picture under the panel's quad through the blend
// table (bucket 7: before every sprite).
static void Shadow(int x, int y)
{
	int sx = x - CROP_X, r, c;
	int w = sh_conf_def[DEF_PANEL].w, h = sh_conf_def[DEF_PANEL].h;
	int c0 = sx < 0 ? -sx : 0, c1 = sx + w > LP_FB_W ? LP_FB_W - sx : w;
	uint8_t *fb = LP_Fb();

	// the row's clip once, not a test a pixel (the key page's two
	// shadows were most of its slow frames on the console)
	for (r = 0; r < h; ++r) {
		uint8_t *dst = fb + (y + r) * LP_FB_W + sx;

		for (c = c0; c < c1; ++c)
			dst[c] = sh_conf_shadow[dst[c]];
	}
	LP_FbTouch(sx < 0 ? 0 : sx, y, w, h);
}

static unsigned ItemBank(int item, unsigned own)
{
	return cm.item == item ? SH_CONF_HIGHLIGHT_BANK : own;
}

// sub_0602CC74: the title, the rows at y = 42 + 14 i (the label right-aligned
// to 160 or centred when it has no values, the value at 168), the footer.
static void DrawOptions(void)
{
	int i;

	Sprite(DEF_OPTIONS, 160, 20, sh_conf_def[DEF_OPTIONS].bank, AT_HOTSPOT);
	for (i = 0; i < SH_CONF_ITEMS; ++i) {
		const sh_conf_item_t *it = &sh_conf_item[i];
		const sh_conf_def_t *ld = &sh_conf_def[it->label];
		int y = 42 + 14 * i;
		unsigned bank = ItemBank(i, ld->bank);

		if (it->count == 0)
			Sprite((unsigned) it->label, 160, y, bank, AT_HOTSPOT);
		else
			Sprite((unsigned) it->label, 160 - ld->w, y, bank, AT_LEFT);
	}
	for (i = 0; i < SH_CONF_ITEMS; ++i) {
		const sh_conf_item_t *it = &sh_conf_item[i];
		int y = 42 + 14 * i;
		unsigned v = lp_game.option[i];

		if (it->count == 0)
			continue;
		if (it->first < 0) {
			// sub_06028886(2, v + 1): two space-padded digits, 8 px apart
			unsigned n = v + 1;
			unsigned bank = ItemBank(i, sh_conf_def[DEF_DIGIT0].bank);

			if (n >= 10)
				Sprite(DEF_DIGIT0 + (n / 10) % 10, 168, y, bank, AT_LEFT);
			Sprite(DEF_DIGIT0 + n % 10, 176, y, bank, AT_LEFT);
		} else {
			unsigned def = (unsigned) sh_conf_value[it->first + (v < (unsigned) it->count ? v : 0)];

			Sprite(def, 168, y, ItemBank(i, sh_conf_def[def].bank), AT_LEFT);
		}
	}
	Sprite(cm.armed ? DEF_FOOTER_ARMED : DEF_FOOTER, 160, 226, sh_conf_def[DEF_FOOTER].bank, AT_HOTSPOT);
}

// sub_0602D040(pad): the panel at (x0, 72), TYPE and the letter, the eight
// rows from the configuration, the blinking arrows (the outer ones sit
// outside the cropped columns).
// The Loopy's key page: the original shows both players' columns, each
// with the Saturn pad's eight rows (A, B, C, X, Y, Z, L, R). The port is
// one player on a pad without X, Y or Z (and has no shortcuts for them),
// so one column, centred, with the rows of the buttons the Loopy has --
// A, B, C, L, R, centred in the panel's eight-row space -- and the
// configuration's arrows on both sides (a 2026-11-16 report).
#define KEYS_X0 (160 - 48)              // the panel (96 wide), centred
#define KEYS_Y0 72

static int LoopyButton(unsigned def)
{
	return def != DEF_LETTER_A + 7 && def != DEF_LETTER_A + 8 && def != DEF_LETTER_A + 9;   // X, Y, Z (69..71)
}

static void DrawColumn(void)
{
	int x0 = KEYS_X0;
	unsigned cfg = lp_game.option[LP_OPT_KEYS_P1];
	int k, n = 0, y;

	if (cfg >= 6)
		cfg = 0;
	Sprite(DEF_PANEL, x0, KEYS_Y0, sh_conf_def[DEF_PANEL].bank, AT_TOPLEFT);
	Sprite(DEF_TYPE, x0 + 24, KEYS_Y0, sh_conf_def[DEF_TYPE].bank, AT_TOPLEFT);
	Sprite(DEF_LETTER_A + cfg, x0 + 64, KEYS_Y0, sh_conf_def[DEF_LETTER_A + cfg].bank, AT_TOPLEFT);
	for (k = 0; k < 8; ++k)
		if (LoopyButton((unsigned) sh_conf_keycfg[cfg][k][0]))
			++n;
	y = KEYS_Y0 + 16 + (8 - n) * 8;
	for (k = 0; k < 8; ++k) {
		unsigned b = (unsigned) sh_conf_keycfg[cfg][k][0], fn = (unsigned) sh_conf_keycfg[cfg][k][1];

		if (!LoopyButton(b))
			continue;
		Sprite(b, x0 + 16, y, sh_conf_def[b].bank, AT_TOPLEFT);
		Sprite(fn, x0 + 32, y, sh_conf_def[fn].bank, AT_TOPLEFT);
		y += 16;
	}
	if (frames & 0x18) {
		Sprite(DEF_ARROW_L, x0 - 16, 140, sh_conf_def[DEF_ARROW_L].bank, AT_TOPLEFT);
		Sprite(DEF_ARROW_R, x0 + 100, 140, sh_conf_def[DEF_ARROW_R].bank, AT_TOPLEFT);
	}
}

// sub_0602CF64: the shadow, the title, PLAYER 1, the column.
static void DrawKeys(void)
{
	Shadow(KEYS_X0, KEYS_Y0 - 4);
	Sprite(DEF_CONTROL, 160, 20, sh_conf_def[DEF_CONTROL].bank, AT_HOTSPOT);
	Sprite(DEF_PLAYER1, KEYS_X0 + 16, 52, SH_CONF_HIGHLIGHT_BANK, AT_TOPLEFT);
	DrawColumn();
}

// A repeat counter: -1 while neither key is held, else counting; acts on
// the press frame and every 4th frame past 12.
static int Repeat(int16_t *counter, int a, int b)
{
	if (a < 0 && b < 0)
		*counter = -1;
	else
		*counter += 1;
	return *counter == 0 || (*counter > 12 && (*counter & 3) == 0);
}

// sub_0602C91A: the reset gesture, Up / Down over the items, Left / Right
// over the item's values.
static void OptionsInput(const sh_cursor_in_t *in)
{
	// L + X + Y + Z on the Saturn pad; the Loopy has no X / Y / Z: L + R + D
	// (D reaches the X counter)
	int16_t g1 = LP_PadHold(LP_HOLD_L), g2 = LP_PadHold(LP_HOLD_R), g3 = LP_PadHold(LP_HOLD_X);
	int all = g1 >= 0 && g2 >= 0 && g3 >= 0;
	int fresh = g1 == 0 || g2 == 0 || g3 == 0;
	int16_t a = LP_PadHold(LP_HOLD_A), b = LP_PadHold(LP_HOLD_B), c = LP_PadHold(LP_HOLD_C);

	if (all && fresh)
		cm.armed = 1;
	else if (cm.armed) {
		if (a == 0 || c == 0) {
			LP_GameDefaults();
			LP_SfxPlaySe(0xE);
			cm.armed = 0;
		}
		if (b == 0)
			cm.armed = 0;
	}
	if (cm.armed)
		return;
	if (Repeat(&cm.rep_ud, in->up, in->down)) {
		if (in->up >= 0)
			cm.item = (int16_t) (cm.item == 0 ? 12 : cm.item - 1);
		if (in->down >= 0)
			cm.item = (int16_t) (cm.item == 12 ? 0 : cm.item + 1);
		if (in->up >= 0 || in->down >= 0)
			LP_SfxPlaySe(6);
	}
	if (in->up < 0 && in->down < 0 && sh_conf_item[cm.item].count != 0) {
		int n = sh_conf_item[cm.item].count;
		uint8_t *v = &lp_game.option[cm.item];

		if (Repeat(&cm.rep_lr, in->left, in->right)) {
			if (in->left >= 0)
				*v = (uint8_t) (*v == 0 ? n - 1 : *v - 1);
			if (in->right >= 0)
				*v = (uint8_t) (*v >= n - 1 ? 0 : *v + 1);
			if (in->left >= 0 || in->right >= 0) {
				if (cm.item != ITEM_BGM_TEST && cm.item != ITEM_SE_TEST)
					LP_SfxPlaySe(7);
				// item 6: sub_06021286(stereo ^ 1) -- the Loopy's synth is mono
				if (cm.item == ITEM_MUSIC) {
					// PauseAll(on ^ 1): the song paused while MUSIC is off
#ifdef SH_HAVE_AUDIO
					if (LP_SoundUp())
						LPS_MusicPause(!lp_game.option[LP_OPT_BGM]);
#endif
				}
			}
		}
	}
}

// sub_0602CBA0(pad): Left / Right over the pad's configuration; only pad 1
// has a pad here.
static void KeysInput(const sh_cursor_in_t *in)
{
	uint8_t *v = &lp_game.option[LP_OPT_KEYS_P1];

	if (Repeat(&cm.rep_ud, in->left, in->right)) {
		if (in->left >= 0)
			*v = (uint8_t) (*v == 0 ? 5 : *v - 1);
		if (in->right >= 0)
			*v = (uint8_t) (*v >= 5 ? 0 : *v + 1);
		if (in->left >= 0 || in->right >= 0)
			LP_SfxPlaySe(7);
	}
}

static void Leave(void)
{
	int8_t from[3], black[3] = { -31, -31, -31 };
	int k;

	for (k = 0; k < 3; ++k)
		from[k] = (int8_t) off_a[k];
	LP_ColRampStart(&fade, 0x28, -1, -1, from, black);
	cm.exiting = 1;
	cm.next = LP_NEXT_TITLE;
	lp_game.title_from = 3;
#ifdef SH_HAVE_AUDIO
	if (LP_SoundUp())
		LPS_MusicFadeOut(0x28 * 1000 / 60);
#endif
}

// The frame 0x0602C73C.
static void ConfFrame(const sh_cursor_in_t *in)
{
	// the pad's cursor flags are off while the gesture is armed
	int pick = !cm.armed && in->pick == 0, cancel = !cm.armed && in->cancel == 0;

	cm.t = (uint16_t) ((cm.t + 1) & 0x7FFF);
	if (!cm.armed) {
		if (cm.item == ITEM_KEYS && (pick || cancel)) {
			cm.page = (uint8_t) !cm.page;
			LP_SfxPlaySe(0xC);
		}
		if (cm.item == ITEM_BGM_TEST) {
			if (pick) {
				// PauseAll(0), then PlayBgm(song) with the BGM option forced on
				uint8_t on = lp_game.option[LP_OPT_BGM];

#ifdef SH_HAVE_AUDIO
				if (LP_SoundUp())
					LPS_MusicPause(0);
#endif
				lp_game.option[LP_OPT_BGM] = 1;
				LP_SfxPlayBgm(lp_game.option[ITEM_BGM_TEST]);
				lp_game.option[LP_OPT_BGM] = on;
			}
			if (cancel) {
				// FadeBgm(0xF)
#ifdef SH_HAVE_AUDIO
				if (LP_SoundUp())
					LPS_MusicFadeOut(0xF * 1000 / 60);
#endif
			}
		}
		if (cm.item == ITEM_SE_TEST && pick) {
			uint8_t on = lp_game.option[LP_OPT_SE];

			lp_game.option[LP_OPT_SE] = 1;
			LP_SfxPlaySe(lp_game.option[ITEM_SE_TEST]);
			lp_game.option[LP_OPT_SE] = on;
		}
	}
	if (cm.t > 30 && !cm.exiting &&
	    (in->start == 0 || (cm.item == ITEM_EXIT && (pick || cancel)))) {
		LP_SfxPlaySe(0xC);
		Leave();
	}
	if (!cm.exiting) {
		if (!cm.page)
			OptionsInput(in);
		else
			KeysInput(in);
	}
}

// The XN-110 on the options (lp_ptr.h): the row under the pointer is the
// item (a move lights it); a click on a row's value (x 168 on) steps it
// as Right does, a click on its label is the pick (CONTROL SETUP, the
// tests, EXIT MENU); on the key page a click on pad 1's panel steps its
// configuration and a click elsewhere goes back. The right button is the
// cancel, as on the pad.
static void ConfPointer(sh_cursor_in_t *in)
{
	static uint8_t play_next;            // a test row stepped: play it next frame
	int k, over = -1;

	if (play_next) {
		// the frame's pick is the test's play, for ConfFrame alone: read
		// here too it was a click on the value again, which stepped the
		// number and asked another play, every frame -- the number spun,
		// nothing was heard, and the "click" followed the pointer to the
		// rows below (2026-11-16 console report)
		play_next = 0;
		if (in->pick != 0 && in->cancel != 0)
			in->pick = 0;
		return;
	}
	if (cm.page) {
		if (in->pick == 0 && LP_PtrIn(KEYS_X0 - CROP_X, KEYS_Y0, 96, 152)) {
			in->pick = -1;
			in->right = 0;
		}
		return;
	}
	for (k = 0; k < SH_CONF_ITEMS; ++k)
		if (LP_PtrIn(40 - CROP_X, 42 + 14 * k - 7, 240, 14))
			over = k;
	if (over >= 0 && (LP_PtrMoved() || in->pick == 0) && over != cm.item) {
		cm.item = (int16_t) over;
		LP_SfxPlaySe(6);
	}
	if (in->pick != 0)
		return;
	if (over < 0)
		in->pick = -1;
	else if (sh_conf_item[over].count != 0 && LP_PtrX() >= 168 - CROP_X) {
		in->pick = -1;
		in->right = 0;
		// MUSIC TEST / SOUND TEST: the number stepped is also played (a
		// click that only counted played nothing -- a console report)
		if (over == ITEM_BGM_TEST || over == ITEM_SE_TEST)
			play_next = 1;
	}
}

int LP_SceneConfig(void)
{
	sh_cursor_in_t in;
	int8_t black[3] = { -31, -31, -31 }, zero[3] = { 0, 0, 0 };
	int k;
	uint32_t t_start, ticks = 0;

	// ConfMain_reg: scene 1, BGM 0x0F, the item kept from the last visit
	// (0x060A0ED8), colour offset A from -31 over 0x1E
	LP_LzUnpack(spr_pix, &sh_conf_lz);
	LP_LzUnpack(pic_pix, &sh_conf_pic_lz);
	memset(&cm, 0, sizeof cm);
	cm.item = lp_game.conf_item < SH_CONF_ITEMS ? lp_game.conf_item : 0;
	cm.rep_ud = cm.rep_lr = -1;
	shown_ok = 0;
	frames = 0;
	for (k = 0; k < 3; ++k)
		off_a[k] = -31;
	PalSet(0, 0);
	Palette();
	LP_ColRampStart(&fade, 0x1E, -1, -1, black, zero);
	LP_FbBackdrop(pic_pix);
	LP_PadHoldInit();
	LP_SfxPlayBgm(0x0F);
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
			LP_PadHoldFrame();
			LP_PadCursorIn(&in);
			LP_PtrFrame();
			if (LP_PtrOn() && !cm.exiting && !cm.armed)
				ConfPointer(&in);
			ConfFrame(&in);
			if (fade.active && LP_ColRampFrame(&fade, off_a))
				pal_dirty = 1;
		}
		if (pal_dirty)
			Palette();
		{
			// Redrawn only when what it shows changes: the whole screen
			// of sprites every frame cost 51 ms on the console, three
			// fields a frame (2026-11-15 profile). An unchanged frame
			// leaves the framebuffer as it is: the last submitted frame
			// stays through the exit fade, as VDP1's does.
			shown_t now;

			memset(&now, 0, sizeof now);
			now.page = cm.page;
			now.armed = cm.armed;
			now.blink = (uint8_t) (cm.page && (frames & 0x18) != 0);
			now.item = cm.item;
			now.ptr_on = (uint8_t) LP_PtrOn();
			memcpy(now.option, lp_game.option, sizeof now.option);
			if (!shown_ok || memcmp(&now, &shown, sizeof now) != 0) {
				memcpy(&shown, &now, sizeof now);
				shown_ok = 1;
				LP_FbClear();
				if (!cm.page)
					DrawOptions();
				else
					DrawKeys();
				LP_PtrForget();
				LP_PtrDraw();
			} else if (LP_PtrOn() && LP_PtrDrawnAt() != LP_PtrY() * LP_FB_W + LP_PtrX()) {
				// the pointer alone moved: its old pixels back, no redraw
				// (the key page's shadows made every move a slow frame,
				// a console report)
				LP_PtrMove();
			}
		}
		LP_VideoPresent();
		if (cm.exiting && !fade.active) {
			lp_game.conf_item = (uint8_t) cm.item;
			return cm.next;
		}
	}
}
