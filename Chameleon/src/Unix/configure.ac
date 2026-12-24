dnl Process this file with autoconf to produce a configure script.
dnl Chameleon: Unified Basilisk II (68k) + SheepShaver (PowerPC) Emulator

AC_INIT([Chameleon], [1.0])
AC_CONFIG_SRCDIR([../main_chameleon.cpp])
AC_CONFIG_AUX_DIR([../../../BasiliskII/src/Unix])
AC_CONFIG_HEADERS([config.h])
AC_PREREQ([2.69])

dnl Feature options (defaults: SDL2, sandbox enabled, DIRECT_ADDRESSING; Dear ImGui is required)
AC_ARG_ENABLE(sdl-framework, [  --enable-sdl-framework  use SDL framework on macOS [default=yes]], [WANT_SDL_FRAMEWORK=$enableval], [WANT_SDL_FRAMEWORK=yes])
AC_ARG_WITH(sdl-framework-prefix, [  --with-sdl-framework-prefix=PFX  prefix where SDL framework is installed], [SDL_FRAMEWORK="$withval"], [SDL_FRAMEWORK="/Library/Frameworks"])
AC_ARG_WITH(sdl1,            [  --with-sdl1             use SDL 1.x rather than SDL 2.x [default=no]], [if test "x$withval" = "xyes"; then WANT_SDL1=yes; fi], [])
AC_ARG_WITH(sdl3,            [  --with-sdl3             use SDL 3.x rather than SDL 2.x [default=no]], [if test "x$withval" = "xyes"; then WANT_SDL3=yes; fi], [])
AC_ARG_ENABLE(ppc-emulator,  [  --enable-ppc-emulator   use the PowerPC CPU emulator [default=auto]], [WANT_EMULATED_PPC=$enableval], [WANT_EMULATED_PPC=auto])
AC_ARG_ENABLE(sandbox,       [  --enable-sandbox        enable OS sandboxing for emulator processes [default=yes]], [WANT_SANDBOX=$enableval], [WANT_SANDBOX=yes])
AC_ARG_ENABLE(gfxaccel,      [  --enable-gfxaccel       enable OpenGL gfxaccel compositor and RAVE 3D for PPC mode [default=auto]], [WANT_GFXACCEL=$enableval], [WANT_GFXACCEL=auto])

if test "x$WANT_SDL1" = "xyes" -a "x$WANT_SDL3" = "xyes"; then
  AC_MSG_ERROR([--with-sdl1 and --with-sdl3 cannot be used together.])
elif test "x$WANT_SDL1" = "xyes"; then
  WANT_SDL_VERSION_MAJOR=1
elif test "x$WANT_SDL3" = "xyes"; then
  WANT_SDL_VERSION_MAJOR=3
else
  WANT_SDL_VERSION_MAJOR=2
fi

AC_CANONICAL_TARGET

AC_PROG_CC
AC_PROG_CPP
AC_PROG_CXX
AC_PROG_INSTALL
AC_CHECK_TOOL([AR], [ar], [ar])
AC_CHECK_TOOL([WINDRES], [windres])
AC_PROG_MAKE_SET

dnl Host compiler for build-time codegen tools (build68k, gencpu, lowmem)
if test "$cross_compiling" = "yes"; then
  BUILD_CC=${BUILD_CC:-cc}
  BUILD_CXX=${BUILD_CXX:-c++}
else
  BUILD_CC=${BUILD_CC:-$CC}
  BUILD_CXX=${BUILD_CXX:-$CXX}
fi
AC_SUBST(BUILD_CC)
AC_SUBST(BUILD_CXX)

dnl Check for 32-bit PowerPC target CPU
HAVE_PPC=no
AC_MSG_CHECKING([for 32-bit PowerPC target CPU])
AC_COMPILE_IFELSE([AC_LANG_PROGRAM([], [
#if (defined(__powerpc__) || defined(__ppc__)) && !defined(__powerpc64__) && !defined(__ppc64__)
  return 0;
#else
#error not 32-bit powerpc
#endif
])], [AC_MSG_RESULT([yes]); HAVE_PPC=yes], [AC_MSG_RESULT([no])])

EMULATED_PPC=yes
case "$WANT_EMULATED_PPC" in
  auto)
    case "$target_os" in
      darwin*) test "x$HAVE_PPC" = "xyes" && EMULATED_PPC=no ;;
    esac
    ;;
  no)
    if test "x$HAVE_PPC" != "xyes"; then
      AC_MSG_ERROR([--disable-ppc-emulator requires a 32-bit PowerPC target CPU.])
    fi
    EMULATED_PPC=no
    ;;
