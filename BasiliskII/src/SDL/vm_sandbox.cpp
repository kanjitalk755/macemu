// vm_sandbox.cpp - Cross-platform OS process sandboxing shared implementation
// SPDX-License-Identifier: GPL-2.0-or-later

#include "emu_mode.h"
#include "vm_sandbox.h"

#include <cctype>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <optional>
#ifndef _WIN32
#  include <sys/stat.h>
#  include <unistd.h>
#endif

#include "sysdeps.h"
#include "prefs.h"
#include "vm_process.h"
#include "vm_sandbox_internal.h"

#if defined(__APPLE__) || defined(__linux__)
extern char **environ;
#endif

namespace fs = std::filesystem;

static constexpr char kSandboxedTitleSuffix[] = " (Sandboxed)";
static bool g_self_sandbox_active = false;

static std::string AppendDirHint(std::string p)
{
	if (!p.empty() && p.back() != '/' && p.back() != '\\') {
		p.push_back('/');
	}
	return p;
}

static std::string ResolvePrefPath(const std::string &raw, const fs::path &rel_base)
{
	if (raw.empty()) {
		return {};
	}
	fs::path p = Utf8ToFsPath(raw);
	if (p.is_relative() && !rel_base.empty()) {
		p = rel_base / p;
	}
	return FsPathToUtf8(p.lexically_normal());
}

void PlatformAppendSandboxedTitleSuffix(std::string &title)
{
	constexpr size_t kSuffixLen = sizeof(kSandboxedTitleSuffix) - 1;
	if (title.size() < kSuffixLen ||
	    title.compare(title.size() - kSuffixLen, kSuffixLen, kSandboxedTitleSuffix) != 0) {
		title.append(kSandboxedTitleSuffix, kSuffixLen);
	}
}

void PlatformDecorateSandboxedTitle(std::string &title)
{
	if (vm_sandbox_internal::IsProcessSandboxed()) {
		PlatformAppendSandboxedTitleSuffix(title);
	}
}

static void AddCueTrackFiles(const std::string &cue_path, std::vector<std::string> &dst)
{
	if (cue_path.size() < 4) {
		return;
	}
	std::string ext = cue_path.substr(cue_path.size() - 4);
	for (char &c : ext) {
		c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
	}
	if (ext != ".cue") {
		return;
	}
	std::ifstream f(Utf8ToFsPath(cue_path));
	if (!f) {
		return;
	}
	fs::path cue_dir = Utf8ToFsPath(cue_path).parent_path();
	std::string line;
	bool first_line = true;
	while (std::getline(f, line)) {
		if (first_line) {
			first_line = false;
			if (line.size() >= 3 &&
			    static_cast<unsigned char>(line[0]) == 0xEF &&
			    static_cast<unsigned char>(line[1]) == 0xBB &&
			    static_cast<unsigned char>(line[2]) == 0xBF) {
				line.erase(0, 3);
			}
		}
		size_t pos = line.find_first_not_of(" \t");
		if (pos == std::string::npos || line.size() - pos < 5) {
			continue;
		}
		std::string head = line.substr(pos, 4);
		for (char &c : head) {
			c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
		}
		if (head != "FILE" || (line[pos + 4] != ' ' && line[pos + 4] != '\t')) {
			continue;
		}
		pos = line.find_first_not_of(" \t", pos + 4);
		if (pos == std::string::npos) {
			continue;
		}
		std::string track;
		if (line[pos] == '"') {
			size_t end = line.find('"', pos + 1);
			if (end != std::string::npos) {
				track = line.substr(pos + 1, end - pos - 1);
			}
		} else {
			size_t end = line.find_first_of(" \t\r\n", pos);
			track = line.substr(pos, end - pos);
		}
		std::string resolved = ResolvePrefPath(track, cue_dir);
		if (!resolved.empty()) {
			dst.push_back(std::move(resolved));
		}
	}
}

