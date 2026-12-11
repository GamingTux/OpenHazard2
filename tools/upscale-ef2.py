#!/usr/bin/env python3
"""
OpenHazard2 — Stage 1 Fast ARMv8.2-FP16 AI Texture Upscaler (Raspberry Pi 5 / NCNN)
Upscales all retail Star Trek: Elite Force II textures (.dds DXT3 + .tga) from base/*.pk3
using upscayl-lite-4x via ARMv8.2-FP16 NEON (ncnn-cpu-upscale) into a non-destructive HD PK3:
  - sysimg/, loc/, textures/lcars/ : 4x upscale (max 2048px) for crisp LCARS/HUD/fonts
  - World, models, FX, sky         : 2x supersampled (4x AI -> independent RGB/A Lanczos 2x, max 2048px)
  - Tiling world textures          : seamless toroidal --wrap 16 (0 tile seams)
  - Alpha channels                 : native --alpha-bleed + independent RGB/A downscale (zero premultiply bleed)
  - Automatic hd_orig_dims.txt     : preserves exact 1x logical UI/HUD/sprite geometry
  - Fully resumable disk cache + Pi 5 thermal guard + atomic PK3 checkpointing
"""
import argparse
import hashlib
import io
import os
import shutil
import subprocess
import sys
import time
import zipfile
from collections import defaultdict
from pathlib import Path

import numpy as np
from PIL import Image

DEFAULT_BASE_DIR = Path.home() / ".local/share/openhazard2/base"
DEFAULT_CACHE_DIR = Path.home() / ".cache/openhazard2-upscale"
DEFAULT_CPU_BIN = Path("/home/playx/Downloads/openMOHAA/build-upscale/build-ncnn-arm82/ncnn-cpu-upscale")
DEFAULT_MODELS = Path("/home/playx/Downloads/openMOHAA/build-upscale/models")

FOUR_X_PREFIXES = ("sysimg/", "loc/", "textures/lcars/")
NO_WRAP_PREFIXES = (
    "sysimg/", "loc/", "mapshots/", "maps/", "models/",
    "textures/lcars/", "textures/shaderfx/", "textures/sprites/",
    "textures/hud/", "textures/common/", "textures/sky",
)

PROFILE_FLAGS = {
    "tiling_opaque": ["--fp16", "--wrap", "16", "--clarity", "0.14"],
    "tiling_alpha":  ["--fp16", "--wrap", "16"],
    "object_opaque": ["--fp16", "--clarity", "0.10"],
    "object_alpha":  ["--fp16"],
    "ui_crisp":      ["--fp16"],
}


def read_cpu_temp_c() -> float:
    p = Path("/sys/class/thermal/thermal_zone0/temp")
    if p.exists():
        try:
            return int(p.read_text().strip()) / 1000.0
        except Exception:
            pass
    return 0.0


def thermal_guard(max_temp: float):
    if max_temp <= 0:
        return
    temp = read_cpu_temp_c()
    if temp >= max_temp:
        print(f"[THERMAL] {temp:.1f} C >= {max_temp:.0f} C — cooling down...", flush=True)
        while temp >= max_temp - 5.0:
            time.sleep(5)
            temp = read_cpu_temp_c()
        print(f"[THERMAL] Resuming at {temp:.1f} C", flush=True)


def is_tiling_world_tex(rel_lower: str) -> bool:
    if not rel_lower.startswith("textures/"):
        return False
    return not any(rel_lower.startswith(p) for p in NO_WRAP_PREFIXES)


def target_scale_for(rel_lower: str, w: int, h: int, max_dim: int) -> int:
    want = 4 if any(rel_lower.startswith(p) for p in FOUR_X_PREFIXES) else 2
    if max(w, h) * want > max_dim:
        if max(w, h) * 2 <= max_dim:
            return 2
        return 1
    return want


