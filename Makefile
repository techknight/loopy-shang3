# Shanghai: Triple Threat for the Casio Loopy
#
# A port of Sunsoft/Activision's Shanghai: Triple Threat (Sega Saturn, 1995)
# to the Casio Loopy. Game data, art, layouts and music are extracted at
# build time from a user-supplied Saturn disc image; nothing from the disc
# lives in this repository.
#
# Produces:
#   LoopyShanghai.bin               - native big-endian (LoopyMSE, Floopy Drive)
#   LoopyShanghai-little-endian.bin - little-endian 16-bit words (MAME)
#   obj/LoopyShanghai.elf           - the same with its debug info
# scripts/build.sh with no arguments also files the two ROMs under
# release/ by the No-Intro convention.
#
# Layout follows Kasami's loopy-homebrew-template: boot/ is the SH-1
# startup and vector table, platform/ is the Casio Loopy backend, and src/
# is the game core -- kept free of any hardware dependency so host/ can build
# the same sources natively for debugging and regression testing
# (Makefile.host).

# GNU make 4.3 or newer: the extraction rule is a grouped target (&:),
# which older makes misread with an unhelpful error. macOS ships 3.81.
ifeq ($(filter grouped-target,$(.FEATURES)),)
$(error GNU make 4.3 or newer is needed (this is $(MAKE_VERSION)). On macOS: brew install make, then scripts/build.sh uses gmake)
endif

# Cart battery-backed save RAM (rankings, the original's SHANG_TH_01 record).
SRAMSIZE  = 8K
STACKSIZE = 8K
ROMSIZE   = 4M

# SuperH cross-compiler, from the Wonderful Toolchain:
#   make WONDERFUL_TOOLCHAIN=$HOME/wonderful
# Also required: python3 (ROM checksum fixer, disc extractor) and dd.
WONDERFUL_TOOLCHAIN ?= /opt/wonderful
TOOLBIN ?= $(WONDERFUL_TOOLCHAIN)/toolchain/gcc-sh-elf/bin/
PREFIX  ?= sh-elf-
CC  = $(TOOLBIN)$(PREFIX)gcc
OBJ = $(TOOLBIN)$(PREFIX)objcopy

FIXROM = /usr/bin/env python3 ./tools/fixrom.py

OBJDIR = ./obj
ROM    = ./LoopyShanghai.bin
ROMSWP = ./LoopyShanghai-little-endian.bin
ELF    = $(OBJDIR)/LoopyShanghai.elf

LDSCRIPT = ./tools/loopy.ld

