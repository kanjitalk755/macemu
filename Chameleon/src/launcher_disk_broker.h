// launcher_disk_broker.h - Hot disk-image FD broker for Chameleon VMs
// SPDX-License-Identifier: GPL-2.0-or-later

#ifndef LAUNCHER_DISK_BROKER_H
#define LAUNCHER_DISK_BROKER_H

#include "vm_sandbox.h"

#include <string>

// Passes user-selected floppy / CD-ROM image file descriptors from the
// unsandboxed Chameleon launcher into a running VM over an AF_UNIX socketpair
// (SCM_RIGHTS), allowing hot-insertion even inside Seatbelt / Landlock sandboxes.
class LauncherDiskBroker {
public:
	LauncherDiskBroker() = default;
	~LauncherDiskBroker();

	LauncherDiskBroker(const LauncherDiskBroker &) = delete;
	LauncherDiskBroker &operator=(const LauncherDiskBroker &) = delete;
	LauncherDiskBroker(LauncherDiskBroker &&other) noexcept;
	LauncherDiskBroker &operator=(LauncherDiskBroker &&other) noexcept;

	void PrepareForLaunch(VmSandboxConfig &sandbox_cfg);
	void CloseChildFd();
	bool IsActive() const;
	// Returns true if the VM requested the launcher to open a file picker (hotkey+O / menu).
	bool PollPickRequest();
	bool SendDiskImage(const std::string &path, std::string *error_out = nullptr);
	void Close();

private:
#if defined(ENABLE_SANDBOX) && (defined(__APPLE__) || defined(__linux__))
	int parent_fd_ = -1;
	int child_fd_ = -1;
#endif
};

#endif // LAUNCHER_DISK_BROKER_H
