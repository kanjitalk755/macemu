# Cross-Compiling Native PowerPC SheepShaver & Chameleon for Mac OS X 10.4 Tiger

This documents the toolchain setup, patches, and build commands to cross-compile self-contained, **non-emulated** native PowerPC (`ppc`, `REAL_ADDRESSING`, `ppc_asm.S` + `paranoia.cpp`) builds of SheepShaver and Chameleon (with the SDL 1.2 + OpenGL 1.1/2.0 Dear ImGui UI) for Mac OS X 10.4 Tiger on Apple Silicon macOS.

---

## Directory Layout

```
~/toolchains/
├── powerpc-apple-darwin8/          # Installed cross-toolchain prefix
│   ├── bin/                        # powerpc-apple-darwin8-{gcc,g++,as,ld,ar,ranlib,strip,otool,...}
│   ├── libexec/as/ppc/as           # Darwin PPC GNU assembler (cctools-973.0.1)
│   ├── powerpc-apple-darwin8/      # Target libs (libstdc++.a, libgcc, static SDL 1.2.15)
│   └── SDK/MacOSX10.4u.sdk/        # Extracted Mac OS X 10.4u SDK
├── src/
│   ├── cctools-port/               # Wohlstand/cctools-port (ppc-revive branch)
│   ├── gcc-13.3.0/                 # GNU GCC 13.3.0 + in-tree gmp/mpfr/mpc/isl
│   └── SDL-1.2-release-1.2.15/     # SDL 1.2.15 source
└── build/
    ├── cctools-port/
    ├── gcc-13.3.0/
    └── sdl-1.2.15/
```

---

## Prerequisites

- Xcode Command Line Tools (`clang`, `clang++`, `make`, `git`, `curl`, `unzip`, `plutil`)
- Homebrew packages: `autoconf`, `automake`, `m4`, `pkgconf`
- `MacOSX10.4u.sdk.zip` (extracted from Xcode 2.5 / 3.2.6)

---

## 1. Extract Mac OS X 10.4u SDK & Patch `IOCDTypes.h`

```sh
mkdir -p ~/toolchains/powerpc-apple-darwin8/SDK ~/toolchains/src ~/toolchains/build
unzip -q ~/Downloads/MacOSX10.4u.sdk.zip -d ~/toolchains/powerpc-apple-darwin8/SDK
```

### SDK Patch: `IOCDTypes.h`
Apple's 10.4u SDK opens `IOCDTypes.h` with `#pragma pack(1)` (line 30) but closes it with `#pragma options align=reset` (line 488), which GCC 13 rejects with `error: too many '#pragma options align=reset'` when compiling `sys_darwin.cpp`.

**File:** `~/toolchains/powerpc-apple-darwin8/SDK/MacOSX10.4u.sdk/System/Library/Frameworks/IOKit.framework/Headers/storage/IOCDTypes.h`
```diff
-#pragma options align=reset              /* (reset to default struct packing) */
+#pragma pack()                           /* (reset to default struct packing) */
```

---

## 2. Build `cctools-port` (`ppc-revive` branch)

