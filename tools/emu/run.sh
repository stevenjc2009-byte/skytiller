#!/bin/sh
# tools/emu/run.sh - build the autotest .3dsx and run a script in Azahar on a
# hidden desktop (never on the user's screen). From the project root:
#
#   sh tools/emu/run.sh                              # tools/emu/title_smoke.txt
#   sh tools/emu/run.sh my_script.txt 120 build/emu-out
#   SKYTILLER_GFX_API=0 sh tools/emu/run.sh          # software renderer
#
# Renderer: default 0 = software (exact). Vulkan (2) drops citro2d tints and
# circles on this PC. TAG=-name uses that agent's private build (see build.sh).
# Exit codes: 0 ok, 1 fail/timeout/frame over 50 ms (frame_gate.py), 2 bad args, 3 Azahar already running,
# 4 window not on the hidden desktop.
set -e
cd "$(dirname "$0")/../.."
SCRIPT="${1:-tools/emu/title_smoke.txt}"
TIMEOUT="${2:-120}"
OUT="${3:-build/emu-out}"
sh tools/build.sh autotest
py -3 tools/emu/run_autotest.py build-out/skytiller-autotest${TAG}.3dsx "$SCRIPT" "$TIMEOUT" "$OUT"
