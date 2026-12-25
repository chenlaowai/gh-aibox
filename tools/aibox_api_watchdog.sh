#!/bin/bash
# Watchdog for the vendor .NET aibox-api container.
#
# The vendor API can stop answering HTTP while the process is still alive
# (port 1001 listens, but every request including /swagger hangs).  The AI
# preview/UI then sits on a spinner forever.  Probe a cheap, unauthenticated
# endpoint; any HTTP status (401 is normal here) counts as alive.  After
# MAX_FAILS consecutive failures restart the container; the DB lives on the
# host (/data/transtation/db_data), so a restart does not lose data.
#
# Env overrides: AIBOX_API_PROBE_URL, AIBOX_API_WATCHDOG_MAX_FAILS.
set -u

STATE_DIR=/var/lib/aibox-api-watchdog
LOG=/var/log/aibox-api-watchdog.log
PROBE_URL="${AIBOX_API_PROBE_URL:-http://127.0.0.1:1001/api/User/UserInfo}"
MAX_FAILS="${AIBOX_API_WATCHDOG_MAX_FAILS:-3}"

mkdir -p "$STATE_DIR"
log() { echo "$(date '+%Y-%m-%d %H:%M:%S') $*" >> "$LOG"; }

fails=0
if [ -f "$STATE_DIR/fails" ]; then
    fails=$(cat "$STATE_DIR/fails" 2>/dev/null || echo 0)
fi
case "$fails" in
    ''|*[!0-9]*) fails=0 ;;
esac

probe() {
    local code
    code=$(curl -s -m 8 -o /dev/null -w '%{http_code}' "$PROBE_URL" 2>/dev/null || true)
    printf '%s' "${code:-000}"
}

code=$(probe)
if [ "$code" != "000" ]; then
    if [ "$fails" -gt 0 ]; then
        log "health recovered (http $code), reset failure counter"
    fi
    echo 0 > "$STATE_DIR/fails"
    exit 0
fi

fails=$((fails + 1))
echo "$fails" > "$STATE_DIR/fails"
log "health probe failed ($fails/$MAX_FAILS) url=$PROBE_URL"

if [ "$fails" -ge "$MAX_FAILS" ]; then
    log "restarting container aibox-api after $fails failed probes"
    timeout 120 docker restart -t 10 aibox-api >/dev/null 2>&1
    rc=$?
    sleep 8
    code=$(probe)
    if [ "$code" != "000" ]; then
        echo 0 > "$STATE_DIR/fails"
        log "service recovered after restart (http $code)"
    else
        log "service still unhealthy after restart (http $code, docker rc=$rc)"
    fi
fi
