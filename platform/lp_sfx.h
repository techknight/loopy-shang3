//
// Shanghai: Triple Threat for the Casio Loopy
//
// The original's sound commands (RE notes audio_engine: PlayBgm
// sub_0602204E, PlaySe sub_06022078, the stage-song table of
// sub_06033D20) on the Loopy's synth through loopy-soundlib, from the
// tables tools/sh_audio.py bakes into src/sh_gen/sh_audio.h (songs from
// the driver's sequences, effects as synth gestures: SFX=gestures,
// RE notes assets). Without that header every call is a no-op, so the
// port builds before the audio lands.
//

#ifndef LP_SFX_H
#define LP_SFX_H

#include <stdint.h>

void LP_SfxInit(void);

// PlaySe(id): the original's effect ids (RE notes audio_engine section 4).
void LP_SfxPlaySe(unsigned id);

// PlayBgm(song): the driver's sequence 0..28; anything else stops the music.
void LP_SfxPlayBgm(unsigned song);
void LP_SfxStopBgm(void);

// sub_06033D20(n): the stage-song table 0x060671AC -> the song for stage n.
unsigned LP_SfxStageSong(unsigned stage);

// The Timer's warning beep sub_060AB910(7, x) (RE notes hud_timer).
void LP_SfxBeep(int x);

#endif
