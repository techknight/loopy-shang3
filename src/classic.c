//
// Shanghai: Triple Threat for the Casio Loopy
//
// The Classic mode task, from docs/rules.md and docs/game.md. Every
// number cites the original's routine.
//

#include <string.h>

#include "classic.h"

static void Event(sh_classic_t *g, int type, int arg, int cell)
{
	if (g->nevents < SH_EVENTS_MAX) {
		g->events[g->nevents].type = (uint8_t) type;
		g->events[g->nevents].arg = (uint8_t) arg;
		g->events[g->nevents].cell = (int16_t) cell;
		++g->nevents;
	}
}

void sh_classic_start(sh_classic_t *g, const uint32_t layout[SH_LAYOUT_WORDS],
                      sh_rng_t *rng, unsigned shuffle_option, int free_mode)
{
	memset(g, 0, sizeof *g);
	g->free_mode = (uint8_t) free_mode;
	g->layout = layout;
	g->rng = rng;
	g->shuffle_option = (uint8_t) shuffle_option;
	g->board.origin_x = 0x26;
	g->board.origin_y = (int16_t) (free_mode ? 0x35 : 0x2D);
	g->board.player[0].index = 0;
	g->state = SH_CL_BUILDUP;
	g->build_i = SH_GRID_ORIGIN;
	// The cursor (sub_0604F0A8 from GameMain's registration): style 0,
	// port 1 connected, parked off-screen at (-0x20, 0x6C) with input
	// disabled (sub_0604FFEC(2, 4, 0)); it slides home when the mode's
	// build-up ends (below).
	sh_cursor_init(&g->cursor, 0, 1);
}

void sh_classic_hud(sh_classic_t *g, sh_timer_t *timer, sh_score_t *score, sh_topscore_t *top)
{
	g->timer = timer;
	g->score = score;
	g->top = top;
}

void sh_classic_faces(sh_classic_t *g, const sh_face_info_t *faces)
{
	g->faces = faces;
}

void sh_classic_register(sh_classic_t *g)
{
	// Stage start (sub_0603EE34's registration side, 0x0603F220..0x0603F36A):
	// the score's carried value (0 on a fresh game), the top score from the
	// ranking table, the timer's rate (+0x9AF2: 1, +1 per continue), a
	// refill and a stop.
	if (g->score)
		sh_score_op(g->score, 1, g->score->value);
	if (g->timer) {
		sh_timer_op(g->timer, 1, 1);
		sh_timer_op(g->timer, 2, 0);
		sh_timer_op(g->timer, 5, 0);
	}
	sh_board_deal(&g->board, g->layout, g->rng, g->shuffle_option);
	// The deal leaves the cell grid empty; state 0 builds it up a tile a
	// frame (sub_06040660) from the face grid.
	memset(g->board.cell, 0, sizeof g->board.cell);
	g->board.left = 0;
	g->build_i = SH_GRID_ORIGIN;
	g->registered = 1;
}

// sub_06040660: the build-up places one face-grid tile per frame in scan
// order (layer, row, col), sound 0x2D on every 4th.
static void BuildUp(sh_classic_t *g)
{
	sh_board_t *b = &g->board;

	while (g->build_i < SH_GRID_CELLS) {
		unsigned c = g->build_i++;
		uint8_t f = b->facegrid[c];

		if (f) {
			b->cell[c].face = f;
			b->tile[f - 1].cell = (int16_t) c;
			b->tile[f - 1].death = 0;
			++b->left;
			++g->placed;
			if ((g->placed & 3) == 0)
				Event(g, SH_EV_SE, 0x2D, (int) c);
			return;
		}
	}
	// Every tile placed: play (0x0603EF00 / 0x0603F5xx): +0x53/+0x54/+0x57
	// cleared; if GameMain's go is 1, it becomes 2 and the cursors are
	// enabled (sub_0604FFEC(2, 4, 1); PlCur enabled itself at the end of
	// its slide already); the stage game then starts the timer (op 4).
	// sub_0604FFEC(2, cmd) with r5 as sub_06040660 left it (0): cmd 0,
	// slide home -- the hand appears only now (bizhawk/board_dump.lua's
	// and stage_probe.lua's frames: no cursor until the build-up ends).
	// The slide's end enables input (PlCur state 0 -> sub_0604FFEC(p, 4, 1)).
	g->state = SH_CL_PLAY;
	g->changed = 1;
	if (g->go == 1) {
		g->go = 2;
		sh_cursor_slide_home(&g->cursor);
	}
	if (g->timer)
		sh_timer_op(g->timer, 4, 0);
}

