// Shanghai: Triple Threat for the Casio Loopy
// Copyright (C) 2026 Derek Quenneville
// SPDX-License-Identifier: GPL-2.0-or-later
//
// WinBox(2), the free mode's in-game menu (task 0x0603A5E0, registration
// sub_0603A470, work 0x15C) and the WinBox afterimage trails it opens and
// closes its columns with (task 0x0603A210, registration sub_0603A150);
// the listing is the source of every number here. The
// column handlers (0x0603AB88, 0x0603AED4 .. 0x0603E284) draw through
// sprite lists (sub_0603E5D0), word rows (sub_0603E7A0) and the hover bar
// (sub_0603E6EC); the port collects their requests per frame and paints
// them into the framebuffer back to front (the original's buckets 4, 3,
// 1, each LIFO: the first request of a frame ends on top).
//
// Input model (0x0603AC82..): the pick button's hold counter (-1 not
// held, 0 pressed this frame, n held); a press arms the player's input
// +0x14 when the hovered row would change something (else nothing, or
// SFX 0x2E "refused"), and the effect fires on the first not-held frame
// with the flag set, on the row under the cursor at that moment. PlCur
// holds the hand still while the flag is set.
//
// Layout: the menu's x is shifted LP_WINBOX_DX right of the original's
// so the column-0 box clears the crop.

#include <string.h>

#include "loopy.h"

#include "lp_video.h"
#include "lp_sfx.h"
#include "lp_game.h"
#include "lp_winbox.h"
#include "lps.h"
#include "sh_assets.h"
#include "sh_game.h"
#include "cursor.h"

int LP_SoundUp(void);

// --- the record ---------------------------------------------------------------------

typedef struct { int16_t x, y, w, h; } rect_t;   // sub_0603E588(q, x, y, w, h): four vertices, (x, y) .. (x + w, y + h)

typedef struct {
	rect_t a;                 // +0 quad A: what the column's trail grows from / shrinks to
	uint16_t colour;          // +0x10: 0xFE10 P1 / 0xC21F P2
	int16_t counter;          // +0x12: -1 closed, 0..12 opening, 12 open, 9..-1 closing
	uint8_t open;             // +0x14: 1 + the list index, 0 closed
	uint8_t open_last;        // +0x15
} column_t;

typedef struct { int16_t x, y; uint8_t valid; } slot_t;   // +0xAA + 0x36 * col + 6 * list

// WinBox (sub_0603A150(quadA, quadB, dir, frames), work 0x74)
typedef struct {
	uint8_t active;
	uint8_t dir;              // +0x70
	rect_t a, b;              // +0x40 / +0x52
	uint16_t ca, cb;          // +0x50 / +0x62
	int16_t frames;           // +0x64 (& ~1)
	int16_t half;             // +0x68
	int16_t index;            // +0x6C
} trail_t;
#define TRAILS 4

// A frame's draw requests.
enum { RQ_SPR32, RQ_SPR16, RQ_RECT, RQ_BAR };
typedef struct {
	uint8_t type, bucket;
	int16_t x, y;             // the draw point (menu space)
	int16_t w, h;             // RQ_RECT: inclusive extent (w + 1 by h + 1 pixels)
	uint16_t def;
	uint8_t bank;             // RQ_SPR16: the palette bank drawn through
	uint8_t colour;           // RQ_RECT: the palette entry
} req_t;
#define REQS 96

static struct {
	column_t col[3];          // +0x68, +0x7E, +0x94
	slot_t slot[3][9];        // +0xAA
	int16_t saved_x, saved_y; // +0x64 / +0x66: the cursor when the menu opened (screen space)
	int16_t scroll[3];        // +0x14C / +0x150 / +0x154: BGM, picture, stage lists
	int8_t vel[3];            // +0x14E / +0x152 / +0x156
	uint8_t suspended;        // +0x158
	int8_t player;            // +0x159
	uint8_t busy;             // +0x15A
	int8_t request;           // +0x15B
	trail_t trail[TRAILS];
	req_t req[REQS];
	unsigned nreq;
	req_t last_req[REQS];     // what the board image holds (LP_WinBoxDirty)
	unsigned last_n;
	int16_t last_x0, last_y0, last_x1, last_y1;   // its extent, menu space
	sh_classic_t *game;
	int crop_x;
	// the frame's input, for the handlers
	const sh_cursor_in_t *in;
} wb;

static const uint16_t colour_p[2] = { 0xFE10, 0xC21F };

// --- the sprite lists (sub_0603E4DE / sub_0603E5D0) ------------------------------------

static const sh_winbox_list_t *List(int col, int k)
{
	int i = sh_winbox_lists[col][k];

	return i < 0 ? &sh_winbox_list[0] : &sh_winbox_list[i];
}

static const sh_def_t *ItemDef(const sh_winbox_item_t *it)
{
	return it->set ? &sh_gorg16_def[it->def] : &sh_gorg32_def[it->def];
}

// sub_0603E4DE(list, &x, &y, &w, &h): the union of the pieces, w and h
// the extent less one.
static void Bbox(const sh_winbox_list_t *l, int *x, int *y, int *w, int *h)
{
	int px = l->x, py = l->y, x0 = 0x7FFF, y0 = 0x7FFF, x1 = -0x7FFF, y1 = -0x7FFF;
	unsigned i;

	for (i = 0; i < l->n; ++i) {
		const sh_winbox_item_t *it = &sh_winbox_item[l->first + i];
		const sh_def_t *d = ItemDef(it);
		int ax, ay;

		px += it->dx;
		py += it->dy;
		ax = px + d->hx;
		ay = py + d->hy;
		if (ax < x0) x0 = ax;
		if (ay < y0) y0 = ay;
		if (ax + d->w - 1 > x1) x1 = ax + d->w - 1;
		if (ay + d->h - 1 > y1) y1 = ay + d->h - 1;
	}
	*x = x0;
	*y = y0;
	*w = x1 - x0;
	*h = y1 - y0;
}

static req_t *Req(int type, int bucket, int x, int y)
{
	req_t *r;

	if (wb.nreq >= REQS)
		return NULL;
	r = &wb.req[wb.nreq++];
	memset(r, 0, sizeof *r);
	r->type = (uint8_t) type;
	r->bucket = (uint8_t) bucket;
	r->x = (int16_t) x;
	r->y = (int16_t) y;
	return r;
}

static void Spr32(int def, int x, int y, int bucket)
{
	req_t *r = Req(RQ_SPR32, bucket, x, y);

	if (r)
		r->def = (uint16_t) def;
}

// A 16-colour word through a palette bank (CMDCOLR = bank << 4).
static void Spr16(int def, int x, int y, int bucket, int bank)
{
	req_t *r = Req(RQ_SPR16, bucket, x, y);

	if (r) {
		r->def = (uint16_t) def;
		r->bank = (uint8_t) bank;
	}
}

