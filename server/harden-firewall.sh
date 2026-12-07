#!/bin/bash
# harden-firewall.sh - lock the Skytiller server container's network down with the Proxmox firewall.
# Run on the Proxmox HOST as root. Nothing here runs unless you run it; `print` and `verify` change nothing.
#
#   bash harden-firewall.sh print  --ctid N [options]    show the firewall file that would be written
#   bash harden-firewall.sh apply  --ctid N [options]    write it, firewall=1 on net0, protection, cpulimit
#   bash harden-firewall.sh remove --ctid N              take the rules away again (file kept as .bak)
#   bash harden-firewall.sh verify --ctid N [options]    how to check it works; with --run, does the checks
#
# What the container may do afterwards (policy DROP both ways; Proxmox keeps replies to allowed traffic):
#   in : UDP on the game port, nothing else
#   out: DNS to the resolvers given (first), then everything private is dropped, then UDP 123 (NTP) and
#        TCP 443 (HTTPS) to anywhere else, plus any --out-udp / --out-tcp ports you add
# "Private" = 10/8, 172.16/12, 192.168/16, 169.254/16, 100.64/10 (carrier NAT and Tailscale), the Proxmox
# host's own addresses, and the IPv6 equivalents. The ranges are the standard reserved ones; the host
# addresses are read from the bridge the container is on, or given with --host-ip. Nothing about your
# network is written into this script.
#
# Options:
#   --ctid N          the container (required)
#   --port P          game port, UDP (default 25580)
#   --dns IP          resolver the container may query (repeatable; default: the container's own setting).
#                     A resolver on your LAN (the router) is allowed on port 53 ONLY, before the private
#                     drop. Cleaner: pct set N --nameserver 1.1.1.1  and  --dns 1.1.1.1
#   --host-ip IP      Proxmox host address to block explicitly (repeatable; default: the bridge's addresses)
#   --out-udp P / --out-tcp P   extra outbound port (repeatable). The playit.gg agent needs its own ports:
#                     in the container run `ss -tunp | grep playit` while it is connected, then add them here
#   --cpulimit X      CPU cap in cores for the container (default 0.5)
#   --lan-probe IP    (verify) a LAN address to prove is unreachable
#   --run             (verify) run the checks through `pct exec` instead of only printing them
#   --no-snapshot-check, --force   skip the snapshot check / overwrite a firewall file this script did not write
#
# BEFORE `apply`, take a snapshot so there is a one-command way back:
#       pct snapshot N pre-firewall                    (apply refuses unless a snapshot of that name exists)
# Undo:   bash harden-firewall.sh remove --ctid N      or      pct rollback N pre-firewall
#
# The Proxmox firewall must be switched on for the datacenter (Datacenter > Firewall > Options > Firewall)
# or per-guest rules do nothing. This script checks and REFUSES to continue if it is off, and does not
# switch it on: turning it on also applies the host's own default rules, which you should look at first.
set -u

MODE=${1:-}
[ $# -gt 0 ] && shift
CTID="" PORT=25580 CPU=0.5 LANPROBE="" RUN=0 FORCE=0 SNAPCHECK=1
DNS=() HOSTIP=() OUTUDP=() OUTTCP=()
MARK="# skytiller-harden"

say() { printf '%s\n' "$*"; }
die() { printf 'harden-firewall: %s\n' "$*" >&2; exit 1; }
isport() { case "$1" in ''|*[!0-9]*) return 1 ;; esac; [ "$1" -ge 1 ] && [ "$1" -le 65535 ]; }
isip() { case "$1" in *[!0-9.]*|'') return 1 ;; esac; [ "$(printf '%s' "$1" | tr -cd . | wc -c)" -eq 3 ]; }

