// user_strings_unified.cpp - Unified B2 + SS string tables for Chameleon
// SPDX-License-Identifier: GPL-2.0-or-later

#include "sysdeps.h"
#include "emu_mode.h"
#include "user_strings.h"
#ifdef _WIN32
#include "user_strings_windows.h"
#else
#include "user_strings_unix.h"
#endif

static user_string_def common_strings[] = {
	{STR_READING_ROM_FILE, "Reading ROM file...\n"},
	{STR_SHELL_ERROR_PREFIX, "ERROR: %s\n"},
	{STR_SHELL_WARNING_PREFIX, "WARNING: %s\n"},
	{STR_OK_BUTTON, "OK"},
	{STR_START_BUTTON, "Start"},
	{STR_QUIT_BUTTON, "Quit"},
	{STR_CANCEL_BUTTON, "Cancel"},
	{STR_NO_ROM_FILE_ERR, "Cannot open ROM file."},
	{STR_ROM_FILE_READ_ERR, "Cannot read ROM file."},
	{STR_UNSUPPORTED_ROM_TYPE_ERR, "Unsupported ROM type."},
	{STR_OPEN_WINDOW_ERR, "Cannot open Mac window."},
	{STR_SCSI_BUFFER_ERR, "Cannot allocate SCSI buffer (requested %d bytes). Giving up."},
	{STR_SCSI_SG_FULL_ERR, "SCSI scatter/gather table full. Giving up."},
	{STR_CREATE_VOLUME_WARN, "Cannot create hardfile (%s)."},
	{STR_PREFS_MENU, "Settings"},
	{STR_PREFS_ITEM_ZAP_PRAM, "Zap PRAM File"},
	{STR_VOLUMES_PANE_TITLE, "Volumes"},
	{STR_REMOVE_VOLUME_BUTTON, "Remove"},
	{STR_ADD_VOLUME_PANEL_BUTTON, "Add"},
	{STR_CREATE_VOLUME_PANEL_BUTTON, "Create"},
	{STR_CDROM_DRIVE_CTRL, "CD-ROM Drive"},
	{STR_BOOTDRIVER_CTRL, "Boot From"},
	{STR_BOOT_ANY_LAB, "Any"},
	{STR_BOOT_CDROM_LAB, "CD-ROM"},
	{STR_NOCDROM_CTRL, "Disable CD-ROM Driver"},
	{STR_EXTFS_CTRL, "Unix Root"},
	{STR_ADD_VOLUME_TITLE, "Add Volume"},
	{STR_CREATE_VOLUME_TITLE, "Create Volume File"},
	{STR_GRAPHICS_SOUND_PANE_TITLE, "Graphics/Sound"},
	{STR_VIDEO_TYPE_CTRL, "Video Type"},
	{STR_FRAMESKIP_CTRL, "Window Refresh Rate"},
	{STR_REF_5HZ_LAB, "5 Hz"},
	{STR_REF_7_5HZ_LAB, "7.5 Hz"},
	{STR_REF_10HZ_LAB, "10 Hz"},
	{STR_REF_15HZ_LAB, "15 Hz"},
	{STR_REF_30HZ_LAB, "30 Hz"},
	{STR_REF_60HZ_LAB, "60 Hz"},
	{STR_DISPLAY_X_CTRL, "Width"},
	{STR_DISPLAY_Y_CTRL, "Height"},
	{STR_NOSOUND_CTRL, "Disable Sound Output"},
	{STR_SERIAL_NETWORK_PANE_TITLE, "Serial/Network"},
	{STR_ETHERNET_IF_CTRL, "Ethernet Interface"},
	{STR_MEMORY_MISC_PANE_TITLE, "Memory/Misc"},
	{STR_RAMSIZE_SLIDER, "MacOS RAM Size:"},
	{STR_ROM_FILE_CTRL, "ROM File"},
	{STR_IDLEWAIT_CTRL, "Don't Use CPU When Idle"},
	{STR_WINDOW_TITLE_GRABBED_PRE, " (mouse grabbed, press "},
	{STR_WINDOW_TITLE_GRABBED1, "Ctrl+"},
	{STR_WINDOW_TITLE_GRABBED2, "Alt+"},
	{STR_WINDOW_TITLE_GRABBED4, "Super+"},
	{STR_WINDOW_TITLE_GRABBED_POST, "F5 to release)"},
	{STR_WINDOW_ITEM_REFRESH, "Refresh Rate"},
	{STR_WINDOW_ITEM_MOUNT, "Mount"},
#ifdef _WIN32
	{STR_EXTFS_NAME, "My Computer"},
	{STR_EXTFS_VOLUME_NAME, "My Computer"},
#else
	{STR_EXTFS_NAME, "Unix Directory Tree"},
	{STR_EXTFS_VOLUME_NAME, "Unix"},
#endif
	{STR_IGNORESEGV_CTRL, "Ignore Illegal Memory Accesses"},
	{STR_NO_XVISUAL_ERR, "Cannot obtain appropriate X visual."},
	{STR_UNSUPP_DEPTH_ERR, "Unsupported color depth of screen."},
	{STR_VOSF_INIT_ERR, "Cannot initialize Video on SEGV signals."},
	{STR_SIG_INSTALL_ERR, "Cannot install %s handler (%s)."},
	{STR_BLOCKING_NET_SOCKET_WARN, "Cannot set non-blocking I/O to net socket (%s). Ethernet will not be available."},
	{STR_NO_SHEEP_NET_DRIVER_WARN, "Cannot open %s (%s). Ethernet will not be available."},
	{STR_SHEEP_NET_ATTACH_WARN, "Cannot attach to Ethernet card (%s). Ethernet will not be available."},
	{STR_TUN_TAP_CONFIG_WARN, "Cannot configure TUN/TAP device (%s). Ethernet will not be available."},
	{STR_SLIRP_NO_DNS_FOUND_WARN, "Cannot get DNS address. Ethernet will not be available."},
	{STR_SCSI_DEVICE_OPEN_WARN, "Cannot open %s (%s). SCSI Manager access to this device will be disabled."},
	{STR_SCSI_DEVICE_NOT_SCSI_WARN, "%s doesn't seem to comply to the Generic SCSI API. SCSI Manager access to this device will be disabled."},
	{STR_NO_AUDIO_DEV_WARN, "Cannot open %s (%s). Audio output will be disabled."},
	{STR_NO_AUDIO_WARN, "No audio device found, audio output will be disabled."},
	{STR_KEYCODE_FILE_WARN, "Cannot open keycode translation file %s (%s)."},
	{STR_KEYCODE_VENDOR_WARN, "Cannot find vendor '%s' in keycode translation file %s."},
#ifdef _WIN32
	{STR_SIGSEGV_INSTALL_ERR, "Cannot install SIGSEGV handler (%s)."},
	{STR_NO_WIN32_NT_4, "Basilisk II / SheepShaver does not run on Windows NT versions less than 4.0."},
#endif
	{-1, NULL}
};

