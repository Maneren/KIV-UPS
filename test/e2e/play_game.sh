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
TIMEOUT=1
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

poll_reply() { # side -> 0 if a reply was read and matched the next expectation
    local side=$1
    local -n rfd="${side}_OUT" steps="${side}_STEPS" pos="${side}_POS"
    local want=${steps[pos]:2}
    REPLY=
    IFS= read -r -t 0.02 -u "$rfd" REPLY || return 1
    REPLY=${REPLY%$'\r'}
    printf '  %-5s < %s\n' "$side" "$REPLY"
    [[ "$REPLY" == "$want" ]] || die "$side
  expected '$want'
  got      '$REPLY'"
    ((pos += 1))
}

step_kind() { # side -> prints '>' or '<' for the next step, or nothing
    local -n steps="${1}_STEPS" pos="${1}_POS"
    ((pos < ${#steps[@]})) && printf '%s' "${steps[pos]:0:1}"
}

run_steps() {
    while true; do
        if [[ $(step_kind WHITE) == '>' ]]; then
            send_next WHITE
        elif [[ $(step_kind BLACK) == '>' ]]; then
            send_next BLACK
        elif [[ -n $(step_kind WHITE)$(step_kind BLACK) ]]; then
            expect_any
        else
            break
        fi
    done
}

send_next() { # side
    local side=$1
    local -n steps="${side}_STEPS" pos="${side}_POS"
    local line=${steps[pos]}
    ((pos += 1))
    send "$side" "${line:2}"
    sleep 0.01
}

expect_any() {
    local attempt side
    for ((attempt = 0; attempt < TIMEOUT * 20; attempt++)); do
        for side in WHITE BLACK; do
            [[ $(step_kind "$side") == '<' ]] || continue
            poll_reply "$side" && return
        done
    done
    die "timed out waiting for a reply (WHITE: $(next_step WHITE), BLACK: $(next_step BLACK))"
}

next_step() { # side
    local -n steps="${1}_STEPS" pos="${1}_POS"
    printf '%s' "${steps[pos]:-<end>}"
}

load_script() { # file steps-name
    local file=$1
    local -n steps=$2
    steps=()

    [[ -r "$file" ]] || die "cannot read $file"

    local line
    while IFS= read -r line || [[ -n "$line" ]]; do
        line=${line%$'\r'}
        [[ "$line" =~ ^[[:space:]]*(#|$) ]] && continue
        case "$line" in
            "> HIVE "* | "< HIVE "*)
                steps+=("$line")
                ;;
            *)
                die "$file: expected '> HIVE ...' or '< HIVE ...': $line"
                ;;
        esac
    done <"$file"
}

trap cleanup EXIT

load_script "$WHITE_FILE" WHITE_STEPS
load_script "$BLACK_FILE" BLACK_STEPS
WHITE_POS=0
BLACK_POS=0

start_server
connect

run_steps

((WHITE_POS == ${#WHITE_STEPS[@]} && BLACK_POS == ${#BLACK_STEPS[@]})) ||
die "transcript did not finish"

send WHITE "HIVE LEAVE"
send BLACK "HIVE LEAVE"

echo "PASS: played ${#WHITE_STEPS[@]} white and ${#BLACK_STEPS[@]} black steps"
