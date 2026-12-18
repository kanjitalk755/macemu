// emu_mode.h - Runtime/compile-time architecture mode & namespace helpers
// SPDX-License-Identifier: GPL-2.0-or-later

#ifndef EMU_MODE_H
#define EMU_MODE_H

#ifdef __cplusplus

// Runtime/compile-time mode & namespace isolation for Chameleon (see Chameleon/README.md).
#ifdef CHAMELEON_UNIFIED

enum class EmuArch {
	M68k,
	PPC
};

extern EmuArch g_emu_arch;

inline bool IsPPCMode()
{
	return g_emu_arch == EmuArch::PPC;
}

#define B2_NS_BEGIN namespace b2 {
#define B2_NS_END   }

#else /* !CHAMELEON_UNIFIED */

#if __cplusplus >= 201103L
#define EMU_MODE_INLINE constexpr
#else
#define EMU_MODE_INLINE inline
#endif

#if defined(SHEEPSHAVER) || defined(POWERPC_ROM)
EMU_MODE_INLINE bool IsPPCMode() { return true; }
#else
EMU_MODE_INLINE bool IsPPCMode() { return false; }
#endif

#undef EMU_MODE_INLINE

#define B2_NS_BEGIN
#define B2_NS_END

#endif /* CHAMELEON_UNIFIED */

#ifdef CHAMELEON_SS_CORE
#define SS_NS_BEGIN namespace ss {
#define SS_NS_END   }
#define SS_NS       ss::
#define SS_NS_USING using namespace ss;
#else
#define SS_NS_BEGIN
#define SS_NS_END
#define SS_NS
#define SS_NS_USING
#endif

struct EmuConfigPaths {
	const char *prefs_file;      // ".sheepshaver_prefs" / ".basilisk_ii_prefs"
	const char *xpram_file;      // ".sheepshaver_nvram" / ".basilisk_ii_xpram"
	const char *xdg_subdir;      // "SheepShaver"        / "BasiliskII"
	const char *xdg_xpram_file;  // "nvram"              / "xpram"
};

inline const EmuConfigPaths &GetEmuConfigPaths(bool ppc = IsPPCMode())
{
	static const EmuConfigPaths b2_paths = {
		".basilisk_ii_prefs", ".basilisk_ii_xpram", "BasiliskII", "xpram"
	};
	static const EmuConfigPaths ss_paths = {
		".sheepshaver_prefs", ".sheepshaver_nvram", "SheepShaver", "nvram"
	};
	return ppc ? ss_paths : b2_paths;
}

#endif /* __cplusplus */

#endif /* EMU_MODE_H */
