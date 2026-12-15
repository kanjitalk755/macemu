// vm_sandbox_win.cpp - Windows Job Object sandboxing backend
// SPDX-License-Identifier: GPL-2.0-or-later

#ifndef WIN32_LEAN_AND_MEAN
#  define WIN32_LEAN_AND_MEAN
#endif
#include "sysdeps.h"

#include <algorithm>
#include <cstdlib>
#include <cwchar>
#include <windows.h>

#include "prefs.h"
#include "vm_sandbox_internal.h"

using namespace vm_sandbox_internal;

static int CompareWin32EnvNames(const std::wstring &a, const std::wstring &b)
{
	// Windows requires Unicode env blocks sorted in locale-independent uppercase ordinal order
	// by variable name (before '='), skipping a leading '=' for per-drive entries (=C:=...).
	size_t a_eq = a.find(L'=', (!a.empty() && a[0] == L'=') ? 1 : 0);
	size_t b_eq = b.find(L'=', (!b.empty() && b[0] == L'=') ? 1 : 0);
	size_t a_len = (a_eq == std::wstring::npos) ? a.size() : a_eq;
	size_t b_len = (b_eq == std::wstring::npos) ? b.size() : b_eq;
	return CompareStringOrdinal(a.c_str(), static_cast<int>(a_len),
	                            b.c_str(), static_cast<int>(b_len), TRUE) - CSTR_EQUAL;
}

void *VmSandboxCreateWindowsJob(std::string *note_out)
{
#ifdef JOB_OBJECT_LIMIT_ACTIVE_PROCESS
	HANDLE hJob = CreateJobObjectW(nullptr, nullptr);
	if (!hJob) {
		if (note_out) {
			*note_out = "unavailable (CreateJobObject failed)";
		}
		return nullptr;
	}

	// Restrict to a single active process (blocks spawning cmd.exe/powershell.exe).
	// Intentionally omit JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE so closing the launcher
	// detaches without hard-killing running VMs; kernel keeps job limits until exit.
	JOBOBJECT_EXTENDED_LIMIT_INFORMATION ext = {};
	ext.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_ACTIVE_PROCESS;
	ext.BasicLimitInformation.ActiveProcessLimit = 1;
	if (!SetInformationJobObject(hJob, JobObjectExtendedLimitInformation, &ext, sizeof(ext))) {
		CloseHandle(hJob);
		if (note_out) {
			*note_out = "unavailable (SetInformationJobObject failed)";
		}
		return nullptr;
	}

#if defined(JOB_OBJECT_UILIMIT_EXITWINDOWS) && defined(JOB_OBJECT_UILIMIT_DESKTOP)
	// Keep SDL fullscreen, clipboard, keyboard grab, and OLE/IME working
	JOBOBJECT_BASIC_UI_RESTRICTIONS ui = {};
	ui.UIRestrictionsClass = JOB_OBJECT_UILIMIT_EXITWINDOWS | JOB_OBJECT_UILIMIT_DESKTOP;
	SetInformationJobObject(hJob, JobObjectBasicUIRestrictions, &ui, sizeof(ui));
#endif
	return hJob;
#else
	if (note_out) {
		*note_out = "unavailable (Job Objects unsupported by SDK)";
	}
	return nullptr;
#endif
}

bool VmSandboxAssignWindowsJob(void *hJob, void *hProcess, std::string *note_out)
{
#ifdef JOB_OBJECT_LIMIT_ACTIVE_PROCESS
	if (AssignProcessToJobObject(static_cast<HANDLE>(hJob), static_cast<HANDLE>(hProcess))) {
		if (note_out) {
			*note_out = "Win32 Job Object (no child processes, UI restrictions)";
		}
		return true;
	}
	if (note_out) {
		*note_out = "unavailable (AssignProcessToJobObject failed)";
	}
#else
	(void)hJob;
	(void)hProcess;
	if (note_out) {
		*note_out = "unavailable (Job Objects unsupported by SDK)";
	}
#endif
	return false;
}

bool VmSandboxBuildWin32EnvBlockIfNeeded(bool set_sandboxed, std::vector<wchar_t> &out_block)
{
	if (!set_sandboxed && std::getenv(kSandboxEnvVar) == nullptr) {
		return false;
	}
	const std::wstring prefix_w = std::wstring(kSandboxEnvVar, kSandboxEnvVar + sizeof(kSandboxEnvVar) - 1) + L"=";
	std::vector<std::wstring> entries;
	LPWCH env = GetEnvironmentStringsW();
	if (env) {
		for (const wchar_t *p = env; *p != L'\0'; ) {
			size_t len = wcslen(p);
			if (_wcsnicmp(p, prefix_w.c_str(), prefix_w.size()) != 0) {
				entries.emplace_back(p, len);
			}
			p += len + 1;
		}
		FreeEnvironmentStringsW(env);
	}
	if (set_sandboxed) {
		entries.emplace_back(prefix_w + L"1");
	}
	std::sort(entries.begin(), entries.end(), [](const std::wstring &a, const std::wstring &b) {
		return CompareWin32EnvNames(a, b) < 0;
	});
	out_block.clear();
	for (const auto &e : entries) {
		out_block.insert(out_block.end(), e.begin(), e.end());
		out_block.push_back(L'\0');
	}
	if (out_block.empty()) {
		out_block.push_back(L'\0');
	}
	out_block.push_back(L'\0');
	return true;
}

bool PlatformIsSandboxSupported()
{
#ifdef JOB_OBJECT_LIMIT_ACTIVE_PROCESS
	return true;
#else
	return false;
#endif
}

void PlatformApplySelfSandbox([[maybe_unused]] const PlatformLaunchContext &ctx,
                              [[maybe_unused]] const char *vmdir,
                              [[maybe_unused]] const char *config_path,
                              [[maybe_unused]] bool is_ppc,
                              [[maybe_unused]] bool prefs_editor_ran)
{
	if (IsProcessSandboxed() || !PrefsFindBool("sandbox")) {
		return;
	}
#ifdef JOB_OBJECT_LIMIT_ACTIVE_PROCESS
	static HANDLE s_self_job = nullptr;
	if (!s_self_job) {
		HANDLE hJob = static_cast<HANDLE>(VmSandboxCreateWindowsJob());
		if (hJob) {
			if (AssignProcessToJobObject(hJob, GetCurrentProcess())) {
				s_self_job = hJob;
				SetSelfSandboxActive();
			} else {
				CloseHandle(hJob);
			}
		}
	}
#endif
}
