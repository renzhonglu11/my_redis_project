#!/usr/bin/env bash
set -uo pipefail

HOST="${HOST:-127.0.0.1}"
PORT="${1:-${PORT:-6380}}"

IDLE_TIMEOUT_SECONDS="${IDLE_TIMEOUT_SECONDS:-5}"
TIMEOUT_TOLERANCE_SECONDS="${TIMEOUT_TOLERANCE_SECONDS:-1}"
CLOSE_WAIT_SECONDS="${CLOSE_WAIT_SECONDS:-8}"
RESPONSE_WAIT_SECONDS="${RESPONSE_WAIT_SECONDS:-2}"
ACTIVE_INTERVAL_SECONDS="${ACTIVE_INTERVAL_SECONDS:-1}"
ACTIVE_ROUNDS="${ACTIVE_ROUNDS:-7}"
SILENT_CLIENTS="${SILENT_CLIENTS:-3}"
ACTIVE_CLIENTS="${ACTIVE_CLIENTS:-2}"

TEMP_DIR="$(mktemp -d)"
pids=()

cleanup() {
	for pid in "${pids[@]}"; do
		kill "$pid" 2>/dev/null || true
	done
	rm -rf "$TEMP_DIR"
}

trap cleanup INT TERM EXIT

if ((ACTIVE_INTERVAL_SECONDS >= IDLE_TIMEOUT_SECONDS)); then
	printf 'ACTIVE_INTERVAL_SECONDS must be less than IDLE_TIMEOUT_SECONDS\n' >&2
	exit 2
fi

if ((CLOSE_WAIT_SECONDS <= IDLE_TIMEOUT_SECONDS)); then
	printf 'CLOSE_WAIT_SECONDS must be greater than IDLE_TIMEOUT_SECONDS\n' >&2
	exit 2
fi

now_ms() {
	date +%s%3N
}

open_connection() {
	local fd="$1"
	eval "exec ${fd}<>/dev/tcp/${HOST}/${PORT}"
}

run_silent_client() {
	local id="$1"
	local output="$TEMP_DIR/silent-$id"
	local started_ms ended_ms elapsed_ms min_expected_ms

	if ! open_connection 3; then
		printf 'FAIL silent-%s: connect failed\n' "$id" >&2
		return 1
	fi

	started_ms="$(now_ms)"
	: >"$output"
	timeout "${CLOSE_WAIT_SECONDS}s" \
		dd bs=1 count=1 iflag=fullblock <&3 >"$output" 2>/dev/null
	local read_status=$?
	ended_ms="$(now_ms)"
	elapsed_ms=$((ended_ms - started_ms))
	min_expected_ms=$(((IDLE_TIMEOUT_SECONDS - TIMEOUT_TOLERANCE_SECONDS) * 1000))
	if ((min_expected_ms < 0)); then
		min_expected_ms=0
	fi

	if ((read_status == 124)); then
		printf 'FAIL silent-%s: server did not close within %ss\n' \
			"$id" "$CLOSE_WAIT_SECONDS" >&2
		return 1
	fi
	if [[ -s "$output" ]]; then
		printf 'FAIL silent-%s: received unexpected response data\n' "$id" >&2
		return 1
	fi
	if ((elapsed_ms < min_expected_ms)); then
		printf 'FAIL silent-%s: closed too early after %sms\n' \
			"$id" "$elapsed_ms" >&2
		return 1
	fi

	printf 'PASS silent-%s: timed out after %sms\n' "$id" "$elapsed_ms"
	exec 3>&-
}

# Send an empty command. The server returns a fixed 37-byte frame:
# 4-byte frame length + 33-byte ERR response body.
send_request_and_read_response() {
	local fd="$1"
	local output="$2"
	local response_size

	if ! printf '\x00\x00\x00\x04\x00\x00\x00\x00' >&"$fd"; then
		return 1
	fi

	: >"$output"
	if ! timeout "${RESPONSE_WAIT_SECONDS}s" \
		dd bs=37 count=1 iflag=fullblock <&"$fd" >"$output" 2>/dev/null; then
		return 1
	fi
	response_size="$(wc -c <"$output")"
	[[ "$response_size" -eq 37 ]]
}

run_active_client() {
	local id="$1"
	local output="$TEMP_DIR/active-$id"

	if ! open_connection 3; then
		printf 'FAIL active-%s: connect failed\n' "$id" >&2
		return 1
	fi

	for ((round = 1; round <= ACTIVE_ROUNDS; ++round)); do
		if ! send_request_and_read_response 3 "$output"; then
			printf 'FAIL active-%s: request %d failed\n' "$id" "$round" >&2
			return 1
		fi
		sleep "$ACTIVE_INTERVAL_SECONDS"
	done

	printf 'PASS active-%s: survived %d requests over %ss\n' "$id" \
		"$ACTIVE_ROUNDS" "$((ACTIVE_ROUNDS * ACTIVE_INTERVAL_SECONDS))"
	exec 3>&-
}

printf 'target: %s:%s\n' "$HOST" "$PORT"
printf 'idle_timeout=%ss silent_clients=%s active_clients=%s\n' \
	"$IDLE_TIMEOUT_SECONDS" "$SILENT_CLIENTS" "$ACTIVE_CLIENTS"

for ((i = 1; i <= SILENT_CLIENTS; ++i)); do
	run_silent_client "$i" &
	pids+=("$!")
done

for ((i = 1; i <= ACTIVE_CLIENTS; ++i)); do
	run_active_client "$i" &
	pids+=("$!")
done

failures=0
for pid in "${pids[@]}"; do
	if ! wait "$pid"; then
		failures=$((failures + 1))
	fi
done

if ((failures > 0)); then
	printf 'FAIL idle timeout test: %d client(s) failed\n' "$failures" >&2
	exit 1
fi

printf 'PASS idle timeout test\n'
