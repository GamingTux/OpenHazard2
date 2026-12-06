# OpenHazard2 — *Star Trek: Elite Force II* (Linux / Pi 5 / Windows / macOS Vulkan)

A native PC (Linux ARM64 / Raspberry Pi 5 & x86-64, Windows, macOS) Vulkan port
and enhancement of *Star Trek: Voyager — Elite Force II* (Ritual Entertainment,
2003), built on top of
[ProvenanceEF2](https://github.com/imjustadudegamer/Provenance-Elite-Force-II-decomp-Android-linux)
and the [OpenMoHAA](https://github.com/openmoh/openmohaa) ÜberTools engine tree.
The game runs on your own retail installation — **no game data is included**, and
the DLL that ships with the game is used only as a proof-of-ownership check. It
is never executed.

![OpenHazard2 gameplay screenshot](docs/img/lan-multiplayer.png)

## Features

- Pure Vulkan renderer (`renderer_vulkan`) — zero OpenGL / GLES dependency.
- Full gamepad support (SDL GameController) alongside classic keyboard and mouse.
- Local-network multiplayer: host a match on one PC and join from another on the
  same network, with no master server, no port forward and no account. See
  [docs/LAN_MULTIPLAYER.md](docs/LAN_MULTIPLAYER.md).
- Widescreen support for the 3D view, the HUD and the 2D menus.
- Clean CMake + Ninja desktop build for Linux (ARM64 / Raspberry Pi 5 & x86-64),
  Windows, and macOS.

## Requirements

- Linux (ARM64 / Raspberry Pi 5 or x86-64), Windows, or macOS with a Vulkan driver.
- Your own retail *Elite Force II* data (`base/*.pk3` and `gamex86.dll`, e.g. from GOG).

## Install & Run

### Linux (Native Build)

Drop the retail `base/` directory into `~/.local/share/openhazard2/`, build, and run:

```sh
cmake --preset linux-vulkan
ninja -C build -j"$(nproc)"
./openhazard2.sh
```

Or point the engine directly at your retail installation:

```sh
./build/Release/openhazard2 +set fs_basepath /path/to/elite-force-ii
```

### Linux AppImage

```sh
packaging/package_appimage.sh
./packaging/appimage/dist/OpenHazard2-<version>-x86_64.AppImage +set fs_basepath /path/to/elite-force-ii
```

Configs and saves live in the standard XDG paths (`~/.config/openhazard2`, `~/.local/share/openhazard2`, `~/.local/state/openhazard2`).

## Controls

Gamepad (EF1-style layout, remappable in the in-game menu):

| Input | Action |
|---|---|
| Left stick | Move (click: walk) |
| Right stick | Look (click: aim) |
| Right trigger | Fire |
| Left trigger | Alt-fire |
| Right shoulder | Next inventory item |
| Left shoulder | Previous inventory item |
| A | Jump |
| B | Crouch |
| X | Use |
| Y | Night vision |
| D-pad up | Reload |
| D-pad down | Context action (`+button3`) |
| D-pad left/right | Lean |
| Back | Objectives |
| Start | Menu |

Keyboard and mouse keep the retail layout (WASD, mouse to aim and fire, wheel for
inventory, `F6`/`F9` quick-save/load, `n` night vision, `1`–`6` weapon select).

## Known issues

- **No stencil shadows** — `cg_shadows 2` draws nothing on this renderer, so the
  character shadows use the simple set (`cg_shadows 1`, the default).
- **Saves are one way in practice** — a save written here can load oddly or
  crash in retail, so back your saves up and finish a run in this port.
- **Multiplayer is local-network only** — the retail internet server list needs a
  master server this port does not configure, so hosting and joining are for one
  network.

## Build

Everything needed to build is in this repository; no game data is required to
build, only to run.

Prerequisites: CMake 3.25+, Ninja, SDL2 development headers (`libsdl2-dev`), and
OpenAL (`libopenal1` / OpenAL Soft at runtime). Vulkan is loaded dynamically via
`dlopen` at runtime.

```sh
cmake --preset linux-vulkan
ninja -C build -j"$(nproc)"
```

Build outputs land in `build/Release/`:
- `openhazard2` (client)
- `openhazard2ded` (dedicated server)
- `renderer_vulkan.so` (Vulkan renderer)
- `game.so`, `cgame.so` (game modules)

### Vulkan Shaders

Embedded SPIR-V shaders are checked automatically during builds via:

```sh
python3 tools/build_vk_spirv.py --check
```

## Licence

Mixed-licence work. The engine lineage is **GPL-2.0-or-later** (id Tech 3 via
ioquake3 and OpenMoHAA — keep the notices intact and ship the source). The Elite
Force II game layer is **not GPL**: the 2003 SDK portions carry Ritual's own
limited-use licence (`docs/EF2-SDK-licenseAgreement.txt`), and the reconstructed
client/UI code asserts no copyright and grants no rights — it remains the property
of its respective holders. **No game assets** are distributed here; you must own
the game ([GOG](https://www.gog.com/en/game/star_trek_elite_force_ii)). Unofficial
fan project, not affiliated with or endorsed by Ritual, Activision, id Software or
Paramount/CBS. See [LICENSING.md](LICENSING.md),
[CREDITS.md](CREDITS.md) and [THIRDPARTY.md](THIRDPARTY.md).

Parts of this port were built with the help of AI tools (model/texture formats,
the bot and NPC AI system, special effects, and engine/client reconstruction).