// The drawer's per-tile death count (sub_0603F962): a dying tile counts
// 0..11, then is removed with the PaiDelEffect burst.
static void Animate(sh_classic_t *g)
{
	sh_board_t *b = &g->board;
	unsigned c;

	g->animating = 0;
	for (c = SH_GRID_ORIGIN; c < SH_GRID_CELLS; ++c) {
		sh_cell_t *k = &b->cell[c];

		if (k->face && (k->state & 0x38) == SH_ST_DYING) {
			sh_tile_t *t = &b->tile[k->face - 1];

			if (t->death < 11) {
				t->death += 1;
				g->animating = 1;
			} else {
				// sub_0603F962's end: PaiDelEffect(((state & 0xC0) >> 6) - 2 =
				// the removing player, the tile's position).
				unsigned player = ((k->state & 0xC0) >> 6) - 2u;

				t->cell = -1;
				t->death = -1;
				k->face = 0;
				k->state = 0;
				--b->left;
				g->changed = 1;
				Event(g, SH_EV_DELFX, (int) (player & 1), (int) c);
				// ScoreEffect(0, points*100, 0, 0, pos) in the stage game
				// (0x0603FC28), for a tile with points.
				if (!g->free_mode && g->faces && t->points)
					Event(g, SH_EV_SCOREFX, t->points, (int) c);
			}
		}
	}
}

// sub_06040C5C -> sub_06040D5C: one player's pick handling per frame.
static void Picks(sh_classic_t *g, const sh_cursor_in_t *in)
{
	sh_board_t *b = &g->board;
	sh_player_t *p = &b->player[0];
	sh_input_t *ci = &g->cursor.in;

	// Classic clears the pick-in-progress flag on every frame but the
	// press frame (0x06040C5C); PlCur releases its click on that.
	ci->picking = 0;
	if (g->animating)
		return;
	if (in->pick == 0) {
		int cell = sh_board_hit(b, ci->x >> 16, ci->y >> 16);
		sh_pick_t r = sh_board_pick(b, p, cell);

		switch (r) {
		case SH_PICK_NONE:
			break;
		case SH_PICK_REJECT:
		case SH_PICK_MISMATCH:
			ci->picking = 1;
			Event(g, SH_EV_MESSAGE, 2, cell);
			Event(g, SH_EV_SE, 0x2E, cell);
			break;
		case SH_PICK_SELECT:
			ci->picking = 1;
			Event(g, SH_EV_SE, 0x13, cell);
			break;
		case SH_PICK_MATCH:
			ci->picking = 1;
			Event(g, SH_EV_SE, 0x13, cell);
			g->animating = 1;
			// 0x06040E1C..: score += points*100 (sub_060356F8(p, 2, v)),
			// timer += time*10 (sub_0603443A(p, 3, v)) from the face table.
			if (g->faces) {
				const sh_face_info_t *f = &g->faces[b->cell[cell].face];

				// record +11 = points for both tiles (ScoreEffect reads it)
				b->tile[b->cell[cell].face - 1].points = f->points;
				b->tile[p->selected_last - 1].points = f->points;
				if (g->score)
					sh_score_op(g->score, 2, (int32_t) f->points * 100);
				if (g->timer)
					sh_timer_op(g->timer, 3, (int) f->time * 10);
			}
			break;
		}
	}
}