esac

dnl C++17 required for Dear ImGui launcher and std::filesystem
CXXFLAGS="$CXXFLAGS -std=c++17"

dnl OS classification
case "$target_os" in
  darwin*)            OS_TYPE="darwin" ;;
  linux*)             OS_TYPE="linux" ;;
  freebsd*)           OS_TYPE="freebsd" ;;
  netbsd*)            OS_TYPE="netbsd" ;;
  mingw*|msys*|cygwin*) OS_TYPE="windows" ;;
  *)                  OS_TYPE="unix" ;;
esac

WIN_RES_OBJS=""
if test "$OS_TYPE" = "windows" -a -n "$WINDRES"; then
  WIN_RES_OBJS="\$(OBJ_COMMON)/Chameleon_res.o"
fi
AC_SUBST(WIN_RES_OBJS)

dnl Standard headers & types
AC_SYS_LARGEFILE
AC_C_BIGENDIAN
AC_C_INLINE
AC_CHECK_SIZEOF(short, 2)
AC_CHECK_SIZEOF(int, 4)
AC_CHECK_SIZEOF(long, 8)
AC_CHECK_SIZEOF(long long, 8)
AC_CHECK_SIZEOF(void *, 8)
AC_CHECK_SIZEOF(float, 4)
AC_CHECK_SIZEOF(double, 8)
AC_CHECK_SIZEOF(long double, 16)

AC_CHECK_HEADERS([unistd.h fcntl.h sys/types.h sys/time.h sys/mman.h mach/vm_map.h mach/mach.h mach/mach_init.h \
  inttypes.h stdint.h stdlib.h string.h stdio.h wchar.h dirent.h fenv.h float.h util.h pty.h \
  sys/socket.h sys/ioctl.h sys/filio.h sys/bitypes.h sys/wait.h sys/poll.h sys/select.h \
  arpa/inet.h netinet/in.h net/if.h AvailabilityMacros.h IOKit/storage/IOBlockStorageDevice.h])

AC_DEFINE(TIME_WITH_SYS_TIME, 1, [Define if you can safely include both <sys/time.h> and <time.h>.])
AC_DEFINE(RETSIGTYPE, void, [Define as the return type of signal handlers.])
AC_DEFINE(HOST_FLOAT_FORMAT, IEEE_FLOAT_FORMAT, [Define host floating point format.])

AC_CHECK_TYPES([loff_t, caddr_t, socklen_t], [], [], [
#include <sys/types.h>
#ifdef HAVE_SYS_SOCKET_H
#include <sys/socket.h>
#endif
])

AC_SEARCH_LIBS([openpty], [util bsd])
AC_CHECK_FUNCS([strdup strerror cfmakeraw strlcpy clock_gettime clock_nanosleep nanosleep usleep \
  sigaction signal poll mmap mprotect munmap shmget shmat inet_aton openpty \
  vm_allocate vm_deallocate vm_protect \
  ceil ceilf floor floorf trunc truncf round roundf exp2 exp2f log2 log2f pow log log10 \
  sin cos tan sinh cosh tanh asin acos atan asinh acosh atanh sqrt fabs isinf isnan])

dnl Pthreads (required on Unix)
AC_SEARCH_LIBS([pthread_create], [pthread npth c_r PTL], [], [
  AC_MSG_ERROR([You need POSIX threads (pthreads) to build Chameleon.])
])
AC_CHECK_HEADER([pthread.h], [], [
  AC_MSG_ERROR([pthread.h is required to build Chameleon.])
])
AC_CHECK_FUNCS([pthread_cond_init pthread_cancel pthread_mutexattr_setprotocol pthread_mutexattr_settype pthread_mutexattr_setpshared pthread_testcancel sem_init])
AC_CHECK_LIB(m, sin)

