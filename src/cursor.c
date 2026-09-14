// Shanghai: Triple Threat for the Casio Loopy
// Copyright (C) 2026 Derek Quenneville
// SPDX-License-Identifier: GPL-2.0-or-later
//
// PlCur (0x0604F308), transcribed from the listing.
// Player 1 only. Addresses in the comments are the original's.
//

#include "cursor.h"

#define FIX(v) ((int32_t) (v) * 65536)

// sub_0604FB08: idle init.
static void IdleInit(sh_cursor_t *c)
{
	c->state = 1;
	c->counter = 0;
	c->in.pick = -1;
	// The hotspot (0x0604FB70): the box's offset from the position.
	// To read from the drawer; 0 until then.
	c->hot_x = 0;
	c->hot_y = 0;
}

// sub_0604FA56: the off-screen start, state 0.
static void Start(sh_cursor_t *c)
{
	if (c->port_ok) {
		c->x = FIX(-0x30);
		c->y = FIX(0xB0);
	} else {
		c->x = FIX(0x160);
		c->y = FIX(0x6C);
	}
	c->clamp = 0;
	c->bounded = 0;
	c->state = 0;
}

// cmd 3's body (and cmd 0/7/8): set up a slide from the current position.
static void SlideTo(sh_cursor_t *c, int x, int y)
{
	int cx = c->x >> 16, cy = c->y >> 16;
	int adx, ady;

	c->tx = FIX(x);
	c->ty = FIX(y);
	c->sx = (int16_t) cx;
	c->sy = (int16_t) cy;
	c->ddx = (int16_t) (x - cx);
	c->ddy = (int16_t) (y - cy);
	c->steps = (int16_t) (c->duration < 0 ? -c->duration : c->duration);
	c->remaining = c->steps;
	adx = c->ddx < 0 ? -c->ddx : c->ddx;
	ady = c->ddy < 0 ? -c->ddy : c->ddy;
	c->major_x = (uint8_t) (ady <= adx);
	c->ease_in = (uint8_t) (c->duration >= 0);
	c->in.sliding = 1;
}

void sh_cursor_init(sh_cursor_t *c, int style, int port_ok)
{
	unsigned i;
	uint8_t *p = (uint8_t *) c;

	for (i = 0; i < sizeof *c; ++i)
		p[i] = 0;
	c->style = (uint8_t) style;
	c->port_ok = (uint8_t) port_ok;
	c->scr_x0 = 0;
	c->scr_x1 = 319;
	// sub_0604F0A8: input struct fields.
	c->in.pick = 0;
	c->in.active = 1;
	c->in.picking = 0;
	c->in.enabled = 0;
	c->in.sliding = 0;
	IdleInit(c);
	Start(c);
	// sub_0604FFEC(2, 6, -22) and (2, 4, 0).
	c->duration = -22;
	c->in.enabled = 0;
}

// The easing step (0x0604F37A..0x0604F444).
static void SlideStep(sh_cursor_t *c)
{
	int32_t f;          // 0..0x10000
	uint32_t a;
	int major, minor;

	c->remaining -= 1;
	// 90 degrees is 0x400000 of a 0x1000000 turn.
	a = (uint32_t) ((0x400000 * (int32_t) c->remaining) / c->steps);
	if (c->ease_in == 0)
		f = sh_trig_cos(a);                 // fast start
	else
		f = 0x10000 - sh_trig_sin(a);       // slow start
	// The major axis eases, the minor moves linearly.
	{
		int32_t mx = c->sx * 0x10000 + (int32_t) c->ddx * f;
		int32_t my = c->sy * 0x10000 + (int32_t) c->ddy * f;
		int32_t lx = FIX(c->sx) + FIX((int32_t) c->ddx * (c->steps - c->remaining) / c->steps);
		int32_t ly = FIX(c->sy) + FIX((int32_t) c->ddy * (c->steps - c->remaining) / c->steps);

		if (c->major_x) {
			c->x = mx;
			c->y = ly;
		} else {
			c->x = lx;
			c->y = my;
		}
	}
	(void) major;
	(void) minor;
	if (c->x == c->tx && c->y == c->ty) {
		int tx = c->tx >> 16, ty = c->ty >> 16;

		c->in.sliding = 0;
		if (tx >= 0 && tx <= 320 && ty >= 0 && ty <= 240)
			c->clamp = 1;
	}
}

