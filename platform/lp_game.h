// Shanghai: Triple Threat for the Casio Loopy
// SPDX-License-Identifier: GPL-3.0-or-later
//
// The game's globals that outlive a scene (the original's 0x0609E5xx /
// 0x060A0xxx words), the scene chain, and the scene RAM overlay: every
// scene's statics share one region (tools/loopy.ld), wiped on entry.

#ifndef LP_GAME_H
#define LP_GAME_H

#include <stdint.h>
#include "rng.h"

typedef struct {
	uint8_t mode;          // 0x0609E5A8: 0 Classic, 1 Greatwall, 2 Beijing, 3 Qingdao
	uint8_t free_mode;     // 0x0609E5B0
	uint8_t title_from;    // TitleMain's argument: 0 from power-on, n = back to item n - 1
	uint8_t reentered;     // 0x0609E59D: the free mode re-entered
	uint8_t game_over;     // GameMain +0x67
	uint16_t stage;        // 0x0609E5B8: the stage index 0..29
	uint16_t furthest[4];  // 0x060A0E58[mode]: the furthest stage reached
	int32_t score;         // the P1 score carried from stage to stage
	sh_rng_t rng;          // the game's one generator (sub_06024188)
} lp_game_t;

extern lp_game_t lp_game;

// What a scene returns: the scene to run next.
enum {
	LP_NEXT_HALT = 0,      // stay on the last frame (a scene not ported yet)
	LP_NEXT_CLASSIC,       // GameMain (sub_06032494)
	LP_NEXT_MAP,           // MapMain (sub_0602FA88)
	LP_NEXT_GALLERY,
	LP_NEXT_TITLE,         // TitleMain (sub_0602B22C)
	LP_NEXT_SELECT,        // SelMain (sub_0602E8D2): not ported, the stage game for now
	LP_NEXT_CONFIG         // ConfMain (sub_0602C586): not ported, back to the title
};

int LP_SceneClassic(void);
int LP_SceneMap(void);
int LP_SceneGallery(void);
int LP_SceneTitle(void);

// Zero the scene overlay before a scene starts.
void LP_SceneWipe(void);

#endif
