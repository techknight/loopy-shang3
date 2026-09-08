# V-blank and frame pacing

How one frame of the original runs, from the interrupt handlers and the
main loop (`docs/disasm.md` "Boot" has `main`). Read from the listing
(`build/a00.lst`, tools/dis_sh2.py) and Ghidra's decompile.

## Interrupts

`sub_06021604`..`sub_0602164C` install two SCU vectors into the Saturn
master vector table (the tracer's "vector installs"):

| Vector | Handler | Installed at |
|---|---|---|
| 0x40 V-blank-IN | `sub_06021716` | 0x0602163E |
| 0x41 V-blank-OUT | `sub_060217E2` | 0x06021648 |
| 0x47 system manager (SMPC) | `sub_060ACB1A` (library segment) | 0x060AC752, 0x060AC896 |

The SMPC handler and the INTBACK state machine (`sub_060AA460`, states
0-3 over 0x060AA4xx) belong to the library segment after .bss; they are
Sega's SMPC/peripheral system library, driven from V-blank-IN.

## The flags

| Address | Set by | Cleared by | Meaning |
|---|---|---|---|
| 0x060A0EC9 (u8) | V-blank-IN | `sub_0602165C` (frame begin) | a V-blank-IN has happened |
| 0x060A0ECA (u8) | V-blank-OUT | `sub_0602165C` | a V-blank-OUT has happened |
| 0x060A2518 (u32) | `sub_0602165C` = 1 | V-blank-OUT when VDP1 has finished (EDSR bit 1) | the frame's drawing is still in flight |
| 0x0609E59C (u8) | main: 0xFF during init, 1 in the setup phase, 0 once the frame loop runs | | the handlers' mode: nonzero = only the SMPC poll runs in V-blank-IN |
| 0x0609E58A (u16) | | | nonzero disables the wait for V-blank (free-running; a debug/test mode) |
| 0x0609E580 (u16) | | | nonzero selects the second pad-state block (0x060A22E0) and skips `sub_0602374C` -- inferred: a second-player/"demo input" mode; to read |
| 0x0609E588 (u16) | | | nonzero pauses the game frame: the Eve exec and VDP1 flush are skipped, only the frame sync runs |

Counters: 0x0609E5C4 counts loop iterations, 0x0609E5C8 counts game
frames (both in `main`), 0x0609E560 V-blank-INs in run mode, 0x0609E564
V-blank-INs that found the previous frame finished, 0x0609E56C V-blank-
OUTs that found VDP1 idle, 0x0609E574 the spins inside the V-blank wait.

## One frame

```
main loop (0x06021A8A..):                 frame sync sub_060216E4:
  sub_060216E4  frame sync                  sub_0602165C: busy=1, clear both flags,
  sub_06021D02  A+B+C+Start -> reset                       spin until V-blank-IN (0x060A0EC9)
  sub_06029580  debug keys                                  (if 0x0609E59C==0: sub_060271F8; sub_06027178)
  if !paused (0x0609E588):                 if 0x0609E580==0: sub_0602374C pad hold counters
      game frame++ (0x0609E5C8)            sub_0602394C   second pad block hold counters
      sub_0602617C  VDP1 begin (system clip 320x240)
      sub_0602909C  EveExec: every task runs, queueing sprites
      sub_060261E4  VDP1 end: sub_0602623A flushes the command list
```

So the game runs one Eve pass per V-blank: `sub_0602165C` waits for the
*next* V-blank-IN before the frame's logic runs, and the VDP1 command
list built during the frame is flushed at its end. The pad hold
counters (`docs/input.md`) are advanced once per frame, right after the
wait.

V-blank-IN (`sub_06021716`): sets 0x060A0EC9; in run mode (0x0609E59C
== 0) counts 0x0609E560, and if the previous frame's drawing has
finished (0x060A2518 == 0) counts 0x0609E564, runs the SMPC poll
`sub_060AA460`, and unless 0x0609E59B is set jumps to `loc_0602767A`
(two calls of `sub_06027688` over 0x0609ECE0 and 0x0609ECFC: a per-frame
scroll/offset stepper -- inferred, to read). If the drawing is still in
flight, and the game is not paused, it runs `sub_060218E8` when 0x0609E590
is set, the SMPC poll, and `sub_0602882C` before the same tail.

V-blank-OUT (`sub_060217E2`): sets 0x060A0ECA; in run mode reads VDP1
EDSR (0x25D00010): bit 1 set = drawing ended, so it counts 0x0609E56C,
clears the busy flags (0x060A2518, 0x060A251C, 0x0607D998) and calls
`sub_06023198` (the peripheral parser, `docs/input.md`); otherwise it
calls `sub_060AA544` (library) then the parser, moves the frame
counters (0x0609E564 -> 0x0609E568, 0x0609E56C -> 0x0609E570) and clears
them. Then, unless paused, `sub_0602123C`: the sound-effect pump that
tops up the eight ADPCM streams in sound RAM (`docs/audio_engine.md`).

## Open

- `loc_0602767A`/`sub_06027688`, `sub_060218E8`,
  `sub_0602882C`, `sub_060271F8`, `sub_06027178`: which of them publishes
  the VDP2 shadow register table (0x060A27C4/0x060A27C8) and the CRAM
  palette, and in what order. Needed for the port's present step.
- What sets 0x0609E580 / 0x0609E58A / 0x0609E590 / 0x0609E59B.
- `sub_0602623A` (1506 bytes): the VDP1 command-list flush -- sort order
  and the frame-buffer swap (FBCR/PTMR).
