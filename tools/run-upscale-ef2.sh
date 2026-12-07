#!/usr/bin/env bash
# OpenHazard2 — Full HD Texture Upscaling + Hardware-ASTC + Normal-Map Pipeline
# Runs Stage 1 (upscayl-lite-4x ARMv8.2-FP16) -> Stage 3 (Hardware-ASTC KTX1) -> Stage 4 (_nh Normals)
# Fully resumable; all generated PK3s land in ~/.local/share/openhazard2/base/.
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"

if [[ -n "${PYTHON_BIN:-}" ]]; then
    PY="$PYTHON_BIN"
elif [[ -x "/home/playx/Downloads/openMOHAA/build-upscale/.venv/bin/python3" ]]; then
    PY="/home/playx/Downloads/openMOHAA/build-upscale/.venv/bin/python3"
else
    PY="python3"
fi

echo "=== [1/3] Stage 1: ARMv8.2-FP16 Base Upscale (upscayl-lite-4x) ==="
"$PY" "$SCRIPT_DIR/upscale-ef2.py" "$@"

echo "=== [2/3] Stage 3: Hardware-ASTC 4x4 / 6x6 KTX1 Packing ==="
"$PY" "$SCRIPT_DIR/pack-astc-ef2.py"

echo "=== [3/3] Stage 4: _nh Normal+AO+Height ASTC Generation ==="
"$PY" "$SCRIPT_DIR/gen-normals-ef2.py"

echo "=== OpenHazard2 HD Pipeline COMPLETE ==="
ls -lh "${HOME}/.local/share/openhazard2/base/"zzz_openhazard2_hd_*.pk3
