// Shanghai: Triple Threat for the Casio Loopy
// Copyright (C) 2026 Derek Quenneville
// SPDX-License-Identifier: GPL-2.0-or-later
//
// The game's globals that outlive a scene (the original's 0x0609E5xx /
// 0x060A0xxx words), the scene chain, and the scene RAM overlay: every
// scene's statics share one region (tools/loopy.ld), wiped on entry.

#ifndef LP_GAME_H
#define LP_GAME_H

#include <stdint.h>
#include "rng.h"

// A ranking entry (0x060A0DA4 + mode * 0x3C, five a mode):
// the score, the stage reached + 1 (0x1F = all cleared),
// the name (three characters, empty until RankNaming writes it).
typedef struct {
	uint32_t score;
	uint16_t stage;
	char name[4];
	uint8_t player;        // 0 in the defaults; 0xFF once sub_0603360C has run on the table
} lp_rank_t;

// The option bytes 0x060A0D95..A1 (sub_0602D45C's defaults; ConfMain and
// the in-game boxes change them).
enum {
	LP_OPT_SHUFFLE = 0,    // 0x060A0D95 shuffle strength (2)
	LP_OPT_TIME = 1,       // 0x060A0D96 time limit (2 = three minutes, 5 = none)
	LP_OPT_ANIM = 2,       // 0x060A0D97 special-tile animations (1)
	LP_OPT_BOXES = 3,      // 0x060A0D98 the help/undo boxes exist (1)
	LP_OPT_BGM = 4,        // 0x060A0D99 (1)
	LP_OPT_SE = 5,         // 0x060A0D9A (1)
	LP_OPT_STEREO = 6,     // 0x060A0D9B (the BIOS's system setting, 0x060A0ECC)
	LP_OPT_TILESET = 9,    // 0x060A0D9E 0..2
	LP_OPT_CURSOR = 10,    // 0x060A0D9F the cursor style 0..2
	LP_OPT_KEYS_P1 = 11,   // 0x060A0DA0
	LP_OPT_KEYS_P2 = 12    // 0x060A0DA1
};

typedef struct {
	uint8_t mode;          // 0x0609E5A8: 0 Classic, 1 Greatwall, 2 Beijing, 3 Qingdao
	uint8_t free_mode;     // 0x0609E5B0
	uint8_t title_from;    // TitleMain's argument: 0 from power-on, n = back to item n - 1
	uint8_t reentered;     // 0x0609E59D: the free mode re-entered
	uint8_t game_over;     // GameMain +0x67
	uint16_t stage;        // 0x0609E5B8: the stage index 0..29
	uint16_t furthest[4];  // 0x060A0E58[mode]: the furthest stage reached
	int32_t score;         // the P1 score carried from stage to stage (0x060A24B4)
	uint8_t help, back;    // the HELP / BACK stocks carried likewise (0x060A24B8 / BA)
	int32_t top;           // the TOP score carried likewise (0x060A24C4)
	uint8_t carried;       // these hold a game's values (else the first stage's reset)
	sh_rng_t rng;          // the game's one generator (sub_06024188)
	lp_rank_t rank[3][5];  // the ranking tables 0x060A0DA4 (saved)
	uint8_t new_rank;      // 0x0609E4BB: the rank + 1 of the game's new entry, 0 = none
	uint8_t option[13];    // 0x060A0D95..A1 (saved)
	int8_t bgm_choice;     // 0x060A0E60: the BGM chosen in the settings box, -1 = none (saved)
	uint8_t free_pic;      // 0x060A0E61: the free mode's picture (saved)
	uint8_t free_stage[4]; // 0x060A0E62[mode]: the free mode's chosen stage (saved)
	uint8_t free_sel;      // 0x060A0E66: the free mode's mode (saved)
	uint16_t save_crc;     // 0x060A24B0: the CRC of the record last loaded or stored
	uint8_t conf_item;     // 0x060A0ED8: the options screen's item, kept across visits
	uint8_t demo;          // 0x0609E59E: the attract demo is running
	uint16_t demo_count;   // 0x0609E5A2: demos shown; picks the demo's tile set and cursor style
} lp_game_t;

// sub_0602292C: every saved area back to the defaults (the options
// screen's reset gesture; the boot before the record is read).
void LP_GameDefaults(void);

// sub_0602299C at boot: the saved areas zeroed, the ranking and option
// defaults, then the SRAM record if it carries a good CRC; a cartridge
// without one gets the defaults written (the original creates
// SHANG_TH_01 at once when the backup device lacks it).
void LP_GameSaveLoad(void);

// sub_06022B00 (TitleMain's registration, the option boxes): the record
// packed and written when its CRC differs from the last one.
void LP_GameSaveStore(void);

// sub_0603360C at the game over: the entry {score, stage + 1} inserted
// into the mode's table (descending, below equal scores); the rank + 1
// it landed at (0 = none) into new_rank.
void LP_GameRankInsert(void);

extern lp_game_t lp_game;

// What a scene returns: the scene to run next.
enum {
	LP_NEXT_HALT = 0,      // stay on the last frame (a scene not ported yet)
	LP_NEXT_CLASSIC,       // GameMain (sub_06032494)
	LP_NEXT_MAP,           // MapMain (sub_0602FA88)
	LP_NEXT_GALLERY,
	LP_NEXT_TITLE,         // TitleMain (sub_0602B22C)
	LP_NEXT_SELECT,        // SelMain (sub_0602E8D2)
	LP_NEXT_CONFIG,        // ConfMain (sub_0602C586)
	LP_NEXT_RANK,          // RankMain (sub_0602D9EC(1)) after a game over
	LP_NEXT_END,           // EndMain (sub_06030A84) after the last stage
	LP_NEXT_DEMO           // DemoMain (sub_0602D4BC): the attract, GameMain under the demo flag
};

int LP_SceneClassic(void);
int LP_SceneMap(void);
int LP_SceneGallery(void);
int LP_SceneTitle(void);
int LP_SceneSelect(void);
int LP_SceneRank(void);
int LP_SceneEnd(void);
int LP_SceneConfig(void);

// Zero the scene overlay before a scene starts.
void LP_SceneWipe(void);

#endif
