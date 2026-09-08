# Hints and undo in Classic (`sub_060408A0`, `sub_060409BC`, `sub_06040A30`, `sub_06040AF4`, `sub_06040D5C`)

Read from the Classic task 0x0603EDB0 (stage body `sub_0603EE34`, free-mode
body `sub_0603F470`) and the disassembly (build/a00.lst); Ghidra's output
was used only where the listing agrees. Work-area offsets are relative to
the Classic work area (`docs/game.md`, "The Classic work area"); the cell
grid is at +0x5B (4 bytes per cell, addressed as +0xEB + 4*i), the tile
records at +0x3DF8 (12 bytes per face f, record f-1), the player blocks at
+0x9AD4 / +0x9AE0 (+0 input struct, +4 hold counters, +8 player, +9 selected
face). "inferred" marks a reading not confirmed twice.

## Overview

- A **hint** lights every free tile whose kind has at least two free
  tiles (state 0x40; bit 2 when the tile is, or matches, a selection). It is
  requested by writing 1 to the request byte +0x53 and served by
  `sub_0604083E` in the same frame, before the board is drawn. Hints stay
  lit until a pair is removed (+0x53 = 2 -> `sub_060409BC` clears them) or an
  undo restores the board; selecting or cancelling while they are lit
  re-lights them (+0x53 = 1). The HelpBox count is consumed only by the box
  click (`sub_06034CF6(p, 3, -1)`, SFX 0xB); an empty box gives SFX 0x2E.
- An **undo** pops the snapshot pushed by the last match (`sub_06040A30`,
  300 bytes per match at +0x44B8) and puts both tiles back in the same frame
  as the click (no animation, no extra sound): `sub_06040AF4` runs when the
  countdown byte +0x56 is nonzero. +0x56 = 1 is the box click / free-mode
  menu; +0x56 = 0x48 (the time-out continue and a debug key) rewinds one
  snapshot **per frame** until the snapshots run out.
- Per frame in state 1 (0x0603EF2C..0x0603EFC8): timer stop/start by
  +0x9AF3; Start -> pause; for each connected player `sub_06040C5C`
  (pick / cancel / X-Y-Z shortcuts); `sub_0604083E` (hint request);
  `sub_06040AF4` (undo countdown); `sub_06040786` (win / no-move test). The
  drawer (`sub_0603F962`, from the list walk `sub_0603F8D4`) runs later in
  the frame and rewrites +0x9AF3. A hint request and an undo made by a
  click are therefore both visible on the very frame of the click.

| Offset | Type | Meaning |
|---|---|---|
| +0x53 | u8 | hint request: 1 = light (served when +0x9AF3 == 0, else kept pending), 2 = clear; any other value is reset to 0 each frame |
| +0x54 | u8 | hints are lit (set by `sub_060408A0`, cleared by `sub_060409BC`, the undo restore, the scatter) |
| +0x56 | u8 | undo countdown: 1 = one undo now; 0x48 = rewind everything; while nonzero `sub_06040C5C` returns at once (no picks, no cancel, no shortcuts) |
| +0x57 | u8 | snapshots pushed (undo depth); cleared with +0x53/+0x54 at every deal (0x0603EEEC..EEF6 stage, 0x0603F55C..F564 free) |
| +0x9A38 | u8[36] | per-kind free counts (the first 144 bytes are zeroed by the hint) |
| +0x9918 | u16[145] | free list from `sub_06040480`, -1 terminated |
| +0x44B8 | 300 x n | snapshots, n = +0x57 (see `sub_06040A30`) |
| +0x9AF3 | u8 | a tile is dying: the drawer clears it at 0x0603F8FE and sets it (0x0603FA96) for every tile with `(state & 0x38) == 8`. It blocks the box clicks and the pending hint, **not** the tile picks |
| +0x9AF5 | u8 | visibility bits stale (edge recompute) |
| +0x9ADD / +0x9AE9 | u8 | P1 / P2 selected face (player block +9) |
| input +0x14 | u8 | pick feedback: 1 accepted, 0 rejected (`docs/cursor.md`) |

## 1. Lighting the hints: `sub_060408A0(work)`

