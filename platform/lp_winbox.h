// Shanghai: Triple Threat for the Casio Loopy
// Copyright (C) 2026 Derek Quenneville
// SPDX-License-Identifier: GPL-2.0-or-later
//
// WinBox(2), the free mode's in-game menu (task 0x0603A5E0, registration
// sub_0603A470): three nested columns of plates and
// words opened and closed with the WinBox afterimage trails, driven by
// the player's cursor. Runs inside the game scene (platform/lp_scene_
// classic.c), which supplies the palette lookup, the effects the
// handlers reach into the scene with, and the frame's draw slot.

#ifndef LP_WINBOX_H
#define LP_WINBOX_H

#include <stdint.h>
#include "classic.h"

// What a handler's click does outside the menu (the scene dispatches by
// mode and reloads its art):
enum {
	LP_WB_HINT = 1,       // sub_06039EBA: the mode task lights its hints
	LP_WB_UNDO,           // sub_06039F08: one undo
	LP_WB_SCATTER,        // WaitEveExec(0x18, sub_06039F3A)
	LP_WB_SHUFFLE,        // WaitEveExec(0x10, sub_06039FA8)
	LP_WB_RESTART_STAGE,  // sub_0603A022(arg): stage arg's new deal (the chosen BGM first)
	LP_WB_RESTART_SAME,   // sub_0603A022(-1): the same layout again
	LP_WB_TILESET,        // sub_0603380A(1, arg): the tile set switched to arg
	LP_WB_PICTURE,        // sub_060339C2(1): the picture 0x060A0E61 = arg loaded
	LP_WB_CURSOR_STYLE,   // sub_0604FFEC(2, 5, arg)
	LP_WB_BGM,            // sub_06033D20(arg): the stage-song table's song for arg
	LP_WB_MODE,           // sub_0603348E(0) with 0x0609E5A8 = arg: the game scene reloaded
	LP_WB_SELECT,         // sub_0603348E(1): the select screen
	LP_WB_TITLE,          // sub_0603348E(2): the title
	LP_WB_MESSAGE_OFF     // sub_06033F56(-1, 0)
};
void LP_WinBoxEffect(int what, int arg);           // the scene's

// The scene's palette: the fixed entry nearest a Saturn RGB555 word, and
// the fixed entry nearest palette entry i's colour (i itself when fixed).
uint8_t LP_WinBoxColour(uint16_t sat);
uint8_t LP_WinBoxFixed(uint8_t i);

// sub_0603A470: the record over the game's core (its cursor and counts),
// with the window's crop (the menu's x is shifted LP_WINBOX_DX right and
// the crop taken off).
void LP_WinBoxInit(sh_classic_t *game, int crop_x);

// sub_0603E8A4(2, p): the open request.
void LP_WinBoxOpen(int player);

// sub_0603E8A4(0): 1 while the menu is shown or a column is still
// closing.
int LP_WinBoxBusy(void);

// The body, once a frame after the mode task (the effects fire through
// LP_WinBoxEffect). Then the scene asks whether the menu's picture
// changed since it was last composed -- the rectangle to recompose, in
// the scene's window -- and composes it into its board image within a
// clip: buckets 4, 3, 1 back to front, each LIFO.
void LP_WinBoxFrame(const sh_cursor_in_t *in);
int LP_WinBoxDirty(int *x, int *y, int *w, int *h);
void LP_WinBoxCompose(uint8_t *image, int clip_x0, int clip_y0, int clip_x1, int clip_y1);

// A test hook: the columns' remembered lists preset so the next open
// request reopens the path column 0 -> list k1 of column 1 -> list k2 of
// column 2 (-1 = closed), as a Start-close leaves them.
void LP_WinBoxDebugPath(int k1, int k2);
#ifdef LP_AUTOPILOT
int LP_WinBoxDeepest(void);
int LP_WinBoxRowPoint(int col, int row, int *x, int *y);
#endif

// The column-0 box sits at x 24..103 of the original's 320: 10 px of it
// would fall in the crop, so the whole menu (its boxes, slots and fences)
// sits 10 px further right.
#define LP_WINBOX_DX 10

#endif
