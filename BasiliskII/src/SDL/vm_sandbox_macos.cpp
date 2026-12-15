// vm_sandbox_macos.cpp - macOS Seatbelt (/usr/bin/sandbox-exec) sandboxing backend
// SPDX-License-Identifier: GPL-2.0-or-later

#include "sysdeps.h"

#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <unistd.h>
#include <unordered_set>

#include "prefs.h"
#include "vm_process.h"
#include "vm_sandbox_internal.h"

namespace fs = std::filesystem;
using namespace vm_sandbox_internal;

static constexpr char kMacSandboxExecPath[] = "/usr/bin/sandbox-exec";

struct SbplPathEntry {
	std::string path;
	bool is_dir = false;
};

static bool IsValidSbplPath(const std::string &s)
{
	if (s.empty() || s[0] != '/') {
		return false;
	}
	for (char c : s) {
		if (c == '\0' || c == '\r' || c == '\n') {
			return false;
		}
	}
	return true;
}

static std::string EscapeSbplString(const std::string &s)
{
	std::string out;
	out.reserve(s.size() + 4);
	for (char c : s) {
		if (c == '\\' || c == '"') {
			out.push_back('\\');
		}
		out.push_back(c);
	}
	return out;
}

static bool IsDirectoryPath(const std::string &path)
{
	std::error_code ec;
	return fs::is_directory(Utf8ToFsPath(path), ec);
}

static std::string FindEnclosingAppBundle(const std::string &exe_path)
{
	fs::path p = Utf8ToFsPath(exe_path);
	for (fs::path cur = p.parent_path(); !cur.empty() && cur != cur.parent_path(); cur = cur.parent_path()) {
		if (cur.extension() == ".app") {
			return StripTrailingSlash(FsPathToUtf8(cur));
		}
	}
	return {};
}

#if defined(_CS_DARWIN_USER_TEMP_DIR) && defined(_CS_DARWIN_USER_CACHE_DIR)
static std::string GetDarwinConfstrDir(int name)
{
	size_t n = confstr(name, nullptr, 0);
	if (n <= 1) {
		return {};
	}
	std::string buf(n, '\0');
	if (confstr(name, &buf[0], buf.size()) == 0) {
		return {};
	}
	buf.resize(std::strlen(buf.c_str()));
	return StripTrailingSlash(std::move(buf));
}
#endif

static void AddSbplPathVariants(const std::string &raw,
                                std::vector<SbplPathEntry> &out,
                                std::unordered_set<std::string> &seen)
{
	if (raw.empty()) {
		return;
	}
	const bool hint_dir = (raw.size() > 1 && raw.back() == '/');
	std::vector<std::string> variants;
	AddPathVariants(raw, variants, seen);
	bool is_dir = hint_dir;
	for (const auto &v : variants) {
		is_dir = is_dir || IsDirectoryPath(v);
		if (IsValidSbplPath(v)) {
			out.push_back({v, is_dir});
		}
	}
}