static void Rect(int x, int y, int w, int h, uint8_t colour, int bucket)
{
	req_t *r = Req(RQ_RECT, bucket, x, y);

	if (r) {
		r->w = (int16_t) w;
		r->h = (int16_t) h;
		r->colour = colour;
	}
}

// sub_0603E5D0(rec, list): every item at the running position.
static void DrawList(const sh_winbox_list_t *l)
{
	int px = l->x, py = l->y;
	unsigned i;

	for (i = 0; i < l->n; ++i) {
		const sh_winbox_item_t *it = &sh_winbox_item[l->first + i];

		px += it->dx;
		py += it->dy;
		if (it->set)
			Spr16(it->def, px, py, it->bucket, sh_gorg16_bank[it->def]);
		else
			Spr32(it->def, px, py, it->bucket);
	}
}

// sub_0603E7A0(rec, x, y, firstDef, bucket, hlDef, count): 16-colour defs
// firstDef.. at (x, y + 16i) through the bank of hlDef (>= 0) or their own.
static void Words(int x, int y, int first, int bucket, int hl, int count)
{
	int i;

	for (i = 0; i < count; ++i)
		Spr16(first + i, x, y + 16 * i, bucket, sh_gorg16_bank[hl >= 0 ? hl : first + i]);
}

// sub_0603E6EC(rec, x, y, w, h, gouraud, bucket): a type-4 polygon
// (x, y)..(x + w, y + h), CMDPMOD 7 (gouraud + half-transparency), colour
// RGB 0xC210, gouraud table = the player (0 here): white at the top left
// shading to blue at the bottom right, averaged with what lies beneath --
// painted through sh_winbox_bar_lut (ImgBar).
static void Bar(int x, int y, int w, int h, int bucket)
{
	req_t *r = Req(RQ_BAR, bucket, x, y);

	if (r) {
		r->w = (int16_t) w;
		r->h = (int16_t) h;
	}
}

// --- WinBox, the trails (task 0x0603A210) --------------------------------------------

// The afterimage trails and the 12-frame opening wait cost a column's
// recompose a frame on the console; they are compiled out unless
// LP_WINBOX_TRAILS is defined (a 2026-09-13 hardware report: the menu
// opens and closes at once).
#ifdef LP_WINBOX_TRAILS
#define WB_OPENING 0            // the counter at a column's first frame (0..12 while the trail plays)
#define WB_CLOSING 9            // the counter as a column starts closing (9..-1)
#else
#define WB_OPENING 12
#define WB_CLOSING -1
#endif

static void TrailStart(const rect_t *a, const rect_t *b, uint16_t ca, uint16_t cb, int dir, int frames)
{
	trail_t *t = NULL;
	int i;

#ifndef LP_WINBOX_TRAILS
	(void) a; (void) b; (void) ca; (void) cb; (void) dir; (void) frames;
	return;
#endif
	for (i = 0; i < TRAILS; ++i)
		if (!wb.trail[i].active) {
			t = &wb.trail[i];
			break;
		}
	if (!t)
		t = &wb.trail[0];
	t->active = 1;
	t->dir = (uint8_t) dir;
	t->a = *a;
	t->b = *b;
	t->ca = ca;
	t->cb = cb;
	t->frames = (int16_t) (frames & ~1);
	t->half = (int16_t) (t->frames / 2);
	t->index = (int16_t) (dir ? t->frames - 1 : 0);
}

static uint8_t Blend(uint16_t ca, uint16_t cb, int32_t k)
{
	unsigned c[3], i, out = 0;
	static const uint8_t sh[3] = { 0, 5, 10 };

	for (i = 0; i < 3; ++i) {
		int a = (ca >> sh[i]) & 31, b = (cb >> sh[i]) & 31;

		c[i] = (unsigned) (a + (((b - a) * k) >> 16));
		out |= (c[i] & 31) << sh[i];
	}
	return LP_WinBoxColour((uint16_t) (out | 0x8000));
}

static void TrailsFrame(void)
{
	int n;

	for (n = 0; n < TRAILS; ++n) {
		trail_t *t = &wb.trail[n];
		int i;

		if (!t->active)
			continue;
		for (i = 0; i < t->half; ++i) {
			int32_t k;
			int x0, y0, x1, y1;

			if (!(i <= t->index && t->index < i + t->half))
				continue;
			// 0x10000 - cos(i * 90deg / (half - 1)): sub_06010CB4((i << 22) / (half - 1))
			k = 0x10000 - sh_trig_cos((uint32_t) (t->half > 1 ? ((int32_t) i << 22) / (t->half - 1) : 0));
			x0 = t->a.x + (((t->b.x - t->a.x) * k) >> 16);
			y0 = t->a.y + (((t->b.y - t->a.y) * k) >> 16);
			x1 = (t->a.x + t->a.w) + ((((t->b.x + t->b.w) - (t->a.x + t->a.w)) * k) >> 16);
			y1 = (t->a.y + t->a.h) + ((((t->b.y + t->b.h) - (t->a.y + t->a.h)) * k) >> 16);
			Rect(x0, y0, x1 - x0, y1 - y0, Blend(t->ca, t->cb, k), 1);
		}
		t->index = (int16_t) (t->index + (t->dir ? -1 : 1));
		if (--t->frames == 0)
			t->active = 0;
	}
}

// --- the cursor (sub_0604FFEC through the core's API) ----------------------------------

static sh_cursor_t *Cur(void)
{
	return &wb.game->cursor;
}

static int CurX(void)
{
	return Cur()->in.x >> 16;
}

static int CurY(void)
{
	return Cur()->in.y >> 16;
}

// cmd 10 + cmd 9: the fence on a column's box.
static void Fence(int x, int y, int w, int h)
{
	sh_cursor_bounds(Cur(), x + LP_WINBOX_DX, y, x + w + LP_WINBOX_DX, y + h);
	sh_cursor_bounded(Cur(), 1);
}

static void Unfence(void)
{
	sh_cursor_bounded(Cur(), 0);
}

static void SlideTo(int duration, int sx, int sy)
{
	sh_cursor_duration(Cur(), duration);
	sh_cursor_slide_to(Cur(), sx, sy);
}

static void Arm(int flag)
{
	Cur()->in.picking = (uint8_t) flag;
}

static int Armed(void)
{
	return Cur()->in.picking;
}

static void Refuse(void)
{
	LP_SfxPlaySe(0x2E);
}

static void Save(void)
{
	LP_GameSaveStore();
}

// --- the handlers -----------------------------------------------------------------------

typedef struct {
	int col, list;             // this column and its open list
	const sh_winbox_list_t *l;
	int x, y, w, h;            // the list's bbox
	int cx, cy;                // the cursor in menu space
	int pick;                  // the pick button's hold counter
	slot_t *slot;              // this column's slot for the list
} ctx_t;

static void Context(ctx_t *c, int col)
{
	c->col = col;
	c->list = wb.col[col].open - 1;
	c->l = List(col, c->list);
	Bbox(c->l, &c->x, &c->y, &c->w, &c->h);
	c->cx = CurX() - LP_WINBOX_DX;
	c->cy = CurY();
	c->pick = wb.in->pick;
	c->slot = &wb.slot[col][c->list];
}

