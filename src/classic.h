// Shanghai: Triple Threat for the Casio Loopy
// Copyright (C) 2026 Derek Quenneville
// SPDX-License-Identifier: GPL-2.0-or-later
//
// The Classic mode task (0x0603EDB0; registration sub_0603EBC4) as a
// hardware-free state machine over the board (src/board.c) and the cursor
// (src/cursor.c). Single player. Sound and effect requests are
// reported as events for the platform to play; nothing here draws.
//

#ifndef SH_CLASSIC_H
#define SH_CLASSIC_H

#include <stdint.h>
#include "board.h"
#include "cursor.h"
#include "timer.h"
#include "score.h"
#include "paimove.h"

// States (+0x52).
enum {
	SH_CL_BUILDUP = 0,   // one tile a frame from the face grid
	SH_CL_PLAY = 1,
	SH_CL_CLEARED = 2,   // 0x5A frames (0x78 in the free mode), then the stage clear
	SH_CL_NOMOVES = 3,   // 300 frames, then the continue board
	SH_CL_RESET = 4,     // ResetBoard is up (the reset lamp): sub_06036BF2 polled
	SH_CL_CONTINUE = 5,  // ContinueBoard is up (sub_060330F0): sub_06037038 polled
	SH_CL_TRYAGAIN = 6,  // TryAgainBoard is up (0x06033116): sub_06037328 polled
	SH_CL_PAUSED = 7,    // PauseBoard is up (sub_06033098): nothing runs until its result
	SH_CL_DONE = 8,      // the game over (sub_06033148) or a scene change: the port's end
	// The free-mode body's own states (sub_0603F470):
	SH_CL_WAIT = 9,      // its state 4: a cleared or dead board waits for Start (or the menu's undo)
	SH_CL_MENU = 10,     // its state 5: WinBox(2) is up (sub_0603E8A4(0) != 0) -- the platform runs it
	SH_CL_SHUFFLE_OUT = 11,  // its state 6: the tiles flew to their kind piles; a button flies them back
	SH_CL_SHUFFLE_BACK = 12, // its state 7: flying back to the board
	SH_CL_SCATTER = 13   // its state 8: eight random re-placements, each a flight
};

// Events a frame can raise, for the platform (sounds are the original's
// SE ids).
enum {
	SH_EV_NONE = 0,
	SH_EV_SE = 1,          // arg = SE id
	SH_EV_MESSAGE = 2,     // arg = message id (2 time up, 3 no moves, 5 cleared, 6 dead board); cell = mode (-1 until replaced, n = 64n frames)
	SH_EV_BGM = 3,         // arg = song
	SH_EV_DELFX = 4,       // arg = the removing player; cell = the tile's cell (PaiDelEffect at its draw point)
	SH_EV_REVEAL = 5,      // arg = frames: ramp the picture's tint away (AutoColRamOffsetSet)
	SH_EV_SCOREFX = 6,     // arg = points (1 or 3: points*100 shown); cell = the tile's cell (ScoreEffect)
	SH_EV_PAUSE = 7,       // Start in the stage game: open PauseBoard (state 7)
	SH_EV_CONTINUE = 8,    // the no-moves / time-up countdown ended, or TryAgain's cancel: open ContinueBoard (state 5)
	SH_EV_RESET = 9,       // the reset lamp clicked: open ResetBoard (state 4)
	SH_EV_TRYAGAIN = 10,   // Continue after a no-moves stop: open TryAgainBoard (state 6)
	SH_EV_GAMEOVER = 11,   // give up / quit: sub_06033148 (BGM 0x17 comes as its own event)
	SH_EV_STAGE_BGM = 12,  // sub_06033D20(stage): the stage's song again
	SH_EV_RESTART = 13,    // the board rebuilt from scratch (same or new deal): every tile changed
	SH_EV_SCOREFX10 = 14,  // Beijing's ScoreEffect(player, arg * 10, a, b, cell): the value in tens
	SH_EV_HITMARK = 15,    // the Hit mark sub_0603E924(x, y, flag): cell = x, a = y, arg = flag (1: the particles fly sideways)
	SH_EV_MENU = 16,       // the free mode: Start pressed, open WinBox(2) (sub_0603E8A4(2, p)); arg = the player
	SH_EV_TINT = 17        // sub_06033B60(1, arg): the picture's tint back on over arg frames (a restart after a clear)
};

