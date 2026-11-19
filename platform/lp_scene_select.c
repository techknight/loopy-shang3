// Shanghai: Triple Threat for the Casio Loopy
// Copyright (C) 2026 Derek Quenneville
// SPDX-License-Identifier: GPL-2.0-or-later
//
// The select screen: SelMain (sub_0602E8D2 / body 0x0602EAE0, scene 5)
// -- the 2x2 mode grid, the mode's rules, the players,
// START or PASSWORD, the password entry -- over CG_SEL's picture. The
// static parts (plates, panels, texts, the lit picture) are composed into
// a layer the framebuffer restores from; the blinking parts draw each
// frame. One controller port: the screen is the Saturn's with no second
// pad (sub_06023AA4(2) == 0) -- Golden Tile greyed, 2 PLAYERS red, both
// and Qingdao refused with SFX 0x2E.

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
#if __has_include("sh_audio.h")
#include "sh_audio.h"
#endif
#include "cursor.h"
#include "sh_assets.h"
#include "sh_game.h"
#include "sh_sel.h"

int LP_SoundUp(void);

#define CROP_X SH_SEL_CROP_X
// The password panel (208 px from x 104) runs to x 311 of 320; it sits
// 24 px further left here so its right border shows.
#define PASS_DX (-24)

enum {
	DEF_CURSOR = 1, DEF_PIC_FIRST = 2, DEF_GOLDEN_GREY = 6, DEF_SYMBOL_FIRST = 7, DEF_END = 46,
	DEF_HINT_FIRST = 51, DEF_PASS_PANEL = 54, DEF_PLAYERS_PLATE = 55, DEF_PLAYER_1 = 56,
	DEF_PLAYERS_2 = 57, DEF_PLAYERS_2_GREY = 58, DEF_PLAYERS_2_RED = 59, DEF_STAGE_PLATE = 60,
	DEF_START = 61, DEF_PASSWORD = 62
};
#define CURSOR_END 39

static uint8_t spr_pix[SH_SEL_RAW];
static uint8_t text_pix[SH_SEL_TEXT_RAW];          // the confirmed mode's rules text
static uint8_t pic_pix[SH_SEL_PIC_W * SH_SEL_PIC_H];
static uint8_t layer[LP_FB_W * LP_FB_H];           // the picture with the static sprites
static uint16_t cur_pal[256];
static uint8_t panel_lut[256];                     // the monitor layer's dark cells
static int off_a[3];
static lp_colramp_t fade;
static uint32_t frames;                            // 0x0609E5C8

// SelMain's record (work 0x6C).
static struct {
	uint16_t t;              // +0x40
	uint16_t blink;          // +0x42: reset by a move; (-blink & 0x18) lights the blinking sprites
	uint8_t exiting;         // +0x44
	int next;                // +0x48: the scene after the fade
	uint8_t confirmed;       // +0x4C: the mode picked, its rules shown
	uint8_t players_up;      // +0x4D: 1 PLAYER / 2 PLAYERS
	uint8_t stage_up;        // +0x4E: START / PASSWORD
	uint8_t password;        // +0x50: the entry panel
	int16_t player_sel;      // +0x56
	int16_t stage_sel;       // +0x58
	int16_t held;            // +0x5A: the password cursor's hold frames, -1 none
	int16_t cursor;          // +0x5C: 0..39 (39 = END)
	int16_t entry[4];        // +0x5E: the symbols' definitions, 0 = none
	int16_t nentry;          // +0x66
	int8_t hint;             // +0x68: 0 Choose a game, 1 Choose a mode, 2 Enter password, -1 none
	int mode;                // 0x0609E5A8
	int8_t text_mode;        // the rules text unpacked, -1 none
	uint8_t dirty;           // the layer needs composing
} sm;

static void PalSet(unsigned i, uint16_t c)
{
	cur_pal[i] = c;
	LP_PalSet(i, c);
}

static void Palette(void)
{
	unsigned i;

	for (i = 1; i < 256; ++i)
		PalSet(i, LP_ColOffset(sh_sel_pal[i], off_a[0], off_a[1], off_a[2]));
}

