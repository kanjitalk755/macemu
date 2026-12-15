dnl Process this file with autoconf to produce a configure script.
dnl Written in 2002 by Christian Bauer

AC_INIT([SheepShaver],[2.3],[Christian.Bauer@uni-mainz.de],[SheepShaver])
AC_CONFIG_SRCDIR(main_windows.cpp)
AC_CONFIG_AUX_DIR(../Unix)
AC_PREREQ([2.52])
AC_CONFIG_HEADERS([config.h])

dnl Canonical system information.
AC_CANONICAL_HOST
AC_CANONICAL_TARGET

dnl Options.
AC_ARG_ENABLE(jit,          [  --enable-jit            enable JIT compiler [default=yes]], [WANT_JIT=$enableval], [WANT_JIT=yes])
AC_ARG_ENABLE(vosf,         [  --enable-vosf           enable video on SEGV signals [default=no]], [WANT_VOSF=$enableval], [WANT_VOSF=no])
AC_ARG_WITH(sdl3,            [  --with-sdl3             use SDL 3.x, rather than SDL 2.x [default=no]], [WANT_SDL_VERSION_MAJOR=3], [WANT_SDL_VERSION_MAJOR=2])
AC_ARG_ENABLE(imgui,         [  --enable-imgui          use Dear ImGui preferences editor (requires SDL2 or SDL3) [default=yes]], [WANT_IMGUI=$enableval], [WANT_IMGUI=yes])
AC_ARG_ENABLE(sandbox,       [  --enable-sandbox        enable OS sandboxing for emulator processes [default=yes]], [WANT_SANDBOX=$enableval], [WANT_SANDBOX=yes])
AC_ARG_ENABLE(gfxaccel,      [  --enable-gfxaccel       enable OpenGL gfxaccel compositor and RAVE 3D (requires SDL2) [default=auto]], [WANT_GFXACCEL=$enableval], [WANT_GFXACCEL=auto])

AC_ARG_WITH(bincue,   
  AS_HELP_STRING([--with-bincue], [Allow cdrom image files in bin/cue mode]))

dnl Checks for programs.
AC_PROG_CC
AC_PROG_CPP
AC_PROG_CXX
AC_PROG_MAKE_SET
AC_PROG_EGREP
AC_PROG_LN_S
AC_PATH_PROG(PERL, [perl])
AC_CHECK_TOOL(WINDRES, windres)

dnl We use Dear ImGui (SDL3 or SDL2) if enabled.
PREFS_EDITOR_SRCS="../dummy/prefs_editor_dummy.cpp"
if [[ "x$WANT_IMGUI" = "xyes" ]]; then
  if [[ "$WANT_SDL_VERSION_MAJOR" != "3" -a "$WANT_SDL_VERSION_MAJOR" != "2" ]]; then
    AC_MSG_ERROR([--enable-imgui requires SDL2 or SDL3.])
  fi
  CXXFLAGS="$CXXFLAGS -std=gnu++17 -DNOMINMAX"
  AC_DEFINE(ENABLE_IMGUI, 1, [Define if using Dear ImGui preferences editor.])
  PREFS_EDITOR_SRCS="../SDL/prefs_editor_imgui.cpp ../SDL/imgui_prefs_ui.cpp ../SDL/launcher_app.cpp ../SDL/vm_process.cpp ../third_party/imgui/imgui.cpp ../third_party/imgui/imgui_draw.cpp ../third_party/imgui/imgui_tables.cpp ../third_party/imgui/imgui_widgets.cpp ../third_party/imgui/misc/cpp/imgui_stdlib.cpp"
  if [[ "x$WANT_SANDBOX" = "xyes" ]]; then
    AC_DEFINE(ENABLE_SANDBOX, 1, [Define if OS sandboxing is enabled for emulator processes.])
    PREFS_EDITOR_SRCS="$PREFS_EDITOR_SRCS ../SDL/vm_sandbox.cpp ../SDL/vm_sandbox_win.cpp"
  fi
  LIBS="$LIBS -lshell32"
  if [[ "$WANT_SDL_VERSION_MAJOR" = "3" ]]; then
    PREFS_EDITOR_SRCS="$PREFS_EDITOR_SRCS ../SDL/imgui_backend_sdl3.cpp ../SDL/imgui_file_dialog.cpp ../third_party/imgui/backends/imgui_impl_sdl3.cpp ../third_party/imgui/backends/imgui_impl_sdlrenderer3.cpp"
  else
    PREFS_EDITOR_SRCS="$PREFS_EDITOR_SRCS ../SDL/imgui_backend_sdl2.cpp ../SDL/imgui_file_dialog_sdl2.cpp ../third_party/imgui/backends/imgui_impl_sdl2.cpp ../third_party/imgui/backends/imgui_impl_sdlrenderer2.cpp"
    LIBS="$LIBS -lcomdlg32 -lole32 -luuid"
  fi