```
zero 144 bytes at +0x9A38                       ; 0x060408BE (48 x 3 bytes)
n = sub_06040480(work)                          ; free list at +0x9918, count n
for i in 0..n-1:                                ; 0x060408F0
    cell = +0xEB + 4*list[i]
    counts[(cell.face - 1) >> 2] += 1           ; u8 at +0x9A38 + kind
for i in 0..n-1:                                ; 0x06040928
    cell = +0xEB + 4*list[i] ; kind = (cell.face - 1) >> 2
    if counts[kind] < 2: continue
    if cell.state & 0x80:                       ; a selected tile
        cell.state |= 0x04                      ; 0x84 / 0xC4
    else:
        cell.state = 0x40                       ; replaces 0x40/0x44 as well
        for p in 0..1:                          ; 0x06040978, +0x9ADD + 12*p
            sel = player[p].selected_face
            if (sel - 1) >> 2 == kind:          ; sel == 0 gives -1: never
                cell.state |= 0x04              ; 0x44: matches a selection
+0x54 = 1                                       ; even when nothing was lit
```

- `sub_06040480` scans layers 0..4, rows 0..14, columns 0..31 (cell index
  `layer*0x242 + row*0x22 + col`), taking a tile whose face != 0 and whose
  state is not 0x88 / 0xC8 (dying), with the free test of `docs/rules.md`
  (nine cells above empty unless layer 4; left column or right column
  empty, no dying exception). Selected tiles are counted; so are the
  flowers / seasons as one kind each (kinds 34, 35).
- The order does not matter: every qualifying tile is lit in the same
  frame. Nothing is un-lit here: a tile lit earlier and no longer free
  keeps 0x40 until the clear.
- Drawing (`sub_0603F962`, 0x0603F9xx, confirmed): `state >> 6` == 1 (0x40
  or 0x44) selects shading mode 4 with gouraud table **2 when the state is
  exactly 0x40**, table **3 otherwise (0x44)**; 2 (0x80/0x84) table 0; 3
  (0xC0/0xC4) table 1; 0 no tint. So the plain hints and the hints that
  match the player's current selection are two different tints, and a
  selected tile keeps its own tint whether or not it is hint-lit.

## 2. Clearing the hints: `sub_060409BC(work)`

```
for f in 1..144: rec = +0x3DF8 + 12*(f-1)      ; 0x060409D4
    if rec.cell (s16 +8) < 0: continue
    s = cell[rec.cell].state
    if s == 0x40 or s == 0x44: state = 0
    elif s == 0x84: state = 0x80
    elif s == 0xC4: state = 0xC0
    ; 0x88 / 0xC8 and everything else untouched
+0x54 = 0
```

## 3. The request byte +0x53 and `sub_0604083E(work)` (per frame)

```
if +0x53 == 1:
    if +0x9AF3 == 0: sub_060408A0(work); +0x53 = 0     ; else stays 1
else:
    if +0x53 == 2 and +0x54 != 0: sub_060409BC(work)
    +0x53 = 0
```

Writers of +0x53:

| Value | Who | When |
|---|---|---|
| 1 | `sub_06040D5C` 0x06040DC4 | HelpBox click accepted (count consumed) |
| 1 | `sub_06040D5C` 0x06041114 (`if +0x54 != 0`) | a first tile selected while hints are lit: re-light (the new selection gets 0x84/0xC4, matching tiles 0x44) |
| 1 | `sub_06041270` 0x060412CC (`if +0x54 != 0`) | cancel while hints are lit (the cancelled tile goes back to 0x40 if it had bit 2, else 0; then re-light) |
| 1 | `sub_0604191E` | free-mode menu "hint" row (`docs/hud_boxes.md` 4, no count) |
| 1 | stage body 0x0603EE68 | debug flag 0x0609E599 with X held: Right pressed (Left = +0x56 = 1, Up = same deal `sub_0604045C`, Down = +0x56 = 0x48) |
| 2 | `sub_06040D5C` 0x06041214 | a pair matched: hints cleared (the HelpBox is not refunded; after the pair is gone the player must click again) |
| 0 | deal (0x0603EEEC / 0x0603F55C) | with +0x54 and +0x57 |

Hints therefore **persist** across selections and cancels (re-lit each
time, so a tile that became free meanwhile is added) and **do not survive a
match**: the match clears them and a new click costs another hint. They are
also dropped, without the clear routine, by the undo restore (+0x54 = 0,
all restored cells get state 0) and by the free-mode scatter
(`sub_0604158C` 0x0604158E: +0x54 = 0, both selections = 0).

## 4. The HelpBox / BackBox click and the pick precedence: `sub_06040D5C(work, player)`

Called by `sub_06040C5C` only when `+0x56 == 0` and the pick button counter
`sub_06023BE6(p, 0)` is 0 (pressed this frame); any other frame writes
`input+0x14 = 0` (0x06040C9C). Order of tests (0x06040D7C..0x06040E60):