static int ChildOpen(int col)
{
	return col < 2 && (wb.col[col + 1].open || wb.col[col + 1].counter >= 0);
}

static void SlotHere(ctx_t *c)
{
	c->slot->x = (int16_t) CurX();
	c->slot->y = (int16_t) c->cy;
}

// The row under the cursor: column 0 by (cy - y) / 16, columns 1 and 2
// below their title row.
static int HoverRow(const ctx_t *c)
{
	if (c->col == 0)
		return (c->cy >= c->y && c->cy <= c->y + c->h) ? (c->cy - c->y) / 16 : -1;
	return (c->cy >= c->y + 16 && c->cy <= c->y + c->h) ? (c->cy - c->y) / 16 - 1 : -1;
}

// Start: SFX 0xF, the menu closes, the slot remembered, the fence off.
static void StartClose(ctx_t *c)
{
	LP_SfxPlaySe(0xF);
	wb.busy = 0;
	SlotHere(c);
	Unfence();
}

// Cancel: SFX 0xF, this column closes with a 14-frame reverse trail onto
// its quad A, the cursor slides back to the parent's slot in 8 frames.
// A column took this frame's cancel or Start: the columns inside it do
// not see it again. With the trails compiled out a closed column's
// counter is -1 at once, so its parent -- next in the frame's loop -- no
// longer counted it open and closed on the same press, and so on down: a
// cancel in the mode list closed the whole menu (a console report,
// 2026-11-16). The trails' closing counter (9) kept the child open.
static int wb_consumed;

static void Cancel(ctx_t *c)
{
	column_t *col = &wb.col[c->col];
	rect_t b;
	int px, py;

	LP_SfxPlaySe(0xF);
	SlotHere(c);
	col->open = 0;
	col->counter = WB_CLOSING;
	wb_consumed = 1;
	b.x = (int16_t) c->x;
	b.y = (int16_t) c->y;
	b.w = (int16_t) c->w;
	b.h = (int16_t) c->h;
	TrailStart(&col->a, &b, col->colour, 0xB908, 1, 14);
	if (c->col == 0) {
		wb.busy = 0;
		px = wb.saved_x;
		py = wb.saved_y;
	} else if (c->col == 1) {
		px = wb.slot[0][0].x;
		py = wb.slot[0][0].y;
	} else {
		// column 2's parent slot: settings for children 0..6, game for 7,
		// help for 8 (+0xE0 / +0xE6 / +0xEC)
		int parent = c->list <= 6 ? 0 : c->list == 7 ? 1 : 2;

		px = wb.slot[1][parent].x;
		py = wb.slot[1][parent].y;
	}
	SlideTo(-8, px, py);
	Unfence();
	if (c->col == 0)
		Save();
}

// A child column opens on row `row` of this list: its trail grows from
// the row's rectangle.
static void OpenChild(ctx_t *c, int row, int k)
{
	column_t *child = &wb.col[c->col + 1];

	SlotHere(c);
	child->open = (uint8_t) (k + 1);
	child->counter = -1;
	child->a.x = (int16_t) (c->x + 1);
	child->a.y = (int16_t) (c->y + 16 * row + (c->col == 0 ? 1 : 17));
	child->a.w = (int16_t) (c->w - 2);
	child->a.h = 13;
	child->colour = colour_p[wb.player & 1];
}

// The hover bar on a row (columns 1 and 2 count from the title row).
static void RowBar(const ctx_t *c, int row)
{
	Bar(c->x + 1, c->y + 16 * row + (c->col == 0 ? 1 : 17), c->w - 2, 13, 4);
}

// The shared shape of a column's frame with a plain row list: `arm(row)`
// says whether a press on the row arms (playing the refusal itself),
// `click(row)` is the release's effect, `child_row(open_last)` the row
// to highlight while the child column is up. Returns the row to draw the
// bar on (-1 none).
typedef int (*arm_fn)(ctx_t *c, int row);
typedef void (*click_fn)(ctx_t *c, int row);

static int RowFrame(ctx_t *c, arm_fn arm, click_fn click, int child_row)
{
	int row;

	if (ChildOpen(c->col))
		return child_row;
	Fence(c->x, c->y, c->w, c->h);
	row = HoverRow(c);
	if (c->pick == 0)
		Arm(row >= 0 && arm(c, row));
	else if (c->pick < 0) {
		if (Armed()) {
			Arm(0);
			if (row >= 0)
				click(c, row);
		} else if (wb.in->start == 0)
			StartClose(c);
		else if (wb.in->cancel == 0)
			Cancel(c);
	}
	return row;
}

// Column 0 (0x0603AB88): settings / game / help.
static int Col0Arm(ctx_t *c, int row)
{
	(void) c;
	(void) row;
	return 1;
}

static void Col0Click(ctx_t *c, int row)
{
	LP_SfxPlaySe(0xC);
	OpenChild(c, row, row);
}

static void Column0(void)
{
	ctx_t c;
	int hl;

	Context(&c, 0);
	hl = RowFrame(&c, Col0Arm, Col0Click, wb.col[1].open_last - 1);
	Words(c.l->x, c.l->y, 0, 4, -1, 3);
	if (hl >= 0)
		RowBar(&c, hl);
	DrawList(c.l);
}

// Column 1, the settings list (0x0603AED4).
static int SettingsArm(ctx_t *c, int row)
{
	(void) c;
	if (row == 3 && !lp_game.option[LP_OPT_BGM]) {
		Refuse();
		return 0;
	}
	if (row == 8 && lp_game.mode == 3) {
		Refuse();
		return 0;
	}
	return 1;
}

static void SettingsClick(ctx_t *c, int row)
{
	LP_SfxPlaySe(0xC);
	switch (row) {
	case 0:
		lp_game.option[LP_OPT_ANIM] ^= 1;
		wb.game->anim_on = lp_game.option[LP_OPT_ANIM];
		break;
	case 1:
		lp_game.option[LP_OPT_SE] ^= 1;
		break;
	case 2:
		lp_game.option[LP_OPT_BGM] ^= 1;
#ifdef SH_HAVE_AUDIO
		if (LP_SoundUp())
			LPS_MusicPause(!lp_game.option[LP_OPT_BGM]);   // sub_060212AC(1 ^ new)
#endif
		break;
	case 3:
		OpenChild(c, row, 0);          // the BGM list
		break;
	case 4: case 5: case 6: case 7:
		OpenChild(c, row, row - 3);    // tile set, picture, cursor style, stage list
		break;
	case 8:
		OpenChild(c, row, 5);          // player count
		break;
	default:
		OpenChild(c, row, 6);          // shuffle strength
		break;
	}
}

