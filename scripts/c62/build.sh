#!/bin/bash
# SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
#
# SPDX-License-Identifier: GPL-3.0-or-later
#
# Runs inside the container. /work is the west workspace: it holds the
# checkout (Retevis-C62-Ultra62, Ultra62, Super62, or OpenRTX), and west puts the Zephyr fork
# and modules next to it.
# Extra arguments go to CMake, e.g. -DC62_BASEBAND_DUMP_BAUD=2000000.
set -euo pipefail
cd /work
# The mount belongs to the host user: trust it without writing a gitconfig
export GIT_CONFIG_COUNT=1 GIT_CONFIG_KEY_0=safe.directory GIT_CONFIG_VALUE_0='*'
# Keep the compiler cache in the workspace, across container runs
export CCACHE_DIR=/work/.ccache

# The checkout: the one the workspace was set up with, else Retevis-C62-Ultra62,
# Ultra62, Super62, or OpenRTX, whichever is there
SRC=""
if [ -f .west/config ]; then
    SRC=$(west config manifest.path 2>/dev/null || true)
fi
if [ -z "$SRC" ]; then
    for d in Retevis-C62-Ultra62 Ultra62 Super62 OpenRTX; do
        if [ -f "$d/west.yml" ]; then
            SRC=$d
            break
        fi
    done
fi
if [ -z "$SRC" ] || [ ! -f "$SRC/west.yml" ]; then
    echo "No Retevis-C62-Ultra62/Ultra62/Super62/OpenRTX checkout in /work: mount the folder that contains it." >&2
    exit 1
fi

# One-time workspace setup; "west update" is quick when nothing changed
[ -d .west ] || west init -l "$SRC"
west update --narrow --group-filter +csk6
export ZEPHYR_BASE=/work/zephyr-listenai

# Codec2 is a Meson subproject: fetch and patch it without configuring Meson
(cd "$SRC" && meson subprojects download codec2 >/dev/null)

cd "$SRC"
west build -b c62 -d build_c62 . -- "$@"

echo
echo "Done. Flash with cskburn (radio in burn mode):"
echo "  $SRC/build_c62/zephyr/zephyr.bin       at 0x000000"
echo "  $SRC/build_c62/zephyr/dsp_firmware.bin at 0x100000"
if [ -f build_c62/zephyr/channels.bin ]; then
    echo "  $SRC/build_c62/zephyr/channels.bin     at 0x2c0000 (channel list)"
fi
