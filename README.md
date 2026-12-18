# ViseTweaks

ViseTweaks adds useful options to the game's native pause menu and improves startup and controller behavior. It is a Windows mod for [VISE](https://github.com/letilav0/VISE), intended for offline, single-player use.

**Author:** SuperEpicFuntime

**Compatibility:** The `main` branch currently requires [SuperEpicFuntime's VISE branch, `fix/native-pause-menu-compatibility`](https://github.com/superepicfuntime/VISE/tree/fix/native-pause-menu-compatibility) for the supported setup. Stock VISE has not been verified for this branch.

## Features

- **Quit** closes the game without confirmation. Unsaved progress can be lost.
- **Save and Quit** shows a centered saving prompt, blocks controller and keyboard input while saving, and keeps the prompt and lock active until the game closes. It only requests closure after verifying the save; if saving or closing fails, input is restored and a message explains what happened.
- **Startup skip** skips the title screen while the game is focused. It waits 0.1 seconds, retries every 0.5 seconds, and does not run in the background. Shift is a fallback when controller input is unavailable.
- **Controller cursor** hides the pointer when using a controller and restores it when using a keyboard or mouse.

The main workflow has been verified in-game, including native menu order and controller navigation, saving and persistence, and the prompt and input lock through shutdown. Save-verification and close-request failure paths are covered by automated tests but have not been exercised in-game. The mod's messages are currently English-only.

## Installation

1. Install [the required VISE branch](https://github.com/superepicfuntime/VISE/tree/fix/native-pause-menu-compatibility) for your game setup.
2. Put `ViseTweaks.asi` and `ViseTweaks.ini` together in the VISE plugins folder (normally `vodka\plugins`).
3. Disable other mods that register a conflicting Quit row or handle the same startup/cursor features.
4. Restart the game after installing or editing the INI.

The INI is generated beside the plugin if missing. Release archives contain the plugin, INI, documentation, and license; see [CHANGELOG.md](CHANGELOG.md) for version history.

## Configuration

All features default to enabled. To disable one, set its value to `false` in `ViseTweaks.ini`. Missing keys use defaults; invalid values are logged and ignored. Boolean values accept `true`/`false`, `1`/`0`, `yes`/`no`, and `on`/`off` (case-insensitive).

| Key | Default | Effect |
| --- | --- | --- |
| `Quit` | `true` | Adds the native Quit row. |
| `SaveAndQuit` | `true` | Adds Save and Quit. It can be disabled independently of Quit. |
| `StartupSkip` | `true` | Skips the focused title screen. |
| `StartupKeyboardFallback` | `true` | Allows Shift when controller input is unavailable. Requires `StartupSkip`. |
| `ControllerCursor` | `true` | Hides/restores the cursor for controller and keyboard/mouse input. |
| `SavingPrompt` | `true` | Shows the saving prompt. Failure messages are always shown. |
| `BlockInputWhileSaving` | `true` | Blocks controller and keyboard input during saving and closing. The mod's own controller-B fallback still works. |
| `PauseSave` | `true` | Tries the optional save bridge when present in the matching VISE core; `false` or an unavailable bridge uses the controller-B fallback. |
| `SaveDirectory` | empty | Automatically finds the runner's saves folder. Set an explicit `saves` directory if discovery is ambiguous. Relative paths resolve beside the INI; quote paths containing spaces, `#`, or `;`. |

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
