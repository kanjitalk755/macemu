// launcher_print_spool.h - Print spool broker for sandboxed Chameleon VMs
// SPDX-License-Identifier: GPL-2.0-or-later

#ifndef LAUNCHER_PRINT_SPOOL_H
#define LAUNCHER_PRINT_SPOOL_H

#include "vm_sandbox.h"

#include <chrono>
#include <string>

// Manages a private per-VM print spool directory so sandboxed macOS/Linux VMs
// can hand rendered PDFs to the unsandboxed Chameleon launcher to present the
// native host Print dialog without loosening the VM sandbox.
class LauncherPrintSpool {
public:
	void StartForSandbox(VmSandboxConfig &sandbox_cfg);
	void Poll(const std::string &vm_name, bool force = false);
	void Cleanup();

private:
#if !defined(_WIN32) && defined(ENABLE_SANDBOX)
	std::string spool_dir_;
	std::chrono::steady_clock::time_point next_poll_{};
#endif
};

#endif // LAUNCHER_PRINT_SPOOL_H
