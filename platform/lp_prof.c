// Shanghai: Triple Threat for the Casio Loopy
// Copyright (C) 2026 Derek Quenneville
// SPDX-License-Identifier: GPL-2.0-or-later
//
// PROFILE=1: the frame-time log. Every presented frame is timed by phase
// (lp_prof.h) between one return from bios_vsync() and the next, and filed
// into the cartridge's SRAM after the game's record, so a console session
// is simply played, the save dumped and read with tools/shprof.py. Four
// tables, all kept current as the game runs (a power-off loses at most
// the window in progress):
//
//   buckets  per scene and per kind of frame (what it was doing, by the
//            priority in Kind()): frames, the phases summed, the worst
//            frame, and how many frames needed one, two or three+ fields
//   loads    per scene: the first frame of each entry, the scene's set-up
//            (decompression, palette, backdrop), kept out of the rest
//   worst    the sixteen costliest frames since boot, phase by phase
//   ring     every window of 64 frames (closed early at a scene change),
//            the newest overwriting the oldest
//
// Cleared at every boot. The tables live in SRAM, not work RAM, which is
// all but full: a frame reads and rewrites its one bucket in place.
//
// The clock: PROFFINE=1 (the default with PROFILE=1) reads ITU1's counter
// under the 2 ms tick, 0.5 us steps; LoopyMSE asserts on that read, so an
// emulator run needs PROFFINE=0 (2 ms ticks, aliased against the field).
// On the console bios_vsync() blocks interrupts for stretches and merges
// ticks (lp_video.c), so WAIT may read low; the other phases are timed
// with interrupts on. A frame's cost is every phase but WAIT, and the
// fields it needed are 1 + cost / field.
//

#include "loopy.h"

#include "lp_prof.h"

#ifdef LP_PROFILE

#include "lp_clock.h"
#include "lp_game.h"
#include "lp_pad.h"
#include "lp_save.h"

#ifdef LP_PROF_FINE
#define NOW() LP_ClockFine()
#define CLOCK_HZ LP_CLOCK_FINE_HZ
#else
#define NOW() LP_ClockTicks()
#define CLOCK_HZ (1000u / LP_CLOCK_TICK_MS)
#endif
// Counts to tenths of a millisecond and to 10 us units.
#if CLOCK_HZ >= 100000u
#define TENTHS(c) ((uint32_t) (c) / (CLOCK_HZ / 10000u))
#define CENTI(c) ((uint32_t) (c) / (CLOCK_HZ / 100000u))
#else
#define TENTHS(c) ((uint32_t) (c) * (10000u / CLOCK_HZ))
#define CENTI(c) ((uint32_t) (c) * (100000u / CLOCK_HZ))
#endif
// One NTSC field, 16.683 ms, in 10 us units.
#define FIELD_CENTI 1668u

#define MAGIC 0x53485046u    // "SHPF"
#define VERSION 2      // 2: the windows count mouse and input frames
#define NKIND 12
#define NWORST 16
#define WINDOW 64

#define SRAM ((volatile uint8_t *) 0x02000000)
// The linker's last SRAM byte (tools/loopy.ld), by its own name: C names
// take a leading underscore on this target.
extern char sram_last[] __asm__("__clheader_sramlast");

typedef struct {
	uint32_t magic;
	uint16_t version, hdr_size;
	uint16_t fine, nphase;           // the clock (1 = ITU1's counter), phases
	uint16_t nscene, nkind;
	uint16_t bucket_off, bucket_size;   // offsets from the header's start
	uint16_t worst_off, nworst;
	uint16_t worst_size, load_off;
	uint16_t load_size, ring_off;
	uint16_t ring_cap, rec_size;
	uint32_t windows;                // windows written since boot
	uint32_t frames;                 // frames filed since boot
	uint32_t uptime_ms;              // at the last write
	uint32_t sram_size;
	uint8_t pad[12];
} hdr_t;

typedef struct {
	uint32_t frames;
	uint32_t ph[LP_PH_N];            // summed, 10 us units
	uint32_t fields[3];              // frames needing 1, 2, 3+ fields
	uint16_t max;                    // the worst frame's cost, tenths of a ms
	uint16_t pad;
} bucket_t;