static void Settings(void)
{
	ctx_t c;
	int hl, i;
	const uint8_t flags[3] = { lp_game.option[LP_OPT_ANIM], lp_game.option[LP_OPT_SE], lp_game.option[LP_OPT_BGM] };

	Context(&c, 1);
	hl = RowFrame(&c, SettingsArm, SettingsClick, wb.col[2].open_last + 2);
	// rows 0..2 with their state marks, 3 grey without BGM, 4..7, 8 grey
	// in Qingdao, 9
	Words(c.l->x, c.l->y, 4, 4, -1, 3);
	for (i = 0; i < 3; ++i)
		Spr16(0x2C - (flags[i] ? 1 : 0), 157, 56 + 16 * i, 4, sh_gorg16_bank[0x2C - (flags[i] ? 1 : 0)]);
	Words(c.l->x, c.l->y + 48, 7, 4, lp_game.option[LP_OPT_BGM] ? -1 : 0x3F, 1);
	Words(c.l->x, c.l->y + 64, 8, 4, -1, 4);
	Words(c.l->x, c.l->y + 128, 0xC, 4, lp_game.mode == 3 ? 0x3F : -1, 1);
	Words(c.l->x, c.l->y + 144, 0xD, 4, -1, 1);
	if (hl >= 0)
		RowBar(&c, hl);
	DrawList(c.l);
}

// Column 1, the game list (0x0603B43C).
static int GameArm(ctx_t *c, int row)
{
	(void) c;
	(void) row;
	return 1;
}

static void GameClick(ctx_t *c, int row)
{
	LP_SfxPlaySe(0xC);
	if (row == 2) {
		OpenChild(c, row, 7);          // the mode list
		return;
	}
	wb.busy = 0;
	SlotHere(c);
	Unfence();
	LP_WinBoxEffect(LP_WB_MESSAGE_OFF, 0);
	sh_cursor_enable(Cur(), 0);
	switch (row) {
	case 0:
		LP_WinBoxEffect(LP_WB_RESTART_STAGE, lp_game.stage);
		break;
	case 1:
		LP_WinBoxEffect(LP_WB_RESTART_SAME, 0);
		break;
	case 3:
		LP_WinBoxEffect(LP_WB_SELECT, 0);
		break;
	default:
		LP_WinBoxEffect(LP_WB_TITLE, 0);
		break;
	}
}

static void Game(void)
{
	ctx_t c;
	int hl;

	Context(&c, 1);
	hl = RowFrame(&c, GameArm, GameClick, wb.col[2].open_last - 6);
	Words(c.l->x, c.l->y, 0xF, 4, -1, 5);
	if (hl >= 0)
		RowBar(&c, hl);
	DrawList(c.l);
}

// Column 1, the help list (0x0603B8B0): with L0 = tiles left and L2 =
// tiles dealt (LeftPai), rows 1..3 are grey when L0 == 0, row 1 also
// when L0 == L2; grey rows refuse.
static int HelpGrey(int row)
{
	unsigned left = wb.game->board.left, dealt = wb.game->placed;

	if (row >= 1 && row <= 3 && left == 0)
		return 1;
	if (row == 1 && left == dealt)
		return 1;
	return 0;
}

static int HelpArm(ctx_t *c, int row)
{
	(void) c;
	if (HelpGrey(row)) {
		Refuse();
		return 0;
	}
	return 1;
}

static void HelpClick(ctx_t *c, int row)
{
	LP_SfxPlaySe(0xC);
	if (row == 4) {
		OpenChild(c, row, 8);          // the rules
		return;
	}
	wb.busy = 0;
	SlotHere(c);
	Unfence();
	LP_WinBoxEffect(LP_WB_MESSAGE_OFF, 0);
	switch (row) {
	case 0:
		LP_WinBoxEffect(LP_WB_HINT, 0);
		break;
	case 1:
		LP_WinBoxEffect(LP_WB_UNDO, 0);
		break;
	case 2:
		sh_cursor_enable(Cur(), 0);
		LP_WinBoxEffect(LP_WB_SCATTER, 0);
		break;
	default:
		sh_cursor_enable(Cur(), 0);
		LP_WinBoxEffect(LP_WB_SHUFFLE, 0);
		break;
	}
}

static void Help(void)
{
	ctx_t c;
	int hl, i;

	Context(&c, 1);
	hl = RowFrame(&c, HelpArm, HelpClick, wb.col[2].open_last - 5);
	for (i = 0; i < 5; ++i)
		Words(c.l->x, c.l->y + 16 * i, 0x15 + i, 4, HelpGrey(i) ? 0x3F : -1, 1);
	if (hl >= 0)
		RowBar(&c, hl);
	DrawList(c.l);
}

// --- column 2: the scrolling lists (BGM 0x0603BE4C, picture 0x0603C79C, stage 0x0603D0D8)

// The scroll of list s (0 BGM, 1 picture, 2 stage): px 0..0x50 at +-2 a
// frame; a row takes 8 frames, and input waits for a whole row.
static void ScrollFrame(int s)
{
	wb.scroll[s] = (int16_t) (wb.scroll[s] + wb.vel[s]);
	if (wb.scroll[s] < 0)
		wb.scroll[s] = 0;
	if (wb.scroll[s] > 0x50)
		wb.scroll[s] = 0x50;
	if ((wb.scroll[s] & 15) == 0)
		wb.vel[s] = 0;
}

// The hit: rows in the window (0..4), the up lamp (5), the down lamp (6),
// nothing (-1). Rows are the window's; the item is scroll / 16 + row.
static int ScrollHit(const ctx_t *c)
{
	if (!(c->cx >= c->x + 3 && c->cx <= c->x + c->w - 3 && c->cy >= c->y + 48 && c->cy <= c->y + c->h - 3))
		return -1;
	if (c->cy < c->y + 128)
		return (c->cy - c->y - 48) / 16;
	if (c->cy >= c->y + 136) {
		if (c->cx >= c->x + 40 && c->cx < c->x + 46)
			return -1;
		return c->cx <= c->x + c->w / 2 ? 5 : 6;
	}
	return -1;
}

// A lamp pressed: SFX 0x13 and the velocity, refused at the end; held
// past 12 frames it repeats with SFX 7.
static void Lamp(int s, int down, int held)
{
	if ((wb.scroll[s] & 15) != 0)
		return;
	if ((down && wb.scroll[s] >= 0x50) || (!down && wb.scroll[s] <= 0)) {
		if (!held)
			Refuse();
		return;
	}
	LP_SfxPlaySe(held ? 7 : 0x13);
	wb.vel[s] = (int8_t) (down ? 2 : -2);
}

typedef struct {
	int s;                    // the scroll index
	int base;                 // the names' first def
	int names_x;              // the rows' x
	int current;              // the selection (-1 none)
	int current_y;            // the current name's y (b3), 0 = none drawn
} scroll_list_t;

