#!/bin/bash
# Stop the llama-server started by ./startup.sh.
#
# Only stops llama-server processes running this project's build binary,
# so other llama-server instances on the machine are left alone.
# Sends SIGTERM first (lets the server free GPU memory cleanly), then
# SIGKILL if it hasn't exited after a grace period.
set -euo pipefail
cd "$(dirname "$0")"

SERVER_PATH="$(readlink -f build/bin/llama-server 2>/dev/null || echo "$(pwd)/build/bin/llama-server")"
GRACE_SECONDS="${GRACE_SECONDS:-10}"

# Find llama-server processes whose executable is this project's binary.
# Matching on /proc/<pid>/exe works however the server was launched
# (relative or absolute path).
find_pids() {
    local pid exe
    for pid in $(pgrep -x llama-server 2>/dev/null || true); do
        exe="$(readlink -f "/proc/$pid/exe" 2>/dev/null || true)"
        if [ "$exe" = "$SERVER_PATH" ]; then
            echo "$pid"
        fi
    done
}

mapfile -t PIDS < <(find_pids)

if [ "${#PIDS[@]}" -eq 0 ]; then
    echo "No llama-server running from $SERVER_PATH"
    exit 0
fi

echo "Stopping llama-server (PIDs: ${PIDS[*]})"
kill -TERM "${PIDS[@]}" 2>/dev/null || true

for _ in $(seq 1 "$GRACE_SECONDS"); do
    if [ -z "$(find_pids)" ]; then
        echo "Stopped cleanly"
        exit 0
    fi
    sleep 1
done

echo "Still running after ${GRACE_SECONDS}s, sending SIGKILL"
mapfile -t REMAINING < <(find_pids)
if [ "${#REMAINING[@]}" -gt 0 ]; then
    kill -KILL "${REMAINING[@]}" 2>/dev/null || true
fi

sleep 1
if [ -n "$(find_pids)" ]; then
    echo "error: llama-server is still running" >&2
    exit 1
fi
echo "Stopped (forced)"