def resize_independent(im: Image.Image, tw: int, th: int, has_alpha: bool) -> Image.Image:
    """Resize RGB and Alpha independently so Pillow never premultiplies RGB by Alpha."""
    if im.size == (tw, th):
        return im
    if has_alpha:
        rgba = np.asarray(im.convert("RGBA"), dtype=np.uint8)
        rgb_d = Image.fromarray(rgba[:, :, :3], mode="RGB").resize((tw, th), Image.LANCZOS)
        a_d = Image.fromarray(rgba[:, :, 3], mode="L").resize((tw, th), Image.LANCZOS)
        out = rgb_d.convert("RGBA")
        out.putalpha(a_d)
        return out
    return im.convert("RGB").resize((tw, th), Image.LANCZOS)


def collect_retail_textures(base_dir: Path) -> list[dict]:
    """Scan retail base/*.pk3 (pak5..pak0 priority), ignoring zzz_openhazard2_* packs."""
    pk3s = sorted(
        [p for p in base_dir.glob("*.pk3") if not p.name.lower().startswith("zzz_openhazard2_")],
        key=lambda p: p.name.lower(),
        reverse=True,
    )
    seen = {}
    for pk in pk3s:
        with zipfile.ZipFile(pk, "r") as z:
            for name in z.namelist():
                norm = name.replace("\\", "/").lstrip("/")
                low = norm.lower()
                if not low.endswith((".dds", ".tga")):
                    continue
                if low.startswith(("save/", "screenshots/")):
                    continue
                stem = str(Path(low).with_suffix(""))
                if stem in seen:
                    continue
                seen[stem] = {
                    "pk3": pk,
                    "entry": name,
                    "stem": stem,
                    "out_name": stem + ".png",
                    "key": hashlib.md5(stem.encode()).hexdigest()[:16],
                }
    return [seen[k] for k in sorted(seen.keys())]


def pack_pk3(items: list[dict], done_dir: Path, dims_lines: list[str], out_pk3: Path) -> int:
    tmp_pk3 = out_pk3.with_suffix(".pk3.tmp")
    out_pk3.parent.mkdir(parents=True, exist_ok=True)
    packed = 0
    with zipfile.ZipFile(tmp_pk3, "w", compression=zipfile.ZIP_STORED) as zout:
        for it in items:
            p = done_dir / f"{it['key']}.png"
            if p.exists():
                zout.write(p, it["out_name"])
                packed += 1
        if dims_lines:
            zout.writestr("hd_orig_dims.txt", ("\n".join(dims_lines) + "\n").encode("utf-8"))
    os.replace(tmp_pk3, out_pk3)
    return packed