// Returns the row to bar (0..4), 5 / 6 the lamp hovered, -1 none; the
// click on a row calls `pick(item)`.
static int ScrollFrameInput(ctx_t *c, const scroll_list_t *sl, int (*arm)(int item), void (*pick)(int item))
{
	int hit;

	ScrollFrame(sl->s);
	if (ChildOpen(c->col))
		return -1;
	Fence(c->x, c->y, c->w, c->h);
	hit = ScrollHit(c);
	if ((wb.scroll[sl->s] & 15) != 0)
		return hit;
	if (c->pick == 0) {
		if (hit >= 0 && hit <= 4)
			Arm(arm(wb.scroll[sl->s] / 16 + hit));
		else {
			Arm(0);
			if (hit == 5 || hit == 6)
				Lamp(sl->s, hit == 6, 0);
		}
	} else if (c->pick > 12) {
		if (!Armed() && (hit == 5 || hit == 6))
			Lamp(sl->s, hit == 6, 1);
	} else if (c->pick < 0) {
		if (Armed()) {
			Arm(0);
			if (hit >= 0 && hit <= 4)
				pick(wb.scroll[sl->s] / 16 + hit);
		} else if (wb.in->start == 0)
			StartClose(c);
		else if (wb.in->cancel == 0)
			Cancel(c);
	}
	return hit;
}

static void ScrollDraw(const ctx_t *c, const scroll_list_t *sl, int hit)
{
	int scroll = wb.scroll[sl->s], rows = (scroll & 15) ? 6 : 5, i;

	// the window's rows: the names scroll a row per 16 px. Nothing clips
	// them here, as in the original: the sixth row while scrolling, and
	// the parts of the first and last outside the window, lie under panel
	// 14's border (bucket 3, in front of the rows' bucket 4).
	for (i = 0; i < rows; ++i) {
		int item = scroll / 16 + i;

		if (item < 10)
			Spr16(sl->base + item, sl->names_x, c->y + 56 - (scroll & 15) + 16 * i, 4, sh_gorg16_bank[sl->base + item]);
	}
	if (sl->current >= 0 && sl->current_y)
		Spr16(sl->base + sl->current, sl->names_x, sl->current_y, 3, sh_gorg16_bank[sl->base + sl->current]);
	// The arrows, in all three lists (0x0603C382 BGM, 0x0603CD0A picture,
	// 0x0603D6EC stages): the 24x16 words 0x2E (up) and 0x2F (down) at
	// (x - 22, y + 0x90) and (x + 22, y + 0x90), b3, through the lit bank
	// (0x3E's) while they can move -- up once scrolled, down until the end
	// -- else the grey one (0x3F's).
	Spr16(0x2E, 170, 184, 3, sh_gorg16_bank[scroll != 0 ? 0x3E : 0x3F]);
	Spr16(0x2F, 214, 184, 3, sh_gorg16_bank[scroll != 0x50 ? 0x3E : 0x3F]);
	if (hit >= 0 && hit <= 4) {
		if (sl->s == 2)
			Bar(c->y + 1, c->y + 48 + 16 * hit, 85, 14, 4);   // the original's x = y + 1 (0x0603D0D8's bug)
		else
			Bar(c->x + 1, c->y + 48 + 16 * hit, c->w - 2, 14, 4);
	} else if (hit == 5)
		Bar(c->x + 3, c->y + 137, 37, 11, 3);
	else if (hit == 6)
		Bar(c->x + 47, c->y + 137, 37, 11, 3);
	DrawList(c->l);
}

static int BgmArm(int item)
{
	return lp_game.bgm_choice != item;
}

static void BgmPick(int item)
{
	LP_SfxPlaySe(0xC);
	lp_game.bgm_choice = (int8_t) item;
	LP_WinBoxEffect(LP_WB_BGM, item);
}

static void Bgm(void)
{
	ctx_t c;
	scroll_list_t sl = { 0, 0x40, 192, -1, 71 };
	int hit;

	Context(&c, 2);
	sl.current = lp_game.bgm_choice;
	hit = ScrollFrameInput(&c, &sl, BgmArm, BgmPick);
	ScrollDraw(&c, &sl, hit);
}

static int PictureArm(int item)
{
	(void) item;
	return 1;                              // no picture load is ever in flight here
}

static void PicturePick(int item)
{
	LP_SfxPlaySe(0xC);
	lp_game.free_pic = (uint8_t) item;
	LP_WinBoxEffect(LP_WB_PICTURE, item);
}

static void Picture(void)
{
	ctx_t c;
	scroll_list_t sl = { 1, 0x4A, 192, -1, 70 };
	int hit;

	Context(&c, 2);
	sl.current = lp_game.free_pic;
	hit = ScrollFrameInput(&c, &sl, PictureArm, PicturePick);
	ScrollDraw(&c, &sl, hit);
}

static int StageArm(int item)
{
	return lp_game.free_stage[lp_game.mode] != item;
}

static void StagePick(int item)
{
	LP_SfxPlaySe(0xC);
	lp_game.free_stage[lp_game.mode] = (uint8_t) item;
	wb.busy = 0;
	wb.slot[2][4].x = (int16_t) CurX();
	wb.slot[2][4].y = (int16_t) CurY();
	Unfence();
	LP_WinBoxEffect(LP_WB_MESSAGE_OFF, 0);
	LP_WinBoxEffect(LP_WB_RESTART_STAGE, item);
}

static void Stage(void)
{
	static const uint8_t base[4] = { 0x5E, 0x68, 0x54, 0x72 };
	ctx_t c;
	scroll_list_t sl = { 2, 0, 197, -1, 71 };
	int hit;

	Context(&c, 2);
	sl.base = base[lp_game.mode & 3];
	sl.current = lp_game.free_stage[lp_game.mode];
	hit = ScrollFrameInput(&c, &sl, StageArm, StagePick);
	ScrollDraw(&c, &sl, hit);
}

// --- column 2: the plain lists -----------------------------------------------------------

// The tile set (0x0603C4AC): names 0x1C.. on three plates, the marker at
// the current set's row.
static int TileSetArm(ctx_t *c, int row)
{
	(void) c;
	return row <= 2 && lp_game.option[LP_OPT_TILESET] != row;
}

static void TileSetClick(ctx_t *c, int row)
{
	(void) c;
	if (row <= 2 && lp_game.option[LP_OPT_TILESET] != row) {
		LP_SfxPlaySe(0xC);
		lp_game.option[LP_OPT_TILESET] = (uint8_t) row;
		LP_WinBoxEffect(LP_WB_TILESET, row);
	}
}

static void TileSet(void)
{
	ctx_t c;
	int hl;

	Context(&c, 2);
	hl = RowFrame(&c, TileSetArm, TileSetClick, -1);
	Words(192, 64, 0x1C, 4, -1, 3);
	Spr16(0x2A, 160, 64 + 16 * lp_game.option[LP_OPT_TILESET], 4, sh_gorg16_bank[0x2A]);
	if (hl >= 0 && hl <= 2)
		RowBar(&c, hl);
	DrawList(c.l);
}

