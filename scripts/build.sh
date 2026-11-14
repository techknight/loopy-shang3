#!/bin/bash
# Shanghai: Triple Threat for the Casio Loopy
# Copyright (C) 2026 Derek Quenneville
# SPDX-License-Identifier: GPL-2.0-or-later
#
# Build the ROM.
#
# Locates the Wonderful Toolchain in either of the two places it normally
# lives, then builds. When the source tree is on a Windows drive (/mnt/...),
# the build runs against a WSL-native copy instead: drvfs is slow enough
# that copying the tree twice is still faster than compiling on it.
#
# Usage: scripts/build.sh [make args...]
#   With no arguments it is a release build, and also fills release/.
#
set -e

for d in /opt/wonderful "$HOME/wonderful"; do
    if [ -x "$d/toolchain/gcc-sh-elf/bin/sh-elf-gcc" ]; then
        WF="$d"
        break
    fi
done

if [ -z "$WF" ]; then
    echo "Wonderful Toolchain not found in /opt/wonderful or \$HOME/wonderful." >&2
    echo "Run scripts/setup-toolchain.sh first." >&2
    exit 1
fi

SRC="$(cd "$(dirname "$0")/.." && pwd)"

# GNU make 4.3+ (grouped targets); on macOS that is Homebrew's gmake.
MAKE="$(command -v gmake || command -v make)"

# The disc's directory, made absolute so the extractor finds it from the
# WSL-native work copy too (a fresh flag sentinel there makes make run the
# extraction again; a few seconds, and it keeps one rule for both trees).
export SHANGHAI_SATURN_DIR="$(realpath "${SHANGHAI_SATURN_DIR:-$SRC/../saturn}")"

# Extract the disc's assets first, here in the source tree. The make args
# go to this step too, so a switch that changes extraction is not silently
# ignored.
"$MAKE" -C "$SRC" gen "$@"

case "$SRC" in
    /mnt/*)
        WORK="$HOME/.cache/loopy-shang3-build"
        mkdir -p "$WORK"
        # Deliberately not --delete: obj/ lives here and is what makes an
        # incremental build incremental.
        rsync -a --exclude obj/ --exclude build/ --exclude '.git/' \
              "$SRC/" "$WORK/"
        "$MAKE" -C "$WORK" WONDERFUL_TOOLCHAIN="$WF" "$@"
        mkdir -p "$SRC/obj"
        for f in LoopyShanghai.bin LoopyShanghai-little-endian.bin obj/LoopyShanghai.elf; do
            [ -f "$WORK/$f" ] && cp "$WORK/$f" "$SRC/$f"
        done
        ;;
    *)
        "$MAKE" -C "$SRC" WONDERFUL_TOOLCHAIN="$WF" "$@"
        ;;
esac

# A plain release build (no arguments) also files its ROM under release/
# by the No-Intro convention, the version from the newest v* tag (the one
# the splash shows): the native big-endian image, and the little-endian
# one of the same name in release/LittleEndian-for-MAME/. Builds with any
# switch are test builds and leave release/ alone.
[ "$#" -eq 0 ] || exit 0
TITLE="Shanghai - Triple-Threat (USA)"
VER="$(sed -n 's/^#define SH_VERSION "\(.*\)"$/\1/p' "$SRC/src/sh_gen/sh_version.h")"
[ -n "$VER" ] || VER=v0.0
NAME="$TITLE ($VER) (Aftermarket) (Unl).bin"
LE="$SRC/release/LittleEndian-for-MAME"
mkdir -p "$LE"
# An older version's copies go, so the folder holds one.
for f in "$SRC/release/$TITLE (v"*") (Aftermarket) (Unl).bin" \
         "$LE/$TITLE (v"*") (Aftermarket) (Unl).bin"; do
    if [ -f "$f" ] && [ "$(basename "$f")" != "$NAME" ]; then
        rm -f -- "$f"
    fi
done
cp "$SRC/LoopyShanghai.bin" "$SRC/release/$NAME"
cp "$SRC/LoopyShanghai-little-endian.bin" "$LE/$NAME"
echo "release/$NAME (and release/LittleEndian-for-MAME/)"
