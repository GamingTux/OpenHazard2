#!/usr/bin/env python3
"""
OpenHazard2 — Stage 4 Fast Native-C _nh (Normal + Crevice AO + Height) Hardware-ASTC Generator
Generates tangent-space <stem>_nh.ktx maps (ASTC 4x4 linear + renormalized mipmaps) from
zzz_openhazard2_hd_all.pk3 -> zzz_openhazard2_hd_all_normals.pk3:
  R = Normal.x, G = Normal.y, B = Crevice Micro-AO, A = Multi-Scale Heightmap
Skips flat UI/HUD/LCARS/sprites/shaderfx/sky/alpha cutouts/organic faces/screens.
"""
import argparse
import ctypes
import hashlib
import io
import os
import struct
import sys
import time
import zipfile
from concurrent.futures import ProcessPoolExecutor
from pathlib import Path

import numpy as np
from PIL import Image

DEFAULT_BASE_DIR = Path.home() / ".local/share/openhazard2/base"
DEFAULT_CACHE_DIR = Path.home() / ".cache/openhazard2-normals"
DEFAULT_NORM_SO = Path("/home/playx/Downloads/openMOHAA/build-upscale/libgen_normals.so")
DEFAULT_ASTC_SO = Path("/home/playx/Downloads/openMOHAA/build-upscale/libastc_helper.so")

GL_ASTC_4x4 = 0x93B0
KTX1_MAGIC = b"\xABKTX 11\xBB\r\n\x1A\n"

SKIP_PREFIXES = (
    "sysimg/", "loc/", "mapshots/", "maps/", "gfx/",
    "textures/lcars/", "textures/shaderfx/", "textures/sprites/",
    "textures/common/", "textures/hud/", "models/sky/", "models/fx/",
)
SKIP_TOKENS = (
    "face", "skin", "hair", "eye", "mouth", "teeth", "eyelash", "head_",
    "sky", "water", "glass", "forcefield", "shield", "beam", "flare",
    "glow", "corona", "light_", "_light", "lamp", "screen", "monitor",
    "display", "console", "lcars", "hologram", "holo", "decal", "flame",
    "fire", "smoke", "spark", "particle", "leaf", "leaves", "foliage", "grass",
)

_NLIB = None
_ALIB = None
_ACTX = None
_Z_HD = None


def classify_ef2_material(rel_lower: str) -> tuple[float, int]:
    """Return (strength, mat_type): 0=default, 1=masonry/rock, 2=wood/organic, 3=metal/starship."""
    if any(rel_lower.startswith(p) for p in SKIP_PREFIXES):
        return (0.0, 0)
    if any(t in rel_lower for t in SKIP_TOKENS):
        return (0.0, 0)

    # Starship / Borg / Romulan / Station metal & weapons
    if any(k in rel_lower for k in (
        "textures/enterprise/", "textures/starfleet/", "textures/k-7_starbase/",
        "textures/attrexian-station/", "textures/romulan_installation/",
        "textures/borg/", "models/weapons/", "models/vehicle/",
        "metal", "steel", "hull", "bulkhead", "panel", "grate", "pipe",
        "vent", "hatch", "door", "borg", "armor", "chassis", "deck",
    )):
        return (2.0, 3)

    # Stone / Ruins / Colony / Terrain / Cave
    if any(k in rel_lower for k in (
        "textures/drull_ruins", "textures/attrexian-colony/", "textures/forever/",
        "stone", "rock", "brick", "tile", "concrete", "ground", "dirt",
        "sand", "cliff", "ruin", "temple", "cave", "wall", "floor", "pillar",
    )):
        return (2.3, 1)

    # Wood / Crates / Bark
    if any(k in rel_lower for k in ("wood", "crate", "bark", "tree", "plank", "timber")):
        return (2.0, 2)

    # Characters' uniforms/gear/props -> subtle default relief
    if rel_lower.startswith("models/char/"):
        return (1.3, 0)

    return (1.6, 0)


def _init_worker(norm_so: str, astc_so: str, hd_pk3: str, quality: float):
    global _NLIB, _ALIB, _ACTX, _Z_HD
    nlib = ctypes.CDLL(norm_so)
    nlib.build_nh_map_material.argtypes = [
        ctypes.c_char_p, ctypes.c_char_p, ctypes.c_int, ctypes.c_int, ctypes.c_float, ctypes.c_int
    ]
    nlib.build_nh_map_material.restype = None
    _NLIB = nlib

    alib = ctypes.CDLL(astc_so)
    alib.astc_ctx_create.argtypes = [ctypes.c_int, ctypes.c_int, ctypes.c_int, ctypes.c_float]
    alib.astc_ctx_create.restype = ctypes.c_void_p
    alib.astc_encode_rgba.argtypes = [
        ctypes.c_void_p, ctypes.c_void_p, ctypes.c_int, ctypes.c_int, ctypes.c_int, ctypes.c_void_p, ctypes.c_int
    ]
    alib.astc_encode_rgba.restype = ctypes.c_int
    _ALIB = alib
    _ACTX = alib.astc_ctx_create(4, 4, 2, quality)  # mode=2: linear _nh weights
    if not _ACTX:
        raise RuntimeError("astc_ctx_create(4,4,2) failed")
    _Z_HD = zipfile.ZipFile(hd_pk3, "r")


