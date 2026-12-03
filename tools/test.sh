#!/bin/sh
# tools/test.sh - build and run ALL host unit tests (source/core, source/sim, tests),
# then the part sprite check (tools/art/check_sprites.c) when no filter is given.
# Usage: sh tools/test.sh [test-name-substring]
#        TAG=-name sh tools/test.sh ...   private binaries (parallel runs do not clobber)
set -e
cd "$(dirname "$0")/.."
mkdir -p build-host build   # tests write scratch files in build/
SRCS="$(ls source/core/*.c source/sim/*.c source/net/*.c tests/*.c 2>/dev/null || true)"
gcc -std=c99 -O2 -Wall -Wextra -Wdouble-promotion -DNET_TEST_SIM -I source -o "build-host/tests$TAG.exe" $SRCS -lm
"./build-host/tests$TAG.exe" "$@"
if [ $# -eq 0 ]; then
    gcc -std=gnu11 -Wall -Wextra -o "build-host/check_sprites$TAG.exe" tools/art/check_sprites.c -lm
    "./build-host/check_sprites$TAG.exe"
fi