```
if +0x9AF3 != 0: goto TILE                       ; a tile is dying: boxes skipped, picks still taken
if +0x54 == 0:                                   ; HelpBox only while no hints are lit
    if sub_06034CF6(p, 4, 0):                    ; cursor over the help box
        if sub_06034CF6(p, 0) == 0: goto REFUSE  ; empty: SFX 0x2E, +0x14 = 0
        sub_06034CF6(p, 3, -1)                   ; consume: SFX 0xB (the op's own sound)
        +0x53 = 1 ; goto ACCEPT
if +0x57 > 0:                                    ; BackBox and reset only after a match
    if sub_06035272(p, 4, 0):                    ; cursor over the back box
        if sub_06035272(p, 0) == 0: goto REFUSE
        sub_06035272(p, 3, -1)                   ; SFX 0xE
        +0x56 = 1 ; goto ACCEPT                  ; restored later this frame
    if sub_060348BC(p, 0):                       ; cursor over the timer mask (reset)
        sub_060348BC(p, 1); sub_060330BE()
        +0x52 = 4 (ResetBoard); sub_0603443A(0, 5) (timer stop); +0x58 = 1
        input+0x14 = 0 for both players; return
TILE:   hit test and selection (docs/rules.md "Selection flow"):
        miss -> +0x14 = 0, silent
        not free / selected by anyone / dying-but-not-8 -> REFUSE with message sub_06033F56(0, 2)
        dying (state & 0x38 == 8) -> +0x14 = 0, silent
        first selection -> state 0x80|0xC0 (|4 if it was 0x40/0x44), +9 = face,
              if +0x54: +0x53 = 1 ; SFX 0x13 ; ACCEPT
        second, kinds equal -> sub_06040A30 (push) ; states 0x88/0xC8 ; records
              +0 = 0, +11 = points (first) / 0 (second) ; score += points*100 ;
              timer += time*10 ; +9 = 0 ; +0x53 = 2 ; SFX 0x13 ; ACCEPT
        kinds differ -> REFUSE with message (0, 2)
ACCEPT: sub_06033F56(-1, 0) (message off) ; input+0x14 = 1 ; return
REFUSE: sub_06022078(0x2E) ; input+0x14 = 0 ; return
```

Consequences: while hints are lit the HelpBox is dead (the click falls
through to the tile test and misses silently); before the first match the
BackBox and the reset button are dead the same way; a dying tile anywhere
(12 frames after a match) blocks every box but not the tile picks, so two
pairs can be removed within 12 frames (`docs/rules.md` step 1 is wrong in
saying +0x9AF3 blocks the pick: 0x06040D84 branches straight to the hit
test). The box clicks do not touch the selection: a selected tile stays
selected through a hint; an undo clears it.

Shortcuts and debug in `sub_06040C5C` (0x06040C9E..0x06040D3C), only on
frames where the pick counter is negative (button up) and cancel was
tested: with 0x0609E599 == 0, the X / Y / Z counters at hold block +0x12 /
+0x14 / +0x16 == 0 (pressed this frame) call `sub_06034CF6(p, 5, 0)` /
`sub_06035272(p, 5, 0)` / `sub_060348BC(p, 3)`: op 5 flies the cursor onto
the box's last filled pip with SFX 0x32 (`docs/hud_boxes.md` 2) and nothing
is consumed; the pick over the box then does. With the debug flag set both
boxes are refilled (op 2) every such frame instead.

Sounds: 0xB HelpBox add/consume, 0xE BackBox add/consume, 0x32 the op-5
slide, 0x2E refused (empty box, mismatch, tile not free), 0x13 tile
accepted (selection or match), 0x1B cancel (`sub_06041270`, with message
off). The undo restore itself is silent.

## 5. Pushing a snapshot: `sub_06040A30(work)` (called once per match, before the pair's states change)

Record n = +0x57 at `+0x44B8 + 300*n`:

| Offset | Type | Meaning |
|---|---|---|
| +0x000 | s16[144] | per face f (1..144): the cell index (record +8) if the tile is on the board and not dying (`state & 8 == 0`), else -1 |
| +0x120 | u32 | P1 score `sub_060356F8(0, 0)` |
| +0x124 | u32 | P2 score `sub_060356F8(1, 0)` |
| +0x128 | u32 | top score `sub_060358A4(0)` |

Then `+0x57 += 1`. No limit is checked: the offset arithmetic is a signed
16-bit multiply (0x06040A48 `muls.w`, `exts.w`), good for n <= 109, and a
deal has at most 72 matches, whose 72 x 300 = 0x5460 bytes end exactly at
the free list (+0x9918). The pair being matched is still recorded with its
cells (the caller sets 0x88/0xC8 afterwards); a pair still dying from a
match less than 12 frames earlier is recorded as -1, so undoing the later
match never brings the earlier pair back -- the earlier snapshot does.
Nothing else is saved: the timer, the hint marks, the selection and the
HelpBox / BackBox counts are not part of the snapshot.