// The velocity (0x0604F51C..0x0604F5E0).
static void Velocity(sh_cursor_t *c, const sh_cursor_in_t *in)
{
	if (c->in.device == 0) {
		int step = 2;
		int dx = 0, dy = 0;

		if (in->r >= 0 && in->l >= 0)
			step = 6;
		else if (in->l >= 0)
			step = 4;
		else if (in->r >= 0)
			step = 3;
		if (in->right >= 0)
			dx += step;
		if (in->left >= 0)
			dx -= step;
		if (in->down >= 0)
			dy += step;
		if (in->up >= 0)
			dy -= step;
		c->in.dx = FIX(dx);
		c->in.dy = FIX(dy);
	} else {
		c->in.dx = FIX(in->mouse_dx / 3);
		c->in.dy = FIX(in->mouse_dy / 3);
	}
}

// The state handlers (jump table 0x06068E90).
static void StateSlidingIn(sh_cursor_t *c)
{
	if (c->x == c->tx && c->y == c->ty) {
		IdleInit(c);
		sh_cursor_enable(c, 1);
	}
}

static void ClickStart(sh_cursor_t *c)
{
	// 0x0604FC38
	if (c->in.active == 0)
		return;
	c->state = 2;
	c->counter = 0;
	c->in.pick = -1;
	c->frame = (uint16_t) (c->style == 0 ? 7 : c->style == 1 ? 1 : 4);
}

static void StateIdle(sh_cursor_t *c, const sh_cursor_in_t *in, uint32_t game_frame)
{
	if (c->style == 0) {
		if ((game_frame & 7) == 0)
			c->frame = (uint16_t) ((c->frame + 1) % 7);
	} else if (c->style == 2) {
		if (game_frame % 6 == 0)
			c->frame = (uint16_t) ((c->frame + 1) & 3);
	}
	if (c->in.picking && in->pick == 0)
		ClickStart(c);
}

static void StateClick(sh_cursor_t *c)
{
	// 0x0604FC8E
	if (c->style == 0) {
		if (c->counter < 2) {
			c->frame = 7;
		} else {
			c->frame = 8;
			c->in.pick += 1;
		}
		if (c->counter < 8)
			c->counter += 1;
	} else if (c->style == 1) {
		c->frame = (uint16_t) ((c->frame + 1) % 10);
		if (c->counter >= 9)
			c->in.pick += 1;
		c->counter += 1;
	} else {
		c->frame = (uint16_t) (c->counter == 0 ? 5 : 6);
		if (c->counter >= 4)
			c->in.pick += 1;
		c->counter += 1;
	}
	if (c->in.pick >= 0 && c->in.picking == 0) {
		if (c->in.active == 0)
			return;
		c->in.pick = -1;
		c->state = 3;
		c->counter = 0;
		c->frame = (uint16_t) (c->style == 0 ? 9 : c->style == 2 ? 7 : c->frame);
	}
}

static void StateRelease(sh_cursor_t *c, const sh_cursor_in_t *in)
{
	// 0x0604FE16
	if (c->in.picking && in->pick == 0) {
		ClickStart(c);
		return;
	}
	if (c->style == 0) {
		if (c->counter >= 2)
			c->frame = 10;
		if (++c->counter >= 8)
			IdleInit(c);
	} else if (c->style == 1) {
		IdleInit(c);
	} else {
		if (++c->counter >= 1)
			IdleInit(c);
	}
}

