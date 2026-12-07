#!/bin/sh
# release.sh - build-out/update.txt for the in-game updater, from the public CIA.
#   sh tools/release.sh "WHAT IS NEW" "ANOTHER LINE"      (up to 6 lines; the game shows the first 47 letters of each, longer or odd lines are refused)
# Put skytiller.cia, skytiller.3dsx and update.txt on the GitHub release named v<GAME_VERSION>.
# The private build (skytiller-private.*) never goes there: this stops if the public build holds its server.
set -e
cd "$(dirname "$0")/.."
# Notes first (cheap, needs no build): the game's reader (net/updfeed.c take_note) keeps the first
# UPD_NOTE_LEN - 1 letters of a note, upper-cases a-z and silently drops every other letter outside
# ' '..'Z'. Anything it would cut or drop is refused here, so the player sees the whole note.
NLEN=$(sed -nE 's/^#define UPD_NOTE_LEN +([0-9]+).*/\1/p' source/net/updfeed.h)
case $NLEN in ''|*[!0-9]*) echo "STOP: UPD_NOTE_LEN not found in source/net/updfeed.h" >&2; exit 1 ;; esac
NMAX=$((NLEN - 1))
[ $# -le 6 ] || { echo "STOP: at most 6 note lines, got $#" >&2; exit 1; }
for n in "$@"; do
    [ -n "$n" ] || { echo "STOP: an empty note line (the game drops it)" >&2; exit 1; }
    [ "$(printf '%s' "$n" | LC_ALL=C tr -cd ' -Za-z')" = "$n" ] || { echo "STOP: note has letters the game drops (only A-Z, a-z, digits, space and common punctuation show): $n" >&2; exit 1; }
    [ ${#n} -le "$NMAX" ] || { echo "STOP: note longer than the $NMAX letters the game shows: $n" >&2; exit 1; }
done
V=$(sed -nE 's/.*GAME_VERSION "([0-9.]+)".*/\1/p' source/core/version.h)
CIA=build-out/skytiller.cia
ELF=build/release/skytiller.elf
[ -s "$CIA" ] && [ -s "$ELF" ] && [ -s build-out/skytiller.3dsx ] || { echo "run sh tools/build.sh first" >&2; exit 1; }
# The updater compares update.txt's version with the one built into the game: a stale build (or a version
# that is not x.y.z with up to 3 digits each) would make every player update to the same version for ever.
printf '%s\n' "$V" | grep -qE '^[0-9]{1,3}\.[0-9]{1,3}\.[0-9]{1,3}$' || { echo "STOP: GAME_VERSION '$V' is not x.y.z" >&2; exit 1; }
grep -aqF -- "Skytiller/$V" "$ELF" || { echo "STOP: $ELF is not version $V - run sh tools/build.sh" >&2; exit 1; }
[ -z "$(find "$ELF" -newer "$CIA")" ] || { echo "STOP: $CIA is older than $ELF - run sh tools/build.sh" >&2; exit 1; }
if [ -f private/server.h ]; then
    for k in ADDR CODE; do
        S=$(sed -nE "s/.*BAKED_$k \"(.*)\".*/\1/p" private/server.h)
        if [ -n "$S" ] && grep -aqF -- "$S" "$ELF" build-out/skytiller.3dsx; then
            echo "STOP: the public build holds the private server ($k)" >&2
            exit 1
        fi
    done
fi
# The game's reader (net/updfeed.c) rejects the WHOLE file for a line over 127 bytes, a file over 2048
# bytes or a size over 64 MiB: every player would see BAD ANSWER FROM GITHUB. Stop here instead.
SIZE=$(wc -c < "$CIA" | tr -d ' ')
SHA=$(sha256sum "$CIA" | cut -c1-64)
printf '%s\n' "$SHA" | grep -qE '^[0-9a-f]{64}$' || { echo "STOP: no SHA-256 of $CIA" >&2; exit 1; }
[ "$SIZE" -gt 0 ] && [ "$SIZE" -le 67108864 ] || { echo "STOP: $CIA size $SIZE is outside 1..64 MiB" >&2; exit 1; }
{
    printf 'skytiller-update 1\nversion=%s\nsize=%s\nsha256=%s\n' "$V" "$SIZE" "$SHA"
    for n in "$@"; do printf 'note=%s\n' "$n"; done
} > build-out/update.txt
[ "$(wc -c < build-out/update.txt)" -le 2048 ] || { echo "STOP: update.txt is over 2048 bytes" >&2; exit 1; }
echo "v$V"
cat build-out/update.txt
# The install QR of this release (FBI > Remote Install > Scan QR): build-out/qr/skytiller-v<V>-qr.png.
# Its URL answers only once the GitHub release v<V> is published: run again after publishing to check it.
# Exit 3 = only the URL does not answer: expected before publishing, a failure after (RELEASE_PUBLISHED=1).
rc=0
py -3 -X utf8 tools/release_qr.py "$V" || rc=$?
case $rc in
    0) ;;
    3) [ -z "${RELEASE_PUBLISHED:-}" ] || { echo "STOP: the published release v$V does not answer at its QR URL" >&2; exit 3; }
       echo "NOTE: release v$V is not published yet (its URL does not answer): publish, then run with RELEASE_PUBLISHED=1" >&2 ;;
    *) echo "STOP: the install QR check failed (exit $rc)" >&2; exit "$rc" ;;
esac
