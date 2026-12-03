#!/bin/bash
# proxmox-install.sh - make a small Debian 12 container for the Skytiller server and install it. Run on the
# Proxmox host as root, with the bundle (server/make-bundle.sh) next to this script.
#
#   bash proxmox-install.sh [--yes] [--dry-run] [--ctid N] [--ip CIDR|dhcp] [--gw IP] [--storage NAME]
#                           [--bridge vmbr0] [--memory 128] [--code TEXT] [--playit] [--bundle FILE]
#
# Container: unprivileged, nesting=1, 1 core, 128 MB RAM + 128 MB swap, 2 GB disk, starts on boot.
# Without --yes (and with whiptail on a terminal) it asks for the id, storage and address; otherwise it
# takes the defaults. --dry-run prints every command and changes nothing.
# If something fails it says what exists. It never destroys anything, and never touches a container
# it did not create in this run.
set -u

CTID="" IP=dhcp GW="" STORAGE="" BRIDGE=vmbr0 MEMORY=128 CODE="" PLAYIT=0 YES=0 DRY=0
HOSTNAME_CT=skytiller
BUNDLE="$(cd "$(dirname "$0")" && pwd)/skytiller-server-bundle.tar.gz"
TEMPLATE_STORAGE=""
TEMPLATE=""
# what this run has made so far, for the failure message
MADE_TEMPLATE=0 CREATED=0 STARTED=0 PUSHED=0

say() { printf '%s\n' "$*"; }

while [ $# -gt 0 ]; do
    case "$1" in
        --ctid) CTID=${2:-}; shift 2 ;;
        --ip) IP=${2:-}; shift 2 ;;
        --gw) GW=${2:-}; shift 2 ;;
        --storage) STORAGE=${2:-}; shift 2 ;;
        --bridge) BRIDGE=${2:-}; shift 2 ;;
        --memory) MEMORY=${2:-}; shift 2 ;;
        --code) CODE=${2:-}; shift 2 ;;
        --bundle) BUNDLE=${2:-}; shift 2 ;;
        --playit) PLAYIT=1; shift ;;
        --yes|-y) YES=1; shift ;;
        --dry-run) DRY=1; shift ;;
        -h|--help) sed -n '2,13p' "$0"; exit 0 ;;
        *) say "unknown option $1"; exit 2 ;;
    esac
done

failure() {
    say ""
    say "FAILED: $1"
    say "What exists now (made by this run):"
    [ "$MADE_TEMPLATE" = 1 ] && say "  - template $TEMPLATE downloaded to storage $TEMPLATE_STORAGE"
    [ "$CREATED" = 1 ] && say "  - container $CTID (hostname $HOSTNAME_CT) created$([ "$STARTED" = 1 ] && echo ' and started')"
    [ "$PUSHED" = 1 ] && say "  - the source bundle copied into the container"
    [ "$MADE_TEMPLATE$CREATED" = "00" ] && say "  - nothing"
    if [ "$CREATED" = 1 ]; then
        say "Nothing was removed. To try again: fix the cause above, then either rerun this script with a new --ctid,"
        say "or finish by hand:  pct exec $CTID -- /bin/bash /opt/skytiller-server/src/server/install.sh"
        say "To throw the container away yourself:  pct stop $CTID ; pct destroy $CTID"
    fi
    exit 1
}

# run CMD...: print it; in --dry-run stop there.
run() {
    if [ "$DRY" = 1 ]; then printf '+ %s\n' "$*"; return 0; fi
    printf '+ %s\n' "$*"
    "$@"
}

# ask VAR "prompt" default: whiptail when allowed, else the default
ask() {
    local var=$1 prompt=$2 def=$3 got
    if [ "$YES" = 0 ] && [ "$DRY" = 0 ] && [ -t 0 ] && command -v whiptail >/dev/null 2>&1; then
        got=$(whiptail --title "Skytiller server" --inputbox "$prompt" 10 64 "$def" 3>&1 1>&2 2>&3) || { say "cancelled, nothing changed"; exit 1; }
        printf -v "$var" '%s' "$got"
    else
        printf -v "$var" '%s' "$def"
    fi
}

if [ "$DRY" = 0 ]; then
    [ "$(id -u)" -eq 0 ] || { say "run as root on the Proxmox host"; exit 1; }
    for c in pct pvesm pveam pvesh; do command -v "$c" >/dev/null 2>&1 || { say "$c not found: this must run on a Proxmox host"; exit 1; }; done
    [ -f "$BUNDLE" ] || { say "bundle not found: $BUNDLE (make it with server/make-bundle.sh)"; exit 1; }
else
    say "(dry run: nothing is changed; Proxmox commands are only printed)"
