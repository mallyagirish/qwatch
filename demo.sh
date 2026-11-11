#!/bin/sh
# demo.sh - qwatch end to end, no target hardware required.
#
# Phase 1: start a synthetic runaway process ("hog"), let qwatch
#          notice it, kill the hog by hand, watch the incident close.
# Phase 2: same thing with --enforce, where qwatch does the stopping.
#
# Everything happens in a temp dir; the repo is left clean.
set -eu
cd "$(dirname "$0")"

[ -x ./qwatch ] && [ -x ./qwatch-report ] && [ -x ./hog ] || {
    echo "run 'make && make hog' first" >&2
    exit 1
}

TMP=$(mktemp -d)
HOGPID=""
QWPID=""
cleanup() {
    [ -n "$HOGPID" ] && kill "$HOGPID" 2>/dev/null || true
    [ -n "$QWPID" ] && kill "$QWPID" 2>/dev/null || true
    rm -rf "$TMP"
}
trap cleanup EXIT INT TERM

cat > "$TMP/qwatch.conf" <<EOF
interval_ms = 250
cpu_threshold_pct = 50
mem_threshold = 100M
sustain_samples = 4
clear_samples = 2
watch = hog
log_file = $TMP/events.jsonl
EOF

echo "=================================================================="
echo "Phase 1: detect a runaway process (watch-only mode)"
echo "=================================================================="
./hog --mem 160 &
HOGPID=$!
sleep 1
./qwatch -c "$TMP/qwatch.conf" -n 60 &
QWPID=$!
sleep 8
echo
echo "-- hog is still spinning; killing it by hand now"
kill "$HOGPID"
HOGPID=""
wait "$QWPID" 2>/dev/null || true
QWPID=""

echo
echo "-- raw event log (JSON lines):"
cat "$TMP/events.jsonl"
echo
echo "-- qwatch-report:"
./qwatch-report "$TMP/events.jsonl"

echo
echo "=================================================================="
echo "Phase 2: same runaway, but qwatch enforces (--enforce)"
echo "=================================================================="
: > "$TMP/events.jsonl"
./hog --mem 160 &
HOGPID=$!
sleep 1
./qwatch -c "$TMP/qwatch.conf" --enforce -n 32
if kill -0 "$HOGPID" 2>/dev/null; then
    echo "!! hog is still alive - enforcement failed"
    kill "$HOGPID"
    HOGPID=""
    exit 1
fi
echo "-- hog (pid $HOGPID) is gone: the watchdog stopped it"
HOGPID=""
echo
echo "-- qwatch-report:"
./qwatch-report "$TMP/events.jsonl"
echo
echo "Demo complete."