else
  WANT_SANDBOX=no
fi
AC_SUBST(PREFS_EDITOR_SRCS)

dnl OpenGL gfxaccel compositor and RAVE 3D backend (requires SDL2 + opengl32).
GFXACCEL_SRCS=""
if [[ "x$WANT_GFXACCEL" = "xauto" ]]; then
  if [[ "$WANT_SDL_VERSION_MAJOR" = "2" ]]; then
    WANT_GFXACCEL=yes
  else
    WANT_GFXACCEL=no
  fi
elif [[ "x$WANT_GFXACCEL" = "xyes" ]]; then
  if [[ "$WANT_SDL_VERSION_MAJOR" != "2" ]]; then
    AC_MSG_ERROR([--enable-gfxaccel requires SDL2.])
  fi
fi
if [[ "x$WANT_GFXACCEL" = "xyes" ]]; then
  if [[ "x$WANT_IMGUI" != "xyes" ]]; then
    CXXFLAGS="$CXXFLAGS -std=gnu++14 -DNOMINMAX"
  fi
  AC_DEFINE(ENABLE_GFXACCEL, 1, [Define to enable OpenGL gfxaccel compositor and RAVE 3D.])
  AC_DEFINE(GFXACCEL_USE_OPENGL, 1, [Define to use OpenGL for gfxaccel.])
  CPPFLAGS="$CPPFLAGS -I../gfxaccel -I../gfxaccel/include -I../gfxaccel/gl"
  LIBS="$LIBS -lopengl32"
  GFXACCEL_SRCS="../gfxaccel/display_mode_controller.cpp ../gfxaccel/rave_dispatch.cpp ../gfxaccel/rave_draw_context.cpp ../gfxaccel/rave_engine.cpp ../gfxaccel/gl/gl_compositor.cpp ../gfxaccel/gl/rave_gl_renderer.cpp ../gfxaccel/gl/vbl_source_sdl.cpp"
fi
AC_SUBST(GFXACCEL_SRCS)

dnl We use 64-bit file size support if possible.
AC_SYS_LARGEFILE

dnl Checks for header files.
AC_HEADER_STDC


dnl Checks for typedefs, structures, and compiler characteristics.
AC_C_BIGENDIAN
AC_C_CONST
AC_C_INLINE
AC_CHECK_SIZEOF(short, 2)
AC_CHECK_SIZEOF(int, 4)
AC_CHECK_SIZEOF(long, 4)
AC_CHECK_SIZEOF(long long, 8)
AC_CHECK_SIZEOF(float, 4)
AC_CHECK_SIZEOF(double, 8)
AC_CHECK_SIZEOF(void *, 4)
AC_TYPE_OFF_T
AC_CHECK_TYPES(loff_t)
AC_TYPE_SIZE_T

dnl Checks for library functions.
AC_CHECK_FUNCS(strdup strerror)
AC_CHECK_FUNCS(exp2f log2f exp2 log2)
AC_CHECK_FUNCS(floorf roundf ceilf truncf)
AC_CHECK_FUNCS(floor round ceil trunc)