## 6. Restoring: `sub_06040AF4(work)` (per frame)

```
if +0x56 == 0: return
+0x56 -= 1
if +0x57 == 0: +0x56 = 0; return                ; nothing to undo: countdown cancelled
+0x57 -= 1 ; snap = +0x44B8 + 300 * +0x57
left = 0
for f in 1..144:                                 ; 0x06040B6C
    c = snap[f-1] ; if c < 0: continue
    cell[c] = { state 0, face f, +2 0, +3 f }    ; both branches identical
    rec(f).cell (+8) = c ; rec(f).points (+11) = 0 ; left += 1
    ; rec +0 (death counter) and +10 (visibility) are left alone
+0x5A = left                                     ; tiles on the board
s = sub_060356F8(0, 0); if s > snap+0x120: sub_060356F8(0, 1, snap+0x120)
s = sub_060356F8(1, 0); if s > snap+0x124: sub_060356F8(1, 1, snap+0x124)
sub_060358A4(1, snap+0x128)                      ; top score always rewritten
+0x9AF5 = 1 ; +0x54 = 0 ; +0x9ADD = 0 ; +0x9AE9 = 0
```

- Cells are only written, never cleared: the routine relies on the board
  differing from the snapshot by removed tiles only. The removed pair gets
  its cells back with state 0 and the death counter as the drawer left it
  (-1); every other tile is rewritten in place, which resets any 0x80 / 0xC0
  / 0x40 / 0x44 to 0 -- the selection and the hint marks vanish without
  `sub_060409BC`, and both players' +9 are zeroed. A tile that is dying at
  restore time keeps dying (its snapshot entry is -1), or, if it was pushed
  as alive and is now 0x88, is silently revived with state 0.
- Scores only go **down** to the snapshot (a score raised elsewhere is kept
  if lower); the timer bonus of the undone match is not taken back; +0x55
  (re-test moves) is not set, +0x9AF5 forces the edge recompute so the
  drawer shows the tiles next frame. No sound, no message, no effect: the
  pair simply reappears on the frame of the click (the BackBox click at
  0x06040E04 sets +0x56 = 1 and `sub_06040AF4` runs later in the same
  frame).
- **Rewind** (+0x56 = 0x48): stage body 0x0603F128 on a time-out continue
  (state 1, +0x58 = 0, timer rate +0x9AF2 + 1 capped at 16, timer refilled
  and stopped), and with the debug flag 0x0609E599 X + Down (0x0603EEA6,
  free mode 0x0603F4FA). One snapshot per frame, tiles reappearing in reverse
  order of removal, scores stepping back to the stage-start values, until
  +0x57 == 0 (at most 72 frames, 0x48 = the maximum number of matches) --
  input is blocked meanwhile by the `sub_06040C5C` guard.
- Free mode: the menu's undo row (`sub_06041934`) writes +0x56 = 1 and the
  body returns to state 1 with the message off when it sees +0x56 != 0
  (0x0603F70C, `sub_06033F56(-1, ..)`); the restore then runs in that
  frame's state-1 pass without any +0x9AF3 check, so a pair still dying at
  that moment is revived by the "pushed alive, now 0x88" case above. The row
  is grey while `sub_060359DC(0) == sub_060359DC(2)` (tiles left == tiles
  dealt, +0x0E == +0x12 of LeftPai). The shuffle (`sub_060412F4`) and the
  scatter (`sub_0604158C`) do not touch +0x57 or the snapshots.

## Open

- Whether an undo across a free-mode shuffle leaves stale tiles: the
  snapshots survive the shuffle (`sub_060412F4` only builds the PaiMove list
  and enters state 6) and the restore never clears cells, so a second undo
  after "match, shuffle, match" rewrites the pre-shuffle cells while the
  shuffled cells stay. The drawer draws from the +0x3978 list, not the
  grid, so the symptom may be invisible tiles that still block the free
  test -- to be verified on the emulator before the port copies it.
- The exact frame the restored pair becomes visible (the drawer runs after
  the body; +0x9AF5 triggers `sub_0603F8D4` in the same draw pass:
  inferred).
- Whether +0x54 staying 1 across a free-mode shuffle (only the scatter
  clears it) makes the next selection re-light hints for free: inferred
  from the code, not seen.
- `sub_060348BC` (TimerLamp) ops 0/1/3 are described in `docs/hud_timer.md`;
  Z's op 3 (walk the cursor onto the lamp) was not re-read here.
- The port's selection-flow note in `docs/rules.md` (step 1) should drop
  the +0x9AF3 condition for tile picks.
