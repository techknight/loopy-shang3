// Shanghai: Triple Threat for the Casio Loopy
// Copyright (C) 2026 Derek Quenneville
// SPDX-License-Identifier: GPL-2.0-or-later
//
// The Timer task, transcribed from the listing.
//

#include "timer.h"

void sh_timer_init(sh_timer_t *t, unsigned option)
{
	t->option = (uint8_t) option;
	t->max = (int16_t) ((option + 1) * 3600);
	t->rem = 0;
	t->disp = 0;
	t->step = (int16_t) (t->max / 80);
	t->rate = 1;
	t->barw = 144;
	t->running = 0;
	t->tone = 0;
	t->frozen = 0;
	t->bar_w = -1;
	t->bar_on = 0;
	t->beep = -1;
}

int sh_timer_op(sh_timer_t *t, int op, int v)
{
	switch (op) {
	case 1:
		t->rate = (uint16_t) v;
		break;
	case 2:
		t->rem = t->max;       // disp is left alone: the bar sweeps up
		break;
	case 3:
		t->rem = (int16_t) (t->rem + v);
		if (t->rem > t->max)
			t->rem = t->max;
		break;
	case 4:
		t->running = 1;
		break;
	case 5:
		t->running = 0;
		break;
	default:
		break;
	}
	return t->rem;
}

void sh_timer_frame(sh_timer_t *t, uint32_t game_frame)
{
	t->bar_w = -1;
	t->bar_on = 0;
	t->beep = -1;
	if (t->frozen)
		return;
	if (t->rem > t->disp) {
		t->disp = (int16_t) (t->disp + t->step);
		if (t->disp > t->rem)
			t->disp = t->rem;
	} else if (t->running && t->option != 5) {
		t->rem = (int16_t) (t->rem - (int16_t) t->rate);
		if (t->rem < 0)
			t->rem = 0;
		t->disp = t->rem;
	}
	if (t->disp <= 0)
		return;
	t->bar_w = (int16_t) (((int32_t) t->barw * t->disp - 1) / t->max);
	t->bar_on = (uint8_t) (t->rem >= 900 || (game_frame & 4));
	if (!t->running || t->rem > 900)
		return;
	t->tone = (int16_t) (t->tone - (int16_t) t->rate);
	if (t->tone > 0)
		return;
	t->tone = (int16_t) (100 - (900 - t->rem) / 17);
	t->beep = (int16_t) ((900 - t->rem) * 3);
}
