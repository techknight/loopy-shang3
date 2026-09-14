// Shanghai: Triple Threat for the Casio Loopy
// Copyright (C) 2026 Derek Quenneville
// SPDX-License-Identifier: GPL-2.0-or-later
//
// The bonus game (BonusGame 0x0604D5DC): twelve cards in
// two rows, six kinds twice, turned two at a time; a match credits its
// kind's reward, a miss counts, three misses put the player out. One
// player here. The cards' states and the players'
// tallies live here; the platform draws them and reads the events.

#ifndef SH_BONUS_H
#define SH_BONUS_H

#include <stdint.h>
#include "rng.h"

#define SH_BONUS_CARDS 12

// A card (BonusPai, work 0x50).
typedef struct {
	uint8_t kind;          // +0x40[i] of the game: 0..5
	uint8_t state;         // +0x44: 0 face down, 1 matched (60 frames, then 3 gone), 2 turned back (60 frames, then 0)
	uint8_t claimed;       // +0x4A: 0, or player + 1 while face up
	uint8_t hover;         // +0x4C: the pick landed on it this frame (the cursor's picking flag)
	int16_t counter;       // +0x48
} sh_bonus_card_t;

// A player's tally (the game's +0x50.. / +0x64..).
typedef struct {
	int8_t slot[2];        // the cards claimed, -1 none
	uint16_t help, undo, points;   // +0x08 / +0x0A / +0x0C: the rewards
	uint16_t misses;       // +0x0E
	uint8_t out;           // +0x10: three misses
} sh_bonus_player_t;

enum {
	SH_BONUS_EV_NONE = 0,
	SH_BONUS_EV_SE,        // arg = the SE id
	SH_BONUS_EV_END        // arg = 0 all matched / a player out, 1 the timer ran out (message 2)
};

typedef struct {
	sh_bonus_card_t card[SH_BONUS_CARDS];
	sh_bonus_player_t player[2];
	uint8_t matched;       // +0x4C: cards matched
	uint8_t players;       // the active-pad bits 0x060A0D94
	uint8_t ended;         // +0x4E
	uint8_t events[8];     // pairs {type, arg}
	unsigned nevents;
} sh_bonus_t;

// The reward per kind, 0x06068DDC's definition order: 7 / 8 = BACK +1 / +2,
// 10 / 11 = HELP +1 / +2, 3 / 4 = 300 / 500 points.
extern const uint8_t sh_bonus_kind_reward[6];

// Registration (0x0604D400): the kinds dealt with the generator (six
// kinds twice, each card drawn `RNG * 12 >> 16` until an empty slot).
void sh_bonus_start(sh_bonus_t *b, sh_rng_t *rng, unsigned players);

// The card at (x, y) in screen pixels: (i % 6 + 1) * 45, 102 + (i / 6) * 54.
int sh_bonus_card_x(unsigned i);
int sh_bonus_card_y(unsigned i);

// A pick by `player` at cursor (cx, cy): the face-down card whose 32x40
// rectangle (its point less (12, 16), less 4 on the far sides) holds the
// cursor is claimed; 1 if one was.
int sh_bonus_pick(sh_bonus_t *b, unsigned player, int cx, int cy);

// The frame (0x0604D5DC): the resolves, the cards' counters, the end
// tests (`timer_zero` = sub_0603443A(0, 0) == 0).
void sh_bonus_frame(sh_bonus_t *b, int timer_zero);

// The totals (sub_0604E9B2): undo * 100 + help * 100 + points.
unsigned sh_bonus_total(const sh_bonus_player_t *p);

#endif