dnl Define a macro that translates a yesno-variable into a C macro definition
dnl to be put into the config.h file
dnl $1 -- the macro to define
dnl $2 -- the value to translate
dnl $3 -- template name
AC_DEFUN([AC_TRANSLATE_DEFINE], [
    if [[ "x$2" = "xyes" -o "x$2" = "xguessing yes" ]]; then
        AC_DEFINE($1, 1, $3)
    fi
])

dnl Check that VirtualAlloc(), VirtualProtect() work
AC_CACHE_CHECK([whether VirtualProtect works],
  ac_cv_VirtualProtect_works, [
  AC_LANG_SAVE
  AC_LANG([C++])
  ac_cv_VirtualProtect_works=yes
  dnl First the tests that should segfault
  for test_def in NONE_READ NONE_WRITE READ_WRITE; do
    AC_RUN_IFELSE([AC_LANG_SOURCE([[
      #define HAVE_WIN32_VM 1
      #define CONFIGURE_TEST_VM_MAP
      #define TEST_VM_PROT_$test_def
      #include "../CrossPlatform/vm_alloc.cpp"
    ]])],[ac_cv_VirtualProtect_works=no],[rm -f core],[ac_cv_VirtualProtect_works="yes"])
  done
  AC_RUN_IFELSE([AC_LANG_SOURCE([[
    #define HAVE_WIN32_VM 1
    #define CONFIGURE_TEST_VM_MAP
    #define TEST_VM_PROT_RDWR_WRITE
    #include "../CrossPlatform/vm_alloc.cpp"
  ]])],[],[ac_cv_VirtualProtect_works=no],[ac_cv_VirtualProtect_works="yes"])
  AC_LANG_RESTORE
  ]
)
if [[ "x$ac_cv_VirtualProtect_works" = "xyes" ]]; then
  AC_DEFINE(HAVE_WIN32_VM, 1, [Define if your system has a working Win32-based memory allocator.])