// The monitor layer's char 3 (the panels here) is a half blend with
// black -- measured under BizHawk against the picture's colours (the
// boards' blank cell is the dark-blue blend): each entry to the entry
// nearest half its colour.
static void PanelLutBuild(void)
{
	unsigned i, j;

	panel_lut[0] = 0;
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
		panel_lut[i] = (uint8_t) best;
	}
}

// --- blits -------------------------------------------------------------------------

// A sprite's pixels with the top-left at (sx, sy), port pixels, 0 skipped.
LP_RAMFUNC static void BlitTo(uint8_t *dst_img, const uint8_t *src, int w, int h, int sx, int sy, int touch)
{
	int x0 = sx < 0 ? -sx : 0, y0 = sy < 0 ? -sy : 0;
	int x1 = sx + w > LP_FB_W ? LP_FB_W - sx : w;
	int y1 = sy + h > LP_FB_H ? LP_FB_H - sy : h;
	int r, c;

	if (x0 >= x1 || y0 >= y1)
		return;
	for (r = y0; r < y1; ++r) {
		const uint8_t *s = src + r * w + x0;
		uint8_t *d = dst_img + (sy + r) * LP_FB_W + sx + x0;

		for (c = x0; c < x1; ++c, ++s, ++d)
			if (*s)
				*d = *s;
	}
	if (touch)
		LP_FbTouch(sx + x0, sy + y0, x1 - x0, y1 - y0);
}

// Definition `def` with its top-left at the original's (x, y) (the
// requests' default corners: no hot spot) into the layer / the frame.
static void LayerAt(unsigned def, int x, int y)
{
	const sh_def_t *d = &sh_sel_def[def];
	const uint8_t *src = def >= SH_SEL_TEXT_FIRST && def < SH_SEL_TEXT_FIRST + 4 ? text_pix : spr_pix + d->off;

	BlitTo(layer, src, d->w, d->h, x - CROP_X, y, 0);
}

static void FrameAt(unsigned def, int x, int y)
{
	const sh_def_t *d = &sh_sel_def[def];

	BlitTo(LP_Fb(), spr_pix + d->off, d->w, d->h, x - CROP_X, y, 1);
}

// The monitor layer's dark cells over the layer: `cols` cells from
// (col, row) for `rows` rows (DbgPrint of a string of char 3).
static void LayerPanel(int col, int row, int cols, int rows)
{
	int x0 = col * 8 - CROP_X, y0 = row * 8, x, y;

	for (y = y0; y < y0 + rows * 8 && y < LP_FB_H; ++y)
		for (x = x0 < 0 ? 0 : x0; x < x0 + cols * 8 && x < LP_FB_W; ++x)
			layer[y * LP_FB_W + x] = panel_lut[layer[y * LP_FB_W + x]];
}

// --- the layer --------------------------------------------------------------------

// sub_0602F504's requests in draw order (bucket 6 is LIFO: the last
// submitted is at the back): the greyed Golden Tile without a second
// pad, the lit picture, the rules text, the stage plate and item, the
// players plate, the red 2 PLAYERS, the item, the password plate.
static void LayerCompose(void)
{
	const int16_t *md = sh_sel_mode[sm.mode];
	int k;

	memcpy(layer, pic_pix, sizeof layer);
	LayerAt(DEF_GOLDEN_GREY, sh_sel_mode[3][1], sh_sel_mode[3][2]);       // no second pad
	if (sm.confirmed || sm.players_up)
		LayerAt((unsigned) md[0], md[1], md[2]);
	if (sm.confirmed) {
		// DbgPrint(x / 8 + 1, y / 8 + 1 + i, 31 x char 3) for i in 0..8
		LayerPanel(md[4] / 8 + 1, md[5] / 8 + 1, 31, 9);
		LayerAt((unsigned) md[3], md[4], md[5]);
	}
	if (sm.stage_up) {
		LayerAt(DEF_STAGE_PLATE, 0x20, 0x78);
		LayerAt((unsigned) (DEF_START + sm.stage_sel), 0x28, 0x80 + 0x28 * sm.stage_sel);
	}
	if (sm.players_up) {
		LayerAt(DEF_PLAYERS_PLATE, 0x20, 0x10);
		LayerAt(DEF_PLAYERS_2_RED, 0x20, 0x38);                          // sub_06023AA4(2) == 0
		LayerAt(sm.player_sel ? DEF_PLAYERS_2_GREY : DEF_PLAYER_1, 0x28, 0x18 + 0x28 * sm.player_sel);
	}
	if (sm.password) {
		// DbgPrint(14, 5 + i, 24 x char 3) for i in 0..19, then the plate
		LayerPanel(14 + PASS_DX / 8, 5, 24, 20);
		LayerAt(DEF_PASS_PANEL, 0x68 + PASS_DX, 0x20);
		for (k = 0; k < 3 && sm.entry[k]; ++k)
			LayerAt((unsigned) sm.entry[k], 0xE8 + k * 16 + PASS_DX, 0x38);
	}
	LP_FbBackdrop(layer);
	sm.dirty = 0;
}

