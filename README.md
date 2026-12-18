# ViseTweaks

Standalone Windows VISE plugin for the game's native pause menu.

**Experimental; not yet verified in-game.**

- **Quit** sends the game window `WM_CLOSE` without confirmation. Unsaved progress can be lost. If the game has not closed after 10 seconds, the next VISE HUD callback ends the process; this fallback cannot run if rendering has stopped.
- **Save and Quit** requests a story save, then waits for a game save submission and an observable change to a runner story-save file. It refuses to close if either signal is missing, if the game does not accept the save, or if verification times out. With the matching VISE core it first attempts the title's save request from the native pause-menu callback, then falls back to controller B if the request is refused or does not complete. Set `VISETWEAKS_PAUSE_SAVE=0` to disable that experiment. The runner's save directory is discovered under `%APPDATA%\app.skuza.vodka\data`; set `VISETWEAKS_SAVE_DIR` to an explicit `saves` directory if discovery is ambiguous. The mod never modifies save files itself.
- **Startup skip** recognizes the flat title screen, waits 0.5 seconds, and injects controller A into the runner's gamepad reading table when a unique, supported table is found. It retries every 0.5 seconds while the screen remains visible. Shift is a fallback when there is no connected controller.
- **Controller cursor** hides the pointer when controller input changes and restores it on keyboard/mouse input; the title screen also hides it.
- The new labels and status messages are currently English-only.

Disable any other mod that registers a conflicting quit row or handles the same input features when testing ViseTweaks. Building does not change installed files.

## Build and test

Use the VISE SDK headers and CMake with MSVC:

```powershell
cmake -S . -B build -G Ninja "-DVISE_SDK_INCLUDE_DIR=<path to VISE sdk\include>"
cmake --build build
ctest --test-dir build --output-on-failure
```

The plugin is written to `build\dist\ViseTweaks.asi`. It requires VISE ABI 1.5, native pause rows and the VISE HUD/status surface. When the ABI 1.9 ordering capability is present, its rows appear after default-priority mod rows, with **Save and Quit** before **Quit**. Startup input is runner-specific and is disabled when the executable or table cannot be identified safely.

## Modules

- `src/plugin.cpp` owns VISE lifecycle and dispatches tick/HUD callbacks.
- `src/shared.hpp` and `src/shared.cpp` provide the host, logging, and monotonic time.
- `src/pause_menu.*` registers native rows; `src/status_notice.*` draws warnings.
- `src/save_and_quit.*` coordinates selection and fallback; `src/save_natives.*`,
  `src/save_progress.*`, `src/save_files.*`, and `src/pause_save_bridge.*` separate
  script natives, progress tracking, runner file verification, and the guarded core bridge.
- `src/game_quit.*` closes the foreground window; `src/input_module.cpp` coordinates
  controller input. `src/controller_state.*`, `src/controller_cursor.*`,
  `src/runner_gamepad.*`, `src/game_window.*`, and `src/title_screen.hpp` isolate
  the device, cursor, runner input hook, window detection, and title-screen timing.

## Experimental: upstream VISE compatibility

The `experimental/standalone-vise-compat` branch also provides plugin-side
pause-menu compatibility when upstream VISE does not expose `pause_menu_order`.
It hooks the game's Settings-row copy, focus gain, and focus loss functions
through VISE's public hook ABI. It leaves those hooks disabled when a host
already provides the fork's ordering capability.

On upstream VISE, the pause-save experiment also verifies and calls the title's
known save-native handlers directly when the optional core bridge is absent.
It falls back to controller B if the request is refused or cannot be verified.
This is separate from the upstream PR and is not a replacement for in-game
verification.

Build this branch against the upstream `sdk/include` directory (ABI 1.8).
It also recognizes the fork's optional ordering capability when available;
when it is absent, ViseTweaks registers Save and Quit before Quit itself.

To order native mod rows on base VISE, create `ViseTweaks-pause-order.ini`
beside the plugin. Put one label per line (or use comma-separated labels):

```ini
[pause_order]
Quit
Save and Quit
```

Listed labels appear first in that order. Unlisted third-party rows keep their
registration order; unlisted ViseTweaks rows default to the end, with Save and
Quit before Quit. Ordering is applied to the native widget list after attach;
the host's stock rows stay in place.
