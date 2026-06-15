#!/usr/bin/env bash
set -u

HOST="${HOST:-127.0.0.1}"
PORT="${1:-${PORT:-6380}}"
CLIENT="${CLIENT:-./client}"

NORMAL_CLIENTS="${NORMAL_CLIENTS:-3}"
STUCK_CLIENTS="${STUCK_CLIENTS:-2}"
DELAYED_CLIENTS="${DELAYED_CLIENTS:-2}"
DELAY_SECONDS="${DELAY_SECONDS:-5}"
STUCK_SECONDS="${STUCK_SECONDS:-3600}"

pids=()

cleanup() {
    for pid in "${pids[@]}"; do
        kill "$pid" 2>/dev/null || true
    done
}

trap cleanup INT TERM EXIT

run_normal_client() {
    local id="$1"
    (
        printf '[normal-%s] start\n' "$id"
        "$CLIENT" "$PORT"
        printf '[normal-%s] done\n' "$id"
    ) &
    pids+=("$!")
}

run_stuck_client() {
    local id="$1"
    (
        printf '[stuck-%s] connect, send 1 byte, then sleep\n' "$id"
        exec 3<>"/dev/tcp/$HOST/$PORT"
        printf '\x00' >&3
        sleep "$STUCK_SECONDS"
        exec 3>&-
        printf '[stuck-%s] closed\n' "$id"
    ) &
    pids+=("$!")
}

run_delayed_client() {
    local id="$1"
    (
        printf '[delayed-%s] connect, send 1 byte, wait %ss\n' \
            "$id" "$DELAY_SECONDS"
        exec 3<>"/dev/tcp/$HOST/$PORT"
        printf '\x00' >&3
        sleep "$DELAY_SECONDS"

        printf '[delayed-%s] send remaining header + body\n' "$id"
        printf '\x00\x00\x06PING\r\n' >&3
        sleep 1
        exec 3>&-
        printf '[delayed-%s] closed\n' "$id"
    ) &
    pids+=("$!")
}

printf 'target: %s:%s\n' "$HOST" "$PORT"
printf 'normal=%s stuck=%s delayed=%s delay=%ss stuck_sleep=%ss\n' \
    "$NORMAL_CLIENTS" "$STUCK_CLIENTS" "$DELAYED_CLIENTS" \
    "$DELAY_SECONDS" "$STUCK_SECONDS"

for ((i = 1; i <= DELAYED_CLIENTS; i++)); do
    run_delayed_client "$i"
done

for ((i = 1; i <= NORMAL_CLIENTS; i++)); do
    run_normal_client "$i"
done

for ((i = 1; i <= STUCK_CLIENTS; i++)); do
    run_stuck_client "$i"
done

wait
