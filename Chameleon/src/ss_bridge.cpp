// ss_bridge.cpp - Registers SheepShaver (PPC) core callbacks into Chameleon EmuRuntime
// SPDX-License-Identifier: GPL-2.0-or-later

#include "sysdeps.h"
#include "cpu_emulation.h"
#include "emul_op.h"
#include "main.h"
#include "macos_util.h"
#include "rom_patches.h"
#include "thunks.h"
#include "video.h"
#include "xpram.h"
#include "emu_runtime.h"

extern "C" void ss_slirp_output(const uint8 *pkt, int pkt_len);

namespace ss {

extern void CDROMOpenDone(void);
extern void SerialInterrupt(void);

static void adb_move_mouse_abs(int mx, int my, uint32 mouse_base)
{
	M68kRegisters r;
	static const uint8 proc_template[] = {
		0x2f, 0x08,		// move.l a0,-(sp)
		0x2f, 0x00,		// move.l d0,-(sp)
		0x2f, 0x01,		// move.l d1,-(sp)
		0x70, 0x01,		// moveq #1,d0 (MoveTo)
		0xaa, 0xdb,		// CursorDeviceDispatch
		M68K_RTS >> 8, M68K_RTS & 0xff
	};
	BUILD_SHEEPSHAVER_PROCEDURE(proc);
	r.a[0] = ReadMacInt32(mouse_base + 4);
	r.d[0] = mx;
	r.d[1] = my;
	Execute68k(proc, &r);
}

void RegisterRuntime(EmuRuntime &rt)
{
	rt = {};
	rt.mac2host = [](uint32 addr) { return Mac2HostAddr(addr); };
	rt.host2mac = [](uint8 *addr) { return Host2MacAddr(addr); };
	rt.read8    = [](uint32 addr) { return ReadMacInt8(addr); };
	rt.read16   = [](uint32 addr) { return ReadMacInt16(addr); };
	rt.read32   = [](uint32 addr) { return ReadMacInt32(addr); };
	rt.write8   = [](uint32 addr, uint32 v) { WriteMacInt8(addr, v); };
	rt.write16  = [](uint32 addr, uint32 v) { WriteMacInt16(addr, v); };
	rt.write32  = [](uint32 addr, uint32 v) { WriteMacInt32(addr, v); };

	rt.execute68k        = Execute68k;
	rt.execute68k_trap   = Execute68kTrap;
	rt.trigger_interrupt = TriggerInterrupt;
	rt.set_interrupt_flag = SetInterruptFlag;

	rt.quit_emulator          = QuitEmulator;
	rt.mount_volume           = MountVolume;
	rt.find_free_drive_number = FindFreeDriveNumber;
	rt.file_disk_layout       = FileDiskLayout;
	rt.time_to_mac_time       = TimeToMacTime;
	rt.mac_time_to_time       = MacTimeToTime;
	rt.cdrom_open_done        = CDROMOpenDone;
	rt.patch_after_startup    = PatchAfterStartup;
	rt.video_quit_fullscreen  = VideoQuitFullScreen;
	rt.serial_interrupt       = SerialInterrupt;
	rt.zap_pram               = ZapPRAM;

	rt.adb_move_mouse_abs = adb_move_mouse_abs;
	rt.slirp_output       = ss_slirp_output;

	rt.emul_op_extfs_comm = M68K_EMUL_OP_EXTFS_COMM;
	rt.emul_op_extfs_hfs  = M68K_EMUL_OP_EXTFS_HFS;

	rt.run_emulator = RunEmulator;
}

} // namespace ss