typedef struct {
	uint32_t count;
	uint32_t sum;                    // tenths of a ms
	uint16_t max;
	uint16_t pad;
} load_t;

typedef struct {
	uint16_t ph[LP_PH_N];            // tenths of a ms
	uint32_t frame;                  // its number since boot
	uint16_t flags;                  // LP_PF_*
	uint8_t scene, kind, mode, stage;
	uint16_t cost;                   // tenths of a ms
} worst_t;

typedef struct {
	uint16_t ph[LP_PH_N];            // the mean frame, tenths of a ms
	uint16_t max;                    // the worst frame's cost, tenths
	uint16_t period;                 // the mean frame with the wait, tenths
	uint8_t scene, mode, stage, frames;
	uint8_t over1, over2;            // frames needing 2+ / 3+ fields
	uint8_t steps;                   // logic frames run (more than frames: catching up)
	uint8_t mouse;                   // frames with an XN-110 present (version 2)
	uint8_t cnt[8];                  // frames that: moved, composed, had a message,
	                                 // a menu, a fade, a flight, the clear, skipped a draw
	uint8_t input;                   // frames with anything held or moved, pad or mouse
	uint8_t pad;
} rec_t;

typedef char hdr_size_ok[sizeof(hdr_t) == 64 ? 1 : -1];
typedef char bucket_size_ok[sizeof(bucket_t) == 20 + 4 * LP_PH_N ? 1 : -1];
typedef char load_size_ok[sizeof(load_t) == 12 ? 1 : -1];
typedef char worst_size_ok[sizeof(worst_t) == 12 + 2 * LP_PH_N ? 1 : -1];
typedef char rec_size_ok[sizeof(rec_t) == 22 + 2 * LP_PH_N ? 1 : -1];

#define BUCKET_OFF ((uint32_t) sizeof(hdr_t))
#define LOAD_OFF (BUCKET_OFF + LP_PS_N * NKIND * sizeof(bucket_t))
#define WORST_OFF (LOAD_OFF + LP_PS_N * sizeof(load_t))
#define RING_OFF (WORST_OFF + NWORST * sizeof(worst_t))

uint16_t lp_prof_flags;

static uint8_t on;                   // the SRAM holds the tables
static hdr_t hdr;
static uint32_t mark;
static uint32_t acc[LP_PH_N];        // this frame, clock counts
static uint8_t scene, loading;
static uint16_t worst_cost[NWORST];  // the list's costs, to find its least
// The window in progress.
static uint32_t w_ph[LP_PH_N];       // 10 us units
static uint32_t w_period;
static uint16_t w_max;
static uint8_t w_frames, w_over1, w_over2, w_steps, w_mouse, w_input;
static uint8_t w_cnt[8];

static void Put(uint32_t off, const void *src, unsigned n)
{
	const uint8_t *s = (const uint8_t *) src;
	volatile uint8_t *d = SRAM + LP_SAVE_OFF_PROF + off;

	while (n--)
		*d++ = *s++;
}

static void Get(uint32_t off, void *dst, unsigned n)
{
	uint8_t *d = (uint8_t *) dst;
	const volatile uint8_t *s = SRAM + LP_SAVE_OFF_PROF + off;

	while (n--)
		*d++ = *s++;
}

