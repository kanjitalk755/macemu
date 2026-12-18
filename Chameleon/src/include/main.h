// main.h - Unified general definitions for Chameleon shared drivers
// SPDX-License-Identifier: GPL-2.0-or-later

#ifndef MAIN_H
#define MAIN_H

#include <stddef.h>
#include "emu_runtime.h"

// 68k register structure (identical layout across B2, SS, and Chameleon)
struct M68kRegisters {
	uint32 d[8];
	uint32 a[8];
	uint16 sr;
};

// Platform-specific alerts & lifecycle
extern void ErrorAlert(const char *text);
extern void ErrorAlert(int string_id);
extern void WarningAlert(const char *text);
extern void WarningAlert(int string_id);
extern bool ChoiceAlert(const char *text, const char *pos, const char *neg);

static inline void QuitEmulator(void)
{
	if (g_emu.quit_emulator) {
		g_emu.quit_emulator();
	}
}

static inline void CDROMOpenDone(void)
{
	if (g_emu.cdrom_open_done) {
		g_emu.cdrom_open_done();
	}
}

static inline void PatchAfterStartup(void)
{
	if (g_emu.patch_after_startup) {
		g_emu.patch_after_startup();
	}
}

// Mutexes (non-recursive)
struct B2_mutex;
extern B2_mutex *B2_create_mutex(void);
extern void B2_lock_mutex(B2_mutex *mutex);
extern void B2_unlock_mutex(B2_mutex *mutex);
extern void B2_delete_mutex(B2_mutex *mutex);

// Unified interrupt flags (aligned across B2 and SS)
enum {
	INTFLAG_60HZ = 1,
	INTFLAG_VIA = 1,
	INTFLAG_1HZ = 2,
	INTFLAG_SERIAL = 4,
	INTFLAG_ETHER = 8,
	INTFLAG_AUDIO = 16,
	INTFLAG_TIMER = 32,
	INTFLAG_ADB = 64,
	INTFLAG_NMI = 128
};

static inline void SetInterruptFlag(uint32 flag) { g_emu.set_interrupt_flag(flag); }

// vde switch variable
extern char *vde_sock;

// Array length
#if __cplusplus >= 201103L || (_MSC_VER >= 1900 && defined __cplusplus)
template <typename T, size_t size>
constexpr size_t lengthof(T (& a)[size])
{
	return size;
}
#else
#define lengthof(a) (sizeof(a) / sizeof(a[0]))
#endif

#endif /* MAIN_H */
