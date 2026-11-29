#!/usr/bin/env bash
# Staged fuzz driver for hive_server.
#
# Sends semi-random data over netcat, then verifies the server survives each
# stage. If no running server is supplied, it starts one from the build tree
# and stops it on exit.
#
# Usage:
#   test/fuzz/fuzz_server.sh
#   PORT=18081 test/fuzz/fuzz_server.sh
#   PIDFILE=/path/to/server.pid test/fuzz/fuzz_server.sh   # use existing server
#
# Env:
#   HOST, PORT, BINARY, PIDFILE, LOG, KEEP_SERVER=1
#   S1..S10   per-stage iteration counts
set -u

ROOT=$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)

HOST=${HOST:-127.0.0.1}
PORT=${PORT:-18080}
BINARY=${BINARY:-"$ROOT/build/bin/Debug/hive_server"}
PIDFILE=${PIDFILE:-}
LOG=${LOG:-"${TMPDIR:-/tmp}/hive_server-fuzz.log"}
STARTED_SERVER=0

alive() {
	if kill -0 "$SERVER_PID" 2>/dev/null; then
		echo "  [ok] server alive (rss=$(ps -o rss= -p "$SERVER_PID") KiB, fds=$(ls /proc/"$SERVER_PID"/fd 2>/dev/null | wc -l))"
		return 0
	fi
	echo "  [CRASH] server pid $SERVER_PID is gone!"
	return 1
}

cleanup() {
	if [[ "$STARTED_SERVER" == 1 && "${KEEP_SERVER:-0}" != 1 ]]; then
		kill "$SERVER_PID" 2>/dev/null
	fi
}

start_server() {
	if [[ -n "$PIDFILE" && -f "$PIDFILE" ]] && kill -0 "$(cat "$PIDFILE")" 2>/dev/null; then
		SERVER_PID=$(cat "$PIDFILE")
		echo "Using existing server pid $SERVER_PID on $HOST:$PORT"
		return
	fi

	if [[ ! -x "$BINARY" ]]; then
		echo "Server binary not found: $BINARY" >&2
		echo "Build it first with: just build Debug hive_server" >&2
		exit 1
	fi

	"$BINARY" "$HOST:$PORT" >"$LOG" 2>&1 &
	SERVER_PID=$!
	STARTED_SERVER=1
	echo "Started $BINARY (pid $SERVER_PID) on $HOST:$PORT, log: $LOG"

	for _ in $(seq 1 50); do
		nc -z "$HOST" "$PORT" 2>/dev/null && return
		sleep 0.1
	done

	echo "Server failed to start; log follows:" >&2
	cat "$LOG" >&2
	exit 1
}

trap cleanup EXIT

range() { seq 1 "${1:-1}"; }

rand_name() { head -c 8 /dev/urandom | tr -dc 'A-Za-z0-9_-'; }

random_piece() { printf 'QSBGA' | fold -w1 | shuf -n1; }

start_server

echo "== stage 1: raw urandom, no newlines =="
for i in $(range "${S1:-20}"); do
	head -c $((RANDOM % 4096 + 1)) /dev/urandom | timeout 3 nc -N "$HOST" "$PORT" >/dev/null 2>&1
done
alive || exit 1

echo "== stage 2: raw urandom with random newlines (semi-random frames) =="
for i in $(range "${S2:-50}"); do
	{
		for _ in $(seq 1 $((RANDOM % 20 + 1))); do
			head -c $((RANDOM % 300)) /dev/urandom
			printf '\n'
		done
	} | timeout 3 nc -N "$HOST" "$PORT" >/dev/null 2>&1
done
alive || exit 1

echo "== stage 3: magic-prefixed garbage lines =="
for i in $(range "${S3:-50}"); do
	{
		for _ in $(seq 1 $((RANDOM % 20 + 1))); do
			printf 'HIVE '
			head -c $((RANDOM % 200)) /dev/urandom | tr -d '\n'
			printf '\n'
		done
	} | timeout 3 nc -N "$HOST" "$PORT" >/dev/null 2>&1
done
alive || exit 1

echo "== stage 4: protocol-shaped random fields =="
for i in $(range "${S4:-100}"); do
	{
		for _ in $(seq 1 $((RANDOM % 10 + 1))); do
			case $((RANDOM % 6)) in
			0) printf 'HIVE LOGIN %02d%s %02d%s\n' $((RANDOM % 100)) "$(rand_name)" $((RANDOM % 100)) "$(rand_name)" ;;
			1) printf 'HIVE PLACE %d %d %s\n' $((RANDOM % 1000 - 500)) $((RANDOM % 1000 - 500)) "$(random_piece)" ;;
			2) printf 'HIVE MOVE %d %d %d %d %s\n' $((RANDOM % 1000 - 500)) $((RANDOM % 1000 - 500)) $((RANDOM % 1000 - 500)) $((RANDOM % 1000 - 500)) "$(random_piece)" ;;
			3) printf 'HIVE REMATCH\n' ;;
			4) printf 'HIVE LEAVE\n' ;;
			5) printf 'HIVE LIST\n' ;;
			esac
		done
	} | timeout 3 nc -N "$HOST" "$PORT" >/dev/null 2>&1