// sub_06032D34: refill the timer (op 2) and set +0x6F = 1.
void sh_classic_go(sh_classic_t *g)
{
	if (g->timer)
		sh_timer_op(g->timer, 2, 0);
	if (g->go == 0)
		g->go = 1;
}

void sh_classic_unpause(sh_classic_t *g, int result)
{
	if (g->state != SH_CL_PAUSED)
		return;
	if (result == 1 || result == -1)
		g->state = SH_CL_PLAY;      // the timer restarts on the next playing frame (op 4)
	else
		g->state = SH_CL_DONE;
}

void sh_classic_frame(sh_classic_t *g, const sh_cursor_in_t *in, uint32_t game_frame)
{
	g->nevents = 0;
	switch (g->state) {
	case SH_CL_BUILDUP:
		if (g->registered)
			BuildUp(g);
		break;
	case SH_CL_PLAY:
		// The stage body (sub_0603EE34 state 1): the timer runs while
		// nothing animates (op 4 / 5 every frame); Start opens the pause
		// board and stops it (state 7; the port reports the event).
		if (g->timer)
			sh_timer_op(g->timer, g->animating ? 5 : 4, 0);
		if (!g->free_mode && in->start == 0 && !g->animating) {
			if (g->timer)
				sh_timer_op(g->timer, 5, 0);
			g->state = SH_CL_PAUSED;
			Event(g, SH_EV_PAUSE, 0, -1);
			break;
		}
		Animate(g);
		Picks(g, in);
		// sub_06040786 when the board changed and nothing animates.
		if (g->changed && !g->animating) {
			g->changed = 0;
			g->status = sh_board_status(&g->board);
			if (g->status == 0) {
				g->state = SH_CL_CLEARED;
				g->countdown = (int16_t) (g->free_mode ? 0x78 : 0x5A);
				Event(g, SH_EV_MESSAGE, 5, 2);   // sub_06033F56(5, 2): 128 frames
				Event(g, SH_EV_BGM, 0x14, -1);
			} else if (g->status == 1) {
				g->state = SH_CL_NOMOVES;
				g->countdown = 300;
				if (g->timer)
					sh_timer_op(g->timer, 5, 0);
				Event(g, SH_EV_MESSAGE, 3, -1);
				Event(g, SH_EV_BGM, 0x17, -1);
			}
		}
		// Time up (sub_0603443A(0, 0) == 0, stage game only: the API
		// returns 0 in the free mode and the body skips the test there).
		if (g->state == SH_CL_PLAY && g->timer && sh_timer_op(g->timer, 0, 0) == 0) {
			g->state = SH_CL_NOMOVES;
			g->countdown = 300;
			sh_timer_op(g->timer, 5, 0);
			Event(g, SH_EV_MESSAGE, 2, -1);
			Event(g, SH_EV_BGM, 0x17, -1);
		}
		break;
	case SH_CL_CLEARED:
		// The free-mode body (sub_0603F470 state 2) and the stage body
		// (sub_0603EE34 via sub_06033B60(0, 0x32)) end the countdown with
		// the picture's reveal: the CRAM tint ramps to zero over 0x32
		// frames; then the board waits (state 4: Start, docs/rules.md).
		if (--g->countdown <= 0) {
			Event(g, SH_EV_REVEAL, 0x32, -1);
			if (g->free_mode)
				Event(g, SH_EV_MESSAGE, 6, -1);   // 0x0603F6D2: the dead-board notice, until Start
			g->state = SH_CL_DONE;
		}
		break;
	case SH_CL_PAUSED:
		// The board's task runs; the mode polls sub_060368FC (the
		// platform calls sh_classic_unpause with the result).
		break;
	case SH_CL_NOMOVES:
		// 300 frames, then ContinueBoard (state 5).
		if (--g->countdown <= 0) {
			Event(g, SH_EV_CONTINUE, 0, -1);
			g->state = SH_CL_DONE;
		}
		break;
	default:
		break;
	}
	// PlCur runs in the Player scope, after the mode (docs/cursor.md).
	sh_cursor_frame(&g->cursor, in, game_frame);
}
