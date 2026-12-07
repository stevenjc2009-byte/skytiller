#!/bin/sh
# tools/fuzz_loaders.sh - run the loader fuzz tests (tests/test_aufz_fuzz.c: world save, blueprint text and
# QR, QR image decoder, settings, update feed, net.cfg, save slot lists, and the aufz_regress_* cases).
#   sh tools/fuzz_loaders.sh             normal allocator: tools/test.sh "aufz_" (same build and flags as the suite)
#   sh tools/fuzz_loaders.sh guard       Windows only: the same tests with tests/fuzz_guard/aufz_guard.c linked over
#                                        malloc/calloc/realloc/free (a guard page behind every heap block, canary
#                                        on the slack), because this MinGW has no AddressSanitizer: one byte read
#                                        or written past a block faults at once
#   AUFZ_LEVEL=2 sh tools/fuzz_loaders.sh    the full sweeps (default is the quick level)
#   TAG=-name sh tools/fuzz_loaders.sh   private binaries, so parallel runs do not clobber each other
# Exit code: 0 = all pass; 1 = failed checks (or nothing matched); 124 = hung; anything else = crash.
set -e
cd "$(dirname "$0")/.."
TESTS="aufz_"        # every test in tests/test_aufz_fuzz.c has this prefix (list: grep '^TEST(aufz_' tests/test_aufz_fuzz.c)

if [ "$1" != "guard" ]; then
    [ $# -eq 0 ] || { echo "usage: sh tools/fuzz_loaders.sh [guard]" >&2; exit 2; }
    exec sh tools/test.sh "$TESTS"
fi

# guard mode: the guard allocator needs windows.h and the linker's --wrap
case "$(uname -s 2>/dev/null)" in
    MINGW*|MSYS*|CYGWIN*) ;;
    *) echo "fuzz_loaders.sh guard: Windows only (tests/fuzz_guard/aufz_guard.c uses VirtualAlloc)" >&2; exit 2 ;;
esac
mkdir -p build-host build
# Same flags as tools/test.sh. Only the sources the fuzz test needs: test_worldsave*.c and test_save_name.c are
# the files that include the game-side .c files the fuzz test calls into (see build/aufz_build.sh's list).
SRCS="$(ls source/core/*.c source/sim/*.c source/net/*.c) tests/test_main.c tests/test_aufz_fuzz.c tests/test_worldsave.c tests/test_worldsave_slots.c tests/test_save_name.c"
OUT="build-host/tests-fuzz-guard$TAG.exe"
rm -f "$OUT"
gcc -std=c99 -O2 -Wall -Wextra -Wdouble-promotion -DNET_TEST_SIM -I source -o "$OUT" $SRCS tests/fuzz_guard/aufz_guard.c \
    -Wl,--wrap=malloc -Wl,--wrap=calloc -Wl,--wrap=free -Wl,--wrap=realloc -lm
rc=0
if command -v timeout >/dev/null 2>&1; then
    timeout "${TEST_TIMEOUT:-3600}" "./$OUT" "$TESTS" || rc=$?
else
    "./$OUT" "$TESTS" || rc=$?
fi
case $rc in
    0|1) ;;
    124) echo "STOP: the fuzz binary hung and was killed after ${TEST_TIMEOUT:-3600} s" >&2 ;;
    *) echo "STOP: the fuzz binary crashed (exit $rc)" >&2 ;;
esac
exit $rc
