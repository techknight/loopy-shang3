// Shanghai: Triple Threat for the Casio Loopy
// SPDX-License-Identifier: GPL-3.0-or-later

#include "lp_game.h"

lp_game_t lp_game;

void LP_GameRankInsert(void)
{
	lp_rank_t *t = lp_game.rank[lp_game.mode < 3 ? lp_game.mode : 0];
	lp_rank_t e;
	int i;

	e.score = (uint32_t) (lp_game.score < 0 ? 0 : lp_game.score);
	e.stage = (uint16_t) (lp_game.stage + 1);
	e.name[0] = e.name[1] = e.name[2] = e.name[3] = 0;
	// sub_0602E5EA: an insertion from the end; the new entry passes the
	// entries with a smaller score only
	lp_game.new_rank = 0;
	if (t[4].score >= e.score)
		return;
	for (i = 4; i > 0 && t[i - 1].score < e.score; --i)
		t[i] = t[i - 1];
	t[i] = e;
	lp_game.new_rank = (uint8_t) (i + 1);
}

extern uint32_t __scene_link_start __asm("__scene_link_start");
extern uint32_t __scene_link_end __asm("__scene_link_end");

void LP_SceneWipe(void)
{
	uint32_t *p = &__scene_link_start, *e = &__scene_link_end;

	while (p < e)
		*p++ = 0;
}
