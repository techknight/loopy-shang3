// Shanghai: Triple Threat for the Casio Loopy
// Copyright (C) 2026 Derek Quenneville
// SPDX-License-Identifier: GPL-2.0-or-later
//
// The XN-110's pointer on the screens without the board's hand (the
// title, the select, the options, the map, the ranking, the boards over
// the game): an arrow the screens hit-test their items against. The
// mouse becomes the keys each screen already reads -- hovering moves the
// screen's own highlight, a left click picks, a right click cancels --
// so every screen keeps its own logic (loopy-pbob's and loopy-attorney's
// rule).
//

#ifndef __LP_PTR_H__
#define __LP_PTR_H__

// 1 while a mouse is present: the pointer is shown and read.
int LP_PtrOn(void);

// Once a logic frame, after LP_PadHoldFrame: the pointer follows the
// mouse (half a count a pixel, the remainder kept), clamped to the screen.
void LP_PtrFrame(void);

// The pointer's tip, screen pixels.
int LP_PtrX(void);
int LP_PtrY(void);

// The pointer moved this logic frame: only motion moves a highlight, so a
// pointer at rest does not fight the pad.
int LP_PtrMoved(void);

// The pointer's tip is inside the rectangle (screen pixels).
int LP_PtrIn(int x, int y, int w, int h);

// The arrow into the framebuffer: the last draw before the present.
void LP_PtrDraw(void);

#endif
