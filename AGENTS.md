# ViseTweaks contributor guide

## Scope

ViseTweaks is a standalone Windows-only VISE plugin for GTA VI. It adds native
pause-menu entries, handles quitting and saving, and provides startup and
controller-input tweaks. This guide applies to the entire ViseTweaks directory.

## Build and tests

Use CMake 3.24+, Ninja, and MSVC with the Windows SDK. The VISE SDK is external
to this project; point `VISE_SDK_INCLUDE_DIR` at a checkout's `sdk/include`
directory containing `vise.h` and `vise.hpp`.

```powershell
cmake -S . -B build -G Ninja "-DVISE_SDK_INCLUDE_DIR=<path to VISE sdk/include>"
cmake --build build
ctest --test-dir build --output-on-failure
```

Run these from the ViseTweaks directory. The plugin is written to
`build/dist/ViseTweaks.asi`. The CMake targets use C++20 and MSVC `/W4 /WX`;
keep warnings clean. The `vise-tweaks` CTest test uses a fake VISE host and
fake desktop, input, and pause-save boundaries. It also verifies save-file
changes using temporary directories. Add focused tests for changed behavior in
`tests/plugin_test.cpp`. Offline tests do not prove live game behavior.

## Module organization

- `src/plugin.cpp` owns VISE lifecycle and dispatches tick and HUD callbacks.
- `src/shared.hpp` and `src/shared.cpp` own host access, logging, and monotonic
  time. Use these rather than duplicating host plumbing or logging helpers.
- `src/pause_menu.*` registers native menu rows; `src/status_notice.*` draws
  status messages.
- `src/save_and_quit.*` coordinates requests, verification, and fallback.
  `src/save_natives.*`, `src/save_progress.*`, `src/save_files.*`, and
  `src/pause_save_bridge.*` separate script-native calls, progress tracking,
  runner-file observation, and the guarded VISE core bridge.
- `src/game_quit.*` handles the foreground game window and exit watchdog.
- `src/input_module.*` coordinates controller input. `src/controller_state.*`,
  `src/controller_cursor.*`, `src/runner_gamepad.*`, `src/game_window.*`, and
  `src/title_screen.hpp` own device state, cursor handling, the runner input
  hook, window detection, and title timing, respectively.

Use descriptive filenames and headers (`.hpp`) that identify a module's
responsibility. Keep unrelated feature logic out of `plugin.cpp`. Add shared
production/test sources to `VISE_TWEAKS_COMMON` in `CMakeLists.txt`; add sources
that need Windows hooks or external APIs only to the plugin target and provide
the matching fake in tests when appropriate.

## Safety and behavior

- Preserve native pause-menu rows and controller navigation. Do not replace
  them with an overlay or keyboard-only implementation.
- VISE script natives belong on script ticks, not HUD or pause selection
  callbacks. The guarded pause-save bridge is separate and must fail closed
  when unavailable. Never treat a save request or submission counter alone as
  proof that a save reached disk or quit on that basis.
- Save-file verification is read-only. Never modify real saves in tests; use
  temporary directories and restore environment overrides when appropriate.
- The runner gamepad vtable is specific to `vodka.exe`. Keep its uniqueness
  checks, shutdown restoration, and controller-input fallback intact.
- Building does not install the plugin. If explicitly asked to install it, back
  up the existing plugin first and verify the installed file's hash. Keep
  generated binaries and backups out of source changes.
- Keep changes focused; update `README.md` when user-visible behavior or
  configuration changes. Distinguish offline tests from in-game verification.