static std::string BuildMacSandboxProfile(const std::string &runner_exe,
                                          const VmSandboxConfig &cfg,
                                          bool *skipped_root_out)
{
	if (skipped_root_out) {
		*skipped_root_out = false;
	}

	std::string resolved_runner = ResolveExecutableOnPath(runner_exe);
	std::string home = PlatformGetHomeDir();

	std::vector<std::string> exec_paths;
	std::unordered_set<std::string> exec_seen;
	AddPathVariants(resolved_runner, exec_paths, exec_seen);

	std::vector<SbplPathEntry> rw_entries;
	std::unordered_set<std::string> rw_seen;
	for (const auto &p : cfg.rw_paths) {
		if (IsRootPath(p)) {
			if (skipped_root_out) {
				*skipped_root_out = true;
			}
			continue;
		}
		AddSbplPathVariants(p, rw_entries, rw_seen);
	}

	std::vector<SbplPathEntry> ro_entries;
	std::unordered_set<std::string> ro_seen;
	for (const auto &p : cfg.ro_paths) {
		if (!IsRootPath(p)) {
			AddSbplPathVariants(p, ro_entries, ro_seen);
		}
	}
	for (const auto &ep : exec_paths) {
		AddSbplPathVariants(ep, ro_entries, ro_seen);
		std::string app = FindEnclosingAppBundle(ep);
		if (!app.empty()) {
			AddSbplPathVariants(app + "/", ro_entries, ro_seen);
		}
	}
	// Allow standalone runners inside $HOME to load sibling .dylibs / keycodes
	if (std::string sib_dir = GetRunnerSiblingDir(resolved_runner, home); !sib_dir.empty()) {
		AddSbplPathVariants(sib_dir + "/", ro_entries, ro_seen);
	}

	std::string prof;
	prof.reserve(2048);
	prof += "(version 1)\n(allow default)\n";

	auto emit_read = [&](const char *action, const char *matcher, const std::string &path) {
		std::string sp = EscapeSbplString(path);
		prof += std::string("(") + action + " file-read-data (" + matcher + " \"" + sp + "\"))\n";
		prof += std::string("(") + action + " file-read-xattr (" + matcher + " \"" + sp + "\"))\n";
	};

	// Block executing any binary other than the configured emulator runner
	prof += "(deny process-exec* (subpath \"/\"))\n";
	for (const auto &ep : exec_paths) {
		if (IsValidSbplPath(ep)) {
			prof += "(allow process-exec* (literal \"" + EscapeSbplString(ep) + "\"))\n";
		}
	}
	// Block indirect app launches via LaunchServices / AppleEvents
	prof += "(deny appleevent-send)\n(deny lsopen)\n";

	// Block filesystem writes outside VM bundle, configured disks/ExtFS, and user's temp/GPU caches
	prof += "(deny file-write* (subpath \"/\"))\n(allow file-write* (subpath \"/dev\"))\n";
#if defined(_CS_DARWIN_USER_TEMP_DIR) && defined(_CS_DARWIN_USER_CACHE_DIR)
	std::string darwin_tmp = GetDarwinConfstrDir(_CS_DARWIN_USER_TEMP_DIR);
	std::string darwin_cache = GetDarwinConfstrDir(_CS_DARWIN_USER_CACHE_DIR);
#else
	std::string darwin_tmp, darwin_cache;
#endif
	if (!darwin_tmp.empty() || !darwin_cache.empty()) {
		std::vector<std::string> cache_dirs;
		std::unordered_set<std::string> cache_seen;
		AddPathVariants(darwin_tmp, cache_dirs, cache_seen);
		AddPathVariants(darwin_cache, cache_dirs, cache_seen);
		for (const auto &cd : cache_dirs) {
			if (IsValidSbplPath(cd)) {
				prof += "(allow file-write* (subpath \"" + EscapeSbplString(cd) + "\"))\n";
			}
		}
	} else {
		prof += "(allow file-write* (subpath \"/private/var/folders\"))\n"
		        "(allow file-write* (subpath \"/var/folders\"))\n";
	}
	for (const auto &e : rw_entries) {
		prof += std::string("(allow file-write* (") + (e.is_dir ? "subpath" : "literal") +
		        " \"" + EscapeSbplString(e.path) + "\"))\n";
	}

	// Block reading external volumes and user's home directory except configured VM/runner paths
	// and minimal macOS UI/audio/GPU directories (file-read-metadata stays allowed for traversal).
	emit_read("deny", "subpath", "/Volumes");
	if (!home.empty()) {
		std::vector<std::string> home_variants;
		std::unordered_set<std::string> home_seen;
		AddPathVariants(home, home_variants, home_seen);

		static const char *kAllowedHomeSubdirs[] = {
			"/Library/Preferences", "/Library/Caches", "/Library/Fonts",
			"/Library/Audio", "/Library/Keyboard Layouts",
			"/Library/Input Methods", "/Library/ColorSync",
		};
		for (const auto &hv : home_variants) {
			if (!IsValidSbplPath(hv)) {
				continue;
			}
			emit_read("deny", "subpath", hv);
			for (const char *sub : kAllowedHomeSubdirs) {
				emit_read("allow", "subpath", hv + sub);
			}
		}
	}
	for (const auto &e : rw_entries) {
		emit_read("allow", e.is_dir ? "subpath" : "literal", e.path);
	}
	for (const auto &e : ro_entries) {
		emit_read("allow", e.is_dir ? "subpath" : "literal", e.path);
	}

	if (!cfg.allow_network) {
		// Scope to IP only so local AF_UNIX sockets (CoreAudio/WindowServer/IPC) stay working
		prof += "(deny network-outbound (remote ip))\n"
		        "(deny network-inbound (local ip))\n"
		        "(deny network-bind (local ip))\n";
	}
	return prof;
}

namespace vm_sandbox_internal {

bool PrepareMacSandboxSpawn(const std::vector<std::string> &args,
                            const VmSandboxConfig &cfg,
                            std::vector<std::string> &out_exec_args,
                            std::string *note_out)
{
	if (!PlatformIsSandboxSupported()) {
		if (note_out) {
			*note_out = std::string("unavailable (") + kMacSandboxExecPath + " not found)";
		}
		return false;
	}
	bool skipped_root = false;
	std::string profile = BuildMacSandboxProfile(args[0], cfg, &skipped_root);
	out_exec_args.clear();
	out_exec_args.reserve(args.size() + 3);
	out_exec_args.push_back(kMacSandboxExecPath);
	out_exec_args.push_back("-p");
	out_exec_args.push_back(std::move(profile));
	out_exec_args.insert(out_exec_args.end(), args.begin(), args.end());
	if (note_out) {
		*note_out = std::string("macOS Seatbelt (writes & home/Volumes reads restricted, no child exec") +
		            (cfg.allow_network ? ")" : ", IP network blocked)");
		if (skipped_root) {
			*note_out += std::string(" [WARNING: ") + kSkippedRootWarning + "]";
		}
	}
	return true;
}

} // namespace vm_sandbox_internal