void PopulateVmSandboxConfigFromPrefs(VmSandboxConfig &cfg,
                                      const SandboxPrefsReader &prefs,
                                      const std::string &base_dir,
                                      bool is_ppc,
                                      bool add_base_dir_rw)
{
	if (add_base_dir_rw && !base_dir.empty()) {
		cfg.rw_paths.push_back(AppendDirHint(base_dir));
	}

	fs::path base = Utf8ToFsPath(base_dir);
	auto add_resolved = [&](const std::string &raw, std::vector<std::string> &dst, bool dir_hint = false) {
		std::string resolved = ResolvePrefPath(raw, base);
		if (!resolved.empty()) {
			dst.push_back(dir_hint ? AppendDirHint(std::move(resolved)) : std::move(resolved));
		}
	};

	std::string rom = prefs.get_string("rom");
	if (!rom.empty()) {
		add_resolved(rom, cfg.ro_paths);
	} else {
		add_resolved("ROM", cfg.ro_paths);
		if (is_ppc) {
			add_resolved("Mac OS ROM", cfg.ro_paths);
		}
	}

	std::string keycodefile = prefs.get_string("keycodefile");
	if (!keycodefile.empty()) {
		add_resolved(keycodefile, cfg.ro_paths);
	} else if (prefs.get_bool("keycodes", false)) {
		add_resolved("keycodes", cfg.ro_paths);
		add_resolved("BasiliskII_keycodes", cfg.ro_paths);
	}
	add_resolved(prefs.get_string("etherconfig"), cfg.ro_paths);
	add_resolved(prefs.get_string("xpram"), cfg.rw_paths);
	add_resolved(prefs.get_string("extfs"), cfg.rw_paths, /*dir_hint=*/true);

	for (const char *key : {"disk", "floppy"}) {
		for (const auto &entry : prefs.get_strings(key)) {
			if (entry.empty()) {
				continue;
			}
			const bool read_only = (entry[0] == '*');
			add_resolved(read_only ? entry.substr(1) : entry,
			             read_only ? cfg.ro_paths : cfg.rw_paths);
		}
	}

	for (const auto &entry : prefs.get_strings("cdrom")) {
		if (entry.empty()) {
			continue;
		}
		std::string resolved = ResolvePrefPath(entry[0] == '*' ? entry.substr(1) : entry, base);
		if (!resolved.empty()) {
			cfg.ro_paths.push_back(resolved);
			AddCueTrackFiles(resolved, cfg.ro_paths);
		}
	}

	for (const char *pkey : {"portfile0", "portfile1", "seriala", "serialb"}) {
		std::string raw = prefs.get_string(pkey);
		if (!raw.empty() && (raw.find('/') != std::string::npos || raw.find('\\') != std::string::npos)) {
			add_resolved(raw, cfg.rw_paths);
		}
	}

	const bool net_disabled = (is_ppc && prefs.get_bool("nonet", false));
	const std::string ether = prefs.get_string("ether");
	const bool udp_tunnel = prefs.get_bool("udptunnel", false);
	cfg.allow_network = !net_disabled && (!ether.empty() || udp_tunnel);
}

PlatformLaunchContext PlatformCaptureLaunchContext([[maybe_unused]] int argc,
                                                   [[maybe_unused]] char **argv)
{
	PlatformLaunchContext ctx;
#if defined(__APPLE__) || defined(__linux__)
	ctx.orig_argv.reserve(argc > 0 ? static_cast<size_t>(argc) : 0);
	for (int i = 0; i < argc; ++i) {
		ctx.orig_argv.emplace_back(argv[i] ? argv[i] : "");
	}
	std::error_code ec;
	fs::path cwd = fs::current_path(ec);
	if (!ec && !cwd.empty()) {
		ctx.orig_cwd = FsPathToUtf8(cwd);
	}
#endif
	return ctx;
}