done
alive || exit 1

echo "== stage 5: oversized / boundary frames =="
for n in 16383 16384 16385 32768 100000 1000000; do
	echo "  frame=$n"
	head -c "$n" /dev/zero | tr '\0' 'A' | {
		cat
		printf '\n'
	} | timeout 3 nc -N "$HOST" "$PORT" >/dev/null 2>&1
	alive || exit 1
done
head -c 2000000 /dev/urandom | timeout 3 nc -N "$HOST" "$PORT" >/dev/null 2>&1
alive || exit 1

echo "== stage 6: numeric / parse edge cases =="
{
	printf 'HIVE LOGIN 00 00\n'
	printf 'HIVE LOGIN 17 aaaaaaaaaaaaaaaaa 33 bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb\n'
	printf 'HIVE PLACE 999999999999999999999999 0 Q\n'
	printf 'HIVE PLACE -2147483648 2147483647 A\n'
	printf 'HIVE MOVE 0 0 -99999999999999999999 0 S\n'
	printf 'HIVE PLACE 0 0\n'
	printf 'HIVE PLACE 0 0 X\n'
	printf 'HIVE MOVE 0 0 1 1\n'
	printf 'HIVE\n'
	printf 'HIVE \n'
	printf 'HIVE LOGIN\n'
	printf '\n'
	printf '\n\n\n'
	head -c 1000 /dev/zero | tr '\0' '\n'
	printf 'HIVE LIST\n'
} | timeout 3 nc -N "$HOST" "$PORT" >/dev/null 2>&1
alive || exit 1

echo "== stage 7: partial / split frames (slow writes) =="
for i in $(range 20); do
	{
		printf 'HIVE LOG'
		sleep 0.01
		printf 'IN 03 bob 05 lobby\n'
		head -c $((RANDOM % 100)) /dev/urandom
		sleep 0.01
		printf '\nHIVE LIST\n'
	} | timeout 3 nc -N "$HOST" "$PORT" >/dev/null 2>&1
done
alive || exit 1

echo "== stage 8: concurrent connections =="
pids=()
for i in $(range "${S8:-100}"); do
	(
		{
			head -c $((RANDOM % 2000 + 1)) /dev/urandom
			printf '\n'
			printf 'HIVE LIST\n'
		} | timeout 6 nc -N "$HOST" "$PORT" >/dev/null 2>&1
	) &
	pids+=($!)
done
wait "${pids[@]}" 2>/dev/null
sleep 0.5
alive || exit 1

echo "== stage 9: stateful single-client game spam =="
for i in $(range "${S9:-40}"); do
	lobby="l$((RANDOM % 5))"
	{
		printf 'HIVE LOGIN %02d%s %02d%s\n' 3 "$(rand_name | cut -c1-3)" "${#lobby}" "$lobby"
		for _ in $(seq 1 $((RANDOM % 30 + 5))); do
			case $((RANDOM % 4)) in
			0) printf 'HIVE PLACE %d %d %s\n' $((RANDOM % 7 - 3)) $((RANDOM % 7 - 3)) "$(random_piece)" ;;
			1) printf 'HIVE MOVE %d %d %d %d %s\n' $((RANDOM % 7 - 3)) $((RANDOM % 7 - 3)) $((RANDOM % 7 - 3)) $((RANDOM % 7 - 3)) "$(random_piece)" ;;
			2) printf 'HIVE REMATCH\n' ;;
			3) printf 'HIVE LIST\n' ;;
			esac
			sleep 0.002
		done
		printf 'HIVE LEAVE\n'
	} | timeout 6 nc -N "$HOST" "$PORT" >/dev/null 2>&1
done
alive || exit 1

echo "== stage 10: two clients share a lobby, spam random moves =="
for i in $(range "${S10:-20}"); do
	lobby="d$((RANDOM % 3))"
	pids=()
	(
		{
			printf 'HIVE LOGIN 03 aaa %02d%s\n' "${#lobby}" "$lobby"
			for _ in $(seq 1 20); do
				printf 'HIVE PLACE %d %d %s\n' $((RANDOM % 7 - 3)) $((RANDOM % 7 - 3)) "$(random_piece)"
				sleep 0.005
			done
			printf 'HIVE LEAVE\n'
		} | timeout 6 nc -N "$HOST" "$PORT" >/dev/null 2>&1
	) &
	pids+=($!)
	(
		sleep 0.02
		{
			printf 'HIVE LOGIN 03 bbb %02d%s\n' "${#lobby}" "$lobby"
			for _ in $(seq 1 20); do
				printf 'HIVE MOVE %d %d %d %d %s\n' $((RANDOM % 7 - 3)) $((RANDOM % 7 - 3)) $((RANDOM % 7 - 3)) $((RANDOM % 7 - 3)) "$(random_piece)"
				sleep 0.005
			done
			printf 'HIVE LEAVE\n'
		} | timeout 6 nc -N "$HOST" "$PORT" >/dev/null 2>&1
	) &
	pids+=($!)
	wait "${pids[@]}" 2>/dev/null
done
alive || exit 1

echo "== all stages completed, server still alive =="
