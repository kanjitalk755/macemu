// vm_sandbox_linux.cpp - Linux Landlock LSM (ABI v1-v4) sandboxing backend
// SPDX-License-Identifier: GPL-2.0-or-later

#ifndef _GNU_SOURCE
#  define _GNU_SOURCE
#endif
#include "sysdeps.h"

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <fcntl.h>
#include <filesystem>
#include <linux/landlock.h>
#include <sys/prctl.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <unistd.h>
#include <unordered_set>

#include "prefs.h"
#include "vm_process.h"
#include "vm_sandbox_internal.h"

namespace fs = std::filesystem;
using namespace vm_sandbox_internal;

static int QueryLandlockAbi()
{
	long abi = syscall(__NR_landlock_create_ruleset, nullptr, 0, LANDLOCK_CREATE_RULESET_VERSION);
	return (abi > 0) ? static_cast<int>(abi) : -1;
}

static LinuxLandlockPlan PrepareLinuxLandlockPlan(const std::string &runner_exe,
                                                  const VmSandboxConfig &cfg)
{
	LinuxLandlockPlan plan;
	plan.abi = QueryLandlockAbi();
	if (plan.abi < 1) {
		return plan;
	}
#if defined(LANDLOCK_ACCESS_NET_BIND_TCP) && defined(LANDLOCK_ACCESS_NET_CONNECT_TCP)
	plan.block_tcp = (plan.abi >= 4 && !cfg.allow_network);
#endif

	std::string resolved_runner = ResolveExecutableOnPath(runner_exe);
	std::string home = PlatformGetHomeDir();

	// Only grant EXECUTE on library directories (for dynamic linker / shared libs) and the runner binary.
	// /bin, /sbin, and /usr/bin are intentionally excluded to block execve("/bin/sh", ...).
	std::unordered_set<std::string> exec_seen;
	static const char *kSysExecLibDirs[] = {
		"/lib", "/lib64", "/lib32", "/usr/lib", "/usr/lib64", "/usr/lib32", "/usr/local/lib", "/usr/local/lib64"
	};
	for (const char *d : kSysExecLibDirs) {
		AddPathVariants(d, plan.ro_exec_paths, exec_seen);
	}
	AddPathVariants(resolved_runner, plan.ro_exec_paths, exec_seen);
	for (const auto &ep : plan.ro_exec_paths) {
		if (ep.rfind("/nix/store/", 0) == 0) {
			AddPathVariants("/nix/store", plan.ro_exec_paths, exec_seen);
			break;
		}
	}

	std::unordered_set<std::string> ro_seen;
	static const char *kSysRoDirs[] = {
		"/etc", "/proc", "/sys", "/run", "/usr/share", "/usr/local/share", "/var/cache", "/var/lib", "/opt", "/nix/store"
	};
	for (const char *d : kSysRoDirs) {
		AddPathVariants(d, plan.ro_paths, ro_seen);
	}
	if (std::string sib_dir = GetRunnerSiblingDir(resolved_runner, home); !sib_dir.empty()) {
		AddPathVariants(sib_dir, plan.ro_paths, ro_seen);
	}
	for (const auto &p : cfg.ro_paths) {
		if (!IsRootPath(p)) {
			AddPathVariants(p, plan.ro_paths, ro_seen);
		}
	}
	if (const char *xauth = std::getenv("XAUTHORITY"); xauth && *xauth) {
		AddPathVariants(xauth, plan.ro_paths, ro_seen);
	}

	std::unordered_set<std::string> rw_seen;
	static const char *kSysRwDirs[] = {"/dev", "/tmp/.X11-unix"};
	for (const char *d : kSysRwDirs) {
		AddPathVariants(d, plan.rw_paths, rw_seen);
	}
	if (const char *xdg_rt = std::getenv("XDG_RUNTIME_DIR"); xdg_rt && *xdg_rt) {
		AddPathVariants(xdg_rt, plan.rw_paths, rw_seen);
	}
	if (const char *xdg_cache = std::getenv("XDG_CACHE_HOME"); xdg_cache && *xdg_cache) {
		AddPathVariants(xdg_cache, plan.rw_paths, rw_seen);
	}
	if (const char *xdg_cfg = std::getenv("XDG_CONFIG_HOME"); xdg_cfg && *xdg_cfg) {
		AddPathVariants(std::string(xdg_cfg) + "/pulse", plan.rw_paths, rw_seen);
	}
	if (!home.empty()) {
		AddPathVariants(home + "/.cache", plan.rw_paths, rw_seen);
		AddPathVariants(home + "/.config/pulse", plan.rw_paths, rw_seen);
		AddPathVariants(home + "/.Xauthority", plan.ro_paths, ro_seen);
	}
	for (const auto &p : cfg.rw_paths) {
		if (IsRootPath(p)) {
			plan.skipped_root = true;
			continue;
		}
		AddPathVariants(p, plan.rw_paths, rw_seen);
	}
	return plan;
}

template <size_t N>
static void WriteChildWarning(const char (&msg)[N])
{
	ssize_t ignored = write(STDERR_FILENO, msg, N - 1);
	(void)ignored;
}

