# Build

OpenHazard2 builds natively for desktop platforms (Linux ARM64 / Raspberry Pi 5 & x86-64,
Windows, and macOS) using CMake, Ninja, SDL2, OpenAL, and Vulkan.

## Linux (ARM64 / x86-64)

```sh
cmake --preset linux-vulkan
ninja -C build -j"$(nproc)"
```

Binaries under `build/Release/`:

| file | what it is |
|---|---|
| `openhazard2` | the client engine (client + server + uilib + botlib + tiki/skeletor) |
| `openhazard2ded` | the dedicated server |
| `game.so` | the game module, dlopened at run time |
| `cgame.so` | the client-game module, dlopened at run time |
| `renderer_vulkan.so` | the Vulkan backend, `cl_renderer`'s default |

## Vulkan shaders

`tools/build_vk_spirv.py` compiles the GLSL sources in `code/renderervulkan/shaders/`
into embedded SPIR-V headers (`code/renderervulkan/vk_shaders_embedded3d.h` and
`vk_shaders_embedded.h`). Every build runs `python3 tools/build_vk_spirv.py --check`
to verify the embedded SPIR-V matches the shader sources.

## Generated sources

`code/fgame/eventorder.cpp` holds retail EF2's script event registry order, the
numbering every save carries inside its archived functions. `tools/gen_event_order.py`
emits it; the game checks the live registry against it at every start
(`Event::VerifyRegistryOrder`) and refuses to run a build whose events drift out
of retail's order.

## Run-time layout (Linux)

- Retail game data: `~/.local/share/openhazard2/base/` (or `+set fs_basepath /path/to/ef2`)
- Configs: `~/.config/openhazard2/base/config.cfg`
- Saves, screenshots, logs: `~/.local/share/openhazard2/base/`
- State: `~/.local/state/openhazard2/base/`
- Launcher: `./openhazard2.sh`