while [ $# -gt 0 ]; do
    case "$1" in
        --ctid) CTID=${2:-}; shift 2 ;;
        --port) PORT=${2:-}; shift 2 ;;
        --dns) DNS+=("${2:-}"); shift 2 ;;
        --host-ip) HOSTIP+=("${2:-}"); shift 2 ;;
        --out-udp) OUTUDP+=("${2:-}"); shift 2 ;;
        --out-tcp) OUTTCP+=("${2:-}"); shift 2 ;;
        --cpulimit) CPU=${2:-}; shift 2 ;;
        --lan-probe) LANPROBE=${2:-}; shift 2 ;;
        --run) RUN=1; shift ;;
        --force) FORCE=1; shift ;;
        --no-snapshot-check) SNAPCHECK=0; shift ;;
        -h|--help) sed -n '2,39p' "$0"; exit 0 ;;
        *) die "unknown option $1" ;;
    esac
done
case "$MODE" in print|apply|remove|verify) ;; -h|--help|"") sed -n '2,39p' "$0"; exit 2 ;; *) die "mode must be print, apply, remove or verify" ;; esac
case "$CTID" in ''|*[!0-9]*) die "--ctid N is required" ;; esac
isport "$PORT" || die "--port must be 1-65535"
for p in ${OUTUDP[@]+"${OUTUDP[@]}"} ${OUTTCP[@]+"${OUTTCP[@]}"}; do isport "$p" || die "bad port: $p"; done
for a in ${DNS[@]+"${DNS[@]}"} ${HOSTIP[@]+"${HOSTIP[@]}"}; do isip "$a" || die "not an IPv4 address: $a"; done
case "$CPU" in ''|*[!0-9.]*) die "--cpulimit must be a number like 0.5" ;; esac

FW=/etc/pve/firewall/$CTID.fw
HAVE_PVE=0; command -v pct >/dev/null 2>&1 && HAVE_PVE=1

net0() { pct config "$CTID" 2>/dev/null | sed -n 's/^net0: //p'; }

# ---- the things the rules need, read from this host/container unless given
collect() {
    if [ "${#DNS[@]}" -eq 0 ] && [ "$HAVE_PVE" = 1 ]; then
        local ns
        ns=$(pct config "$CTID" 2>/dev/null | sed -n 's/^nameserver: //p')
        [ -n "$ns" ] || ns=$(pct exec "$CTID" -- /bin/cat /etc/resolv.conf 2>/dev/null | awk '$1=="nameserver" {print $2}')
        # shellcheck disable=SC2206
        DNS=($ns)
    fi
    [ "${#DNS[@]}" -gt 0 ] || die "no resolver known: give --dns IP (the container needs one to reach the package mirror)"
    if [ "${#HOSTIP[@]}" -eq 0 ] && [ "$HAVE_PVE" = 1 ]; then
        local br h
        br=$(net0 | tr ',' '\n' | sed -n 's/^bridge=//p')
        [ -n "$br" ] && h=$(ip -4 -o addr show dev "$br" 2>/dev/null | awk '{print $4}' | cut -d/ -f1)
        [ -n "${h:-}" ] || h=$(hostname -I 2>/dev/null | tr ' ' '\n' | grep -E '^[0-9]+\.[0-9]+\.[0-9]+\.[0-9]+$')
        # shellcheck disable=SC2206
        HOSTIP=($h)
    fi
    [ "${#HOSTIP[@]}" -gt 0 ] || die "could not find the Proxmox host's addresses: give --host-ip IP"
    if net0 | grep -q 'ip=dhcp'; then DHCP=1; else DHCP=0; fi
    [ "$HAVE_PVE" = 1 ] || DHCP=${DHCP:-0}
}
DHCP=0