void sh_cursor_frame(sh_cursor_t *c, const sh_cursor_in_t *in, uint32_t game_frame)
{
	// 1. the state handler
	switch (c->state) {
	case 0: StateSlidingIn(c); break;
	case 1: StateIdle(c, in, game_frame); break;
	case 2: StateClick(c); break;
	default: StateRelease(c, in); break;
	}
	// 2. re-init request
	if (c->reinit) {
		c->reinit = 0;
		IdleInit(c);
	}
	// 3./4. slide, or the velocity
	if (c->in.sliding) {
		SlideStep(c);
	} else if (c->state != 0 && c->in.enabled) {
		if (c->in.active)
			Velocity(c, in);
		if (c->in.picking == 0) {
			c->x += c->in.dx;
			c->y += c->in.dy;
		}
	}
	// 5. bounds
	if (c->bounded) {
		int px = c->x >> 16, py = c->y >> 16;

		if (px < c->bx0) c->x = FIX(c->bx0);
		if (px > c->bx1) c->x = FIX(c->bx1);
		if (py < c->by0) c->y = FIX(c->by0);
		if (py > c->by1) c->y = FIX(c->by1);
	}
	// 6. the draw's clamp (0x0604F780..0x0604F7F4, with +0x51): the box
	// (x + hot .. x + w, y + hot .. y + h) kept within columns 0..319 and
	// rows 0x18..0xF3 -- the position itself moves; then publish it.
	if (c->clamp) {
		int px = c->x >> 16, py = c->y >> 16;

		if (px + SH_CURSOR_HOT < c->scr_x0)
			c->x = FIX(c->scr_x0 - SH_CURSOR_HOT);
		if ((c->x >> 16) + SH_CURSOR_BOX_W > c->scr_x1)
			c->x = FIX(c->scr_x1 - SH_CURSOR_BOX_W);
		if (py + SH_CURSOR_HOT < 0x18)
			c->y = FIX(0x18 - SH_CURSOR_HOT);
		if ((c->y >> 16) + SH_CURSOR_BOX_H > 0xF3)
			c->y = FIX(0xF3 - SH_CURSOR_BOX_H);
	}
	c->in.x = c->x;
	c->in.y = c->y;
}

void sh_cursor_screen(sh_cursor_t *c, int x0, int x1)
{
	c->scr_x0 = (int16_t) x0;
	c->scr_x1 = (int16_t) x1;
}

void sh_cursor_slide_home(sh_cursor_t *c)
{
	if (!c->port_ok)
		return;
	SlideTo(c, 0x78, 0x6C);
}

void sh_cursor_teleport(sh_cursor_t *c, int x, int y)
{
	// cmd 1 (0x060501B2..0x060501F8): +0x24/+0x28 = x, y, then the pair
	// copied into the input struct at once (sub_06052444, 8 bytes), so
	// the mode task reads the new place the same frame
	c->x = FIX(x);
	c->y = FIX(y);
	c->in.x = c->x;
	c->in.y = c->y;
}

void sh_cursor_slide_to(sh_cursor_t *c, int x, int y)
{
	SlideTo(c, x, y);
}

void sh_cursor_enable(sh_cursor_t *c, int flag)
{
	c->in.enabled = (uint8_t) flag;
}

void sh_cursor_style(sh_cursor_t *c, int style)
{
	// cmd 5: the style, and the idle re-init on the next frame. A cursor
	// still sliding in (state 0) keeps its state: its slide's end runs the
	// idle init itself and enables the input (0x0604FAE8); a re-init here
	// would leave it idle with the input never enabled.
	c->style = (uint8_t) style;
	if (c->state != 0)
		c->reinit = 1;
}

void sh_cursor_duration(sh_cursor_t *c, int n)
{
	c->duration = (int16_t) n;
}

void sh_cursor_slide_off(sh_cursor_t *c)
{
	SlideTo(c, -0x30, 0xB0);
	c->clamp = 0;
	c->in.enabled = 0;
}

void sh_cursor_slide_lower(sh_cursor_t *c)
{
	if (c->port_ok)
		SlideTo(c, 0x78, 0x82);
}

void sh_cursor_bounded(sh_cursor_t *c, int flag)
{
	c->bounded = (uint8_t) flag;
}

void sh_cursor_bounds(sh_cursor_t *c, int x0, int y0, int x1, int y1)
{
	c->bx0 = (int16_t) x0;
	c->by0 = (int16_t) y0;
	c->bx1 = (int16_t) x1;
	c->by1 = (int16_t) y1;
}
