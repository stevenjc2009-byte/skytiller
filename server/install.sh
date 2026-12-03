#!/bin/bash
# install.sh - install the Skytiller server inside a Debian 12/13 container, as root. Safe to run again.
#
#   bash install.sh [--code TEXT] [--playit]
#
# Expects the source at /opt/skytiller-server/src (server/ and source/net/); if this script sits in a
# different copy of that tree, the tree is copied there first.
#   - installs gcc + make, builds, runs the new binary's --selftest, then installs it
#   - user `skytiller`, data /var/lib/skytiller, join code in /etc/skytiller/server.conf (mode 640)
#   - systemd service `skytiller` (sandboxed, 96 MB cap), hourly backups (24 kept)
#   - commands: update, status
#   - --playit: the playit.gg agent, IPv6 off in the container, then the claim steps
set -eu

PREFIX=/opt/skytiller-server
SRC=$PREFIX/src
DATA=/var/lib/skytiller
BACKUPS=/var/backups/skytiller
CONF=/etc/skytiller/server.conf
PORT=25580
CODE=""
PLAYIT=0
HERE=$(cd "$(dirname "$0")" && pwd)

say() { printf '%s\n' "$*"; }
die() { printf 'install.sh: %s\n' "$*" >&2; exit 1; }

while [ $# -gt 0 ]; do
    case "$1" in
        --code) [ $# -ge 2 ] || die "--code needs a value"; CODE=$2; shift 2 ;;
        --playit) PLAYIT=1; shift ;;
        -h|--help) sed -n '2,13p' "$0"; exit 0 ;;
        *) die "unknown option $1" ;;
    esac
done
[ "$(id -u)" -eq 0 ] || die "run as root"
case "$CODE" in *[!A-Za-z0-9-]*) die "--code may only hold letters, digits and -" ;; esac
[ "${#CODE}" -le 11 ] || die "--code is at most 11 characters"
export DEBIAN_FRONTEND=noninteractive

say "== packages"
apt-get update -qq
apt-get install -y -qq gcc make libc6-dev ca-certificates >/dev/null

say "== source"
if [ "$HERE" != "$SRC/server" ]; then
    [ -f "$HERE/Makefile" ] && [ -d "$HERE/../source/net" ] || die "no server/ + source/net/ next to install.sh and none in $SRC"
    mkdir -p "$SRC"
    cp -a "$HERE/.." "$SRC.new"
    rm -rf "$SRC"
    mv "$SRC.new" "$SRC"
fi
[ -f "$SRC/server/Makefile" ] || die "$SRC/server/Makefile missing"

say "== build"
BUILD=$(mktemp -d)
cp -a "$SRC/server" "$SRC/source" "$BUILD/"
make -C "$BUILD/server" CC=gcc >"$BUILD/build.log" 2>&1 || { tail -30 "$BUILD/build.log"; die "build failed"; }
"$BUILD/server/skytiller-server" --selftest || die "selftest of the new binary failed, nothing installed"
mkdir -p "$PREFIX/bin"
if [ -f "$PREFIX/bin/skytiller-server" ]; then cp -a "$PREFIX/bin/skytiller-server" "$PREFIX/bin/skytiller-server.prev"; fi
install -m 755 "$BUILD/server/skytiller-server" "$PREFIX/bin/skytiller-server.new"
mv "$PREFIX/bin/skytiller-server.new" "$PREFIX/bin/skytiller-server"
rm -rf "$BUILD"

say "== user and folders"
getent group skytiller >/dev/null || groupadd --system skytiller
id skytiller >/dev/null 2>&1 || useradd --system --gid skytiller --home-dir "$DATA" --shell /usr/sbin/nologin --no-create-home skytiller
install -d -o skytiller -g skytiller -m 700 "$DATA" "$BACKUPS"
install -d -o root -g skytiller -m 750 /etc/skytiller

say "== join code"
if [ -n "$CODE" ] || [ ! -f "$CONF" ]; then
    if [ -z "$CODE" ]; then CODE=$(head -c 400 /dev/urandom | LC_ALL=C tr -dc A-Z2-9 | cut -c1-8); GENERATED=1; fi
    (umask 027; printf 'SKYTILLER_CODE=%s\n' "$CODE" >"$CONF.new")   # only here: apt must be able to read its key file
    chown root:skytiller "$CONF.new"
    chmod 640 "$CONF.new"
    mv "$CONF.new" "$CONF"
    say "join code: $CODE${GENERATED:+ (generated; kept in $CONF)}"