// The cursor style (0x0603CE34): the change fires on the press, the list
// stays open.
static int CursorArm(ctx_t *c, int row)
{
	(void) c;
	if (row <= 2 && lp_game.option[LP_OPT_CURSOR] != row) {
		LP_SfxPlaySe(0xC);
		lp_game.option[LP_OPT_CURSOR] = (uint8_t) row;
		LP_WinBoxEffect(LP_WB_CURSOR_STYLE, row);
	}
	return 0;
}

static void CursorClick(ctx_t *c, int row)
{
	(void) c;
	(void) row;
}

static void CursorStyle(void)
{
	ctx_t c;
	int hl;

	Context(&c, 2);
	hl = RowFrame(&c, CursorArm, CursorClick, -1);
	Words(192, 64, 0x21, 4, -1, 3);
	Spr16(0x2A, 160, 64 + 16 * (lp_game.option[LP_OPT_CURSOR] < 3 ? lp_game.option[LP_OPT_CURSOR] : 0), 4, sh_gorg16_bank[0x2A]);
	if (hl >= 0 && hl <= 2)
		RowBar(&c, hl);
	DrawList(c.l);
}

// The player count (0x0603D80C): one player only on the port:
// row 0 is marked and does nothing, row 1 is grey and refuses.
static int PlayersArm(ctx_t *c, int row)
{
	(void) c;
	if (row == 1)
		Refuse();
	return 0;
}

static void PlayersClick(ctx_t *c, int row)
{
	(void) c;
	(void) row;
}

static void Players(void)
{
	ctx_t c;
	int hl;

	Context(&c, 2);
	hl = RowFrame(&c, PlayersArm, PlayersClick, -1);
	Spr16(0x26, 192, 64, 4, sh_gorg16_bank[0x26]);
	Spr16(0x27, 192, 80, 4, sh_gorg16_bank[0x3F]);
	Spr16(0x2A, 160, 64, 4, sh_gorg16_bank[0x2A]);
	if (hl >= 0 && hl <= 1)
		RowBar(&c, hl);
	DrawList(c.l);
}

// The shuffle strength (0x0603DBD8): the row's left half lowers, the
// right raises, 0..4; the tick and five pips.
static void Strength(void)
{
	ctx_t c;
	int hover = 0, i, s = lp_game.option[LP_OPT_SHUFFLE];

	Context(&c, 2);
	if (!ChildOpen(2)) {
		int left = c.cx <= c.x + c.w / 2;

		Fence(c.x, c.y, c.w, c.h);
		hover = c.cy >= c.y + 16 && c.cy <= c.y + c.h;
		if (c.pick == 0) {
			int can = hover && (left ? s > 0 : s < 4);

			if (hover && !can)
				Refuse();
			Arm(can);
		} else if (c.pick < 0) {
			if (Armed()) {
				Arm(0);
				if (hover) {
					if (left && s > 0) {
						LP_SfxPlaySe(0xC);
						lp_game.option[LP_OPT_SHUFFLE] = (uint8_t) (s - 1);
					} else if (!left && s < 4) {
						LP_SfxPlaySe(0xC);
						lp_game.option[LP_OPT_SHUFFLE] = (uint8_t) (s + 1);
					}
					wb.game->shuffle_option = lp_game.option[LP_OPT_SHUFFLE];
				}
			} else if (wb.in->start == 0)
				StartClose(&c);
			else if (wb.in->cancel == 0)
				Cancel(&c);
		}
	}
	s = lp_game.option[LP_OPT_SHUFFLE];
	Spr16(0x29, 196, 64, 4, sh_gorg16_bank[0x29]);
	for (i = 0; i < 5; ++i)
		Spr16(0x2D, 180 + 8 * i, 64, 4, sh_gorg16_bank[s >= i ? 0x3E : 0x3F]);
	if (hover)
		Bar(153, 57, 85, 13, 4);
	DrawList(c.l);
}

// The mode (0x0603DF10): Classic, Great Wall, Beijing; Qingdao grey (two
// pads). A press on the current mode does nothing.
static int ModeArm(ctx_t *c, int row)
{
	(void) c;
	if (row == 3) {
		Refuse();
		return 0;
	}
	return row <= 2 && row != lp_game.mode;
}

static void ModeClick(ctx_t *c, int row)
{
	(void) c;
	if (row > 2 || row == lp_game.mode)
		return;
	LP_SfxPlaySe(0xC);
	lp_game.mode = (uint8_t) row;
	lp_game.free_sel = (uint8_t) row;
	lp_game.stage = 0;
	sh_cursor_enable(Cur(), 0);
	Save();
	wb.busy = 0;
	Unfence();
	LP_WinBoxEffect(LP_WB_MODE, row);
}

static void Mode(void)
{
	ctx_t c;
	int hl;

	Context(&c, 2);
	hl = RowFrame(&c, ModeArm, ModeClick, -1);
	Words(192, 64, 0x31, 4, -1, 3);
	Spr16(0x34, 192, 112, 4, sh_gorg16_bank[0x3F]);
	Spr16(0x2A, 160, 64 + 16 * (lp_game.mode & 3), 4, sh_gorg16_bank[0x2A]);
	if (hl >= 0 && hl <= 3)
		RowBar(&c, hl);
	DrawList(c.l);
}

// The rules (0x0603E284): no items; a press clears the arm. Title def
// 0x35 + 2 * mode at y 84, the text block below it, then the plate.
static void Rules(void)
{
	ctx_t c;

	Context(&c, 2);
	if (!ChildOpen(2)) {
		Fence(c.x, c.y, c.w, c.h);
		if (c.pick == 0)
			Arm(0);
		else if (c.pick < 0) {
			if (wb.in->start == 0)
				StartClose(&c);
			else if (wb.in->cancel == 0)
				Cancel(&c);
		}
	}
	Words(162, 84, 0x35 + 2 * (lp_game.mode & 3), 4, -1, 2);
	DrawList(c.l);
}

typedef void (*handler_fn)(void);
static const handler_fn handlers[3][9] = {
	{ Column0, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL },
	{ Settings, Game, Help, NULL, NULL, NULL, NULL, NULL, NULL },
	{ Bgm, TileSet, Picture, CursorStyle, Stage, Players, Strength, Mode, Rules },
};

static void Handler(int col)
{
	handler_fn f = handlers[col][wb.col[col].open - 1];

	if (f)
		f();
}

#ifdef LP_AUTOPILOT
// The deepest column fully open (its counter at 12), -1 when the menu is
// down or a column is still opening or closing.
int LP_WinBoxDeepest(void)
{
	int col, deepest = -1;

	if (!wb.busy)
		return -1;
	for (col = 0; col < 3; ++col) {
		if (wb.col[col].open && wb.col[col].counter == 12)
			deepest = col;
		else if (wb.col[col].open || wb.col[col].counter >= 0)
			return -1;
	}
	return deepest;
}