// The menu's delayed effects (WaitEveExec from the WinBox(2) handlers):
// the core counts the frames down and runs the routine.
enum {
	SH_ACT_NONE = 0,
	SH_ACT_SCATTER,        // sub_06039F3A after 24 frames
	SH_ACT_SHUFFLE,        // sub_06039FA8 after 16 frames
	SH_ACT_RESTART_SAME,   // 0x060419C0 after 0x1C frames (sub_0603A022(-1): the same deal)
	SH_ACT_RESTART_NEW     // 0x06041942 after 0x20 frames (sub_0603A022(n): stage n's new deal)
};

// A HUD box on screen (the original's cursor-over tests are
// cell rectangles in the original; the port's re-laid boxes give theirs).
typedef struct {
	int16_t x0, y0, x1, y1;   // inclusive-exclusive pixels
} sh_rect_t;
typedef struct {
	uint8_t type;
	uint8_t arg;
	int16_t cell;
	uint8_t a, b;     // SH_EV_SCOREFX10: the ScoreEffect's two multiplier digits
} sh_event_t;

typedef struct {
	uint8_t points;   // 1 or 3
	uint8_t time;     // 12, 24 or 48 (x10 frames added to the timer)
	int8_t se;        // the face's sound at its removal, -1 none (record +8)
	const uint8_t (*seq)[2];   // the special kind's removal sequence {id, frames}, NULL plain
} sh_face_info_t;
#define SH_EVENTS_MAX 8

// The sounds of a tile selected and a selection dropped. The original
// plays 0x13 (also the match's) and 0x1B; the port swaps them, its
// gesture for 0x13 being too tinny to hear at every pick (a console
// request, 2026-11-16). The match keeps 0x13.
#define SH_SE_SELECT 0x1B
#define SH_SE_DESELECT 0x13

