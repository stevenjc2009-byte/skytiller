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
# The binary's exit code is passed on (1 = failed checks or no test matched, 2 = more tests than
# T_MAX_TESTS); anything else is a crash or a hang, and says so instead of ending with a bare code.
# TEST_TIMEOUT (seconds, default 3600) kills a hung binary; 0 or no `timeout` command = no limit.
rc=0
if [ "${TEST_TIMEOUT:-3600}" != 0 ] && command -v timeout >/dev/null 2>&1; then
    timeout "${TEST_TIMEOUT:-3600}" "./build-host/tests$TAG.exe" "$@" || rc=$?
else
    "./build-host/tests$TAG.exe" "$@" || rc=$?
fi
case $rc in
    0|1) ;;
    2) echo "STOP: the test runner stopped (exit 2): more tests than T_MAX_TESTS in tests/test_main.c" >&2 ;;
    124) echo "STOP: the test binary hung and was killed after ${TEST_TIMEOUT:-3600} s (TEST_TIMEOUT)" >&2 ;;
    *) echo "STOP: the test binary crashed (exit $rc)" >&2 ;;
esac
[ "$rc" -eq 0 ] || exit "$rc"
if [ $# -eq 0 ]; then
    gcc -std=gnu11 -Wall -Wextra -o "build-host/check_sprites$TAG.exe" tools/art/check_sprites.c -lm
    "./build-host/check_sprites$TAG.exe"
fi
