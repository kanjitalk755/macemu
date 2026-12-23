/*
 *  vm_process.cpp - Cross-platform VM process & OS path helpers (SDL3, SDL2, or SDL1)
 *
 *  This program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
 *  the Free Software Foundation; either version 2 of the License, or
 *  (at your option) any later version.
 *
 *  This program is distributed in the hope that it will be useful,
 *  but WITHOUT ANY WARRANTY; without even the implied warranty of
 *  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 *  GNU General Public License for more details.
 *
 *  You should have received a copy of the GNU General Public License
 *  along with this program; if not, write to the Free Software
 *  Foundation, Inc., 59 Temple Place, Suite 330, Boston, MA  02111-1307  USA
 */

#include "vm_process.h"

#include <cstdlib>
#include <filesystem>

#ifdef _WIN32
#  ifndef WIN32_LEAN_AND_MEAN
#    define WIN32_LEAN_AND_MEAN
#  endif
#  include <windows.h>
#  include <shellapi.h>
#else
#  include <cerrno>
#  include <csignal>
#  include <cstring>
#  include <fcntl.h>
#  include <sys/wait.h>
#  include <unistd.h>
#  ifdef __APPLE__
#    include <mach-o/dyld.h>
#  endif
#endif

#include "my_sdl.h"

namespace fs = std::filesystem;

#ifdef _WIN32
static std::wstring Utf8ToWide(const std::string &s)
{
	if (s.empty()) {
		return {};
	}
	int wlen = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, nullptr, 0);
	if (wlen <= 1) {
		return {};
	}
	std::wstring out(static_cast<size_t>(wlen - 1), L'\0');
	MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, &out[0], wlen);
	return out;
}

static std::string WideToUtf8(const wchar_t *ws)
{
	if (!ws || !*ws) {
		return {};
	}
	int len = WideCharToMultiByte(CP_UTF8, 0, ws, -1, nullptr, 0, nullptr, nullptr);
	if (len <= 1) {
		return {};
	}
	std::string out(static_cast<size_t>(len - 1), '\0');
	WideCharToMultiByte(CP_UTF8, 0, ws, -1, &out[0], len, nullptr, nullptr);
	return out;
}

static std::string BuildWin32CommandLine(const std::vector<std::string> &args)
{
	std::string cmdline;
	for (size_t i = 0; i < args.size(); ++i) {
		if (i > 0) {
			cmdline.push_back(' ');
		}
		const std::string &arg = args[i];
		bool needs_quote = arg.empty() || (arg.find_first_of(" \t\"") != std::string::npos);
		if (!needs_quote) {
			cmdline += arg;
			continue;
		}
		cmdline.push_back('"');
		size_t backslashes = 0;
		for (char c : arg) {
			if (c == '\\') {
				++backslashes;
			} else if (c == '"') {
				cmdline.append(backslashes * 2 + 1, '\\');
				cmdline.push_back('"');
				backslashes = 0;
			} else {
				if (backslashes > 0) {
					cmdline.append(backslashes, '\\');
					backslashes = 0;
				}
				cmdline.push_back(c);
			}
		}
		if (backslashes > 0) {
			cmdline.append(backslashes * 2, '\\');
		}
		cmdline.push_back('"');
	}
	return cmdline;
}
#endif

struct VmProcess::Impl {
#ifdef _WIN32
	HANDLE hProcess = nullptr;
	HANDLE hJob = nullptr;
	HANDLE hOutRead = nullptr;
	void Reset()
	{
		if (hProcess) {
			CloseHandle(hProcess);
			hProcess = nullptr;
		}
		if (hJob) {
			CloseHandle(hJob);
			hJob = nullptr;
		}
		if (hOutRead) {
			CloseHandle(hOutRead);
			hOutRead = nullptr;
		}
	}
#else
	pid_t pid = -1;
	int out_fd = -1;
	void Reset()
	{
		if (pid > 0) {
			int status = 0;
			waitpid(pid, &status, WNOHANG);
			pid = -1;
		}
		if (out_fd >= 0) {
			close(out_fd);
			out_fd = -1;
		}
	}
#endif
	~Impl() { Reset(); }
};

std::string VmProcess::DrainOutputTail()
{
	// Cap total drained chunks (64 * 64 KB = 4 MB) so a noisy child or an inherited
	// pipe handle cannot stall the launcher UI thread on process exit.
	constexpr size_t kMaxTailBytes = 65536;
	constexpr int kMaxDrainIterations = 64;
	std::string out;
	for (int iter = 0; iter < kMaxDrainIterations; ++iter) {
		std::string chunk = ReadOutput();
		if (chunk.empty()) {
			break;
		}
		out += chunk;
		if (out.size() > kMaxTailBytes) {
			out.erase(0, out.size() - kMaxTailBytes);
		}
	}
	return out;
}

