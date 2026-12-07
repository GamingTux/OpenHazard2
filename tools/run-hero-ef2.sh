#!/usr/bin/env bash
# OpenHazard2 — Extended Hero Upgrade Pipeline (remacri-4x + incremental ASTC + _nh Normals)
# Merges 1,530 remacri-4x Hero textures over the existing 5,859 base pack, then
# incrementally updates Hardware-ASTC 4x4/6x6 (.ktx) & _nh tangent-space normal maps.
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"

if [[ -n "${PYTHON_BIN:-}" ]]; then
    PY="$PYTHON_BIN"
elif [[ -x "/home/playx/Downloads/openMOHAA/build-upscale/.venv/bin/python3" ]]; then
    PY="/home/playx/Downloads/openMOHAA/build-upscale/.venv/bin/python3"
else
    PY="python3"
fi

echo "=== [1/3] Stage 2: Extended Hero Upgrade (remacri-4x ARMv8.2-FP16) ==="
"$PY" "$SCRIPT_DIR/upscale-hero-ef2.py" "$@"

echo "=== [2/3] Stage 3: Incremental Hardware-ASTC 4x4 / 6x6 KTX1 Packing ==="
"$PY" "$SCRIPT_DIR/pack-astc-ef2.py"

echo "=== [3/3] Stage 4: Incremental _nh Normal+AO+Height ASTC Generation ==="
"$PY" "$SCRIPT_DIR/gen-normals-ef2.py"

echo "=== OpenHazard2 Extended Hero Pipeline COMPLETE ==="
ls -lh "${HOME}/.local/share/openhazard2/base/"zzz_openhazard2_hd_*.pk3