dnl Platform frameworks & exception handling
if test "$OS_TYPE" = "darwin"; then
  AC_DEFINE(HAVE_MACH_VM, 1, [Define if Mach VM is available.])
  AC_DEFINE(HAVE_MACH_EXCEPTIONS, 1, [Define if Mach exceptions are available.])
  AC_DEFINE(HAVE_MACH_TASK_SELF, 1, [Define if mach_task_self is available.])
  AC_DEFINE(HAVE_FRAMEWORK_APPKIT, 1, [Define if AppKit framework is available.])
  AC_DEFINE(HAVE_FRAMEWORK_CARBON, 1, [Define if Carbon framework is available.])
  AC_DEFINE(HAVE_FRAMEWORK_IOKIT, 1, [Define if IOKit framework is available.])
  AC_DEFINE(HAVE_FRAMEWORK_COREFOUNDATION, 1, [Define if CoreFoundation framework is available.])
  LIBS="$LIBS -framework AppKit -framework Carbon -framework IOKit -framework CoreFoundation"
  AC_MSG_CHECKING([whether compiler supports framework Metal])
  saved_LIBS="$LIBS"
  LIBS="$LIBS -framework Metal"
  AC_LINK_IFELSE([AC_LANG_PROGRAM([], [])], [
    AC_MSG_RESULT([yes])
  ], [
    AC_MSG_RESULT([no])
    LIBS="$saved_LIBS"
  ])
else
  AC_DEFINE(HAVE_SIGINFO_T, 1, [Define if siginfo_t is available for SIGSEGV recovery.])
fi

dnl POSIX mmap anonymous / /dev/zero
AC_DEFINE(HAVE_MMAP_VM, 1, [Define if mmap VM allocation is available.])
AC_DEFINE(HAVE_MMAP_ANON, 1, [Define if MAP_ANON is available.])
case "$OS_TYPE:$target_cpu" in
  darwin:*|linux:x86_64|linux:amd64|linux:i?86|linux:aarch64|linux:arm64|freebsd:x86_64|freebsd:amd64|freebsd:i?86|netbsd:x86_64|netbsd:amd64|netbsd:i?86)
    AC_DEFINE(HAVE_SIGSEGV_SKIP_INSTRUCTION, 1, [Define if sigsegv can skip faulting instructions.])
    ;;
esac

dnl Core emulator features (Dear ImGui is always enabled in Chameleon)
if test "x$EMULATED_PPC" = "xyes"; then
  AC_DEFINE(EMULATED_PPC, 1, [Define if using a PowerPC CPU emulator.])
fi
AC_DEFINE(HAVE_SLIRP, 1, [Define to enable Slirp user-mode networking.])
AC_DEFINE(SUPPORTS_EXTFS, 1, [Define to enable ExtFS host filesystem.])
if test "$WANT_SDL_VERSION_MAJOR" != "1"; then
  AC_DEFINE(BINCUE, 1, [Define to enable BIN/CUE CD-ROM support.])
  BINCUE_SRCS="bincue.cpp"
else
  BINCUE_SRCS=""
fi
AC_DEFINE(ENABLE_IMGUI, 1, [Define if using Dear ImGui UI.])

dnl SDL1 / SDL2 / SDL3 detection
PKG_PROG_PKG_CONFIG
if test "$WANT_SDL_VERSION_MAJOR" = "3"; then
  PKG_CHECK_MODULES([sdl3], [sdl3 >= 3.0], [
    CFLAGS="$CFLAGS $sdl3_CFLAGS"
    CXXFLAGS="$CXXFLAGS $sdl3_CFLAGS"
    LIBS="$LIBS $sdl3_LIBS"
    AC_DEFINE(USE_SDL3, 1, [Define if using SDL3.])
  ], [
    AC_MSG_ERROR([SDL3 requested via --with-sdl3 but not found.])
  ])
  IMGUI_SDL_SRCS="imgui_backend_sdl3.cpp imgui_file_dialog.cpp imgui_impl_sdl3.cpp imgui_impl_sdlrenderer3.cpp"