gen() {
    local a p
    cat <<EOF
$MARK - written by server/harden-firewall.sh; undo: harden-firewall.sh remove --ctid $CTID
[OPTIONS]
enable: 1
policy_in: DROP
policy_out: DROP
dhcp: $DHCP
macfilter: 1
ndp: 0
radv: 0
log_level_in: nolog
log_level_out: nolog

[IPSET resolvers]
EOF
    for a in "${DNS[@]}"; do echo "$a"; done
    cat <<EOF

[IPSET pvehost]
EOF
    for a in "${HOSTIP[@]}"; do echo "$a"; done
    cat <<EOF

[IPSET private4]
10.0.0.0/8
172.16.0.0/12
192.168.0.0/16
169.254.0.0/16
100.64.0.0/10
127.0.0.0/8

[IPSET private6]
fc00::/7
fe80::/10
::1

[RULES]
# order matters: first match wins
OUT ACCEPT -p udp -dport 53 -dest +resolvers
OUT ACCEPT -p tcp -dport 53 -dest +resolvers
OUT DROP -dest +pvehost
OUT DROP -dest +private4
OUT DROP -dest +private6
OUT ACCEPT -p udp -dport 123
OUT ACCEPT -p tcp -dport 443
EOF
    for p in ${OUTUDP[@]+"${OUTUDP[@]}"}; do echo "OUT ACCEPT -p udp -dport $p"; done
    for p in ${OUTTCP[@]+"${OUTTCP[@]}"}; do echo "OUT ACCEPT -p tcp -dport $p"; done
    echo "IN ACCEPT -p udp -dport $PORT"
}

need_pve() {
    [ "$(id -u)" -eq 0 ] || die "run as root on the Proxmox host"
    [ "$HAVE_PVE" = 1 ] && command -v pvesh >/dev/null 2>&1 || die "pct/pvesh not found: this must run on the Proxmox host"
    pct status "$CTID" >/dev/null 2>&1 || die "no container $CTID"
}

# the commands that prove it, as they should be typed INSIDE the container (pct exec N -- bash -c '...')
checks() {
    cat <<EOF
(verify --run does all of the checks below for you, with the real addresses filled in.)
On the Proxmox host, first confirm the rules are really loaded for this container:
    pve-firewall status                                  # status: enabled/running
    iptables -S | grep -c "veth${CTID}i0"                # more than 0 = the container's chains exist

Then, from INSIDE the container (pct exec $CTID -- bash -c '<command>'). T() = TCP connect with a 3 s limit.
    T() { timeout 3 bash -c ": </dev/tcp/\$1/\$2" 2>/dev/null; echo "\$1:\$2 -> exit \$?"; }

  must FAIL (exit 124 = dropped, silent; 1 = refused, which means the packet got through, so the rule is not working):
    T <proxmox host ip> 8006      T <proxmox host ip> 22      T <default gateway> 80      T <a LAN machine> 22
    default gateway:  ip route | awk '/default/ {print \$3}'
  must WORK (exit 0):
    getent hosts deb.debian.org                          # DNS to the allowed resolver
    T 1.1.1.1 443                                        # HTTPS to the internet
  must FAIL (not an allowed port):
    T 1.1.1.1 80      T 1.1.1.1 25
  game port still works - from another machine on the LAN, or through the tunnel from outside:
    SKYTILLER_CODE=<the join code> python3 probe.py --host <container address> --port $PORT
    and in the container:  ss -ulpn | grep $PORT         # the server is listening
  nothing else listens: ss -tulpn                         # only the server (and playit's own sockets)
EOF
}

