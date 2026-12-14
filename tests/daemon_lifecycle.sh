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
mkdir -p "$XDG_RUNTIME_DIR"
# A fixed display name makes the per-display socket path predictable.
export WAYLAND_DISPLAY=ts-test
unset DISPLAY
# Name: readable display prefix plus the first 12 hex digits of sha256(display).
sock="$XDG_RUNTIME_DIR/textsuggest-ts-test-$(printf '%s' ts-test | sha256sum | cut -c1-12).sock"
lock="$sock.lock"
chmod 700 "$XDG_RUNTIME_DIR"

pids=()
cleanup() {
    for p in "${pids[@]}"; do kill "$p" 2>/dev/null; done
    rm -rf "$work"
}
trap cleanup EXIT

fail() { echo "FAIL: $*"; exit 1; }

# Ready means the daemon says it is listening. A stale socket file left by a
# crash exists with nobody behind it, so the file alone proves nothing.
start_daemon() {
    local log="$work/daemon-${#pids[@]}.log"
    # No `timeout` wrapper: $! must be the daemon itself so kill -9 hits it. The trap cleans up.
    "$bin" --daemon >/dev/null 2>"$log" &
    pids+=($!)
    for _ in $(seq 100); do
        grep -q "listening on $sock" "$log" 2>/dev/null && [ -S "$sock" ] && return 0
        kill -0 "${pids[-1]}" 2>/dev/null || { echo "daemon exited early:"; cat "$log"; return 1; }
        sleep 0.1
    done
    cat "$log"
    return 1
}

start_daemon || fail "daemon did not create its socket"
[ -e "$lock" ] || fail "daemon holds no lock file"

out="$(timeout 5 "$bin" --daemon 2>&1)"; rc=$?
[ $rc -eq 0 ] || fail "duplicate daemon exit code $rc (timeout means it hijacked the socket)"
grep -q "already running" <<<"$out" || fail "duplicate daemon did not report 'already running'"

timeout 5 "$bin" --word test >/dev/null 2>&1 || fail "client could not forward to daemon"

timeout 5 "$bin" --quit || fail "--quit reported failure"
# --quit returns once the socket is gone; the process may still be tearing down.
for _ in $(seq 30); do kill -0 "${pids[0]}" 2>/dev/null || break; sleep 0.1; done
kill -0 "${pids[0]}" 2>/dev/null && fail "daemon still running 3 s after --quit"
wait "${pids[0]}" 2>/dev/null

# Crash: SIGKILL leaves the socket file behind. A new daemon must replace it.
start_daemon || fail "second daemon did not start"
kill -9 "${pids[-1]}"
sleep 0.3
[ -S "$sock" ] || fail "expected a stale socket after SIGKILL"
[ -e "$lock" ] || fail "expected a stale lock file after SIGKILL"
timeout 5 "$bin" --quit >/dev/null 2>&1 && fail "--quit claimed success with no daemon"
start_daemon || fail "daemon did not recover from a stale socket and lock"
timeout 5 "$bin" --quit || fail "--quit after recovery failed"

# Stopping TextSuggest during a "$" command must stop the command too. (SIGTERM here:
# a non-interactive shell starts background jobs with SIGINT ignored. Ctrl-C in a
# terminal takes the same path.)
marker="$work/late-marker"
started="$work/started-marker"
"$bin" --stdout --word "\$ touch '$started'; sleep 1; touch '$marker'" >/dev/null 2>&1 &
cpid=$!
# Only stop it once the command is really running, or the test proves nothing.
for _ in $(seq 50); do [ -e "$started" ] && break; sleep 0.1; done
[ -e "$started" ] || fail "the \$ command never started"
kill -TERM "$cpid"
wait "$cpid" 2>/dev/null
sleep 1.2
[ -e "$marker" ] && fail "the command kept running after TextSuggest was stopped"

# The socket must only live in a private runtime dir. Given one that others can
# write to (where another account could plant an impostor socket), nothing may be
# created there: Qt falls back to its own private dir, which we check is ours, 0700.
shared="$work/shared-runtime"
mkdir -p "$shared" && chmod 1777 "$shared"
slog="$work/shared.log"
XDG_RUNTIME_DIR="$shared" "$bin" --daemon >/dev/null 2>"$slog" &
spid=$!
for _ in $(seq 50); do grep -q "listening on" "$slog" && break; kill -0 $spid 2>/dev/null || break; sleep 0.1; done
used="$(sed -n 's/.*listening on //p' "$slog")"
[ -n "$used" ] || fail "daemon did not start with a shared runtime dir: $(cat "$slog")"
dir="$(dirname "$used")"
[ "$dir" != "$shared" ] || fail "socket was created in the shared runtime dir"
[ "$(stat -c '%u %a' "$dir")" = "$(id -u) 700" ] || fail "socket dir $dir is not private to us"
XDG_RUNTIME_DIR="$shared" timeout 5 "$bin" --quit >/dev/null 2>&1
kill $spid 2>/dev/null; wait $spid 2>/dev/null
[ -z "$(ls -A "$shared")" ] || fail "something was created in the shared runtime dir: $(ls -A "$shared")"

echo "PASS: daemon lifecycle"
