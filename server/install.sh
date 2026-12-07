#!/bin/bash
# install.sh - install the Skytiller server inside a Debian 12/13 container, as root. Safe to run again.
#
#   bash install.sh [--code-file FILE | --code TEXT] [--playit] [--purge-build-tools]
#
# Expects the source at /opt/skytiller-server/src (server/ and source/net/); if this script sits in a
# different copy of that tree, the tree is copied there first.
#   - installs gcc + make, builds, runs the new binary's --selftest, then installs it
#   - user `skytiller`, data /var/lib/skytiller, join code in /etc/skytiller/server.conf (mode 640)
#   - systemd service `skytiller` (sandboxed, 96 MB cap), hourly backups (24 kept)
#   - commands: update, status
#   - --playit: the playit.gg agent (own user, sandboxed unit), then the claim steps
#   - IPv6 is switched off in the container always (the firewall in harden-firewall.sh only covers IPv4)
#
# Join code: at least 8 and at most 11 characters (letters and digits only: the game
# keyboard drops everything else, so no player could ever type a code with a - or a space in it). Give it as --code-file FILE (first
# line of the file), or in the environment variable SKYTILLER_CODE, or --code TEXT (visible to `ps` while
# this runs, so prefer the other two). With none of them a random 10-character code is made. The code is
# only printed when this script made it. An existing server.conf is kept (and a warning is printed if its
# code is shorter than 8, because the server then still starts: a refusal there would take the live
# server down on an update).
#
# The service runs with the strictest sandbox the container allows: it is installed at the strongest level,
# and if the service does not stay up (or crashes on stop) it steps down a level and says so.
#   --purge-build-tools   remove gcc/make after installing (update puts them back for the length of an
#                         update, then removes them again). Default: keep them, see the notes in the docs.
set -eu

PREFIX=/opt/skytiller-server
SRC=$PREFIX/src
DATA=/var/lib/skytiller
BACKUPS=/var/backups/skytiller
CONF=/etc/skytiller/server.conf
PORT=25580
CODE_MIN=8
CODE=${SKYTILLER_CODE:-}
unset SKYTILLER_CODE            # not passed on to anything this script starts
PLAYIT=0
PURGE=0
GENERATED=""
HERE=$(cd "$(dirname "$0")" && pwd)

say() { printf '%s\n' "$*"; }
die() { printf 'install.sh: %s\n' "$*" >&2; exit 1; }

while [ $# -gt 0 ]; do
    case "$1" in
        --code) [ $# -ge 2 ] || die "--code needs a value"; CODE=$2; shift 2 ;;
        --code-file) [ $# -ge 2 ] || die "--code-file needs a file"; [ -f "$2" ] || die "no such file: $2"; IFS= read -r CODE <"$2" || [ -n "$CODE" ]; shift 2 ;;
        --playit) PLAYIT=1; shift ;;
        --purge-build-tools) PURGE=1; shift ;;
        -h|--help) sed -n '2,25p' "$0"; exit 0 ;;
        *) die "unknown option $1" ;;
    esac
done
[ "$(id -u)" -eq 0 ] || die "run as root"
CODE=${CODE%$'\r'}
case "$CODE" in *[!A-Za-z0-9]*) die "the join code may only hold letters and digits" ;; esac
[ "${#CODE}" -le 11 ] || die "the join code is at most 11 characters"
if [ -n "$CODE" ] && [ "${#CODE}" -lt "$CODE_MIN" ]; then die "the join code must be at least $CODE_MIN characters (it is the only thing keeping strangers out)"; fi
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
    if [ -z "$CODE" ]; then CODE=$(head -c 400 /dev/urandom | LC_ALL=C tr -dc A-Z2-9 | cut -c1-10); GENERATED=1; fi
    [ "${#CODE}" -ge "$CODE_MIN" ] || die "could not make a join code"
    (umask 027; printf 'SKYTILLER_CODE=%s\n' "$CODE" >"$CONF.new")   # group skytiller reads it (the service's EnvironmentFile)
    chown root:skytiller "$CONF.new"
    chmod 640 "$CONF.new"
    mv "$CONF.new" "$CONF"
    if [ -n "$GENERATED" ]; then say "join code: $CODE (generated; kept in $CONF)"; else say "join code: set from what you gave (not shown); kept in $CONF"; fi
else
    say "join code: kept as it is in $CONF"
    OLD=$(sed -n 's/^SKYTILLER_CODE=//p' "$CONF")
    if [ "${#OLD}" -lt "$CODE_MIN" ]; then
        say "WARNING: the code in $CONF is shorter than $CODE_MIN characters (or empty). The server still starts"
        say "         with it, but strangers can guess it. Set a longer one:  install.sh --code-file FILE"
    fi
    case "$OLD" in *[!A-Za-z0-9]*)
        say "WARNING: the code in $CONF holds a character that is not a letter or digit. The server now refuses to start"
        say "         with it (the game could never send it). Set a new one:  install.sh --code-file FILE" ;;
    esac
    unset OLD
