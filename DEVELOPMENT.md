# Development

ViseTweaks is a standalone Windows C++20 VISE plugin. The project uses MSVC, Ninja, CMake 3.24+, and the VISE SDK headers; it does not build VISE itself.

The `main` branch currently requires [SuperEpicFuntime's VISE branch, `fix/native-pause-menu-and-save`](https://github.com/superepicfuntime/VISE/tree/fix/native-pause-menu-and-save) for the supported setup. It provides native pause-row compatibility and ordering plus the optional direct pause-save bridge. If that export is unavailable, ViseTweaks uses the controller-B fallback. Stock VISE has not been verified for this branch.

## Build and release

```powershell
cmake -S . -B build -G Ninja "-DVISE_SDK_INCLUDE_DIR=<path to VISE sdk\include>"
cmake --build build
ctest --test-dir build --output-on-failure
```

The `project(ViseTweaks VERSION ...)` in `CMakeLists.txt` is the version and plugin-name source. `VISE_TWEAKS_AUTHOR` supplies the case-sensitive author (`SuperEpicFuntime`). These values are passed to VISE's `vise_plugin_info_v1`; the plugin reports ABI 1.5. Update `CHANGELOG.md` when changing the version. Each build writes:

- `build/dist/ViseTweaks.asi` and `ViseTweaks.ini`: convenient unversioned development output.
- `build/dist/ViseTweaks-<version>/`: plugin and INI only. The MIT notice is embedded in the plugin binary; documentation and the license file remain in the repository.
- `build/dist/ViseTweaks-<version>.zip`: release archive containing that folder.

The plugin filename stays `ViseTweaks.asi` inside the release folder so the INI remains `ViseTweaks.ini`. Building does not install anything in the game. The automated suite uses a fake VISE host and temporary save directories; it does not replace in-game verification.

## Modules

| Files | Responsibility |
| --- | --- |
| `src/plugin.cpp`, `src/shared.*` | Plugin lifecycle, VISE callbacks, logging, shared clocks and Windows module helpers. |
| `src/config.*`, `src/config_path.cpp` | INI parsing, defaults, generation and module-relative path discovery. |
| `src/pause_menu.*` | Registers enabled native rows and retries registration when the menu is not ready. |
| `src/save_and_quit.*`, `src/save_progress.*`, `src/save_natives.*` | Save selection, verification state, and VISE script-native requests and status. |
| `src/save_files.*` | Read-only discovery and snapshots of runner story-save files. |
| `src/pause_save_bridge.*` | Optional guarded bridge to a matching VISE core; older cores use the controller-B fallback. |
| `src/game_quit.*`, `src/status_notice.*` | Window close request, HUD-driven exit watchdog, and status drawing. |
| `src/input_module.*`, `src/runner_gamepad.*`, `src/input_blocking.hpp` | Runner gamepad/keyboard input, synthetic fallback buttons, and held-input filtering. |
| `src/controller_state.*`, `src/controller_cursor.*`, `src/game_window.*`, `src/title_screen.hpp` | Controller input detection, cursor hook, window discovery, and title-screen timing. |

## Safety and compatibility

- VISE script natives are called from script ticks, not HUD or pause-selection callbacks. The optional matching-core save bridge is separate and fails closed when unavailable.
- Save and Quit requires both a game-side save signal (busy state or a submission counter change) and an observable stable change to the runner's story-save files. Neither alone is sufficient.
- The gamepad hook is specific to `vodka.exe`. It requires a unique 25-entry runner input-table signature, restores patched slots on shutdown, and pins the module only if an active detour outlives shutdown.
- The close request is posted to the game window. The 10-second process watchdog can only run from a VISE HUD callback; it cannot run if rendering has stopped.
- The INI is loaded at plugin startup. Legacy unversioned files are upgraded to `ConfigVersion=1`: known values and relative save paths are preserved, missing options are added, and the prior file is backed up as `ViseTweaks.ini.v0.bak`. Unknown values are retained under `[Unrecognized]`; a newer configuration version is never overwritten. An empty `SaveDirectory` uses automatic discovery.
- The plugin requires VISE ABI 1.5, native pause rows, and the HUD/status surface. When ABI 1.9's optional `pause_menu_order` capability is present, Save and Quit appears before Quit, after default-priority mod rows. Older cores still register native rows without that optional ordering.
- ABI 1.10 adds optional `pause_menu_icon`; ViseTweaks falls back to the cloned Settings icon when the host does not expose it. The native image widget uses texture set `0xF12C8D5E71C5119B` and separate normal/focus texture hashes.
- Keep real save files out of tests. The suite uses temporary story-save directories and verifies read-only behavior there.
- Keep native pause-menu rows and controller navigation; do not replace them with an overlay or keyboard-only implementation. Add focused tests to `tests/plugin_test.cpp` and keep MSVC `/W4 /WX` clean.
