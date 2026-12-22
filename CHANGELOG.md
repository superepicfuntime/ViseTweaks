# Changelog

## Unreleased

## 0.1.3

- Uses upstream stock pause icons, including Quit, without fork-specific icon capabilities. Stock VISE remains supported; the fork is optional for explicit row ordering and direct pause-save.
- Renamed the native Quit pause row to Quit Game; the `quit` configuration key is unchanged.
- Fixed native pause-row routing after using the stock Save screen without closing Pause; requires VISE fork 0.9.6 or later.

## 0.1.2

- Save and Quit now polls and sends its controller fallback independently of script ticks and HUD frames, so it does not hang while the native pause menu is open or VISE's in-process HUD is unavailable.
- Added a separate click-through Windows prompt when HUD frames stop, including Steam-overlay launches. The HUD remains preferred when available.

## 0.1.1

- Restored native pause-row actions after syncing with upstream VISE and preserved compatibility with legacy icon descriptors.
- Moved startup controller polling off the HUD so title-screen skip starts earlier; controller A remains primary.
- Added a centered Quit prompt and input locking through shutdown, with input restored if closing fails.
- Migrated INI keys and sections to snake_case (`config_version=2`) while preserving older values and backups.
- Added startup logging for enabled and disabled modules and expanded regression tests for routing, input, and migration.

## 0.1.0

- Added native pause-menu **Save and Quit** and **Quit** rows with controller navigation.
- Added configurable stock pause-row icons, with Quit and Game as the defaults.
- Added save verification before quitting, immediate saving feedback, and input locking through shutdown.
- Added foreground-only title-screen skip and controller cursor handling.
- Added `ViseTweaks.ini` feature toggles and save-directory configuration, with automatic generation when missing.
- Added versioned build output and release archives.
