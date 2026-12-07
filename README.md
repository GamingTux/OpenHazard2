# OpenHazard2 — *Star Trek: Elite Force II* (Linux / Pi 5 / Windows / macOS Vulkan)

[![Project Showcase](https://img.shields.io/badge/GitHub%20Pages-OpenHazard2%20Showcase-ff9f1c?style=flat-square)](https://gamingtux.github.io/OpenHazard2/)
[![Build Portable Releases](https://github.com/GamingTux/OpenHazard2/actions/workflows/build.yml/badge.svg)](https://github.com/GamingTux/OpenHazard2/actions/workflows/build.yml)

A native 64-bit PC (Linux ARM64 / Raspberry Pi 5 & x86-64, Windows, macOS) Vulkan port and enhancement of *Star Trek: Elite Force II* (Ritual Entertainment, 2003), built on top of [ProvenanceEF2](https://github.com/imjustadudegamer/Provenance-Elite-Force-II-decomp-Android-linux) and the [OpenMoHAA](https://github.com/openmoh/openmohaa) ÜberTools engine tree.

The game runs on your own retail installation — **no game data is included**, and `gamex86.dll` is used only as a proof-of-ownership check (it is never executed).

![OpenHazard2 gameplay screenshot](docs/img/lan-multiplayer.png)

## Features

- **Pure Vulkan renderer (`renderer_vulkan`)** — zero OpenGL / GLES dependency, runtime `dlopen` Vulkan loading, 682 embedded SPIR-V shader modules.
- **Zero-FBO Direct-FX & instant `F8` toggle** — on-chip **4× MSAA** + Alpha-to-Coverage, **8× anisotropic filtering**, **Mailbox VSync**, Blinn-Phong specular & Fresnel rim, fake-bloom halos, beam glow, volumetric light-shafts with drifting motes, contact shadows, atmospheric haze, and filmic S-curve tonemapping (live `F8` Classic ↔ Enhanced switch).
- **Hardware-ASTC 4×4 / 6×6, HD-PNG & real `_nh` Normal Maps** — native KTX1 Hardware-ASTC upload (zero CPU transcoding on Raspberry Pi 5 VideoCore VII / Apple Silicon / ARM), HD-PNG fallback for desktop Vulkan GPUs, tangent-space `_nh` normal + crevice micro-AO maps specialized per-draw (`k_DirectFx == 3` for full 4-thread QPU occupancy, **~60 FPS @ 1080p 4× MSAA on Raspberry Pi 5**), and `hd_orig_dims.txt` logical UI/HUD/sprite sizing.
- **Multicore & SIMD tuned** — auto-tuned `vkjob` worker pool (`coreCount - 2` on 4-core Pi 5), ARM64 NEON / x86 SSE2 SIMD hot paths, and TBDR clear elision.
- **OpenAL EFX 3D Environmental Reverb** — 26 authentic EAX presets via OpenAL Soft.
- **Live Internet & LAN Multiplayer** — preconfigured with live community EF2 master servers (`master.hazardmodding.com` + `ef2master.sfu-server.de` on native ports `29250`/`29253`), zero-config LAN discovery ([docs/LAN_MULTIPLAYER.md](docs/LAN_MULTIPLAYER.md)), and dedicated server (`openhazard2ded`).
- **Widescreen & Gamepad** — Hor+ widescreen 3D view, circular crosshair, 16:9 HUD & 2D menus, and full SDL GameController support alongside mouse & keyboard.
- **6-Platform CI Builds** — automated portable builds for Linux (`x86_64`, `arm64`), macOS (`arm64`, `x86_64` with bundled SDL2/MoltenVK/OpenAL), and Windows (`x86_64`, `arm64`).

## Requirements

- Linux (ARM64 / Raspberry Pi 5 or x86-64), macOS, or Windows with a Vulkan driver.
- Your own retail *Elite Force II* data (`base/*.pk3` and `gamex86.dll`, e.g. from [GOG](https://www.gog.com/en/game/star_trek_elite_force_ii)).

## Install & Run

### Linux / Raspberry Pi 5 (Native Build)

Copy your retail `base/` directory into `~/.local/share/openhazard2/`, build, and run:

```sh
# Raspberry Pi 5 (Cortex-A76 optimized):
cmake --preset linux-pi5-vulkan
# Or generic Linux (ARM64 / x86-64):
cmake --preset linux-vulkan

ninja -C build -j"$(nproc)"
./openhazard2.sh
```

Or point the engine directly at your retail installation:

```sh
./build/Release/openhazard2 +set fs_basepath /path/to/elite-force-ii
```

Configs and saves live in standard XDG paths (`~/.config/openhazard2`, `~/.local/share/openhazard2`, `~/.local/state/openhazard2`).

### Self-Hosted HD Texture, Hardware-ASTC & Normal-Map Pipeline

Generate non-destructive HD override `.pk3` packs locally from your own retail `base/*.pk3` files:

```sh
./tools/run-upscale-ef2.sh
```

This resumable 3-stage pipeline creates:
- `zzz_openhazard2_hd_all.pk3` — 2×/4× upscaled lossless HD PNGs + `hd_orig_dims.txt` (desktop GPUs)
- `zzz_openhazard2_hd_all_astc.pk3` — native KTX1 Hardware-ASTC 4×4 (UI/LCARS/alpha) & 6×6 (world/models) with mipmaps & `bloomRGB` (Pi 5 / ARM / Apple Silicon)
- `zzz_openhazard2_hd_all_normals.pk3` — material-aware `_nh.ktx` tangent-space normal + crevice micro-AO maps (≤512 px, ASTC 4×4)

### Useful Graphics Cvars & Hotkeys

| Setting / Key | Default | Description |
|---|---|---|
| `F8` / `r_directFx` | `1` | Live Classic ↔ Direct-FX + Normal-Map toggle |
| `r_normalMaps` | `1` | Live toggle for real `_nh` tangent-space normal + AO maps |
| `r_hdTextures` | `1` | Enable KTX1 ASTC / HD-PNG texture overrides (`vid_restart`) |
| `r_ext_multisample` | `4` | On-chip TBDR MSAA (`0` = Off, `4` = 4× MSAA) |
| `r_ext_max_anisotropy` | `8` | Anisotropic texture filtering (`1`–`16`) |
| `r_swapInterval` | `1` | Present mode (`0` = Off, `1` = Mailbox VSync, `2` = FIFO) |

## Controls

Gamepad (EF1-style layout, remappable in the in-game menu):

| Input | Action |
|---|---|
| Left stick | Move (click: walk) |
| Right stick | Look (click: aim) |
| Right trigger / Left trigger | Fire / Alt-fire |
| Right / Left shoulder | Next / Previous inventory item |
| A / B / X / Y | Jump / Crouch / Use / Night vision |
| D-pad up / down / left-right | Reload / Context action / Lean |
| Back / Start | Objectives / Menu |

Keyboard and mouse keep the retail layout (WASD, mouse to aim and fire, wheel for inventory, `F6`/`F9` quick-save/load, `F8` Classic/Enhanced toggle, `n` night vision, `1`–`6` weapon select).

## Known Issues

- **Stencil shadows** — `cg_shadows 2` is unsupported on this renderer; character shadows use the simple set (`cg_shadows 1`, default) plus Direct-FX contact shadows.
- **Cross-port saves** — saves written in OpenHazard2 are not guaranteed to load cleanly back in the 2003 retail x86 binary.

## Build Details

Prerequisites: CMake 3.25+, Ninja, SDL2 development headers (`libsdl2-dev`), and OpenAL Soft (`libopenal1`). Vulkan is loaded dynamically at runtime via `dlopen`.

Build outputs land in `build/Release/`:
- `openhazard2` (client) & `openhazard2ded` (dedicated server)
- `renderer_vulkan.so` (pure Vulkan renderer)
- `game.so`, `cgame.so` (game modules)

Embedded SPIR-V shaders are validated automatically during builds:

```sh
python3 tools/build_vk_spirv.py --check
```

## Licence

Mixed-licence work. The engine lineage is **GPL-2.0-or-later** (id Tech 3 via ioquake3 and OpenMoHAA — keep notices intact and ship source). The Elite Force II game layer is **not GPL**: the 2003 SDK portions carry Ritual Entertainment's limited-use licence ([docs/EF2-SDK-licenseAgreement.txt](docs/EF2-SDK-licenseAgreement.txt)), and reconstructed client/UI code remains the property of its respective holders. **No game assets** are distributed here; you must own the game ([GOG](https://www.gog.com/en/game/star_trek_elite_force_ii)). Unofficial fan project, not affiliated with or endorsed by Ritual, Activision, id Software, or Paramount/CBS. See [LICENSING.md](LICENSING.md), [CREDITS.md](CREDITS.md), and [THIRDPARTY.md](THIRDPARTY.md).
