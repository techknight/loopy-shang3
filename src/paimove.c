// Shanghai: Triple Threat for the Casio Loopy
// Copyright (C) 2026 Derek Quenneville
// SPDX-License-Identifier: GPL-2.0-or-later
//
// PaiMove (0x06039A00): see paimove.h. The body per frame (0x06039A1A):
//
//   if counter == duration: done = 1 else counter += 1
//   k = sin((counter << 22) / duration)                  ; 16.16, 0 .. 1.0
//   for each entry: pos = (from << 16) + (to - from) * k + 0x8000
//   key = -(layerterm + x + y)  (Great Wall: x + y - layerterm - 1024),
//         layerterm = ((z & 0xFFFC0000) >> 8): the layer (z / 4) * 1024
//   sort ascending (sub_06039D2C), submit in that order: the first ends
//   on top, so the sort puts the front-most first.
//   draw at (x - z, y - z) (Great Wall: (x + z, y + z)) the face's sprite
//   (0x0606893C[style][face].def + 0xB8) with its hot spot, then the two
//   full edge pieces (0xAF / 0xA6; 0xB5 / 0xAC for faces 0x91, 0x92;
//   0xB2 / 0xA9 for 0x93; Great Wall's sheet B: 0x9A / 0x98, walls
//   0x9B / 0x99).
//

#include "paimove.h"
#include "cursor.h"     // sh_trig_sin

void sh_flight_start(sh_flight_t *f, int frames)
{
	unsigned i;

	for (i = 0; i < f->n; ++i) {
		f->t[i].x = (int32_t) f->t[i].x0 << 16;
		f->t[i].y = (int32_t) f->t[i].y0 << 16;
		f->t[i].z = (int32_t) f->t[i].z0 << 16;
	}
	f->duration = (int16_t) frames;
	f->counter = 0;
	f->done = 0;
	f->active = 1;
}

void sh_flight_retarget(sh_flight_t *f, int frames)
{
	unsigned i;

	if (!f->active) {
		sh_flight_start(f, frames);
		return;
	}
	for (i = 0; i < f->n; ++i) {
		f->t[i].x0 = (int16_t) (f->t[i].x >> 16);
		f->t[i].y0 = (int16_t) (f->t[i].y >> 16);
		f->t[i].z0 = (int16_t) (f->t[i].z >> 16);
	}
	f->duration = (int16_t) frames;
	f->counter = 0;
	f->done = 0;
}

void sh_flight_kill(sh_flight_t *f)
{
	f->active = 0;
	f->done = 0;
	f->n = 0;
}

void sh_flight_frame(sh_flight_t *f)
{
	int32_t k;
	unsigned i;

	if (!f->active)
		return;
	if (f->counter == f->duration)
		f->done = 1;
	else
		f->counter++;
	// (counter << 22) / duration: the SH-2's signed divide; a quarter turn
	// of the trig table at 1.0
	k = sh_trig_sin((uint32_t) (((int32_t) f->counter << 22) / (f->duration ? f->duration : 1)));
	for (i = 0; i < f->n; ++i) {
		sh_flight_tile_t *t = &f->t[i];

		t->x = ((int32_t) t->x0 << 16) + (t->x1 - t->x0) * k + 0x8000;
		t->y = ((int32_t) t->y0 << 16) + (t->y1 - t->y0) * k + 0x8000;
		t->z = ((int32_t) t->z0 << 16) + (t->z1 - t->z0) * k + 0x8000;
	}
}

static int32_t Key(const sh_flight_tile_t *t, int mode)
{
	int32_t term = (int32_t) ((uint32_t) (t->z & (int32_t) 0xFFFC0000) >> 8);
	int32_t x = t->x >> 16, y = t->y >> 16;

	if (mode == 1)
		return x + y - term - 1024;
	return -(term + x + y);
}

unsigned sh_flight_order(const sh_flight_t *f, int mode, uint8_t order[SH_FLIGHT_MAX])
{
	int32_t key[SH_FLIGHT_MAX];
	unsigned i, n = f->n;

	// ascending key = the original's submit order (front first); the
	// painter wants the back first, so the list is built descending
	for (i = 0; i < n; ++i) {
		int32_t k = Key(&f->t[i], mode);
		unsigned j = i;

		while (j > 0 && key[j - 1] < k) {
			key[j] = key[j - 1];
			order[j] = order[j - 1];
			--j;
		}
		key[j] = k;
		order[j] = (uint8_t) i;
	}
	return n;
}

void sh_flight_point(const sh_flight_t *f, unsigned i, int mode, int *x, int *y)
{
	const sh_flight_tile_t *t = &f->t[i];
	int32_t z = t->z >> 16;

	if (mode == 1) {
		*x = (t->x >> 16) + z;
		*y = (t->y >> 16) + z;
	} else {
		*x = (t->x >> 16) - z;
		*y = (t->y >> 16) - z;
	}
}
