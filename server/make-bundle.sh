#!/bin/sh
# make-bundle.sh [OUT.tar.gz] - pack what the server needs (server/ and source/net/) for proxmox-install.sh
# and `update`. Default output: skytiller-server-bundle.tar.gz next to this script.
set -eu
HERE=$(cd "$(dirname "$0")" && pwd)
ROOT=$(cd "$HERE/.." && pwd)
OUT=${1:-$HERE/skytiller-server-bundle.tar.gz}
case "$OUT" in /*) ;; *) OUT=$(pwd)/$OUT ;; esac
STAGE=$(mktemp -d)
trap 'rm -rf "$STAGE"' EXIT
T=$STAGE/skytiller-server-src
mkdir -p "$T/server" "$T/source/net"
for f in Makefile main.c store.c store.h selftest.c selftest.h net_kit.h install.sh backup.sh update.sh status.sh probe.py harden-firewall.sh; do
    [ -f "$HERE/$f" ] || { echo "make-bundle: server/$f missing" >&2; exit 1; }
    cp "$HERE/$f" "$T/server/$f"
done
cp "$ROOT"/source/net/net_buf.* "$ROOT"/source/net/net_link* "$ROOT"/source/net/net_relay* "$ROOT"/source/net/net_proto.h "$ROOT"/source/net/net_mark.h "$T/source/net/"
chmod 755 "$T"/server/*.sh
printf '%s %s\n' "$(cd "$ROOT" && git rev-parse --short HEAD 2>/dev/null || echo nogit)" "$(date -u +%Y-%m-%dT%H:%MZ)" >"$T/VERSION"
tar -C "$STAGE" --owner=0 --group=0 --numeric-owner -czf "$OUT" skytiller-server-src
echo "$OUT ($(wc -c <"$OUT") bytes)"