bool PlatformIsSandboxSupported()
{
	return access(kMacSandboxExecPath, X_OK) == 0;
}

void PlatformApplySelfSandbox(const PlatformLaunchContext &ctx,
                              const char *vmdir,
                              const char *config_path,
                              bool is_ppc,
                              bool prefs_editor_ran)
{
	if (IsProcessSandboxed() || !PrefsFindBool("sandbox")) {
		return;
	}
	if (!PlatformIsSandboxSupported()) {
		return;
	}
	std::string self_exe = PlatformGetExecutablePath(ctx.orig_argv.empty() ? nullptr : ctx.orig_argv[0].c_str());
	if (self_exe.empty()) {
		return;
	}

	VmSandboxConfig cfg = BuildSelfSandboxConfig(ctx.orig_cwd, vmdir, config_path, is_ppc);
	bool skipped_root = false;
	std::string profile = BuildMacSandboxProfile(self_exe, cfg, &skipped_root);
	if (skipped_root) {
		std::fprintf(stderr, "Sandbox: WARNING %s\n", kSkippedRootWarning);
	}

	static constexpr const char *kForwardValueFlags[] = {
		"--config", "--break", "--loadbreak", "--switch", "--display", "--gui-connection"
	};
	static constexpr const char *kForwardBoolFlags[] = { "--rominfo", "--cdboot" };
	auto matches_any = [](const std::string &s, const auto &list) {
		return std::any_of(std::begin(list), std::end(list), [&](const char *f) { return s == f; });
	};

	std::vector<std::string> exec_args;
	exec_args.reserve(ctx.orig_argv.size() + 7);
	exec_args.push_back(kMacSandboxExecPath);
	exec_args.push_back("-p");
	exec_args.push_back(std::move(profile));
	exec_args.push_back(self_exe);
	for (size_t i = 1; i < ctx.orig_argv.size(); ++i) {
		const std::string &arg = ctx.orig_argv[i];
		if (arg == "--nogui") {
			if (i + 1 < ctx.orig_argv.size() &&
			    (ctx.orig_argv[i + 1] == "true" || ctx.orig_argv[i + 1] == "false")) {
				++i;
			}
			continue;
		}
		if (arg == "--gui" || arg == "--settings") {
			continue;
		}
		if (vmdir && *vmdir && arg == "--vmdir") {
			if (i + 1 < ctx.orig_argv.size()) {
				++i;
			}
			continue;
		}
		if (prefs_editor_ran) {
			// PrefsEditor() already saved all merged prefs; only forward non-pref main_unix flags.
			if (matches_any(arg, kForwardValueFlags)) {
				exec_args.push_back(arg);
				if (i + 1 < ctx.orig_argv.size()) {
					exec_args.push_back(ctx.orig_argv[++i]);
				}
			} else if (matches_any(arg, kForwardBoolFlags)) {
				exec_args.push_back(arg);
			} else if (arg.rfind("--", 0) == 0 && i + 1 < ctx.orig_argv.size()) {
				++i;
			}
			continue;
		}
		exec_args.push_back(arg);
	}
	if (vmdir && *vmdir) {
		exec_args.push_back("--vmdir");
		exec_args.push_back(vmdir);
	}
	exec_args.push_back("--nogui");
	exec_args.push_back("true");

	std::error_code ec;
	fs::path pre_exec_cwd = fs::current_path(ec);
	if (!ctx.orig_cwd.empty()) {
		(void)chdir(ctx.orig_cwd.c_str());
	}
	auto argv = BuildPosixArgv(exec_args);
	std::vector<std::string> env_storage;
	std::vector<char *> envp;
	BuildPosixEnvWithSandbox(true, env_storage, envp);
	execve(kMacSandboxExecPath, argv.data(), envp.data());

	// Only reached if execve failed
	int err = errno;
	if (!pre_exec_cwd.empty()) {
		(void)chdir(FsPathToUtf8(pre_exec_cwd).c_str());
	}
	std::fprintf(stderr, "WARNING: failed to re-exec under sandbox-exec (%s); continuing unsandboxed\n",
	             std::strerror(err));
}
