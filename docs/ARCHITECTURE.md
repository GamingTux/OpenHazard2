# Architecture

OpenHazard2 is a native desktop (Linux ARM64 / Raspberry Pi 5 & x86-64, Windows,
macOS) Vulkan port of *Star Trek: Voyager — Elite Force II*, built on a
de-MOHAAd id Tech 3 engine lineage (ProvenanceEF2 / OpenMoHAA). The engine, game
DLL, cgame, Vulkan renderer, and tiki/skeletor model layer all build from one
clean CMake tree.

## Repository layout

| Path | Contents |
|---|---|
| `CMakeLists.txt`, `CMakePresets.json`, `cmake/` | CMake build system and platform/library modules |
| `code/` | all native C/C++ source: engine modules, Vulkan renderer, game/cgame, vendored third-party headers/libs |
| `packaging/` | Linux AppImage packaging script, metadata, and launcher icon |
| `misc/` | Desktop entries, icons, and platform installer assets |
| `docs/` | project documentation (`ARCHITECTURE.md`, `BUILD.md`, `RENDERER.md`, `PROVENANCE.md`, `LAN_MULTIPLAYER.md`) |
| `tools/` | build & shader tools (`build_vk_spirv.py`, `gen_event_order.py`, `ef2/`) |
| `LICENSING.md`, `PROVENANCE.tsv`, `COPYING.txt` | licence statement, per-file provenance ledger, and GPLv2 text; `docs/EF2-SDK-licenseAgreement.txt` is shipped verbatim |

## Licensing

The tree carries three bodies of source under different terms: the id Tech 3 /
OpenMoHAA engine lineage (GPLv2 or later, `COPYING.txt`), the Elite Force II game
layer derived from the Ritual SDK (the limited-use agreement at
`docs/EF2-SDK-licenseAgreement.txt`), and material rebuilt from the retail
binaries, over which the port asserts no copyright. The GPL and the SDK terms
cannot cover one file, so no single licence covers the tree; every source file
carries the notice for its own provenance, `PROVENANCE.tsv` records it, and
`tools/license_lint.py` enforces it. See `LICENSING.md`.

## Native modules (`code/`)

| Module | Role |
|---|---|
| `qcommon/` | shared core: filesystem, cvars, commands, netcode, common frame, the console |
| `client/` | the client: connection state machine, input, sound, UI host, save manager, renderer interface |
| `server/` | the server: client slots, snapshots, game import, networking |
| `fgame/` | the game module, entities, actors, weapons, AI, script responses |
| `cgame/` | the client-game module, prediction, entities, HUD, radar, effects |
| `uilib/` | the menu library: widgets, menus, the UI import/export tables |
| `renderervulkan/` | the Vulkan renderer: instance/swapchain/frame, pipelines, descriptors, and SPIR-V shader pipeline |
| `renderercommon/` | renderer headers and image decoders shared across the renderer |
| `tiki/`, `skeletor/` | the model container/parser and the skeletal animation layer |
| `botlib/` | the bot AI library (AAS routing and navigation) |
| `script/` | the script engine and string resources |
| `corepp/` | the port's container/string/memory layer |
| `sdl/`, `sys/` | platform glue: window/event/context and OS services |
| `gamespy/`, `null/`, `web/`, `tools/` | vendored service glue, null stubs, the updater, build tools |
| `thirdparty/` | zlib, jpeg, libmad, OpenAL Soft headers, SDL2 headers, Vulkan headers |

## Module boundaries

`game.so` and `cgame.so` are dlopened at run time and talk to the engine through
`game_import_t` / `cgi` function tables, exactly as retail does. `uilib` is
compiled into the same executable as the client and reaches the engine through
`uiimport_t` and `uiexport_t`. The Vulkan renderer is a separate shared library
(`renderer_vulkan.so` / `.dll` / `.dylib`) behind `refexport_t`, selected by
`cl_renderer` (default `"vulkan"`).

## Identity

`VERSION` at the repository root is the single version source: `q_version.h`
derives `PRODUCT_VERSION` and `PRODUCT_VERSION_FULL` from it, the console banner
prints the latter, `common.c` registers `shortversion` as a `CVAR_ROM` cvar from
the former, and the main menu carries the same number in its lower-left corner.

## Two invariants

**The shipped data is never edited.** Every menu change this port makes is an
in-memory fixup applied at menu-open time in `uilib/uimenu.cpp`; the shipped
`.urc` files and every retail pak stay byte-identical. A change that cannot be
expressed as a fixup at open time is not made.

**A script-event getter writes the return slot.** The script VM reads a getter's
result from one return slot. `Event::Add*` appends an argument and never writes
that slot, so a getter that calls `AddFloat` leaves the script reading whatever
was in the slot before -- a script counter fed by such a getter never moves.
Every script-event getter uses `Event::Return*` (`ReturnFloat`,
`ReturnInteger`, `ReturnString`); `Add*` is for arguments only.

## Renderer

OpenHazard2 ships a single pure-Vulkan renderer (`renderer_vulkan`), loaded
dynamically at runtime via `dlopen` (`libvulkan.so.1` on Linux, `vulkan-1.dll`
on Windows, MoltenVK on macOS). Everything above the renderer and OS platform
layer stays aligned with the Elite Force II SDK and retail behaviour.
