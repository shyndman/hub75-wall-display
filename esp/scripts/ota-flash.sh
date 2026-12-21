#!/usr/bin/env bash
# =============================================================================
# ota-flash.sh — Over-the-air firmware uploader for the 512x64 HUB75 wall
# =============================================================================
#
# Uploads a compiled ESP-IDF application binary (`office_matrix.bin`) over the
# network to the ESP32-P4 running ESPHome's OTA v2 receiver (deflate-compressed,
# port 3232, no password), enabling rapid wall-display iteration without a USB
# cable. Uses the installed `esphome` CLI's own Python environment to call
# `esphome.espota2.run_ota`, avoiding a hand-rolled OTA protocol while surviving
# Homebrew version upgrades by reading the interpreter path from `esphome`'s
# shebang at runtime.
#
# Examples:
#   ./esp/scripts/ota-flash.sh
#   ./esp/scripts/ota-flash.sh --build
#   ./esp/scripts/ota-flash.sh --host 192.168.85.19 --port 3232 --binary esp/build/office_matrix.bin
# =============================================================================

set -o errexit
set -o nounset
set -o pipefail

SCRIPT_DIR="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)"
ESP_DIR="$(cd -- "${SCRIPT_DIR}/.." && pwd)"

HOST="192.168.85.19"
PORT="3232"
BINARY="${ESP_DIR}/build/office_matrix.bin"
DO_BUILD=false

usage() {
  cat <<'EOF'
Usage: ota-flash.sh [OPTIONS]

Uploads an ESP32-P4 firmware binary via ESPHome OTA v2.

Options:
  --host HOST      Device IP or hostname (default: 192.168.85.19)
  --port PORT      ESPHome OTA TCP port (default: 3232)
  --binary PATH    Firmware .bin path (default: esp/build/office_matrix.bin)
  --build          Run `CMAKE_BUILD_PARALLEL_LEVEL=8 idf.py build` before flashing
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
    --binary)
      BINARY="$2"
      shift 2
      ;;
    --build)
      DO_BUILD=true
      shift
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

if [[ "${DO_BUILD}" == "true" ]]; then
  printf 'Building firmware in %s...\n' "${ESP_DIR}"
  (cd -- "${ESP_DIR}" && CMAKE_BUILD_PARALLEL_LEVEL=8 idf.py build)
fi

if [[ ! -f "${BINARY}" ]]; then
  printf 'Error: firmware binary not found: %s\n' "${BINARY}" >&2
  exit 1
fi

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

printf 'Flashing %s -> %s:%s via ESPHome OTA v2...\n' "${BINARY}" "${HOST}" "${PORT}"

"${ESPHOME_PYTHON}" - "${HOST}" "${PORT}" "${BINARY}" <<'PY'
import logging
import sys
from pathlib import Path

from esphome.espota2 import run_ota

logging.basicConfig(level=logging.INFO, format="%(levelname)s %(message)s")

host = sys.argv[1]
port = int(sys.argv[2])
binary = Path(sys.argv[3])

code, _ = run_ota(
    remote_host=host,
    remote_port=port,
    password=None,
    filename=binary,
    allow_plaintext_upload=True,
)
sys.exit(code)
PY
