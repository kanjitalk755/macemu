dnl Process this file with autoconf to produce a configure script.
dnl Chameleon: Unified Basilisk II (68k) + SheepShaver (PowerPC) Emulator (Windows/MinGW)

AC_INIT([Chameleon], [1.0])
AC_CONFIG_SRCDIR([../main_chameleon.cpp])
AC_CONFIG_AUX_DIR([../../../BasiliskII/src/Unix])
AC_CONFIG_HEADERS([config.h])
AC_PREREQ([2.69])

dnl Feature options
AC_ARG_ENABLE(jit,      [  --enable-jit            enable PowerPC JIT compiler [default=yes]], [WANT_JIT=$enableval], [WANT_JIT=yes])
AC_ARG_WITH(sdl3,       [  --with-sdl3             use SDL 3.x rather than SDL 2.x [default=no]], [if test "x$withval" = "xyes"; then WANT_SDL_VERSION_MAJOR=3; else WANT_SDL_VERSION_MAJOR=2; fi], [WANT_SDL_VERSION_MAJOR=2])
AC_ARG_ENABLE(sandbox,  [  --enable-sandbox        enable OS sandboxing for emulator processes [default=yes]], [WANT_SANDBOX=$enableval], [WANT_SANDBOX=yes])
AC_ARG_ENABLE(gfxaccel, [  --enable-gfxaccel       enable OpenGL gfxaccel compositor and RAVE 3D for PPC mode [default=auto]], [WANT_GFXACCEL=$enableval], [WANT_GFXACCEL=auto])

AC_CANONICAL_HOST
AC_CANONICAL_TARGET

AC_PROG_CC
AC_PROG_CPP
AC_PROG_CXX
AC_PROG_MAKE_SET
AC_PROG_EGREP
AC_PROG_LN_S
AC_CHECK_TOOL([AR], [ar], [ar])
AC_CHECK_TOOL([STRIP], [strip], [strip])
AC_CHECK_TOOL([WINDRES], [windres])
AC_PATH_PROG([PERL], [perl])
if test -z "$PERL"; then
  AC_MSG_ERROR([perl is required to build Chameleon.])
fi

dnl C++17 + NOMINMAX required for Dear ImGui launcher and std::filesystem
CXXFLAGS="$CXXFLAGS -std=gnu++17 -DNOMINMAX"

dnl Standard headers & types
AC_SYS_LARGEFILE
AC_C_BIGENDIAN
AC_C_CONST
AC_C_INLINE
AC_CHECK_SIZEOF(short, 2)
AC_CHECK_SIZEOF(int, 4)
AC_CHECK_SIZEOF(long, 4)
AC_CHECK_SIZEOF(long long, 8)
AC_CHECK_SIZEOF(void *, 4)
AC_CHECK_SIZEOF(float, 4)
AC_CHECK_SIZEOF(double, 8)
AC_CHECK_SIZEOF(long double, 12)
AC_TYPE_OFF_T
AC_CHECK_TYPES([loff_t, caddr_t, socklen_t])
AC_TYPE_SIZE_T

AC_DEFINE(TIME_WITH_SYS_TIME, 1, [Define if you can safely include both <sys/time.h> and <time.h>.])
AC_DEFINE(RETSIGTYPE, void, [Define as the return type of signal handlers.])
AC_DEFINE(HOST_FLOAT_FORMAT, IEEE_FLOAT_FORMAT, [Define host floating point format.])

AC_CHECK_FUNCS([strdup strerror exp2f log2f exp2 log2 floorf roundf ceilf truncf floor round ceil trunc])

dnl Win32 VM & exception handling
AC_DEFINE(HAVE_WIN32_VM, 1, [Define if your system has a working Win32-based memory allocator.])
AC_DEFINE(HAVE_WIN32_EXCEPTIONS, 1, [Define if your system supports Windows exceptions.])
AC_DEFINE(HAVE_SIGSEGV_SKIP_INSTRUCTION, 1, [Define if we can ignore the fault (instruction skipping in SIGSEGV handler).])

dnl Core emulator features
AC_DEFINE(EMULATED_PPC, 1, [Define if using a PowerPC CPU emulator.])
AC_DEFINE(HAVE_SLIRP, 1, [Define to enable Slirp user-mode networking.])
AC_DEFINE(SUPPORTS_EXTFS, 1, [Define to enable ExtFS host filesystem.])
AC_DEFINE(BINCUE, 1, [Define to enable BIN/CUE CD-ROM support.])
AC_DEFINE(ENABLE_IMGUI, 1, [Define if using Dear ImGui preferences editor.])

dnl Slirp flags
AC_SUBST(SLIRP_CFLAGS, "-fno-strict-aliasing -std=gnu99")

dnl Windows resource object
WIN_RES_OBJS=""
if test -n "$WINDRES"; then
  WIN_RES_OBJS="\$(OBJ_COMMON)/Chameleon_res.o"
fi
AC_SUBST(WIN_RES_OBJS)