void LP_ProfInit(void)
{
	uint32_t size = (uint32_t) sram_last - 0x02000000u + 1u;
	uint32_t i;
	int32_t room = (int32_t) size - LP_SAVE_OFF_PROF - (int32_t) RING_OFF;

	mark = NOW();
	scene = LP_PS_BOOT;
	loading = 1;
	if (room < (int32_t) (16 * sizeof(rec_t)))
		return;                          // SRAMSIZE too small: no log (the Makefile gives 32K)
	for (i = 0; i < (uint32_t) size - LP_SAVE_OFF_PROF; ++i)
		SRAM[LP_SAVE_OFF_PROF + i] = 0;
	hdr.magic = MAGIC;
	hdr.version = VERSION;
	hdr.hdr_size = sizeof(hdr_t);
#ifdef LP_PROF_FINE
	hdr.fine = 1;
#endif
	hdr.nphase = LP_PH_N;
	hdr.nscene = LP_PS_N;
	hdr.nkind = NKIND;
	hdr.bucket_off = (uint16_t) BUCKET_OFF;
	hdr.bucket_size = sizeof(bucket_t);
	hdr.load_off = (uint16_t) LOAD_OFF;
	hdr.load_size = sizeof(load_t);
	hdr.worst_off = (uint16_t) WORST_OFF;
	hdr.nworst = NWORST;
	hdr.worst_size = sizeof(worst_t);
	hdr.ring_off = (uint16_t) RING_OFF;
	hdr.ring_cap = (uint16_t) ((uint32_t) room / sizeof(rec_t));
	hdr.rec_size = sizeof(rec_t);
	hdr.sram_size = size;
	Put(0, &hdr, sizeof hdr);
	on = 1;
}

static uint8_t sub_depth;
static uint32_t sub_t0, deduct;

void LP_ProfMark(unsigned phase)
{
	uint32_t now = NOW(), d = now - mark;

	if ((int32_t) d < 0)
		d = 0;                       // a clock read that went backwards: not a cost
	acc[phase] += d > deduct ? d - deduct : 0;
	deduct = 0;
	mark = now;
}

void LP_ProfSubBegin(void)
{
	if (sub_depth++ == 0)
		sub_t0 = NOW();
}

void LP_ProfSubEnd(unsigned phase)
{
	uint32_t d;

	if (--sub_depth != 0)
		return;
	d = NOW() - sub_t0;
	if ((int32_t) d < 0)
		d = 0;
	acc[phase] += d;
	deduct += d;
}

void LP_ProfStep(void)
{
	if (w_steps < 255)
		++w_steps;
}

static uint8_t Mode(void)
{
	return (uint8_t) ((lp_game.mode & 3) | (lp_game.free_mode ? 4 : 0) | (lp_game.demo ? 8 : 0));
}

static void WindowClose(void)
{
	rec_t r;
	unsigned i;
	uint32_t slot;

	if (!w_frames)
		return;
	for (i = 0; i < LP_PH_N; ++i)
		r.ph[i] = (uint16_t) (w_ph[i] / 10u / w_frames);
	r.max = w_max;
	r.period = (uint16_t) (w_period / 10u / w_frames);
	r.scene = scene;
	r.mode = Mode();
	r.stage = (uint8_t) lp_game.stage;
	r.frames = w_frames;
	r.over1 = w_over1;
	r.over2 = w_over2;
	r.steps = w_steps;
	r.mouse = w_mouse;
	r.input = w_input;
	r.pad = 0;
	for (i = 0; i < 8; ++i)
		r.cnt[i] = w_cnt[i];
	if (on) {
		slot = hdr.windows % hdr.ring_cap;
		Put(RING_OFF + slot * sizeof(rec_t), &r, sizeof r);
		++hdr.windows;
		hdr.uptime_ms = LP_ClockMS();
		Put(0, &hdr, sizeof hdr);
	}
	for (i = 0; i < LP_PH_N; ++i)
		w_ph[i] = 0;
	w_period = 0;
	w_max = 0;
	w_frames = w_over1 = w_over2 = w_steps = w_mouse = w_input = 0;
	for (i = 0; i < 8; ++i)
		w_cnt[i] = 0;
}

void LP_ProfScene(unsigned s)
{
	WindowClose();
	scene = (uint8_t) s;
	loading = 1;
}

// The frame's kind, for its bucket: the first that applies.
static unsigned Kind(unsigned f)
{
	static const uint16_t order[NKIND - 1] = {
		LP_PF_FLIGHT, LP_PF_CLEAR, LP_PF_BONUS, LP_PF_OVER, LP_PF_BUILDUP,
		LP_PF_MENU, LP_PF_MESSAGE, LP_PF_FADE, LP_PF_SCROLL, LP_PF_COMPOSE,
		LP_PF_MOVE,
	};
	unsigned k;

	for (k = 0; k < NKIND - 1; ++k)
		if (f & order[k])
			return NKIND - 1 - k;    // 11 flight ... 1 move
	return 0;                        // idle
}