// The blinking parts, into the frame: the mode picture while choosing
// (lit 24 frames in 32), the password cursor, the hint (48 in 64).
static void FrameDraw(void)
{
	const int16_t *md = sh_sel_mode[sm.mode];
	// with the XN-110's pointer the selection stays lit: blinking under
	// the pointer looked broken (a console request, as the game's boards)
	int lit = ((-(int) sm.blink) & 0x18) != 0 || LP_PtrOn();

	if (!sm.confirmed && !sm.players_up && lit)
		FrameAt((unsigned) md[0], md[1], md[2]);
	if (sm.password && lit)
		FrameAt(DEF_CURSOR, (sm.cursor % 10) * 16 + 0x7E + PASS_DX, (sm.cursor / 10) * 24 + 0x5E);
	if (sm.hint >= 0 && (frames & 0x30) != 0 && !sm.exiting) {
		const sh_def_t *d = &sh_sel_def[DEF_HINT_FIRST + sm.hint];

		FrameAt((unsigned) (DEF_HINT_FIRST + sm.hint), 160 + d->hx, 216 + d->hy);
	}
}

// --- the logic ----------------------------------------------------------------------

// sub_0602745A: colour offset A to -31 over 0x28 frames with the sound
// fade; then `next`.
static void Leave(int next)
{
	int8_t from[3], black[3] = { -31, -31, -31 };
	int k;

	if (sm.exiting)
		return;
	for (k = 0; k < 3; ++k)
		from[k] = (int8_t) off_a[k];
	LP_ColRampStart(&fade, 0x28, -1, -1, from, black);
	sm.exiting = 1;
	sm.next = next;
#ifdef SH_HAVE_AUDIO
	if (LP_SoundUp())
		LPS_MusicFadeOut(0x28 * 1000 / 60);
#endif
}

// The game: the pads (SelSetPads: the pad that picked), the map loaded
// (sub_0602FA58), MapMain next; Qingdao would go to GameMain directly.
static void StartGame(int stage)
{
	lp_game.mode = (uint8_t) sm.mode;
	lp_game.stage = (uint16_t) stage;
	lp_game.free_mode = 0;
	Leave(LP_NEXT_MAP);
}

