// emu_runtime.h - Runtime dispatch table bridging shared drivers to B2/SS cores
// SPDX-License-Identifier: GPL-2.0-or-later

#ifndef CHAMELEON_EMU_RUNTIME_H
#define CHAMELEON_EMU_RUNTIME_H

#include <stddef.h>
#include <stdint.h>
#include "sysdeps.h"
#include "emu_mode.h"

struct M68kRegisters;

struct EmuRuntime {
	// Memory accessors (used by shared peripheral/platform drivers; CPU cores stay inlined)
	uint8 *(*mac2host)(uint32 addr);
	uint32 (*host2mac)(uint8 *addr);
	uint32 (*read8)(uint32 addr);
	uint32 (*read16)(uint32 addr);
	uint32 (*read32)(uint32 addr);
	void   (*write8)(uint32 addr, uint32 v);
	void   (*write16)(uint32 addr, uint32 v);
	void   (*write32)(uint32 addr, uint32 v);

	// 68k execution & interrupts
	void (*execute68k)(uint32 addr, M68kRegisters *r);
	void (*execute68k_trap)(uint16 trap, M68kRegisters *r);
	void (*trigger_interrupt)(void);
	void (*set_interrupt_flag)(uint32 flag);

	// Core utilities called by shared drivers
	void (*quit_emulator)(void);
	void (*mount_volume)(void *fh);
	int  (*find_free_drive_number)(int num);
	void (*file_disk_layout)(loff_t size, uint8 *data, loff_t &start_byte, loff_t &real_size);
	uint32 (*time_to_mac_time)(time_t t);
	time_t (*mac_time_to_time)(uint32 t);
	void (*cdrom_open_done)(void);
	void (*patch_after_startup)(void);
	void (*video_quit_fullscreen)(void);
	void (*serial_interrupt)(void);
	void (*zap_pram)(void);

	// Shared driver mode-specific hooks
	void (*adb_move_mouse_abs)(int mx, int my, uint32 mouse_base);
	void (*slirp_output)(const uint8 *pkt, int pkt_len);

	// Mode-specific synthetic EmulOp opcodes used by shared extfs.cpp
	uint16 emul_op_extfs_comm;
	uint16 emul_op_extfs_hfs;

	// Core entry points
	int (*run_emulator)(int argc, char **argv);
};

extern EmuRuntime g_emu;

// Core registration functions (implemented in libchameleon_b2 and libchameleon_ss)
namespace b2 {
	void RegisterRuntime(EmuRuntime &rt);
	int RunEmulator(int argc, char **argv);
}
namespace ss {
	void RegisterRuntime(EmuRuntime &rt);
	int RunEmulator(int argc, char **argv);
}

#endif /* CHAMELEON_EMU_RUNTIME_H */
