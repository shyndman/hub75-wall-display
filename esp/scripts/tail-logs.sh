#!/usr/bin/env bash
# =============================================================================
# tail-logs.sh — Live ESPHome native API log viewer for the 512x64 HUB75 wall
# =============================================================================
#
# Streams real-time device logs over the ESPHome native API (TCP port 6053)
# using the `aioesphomeapi` bundled with the installed `esphome` CLI, keeping
# the same interpreter-discovery pattern as `ota-flash.sh`. Automatically
# reconnects across OTA reboots and exits cleanly on Ctrl-C.
#
# Examples:
#   ./esp/scripts/tail-logs.sh
#   ./esp/scripts/tail-logs.sh --host 192.168.85.19 --port 6053 --level INFO
# =============================================================================

set -o errexit
set -o nounset
set -o pipefail

HOST="192.168.85.19"
PORT="6053"
LEVEL="DEBUG"

usage() {
  cat <<'EOF'
Usage: tail-logs.sh [OPTIONS]

Streams ESP32-P4 logs over the ESPHome native API (auto-reconnecting).

Options:
  --host HOST      Device IP or hostname (default: 192.168.85.19)
  --port PORT      ESPHome native API TCP port (default: 6053)
  --level LEVEL    Log level: NONE|ERROR|WARN|INFO|CONFIG|DEBUG|VERBOSE|VERY_VERBOSE (default: DEBUG)
  --help           Show this help message and exit
EOF
}

while [[ $# -gt 0 ]]; do
  case "$1" in
    --host)
      HOST="$2"
      shift 2
      ;;
    --port)
      PORT="$2"
      shift 2
      ;;
    --level)
      LEVEL="$2"
      shift 2
      ;;
    --help)
      usage
      exit 0
      ;;
    *)
      printf 'Error: unknown option: %s\n' "$1" >&2
      usage >&2
      exit 2
      ;;
  esac
done

ESPHOME_BIN="$(command -v esphome || true)"
if [[ -z "${ESPHOME_BIN}" ]]; then
  printf 'Error: esphome CLI not found in PATH\n' >&2
  exit 1
fi

ESPHOME_PYTHON="$(head --lines=1 "${ESPHOME_BIN}" | sed --expression='s/^#!//')"
if [[ ! -x "${ESPHOME_PYTHON}" ]]; then
  printf 'Error: esphome Python interpreter not executable: %s\n' "${ESPHOME_PYTHON}" >&2
  exit 1
fi

exec "${ESPHOME_PYTHON}" - "${HOST}" "${PORT}" "${LEVEL}" <<'PY'
import asyncio
import signal
import sys
from aioesphomeapi import APIClient, LogLevel

host = sys.argv[1]
port = int(sys.argv[2])
level_name = f"LOG_LEVEL_{sys.argv[3].upper()}"
if level_name not in LogLevel.__members__:
    valid = ", ".join(k.removeprefix("LOG_LEVEL_") for k in LogLevel.__members__)
    print(f"Error: invalid log level '{sys.argv[3]}' (valid: {valid})", file=sys.stderr)
    sys.exit(2)
log_level = LogLevel[level_name]


async def main() -> None:
    stop = asyncio.Event()
    loop = asyncio.get_running_loop()
    for sig in (signal.SIGINT, signal.SIGTERM):
        loop.add_signal_handler(sig, stop.set)

    while not stop.is_set():
        disconnected = asyncio.Event()
        client = APIClient(host, port, "")

        async def on_stop(expected_disconnect: bool) -> None:
            if not expected_disconnect and not stop.is_set():
                print(f"--- Disconnected from {host}:{port}, reconnecting... ---", file=sys.stderr, flush=True)
            disconnected.set()

        try:
            print(f"--- Connecting to {host}:{port} (level={sys.argv[3].upper()})... ---", file=sys.stderr, flush=True)
            await client.connect(on_stop=on_stop, login=True)
            print(f"--- Connected to {host}:{port} ---", file=sys.stderr, flush=True)

            def on_log(msg) -> None:
                print(msg.message.decode("utf-8", errors="replace"), flush=True)

            client.subscribe_logs(on_log, log_level=log_level)

            stop_task = asyncio.create_task(stop.wait())
            disc_task = asyncio.create_task(disconnected.wait())
            done, pending = await asyncio.wait({stop_task, disc_task}, return_when=asyncio.FIRST_COMPLETED)
            for t in pending:
                t.cancel()
        except Exception as exc:
            if not stop.is_set():
                print(f"--- Connection error: {exc}; retrying in 2s... ---", file=sys.stderr, flush=True)
        finally:
            try:
                await client.disconnect()
            except Exception:
                pass

        if not stop.is_set():
            try:
                await asyncio.wait_for(stop.wait(), timeout=2.0)
            except asyncio.TimeoutError:
                pass


asyncio.run(main())
PY