elif test "$WANT_SDL_VERSION_MAJOR" = "1"; then
  SDL1_EXTRA_SRCS=""
  if test "$OS_TYPE" = "darwin" -a "$WANT_SDL_FRAMEWORK" = "yes" -a "$cross_compiling" != "yes" -a -d "$SDL_FRAMEWORK/SDL.framework"; then
    CFLAGS="$CFLAGS -F$SDL_FRAMEWORK -I$SDL_FRAMEWORK/SDL.framework/Headers"
    CXXFLAGS="$CXXFLAGS -F$SDL_FRAMEWORK -I$SDL_FRAMEWORK/SDL.framework/Headers"
    case "$target_os" in
      darwin8*) LIBS="$LIBS -F$SDL_FRAMEWORK -framework SDL" ;;
      *)        LIBS="$LIBS -F$SDL_FRAMEWORK -framework SDL -Wl,-rpath,$SDL_FRAMEWORK" ;;
    esac
    AC_DEFINE(HAVE_FRAMEWORK_SDL, 1, [Define if SDL framework is available.])
    SDL1_EXTRA_SRCS="SDLMain.m"
  else
    PKG_CHECK_MODULES([sdl], [sdl >= 1.2], [
      CFLAGS="$CFLAGS $sdl_CFLAGS"
      CXXFLAGS="$CXXFLAGS $sdl_CFLAGS"
      LIBS="$LIBS $sdl_LIBS"
    ], [
      AC_PATH_PROG(SDL_CONFIG, sdl-config)
      if test -n "$SDL_CONFIG"; then
        CFLAGS="$CFLAGS `$SDL_CONFIG --cflags`"
        CXXFLAGS="$CXXFLAGS `$SDL_CONFIG --cflags`"
        LIBS="$LIBS `$SDL_CONFIG --libs`"
      else
        AC_MSG_ERROR([SDL 1.2 not found.])
      fi
    ])
  fi
  if test "$OS_TYPE" = "darwin"; then
    LIBS="$LIBS -framework OpenGL"
  elif test "$OS_TYPE" = "windows"; then
    LIBS="$LIBS -lopengl32"
  else
    PKG_CHECK_MODULES([gl], [gl], [
      CFLAGS="$CFLAGS $gl_CFLAGS"
      CXXFLAGS="$CXXFLAGS $gl_CFLAGS"
      LIBS="$LIBS $gl_LIBS"
    ], [
      AC_CHECK_LIB(GL, glBegin, [
        LIBS="$LIBS -lGL"
      ], [
        AC_MSG_ERROR([SDL1 ImGui backend requires OpenGL (libGL).])
      ])
    ])
  fi
  IMGUI_SDL_SRCS="imgui_backend_sdl1.cpp imgui_file_dialog_native.cpp $SDL1_EXTRA_SRCS"
else
  if test "$OS_TYPE" = "darwin" -a "$WANT_SDL_FRAMEWORK" = "yes" -a -d "$SDL_FRAMEWORK/SDL2.framework"; then
    CFLAGS="$CFLAGS -F$SDL_FRAMEWORK -I$SDL_FRAMEWORK/SDL2.framework/Headers"
    CXXFLAGS="$CXXFLAGS -F$SDL_FRAMEWORK -I$SDL_FRAMEWORK/SDL2.framework/Headers"
    LIBS="$LIBS -F$SDL_FRAMEWORK -framework SDL2 -Wl,-rpath,$SDL_FRAMEWORK"
    AC_DEFINE(HAVE_FRAMEWORK_SDL2, 1, [Define if SDL2 framework is available.])
  else
    PKG_CHECK_MODULES([sdl2], [sdl2 >= 2.0], [
      CFLAGS="$CFLAGS $sdl2_CFLAGS"
      CXXFLAGS="$CXXFLAGS $sdl2_CFLAGS"
      LIBS="$LIBS $sdl2_LIBS"
    ], [
      AC_PATH_PROG(SDL2_CONFIG, sdl2-config)
      if test -n "$SDL2_CONFIG"; then
        CFLAGS="$CFLAGS `$SDL2_CONFIG --cflags`"
        CXXFLAGS="$CXXFLAGS `$SDL2_CONFIG --cflags`"
        LIBS="$LIBS `$SDL2_CONFIG --libs`"
      else
        AC_MSG_ERROR([SDL2 not found.])
      fi
    ])
  fi
  IMGUI_SDL_SRCS="imgui_backend_sdl2.cpp imgui_file_dialog_native.cpp imgui_impl_sdl2.cpp imgui_impl_sdlrenderer2.cpp"
fi
AC_DEFINE(USE_SDL, 1, [Define if using SDL.])
AC_DEFINE(USE_SDL_VIDEO, 1, [Define if using SDL video.])
AC_DEFINE(USE_SDL_AUDIO, 1, [Define if using SDL audio.])

dnl OpenGL + gfxaccel (SDL2 PPC mode)
USE_GFXACCEL=no
if test "$WANT_SDL_VERSION_MAJOR" = "2" -a "$WANT_GFXACCEL" != "no"; then
  if test "$OS_TYPE" = "darwin"; then
    LIBS="$LIBS -framework OpenGL"
    USE_GFXACCEL=yes
  elif test "$OS_TYPE" = "windows"; then
    LIBS="$LIBS -lopengl32"
    USE_GFXACCEL=yes
  else
    AC_CHECK_LIB(GL, glGetError, [
      LIBS="$LIBS -lGL"
      USE_GFXACCEL=yes
    ])
  fi