// Where the hand hovers row `row` of column `col`'s open list (HoverRow:
// column 0's rows from the list's top, the others' below a title row),
// in the cursor's coordinates; 0 when the column is not open.
int LP_WinBoxRowPoint(int col, int row, int *x, int *y)
{
	int bx, by, bw, bh;

	if (!wb.col[col].open)
		return 0;
	Bbox(List(col, wb.col[col].open - 1), &bx, &by, &bw, &bh);
	*x = bx + bw / 2 + LP_WINBOX_DX;
	*y = by + 16 * (row + (col ? 1 : 0)) + 8;
	return 1;
}
#endif

// --- the body (0x0603A5E0) ---------------------------------------------------------------

void LP_WinBoxInit(sh_classic_t *game, int crop_x)
{
	int i;

	memset(&wb, 0, sizeof wb);
	wb.game = game;
	wb.crop_x = crop_x;
	wb.request = -1;
	for (i = 0; i < 3; ++i) {
		wb.col[i].counter = -1;
		wb.col[i].a.x = 0x10;
		wb.col[i].a.y = 0x18;
	}
	// sub_0603A470: no BGM chosen when the BGM option is off
	if (!lp_game.option[LP_OPT_BGM])
		lp_game.bgm_choice = -1;
}

void LP_WinBoxDebugPath(int k1, int k2)
{
	wb.col[1].open = (uint8_t) (k1 >= 0 ? k1 + 1 : 0);
	wb.col[2].open = (uint8_t) (k2 >= 0 ? k2 + 1 : 0);
}

void LP_WinBoxOpen(int player)
{
	wb.request = (int8_t) player;
}

int LP_WinBoxBusy(void)
{
	int i;

	if (wb.busy)
		return 1;
	for (i = 0; i < 3; ++i)
		if (wb.col[i].counter >= 0)
			return 1;
	return 0;
}

void LP_WinBoxFrame(const sh_cursor_in_t *in)
{
	int col, top = -1, k;

	wb.nreq = 0;
	wb.in = in;
	wb_consumed = 0;
	TrailsFrame();
	if (wb.suspended)
		return;
	if (wb.busy) {
		for (col = 2; col >= 0; --col) {
			column_t *c = &wb.col[col];
			int x, y, w, h, wait = 0;

			if (!c->open) {
				if (c->counter >= 0)
					c->counter--;
				continue;
			}
			c->open_last = c->open;
			Bbox(List(col, c->open - 1), &x, &y, &w, &h);
			if (top < 0)
				top = col;
			if (c->counter < 0) {
				// the column's first frame waits for the ones inside it
				for (k = 0; k < col; ++k)
					if (wb.col[k].counter < 12)
						wait = 1;
				if (wait)
					continue;
				{
					rect_t b;
					slot_t *s = &wb.slot[col][c->open - 1];

					c->counter = WB_OPENING;
					c->colour = colour_p[wb.player & 1];
					b.x = (int16_t) x;
					b.y = (int16_t) y;
					b.w = (int16_t) w;
					b.h = (int16_t) h;
					TrailStart(&c->a, &b, c->colour, 0xA908, 0, 14);
					if (!s->valid) {
						s->x = (int16_t) (x + w / 2 + LP_WINBOX_DX);
						s->y = (int16_t) (y + 8);
						s->valid = 1;
					}
					if (top == col) {
						SlideTo(12, s->x, s->y);
						Unfence();
					}
				}
			} else if (c->counter < 12)
				c->counter++;
			else {
				Handler(col);
				if (wb_consumed)
					break;
			}
		}
		return;
	}
	// idle (loc_0603A8C2): the open columns close outermost first, each
	// with an 8-frame reverse trail, 10 frames apart
	for (col = 2; col >= 0; --col) {
		column_t *c = &wb.col[col];
		int outer = 0;

		if (!c->open) {
			if (c->counter >= 0)
				c->counter--;
			continue;
		}
		if (c->counter != 12) {
			if (c->counter >= 0)
				c->counter--;
			continue;
		}
		for (k = col + 1; k < 3; ++k)
			if (wb.col[k].counter >= 0)
				outer = 1;
		if (outer) {
			Handler(col);
			continue;
		}
		{
			rect_t b;
			int x, y, w, h;

			Bbox(List(col, c->open - 1), &x, &y, &w, &h);
			b.x = (int16_t) x;
			b.y = (int16_t) y;
			b.w = (int16_t) w;
			b.h = (int16_t) h;
			TrailStart(&c->a, &b, c->colour, 0xB908, 1, 8);
			c->counter = WB_CLOSING;
			if (col == 0)
				Save();
		}
	}
	for (col = 0; col < 3; ++col)
		if (wb.col[col].counter >= 0)
			return;
	k = wb.request;
	wb.request = -1;
	if (k < 0)
		return;
	{
		int x, y, w, h;

		LP_SfxPlaySe(0xC);
		wb.busy = 1;
		wb.player = (int8_t) k;
		wb.col[0].open = 1;
		wb.col[0].counter = -1;
		Bbox(List(0, 0), &x, &y, &w, &h);
		wb.col[0].a.x = (int16_t) (x + w / 2 - 2);
		wb.col[0].a.y = (int16_t) (y + h / 2 - 2);
		wb.col[0].a.w = 4;
		wb.col[0].a.h = 4;
		wb.col[0].colour = colour_p[k & 1];
		wb.saved_x = (int16_t) CurX();
		wb.saved_y = (int16_t) CurY();
		Arm(0);
	}
}

// --- the draw -------------------------------------------------------------------------
//
// The menu is composed into the scene's board image (the framebuffer's
// restore image) and recomposed only when its requests change: a frame
// with the hand merely moving over it costs nothing (the original redraws
// its sprites every frame, of course).

static uint8_t *img;
static int cx0, cy0, cx1, cy1;   // the clip, image space

static void ImgSpr32(const sh_def_t *d, int x, int y)
{
	int sx = x + d->hx + LP_WINBOX_DX - wb.crop_x, sy = y + d->hy;
	int x0 = sx < cx0 ? cx0 - sx : 0, y0 = sy < cy0 ? cy0 - sy : 0;
	int x1 = sx + d->w > cx1 ? cx1 - sx : d->w;
	int y1 = sy + d->h > cy1 ? cy1 - sy : d->h;
	int r, c;

	for (r = y0; r < y1; ++r) {
		const uint8_t *s = sh_blob_gorg32 + d->off + r * d->w + x0;
		uint8_t *dst = img + (sy + r) * LP_FB_W + sx + x0;

		for (c = x0; c < x1; ++c, ++s, ++dst)
			if (*s)
				*dst = *s;
	}
}

static void ImgSpr16(const sh_def_t *d, int x, int y, const uint8_t lut[16])
{
	int sx = x + d->hx + LP_WINBOX_DX - wb.crop_x, sy = y + d->hy;
	int x0 = sx < cx0 ? cx0 - sx : 0, y0 = sy < cy0 ? cy0 - sy : 0;
	int x1 = sx + d->w > cx1 ? cx1 - sx : d->w;
	int y1 = sy + d->h > cy1 ? cy1 - sy : d->h;
	int stride = (d->w + 1) / 2;
	int r, c;

	for (r = y0; r < y1; ++r) {
		const uint8_t *s = sh_blob_gorg16 + d->off + r * stride;
		uint8_t *dst = img + (sy + r) * LP_FB_W + sx;

		for (c = x0; c < x1; ++c) {
			unsigned v = (c & 1) ? (s[c >> 1] & 15) : (s[c >> 1] >> 4);

			if (v)
				dst[c] = lut[v];
		}
	}
}