fi
case "$CODE" in *[!A-Za-z0-9-]*) say "--code may only hold letters, digits and -"; exit 2 ;; esac
[ "${#CODE}" -le 11 ] || { say "--code is at most 11 characters"; exit 2; }
case "$IP" in dhcp) ;; */*) [ -n "$GW" ] || { say "--ip with a fixed address needs --gw"; exit 2; } ;; *) say "--ip must be dhcp or an address like 192.168.1.50/24"; exit 2 ;; esac

# ---- choices
if [ -z "$CTID" ]; then
    if [ "$DRY" = 1 ]; then CTID=NEXTID; else CTID=$(pvesh get /cluster/nextid) || failure "could not get the next free container id"; fi
    ask CTID "Container id" "$CTID"
fi
if [ "$DRY" = 0 ] && pct status "$CTID" >/dev/null 2>&1; then say "container $CTID already exists, pick another with --ctid"; exit 1; fi
if [ -z "$STORAGE" ]; then
    if [ "$DRY" = 1 ]; then STORAGE=STORAGE; else STORAGE=$(pvesm status --content rootdir | awk 'NR>1 {print $1; exit}'); fi
    ask STORAGE "Storage for the 2 GB disk" "$STORAGE"
fi
[ -n "$STORAGE" ] || failure "no storage that can hold container disks was found, give one with --storage"
if [ "$IP" = dhcp ]; then ask IP "Address (dhcp, or like 192.168.1.50/24)" dhcp; fi
if [ "$IP" != dhcp ] && [ -z "$GW" ]; then ask GW "Gateway" ""; fi
if [ "$DRY" = 1 ]; then
    TEMPLATE_STORAGE=TEMPLATE_STORAGE
else
    TEMPLATE_STORAGE=$(pvesm status --content vztmpl | awk 'NR>1 {print $1; exit}')
    [ -n "$TEMPLATE_STORAGE" ] || failure "no storage that holds templates (vztmpl) was found"
fi

say "Plan: container $CTID '$HOSTNAME_CT' on $STORAGE, ${MEMORY} MB RAM, bridge $BRIDGE, address $IP${GW:+ via $GW}, playit=$PLAYIT"
if [ "$YES" = 0 ] && [ "$DRY" = 0 ] && [ -t 0 ]; then
    if command -v whiptail >/dev/null 2>&1; then whiptail --title "Skytiller server" --yesno "Create container $CTID on $STORAGE ($IP) and install the server?" 9 64 || { say "cancelled, nothing changed"; exit 1; }
    else read -r -p "Go ahead? [y/N] " a; [ "$a" = y ] || { say "cancelled, nothing changed"; exit 1; }; fi
fi

# ---- template
run pveam update || failure "pveam update failed (no internet from the host?)"
if [ "$DRY" = 1 ]; then TEMPLATE=debian-12-standard_VERSION_amd64.tar.zst
else TEMPLATE=$(pveam available --section system | awk '/debian-12-standard/ {print $2}' | sort -V | tail -1); fi
[ -n "$TEMPLATE" ] || failure "no Debian 12 template is listed by pveam"
if [ "$DRY" = 1 ] || ! pveam list "$TEMPLATE_STORAGE" | grep -q "$TEMPLATE"; then
    run pveam download "$TEMPLATE_STORAGE" "$TEMPLATE" || failure "template download failed"
    MADE_TEMPLATE=1
fi

# ---- container
NET="name=eth0,bridge=$BRIDGE,ip=$IP"
[ "$IP" != dhcp ] && NET="$NET,gw=$GW"
run pct create "$CTID" "$TEMPLATE_STORAGE:vztmpl/$TEMPLATE" --hostname "$HOSTNAME_CT" --ostype debian \
    --unprivileged 1 --features nesting=1 --cores 1 --memory "$MEMORY" --swap 128 \
    --rootfs "$STORAGE:2" --net0 "$NET" --onboot 1 || failure "pct create failed"
CREATED=1
run pct start "$CTID" || failure "pct start failed"
STARTED=1
if [ "$DRY" = 1 ]; then
    say "+ (wait up to 60 s for the container network: pct exec $CTID -- /usr/bin/getent hosts deb.debian.org)"
else
    ok=0
    for _ in $(seq 1 30); do
        pct exec "$CTID" -- /usr/bin/getent hosts deb.debian.org >/dev/null 2>&1 && { ok=1; break; }
        sleep 2
    done
    [ "$ok" = 1 ] || failure "the container has no network after 60 s (bridge, address or gateway wrong?)"
fi

# ---- install inside
run pct push "$CTID" "$BUNDLE" /root/skytiller-bundle.tar.gz || failure "pct push failed"
PUSHED=1
run pct exec "$CTID" -- /bin/mkdir -p /opt/skytiller-server/src || failure "mkdir in the container failed"
run pct exec "$CTID" -- /bin/tar -xzf /root/skytiller-bundle.tar.gz -C /opt/skytiller-server/src --strip-components=1 --no-same-owner || failure "unpacking the bundle failed"
ARGS=()
[ -n "$CODE" ] && ARGS+=(--code "$CODE")
[ "$PLAYIT" = 1 ] && ARGS+=(--playit)
run pct exec "$CTID" -- /bin/bash /opt/skytiller-server/src/server/install.sh "${ARGS[@]}" || failure "install.sh failed inside the container (its output is above)"

if [ "$DRY" = 1 ]; then
    say "+ (print the container address: pct exec $CTID -- /usr/bin/hostname -I)"
    say "(dry run finished: nothing was changed)"
    exit 0
fi
ADDR=$(pct exec "$CTID" -- /usr/bin/hostname -I | awk '{print $1}')
say ""
say "Done. Skytiller server in container $CTID: ${ADDR:-unknown}:25580 (UDP)."
say "Join code: see the 'join code:' line above, or: pct exec $CTID -- /bin/cat /etc/skytiller/server.conf"
say "Check it: pct exec $CTID -- status     Update it: copy a new bundle in and run: update <bundle>"