namespace vm_sandbox_internal {

bool IsProcessSandboxed()
{
	if (g_self_sandbox_active) {
		return true;
	}
	const char *v = std::getenv(kSandboxEnvVar);
	return v != nullptr && std::strcmp(v, "1") == 0;
}

void SetSelfSandboxActive()
{
	g_self_sandbox_active = true;
}

#if defined(__APPLE__) || defined(__linux__)
std::string StripTrailingSlash(std::string p)
{
	while (p.size() > 1 && p.back() == '/') {
		p.pop_back();
	}
	return p;
}

std::string ResolveExecutableOnPath(const std::string &exe)
{
	if (exe.empty() || exe.find('/') != std::string::npos) {
		return exe;
	}
	const char *path_env = std::getenv("PATH");
	if (!path_env || !*path_env) {
		return exe;
	}
	std::string path_str(path_env);
	size_t start = 0;
	while (start <= path_str.size()) {
		size_t colon = path_str.find(':', start);
		std::string dir = (colon == std::string::npos)
			? path_str.substr(start)
			: path_str.substr(start, colon - start);
		if (dir.empty()) {
			dir = ".";
		}
		std::string candidate = StripTrailingSlash(dir) + "/" + exe;
		struct stat st;
		if (access(candidate.c_str(), X_OK) == 0 && stat(candidate.c_str(), &st) == 0 && S_ISREG(st.st_mode)) {
			return candidate;
		}
		if (colon == std::string::npos) {
			break;
		}
		start = colon + 1;
	}
	return exe;
}

static bool IsSamePath(const std::string &a, const std::string &b)
{
	return !a.empty() && !b.empty() && StripTrailingSlash(a) == StripTrailingSlash(b);
}

bool IsRootPath(const std::string &raw)
{
	std::string clean = StripTrailingSlash(raw);
	if (clean == "/") {
		return true;
	}
	std::error_code ec;
	fs::path canon = fs::weakly_canonical(Utf8ToFsPath(clean), ec);
	return (!ec && StripTrailingSlash(FsPathToUtf8(canon)) == "/");
}

void AddPathVariants(const std::string &raw,
                     std::vector<std::string> &out,
                     std::unordered_set<std::string> &seen)
{
	if (raw.empty()) {
		return;
	}
	std::string clean = StripTrailingSlash(raw);
	if (!clean.empty() && clean[0] == '/' && seen.insert(clean).second) {
		out.push_back(clean);
	}
	std::error_code ec;
	fs::path canon = fs::weakly_canonical(Utf8ToFsPath(clean), ec);
	if (!ec && !canon.empty()) {
		std::string cs = StripTrailingSlash(FsPathToUtf8(canon));
		if (!cs.empty() && cs[0] == '/' && seen.insert(cs).second) {
			out.push_back(cs);
		}
	}
}

std::string GetRunnerSiblingDir(const std::string &runner_exe, const std::string &home)
{
	std::error_code ec;
	fs::path p = fs::weakly_canonical(Utf8ToFsPath(runner_exe), ec);
	if (ec || p.empty()) {
		p = Utf8ToFsPath(runner_exe);
	}
	fs::path parent = p.parent_path();
	if (parent.empty()) {
		return {};
	}
	std::string dir = StripTrailingSlash(FsPathToUtf8(parent));
	if (dir.empty() || dir[0] != '/' || dir == "/" || IsSamePath(dir, home)) {
		return {};
	}
	if (!home.empty()) {
		fs::path home_canon = fs::weakly_canonical(Utf8ToFsPath(home), ec);
		if (!ec && !home_canon.empty() && IsSamePath(dir, FsPathToUtf8(home_canon))) {
			return {};
		}
	}
	return dir;
}

void BuildPosixEnvWithSandbox(bool set_sandboxed,
                              std::vector<std::string> &storage,
                              std::vector<char *> &envp,
                              const std::string &print_spool_dir,
                              int insert_disk_fd)
{
	storage.clear();
	envp.clear();
	const std::string sb_prefix = std::string(kSandboxEnvVar) + "=";
	const std::string spool_prefix = std::string(kPrintSpoolEnvVar) + "=";
	const std::string insert_prefix = std::string(kInsertDiskEnvVar) + "=";
	if (environ) {
		for (char **ep = environ; *ep != nullptr; ++ep) {
			if (std::strncmp(*ep, sb_prefix.c_str(), sb_prefix.size()) != 0 &&
			    std::strncmp(*ep, spool_prefix.c_str(), spool_prefix.size()) != 0 &&
			    std::strncmp(*ep, insert_prefix.c_str(), insert_prefix.size()) != 0) {
				storage.emplace_back(*ep);
			}
		}
	}
	if (!print_spool_dir.empty()) {
		storage.emplace_back(spool_prefix + print_spool_dir);
	}
	if (insert_disk_fd >= 0) {
		storage.emplace_back(insert_prefix + std::to_string(insert_disk_fd));
	}
	// Keep MACEMU_SANDBOXED=1 last so ExecInChild() can strip it if post-fork sandboxing fails.
	if (set_sandboxed) {
		storage.emplace_back(sb_prefix + "1");
	}
	envp.reserve(storage.size() + 1);
	for (auto &s : storage) {
		envp.push_back(&s[0]);
	}
	envp.push_back(nullptr);
}

VmSandboxConfig BuildSelfSandboxConfig(const std::string &orig_cwd,
                                       const char *vmdir,
                                       const char *config_path,
                                       bool is_ppc)
{
	VmSandboxConfig cfg;
	cfg.enabled = true;

	std::error_code ec;
	const bool has_vmdir = (vmdir && *vmdir);
	fs::path base_dir = has_vmdir ? Utf8ToFsPath(vmdir) : fs::current_path(ec);

	if (!has_vmdir) {
		const EmuConfigPaths &paths = GetEmuConfigPaths(is_ppc);
		if (config_path && *config_path) {
			fs::path cwd_base = !orig_cwd.empty() ? Utf8ToFsPath(orig_cwd) : base_dir;
			std::string resolved_cfg = ResolvePrefPath(config_path, cwd_base);
			if (!resolved_cfg.empty()) {
				cfg.rw_paths.push_back(resolved_cfg);
#ifdef __linux__
				fs::path cfg_dir = Utf8ToFsPath(resolved_cfg).parent_path();
				if (!cfg_dir.empty()) {
					cfg.rw_paths.push_back(FsPathToUtf8(cfg_dir / paths.xpram_file));
				}
#endif
			}
			if (Utf8ToFsPath(config_path).is_relative() && !base_dir.empty() && base_dir != cwd_base) {
				std::string alt_cfg = ResolvePrefPath(config_path, base_dir);
				if (!alt_cfg.empty() && alt_cfg != resolved_cfg) {
					cfg.rw_paths.push_back(std::move(alt_cfg));
				}
			}
		}
		std::string home = PlatformGetHomeDir();
		if (!home.empty()) {
			cfg.rw_paths.push_back(home + '/' + paths.prefs_file);
			cfg.rw_paths.push_back(home + '/' + paths.xpram_file);
#ifdef __linux__
			const char *xdg = std::getenv("XDG_CONFIG_HOME");
			std::string xdg_base = (xdg && *xdg) ? std::string(xdg) : (home + "/.config");
			cfg.rw_paths.push_back(AppendDirHint(xdg_base + '/' + paths.xdg_subdir));
#endif
		}
	}

	SandboxPrefsReader reader;
	reader.get_string = [](const char *key) -> std::string {
		const char *v = PrefsFindString(key);
		return v ? std::string(v) : std::string();
	};
	reader.get_strings = [](const char *key) -> std::vector<std::string> {
		std::vector<std::string> out;
		for (int i = 0; ; ++i) {
			const char *v = PrefsFindString(key, i);
			if (!v) {
				break;
			}
			out.emplace_back(v);
		}
		return out;
	};
	reader.get_bool = [](const char *key, bool /*def*/) -> bool {
		return PrefsFindBool(key);
	};
	PopulateVmSandboxConfigFromPrefs(cfg, reader, FsPathToUtf8(base_dir), is_ppc, /*add_base_dir_rw=*/has_vmdir);
	return cfg;
}
#endif // __APPLE__ || __linux__

} // namespace vm_sandbox_internal