fi
GFXACCEL_SRCS=""
if test "$USE_GFXACCEL" = "yes"; then
  AC_DEFINE(ENABLE_GFXACCEL, 1, [Define to enable OpenGL gfxaccel compositor and RAVE 3D.])
  AC_DEFINE(GFXACCEL_USE_OPENGL, 1, [Define to use OpenGL for gfxaccel.])
  GFXACCEL_SRCS="display_mode_controller.cpp rave_dispatch.cpp rave_draw_context.cpp rave_engine.cpp gl/gl_compositor.cpp gl/rave_gl_renderer.cpp sdl/vbl_source_sdl.cpp"
fi

dnl OS Sandboxing
SANDBOX_SRCS=""
if test "$WANT_SANDBOX" = "yes" -a "$OS_TYPE" = "linux"; then
  AC_CHECK_HEADER([linux/landlock.h], [], [
    AC_MSG_WARN([linux/landlock.h not found (requires Linux 5.13+ headers); disabling OS sandboxing.])
    WANT_SANDBOX=no
  ])
fi
if test "$WANT_SANDBOX" = "yes"; then
  AC_DEFINE(ENABLE_SANDBOX, 1, [Define if OS sandboxing is enabled for emulator processes.])
  if test "$OS_TYPE" = "darwin"; then
    SANDBOX_SRCS="vm_sandbox.cpp vm_sandbox_macos.cpp"
  elif test "$OS_TYPE" = "linux"; then
    SANDBOX_SRCS="vm_sandbox.cpp vm_sandbox_linux.cpp"
  else
    SANDBOX_SRCS="vm_sandbox.cpp"
  fi
fi

dnl Platform-specific common sources (sys_unix.cpp is already in COMMON_SRCS)
if test "$OS_TYPE" = "darwin"; then
  if test "$ac_cv_sizeof_void_p" = "4"; then
    CLIP_MACOSX_SRC="clip_macosx.cpp"
  else
    CLIP_MACOSX_SRC="clip_macosx64.mm pict.c"
  fi
  PLAT_COMMON_SRCS="sys_darwin.cpp extfs_macosx.cpp $CLIP_MACOSX_SRC utils_macosx.mm chameleon_icon_macos.mm"
  OS_DEFINES="-DOS_darwin"
else
  PLAT_COMMON_SRCS="extfs_unix.cpp clip_dummy.cpp"
  OS_DEFINES="-DOS_$OS_TYPE"
fi

dnl Probe NATMEM_OFFSET for SheepShaver DIRECT_ADDRESSING (emulated PPC only)
if test "x$EMULATED_PPC" = "xyes"; then
  if test "$ac_cv_sizeof_void_p" = "4"; then
    NATMEM_FALLBACK="0x10000000"
  else
    NATMEM_FALLBACK="0x400000000000"
  fi
  AC_MSG_CHECKING([for SheepShaver DIRECT_ADDRESSING NATMEM_OFFSET])
  AC_RUN_IFELSE([AC_LANG_SOURCE([[
#include <stdio.h>
#include <stdint.h>
#include <sys/mman.h>
#ifndef MAP_ANON
#define MAP_ANON MAP_ANONYMOUS
#endif
int main(void) {
  static const uintptr_t candidates[] = {
#if UINTPTR_MAX > 0xffffffffULL
    0x400000000000ULL, 0x200000000000ULL, 0x100000000000ULL,
#endif
    0x40000000ULL, 0x20000000ULL, 0x10000000ULL, 0
  };
  for (int i = 0; candidates[i]; i++) {
    void *p = mmap((void *)candidates[i], 0x10000, PROT_READ|PROT_WRITE, MAP_PRIVATE|MAP_ANON, -1, 0);
    if (p == (void *)candidates[i]) {
      munmap(p, 0x10000);
      printf("0x%llx\n", (unsigned long long)candidates[i]);
      return 0;
    }
    if (p != MAP_FAILED) munmap(p, 0x10000);
  }
  return 1;
}
  ]])], [
    NATMEM_OFFSET=`./conftest$ac_exeext`
    AC_MSG_RESULT([$NATMEM_OFFSET])
    AC_DEFINE_UNQUOTED(NATMEM_OFFSET, $NATMEM_OFFSET, [Base offset for SheepShaver direct addressing.])
  ], [
    AC_MSG_RESULT([$NATMEM_FALLBACK (fallback)])
    AC_DEFINE_UNQUOTED(NATMEM_OFFSET, $NATMEM_FALLBACK, [Base offset for SheepShaver direct addressing.])
  ], [
    AC_MSG_RESULT([$NATMEM_FALLBACK (cross)])
    AC_DEFINE_UNQUOTED(NATMEM_OFFSET, $NATMEM_FALLBACK, [Base offset for SheepShaver direct addressing.])
  ])