bool VmProcess::Spawn(const std::vector<std::string> &args,
                      std::string *error_out,
                      const VmSandboxConfig *sandbox,
                      std::string *sandbox_note_out)
{
	Close();
	if (!impl_) {
		impl_ = std::make_unique<Impl>();
	}
	if (sandbox_note_out) {
		sandbox_note_out->clear();
	}
	if (args.empty()) {
		return false;
	}

#ifdef _WIN32
	const bool use_sandbox = (sandbox != nullptr && sandbox->enabled);
	std::wstring wcmdline = Utf8ToWide(BuildWin32CommandLine(args));
	SECURITY_ATTRIBUTES sa = {};
	sa.nLength = sizeof(sa);
	sa.bInheritHandle = TRUE;
	HANDLE hRead = nullptr, hWrite = nullptr;
	bool has_pipe = (CreatePipe(&hRead, &hWrite, &sa, 0) != 0);
	if (has_pipe) {
		SetHandleInformation(hRead, HANDLE_FLAG_INHERIT, 0);
	}

	HANDLE hJob = nullptr;
	if (use_sandbox) {
#ifdef ENABLE_SANDBOX
		hJob = static_cast<HANDLE>(VmSandboxCreateWindowsJob(sandbox_note_out));
#else
		if (sandbox_note_out) {
			*sandbox_note_out = "disabled at build time";
		}
#endif
	}

	STARTUPINFOW si = {};
	si.cb = sizeof(si);
	if (has_pipe) {
		si.dwFlags = STARTF_USESTDHANDLES;
		si.hStdOutput = hWrite;
		si.hStdError = hWrite;
		si.hStdInput = GetStdHandle(STD_INPUT_HANDLE);
	}

	auto launch_proc = [&](HANDLE job, PROCESS_INFORMATION &pi_out, DWORD &err_out) -> bool {
		std::vector<wchar_t> mutable_cmd(wcmdline.begin(), wcmdline.end());
		mutable_cmd.push_back(L'\0');
		DWORD create_flags = job ? CREATE_SUSPENDED : 0;
		LPVOID env_ptr = nullptr;
#ifdef ENABLE_SANDBOX
		std::vector<wchar_t> env_block;
		if (VmSandboxBuildWin32EnvBlockIfNeeded(job != nullptr, env_block)) {
			env_ptr = env_block.data();
			create_flags |= CREATE_UNICODE_ENVIRONMENT;
		}
#endif
		BOOL ok = CreateProcessW(nullptr, mutable_cmd.data(), nullptr, nullptr, has_pipe ? TRUE : FALSE,
		                         create_flags, env_ptr, nullptr, &si, &pi_out);
		err_out = ok ? 0 : GetLastError();
		return ok != 0;
	};

	PROCESS_INFORMATION pi = {};
	DWORD create_err = 0;
	bool ok = launch_proc(hJob, pi, create_err);
#ifdef ENABLE_SANDBOX
	if (ok && hJob) {
		if (VmSandboxAssignWindowsJob(hJob, pi.hProcess, sandbox_note_out)) {
			ResumeThread(pi.hThread);
		} else {
			// Do not resume an unsandboxed child that already inherited MACEMU_SANDBOXED=1;
			// terminate it and respawn cleanly without the sandbox marker.
			TerminateProcess(pi.hProcess, 1);
			CloseHandle(pi.hThread);
			CloseHandle(pi.hProcess);
			CloseHandle(hJob);
			hJob = nullptr;
			pi = {};
			ok = launch_proc(nullptr, pi, create_err);
		}
	}
#endif
	if (has_pipe) {
		CloseHandle(hWrite);
	}
	if (!ok) {
		if (has_pipe) {
			CloseHandle(hRead);
		}
		if (hJob) {
			CloseHandle(hJob);
		}
		if (error_out) {
			*error_out = "CreateProcess failed (error " + std::to_string(create_err) + ")";
		}
		return false;
	}

	CloseHandle(pi.hThread);
	impl_->hProcess = pi.hProcess;
	impl_->hJob = hJob;
	impl_->hOutRead = has_pipe ? hRead : nullptr;
	return true;
#else
#ifdef ENABLE_SANDBOX
	PosixSandboxSpawnSession sandbox_session;
	sandbox_session.Prepare(args, sandbox, sandbox_note_out);
#else
	if (sandbox && sandbox->enabled && sandbox_note_out) {
		*sandbox_note_out = "disabled at build time";
	}
	auto argv = BuildPosixArgv(args);
#endif

	int pipefd[2] = {-1, -1};
	bool has_pipe = (pipe(pipefd) == 0);
	if (has_pipe) {
		fcntl(pipefd[0], F_SETFD, FD_CLOEXEC);
		fcntl(pipefd[1], F_SETFD, FD_CLOEXEC);
	}
	pid_t pid = fork();
	if (pid < 0) {
		int fork_err = errno;
		if (has_pipe) {
			close(pipefd[0]);
			close(pipefd[1]);
		}
		if (error_out) {
			*error_out = std::strerror(fork_err);
		}
		return false;
	}
	if (pid == 0) {
		if (has_pipe) {
			if (pipefd[0] != pipefd[1]) {
				close(pipefd[0]);
			}
			const int targets[2] = {STDOUT_FILENO, STDERR_FILENO};
			for (int target : targets) {
				if (pipefd[1] != target) {
					dup2(pipefd[1], target);
				} else {
					int fdflags = fcntl(target, F_GETFD, 0);
					if (fdflags >= 0) {
						fcntl(target, F_SETFD, fdflags & ~FD_CLOEXEC);
					}
				}
			}
			if (pipefd[1] != STDOUT_FILENO && pipefd[1] != STDERR_FILENO) {
				close(pipefd[1]);
			}
		}
#ifdef ENABLE_SANDBOX
		sandbox_session.ExecInChild();
#else
		execvp(argv[0], argv.data());
		_exit(127);
#endif
	}
	if (has_pipe) {
		close(pipefd[1]);
		int flags = fcntl(pipefd[0], F_GETFL, 0);
		if (flags >= 0) {
			fcntl(pipefd[0], F_SETFL, flags | O_NONBLOCK);
		}
		impl_->out_fd = pipefd[0];
	}
	impl_->pid = pid;
	return true;
#endif
}

