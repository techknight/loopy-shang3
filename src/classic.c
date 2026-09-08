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
	g->rate = 1;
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

void sh_classic_boxes(sh_classic_t *g, sh_rect_t help, sh_rect_t back, sh_rect_t lamp)
{
	g->help_rect = help;
	g->back_rect = back;
	g->lamp_rect = lamp;
}

void sh_classic_register(sh_classic_t *g)
{
	// Stage start (sub_0603EE34's registration side, 0x0603F220..0x0603F36A):
	// the score's carried value (0 on a fresh game), the top score from the
	// ranking table, the timer's rate (+0x9AF2: 1, +1 per continue), a
	// refill and a stop.
	if (g->score)
		sh_score_op(g->score, 1, g->score->value);
	if (g->top)
		g->top_start = sh_topscore_op(g->top, 0, 0);   // +0x9AD0: 0x060A0DA4[mode]
	if (g->timer) {
		sh_timer_op(g->timer, 1, g->rate);
		sh_timer_op(g->timer, 2, 0);
		sh_timer_op(g->timer, 5, 0);
	}
	// +0x53 / +0x54 / +0x57 cleared at every deal; the boxes hold 2 of 3
	// at stage start (sub_06034CF6(p, 1, 2); sub_0603376E carries them).
	g->hint_req = 0;
	g->hint_lit = 0;
	g->undo_req = 0;
	g->snapshots = 0;
	g->box_max = 3;
	g->help = 2;
	g->back = 2;
	g->boxes_on = (uint8_t) (!g->free_mode);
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
	g->hint_req = 0;
	g->hint_lit = 0;
	g->snapshots = 0;
	if (g->go == 1) {
		g->go = 2;
		sh_cursor_slide_home(&g->cursor);
	}
	if (g->timer)
		sh_timer_op(g->timer, 4, 0);
}

static int SeqStep(sh_tile_t *t, const uint8_t (*seq)[2]);

