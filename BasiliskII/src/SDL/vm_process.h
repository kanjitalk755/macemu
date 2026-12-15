/*
 *  vm_process.h - Cross-platform VM process & OS path helpers (SDL3 or SDL2)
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

#ifndef VM_PROCESS_H
#define VM_PROCESS_H

#include <filesystem>
#include <memory>
#include <string>
#include <vector>

#include "vm_sandbox.h"

class VmProcess {
public:
	VmProcess();
	~VmProcess();

	VmProcess(const VmProcess &) = delete;
	VmProcess &operator=(const VmProcess &) = delete;
	VmProcess(VmProcess &&) noexcept;
	VmProcess &operator=(VmProcess &&) noexcept;

	bool Spawn(const std::vector<std::string> &args,
	           std::string *error_out = nullptr,
	           const VmSandboxConfig *sandbox = nullptr,
	           std::string *sandbox_note_out = nullptr);
	static bool SpawnDetached(const std::vector<std::string> &args);
	bool IsRunning() const;
	// Non-blocking read of any currently available stdout+stderr output from the child process.
	std::string ReadOutput();
	// Non-blocking poll: returns true if process has exited (drains final output, sets exit_code, cleans up handle).
	bool PollExited(int *exit_code_out = nullptr, std::string *final_output_out = nullptr);
	void Terminate();
	void Close();

private:
	std::string DrainOutputTail();

	struct Impl;
	std::unique_ptr<Impl> impl_;
};

// Cross-platform OS path / file-manager helpers (work on both SDL3 and SDL2)
inline std::filesystem::path Utf8ToFsPath(const std::string &s)
{
#ifdef _WIN32
	return std::filesystem::u8path(s);
#else
	return std::filesystem::path(s);
#endif
}

inline std::string FsPathToUtf8(const std::filesystem::path &p)
{
#ifdef _WIN32
	return p.u8string();
#else
	return p.string();
#endif
}

#ifndef _WIN32
inline std::vector<char *> BuildPosixArgv(const std::vector<std::string> &args)
{
	std::vector<char *> argv;
	argv.reserve(args.size() + 1);
	for (const auto &a : args) {
		argv.push_back(const_cast<char *>(a.c_str()));
	}
	argv.push_back(nullptr);
	return argv;
}
#endif

std::string PlatformGetPrefPath(const char *org, const char *app);
std::string PlatformGetBasePath();
std::string PlatformGetExecutablePath(const char *argv0 = nullptr);
std::string PlatformGetDocumentsDir();
std::string PlatformGetHomeDir();
bool PlatformRevealInFileManager(const std::string &path);

#endif // VM_PROCESS_H