void LP_ProfFrame(void)
{
	static const uint16_t counted[8] = {
		LP_PF_MOVE, LP_PF_COMPOSE, LP_PF_MESSAGE, LP_PF_MENU,
		LP_PF_FADE, LP_PF_FLIGHT, LP_PF_CLEAR, LP_PF_SKIP,
	};
	uint32_t centi[LP_PH_N], cost = 0, cost_c = 0, fields;
	uint16_t tenths[LP_PH_N], flags = lp_prof_flags;
	unsigned i, kind;

	LP_ProfMark(LP_PH_FLIP);
	for (i = 0; i < LP_PH_N; ++i) {
		uint32_t t = TENTHS(acc[i]);

		centi[i] = CENTI(acc[i]);
		tenths[i] = (uint16_t) (t > 0xFFFF ? 0xFFFF : t);
		if (i != LP_PH_WAIT) {
			cost += acc[i];
			cost_c += centi[i];
		}
		acc[i] = 0;
	}
	lp_prof_flags = 0;
	cost = TENTHS(cost);
	if (cost > 0xFFFF)
		cost = 0xFFFF;

	if (loading) {
		// The scene's set-up: its own table, out of the rest.
		load_t l;

		loading = 0;
		if (on) {
			Get(LOAD_OFF + scene * sizeof(load_t), &l, sizeof l);
			++l.count;
			l.sum += cost;
			if (cost > l.max)
				l.max = (uint16_t) cost;
			Put(LOAD_OFF + scene * sizeof(load_t), &l, sizeof l);
		}
		LP_ProfMark(LP_PH_PROF);
		return;
	}

	++hdr.frames;
	// The board scene's mode can change within it (the free mode's menu).
	if (scene >= LP_PS_CLASSIC && scene <= LP_PS_BEIJING && lp_game.mode <= 2)
		scene = (uint8_t) (LP_PS_CLASSIC + lp_game.mode);
	kind = Kind(flags);
	fields = 1 + cost_c / FIELD_CENTI;

	if (on) {
		bucket_t b;
		uint32_t off = BUCKET_OFF + (scene * NKIND + kind) * sizeof(bucket_t);
		unsigned least = 0;

		Get(off, &b, sizeof b);
		++b.frames;
		for (i = 0; i < LP_PH_N; ++i)
			b.ph[i] += centi[i];
		++b.fields[fields >= 3 ? 2 : fields - 1];
		if (cost > b.max)
			b.max = (uint16_t) cost;
		Put(off, &b, sizeof b);

		for (i = 1; i < NWORST; ++i)
			if (worst_cost[i] < worst_cost[least])
				least = i;
		if (cost > worst_cost[least]) {
			worst_t w;

			for (i = 0; i < LP_PH_N; ++i)
				w.ph[i] = tenths[i];
			w.frame = hdr.frames;
			w.flags = flags;
			w.scene = scene;
			w.kind = (uint8_t) kind;
			w.mode = Mode();
			w.stage = (uint8_t) lp_game.stage;
			w.cost = (uint16_t) cost;
			worst_cost[least] = (uint16_t) cost;
			Put(WORST_OFF + least * sizeof(worst_t), &w, sizeof w);
		}
	}

	for (i = 0; i < LP_PH_N; ++i)
		w_ph[i] += centi[i];
	w_period += cost_c + centi[LP_PH_WAIT];
	if (cost > w_max)
		w_max = (uint16_t) cost;
	if (fields >= 2)
		++w_over1;
	if (fields >= 3)
		++w_over2;
	for (i = 0; i < 8; ++i)
		if (flags & counted[i])
			++w_cnt[i];
	if (LP_PadMouse())
		++w_mouse;
	if (LP_PadActive())
		++w_input;
	if (++w_frames >= WINDOW)
		WindowClose();
	LP_ProfMark(LP_PH_PROF);
}

#endif
