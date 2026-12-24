// main_chameleon.cpp - Unified entry point for Chameleon (Basilisk II + SheepShaver)
// SPDX-License-Identifier: GPL-2.0-or-later

#include "sysdeps.h"
#include "my_sdl.h"

#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "emu_mode.h"
#include "emu_runtime.h"
#include "imgui_prefs_ui.h"
#include "launcher_app.h"
#include "vm_bundle.h"

static void PrintChameleonUsage(const char *prg)
{
	printf(
		"Chameleon - Unified Basilisk II (68k) & SheepShaver (PowerPC) Emulator\n"
		"Usage: %s [options] <vm_bundle>\n"
		"       %s [--launcher]\n\n"
		"Chameleon options:\n"
		"  --launcher              open the unified VM launcher (default with no args)\n"
		"  --help                  display this help\n\n"
		"The architecture (68k or PowerPC) is detected from the VM bundle (.b2vm / .sheepvm\n"
		"or the 'arch' / 'rom' keys in its prefs file). All other flags are forwarded to the core.\n",
		prg, prg);
}

int main(int argc, char **argv)
{
	bool want_launcher = false;
	std::string vmdir;
	std::vector<char *> forwarded_argv;
	forwarded_argv.reserve(static_cast<size_t>(argc) + 1);
	forwarded_argv.push_back(argv[0]);

	for (int i = 1; i < argc; ++i) {
		const char *arg = argv[i];
#ifdef __APPLE__
		// Ignore macOS LaunchServices / Xcode arguments so .app double-click opens the launcher
		if (std::strncmp(arg, "-psn_", 5) == 0) {
			continue;
		}
		if (std::strcmp(arg, "-NSDocumentRevisionsDebugMode") == 0) {
			if (i + 1 < argc) {
				++i;
			}
			continue;
		}
#endif
		if (std::strcmp(arg, "--help") == 0 || std::strcmp(arg, "-h") == 0) {
			PrintChameleonUsage(argv[0]);
			return 0;
		}
		if (std::strcmp(arg, "--launcher") == 0) {
			want_launcher = true;
			continue;
		}
		if (std::strcmp(arg, "--vmdir") == 0 && i + 1 < argc) {
			vmdir = argv[i + 1];
			forwarded_argv.push_back(argv[i]);
			forwarded_argv.push_back(argv[++i]);
			continue;
		}
		if (vmdir.empty() && arg[0] != '-' && IsVmBundleDir(arg)) {
			vmdir = arg;
		}
		forwarded_argv.push_back(argv[i]);
	}

	if (want_launcher || forwarded_argv.size() == 1) {
		return RunMacEmuLauncher(argc, argv);
	}

	if (vmdir.empty()) {
		fprintf(stderr, "ERROR: Chameleon requires a VM bundle (.b2vm / .sheepvm) or --launcher.\n\n");
		PrintChameleonUsage(argv[0]);
		return 1;
	}

	PrefsDocument prefs;
	prefs.LoadFromFile(ResolvePathInBundle(vmdir.c_str(), "prefs"));
	VmArch detected = DetectVmArch(vmdir, prefs.GetString("arch"), prefs.GetString("rom"));
	if (detected == VmArch::Unknown) {
		fprintf(stderr, "ERROR: cannot determine architecture for VM bundle '%s'.\n", vmdir.c_str());
		return 1;
	}

	forwarded_argv.push_back(NULL);
	int fwd_argc = static_cast<int>(forwarded_argv.size()) - 1;

	g_emu_arch = (detected == VmArch::PPC) ? EmuArch::PPC : EmuArch::M68k;
	if (g_emu_arch == EmuArch::PPC) {
		ss::RegisterRuntime(g_emu);
	} else {
		b2::RegisterRuntime(g_emu);
	}

	return g_emu.run_emulator(fwd_argc, forwarded_argv.data());
}
