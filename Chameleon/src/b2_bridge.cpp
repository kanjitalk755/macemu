// b2_bridge.cpp - Registers Basilisk II (68k) core callbacks into Chameleon EmuRuntime
// SPDX-License-Identifier: GPL-2.0-or-later

#include "sysdeps.h"
#include "cpu_emulation.h"
#include "emul_op.h"
#include "main.h"
#include "macos_util.h"
#include "rom_patches.h"
#include "video.h"
#include "xpram.h"
#include "emu_runtime.h"

extern void CDROMOpenDone(void);

extern "C" void b2_slirp_output(const uint8 *pkt, int pkt_len);

namespace b2 {

extern void SerialInterrupt(void);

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

	rt.execute68k        = [](uint32 addr, M68kRegisters *r) { Execute68k(addr, r); };
	rt.execute68k_trap   = [](uint16 trap, M68kRegisters *r) { Execute68kTrap(trap, r); };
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

	rt.adb_move_mouse_abs = NULL;
	rt.slirp_output       = b2_slirp_output;

	rt.emul_op_extfs_comm = M68K_EMUL_OP_EXTFS_COMM;
	rt.emul_op_extfs_hfs  = M68K_EMUL_OP_EXTFS_HFS;

	rt.run_emulator = RunEmulator;
}

} // namespace b2
