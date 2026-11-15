// Shanghai: Triple Threat for the Casio Loopy
// Copyright (C) 2026 Derek Quenneville
// SPDX-License-Identifier: GPL-2.0-or-later
//
// The PROFILE=1 build's frame-time log (lp_prof.c): every presented frame
// timed by phase and filed into the cartridge's SRAM, for a console
// session to be played, the save dumped and read with tools/shprof.py.
// In any other build every call here compiles to nothing.
//

#ifndef __LP_PROF_H__
#define __LP_PROF_H__

#include <stdint.h>

// What is running: the scene chain's scenes, the board scene by mode.
enum {
	LP_PS_BOOT,        // the start-up and the Sticker Shock splash
	LP_PS_TITLE,
	LP_PS_SELECT,
	LP_PS_MAP,
	LP_PS_CLASSIC,
	LP_PS_GREATWALL,
	LP_PS_BEIJING,
	LP_PS_DEMO,
	LP_PS_RANK,
	LP_PS_END,
	LP_PS_CONFIG,
	LP_PS_GALLERY,
	LP_PS_N
};

// Where a frame's time goes. A scene closes a phase with LP_ProfMark;
// what it leaves unmarked before the blit counts as DRAW.
enum {
	LP_PH_LOGIC,       // the game's frame(s): input, rules, timers, fades
	LP_PH_COMPOSE,     // the board image recomposed (timed inside, wherever it runs)
	LP_PH_PALETTE,     // palettes and colour tables rebuilt (timed inside)
	LP_PH_CLEAR,       // LP_FbClear: the backdrop restored under last frame's draws
	LP_PH_SCROLL,      // a pan's copy (the map's column, the title's rows)
	LP_PH_DRAW,        // the frame's draws and compositions
	LP_PH_BLIT,        // the DMA of the frame into the back page
	LP_PH_WAIT,        // bios_vsync(): waiting for the field (reads low on the console)
	LP_PH_FLIP,        // the flip and the publish in the blank
	LP_PH_PROF,        // the profiler's own bookkeeping and SRAM writes
	LP_PH_N
};

// What the frame was doing; any number at once.
#define LP_PF_MOVE     0x0001u   // the hand or a cursor moved
#define LP_PF_COMPOSE  0x0002u   // the board image was recomposed
#define LP_PF_MESSAGE  0x0004u   // a message is up on the board
#define LP_PF_MENU     0x0008u   // a menu or a board (pause, continue...) is up
#define LP_PF_FADE     0x0010u   // a palette fade is running
#define LP_PF_BUILDUP  0x0020u   // the deal's build-up
#define LP_PF_OVER     0x0040u   // the game over letters
#define LP_PF_BONUS    0x0080u   // the bonus game
#define LP_PF_CLEAR    0x0100u   // the stage clear
#define LP_PF_FLIGHT   0x0200u   // tiles in flight (shuffle, scatter, show what's left)
#define LP_PF_SCROLL   0x0400u   // a pan moved this frame
#define LP_PF_SKIP     0x0800u   // a logic frame ran without a draw (a flight catching up)

#ifdef LP_PROFILE
void LP_ProfInit(void);
// A scene starts: closes the window, and the next frame counts as its load.
void LP_ProfScene(unsigned scene);
// The time since the last mark belongs to `phase`.
void LP_ProfMark(unsigned phase);
// A stretch timed from inside, e.g. a function's body: its time goes to
// `phase` and is taken out of whichever phase the next mark closes.
// Nested pairs count once, as the outermost's phase.
void LP_ProfSubBegin(void);
void LP_ProfSubEnd(unsigned phase);
// One logic frame (a game frame) ran.
void LP_ProfStep(void);
// The flip is done: the frame is filed (lp_video.c).
void LP_ProfFrame(void);
extern uint16_t lp_prof_flags;
#define LP_PROF_FLAG(f) (lp_prof_flags |= (uint16_t) (f))
#else
#define LP_ProfInit() ((void) 0)
#define LP_ProfScene(s) ((void) 0)
#define LP_ProfMark(p) ((void) 0)
#define LP_ProfSubBegin() ((void) 0)
#define LP_ProfSubEnd(p) ((void) 0)
#define LP_ProfStep() ((void) 0)
#define LP_ProfFrame() ((void) 0)
#define LP_PROF_FLAG(f) ((void) 0)
#endif

#endif
