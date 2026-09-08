// Shanghai: Triple Threat for the Casio Loopy
// SPDX-License-Identifier: GPL-3.0-or-later

#include "lp_game.h"

lp_game_t lp_game;

extern uint32_t __scene_link_start __asm("__scene_link_start");
extern uint32_t __scene_link_end __asm("__scene_link_end");

void LP_SceneWipe(void)
{
	uint32_t *p = &__scene_link_start, *e = &__scene_link_end;

	while (p < e)
		*p++ = 0;
}