#ifndef _WIN32
struct PosixSandboxSpawnSession::Impl {
	std::vector<std::string> exec_args;
	std::vector<char *> argv;
#if defined(__APPLE__) || defined(__linux__)
	bool mark_sandboxed_env = false;
	int insert_disk_fd = -1;
	std::string resolved_exec_path;
	std::vector<std::string> env_storage;
	std::vector<char *> envp;
#  ifdef __linux__
	std::optional<vm_sandbox_internal::LinuxLandlockPlan> ll_plan;
#  endif
#endif
};

PosixSandboxSpawnSession::PosixSandboxSpawnSession() : impl_(std::make_unique<Impl>()) {}
PosixSandboxSpawnSession::~PosixSandboxSpawnSession() = default;

void PosixSandboxSpawnSession::Prepare(const std::vector<std::string> &args,
                                       const VmSandboxConfig *sandbox,
                                       std::string *sandbox_note_out)
{
	if (args.empty()) {
		return;
	}
	impl_->exec_args = args;
	const bool use_sandbox = (sandbox != nullptr && sandbox->enabled);

#ifdef __APPLE__
	if (use_sandbox) {
		impl_->mark_sandboxed_env = vm_sandbox_internal::PrepareMacSandboxSpawn(
			args, *sandbox, impl_->exec_args, sandbox_note_out);
	}
#elif defined(__linux__)
	if (use_sandbox) {
		impl_->ll_plan = vm_sandbox_internal::PrepareLinuxSandboxSpawn(
			args[0], *sandbox, &impl_->mark_sandboxed_env, sandbox_note_out);
	}
#else
	if (use_sandbox && sandbox_note_out) {
		*sandbox_note_out = "not implemented on this platform";
	}
#endif

	impl_->argv = BuildPosixArgv(impl_->exec_args);
#if defined(__APPLE__) || defined(__linux__)
	const std::string spool_dir = (sandbox != nullptr) ? sandbox->print_spool_dir : std::string();
	const int insert_fd = (sandbox != nullptr) ? sandbox->insert_disk_fd : -1;
	impl_->insert_disk_fd = insert_fd;
	const bool parent_had_sandbox_env = (std::getenv(vm_sandbox_internal::kSandboxEnvVar) != nullptr);
	const bool parent_had_spool_env = (std::getenv(vm_sandbox_internal::kPrintSpoolEnvVar) != nullptr);
	const bool parent_had_insert_env = (std::getenv(vm_sandbox_internal::kInsertDiskEnvVar) != nullptr);
	if (impl_->mark_sandboxed_env || parent_had_sandbox_env ||
	    !spool_dir.empty() || parent_had_spool_env ||
	    insert_fd >= 0 || parent_had_insert_env) {
		impl_->resolved_exec_path = vm_sandbox_internal::ResolveExecutableOnPath(impl_->exec_args[0]);
		vm_sandbox_internal::BuildPosixEnvWithSandbox(
			impl_->mark_sandboxed_env, impl_->env_storage, impl_->envp, spool_dir, insert_fd);
	}
#endif
}

