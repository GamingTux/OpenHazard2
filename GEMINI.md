# OpenHazard2 — Project Guide & Agent Rules

**OpenHazard2** is the Linux (ARM64 / Raspberry Pi 5 & x86_64) and modern desktop Vulkan port & enhancement of ***Star Trek: Elite Force II*** (2003, Ritual Entertainment), built on top of the **Provenance EF2** / **OpenMoHAA** ÜberTools engine tree.

## 1. Environment & Paths

- **Repository root:** `/home/playx/Downloads/OpenHazard2`
  - Remote `upstream`: `https://github.com/imjustadudegamer/Provenance-Elite-Force-II-decomp-Android-linux.git` (`master` tracks `upstream/master`)
  - Active development branch: `main` (ready to be pushed to `GamingTux/OpenHazard2` as `origin` when requested)
- **Retail GOG game data (NEVER commit into Git!):** `~/.local/share/openhazard2/` (`base/*.pk3`, 84 BSP maps)
- **Host target:** Raspberry Pi 5 (ARM64 / VideoCore VII Vulkan, Wayland, Debian/RPiOS, GCC 14.2, CMake 3.31+, Ninja)
- **Launcher:** `./openhazard2.sh` (runs `openhazard2` with `+set fs_basepath "${OPENHAZARD2_DATA:-$HOME/.local/share/openhazard2}"`)

## 2. Build & Verification Commands

All native engine, Vulkan renderer, and game targets live directly at the repository root (`CMakeLists.txt`, `cmake/`, `code/`):

```bash
# Clean configure + build (Linux ARM64/x86_64, Windows, macOS — Vulkan-only)
cmake --preset linux-vulkan
ninja -C build -j4
```

Outputs land in `build/Release/`:
- `openhazard2` (client), `openhazard2ded` (dedicated server)
- `renderer_vulkan.so` (pure Vulkan backend, `dlopen("libvulkan.so.1")`, zero link-time Vulkan dep)
- `game.so`, `cgame.so` (native shared modules)

### Vulkan Shader Rule
Vulkan GLSL shaders compile offline to embedded SPIR-V headers (`code/renderervulkan/vk_shaders_embedded3d.h`). Whenever editing shaders in `code/renderervulkan/shaders/`, regenerate SPIR-V and verify:
```bash
python3 tools/build_vk_spirv.py --check
```

### Quick Smoke Test (Pi 5 Wayland)
```bash
./openhazard2.sh +set r_fullscreen 0 +set r_mode -1 +set r_customwidth 1280 +set r_customheight 720 +set cg_drawFPS 1 +map m1l1a-borg_sphere
```

## 3. Licensing & Git Hygiene (Strict)

- See `LICENSING.md`: engine code is **GPL-2.0-or-later** (id Tech 3 / OpenMoHAA); the EF2 game layer is governed by **Ritual Entertainment's 2003 SDK license** (`docs/EF2-SDK-licenseAgreement.txt`).
- **NEVER commit retail assets** (`*.pk3`, `*.dll`, `*.exe`, `*.sav`, `*.tga` screenshots, `logs/`, `build/`).
- Preserve all upstream comments, parity invariants (`EF2_MULTITHREAD` never threads `fgame`/`cgame`/script VM), and clean separation from `upstream/master` so future upstream syncs remain easy.

## 4. Reference Sibling Projects (Local Read-Only Porting Sources)

Two completed sister projects by the same author (`GamingTux`) live alongside this workspace and provide battle-tested reference implementations:

1. **`/home/playx/Downloads/openMOHAA`** (*Medal of Honor: Allied Assault* — same ÜberTools/OpenMoHAA codebase: `fgame`, `tiki`, `skeletor`, `uilib`, `tr_image.c`!):
   - `80df0ca7` — Preserve logical UI/sprite texture dimensions for HD texture packs + savegame thumbnail fixes
   - `9db51d03` — Hardware ASTC texture loading for Raspberry Pi 5 / VideoCore VII VRAM efficiency
   - `2d0f9985` — OpenAL EFX environmental reverb + ARM64 SIMD / TBDR optimizations
   - `44ca3eb7` — Normal maps, godrays/post-FX, and instant `F8` classic/enhanced toggle
   - `ffcd4393` & `bf62016e` — Per-binary compiler flags & 6-platform GitHub Actions CI + portable releases

2. **`/home/playx/Downloads/elite force`** (**OpenHazard** — *Star Trek: Voyager – Elite Force* `v1.1.1`):
   - Pi 5 VideoCore VII Direct-FX Vulkan architecture (zero-extra-pass lighting/spec/normal/tonemap, MSAA)
   - Bilingual in-game setup menu conventions & clean classic/enhanced toggle
   - AI HD texture upscaler pipeline (`tools/upscale-ultra.py` with `4xNomos8kHAT-L_otf` / `4xNomos8kDAT` + LCARS hero rules)
   - Portable Linux ARM64/x86_64/Windows/macOS release packaging & GitHub Pages showcase (`docs/index.html`)

## 5. Roadmap (OpenHazard2)

1. **Phase 1 — Linux & Pi 5 Foundation:** Native Vulkan presets, clean branding (`OpenHazard2`), Wayland/X11 & gamepad/mouse polish, stability fixes (e.g., `UI_CenterPrint_f` NULL guard), Pi 5 1080p performance baseline.
2. **Phase 2 — Vulkan Graphics & Pi 5 VideoCore VII Tuning:** TBDR-friendly render passes, Direct-FX enhancements (normal/specular/bloom/tonemap), `F8` instant classic/enhanced toggle, widescreen HUD/FOV polish.
3. **Phase 3 — HD Textures & ASTC Pipeline:** Port OpenMoHAA logical UI/sprite dimension fix (`80df0ca7`), hardware ASTC support (`9db51d03`), and EF2-tuned texture upscaling tools.
4. **Phase 4 — Audio & Quality-of-Life:** OpenAL EFX reverb (`2d0f9985`), save/load UX, dedicated setup menu for OpenHazard2 graphics/audio/widescreen options.
5. **Phase 5 — Multi-Platform CI & Releases:** GitHub repo `GamingTux/OpenHazard2`, 6-platform GitHub Actions builds (Linux x86_64/ARM64, Windows, macOS), portable archives, README & showcase page.

## 6. Communication Preferences

- Reply in **German**, concise and structured in GitHub-flavored Markdown.
- Always link files and symbols with clickable `file://` URLs.
- Always verify changes by building and smoke-testing natively on the Raspberry Pi 5 when possible.
