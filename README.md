### About This Fork

This fork is based on [kanjitalk755/macemu](https://github.com/kanjitalk755/macemu) and adds:

- **SheepShaver pure-C++ ARM64 & x86/x86_64 PPC JIT:** Native PPC-to-ARM64 JIT (Apple Silicon `MAP_JIT` W^X, NEON AltiVec, and Linux AArch64) and pure-C++ x86/x86_64 JIT replacing `dyngen.c` and precompiled blobs, with inline fastmem and no build-time codegen dependencies.
- **Chameleon unified binary:** Single executable hosting both Basilisk II (68k) and SheepShaver (PowerPC, with PPC JIT) alongside the Dear ImGui VM launcher — see [Chameleon/README.md](Chameleon/README.md).
- **Dear ImGui preferences editor:** Cross-platform SDL2/SDL3 preferences UI (enabled by default; `--disable-imgui` to omit) replacing the legacy GTK and macOS SheepShaver prefs editors.
- **Cross-platform VM bundles (`.sheepvm` / `.b2vm`):** Portable self-contained VM folders across macOS, Linux, and Windows.
- **SheepShaver 3D acceleration (`gfxaccel`):** OpenGL compositor and RAVE 3D backend on SDL2, toggleable from the ImGui preferences editor.
- **ExtFS Mac OS 9 hardening:** `O(1)` CNID hash table, tombstoned CNIDs, case-insensitive / DBCS-safe `name_encoding` resolution, File Manager/FCB/WD fixes, and native `<sys/xattr.h>` FinderInfo hygiene on macOS.
- **Windows improvements:** Unicode (`CF_UNICODETEXT`) clipboard sync using the Mac OS system script (fixing Japanese/non-Roman text corruption) and 64-bit `posix_emu` (`_tstat64`/`_fstat64`/`_lseeki64`) for `>= 2 GB` files.
- **Reliability, cleanup, and CI:** `ether_unix` / VDE and SLiRP fixes, compiler-warning cleanups, removal of dead legacy backends/ifdefs, and GitHub Actions CI for Linux, Windows (MSYS2), and macOS (`arm64` + `x86_64`).

#### BasiliskII
```
macOS     x86_64 JIT / arm64 non-JIT
Linux x86 x86_64 JIT / arm64 non-JIT
MinGW x86        JIT
```
#### SheepShaver
```
macOS     x86_64 JIT / arm64 JIT
Linux x86 x86_64 JIT / arm64 JIT
MinGW x86        JIT
```
### How To Build
These builds need to be installed SDL2.0.14+ framework/library.

https://www.libsdl.org
#### BasiliskII
##### macOS
preparation (arm64 / universal builds need GMP and MPFR):

The easiest way on Apple Silicon is via Homebrew (`brew install gmp mpfr`), or build static libraries from source:

Download gmp-6.2.1.tar.xz from https://gmplib.org.
```
$ cd ~/Downloads
$ tar xf gmp-6.2.1.tar.xz
$ cd gmp-6.2.1
$ ./configure --disable-shared
$ make
$ make check
$ sudo make install
```
Download mpfr-4.2.0.tar.xz from https://www.mpfr.org.
```
$ cd ~/Downloads
$ tar xf mpfr-4.2.0.tar.xz
$ cd mpfr-4.2.0
$ ./configure --disable-shared
$ make
$ make check
$ sudo make install
```
On an Intel Mac, the libraries should be cross-built.  
Change the `configure` command for both GMP and MPFR as follows, and ignore the `make check` command:
```
$ CFLAGS="-arch arm64" CXXFLAGS="$CFLAGS" ./configure -host=aarch64-apple-darwin --disable-shared 
```
(from https://github.com/kanjitalk755/macemu/pull/96)

build:
```
$ cd macemu/BasiliskII/src/Unix
$ ./autogen.sh --enable-sdl-framework=yes --enable-sdl-video --enable-sdl-audio
$ make
$ make BasiliskII_app   # optional: builds BasiliskII.app bundle
$ make universal_app    # optional (Apple Silicon + Rosetta 2): builds Universal (arm64 + x86_64) BasiliskII.app
```

##### Linux
preparation: Install `autoconf`, `automake`, `pkg-config`, and `libsdl2-dev` (plus `libgmp-dev` and `libmpfr-dev` on arm64).
```
$ cd macemu/BasiliskII/src/Unix
$ ./autogen.sh
$ make
```
##### MinGW32/MSYS2
preparation (from a `mingw32.exe` prompt):
```
$ pacman -S base-devel mingw-w64-i686-toolchain autoconf automake
```
Install the official MinGW SDL2 development tarball into `/mingw32/`:
```
$ curl -fsSL -o SDL2-mingw.tar.gz https://github.com/libsdl-org/SDL/releases/download/release-2.30.11/SDL2-devel-2.30.11-mingw.tar.gz
$ tar xf SDL2-mingw.tar.gz
$ cp -r SDL2-2.30.11/i686-w64-mingw32/* /mingw32/
```

build:
```
$ cd macemu/BasiliskII/src/Windows
$ ../Unix/autogen.sh
$ make
```
#### SheepShaver
##### macOS
```
$ cd macemu/SheepShaver
$ make links
$ cd src/Unix
$ ./autogen.sh --enable-sdl-framework=yes
$ make
$ make SheepShaver_app   # optional: builds SheepShaver.app bundle
$ make universal_app     # optional (Apple Silicon + Rosetta 2): builds Universal (arm64 + x86_64) SheepShaver.app
```
> **Note:** `make universal_app` requires Apple Silicon with Rosetta 2 and the universal `SDL2.framework` in `/Library/Frameworks`. Extra `./configure` options can be passed via `UNIVERSAL_CONFIGURE_FLAGS="..." make universal_app`.

##### Linux
```
$ cd macemu/SheepShaver
$ make links
$ cd src/Unix
$ ./autogen.sh
$ make
```
For Raspberry Pi:
https://github.com/vaccinemedia/macemu

##### MinGW32/MSYS2
preparation: same as BasiliskII

build (from a `mingw32.exe` prompt):
```
$ cd macemu/SheepShaver
$ make links
$ cd src/Windows
$ ../Unix/autogen.sh
$ make
```
### Addressing Modes

Both emulators select their memory addressing mode at compile time (`--enable-addressing=direct|real`):

| Mode | Supported by | How it works | When it's used |
|---|---|---|---|
| **`direct`** (`DIRECT_ADDRESSING`) | Basilisk II, SheepShaver | Reserves one contiguous host memory block (`RAM + ROM + framebuffer`); translates `host = MEMBaseDiff + (mac & AddrMask)`. Supports JIT (32-bit mode) and runtime 24-bit Classic/SE ROMs (`ROM_VERSION_CLASSIC` / System 6). | **Default on all modern builds** (macOS `arm64`/`x86_64`, Windows, 64-bit Linux). |
| **`real`** (`REAL_ADDRESSING`) | Basilisk II, SheepShaver | Maps guest RAM directly at host address `0x00000000` (`host == mac`). | Required for **native-PPC SheepShaver** (`EMULATED_PPC=no`) on PowerPC Mac OS X (e.g. OS X 10.5 Leopard) and PowerPC Linux; also used on legacy 32-bit OSes. Blocked on 64-bit hosts, modern macOS/Windows, and Linux unless `vm.mmap_min_addr=0` (use `--enable-addressing=direct` on 64-bit Linux). |

> **Note:** The legacy `banks` (virtual) addressing mode previously required for 24-bit Classic ROMs has been removed and replaced by runtime 24-bit addressing support in `direct` mode.

See [BasiliskII/TECH](BasiliskII/TECH) for additional low-level memory layout details.

### OS Sandboxing
Builds with Dear ImGui enabled include optional OS sandboxing for emulator processes (enabled by default; pass `--disable-sandbox` to `./configure` to omit). When active, the emulator window title displays `(Sandboxed)` and sandboxing applies both when launching VMs from `--launcher` and when running `BasiliskII` / `SheepShaver` directly.

- **Runtime toggle:** Controlled per VM via the `sandbox` preference (`sandbox true`/`false`, `--sandbox false` on the command line, or the **Enable OS Sandbox** checkbox in the launcher / ImGui preferences editor).
- **macOS (Seatbelt via `/usr/bin/sandbox-exec`):** Restricts writes and `$HOME`/`/Volumes` reads to the VM's configured bundle, disks, ROM, ExtFS, and prefs/XPRAM files, blocks child-process execution, and blocks IP networking when the VM has networking disabled.
- **Linux (Landlock LSM, kernel 5.13+):** Requires Linux 5.13+ kernel headers (`<linux/landlock.h>`, e.g. Ubuntu 22.04+ / Debian 12+ / Fedora 35+; automatically disabled by `./configure` on older distros) and kernel 5.13+ at runtime. Uses `PR_SET_NO_NEW_PRIVS` and Landlock ABI v1–v4 to restrict filesystem access and binary execution to the VM's configured paths and system libraries, and blocks TCP when networking is disabled (kernel 6.7+, ABI v4). Falls back gracefully if Landlock is unavailable at runtime.
- **Windows (Win32 Job Object):** Assigns the emulator process to a Job Object that blocks spawning child processes and restricts UI/desktop actions.

### Recommended key bindings for gnome
See [SheepShaver/doc/Linux/gnome_keybindings.txt](SheepShaver/doc/Linux/gnome_keybindings.txt) (from https://github.com/kanjitalk755/macemu/issues/59).
