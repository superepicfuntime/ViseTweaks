# ViseTweaks contributor guide

This guide applies to the entire ViseTweaks directory. Read [DEVELOPMENT.md](DEVELOPMENT.md)
for architecture, versioned builds, packaging, and compatibility; it is the
canonical technical reference.

- The supported setup for `main` currently requires
  [SuperEpicFuntime's VISE branch](https://github.com/superepicfuntime/VISE/tree/fix/native-pause-menu-compatibility).
  The optional direct pause-save bridge is not part of that published branch.
- Preserve native pause-menu rows and controller navigation. Do not replace
  them with an overlay or keyboard-only implementation.
- VISE script natives belong on script ticks, not HUD or pause-selection
  callbacks. The guarded pause-save bridge must fail closed when unavailable.
  A save request or submission counter alone is not proof of a disk save.
- Save-file verification is read-only. Tests must use temporary directories
  and temporary INIs, never real saves. Keep runner hook uniqueness checks,
  shutdown restoration, and the controller fallback intact.
- Add focused tests to `tests/plugin_test.cpp`; preserve MSVC `/W4 /WX`.
  Add shared production/test code to `VISE_TWEAKS_COMMON`; keep Windows hooks
  on the plugin target and provide matching fakes in tests.
- Building does not install the plugin. If explicitly asked to install it,
  back up the existing plugin and verify the installed hash. Keep generated
  binaries and backups out of source changes.
- Update `README.md` for user-visible changes and `CHANGELOG.md` for versions.
- Never add Copilot as a commit co-author or contributor, including in commit
  trailers, release notes, or contributor lists. Use the human author attribution.