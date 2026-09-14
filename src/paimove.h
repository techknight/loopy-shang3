// Shanghai: Triple Threat for the Casio Loopy
// Copyright (C) 2026 Derek Quenneville
// SPDX-License-Identifier: GPL-2.0-or-later
//
// PaiMove (task 0x06039A00, registration sub_06039928(list, frames)):
// a tile flight. Every entry glides from its
// start to its target over `duration` frames with the eased step
// sin((counter << 22) / duration) (sub_06010CA4: a quarter turn is
// 0x400000), and the platform draws the entries depth-sorted with the
// face's tile sprite and its two full edges. The free mode's shuffle and
// scatter use it (src/classic.c); the board itself is not drawn while a
// flight runs (+0x59 = 0).
//

#ifndef SH_PAIMOVE_H
#define SH_PAIMOVE_H

#include <stdint.h>

#define SH_FLIGHT_MAX 144

typedef struct {
	uint16_t face;             // +0: 0 ends the list
	int16_t x0, y0, z0;        // +2..+6: the start (the list's from)
	int16_t x1, y1, z1;        // +8..+0xC: the target (the list's to)
	int32_t x, y, z;           // +0x10..+0x18: the position, 16.16
} sh_flight_tile_t;

typedef struct {
	sh_flight_tile_t t[SH_FLIGHT_MAX];   // +0x40, 0x1C each
	uint16_t n;                // +0x14F8
	int16_t duration;          // +0x14F4
	int16_t counter;           // +0x14F6
	uint8_t done;              // +0x14FA
	uint8_t active;            // the record exists (the mode's +0x44)
} sh_flight_t;

// sub_06039928 after the list is filled: n entries with face, from and
// to set; the positions start at from.
void sh_flight_start(sh_flight_t *f, int frames);

// sub_060398AA on a running flight: every entry's from becomes its
// current position (the integer part), the targets are the ones set,
// the counter restarts.
void sh_flight_retarget(sh_flight_t *f, int frames);

// sub_06039E74(2): the record killed.
void sh_flight_kill(sh_flight_t *f);

// One run of the task body: done when the counter has reached the
// duration, else the counter steps and every position follows.
void sh_flight_frame(sh_flight_t *f);

// The draw order (sub_06039D2C's sort), back to front for a painter:
// the original submits front first and its list is LIFO. `mode` 1 =
// Great Wall (its key runs the other way). Returns the count.
unsigned sh_flight_order(const sh_flight_t *f, int mode, uint8_t order[SH_FLIGHT_MAX]);

// The draw point of an entry: (x - z, y - z) (Great Wall: (x + z, y + z)),
// the integer parts.
void sh_flight_point(const sh_flight_t *f, unsigned i, int mode, int *x, int *y);

#endif
