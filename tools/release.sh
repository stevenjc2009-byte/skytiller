#!/bin/sh
# release.sh - build-out/update.txt for the in-game updater, from the public CIA.
#   sh tools/release.sh "WHAT IS NEW" "ANOTHER LINE"      (up to 6 lines, 47 letters each)
# Put skytiller.cia, skytiller.3dsx and update.txt on the GitHub release named v<GAME_VERSION>.
# The private build (skytiller-private.*) never goes there: this stops if the public build holds its server.
set -e
cd "$(dirname "$0")/.."
V=$(sed -nE 's/.*GAME_VERSION "([0-9.]+)".*/\1/p' source/core/version.h)
CIA=build-out/skytiller.cia
ELF=build/release/skytiller.elf
[ -s "$CIA" ] && [ -s "$ELF" ] || { echo "run sh tools/build.sh first" >&2; exit 1; }
if [ -f private/server.h ]; then
    for k in ADDR CODE; do
        S=$(sed -nE "s/.*BAKED_$k \"(.*)\".*/\1/p" private/server.h)
        if [ -n "$S" ] && grep -aqF -- "$S" "$ELF" build-out/skytiller.3dsx; then
            echo "STOP: the public build holds the private server ($k)" >&2
            exit 1
        fi
    done
fi
{
    printf 'skytiller-update 1\nversion=%s\nsize=%s\nsha256=%s\n' "$V" "$(wc -c < "$CIA" | tr -d ' ')" "$(sha256sum "$CIA" | cut -c1-64)"
    for n in "$@"; do printf 'note=%s\n' "$n"; done
} > build-out/update.txt
echo "v$V"
cat build-out/update.txt
