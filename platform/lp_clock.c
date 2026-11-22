// Shanghai: Triple Threat for the Casio Loopy
// Copyright (C) 2026 Derek Quenneville
// SPDX-License-Identifier: GPL-2.0-or-later
//
// Free-running millisecond clock, from an SH7021 ITU channel.
//
// Why this exists: the obvious way to keep time on this machine is to count
// vblanks, and that is what this port did originally. It is wrong in a way
// that is easy to miss -- such a clock only advances when something calls
// bios_vsync(), so all the CPU time spent actually drawing a frame is
// invisible to it. The game paces its 10Hz tic against that clock, so every
// tic cost 100ms of waiting *plus* however long the frame took to render,
// and the game ran measurably slower than intended without anything looking
// wrong from the inside. Counting frames against a frame-derived clock always
// reports the expected number.
//
// A hardware counter does not care what the CPU is doing, so it measures the
// render time too.
//
// Channel choice: ITU0 belongs to the BIOS, which drives BGM playback from it
// (bios_isrAutoUpdateBgm sits on its compare-match vector, and sys_bgmRunning()
// tests its start bit), so it is off limits. Channel 1 is used instead.
//
// Channel 1 rather than one of 2-4 because of the interrupt controller: the
// ITU0 and ITU1 priorities share IPRC, while 2-4 live in IPRD. LoopyMSE only
// implements IPRC, so a higher channel cannot be set up under emulation at
// all. Channel 1 works on both.
//
// Why an interrupt rather than polling: at F_CPU/8 = 2MHz the 16-bit counter
// wraps every 32.768ms, and a single frame takes longer than that to draw, so
// a polling loop would sail straight past wraps and lose time -- reintroducing
// the original bug in a subtler form. The counter is instead cleared on
// compare match, and the handler counts those.
//

#include "loopy.h"

#include "lp_clock.h"
#include "lp_platform.h"

// Counter input is F_CPU/8, and the counter is cleared every TICK_COUNTS,
// giving an interrupt every TICK_MS.
//
// The tick is 2ms (inherited from loopy-sopwith, where the sound backend
// forced it down from 10ms). Here it serves two things: the pad and mouse are
// sampled from this interrupt (lp_input.c), and the sound driver is driven
// off it -- LP_SoundTick() hands it the elapsed 2ms instead of the driver
// keeping a clock of its own (lp_sound.c). The sequencer's step
// is the ROM driver's 4ms, so 2ms is the coarsest tick that keeps it exact.
//
// The tick is also the MIDI transmit clock. At 2ms it is comfortably longer
// than the 320us it takes SCI1 to shift a byte out, so the handler can emit
// one byte per tick without ever waiting on TDRE -- which matters because a
// TDRE poll cannot work under emulation (LoopyMSE's SCI reads return 0) and
// has no business inside an interrupt handler anyway.
//
// 500 interrupts a second is around 0.3% of the CPU. The gamepad is
// deliberately left at the 100Hz it was validated at -- see PAD_DIV.
#define CLOCK_HZ     (F_CPU / 8)
#define TICK_MS      LP_CLOCK_TICK_MS
#define TICK_COUNTS  (CLOCK_HZ / (1000 / TICK_MS))

#if TICK_COUNTS > 65535
#error "TICK_COUNTS does not fit in GRA1"
#endif

// Sample the pad on every fifth tick. 10 divides by 2 exactly, so this is the
// same 100Hz the title screen input fix in lp_video.c was tested against, and
// it keeps a VDP register read out of the fast path.
#define PAD_DIV      5

#define ITU1_START   0x02 // TSTR bit 1

#define TCR_CLEAR_ON_GRA 0x20 // CCLR = 01
#define TCR_CLOCK_DIV8   0x03 // CKS  = 11
#define TIER_IMIEA       0x01
#define TSR_IMFA         0x01

// Ticks that cannot be lost (loopy-maniac's finding, loopy-shamus's code):
// the compare flag is one bit, and while the BIOS holds interrupts off --
// the vblank wait above all -- two compare matches can merge into one
// handler run. Counting runs then loses time, and both the game's 60 Hz
// pacing and the music's tempo run slow by however much is lost, varying
// with what is on the screen.
//
// So on a console the handler reads the delta of a second, free-running
// counter (ITU2 at the same F_CPU/8: no compare, no clear, no interrupt of
// its own) and turns it into ticks; a late or merged run reads a bigger
// delta and loses nothing, short of a run held off a whole 16-bit wrap
// (32 ms). Under LoopyMSE the interrupts queue rather than merge and its
// ITU counters do not count, so it keeps counting runs. LP_ClockCalibrate
// decides which.
#define ITU2_START   0x04 // TSTR bit 2
#define SCI_TDRE     0x80

