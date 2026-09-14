// Shanghai: Triple Threat for the Casio Loopy
// Copyright (C) 2026 Derek Quenneville
// SPDX-License-Identifier: GPL-2.0-or-later
//
// The Score and TopScore tasks (0x06035618 / 0x06035814, APIs
// sub_060356F8 / sub_060358A4) as hardware-free records.
// The values live here; the platform writes the NBG2
// text when `dirty` says the cells changed (there is no chase: the
// display jumps to the value the frame it changes).
//

#ifndef SH_SCORE_H
#define SH_SCORE_H

#include <stdint.h>

typedef struct {
	int32_t value;      // +0x10
	int32_t shown;      // +0x14: the value last written, -1 at registration
	uint8_t redraw;     // +0x18
	uint8_t dirty;      // the platform's cue: the cells changed this frame
} sh_score_t;

typedef struct {
	int32_t value;      // +0x10, from the mode's ranking table at registration
	int32_t shown;      // +0x14, -1 at registration
	uint8_t dirty;
} sh_topscore_t;

void sh_score_init(sh_score_t *s);
// sub_060356F8's ops: 0 get, 1 set, 2 add (clamped >= 0), 3 redraw.
int32_t sh_score_op(sh_score_t *s, int op, int32_t v);
void sh_score_frame(sh_score_t *s);

void sh_topscore_init(sh_topscore_t *t, int32_t initial);
// op 1 set; anything else get.
int32_t sh_topscore_op(sh_topscore_t *t, int op, int32_t v);
// The frame reads the player's score record directly (>= keeps up).
void sh_topscore_frame(sh_topscore_t *t, const sh_score_t *p1);

// sub_06028886(6, v, buf): six characters, space-padded.
void sh_format6(int32_t v, char buf[7]);

#endif
