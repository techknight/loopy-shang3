// Shanghai: Triple Threat for the Casio Loopy
// Copyright (C) 2026 Derek Quenneville
// SPDX-License-Identifier: GPL-2.0-or-later

#include <string.h>
#include "bonus.h"

const uint8_t sh_bonus_kind_reward[6] = { 7, 8, 10, 11, 3, 4 };

static void Event(sh_bonus_t *b, int type, int arg)
{
	if (b->nevents < 4) {
		b->events[b->nevents * 2] = (uint8_t) type;
		b->events[b->nevents * 2 + 1] = (uint8_t) arg;
		++b->nevents;
	}
}

void sh_bonus_start(sh_bonus_t *b, sh_rng_t *rng, unsigned players)
{
	unsigned j;
	int8_t slot[SH_BONUS_CARDS];

	memset(b, 0, sizeof *b);
	b->players = (uint8_t) players;
	for (j = 0; j < SH_BONUS_CARDS; ++j)
		slot[j] = -1;
	// 0x0604D49E: card j / 2 drawn into a free slot
	for (j = 0; j < SH_BONUS_CARDS; ++j) {
		for (;;) {
			unsigned i = (unsigned) (((sh_rng_next(rng) & 0xFFFF) * 12u) >> 16);

			if (slot[i] < 0) {
				slot[i] = (int8_t) (j / 2);
				break;
			}
		}
	}
	for (j = 0; j < SH_BONUS_CARDS; ++j)
		b->card[j].kind = (uint8_t) slot[j];
	b->player[0].slot[0] = b->player[0].slot[1] = -1;
	b->player[1].slot[0] = b->player[1].slot[1] = -1;
}

int sh_bonus_card_x(unsigned i)
{
	return (int) ((i % 6 + 1) * 45);
}

int sh_bonus_card_y(unsigned i)
{
	return (int) (102 + (i / 6) * 54);
}

int sh_bonus_pick(sh_bonus_t *b, unsigned player, int cx, int cy)
{
	sh_bonus_player_t *p = &b->player[player];
	unsigned i;

	if (b->ended || p->out || !(b->players & (1u << player)))
		return 0;
	for (i = 0; i < SH_BONUS_CARDS; ++i) {
		sh_bonus_card_t *c = &b->card[i];
		// 0x0604D892: the definition 6 (32x40, hot spot -12, -16): x0 =
		// x - 12 .. x0 + 32 - 4, y0 = y - 16 .. y0 + 40 - 4
		int x0 = sh_bonus_card_x(i) - 12, y0 = sh_bonus_card_y(i) - 16;

		if (c->claimed)
			continue;
		if (cx >= x0 && cx <= x0 + 32 - 4 && cy >= y0 && cy <= y0 + 40 - 4) {
			c->hover = 1;
			c->claimed = (uint8_t) (player + 1);
			if (p->slot[0] < 0)
				p->slot[0] = (int8_t) i;
			else
				p->slot[1] = (int8_t) i;
			Event(b, SH_BONUS_EV_SE, 0x13);
			return 1;
		}
	}
	return 0;
}

// sub_0604D6B0: a player's two claimed cards compared.
static void Resolve(sh_bonus_t *b, unsigned player)
{
	sh_bonus_player_t *p = &b->player[player];
	sh_bonus_card_t *a, *c;

	if (!(b->players & (1u << player)) || p->slot[0] < 0 || p->slot[1] < 0)
		return;
	a = &b->card[p->slot[0]];
	c = &b->card[p->slot[1]];
	if (a->kind == c->kind) {
		a->state = c->state = 1;
		a->counter = c->counter = 0;
		switch (sh_bonus_kind_reward[a->kind]) {
		case 7: p->undo += 1; break;
		case 8: p->undo += 2; break;
		case 10: p->help += 1; break;
		case 11: p->help += 2; break;
		case 3: p->points += 300; break;
		case 4: p->points += 500; break;
		default: break;
		}
		b->matched = (uint8_t) (b->matched + 2);
	} else {
		a->state = c->state = 2;
		a->counter = c->counter = 0;
		if (++p->misses == 3)
			p->out = 1;
	}
	p->slot[0] = p->slot[1] = -1;
}

void sh_bonus_frame(sh_bonus_t *b, int timer_zero)
{
	unsigned i;
	int all_out;

	b->nevents = 0;
	if (!b->ended) {
		Resolve(b, 0);
		Resolve(b, 1);
	}
	// the cards (BonusPai's states, 0x06068E68): 1 -> 3 after 60 frames
	// (gone), 2 -> 0 after 60 (face down again, unclaimed)
	for (i = 0; i < SH_BONUS_CARDS; ++i) {
		sh_bonus_card_t *c = &b->card[i];

		c->hover = 0;
		if (c->state == 1) {
			if (++c->counter == 0x3C)
				c->state = 3;
		} else if (c->state == 2) {
			if (++c->counter == 0x3C) {
				c->state = 0;
				c->counter = 0;
				c->claimed = 0;
			}
		}
	}
	// 0x0604D61E: all matched, or every active player out -> the end in 30
	// frames; the timer at 0 -> the end in 60 with message 2 (the cards'
	// tasks run on after the end: the counters above)
	if (b->ended)
		return;
	all_out = 1;
	if ((b->players & 1) && !b->player[0].out)
		all_out = 0;
	if ((b->players & 2) && !b->player[1].out)
		all_out = 0;
	if (b->matched == SH_BONUS_CARDS || all_out) {
		b->ended = 1;
		Event(b, SH_BONUS_EV_END, 0);
	} else if (timer_zero) {
		b->ended = 1;
		Event(b, SH_BONUS_EV_END, 1);
	}
}

unsigned sh_bonus_total(const sh_bonus_player_t *p)
{
	return (unsigned) p->undo * 100u + (unsigned) p->help * 100u + p->points;
}
