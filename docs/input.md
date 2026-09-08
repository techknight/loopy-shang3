# Input

The original's controller path, from the SMPC library through the pad
hold counters to the tasks, and how the Saturn mouse rides the same
path. The port's Loopy pad and XN-110 mouse feed the same counters
(platform/lp_input.c is the sampler; the counters are the core's).

## The peripheral parser `sub_06023198` (called from V-blank-OUT)

The library (SMPC INTBACK, `docs/frame.md`) leaves the peripheral data at
the pointer in 0x060A2480 and its info block at 0x060A2484 (byte +1 =
peripherals on port 1, +3 = on port 2). Each peripheral record is 11
bytes: `[0]` ID class, `[1]` data size, `[2..]` data.

`sub_06023718(id, size)` accepts three kinds:

| id | size | Peripheral |
|---|---|---|
| 0x00 | 2 | digital pad |
| 0x10 | 5 or 9 | analog pad (its two data bytes are read like a digital pad's) |
| 0x20 | 3 | **Saturn mouse** |

`sub_0602367C(player)` assigns a port/slot to a player: the first
acceptable peripheral not already owned by the other player (slots in
0x060A248A/0x060A248B per player; 0xFF = none). Two players are served,
each with its own raw word 0x060A2358[player] (u16, **active low**: 0xFFFF
= nothing pressed; both are reset to 0xFFFF at the top of every parse).

Digital/analog pad: the raw word is data[2] << 8 | data[3], the Saturn's
own bit order:

| bit | 15 | 14 | 13 | 12 | 11 | 10 | 9 | 8 | 7 | 6 | 5 | 4 | 3 |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| button | Right | Left | Down | Up | Start | A | C | B | R | X | Y | Z | L |

Mouse (id 0x20, size 3): data[2] = buttons, data[3] = X delta, data[4] =
Y delta (signed bytes). The parser turns them into pad bits:

- buttons: bit 3 (Start) -> Start; bit 2 (middle) -> **B**; bit 1 (right)
  -> **C**; bit 0 (left) -> **A**.
- motion: per axis an accumulator (X 0x060A2364, Y 0x060A2366, per
  player) and the last delta (0x060A235C / 0x060A235E; Y is negated).
  Before adding the new delta, if the accumulator has already passed the
  threshold 0x060A236C in the delta's direction, the accumulator is
  cleared and the matching direction bit is pressed for this frame
  (Left / Right for X, Up / Down for Y); a delta of zero clears the
  accumulator. So the mouse produces one virtual d-pad press per
  threshold's worth of motion, and the cursor moves in the same steps
  the d-pad moves it. The threshold is set by `sub_06023AE6`, which
  TitleMain's registration calls as `sub_06023AE6(0, 0x60)` (inferred:
  the second argument is the threshold).
- 0x0609E4B6 / 0x0609E4D2 (per player, 0x1C apart) record "this player is
  a mouse" (1) or a pad (0), 0xFF = nothing assigned.

## The hold counters `sub_0602374C` (player block 0x060A0D26, 0x1A bytes per player)

Once a frame, for each of the 13 buttons (bit 15 down to bit 3 of the raw
word), a signed 16-bit counter per button:

| Counter | Meaning |
|---|---|
| 0 | pressed this frame |
| n > 0 | held for n frames beyond the first (saturates at 0x7FFF) |
| -1 | released this frame |
| -n | released n frames ago (saturates at -0x8000) |

So "just pressed" is `counter == 0`, "held" is `counter >= 0`. The
counters for player 1 (button order as the bit table):

```
0x060A0D26 Right  0D28 Left  0D2A Down  0D2C Up  0D2E Start
0x060A0D30 A      0D32 C     0D34 B     0D36 R   0D38 X  0D3A Y  0D3C Z  0D3E L
```

Player 2's block is 0x1A further (0x060A0D40). A second, identical set
of blocks at 0x060A22E0 is kept by `sub_0602394C` every frame; the game
reads it instead when 0x0609E580 is nonzero (to read: a demo/replay or
second-player mode).

Reset: `sub_06021D02` returns 1 when A, B and C are held and Start is
pressed (or the block is inactive), which ends the scene loop in `main`
and, if the flags allow, calls the BIOS entry at 0x0600026C (return to
the CD player). Debug: Z held with R pressed toggles 0x0609E599 when the
build flag 0x0609E598 is not 1 (`sub_0602374C`).

When no peripheral is assigned to a player (0x0609E4B6 == 0xFF or the
port-connected bits 0x060A0D94 clear), the player's counters are forced
to 0x8000 (a long-released state) so nothing reads as pressed.

## Open

- The cursor task PlCur (`sub_0604F308`, work 0x74 bytes): the per-frame
  step, repeat delay and rate on held directions, bounds and wrap, and
  how a tile pick is reported to the mode task. (M3.)
- The meaning of 0x0609E580 and of the second counter block.
- `sub_06023AE6`'s first argument.