run_checks() {
    local gw h bad=0 r
    T() { pct exec "$CTID" -- /usr/bin/timeout 3 /bin/bash -c ": </dev/tcp/$1/$2" >/dev/null 2>&1; echo $?; }
    gw=$(pct exec "$CTID" -- /bin/bash -c "ip route | awk '/default/ {print \$3}'" 2>/dev/null)
    expect_fail() { r=$(T "$1" "$2"); if [ "$r" = 124 ]; then say "ok    $1:$2 dropped"; else say "FAIL  $1:$2 got through (exit $r)"; bad=1; fi; }
    expect_work() { r=$(T "$1" "$2"); if [ "$r" = 0 ]; then say "ok    $1:$2 reachable"; else say "FAIL  $1:$2 not reachable (exit $r)"; bad=1; fi; }
    for h in "${HOSTIP[@]}"; do expect_fail "$h" 8006; expect_fail "$h" 22; done
    [ -n "$gw" ] && expect_fail "$gw" 80
    [ -n "$LANPROBE" ] && expect_fail "$LANPROBE" 22
    expect_work 1.1.1.1 443
    expect_fail 1.1.1.1 80
    expect_fail 1.1.1.1 25
    if pct exec "$CTID" -- /usr/bin/getent hosts deb.debian.org >/dev/null 2>&1; then say "ok    DNS works"; else say "FAIL  DNS does not work"; bad=1; fi
    if pct exec "$CTID" -- /bin/bash -c "ss -ulpn | grep -q ':$PORT '"; then say "ok    server listening on UDP $PORT"; else say "FAIL  nothing listens on UDP $PORT"; bad=1; fi
    say "(the game port from outside still needs the probe from another machine, see the list above)"
    return $bad
}

case "$MODE" in
print)
    collect
    gen
    say ""
    say "# net0 would become: <existing net0>,firewall=1 ; protection 1 ; cpulimit $CPU"
    ;;
verify)
    if [ "$RUN" = 1 ]; then
        need_pve; collect
        run_checks
        exit $?
    fi
    checks
    ;;
remove)
    need_pve
    [ -f "$FW" ] || { say "no firewall file for $CTID, nothing to remove"; exit 0; }
    head -1 "$FW" | grep -q "^$MARK" || [ "$FORCE" = 1 ] || die "$FW was not written by this script; --force to remove it anyway"
    cp -a "$FW" "/root/skytiller-fw-$CTID.bak-$(date +%Y%m%d-%H%M%S)" && rm -f "$FW"
    say "removed $FW (copy kept in /root). The container's rules are gone within a few seconds."
    say "protection stays on; to allow pct destroy again:  pct set $CTID --protection 0"
    ;;
apply)
    need_pve; collect
    # the cluster switch
    en=$(pvesh get /cluster/firewall/options --output-format json 2>/dev/null | tr -d ' ' | sed -n 's/.*"enable":\([0-9]*\).*/\1/p')
    [ "$en" = 1 ] || die "the datacenter firewall is OFF, so these rules would do nothing. Look at Datacenter > Firewall (and the host's own rules), then turn it on yourself: pvesh set /cluster/firewall/options --enable 1"
    if [ "$SNAPCHECK" = 1 ]; then
        pct listsnapshot "$CTID" 2>/dev/null | grep -qw pre-firewall || die "take the snapshot first:  pct snapshot $CTID pre-firewall   (or --no-snapshot-check)"
    fi
    if [ -f "$FW" ] && ! head -1 "$FW" | grep -q "^$MARK" && [ "$FORCE" != 1 ]; then die "$FW exists and is not from this script; --force to replace it (a copy is kept)"; fi
    [ -f "$FW" ] && cp -a "$FW" "/root/skytiller-fw-$CTID.bak-$(date +%Y%m%d-%H%M%S)"
    N0=$(net0)
    [ -n "$N0" ] || die "container $CTID has no net0"
    case ",$N0," in *,firewall=1,*) ;; *) N0=$(printf '%s' "$N0" | sed 's/,firewall=[01]//'); pct set "$CTID" --net0 "$N0,firewall=1" || die "pct set net0 failed" ;; esac
    gen >"$FW.new" && mv "$FW.new" "$FW" || die "could not write $FW"
    pct set "$CTID" --protection 1 --cpulimit "$CPU" || die "pct set protection/cpulimit failed"
    say "applied: $FW"
    say "  resolvers allowed on 53: ${DNS[*]}   host blocked: ${HOSTIP[*]}   game port in: UDP $PORT"
    say "Now run the checks:   bash $0 verify --ctid $CTID --port $PORT --run   (and the probe from another machine)"
    say "Undo:                 bash $0 remove --ctid $CTID     or    pct rollback $CTID pre-firewall"
    ;;
esac