// Strictly async-signal-safe: may be called in child after fork() before execve()
static void AddLandlockPathRule(int ruleset_fd,
                                const char *path,
                                uint64_t dir_access,
                                uint64_t file_access)
{
	int fd = open(path, O_PATH | O_CLOEXEC);
	if (fd < 0) {
		return;
	}
	struct stat st;
	if (fstat(fd, &st) == 0) {
		struct landlock_path_beneath_attr attr = {};
		attr.allowed_access = S_ISDIR(st.st_mode) ? dir_access : file_access;
		attr.parent_fd = fd;
		if (attr.allowed_access != 0) {
			syscall(__NR_landlock_add_rule, ruleset_fd, LANDLOCK_RULE_PATH_BENEATH, &attr, 0);
		}
	}
	close(fd);
}

static void EnsureFirstRunWritablePaths(const std::string &orig_cwd, const char *config_path, bool is_ppc)
{
	// Landlock requires paths to exist when opening O_PATH descriptors. Ensure emulator-owned
	// config dirs and XPRAM/NVRAM files exist on first run outside a VM bundle.
	std::error_code ec;
	fs::path cwd = !orig_cwd.empty() ? Utf8ToFsPath(orig_cwd) : fs::current_path(ec);
	auto resolve_path = [&](const char *raw) -> fs::path {
		fs::path p = Utf8ToFsPath(raw);
		return (p.is_relative() && !cwd.empty()) ? (cwd / p) : p;
	};
	auto touch_if_parent_exists = [&](const fs::path &p) {
		if (p.empty()) {
			return;
		}
		fs::path parent = p.parent_path();
		if (!parent.empty() && fs::is_directory(parent, ec)) {
			int fd = open(p.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0600);
			if (fd >= 0) {
				close(fd);
			}
		}
	};

	const char *xpram_name = is_ppc ? ".sheepshaver_nvram" : ".basilisk_ii_xpram";
	const char *prefs_name = is_ppc ? ".sheepshaver_prefs" : ".basilisk_ii_prefs";
	if (const char *custom_xpram = PrefsFindString("xpram"); custom_xpram && *custom_xpram) {
		touch_if_parent_exists(resolve_path(custom_xpram));
	}
	if (config_path && *config_path) {
		fs::path cfg_dir = resolve_path(config_path).parent_path();
		if (!cfg_dir.empty()) {
			touch_if_parent_exists(cfg_dir / xpram_name);
		}
	}
	std::string home = PlatformGetHomeDir();
	if (!home.empty()) {
		const char *xdg = std::getenv("XDG_CONFIG_HOME");
		std::string xdg_base = (xdg && *xdg) ? std::string(xdg) : (home + "/.config");
		fs::create_directories(Utf8ToFsPath(xdg_base + (is_ppc ? "/SheepShaver" : "/BasiliskII")), ec);
		if ((!config_path || !*config_path) && fs::exists(Utf8ToFsPath(home) / prefs_name, ec)) {
			touch_if_parent_exists(Utf8ToFsPath(home) / xpram_name);
		}
	}
}