else
  AC_MSG_ERROR([Sorry, Windows VM functions don't work as expected on your system.])
fi

dnl Check if Windows exceptions are supported.
AC_CACHE_CHECK([whether your system supports Windows exceptions],
  ac_cv_have_win32_exceptions, [
  AC_LANG_SAVE
  AC_LANG([C++])
  AC_RUN_IFELSE([AC_LANG_SOURCE([[
    #define HAVE_WIN32_EXCEPTIONS 1
    #define CONFIGURE_TEST_SIGSEGV_RECOVERY
    #include "../CrossPlatform/vm_alloc.cpp"
    #include "../CrossPlatform/sigsegv.cpp"
  ]])],[ac_cv_have_win32_exceptions=yes],[ac_cv_have_win32_exceptions=no],[ac_cv_have_win32_exceptions="yes"])
  AC_LANG_RESTORE
  ]
)
if [[ "x$ac_cv_have_win32_exceptions" = "xyes" ]]; then
  AC_DEFINE(HAVE_WIN32_EXCEPTIONS, 1, [Define if your system supports Windows exceptions.])
else
  AC_MSG_ERROR([Sorry, Windows exceptions don't work as expected on your system.])
fi

dnl Check if we can ignore the fault (instruction skipping in SIGSEGV handler)
AC_CACHE_CHECK([whether we can skip instruction in SIGSEGV handler],
  ac_cv_have_skip_instruction, [
  AC_LANG_SAVE
  AC_LANG([C++])
  AC_RUN_IFELSE([AC_LANG_SOURCE([[
    #define HAVE_SIGSEGV_SKIP_INSTRUCTION 1
    #define CONFIGURE_TEST_SIGSEGV_RECOVERY
    #include "../CrossPlatform/vm_alloc.cpp"
    #include "../CrossPlatform/sigsegv.cpp"
  ]])],[ac_cv_have_skip_instruction=yes],[ac_cv_have_skip_instruction=no],[ac_cv_have_skip_instruction="yes"])
  AC_LANG_RESTORE
  ]
)
AC_TRANSLATE_DEFINE(HAVE_SIGSEGV_SKIP_INSTRUCTION, "$ac_cv_have_skip_instruction",
  [Define if we can ignore the fault (instruction skipping in SIGSEGV handler).])

dnl Enable VOSF screen updates with this feature is requested
if [[ "x$WANT_VOSF" = "xyes" ]]; then
    AC_DEFINE(ENABLE_VOSF, 1, [Define if using video enabled on SEGV signals.])
else
    WANT_VOSF=no
fi

dnl Check for GCC 2.7 or higher.
HAVE_GCC27=no
AC_MSG_CHECKING(for GCC 2.7 or higher)
AC_EGREP_CPP(xyes,
[#if __GNUC__ - 1 > 1 || __GNUC_MINOR__ - 1 > 5
  xyes
#endif
], [AC_MSG_RESULT(yes); HAVE_GCC27=yes], AC_MSG_RESULT(no))

dnl Check for GCC 3.0 or higher.
HAVE_GCC30=no
AC_MSG_CHECKING(for GCC 3.0 or higher)
AC_EGREP_CPP(xyes,
[#if __GNUC__ >= 3
  xyes
#endif
], [AC_MSG_RESULT(yes); HAVE_GCC30=yes], AC_MSG_RESULT(no))

dnl Add -fno-strict-aliasing for slirp sources
if [[ "x$HAVE_GCC30" = "xyes" ]]; then
  SAVED_CFLAGS="$CFLAGS"
  CFLAGS="$CFLAGS -fno-strict-aliasing"
  AC_CACHE_CHECK([whether the compiler supports -fno-strict-aliasing],
    ac_cv_gcc_no_strict_aliasing, [
    AC_COMPILE_IFELSE([AC_LANG_PROGRAM([[]], [[]])],[ac_cv_gcc_no_strict_aliasing=yes],[ac_cv_gcc_no_strict_aliasing=no])
  ])
  CFLAGS="$SAVED_CFLAGS"
  if test "x$ac_cv_gcc_no_strict_aliasing" = xyes; then
       AC_SUBST(SLIRP_CFLAGS, "-fno-strict-aliasing -std=gnu99")
  fi
fi

case $host_os in
cygwin)
	CFLAGS="$CFLAGS -mwin32"
	CXXFLAGS="$CXXFLAGS -mwin32"
	;;
esac

dnl BINCUE
AS_IF([test  "x$with_bincue" = "xyes" ], [have_bincue=yes], [have_bincue=no])
AS_IF([test  "x$have_bincue" = "xyes" ], [
   DEFINES="$DEFINES -DBINCUE"
   CPPFLAGS="$CPPFLAGS -DBINCUE"
])

dnl BINCUE overrides
if [[ "x$have_bincue" = "xyes" ]]; then
  EXTRASRCS="$EXTRASRCS bincue.cpp"
fi

dnl CPU emulator sources
CPUSRCS="\
    ../kpx_cpu/src/mathlib/ieeefp.cpp \
    ../kpx_cpu/src/mathlib/mathlib.cpp \
    ../kpx_cpu/src/cpu/ppc/ppc-cpu.cpp \
    ../kpx_cpu/src/cpu/ppc/ppc-decode.cpp \
    ../kpx_cpu/src/cpu/ppc/ppc-execute.cpp \
    ../kpx_cpu/src/cpu/ppc/ppc-translate.cpp \
    ../kpx_cpu/src/utils/utils-cpuinfo.cpp"
CPPFLAGS="$CPPFLAGS -I../kpx_cpu/include -I../kpx_cpu/src"


case "$target_cpu" in
x86_64* | aarch64* | arm64* )
  CXXFLAGS="$CXXFLAGS -DMEM_BULK -fpermissive"
  WANT_JIT="no"
  ;;
esac

dnl Enable JIT compiler, if possible
USE_DYNGEN="no"
USE_PREGENERATED_DYNGEN="no"
if [[ "x$WANT_JIT" = "xyes" ]]; then
  case $host_cpu in
  i?86)
    DYNGEN_OP_FLAGS="-fomit-frame-pointer -mpreferred-stack-boundary=2"
    if [[ "x$HAVE_GCC30" = "xyes" ]]; then
      DYNGEN_OP_FLAGS="$DYNGEN_OP_FLAGS -falign-functions=0"
    else
      DYNGEN_OP_FLAGS="$DYNGEN_OP_FLAGS -malign-functions=0"
    fi
    ;;
  esac

  case $host_os in
  cygwin)
	USE_PREGENERATED_DYNGEN="no"
	;;
  *)
	USE_PREGENERATED_DYNGEN="yes"
	;;
  esac

  USE_DYNGEN="yes"
  DYNGEN_OP_FLAGS="$DYNGEN_OP_FLAGS -finline-limit=10000 -g0"
  if [[ "x$HAVE_GCC30" = "xyes" ]]; then
    DYNGEN_OP_FLAGS="$DYNGEN_OP_FLAGS -fno-reorder-blocks -fno-optimize-sibling-calls"
  fi
  AC_DEFINE(ENABLE_DYNGEN, 1, [Define to enable dyngen engine])
  DYNGENSRCS="\
    ../kpx_cpu/src/cpu/jit/dyngen.c \
    ../kpx_cpu/src/cpu/jit/cxxdemangle.cpp"
  CPUSRCS="\
    ../kpx_cpu/src/cpu/jit/jit-cache.cpp \
    ../kpx_cpu/src/cpu/jit/basic-dyngen.cpp \
    ../kpx_cpu/src/cpu/ppc/ppc-dyngen.cpp \
    ../kpx_cpu/src/cpu/ppc/ppc-jit.cpp $CPUSRCS"
  CPPFLAGS="$CPPFLAGS -DUSE_JIT"
