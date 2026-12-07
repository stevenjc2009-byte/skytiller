#!/bin/sh
# status - how the Skytiller server is doing: running or not, uptime, players now, last save, memory.
UNIT=skytiller.service
STATE=$(systemctl is-active $UNIT 2>/dev/null || true)
echo "service : $STATE"
[ "$STATE" = active ] || { echo "(start it with: systemctl start skytiller)"; exit 1; }
SINCE=$(systemctl show $UNIT -p ActiveEnterTimestamp --value)
# No timestamp, or a `date` that cannot read it (an empty one would read as "midnight today", a failure as
# the epoch = a 20000-day uptime): say unknown instead of a wrong number.
UP=""
if [ -n "$SINCE" ]; then
    START=$(date -d "$SINCE" +%s 2>/dev/null) || START=""
    NOW=$(date +%s 2>/dev/null) || NOW=""
    case "$START" in ''|*[!0-9]*) ;; *) case "$NOW" in ''|*[!0-9]*) ;; *) UP=$((NOW - START)) ;; esac ;; esac
fi
if [ -n "$UP" ] && [ "$UP" -ge 0 ]; then
    printf 'uptime  : %dd %02dh %02dm\n' $((UP / 86400)) $((UP % 86400 / 3600)) $((UP % 3600 / 60))
else
    echo "uptime  : unknown"
fi
LOG=$(journalctl -u $UNIT --since "$SINCE" --no-pager -o cat 2>/dev/null)
LAST=$(printf '%s\n' "$LOG" | grep -E '\] (join|leave):' | tail -1)
case "$LAST" in
    *players=*) PLAYERS=$(printf '%s' "$LAST" | sed 's/.*players=\([0-9]*\).*/\1/') ;;
    *) PLAYERS=0 ;;
esac
echo "players : $PLAYERS of 4 now"
printf '%s\n' "$LOG" | grep -E '\] (join|leave):' | tail -3 | sed 's/^\[[^]]*\] /recent  : /'
SAVED=$(printf '%s\n' "$LOG" | grep 'saved world' | tail -1)
echo "last save: ${SAVED:-none since start}"
MEM=$(systemctl show $UNIT -p MemoryCurrent --value 2>/dev/null)
case "$MEM" in ''|*[!0-9]*) ;; *) echo "memory  : $((MEM / 1024)) KB (cap 96 MB)" ;; esac
BK=$(ls -1 /var/backups/skytiller/world-*.sav 2>/dev/null | wc -l)
echo "backups : $BK kept (hourly, newest 24)"