static volatile uint32_t clock_ticks; // TICK_MS units of time since init
static volatile uint8_t hw_mode;      // 0 runs counted, 1 ITU2 origin due, 2 ITU2 deltas
static uint16_t tcnt_prev;            // ITU2 at the last handler run
static uint16_t hw_rem;               // ITU2 counts short of a whole tick
static volatile uint32_t hw_counts;   // ITU2 counts taken, for LP_ClockFine
static uint8_t tx_fast;               // SCI transmit-empty is readable: two MIDI bytes a tick

static inline uint32_t IrqBlock(void)
{
	uint32_t sr, masked;

	__asm__ __volatile__ ("stc sr,%0" : "=r" (sr));
	masked = sr | 0x000000F0u;
	__asm__ __volatile__ ("ldc %0,sr" : : "r" (masked));
	return sr;
}

static inline void IrqRestore(uint32_t sr)
{
	__asm__ __volatile__ ("ldc %0,sr" : : "r" (sr));
}

__attribute__((interrupt_handler))
void LP_ClockISR(void)
{
	static uint8_t pad_div;
	unsigned n = 1;

	// The flag must be read as 1 before it can be written back as 0.
	(void) ITU_TSR1;
	ITU_TSR1 = (uint8_t) ~TSR_IMFA;

	if (hw_mode) {
		uint16_t t = ITU_TCNT2;

		if (hw_mode == 1) {
			// The first run takes the origin half a tick into the
			// remainder, so the handler's own latency jitter cannot
			// flip a run between zero ticks and two.
			hw_rem = TICK_COUNTS / 2;
			hw_mode = 2;
		} else {
			uint16_t d = (uint16_t) (t - tcnt_prev);
			uint32_t r = (uint32_t) hw_rem + d;

			hw_counts += d;
			// Usually once; a merged run goes round again (no divide:
			// that would be a libgcc call in the handler).
			n = 0;
			while (r >= TICK_COUNTS) {
				r -= TICK_COUNTS;
				++n;
			}
			hw_rem = (uint16_t) r;
		}
		tcnt_prev = t;
	}

	clock_ticks += n;

	// Feed the MIDI transmitter and step the sequencer by the time that
	// passed. Deliberately O(1): this handler runs 500 times a second and
	// must never approach TICK_MS. See lp_sound.c.
	LP_SoundTick(n);

	// Sample the gamepad here too, every fifth tick. This is the only
	// place that keeps running while the main loop is busy redrawing,
	// which is what stops presses being missed during a slow redraw --
	// see lp_video.c.
	if (++pad_div >= PAD_DIV) {
		pad_div = 0;
		LP_PadSample();
	}
}

void LP_ClockInit(void)
{
	// Hold the channel stopped while it is reprogrammed.
	ITU_TSTR &= (uint8_t) ~ITU1_START;

	ITU_TCR1 = TCR_CLEAR_ON_GRA | TCR_CLOCK_DIV8;
	ITU_GRA1 = (uint16_t) (TICK_COUNTS - 1);

	// TCNT is deliberately not written. The channel is stopped and clears
	// itself on the first compare match, so at worst the very first tick
	// is short. It is also the one register LoopyMSE cannot emulate --
	// it asserts on any 16-bit access -- so touching it would make the
	// emulator unusable for no real benefit.

	(void) ITU_TSR1;
	ITU_TSR1 = (uint8_t) ~TSR_IMFA;
	ITU_TIER1 = TIER_IMIEA;

	clock_ticks = 0;

	// Priority 15, and unmask everything below it, matching what the
	// homebrew template does for the BIOS sound interrupt.
	sys_setInterruptPriority(INT_PRIO_ITU1, 0xF);
	sys_setInterruptMask(0xE);

	ITU_TSTR |= ITU1_START;
}