static void ImgRect(int x, int y, int w, int h, uint8_t colour)
{
	int sx = x + LP_WINBOX_DX - wb.crop_x, sy = y;
	int x0 = sx < cx0 ? cx0 : sx, y0 = sy < cy0 ? cy0 : sy;
	int x1 = sx + w + 1 > cx1 ? cx1 : sx + w + 1;
	int y1 = sy + h + 1 > cy1 ? cy1 : sy + h + 1;
	int r;

	if (x1 <= x0 || y1 <= y0)
		return;
	for (r = y0; r < y1; ++r)
		memset(img + r * LP_FB_W + x0, colour, (size_t) (x1 - x0));
}

// The hover bar over what is already in the image: per pixel, its row and
// its step across pick the shaded colour, the pixel beneath (a plate's
// fixed entry) the blend.
static void ImgBar(int x, int y, int w, int h)
{
	int sx = x + LP_WINBOX_DX - wb.crop_x, sy = y;
	int x0 = sx < cx0 ? cx0 : sx, y0 = sy < cy0 ? cy0 : sy;
	int x1 = sx + w + 1 > cx1 ? cx1 : sx + w + 1;
	int y1 = sy + h + 1 > cy1 ? cy1 : sy + h + 1;
	int r, c;

	for (r = y0; r < y1; ++r) {
		int row = h > 0 ? (r - sy) * (SH_WINBOX_BAR_ROWS - 1) / h : 0;
		uint8_t *dst = img + r * LP_FB_W;

		for (c = x0; c < x1; ++c) {
			int k = w > 0 ? ((c - sx) * (SH_WINBOX_BAR_COLS - 1) + w / 2) / w : 0;
			unsigned u = dst[c];

			if (u < 1 || u > SH_PAL_FIXED_N)
				u = LP_WinBoxFixed((uint8_t) u);
			dst[c] = sh_winbox_bar_lut[row][k][u - 1];
		}
	}
}

static const uint8_t *BankLut(int bank)
{
	int k;

	for (k = 0; k < SH_GORG_BANKS; ++k)
		if (sh_gorg_bank_id[k] == bank)
			return sh_gorg_bank_lut[k];
	return sh_gorg_bank_lut[0];
}

// A request's extent in menu space.
static void ReqBox(const req_t *r, int *x0, int *y0, int *x1, int *y1)
{
	if (r->type == RQ_RECT || r->type == RQ_BAR) {
		*x0 = r->x;
		*y0 = r->y;
		*x1 = r->x + r->w + 1;
		*y1 = r->y + r->h + 1;
	} else {
		const sh_def_t *d = r->type == RQ_SPR16 ? &sh_gorg16_def[r->def] : &sh_gorg32_def[r->def];

		*x0 = r->x + d->hx;
		*y0 = r->y + d->hy;
		*x1 = *x0 + d->w;
		*y1 = *y0 + d->h;
	}
}

int LP_WinBoxDirty(int *x, int *y, int *w, int *h)
{
	int bx0 = 0x7FFF, by0 = 0x7FFF, bx1 = -0x7FFF, by1 = -0x7FFF;
	unsigned i;

	if (wb.nreq == wb.last_n && memcmp(wb.req, wb.last_req, wb.nreq * sizeof(req_t)) == 0)
		return 0;
	// Only what changed: a request this frame that the board image does
	// not hold, or one it holds that is gone, adds its box -- the hover
	// bar's move between two rows is two small boxes. The whole menu's
	// extent each time made every row change with two or three columns
	// open recompose most of the screen (the pointer stuttered: a console
	// report, 2026-11-16). Matched by content, so a request appearing or
	// going does not shift the rest.
	for (i = 0; i < wb.nreq + wb.last_n; ++i) {
		const req_t *r = i < wb.nreq ? &wb.req[i] : &wb.last_req[i - wb.nreq];
		const req_t *other = i < wb.nreq ? wb.last_req : wb.req;
		unsigned n = i < wb.nreq ? wb.last_n : wb.nreq, j;
		int x0, y0, x1, y1;

		for (j = 0; j < n; ++j)
			if (memcmp(r, &other[j], sizeof(req_t)) == 0)
				break;
		if (j < n)
			continue;                   // in both: unchanged
		ReqBox(r, &x0, &y0, &x1, &y1);
		if (x0 < bx0) bx0 = x0;
		if (y0 < by0) by0 = y0;
		if (x1 > bx1) bx1 = x1;
		if (y1 > by1) by1 = y1;
	}
	memcpy(wb.last_req, wb.req, wb.nreq * sizeof(req_t));
	wb.last_n = wb.nreq;
	if (wb.nreq) {
		int x0 = 0x7FFF, y0 = 0x7FFF, x1 = -0x7FFF, y1 = -0x7FFF;

		for (i = 0; i < wb.nreq; ++i) {
			int a, b, c, d;

			ReqBox(&wb.req[i], &a, &b, &c, &d);
			if (a < x0) x0 = a;
			if (b < y0) y0 = b;
			if (c > x1) x1 = c;
			if (d > y1) y1 = d;
		}
		wb.last_x0 = (int16_t) x0;
		wb.last_y0 = (int16_t) y0;
		wb.last_x1 = (int16_t) x1;
		wb.last_y1 = (int16_t) y1;
	}
	if (bx1 <= bx0 || by1 <= by0)
		return 0;
	*x = bx0 + LP_WINBOX_DX - wb.crop_x;
	*y = by0;
	*w = bx1 - bx0;
	*h = by1 - by0;
	return 1;
}

void LP_WinBoxCompose(uint8_t *image, int clip_x0, int clip_y0, int clip_x1, int clip_y1)
{
	static const uint8_t order[3] = { 4, 3, 1 };
	int b;

	img = image;
	cx0 = clip_x0;
	cy0 = clip_y0;
	cx1 = clip_x1;
	cy1 = clip_y1;
	for (b = 0; b < 3; ++b) {
		int i;

		for (i = (int) wb.nreq - 1; i >= 0; --i) {
			const req_t *r = &wb.req[i];

			if (r->bucket != order[b])
				continue;
			switch (r->type) {
			case RQ_SPR32:
				ImgSpr32(&sh_gorg32_def[r->def], r->x, r->y);
				break;
			case RQ_SPR16:
				ImgSpr16(&sh_gorg16_def[r->def], r->x, r->y, BankLut(r->bank));
				break;
			case RQ_BAR:
				ImgBar(r->x, r->y, r->w, r->h);
				break;
			default:
				ImgRect(r->x, r->y, r->w, r->h, r->colour);
				break;
			}
		}
	}
}
