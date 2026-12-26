/*
 *  imgui_file_dialog_native.cpp - Cross-platform async native file/folder dialogs (SDL1/SDL2)
 *
 *  Implements NativeFileDialog (matching imgui_file_dialog.h) without SDL3:
 *    - Windows: Win32 GetOpenFileNameW / GetSaveFileNameW / IFileOpenDialog (COM)
 *    - macOS:   Native AppleScript choose file / choose folder / choose file name via osascript
 *    - Linux:   zenity (with kdialog fallback), zero GTK link dependency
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

#include "imgui_file_dialog.h"

#include <cstdio>
#include <filesystem>
#include <thread>

#ifdef _WIN32
#  ifndef WIN32_LEAN_AND_MEAN
#    define WIN32_LEAN_AND_MEAN
#  endif
#  include <windows.h>
#  include <commdlg.h>
#  include <shobjidl.h>
#else
#  include <cerrno>
#  include <sys/wait.h>
#  include <unistd.h>
#  ifdef __APPLE__
#    include <AvailabilityMacros.h>
#  endif
#endif

namespace {

enum class DialogMode { OpenFile, OpenFolder, SaveFile };

#ifdef _WIN32

std::wstring Utf8ToWide(const std::string &s)
{
	if (s.empty()) {
		return {};
	}
	int len = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, nullptr, 0);
	if (len <= 0) {
		return {};
	}
	std::wstring out(static_cast<size_t>(len - 1), L'\0');
	MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, out.data(), len);
	return out;
}

std::string WideToUtf8(const std::wstring &w)
{
	if (w.empty()) {
		return {};
	}
	int len = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), -1, nullptr, 0, nullptr, nullptr);
	if (len <= 0) {
		return {};
	}
	std::string out(static_cast<size_t>(len - 1), '\0');
	WideCharToMultiByte(CP_UTF8, 0, w.c_str(), -1, out.data(), len, nullptr, nullptr);
	return out;
}

std::wstring BuildWinFilter(const std::vector<NativeFileFilter> &filters)
{
	std::wstring out;
	for (const auto &f : filters) {
		out += Utf8ToWide(f.name);
		out.push_back(L'\0');
		// Convert semicolon-separated extensions ("dsk;img") into "*.dsk;*.img"
		std::string pat;
		size_t start = 0;
		while (start < f.pattern.size()) {
			size_t sep = f.pattern.find(';', start);
			std::string ext = (sep == std::string::npos)
				? f.pattern.substr(start)
				: f.pattern.substr(start, sep - start);
			if (!pat.empty()) {
				pat += ';';
			}
			if (ext == "*") {
				pat += "*.*";
			} else {
				pat += "*." + ext;
			}
			if (sep == std::string::npos) {
				break;
			}
			start = sep + 1;
		}
		out += Utf8ToWide(pat.empty() ? "*.*" : pat);
		out.push_back(L'\0');
	}
	if (out.empty()) {
		out += L"All Files";
		out.push_back(L'\0');
		out += L"*.*";
		out.push_back(L'\0');
		out.push_back(L'\0');
	} else {
		out.push_back(L'\0');
	}
	return out;
}

std::string RunNativeDialogBlocking(DialogMode mode,
                                    const std::string &default_location,
                                    const std::vector<NativeFileFilter> &filters)
{
	std::error_code ec;
	std::filesystem::path init_dir;
	std::filesystem::path init_file;
	if (!default_location.empty()) {
		std::filesystem::path loc(Utf8ToWide(default_location));
		loc.make_preferred();
		if (std::filesystem::is_directory(loc, ec)) {
			init_dir = loc;
		} else {
			if (!loc.parent_path().empty()) {
				init_dir = loc.parent_path();
			}
			if (mode == DialogMode::SaveFile && loc.has_filename()) {
				init_file = loc.filename();
			}
		}
	}

	if (mode == DialogMode::OpenFolder) {
		HRESULT hr_init = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
		std::string result;
		IFileOpenDialog *dlg = nullptr;
		if (SUCCEEDED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER,
		                               IID_PPV_ARGS(&dlg)))) {
			DWORD opts = 0;
			if (SUCCEEDED(dlg->GetOptions(&opts))) {
				dlg->SetOptions(opts | FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM);
			}
			if (!init_dir.empty()) {
				IShellItem *folder = nullptr;
				std::wstring wdir = init_dir.wstring();
				if (SUCCEEDED(SHCreateItemFromParsingName(wdir.c_str(), nullptr, IID_PPV_ARGS(&folder)))) {
					dlg->SetFolder(folder);
					folder->Release();
				}
			}
			if (SUCCEEDED(dlg->Show(nullptr))) {
				IShellItem *item = nullptr;
				if (SUCCEEDED(dlg->GetResult(&item))) {
					PWSTR wpath = nullptr;
					if (SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &wpath)) && wpath) {
						result = WideToUtf8(wpath);
						CoTaskMemFree(wpath);
					}
					item->Release();
				}
			}
			dlg->Release();
		}
		if (SUCCEEDED(hr_init)) {
			CoUninitialize();
		}
		return result;
	}

	wchar_t buf[32768] = {};
	if (!init_file.empty()) {
		std::wstring wfile = init_file.wstring();
		size_t copy_len = (wfile.size() < 32767) ? wfile.size() : 32767;
		wfile.copy(buf, copy_len);
		buf[copy_len] = L'\0';
	}
	std::wstring wdir = init_dir.empty() ? std::wstring() : init_dir.wstring();
	std::wstring wfilter = BuildWinFilter(filters);

	OPENFILENAMEW ofn = {};
	ofn.lStructSize = sizeof(ofn);
	ofn.lpstrFilter = wfilter.c_str();
	ofn.lpstrFile = buf;
	ofn.nMaxFile = static_cast<DWORD>(sizeof(buf) / sizeof(buf[0]));
	ofn.lpstrInitialDir = wdir.empty() ? nullptr : wdir.c_str();
	ofn.Flags = OFN_NOCHANGEDIR | OFN_EXPLORER;

	BOOL ok = FALSE;
	if (mode == DialogMode::OpenFile) {
		ofn.Flags |= OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST;
		ok = GetOpenFileNameW(&ofn);
	} else {
		ofn.Flags |= OFN_OVERWRITEPROMPT;
		ok = GetSaveFileNameW(&ofn);
	}
	return ok ? WideToUtf8(buf) : std::string();
}

#else // POSIX (macOS / Linux / BSD)

std::string RunCommandCapture(const std::vector<std::string> &args, int *exit_code_out = nullptr)
{
	if (exit_code_out) {
		*exit_code_out = -1;
	}
	int pipefd[2];
	if (pipe(pipefd) != 0) {
		return {};
	}

	// Build argv before fork() to stay async-signal-safe in multithreaded processes
	std::vector<char *> argv;
	argv.reserve(args.size() + 1);
	for (const auto &a : args) {
		argv.push_back(const_cast<char *>(a.c_str()));
	}
	argv.push_back(nullptr);

	pid_t pid = fork();
	if (pid < 0) {
		close(pipefd[0]);
		close(pipefd[1]);
		return {};
	}
	if (pid == 0) {
		if (pipefd[0] != STDOUT_FILENO) {
			close(pipefd[0]);
		}
		if (pipefd[1] != STDOUT_FILENO) {
			dup2(pipefd[1], STDOUT_FILENO);
			close(pipefd[1]);
		}
		execvp(argv[0], argv.data());
		_exit(127);
	}

	close(pipefd[1]);
	std::string out;
	char buf[512];
	for (;;) {
		ssize_t n = read(pipefd[0], buf, sizeof(buf));
		if (n > 0) {
			out.append(buf, static_cast<size_t>(n));
		} else if (n < 0 && errno == EINTR) {
			continue;
		} else {
			break;
		}
	}
	close(pipefd[0]);

	int status = 0;
	pid_t w;
	do {
		w = waitpid(pid, &status, 0);
	} while (w < 0 && errno == EINTR);
	if (w < 0 || !WIFEXITED(status)) {
		return {};
	}
	int code = WEXITSTATUS(status);
	if (exit_code_out) {
		*exit_code_out = code;
	}
	if (code != 0) {
		return {};
	}

	while (!out.empty() && (out.back() == '\n' || out.back() == '\r')) {
		out.pop_back();
	}
	return out;
}

#ifdef __APPLE__
std::string EscapeAppleScript(const std::string &s)
{
	std::string out;
	out.reserve(s.size() + 8);
	for (char c : s) {
		if (c == '\\' || c == '"') {
			out.push_back('\\');
			out.push_back(c);
		} else if (c == '\n') {
			out += "\\n";
		} else if (c == '\r') {
			out += "\\r";
		} else {
			out.push_back(c);
		}
	}
	return out;
}

std::string RunNativeDialogBlocking(DialogMode mode,
                                    const std::string &default_location,
                                    const std::vector<NativeFileFilter> & /*filters*/)
{
	std::string loc_clause;
	if (!default_location.empty()) {
		std::error_code ec;
		std::filesystem::path loc_path(default_location);
		if (!std::filesystem::is_directory(loc_path, ec)) {
			loc_path = loc_path.parent_path();
		}
		if (!loc_path.empty() && std::filesystem::is_directory(loc_path, ec)) {
			loc_path = std::filesystem::absolute(loc_path, ec);
			if (!ec && loc_path.is_absolute()) {
				loc_clause = " default location (POSIX file \"" + EscapeAppleScript(loc_path.string()) + "\" as alias)";
			}
		}
	}

	std::string choose_expr;
	if (mode == DialogMode::OpenFolder) {
		choose_expr = "choose folder" + loc_clause;
	} else if (mode == DialogMode::SaveFile) {
		choose_expr = "choose file name" + loc_clause;
	} else {
		choose_expr = "choose file" + loc_clause;
	}

#if defined(MAC_OS_X_VERSION_MIN_REQUIRED) && MAC_OS_X_VERSION_MIN_REQUIRED < 1050
	// On Mac OS X 10.4 Tiger, running choose file/folder directly in osascript
	// fails with -1713 ("No user interaction allowed") unless routed through a GUI app.
	// Keep POSIX path coercion outside System Events so SaveFile (non-existent path) works.
	std::string script =
		"tell application \"System Events\"\n"
		"  activate\n"
		"  set chosenItem to (" + choose_expr + ")\n"
		"end tell\n"
		"POSIX path of chosenItem";
#else
	std::string script = "POSIX path of (" + choose_expr + ")";
#endif

	return RunCommandCapture({"/usr/bin/osascript", "-e", script});
}
#else // Linux / BSD
std::string RunNativeDialogBlocking(DialogMode mode,
                                    const std::string &default_location,
                                    const std::vector<NativeFileFilter> & /*filters*/)
{
	std::vector<std::string> zargs = {"zenity", "--file-selection"};
	if (mode == DialogMode::OpenFolder) {
		zargs.push_back("--directory");
	} else if (mode == DialogMode::SaveFile) {
		zargs.push_back("--save");
	}
	if (!default_location.empty()) {
		std::error_code ec;
		std::string loc = default_location;
		if (std::filesystem::is_directory(loc, ec) && loc.back() != '/') {
			loc.push_back('/');
		}
		zargs.push_back("--filename=" + loc);
	}

	int zcode = -1;
	std::string out = RunCommandCapture(zargs, &zcode);
	if (zcode != 127) {
		return out; // zenity ran (either selected or user cancelled)
	}

	// Fallback to kdialog only when zenity is not installed
	std::vector<std::string> kargs = {"kdialog"};
	if (mode == DialogMode::OpenFolder) {
		kargs.push_back("--getexistingdirectory");
	} else if (mode == DialogMode::SaveFile) {
		kargs.push_back("--getsavefilename");
	} else {
		kargs.push_back("--getopenfilename");
	}
	kargs.push_back(default_location.empty() ? "." : default_location);
	return RunCommandCapture(kargs);
}
#endif

