// Shanghai: Triple Threat for the Casio Loopy
// Copyright (C) 2026 Derek Quenneville
// SPDX-License-Identifier: GPL-2.0-or-later

#include <string.h>
#include "lp_game.h"
#include "lp_save.h"
#include "save.h"
#include "sh_assets.h"
#include "sh_game.h"

lp_game_t lp_game;

// The five areas in the table 0x06065DDC's order.
static void Pack(uint8_t *rec)
{
	int m, i;

	memset(rec, 0, SH_SAVE_SIZE);
	memcpy(rec + SH_SAVE_OFF_OPTION, lp_game.option, SH_SAVE_OPTIONS);
	for (m = 0; m < 3; ++m) {
		for (i = 0; i < 5; ++i) {
			const lp_rank_t *e = &lp_game.rank[m][i];
			uint8_t *p = rec + SH_SAVE_OFF_RANK + (m * 5 + i) * SH_SAVE_RANK_ENTRY;

			p[0] = (uint8_t) (e->score >> 24);
			p[1] = (uint8_t) (e->score >> 16);
			p[2] = (uint8_t) (e->score >> 8);
			p[3] = (uint8_t) e->score;
			memcpy(p + 4, e->name, 4);
			p[8] = (uint8_t) (e->stage >> 8);
			p[9] = (uint8_t) e->stage;
			p[10] = e->player;
		}
	}
	for (m = 0; m < 4; ++m) {
		rec[SH_SAVE_OFF_FURTHEST + m * 2] = (uint8_t) (lp_game.furthest[m] >> 8);
		rec[SH_SAVE_OFF_FURTHEST + m * 2 + 1] = (uint8_t) lp_game.furthest[m];
	}
	rec[SH_SAVE_OFF_FREE] = (uint8_t) lp_game.bgm_choice;
	rec[SH_SAVE_OFF_FREE + 1] = lp_game.free_pic;
	memcpy(rec + SH_SAVE_OFF_FREE + 2, lp_game.free_stage, 4);
	rec[SH_SAVE_OFF_FREE + 6] = lp_game.free_sel;
}

static void Unpack(const uint8_t *rec)
{
	int m, i;

	lp_game.save_crc = (uint16_t) ((rec[0] << 8) | rec[1]);
	memcpy(lp_game.option, rec + SH_SAVE_OFF_OPTION, SH_SAVE_OPTIONS);
	for (m = 0; m < 3; ++m) {
		for (i = 0; i < 5; ++i) {
			lp_rank_t *e = &lp_game.rank[m][i];
			const uint8_t *p = rec + SH_SAVE_OFF_RANK + (m * 5 + i) * SH_SAVE_RANK_ENTRY;

			e->score = ((uint32_t) p[0] << 24) | ((uint32_t) p[1] << 16) |
			           ((uint32_t) p[2] << 8) | p[3];
			memcpy(e->name, p + 4, 4);
			e->stage = (uint16_t) ((p[8] << 8) | p[9]);
			e->player = p[10];
		}
	}
	for (m = 0; m < 4; ++m)
		lp_game.furthest[m] = (uint16_t) ((rec[SH_SAVE_OFF_FURTHEST + m * 2] << 8) |
		                                  rec[SH_SAVE_OFF_FURTHEST + m * 2 + 1]);
	lp_game.bgm_choice = (int8_t) rec[SH_SAVE_OFF_FREE];
	lp_game.free_pic = rec[SH_SAVE_OFF_FREE + 1];
	memcpy(lp_game.free_stage, rec + SH_SAVE_OFF_FREE + 2, 4);
	lp_game.free_sel = rec[SH_SAVE_OFF_FREE + 6];
}

// sub_0602292C: the areas zeroed, the ranking tables from 0x06072928
// (sub_0602E794), the options from sub_0602D45C, the CRC of that.
void LP_GameDefaults(void)
{
	uint8_t rec[SH_SAVE_SIZE];
	int n;

	memset(lp_game.option, 0, sizeof lp_game.option);
	memset(lp_game.rank, 0, sizeof lp_game.rank);
	memset(lp_game.furthest, 0, sizeof lp_game.furthest);
	lp_game.bgm_choice = 0;
	lp_game.free_pic = 0;
	memset(lp_game.free_stage, 0, sizeof lp_game.free_stage);
	lp_game.free_sel = 0;
	for (n = 0; n < 15; ++n) {
		lp_game.rank[n / 5][n % 5].score = sh_rank_default[n / 5][n % 5].score;
		lp_game.rank[n / 5][n % 5].stage = sh_rank_default[n / 5][n % 5].stage;
		memcpy(lp_game.rank[n / 5][n % 5].name, sh_rank_default[n / 5][n % 5].name, 4);
	}
	lp_game.option[LP_OPT_SHUFFLE] = 2;
	lp_game.option[LP_OPT_TIME] = 2;
	lp_game.option[LP_OPT_ANIM] = 1;
	lp_game.option[LP_OPT_BOXES] = 1;
	lp_game.option[LP_OPT_BGM] = 1;
	lp_game.option[LP_OPT_SE] = 1;
	// the BIOS's stereo setting (0x060A0ECC, bit 9 of the system word): 0
	// on the probed machine, shown as STEREO by the options screen
	lp_game.option[LP_OPT_STEREO] = 0;
	Pack(rec);
	lp_game.save_crc = sh_save_crc(rec);
}

void LP_GameSaveLoad(void)
{
	uint8_t rec[SH_SAVE_SIZE];

	LP_GameDefaults();
	if (LP_SaveRead(LP_SAVE_OFF_RECORD, rec, SH_SAVE_SIZE)) {
		// the record read back: taken when its CRC word matches
		if (sh_save_crc(rec) == (uint16_t) ((rec[0] << 8) | rec[1]))
			Unpack(rec);
		return;
	}
	// no record: the defaults written (sub_0602299C's write branch)
	Pack(rec);
	rec[0] = (uint8_t) (lp_game.save_crc >> 8);
	rec[1] = (uint8_t) lp_game.save_crc;
	LP_SaveWrite(LP_SAVE_OFF_RECORD, rec, SH_SAVE_SIZE);
}

void LP_GameSaveStore(void)
{
	uint8_t rec[SH_SAVE_SIZE];
	uint16_t crc;

	Pack(rec);
	crc = sh_save_crc(rec);
	if (crc == lp_game.save_crc)
		return;
	lp_game.save_crc = crc;
	rec[0] = (uint8_t) (crc >> 8);
	rec[1] = (uint8_t) crc;
	LP_SaveWrite(LP_SAVE_OFF_RECORD, rec, SH_SAVE_SIZE);
}

void LP_GameRankInsert(void)
{
	lp_rank_t *t = lp_game.rank[lp_game.mode < 3 ? lp_game.mode : 0];
	lp_rank_t e;
	int i;

	e.score = (uint32_t) (lp_game.score < 0 ? 0 : lp_game.score);
	e.stage = (uint16_t) (lp_game.stage + 1);
	e.name[0] = e.name[1] = e.name[2] = e.name[3] = 0;
	e.player = 0xFF;
	// every entry's player byte to 0xFF first (the new one carries its
	// pad until sub_0602E734 finds it and marks it 0xFF as well)
	for (i = 0; i < 5; ++i)
		t[i].player = 0xFF;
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