// Decide whether this is a console (loopy-maniac's two-stage probe, as
// loopy-shamus runs it):
//
// 1. Does the debug SCI's transmit-empty flag rise after a write? On the
//    console within a character time; LoopyMSE up to 0.3 reads its SCI as
//    0 forever. (One 0x55 goes out of the debug port, where nothing
//    listens.) Where it rises, the MIDI port's does too, and the
//    transmitter may load a second byte behind the one shifting out.
// 2. LoopyMSE 0.5 raises TDRE as well, so then start ITU2 and watch it
//    count: the console's moves within a few reads, LoopyMSE's reads 0 --
//    and a clock on a counter that never moves would stand the game still.
void LP_ClockCalibrate(void)
{
	unsigned long spin;
	uint16_t t0;
	uint32_t sr;

	// SCI0 transmit only at 38400 baud (16 MHz / (32 * 13)), as
	// serial.c's set-up muxes its pin
	PFC_PBCR1 = (uint16_t) ((PFC_PBCR1 & 0xFFF0) | 0x000A);
	SCI_SMR0 = 0x00;
	SCI_BRR0 = 12;
	SCI_SCR0 = 0x20;
	(void) SCI_SSR0;
	SCI_SSR0 = SCI_TDRE;
	SCI_TDR0 = 0x55;
	SCI_SSR0 &= (uint8_t) ~SCI_TDRE;
	for (spin = 0; spin < 50000UL; spin++)
		if (SCI_SSR0 & SCI_TDRE)
			break;
	if (spin >= 50000UL)
		return;
	tx_fast = 1;

	ITU_TSTR &= (uint8_t) ~ITU2_START;
	ITU_TCR2 = TCR_CLOCK_DIV8;
	ITU_TSTR |= ITU2_START;
	t0 = ITU_TCNT2;
	for (spin = 0; spin < 4096UL; spin++)
		if ((uint16_t) (ITU_TCNT2 - t0) != 0)
			break;
	if (spin >= 4096UL) {
		ITU_TSTR &= (uint8_t) ~ITU2_START;
		return;
	}
	// The next handler run takes its origin; clock_ticks carries on, so
	// the clock is continuous across the switch.
	sr = IrqBlock();
	hw_counts = clock_ticks * (uint32_t) TICK_COUNTS;   // LP_ClockFine continues too
	hw_mode = 1;
	IrqRestore(sr);
}

int LP_ClockOnCounter(void)
{
	return hw_mode != 0;
}

// The MIDI transmitter's second byte of a tick (lps_port.h's
// LPS_PORT_TX_MORE): may the next byte go into SCI1's TDR now? Only where
// the flag can be read (else one byte a tick, as always); the byte just
// written moves into the shift register within a bit time (32 us), so the
// wait is bounded at about that. It then waits in TDR while the first
// shifts: two bytes take 640 us of the tick's 2 ms.
int LP_MidiTxMore(void)
{
	unsigned spin;

	if (!tx_fast)
		return 0;
	for (spin = 0; spin < 96; spin++)
		if (SCI_SSR1 & SCI_TDRE)
			return 1;
	return 0;
}

uint32_t LP_ClockMS(void)
{
	// Resolution is TICK_MS, not 1ms. That is deliberate: reading TCNT for
	// the sub-tick remainder would be more precise, but the game paces
	// itself in 100ms steps, so 2ms is already two orders of magnitude
	// finer than anything that reads this. A single volatile read also
	// avoids having to guard against the handler firing mid-read.
	return clock_ticks * TICK_MS;
}

uint32_t LP_ClockTicks(void)
{
	return clock_ticks;
}

uint32_t LP_ClockFine(void)
{
	uint32_t t;
	uint16_t c;
	uint8_t pending;

	// On the free-running counter: the counts the handler has taken plus
	// what ITU2 has counted since (ITU1's ticks no longer line up with it).
	if (hw_mode == 2) {
		uint32_t sr = IrqBlock();

		t = hw_counts + (uint16_t) (ITU_TCNT2 - tcnt_prev);
		IrqRestore(sr);
		return t;
	}
	// A consistent pair, and the compare-match flag: when it is up the
	// counter has wrapped and the handler has not yet counted it. The
	// flag is read on both sides of the counter, and the read retried if
	// it came up in between: read only after, a wrap between the counter
	// and the flag adds a tick to a count from before it, two ms ahead,
	// and the next reading comes out earlier than this one (loopy-pbob
	// met it on the console as wrapped negative deltas in its profile).
	do {
		t = clock_ticks;
		pending = (uint8_t) (ITU_TSR1 & TSR_IMFA);
		c = ITU_TCNT1;
	} while (t != clock_ticks
	         || pending != (uint8_t) (ITU_TSR1 & TSR_IMFA));
	if (pending)
		++t;
	return t * (uint32_t) TICK_COUNTS + c;
}