def main():
    ap = argparse.ArgumentParser(description="OpenHazard2 Stage 1 ARMv8.2-FP16 Upscaler (upscayl-lite-4x)")
    ap.add_argument("--base-dir", type=Path, default=DEFAULT_BASE_DIR)
    ap.add_argument("--out-pk3", type=Path, default=DEFAULT_CACHE_DIR / "zzz_openhazard2_hd_all.pk3")
    ap.add_argument("--cache-dir", type=Path, default=DEFAULT_CACHE_DIR)
    ap.add_argument("--bin", type=Path, default=DEFAULT_CPU_BIN)
    ap.add_argument("--models", type=Path, default=DEFAULT_MODELS)
    ap.add_argument("--model", default="upscayl-lite-4x")
    ap.add_argument("--tile", type=int, default=256)
    ap.add_argument("--threads", type=int, default=max(1, os.cpu_count() or 4))
    ap.add_argument("--max-dim", type=int, default=2048)
    ap.add_argument("--chunk", type=int, default=28)
    ap.add_argument("--checkpoint", type=int, default=400)
    ap.add_argument("--max-temp", type=float, default=78.0)
    ap.add_argument("--filter", action="append", default=[], help="Only process stems matching substring (repeatable)")
    ap.add_argument("--limit", type=int, default=0, help="Process at most N textures (for pilot testing)")
    ap.add_argument("--pack-only", action="store_true", help="Only repack already cached PNGs")
    args = ap.parse_args()

    model_param = args.models / f"{args.model}.param"
    model_bin = args.models / f"{args.model}.bin"
    if not args.pack_only:
        if not args.bin.exists():
            sys.exit(f"Missing upscaler binary: {args.bin}")
        if not model_param.exists() or not model_bin.exists():
            sys.exit(f"Missing model: {model_param} / {model_bin}")

    done_dir = args.cache_dir / "done"
    chunk_in = args.cache_dir / "chunk_in"
    chunk_out = args.cache_dir / "chunk_out"
    done_dir.mkdir(parents=True, exist_ok=True)

    all_items = collect_retail_textures(args.base_dir)
    if args.filter:
        flts = [f.lower() for f in args.filter]
        items = [it for it in all_items if any(f in it["stem"] for f in flts)]
    else:
        items = all_items
    if args.limit > 0:
        items = items[: args.limit]

    zhandles: dict[Path, zipfile.ZipFile] = {}
    def get_zip(pk: Path) -> zipfile.ZipFile:
        if pk not in zhandles:
            zhandles[pk] = zipfile.ZipFile(pk, "r")
        return zhandles[pk]

    dims_cache = args.cache_dir / "hd_orig_dims.txt"
    dims_map: dict[str, tuple[int, int]] = {}
    if dims_cache.exists():
        for line in dims_cache.read_text().splitlines():
            parts = line.rsplit(None, 2)
            if len(parts) == 3 and parts[1].isdigit() and parts[2].isdigit():
                dims_map[parts[0]] = (int(parts[1]), int(parts[2]))

    updated_dims = False
    for it in all_items:
        if it["stem"] not in dims_map:
            raw = get_zip(it["pk3"]).read(it["entry"])
            with Image.open(io.BytesIO(raw)) as im:
                dims_map[it["stem"]] = im.size
            updated_dims = True

    dims_lines = [f"{stem} {w} {h}" for stem, (w, h) in sorted(dims_map.items())]
    if updated_dims or not dims_cache.exists():
        dims_cache.write_text("\n".join(dims_lines) + "\n")

    for it in items:
        w, h = dims_map[it["stem"]]
        it["w"], it["h"] = w, h
        it["scale"] = target_scale_for(it["stem"], w, h, args.max_dim)

    pending = [it for it in items if not (done_dir / f"{it['key']}.png").exists()]
    already = len(items) - len(pending)
    print(
        f"=== OpenHazard2 Stage 1 ARMv8.2-FP16 Upscaler ({args.model} | {args.threads}t) ===\n"
        f"Targets: {len(items)} textures ({already} cached, {len(pending)} pending) | "
        f"hd_orig_dims: {len(dims_lines)} entries | Temp: {read_cpu_temp_c():.1f} C",
        flush=True,
    )

    if not args.pack_only and pending:
        t0 = time.time()
        done_now = 0
        since_ckpt = 0
        num_chunks = (len(pending) + args.chunk - 1) // args.chunk

        for ci in range(num_chunks):
            thermal_guard(args.max_temp)
            batch = pending[ci * args.chunk : (ci + 1) * args.chunk]
            if chunk_in.exists():
                shutil.rmtree(chunk_in)
            if chunk_out.exists():
                shutil.rmtree(chunk_out)
            chunk_in.mkdir(parents=True)
            chunk_out.mkdir(parents=True)

            grouped: dict[str, list[dict]] = defaultdict(list)
            alpha_orig: dict[str, Image.Image] = {}
            valid_batch = []

            for it in batch:
                raw = get_zip(it["pk3"]).read(it["entry"])
                im = Image.open(io.BytesIO(raw)).convert("RGBA")
                arr = np.asarray(im, dtype=np.uint8)
                has_a = int(arr[:, :, 3].min()) < 255
                it["has_alpha"] = has_a

                if it["scale"] == 1:
                    out_im = im if has_a else im.convert("RGB")
                    out_im.save(done_dir / f"{it['key']}.png", format="PNG", compress_level=3)
                    done_now += 1
                    continue

                if has_a:
                    alpha_orig[it["key"]] = Image.fromarray(arr[:, :, 3], mode="L")
                # Always pass pure RGB to ncnn-cpu-upscale and upscale Alpha independently
                # (EF2 DXT3 uses alpha for gloss masks & dummy-0 on opaque/additive starfields/glows,
                # so RGB must never be premultiplied or alpha-bled across alpha==0 pixels).
                in_im = Image.fromarray(arr[:, :, :3], mode="RGB")

                in_im.save(chunk_in / f"{it['key']}.png", format="PNG", compress_level=1)

                if any(it["stem"].startswith(p) for p in FOUR_X_PREFIXES):
                    prof = "ui_crisp"
                elif is_tiling_world_tex(it["stem"]) and it["w"] >= 64 and it["h"] >= 64:
                    prof = "tiling_alpha" if has_a else "tiling_opaque"
                else:
                    prof = "object_alpha" if has_a else "object_opaque"

                grouped[prof].append(it)
                valid_batch.append(it)

            tc0 = time.time()
            for prof, gitems in grouped.items():
                cmd = [
                    str(args.bin),
                    *PROFILE_FLAGS[prof],
                    str(model_param),
                    str(model_bin),
                    str(args.tile),
                    str(args.threads),
                ]
                for it in gitems:
                    cmd.append(str(chunk_in / f"{it['key']}.png"))
                    cmd.append(str(chunk_out / f"{it['key']}.png"))
                res = subprocess.run(cmd, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
                if res.returncode != 0:
                    print(f"[ERROR] Chunk {ci+1}/{num_chunks} ({prof}) rc={res.returncode}:\n{res.stdout[-1000:]}", flush=True)
                    sys.exit(res.returncode)
            tc_dt = time.time() - tc0

            ok_cnt = 0
            for it in valid_batch:
                src_png = chunk_out / f"{it['key']}.png"
                if not src_png.exists():
                    print(f"[ERROR] Missing output {src_png} for {it['stem']}", flush=True)
                    sys.exit(1)
                tw, th = it["w"] * it["scale"], it["h"] * it["scale"]
                with Image.open(src_png) as out_im:
                    rgb_im = out_im.convert("RGB")
                    final_im = rgb_im.resize((tw, th), Image.LANCZOS) if rgb_im.size != (tw, th) else rgb_im
                    if it["has_alpha"]:
                        a_up = alpha_orig[it["key"]].resize((tw, th), Image.LANCZOS)
                        final_im = final_im.convert("RGBA")
                        final_im.putalpha(a_up)
                    final_im.save(done_dir / f"{it['key']}.png", format="PNG", compress_level=3)
                src_png.unlink(missing_ok=True)
                ok_cnt += 1

            done_now += ok_cnt
            since_ckpt += ok_cnt
            elapsed = time.time() - t0
            rate = elapsed / max(1, done_now)
            rem_min = max(0, len(pending) - done_now) * rate / 60.0
            print(
                f"[{time.strftime('%H:%M:%S')}] Chunk {ci+1:03d}/{num_chunks:03d} "
                f"+{ok_cnt} in {tc_dt:.1f}s | Total: {already + done_now}/{len(items)} "
                f"| Avg: {rate:.2f}s/tex | ETA: {rem_min:.1f}m | {read_cpu_temp_c():.1f} C",
                flush=True,
            )

            if args.checkpoint > 0 and since_ckpt >= args.checkpoint:
                packed = pack_pk3(items, done_dir, dims_lines, args.out_pk3)
                print(f"[CHECKPOINT] Packed {packed} PNGs -> {args.out_pk3.name}", flush=True)
                since_ckpt = 0

    for z in zhandles.values():
        z.close()

    packed = pack_pk3(items, done_dir, dims_lines, args.out_pk3)
    mb = args.out_pk3.stat().st_size / 1048576.0
    print(f"[{time.strftime('%H:%M:%S')}] DONE! Packed {packed} HD PNGs + hd_orig_dims.txt -> {args.out_pk3} ({mb:.1f} MB)", flush=True)


if __name__ == "__main__":
    main()