bool VmProcess::SpawnDetached(const std::vector<std::string> &args)
{
	if (args.empty()) {
		return false;
	}
#ifdef _WIN32
	std::wstring wcmdline = Utf8ToWide(BuildWin32CommandLine(args));
	STARTUPINFOW si = {};
	si.cb = sizeof(si);
	PROCESS_INFORMATION pi = {};
	std::vector<wchar_t> mutable_cmd(wcmdline.begin(), wcmdline.end());
	mutable_cmd.push_back(L'\0');
	if (!CreateProcessW(nullptr, mutable_cmd.data(), nullptr, nullptr, FALSE,
	                    0, nullptr, nullptr, &si, &pi)) {
		return false;
	}
	CloseHandle(pi.hThread);
	CloseHandle(pi.hProcess);
	return true;
#else
	auto argv = BuildPosixArgv(args);

	// Double-fork so init/launchd reaps the grandchild (no zombie processes)
	pid_t pid = fork();
	if (pid < 0) {
		return false;
	}
	if (pid == 0) {
		pid_t grand = fork();
		if (grand == 0) {
			execvp(argv[0], argv.data());
			_exit(127);
		}
		_exit(0);
	}
	int status = 0;
	while (waitpid(pid, &status, 0) < 0 && errno == EINTR) {}
	return true;
#endif
}

bool VmProcess::IsRunning() const
{
	if (!impl_) {
		return false;
	}
#ifdef _WIN32
	return impl_->hProcess != nullptr;
#else
	return impl_->pid > 0;
#endif
}

std::string VmProcess::ReadOutput()
{
	std::string out;
	if (!impl_) {
		return out;
	}
#ifdef _WIN32
	if (!impl_->hOutRead) {
		return out;
	}
	char buf[4096];
	for (;;) {
		DWORD avail = 0;
		if (!PeekNamedPipe(impl_->hOutRead, nullptr, 0, nullptr, &avail, nullptr) || avail == 0) {
			break;
		}
		DWORD to_read = (avail < sizeof(buf)) ? avail : static_cast<DWORD>(sizeof(buf));
		DWORD got = 0;
		if (!ReadFile(impl_->hOutRead, buf, to_read, &got, nullptr) || got == 0) {
			break;
		}
		out.append(buf, got);
		if (out.size() >= 65536) {
			break;
		}
	}
#else
	if (impl_->out_fd < 0) {
		return out;
	}
	char buf[4096];
	for (;;) {
		ssize_t n = read(impl_->out_fd, buf, sizeof(buf));
		if (n > 0) {
			out.append(buf, static_cast<size_t>(n));
			if (out.size() >= 65536) {
				break;
			}
		} else if (n == 0) {
			close(impl_->out_fd);
			impl_->out_fd = -1;
			break;
		} else {
			if (errno == EINTR) {
				continue;
			}
			break; // EAGAIN / EWOULDBLOCK
		}
	}
#endif
	return out;
}

