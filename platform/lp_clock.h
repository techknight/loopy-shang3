//
// Copyright(C) 2026 Derek Quenneville
//
// You can redistribute and/or modify this program under the terms of the
// GNU General Public License version 2 as published by the Free Software
// Foundation, or any later version. This program is distributed WITHOUT
// ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or
// FITNESS FOR A PARTICULAR PURPOSE.
//
//
// Free-running millisecond clock for the Casio Loopy build (from
// loopy-sopwith, the same author's earlier port).
//

#ifndef __LP_CLOCK_H__
#define __LP_CLOCK_H__

#include <stdint.h>

// Start the hardware clock. Safe to call more than once.
void LP_ClockInit(void);

// Milliseconds since LP_ClockInit(). Counts real elapsed time whatever the
// CPU is doing, which is the whole point -- see lp_clock.c.
uint32_t LP_ClockMS(void);

// Raw compare-match ticks since LP_ClockInit(), in LP_CLOCK_TICK_MS units.
// LP_ClockMS() is this scaled; the unscaled count exists for the profiler,
// which accumulates deltas across many frames and only divides at the end.
uint32_t LP_ClockTicks(void);

// The same clock under the tick: ticks times the counts in a tick plus
// the live counter, in counts of F_CPU/8 (LP_CLOCK_FINE_HZ). For the
// profiler on the console only: LoopyMSE asserts on a 16-bit read of
// TCNT, and its 2 ms tick alone is aliased against the 16.67 ms field
// (docs/perf.md pass 28).
#define LP_CLOCK_FINE_HZ (F_CPU / 8)
uint32_t LP_ClockFine(void);

// Duration of one tick. Deliberately exposed rather than assumed: this is the
// resolution of every measurement taken through LP_ClockTicks().
#define LP_CLOCK_TICK_MS 2

// ITU4 compare-match handler. Referenced by the vector table in boot/.
void LP_ClockISR(void);

#endif
