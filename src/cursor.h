//
// Shanghai: Triple Threat for the Casio Loopy
//
// The player cursor: the original's PlCur task (0x0604F308, RE notes cursor)
// and the per-player input struct the mode tasks read. One player only
// (RE notes assets 2). Positions are 16.16 fixed point as the original
// keeps them; the pad's hold counters and the mouse delta come in from
// the platform each frame.
//

#ifndef SH_CURSOR_H
#define SH_CURSOR_H

#include <stdint.h>

// The per-player input struct (0x0609E4A4): the handshake between the
// cursor and the mode task.
typedef struct {
	int32_t x, y;          // +0x00/+0x04 cursor position, 16.16
	int32_t dx, dy;        // +0x08/+0x0C this frame's velocity, 16.16
	int16_t pick;          // +0x10: -1 none, 0 = the pick frame, n = frames since
	uint8_t device;        // +0x12: 0 pad, 1 mouse
	uint8_t active;        // +0x13: visible, reads the pad, can pick
	uint8_t picking;       // +0x14: pick in progress, owned by the mode task
	uint8_t enabled;       // +0x15: input enabled (cmd 4)
	uint8_t sliding;       // +0x16
} sh_input_t;

// What the platform samples for the cursor each frame (RE notes input:
// hold counters 0 = pressed this frame, > 0 held, < 0 released).
typedef struct {
	int16_t up, down, left, right;   // direction hold counters
	int16_t l, r;                    // shoulder hold counters
	int16_t mouse_dx, mouse_dy;      // the raw mouse delta this frame (0x060A2348)
	int16_t pick;                    // the pick button's hold counter (sub_06023BE6: A or C)
	int16_t start;                   // Start's hold counter (sub_06023B04): the mode tasks' pause / menu
	int16_t cancel;                  // the cancel button's (sub_06023F22: B): deselect, close a board
} sh_cursor_in_t;

typedef struct {
	sh_input_t in;         // the input struct
	uint16_t frame;        // +0x22 animation frame
	int32_t x, y;          // +0x24/+0x28 16.16
	int16_t hot_x, hot_y;  // +0x2C/+0x2E
	uint32_t state;        // +0x40: 0 sliding in, 1 idle, 2 click, 3 release
	int16_t counter;       // +0x44
	uint8_t reinit;        // +0x50
	uint8_t clamp;         // +0x51
	uint8_t bounded;       // +0x52
	int16_t bx0, by0, bx1, by1;   // +0x54..+0x5A
	int32_t tx, ty;        // +0x5C/+0x60 slide target 16.16
	int16_t duration;      // +0x64 (signed: ease direction)
	int16_t sx, sy;        // +0x66/+0x68 slide start
	int16_t ddx, ddy;      // +0x6A/+0x6C slide delta
	int16_t steps;         // +0x6E
	int16_t remaining;     // +0x70
	uint8_t major_x;       // +0x72
	uint8_t ease_in;       // +0x73
	uint8_t style;         // 0x060A0D9F: 0, 1 or 2
	uint8_t port_ok;       // (1 << player) & 0x060A0D94: the port is connected
	int16_t scr_x0, scr_x1;   // the screen's first and last column for the box clamp (0, 319)
} sh_cursor_t;

// The box the draw clamps to the screen with +0x51 (RE notes cursor: the
// style table's entries all read w 0x20, h 0x18, hot spot (-2, -2)).
#define SH_CURSOR_BOX_W 0x20
#define SH_CURSOR_BOX_H 0x18
#define SH_CURSOR_HOT (-2)

// The cosine of `a` (0x1000000 = a full turn) as 16.16: the original's
// sub_06010CB4 over its own table at 0x06010CD4. Supplied by the platform
// (the table is extracted from the disc) and by the host harness.
int32_t sh_trig_cos(uint32_t a);
int32_t sh_trig_sin(uint32_t a);

// sub_0604F24C + sub_0604F0A8's setup for one player: off-screen start
// (state 0), slide duration -22, input disabled.
void sh_cursor_init(sh_cursor_t *c, int style, int port_ok);

// The screen columns the box clamp keeps the cursor within (0 and 319 on
// the original; the port's crop passes its visible window, RE notes assets 1).
void sh_cursor_screen(sh_cursor_t *c, int x0, int x1);

// One frame (the PlCur run). `game_frame` is the game frame counter
// 0x0609E5C8 (the idle animation's cadence).
void sh_cursor_frame(sh_cursor_t *c, const sh_cursor_in_t *in, uint32_t game_frame);

// The command API sub_0604FFEC (RE notes cursor).
void sh_cursor_slide_home(sh_cursor_t *c);                 // cmd 0
void sh_cursor_teleport(sh_cursor_t *c, int x, int y);    // cmd 1
void sh_cursor_slide_to(sh_cursor_t *c, int x, int y);    // cmd 3
void sh_cursor_enable(sh_cursor_t *c, int flag);           // cmd 4
void sh_cursor_style(sh_cursor_t *c, int style);           // cmd 5
void sh_cursor_duration(sh_cursor_t *c, int n);            // cmd 6
void sh_cursor_slide_off(sh_cursor_t *c);                  // cmd 7
void sh_cursor_slide_lower(sh_cursor_t *c);                // cmd 8
void sh_cursor_bounded(sh_cursor_t *c, int flag);          // cmd 9
void sh_cursor_bounds(sh_cursor_t *c, int x0, int y0, int x1, int y1);  // cmd 10

// Integer pixel position (the box's reference point).
static inline int sh_cursor_px(const sh_cursor_t *c) { return c->x >> 16; }
static inline int sh_cursor_py(const sh_cursor_t *c) { return c->y >> 16; }

#endif