#endif // _WIN32

} // namespace

NativeFileDialog::NativeFileDialog() : state_(std::make_shared<SharedState>()) {}

NativeFileDialog::~NativeFileDialog()
{
	std::lock_guard<std::mutex> lock(state_->mutex);
	state_->alive = false;
	state_->completed.clear();
}

struct NativeFileDialog::DialogRequest {
	static void Launch(std::shared_ptr<SharedState> state,
	                   DialogMode mode,
	                   std::string default_location,
	                   std::vector<NativeFileFilter> filters,
	                   Callback on_selected)
	{
		state->open_count.fetch_add(1);
		std::thread([state = std::move(state),
		             mode,
		             default_location = std::move(default_location),
		             filters = std::move(filters),
		             cb = std::move(on_selected)]() mutable {
			std::string chosen = RunNativeDialogBlocking(mode, default_location, filters);
			state->open_count.fetch_sub(1);
			if (!chosen.empty()) {
				std::lock_guard<std::mutex> lock(state->mutex);
				if (state->alive) {
					state->completed.push_back(PendingResult{std::move(cb), std::move(chosen)});
				}
			}
		}).detach();
	}
};

void NativeFileDialog::OpenFile(void * /*native_window*/,
                                const std::string &default_location,
                                const std::vector<NativeFileFilter> &filters,
                                Callback on_selected)
{
	DialogRequest::Launch(state_, DialogMode::OpenFile, default_location, filters, std::move(on_selected));
}

void NativeFileDialog::OpenFolder(void * /*native_window*/,
                                  const std::string &default_location,
                                  Callback on_selected)
{
	DialogRequest::Launch(state_, DialogMode::OpenFolder, default_location, {}, std::move(on_selected));
}

void NativeFileDialog::SaveFile(void * /*native_window*/,
                                const std::string &default_location,
                                const std::vector<NativeFileFilter> &filters,
                                Callback on_selected)
{
	DialogRequest::Launch(state_, DialogMode::SaveFile, default_location, filters, std::move(on_selected));
}

void NativeFileDialog::PumpCallbacks()
{
	std::vector<PendingResult> ready;
	{
		std::lock_guard<std::mutex> lock(state_->mutex);
		ready.swap(state_->completed);
	}
	for (auto &item : ready) {
		if (item.callback) {
			item.callback(item.path);
		}
	}
}
