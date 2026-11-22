// Shanghai: Triple Threat for the Casio Loopy
// Copyright (C) 2026 Derek Quenneville
// SPDX-License-Identifier: GPL-2.0-or-later
//
// Shared declarations internal to the Casio Loopy platform backend.
//

#ifndef __LP_PLATFORM_H__
#define __LP_PLATFORM_H__

// Pixel loops that run from work RAM. The BIOS
// leaves the cartridge area at two wait states (WCR3 = A800, A6LW = 01),
// so an opcode fetched from ROM costs three bus cycles to work RAM's
// one; the linker script carries .ramfunc inside .data and crt0 copies
// it up with the initialised data. Put it on the leaf loops only: a
// function that is mostly its own inner loop.
#define LP_RAMFUNC __attribute__((section(".ramfunc")))
// The same for a helper whose callers stay in ROM: without noinline the
// compiler folds it into them and the loop is back in the cartridge.
#define LP_RAMLEAF __attribute__((section(".ramfunc"), noinline))



// Called by whichever backend code actually waited on vblank, so that the
// timer's field counter keeps advancing. See lp_timer.c.

// Write a string to the debug serial port (no-op on real hardware with
// nothing attached). Used by the printf shims in lp_sys.c.
void LP_DebugPrint(const char *s);

// Sample the gamepad. Called from the timer interrupt so that presses are
// still seen while the main loop is busy drawing; see lp_video.c.
void LP_PadSample(void);

// Drive the MIDI transmitter. Called from the timer interrupt every 2ms,
// which is both the time base for the engine pulse train and the byte clock
// for SCI1; see lp_sound.c.
void LP_SoundTick(unsigned ticks);

// Boot-time checkpoint trace.
//
// The serial port is not a reliable early-boot channel (nothing may be
// listening, and emulators need not model the SCI at all). BM0's buffer
// control register is a harmless scratch register that emulators log on
// write, so writing marker values to it gives a trace that survives even a
// hard hang. Compiled out unless LP_TRACE_BOOT is defined (PROFILE=1,
// AUTOPILOT=1 and TRACE=1 builds).
//
// The register is not a scratch one: its bit 8 turns on BM0's colour
// buffer, and every pixel of colour 0xFF then shows the last colour on its
// line below the low byte's threshold. The markers carry bit 8 clear
// (loopy-pbob found 0x100 + n blacking out its profile build's art).
#ifdef LP_TRACE_BOOT
#include "loopy.h"
#define LP_TRACE(n) (VDP.BM_COL_LATCH[0] = (uint16_t) ((n) & 0xFF))
// Emit an arbitrary value on the same channel, bit 8 likewise clear.
#define LP_TRACE_RAW(v) (VDP.BM_COL_LATCH[0] = (uint16_t) ((v) & 0xFF))
#else
#define LP_TRACE(n) ((void) 0)
#define LP_TRACE_RAW(v) ((void) 0)
#endif

#endif
