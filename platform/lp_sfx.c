// Shanghai: Triple Threat for the Casio Loopy
// Copyright (C) 2026 Derek Quenneville
// SPDX-License-Identifier: GPL-2.0-or-later
//
// See lp_sfx.h.
//

#include "lp_sfx.h"
#include "lp_platform.h"

#include "lps.h"
#include "lps_seq.h"
#include "lps_sfx.h"

#if __has_include("sh_audio.h")
#include "sh_audio.h"
#endif

#include "sh_game.h"
#include "lp_game.h"

#ifndef SH_SFX_BEEP
#define SH_SFX_BEEP 0xFF
#endif

int LP_SoundUp(void);

static unsigned bgm_song = 0xFFFF;

void LP_SfxInit(void)
{
#ifdef SH_HAVE_AUDIO
	if (LP_SoundUp())
		LPS_SfxSetBank(&sh_sfx_bank);
#endif
	bgm_song = 0xFFFF;
}

void LP_SfxPlaySe(unsigned id)
{
#ifdef SH_HAVE_AUDIO
	// PlaySe: nothing unless the SE option 0x060A0D9A is on
	if (!LP_SoundUp() || id >= 84 || !lp_game.option[LP_OPT_SE])
		return;
	if (sh_sfx_index[id] != 0xFF)
		(void) LPS_SfxPlay(sh_sfx_index[id]);
#else
	(void) id;
#endif
}

void LP_SfxPlayBgm(unsigned song)
{
#ifdef SH_HAVE_AUDIO
	if (!LP_SoundUp())
		return;
	// PlayBgm: nothing unless the BGM option 0x060A0D99 is on; StopSeq,
	// then StartSeq -- a song that is already playing restarts, as the
	// original's does.
	if (!lp_game.option[LP_OPT_BGM])
		return;
	LPS_MusicStop();
	if (song < 29) {
		LPS_MusicPlay(&sh_song[song]);
		bgm_song = song;
	} else {
		bgm_song = 0xFFFF;
	}
#else
	(void) song;
	bgm_song = 0xFFFF;
#endif
}

void LP_SfxStopBgm(void)
{
#ifdef SH_HAVE_AUDIO
	if (LP_SoundUp())
		LPS_MusicStop();
#endif
	bgm_song = 0xFFFF;
}

// sub_06033D20(n): n == 0 -> song 0; n == 0x1D -> song 16; otherwise
// tbl[1 + n % 12] of 0x060671AC (sh_stage_song); the free mode's demo /
// Qingdao branches are not the stage game's.
unsigned LP_SfxStageSong(unsigned stage)
{
	if (stage == 0)
		return 0;
	if (stage == 0x1D)
		return 16;
	return sh_stage_song[1 + stage % 12];
}

void LP_SfxBeep(int x)
{
	// The driver's command 07 (seq 7, x = 0..2700): its sound is open; the
	// port plays the warning gesture if the bank
	// has one.
	(void) x;
#ifdef SH_HAVE_AUDIO
	if (LP_SoundUp() && SH_SFX_BEEP != 0xFF)
		(void) LPS_SfxPlay(SH_SFX_BEEP);
#endif
}
