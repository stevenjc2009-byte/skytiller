#!/bin/sh
# tools/build.sh - build Skytiller: release .3dsx + .cia (and the autotest .3dsx).
#
#   sh tools/build.sh             release 3dsx + cia
#   sh tools/build.sh autotest    only build-out/skytiller-autotest.3dsx (emulator runs)
#   sh tools/build.sh clean       remove build/, build-out/, romfs/gfx
#   sh tools/build.sh clean-variants   remove tagged test builds only (build-out/skytiller-<tag>.*,
#                                 skytiller-autotest-<tag>.*, build/{autotest,release,cia}-<tag>);
#                                 keeps skytiller.3dsx/.cia/.smdh, skytiller-autotest.3dsx, the
#                                 untagged -platonly build and every other file
#   PRIVATE=1 sh tools/build.sh   same, with the server from private/server.h built in: skytiller-private.*
#   PLATFORM_ONLY=1 sh tools/build.sh   skip source/sim (outputs *-platonly.*)
#   TAG=-builder sh tools/build.sh autotest   private build dirs/outputs (one TAG per agent)
#
# Outputs: build-out/skytiller.3dsx, build-out/skytiller.cia
# Asset overrides (default assets/...): ICON_PNG, BANNER_PNG, BANNER_WAV.
# Works from Git Bash or any sh: re-runs itself inside devkitPro's MSYS2 bash.
set -e
cd "$(dirname "$0")/.."
ROOT="$(pwd)"

if [ "$1" = "clean-variants" ]; then
    # A tag is anything after "skytiller-" / "autotest-" etc. except "autotest" and "platonly" alone.
    for f in build-out/skytiller-*.3dsx build-out/skytiller-*.cia build-out/skytiller-*.smdh build-out/skytiller-*.elf; do
        [ -f "$f" ] || continue
        case "$f" in
            build-out/skytiller-autotest.*|build-out/skytiller-platonly.*|build-out/skytiller-private.*|build-out/skytiller-autotest-platonly.*) continue ;;
        esac
        rm -f "$f" && echo "removed $f"
    done
    for d in build/autotest-* build/release-* build/cia-*; do
        [ -d "$d" ] || continue
        case "$d" in
            build/autotest-platonly|build/release-platonly|build/cia-platonly) continue ;;
        esac
        rm -rf "$d" && echo "removed $d/"
    done
    exit 0
fi

# Always hop into devkitPro's MSYS2 (Git Bash's runtime mangles the
# Windows-style DEVKITARM the installer sets).
if [ "$SKYTILLER_IN_DKP" != "1" ]; then
    DKP_BASH=/c/devkitPro/msys2/usr/bin/bash.exe
    [ -x "$DKP_BASH" ] || DKP_BASH="C:/devkitPro/msys2/usr/bin/bash.exe"
    exec "$DKP_BASH" -lc "cd '$ROOT' && SKYTILLER_IN_DKP=1 DEVKITPRO=/opt/devkitpro DEVKITARM=/opt/devkitpro/devkitARM \
        PLATFORM_ONLY='$PLATFORM_ONLY' PRIVATE='$PRIVATE' TAG='$TAG' ICON_PNG='$ICON_PNG' BANNER_PNG='$BANNER_PNG' \
        BANNER_WAV='$BANNER_WAV' sh tools/build.sh $*"
fi
export DEVKITPRO=/opt/devkitpro DEVKITARM=/opt/devkitpro/devkitARM
export PATH="/opt/devkitpro/tools/bin:$DEVKITARM/bin:$PATH"

STEP=""
trap 'if [ -n "$STEP" ]; then echo "build.sh: FAILED at step: $STEP" >&2; fi' EXIT
step() { STEP="$1"; echo "== $1"; }

ICON_PNG="${ICON_PNG:-assets/icon.png}"
BANNER_PNG="${BANNER_PNG:-assets/banner.png}"
BANNER_WAV="${BANNER_WAV:-assets/banner.wav}"
MAKEOPTS=""
SUFFIX=""
if [ "$PLATFORM_ONLY" = "1" ]; then MAKEOPTS="PLATFORM_ONLY=1"; SUFFIX="-platonly"; fi
if [ "$PRIVATE" = "1" ]; then
    [ -f private/server.h ] || { echo "PRIVATE=1 needs private/server.h" >&2; exit 1; }
    MAKEOPTS="$MAKEOPTS PRIVATE=1"; SUFFIX="$SUFFIX-private"
fi
if [ -n "$TAG" ]; then MAKEOPTS="$MAKEOPTS TAG=$TAG"; SUFFIX="$SUFFIX$TAG"; fi

if [ "$1" = "clean" ]; then
    step "make clean"
    make clean
    STEP=""
    exit 0
fi

step "check font (gfx/font.t3s)"
if [ ! -f gfx/font.t3s ]; then
    echo "gfx/font.t3s missing - run: py -3 tools/gen_font.py (from Windows)" >&2
    exit 1
fi

if [ "$1" = "autotest" ]; then
    # Emulator runs only need the autotest build; the release + CIA come from a plain build.
    step "make autotest $MAKEOPTS"
    make -j4 AUTOTEST=1 $MAKEOPTS ICON="$ICON_PNG"
    f="build-out/skytiller-autotest$SUFFIX.3dsx"
    [ -s "$f" ] || { echo "$f missing or empty" >&2; exit 1; }
    echo "ok $f ($(wc -c < "$f") bytes)"
    STEP=""
    echo "build.sh: done"
    exit 0
fi

step "make release $MAKEOPTS"
make -j4 $MAKEOPTS ICON="$ICON_PNG"

step "check CIA assets"
for f in "$ICON_PNG" "$BANNER_PNG" "$BANNER_WAV"; do
    if [ ! -f "$f" ]; then
        echo "missing $f (icon 48x48 png, banner 256x128 png, banner wav)" >&2
        exit 1
    fi
done

ELF="build/release$SUFFIX/skytiller$SUFFIX.elf"
CIA="build-out/skytiller$SUFFIX.cia"
mkdir -p "build/cia$SUFFIX" build-out

step "bannertool makebanner"
bannertool makebanner -i "$BANNER_PNG" -a "$BANNER_WAV" -o build/cia$SUFFIX/banner.bnr

step "bannertool makesmdh"
bannertool makesmdh -s "Skytiller" -l "2D rocket building and space flight" \
    -p "Skytiller" -i "$ICON_PNG" -o build/cia$SUFFIX/icon.icn

step "makerom cia"
makerom -f cia -o "$CIA" -target t -exefslogo -rsf tools/skytiller.rsf \
    -elf "$ELF" -icon build/cia$SUFFIX/icon.icn -banner build/cia$SUFFIX/banner.bnr

step "verify outputs"
for f in "build-out/skytiller$SUFFIX.3dsx" "$CIA"; do
    [ -s "$f" ] || { echo "$f missing or empty" >&2; exit 1; }
    echo "ok $f ($(wc -c < "$f") bytes)"
done
STEP=""
echo "build.sh: done"
