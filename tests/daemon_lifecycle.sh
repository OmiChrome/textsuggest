#!/usr/bin/env bash
# Daemon lifecycle: start, refuse a duplicate, forward a request, quit,
# and recover from a stale socket left by a crashed (SIGKILLed) daemon.
# Usage: daemon_lifecycle.sh <path-to-textsuggest> <data-dir>
set -u

bin="$1"
export TEXTSUGGEST_DATA_DIR="$2"
export QT_QPA_PLATFORM=offscreen
work="$(mktemp -d)"
export XDG_CONFIG_HOME="$work/config"
export XDG_RUNTIME_DIR="$work/runtime"
export TMPDIR="$work/tmp"   # QLocalServer puts its socket here; keeps the test isolated
mkdir -p "$XDG_RUNTIME_DIR" "$TMPDIR"
chmod 700 "$XDG_RUNTIME_DIR"

pids=()
cleanup() {
    for p in "${pids[@]}"; do kill "$p" 2>/dev/null; done
    rm -rf "$work"
}
trap cleanup EXIT

fail() { echo "FAIL: $*"; exit 1; }

start_daemon() {
    # No `timeout` wrapper: $! must be the daemon itself so kill -9 hits it. The trap cleans up.
    "$bin" --daemon >/dev/null 2>&1 &
    pids+=($!)
    for _ in $(seq 50); do
        [ -S "$TMPDIR/textsuggest-$(id -u)" ] && return 0
        sleep 0.1
    done
    return 1
}

start_daemon || fail "daemon did not create its socket"
sleep 0.5

out="$(timeout 5 "$bin" --daemon 2>&1)"; rc=$?
[ $rc -eq 0 ] || fail "duplicate daemon exit code $rc (timeout means it hijacked the socket)"
grep -q "already running" <<<"$out" || fail "duplicate daemon did not report 'already running'"

timeout 5 "$bin" --word test >/dev/null 2>&1 || fail "client could not forward to daemon"

timeout 5 "$bin" --quit || fail "--quit reported failure"
sleep 0.5
kill -0 "${pids[0]}" 2>/dev/null && fail "daemon still running after --quit"

# Crash: SIGKILL leaves the socket file behind. A new daemon must replace it.
start_daemon || fail "second daemon did not start"
kill -9 "${pids[-1]}"
sleep 0.3
[ -S "$TMPDIR/textsuggest-$(id -u)" ] || fail "expected a stale socket after SIGKILL"
timeout 5 "$bin" --quit >/dev/null 2>&1 && fail "--quit claimed success with no daemon"
start_daemon || fail "daemon did not recover from stale socket"
sleep 0.5
timeout 5 "$bin" --quit || fail "--quit after recovery failed"

echo "PASS: daemon lifecycle"
