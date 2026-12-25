# Repository Guide for Coding Agents

## Project Focus

- **Chameleon first:** Chameleon (`Chameleon/src/`) is the unified Basilisk II + SheepShaver binary and ImGui VM launcher, and is the primary focus of new development. Aim for great support in Chameleon and avoid building custom UI or plumbing solely for standalone Basilisk II or SheepShaver — **but do not break standalone Basilisk II or SheepShaver builds.**

## Targets & Toolchains

- **C++ standard:** Chameleon (macOS, Linux, Windows MSYS2/MinGW, and Mac OS X 10.4 Tiger PPC via GCC 13.3.0 — see `docs/TIGER_PPC_BUILD.md`) and all CI builds of Basilisk II / SheepShaver (`--enable-imgui`) compile with **C++17**. (Standalone `--disable-imgui` builds use C++14/C++11; do not restrict code to C++98.)
- **Mac OS X 10.4 Tiger SDK:** Code touching Apple/Darwin APIs (both `.mm` and macOS `.cpp` files) should guard 10.5+ SDK APIs (using `MAC_OS_X_VERSION_MIN_REQUIRED` / `MAC_OS_X_VERSION_MAX_ALLOWED` or SDK availability macros).
- **macOS video backend:** macOS builds use SDL (`USE_SDL_VIDEO`); non-SDL X11 macOS builds (`--disable-sdl-video`) are not a supported target.

## Repository Layout & Build Sync

- **Shared sources:** Common code lives in `BasiliskII/src/` and is symlinked into `SheepShaver/src/`. (`SheepShaver/src/SDL`, `slirp`, and `third_party` are directory symlinks, so files added inside them do not need new symlinks.)
- **When adding a shared source/header file**, keep build files in sync:
  1. Outside directory symlinks, add symlinks in `SheepShaver/src/` (or `SheepShaver/src/include/`) **and** add the paths to the `links:` list in `SheepShaver/Makefile` (required for Windows checkouts without git symlinks).
  2. Add new `.cpp`/`.c` source files to all 6 `Makefile.in` files (`BasiliskII`, `SheepShaver`, `Chameleon` × `Unix`, `Windows`), or to `configure.ac` for optional ImGui/sandbox sources.

## Code Conventions

- **File headers:** New source/header files should use the concise 2-line SPDX header:
  ```cpp
  // filename.cpp - Brief description
  // SPDX-License-Identifier: GPL-2.0-or-later
  ```
- **Include order:** In C++ files, include `"sysdeps.h"` first (it pulls in `config.h` and Windows macros like `WIN32_LEAN_AND_MEAN`), then system/STL headers, then project headers. (In Objective-C++ `.mm` files, `<Cocoa/Cocoa.h>` / `<AppKit/AppKit.h>` goes before `"sysdeps.h"` to avoid macro collisions.)
- **Braces:** Use `{}` on all added or modified `if` / `else` / `for` / `while` statements.
- **Tests:** Standalone tests live in `tests/` (run with `python3 -m unittest tests/test_*.py`). By default, do not add new test files in PRs unless specifically asked, though you may suggest adding one to the user.