static user_string_def b2_strings[] = {
	{STR_ABOUT_TEXT1, "Basilisk II V%d.%d"},
	{STR_ABOUT_TEXT2, "by Christian Bauer et al."},
	{STR_GUI_ERROR_PREFIX, "Basilisk II error:\n%s"},
	{STR_ERROR_ALERT_TITLE, "Basilisk II Error"},
	{STR_GUI_WARNING_PREFIX, "Basilisk II warning:\n%s"},
	{STR_WARNING_ALERT_TITLE, "Basilisk II Warning"},
	{STR_ABOUT_TITLE, "About Basilisk II"},
	{STR_NO_MEM_ERR, "Not enough free memory."},
	{STR_NOT_ENOUGH_MEMORY_ERR, "Your computer does not have enough memory to run Basilisk II."},
	{STR_NO_RAM_AREA_ERR, "Not enough memory to create RAM area."},
	{STR_NO_ROM_AREA_ERR, "Not enough memory to create ROM area."},
	{STR_ROM_SIZE_ERR, "Invalid ROM file size. Basilisk II requires a 512K or 1MB MacII ROM."},
	{STR_SMALL_RAM_WARN, "Selected less than 1MB Mac RAM, using 1MB."},
	{STR_VOLUME_IS_MOUNTED_WARN, "The volume '%s' is mounted under Unix. Basilisk II will try to unmount it."},
	{STR_CANNOT_UNMOUNT_WARN, "The volume '%s' could not be unmounted. Basilisk II will not use it."},
	{STR_PREFS_TITLE, "Basilisk II Settings"},
	{STR_PREFS_ITEM_START, "Start Basilisk II"},
	{STR_PREFS_ITEM_QUIT, "Quit Basilisk II"},
	{STR_VOLUMES_CTRL, "Mac Volumes"},
	{STR_HARDFILE_SIZE_CTRL, "Size (MB)"},
	{STR_SCSI_PANE_TITLE, "SCSI"},
	{STR_SCSI_ID_0, "ID 0"},
	{STR_SCSI_ID_1, "ID 1"},
	{STR_SCSI_ID_2, "ID 2"},
	{STR_SCSI_ID_3, "ID 3"},
	{STR_SCSI_ID_4, "ID 4"},
	{STR_SCSI_ID_5, "ID 5"},
	{STR_SCSI_ID_6, "ID 6"},
	{STR_GRAPHICS_CTRL, "Graphics"},
	{STR_WINDOW_LAB, "Window"},
	{STR_FULLSCREEN_LAB, "Fullscreen"},
	{STR_SOUND_CTRL, "Sound"},
	{STR_SERIALA_CTRL, "Modem Port"},
	{STR_SERIALB_CTRL, "Printer Port"},
	{STR_ETHER_ENABLE_CTRL, "Enable Ethernet"},
	{STR_UDPTUNNEL_CTRL, "Tunnel MacOS Networking over UDP"},
	{STR_UDPPORT_CTRL, "UDP Port Number"},
	{STR_RAMSIZE_FMT, "%ld MB"},
	{STR_MODELID_CTRL, "Mac Model ID"},
	{STR_MODELID_5_LAB, "Mac IIci (MacOS 7.x)"},
	{STR_MODELID_14_LAB, "Quadra 900 (MacOS 8.x)"},
	{STR_CPU_CTRL, "CPU Type"},
	{STR_CPU_68020_LAB, "68020"},
	{STR_CPU_68020_FPU_LAB, "68020 with FPU"},
	{STR_CPU_68030_LAB, "68030"},
	{STR_CPU_68030_FPU_LAB, "68030 with FPU"},
	{STR_CPU_68040_LAB, "68040"},
	{STR_WINDOW_TITLE, "Basilisk II"},
	{STR_WINDOW_MENU, "Basilisk II"},
	{STR_SUSPEND_WINDOW_TITLE, "Basilisk II suspended. Press space to reactivate."},
	{STR_NO_XSERVER_ERR, "Cannot connect to X server '%s'."},
	{STR_NO_FBDEVICE_FILE_ERR, "Cannot open frame buffer device specification file %s (%s)."},
	{STR_FBDEV_NAME_ERR, "The %s frame buffer is not supported in %d bit mode."},
	{STR_FBDEV_MMAP_ERR, "Cannot mmap() the frame buffer memory (%s)."},
	{STR_NO_DEV_ZERO_ERR, "Cannot open /dev/zero (%s)."},
	{STR_LOW_MEM_MMAP_ERR, "Cannot map Low Memory Globals (%s)."},
	{STR_SIGALTSTACK_ERR, "Cannot install alternate signal stack (%s)."},
	{STR_TIMER_CREATE_ERR, "Cannot create timer (%s)."},
	{STR_TIMER_SETTIME_ERR, "Cannot start timer (%s)."},
	{STR_TICK_THREAD_ERR, "Cannot create 60Hz thread (%s)."},
	{STR_AUDIO_FORMAT_WARN, "Audio hardware doesn't seem to support necessary format. Audio output will be disabled."},
	{-1, NULL}
};

