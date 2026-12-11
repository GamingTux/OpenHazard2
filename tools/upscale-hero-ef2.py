#!/usr/bin/env python3
"""
OpenHazard2 — Stage 2 Extended Hero Upgrade (remacri-4x ARMv8.2-FP16 NEON)
Upgrades the ~1,530 most visible Star Trek: Elite Force II hero textures using
the heavy RRDB model remacri-4x and merges them non-destructively over the
base upscayl-lite-4x cache (~/.cache/openhazard2-upscale/done/) into
~/.local/share/openhazard2/base/zzz_openhazard2_hd_all.pk3:

  Extended Hero (~1,530 textures):
    - models/weapons/                     (242) First-person weapons & items
    - models/char/ (main crew & factions) (320) Munro, Picard, Tuvok, Telsia, Kleeya, Borg...
    - textures/lcars/                     (162) Bridge & console LCARS displays
    - textures/enterprise/, starfleet/    (393) USS Enterprise-E interiors & corridors
    - textures/borg/                      (108) Borg Sphere opening mission
    - textures/romulan_installation/      (155) Romulan base
    - sysimg/hud/, sysimg/menu/           (150) HUD, crosshairs & menus

Always upscales pure RGB without --alpha-bleed and scales Alpha independently
via Lanczos (preserving EF2 DXT3 opaque/additive/gloss-masked textures).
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
DEFAULT_BASE_CACHE = Path.home() / ".cache/openhazard2-upscale"
DEFAULT_HERO_CACHE = Path.home() / ".cache/openhazard2-hero-remacri"
DEFAULT_CPU_BIN = Path("/home/playx/Downloads/openMOHAA/build-upscale/build-ncnn-arm82/ncnn-cpu-upscale")
DEFAULT_MODELS = Path("/home/playx/Downloads/openMOHAA/build-upscale/models")

FOUR_X_PREFIXES = ("sysimg/", "loc/", "textures/lcars/")
NO_WRAP_PREFIXES = (
    "sysimg/", "loc/", "mapshots/", "maps/", "models/",
    "textures/lcars/", "textures/shaderfx/", "textures/sprites/",
    "textures/hud/", "textures/common/", "textures/sky",
)
HERO_CHAR_TOKENS = (
    "munro", "telsia", "chelot", "jurot", "picard", "tuvok",
    "kleeya", "korban", "chang", "sydney", "hazard", "borg",
    "starfleet", "romulan",
)

PROFILE_FLAGS = {
    "tiling_opaque": ["--fp16", "--wrap", "16", "--clarity", "0.08"],
    "tiling_alpha":  ["--fp16", "--wrap", "16"],
    "object_opaque": ["--fp16", "--clarity", "0.06"],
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


def is_hero_stem(stem: str, tier: str) -> bool:
    if stem.startswith("models/weapons/"):
        return True
    if stem.startswith("models/char/") and any(k in stem for k in HERO_CHAR_TOKENS):
        return True
    if stem.startswith("textures/lcars/"):
        return True
    if tier == "minimal":
        return False
    if stem.startswith(("textures/enterprise/", "textures/starfleet/", "textures/borg/")):
        return True
    if tier == "core":
        return False
    if stem.startswith(("textures/romulan_installation/", "sysimg/hud/", "sysimg/menu/")):
        return True
    return False


def target_scale_for(rel_lower: str, w: int, h: int, max_dim: int) -> int:
    want = 4 if any(rel_lower.startswith(p) for p in FOUR_X_PREFIXES) else 2
    if max(w, h) * want > max_dim:
        if max(w, h) * 2 <= max_dim:
            return 2
        return 1
    return want


def collect_retail_textures(base_dir: Path) -> list[dict]:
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


def pack_merged_pk3(all_items: list[dict], hero_done: Path, base_done: Path, dims_lines: list[str], out_pk3: Path) -> tuple[int, int]:
    """Pack all 5,859 textures: hero remacri-4x PNGs override base upscayl-lite-4x PNGs."""
    tmp_pk3 = out_pk3.with_suffix(".pk3.tmp")
    out_pk3.parent.mkdir(parents=True, exist_ok=True)
    hero_cnt = base_cnt = 0
    with zipfile.ZipFile(tmp_pk3, "w", compression=zipfile.ZIP_STORED) as zout:
        for it in all_items:
            hp = hero_done / f"{it['key']}.png"
            bp = base_done / f"{it['key']}.png"
            if hp.exists():
                zout.write(hp, it["out_name"])
                hero_cnt += 1
            elif bp.exists():
                zout.write(bp, it["out_name"])
                base_cnt += 1
        if dims_lines:
            zout.writestr("hd_orig_dims.txt", ("\n".join(dims_lines) + "\n").encode("utf-8"))
    os.replace(tmp_pk3, out_pk3)
    return hero_cnt, base_cnt


def main():
    ap = argparse.ArgumentParser(description="OpenHazard2 Stage 2 Extended Hero Upgrade (remacri-4x)")
    ap.add_argument("--base-dir", type=Path, default=DEFAULT_BASE_DIR)
    ap.add_argument("--out-pk3", type=Path, default=DEFAULT_BASE_CACHE / "zzz_openhazard2_hd_all.pk3")
    ap.add_argument("--base-cache", type=Path, default=DEFAULT_BASE_CACHE)
    ap.add_argument("--hero-cache", type=Path, default=DEFAULT_HERO_CACHE)
    ap.add_argument("--bin", type=Path, default=DEFAULT_CPU_BIN)
    ap.add_argument("--models", type=Path, default=DEFAULT_MODELS)
    ap.add_argument("--model", default="remacri-4x")
    ap.add_argument("--tier", choices=("minimal", "core", "extended"), default="extended")
    ap.add_argument("--tile-unwrapped", type=int, default=128)
    ap.add_argument("--tile-wrapped", type=int, default=160)
    ap.add_argument("--threads", type=int, default=max(1, os.cpu_count() or 4))
    ap.add_argument("--max-dim", type=int, default=2048)
    ap.add_argument("--chunk", type=int, default=8)
    ap.add_argument("--checkpoint", type=int, default=100)
    ap.add_argument("--max-temp", type=float, default=78.0)
    ap.add_argument("--fp32", action="store_true", help="Force FP32 instead of ARMv8.2 FP16")
    ap.add_argument("--limit", type=int, default=0)
    args = ap.parse_args()

    model_param = args.models / f"{args.model}.param"
    model_bin = args.models / f"{args.model}.bin"
    if not args.bin.exists():
        sys.exit(f"Missing upscaler binary: {args.bin}")
    if not model_param.exists() or not model_bin.exists():
        sys.exit(f"Missing model: {model_param} / {model_bin}")

    hero_done = args.hero_cache / "done"
    base_done = args.base_cache / "done"
    chunk_in = args.hero_cache / "chunk_in"
    chunk_out = args.hero_cache / "chunk_out"
    hero_done.mkdir(parents=True, exist_ok=True)

    all_items = collect_retail_textures(args.base_dir)

    zhandles: dict[Path, zipfile.ZipFile] = {}
    def get_zip(pk: Path) -> zipfile.ZipFile:
        if pk not in zhandles:
            zhandles[pk] = zipfile.ZipFile(pk, "r")
        return zhandles[pk]

    dims_cache = args.base_cache / "hd_orig_dims.txt"
    dims_map: dict[str, tuple[int, int]] = {}
    if dims_cache.exists():
        for line in dims_cache.read_text().splitlines():
            parts = line.rsplit(None, 2)
            if len(parts) == 3 and parts[1].isdigit() and parts[2].isdigit():
                dims_map[parts[0]] = (int(parts[1]), int(parts[2]))

    for it in all_items:
        if it["stem"] not in dims_map:
            raw = get_zip(it["pk3"]).read(it["entry"])
            with Image.open(io.BytesIO(raw)) as im:
                dims_map[it["stem"]] = im.size
        w, h = dims_map[it["stem"]]
        it["w"], it["h"] = w, h
        it["scale"] = target_scale_for(it["stem"], w, h, args.max_dim)

    dims_lines = [f"{stem} {w} {h}" for stem, (w, h) in sorted(dims_map.items())]

    hero_items = [it for it in all_items if is_hero_stem(it["stem"], args.tier)]
    if args.limit > 0:
        hero_items = hero_items[: args.limit]

    pending = [it for it in hero_items if not (hero_done / f"{it['key']}.png").exists()]
    already = len(hero_items) - len(pending)
    prec_flag = "--fp32" if args.fp32 else "--fp16"

    print(
        f"=== OpenHazard2 Stage 2 Hero Upgrade ({args.tier} | {args.model} | {prec_flag} | {args.threads}t) ===\n"
        f"Hero targets: {len(hero_items)} ({already} cached, {len(pending)} pending) | "
        f"Total merged pack: {len(all_items)} | Temp: {read_cpu_temp_c():.1f} C",
        flush=True,
    )

    if pending:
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
                    out_im.save(hero_done / f"{it['key']}.png", format="PNG", compress_level=3)
                    done_now += 1
                    continue

                if has_a:
                    alpha_orig[it["key"]] = Image.fromarray(arr[:, :, 3], mode="L")
                # Pure RGB input — never alpha-bleed EF2 DXT3 opaque/additive/gloss masks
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
                flags = [prec_flag if f == "--fp16" else f for f in PROFILE_FLAGS[prof]]
                tile_sz = args.tile_wrapped if prof.startswith("tiling_") else args.tile_unwrapped
                cmd = [
                    str(args.bin),
                    *flags,
                    str(model_param),
                    str(model_bin),
                    str(tile_sz),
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
                    final_im.save(hero_done / f"{it['key']}.png", format="PNG", compress_level=6)
                src_png.unlink(missing_ok=True)
                ok_cnt += 1

            done_now += ok_cnt
            since_ckpt += ok_cnt
            elapsed = time.time() - t0
            rate = elapsed / max(1, done_now)
            rem_min = max(0, len(pending) - done_now) * rate / 60.0
            print(
                f"[{time.strftime('%H:%M:%S')}] Hero {ci+1:03d}/{num_chunks:03d} "
                f"+{ok_cnt} in {tc_dt:.1f}s | Done: {already + done_now}/{len(hero_items)} "
                f"| Avg: {rate:.1f}s/tex | ETA: {rem_min:.1f}m | {read_cpu_temp_c():.1f} C",
                flush=True,
            )

            if args.checkpoint > 0 and since_ckpt >= args.checkpoint:
                hc, bc = pack_merged_pk3(all_items, hero_done, base_done, dims_lines, args.out_pk3)
                print(f"[CHECKPOINT] Merged {hc} hero + {bc} base = {hc + bc} PNGs -> {args.out_pk3.name}", flush=True)
                since_ckpt = 0

    for z in zhandles.values():
        z.close()

    hc, bc = pack_merged_pk3(all_items, hero_done, base_done, dims_lines, args.out_pk3)
    mb = args.out_pk3.stat().st_size / 1048576.0
    print(
        f"[{time.strftime('%H:%M:%S')}] DONE! Merged {hc} remacri-4x hero + {bc} base PNGs -> {args.out_pk3} ({mb:.1f} MB)",
        flush=True,
    )


if __name__ == "__main__":
    main()