bool VmProcess::PollExited(int *exit_code_out, std::string *final_output_out)
{
	if (!IsRunning()) {
		return false;
	}
#ifdef _WIN32
	DWORD wait = WaitForSingleObject(impl_->hProcess, 0);
	if (wait == WAIT_OBJECT_0) {
		if (final_output_out) {
			*final_output_out = DrainOutputTail();
		}
		DWORD code = 0;
		GetExitCodeProcess(impl_->hProcess, &code);
		impl_->Reset();
		if (exit_code_out) {
			*exit_code_out = static_cast<int>(code);
		}
		return true;
	}
	return false;
#else
	int status = 0;
	pid_t r = waitpid(impl_->pid, &status, WNOHANG);
	if (r == impl_->pid || (r < 0 && errno == ECHILD)) {
		const bool reaped = (r == impl_->pid);
		if (final_output_out) {
			*final_output_out = DrainOutputTail();
		}
		impl_->pid = -1;
		impl_->Reset();
		if (exit_code_out) {
			if (reaped && WIFEXITED(status)) {
				*exit_code_out = WEXITSTATUS(status);
			} else if (reaped && WIFSIGNALED(status)) {
				*exit_code_out = 128 + WTERMSIG(status);
			} else {
				*exit_code_out = -1;
			}
		}
		return true;
	}
	return false;
#endif
}

void VmProcess::Terminate()
{
	if (!IsRunning()) {
		return;
	}
#ifdef _WIN32
	if (impl_->hJob && TerminateJobObject(impl_->hJob, 1)) {
		return;
	}
	TerminateProcess(impl_->hProcess, 1);
#else
	kill(impl_->pid, SIGTERM);
#endif
}

VmProcess::VmProcess() : impl_(std::make_unique<Impl>()) {}
VmProcess::~VmProcess() { Close(); }
VmProcess::VmProcess(VmProcess &&) noexcept = default;
VmProcess &VmProcess::operator=(VmProcess &&) noexcept = default;

void VmProcess::Close()
{
	if (impl_) {
		impl_->Reset();
	}
}

#if !SDL_VERSION_ATLEAST(2, 0, 0)
static char *DuplicateDirWithTrailingSep(const fs::path &dir)
{
	std::string out = FsPathToUtf8(dir);
	if (out.empty()) {
		return nullptr;
	}
	if (out.back() != '/' && out.back() != '\\') {
		out.push_back(static_cast<char>(fs::path::preferred_separator));
	}
	return SDL_strdup(out.c_str());
}

static char *SDL_GetPrefPath(const char *org, const char *app)
{
	if (!app || !*app) {
		return nullptr;
	}
	fs::path dir;
#ifdef __APPLE__
	std::string home = PlatformGetHomeDir();
	if (home.empty()) {
		return nullptr;
	}
	dir = Utf8ToFsPath(home) / "Library" / "Application Support";
#elif defined(_WIN32)
	const wchar_t *appdata = _wgetenv(L"APPDATA");
	if (appdata && *appdata) {
		dir = fs::path(appdata);
	} else {
		std::string home = PlatformGetHomeDir();
		if (home.empty()) {
			return nullptr;
		}
		dir = Utf8ToFsPath(home);
	}
#else
	const char *xdg = std::getenv("XDG_DATA_HOME");
	if (xdg && *xdg) {
		dir = Utf8ToFsPath(xdg);
	} else {
		std::string home = PlatformGetHomeDir();
		if (home.empty()) {
			return nullptr;
		}
		dir = Utf8ToFsPath(home) / ".local" / "share";
	}
#endif
	if (org && *org) {
		dir /= Utf8ToFsPath(org);
	}
	dir /= Utf8ToFsPath(app);
	std::error_code ec;
	fs::create_directories(dir, ec);
	return fs::is_directory(dir, ec) ? DuplicateDirWithTrailingSep(dir) : nullptr;
}