static user_string_def ss_strings[] = {
	{STR_ABOUT_TEXT1, "SheepShaver V%d.%d"},
	{STR_ABOUT_TEXT2, "by Christian Bauer and Mar\"c\" Hellwig"},
	{STR_GUI_ERROR_PREFIX, "SheepShaver error:\n%s"},
	{STR_ERROR_ALERT_TITLE, "SheepShaver Error"},
	{STR_GUI_WARNING_PREFIX, "SheepShaver warning:\n%s"},
	{STR_WARNING_ALERT_TITLE, "SheepShaver Warning"},
	{STR_ABOUT_TITLE, "About SheepShaver"},
	{STR_NOT_ENOUGH_MEMORY_ERR, "Your computer does not have enough memory to run SheepShaver."},
	{STR_ROM_SIZE_ERR, "Invalid ROM file size. SheepShaver requires a 4MB PCI PowerMac ROM."},
	{STR_SMALL_RAM_WARN, "Selected less than 16MB Mac RAM, using 16MB."},
	{STR_VOLUME_IS_MOUNTED_WARN, "The volume '%s' is mounted under Linux. Basilisk II will try to unmount it."},
	{STR_CANNOT_UNMOUNT_WARN, "The volume '%s' could not be unmounted. SheepShaver will not use it."},
	{STR_PREFS_TITLE, "SheepShaver Settings"},
	{STR_PREFS_ITEM_START, "Start SheepShaver"},
	{STR_PREFS_ITEM_QUIT, "Quit SheepShaver"},
	{STR_HARDFILE_SIZE_CTRL, "Size (MiB)"},
	{STR_RAMSIZE_FMT, "%d MB"},
	{STR_WINDOW_TITLE, "SheepShaver"},
	{STR_WINDOW_MENU, "SheepShaver"},
	{STR_SUSPEND_WINDOW_TITLE, "SheepShaver suspended. Press Space to reactivate."},
	{STR_NO_KERNEL_DATA_ERR, "Cannot create Kernel Data area: %s (%08x)."},
	{STR_RAM_HIGHER_THAN_ROM_ERR, "RAM area higher than ROM area. Try to decrease the MacOS RAM size."},
	{STR_POWER_INSTRUCTION_ERR, "Your Mac program is using POWER instructions which are not supported by SheepShaver.\n(pc %p, sp %p, opcode %08lx)"},
	{STR_MEM_ACCESS_ERR, "Your Mac program made an illegal %s %s access to address %p.\n(pc %p, 68k pc %p, sp %p)"},
	{STR_MEM_ACCESS_READ, "read"},
	{STR_MEM_ACCESS_WRITE, "write"},
	{STR_UNKNOWN_SEGV_ERR, "Your Mac program did something terribly stupid.\n(pc %p, 68k pc %p, sp %p, opcode %08lx)"},
	{STR_NO_NAME_REGISTRY_ERR, "Cannot find Name Registry. Giving up."},
	{STR_FULL_SCREEN_ERR, "Cannot open full screen display: %s (%08x)."},
	{STR_GFXACCEL_CTRL, "QuickDraw Acceleration"},
	{STR_8_BIT_CTRL, "8 Bit"},
	{STR_16_BIT_CTRL, "15 Bit"},
	{STR_32_BIT_CTRL, "32 Bit"},
	{STR_SERPORTA_CTRL, "Modem Port"},
	{STR_SERPORTB_CTRL, "Printer Port"},
	{STR_NONET_CTRL, "Disable Ethernet"},
	{STR_NO_XSERVER_ERR, "Cannot connect to X server %s."},
	{STR_NO_DEV_ZERO_ERR, "Cannot open /dev/zero: %s."},
	{STR_LOW_MEM_MMAP_ERR, "Cannot map Low Memory Globals: %s."},
	{STR_SIGALTSTACK_ERR, "Cannot install alternate signal stack (%s). It seems that you need a newer kernel."},
	{STR_AUDIO_FORMAT_WARN, "/dev/dsp doesn't support signed 16 bit format. Audio output will be disabled."},
	{STR_KD_SHMGET_ERR, "Cannot create SHM segment for Kernel Data: %s."},
	{STR_KD_SHMAT_ERR, "Cannot map first Kernel Data area: %s."},
	{STR_KD2_SHMAT_ERR, "Cannot map second Kernel Data area: %s."},
	{STR_ROM_MMAP_ERR, "Cannot map ROM: %s."},
	{STR_RAM_MMAP_ERR, "Cannot map RAM: %s."},
	{STR_RAM_ROM_MMAP_ERR, "Cannot map area for RAM and ROM: %s."},
	{STR_RAM_AREA_TOO_HIGH_ERR, "Cannot map usable RAM area. Try to decrease the MacOS RAM size."},
	{STR_SHEEP_MEM_MMAP_ERR, "Cannot map SheepShaver Data area: %s."},
	{STR_PROC_CPUINFO_WARN, "Cannot open /proc/cpuinfo (%s). Assuming 100MHz PowerPC 604."},
	{-1, NULL}
};

static const char *find_string(const user_string_def *table, int num)
{
	for (int i = 0; table[i].num >= 0; i++) {
		if (table[i].num == num) {
			return table[i].str;
		}
	}
	return NULL;
}

const char *GetString(int num)
{
	const char *s = find_string(IsPPCMode() ? ss_strings : b2_strings, num);
	if (s) {
		return s;
	}
	s = find_string(common_strings, num);
	if (s) {
		return s;
	}
	return "<unknown>";
}

#ifdef _WIN32
std::unique_ptr<wchar_t[]> GetStringW(int num)
{
	auto str = GetString(num);
	if (str == nullptr)
		return nullptr;

	auto length = MultiByteToWideChar(CP_ACP, 0, str, -1, nullptr, 0);
	if (length == 0)
		return nullptr;

	auto p = std::unique_ptr<wchar_t[]>(new wchar_t[length]);
	MultiByteToWideChar(CP_ACP, 0, str, -1, p.get(), length);
	return p;
}
#endif