typedef struct {
	sh_board_t board;
	sh_cursor_t cursor;
	uint8_t state;         // +0x52
	int16_t countdown;     // +0x50
	uint8_t changed;       // +0x55: re-run the no-move test
	uint8_t animating;     // +0x9AF3: a tile is dying (blocks picks)
	uint8_t free_mode;     // 0x0609E5B0 == 1: no timer, no score
	uint8_t hint_req;      // +0x53: 1 light, 2 clear
	uint8_t hint_lit;      // +0x54
	uint8_t undo_req;      // +0x56: 1 one undo, 0x48 rewind
	uint8_t snapshots;     // +0x57
	sh_snapshot_t snap[72];   // +0x44B8: one per match
	// HelpBox / BackBox: counts, max 3 (0x060A24AA/AE)
	uint8_t help, back, box_max;
	uint8_t boxes_on;      // option 0x060A0D98: the boxes exist (stage game)
	sh_rect_t help_rect, back_rect, lamp_rect;   // the cursor-over rectangles
	int16_t build_col, build_row, build_layer;    // +0x9AEC/+0x9AEE/+0x9AF0 (Great Wall: +0x639C/+0x639E, its scans)
	uint32_t build_i;      // the scan position, as a cell index
	unsigned placed;       // tiles placed so far in the build-up
	uint8_t face_down;     // +0x58
	uint8_t rate;          // +0x9AF2: the timer's rate (1; +1 per ResetBoard restart, max 16)
	int32_t top_start;     // +0x9AD0: the top score at the stage start (restored by a restart)
	// The stage game's HUD records (NULL in the free mode, where the APIs
	// return 0), and the tile records' points / time bonus by face 1..144
	// (0x0606893C[style] +6/+7; 148 entries, index = face).
	sh_timer_t *timer;
	sh_score_t *score;
	sh_topscore_t *top;
	const sh_face_info_t *faces;
	const uint32_t *layout;    // the stage's layout words, for the registration's deal
	sh_rng_t *rng;
	uint8_t shuffle_option;
	uint8_t anim_on;       // 0x0609E59F: the special tiles' removal sequences and sounds
	uint8_t mode;          // 0x0609E5A8: 0 Classic, 1 Great Wall (src/greatwall.c), 2 Beijing (src/beijing.c) over this record
	// Great Wall: +0x63A3 a removal in progress,
	// +0x63A5 something moved in the last collapse pass, +0x63A6 the pass's
	// result, +0x63B0 landings this frame, +0x63A8 / +0x63AC the board's
	// bounce speed and offset (16.16), +0x63A0 the build-up's count
	uint8_t gw_pending, gw_falling, gw_moving, gw_landings;
	int32_t gw_bounce_v, gw_bounce;
	uint16_t gw_build_count;
	// Beijing: the cells' sub-steps (+1 of the 5-byte
	// cell), the hint table +0x63A4 (per tile, its kind's four tiles: 0x10
	// a direct pair, bits 0..3 the other tile slides that way to meet it),
	// the player block +0x65E4, the frame's colour (sub_0603948A: 0 plain,
	// 1 lit = only direct pairs remain)
	uint8_t bj_sub[170];
	uint8_t bj_hint[SH_TILES][4];
	struct {
		int16_t picked;    // +0x18: the cell picked, -1 none
		uint8_t dir;       // +0x1A: the slide in progress, 1 up 2 right 3 down 4 left, 0 none
		uint8_t req;       // +0x1D: the direction asked this frame
		uint8_t phase;     // +0x1E: 1 released mid-slide, 2 returning, 3 matched
		uint8_t speed;     // +0x1F: sub-steps a frame, 1..6
		uint8_t col, row;  // +0x1B/+0x1C: the picked tile's cell
		uint8_t sel;       // +0x21: the selected face, 0 none
		uint8_t moved;     // +0x22
		uint8_t removing;  // the port: the build-up's second state (the pre-adjacent removals)
		int32_t drag_x, drag_y;   // +0x08/+0x0C: the cursor's travel while held, 16.16
		int32_t off_x, off_y;     // +0x10/+0x14: the cursor's place carried by the slide, 16.16
	} bj;
	uint8_t bj_border;
	// The free mode's menu and flights (the original's
	// PaiMove): +0x44 the flight, +0x59 inverted, the state-5 poll, the
	// WaitEveExec'd effect, state 8's pass count (+0x50)
	sh_flight_t flight;
	uint8_t board_hidden;  // !+0x59: the drawer skips the board (a flight shows the tiles)
	uint8_t menu_open;     // sub_0603E8A4(0): WinBox(2) is busy; the platform clears it when the menu is gone
	uint8_t pending;       // SH_ACT_*: a menu effect waiting its frames
	int16_t pending_frames;
	uint8_t scatter_pass;
	uint8_t kind_count[SH_KINDS + 1];   // +0x9A38 during a shuffle: tiles piled per kind (the wall face's 36th)
	uint8_t registered;    // the Classic task exists (sub_0603EBC4 ran: dealt, building)
	uint8_t go;            // GameMain +0x6F: 1 set by sub_06032D34, 2 once the mode saw it
	int status;            // the last sub_06040786 result
	sh_event_t events[SH_EVENTS_MAX];
	unsigned nevents;
} sh_classic_t;

// GameMain's registration (frame 0): the cursor (PlCur, sub_0604F0A8)
// exists and slides in; the board is not dealt yet. Origin (0x26, 0x2D)
// for the stage game, (0x26, 0x35) for the free mode (GameMain 0x06032C80
// / 0x06032C30).
void sh_classic_start(sh_classic_t *g, const uint32_t layout[SH_LAYOUT_WORDS],
                      sh_rng_t *rng, unsigned shuffle_option, int free_mode);

// The HUD boxes' cursor-over rectangles (the stage game's HelpBox,
// BackBox and reset lamp), in screen pixels of the original.
void sh_classic_boxes(sh_classic_t *g, sh_rect_t help, sh_rect_t back, sh_rect_t lamp);