// SelModeInput (sub_0602EB48): the grid, the players, the stage; the
// pick (sub_06023BE6(2, 1): A, C or Start) and the cancel (B).
static void ModeInput(const sh_cursor_in_t *in)
{
	int pick = in->pick == 0 || in->start == 0;

	if (!sm.confirmed && !sm.players_up && !sm.stage_up) {
		int before = sm.mode;

		if (in->left == 0 && (sm.mode == 1 || sm.mode == 3))
			sm.mode--;
		if (in->right == 0 && (sm.mode == 0 || sm.mode == 2))
			sm.mode++;
		if (in->up == 0 && (sm.mode == 2 || sm.mode == 3))
			sm.mode -= 2;
		if (in->down == 0 && (sm.mode == 0 || sm.mode == 1))
			sm.mode += 2;
		if (sm.mode != before) {
			sm.blink = 0;
			LP_SfxPlaySe(6);
		}
	} else if (sm.players_up && !sm.stage_up) {
		int before = sm.player_sel;

		if (in->up == 0)
			sm.player_sel = 0;
		if (in->down == 0)
			sm.player_sel = 1;
		if (sm.player_sel != before) {
			LP_SfxPlaySe(6);
			sm.dirty = 1;
		}
	} else if (sm.stage_up && !sm.exiting) {
		int before = sm.stage_sel;

		if (in->up == 0)
			sm.stage_sel = 0;
		if (in->down == 0)
			sm.stage_sel = 1;
		if (sm.stage_sel != before) {
			LP_SfxPlaySe(6);
			sm.dirty = 1;
		}
	}
	if (pick) {
		if (!sm.confirmed && !sm.players_up && !sm.stage_up) {
			// the mode picked: its rules (the panel rows printed); Classic,
			// Great Wall and Beijing are ported -- Golden Tile is denied
			// here (SFX 0x2E, the debt register)
			if (sm.mode == 3) {
				LP_SfxPlaySe(0x2E);
			} else {
				sm.confirmed = 1;
				if (sm.text_mode != sm.mode) {
					LP_LzUnpack(text_pix, &sh_sel_text_lz[sm.mode]);
					sm.text_mode = (int8_t) sm.mode;
				}
				sm.dirty = 1;
				LP_SfxPlaySe(0xC);
			}
		} else if (sm.confirmed && !sm.stage_up && sm.mode != 3) {
			sm.players_up = 1;
			sm.confirmed = 0;
			sm.hint = 1;
			sm.dirty = 1;
			LP_SfxPlaySe(0xC);
		} else if (sm.confirmed && !sm.stage_up) {
			LP_SfxPlaySe(0x2E);                 // Qingdao without two pads
		} else if (sm.players_up && !sm.stage_up) {
			if (sm.player_sel != 0) {
				LP_SfxPlaySe(0x2E);             // 2 PLAYERS without two pads
			} else {
				sm.stage_up = 1;
				sm.dirty = 1;
				LP_SfxPlaySe(0xC);
			}
		} else if (sm.stage_up && sm.stage_sel == 0 && sm.t >= 0x1F) {
			if (!sm.exiting)
				LP_SfxPlaySe(0xC);
			StartGame(0);
		} else if (sm.stage_up && sm.stage_sel == 1) {
			// the password entry: the panel rows printed, the mouse
			// threshold 0x40
			sm.hint = 2;
			sm.password = 1;
			sm.cursor = 0;
			memset(sm.entry, 0, sizeof sm.entry);
			sm.nentry = 0;
			sm.dirty = 1;
			LP_SfxPlaySe(0xC);
		}
	}
	if (in->cancel == 0) {
		if (sm.confirmed) {
			sm.confirmed = 0;
			sm.hint = 0;
			sm.dirty = 1;
			LP_SfxPlaySe(0xF);
		} else if (sm.players_up && !sm.stage_up) {
			sm.players_up = 0;
			sm.hint = 0;
			sm.dirty = 1;
			LP_SfxPlaySe(0xF);
		} else if (sm.stage_up) {
			sm.hint = 1;
			sm.stage_up = 0;
			sm.dirty = 1;
			LP_SfxPlaySe(0xF);
		} else {
			// back to the title's ARCADE MODE (TitleMain_reg(2, pad))
			LP_SfxPlaySe(0xF);
			lp_game.title_from = 2;
			Leave(LP_NEXT_TITLE);
		}
	}
}