def _downsample_normal_mip(arr: np.ndarray, nw: int, nh: int) -> np.ndarray:
    nx = (arr[:, :, 0].astype(np.float32) / 255.0) * 2.0 - 1.0
    ny = (arr[:, :, 1].astype(np.float32) / 255.0) * 2.0 - 1.0
    nz = np.sqrt(np.clip(1.0 - nx * nx - ny * ny, 0.01, 1.0))
    ao = arr[:, :, 2].astype(np.float32) / 255.0
    ht = arr[:, :, 3].astype(np.float32) / 255.0

    def _box(m):
        return np.asarray(
            Image.fromarray(np.ascontiguousarray(m, dtype=np.float32), mode="F").resize((nw, nh), Image.BOX),
            dtype=np.float32,
        )

    nx2, ny2, nz2 = _box(nx), _box(ny), _box(nz)
    ao2, ht2 = _box(ao), _box(ht)
    inv_l = 1.0 / np.sqrt(np.maximum(1e-6, nx2 * nx2 + ny2 * ny2 + nz2 * nz2))
    nx2 = nx2 * inv_l
    ny2 = ny2 * inv_l

    out = np.empty((nh, nw, 4), dtype=np.uint8)
    out[:, :, 0] = np.clip((nx2 * 0.5 + 0.5) * 255.0 + 0.5, 0, 255).astype(np.uint8)
    out[:, :, 1] = np.clip((ny2 * 0.5 + 0.5) * 255.0 + 0.5, 0, 255).astype(np.uint8)
    out[:, :, 2] = np.clip(ao2 * 255.0 + 0.5, 0, 255).astype(np.uint8)
    out[:, :, 3] = np.clip(ht2 * 255.0 + 0.5, 0, 255).astype(np.uint8)
    return out


def _build_ktx1_nh(w: int, h: int, mips: list[bytes]) -> bytes:
    kv_entry = b"hasAlpha\x001\x00"
    kv_pad = (4 - (len(kv_entry) % 4)) % 4
    kv_blob = struct.pack("<I", len(kv_entry)) + kv_entry + (b"\x00" * kv_pad)
    hdr = KTX1_MAGIC + struct.pack(
        "<13I", 0x04030201, 0, 1, 0, GL_ASTC_4x4, 0x1908, w, h, 0, 0, 1, len(mips), len(kv_blob)
    )
    parts = [hdr, kv_blob]
    for mb in mips:
        pad = (4 - (len(mb) % 4)) % 4
        parts.append(struct.pack("<I", len(mb)))
        parts.append(mb)
        if pad:
            parts.append(b"\x00" * pad)
    return b"".join(parts)