// The drawer's per-tile death count (sub_0603F962): a dying tile counts
// 0..11; on the twelfth frame a special kind with the animations option
// (0x0609E59F) starts its sequence (sub_060293CC: counter 0x7FFF, index
// 0) and sounds its SE, and plays it (sub_060293DA) until the terminator
// turns the counter negative; then it is removed with the PaiDelEffect
// burst (docs/rules.md).
static void Animate(sh_classic_t *g)
{
	sh_board_t *b = &g->board;
	unsigned c;

	g->animating = 0;
	for (c = SH_GRID_ORIGIN; c < SH_GRID_CELLS; ++c) {
		sh_cell_t *k = &b->cell[c];

		if (k->face && (k->state & 0x38) == SH_ST_DYING) {
			sh_tile_t *t = &b->tile[k->face - 1];
			const sh_face_info_t *fi = g->faces ? &g->faces[k->face] : 0;

			if (!t->playing && t->death < 11) {
				t->death += 1;
				g->animating = 1;
			} else if (!t->playing && g->anim_on && fi && fi->seq) {
				t->playing = 1;
				t->seq_index = 0;
				t->death = 0x7FFF;
				if (fi->se >= 0)
					Event(g, SH_EV_SE, fi->se, (int) c);
				g->animating = 1;
			} else if (t->playing && SeqStep(t, fi->seq)) {
				g->animating = 1;
			} else {
				t->playing = 0;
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

// sub_060293DA on the tile's record (+0 counter, +2 index): 1 while the
// sequence runs, 0 once the terminator set the counter negative.
static int SeqStep(sh_tile_t *t, const uint8_t (*seq)[2])
{
	if (t->death + 1 == seq[t->seq_index][1]) {
		t->seq_index += 1;
		t->death = (int16_t) (seq[t->seq_index][1] ? 0 : -1);
	} else {
		t->death = (int16_t) ((t->death + 1) & 0x7FFF);
	}
	return t->death >= 0;
}

static int Over(const sh_rect_t *r, int x, int y)
{
	return x >= r->x0 && x < r->x1 && y >= r->y0 && y < r->y1;
}

// sub_06040A30: the snapshot with the scores (docs/hints_undo.md 5).
static void Snapshot(sh_classic_t *g)
{
	sh_snapshot_t *s;

	if (g->snapshots >= 72)
		return;
	s = &g->snap[g->snapshots++];
	sh_board_snapshot(&g->board, s);
	s->score = g->score ? g->score->value : 0;
	s->score2 = 0;
	s->top = g->top ? g->top->value : 0;
}

// sub_06040AF4 (docs/hints_undo.md 6), per frame.
static void Undo(sh_classic_t *g)
{
	const sh_snapshot_t *s;

	if (g->undo_req == 0)
		return;
	g->undo_req--;
	if (g->snapshots == 0) {
		g->undo_req = 0;
		return;
	}
	s = &g->snap[--g->snapshots];
	sh_board_restore(&g->board, s);
	if (g->score && g->score->value > s->score)
		sh_score_op(g->score, 1, s->score);
	if (g->top)
		sh_topscore_op(g->top, 1, s->top);
	g->hint_lit = 0;
	g->changed = 1;      // +0x9AF5: the edges; the port recomposes on the cell changes
}

// sub_0604083E (docs/hints_undo.md 3), per frame.
static void HintRequest(sh_classic_t *g)
{
	if (g->hint_req == 1) {
		if (!g->animating) {
			sh_board_hint_light(&g->board);
			g->hint_lit = 1;
			g->hint_req = 0;
		}
		return;
	}
	if (g->hint_req == 2 && g->hint_lit) {
		sh_board_hint_clear(&g->board);
		g->hint_lit = 0;
	}
	g->hint_req = 0;
}

// sub_06040C5C -> sub_06040D5C: one player's pick handling per frame
// (docs/hints_undo.md 4: the boxes first, then the tile).
static void Picks(sh_classic_t *g, const sh_cursor_in_t *in)
{
	sh_board_t *b = &g->board;
	sh_player_t *p = &b->player[0];
	sh_input_t *ci = &g->cursor.in;

	// Classic clears the pick-in-progress flag on every frame but the
	// press frame (0x06040C5C); PlCur releases its click on that.
	ci->picking = 0;
	if (g->undo_req)
		return;                     // the guard: no picks while an undo counts down
	if (in->pick == 0) {
		int cell, x = ci->x >> 16, y = ci->y >> 16;
		sh_pick_t r;

		// A dying tile blocks the boxes, not the tile picks (0x06040D84).
		if (!g->animating && g->boxes_on) {
			if (!g->hint_lit && Over(&g->help_rect, x, y)) {
				if (g->help == 0) {
					Event(g, SH_EV_SE, 0x2E, -1);
					return;
				}
				g->help--;
				Event(g, SH_EV_SE, 0xB, -1);
				g->hint_req = 1;
				Event(g, SH_EV_MESSAGE, (uint8_t) -1, 0);
				ci->picking = 1;
				return;
			}
			if (g->snapshots > 0) {
				if (Over(&g->back_rect, x, y)) {
					if (g->back == 0) {
						Event(g, SH_EV_SE, 0x2E, -1);
						return;
					}
					g->back--;
					Event(g, SH_EV_SE, 0xE, -1);
					g->undo_req = 1;          // restored later this frame
					Event(g, SH_EV_MESSAGE, (uint8_t) -1, 0);
					ci->picking = 1;
					return;
				}
				if (Over(&g->lamp_rect, x, y)) {
					// TimerLamp op 1 (the flash), ResetBoard (state 4:
					// sub_06036942, the platform's board), timer stop.
					if (g->timer)
						sh_timer_op(g->timer, 5, 0);
					g->state = SH_CL_RESET;
					Event(g, SH_EV_RESET, 0, -1);
					return;
				}
			}
		}
		cell = sh_board_hit(b, x, y);
		// sub_06040A30 pushes the snapshot before the pair's states change:
		// the same test the pick makes, taken first.
		if (cell >= 0 && p->selected && b->cell[cell].face &&
		    !(b->cell[cell].state & (SH_ST_SEL | SH_ST_DYING)) &&
		    sh_board_is_free(b, (unsigned) cell) &&
		    sh_kind(b->cell[cell].face) == sh_kind(p->selected))
			Snapshot(g);
		r = sh_board_pick(b, p, cell);
		switch (r) {
		case SH_PICK_NONE:
			break;
		case SH_PICK_REJECT:
		case SH_PICK_MISMATCH:
			ci->picking = 1;
			Event(g, SH_EV_MESSAGE, 0, 2);     // sub_06033F56(0, 2)
			Event(g, SH_EV_SE, 0x2E, cell);
			break;
		case SH_PICK_SELECT:
			ci->picking = 1;
			if (g->hint_lit)
				g->hint_req = 1;           // re-light around the new selection
			Event(g, SH_EV_SE, 0x13, cell);
			Event(g, SH_EV_MESSAGE, (uint8_t) -1, 0);
			break;
		case SH_PICK_MATCH:
			ci->picking = 1;
			Event(g, SH_EV_SE, 0x13, cell);
			Event(g, SH_EV_MESSAGE, (uint8_t) -1, 0);
			g->hint_req = 2;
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

void sh_classic_debug_stuck(sh_classic_t *g)
{
	unsigned f, kept = 0;

	for (f = 0; f < SH_TILES; ++f) {
		int16_t c = g->board.tile[f].cell;

		if (c >= 0 && !kept) {
			kept = 1;
			continue;
		}
		if (c >= 0) {
			g->board.cell[c].face = 0;
			g->board.cell[c].state = 0;
			g->board.tile[f].cell = -1;
			g->board.tile[f].death = -1;
		}
	}
	g->board.left = 1;
	g->board.player[0].selected = 0;
	g->changed = 1;
}

// Every tile set dying by player 1 at once: the drawer's death counts,
// the special tiles' sequences and the bursts follow, then the clear.
void sh_classic_debug_clear(sh_classic_t *g)
{
	unsigned f;

	for (f = 0; f < SH_TILES; ++f) {
		int16_t c = g->board.tile[f].cell;

		if (c >= 0 && !(g->board.cell[c].state & SH_ST_DYING)) {
			g->board.cell[c].state = (uint8_t) (SH_ST_SEL_P1 | SH_ST_DYING);
			g->board.tile[f].death = 0;
			g->board.tile[f].playing = 0;
		}
	}
	g->board.player[0].selected = 0;
	g->changed = 1;
}

// A restart's common tail (0x0603F1B2.., 0x0603F27E.., 0x0603F300..): the
// timer's rate back to 1, refilled and stopped, both boxes refilled (op
// 2: to the max), the message off, the stage's song, both scores 0 and
// the top score as the stage started (+0x9AC8/CC zeroed, +0x9AD0 kept).
static void RestartHud(sh_classic_t *g)
{
	g->rate = 1;
	if (g->timer) {
		sh_timer_op(g->timer, 1, g->rate);
		sh_timer_op(g->timer, 2, 0);
		sh_timer_op(g->timer, 5, 0);
	}
	if (g->boxes_on) {
		g->help = g->box_max;
		g->back = g->box_max;
	}
	Event(g, SH_EV_MESSAGE, (uint8_t) -1, 0);
	Event(g, SH_EV_STAGE_BGM, 0, -1);
	if (g->score)
		sh_score_op(g->score, 1, 0);
	if (g->top)
		sh_topscore_op(g->top, 1, g->top_start);
	g->face_down = 0;
}

// sub_0604045C: the cell grid (sub_06040204) and the tile records' cell
// side (sub_0604023A) cleared, the build-up's scan and the selection
// reset; the face grid survives, so state 0 rebuilds the same deal.
static void SameDeal(sh_classic_t *g)
{
	sh_board_t *b = &g->board;
	unsigned i;

	memset(b->cell, 0, sizeof b->cell);
	for (i = 0; i < SH_TILES; ++i) {
		b->tile[i].death = 0;
		b->tile[i].cell = -1;
		b->tile[i].vis = 0;
	}
	b->left = 0;
	b->player[0].selected = 0;
	g->build_i = SH_GRID_ORIGIN;
	g->placed = 0;
}

void sh_classic_board_result(sh_classic_t *g, int result)
{
	if (result == 0)
		return;
	switch (g->state) {
	case SH_CL_PAUSED:
		// 0x0603F402: 1 / -1 -> state 1 (the timer restarts on the next
		// playing frame, op 4); 2 -> sub_06033148 (game over), state 8;
		// 3 -> sub_0603348E(3), the free mode (a scene change).
		if (result == 1 || result == -1) {
			g->state = SH_CL_PLAY;
			g->face_down = 0;
		} else {
			if (result == 2) {
				Event(g, SH_EV_BGM, 0x17, -1);
				Event(g, SH_EV_GAMEOVER, 0, -1);
			}
			g->state = SH_CL_DONE;
		}
		break;
	case SH_CL_RESET:
		// 0x0603F18C: 1 -> state 1 with the rewind request (+0x56 = 0x48),
		// the rate + 1 (max 16), the timer refilled and stopped; -1 / 2 ->
		// state 1.
		g->state = SH_CL_PLAY;
		g->face_down = 0;
		if (result == 1) {
			g->undo_req = 0x48;
			if (++g->rate > 16)
				g->rate = 16;
			if (g->timer) {
				sh_timer_op(g->timer, 1, g->rate);
				sh_timer_op(g->timer, 2, 0);
				sh_timer_op(g->timer, 5, 0);
			}
		}
		break;
	case SH_CL_CONTINUE:
		// 0x0603F25E: 1 -> the timer ran out (0x0603F1A6): state 1 on the
		// same board with the restart's HUD; a no-moves stop -> state 6,
		// TryAgainBoard (0x06033116). 2 -> sub_06033148, state 8.
		if (result == 1) {
			if (g->timer && sh_timer_op(g->timer, 0, 0) == 0) {
				g->state = SH_CL_PLAY;
				RestartHud(g);
			} else {
				g->state = SH_CL_TRYAGAIN;
				Event(g, SH_EV_TRYAGAIN, 0, -1);
			}
		} else if (result == 2) {
			Event(g, SH_EV_BGM, 0x17, -1);
			Event(g, SH_EV_GAMEOVER, 0, -1);
			g->state = SH_CL_DONE;
		}
		break;
	case SH_CL_TRYAGAIN:
		// 0x0603F38E: -1 -> state 5, ContinueBoard again (sub_060330F0);
		// 1 -> state 0 with the same deal (0x0603F274); 2 -> state 0 with a
		// new deal (0x0603F2F8, sub_0604026C); both with the restart's HUD
		// and +0x59 (draw the board).
		if (result == -1) {
			g->state = SH_CL_CONTINUE;
			Event(g, SH_EV_BGM, 0x1A, -1);
			Event(g, SH_EV_CONTINUE, 0, -1);
		} else if (result == 1 || result == 2) {
			g->state = SH_CL_BUILDUP;
			if (result == 1)
				SameDeal(g);
			else {
				sh_board_deal(&g->board, g->layout, g->rng, g->shuffle_option);
				memset(g->board.cell, 0, sizeof g->board.cell);
				g->board.left = 0;
				g->build_i = SH_GRID_ORIGIN;
				g->placed = 0;
			}
			g->hint_req = 0;
			g->hint_lit = 0;
			g->undo_req = 0;
			g->snapshots = 0;
			RestartHud(g);
			Event(g, SH_EV_RESTART, result, -1);
		}
		break;
	default:
		break;
	}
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
		Picks(g, in);
		// sub_06041270: the cancel button clears the player's own selection
		// (SFX 0x1B, message off; re-light if hints are lit).
		if (in->cancel == 0 && !g->undo_req && g->board.player[0].selected) {
			sh_board_cancel(&g->board, &g->board.player[0]);
			Event(g, SH_EV_SE, 0x1B, -1);
			Event(g, SH_EV_MESSAGE, (uint8_t) -1, 0);
			if (g->hint_lit)
				g->hint_req = 1;
		}
		HintRequest(g);
		Undo(g);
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
		// The drawer (sub_0603F962, a later task in the same pool) runs
		// after the body every frame: a pick's own frame is the first of
		// its tile's eleven counted frames (verified against the original
		// in Great Wall, docs/greatwall.md 2).
		Animate(g);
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
		// 300 frames, then ContinueBoard (state 5; sub_060330F0: BGM 0x1A
		// and the board, whose result comes through sh_classic_board_result).
		if (--g->countdown <= 0) {
			Event(g, SH_EV_BGM, 0x1A, -1);
			Event(g, SH_EV_CONTINUE, 0, -1);
			g->state = SH_CL_CONTINUE;
		}
		break;
	case SH_CL_RESET:
	case SH_CL_CONTINUE:
	case SH_CL_TRYAGAIN:
		// The boards' tasks run; the mode only polls them.
		break;
	default:
		break;
	}
	// PlCur runs in the Player scope, after the mode (docs/cursor.md).
	sh_cursor_frame(&g->cursor, in, game_frame);
}