// SelPassword (sub_0602F10C): the cursor over the 40 symbols (left /
// right within the row, up / down between rows, at once and every
// fourth frame past twelve held), B deletes the last symbol or closes
// the panel, A / C picks a symbol (three fill the code and park the
// cursor on END) or, on END, checks the code.
static void PasswordInput(const sh_cursor_in_t *in)
{
	int any = in->left >= 0 || in->right >= 0 || in->up >= 0 || in->down >= 0;

	if (!any)
		sm.held = -1;
	else
		sm.held++;
	if (lp_game.stage == 0 && (sm.held == 0 || (sm.held > 12 && (sm.held & 3) == 0))) {
		int before = sm.cursor;

		if (in->left >= 0 && sm.cursor % 10 != 0)
			sm.cursor--;
		if (in->right >= 0 && sm.cursor % 10 != 9)
			sm.cursor++;
		if (in->up >= 0 && sm.cursor >= 10)
			sm.cursor -= 10;
		if (in->down >= 0 && sm.cursor < 30)
			sm.cursor += 10;
		if (sm.cursor != before) {
			sm.blink = 0;
			LP_SfxPlaySe(7);
		}
	}
	if (in->cancel == 0) {
		if (sm.nentry == 0) {
			sm.password = 0;
			sm.hint = 1;
			sm.dirty = 1;
			LP_SfxPlaySe(0xF);
		} else {
			sm.entry[--sm.nentry] = 0;
			sm.dirty = 1;
			LP_SfxPlaySe(9);
		}
	}
	if (in->pick == 0) {
		if (sm.nentry < 3 && sm.cursor != CURSOR_END) {
			sm.entry[sm.nentry++] = (int16_t) (sm.cursor + DEF_SYMBOL_FIRST);
			sm.entry[sm.nentry] = 0;
			if (sm.nentry == 3)
				sm.cursor = CURSOR_END;
			sm.dirty = 1;
			LP_SfxPlaySe(8);
		} else if (sm.cursor == CURSOR_END && sm.t > 0x1E) {
			int s, found = -1;

			for (s = 0; s < 30 && found < 0; ++s) {
				const char *code = sh_sel_code[s][sm.mode];

				if (code[0] == sh_sel_symbols[sm.entry[0] - DEF_SYMBOL_FIRST] &&
				    code[1] == sh_sel_symbols[sm.entry[1] - DEF_SYMBOL_FIRST] &&
				    code[2] == sh_sel_symbols[sm.entry[2] - DEF_SYMBOL_FIRST])
					found = s;
			}
			if (found >= 0) {
				LP_SfxPlaySe(0xC);
				StartGame(found);
			} else if (!sm.exiting)
				LP_SfxPlaySe(0x34);
		}
	}
}

// The XN-110 on the select (lp_ptr.h): whatever is open -- the four games,
// the player count, START / PASSWORD, the password's symbols -- the item
// under the pointer is the item (a move lights it, a click picks it); a
// click off the items does nothing; the right button is the cancel.
static int DefIn(unsigned def, int x, int y)
{
	const sh_def_t *d = &sh_sel_def[def];

	return LP_PtrIn(x - CROP_X, y, d->w, d->h);
}

static void SelPointer(sh_cursor_in_t *in)
{
	int k, over = -1, act = LP_PtrMoved() || in->pick == 0;

	if (sm.password) {
		for (k = 0; k < 40; ++k)
			if (LP_PtrIn((k % 10) * 16 + 0x7E + PASS_DX - CROP_X, (k / 10) * 24 + 0x5E, 16, 24))
				over = k;
		if (over >= 0 && act && over != sm.cursor && lp_game.stage == 0) {
			sm.cursor = (int16_t) over;
			sm.blink = 0;
			LP_SfxPlaySe(7);
		}
	} else if (sm.stage_up) {
		for (k = 0; k < 2; ++k)
			if (DefIn(DEF_START + (unsigned) k, 0x28, 0x80 + 0x28 * k))
				over = k;
		if (over >= 0 && act && over != sm.stage_sel) {
			sm.stage_sel = (int16_t) over;
			sm.dirty = 1;
			LP_SfxPlaySe(6);
		}
	} else if (sm.players_up) {
		for (k = 0; k < 2; ++k)
			if (DefIn(DEF_PLAYER_1, 0x28, 0x18 + 0x28 * k))
				over = k;
		if (over >= 0 && act && over != sm.player_sel) {
			sm.player_sel = (int16_t) over;
			sm.dirty = 1;
			LP_SfxPlaySe(6);
		}
	} else if (!sm.confirmed) {
		for (k = 0; k < 4; ++k)
			if (DefIn((unsigned) sh_sel_mode[k][0], sh_sel_mode[k][1], sh_sel_mode[k][2]))
				over = k;
		if (over >= 0 && act && over != sm.mode) {
			sm.mode = over;
			sm.blink = 0;
			LP_SfxPlaySe(6);
		}
	} else
		return;                          // the rules shown: a click anywhere goes on
	if (over < 0 && in->pick == 0)
		in->pick = -1;
}

