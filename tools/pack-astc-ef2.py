#!/usr/bin/env python3
"""
OpenHazard2 — Stage 3 4-Core ARMv8.2 NEON Hardware-ASTC (KTX1) Packer
Converts HD PNG diffuse textures from zzz_openhazard2_hd_all.pk3 into native
VideoCore VII / Apple Silicon / ARM Hardware-ASTC KTX1 textures with full mipmaps:
  - UI, HUD, LCARS, sprites, shaderfx, alpha cutouts, <=128px : ASTC 4x4 (8.00 bpp, razor-sharp)
  - Opaque world / model / weapon diffuse (>128px)            : ASTC 6x6 (3.56 bpp, 9x smaller than RGBA8)
  - Independent RGB + Alpha mipmap downsampling (zero Pillow premultiply bleed)
  - Embeds hasAlpha + bloomRGB metadata in KTX1 header for zero-cost Direct-FX Fake-Bloom
  - Preserves hd_orig_dims.txt for exact 1x logical UI/HUD/sprite sizing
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
DEFAULT_CACHE_DIR = Path.home() / ".cache/openhazard2-astc"
DEFAULT_HELPER_SO = Path("/home/playx/Downloads/openMOHAA/build-upscale/libastc_helper.so")

GL_ASTC_4x4 = 0x93B0
GL_ASTC_6x6 = 0x93B4
KTX1_MAGIC = b"\xABKTX 11\xBB\r\n\x1A\n"

FORCE_4X4_PREFIXES = (
    "sysimg/", "loc/", "mapshots/", "maps/",
    "textures/lcars/", "textures/sprites/", "textures/shaderfx/",
    "textures/hud/", "textures/common/",
)
FORCE_4X4_TOKENS = (
    "crosshair", "icon", "font", "sign", "screen", "monitor", "display",
    "console", "panel_lcars", "gauge", "dial", "meter", "reticle", "scope",
)

_LIB = None
_CTXS = {}
_Z_HD = None


def _init_worker(so_path: str, hd_pk3: str, quality: float):
    global _LIB, _CTXS, _Z_HD
    lib = ctypes.CDLL(so_path)
    lib.astc_ctx_create.argtypes = [ctypes.c_int, ctypes.c_int, ctypes.c_int, ctypes.c_float]
    lib.astc_ctx_create.restype = ctypes.c_void_p
    lib.astc_ctx_free.argtypes = [ctypes.c_void_p]
    lib.astc_encode_rgba.argtypes = [
        ctypes.c_void_p,
        ctypes.c_void_p,
        ctypes.c_int,
        ctypes.c_int,
        ctypes.c_int,
        ctypes.c_void_p,
        ctypes.c_int,
    ]
    lib.astc_encode_rgba.restype = ctypes.c_int
    _LIB = lib
    _CTXS = {
        (6, 6, 0): lib.astc_ctx_create(6, 6, 0, quality),
        (4, 4, 0): lib.astc_ctx_create(4, 4, 0, quality),
        (4, 4, 1): lib.astc_ctx_create(4, 4, 1, quality),
    }
    for k, ctx in _CTXS.items():
        if not ctx:
            raise RuntimeError(f"astc_ctx_create failed for {k}")
    _Z_HD = zipfile.ZipFile(hd_pk3, "r")


def _extract_bloom_rgb(rgba: np.ndarray) -> tuple[int, int, int] | None:
    """Compute dominant bright emissive tint matching R_ExtractBloomColor in tr_image.c."""
    flat = rgba.reshape(-1, 4)
    step = max(1, len(flat) // 1024)
    sample = flat[::step]
    valid = sample[sample[:, 3] >= 24]
    if len(valid) == 0:
        return None
    rgb = valid[:, :3].astype(np.float32) * (1.0 / 255.0)
    a = valid[:, 3].astype(np.float32) * (1.0 / 255.0)
    luma = rgb[:, 0] * 0.299 + rgb[:, 1] * 0.587 + rgb[:, 2] * 0.114
    bright = luma >= 0.28
    if np.any(bright) and float(a[bright].sum()) >= 1.0:
        w = a[bright]
        col = (rgb[bright] * w[:, None]).sum(axis=0) / w.sum()
    else:
        wsum = float(a.sum())
        if wsum <= 0.0:
            return None
        col = (rgb * a[:, None]).sum(axis=0) / wsum
    return (
        int(np.clip(col[0] * 255.0 + 0.5, 0, 255)),
        int(np.clip(col[1] * 255.0 + 0.5, 0, 255)),
        int(np.clip(col[2] * 255.0 + 0.5, 0, 255)),
    )


def _pack_kv(entries: list[bytes]) -> bytes:
    out = []
    for e in entries:
        pad = (4 - (len(e) % 4)) % 4
        out.append(struct.pack("<I", len(e)) + e + (b"\x00" * pad))
    return b"".join(out)


def _build_ktx1(w: int, h: int, gl_fmt: int, mips: list[bytes], has_alpha: bool, bloom_rgb: tuple[int, int, int] | None) -> bytes:
    kv_entries = [b"hasAlpha\x00" + (b"1\x00" if has_alpha else b"0\x00")]
    if bloom_rgb is not None:
        kv_entries.append(f"bloomRGB\x00{bloom_rgb[0]},{bloom_rgb[1]},{bloom_rgb[2]}\x00".encode("ascii"))
    kv_blob = _pack_kv(kv_entries)

    hdr = KTX1_MAGIC + struct.pack(
        "<13I",
        0x04030201,
        0,
        1,
        0,
        gl_fmt,
        0x1908,
        w,
        h,
        0,
        0,
        1,
        len(mips),
        len(kv_blob),
    )
    parts = [hdr, kv_blob]
    for mb in mips:
        pad = (4 - (len(mb) % 4)) % 4
        parts.append(struct.pack("<I", len(mb)))
        parts.append(mb)
        if pad:
            parts.append(b"\x00" * pad)
    return b"".join(parts)


def _encode_job(job: tuple) -> tuple:
    entry_name, ktx_name, cache_dir_str, use_cache = job
    raw = _Z_HD.read(entry_name)
    h_key = hashlib.md5(b"ef2_v1|" + entry_name.encode() + b"|" + raw).hexdigest()
    cache_path = Path(cache_dir_str) / f"{h_key}.ktx"
    if use_cache and cache_path.exists():
        data = cache_path.read_bytes()
        gl_fmt = struct.unpack_from("<I", data, 28)[0]
        return (ktx_name, str(cache_path), len(data), True, 4 if gl_fmt == GL_ASTC_4x4 else 6)

    im = Image.open(io.BytesIO(raw))
    w, h = im.size
    rgba = np.ascontiguousarray(im.convert("RGBA"), dtype=np.uint8)
    has_alpha = int(rgba[:, :, 3].min()) < 255
    bloom_rgb = _extract_bloom_rgb(rgba)

    nl = entry_name.lower()
    force_4x4 = (
        has_alpha
        or max(w, h) <= 128
        or any(nl.startswith(p) for p in FORCE_4X4_PREFIXES)
        or any(tok in nl for tok in FORCE_4X4_TOKENS)
    )
    if force_4x4:
        bx, by, gl_fmt = 4, 4, GL_ASTC_4x4
        mode = 1 if has_alpha else 0
    else:
        bx, by, gl_fmt = 6, 6, GL_ASTC_6x6
        mode = 0

    ctx = _CTXS[(bx, by, mode)]
    mips = []
    cur = rgba
    mw, mh = w, h

    while True:
        cur_c = np.ascontiguousarray(cur, dtype=np.uint8)
        nbytes = ((mw + bx - 1) // bx) * ((mh + by - 1) // by) * 16
        out_buf = (ctypes.c_uint8 * nbytes)()
        rc = _LIB.astc_encode_rgba(ctx, cur_c.ctypes.data, mw, mh, mode, out_buf, nbytes)
        if rc != 0:
            raise RuntimeError(f"astc_encode_rgba failed ({rc}) on {entry_name} {mw}x{mh}")
        mips.append(bytes(out_buf))

        if mw == 1 and mh == 1:
            break
        nw = max(1, mw >> 1)
        nh = max(1, mh >> 1)
        if has_alpha:
            rgb_d = np.asarray(Image.fromarray(cur_c[:, :, :3], mode="RGB").resize((nw, nh), Image.BOX), dtype=np.uint8)
            a_d = np.asarray(Image.fromarray(cur_c[:, :, 3], mode="L").resize((nw, nh), Image.BOX), dtype=np.uint8)
            nxt = np.empty((nh, nw, 4), dtype=np.uint8)
            nxt[:, :, :3] = rgb_d
            nxt[:, :, 3] = a_d
            cur = nxt
        else:
            cur = np.asarray(Image.fromarray(cur_c, mode="RGBA").resize((nw, nh), Image.BOX), dtype=np.uint8)
        mw, mh = nw, nh

    ktx_bytes = _build_ktx1(w, h, gl_fmt, mips, has_alpha, bloom_rgb)
    cache_path.write_bytes(ktx_bytes)
    return (ktx_name, str(cache_path), len(ktx_bytes), False, bx)


def main():
    ap = argparse.ArgumentParser(description="OpenHazard2 Stage 3 Hardware-ASTC (KTX1) Packer")
    ap.add_argument("--hd-pk3", type=Path, default=Path.home() / ".cache/openhazard2-upscale/zzz_openhazard2_hd_all.pk3")
    ap.add_argument("--out-pk3", type=Path, default=DEFAULT_BASE_DIR / "zzz_openhazard2_hd_all_astc.pk3")
    ap.add_argument("--cache-dir", type=Path, default=DEFAULT_CACHE_DIR)
    ap.add_argument("--helper-so", type=Path, default=DEFAULT_HELPER_SO)
    ap.add_argument("--workers", type=int, default=max(1, os.cpu_count() or 4))
    ap.add_argument("--quality", type=float, default=60.0)
    ap.add_argument("--no-cache", action="store_true")
    ap.add_argument("--limit", type=int, default=0)
    args = ap.parse_args()

    if not args.helper_so.exists():
        sys.exit(f"Missing {args.helper_so}")
    if not args.hd_pk3.exists():
        sys.exit(f"Missing {args.hd_pk3}")

    args.cache_dir.mkdir(parents=True, exist_ok=True)
    jobs = []
    hd_dims_bytes = None
    with zipfile.ZipFile(args.hd_pk3, "r") as zhd:
        for name in sorted(zhd.namelist()):
            nl = name.lower()
            if nl == "hd_orig_dims.txt":
                hd_dims_bytes = zhd.read(name)
                continue
            if not nl.endswith((".png", ".tga", ".jpg", ".jpeg")):
                continue
            stem = str(Path(name).with_suffix(""))
            jobs.append((name, stem + ".ktx", str(args.cache_dir), not args.no_cache))

    if args.limit > 0:
        jobs = jobs[: args.limit]

    total = len(jobs)
    print(
        f"=== OpenHazard2 Stage 3 Hardware-ASTC Packer (q={args.quality:.0f} | {args.workers} workers) ===\n"
        f"Source: {args.hd_pk3.name} ({total} textures)",
        flush=True,
    )

    t0 = time.time()
    tmp_path = args.out_pk3.with_suffix(".pk3.tmp")
    args.out_pk3.parent.mkdir(parents=True, exist_ok=True)
    done = cache_hits = cnt_4x4 = cnt_6x6 = raw_bytes = 0

    with ProcessPoolExecutor(
        max_workers=args.workers,
        initializer=_init_worker,
        initargs=(str(args.helper_so), str(args.hd_pk3), float(args.quality)),
    ) as pool, zipfile.ZipFile(tmp_path, "w", compression=zipfile.ZIP_DEFLATED, compresslevel=3) as zout:
        for ktx_name, cache_path, nbytes, from_cache, bx in pool.map(_encode_job, jobs, chunksize=4):
            zout.writestr(ktx_name, Path(cache_path).read_bytes())
            done += 1
            raw_bytes += nbytes
            if from_cache:
                cache_hits += 1
            if bx == 4:
                cnt_4x4 += 1
            elif bx == 6:
                cnt_6x6 += 1

            if done % 250 == 0 or done == total:
                dt = time.time() - t0
                new_cnt = max(1, done - cache_hits)
                rate = dt / new_cnt
                rem = (total - done) * rate / 60.0 if done > cache_hits else 0.0
                print(
                    f"[{time.strftime('%H:%M:%S')}] ASTC {done}/{total} "
                    f"(4x4={cnt_4x4}, 6x6={cnt_6x6}, cache={cache_hits}) "
                    f"| Raw: {raw_bytes / 1048576:.1f} MB | Avg: {rate * 1000:.0f} ms/tex | ETA: {rem:.1f}m",
                    flush=True,
                )

        if hd_dims_bytes is not None:
            zout.writestr("hd_orig_dims.txt", hd_dims_bytes)

    os.replace(tmp_path, args.out_pk3)
    dt = (time.time() - t0) / 60.0
    print(
        f"[{time.strftime('%H:%M:%S')}] DONE! Packed {done} hardware-ASTC .ktx -> {args.out_pk3} "
        f"({args.out_pk3.stat().st_size / 1048576:.1f} MB zipped / {raw_bytes / 1048576:.1f} MB raw) in {dt:.1f} min.",
        flush=True,
    )


if __name__ == "__main__":
    main()