fi

say "== scripts"
install -m 755 "$SRC/server/backup.sh" "$PREFIX/bin/skytiller-backup"
install -m 755 "$SRC/server/update.sh" /usr/local/bin/update
install -m 755 "$SRC/server/status.sh" /usr/local/bin/skytiller-status
ln -sf skytiller-status /usr/local/bin/status
install -m 644 "$SRC/server/probe.py" "$PREFIX/probe.py"

say "== systemd"
# write_unit LEVEL: 2 = full sandbox, 1 = without the directives that mount things (an unprivileged
# container can refuse those with status 226/NAMESPACE), 0 = the unit as it was before the hardening.
write_unit() {
    local lvl=$1
    {
        cat <<UNIT
[Unit]
Description=Skytiller multiplayer server
After=network-online.target
Wants=network-online.target
StartLimitIntervalSec=300
StartLimitBurst=5

[Service]
User=skytiller
Group=skytiller
EnvironmentFile=$CONF
ExecStart=$PREFIX/bin/skytiller-server --port $PORT --data $DATA
Restart=on-failure
RestartSec=3
RestartPreventExitStatus=2
TimeoutStopSec=15
NoNewPrivileges=true
ProtectSystem=strict
ProtectHome=true
PrivateTmp=true
PrivateDevices=true
ReadWritePaths=$DATA
MemoryMax=96M
LimitCORE=0
UNIT
        if [ "$lvl" -ge 1 ]; then cat <<UNIT
TasksMax=32
CapabilityBoundingSet=
AmbientCapabilities=
RestrictAddressFamilies=AF_INET AF_UNIX
SystemCallFilter=@system-service
SystemCallArchitectures=native
MemoryDenyWriteExecute=true
LockPersonality=true
RestrictNamespaces=true
RestrictRealtime=true
RestrictSUIDSGID=true
UMask=0077
LimitNOFILE=256
UNIT
        fi
        if [ "$lvl" -ge 2 ]; then cat <<UNIT
ProtectKernelTunables=true
ProtectKernelModules=true
ProtectKernelLogs=true
ProtectControlGroups=true
ProtectProc=invisible
ProcSubset=pid
UNIT
        fi
        printf '\n[Install]\nWantedBy=multi-user.target\n'
    } >/etc/systemd/system/skytiller.service
}
# unit_ok SINCE: the service is up, stays up, stops cleanly (the stop runs the final save, which is
# where a too-strict syscall filter would kill it), and answers the probe.
unit_ok() {
    local since=$1 now
    sleep 3
    systemctl is-active --quiet skytiller.service || return 1
    systemctl restart skytiller.service || return 1
    sleep 3
    systemctl is-active --quiet skytiller.service || return 1
    if journalctl -u skytiller.service --since "$since" --no-pager 2>/dev/null | grep -qE 'status=(31/SYS|226/NAMESPACE|[0-9]+/(SEGV|KILL|ABRT))|Failed with result|bad system call'; then return 1; fi
    if command -v python3 >/dev/null 2>&1; then
        now=$(sed -n 's/^SKYTILLER_CODE=//p' "$CONF")
        # the code goes in through the environment, not the command line
        ANSWER=$(SKYTILLER_CODE="$now" python3 "$PREFIX/probe.py" --port "$PORT" --name InstallChk --cid 9 --hold 0 --bye 2>&1) || case $ANSWER in
            *"REFUSED reason=1"*) ;;
            *) return 1 ;;
        esac
    fi
    return 0
}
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
LEVEL_USED=""
for lvl in 2 1 0; do
    T0=$(date '+%Y-%m-%d %H:%M:%S')
    write_unit "$lvl"
    systemctl daemon-reload
    systemctl enable skytiller.service skytiller-backup.timer >/dev/null 2>&1
    systemctl reset-failed skytiller.service 2>/dev/null || true     # restarts count against StartLimitBurst
    systemctl restart skytiller.service || true
    if unit_ok "$T0"; then LEVEL_USED=$lvl; break; fi
    say "sandbox level $lvl did not hold (journalctl -u skytiller shows why), trying a weaker one"
    systemctl stop skytiller.service || true
    systemctl reset-failed skytiller.service 2>/dev/null || true