namespace vm_sandbox_internal {

LinuxLandlockPlan PrepareLinuxSandboxSpawn(const std::string &runner_exe,
                                           const VmSandboxConfig &cfg,
                                           bool *out_active,
                                           std::string *note_out)
{
	LinuxLandlockPlan plan = PrepareLinuxLandlockPlan(runner_exe, cfg);
	if (out_active) {
		*out_active = (plan.abi >= 1);
	}
	if (note_out) {
		if (plan.abi >= 1) {
			*note_out = "Linux Landlock ABI v" + std::to_string(plan.abi) +
			            " + no_new_privs (" + std::to_string(cfg.rw_paths.size()) +
			            " rw, " + std::to_string(cfg.ro_paths.size()) + " ro VM paths";
			if (!cfg.allow_network) {
				if (plan.block_tcp) {
					*note_out += ", TCP blocked)";
				} else if (plan.abi < 4) {
					*note_out += ", network not restricted on ABI < 4)";
				} else {
					*note_out += ", network not restricted (built without Landlock v4 headers))";
				}
			} else {
				*note_out += ")";
			}
			if (plan.skipped_root) {
				*note_out += std::string(" [WARNING: ") + kSkippedRootWarning + "]";
			}
		} else {
			*note_out = "Linux no_new_privs only (kernel Landlock unavailable)";
		}
	}
	return plan;
}

// Strictly async-signal-safe: may be called in child after fork() or in-process
bool ApplyLinuxLandlock(const LinuxLandlockPlan &plan)
{
	if (prctl(PR_SET_NO_NEW_PRIVS, 1, 0, 0, 0) != 0) {
		WriteChildWarning("WARNING: prctl(PR_SET_NO_NEW_PRIVS) failed; Landlock sandbox disabled\n");
		return false;
	}
	if (plan.abi < 1) {
		return false;
	}

	uint64_t handled =
		LANDLOCK_ACCESS_FS_EXECUTE | LANDLOCK_ACCESS_FS_WRITE_FILE |
		LANDLOCK_ACCESS_FS_READ_FILE | LANDLOCK_ACCESS_FS_READ_DIR |
		LANDLOCK_ACCESS_FS_REMOVE_DIR | LANDLOCK_ACCESS_FS_REMOVE_FILE |
		LANDLOCK_ACCESS_FS_MAKE_CHAR | LANDLOCK_ACCESS_FS_MAKE_DIR |
		LANDLOCK_ACCESS_FS_MAKE_REG | LANDLOCK_ACCESS_FS_MAKE_SOCK |
		LANDLOCK_ACCESS_FS_MAKE_FIFO | LANDLOCK_ACCESS_FS_MAKE_BLOCK |
		LANDLOCK_ACCESS_FS_MAKE_SYM;
#ifdef LANDLOCK_ACCESS_FS_REFER
	if (plan.abi >= 2) {
		handled |= LANDLOCK_ACCESS_FS_REFER;
	}
#endif
#ifdef LANDLOCK_ACCESS_FS_TRUNCATE
	if (plan.abi >= 3) {
		handled |= LANDLOCK_ACCESS_FS_TRUNCATE;
	}
#endif

	struct landlock_ruleset_attr rs_attr = {};
	rs_attr.handled_access_fs = handled;
	size_t attr_size = sizeof(rs_attr.handled_access_fs);
#if defined(LANDLOCK_ACCESS_NET_BIND_TCP) && defined(LANDLOCK_ACCESS_NET_CONNECT_TCP)
	if (plan.block_tcp) {
		rs_attr.handled_access_net = LANDLOCK_ACCESS_NET_BIND_TCP | LANDLOCK_ACCESS_NET_CONNECT_TCP;
		attr_size = offsetof(struct landlock_ruleset_attr, handled_access_net) + sizeof(rs_attr.handled_access_net);
	}
#endif

	int ruleset_fd = static_cast<int>(
		syscall(__NR_landlock_create_ruleset, &rs_attr, attr_size, 0));
	if (ruleset_fd < 0) {
		WriteChildWarning("WARNING: landlock_create_ruleset failed; running without Landlock\n");
		return false;
	}

	const uint64_t ro_file = LANDLOCK_ACCESS_FS_READ_FILE;
	const uint64_t ro_dir = LANDLOCK_ACCESS_FS_READ_FILE | LANDLOCK_ACCESS_FS_READ_DIR;
	const uint64_t ro_exec_file = LANDLOCK_ACCESS_FS_READ_FILE | LANDLOCK_ACCESS_FS_EXECUTE;
	const uint64_t ro_exec_dir = LANDLOCK_ACCESS_FS_READ_FILE | LANDLOCK_ACCESS_FS_READ_DIR | LANDLOCK_ACCESS_FS_EXECUTE;
	uint64_t rw_file = LANDLOCK_ACCESS_FS_READ_FILE | LANDLOCK_ACCESS_FS_WRITE_FILE;
#ifdef LANDLOCK_ACCESS_FS_TRUNCATE
	rw_file |= LANDLOCK_ACCESS_FS_TRUNCATE;
#endif
	rw_file &= handled;
	const uint64_t rw_dir = (handled & ~LANDLOCK_ACCESS_FS_EXECUTE);

	for (const auto &p : plan.ro_exec_paths) {
		AddLandlockPathRule(ruleset_fd, p.c_str(), ro_exec_dir, ro_exec_file);
	}
	for (const auto &p : plan.ro_paths) {
		AddLandlockPathRule(ruleset_fd, p.c_str(), ro_dir, ro_file);
	}
	for (const auto &p : plan.rw_paths) {
		AddLandlockPathRule(ruleset_fd, p.c_str(), rw_dir, rw_file);
	}

	bool ok = true;
	if (syscall(__NR_landlock_restrict_self, ruleset_fd, 0) != 0) {
		WriteChildWarning("WARNING: landlock_restrict_self failed; running without Landlock\n");
		ok = false;
	}
	close(ruleset_fd);
	return ok;
}

} // namespace vm_sandbox_internal

bool PlatformIsSandboxSupported()
{
	return QueryLandlockAbi() > 0;
}

void PlatformApplySelfSandbox(const PlatformLaunchContext &ctx,
                              const char *vmdir,
                              const char *config_path,
                              bool is_ppc,
                              [[maybe_unused]] bool prefs_editor_ran)
{
	if (IsProcessSandboxed() || !PrefsFindBool("sandbox")) {
		return;
	}
	if (!vmdir || !*vmdir) {
		EnsureFirstRunWritablePaths(ctx.orig_cwd, config_path, is_ppc);
	}
	VmSandboxConfig cfg = BuildSelfSandboxConfig(ctx.orig_cwd, vmdir, config_path, is_ppc);
	std::string self_exe = PlatformGetExecutablePath(ctx.orig_argv.empty() ? nullptr : ctx.orig_argv[0].c_str());
	LinuxLandlockPlan plan = PrepareLinuxLandlockPlan(self_exe, cfg);
	if (plan.skipped_root) {
		std::fprintf(stderr, "Sandbox: WARNING %s\n", kSkippedRootWarning);
	}
	if (ApplyLinuxLandlock(plan)) {
		SetSelfSandboxActive();
	}
}