[[noreturn]] void PosixSandboxSpawnSession::ExecInChild()
{
	if (impl_->argv.size() < 2) {
		_exit(127);
	}
#if defined(__APPLE__) || defined(__linux__)
	bool sandbox_applied = impl_->mark_sandboxed_env;
#  ifdef __linux__
	if (impl_->ll_plan) {
		sandbox_applied = vm_sandbox_internal::ApplyLinuxLandlock(*impl_->ll_plan);
	}
#  endif
	if (!sandbox_applied && impl_->mark_sandboxed_env && impl_->envp.size() >= 2) {
		// Strip trailing MACEMU_SANDBOXED=1 entry if post-fork sandboxing failed (async-signal-safe)
		impl_->envp[impl_->envp.size() - 2] = nullptr;
	}
	if (impl_->insert_disk_fd >= 0) {
		// Clear FD_CLOEXEC only in the child after fork() so other threads never inherit it.
		int fdflags = fcntl(impl_->insert_disk_fd, F_GETFD, 0);
		if (fdflags >= 0) {
			fcntl(impl_->insert_disk_fd, F_SETFD, fdflags & ~FD_CLOEXEC);
		}
	}
	if (!impl_->resolved_exec_path.empty() && !impl_->envp.empty()) {
		execve(impl_->resolved_exec_path.c_str(), impl_->argv.data(), impl_->envp.data());
	} else {
		execvp(impl_->argv[0], impl_->argv.data());
	}
#else
	execvp(impl_->argv[0], impl_->argv.data());
#endif
	_exit(127);
}
#endif // !_WIN32

// Fallback stubs for POSIX platforms without a dedicated OS backend (e.g. BSD)
#if !defined(__APPLE__) && !defined(__linux__) && !defined(_WIN32)
bool PlatformIsSandboxSupported() { return false; }

void PlatformApplySelfSandbox([[maybe_unused]] const PlatformLaunchContext &ctx,
                              [[maybe_unused]] const char *vmdir,
                              [[maybe_unused]] const char *config_path,
                              [[maybe_unused]] bool is_ppc,
                              [[maybe_unused]] bool prefs_editor_ran)
{
}
#endif