fi

AC_SUBST(OS_DEFINES)
AC_SUBST(BINCUE_SRCS)
AC_SUBST(GFXACCEL_SRCS)
AC_SUBST(IMGUI_SDL_SRCS)
AC_SUBST(SANDBOX_SRCS)
AC_SUBST(PLAT_COMMON_SRCS)

dnl Perl is required for gen_icon_data.pl (and genexec.pl when emulated PPC is enabled)
AC_PATH_PROG(PERL, perl)
if test -z "$PERL"; then
  AC_MSG_ERROR([perl is required to build Chameleon.])
fi

dnl PPC CPU backend (emulated kpx_cpu vs native PowerPC)
USE_PPC_JIT=no
SS_JIT_SRCS=""
SS_JIT_DEFS=""
COMMON_JIT_DEFS=""
BLESS="true"
if test "x$EMULATED_PPC" = "xyes"; then
  case "$OS_TYPE:$target_cpu" in
    darwin:arm|darwin:arm64|darwin:aarch64|linux:aarch64|linux:arm64|*:x86_64|*:amd64|*:i?86)
      USE_PPC_JIT=yes
      SS_JIT_SRCS="jit-cache.cpp basic-dyngen.cpp jit-helpers.cpp ppc-dyngen.cpp ppc-jit.cpp"
      SS_JIT_DEFS="-DENABLE_DYNGEN=1 -DUSE_PPC_JIT=1"
      COMMON_JIT_DEFS="-DUSE_PPC_JIT=1"
      ;;
  esac
  SS_CPU_SRCS="ieeefp.cpp mathlib.cpp $SS_JIT_SRCS ppc-cpu.cpp ppc-decode.cpp ppc-execute.cpp ppc-translate.cpp utils-cpuinfo.cpp sheepshaver_glue.cpp ppc-dis.c"
else
  SS_CPU_SRCS="paranoia.cpp ppc_asm.S"
  if test "$OS_TYPE" = "darwin" -a "x$HAVE_PPC" = "xyes"; then
    AC_DEFINE(PAGEZERO_HACK, 1, [Define if the __PAGEZERO Mach-O Low Memory Globals hack works on this system.])
    LDFLAGS="$LDFLAGS -pagezero_size 0x3000"
    BLESS='$(OBJ_SS)/lowmem'
  fi
fi
AC_CHECK_TOOL(STRIP, strip, strip)
ICNS_SUFFIX=""
case "$target_os" in
  darwin8*) ICNS_SUFFIX="-tiger" ;;
esac
AC_SUBST(STRIP)
AC_SUBST(ICNS_SUFFIX)
AC_SUBST(PERL)
AC_SUBST(SS_CPU_SRCS)
AC_SUBST(SS_JIT_DEFS)
AC_SUBST(COMMON_JIT_DEFS)
AC_SUBST(BLESS)

AC_CONFIG_FILES([Makefile])
AC_OUTPUT

echo ""
echo "Chameleon configuration summary:"
echo "  Target OS ............... : $OS_TYPE"
echo "  SDL major version ....... : SDL$WANT_SDL_VERSION_MAJOR"
echo "  OS Sandboxing ........... : $WANT_SANDBOX"
echo "  PPC OpenGL gfxaccel ..... : $USE_GFXACCEL"
echo "  PowerPC CPU emulator .... : $EMULATED_PPC"
echo "  PPC JIT compiler ........ : $USE_PPC_JIT"
echo "  Addressing mode ......... : DIRECT_ADDRESSING (B2) / $(test "x$EMULATED_PPC" = "xyes" && echo "DIRECT_ADDRESSING (SS)" || echo "REAL_ADDRESSING (SS native PPC)")"
echo ""