fi
CPUSRCS="$CPUSRCS ../kpx_cpu/sheepshaver_glue.cpp ../kpx_cpu/ppc-dis.c"

dnl We really want SDL for now
if [[ "x$WANT_SDL_VERSION_MAJOR" = "x3" ]]; then
  SDL_CFLAGS=`pkg-config sdl3 --cflags`
  SDL_LIBS=`pkg-config sdl3 --libs | sed -e 's/-lSDL3/-lSDL3.dll/'`
  AC_DEFINE([USE_SDL3], [1], [Use SDL3])
else
  SDL_CFLAGS=`sdl2-config --cflags`
  SDL_LIBS=`sdl2-config --static-libs`
  AC_DEFINE([USE_SDL2], [1], [Use SDL2])
fi
AC_SUBST(SDL_CFLAGS)
AC_SUBST(SDL_LIBS)
AC_DEFINE(USE_SDL, 1, [Define to enable SDL support])
AC_DEFINE(USE_SDL_VIDEO, 1, [Define to enable SDL video graphics support])
AC_DEFINE(USE_SDL_AUDIO, 1, [Define to enable SDL audio support])

dnl Remove the "-g" option if set for GCC.
if [[ "x$HAVE_GCC27" = "xyes" ]]; then
  CFLAGS=`echo $CFLAGS | sed -e 's/-g\b//g'`
  CXXFLAGS=`echo $CXXFLAGS | sed -e 's/-g\b//g'`
fi

dnl Generate Makefile.
AC_SUBST(PERL)
AC_SUBST(USE_DYNGEN)
AC_SUBST(USE_PREGENERATED_DYNGEN)
AC_SUBST(DYNGENSRCS)
AC_SUBST(DYNGEN_OP_FLAGS)
AC_SUBST(CPUSRCS)
AC_SUBST(EXTRASRCS)
AC_CONFIG_FILES([Makefile])
AC_OUTPUT

dnl Print summary.
echo
echo SheepShaver configuration summary:
echo
echo SDL major-version ................ : $WANT_SDL_VERSION_MAJOR
echo Enable JIT compiler .............. : $WANT_JIT
echo Dear ImGui user interface ........ : $WANT_IMGUI
echo OpenGL gfxaccel / RAVE 3D ........ : $WANT_GFXACCEL
echo BINCUE support ................... : $have_bincue
echo Enable VOSF ...................... : $WANT_VOSF
echo
echo "Configuration done. Now type \"make\"."