def _gen_one(job: tuple):
    entry_name, nh_ktx_name, strength, mat_type, max_dim, cache_dir_str, use_cache = job
    raw = _Z_HD.read(entry_name)
    h_key = hashlib.md5(
        f"ef2_nh_v1|{entry_name}|{strength:.2f}|{mat_type}|{max_dim}|".encode() + raw
    ).hexdigest()
    cache_path = Path(cache_dir_str) / f"{h_key}.ktx"
    if use_cache and cache_path.exists():
        return (nh_ktx_name, str(cache_path), cache_path.stat().st_size, True)

    im = Image.open(io.BytesIO(raw))
    if im.mode in ("RGBA", "LA"):
        # Skip alpha cutouts (fences, grates, decals) where transparent pixels would create false ridges
        a_min = im.getchannel("A").getextrema()[0]
        if a_min < 245:
            return None
    im = im.convert("RGB")
    w, h = im.size
    if w < 64 or h < 64:
        return None
    if max_dim > 0 and max(w, h) > max_dim:
        scale = max_dim / float(max(w, h))
        w = max(64, int(round(w * scale)))
        h = max(64, int(round(h * scale)))
        im = im.resize((w, h), Image.LANCZOS)

    rgb_bytes = im.tobytes()
    out_buf = ctypes.create_string_buffer(w * h * 4)
    _NLIB.build_nh_map_material(rgb_bytes, out_buf, w, h, ctypes.c_float(strength), ctypes.c_int(mat_type))
    cur = np.frombuffer(out_buf.raw, dtype=np.uint8).reshape((h, w, 4)).copy()

    mips = []
    mw, mh = w, h
    while True:
        cur_c = np.ascontiguousarray(cur, dtype=np.uint8)
        nbytes = ((mw + 3) // 4) * ((mh + 3) // 4) * 16
        astc_buf = (ctypes.c_uint8 * nbytes)()
        rc = _ALIB.astc_encode_rgba(_ACTX, cur_c.ctypes.data, mw, mh, 2, astc_buf, nbytes)
        if rc != 0:
            raise RuntimeError(f"astc_encode_rgba(_nh) failed ({rc}) on {entry_name} {mw}x{mh}")
        mips.append(bytes(astc_buf))
        if mw == 1 and mh == 1:
            break
        nw, nh = max(1, mw >> 1), max(1, mh >> 1)
        cur = _downsample_normal_mip(cur_c, nw, nh)
        mw, mh = nw, nh

    ktx_bytes = _build_ktx1_nh(w, h, mips)
    cache_path.write_bytes(ktx_bytes)
    return (nh_ktx_name, str(cache_path), len(ktx_bytes), False)


def main():
    ap = argparse.ArgumentParser(description="OpenHazard2 Stage 4 _nh Hardware-ASTC Normal Map Generator")
    ap.add_argument("--hd-pk3", type=Path, default=Path.home() / ".cache/openhazard2-upscale/zzz_openhazard2_hd_all.pk3")
    ap.add_argument("--out-pk3", type=Path, default=DEFAULT_BASE_DIR / "zzz_openhazard2_hd_all_normals.pk3")
    ap.add_argument("--cache-dir", type=Path, default=DEFAULT_CACHE_DIR)
    ap.add_argument("--norm-so", type=Path, default=DEFAULT_NORM_SO)
    ap.add_argument("--astc-so", type=Path, default=DEFAULT_ASTC_SO)
    ap.add_argument("--max-dim", type=int, default=512)
    ap.add_argument("--quality", type=float, default=60.0)
    ap.add_argument("--workers", type=int, default=max(1, os.cpu_count() or 4))
    ap.add_argument("--no-cache", action="store_true")
    ap.add_argument("--limit", type=int, default=0)
    args = ap.parse_args()

    for p in (args.norm_so, args.astc_so, args.hd_pk3):
        if not p.exists():
            sys.exit(f"Missing required file: {p}")

    args.cache_dir.mkdir(parents=True, exist_ok=True)
    jobs = []
    with zipfile.ZipFile(args.hd_pk3, "r") as zhd:
        for name in sorted(zhd.namelist()):
            nl = name.lower()
            if not nl.endswith((".png", ".tga", ".jpg", ".jpeg")):
                continue
            strength, mat_type = classify_ef2_material(nl)
            if strength <= 0.0:
                continue
            stem = str(Path(name).with_suffix(""))
            jobs.append((name, stem + "_nh.ktx", strength, mat_type, args.max_dim, str(args.cache_dir), not args.no_cache))

    if args.limit > 0:
        jobs = jobs[: args.limit]

    total = len(jobs)
    print(
        f"=== OpenHazard2 Stage 4 _nh Normal+AO+Height ASTC Generator (<= {args.max_dim}px | {args.workers} workers) ===\n"
        f"Candidates: {total} textures from {args.hd_pk3.name}",
        flush=True,
    )

    t0 = time.time()
    tmp_path = args.out_pk3.with_suffix(".pk3.tmp")
    args.out_pk3.parent.mkdir(parents=True, exist_ok=True)
    done = written = cache_hits = raw_bytes = 0

    with ProcessPoolExecutor(
        max_workers=args.workers,
        initializer=_init_worker,
        initargs=(str(args.norm_so), str(args.astc_so), str(args.hd_pk3), float(args.quality)),
    ) as pool, zipfile.ZipFile(tmp_path, "w", compression=zipfile.ZIP_DEFLATED, compresslevel=3) as zout:
        for res in pool.map(_gen_one, jobs, chunksize=4):
            done += 1
            if res is not None:
                nh_ktx_name, cache_path, nbytes, from_cache = res
                zout.writestr(nh_ktx_name, Path(cache_path).read_bytes())
                written += 1
                raw_bytes += nbytes
                if from_cache:
                    cache_hits += 1
            if done % 250 == 0 or done == total:
                dt = time.time() - t0
                rate = dt / max(1, done)
                rem = (total - done) * rate / 60.0
                print(
                    f"[{time.strftime('%H:%M:%S')}] Normals {done}/{total} "
                    f"(written={written}, cache={cache_hits}) | Raw: {raw_bytes / 1048576:.1f} MB | ETA: {rem:.1f}m",
                    flush=True,
                )

    os.replace(tmp_path, args.out_pk3)
    dt = (time.time() - t0) / 60.0
    print(
        f"[{time.strftime('%H:%M:%S')}] DONE! Generated {written} _nh.ktx maps -> {args.out_pk3} "
        f"({args.out_pk3.stat().st_size / 1048576:.1f} MB zipped / {raw_bytes / 1048576:.1f} MB raw) in {dt:.1f} min.",
        flush=True,
    )


if __name__ == "__main__":
    main()
