//
// Shanghai: Triple Threat for the Casio Loopy
//
// The hold counters of sub_0602374C over the Loopy's pad, and the mouse
// delta the cursor reads (0x060A2348). The Loopy pad has A B C D, L, R,
// Start and the d-pad; the Saturn's X/Y/Z stay released. Mapping
// (RE notes input, the original's configuration 0 = pick with A or C,
// cancel with B): Loopy A -> A, B -> B, C -> C, D -> unused (X), L -> L,
// R -> R, Start -> Start.
//
// The mouse: the original's SMPC mouse delta is per poll (once a frame);
// the XN-110's counters are read at 100 Hz by lp_input.c and summed
// here per frame. The counts-per-pixel relation between the two mice is
// not known; LP_MOUSE_GAIN scales the Loopy's delta before the cursor's
// own / 3 -- a declared addition (RE notes assets), 1 until measured.
//

#include "loopy.h"

#include "lp_platform.h"
#include "lp_input.h"
#include "lp_pad.h"
#include "lp_game.h"
#include "sh_assets.h"
#include "sh_conf.h"

#ifndef LP_MOUSE_GAIN
#define LP_MOUSE_GAIN 1
#endif

static int16_t hold[LP_HOLD_COUNT];
static int32_t mouse_dx, mouse_dy;
static uint16_t mouse_held;
static int mouse_present;

void LP_PadHoldInit(void)
{
	int i;

	for (i = 0; i < LP_HOLD_COUNT; ++i)
		hold[i] = -0x8000;
	mouse_dx = mouse_dy = 0;
	mouse_held = 0;
	mouse_present = 0;
}

// The Saturn raw word's bit for each counter, from the Loopy's buttons.
static uint16_t RawFromLoopy(uint16_t pad, uint16_t mouse)
{
	uint16_t down = 0;   // active high here; the original's word is active low

	if (pad & GAMEPAD_BTN_RIGHT) down |= 1u << 15;
	if (pad & GAMEPAD_BTN_LEFT)  down |= 1u << 14;
	if (pad & GAMEPAD_BTN_DOWN)  down |= 1u << 13;
	if (pad & GAMEPAD_BTN_UP)    down |= 1u << 12;
	if (pad & GAMEPAD_BTN_START) down |= 1u << 11;
	if (pad & GAMEPAD_BTN_A)     down |= 1u << 10;
	if (pad & GAMEPAD_BTN_C)     down |= 1u << 9;
	if (pad & GAMEPAD_BTN_B)     down |= 1u << 8;
	if (pad & GAMEPAD_BTN_RTRIG) down |= 1u << 7;
	if (pad & GAMEPAD_BTN_D)     down |= 1u << 6;   // the Saturn's X: the options screen's reset gesture
	if (pad & GAMEPAD_BTN_LTRIG) down |= 1u << 3;
	// The Saturn mouse's buttons map to A (left), C (right), B (middle),
	// Start (RE notes input); the XN-110 has left and right.
	if (mouse & MOUSE_BTN_LEFT)  down |= 1u << 10;
	if (mouse & MOUSE_BTN_RIGHT) down |= 1u << 9;
	return down;
}

void LP_PadHoldFrame(void)
{
	uint16_t pad = 0, mouse = 0, down;
	int i;

	mouse_present = LP_MousePresent();
	if (mouse_present) {
		int32_t dx, dy;
		uint16_t edges;

		LP_MouseTake(&dx, &dy, &edges);
		mouse_dx = dx * LP_MOUSE_GAIN;
		mouse_dy = -dy * LP_MOUSE_GAIN;   // the XN-110 counts up as positive; the Saturn's y is negated (RE notes input)
		mouse = LP_MouseHeld();
	} else {
		pad = LP_PadHeld();
		mouse_dx = mouse_dy = 0;
	}
	down = RawFromLoopy(pad, mouse);
	// sub_0602374C: counters over bits 15..3.
	for (i = 0; i < LP_HOLD_COUNT; ++i) {
		int pressed = (down >> (15 - i)) & 1;

		if (!pressed) {
			if (hold[i] < 0) {
				if (hold[i] > -0x8000)
					hold[i] -= 1;
			} else {
				hold[i] = -1;
			}
		} else if (hold[i] < 0) {
			hold[i] = 0;
		} else if (hold[i] < 0x7FFF) {
			hold[i] += 1;
		}
	}
}

int16_t LP_PadHold(int button)
{
	return hold[button];
}

int LP_PadMouse(void)
{
	return mouse_present;
}

void LP_PadCursorIn(sh_cursor_in_t *in)
{
	// The key configuration 0x060A0DA0 (the options screen, RE notes config)
	// picks the counters the pick and cancel tests read (0x06065E4C:
	// {pick1, pick2, alt1, alt2}; configuration 0 = A / C and B).
	const uint8_t *fn = sh_conf_keyfn[lp_game.option[LP_OPT_KEYS_P1] < 6 ? lp_game.option[LP_OPT_KEYS_P1] : 0];
	int16_t a = hold[fn[0]], c = hold[fn[1]];
	int16_t b1 = hold[fn[2]], b2 = hold[fn[3]];

	in->up = hold[LP_HOLD_UP];
	in->down = hold[LP_HOLD_DOWN];
	in->left = hold[LP_HOLD_LEFT];
	in->right = hold[LP_HOLD_RIGHT];
	in->l = hold[LP_HOLD_L];
	in->r = hold[LP_HOLD_R];
	in->mouse_dx = (int16_t) mouse_dx;
	in->mouse_dy = (int16_t) mouse_dy;
	// sub_06023BE6(player, 0): the larger of the two pick counters;
	// sub_06023F22 the same over the alternates.
	in->pick = a > c ? a : c;
	in->start = hold[LP_HOLD_START];
	in->cancel = b1 > b2 ? b1 : b2;
}
