// prefs_items_unified.cpp - Combined Basilisk II + SheepShaver preferences items
// SPDX-License-Identifier: GPL-2.0-or-later

#include "sysdeps.h"

#include "emu_mode.h"
#include "sys.h"
#include "prefs.h"

// Superset of Basilisk II (63) and SheepShaver (51) preferences items (0 type conflicts)
prefs_desc common_prefs_items[] = {
	{"displaycolordepth", TYPE_INT32, false, "display color depth"},
	{"disk", TYPE_STRING, true,       "device/file name of Mac volume"},
	{"floppy", TYPE_STRING, true,     "device/file name of Mac floppy drive"},
	{"cdrom", TYPE_STRING, true,      "device/file names of Mac CD-ROM drive"},
	{"extfs", TYPE_STRING, false,     "root path of ExtFS"},
	{"scsi0", TYPE_STRING, false,     "SCSI target for Mac SCSI ID 0"},
	{"scsi1", TYPE_STRING, false,     "SCSI target for Mac SCSI ID 1"},
	{"scsi2", TYPE_STRING, false,     "SCSI target for Mac SCSI ID 2"},
	{"scsi3", TYPE_STRING, false,     "SCSI target for Mac SCSI ID 3"},
	{"scsi4", TYPE_STRING, false,     "SCSI target for Mac SCSI ID 4"},
	{"scsi5", TYPE_STRING, false,     "SCSI target for Mac SCSI ID 5"},
	{"scsi6", TYPE_STRING, false,     "SCSI target for Mac SCSI ID 6"},
	{"screen", TYPE_STRING, false,    "video mode"},
	{"windowmodes", TYPE_INT32, false, "bitmap of allowed window video modes"},
	{"screenmodes", TYPE_INT32, false, "bitmap of allowed fullscreen video modes"},
	{"seriala", TYPE_STRING, false,   "device name of Mac serial port A"},
	{"serialb", TYPE_STRING, false,   "device name of Mac serial port B"},
	{"ether", TYPE_STRING, false,     "device name of Mac ethernet adapter"},
	{"etherconfig", TYPE_STRING, false,"path of network config script"},
	{"udptunnel", TYPE_BOOLEAN, false, "tunnel all network packets over UDP"},
	{"udpport", TYPE_INT32, false,    "IP port number for tunneling"},
	{"udpappletalkonly", TYPE_BOOLEAN, false, "tunnel only AppleTalk over UDP, other packets use ether"},
	{"nonet", TYPE_BOOLEAN, false,    "don't use Ethernet"},
	{"redir", TYPE_STRING, true,      "port forwarding for slirp"},
	{"rom", TYPE_STRING, false,       "path of ROM file"},
	{"bootdrive", TYPE_INT32, false,  "boot drive number"},
	{"bootdriver", TYPE_INT32, false, "boot driver number"},
	{"ramsize", TYPE_INT32, false,    "size of Mac RAM in bytes"},
	{"frameskip", TYPE_INT32, false,  "number of frames to skip in refreshed video modes"},
	{"gfxaccel", TYPE_BOOLEAN, false, "turn on QuickDraw acceleration"},
	{"raveaccel", TYPE_BOOLEAN, false,"enable RAVE 3D acceleration"},
	{"modelid", TYPE_INT32, false,    "Mac Model ID (Gestalt Model ID minus 6)"},
	{"cpu", TYPE_INT32, false,        "CPU type (0 = 68000, 1 = 68010 etc.)"},
	{"cpuclock", TYPE_INT32, false,   "CPU clock [MHz] of system info"},
	{"fpu", TYPE_BOOLEAN, false,      "enable FPU emulation"},
	{"nocdrom", TYPE_BOOLEAN, false,  "don't install CD-ROM driver"},
	{"nosound", TYPE_BOOLEAN, false,  "don't enable sound output"},
	{"noclipconversion", TYPE_BOOLEAN, false, "don't convert clipboard contents"},
	{"nogui", TYPE_BOOLEAN, false,    "disable GUI"},
	{"sandbox", TYPE_BOOLEAN, false,  "enable OS sandboxing for the emulator process"},
	{"jit", TYPE_BOOLEAN, false,      "enable JIT compiler"},
	{"jit68k", TYPE_BOOLEAN, false,   "enable 68k DR emulator"},
	{"jitfpu", TYPE_BOOLEAN, false,   "enable JIT compilation of FPU instructions"},
	{"jitdebug", TYPE_BOOLEAN, false, "enable JIT debugger (requires mon builtin)"},
	{"jitcachesize", TYPE_INT32, false, "translation cache size in KB"},
	{"jitlazyflush", TYPE_BOOLEAN, false, "enable lazy invalidation of translation cache"},
	{"jitinline", TYPE_BOOLEAN, false, "enable translation through constant jumps"},
	{"jitblacklist", TYPE_STRING, false, "blacklist opcodes from translation"},
	{"keyboardtype", TYPE_INT32, false, "hardware keyboard type"},
	{"keycodes", TYPE_BOOLEAN, false, "use keycodes rather than keysyms to decode keyboard"},
	{"keycodefile", TYPE_STRING, false, "path of keycode translation file"},
	{"hardcursor", TYPE_BOOLEAN, false, "hardware mouse cursor"},
	{"mousewheelmode", TYPE_INT32, false, "mouse wheel support (0=page up/down, 1=cursor up/down)"},
	{"mousewheellines", TYPE_INT32, false, "number of lines to scroll in mouse wheel mode 1"},
	{"hotkey", TYPE_INT32, false,     "hotkey modifier"},
	{"scale_nearest", TYPE_BOOLEAN, false, "nearest neighbor scaling"},
	{"scale_integer", TYPE_BOOLEAN, false, "integer scaling"},
	{"yearofs", TYPE_INT32, false,    "year offset"},
	{"dayofs", TYPE_INT32, false,     "day offset"},
	{"mag_rate", TYPE_STRING, false,  "rate of magnification"},
	{"gammaramp", TYPE_STRING, false, "gamma ramp (on, off or fullscreen)"},
	{"swap_opt_cmd", TYPE_BOOLEAN, false, "swap option and command key"},
	{"ignoresegv", TYPE_BOOLEAN, false, "ignore illegal memory accesses"},
	{"ignoreillegal", TYPE_BOOLEAN, false, "ignore illegal instructions"},
	{"host_domain", TYPE_STRING, true, "handle DNS requests for this domain on the host (slirp only)"},
	{"title", TYPE_STRING, false,     "window title"},
	{"sound_buffer", TYPE_INT32, false, "sound buffer length"},
	{"name_encoding", TYPE_INT32, false, "file name encoding"},
	{"delay", TYPE_INT32, false,      "additional delay [uS] every 64k instructions"},
	{"init_grab", TYPE_BOOLEAN, false, "initially grabbing mouse"},
	{"xpram", TYPE_STRING, false,     "path of xpram file"},
	{"arch", TYPE_STRING, false,      "VM architecture hint (68k or ppc)"},
	{NULL, TYPE_END, false, NULL}
};

