#!/usr/bin/env bash
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
BIN="${ROOT}/app/src/main/cpp/build/Release/provenanceef2"
DATA="${OPENHAZARD2_DATA:-$HOME/.local/share/provenanceef2}"

if [[ ! -x "${BIN}" ]]; then
    echo "OpenHazard2 binary not found at: ${BIN}" >&2
    echo "Build it first:" >&2
    echo "  cd \"${ROOT}/app/src/main/cpp\" && cmake --preset linux-vulkan && ninja -C build -j\"\$(nproc)\"" >&2
    exit 1
fi

if [[ ! -d "${DATA}/base" ]]; then
    echo "Elite Force II retail data not found in: ${DATA}/base" >&2
    echo "Copy base/*.pk3 there or set OPENHAZARD2_DATA=/path/to/ef2." >&2
    exit 1
fi

exec "${BIN}" +set fs_basepath "${DATA}" "$@"
