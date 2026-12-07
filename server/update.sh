#!/bin/bash
# update - rebuild the Skytiller server from new source and swap it in, rolling back if it does not run.
#
#   update NEW_SOURCE        a bundle .tar.gz from server/make-bundle.sh, or an unpacked folder holding
#                            server/ and source/net/
#
# The new source is built in a scratch folder and its --selftest must pass before anything live changes.
# Then the old binary is kept as skytiller-server.prev, the new one goes in, the service restarts, and if
# it is not running 5 seconds later (or does not answer the probe) the old binary is put back.
set -eu
PREFIX=/opt/skytiller-server
SRC=$PREFIX/src
NEW=${1:-}
[ "$(id -u)" -eq 0 ] || { echo "update: run as root" >&2; exit 1; }
[ -n "$NEW" ] || { sed -n '2,10p' "$0"; exit 2; }
# install.sh --purge-build-tools removes the compiler after installing; an update needs it back, and the
# container's firewall must let the package mirror through (HTTPS only by default - see harden-firewall.sh).
REBUILT_TOOLS=0
if ! command -v make >/dev/null 2>&1 || ! command -v gcc >/dev/null 2>&1; then
    echo "update: no compiler here (purged by install.sh --purge-build-tools), installing build-essential..."
    DEBIAN_FRONTEND=noninteractive apt-get install -y build-essential >/dev/null || { echo "update: cannot install build-essential" >&2; exit 1; }
    REBUILT_TOOLS=1
fi
WORK=$(mktemp -d)
trap 'rm -rf "$WORK"' EXIT
if [ -d "$NEW" ]; then
    cp -a "$NEW/." "$WORK/tree"
else
    mkdir "$WORK/tree"
    tar -xzf "$NEW" -C "$WORK/tree" --strip-components=1 --no-same-owner
fi
[ -f "$WORK/tree/server/Makefile" ] && [ -d "$WORK/tree/source/net" ] || { echo "update: that is not a server source tree" >&2; exit 1; }
echo "building..."
make -C "$WORK/tree/server" CC=gcc >"$WORK/build.log" 2>&1 || { tail -30 "$WORK/build.log"; echo "update: build failed, nothing changed" >&2; exit 1; }
"$WORK/tree/server/skytiller-server" --selftest || { echo "update: selftest of the new build failed, nothing changed" >&2; exit 1; }

BIN=$PREFIX/bin/skytiller-server
cp -a "$BIN" "$BIN.prev"
install -m 755 "$WORK/tree/server/skytiller-server" "$BIN.new"
mv "$BIN.new" "$BIN"
systemctl reset-failed skytiller.service 2>/dev/null || true     # a manual restart counts against the unit's StartLimitBurst
systemctl restart skytiller.service
sleep 5
OK=1
systemctl is-active --quiet skytiller.service || OK=0
if [ "$OK" = 1 ] && command -v python3 >/dev/null 2>&1 && [ -f "$WORK/tree/server/probe.py" ]; then
    # the code goes in through the environment, never on a command line (ps shows those to everyone)
    CODE=$(sed -n 's/^SKYTILLER_CODE=//p' /etc/skytiller/server.conf)
    ANSWER=$(SKYTILLER_CODE="$CODE" python3 "$WORK/tree/server/probe.py" --name UpdateChk --cid 7 --hold 0 --bye 2>&1) || case $ANSWER in
        *"REFUSED reason=1"*) ;;            # full: two players came straight back, so it runs
        *) OK=0 ;;
    esac
fi
if [ "$OK" = 0 ]; then
    echo "update: the new build does not run, putting the old one back" >&2
    cp -a "$BIN.prev" "$BIN.new"             # not onto $BIN: cp onto a running binary fails (Text file busy)
    mv -f "$BIN.new" "$BIN"
    systemctl reset-failed skytiller.service 2>/dev/null || true
    systemctl restart skytiller.service
    sleep 2
    systemctl is-active --quiet skytiller.service && echo "rolled back, the old server is running" >&2 || echo "update: the OLD server is not running either, see: journalctl -u skytiller" >&2
    exit 1
fi
rm -rf "$SRC.prev"
[ -d "$SRC" ] && mv "$SRC" "$SRC.prev"
cp -a "$WORK/tree" "$SRC"
install -m 755 "$SRC/server/backup.sh" "$PREFIX/bin/skytiller-backup"     # the helper scripts too
install -m 755 "$SRC/server/status.sh" /usr/local/bin/skytiller-status
install -m 644 "$SRC/server/probe.py" "$PREFIX/probe.py"
install -m 755 "$SRC/server/update.sh" /usr/local/bin/update
if [ "$REBUILT_TOOLS" = 1 ]; then       # put the container back to having no compiler
    DEBIAN_FRONTEND=noninteractive apt-get purge -y build-essential gcc g++ make cpp >/dev/null 2>&1 || true
    DEBIAN_FRONTEND=noninteractive apt-get autoremove --purge -y >/dev/null 2>&1 || true
fi
echo "updated, running. (previous binary kept as $BIN.prev, previous source as $SRC.prev)"
