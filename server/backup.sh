#!/bin/sh
# backup.sh DATA_DIR BACKUP_DIR KEEP - copy world.sav to BACKUP_DIR/world-<time>.sav and keep the newest KEEP.
# world.sav is replaced by rename, so a copy is always a whole file.
set -eu
DATA=${1:?data dir}
DEST=${2:?backup dir}
KEEP=${3:-24}
[ -f "$DATA/world.sav" ] || exit 0
mkdir -p "$DEST"
STAMP=$(date +%Y%m%d-%H%M%S)
cp "$DATA/world.sav" "$DEST/world-$STAMP.sav.part"
mv "$DEST/world-$STAMP.sav.part" "$DEST/world-$STAMP.sav"
# newest first; everything after the first KEEP goes
ls -1t "$DEST"/world-*.sav 2>/dev/null | tail -n +$((KEEP + 1)) | while IFS= read -r old; do rm -f -- "$old"; done