static char *SDL_GetBasePath()
{
	std::string exe = PlatformGetExecutablePath(nullptr);
	return exe.empty() ? nullptr : DuplicateDirWithTrailingSep(Utf8ToFsPath(exe).parent_path());
}
#endif

std::string PlatformGetPrefPath(const char *org, const char *app)
{
	char *p = SDL_GetPrefPath(org, app);
	if (!p) {
		return {};
	}
	std::string out(p);
	SDL_free(p);
	return out;
}

#if SDL_VERSION_ATLEAST(3, 0, 0)
std::string PlatformGetBasePath()
{
	const char *p = SDL_GetBasePath();
	return p ? std::string(p) : std::string();
}

std::string PlatformGetDocumentsDir()
{
	if (const char *docs = SDL_GetUserFolder(SDL_FOLDER_DOCUMENTS)) {
		return docs;
	}
	if (const char *home = SDL_GetUserFolder(SDL_FOLDER_HOME)) {
		return home;
	}
	return PlatformGetHomeDir();
}
#else
std::string PlatformGetBasePath()
{
	char *p = SDL_GetBasePath();
	if (!p) {
		return {};
	}
	std::string out(p);
	SDL_free(p);
	return out;
}

std::string PlatformGetDocumentsDir()
{
	std::string home = PlatformGetHomeDir();
	if (home.empty()) {
		return {};
	}
	std::error_code ec;
	fs::path docs = Utf8ToFsPath(home) / "Documents";
	return fs::is_directory(docs, ec) ? FsPathToUtf8(docs) : home;
}
#endif

std::string PlatformGetExecutablePath(const char *argv0)
{
	std::error_code ec;
#ifdef __APPLE__
	uint32_t size = 0;
	_NSGetExecutablePath(nullptr, &size);
	if (size > 0) {
		std::string buf(size, '\0');
		if (_NSGetExecutablePath(buf.data(), &size) == 0) {
			fs::path p = Utf8ToFsPath(buf.c_str());
			fs::path canon = fs::weakly_canonical(p, ec);
			return (!ec && !canon.empty()) ? FsPathToUtf8(canon) : FsPathToUtf8(p);
		}
	}
#elif defined(_WIN32)
	std::wstring wbuf(1024, L'\0');
	DWORD len = GetModuleFileNameW(nullptr, wbuf.data(), static_cast<DWORD>(wbuf.size()));
	if (len > 0 && len < wbuf.size()) {
		wbuf.resize(len);
		return WideToUtf8(wbuf.c_str());
	}
#else
	fs::path self = fs::read_symlink("/proc/self/exe", ec);
	if (!ec && !self.empty()) {
		return FsPathToUtf8(self);
	}
#endif
	if (argv0 && *argv0) {
		fs::path p = Utf8ToFsPath(argv0);
		if (fs::is_regular_file(p, ec)) {
			fs::path canon = fs::weakly_canonical(p, ec);
			return (!ec && !canon.empty()) ? FsPathToUtf8(canon) : FsPathToUtf8(p);
		}
	}
	return {};
}

std::string PlatformGetHomeDir()
{
#ifdef _WIN32
	const wchar_t *home = _wgetenv(L"USERPROFILE");
	return WideToUtf8(home);
#else
	const char *home = std::getenv("HOME");
	return (home && *home) ? std::string(home) : std::string();
#endif
}

bool PlatformRevealInFileManager(const std::string &path)
{
	if (path.empty()) {
		return false;
	}
#ifdef __APPLE__
	return VmProcess::SpawnDetached({"/usr/bin/open", "-R", path});
#elif defined(_WIN32)
	std::wstring wpath = Utf8ToWide(path);
	if (wpath.empty()) {
		return false;
	}
	for (wchar_t &c : wpath) {
		if (c == L'/') {
			c = L'\\';
		}
	}
	// Avoid trailing backslash escaping the closing quote in /select,"..."
	while (wpath.size() > 3 && wpath.back() == L'\\') {
		wpath.pop_back();
	}
	std::wstring params = L"/select,\"" + wpath + L"\"";
	HINSTANCE res = ShellExecuteW(nullptr, L"open", L"explorer.exe", params.c_str(), nullptr, SW_SHOWNORMAL);
	return reinterpret_cast<intptr_t>(res) > 32;
#else
	std::error_code ec;
	fs::path p = Utf8ToFsPath(path);
	fs::path target = fs::is_directory(p, ec) ? p : p.parent_path();
	std::string dir = target.empty() ? std::string(".") : FsPathToUtf8(target);
	return VmProcess::SpawnDetached({"xdg-open", dir});
#endif
}