SRCS_S = $(wildcard boot/*.s) src/sh_gen/sh_assets.s

# platform/ holds the Loopy backend and the sound library (lps_*: the MIDI
# driver, sequencer and effect engine).
SRCS_C = $(wildcard boot/*.c) $(wildcard platform/*.c) $(wildcard src/*.c)

OBJS = $(patsubst %.s,$(OBJDIR)/%.o,$(SRCS_S)) \
       $(patsubst %.c,$(OBJDIR)/%.o,$(SRCS_C))

OPTIMIZE = -O2

INCLUDES = -Iinclude -Iplatform -Isrc -Isrc/sh_gen

CFLAGS  = $(OPTIMIZE) -g -gdwarf-4
# Extra flags from the command line, e.g. CFLAGS_EXTRA=-DLP_DEBUG_PICK for a
# diagnostic build.
CFLAGS += $(CFLAGS_EXTRA)
# -m1 selects the SH-1 ISA. -mrenesas is not optional: without it,
# __attribute__((interrupt_handler)) generates the wrong prologue, and the
# calling convention stops matching the BIOS.
CFLAGS += -m1 -mrenesas
CFLAGS += -MMD -MP
CFLAGS += -ffreestanding
CFLAGS += -falign-functions=4 -ffunction-sections -fdata-sections
CFLAGS += -fomit-frame-pointer -fno-asynchronous-unwind-tables -fno-unwind-tables
CFLAGS += $(INCLUDES)
CFLAGS += -DCASIO_LOOPY

# ---- Port switches (user decisions, 2026-09-08). Each ships at its default
# and restores the original's behaviour when flipped where that is possible.
#
# HFIT: the Saturn draws 320 px wide and the Loopy 256. `crop` keeps every
# pixel of art at its original size and re-lays out the HUD and background
# margins; `scale` resamples 320 -> 256 instead.
HFIT ?= crop
# Players: the Loopy has one controller port and every two-player mode of
# the original is simultaneous, so the port is single-player only (user
# decision 2026-09-08); there is no switch for it.
# SFX: the synth has no PCM, so the disc's ADPCM effects become MIDI
# gestures (`gestures`) or are dropped (`none`).
SFX ?= gestures
CFLAGS += -DSH_HFIT_$(HFIT) -DSH_SFX_$(SFX)
# SPLASH: the Sticker Shock screen before the title (platform/lp_splash.c);
# 0 leaves it out.
SPLASH ?= 1
CFLAGS += -DLP_SPLASH=$(SPLASH)
# SHADOWS: the tiles' shadow pieces, each pixel beneath darkened to the
# palette entry nearest half its colour (the Saturn halves it). 0, the
# default for now, draws none.
SHADOWS ?= 0
CFLAGS += -DLP_SHADOWS=$(SHADOWS)

# ---- Test and debug builds. None of these is a build to ship.
#
# MOUSESCRIPT=n: an XN-110 on the port from power-on, driven by script n
# of platform/lp_input.c instead of the hardware -- the mouse's screens
# clicked through under LoopyMSE with no keystrokes.
MOUSESCRIPT ?=
ifneq ($(MOUSESCRIPT),)
CFLAGS += -DLP_MOUSESCRIPT=$(MOUSESCRIPT)
endif
# AUTOPILOT=1: the cartridge plays arcade mode's Classic by itself, from
# power-on through all 30 stages, the bonus games, the ending and the name
# entry (each scene's hook presses the pad's buttons for it, lp_pad.h): no
# pad or mouse is read. Runs the same on the console as under LoopyMSE
# (scripts/record_run.ps1 records it). Implies TRACE: the stage and end
# markers.
AUTOPILOT ?= 0
ifeq ($(AUTOPILOT),1)
CFLAGS += -DLP_AUTOPILOT -DLP_TRACE_BOOT
endif
# TRACE=1: boot checkpoint trace via a scratch VDP register (lp_platform.h).
TRACE ?= 0
ifeq ($(TRACE),1)
CFLAGS += -DLP_TRACE_BOOT
endif
# MODE=free|stage: which game SCENE=classic boots into -- the free mode (the
# title's first item: layout 29 over picture ST01, no timer or score) or the
# stage game at STAGE (0-based; the stage table's layout and picture, timer,
# score, HUD). Both games are compiled into every build (the mode is
# lp_game.free_mode at run time: the title's items pick it); MODE= only
# sets that boot's mode. FROM= advances the RNG before the deal either way.
MODE ?= free
STAGE ?= 0
# GAME=0|1|2: which game (Classic, Great Wall, Beijing) that boot plays.
GAME ?= 0
CFLAGS += -DLP_MODE_$(MODE) -DLP_STAGE=$(STAGE) -DLP_GAME=$(GAME)

# VRES=240|224: visible lines. The original is 320x240 and the Loopy's VDP
# has a 240-line mode (MODE bit 1), so 240 is the default; 224 restores the
# reference's layout for a display that cannot show it.
VRES ?= 240
CFLAGS += -DLP_VRES=$(VRES)

# PROFILE=1: the frame-time log. Every frame is timed by phase and filed
# into the cartridge's SRAM (platform/lp_prof.c), which grows to 128 KB in
# this build (the Floopy Drive's most: about 3,000 64-frame windows, an
# hour or more of play); play on the console, dump the save, read it with
# tools/shprof.py. Cleared at every boot. PROFFINE=1 (the default) times
# under the 2 ms tick with ITU1's counter, which LoopyMSE cannot emulate:
# PROFFINE=0 for an emulator run.
PROFILE ?= 0
PROFFINE ?= 1
ifeq ($(PROFILE),1)
CFLAGS += -DLP_PROFILE -DLP_TRACE_BOOT
SRAMSIZE = 128K
ifeq ($(PROFFINE),1)
CFLAGS += -DLP_PROF_FINE
endif
endif
# DIRTYTEST=1: after every LP_FbClear() the framebuffer must equal the
# backdrop; a writer that did not declare its touch reddens the top rows.
DIRTYTEST ?= 0
ifeq ($(DIRTYTEST),1)
CFLAGS += -DLP_DIRTYTEST
endif
# PAGETEST=1 reads the VRAM page back after every blit; =2 withholds a
# band on purpose to prove the test can fail. BLITALL=1 sends every band.
PAGETEST ?= 0
ifeq ($(PAGETEST),1)
CFLAGS += -DLP_PAGETEST
endif
ifeq ($(PAGETEST),2)
CFLAGS += -DLP_PAGETEST -DLP_PAGETEST_FAULT
endif
BLITALL ?= 0
ifeq ($(BLITALL),1)
CFLAGS += -DLP_BLIT_ALL
endif
# SCENE= boots straight into a scene instead of the title; FROM= is a
# scene-specific starting point. Scenes are added as they are ported:
#   gallery   page through the extracted art (M1)
#   classic   the free-mode Classic board (M3); FROM= RNG draws before the deal
SCENE ?=
FROM ?= 0
CFLAGS += -DLP_SCENE_FROM=$(FROM)
ifneq ($(SCENE),)
CFLAGS += -DLP_SCENE_$(SCENE)
endif

# make cannot see changes to CFLAGS, so the active flag set is stamped into
# a sentinel every object depends on; its mtime bumps only when the set
# changes. (Pattern from LoopyDOOM.)
.DEFAULT_GOAL := all
FLAGSIG := HFIT=$(HFIT) SPLASH=$(SPLASH) SHADOWS=$(SHADOWS) MOUSESCRIPT=$(MOUSESCRIPT) VRES=$(VRES) MODE=$(MODE) STAGE=$(STAGE) GAME=$(GAME) SFX=$(SFX) AUTOPILOT=$(AUTOPILOT) TRACE=$(TRACE) PROFILE=$(PROFILE) PROFFINE=$(PROFFINE) DIRTYTEST=$(DIRTYTEST) PAGETEST=$(PAGETEST) BLITALL=$(BLITALL) OPTIMIZE=$(OPTIMIZE) SCENE=$(SCENE) FROM=$(FROM)
.PHONY: force
force:
$(OBJDIR)/.flags: force
	@mkdir -p $(OBJDIR)
	@printf '%s\n' '$(FLAGSIG)' | cmp -s - $@ 2>/dev/null || printf '%s\n' '$(FLAGSIG)' > $@

SIZEDEFS  = -Wl,--defsym=SRAMSIZE=$(SRAMSIZE)
SIZEDEFS += -Wl,--defsym=STACKSIZE=$(STACKSIZE)

LDFLAGS  = -nostartfiles -Wl,--gc-sections -Wl,--no-warn-rwx-segment
# A stray section silently vanishing is a very expensive bug on a machine
# with no MMU; make it a link error instead.
LDFLAGS += -Wl,--orphan-handling=error -Wl,--print-memory-usage
LDFLAGS += $(SIZEDEFS) -Wl,-T $(LDSCRIPT)

# picolibc supplies string/memory routines and malloc. The printf family
# comes from platform/lp_printf.c, not picolibc.
LIBS = -lc

# Assets extracted from the Saturn disc at build time. The disc is not in
# this repository and never may be, so these headers are generated, never
# committed -- tools/saturn_disc.py verifies the image by SHA-1 before
# anything reads it (set SHANGHAI_SATURN_DIR to the directory holding the
# bin/cue; default ../saturn). The headers depend on the flag sentinel, so
# a switch that changes extraction regenerates them.
GEN_HEADERS = src/sh_gen/sh_assets.h src/sh_gen/sh_map.h src/sh_gen/sh_bonus.h src/sh_gen/sh_title.h src/sh_gen/sh_sel.h src/sh_gen/sh_rank.h src/sh_gen/sh_end.h src/sh_gen/sh_conf.h
GEN_ASM     = src/sh_gen/sh_assets.s

.PHONY: all clean rom dump gen version

all: rom

# The version the splash shows (platform/lp_splash.c): the newest v* tag in
# the git history, by tools/sh_version.py, which rewrites the header only
# when it changes. Taken in gen, in the source tree: the work copy
# scripts/build.sh builds in has no .git, and there the header already
# exists, so the rule below (for a tree that never ran gen) does not run.
GEN_VERSION = src/sh_gen/sh_version.h
version:
	python3 tools/sh_version.py $(GEN_VERSION)
$(GEN_VERSION):
	python3 tools/sh_version.py $@

gen: version $(GEN_HEADERS)

$(GEN_HEADERS) $(GEN_ASM) &: tools/extract_sh.py tools/saturn_disc.py tools/sh_gfx.py tools/sh_lz.py tools/sh_sprites.py tools/sh_pal.py tools/sh_layouts.py tools/sh_map.py tools/sh_bonus.py tools/sh_title.py tools/sh_sel.py tools/sh_rank.py tools/sh_end.py tools/sh_conf.py tools/disc_manifest.json $(OBJDIR)/.flags
	python3 tools/extract_sh.py

src/sh_gen/sh_tables.h: tools/sh_tables.py tools/saturn_disc.py tools/disc_manifest.json $(OBJDIR)/.flags
	python3 tools/sh_tables.py --emit $@

# The audio bake: the driver's sequences and the effects'
# gestures through the hand-made maps in assets/audio/.
src/sh_gen/sh_audio.h: tools/sh_audio.py tools/sat_seq.py tools/sat_snd.py tools/sat_adpcm.py tools/saturn_disc.py assets/audio/instruments.toml assets/audio/sfx.toml $(OBJDIR)/.flags
	python3 tools/sh_audio.py -o $@

rom: $(ROM) $(ROMSWP)

$(OBJS): $(GEN_HEADERS) $(GEN_VERSION) src/sh_gen/sh_tables.h src/sh_gen/sh_audio.h

$(ELF): $(OBJS)
	$(CC) $(LDFLAGS) $^ $(LIBS) -o $@

$(ROM): $(ELF)
	$(OBJ) -O binary $< $@
	$(FIXROM) $@

# The little-endian image MAME takes: each 16-bit word's two bytes
# swapped (the cartridge bus is 16 bits wide).
$(ROMSWP): $(ROM)
	dd if=$< of=$@ conv=swab 2>/dev/null

$(OBJDIR)/%.o: %.s $(OBJDIR)/.flags
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -c $< -o $@

$(OBJDIR)/%.o: %.c $(OBJDIR)/.flags
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -c $< -o $@

dump:
	@echo "size: $$(stat -c%s $(ROM)) bytes"
	@od -Ax -tx1 $(ROM) | head -2

clean:
	rm -rf $(OBJDIR) $(ELF) $(ROM) $(ROMSWP)

# The generated assets too (they are rebuilt from the disc by `make gen`).
distclean: clean
	rm -rf src/sh_gen

-include $(OBJS:.o=.d)