void AddPrefsDefaults(void)
{
	SysAddSerialPrefs();
	PrefsAddInt32("bootdriver", 0);
	PrefsAddInt32("bootdrive", 0);
	PrefsAddBool("nocdrom", false);
	PrefsAddBool("nosound", false);
	PrefsAddBool("noclipconversion", false);
	PrefsAddBool("nogui", false);
	PrefsAddBool("sandbox", true);
	PrefsAddInt32("keyboardtype", 5);
#ifdef __APPLE__
	PrefsAddBool("swap_opt_cmd", false);
#else
	PrefsAddBool("swap_opt_cmd", true);
#endif
	PrefsAddBool("ignoresegv", true);

	if (IsPPCMode()) {
		PrefsAddInt32("ramsize", 16 * 1024 * 1024);
		PrefsAddInt32("frameskip", 8);
		PrefsAddBool("gfxaccel", true);
		PrefsAddBool("raveaccel", true);
		PrefsAddBool("nonet", false);
		PrefsAddBool("ignoreillegal", true);
#if USE_PPC_JIT
		PrefsAddBool("jit", true);
#else
		PrefsAddBool("jit", false);
#endif
		PrefsAddBool("jit68k", false);
	} else {
		PrefsAddBool("udptunnel", false);
		PrefsAddInt32("udpport", 6066);
		PrefsAddBool("udpappletalkonly", false);
		PrefsAddInt32("ramsize", 8 * 1024 * 1024);
		PrefsAddInt32("frameskip", 6);
		PrefsAddInt32("modelid", 5);	// Mac IIci
		PrefsAddInt32("cpu", 3);		// 68030
		PrefsAddInt32("displaycolordepth", 0);
		PrefsAddBool("fpu", false);
#if USE_JIT
		PrefsAddBool("jitfpu", true);
		PrefsAddBool("jitdebug", false);
		PrefsAddInt32("jitcachesize", 8192);
		PrefsAddBool("jitlazyflush", true);
		PrefsAddBool("jitinline", true);
#else
		PrefsAddBool("jit", false);
#endif
	}
}
