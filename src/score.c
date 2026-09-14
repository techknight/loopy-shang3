// Shanghai: Triple Threat for the Casio Loopy
// Copyright (C) 2026 Derek Quenneville
// SPDX-License-Identifier: GPL-2.0-or-later
//
// Score / TopScore, transcribed from the listing.
//

#include "score.h"

void sh_score_init(sh_score_t *s)
{
	s->value = 0;
	s->shown = -1;
	s->redraw = 1;
	s->dirty = 0;
}

int32_t sh_score_op(sh_score_t *s, int op, int32_t v)
{
	switch (op) {
	case 1:
		s->value = v;
		break;
	case 2:
		s->value += v;
		if (s->value < 0)
			s->value = 0;
		break;
	case 3:
		s->redraw = 1;
		break;
	default:
		break;
	}
	return s->value;
}

void sh_score_frame(sh_score_t *s)
{
	s->dirty = 0;
	if (s->shown != s->value)
		s->redraw = 1;
	if (!s->redraw)
		return;
	s->shown = s->value;
	s->redraw = 0;
	s->dirty = 1;
}

void sh_topscore_init(sh_topscore_t *t, int32_t initial)
{
	t->value = initial;
	t->shown = -1;
	t->dirty = 0;
}

int32_t sh_topscore_op(sh_topscore_t *t, int op, int32_t v)
{
	if (op == 1)
		t->value = v;
	return t->value;
}

void sh_topscore_frame(sh_topscore_t *t, const sh_score_t *p1)
{
	t->dirty = 0;
	if (p1 && p1->value >= t->value)
		t->value = p1->value;
	if (t->value == t->shown)
		return;
	t->shown = t->value;
	t->dirty = 1;
}

// sub_06028886(digits, value, buf): space-padded, powers of ten from
// 0x060728F0; a value past six digits overruns in the original (never
// reached) and is clamped here.
void sh_format6(int32_t v, char buf[7])
{
	int i;

	if (v < 0)
		v = 0;
	if (v > 999999)
		v = 999999;
	for (i = 5; i >= 0; --i) {
		buf[i] = (char) ('0' + v % 10);
		v /= 10;
		if (v == 0) {
			while (--i >= 0)
				buf[i] = ' ';
			break;
		}
	}
	buf[6] = 0;
}