dnl SDL2 / SDL3
if test "$WANT_SDL_VERSION_MAJOR" = "3"; then
  SDL_CFLAGS=`pkg-config sdl3 --cflags | sed -e 's/\(-I.*include\)/\1\/SDL3/'`
  SDL_LIBS=`pkg-config sdl3 --libs | sed -e 's/-lSDL3/-lSDL3.dll/'`
  AC_DEFINE(USE_SDL3, 1, [Use SDL3])
  IMGUI_SDL_SRCS="imgui_backend_sdl3.cpp imgui_file_dialog.cpp imgui_impl_sdl3.cpp imgui_impl_sdlrenderer3.cpp"
else
  SDL_CFLAGS=`sdl2-config --cflags`
  SDL_LIBS=`sdl2-config --static-libs`
  AC_DEFINE(USE_SDL2, 1, [Use SDL2])
  IMGUI_SDL_SRCS="imgui_backend_sdl2.cpp imgui_file_dialog_native.cpp imgui_impl_sdl2.cpp imgui_impl_sdlrenderer2.cpp"
  LIBS="$LIBS -lcomdlg32 -lole32 -luuid"
fi
AC_SUBST(SDL_CFLAGS)
AC_SUBST(SDL_LIBS)
AC_SUBST(IMGUI_SDL_SRCS)
AC_DEFINE(USE_SDL, 1, [Define to enable SDL support.])
AC_DEFINE(USE_SDL_VIDEO, 1, [Define to enable SDL video graphics support.])
AC_DEFINE(USE_SDL_AUDIO, 1, [Define to enable SDL audio support.])

LIBS="$LIBS -lshell32 -lws2_32 -lwsock32 -liphlpapi"

dnl OS sandboxing (Win32 Job Object)
SANDBOX_SRCS=""
if test "x$WANT_SANDBOX" = "xyes"; then
  AC_DEFINE(ENABLE_SANDBOX, 1, [Define if OS sandboxing is enabled for emulator processes.])
  SANDBOX_SRCS="vm_sandbox.cpp vm_sandbox_win.cpp"
fi
AC_SUBST(SANDBOX_SRCS)

dnl OpenGL gfxaccel compositor and RAVE 3D backend (requires SDL2 + opengl32)
GFXACCEL_SRCS=""
if test "x$WANT_GFXACCEL" = "xauto"; then
  if test "$WANT_SDL_VERSION_MAJOR" = "2"; then
    WANT_GFXACCEL=yes
  else
    WANT_GFXACCEL=no
  fi
elif test "x$WANT_GFXACCEL" = "xyes"; then
  if test "$WANT_SDL_VERSION_MAJOR" != "2"; then
    AC_MSG_ERROR([--enable-gfxaccel requires SDL2.])
  fi
fi
if test "x$WANT_GFXACCEL" = "xyes"; then
  AC_DEFINE(ENABLE_GFXACCEL, 1, [Define to enable OpenGL gfxaccel compositor and RAVE 3D.])
  AC_DEFINE(GFXACCEL_USE_OPENGL, 1, [Define to use OpenGL for gfxaccel.])
  LIBS="$LIBS -lopengl32"
  GFXACCEL_SRCS="display_mode_controller.cpp rave_dispatch.cpp rave_draw_context.cpp rave_engine.cpp gl_compositor.cpp rave_gl_renderer.cpp vbl_source_sdl.cpp"
fi
AC_SUBST(GFXACCEL_SRCS)

dnl PowerPC CPU emulator + JIT (32-bit x86)
SS_CPU_SRCS="ieeefp.cpp mathlib.cpp ppc-cpu.cpp ppc-decode.cpp ppc-execute.cpp ppc-translate.cpp utils-cpuinfo.cpp sheepshaver_glue.cpp ppc-dis.c"
COMMON_JIT_DEFS=""
SS_JIT_DEFS=""
case "$target_cpu" in
  x86_64* | aarch64* | arm64*)
    CXXFLAGS="$CXXFLAGS -DMEM_BULK -fpermissive"
    WANT_JIT="no"
    ;;
esac
if test "x$WANT_JIT" = "xyes"; then
  AC_DEFINE(ENABLE_DYNGEN, 1, [Define to enable dyngen engine])
  SS_CPU_SRCS="jit-cache.cpp basic-dyngen.cpp jit-helpers.cpp ppc-dyngen.cpp ppc-jit.cpp $SS_CPU_SRCS"
  COMMON_JIT_DEFS="-DUSE_PPC_JIT=1"
  SS_JIT_DEFS="-DUSE_JIT -DUSE_PPC_JIT=1"
fi
AC_SUBST(SS_CPU_SRCS)
AC_SUBST(COMMON_JIT_DEFS)
AC_SUBST(SS_JIT_DEFS)

dnl Strip -g from default GCC flags (matches BasiliskII/SheepShaver Windows builds)
CFLAGS=`echo $CFLAGS | sed -e 's/-g\b//g'`
CXXFLAGS=`echo $CXXFLAGS | sed -e 's/-g\b//g'`

AC_CONFIG_FILES([Makefile])
AC_OUTPUT

echo
echo "Chameleon (Windows) configuration summary:"
echo "  SDL version ............. : SDL${WANT_SDL_VERSION_MAJOR}"
echo "  PowerPC JIT ............. : $WANT_JIT"
echo "  PPC OpenGL gfxaccel ..... : $WANT_GFXACCEL"
echo "  OS sandboxing ........... : $WANT_SANDBOX"
echo
echo "Configuration done. Now type \"make\"."
