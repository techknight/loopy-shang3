# What differs from the Saturn original

This port aims to play exactly like Shanghai: Triple Threat on the Sega
Saturn: the same rules, deals, timings and animations. The Casio Loopy is a
smaller machine, so some things had to change. This is the complete list.
Anything not listed here is meant to be the original's behaviour; if you
find something that differs, it is a bug and worth reporting.

## The screen

- **256 pixels wide instead of 320.** Every piece of art keeps its pixel
  size; the screen shows the middle 256 columns of the Saturn's picture
  and the interface is re-laid out to fit. The tile boards are unaffected
  except on the widest layouts, which lose 4 pixels of face at each side.
  The player label, the help and undo boxes and the MISS counter move in
  from the left edge. The stage-clear banner and stamp keep their
  distance to the nearest edge. The map's frame keeps its ornaments at the
  screen's edges; STAGE and PASSWORD share two rows instead of one, and
  its PRESS START BUTTON TO SELECT STAGE loses the word BUTTON to fit
  inside the frame. The
  free mode's menu opens 10 pixels further right so its first column
  clears the edge. The hand may hang off the right edge so the last
  column of tiles stays in reach.
- **Four pieces of art are narrowed to fit** rather than cut: the
  SHANGHAI logo on the title, the options screen's footer and the
  ending's certificate are resampled; the ending's credits lose, in each
  line, the columns their letters miss most (one near every seventh), so
  the text stays whole; the history's years then sit one character in
  from the left edge, clear of a CRT's overscan.
- **240 lines**, as the original.
- The Saturn's backup-memory screen before the title is not shown; the
  Loopy has one save device.

## Before the game

- **A Sticker Shock screen at power-on.** This is the port's own: before the
  title, the screen fades in to the Sticker Shock event's mark, its name and
  its address (loopystickershock.com), with the build's version at the lower
  right, holds two seconds and fades out. The version is the newest `vX.Y`
  tag in the repository's history (v0.0 before the first). `SPLASH=0` at
  build time leaves it out.

## Players and modes

- **Single player only.** Every two-player mode on the Saturn is
  simultaneous (two cursors on one board), and the Loopy has one
  controller port. The select screen therefore always looks as the
  Saturn's does with one pad plugged in: Golden Tile (a two-player-only
  game) is greyed out, 2 PLAYERS is shown unavailable on the players
  plate, and Qingdao (each game's two-player rules) cannot be chosen;
  picking any of them plays the Saturn's refusal sound. The attract demo
  shows Classic in Golden Tile's turn.
- The Saturn's X, Y and Z buttons had shortcuts to the hint, undo and
  reset boxes; the Loopy pad has no such buttons. The options screen's
  reset gesture is L + R + D, and its footer says so. CONTROL SETUP shows
  one player's panel, centred, listing the Loopy's buttons (A, B, C, L,
  R) instead of both players' Saturn pads.
- **The XN-110 mouse works every screen.** The Saturn's mouse has three
  buttons and Start; the Loopy's has two. On the board the hand is the
  original's mouse cursor: the left button picks, the right button
  cancels a selection, and with nothing selected the right button is
  Start (the pause, the free mode's menu). In the stage game a PAUSE
  button, the pause board's own title, sits at the lower right while a
  mouse is plugged in. Elsewhere an arrow pointer
  stands in for the pad: the item under it lights, a left click picks
  it, a right click backs out. On the title a click counts as Start; on
  the map the right button opens the stage select, where a click on a
  stage's point chooses it; in the name entry moving the mouse sideways
  changes the letter.
- The options screen's AUDIO setting has no effect: the synth is mono.

## Sound

- The Saturn plays sampled sound effects. The Loopy's synth cannot play
  samples, so each of the 84 effects is stood in for by a short synth
  gesture written for this port.
- The music is the original's sequences played on the Loopy's built-in
  instruments, mapped by hand from the Saturn's tone bank. Its synth has
  four channels with limited polyphony, so dense passages lose notes.

## Colour and effects

- **One 256-colour palette per screen.** The Saturn draws its sprites and
  backgrounds from separate palettes; here they share one. The board's
  interface art is quantised to 96 colours, the tiles are exact, and each
  stage's photograph keeps 64 entries, so smooth skies may show slight
  banding, most visibly under the play-time tint.
- **Selected and hinted tiles** are tinted with one flat colour instead of
  the Saturn's shimmering gradient; the colour is the gradient's average.
- **Tile shadows are not drawn** for now. The Saturn halves the
  brightness of what lies beneath each tile's shadow; a build with
  `SHADOWS=1` darkens those pixels to the nearest colour of half the
  brightness.
- **Fades that blend layers** on the Saturn (the stage's name board as the
  game begins, the HUD at a stage clear, the bonus game's cards and miss
  counter, the ending's congratulation and credits) are dissolves here: a growing dot pattern over the same number
  of frames. The stamp's five ghost images during its flight are omitted.
- **The bonus game's** title shading and the claimed card's tint are baked
  into the art; its corner glow is omitted.
- **The title's photograph** is quantised to 209 colours.
- **The free mode's menu**: the trails that the Saturn animates when a
  column opens or closes are off (the menu opens at once), and the row
  highlight's shading is drawn in 32 steps across from the screen's
  palette.

## Timing and motion

- Everything runs at the original's 60 frames a second and frame counts.
  Two things can show fewer frames than they compute on the console: the
  tile flights of the free mode's "Show what's left" and "Shuffle tiles",
  which redraw every tile, keep their duration by the clock and draw as
  many frames as the machine can.
- Great Wall's bounce on a landing shifts the whole display for a frame
  or two; the Saturn shifts the tiles alone.
