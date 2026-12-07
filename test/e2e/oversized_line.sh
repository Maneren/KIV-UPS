#!/usr/bin/env bash
# Regression test for unbounded line buffering.
#
# The server reads frames with std::getline and only validates MAX_LINE after a
# full line has been allocated. A client can therefore grow the server's heap
# without sending a newline. This test feeds a large unterminated line and
# asserts that resident memory stays bounded.
#
# Usage: oversized_line.sh <server-binary>

set -uo pipefail

HOST=127.0.0.1
PORT=0
LOG="${TMPDIR:-/tmp}/hive_server-oversized-line.log"
LINE_MIB=16
# A bounded reader discards input past MAX_LINE (16 KiB); allow generous
# allocator noise but nothing close to the bytes actually sent.
MAX_GROWTH_KIB=$((16*1024))

die() {
	echo "FAIL: $*" >&2
	exit 1
}

(($# == 1)) || {
	echo "usage: $0 server_binary" >&2
	exit 2
}
BINARY=$1

command -v nc >/dev/null || die "netcat (nc) is required"
if [[ ! -r /proc/self/status ]]; then
	echo "SKIP: /proc is required for RSS accounting" >&2
	exit 77 # CTest treats this as 'SKIP'
fi

cleanup() {
	exec 3>&- 2>/dev/null || true
	if [[ -n "${NC_PID:-}" ]]; then
		kill "$NC_PID" 2>/dev/null
		wait "$NC_PID" 2>/dev/null || true
	fi
	[[ -n "${FIFO:-}" ]] && rm -f "$FIFO"
	if [[ -n "${SERVER_PID:-}" ]]; then
		kill "$SERVER_PID" 2>/dev/null
		wait "$SERVER_PID" 2>/dev/null || true
	fi
}

rss_kib() {
	awk '/^VmRSS:/ { print $2 }' "/proc/$SERVER_PID/status" 2>/dev/null
}

start_server() {
	[[ -x "$BINARY" ]] || die "server binary not found: $BINARY"

	for _ in $(seq 1 20); do
		PORT=$((20000 + RANDOM % 20000))
		"$BINARY" "$HOST:$PORT" >"$LOG" 2>&1 &
		SERVER_PID=$!
		for _ in $(seq 1 50); do
			kill -0 "$SERVER_PID" 2>/dev/null || break
			if nc -z -w 1 "$HOST" "$PORT" 2>/dev/null; then
				return 0
			fi
			sleep 0.05
		done
		kill "$SERVER_PID" 2>/dev/null
		wait "$SERVER_PID" 2>/dev/null || true
	done
	die "could not start server on a free port"
}

trap cleanup EXIT

start_server
baseline=$(rss_kib)
[[ -n "$baseline" ]] || die "could not read baseline RSS"

# A FIFO keeps the connection open after the bulk write, so the server keeps
# the unterminated line buffered while we sample its memory.
FIFO=$(mktemp -u "${TMPDIR:-/tmp}/hive-oversized.XXXXXX")
mkfifo "$FIFO" || die "could not create FIFO"
nc "$HOST" "$PORT" <"$FIFO" &
NC_PID=$!
exec 3>"$FIFO" || die "could not open FIFO"
rm -f "$FIFO"
unset FIFO

if ! dd if=/dev/zero bs=1M count="$LINE_MIB" 2>/dev/null |
	tr '\0' 'A' >&3; then
	die "failed to send $LINE_MIB MiB to the server"
fi
sleep 0.2

kill -0 "$SERVER_PID" 2>/dev/null || die "server exited after oversized line"
peak=$(rss_kib)
[[ -n "$peak" ]] || die "could not read RSS after oversized line"

growth=$((peak - baseline))
echo "sent ${LINE_MIB} MiB without newline: RSS ${baseline} -> ${peak} KiB (${growth} KiB growth)"
if ((growth > MAX_GROWTH_KIB)); then
	die "server buffered ${growth} KiB for one unterminated line (limit ${MAX_GROWTH_KIB} KiB)"
fi

echo "PASS: oversized line did not grow server memory unboundedly"
