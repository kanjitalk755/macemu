# Chameleon

Chameleon is a unified executable that runs both **Basilisk II (68k)** and **SheepShaver (PowerPC)** from a single binary, alongside the built-in Dear ImGui VM launcher. Standalone `BasiliskII` and `SheepShaver` builds remain unchanged.

## Building

```sh
cd Chameleon/src/Unix
./autogen.sh
make -j8
make Chameleon_app    # optional (macOS): builds Chameleon.app bundle
make universal_app    # optional (macOS Apple Silicon + Rosetta 2): builds Universal (arm64 + x86_64) Chameleon.app
```

Uses SDL2 by default (including PowerPC JIT on `arm64`/`x86_64`/`i386` and OpenGL `gfxaccel` / RAVE 3D for PowerPC mode) with the Dear ImGui launcher and preferences UI built in. Pass `--with-sdl3`, `--disable-sandbox`, or `--disable-gfxaccel` to `./configure` as needed.

## Running

```sh
./Chameleon                         # Open the VM launcher
./Chameleon --launcher              # Open the VM launcher explicitly
./Chameleon path/to/VM.b2vm         # Launch 68k (Basilisk II) VM bundle
./Chameleon path/to/VM.sheepvm      # Launch PowerPC (SheepShaver) VM bundle
```

## Architecture

Chameleon links three static archives compiled with different `-I` search paths and opt-in macros (`-DCHAMELEON_UNIFIED`, `-DCHAMELEON_SS_CORE`):

1. **`libchameleon_common.a`** — Shared peripheral, platform, SDL audio, Slirp, and Dear ImGui/launcher code compiled once. Queries runtime `g_emu_arch` via `IsPPCMode()` (`BasiliskII/src/include/emu_mode.h`) and dispatches core callbacks (memory access, 68k execution, interrupts, `ZapPRAM`, etc.) through `g_emu` (`Chameleon/src/include_shared/emu_runtime.h`) via dispatch headers in `Chameleon/src/include/`.
2. **`libchameleon_b2.a`** — Basilisk II 68k core (`uae_cpu`, ROM patches, video, XPRAM) in the global namespace (with `B2_NS_*` for the few colliding symbols). Registers its callbacks in `b2::RegisterRuntime()`.
3. **`libchameleon_ss.a`** (`-DCHAMELEON_SS_CORE`) — SheepShaver PowerPC core (`kpx_cpu`, `gfxaccel`, ROM patches, video, NVRAM) isolated in `namespace ss` via `SS_NS_BEGIN` / `SS_NS_END` / `SS_NS_USING`. Registers its callbacks in `ss::RegisterRuntime()`.

Both CPU cores keep their native inlined memory accessors (`DIRECT_ADDRESSING`); runtime dispatch only sits on peripheral/platform boundaries. When `CHAMELEON_UNIFIED` is not defined (standalone `BasiliskII` and `SheepShaver` builds), `IsPPCMode()` folds to a `constexpr` boolean and all namespace macros expand to nothing.