Upstream `tpoechtrager/cctools-port` dropped PPC support in `ld64`; [`Wohlstand/cctools-port`](https://github.com/Wohlstand/cctools-port) (`ppc-revive` branch, commit `f0ac160455ce815def93194a298c07d78e81f343`) restores `ppc` support in `ld64-609` alongside `as/ppc`.

```sh
git clone --depth 1 --branch ppc-revive https://github.com/Wohlstand/cctools-port.git ~/toolchains/src/cctools-port
```

### Required Patches to `cctools-port`

Three patches were required for Apple Silicon (16 KB host pages) + Mac OS X 10.4u SDK (`crt1.o`):

1. **16 KB Apple Silicon page size (`ld64/src/ld/InputFiles.cpp` line 333)**
   - `foreign/mach/ppc/vm_param.h` hardcodes `PAGE_MASK` to `0xFFF` (4 KB). Re-`mmap()`ing a 4 KB-aligned fat slice (`dylib1.o`) fails with `errno=22` (`EINVAL`) on 16 KB ARM64 macOS hosts.
   ```diff
   - if ( (fileOffset & PAGE_MASK) == 0 ) {
   + if ( (fileOffset & (getpagesize() - 1)) == 0 ) {
   ```

2. **Support up to 3 `S_SYMBOL_STUBS` sections (`ld64/src/ld/parsers/macho_relocatable_file.cpp`)**
   - Tiger's `MacOSX10.4u.sdk/usr/lib/crt1.o` contains 3 symbol stub sections (`__symbol_stub`, `__picsymbol_stub`, `__symbol_stub1`). `ld64-609` only tracked 1, failing with `sectionForNum(4) section number not for any section`.
   - Backported `iains/darwin-xtools`'s 3-entry array (`_numStubsSections`, `_stubsSectionNums[3]`, `_stubsMachOSections[3]`) across `makeSections()`, `findAtomByAddressOrNullIfStub()`, `findAtomByAddressOrLocalTargetOfStub()`, `findTargetFromAddress()`, and `findTargetFromAddressAndSectionNum()`.

3. **Allow unreachable half-word proxy relocs in Tiger `crt1.o` (`ld64/src/ld/OutputFile.cpp` line 6343)**
   - Tiger's `crt1.o` has dead `-mlong-branch` trampolines at the end of `__start` referencing `___keymgr_dwarf2_register_sections`, `_atexit`, and `_exit` (verified via `otool -tv` that all live calls go through `__symbol_stub1`). Same workaround as `iains/darwin-xtools`:
   ```diff
   - if ( target->definition() == ld::Atom::definitionProxy )
   -     throwf("half word text relocs not supported in %s", atom->name());
   + if ( target->definition() == ld::Atom::definitionProxy )
   +     warning("half word text reloc to proxy '%s' in %s", target->name(), atom->name());
   ```

### Configure, Build, and Install `cctools-port`

```sh
mkdir -p ~/toolchains/build/cctools-port
cd ~/toolchains/build/cctools-port
CC=clang CXX=clang++ ~/toolchains/src/cctools-port/cctools/configure \
  --prefix="$HOME/toolchains/powerpc-apple-darwin8" \
  --target=powerpc-apple-darwin8
make -j8
make install
```

### Add No-Op `dsymutil` Shim
GCC invokes `dsymutil` automatically when linking with `-g`. Because `cctools-port` does not install `powerpc-apple-darwin8-dsymutil` (and modern Apple `dsymutil` doesn't handle PPC), create a no-op shim **before** configuring GCC:

```sh
printf '#!/bin/sh\nexit 0\n' > ~/toolchains/powerpc-apple-darwin8/bin/powerpc-apple-darwin8-dsymutil
chmod +x ~/toolchains/powerpc-apple-darwin8/bin/powerpc-apple-darwin8-dsymutil
```

---

## 3. Build Cross-GCC 13.3.0 (`powerpc-apple-darwin8`)

GCC 13.3.0 provides C++17 (`std::filesystem` via `libstdc++`) and Objective-C/Objective-C++ (`-fnext-runtime` for SDL 1.2 Cocoa + `utils_macosx.mm`), while linking statically (`-static-libstdc++ -static-libgcc`) so binaries have no external runtime dependencies on Tiger.

```sh
cd ~/toolchains/src
curl -fSL -O https://ftpmirror.gnu.org/gcc/gcc-13.3.0/gcc-13.3.0.tar.xz
tar xf gcc-13.3.0.tar.xz
cd gcc-13.3.0
./contrib/download_prerequisites   # fetches gmp, mpfr, mpc, isl in-tree

mkdir -p ~/toolchains/build/gcc-13.3.0
cd ~/toolchains/build/gcc-13.3.0
PATH="$HOME/toolchains/powerpc-apple-darwin8/bin:$PATH" \
CC=clang CXX=clang++ \
~/toolchains/src/gcc-13.3.0/configure \
  --prefix="$HOME/toolchains/powerpc-apple-darwin8" \
  --target=powerpc-apple-darwin8 \
  --with-sysroot="$HOME/toolchains/powerpc-apple-darwin8/SDK/MacOSX10.4u.sdk" \
  --with-as="$HOME/toolchains/powerpc-apple-darwin8/bin/powerpc-apple-darwin8-as" \
  --with-ld="$HOME/toolchains/powerpc-apple-darwin8/bin/powerpc-apple-darwin8-ld" \
  --enable-languages=c,c++,objc,obj-c++ \
  --disable-nls \
  --disable-multilib \
  --disable-libsanitizer \
  --disable-libvtv \
  --disable-libitm

PATH="$HOME/toolchains/powerpc-apple-darwin8/bin:$PATH" make -j8
PATH="$HOME/toolchains/powerpc-apple-darwin8/bin:$PATH" make install
```

---

## 4. Cross-Compile Static SDL 1.2.15 for Tiger PPC

```sh
cd ~/toolchains/src
curl -fSL -O https://github.com/libsdl-org/SDL-1.2/archive/refs/tags/release-1.2.15.tar.gz
tar xf release-1.2.15.tar.gz
cd SDL-1.2-release-1.2.15
./autogen.sh

mkdir -p ~/toolchains/build/sdl-1.2.15
cd ~/toolchains/build/sdl-1.2.15
PATH="$HOME/toolchains/powerpc-apple-darwin8/bin:$PATH" \
CC=powerpc-apple-darwin8-gcc \
CXX=powerpc-apple-darwin8-g++ \
OBJC=powerpc-apple-darwin8-gcc \
AR=powerpc-apple-darwin8-ar \
RANLIB=powerpc-apple-darwin8-ranlib \
CFLAGS="-O2 -mmacosx-version-min=10.4" \
OBJCFLAGS="-O2 -mmacosx-version-min=10.4" \
LDFLAGS="-mmacosx-version-min=10.4" \
~/toolchains/src/SDL-1.2-release-1.2.15/configure \
  --host=powerpc-apple-darwin8 \
  --prefix="$HOME/toolchains/powerpc-apple-darwin8/powerpc-apple-darwin8" \
  --disable-video-x11 \
  --enable-static \
  --disable-shared
```

### Makefile Adjustment for GNU GCC
SDL 1.2's `configure` adds Apple-GCC-only flags (`-fpascal-strings` and bare `-force_cpusubtype_ALL`):

```sh
sed -i '' 's/-fpascal-strings//g; s/ -force_cpusubtype_ALL/ -Wa,-force_cpusubtype_ALL/g' Makefile
PATH="$HOME/toolchains/powerpc-apple-darwin8/bin:$PATH" make -j8
PATH="$HOME/toolchains/powerpc-apple-darwin8/bin:$PATH" make install
```

This installs static `libSDL.a`, `libSDLmain.a`, headers, `sdl-config`, and `sdl.pc` into `~/toolchains/powerpc-apple-darwin8/powerpc-apple-darwin8/`.

---

## 5. Cross-Compile & Bless Native PPC SheepShaver (with ImGui)

### Compile Host `Darwin/lowmem` Blessing Tool
`Darwin/lowmem.c` patches the Mach-O `__PAGEZERO` segment (`0x0000–0x3000`) to `VM_PROT_ALL` (RWX) for native PPC Real Addressing. It handles endian-swapping (`do_swap`), so compile it with the **host** compiler:

```sh
cd SheepShaver
make links
cd src/Unix
clang -O2 -o Darwin/lowmem Darwin/lowmem.c
NO_CONFIGURE=1 ./autogen.sh
```

### Configure & Build
Pass cached `ac_cv_*` values for the `AC_TRY_RUN` probes (matching `src/MacOSX/config/config-macosx-ppc_32.h`), `PKG_CONFIG="pkg-config --static"` so `sdl.pc`'s `Libs.private` frameworks are linked, and `AS="powerpc-apple-darwin8-as -arch ppc"` so `ppc_asm.S` invokes the Darwin PPC assembler:

```sh
export PATH="$HOME/toolchains/powerpc-apple-darwin8/bin:$PATH"
export PKG_CONFIG_LIBDIR="$HOME/toolchains/powerpc-apple-darwin8/powerpc-apple-darwin8/lib/pkgconfig"

PKG_CONFIG="pkg-config --static" \
CC=powerpc-apple-darwin8-gcc \
CXX=powerpc-apple-darwin8-g++ \
CPP="powerpc-apple-darwin8-gcc -E" \
AS="powerpc-apple-darwin8-as -arch ppc" \
AR=powerpc-apple-darwin8-ar \
RANLIB=powerpc-apple-darwin8-ranlib \
CFLAGS="-O2 -mmacosx-version-min=10.4" \
CXXFLAGS="-O2 -mmacosx-version-min=10.4" \
LDFLAGS="-mmacosx-version-min=10.4 -static-libstdc++ -static-libgcc" \
ac_cv_have_byte_bitfields=yes \
ac_cv_vm_protect_works=yes \
ac_cv_mmap_anon=yes \
ac_cv_mmap_anonymous=no \
ac_cv_mprotect_works=yes \
ac_cv_signal_need_reinstall=no \
ac_cv_sigaction_need_reinstall=no \
ac_cv_have_mach_exceptions=yes \
ac_cv_have_win32_exceptions=no \
ac_cv_have_extended_signals=yes \
ac_cv_have_sigcontext_hack=no \
ac_cv_have_skip_instruction=yes \
ac_cv_file__dev_ptc=no \
./configure \
  --host=powerpc-apple-darwin8 \
  --disable-ppc-emulator \
  --with-sdl1 \
  --enable-sdl-video \
  --enable-sdl-audio \
  --enable-sdl-framework=no \
  --enable-imgui \
  --disable-gfxaccel \
  --disable-sandbox \
  --disable-vosf

make -j8 CPP="powerpc-apple-darwin8-gcc -E" AS="powerpc-apple-darwin8-as -arch ppc"
```

---

## 6. Package & Verify `SheepShaver-Tiger-PPC.app`

```sh
APP="SheepShaver-Tiger-PPC.app"
rm -rf "$APP"
mkdir -p "$APP/Contents/MacOS" "$APP/Contents/Resources"
printf 'APPL????' > "$APP/Contents/PkgInfo"
cp -p SheepShaver "$APP/Contents/MacOS/SheepShaver"
powerpc-apple-darwin8-strip -x "$APP/Contents/MacOS/SheepShaver"
Darwin/lowmem "$APP/Contents/MacOS/SheepShaver"
cp -p ../MacOSX/SheepShaver-tiger.icns "$APP/Contents/Resources/SheepShaver.icns"
cp -p ../MacOSX/SheepVM-tiger.icns "$APP/Contents/Resources/SheepVM.icns"
sed -e 's|$(PRODUCT_BUNDLE_IDENTIFIER)|com.cebix.SheepShaver|g' \
    -e 's|@PACKAGE_VERSION@|2.4|g' \
    -e 's|<string>10.7.0</string>|<string>10.4.0</string>|g' \
    ../MacOSX/Info.plist.in > "$APP/Contents/Info.plist"
plutil -lint "$APP/Contents/Info.plist"
```

### Verification Checks
```sh
file "$APP/Contents/MacOS/SheepShaver"
# Expected: Mach-O executable ppc

powerpc-apple-darwin8-otool -L "$APP/Contents/MacOS/SheepShaver"
# Expected: ONLY stock /System/Library/Frameworks/* + /usr/lib/libSystem.B.dylib + /usr/lib/libobjc.A.dylib

powerpc-apple-darwin8-otool -l "$APP/Contents/MacOS/SheepShaver" | grep -A 8 "segname __PAGEZERO"
# Expected: vmaddr 0x00000000, vmsize 0x00003000, maxprot 0x00000007, initprot 0x00000007
```

---

## 7. Cross-Compile & Package Native PPC Chameleon (`Chameleon.app`)

```sh
cd Chameleon/src/Unix
NO_CONFIGURE=1 ./autogen.sh

export PATH="$HOME/toolchains/powerpc-apple-darwin8/bin:$PATH"
export PKG_CONFIG_LIBDIR="$HOME/toolchains/powerpc-apple-darwin8/powerpc-apple-darwin8/lib/pkgconfig"

PKG_CONFIG="pkg-config --static" \
BUILD_CC=clang \
BUILD_CXX=clang++ \
CC=powerpc-apple-darwin8-gcc \
CXX=powerpc-apple-darwin8-g++ \
CPP="powerpc-apple-darwin8-gcc -E" \
AS="powerpc-apple-darwin8-as -arch ppc" \
AR=powerpc-apple-darwin8-ar \
RANLIB=powerpc-apple-darwin8-ranlib \
CFLAGS="-O2 -mmacosx-version-min=10.4" \
CXXFLAGS="-O2 -mmacosx-version-min=10.4" \
LDFLAGS="-mmacosx-version-min=10.4 -static-libstdc++ -static-libgcc" \
ac_cv_have_byte_bitfields=yes \
ac_cv_vm_protect_works=yes \
ac_cv_mmap_anon=yes \
ac_cv_mmap_anonymous=no \
ac_cv_mprotect_works=yes \
ac_cv_signal_need_reinstall=no \
ac_cv_sigaction_need_reinstall=no \
ac_cv_have_mach_exceptions=yes \
ac_cv_have_win32_exceptions=no \
ac_cv_have_extended_signals=yes \
ac_cv_have_sigcontext_hack=no \
ac_cv_have_skip_instruction=yes \
ac_cv_file__dev_ptc=no \
./configure \
  --host=powerpc-apple-darwin8 \
  --disable-ppc-emulator \
  --with-sdl1 \
  --enable-sdl-framework=no \
  --disable-gfxaccel \
  --disable-sandbox

make -j8
make Chameleon_app
```
