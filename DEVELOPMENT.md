# Development

ViseTweaks is a standalone Windows C++20 VISE plugin. The project uses MSVC, Ninja, CMake 3.24+, and the VISE SDK headers; it does not build VISE itself.

Stock VISE 0.9.5 provides native pause rows, stock icons (including Quit), and the controller-B save fallback. The [optional VISE fork](https://github.com/superepicfuntime/VISE/tree/fix/native-pause-menu-and-save) adds explicit ordering and a guarded direct pause-save bridge. If that export is unavailable, ViseTweaks uses the controller-B fallback.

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
| `src/game_quit.*`, `src/status_notice.*`, `src/notice_window.cpp` | Window close request, script-tick exit watchdog, HUD status drawing, and an external click-through prompt when HUD frames stop. |
| `src/input_module.*`, `src/runner_gamepad.*`, `src/input_blocking.hpp` | Runner gamepad/keyboard input, synthetic fallback buttons, and held-input filtering. |
| `src/controller_state.*`, `src/controller_cursor.*`, `src/game_window.*`, `src/title_screen.hpp` | Controller input detection, cursor hook, window discovery, and title-screen timing. |

## Safety and compatibility

- VISE script natives are called from script ticks, not HUD or pause-selection callbacks. The optional matching-core save bridge is separate and fails closed when unavailable.
- Save and Quit requires both a game-side save signal (busy state or a submission counter change) and an observable stable change to the runner's story-save files. Neither alone is sufficient.
- The gamepad hook is specific to `vodka.exe`. It requires a unique 25-entry runner input-table signature and also hooks SDL3's verified button thunk slot for controller reads that bypass the runner table. Both slots are restored on shutdown; the module is pinned only if an active detour outlives shutdown.
- The close request is posted to the game window. The 10-second process watchdog, guarded pause-save polling, and controller-B fallback also run on an independent 50 ms worker: VISE script ticks and HUD frames can both stop while the native pause menu is open. Script natives still run only on script ticks after the fallback leaves pause.
- The external prompt is a separate layered Windows window, shown only when no HUD frame has been received for 500 ms. Its state is checked by the independent worker; it does not take focus or input and is hidden when HUD drawing resumes.
- The INI is loaded at plugin startup. Version 1 PascalCase keys and legacy unversioned files are upgraded to snake_case `config_version=2`: known values and relative save paths are preserved, missing options are added, and the prior file is backed up as `ViseTweaks.ini.v1.bak` or `.v0.bak`. Unknown values are retained under `[unrecognized]`; a newer configuration version is never overwritten. An empty `save_directory` uses automatic discovery.
- The plugin requires VISE ABI 1.5 and native pause rows; it handles unavailable HUD registration through its fallback prompt. When the optional `pause_menu_order` capability is present, Save and Quit appears before Quit Game, after default-priority mod rows. Stock cores use registration order without that capability.
- Icons use upstream `icon_kind` and `icon_index`; Quit is stock index 6 on ABI 1.10. Older hosts that reject it fall back to Settings. No fork icon capability is needed.
- Keep real save files out of tests. The suite uses temporary story-save directories and verifies read-only behavior there.
- Keep native pause-menu rows and controller navigation; do not replace them with an overlay or keyboard-only implementation. Add focused tests to `tests/plugin_test.cpp` and keep MSVC `/W4 /WX` clean.