done
if [ -z "$LEVEL_USED" ] && [ -f "$PREFIX/bin/skytiller-server.prev" ]; then
    # nothing keeps the new binary running: put the one from before this run back (by rename: cp onto a
    # running binary fails with "Text file busy") so a failed re-run does not leave a crash-looping server
    say "the new server does not stay up under any unit, putting the previous binary back"
    systemctl stop skytiller.service || true
    cp -a "$PREFIX/bin/skytiller-server.prev" "$PREFIX/bin/skytiller-server.new" && mv -f "$PREFIX/bin/skytiller-server.new" "$PREFIX/bin/skytiller-server"
    systemctl reset-failed skytiller.service 2>/dev/null || true
    systemctl restart skytiller.service || true
    sleep 3
    if systemctl is-active --quiet skytiller.service; then say "rolled back: the previous server is running (with the plain unit)"; fi
fi
[ -n "$LEVEL_USED" ] || { journalctl -u skytiller -n 20 --no-pager || true; die "the service does not run even with the plain unit"; }
case $LEVEL_USED in
    2) say "sandbox: full" ;;
    1) say "WARNING: sandbox reduced - ProtectKernel*/ProtectControlGroups/ProtectProc/ProcSubset left out (this container refuses them)" ;;
    0) say "WARNING: sandbox NOT hardened - the container refused the extra directives; the plain unit is in use" ;;
esac
systemctl start skytiller-backup.timer
if command -v systemd-analyze >/dev/null 2>&1; then systemd-analyze security skytiller.service --no-pager 2>/dev/null | tail -1 || true; fi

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
    printf '%s\n' 'deb [signed-by=/usr/share/keyrings/playit.gpg] https://packages.playit.gg/data/debian ./' >/etc/apt/sources.list.d/playit.list
    apt-get update -qq
    apt-get install -y -qq --no-install-recommends playit >/dev/null
    # the agent gets its own user and a sandbox (a drop-in over the package's unit, so the package keeps owning
    # the unit). Only directives that the server's own unit already proved this container accepts. If the
    # tunnel ever fails to start after this, undo with:
    #   rm -r /etc/systemd/system/playit.service.d && systemctl daemon-reload && systemctl restart playit
    getent group playit >/dev/null || groupadd --system playit
    id playit >/dev/null 2>&1 || useradd --system --gid playit --home-dir /etc/playit --shell /usr/sbin/nologin --no-create-home playit
    install -d -o playit -g playit -m 700 /etc/playit
    chown -R playit:playit /etc/playit
    mkdir -p /etc/systemd/system/playit.service.d
    cat >/etc/systemd/system/playit.service.d/10-skytiller-sandbox.conf <<UNIT
[Service]
User=playit
Group=playit
NoNewPrivileges=true
ProtectSystem=strict
ProtectHome=true
PrivateTmp=true
PrivateDevices=true
ReadWritePaths=/etc/playit
CapabilityBoundingSet=
AmbientCapabilities=
RestrictAddressFamilies=AF_INET AF_INET6 AF_UNIX AF_NETLINK
RestrictNamespaces=true
RestrictRealtime=true
RestrictSUIDSGID=true
LockPersonality=true
UMask=0077
TasksMax=128
MemoryMax=128M
LimitCORE=0
UNIT
    systemctl daemon-reload
fi

# IPv6 off in the container: the firewall written by harden-firewall.sh only filters IPv4, and the game
# server only listens on IPv4, so there is nothing to lose and a whole address family less to attack.
cat >/etc/sysctl.d/99-skytiller-no-ipv6.conf <<SYS
net.ipv6.conf.all.disable_ipv6 = 1
net.ipv6.conf.default.disable_ipv6 = 1
net.ipv6.conf.lo.disable_ipv6 = 1
SYS
sysctl -q -p /etc/sysctl.d/99-skytiller-no-ipv6.conf || say "(could not apply the IPv6 setting now; it applies on the next boot)"

if [ "$PURGE" -eq 1 ]; then
    say "== removing the compiler"
    apt-get purge -y -qq build-essential gcc g++ make cpp >/dev/null 2>&1 || true
    apt-get autoremove --purge -y -qq >/dev/null 2>&1 || true
    say "gcc and make removed; 'update' puts them back for the length of an update and removes them again"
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
     Then give the agent's files to its own user (the service now runs as `playit`, not root):
         chown -R playit:playit /etc/playit && chmod -R go-rwx /etc/playit && systemctl restart playit
  2. On the playit.gg dashboard: Tunnels -> Add Tunnel -> UDP (custom), local address 127.0.0.1, port 25580.
  3. The dashboard shows the public address to type into the game, with the join code above.
  4. Before applying the container firewall (harden-firewall.sh), find which outbound ports the agent
     uses:  ss -tunp | grep playit   - and pass them to harden-firewall.sh as --out-udp / --out-tcp.
Nothing secret is printed or stored by this script; the agent keeps its own key under /etc/playit/.
STEPS
fi