else
    say "join code: kept as it is in $CONF"
fi

say "== scripts"
install -m 755 "$SRC/server/backup.sh" "$PREFIX/bin/skytiller-backup"
install -m 755 "$SRC/server/update.sh" /usr/local/bin/update
install -m 755 "$SRC/server/status.sh" /usr/local/bin/skytiller-status
ln -sf skytiller-status /usr/local/bin/status
install -m 644 "$SRC/server/probe.py" "$PREFIX/probe.py"

say "== systemd"
cat >/etc/systemd/system/skytiller.service <<UNIT
[Unit]
Description=Skytiller multiplayer server
After=network-online.target
Wants=network-online.target

[Service]
User=skytiller
Group=skytiller
EnvironmentFile=$CONF
ExecStart=$PREFIX/bin/skytiller-server --port $PORT --data $DATA
Restart=on-failure
RestartSec=3
TimeoutStopSec=15
NoNewPrivileges=true
ProtectSystem=strict
ProtectHome=true
PrivateTmp=true
PrivateDevices=true
ReadWritePaths=$DATA
MemoryMax=96M
LimitCORE=0

[Install]
WantedBy=multi-user.target
UNIT
cat >/etc/systemd/system/skytiller-backup.service <<UNIT
[Unit]
Description=Skytiller world backup

[Service]
Type=oneshot
User=skytiller
Group=skytiller
ExecStart=$PREFIX/bin/skytiller-backup $DATA $BACKUPS 24
NoNewPrivileges=true
ProtectSystem=strict
ProtectHome=true
PrivateTmp=true
PrivateDevices=true
ReadWritePaths=$BACKUPS
UNIT
cat >/etc/systemd/system/skytiller-backup.timer <<UNIT
[Unit]
Description=Hourly Skytiller world backup

[Timer]
OnCalendar=hourly
Persistent=true

[Install]
WantedBy=timers.target
UNIT
systemctl daemon-reload
systemctl enable skytiller.service skytiller-backup.timer >/dev/null 2>&1
systemctl restart skytiller.service
systemctl start skytiller-backup.timer

if [ "$PLAYIT" -eq 1 ]; then
    say "== playit.gg agent"
    apt-get install -y -qq curl gpg >/dev/null
    # playit's own steps for Debian, from https://packages.playit.gg/ (2026-12-03)
    KEYTMP=$(mktemp)
    curl -fsSL https://packages.playit.gg/keys/playit.gpg -o "$KEYTMP" || die "could not download the playit signing key"
    gpg --dearmor --yes -o /usr/share/keyrings/playit.gpg "$KEYTMP" || die "the playit signing key is not a key"
    rm -f "$KEYTMP"
    chmod 644 /usr/share/keyrings/playit.gpg
    rm -f /etc/apt/sources.list.d/playit-cloud.list
    printf '%s
' 'deb [signed-by=/usr/share/keyrings/playit.gpg] https://packages.playit.gg/data/debian ./' >/etc/apt/sources.list.d/playit.list
    apt-get update -qq
    apt-get install -y -qq --no-install-recommends playit >/dev/null
    cat >/etc/sysctl.d/99-skytiller-no-ipv6.conf <<SYS
net.ipv6.conf.all.disable_ipv6 = 1
net.ipv6.conf.default.disable_ipv6 = 1
net.ipv6.conf.lo.disable_ipv6 = 1
SYS
    sysctl -q -p /etc/sysctl.d/99-skytiller-no-ipv6.conf || say "(could not apply the IPv6 setting now; it applies on the next boot)"
fi

say "== check"
sleep 2
systemctl is-active --quiet skytiller.service || { journalctl -u skytiller -n 20 --no-pager || true; die "service is not running"; }
/usr/local/bin/status || true
say ""
say "Server is running on UDP port $PORT."
if [ "$PLAYIT" -eq 1 ]; then
cat <<'STEPS'

Make it reachable from the internet (playit.gg, done by you, in this order):
  1. In this container run:   /bin/playit setup
     It prints a claim link. Open it in a browser, sign in, and approve the agent.
  2. On the playit.gg dashboard: Tunnels -> Add Tunnel -> UDP (custom), local address 127.0.0.1, port 25580.
  3. The dashboard shows the public address to type into the game, with the join code above.
Nothing secret is printed or stored by this script; the agent keeps its own key under /etc/playit/.
STEPS
fi
