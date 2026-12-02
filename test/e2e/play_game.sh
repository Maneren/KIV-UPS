#!/usr/bin/env bash
# Replay a scripted happy-path Hive game between two clients over the wire.
#
# Each input file is a transcript for one connection:
#   > HIVE ...   command to send
#   < HIVE ...   exact reply expected
# Blank lines and lines starting with '#' are ignored.
#
# Usage: play_game.sh <server-binary> [white.txt] [black.txt]

set -uo pipefail

HERE=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)

HOST=127.0.0.1
PORT=0
LOG="${TMPDIR:-/tmp}/hive_server-e2e.log"
TIMEOUT=5
WHITE_FILE="$HERE/white.txt"
BLACK_FILE="$HERE/black.txt"

CONNECTED=0

die() {
	echo "FAIL: $*" >&2
	exit 1
}

if (($# < 1)) || (($# > 3)); then
	echo "usage: $0 server_binary [white.txt] [black.txt]" >&2
	exit 2
fi

BINARY=$1
(($# > 1)) && WHITE_FILE=$2
(($# > 2)) && BLACK_FILE=$3

command -v nc >/dev/null || die "netcat (nc) is required"

cleanup() {
	if [[ "$CONNECTED" == 1 ]]; then
		exec {WHITE_IN}>&- 2>/dev/null || true
		exec {BLACK_IN}>&- 2>/dev/null || true
		kill "$WHITE_PID" "$BLACK_PID" 2>/dev/null
		wait "$WHITE_PID" "$BLACK_PID" 2>/dev/null
	fi
	if [[ -n "${SERVER_PID:-}" ]]; then
		kill "$SERVER_PID" 2>/dev/null
		wait "$SERVER_PID" 2>/dev/null || true
	fi
}

start_server() {
	[[ -x "$BINARY" ]] || die "server binary not found: $BINARY"

	for _ in $(seq 1 20); do
		PORT=$((20000 + RANDOM % 20000))
		launch_server
		if wait_listening; then
			echo "Started $BINARY (pid $SERVER_PID) on $HOST:$PORT, log: $LOG"
			return
		fi
		kill "$SERVER_PID" 2>/dev/null
		wait "$SERVER_PID" 2>/dev/null || true
	done
	die "could not start server on a free port"
}

launch_server() {
	"$BINARY" "$HOST:$PORT" >"$LOG" 2>&1 &
	SERVER_PID=$!
}

wait_listening() {
	for _ in $(seq 1 50); do
		if ! kill -0 "$SERVER_PID" 2>/dev/null; then
			return 1
		fi
		if nc -z -w 1 "$HOST" "$PORT" 2>/dev/null; then
			kill -0 "$SERVER_PID" 2>/dev/null
			return
		fi
		sleep 0.05
	done
	return 1
}

connect() {
	coproc WHITE_NC { nc "$HOST" "$PORT"; }
	WHITE_IN=${WHITE_NC[1]}
	# used indirectly by send/recv
	# shellcheck disable=SC2034
	WHITE_OUT=${WHITE_NC[0]}
	WHITE_PID=$WHITE_NC_PID

	coproc BLACK_NC { nc "$HOST" "$PORT"; }
	BLACK_IN=${BLACK_NC[1]}
	# used indirectly by send/recv
	# shellcheck disable=SC2034
	BLACK_OUT=${BLACK_NC[0]}
	BLACK_PID=$BLACK_NC_PID

	CONNECTED=1
}

send() { # side line
	local side=$1 line=$2
	local -n wfd="${side}_IN"
	printf '%s\n' "$line" >&"$wfd" || die "failed to send to $side"
	printf '  %-5s > %s\n' "$side" "$line"
}

recv() { # side
	local side=$1
	local -n rfd="${side}_OUT"
	REPLY=
	if ! IFS= read -r -t "$TIMEOUT" -u "$rfd" REPLY; then
		die "timed out waiting for $side"
	fi
	REPLY=${REPLY%$'\r'}
	printf '  %-5s < %s\n' "$side" "$REPLY"
}

expect() { # side expected
	local side=$1 want=$2
	recv "$side"
	[[ "$REPLY" == "$want" ]] || die "$side
  expected '$want'
  got      '$REPLY'"
}

expect_next() { # side
	local side=$1
	local -n queue="${side}_EXPS"
	((${#queue[@]} > 0)) || die "$side: file has no expected reply left"
	local want=${queue[0]}
	queue=("${queue[@]:1}")
	expect "$side" "$want"
}

drain_expectations() { # side
	local side=$1
	local -n queue="${side}_EXPS"
	while ((${#queue[@]} > 0)); do
		expect_next "$side"
	done
}

load_script() { # file commands-name expectations-name
	local file=$1
	local -n commands=$2 expectations=$3
	commands=()
	expectations=()

	[[ -r "$file" ]] || die "cannot read $file"

	local line
	while IFS= read -r line || [[ -n "$line" ]]; do
		line=${line%$'\r'}
		[[ "$line" =~ ^[[:space:]]*(#|$) ]] && continue
		case "$line" in
		"> HIVE "*)
			commands+=("${line:2}")
			;;
		"< HIVE "*)
			expectations+=("${line:2}")
			;;
		*)
			die "$file: expected '> HIVE ...' or '< HIVE ...': $line"
			;;
		esac
	done <"$file"
}

trap cleanup EXIT

load_script "$WHITE_FILE" WHITE_CMDS WHITE_EXPS
load_script "$BLACK_FILE" BLACK_CMDS BLACK_EXPS

((${#WHITE_CMDS[@]} > 1 && ${#BLACK_CMDS[@]} > 1)) ||
	die "each file needs a LOGIN and at least one move"

WHITE_MOVES=("${WHITE_CMDS[@]:1}")
BLACK_MOVES=("${BLACK_CMDS[@]:1}")
((${#WHITE_MOVES[@]} == ${#BLACK_MOVES[@]})) ||
	die "input files must contain the same number of moves"

start_server
connect

send WHITE "${WHITE_CMDS[0]}"
expect_next WHITE

send BLACK "${BLACK_CMDS[0]}"
expect_next WHITE
expect_next BLACK

for i in "${!WHITE_MOVES[@]}"; do
	send WHITE "${WHITE_MOVES[$i]}"
	expect_next WHITE
	expect_next BLACK

	send BLACK "${BLACK_MOVES[$i]}"
	expect_next BLACK
	expect_next WHITE
done

drain_expectations WHITE
drain_expectations BLACK

send WHITE "HIVE LEAVE"
send BLACK "HIVE LEAVE"

echo "PASS: played ${#WHITE_MOVES[@]} rounds (${#WHITE_MOVES[@]} white + ${#BLACK_MOVES[@]} black moves)"
