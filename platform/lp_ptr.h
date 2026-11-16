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

// The arrow into the framebuffer: the last draw before the present. It
// keeps the pixels it covers.
void LP_PtrDraw(void);

// For a screen that draws only when it changes: the arrow's old pixels
// back and the arrow drawn where the pointer is now -- no redraw of the
// screen for a move. LP_PtrForget after a redraw (the kept pixels are
// gone); LP_PtrDrawnAt is where it was last drawn (-1 none), to compare.
void LP_PtrMove(void);
void LP_PtrForget(void);
int LP_PtrDrawnAt(void);

#endif
