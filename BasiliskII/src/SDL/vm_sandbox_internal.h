// vm_sandbox_internal.h - Internal shared helpers for vm_sandbox OS backends
// SPDX-License-Identifier: GPL-2.0-or-later

#ifndef VM_SANDBOX_INTERNAL_H
#define VM_SANDBOX_INTERNAL_H

#include <string>
#include <vector>
#if defined(__APPLE__) || defined(__linux__)
#include <unordered_set>
#endif

#include "vm_sandbox.h"

namespace vm_sandbox_internal {

inline constexpr char kSandboxEnvVar[] = "MACEMU_SANDBOXED";
inline constexpr char kPrintSpoolEnvVar[] = "CHAMELEON_PRINT_SPOOL_DIR";
inline constexpr char kInsertDiskEnvVar[] = "CHAMELEON_INSERT_DISK_FD";
inline constexpr char kSkippedRootWarning[] = "skipped rw path '/' — set extfs to a subfolder";

bool IsProcessSandboxed();
void SetSelfSandboxActive();

#if defined(__APPLE__) || defined(__linux__)
std::string StripTrailingSlash(std::string p);
std::string ResolveExecutableOnPath(const std::string &exe);
bool IsRootPath(const std::string &raw);
void AddPathVariants(const std::string &raw,
                     std::vector<std::string> &out,
                     std::unordered_set<std::string> &seen);
std::string GetRunnerSiblingDir(const std::string &runner_exe, const std::string &home);
void BuildPosixEnvWithSandbox(bool set_sandboxed,
                              std::vector<std::string> &storage,
                              std::vector<char *> &envp,
                              const std::string &print_spool_dir = std::string(),
                              int insert_disk_fd = -1);
VmSandboxConfig BuildSelfSandboxConfig(const std::string &orig_cwd,
                                       const char *vmdir,
                                       const char *config_path,
                                       bool is_ppc);
#endif

#ifdef __APPLE__
bool PrepareMacSandboxSpawn(const std::vector<std::string> &args,
                            const VmSandboxConfig &cfg,
                            std::vector<std::string> &out_exec_args,
                            std::string *note_out);
#elif defined(__linux__)
struct LinuxLandlockPlan {
	int abi = -1;
	bool block_tcp = false;
	bool skipped_root = false;
	std::vector<std::string> ro_exec_paths;
	std::vector<std::string> ro_paths;
	std::vector<std::string> rw_paths;
};

LinuxLandlockPlan PrepareLinuxSandboxSpawn(const std::string &runner_exe,
                                           const VmSandboxConfig &cfg,
                                           bool *out_active,
                                           std::string *note_out);
bool ApplyLinuxLandlock(const LinuxLandlockPlan &plan);
#endif

} // namespace vm_sandbox_internal

#endif // VM_SANDBOX_INTERNAL_H
