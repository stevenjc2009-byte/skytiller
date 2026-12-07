#!/bin/sh
# paint_sabotage.sh - red-arm proof for tests/test_paint_pattern.c: each arm breaks ONE rule of source/sim/paint.h
# in a COPY (nothing in the tree is touched) and the paint tests must go red. Usage: sh tools/art/paint_sabotage.sh <scratch dir>
set -e
cd "$(dirname "$0")/../.."
ONLY="$2"; W="$1"; [ -n "$W" ] || { echo "usage: $0 <scratch dir>"; exit 2; }
arm() {   # name  sed-expression   (optional 2nd script arg: only arms whose name contains it)
    case "$1" in *"$ONLY"*) ;; *) return ;; esac
    rm -rf "$W/a"; mkdir -p "$W/a/build"
    cp -r source tests server "$W/a/"
    sed -i "$2" "$W/a/source/sim/paint.h"
    if cmp -s source/sim/paint.h "$W/a/source/sim/paint.h"; then echo "ARM $1: PATCH DID NOT APPLY"; return; fi
    SRCS="$(cd "$W/a" && ls source/core/*.c source/sim/*.c source/net/*.c tests/*.c 2>/dev/null || true)"
    ( cd "$W/a" && gcc -std=c99 -O0 -w -DNET_TEST_SIM -I source -o t.exe $SRCS -lm ) || { echo "ARM $1: BUILD FAILED"; return; }
    out="$(cd "$W/a" && ./t.exe paint 2>&1 || true)"
    echo "ARM $1: $(echo "$out" | grep -c 'FAIL\|failed') fail-lines; $(echo "$out" | grep -E 'PASSED|FAILED' | tr '\n' ' ')"
    echo "$out" | grep -E "^FAIL|test_paint_pattern.c:[0-9]+" | head -2
}
arm A-impure-red       's/{ 255, 0, 0 }, { 255, 128, 0 }/{ 200, 40, 40 }, { 255, 128, 0 }/'
arm B-ok-allows-bits67 's/v < ((unsigned)PAINT_PATTERNS << PAINT_PATTERN_SHIFT)/v < 256u/'
arm C-all-kinds        's/(pattern <= PAT_STRIPE || kind == PK_TANK || kind == PK_SHELL)/1/'
arm D-nondeterministic 's/int n = paint_pattern_rects(pattern, r), slot = PAINT_SLOT_BARE;/static int flip; int n = paint_pattern_rects(pattern, r), slot = PAINT_SLOT_BARE; if (++flip % 7 == 0) u += 0.3f;/'
arm E-checker-parity   's/(col + row) % 2 == 0 ? PAINT_SLOT_DARK/(col + row) % 2 == 1 ? PAINT_SLOT_DARK/'
arm F-qr-no-degrade    's/return paint_pattern(v) <= PAT_STRIPE ? (unsigned)v : (unsigned)paint_color(v);/return (unsigned)v;/'
arm G-dark-not-dark    's/paint_rgb((uint8_t)PAINT_COLORS, 0.0f, rgb); }/paint_rgb((uint8_t)1, 0.0f, rgb); }/'
arm H-at-skips-last    's/for (int i = 0; i < n; i++)\r\?$/for (int i = 0; i < n - 1; i++)/'
arm I-ok-no-patterns   's/v < ((unsigned)PAINT_PATTERNS << PAINT_PATTERN_SHIFT)/v < 16u/'
arm J-sides-moved      's/0.10f, 0.0f, 0.22f, 1.0f, PAINT_SLOT_DARK/0.30f, 0.0f, 0.42f, 1.0f, PAINT_SLOT_DARK/'