#ifdef LP_AUTOPILOT
// AUTOPILOT=1 (lp_pad.h): the arcade part's game (Classic, Great Wall,
// Beijing: the grid's top left, top right, bottom left), 1 PLAYER, START
// -- the defaults, steered back to if anything else is lit -- each taken
// with A.
static uint16_t SelAuto(void)
{
	int want = lp_auto_run >= LP_AUTO_ORIGINAL ? lp_auto_run - LP_AUTO_ORIGINAL : 0;

	if (sm.exiting || sm.password)
		return 0;
	if (!sm.confirmed && !sm.players_up && !sm.stage_up && sm.mode != want) {
		if ((sm.mode & 1) != (want & 1))
			return LP_AutoPulse((sm.mode & 1) ? GAMEPAD_BTN_LEFT : GAMEPAD_BTN_RIGHT);
		return LP_AutoPulse(sm.mode > want ? GAMEPAD_BTN_UP : GAMEPAD_BTN_DOWN);
	}
	if (sm.players_up && !sm.stage_up && sm.player_sel != 0)
		return LP_AutoPulse(GAMEPAD_BTN_UP);
	if (sm.stage_up && sm.stage_sel != 0)
		return LP_AutoPulse(GAMEPAD_BTN_UP);
	return LP_AutoPulse(GAMEPAD_BTN_A);
}
#endif

int LP_SceneSelect(void)
{
	sh_cursor_in_t in;
	int8_t black[3] = { -31, -31, -31 }, zero[3] = { 0, 0, 0 };
	int k;
	uint32_t t_start, ticks = 0;

	// SelMain_reg (sub_0602E8D2): scene 5, BGM 0xD, the work zeroed, the
	// stage and the mode 0, colour offset A from -31 (sub_060273D2)
	LP_LzUnpack(spr_pix, &sh_sel_lz);
	LP_LzUnpack(pic_pix, &sh_sel_pic_lz);
	memset(&sm, 0, sizeof sm);
	sm.held = -1;
	sm.text_mode = -1;
	sm.mode = 0;
	sm.dirty = 1;
	lp_game.stage = 0;
	lp_game.mode = 0;
	// the panel LUT from the palette without the offset (the blend is on
	// the art, not on the faded-in screen); then the fade from -31
	for (k = 0; k < 3; ++k)
		off_a[k] = 0;
	PalSet(0, 0);
	Palette();
	PanelLutBuild();
	for (k = 0; k < 3; ++k)
		off_a[k] = -31;
	Palette();
	LP_ColRampStart(&fade, 0x1E, -1, -1, black, zero);
	LP_PadHoldInit();
	LP_SfxInit();
	LP_SfxPlayBgm(0xD);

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
			lp_auto_pad = SelAuto();
#endif
			LP_PadHoldFrame();
			LP_PadCursorIn(&in);
			// SelMain (0x0602EAE0): the clocks, then the mode/players/stage
			// input or the password's, the draw, the exit when the fade ends
			sm.t = (uint16_t) ((sm.t + 1) & 0x7FFF);
			sm.blink = (uint16_t) ((sm.blink + 1) & 0x7FFF);
			LP_PtrFrame();
			if (LP_PtrOn() && !sm.exiting)
				SelPointer(&in);
			if (!sm.exiting) {
				if (!sm.password)
					ModeInput(&in);
				else
					PasswordInput(&in);
			}
			if (fade.active && LP_ColRampFrame(&fade, off_a))
				pal_dirty = 1;
		}
		if (pal_dirty)
			Palette();
		if (sm.dirty)
			LayerCompose();
		LP_FbClear();
		FrameDraw();
		LP_PtrDraw();
		LP_VideoPresent();
		if (sm.exiting && !fade.active)
			return sm.next;
	}
}