// The stage game's HUD records and the face table, before the
// registration; the free mode leaves them NULL.
void sh_classic_hud(sh_classic_t *g, sh_timer_t *timer, sh_score_t *score, sh_topscore_t *top);
void sh_classic_faces(sh_classic_t *g, const sh_face_info_t *faces);

// sub_0603EBC4, the Classic task's registration (sub_06032A40, GameMain
// frame 100): the deal, then the build-up runs one tile a frame. The
// stage game also sets the score (carried value), the timer's rate,
// refills and stops it (0x0603F220..).
void sh_classic_register(sh_classic_t *g);

// GameMain's "go" (+0x6F = 1, set by sub_06032D34 fifty frames after the
// registration). The mode task checks it when its build-up ends: it sets
// +0x6F = 2, enables the cursors (sub_0604FFEC(2, 4, 1)) and, in the
// stage game, starts the timer.
void sh_classic_go(sh_classic_t *g);

// A board's result, polled by the mode task (sub_0603EE34 states 4..7):
//   PAUSED   (sub_060368FC) 1 resume, -1 cancel (resume), 2 quit (game
//            over), 3 the free mode (a scene change: the port ends there)
//   RESET    (sub_06036BF2) 1 rewind the board (undo 0x48) with the timer
//            refilled at rate + 1; -1 / 2 back to play
//   CONTINUE (sub_06037038) 1 continue: the timer ran out -> play again
//            with a fresh timer, boxes and scores; a no-moves stop ->
//            TryAgainBoard; 2 give up -> game over
//   TRYAGAIN (sub_06037328) 1 the same deal, 2 a new deal (build-up from
//            scratch), -1 back to ContinueBoard
// 0 means "still open" and is ignored.
void sh_classic_board_result(sh_classic_t *g, int result);
static inline void sh_classic_unpause(sh_classic_t *g, int result) { sh_classic_board_result(g, result); }

// The free mode's menu (WinBox(2)), as the handlers
// reach the mode task:
//   sh_classic_menu_hint    sub_06039EBA -> 0x0604191E: +0x53 = 1 (light the hints)
//   sh_classic_menu_undo    sub_06039F08 -> 0x06041934: +0x56 = 1 (one undo)
//   sh_classic_menu_action  WaitEveExec(frames, f): the scatter, the shuffle
//                           or a restart runs `frames` frames later (an
//                           SH_ACT_RESTART_NEW with a stage change takes
//                           the new layout; NULL keeps the current one)
//   sh_classic_menu_closed  sub_0603E8A4(0) == 0: the menu is gone (state 5
//                           re-tests the board on its next frame)
void sh_classic_menu_hint(sh_classic_t *g);
void sh_classic_menu_undo(sh_classic_t *g);
void sh_classic_menu_action(sh_classic_t *g, int action, int frames, const void *layout);
void sh_classic_menu_closed(sh_classic_t *g);

// The free-mode body's shared states (WAIT .. SCATTER: the menu wait, the
// flights) and its tail (the WaitEveExec'd effect, the PaiMove body), for
// the three modes' frames: a frame hands sh_free_state the states its own
// switch does not know (1 = handled) and runs sh_free_tail before its
// cursor. The mode-specific parts (the cells' coordinates, the walls, the
// restarts, Beijing's scatter snapshot and auto-removals) dispatch on
// g->mode inside.
int sh_free_state(sh_classic_t *g, const sh_cursor_in_t *in);
void sh_free_tail(sh_classic_t *g);

// Test hook: every tile gone at once (the next frame's status test sees
// the clear).
void sh_classic_debug_clear(sh_classic_t *g);
// Test hook: every tile but one gone at once (a no-moves stop).
void sh_classic_debug_stuck(sh_classic_t *g);

// One game frame: the mode task's run (0x0603EDB0 -> sub_0603EE34 for
// the stage game, sub_0603F470 for the free mode), then the cursor's.
// `in` carries the pad/mouse sampling; `game_frame` is 0x0609E5C8.
// Events raised this frame are in g->events[0..nevents).
void sh_classic_frame(sh_classic_t *g, const sh_cursor_in_t *in, uint32_t game_frame);

#endif
