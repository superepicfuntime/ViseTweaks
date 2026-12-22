# ViseTweaks

ViseTweaks adds useful options to the game's native pause menu and improves startup and controller behavior. It is a Windows mod for [VISE](https://github.com/letilav0/VISE), intended for offline, single-player use.

**Author:** SuperEpicFuntime

**Compatibility:** Stock VISE 0.9.5 supports native pause rows, stock icons (including Quit), and the controller-B save fallback. The [optional VISE fork](https://github.com/superepicfuntime/VISE/tree/fix/native-pause-menu-and-save) adds explicit row ordering and a guarded direct pause-save bridge; use fork 0.9.6 or later for the stock-Save pause-routing fix. Without it, row order follows registration order and Save and Quit uses controller B.

When Steam's overlay is active, VISE's automatic compatibility mode leaves the shared DXGI/D3D12 hooks untouched to avoid a loading-screen stall. ViseTweaks uses a separate, click-through Windows prompt when VISE's in-process HUD is unavailable. Save polling and controller fallback run independently of HUD frames and script ticks, so they continue while the native pause menu is open. Keep `frame_gen_compat = auto` (the default); `off` explicitly overrides that protection.

## Features

- **Quit Game** shows a centered quitting prompt, blocks input while closing, and closes the game without confirmation. Unsaved progress can be lost.
- **Save and Quit** shows a centered saving prompt, blocks controller and keyboard input while saving, and keeps the prompt and lock active until the game closes. It only requests closure after verifying the save; if saving or closing fails, input is restored and a message explains what happened.
- **Pause-menu icons** gives Quit Game and Save and Quit configurable stock icons; they default to Quit and Game.
- **Startup skip** skips the title screen while the game is focused. It waits 0.1 seconds, retries every 0.5 seconds for up to 24 attempts, and does not run in the background. Controller A is primary; Shift, Enter, and Space are fallbacks only when controller input cannot be read.
- **Controller cursor** hides the pointer when using a controller and restores it when using a keyboard or mouse.

The main workflow was verified in-game, including native menu order and controller navigation, saving and persistence, the Quit and saving prompts with input locking, startup skip, and the default Quit and Game icons. The separate prompt shown when HUD frames stop was also verified in-game. Save-verification and close-request failure paths are covered by automated tests but have not been exercised in-game. The mod's messages are currently English-only.

## Installation

1. Install stock VISE 0.9.5 or later. Use [the optional VISE fork](https://github.com/superepicfuntime/VISE/tree/fix/native-pause-menu-and-save) if you need explicit row ordering or the direct pause-save bridge.
2. Put `ViseTweaks.asi` and `ViseTweaks.ini` together in the VISE plugins folder (normally `vodka\plugins`).
3. Disable other mods that register a conflicting Quit Game row or handle the same startup/cursor features.
4. Restart the game after installing or editing the INI.

The INI is generated beside the plugin if missing. Release archives contain only the plugin and INI; documentation and the license remain in the repository, and the MIT notice is also embedded in the plugin binary. See [CHANGELOG.md](CHANGELOG.md) for version history.

## Configuration

All features default to enabled. To disable one, set its value to `false` in `ViseTweaks.ini`. Boolean values accept `true`/`false`, `1`/`0`, `yes`/`no`, and `on`/`off` (case-insensitive). Options use snake_case and are grouped under `[pause_menu]`, `[startup]`, `[input]`, `[saving]`, and `[advanced]`.

Older INIs are upgraded automatically: existing values are preserved, missing options are added with defaults, and the file is reorganized into the current categories. Version 1 PascalCase keys are still accepted and upgraded to snake_case; the previous file is backed up as `ViseTweaks.ini.v1.bak` (legacy unversioned files use `.v0.bak`). Unknown values are kept in `[unrecognized]` for reference; invalid known values are logged and fall back to defaults. Do not edit `config_version` in `[vise_tweaks]`.

| Key | Default | Effect |
| --- | --- | --- |
| `quit` | `true` | Adds the native Quit Game row. |
| `save_and_quit` | `true` | Adds Save and Quit. It can be disabled independently of Quit Game. |
| `quit_icon` | `quit` | Stock icon for Quit Game. Options: `default`, `settings`, `map`, `game`, `store`, `help`, `photo`, `quit`. Stock VISE 0.9.5 supports Quit; older cores fall back to Settings. |
| `save_and_quit_icon` | `game` | Stock icon for Save and Quit; accepts the same options. Upstream ABI 1.9 supports the six stock rows; older cores keep Settings. |
| `startup_skip` | `true` | Skips the focused title screen. |
| `startup_keyboard_fallback` | `true` | Allows Shift, Enter, and Space only when controller input cannot be read. Requires `startup_skip`. |
| `controller_cursor` | `true` | Hides/restores the cursor for controller and keyboard/mouse input. |
| `saving_prompt` | `true` | Shows the saving and quitting prompts. Failure messages are always shown. |
| `block_input_while_saving` | `true` | Blocks controller and keyboard input during saving and closing, including Quit Game. The mod's own controller-B fallback still works. |
| `pause_save` | `true` | Tries the optional save bridge when present in the matching VISE core; `false` or an unavailable bridge uses the controller-B fallback. |
| `save_directory` | empty | Automatically finds the runner's saves folder. Set an explicit `saves` directory if discovery is ambiguous. Relative paths resolve beside the INI; quote paths containing spaces, `#`, or `;`. |

## Building

Requires Windows, CMake 3.24+, Ninja, MSVC, the Windows SDK, and the VISE SDK headers:

```powershell
cmake -S . -B build -G Ninja "-DVISE_SDK_INCLUDE_DIR=<path to VISE sdk\include>"
cmake --build build
ctest --test-dir build --output-on-failure
```

Builds produce `build/dist/ViseTweaks.asi`, `ViseTweaks.ini`, and a versioned folder and ZIP in `build/dist`. See [DEVELOPMENT.md](DEVELOPMENT.md) for architecture, compatibility details, and release instructions.

## Credits

- [VicePatch](https://github.com/HexAbyss/vice-patch) for inspiration.
- The [VISE contributors](https://github.com/letilav0/VISE) for making this mod possible through their work.

## AI-generated code

AI tools were used to generate or assist with parts of the source code and documentation. SuperEpicFuntime remains the project author.

## Legal

ViseTweaks is built strictly for **offline, single-player use** under the [MIT License](LICENSE). This repository contains no game binaries, assets, dumps, keys, or third-party compatibility layers. You must own a legal copy of the game. ViseTweaks is not affiliated with or endorsed by Rockstar Games or Take-Two Interactive.
