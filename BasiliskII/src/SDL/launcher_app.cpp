/*
 *  launcher_app.cpp - Unified Cross-Platform VM Launcher for Basilisk II & SheepShaver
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

#include "launcher_app.h"

#include "imgui.h"
#include "misc/cpp/imgui_stdlib.h"

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

#include "sysdeps.h"

#include <algorithm>
#include <cctype>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <unordered_set>

namespace fs = std::filesystem;

static fs::path Utf8ToPath(const std::string &s)
{
#ifdef _WIN32
	return fs::u8path(s);
#else
	return fs::path(s);
#endif
}

static std::string PathToUtf8(const fs::path &p)
{
#ifdef _WIN32
	return p.u8string();
#else
	return p.string();
#endif
}

static std::string PathToGenericUtf8(const fs::path &p)
{
#ifdef _WIN32
	return p.generic_u8string();
#else
	return p.generic_string();
#endif
}

static float UiScale()
{
	return ImGui::GetFontSize() / 15.0f;
}

static volatile std::sig_atomic_t g_sigint_requested = 0;

static void HandleLauncherSignal(int)
{
	g_sigint_requested = 1;
}

static const ImVec4 kErrorTextCol(0.95f, 0.42f, 0.42f, 1.0f);
static const ImVec4 kSuccessTextCol(0.38f, 0.82f, 0.52f, 1.0f);
static constexpr const char *kArchLabels[] = {"68k (Basilisk II)", "PowerPC (SheepShaver)"};
static constexpr ImGuiHoveredFlags kTooltipHoverFlags =
	ImGuiHoveredFlags_DelayNormal | ImGuiHoveredFlags_NoSharedDelay;

static std::string ToLowerStr(std::string s)
{
	std::transform(s.begin(), s.end(), s.begin(),
	               [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
	return s;
}

static std::string TrimWhitespace(std::string s)
{
	auto is_ws = [](unsigned char c) { return std::isspace(c) != 0; };
	auto first = std::find_if_not(s.begin(), s.end(), is_ws);
	auto last = std::find_if_not(s.rbegin(), s.rend(), is_ws).base();
	if (first >= last) {
		return {};
	}
	return std::string(first, last);
}

static std::string TrimPathInput(std::string s)
{
	s = TrimWhitespace(std::move(s));
	if (s.size() >= 2 && ((s.front() == '"' && s.back() == '"') || (s.front() == '\'' && s.back() == '\''))) {
		s = TrimWhitespace(s.substr(1, s.size() - 2));
	}
#ifdef __APPLE__
	while (s.size() > 1 && (s.back() == '/' || s.back() == '\\')) {
		s.pop_back();
	}
	std::error_code ec;
	fs::path p = Utf8ToPath(s);
	if (!s.empty() && fs::is_directory(p, ec) && ToLowerStr(PathToUtf8(p.extension())) == ".app") {
		fs::path inner = p / "Contents" / "MacOS" / p.stem();
		if (fs::is_regular_file(inner, ec)) {
			s = PathToUtf8(inner);
		}
	}
#endif
	return s;
}

static bool ValidateBinaryPath(const std::string &raw_path, std::string *error_out = nullptr)
{
	std::string path = TrimPathInput(raw_path);
	if (path.empty()) {
		return true;
	}

	std::error_code ec;
	fs::path p = Utf8ToPath(path);
	if (!fs::exists(p, ec)) {
		if (error_out) {
			*error_out = "File not found: " + path;
		}
		return false;
	}
	if (fs::is_directory(p, ec)) {
		if (error_out) {
			*error_out = "Path is a directory, not an executable: " + path;
		}
		return false;
	}
	if (!fs::is_regular_file(p, ec)) {
		if (error_out) {
			*error_out = "Path is not a regular executable file: " + path;
		}
		return false;
	}
#ifndef _WIN32
	auto perms = fs::status(p, ec).permissions();
	if (!ec && (perms & (fs::perms::owner_exec | fs::perms::group_exec | fs::perms::others_exec)) == fs::perms::none) {
		if (error_out) {
			*error_out = "File does not have execute permission: " + path;
		}
		return false;
	}
#endif
	return true;
}

static std::string BundleDisplayName(const std::string &bundle_path)
{
	std::string p = bundle_path;
	while (p.size() > 1 && (p.back() == '/' || p.back() == '\\')) {
		p.pop_back();
	}
	fs::path fp = Utf8ToPath(p);
	if (HasVmBundleExtension(p.c_str())) {
		std::string stem = PathToUtf8(fp.stem());
		if (!stem.empty()) {
			return stem;
		}
	}
	std::string name = PathToUtf8(fp.filename());
	return name.empty() ? p : name;
}

static VmArch GetCurrentAppArch()
{
#ifdef SHEEPSHAVER
	return VmArch::PPC;
#else
	return VmArch::M68k;
#endif
}

static std::string SanitizeConfigField(std::string s)
{
	s.erase(std::remove_if(s.begin(), s.end(),
	                       [](char c) { return c == '\n' || c == '\r' || c == '\t'; }),
	        s.end());
	return s;
}

static bool PathsReferToSameFile(const std::string &a, const std::string &b)
{
	if (a.empty() || b.empty()) {
		return false;
	}
	if (a == b) {
		return true;
	}
	std::error_code ec;
	if (fs::equivalent(Utf8ToPath(a), Utf8ToPath(b), ec) && !ec) {
		return true;
	}
	return false;
}

static std::string DetectEmulatorBinary(const char *name)
{
	std::string base_dir = PlatformGetBasePath();
#ifdef _WIN32
	std::string exe = std::string(name) + ".exe";
#else
	std::string exe(name);
#endif
	std::vector<fs::path> cands;
	if (!base_dir.empty()) {
		fs::path base_p = Utf8ToPath(base_dir);
		cands.push_back(base_p / exe);
		cands.push_back(base_p / ".." / exe);
#ifdef __APPLE__
		// Inside a macOS .app bundle, SDL_GetBasePath() returns Contents/Resources/
		cands.push_back(base_p / ".." / "MacOS" / exe);
#endif
		cands.push_back(base_p / (std::string(name) + ".app") / "Contents" / "MacOS" / name);
	}
#ifdef __APPLE__
	cands.push_back(fs::path("/Applications") / (std::string(name) + ".app") / "Contents" / "MacOS" / name);
#endif
	cands.push_back(fs::path("/usr/local/bin") / name);
	cands.push_back(fs::path("/usr/bin") / name);

	std::error_code ec;
	for (const auto &p : cands) {
		if (fs::is_regular_file(p, ec)) {
			fs::path canon = fs::weakly_canonical(p, ec);
			return (!ec && !canon.empty()) ? PathToUtf8(canon) : PathToUtf8(p);
		}
	}
	return {};
}

template <typename NameAtFn>
static std::string MakeUniqueRunnerName(const std::string &base, size_t count, NameAtFn &&name_at)
{
	auto taken = [&](const std::string &cand) {
		for (size_t i = 0; i < count; ++i) {
			if (name_at(i) == cand) {
				return true;
			}
		}
		return false;
	};
	std::string unique_name = base;
	for (int n = 2; taken(unique_name) && n < 100; ++n) {
		unique_name = base + " (" + std::to_string(n) + ")";
	}
	return unique_name;
}

static bool BeginCenteredModal(const char *title, bool &open_flag, float width)
{
	if (open_flag) {
		ImGui::OpenPopup(title);
		open_flag = false;
	}
	ImVec2 center = ImGui::GetMainViewport()->GetCenter();
	ImGui::SetNextWindowPos(center, ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
	ImGui::SetNextWindowSize(ImVec2(width * UiScale(), 0.0f), ImGuiCond_Appearing);
	return ImGui::BeginPopupModal(title, nullptr, ImGuiWindowFlags_AlwaysAutoResize);
}

static void DrawErrorText(const std::string &err)
{
	if (err.empty()) {
		return;
	}
	ImGui::Spacing();
	ImGui::PushStyleColor(ImGuiCol_Text, kErrorTextCol);
	ImGui::TextWrapped("%s", err.c_str());
	ImGui::PopStyleColor();
}

static bool DrawStyledButton(const char *label, ImVec2 size,
                             ImVec4 bg, ImVec4 hovered, ImVec4 active)
{
	ImGui::PushStyleColor(ImGuiCol_Button, bg);
	ImGui::PushStyleColor(ImGuiCol_ButtonHovered, hovered);
	ImGui::PushStyleColor(ImGuiCol_ButtonActive, active);
	ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.0f, 1.0f, 1.0f, 1.0f));
	bool clicked = ImGui::Button(label, size);
	ImGui::PopStyleColor(4);
	return clicked;
}

static bool DrawPrimaryButton(const char *label, ImVec2 size)
{
	return DrawStyledButton(label, size,
	                        ImVec4(0.18f, 0.49f, 0.88f, 1.0f),
	                        ImVec4(0.24f, 0.56f, 0.96f, 1.0f),
	                        ImVec4(0.14f, 0.41f, 0.78f, 1.0f));
}

static bool DrawDangerButton(const char *label, ImVec2 size)
{
	return DrawStyledButton(label, size,
	                        ImVec4(0.78f, 0.22f, 0.22f, 1.0f),
	                        ImVec4(0.88f, 0.28f, 0.28f, 1.0f),
	                        ImVec4(0.65f, 0.16f, 0.16f, 1.0f));
}

static bool IsValidBundleName(const std::string &trimmed)
{
	return !trimmed.empty() && trimmed != "." && trimmed != ".." &&
	       trimmed.find('/') == std::string::npos &&
	       trimmed.find('\\') == std::string::npos;
}

static void BeginTransparentChild(const char *id, ImVec2 size)
{
	ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));
	ImGui::BeginChild(id, size, ImGuiChildFlags_None,
	                  ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
	ImGui::PopStyleColor();
}

LauncherApp::LauncherApp() = default;
LauncherApp::~LauncherApp() = default;

std::string LauncherApp::GetConfigPath() const
{
	std::string pref_dir = PlatformGetPrefPath("macemu", "Launcher");
	if (!pref_dir.empty()) {
		return PathToUtf8(Utf8ToPath(pref_dir) / "launcher.cfg");
	}
	return "macemu_launcher.cfg";
}

std::string &LauncherApp::DefaultRunnerNameRef(VmArch arch)
{
	return (arch == VmArch::M68k) ? default_runner_68k_ : default_runner_ppc_;
}

const std::string &LauncherApp::DefaultRunnerName(VmArch arch) const
{
	return (arch == VmArch::M68k) ? default_runner_68k_ : default_runner_ppc_;
}

const RunnerConfig *LauncherApp::FindRunner(const std::string &name, VmArch arch) const
{
	if (name.empty()) {
		return nullptr;
	}
	for (const auto &r : runners_) {
		if (r.arch == arch && r.name == name) {
			return &r;
		}
	}
	return nullptr;
}

const RunnerConfig *LauncherApp::ResolveDefaultRunner(VmArch arch) const
{
	const std::string &def_name = DefaultRunnerName(arch);
	if (const RunnerConfig *r = FindRunner(def_name, arch)) {
		return r;
	}
	for (const auto &r : runners_) {
		if (r.arch == arch) {
			return &r;
		}
	}
	return nullptr;
}

const RunnerConfig *LauncherApp::ResolveVmRunner(const VmEntry &vm) const
{
	if (!vm.runner_name.empty()) {
		if (const RunnerConfig *r = FindRunner(vm.runner_name, vm.arch)) {
			return r;
		}
	}
	return ResolveDefaultRunner(vm.arch);
}

void LauncherApp::EnsureDefaultRunners()
{
	for (VmArch arch : {VmArch::M68k, VmArch::PPC}) {
		std::string &def_name = DefaultRunnerNameRef(arch);
		if (!FindRunner(def_name, arch)) {
			def_name.clear();
			for (const auto &r : runners_) {
				if (r.arch == arch) {
					def_name = r.name;
					break;
				}
			}
		}
	}
}

bool LauncherApp::AddRunnerIfPathMissing(const std::string &base_name, VmArch arch, const std::string &raw_path)
{
	std::string path = TrimPathInput(raw_path);
	if (path.empty()) {
		return false;
	}
	for (const auto &existing : runners_) {
		if (existing.arch == arch && PathsReferToSameFile(existing.path, path)) {
			return false;
		}
	}

	RunnerConfig rc;
	rc.name = MakeUniqueRunnerName(base_name, runners_.size(),
	                               [this](size_t i) -> const std::string & { return runners_[i].name; });
	rc.arch = arch;
	rc.path = path;
	runners_.push_back(std::move(rc));
	return true;
}

void LauncherApp::AutoDetectRunners()
{
	VmArch self_arch = GetCurrentAppArch();
	if (!self_exe_path_.empty()) {
		const char *self_label = (self_arch == VmArch::M68k)
			? "Basilisk II (This App)"
			: "SheepShaver (This App)";
		AddRunnerIfPathMissing(self_label, self_arch, self_exe_path_);
	}

	if (!ResolveDefaultRunner(VmArch::M68k)) {
		std::string detected_b2 = DetectEmulatorBinary("BasiliskII");
		if (!detected_b2.empty()) {
			AddRunnerIfPathMissing("Basilisk II", VmArch::M68k, detected_b2);
		}
	}
	if (!ResolveDefaultRunner(VmArch::PPC)) {
		std::string detected_ss = DetectEmulatorBinary("SheepShaver");
		if (!detected_ss.empty()) {
			AddRunnerIfPathMissing("SheepShaver", VmArch::PPC, detected_ss);
		}
	}
	EnsureDefaultRunners();
}

void LauncherApp::LoadConfig()
{
	std::ifstream f(Utf8ToPath(GetConfigPath()));
	if (!f) {
		return;
	}

	std::vector<std::pair<std::string, std::string>> pending_vm_runners;
	std::string line;
	while (std::getline(f, line)) {
		while (!line.empty() && (line.back() == '\r' || line.back() == '\n')) {
			line.pop_back();
		}
		if (line.empty() || line[0] == '#') {
			continue;
		}

		size_t sp = line.find(' ');
		if (sp == std::string::npos) {
			continue;
		}
		std::string key = line.substr(0, sp);
		std::string val = line.substr(sp + 1);

		if (key == "runner") {
			size_t t1 = val.find('\t');
			size_t t2 = (t1 != std::string::npos) ? val.find('\t', t1 + 1) : std::string::npos;
			if (t1 != std::string::npos && t2 != std::string::npos) {
				std::string arch_str = val.substr(0, t1);
				std::string name = TrimWhitespace(val.substr(t1 + 1, t2 - t1 - 1));
				std::string path = TrimPathInput(val.substr(t2 + 1));
				if (!name.empty() && !path.empty()) {
					VmArch arch = (ToLowerStr(arch_str) == "68k" || ToLowerStr(arch_str) == "m68k")
						? VmArch::M68k : VmArch::PPC;
					RunnerConfig rc;
					rc.name = MakeUniqueRunnerName(name, runners_.size(),
					                               [this](size_t i) -> const std::string & { return runners_[i].name; });
					rc.arch = arch;
					rc.path = path;
					runners_.push_back(std::move(rc));
				}
			}
		} else if (key == "default_runner_68k") {
			default_runner_68k_ = TrimWhitespace(val);
		} else if (key == "default_runner_ppc") {
			default_runner_ppc_ = TrimWhitespace(val);
		} else if (key == "basilisk_bin") {
			// Legacy single-path config migration
			AddRunnerIfPathMissing("Basilisk II", VmArch::M68k, val);
		} else if (key == "sheepshaver_bin") {
			// Legacy single-path config migration
			AddRunnerIfPathMissing("SheepShaver", VmArch::PPC, val);
		} else if (key == "theme") {
			backend_.ApplyTheme(val == "light" ? ImGuiTheme::Light : ImGuiTheme::Dark);
		} else if (key == "vm" && !val.empty()) {
			AddVmBundle(val, false);
		} else if (key == "vm_runner") {
			size_t tab = val.find('\t');
			if (tab != std::string::npos) {
				pending_vm_runners.emplace_back(val.substr(0, tab), TrimWhitespace(val.substr(tab + 1)));
			}
		}
	}

	EnsureDefaultRunners();

	for (const auto &entry : pending_vm_runners) {
		std::string norm = CanonicalizeVmDir(entry.first.c_str());
		for (auto &vm : vms_) {
			if (vm.bundle_path == norm) {
				vm.runner_name = entry.second;
				break;
			}
		}
	}
}

void LauncherApp::SaveConfig() const
{
	std::string cfg_path = GetConfigPath();
	std::error_code ec;
	fs::path p = Utf8ToPath(cfg_path);
	if (p.has_parent_path()) {
		fs::create_directories(p.parent_path(), ec);
	}

	fs::path tmp_path = p;
	tmp_path += ".tmp";
	{
		std::ofstream f(tmp_path, std::ios::trunc);
		if (!f) {
			return;
		}

		f << "theme " << (backend_.GetTheme() == ImGuiTheme::Light ? "light" : "dark") << "\n";
		for (const auto &r : runners_) {
			f << "runner " << (r.arch == VmArch::M68k ? "68k" : "ppc")
			  << "\t" << SanitizeConfigField(r.name)
			  << "\t" << SanitizeConfigField(r.path) << "\n";
		}
		if (!default_runner_68k_.empty()) {
			f << "default_runner_68k " << SanitizeConfigField(default_runner_68k_) << "\n";
		}
		if (!default_runner_ppc_.empty()) {
			f << "default_runner_ppc " << SanitizeConfigField(default_runner_ppc_) << "\n";
		}
		for (const auto &vm : vms_) {
			f << "vm " << SanitizeConfigField(vm.bundle_path) << "\n";
			if (!vm.runner_name.empty()) {
				f << "vm_runner " << SanitizeConfigField(vm.bundle_path)
				  << "\t" << SanitizeConfigField(vm.runner_name) << "\n";
			}
		}
		f.flush();
		if (!f) {
			return;
		}
	}
	fs::rename(tmp_path, p, ec);
	if (ec) {
		// Fallback on platforms where rename over existing file may fail
		fs::copy_file(tmp_path, p, fs::copy_options::overwrite_existing, ec);
		fs::remove(tmp_path, ec);
	}
}

void LauncherApp::RefreshVmMetadata(VmEntry &vm)
{
	vm.display_name = BundleDisplayName(vm.bundle_path);
	std::error_code ec;
	fs::path bundle_p = Utf8ToPath(vm.bundle_path);
	vm.missing = !fs::is_directory(bundle_p, ec);
	if (!vm.prefs) {
		vm.prefs = std::make_shared<PrefsDocument>();
	}
	if (!vm.loaded && !vm.missing) {
		fs::path prefs_file = bundle_p / "prefs";
		if (!vm.prefs->LoadFromFile(PathToUtf8(prefs_file))) {
			VmArch guessed = DetectVmArch(vm.bundle_path, "", "");
			vm.prefs->PopulateDefaults(guessed == VmArch::Unknown ? VmArch::PPC : guessed);
		}
		vm.loaded = true;
	}
	VmArch detected = DetectVmArch(vm.bundle_path,
	                               vm.prefs->GetString("arch"),
	                               vm.prefs->GetString("rom"));
	vm.arch = (detected != VmArch::Unknown) ? detected : VmArch::PPC;
}

void LauncherApp::AddVmBundle(const std::string &path, bool select_after)
{
	if (path.empty()) {
		return;
	}

	std::string norm = CanonicalizeVmDir(path.c_str());
	if (norm.empty()) {
		return;
	}

	for (int i = 0; i < static_cast<int>(vms_.size()); ++i) {
		if (vms_[i].bundle_path == norm) {
			if (select_after) {
				SelectVm(i);
			}
			return;
		}
	}

	VmEntry entry;
	entry.bundle_path = norm;
	RefreshVmMetadata(entry);
	vms_.push_back(std::move(entry));
	if (select_after) {
		SelectVm(static_cast<int>(vms_.size()) - 1);
	}
}

static bool IsLegacyPrefsFilename(const std::string &name, VmArch *hint_arch = nullptr)
{
	std::string lc = ToLowerStr(name);
	if (lc == "basiliskii_prefs" || lc == ".basilisk_ii_prefs" || lc == "basilisk_ii_prefs") {
		if (hint_arch) {
			*hint_arch = VmArch::M68k;
		}
		return true;
	}
	if (lc == "sheepshaver_prefs" || lc == ".sheepshaver_prefs") {
		if (hint_arch) {
			*hint_arch = VmArch::PPC;
		}
		return true;
	}
	return false;
}

static bool IsDiskImageExt(const std::string &ext_lc)
{
	return ext_lc == ".dsk" || ext_lc == ".img" || ext_lc == ".hfv" ||
	       ext_lc == ".hda" || ext_lc == ".hdv" || ext_lc == ".raw" || ext_lc == ".dmg";
}

static bool IsCdromImageExt(const std::string &ext_lc)
{
	return ext_lc == ".iso" || ext_lc == ".toast" || ext_lc == ".cdr" || ext_lc == ".cue";
}

static bool IsRomCandidateFile(const fs::path &p)
{
	std::string name_lc = ToLowerStr(PathToUtf8(p.filename()));
	std::string ext_lc = ToLowerStr(PathToUtf8(p.extension()));
	if (ext_lc == ".rom") {
		return true;
	}
	if (name_lc == "rom" || name_lc == "mac os rom" || name_lc == "macos rom" || name_lc == "newworld86.rom") {
		return true;
	}
	return false;
}

static std::string NormalizeImportedPath(const fs::path &src_dir, const std::string &raw, bool allow_ro_star)
{
	if (raw.empty()) {
		return raw;
	}
	std::string prefix;
	std::string val = raw;
	if (allow_ro_star && !val.empty() && val[0] == '*') {
		prefix = "*";
		val.erase(0, 1);
	}
	while (!val.empty() && (val.back() == '\r' || val.back() == '\n' || val.back() == ' ' || val.back() == '\t')) {
		val.pop_back();
	}
	if (val.empty()) {
		return raw;
	}

	// Normalize Windows backslashes to forward slashes
	for (char &c : val) {
		if (c == '\\') {
			c = '/';
		}
	}
	if (val.size() >= 2 && val[0] == '.' && val[1] == '/') {
		val.erase(0, 2);
	}

	std::error_code ec;
	fs::path p = Utf8ToPath(val);
	if (p.is_absolute() && fs::exists(p, ec)) {
		return prefix + val;
	}
	if (!p.is_absolute() && fs::exists(src_dir / p, ec)) {
		return prefix + val;
	}

	// Stale or Windows drive-letter path (e.g. C:/.../Quadra.rom): search src_dir and immediate subdirs by filename
	size_t slash = val.find_last_of('/');
	std::string base = (slash != std::string::npos) ? val.substr(slash + 1) : val;
	std::string base_lc = ToLowerStr(base);
	if (!base_lc.empty() && fs::is_directory(src_dir, ec)) {
		// Check direct child first
		for (const auto &entry : fs::directory_iterator(src_dir, ec)) {
			if (entry.is_regular_file(ec) && ToLowerStr(PathToUtf8(entry.path().filename())) == base_lc) {
				return prefix + PathToUtf8(entry.path().filename());
			}
		}
		// Check one level of subdirectories (e.g. ROM/, Disks/)
		for (const auto &entry : fs::directory_iterator(src_dir, ec)) {
			if (!entry.is_directory(ec)) {
				continue;
			}
			for (const auto &sub : fs::directory_iterator(entry.path(), ec)) {
				if (sub.is_regular_file(ec) && ToLowerStr(PathToUtf8(sub.path().filename())) == base_lc) {
					fs::path rel = fs::relative(sub.path(), src_dir, ec);
					if (!ec) {
						return prefix + PathToGenericUtf8(rel);
					}
				}
			}
		}
	}
	return prefix + val;
}

template <typename Fn>
static void TransformPrefsPaths(PrefsDocument &doc, Fn &&fn)
{
	for (const char *key : {"rom", "keycodefile"}) {
		std::string cur = doc.GetString(key);
		if (!cur.empty()) {
			std::string updated = fn(cur, false);
			if (updated != cur) {
				doc.SetString(key, updated);
			}
		}
	}
	for (const char *key : {"disk", "cdrom"}) {
		auto items = doc.GetStrings(key);
		bool changed = false;
		const bool allow_ro = (std::strcmp(key, "disk") == 0);
		for (auto &item : items) {
			std::string updated = fn(item, allow_ro);
			if (updated != item) {
				item = std::move(updated);
				changed = true;
			}
		}
		if (changed) {
			doc.SetStrings(key, items);
		}
	}
}

static void NormalizeImportedPrefsPaths(PrefsDocument &doc, const fs::path &src_dir)
{
	TransformPrefsPaths(doc, [&](const std::string &raw, bool allow_ro_star) {
		return NormalizeImportedPath(src_dir, raw, allow_ro_star);
	});
}

static void ResolveRelativePrefsPathsToAbsolute(PrefsDocument &doc, const fs::path &src_dir)
{
	TransformPrefsPaths(doc, [&](const std::string &raw, bool allow_ro_star) -> std::string {
		if (raw.empty()) {
			return raw;
		}
		std::string prefix;
		std::string val = raw;
		if (allow_ro_star && val[0] == '*') {
			prefix = "*";
			val.erase(0, 1);
		}
		fs::path vp = Utf8ToPath(val);
		if (val.empty() || vp.is_absolute()) {
			return raw;
		}
		std::error_code ec;
		fs::path abs = fs::weakly_canonical(src_dir / vp, ec);
		if (ec || abs.empty()) {
			abs = (src_dir / vp).lexically_normal();
		}
		return prefix + PathToUtf8(abs);
	});
}

void LauncherApp::ImportVmBundle(const std::string &path)
{
	std::error_code ec;
	fs::path p = Utf8ToPath(path);
	fs::path abs_p = fs::absolute(p, ec);
	if (!ec && !abs_p.empty()) {
		p = abs_p;
	}
	std::string p_utf8 = PathToUtf8(p);

	// 1. Direct VM bundle (.b2vm / .sheepvm / folder with "prefs")
	if (IsVmBundleDir(p_utf8.c_str())) {
		AddVmBundle(p_utf8, true);
		SaveConfig();
		SetStatus("Imported VM: " + BundleDisplayName(p_utf8));
		return;
	}

	// 2. User picked/dropped a prefs file directly (prefs, BasiliskII_prefs, .basilisk_ii_prefs, etc.)
	if (fs::is_regular_file(p, ec)) {
		std::string fname = PathToUtf8(p.filename());
		VmArch hint_arch = VmArch::Unknown;
		if (fname == "prefs") {
			std::string dir = PathToUtf8(p.parent_path());
			if (IsVmBundleDir(dir.c_str())) {
				AddVmBundle(dir, true);
				SaveConfig();
				SetStatus("Imported VM: " + BundleDisplayName(dir));
				return;
			}
		} else if (IsLegacyPrefsFilename(fname, &hint_arch)) {
			fs::path src_dir = p.parent_path();
			std::string src_dir_utf8 = PathToUtf8(src_dir);
			PrefsDocument doc;
			if (!doc.LoadFromFile(p_utf8)) {
				SetStatus("Could not read prefs file: " + path, true);
				return;
			}
			NormalizeImportedPrefsPaths(doc, src_dir);
			VmArch arch = DetectVmArch(src_dir_utf8, doc.GetString("arch"), doc.GetString("rom"));
			if (arch == VmArch::Unknown) {
				arch = (hint_arch != VmArch::Unknown) ? hint_arch : VmArch::M68k;
			}
			doc.SetString("arch", VmArchToPrefString(arch));

			// Avoid writing a loose 'prefs' file directly into $HOME / %USERPROFILE%
			// or overwriting an existing 'prefs' file; create a clean VM bundle instead.
			std::string home_str = PlatformGetHomeDir();
			fs::path home_path = !home_str.empty() ? fs::weakly_canonical(Utf8ToPath(home_str), ec) : fs::path();
			fs::path canon_src = fs::weakly_canonical(src_dir, ec);
			const bool is_home_dir = (!home_path.empty() && canon_src == home_path);
			const bool has_existing_prefs = fs::exists(src_dir / "prefs", ec);
			if (is_home_dir || has_existing_prefs) {
				ResolveRelativePrefsPathsToAbsolute(doc, src_dir);
				std::string base_name = (arch == VmArch::M68k) ? "BasiliskII_Imported" : "SheepShaver_Imported";
				std::string ext = (arch == VmArch::M68k) ? ".b2vm" : ".sheepvm";
				fs::path parent = new_vm_parent_dir_.empty() ? src_dir : Utf8ToPath(new_vm_parent_dir_);
				fs::path bundle = parent / Utf8ToPath(base_name + ext);
				for (int n = 2; fs::exists(bundle, ec) && n < 100; ++n) {
					bundle = parent / Utf8ToPath(base_name + "_" + std::to_string(n) + ext);
				}
				std::string bundle_utf8 = PathToUtf8(bundle);
				if (!fs::create_directories(bundle, ec)) {
					SetStatus("Failed to create bundle directory: " + bundle_utf8, true);
					return;
				}
				if (!doc.SaveToFile(PathToUtf8(bundle / "prefs"))) {
					fs::remove_all(bundle, ec);
					SetStatus("Failed to save prefs into " + bundle_utf8, true);
					return;
				}
				AddVmBundle(bundle_utf8, true);
				SaveConfig();
				SetStatus("Imported " + fname + " into " + PathToUtf8(bundle.filename()) + ".");
				return;
			}

			if (!doc.SaveToFile(PathToUtf8(src_dir / "prefs"))) {
				SetStatus("Failed to write prefs file in " + src_dir_utf8, true);
				return;
			}
			AddVmBundle(src_dir_utf8, true);
			SaveConfig();
			SetStatus("Imported " + std::string(VmArchDisplayName(arch)) + " setup: " + BundleDisplayName(src_dir_utf8));
			return;
		}
		SetStatus("Not a valid VM bundle or prefs file: " + path, true);
		return;
	}

	// 3. Plain folder: check for a legacy prefs file inside it first
	if (!fs::is_directory(p, ec)) {
		SetStatus("Not a valid VM bundle: " + path, true);
		return;
	}

	for (const auto &entry : fs::directory_iterator(p, ec)) {
		if (!entry.is_regular_file(ec)) {
			continue;
		}
		VmArch hint_arch = VmArch::Unknown;
		if (IsLegacyPrefsFilename(PathToUtf8(entry.path().filename()), &hint_arch)) {
			ImportVmBundle(PathToUtf8(entry.path()));
			return;
		}
	}

	// 4. Plain folder with no prefs file: auto-discover ROM, disks, CD-ROMs, and keycodes
	std::vector<fs::path> files;
	for (const auto &entry : fs::directory_iterator(p, ec)) {
		if (entry.is_regular_file(ec)) {
			files.push_back(entry.path());
		}
	}
	std::sort(files.begin(), files.end());

	std::string found_rom;
	VmArch rom_arch = VmArch::Unknown;
	std::vector<std::string> found_disks;
	std::vector<std::string> found_cdroms;
	std::string found_keycodes;

	for (const auto &fp : files) {
		std::string fname = PathToUtf8(fp.filename());
		std::string name_lc = ToLowerStr(fname);
		std::string ext_lc = ToLowerStr(PathToUtf8(fp.extension()));

		if (found_rom.empty() && IsRomCandidateFile(fp)) {
			RomInspection info = InspectRomFile(PathToUtf8(fp));
			if (info.readable) {
				found_rom = fname;
				rom_arch = info.detected_arch;
				continue;
			}
		}
		if (IsDiskImageExt(ext_lc)) {
			found_disks.push_back(fname);
		} else if (IsCdromImageExt(ext_lc)) {
			found_cdroms.push_back(fname);
		} else if (found_keycodes.empty() && (name_lc == "keycodes" || name_lc == "basiliskii_keycodes")) {
			found_keycodes = fname;
		}
	}

	if (found_rom.empty() && found_disks.empty() && found_cdroms.empty()) {
		SetStatus("No VM prefs, ROM, or disk images found in: " + path, true);
		return;
	}

	VmArch arch = rom_arch;
	if (arch == VmArch::Unknown) {
		std::string dir_lc = ToLowerStr(PathToUtf8(p.filename()));
		if (dir_lc.find("sheep") != std::string::npos || dir_lc.find("ppc") != std::string::npos ||
		    dir_lc.find("os9") != std::string::npos || dir_lc.find("os 9") != std::string::npos) {
			arch = VmArch::PPC;
		} else {
			arch = VmArch::M68k;
		}
	}

	PrefsDocument doc;
	doc.PopulateDefaults(arch);
	if (!found_rom.empty()) {
		doc.SetString("rom", found_rom);
	}
	if (!found_disks.empty()) {
		doc.SetStrings("disk", found_disks);
	}
	if (!found_cdroms.empty()) {
		doc.SetStrings("cdrom", found_cdroms);
	}
	if (!found_keycodes.empty()) {
		doc.SetBool("keycodes", true);
		doc.SetString("keycodefile", found_keycodes);
	}

	if (!doc.SaveToFile(PathToUtf8(p / "prefs"))) {
		SetStatus("Failed to create prefs in: " + path, true);
		return;
	}

	AddVmBundle(p_utf8, true);
	SaveConfig();
	SetStatus("Auto-imported " + std::string(VmArchDisplayName(arch)) + " folder '" +
	          BundleDisplayName(p_utf8) + "' (" +
	          (found_rom.empty() ? "no ROM" : "1 ROM") + ", " +
	          std::to_string(found_disks.size()) + " disk(s)).");
}

void LauncherApp::SelectVm(int index)
{
	if (index < 0 || index >= static_cast<int>(vms_.size())) {
		selected_idx_ = -1;
		return;
	}
	if (selected_idx_ != index) {
		selected_idx_ = index;
		prefs_panel_.ResetTransientState();
		RefreshVmMetadata(vms_[selected_idx_]);
	}
}

bool LauncherApp::SaveVmPrefs(VmEntry &vm)
{
	std::error_code ec;
	fs::path bundle_p = Utf8ToPath(vm.bundle_path);
	if (!fs::is_directory(bundle_p, ec)) {
		vm.missing = true;
		SetStatus("Cannot save: VM bundle folder is missing (" + vm.bundle_path + ").", true);
		return false;
	}
	vm.missing = false;
	vm.prefs->SetString("arch", VmArchToPrefString(vm.arch));
	fs::path prefs_file = bundle_p / "prefs";
	if (!vm.prefs->SaveToFile(PathToUtf8(prefs_file))) {
		SetStatus("Failed to save prefs to " + PathToUtf8(prefs_file), true);
		return false;
	}
	vm.prefs->ClearDirty();
	SetStatus("Saved " + vm.display_name + " settings.");
	return true;
}

static constexpr size_t kMaxVmLogBytes = 65536;

static void AppendVmLog(std::string &log, const std::string &chunk)
{
	if (chunk.empty()) {
		return;
	}
	log += chunk;
	if (log.size() > kMaxVmLogBytes) {
		size_t cut = log.size() - kMaxVmLogBytes;
		size_t nl = log.find('\n', cut);
		if (nl != std::string::npos && nl + 1 < log.size()) {
			cut = nl + 1;
		}
		log.erase(0, cut);
	}
}

static std::string ExtractLastErrorLine(const std::string &log)
{
	std::string best;
	size_t pos = 0;
	while (pos < log.size()) {
		size_t nl = log.find('\n', pos);
		if (nl == std::string::npos) {
			nl = log.size();
		}
		std::string line = log.substr(pos, nl - pos);
		while (!line.empty() && (line.back() == '\r' || line.back() == ' ' || line.back() == '\t')) {
			line.pop_back();
		}
		if (!line.empty() && line[0] != '$' && line[0] != '#') {
			if (line.find("ERROR:") != std::string::npos ||
			    line.find("FATAL:") != std::string::npos ||
			    line.find("Unsupported ") != std::string::npos ||
			    line.find("Cannot ") != std::string::npos ||
			    line.find("Failed to ") != std::string::npos ||
			    line.find("dyld") != std::string::npos ||
			    line.find("SIGSEGV") != std::string::npos) {
				best = line;
			}
		}
		pos = nl + 1;
	}
	return best;
}

// Format a process argv list as a shell-quoted "$ ..." line for the launcher's VM output log.
static std::string FormatCommandLineForLog(const std::vector<std::string> &args)
{
	std::string out = "$";
	for (const auto &a : args) {
		const bool needs_quote = a.empty() || (a.find_first_of(" \t\"()") != std::string::npos);
		if (!needs_quote) {
			out += " " + a;
			continue;
		}
		out += " \"";
		for (char c : a) {
			if (c == '"' || c == '\\') {
				out.push_back('\\');
			}
			out.push_back(c);
		}
		out.push_back('"');
	}
	return out;
}

static VmSandboxConfig BuildVmSandboxConfig(const VmEntry &vm)
{
	VmSandboxConfig cfg;
	cfg.enabled = vm.prefs ? vm.prefs->GetBool("sandbox", true) : true;
#ifdef ENABLE_SANDBOX
	if (cfg.enabled && vm.prefs) {
		SandboxPrefsReader reader;
		reader.get_string = [&](const char *key) { return vm.prefs->GetString(key); };
		reader.get_strings = [&](const char *key) { return vm.prefs->GetStrings(key); };
		reader.get_bool = [&](const char *key, bool def) { return vm.prefs->GetBool(key, def); };
		PopulateVmSandboxConfigFromPrefs(cfg, reader, vm.bundle_path, vm.arch == VmArch::PPC, /*add_base_dir_rw=*/true);
	}
#endif
	return cfg;
}

void LauncherApp::LaunchVm(VmEntry &vm)
{
	if (vm.process.IsRunning()) {
		SetStatus(vm.display_name + " is already running.", false);
		return;
	}

	std::error_code ec;
	if (!fs::is_directory(Utf8ToPath(vm.bundle_path), ec)) {
		vm.missing = true;
		SetStatus("Cannot launch: VM bundle cannot be found on disk.", true);
		return;
	}
	vm.missing = false;

	if (vm.prefs->IsDirty() && !SaveVmPrefs(vm)) {
		return;
	}

	const RunnerConfig *runner = ResolveVmRunner(vm);
	std::string err;
	if (!runner || runner->path.empty() || !ValidateBinaryPath(runner->path, &err)) {
		SetStatus(!runner || runner->path.empty()
		          ? (std::string("No runner configured for ") + VmArchDisplayName(vm.arch) + ". Click 'Runners...' to configure.")
		          : (runner->name + ": " + err), true);
		open_runners_modal_ = true;
		return;
	}

	vm.output_log.clear();
	vm.last_exit_error = false;
	vm.stop_requested = false;
	vm.output_log = "# Runner: " + runner->name + "\n";

	VmSandboxConfig sandbox_cfg = BuildVmSandboxConfig(vm);
	std::vector<std::string> launch_args = {runner->path, "--nogui", "true"};
#ifdef __APPLE__
	if (sandbox_cfg.enabled && PlatformIsSandboxSupported()) {
		// Pass --title so older/external macOS runners also show "(Sandboxed)"
		// (Linux/Windows decorate titles dynamically via MACEMU_SANDBOXED=1 once active)
		std::string base_title = vm.prefs ? vm.prefs->GetString("title") : std::string();
		if (base_title.empty()) {
			base_title = (vm.arch == VmArch::PPC) ? "SheepShaver" : "Basilisk II";
		}
		PlatformAppendSandboxedTitleSuffix(base_title);
		launch_args.push_back("--title");
		launch_args.push_back(std::move(base_title));
	}
#endif
	launch_args.push_back(vm.bundle_path);

	std::string sandbox_note;
	if (!vm.process.Spawn(launch_args, &err, &sandbox_cfg, &sandbox_note)) {
		vm.last_exit_error = true;
		AppendVmLog(vm.output_log, "Failed to spawn process: " + err + "\n");
		SetStatus("Failed to launch " + vm.display_name + ": " + err, true);
		return;
	}
	AppendVmLog(vm.output_log, "# Sandbox: " + (sandbox_cfg.enabled ? sandbox_note : std::string("disabled")) + "\n");
	AppendVmLog(vm.output_log, FormatCommandLineForLog(launch_args) + "\n");
	SetStatus("Launched " + vm.display_name + " with " + runner->name + ".");
}

void LauncherApp::StopVm(VmEntry &vm)
{
	if (!vm.process.IsRunning()) {
		return;
	}
	vm.stop_requested = true;
	vm.process.Terminate();
	SetStatus("Sent stop signal to " + vm.display_name + ".");
}

void LauncherApp::PollRunningProcesses()
{
	for (auto &vm : vms_) {
		if (!vm.process.IsRunning()) {
			continue;
		}
		AppendVmLog(vm.output_log, vm.process.ReadOutput());
		int exit_code = 0;
		std::string final_out;
		if (vm.process.PollExited(&exit_code, &final_out)) {
			AppendVmLog(vm.output_log, final_out);
			if (!vm.output_log.empty() && vm.output_log.back() != '\n') {
				vm.output_log.push_back('\n');
			}
			AppendVmLog(vm.output_log, "[Process exited with code " + std::to_string(exit_code) + "]\n");

			bool was_stopped = vm.stop_requested;
			vm.stop_requested = false;
			if (was_stopped) {
				SetStatus(vm.display_name + " stopped.");
			} else {
				std::string err_line = ExtractLastErrorLine(vm.output_log);
				if (exit_code != 0 || !err_line.empty()) {
					vm.last_exit_error = true;
					std::string summary = !err_line.empty()
						? err_line
						: ("exited with code " + std::to_string(exit_code));
					SetStatus(vm.display_name + ": " + summary + " (click Log for details)", true);
				} else {
					SetStatus(vm.display_name + " exited.");
				}
			}
		}
	}
}

void LauncherApp::RevealInFileManager(const std::string &path)
{
	std::error_code ec;
	if (!fs::exists(Utf8ToPath(path), ec)) {
		SetStatus("Cannot reveal: path no longer exists on disk.", true);
		return;
	}
	PlatformRevealInFileManager(path);
}

bool LauncherApp::HasUnsavedChanges() const
{
	for (const auto &vm : vms_) {
		if (!vm.missing && vm.prefs && vm.prefs->IsDirty()) {
			return true;
		}
	}
	return false;
}

void LauncherApp::HandleDroppedPath(const std::string &path)
{
	std::error_code ec;
	fs::path p = Utf8ToPath(path);

	// Directories (VM bundles, downloaded setups with BasiliskII_prefs, or raw ROM+disk folders)
	if (fs::is_directory(p, ec)) {
		ImportVmBundle(path);
		return;
	}

	// Legacy or standard prefs files dropped directly
	if (fs::is_regular_file(p, ec)) {
		std::string fname = PathToUtf8(p.filename());
		if (fname == "prefs" || IsLegacyPrefsFilename(fname)) {
			ImportVmBundle(path);
			return;
		}
	}

	// If a VM is selected and not running, attach dropped disk/CD/ROM images directly
	if (selected_idx_ >= 0 && selected_idx_ < static_cast<int>(vms_.size())) {
		auto &vm = vms_[selected_idx_];
		if (!vm.missing && !vm.process.IsRunning()) {
			std::string attach_msg;
			if (AttachDroppedMediaToPrefs(*vm.prefs, vm.bundle_path, path, &attach_msg)) {
				if (!attach_msg.empty()) {
					SetStatus(vm.display_name + ": " + attach_msg);
				}
				return;
			}
		}
	}

	ImportVmBundle(path);
}

void LauncherApp::SetStatus(const std::string &msg, bool is_error)
{
	status_msg_ = msg;
	status_is_error_ = is_error;
	status_until_ = ImGui::GetTime() + 5.0;
}

int LauncherApp::Run(int argc, char **argv)
{
	ImGuiBackendConfig cfg;
	cfg.title = "MacEmu Launcher - Basilisk II & SheepShaver";
	cfg.width = 1120;
	cfg.height = 700;
	cfg.min_width = 860;
	cfg.min_height = 540;
	cfg.ini_filename = nullptr;

	if (!backend_.Init(cfg)) {
		return 1;
	}

	g_sigint_requested = 0;
	std::signal(SIGINT, HandleLauncherSignal);
	std::signal(SIGTERM, HandleLauncherSignal);

	self_exe_path_ = PlatformGetExecutablePath((argc > 0 && argv) ? argv[0] : nullptr);
	LoadConfig();
	AutoDetectRunners();

	for (int i = 1; i < argc; ++i) {
		if (!argv[i] || std::strcmp(argv[i], "--launcher") == 0) {
			continue;
		}
		if (IsVmBundleDir(argv[i])) {
			AddVmBundle(argv[i], true);
		}
	}
	if (selected_idx_ < 0 && !vms_.empty()) {
		SelectVm(0);
	}

	new_vm_parent_dir_ = PlatformGetDocumentsDir();

	while (!quit_confirmed_ && !g_sigint_requested) {
		if (!backend_.PollEvents()) {
			if (HasUnsavedChanges()) {
				open_quit_modal_ = true;
			} else {
				break;
			}
		}

		for (const auto &dropped : backend_.TakeDroppedPaths()) {
			HandleDroppedPath(dropped);
		}

		dialogs_.PumpCallbacks();
		PollRunningProcesses();

		backend_.BeginFrame();
		DrawUi();
		backend_.EndFrame();
	}

	SaveConfig();
	for (auto &vm : vms_) {
		vm.process.Close();
	}
	backend_.Shutdown();
	return 0;
}

void LauncherApp::DrawUi()
{
	const float ui_s = UiScale();
	const ImGuiViewport *vp = ImGui::GetMainViewport();
	ImGui::SetNextWindowPos(vp->WorkPos);
	ImGui::SetNextWindowSize(vp->WorkSize);
	ImGuiWindowFlags root_flags =
		ImGuiWindowFlags_NoDecoration |
		ImGuiWindowFlags_NoMove |
		ImGuiWindowFlags_NoResize |
		ImGuiWindowFlags_NoBringToFrontOnFocus;

	ImGui::Begin("##LauncherRoot", nullptr, root_flags);

	const float lib_w = 250.0f * ui_s;
	ImGui::BeginChild("##VmLibraryPane", ImVec2(lib_w, 0.0f), ImGuiChildFlags_Borders,
	                  ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
	DrawVmLibraryPane();
	ImGui::EndChild();

	ImGui::SameLine();

	BeginTransparentChild("##VmWorkspacePane", ImVec2(0.0f, 0.0f));
	DrawVmWorkspacePane();
	ImGui::EndChild();

	ImGui::End();

	// Global keyboard shortcuts when no popup/text input is active
	const ImGuiIO &io = ImGui::GetIO();
	const bool mod = io.KeySuper || io.KeyCtrl;
	if (!ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopupId)) {
		if (mod && ImGui::IsKeyPressed(ImGuiKey_N, false)) {
			new_vm_error_.clear();
			open_new_vm_modal_ = true;
		}
		if (mod && ImGui::IsKeyPressed(ImGuiKey_S, false) &&
		    selected_idx_ >= 0 && selected_idx_ < static_cast<int>(vms_.size())) {
			auto &vm = vms_[selected_idx_];
			if (!vm.missing && !vm.process.IsRunning() && vm.prefs->IsDirty()) {
				SaveVmPrefs(vm);
			}
		}
		if (!io.WantTextInput &&
		    (ImGui::IsKeyPressed(ImGuiKey_Delete, false) || ImGui::IsKeyPressed(ImGuiKey_Backspace, false)) &&
		    selected_idx_ >= 0 && selected_idx_ < static_cast<int>(vms_.size())) {
			if (!vms_[selected_idx_].process.IsRunning()) {
				remove_vm_idx_ = selected_idx_;
				open_remove_modal_ = true;
			}
		}
	}

	DrawNewVmModal();
	DrawRunnersModal();
	DrawRenameModal();
	DrawRemoveConfirmModal();
	DrawQuitConfirmModal();
	DrawLogModal();
}

void LauncherApp::DrawVmLibraryPane()
{
	const float ui_s = UiScale();
	ImGui::AlignTextToFramePadding();
	ImGui::TextUnformatted("Virtual Machines");
	const float runners_btn_w = ImGui::CalcTextSize("Runners...").x + ImGui::GetStyle().FramePadding.x * 2.0f;
	ImGui::SameLine(ImGui::GetWindowWidth() - ImGui::GetStyle().WindowPadding.x - runners_btn_w);
	if (ImGui::SmallButton("Runners...")) {
		open_runners_modal_ = true;
	}

	ImGui::Spacing();
	ImGui::SetNextItemWidth(-1.0f);
	ImGui::InputTextWithHint("##VmFilter", "Filter VMs...", &search_filter_);
	ImGui::Spacing();

	const float footer_h = ImGui::GetFrameHeightWithSpacing() + ImGui::GetStyle().ItemSpacing.y + 4.0f * ui_s;
	ImGui::BeginChild("##VmListScroll", ImVec2(0.0f, -footer_h), ImGuiChildFlags_None);

	const std::string filter_lc = ToLowerStr(search_filter_);
	int swap_a = -1, swap_b = -1;

	ImDrawList *dl = ImGui::GetWindowDrawList();
	const float line_h = ImGui::GetTextLineHeight();
	const float row_h = std::max(44.0f * ui_s, line_h * 2.0f + 14.0f * ui_s);

	for (int i = 0; i < static_cast<int>(vms_.size()); ++i) {
		auto &vm = vms_[i];
		if (!filter_lc.empty() && ToLowerStr(vm.display_name).find(filter_lc) == std::string::npos) {
			continue;
		}

		ImGui::PushID(i);
		const bool selected = (selected_idx_ == i);
		const bool is_running = vm.process.IsRunning();
		ImVec2 pos = ImGui::GetCursorScreenPos();
		float avail_w = ImGui::GetContentRegionAvail().x;

		if (selected) {
			ImGui::PushStyleColor(ImGuiCol_Header, ImGui::GetStyleColorVec4(ImGuiCol_TabSelected));
			ImGui::PushStyleColor(ImGuiCol_HeaderHovered, ImGui::GetStyleColorVec4(ImGuiCol_TabSelected));
		}

		if (ImGui::Selectable("##vm_row", selected, 0, ImVec2(avail_w, row_h))) {
			SelectVm(i);
		}

		if (selected) {
			ImGui::PopStyleColor(2);
		}

		if (ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(0) && !vm.missing) {
			LaunchVm(vm);
		}

		if (ImGui::BeginPopupContextItem("##vm_ctx")) {
			if (!is_running) {
				if (ImGui::MenuItem("Launch Virtual Machine", nullptr, false, !vm.missing)) {
					LaunchVm(vm);
				}
			} else {
				if (ImGui::MenuItem("Stop Virtual Machine")) {
					StopVm(vm);
				}
			}
			ImGui::Separator();
			if (ImGui::MenuItem("Rename...", nullptr, false, !is_running && !vm.missing)) {
				rename_vm_idx_ = i;
				rename_input_ = vm.display_name;
				rename_error_.clear();
				open_rename_modal_ = true;
			}
			if (ImGui::MenuItem("View Output Log...")) {
				log_vm_idx_ = i;
				open_log_modal_ = true;
			}
			if (ImGui::MenuItem("Reveal in File Manager", nullptr, false, !vm.missing)) {
				RevealInFileManager(vm.bundle_path);
			}
			if (ImGui::MenuItem("Copy Bundle Path")) {
				ImGui::SetClipboardText(vm.bundle_path.c_str());
				SetStatus("Copied bundle path to clipboard.");
			}
			ImGui::Separator();
			if (ImGui::MenuItem("Move Up", nullptr, false, i > 0)) {
				swap_a = i;
				swap_b = i - 1;
			}
			if (ImGui::MenuItem("Move Down", nullptr, false, i + 1 < static_cast<int>(vms_.size()))) {
				swap_a = i;
				swap_b = i + 1;
			}
			ImGui::Separator();
			if (ImGui::MenuItem("Remove from List...", nullptr, false, !is_running)) {
				remove_vm_idx_ = i;
				open_remove_modal_ = true;
			}
			ImGui::EndPopup();
		}

		if (ImGui::IsItemHovered(kTooltipHoverFlags)) {
			ImGui::SetTooltip("%s", vm.bundle_path.c_str());
		}

		const bool is_68k = (vm.arch == VmArch::M68k);
		ImU32 text_col = selected ? IM_COL32(255, 255, 255, 255) : ImGui::GetColorU32(ImGuiCol_Text);
		ImU32 sub_col  = selected ? IM_COL32(225, 236, 255, 220) : ImGui::GetColorU32(ImGuiCol_TextDisabled);

		const float pad_x = 10.0f * ui_s;
		const float top_y = pos.y + 5.0f * ui_s;
		const float sub_y = top_y + line_h + 3.0f * ui_s;

		std::string title = vm.display_name + (vm.prefs->IsDirty() ? " *" : "");
		dl->AddText(ImVec2(pos.x + pad_x, top_y), text_col, title.c_str());

		const char *arch_tag = is_68k ? "68K" : "PPC";
		ImVec2 tag_sz = ImGui::CalcTextSize(arch_tag);
		const float pill_w = tag_sz.x + 12.0f * ui_s;
		const float pill_h = tag_sz.y + 2.0f * ui_s;
		ImVec2 pill_min(pos.x + pad_x, sub_y);
		ImVec2 pill_max(pill_min.x + pill_w, pill_min.y + pill_h);
		ImU32 pill_bg = selected
			? IM_COL32(255, 255, 255, 48)
			: (is_68k ? IM_COL32(48, 118, 200, 220) : IM_COL32(132, 74, 184, 220));
		dl->AddRectFilled(pill_min, pill_max, pill_bg, 3.5f * ui_s);
		if (selected) {
			dl->AddRect(pill_min, pill_max, IM_COL32(255, 255, 255, 90), 3.5f * ui_s);
		}
		dl->AddText(ImVec2(pill_min.x + 6.0f * ui_s, pill_min.y + 1.0f * ui_s), IM_COL32(255, 255, 255, 250), arch_tag);

		const float sub_x = pill_max.x + 8.0f * ui_s;
		if (vm.missing) {
			ImU32 miss_col = selected ? IM_COL32(255, 190, 190, 255) : IM_COL32(242, 108, 108, 255);
			dl->AddText(ImVec2(sub_x, pill_min.y + 1.0f * ui_s), miss_col, "Missing");
		} else if (is_running) {
			ImU32 run_col = selected ? IM_COL32(140, 255, 175, 255) : IM_COL32(72, 210, 115, 255);
			dl->AddCircleFilled(ImVec2(sub_x + 4.0f * ui_s, pill_min.y + pill_h * 0.5f), 3.5f * ui_s, run_col);
			dl->AddText(ImVec2(sub_x + 12.0f * ui_s, pill_min.y + 1.0f * ui_s), run_col, "Running");
		} else {
			const RunnerConfig *resolved = ResolveVmRunner(vm);
			const char *sub_label = resolved ? resolved->name.c_str() : (is_68k ? "Basilisk II" : "SheepShaver");
			dl->AddText(ImVec2(sub_x, pill_min.y + 1.0f * ui_s), sub_col, sub_label);
		}

		ImGui::PopID();
	}

	if (swap_a >= 0 && swap_b >= 0 &&
	    swap_a < static_cast<int>(vms_.size()) && swap_b < static_cast<int>(vms_.size())) {
		std::swap(vms_[swap_a], vms_[swap_b]);
		for (int *idx : {&selected_idx_, &rename_vm_idx_, &remove_vm_idx_, &log_vm_idx_}) {
			if (*idx == swap_a) {
				*idx = swap_b;
			} else if (*idx == swap_b) {
				*idx = swap_a;
			}
		}
		SaveConfig();
	}

	ImGui::EndChild();

	ImGui::Separator();
	ImGui::Spacing();

	const float half_w = (ImGui::GetContentRegionAvail().x - ImGui::GetStyle().ItemSpacing.x) * 0.5f;
	if (ImGui::Button("+ New VM", ImVec2(half_w, 0.0f))) {
		new_vm_error_.clear();
		open_new_vm_modal_ = true;
	}
	ImGui::SameLine();
	if (ImGui::Button("Import...", ImVec2(half_w, 0.0f))) {
#ifdef __APPLE__
		ImGui::OpenPopup("##ImportMenu");
#else
		dialogs_.OpenFolder(
			backend_.GetNativeWindowHandle(),
			new_vm_parent_dir_,
			[this](const std::string &path) { ImportVmBundle(path); });
#endif
	}
	if (ImGui::IsItemHovered(kTooltipHoverFlags)) {
		ImGui::SetTooltip("Import a .b2vm/.sheepvm package, a legacy prefs file, or a folder containing a ROM & disk images.\nYou can also drag-and-drop any VM folder onto this window.");
	}
#ifdef __APPLE__
	if (ImGui::BeginPopup("##ImportMenu")) {
		if (ImGui::MenuItem("Import VM Package / Prefs File...")) {
			dialogs_.OpenFile(
				backend_.GetNativeWindowHandle(),
				new_vm_parent_dir_,
				{{"MacEmu VM Bundles", "sheepvm;b2vm"}, {"All Files", "*"}},
				[this](const std::string &path) { ImportVmBundle(path); });
		}
		if (ImGui::MenuItem("Import Existing Setup Folder...")) {
			dialogs_.OpenFolder(
				backend_.GetNativeWindowHandle(),
				new_vm_parent_dir_,
				[this](const std::string &path) { ImportVmBundle(path); });
		}
		ImGui::EndPopup();
	}
#endif
}

void LauncherApp::DrawVmWorkspacePane()
{
	const float ui_s = UiScale();
	const float status_pad_y = 6.0f * ui_s;
	const float status_bar_h = ImGui::GetTextLineHeight() + status_pad_y * 2.0f + 2.0f * ui_s;
	const float reserve_bottom = status_bar_h + ImGui::GetStyle().ItemSpacing.y;
	auto draw_status_bar = [&](const std::string &fallback_text) {
		ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(12.0f * ui_s, status_pad_y));
		ImGui::BeginChild("##VmStatusBar", ImVec2(0.0f, status_bar_h), ImGuiChildFlags_Borders,
		                  ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
		if (ImGui::GetTime() < status_until_ && !status_msg_.empty()) {
			ImGui::TextColored(status_is_error_ ? kErrorTextCol : kSuccessTextCol, "%s", status_msg_.c_str());
		} else {
			ImGui::TextDisabled("%s", fallback_text.c_str());
		}
		ImGui::EndChild();
		ImGui::PopStyleVar();
	};

	if (selected_idx_ < 0 || selected_idx_ >= static_cast<int>(vms_.size())) {
		ImGui::BeginChild("##EmptyState", ImVec2(0.0f, -reserve_bottom), ImGuiChildFlags_Borders);
		ImVec2 avail = ImGui::GetContentRegionAvail();
		ImGui::SetCursorPos(ImVec2(std::max(16.0f * ui_s, avail.x * 0.5f - 180.0f * ui_s),
		                           std::max(16.0f * ui_s, avail.y * 0.5f - 40.0f * ui_s)));
		ImGui::BeginGroup();
		ImGui::TextUnformatted("Welcome to MacEmu Launcher");
		ImGui::Spacing();
		ImGui::TextDisabled("Create a new 68k or PowerPC VM, or drag a .b2vm / .sheepvm bundle here.");
		ImGui::Spacing();
		if (ImGui::Button("+ Create New Virtual Machine", ImVec2(240.0f * ui_s, 34.0f * ui_s))) {
			new_vm_error_.clear();
			open_new_vm_modal_ = true;
		}
		ImGui::EndGroup();
		ImGui::EndChild();

		draw_status_bar("No virtual machine selected.");
		return;
	}

	auto &vm = vms_[selected_idx_];
	const bool is_running = vm.process.IsRunning();
	const bool read_only = is_running || vm.missing;

	const float header_h = ImGui::GetFrameHeight() * 2.0f + ImGui::GetStyle().ItemSpacing.y +
	                       ImGui::GetStyle().WindowPadding.y * 2.0f;
	ImGui::BeginChild("##VmHeader", ImVec2(0.0f, header_h), ImGuiChildFlags_Borders,
	                  ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
	{
		// Row 1: VM title + status on left (clipped), action buttons on right
		const float btn_log_w = 56.0f * ui_s;
		const float btn_reload_w = 74.0f * ui_s;
		const float btn_save_w = 76.0f * ui_s;
		const float btn_launch_w = 104.0f * ui_s;
		const float sp = ImGui::GetStyle().ItemSpacing.x;
		const float right_w = btn_log_w + btn_reload_w + btn_save_w + btn_launch_w + sp * 3.0f;
		const float content_right = ImGui::GetWindowWidth() - ImGui::GetStyle().WindowPadding.x;
		const float right_x = std::max(ImGui::GetStyle().WindowPadding.x + 80.0f * ui_s,
		                               content_right - right_w);
		const float title_w = std::max(40.0f * ui_s, right_x - ImGui::GetStyle().WindowPadding.x - 8.0f * ui_s);

		BeginTransparentChild("##VmTitleClip", ImVec2(title_w, ImGui::GetFrameHeight()));
		ImGui::AlignTextToFramePadding();
		ImGui::TextUnformatted(vm.display_name.c_str());
		if (is_running) {
			ImGui::SameLine();
			ImGui::TextColored(kSuccessTextCol, "(Running - read-only)");
		} else if (vm.missing) {
			ImGui::SameLine();
			ImGui::TextColored(kErrorTextCol, "(Bundle missing)");
		}
		ImGui::EndChild();

		ImGui::SameLine(right_x);

		bool log_clicked = vm.last_exit_error
			? DrawDangerButton("Log", ImVec2(btn_log_w, 0.0f))
			: ImGui::Button("Log", ImVec2(btn_log_w, 0.0f));
		if (log_clicked) {
			log_vm_idx_ = selected_idx_;
			open_log_modal_ = true;
		}
		if (ImGui::IsItemHovered(kTooltipHoverFlags)) {
			ImGui::SetTooltip("View stdout/stderr output from the emulator");
		}

		ImGui::SameLine();
		ImGui::BeginDisabled(is_running);
		if (ImGui::Button(vm.prefs->IsDirty() ? "Revert" : "Reload", ImVec2(btn_reload_w, 0.0f))) {
			vm.loaded = false;
			RefreshVmMetadata(vm);
			prefs_panel_.ResetTransientState();
			SetStatus(vm.missing ? "VM bundle is still missing on disk." : "Reloaded settings from disk.", vm.missing);
		}
		ImGui::EndDisabled();

		ImGui::SameLine();
		ImGui::BeginDisabled(read_only || !vm.prefs->IsDirty());
		if (ImGui::Button("Save", ImVec2(btn_save_w, 0.0f))) {
			SaveVmPrefs(vm);
		}
		ImGui::EndDisabled();

		ImGui::SameLine();
		if (!is_running) {
			ImGui::BeginDisabled(vm.missing);
			if (DrawPrimaryButton("Launch", ImVec2(btn_launch_w, 0.0f))) {
				LaunchVm(vm);
			}
			ImGui::EndDisabled();
		} else {
			if (DrawDangerButton("Stop", ImVec2(btn_launch_w, 0.0f))) {
				StopVm(vm);
			}
		}

		// Row 2: Architecture + Runner selectors + Sandbox toggle
		ImGui::BeginDisabled(read_only);
		ImGui::AlignTextToFramePadding();
		ImGui::TextDisabled("Architecture");
		ImGui::SameLine();
		int arch_idx = (vm.arch == VmArch::M68k) ? 0 : 1;
		ImGui::SetNextItemWidth(160.0f * ui_s);
		if (ImGui::Combo("##VmArch", &arch_idx, kArchLabels, IM_ARRAYSIZE(kArchLabels))) {
			vm.arch = (arch_idx == 0) ? VmArch::M68k : VmArch::PPC;
			vm.prefs->SetString("arch", VmArchToPrefString(vm.arch));
			if (!vm.runner_name.empty() && !FindRunner(vm.runner_name, vm.arch)) {
				vm.runner_name.clear();
				SaveConfig();
			}
		}

		ImGui::SameLine(0.0f, 12.0f * ui_s);
		ImGui::AlignTextToFramePadding();
		ImGui::TextDisabled("Runner");
		ImGui::SameLine();
		const RunnerConfig *def_runner = ResolveDefaultRunner(vm.arch);
		std::string def_label = def_runner
			? ("Default (" + def_runner->name + ")")
			: std::string("Default (None)");
		std::string runner_preview;
		if (vm.runner_name.empty()) {
			runner_preview = def_label;
		} else if (FindRunner(vm.runner_name, vm.arch)) {
			runner_preview = vm.runner_name;
		} else {
			runner_preview = vm.runner_name + " (missing)";
		}
#ifdef ENABLE_SANDBOX
		const float sandbox_gap = 12.0f * ui_s;
		const float checkbox_box_w = ImGui::GetFrameHeight();
		const float checkbox_label_w = ImGui::CalcTextSize("Sandbox").x;
		const float sandbox_w = checkbox_box_w + ImGui::GetStyle().ItemInnerSpacing.x +
		                        checkbox_label_w + sandbox_gap;
		const float avail_for_runner = ImGui::GetContentRegionAvail().x - sandbox_w;
		const float runner_w = std::clamp(avail_for_runner, 110.0f * ui_s, 220.0f * ui_s);
		ImGui::SetNextItemWidth(runner_w);
#else
		ImGui::SetNextItemWidth(220.0f * ui_s);
#endif
		if (ImGui::BeginCombo("##VmRunner", runner_preview.c_str())) {
			if (ImGui::Selectable(def_label.c_str(), vm.runner_name.empty())) {
				vm.runner_name.clear();
				SaveConfig();
			}
			bool any_arch_runner = false;
			for (const auto &r : runners_) {
				if (r.arch != vm.arch) {
					continue;
				}
				if (!any_arch_runner) {
					ImGui::Separator();
					any_arch_runner = true;
				}
				bool is_sel = (vm.runner_name == r.name);
				if (ImGui::Selectable(r.name.c_str(), is_sel)) {
					vm.runner_name = r.name;
					SaveConfig();
				}
				if (ImGui::IsItemHovered(kTooltipHoverFlags)) {
					ImGui::SetTooltip("%s", r.path.c_str());
				}
			}
			ImGui::Separator();
			if (ImGui::Selectable("Configure Runners...")) {
				open_runners_modal_ = true;
			}
			ImGui::EndCombo();
		}
		if (ImGui::IsItemHovered(kTooltipHoverFlags)) {
			const RunnerConfig *active = ResolveVmRunner(vm);
			if (active) {
				ImGui::SetTooltip("Runner: %s\n%s", active->name.c_str(), active->path.c_str());
			} else {
				ImGui::SetTooltip("No runner configured for %s", VmArchDisplayName(vm.arch));
			}
		}

#ifdef ENABLE_SANDBOX
		ImGui::SameLine(0.0f, sandbox_gap);
		bool vm_sandbox = vm.prefs->GetBool("sandbox", true);
		if (ImGui::Checkbox("Sandbox", &vm_sandbox)) {
			vm.prefs->SetBool("sandbox", vm_sandbox);
		}
		if (ImGui::IsItemHovered(kTooltipHoverFlags)) {
			ImGui::SetTooltip("%s", kPlatformSandboxTooltip);
		}
#endif
		ImGui::EndDisabled();
	}
	ImGui::EndChild();

	BeginTransparentChild("##VmPrefsHost", ImVec2(0.0f, -reserve_bottom));
	PrefsPanelCallbacks cbs;
	cbs.is_dark_theme = (backend_.GetTheme() == ImGuiTheme::Dark);
	cbs.read_only = read_only;
	cbs.is_launcher = true;
	cbs.on_toggle_theme = [this]() {
		ImGuiTheme next = (backend_.GetTheme() == ImGuiTheme::Dark)
			? ImGuiTheme::Light : ImGuiTheme::Dark;
		backend_.ApplyTheme(next);
		SaveConfig();
	};
	cbs.on_zap_pram = [this, &vm]() {
		if (vm.process.IsRunning() || vm.missing) {
			return;
		}
		std::error_code ec;
		fs::path pram;
		if (vm.arch == VmArch::M68k) {
			std::string custom_xpram = vm.prefs->GetString("xpram");
			if (!custom_xpram.empty()) {
				pram = Utf8ToPath(ResolvePathInBundle(vm.bundle_path, custom_xpram));
			} else {
				pram = Utf8ToPath(vm.bundle_path) / "xpram";
			}
		} else {
			pram = Utf8ToPath(vm.bundle_path) / "nvram";
		}
		fs::remove(pram, ec);
		SetStatus("Cleared " + PathToUtf8(pram.filename()) + " for " + vm.display_name + ".");
	};
	prefs_panel_.Draw(vm.prefs, vm.arch, vm.bundle_path, dialogs_, backend_.GetNativeWindowHandle(), cbs);
	ImGui::EndChild();

	draw_status_bar("Bundle: " + vm.bundle_path);
}

void LauncherApp::DrawNewVmModal()
{
	if (!BeginCenteredModal("New Virtual Machine", open_new_vm_modal_, 520.0f)) {
		return;
	}
	const float ui_s = UiScale();

	ImGui::SetNextItemWidth(320.0f * ui_s);
	ImGui::InputText("VM Name", &new_vm_name_);

	ImGui::SetNextItemWidth(220.0f * ui_s);
	if (ImGui::Combo("Architecture", &new_vm_arch_idx_, kArchLabels, IM_ARRAYSIZE(kArchLabels))) {
		new_vm_disk_mb_ = (new_vm_arch_idx_ == 0) ? 128 : 512;
	}
	ImGui::TextDisabled("Bundle format: %s", (new_vm_arch_idx_ == 0) ? ".b2vm (Basilisk II)" : ".sheepvm (SheepShaver)");

	ImGui::TextUnformatted("Location");
	ImGui::SetNextItemWidth(-104.0f * ui_s);
	ImGui::InputText("##new_vm_loc", &new_vm_parent_dir_);
	ImGui::SameLine();
	if (ImGui::Button("Browse...##loc", ImVec2(-1.0f, 0.0f))) {
		dialogs_.OpenFolder(backend_.GetNativeWindowHandle(), new_vm_parent_dir_,
		                    [this](const std::string &p) { new_vm_parent_dir_ = p; });
	}

	ImGui::Separator();
	ImGui::TextUnformatted("ROM File (Optional)");
	ImGui::SetNextItemWidth(-104.0f * ui_s);
	ImGui::InputText("##new_vm_rom", &new_vm_rom_path_);
	ImGui::SameLine();
	if (ImGui::Button("Browse...##newrom", ImVec2(-1.0f, 0.0f))) {
		dialogs_.OpenFile(backend_.GetNativeWindowHandle(), new_vm_parent_dir_,
		                  {{"Mac ROM Files", "rom;ROM;bin"}, {"All Files", "*"}},
		                  [this](const std::string &p) {
			                  new_vm_rom_path_ = p;
			                  RomInspection info = InspectRomFile(p);
			                  if (info.readable && info.detected_arch == VmArch::M68k) {
				                  new_vm_arch_idx_ = 0;
			                  } else if (info.readable && info.detected_arch == VmArch::PPC) {
				                  new_vm_arch_idx_ = 1;
			                  }
		                  });
	}
	if (!new_vm_rom_path_.empty()) {
		ImGui::Checkbox("Copy ROM into VM bundle", &new_vm_copy_rom_);
	}

	ImGui::Checkbox("Create initial blank disk image", &new_vm_create_disk_);
	if (new_vm_create_disk_) {
		ImGui::SetNextItemWidth(140.0f * ui_s);
		ImGui::InputInt("Disk Size (MB)", &new_vm_disk_mb_, 64, 256);
		new_vm_disk_mb_ = std::clamp(new_vm_disk_mb_, 8, 32768);
	}

	DrawErrorText(new_vm_error_);

	ImGui::Spacing();
	ImGui::Separator();
	ImGui::Spacing();

	if (ImGui::Button("Create VM", ImVec2(120.0f * ui_s, 0.0f))) {
		std::string trimmed_name = TrimWhitespace(new_vm_name_);
		std::string trimmed_loc = TrimPathInput(new_vm_parent_dir_);
		std::string trimmed_rom = TrimPathInput(new_vm_rom_path_);
		if (!IsValidBundleName(trimmed_name)) {
			new_vm_error_ = "Please enter a valid VM name (no slashes or '..').";
		} else if (trimmed_loc.empty()) {
			new_vm_error_ = "Please provide a location folder.";
		} else {
			std::string ext = (new_vm_arch_idx_ == 0) ? ".b2vm" : ".sheepvm";
			fs::path bundle = Utf8ToPath(trimmed_loc) / Utf8ToPath(trimmed_name + ext);
			std::string bundle_utf8 = PathToUtf8(bundle);
			std::error_code ec;
			if (fs::exists(bundle, ec)) {
				new_vm_error_ = "A bundle already exists at: " + bundle_utf8;
			} else if (!fs::create_directories(bundle, ec)) {
				new_vm_error_ = "Failed to create directory: " + bundle_utf8;
			} else {
				VmArch arch = (new_vm_arch_idx_ == 0) ? VmArch::M68k : VmArch::PPC;
				PrefsDocument doc;
				doc.PopulateDefaults(arch);

				bool ok = true;
				if (!trimmed_rom.empty()) {
					fs::path src_rom = Utf8ToPath(trimmed_rom);
					if (new_vm_copy_rom_) {
						fs::path dst_rom = bundle / src_rom.filename();
						fs::copy_file(src_rom, dst_rom, fs::copy_options::overwrite_existing, ec);
						if (ec) {
							new_vm_error_ = "Failed to copy ROM file: " + ec.message();
							ok = false;
						} else {
							doc.SetString("rom", PathToUtf8(dst_rom.filename()));
						}
					} else {
						doc.SetString("rom", trimmed_rom);
					}
				}

				if (ok && new_vm_create_disk_) {
					fs::path dsk = bundle / "MacOS.dsk";
					std::string derr;
					if (CreateRawDiskImage(PathToUtf8(dsk), static_cast<uint64_t>(new_vm_disk_mb_), &derr)) {
						doc.SetStrings("disk", {"MacOS.dsk"});
					} else {
						new_vm_error_ = "Failed to create disk image: " + derr;
						ok = false;
					}
				}

				if (ok && !doc.SaveToFile(PathToUtf8(bundle / "prefs"))) {
					new_vm_error_ = "Failed to save prefs file in: " + bundle_utf8;
					ok = false;
				}

				if (!ok) {
					fs::remove_all(bundle, ec);
				} else {
					AddVmBundle(bundle_utf8, true);
					SaveConfig();
					SetStatus("Created VM: " + trimmed_name);
					ImGui::CloseCurrentPopup();
				}
			}
		}
	}
	ImGui::SameLine();
	if (ImGui::Button("Cancel", ImVec2(90.0f * ui_s, 0.0f)) || ImGui::IsKeyPressed(ImGuiKey_Escape, false)) {
		ImGui::CloseCurrentPopup();
	}

	ImGui::EndPopup();
}

void LauncherApp::DrawRunnersModal()
{
	auto validate_edit_item = [](EditRunnerItem &item) {
		item.path_err.clear();
		std::string trimmed = TrimPathInput(item.cfg.path);
		if (trimmed.empty()) {
			item.path_valid = false;
		} else {
			item.path_valid = ValidateBinaryPath(trimmed, &item.path_err);
		}
	};

	if (open_runners_modal_) {
		++runners_modal_gen_;
		edit_runners_.clear();
		edit_runners_.reserve(runners_.size());
		edit_default_68k_id_ = 0;
		edit_default_ppc_id_ = 0;
		for (const auto &r : runners_) {
			EditRunnerItem item;
			item.id = next_edit_runner_id_++;
			item.cfg = r;
			item.orig_name = r.name;
			item.orig_arch = r.arch;
			validate_edit_item(item);
			if (r.arch == VmArch::M68k && r.name == default_runner_68k_) {
				edit_default_68k_id_ = item.id;
			} else if (r.arch == VmArch::PPC && r.name == default_runner_ppc_) {
				edit_default_ppc_id_ = item.id;
			}
			edit_runners_.push_back(std::move(item));
		}
		edit_selected_runner_ = edit_runners_.empty() ? -1 : 0;
		runners_error_.clear();
	}
	if (!BeginCenteredModal("Emulator Runners", open_runners_modal_, 660.0f)) {
		return;
	}
	const float ui_s = UiScale();

	ImGui::TextWrapped("Configure Basilisk II (68k) and SheepShaver (PowerPC) executables. Set a default per architecture or choose a specific runner per VM.");
	ImGui::Spacing();

	auto edit_def_id_ref = [this](VmArch arch) -> uint64_t & {
		return (arch == VmArch::M68k) ? edit_default_68k_id_ : edit_default_ppc_id_;
	};
	auto ensure_edit_defaults = [&]() {
		for (VmArch arch : {VmArch::M68k, VmArch::PPC}) {
			uint64_t &def_id = edit_def_id_ref(arch);
			bool found = false;
			for (const auto &item : edit_runners_) {
				if (item.cfg.arch == arch && item.id == def_id && def_id != 0) {
					found = true;
					break;
				}
			}
			if (!found) {
				def_id = 0;
				for (const auto &item : edit_runners_) {
					if (item.cfg.arch == arch) {
						def_id = item.id;
						break;
					}
				}
			}
		}
	};
	auto make_unique_edit_name = [this](const std::string &base) {
		return MakeUniqueRunnerName(base, edit_runners_.size(),
		                            [this](size_t i) -> const std::string & { return edit_runners_[i].cfg.name; });
	};
	auto add_edit_runner_if_missing = [&](const std::string &base_name, VmArch arch, const std::string &raw_path) {
		std::string path = TrimPathInput(raw_path);
		if (path.empty()) {
			return;
		}
		for (const auto &item : edit_runners_) {
			if (item.cfg.arch == arch && PathsReferToSameFile(item.cfg.path, path)) {
				return;
			}
		}
		EditRunnerItem item;
		item.id = next_edit_runner_id_++;
		item.cfg.name = make_unique_edit_name(base_name);
		item.cfg.arch = arch;
		item.cfg.path = path;
		item.orig_arch = arch;
		validate_edit_item(item);
		edit_runners_.push_back(std::move(item));
		edit_selected_runner_ = static_cast<int>(edit_runners_.size()) - 1;
		ensure_edit_defaults();
	};

	// Runner list
	ImGui::BeginChild("##RunnersList", ImVec2(-1.0f, 160.0f * ui_s), ImGuiChildFlags_Borders);
	if (edit_runners_.empty()) {
		ImGui::TextDisabled("No runners configured. Click '+ Add 68k', '+ Add PPC', or 'Auto-Detect'.");
	}
	for (int i = 0; i < static_cast<int>(edit_runners_.size()); ++i) {
		const auto &item = edit_runners_[i];
		const auto &r = item.cfg;
		ImGui::PushID(static_cast<int>(item.id));
		const bool is_sel = (edit_selected_runner_ == i);
		const bool is_def = (item.id != 0 && edit_def_id_ref(r.arch) == item.id);
		std::string label = std::string(r.arch == VmArch::M68k ? "[68K] " : "[PPC] ")
			+ (r.name.empty() ? "(Unnamed)" : r.name)
			+ (is_def ? "  (Default)" : "");
		if (!item.path_valid) {
			label += "  [invalid path]";
		}
		if (ImGui::Selectable(label.c_str(), is_sel)) {
			edit_selected_runner_ = i;
		}
		if (ImGui::IsItemHovered(kTooltipHoverFlags) && !r.path.empty()) {
			ImGui::SetTooltip("%s", r.path.c_str());
		}
		ImGui::PopID();
	}
	ImGui::EndChild();

	// List toolbar
	auto add_blank_runner = [&](const char *base_name, VmArch arch) {
		EditRunnerItem item;
		item.id = next_edit_runner_id_++;
		item.cfg.name = make_unique_edit_name(base_name);
		item.cfg.arch = arch;
		item.orig_arch = arch;
		edit_runners_.push_back(std::move(item));
		edit_selected_runner_ = static_cast<int>(edit_runners_.size()) - 1;
		ensure_edit_defaults();
		runners_error_.clear();
	};
	if (ImGui::Button("+ Add 68k")) {
		add_blank_runner("Basilisk II", VmArch::M68k);
	}
	ImGui::SameLine();
	if (ImGui::Button("+ Add PPC")) {
		add_blank_runner("SheepShaver", VmArch::PPC);
	}
	ImGui::SameLine();
	if (ImGui::Button("Auto-Detect")) {
		VmArch self_arch = GetCurrentAppArch();
		if (!self_exe_path_.empty()) {
			add_edit_runner_if_missing(self_arch == VmArch::M68k ? "Basilisk II (This App)" : "SheepShaver (This App)",
			                           self_arch, self_exe_path_);
		}
		add_edit_runner_if_missing("Basilisk II", VmArch::M68k, DetectEmulatorBinary("BasiliskII"));
		add_edit_runner_if_missing("SheepShaver", VmArch::PPC, DetectEmulatorBinary("SheepShaver"));
		runners_error_.clear();
	}

	const bool has_sel = (edit_selected_runner_ >= 0 && edit_selected_runner_ < static_cast<int>(edit_runners_.size()));
	ImGui::SameLine();
	bool can_set_def = has_sel &&
		edit_def_id_ref(edit_runners_[edit_selected_runner_].cfg.arch) != edit_runners_[edit_selected_runner_].id;
	ImGui::BeginDisabled(!can_set_def);
	if (ImGui::Button("Set Default")) {
		const auto &item = edit_runners_[edit_selected_runner_];
		edit_def_id_ref(item.cfg.arch) = item.id;
	}
	ImGui::EndDisabled();

	ImGui::SameLine();
	ImGui::BeginDisabled(!has_sel);
	if (ImGui::Button("Remove")) {
		edit_runners_.erase(edit_runners_.begin() + edit_selected_runner_);
		if (edit_selected_runner_ >= static_cast<int>(edit_runners_.size())) {
			edit_selected_runner_ = static_cast<int>(edit_runners_.size()) - 1;
		}
		ensure_edit_defaults();
		runners_error_.clear();
	}
	ImGui::EndDisabled();

	// Selected runner editor
	if (edit_selected_runner_ >= 0 && edit_selected_runner_ < static_cast<int>(edit_runners_.size())) {
		ImGui::Spacing();
		ImGui::Separator();
		ImGui::Spacing();

		auto &item = edit_runners_[edit_selected_runner_];
		auto &r = item.cfg;
		ImGui::PushID(static_cast<int>(item.id));

		ImGui::SetNextItemWidth(260.0f * ui_s);
		if (ImGui::InputText("Name", &r.name)) {
			runners_error_.clear();
		}

		ImGui::SameLine();
		int arch_idx = (r.arch == VmArch::M68k) ? 0 : 1;
		ImGui::SetNextItemWidth(190.0f * ui_s);
		if (ImGui::Combo("Arch", &arch_idx, kArchLabels, IM_ARRAYSIZE(kArchLabels))) {
			VmArch new_arch = (arch_idx == 0) ? VmArch::M68k : VmArch::PPC;
			if (new_arch != r.arch) {
				if (edit_def_id_ref(r.arch) == item.id) {
					edit_def_id_ref(r.arch) = 0;
				}
				r.arch = new_arch;
				ensure_edit_defaults();
				runners_error_.clear();
			}
		}

		ImGui::TextUnformatted("Executable Path");
		ImGui::SetNextItemWidth(-104.0f * ui_s);
		if (ImGui::InputText("##runner_path", &r.path)) {
			validate_edit_item(item);
			runners_error_.clear();
		}
		ImGui::SameLine();
		uint64_t target_id = item.id;
		uint64_t modal_gen = runners_modal_gen_;
		if (ImGui::Button("Browse...", ImVec2(-1.0f, 0.0f))) {
			dialogs_.OpenFile(backend_.GetNativeWindowHandle(), "", {{"All Files", "*"}},
			                  [this, target_id, modal_gen, validate_edit_item](const std::string &p) {
				                  if (runners_modal_gen_ != modal_gen) {
					                  return;
				                  }
				                  for (auto &it : edit_runners_) {
					                  if (it.id == target_id) {
						                  it.cfg.path = TrimPathInput(p);
						                  validate_edit_item(it);
						                  runners_error_.clear();
						                  break;
					                  }
				                  }
			                  });
		}

		if (!TrimPathInput(r.path).empty()) {
			if (item.path_valid) {
				ImGui::TextColored(kSuccessTextCol, "Valid executable");
			} else {
				DrawErrorText(item.path_err);
			}
		} else {
			ImGui::TextDisabled("Select an emulator binary or macOS .app bundle.");
		}

		ImGui::PopID();
	}

	DrawErrorText(runners_error_);

	ImGui::Spacing();
	ImGui::Separator();
	ImGui::Spacing();

	if (ImGui::Button("Save", ImVec2(100.0f * ui_s, 0.0f))) {
		std::unordered_set<std::string> seen_names;
		std::string validation_err;
		for (auto &item : edit_runners_) {
			item.cfg.name = SanitizeConfigField(TrimWhitespace(item.cfg.name));
			item.cfg.path = TrimPathInput(item.cfg.path);
			validate_edit_item(item);
			if (item.cfg.name.empty()) {
				validation_err = "Every runner must have a non-empty name.";
				break;
			}
			if (!seen_names.insert(item.cfg.name).second) {
				validation_err = "Duplicate runner name: '" + item.cfg.name + "'.";
				break;
			}
			if (item.cfg.path.empty()) {
				validation_err = item.cfg.name + ": executable path cannot be empty.";
				break;
			}
			if (!item.path_valid) {
				validation_err = item.cfg.name + ": " + item.path_err;
				break;
			}
		}

		if (!validation_err.empty()) {
			runners_error_ = validation_err;
		} else {
			// Update any VMs whose assigned runner was renamed or removed
			for (auto &vm : vms_) {
				if (vm.runner_name.empty()) {
					continue;
				}
				bool matched = false;
				for (const auto &item : edit_runners_) {
					if (!item.orig_name.empty() && item.orig_name == vm.runner_name &&
					    item.orig_arch == vm.arch && item.cfg.arch == vm.arch) {
						vm.runner_name = item.cfg.name;
						matched = true;
						break;
					}
				}
				if (!matched) {
					bool still_exists = false;
					for (const auto &item : edit_runners_) {
						if (item.cfg.name == vm.runner_name && item.cfg.arch == vm.arch) {
							still_exists = true;
							break;
						}
					}
					if (!still_exists) {
						vm.runner_name.clear();
					}
				}
			}

			runners_.clear();
			runners_.reserve(edit_runners_.size());
			default_runner_68k_.clear();
			default_runner_ppc_.clear();
			for (const auto &item : edit_runners_) {
				runners_.push_back(item.cfg);
				if (item.cfg.arch == VmArch::M68k && item.id == edit_default_68k_id_) {
					default_runner_68k_ = item.cfg.name;
				} else if (item.cfg.arch == VmArch::PPC && item.id == edit_default_ppc_id_) {
					default_runner_ppc_ = item.cfg.name;
				}
			}
			EnsureDefaultRunners();
			SaveConfig();
			SetStatus("Saved emulator runners.");
			ImGui::CloseCurrentPopup();
		}
	}
	ImGui::SameLine();
	if (ImGui::Button("Close", ImVec2(90.0f * ui_s, 0.0f)) || ImGui::IsKeyPressed(ImGuiKey_Escape, false)) {
		ImGui::CloseCurrentPopup();
	}

	ImGui::EndPopup();
}

void LauncherApp::DrawRenameModal()
{
	if (!BeginCenteredModal("Rename Virtual Machine", open_rename_modal_, 420.0f)) {
		return;
	}
	const float ui_s = UiScale();

	ImGui::SetNextItemWidth(300.0f * ui_s);
	bool submitted = ImGui::InputText("New Name", &rename_input_, ImGuiInputTextFlags_EnterReturnsTrue);
	DrawErrorText(rename_error_);

	ImGui::Spacing();
	if (ImGui::Button("Rename", ImVec2(100.0f * ui_s, 0.0f)) || submitted) {
		std::string trimmed = TrimWhitespace(rename_input_);
		if (!IsValidBundleName(trimmed)) {
			rename_error_ = "Please enter a valid folder name (no slashes or '..').";
		} else if (rename_vm_idx_ >= 0 && rename_vm_idx_ < static_cast<int>(vms_.size())) {
			auto &vm = vms_[rename_vm_idx_];
			fs::path old_path = Utf8ToPath(vm.bundle_path);
			std::string keep_ext = HasVmBundleExtension(vm.bundle_path.c_str()) ? PathToUtf8(old_path.extension()) : std::string();
			fs::path new_path = old_path.parent_path() / Utf8ToPath(trimmed + keep_ext);
			std::error_code ec;
			if (vm.process.IsRunning()) {
				rename_error_ = "Cannot rename a running virtual machine.";
			} else if (!fs::exists(old_path, ec)) {
				vm.missing = true;
				rename_error_ = "Original bundle no longer exists on disk.";
			} else if (new_path != old_path) {
				bool collision = fs::exists(new_path, ec);
				if (collision) {
					std::error_code eq_ec;
					if (fs::equivalent(old_path, new_path, eq_ec) && !eq_ec) {
						collision = false; // Allow case-only rename on case-insensitive FS
					}
				}
				if (collision) {
					rename_error_ = "A bundle with that name already exists.";
				} else {
					fs::rename(old_path, new_path, ec);
					if (ec) {
						rename_error_ = "Could not rename bundle: " + ec.message();
					} else {
						vm.bundle_path = PathToUtf8(new_path);
						vm.display_name = BundleDisplayName(vm.bundle_path);
						SaveConfig();
						ImGui::CloseCurrentPopup();
					}
				}
			} else {
				ImGui::CloseCurrentPopup();
			}
		}
	}
	ImGui::SameLine();
	if (ImGui::Button("Cancel", ImVec2(90.0f * ui_s, 0.0f)) || ImGui::IsKeyPressed(ImGuiKey_Escape, false)) {
		ImGui::CloseCurrentPopup();
	}

	ImGui::EndPopup();
}

void LauncherApp::DrawRemoveConfirmModal()
{
	if (!BeginCenteredModal("Remove Virtual Machine", open_remove_modal_, 440.0f)) {
		return;
	}
	const float ui_s = UiScale();

	if (remove_vm_idx_ < 0 || remove_vm_idx_ >= static_cast<int>(vms_.size())) {
		ImGui::CloseCurrentPopup();
		ImGui::EndPopup();
		return;
	}

	const auto &vm = vms_[remove_vm_idx_];
	ImGui::TextWrapped("Remove '%s' from the launcher list?", vm.display_name.c_str());
	ImGui::Spacing();
	ImGui::TextDisabled("The VM bundle on disk will NOT be deleted.");
	ImGui::Spacing();
	ImGui::Separator();
	ImGui::Spacing();

	if (DrawDangerButton("Remove", ImVec2(100.0f * ui_s, 0.0f))) {
		std::string name = vm.display_name;
		bool removed_selected = (selected_idx_ == remove_vm_idx_);
		vms_.erase(vms_.begin() + remove_vm_idx_);
		if (removed_selected) {
			selected_idx_ = vms_.empty() ? -1 : std::min(remove_vm_idx_, static_cast<int>(vms_.size()) - 1);
		} else if (selected_idx_ > remove_vm_idx_) {
			--selected_idx_;
		}
		if (log_vm_idx_ == remove_vm_idx_) {
			log_vm_idx_ = -1;
		} else if (log_vm_idx_ > remove_vm_idx_) {
			--log_vm_idx_;
		}
		if (rename_vm_idx_ == remove_vm_idx_) {
			rename_vm_idx_ = -1;
		} else if (rename_vm_idx_ > remove_vm_idx_) {
			--rename_vm_idx_;
		}
		remove_vm_idx_ = -1;
		prefs_panel_.ResetTransientState();
		if (removed_selected && selected_idx_ >= 0 && selected_idx_ < static_cast<int>(vms_.size())) {
			RefreshVmMetadata(vms_[selected_idx_]);
		}
		SaveConfig();
		SetStatus("Removed '" + name + "' from list.");
		ImGui::CloseCurrentPopup();
	}
	ImGui::SameLine();
	if (ImGui::Button("Cancel", ImVec2(90.0f * ui_s, 0.0f)) || ImGui::IsKeyPressed(ImGuiKey_Escape, false)) {
		ImGui::CloseCurrentPopup();
	}

	ImGui::EndPopup();
}

void LauncherApp::DrawQuitConfirmModal()
{
	if (!BeginCenteredModal("Unsaved Changes", open_quit_modal_, 440.0f)) {
		return;
	}
	const float ui_s = UiScale();

	ImGui::TextWrapped("One or more virtual machines have unsaved settings changes.");
	ImGui::Spacing();
	ImGui::Separator();
	ImGui::Spacing();

	if (DrawPrimaryButton("Save & Quit", ImVec2(118.0f * ui_s, 0.0f))) {
		bool all_saved = true;
		for (auto &vm : vms_) {
			if (!vm.missing && vm.prefs && vm.prefs->IsDirty()) {
				if (!SaveVmPrefs(vm)) {
					all_saved = false;
				}
			}
		}
		if (all_saved) {
			quit_confirmed_ = true;
			ImGui::CloseCurrentPopup();
		}
	}
	ImGui::SameLine();
	if (ImGui::Button("Discard & Quit", ImVec2(124.0f * ui_s, 0.0f))) {
		quit_confirmed_ = true;
		ImGui::CloseCurrentPopup();
	}
	ImGui::SameLine();
	if (ImGui::Button("Cancel", ImVec2(88.0f * ui_s, 0.0f)) || ImGui::IsKeyPressed(ImGuiKey_Escape, false)) {
		ImGui::CloseCurrentPopup();
	}

	ImGui::EndPopup();
}

void LauncherApp::DrawLogModal()
{
	if (!BeginCenteredModal("VM Output Log", open_log_modal_, 680.0f)) {
		return;
	}
	const float ui_s = UiScale();

	if (log_vm_idx_ < 0 || log_vm_idx_ >= static_cast<int>(vms_.size())) {
		ImGui::CloseCurrentPopup();
		ImGui::EndPopup();
		return;
	}

	auto &vm = vms_[log_vm_idx_];
	ImGui::Text("%s", vm.display_name.c_str());
	ImGui::SameLine();
	if (vm.process.IsRunning()) {
		ImGui::TextColored(kSuccessTextCol, "(Running)");
	} else if (vm.last_exit_error) {
		ImGui::TextColored(kErrorTextCol, "(Exited with error)");
	} else {
		ImGui::TextDisabled("(Stopped)");
	}

	ImGui::Spacing();

	std::string display_text = vm.output_log.empty()
		? std::string("(No output captured yet. Launch the VM to capture stdout/stderr.)")
		: vm.output_log;
	ImGui::InputTextMultiline("##VmLogText", &display_text, ImVec2(-1.0f, 340.0f * ui_s),
	                          ImGuiInputTextFlags_ReadOnly);

	ImGui::Spacing();
	ImGui::Separator();
	ImGui::Spacing();

	ImGui::BeginDisabled(vm.output_log.empty());
	if (ImGui::Button("Copy All", ImVec2(96.0f * ui_s, 0.0f))) {
		ImGui::SetClipboardText(vm.output_log.c_str());
		SetStatus("Copied VM log to clipboard.");
	}
	ImGui::SameLine();
	if (ImGui::Button("Clear", ImVec2(76.0f * ui_s, 0.0f))) {
		vm.output_log.clear();
		vm.last_exit_error = false;
	}
	ImGui::EndDisabled();

	const float close_w = 88.0f * ui_s;
	ImGui::SameLine(ImGui::GetWindowWidth() - ImGui::GetStyle().WindowPadding.x - close_w);
	if (ImGui::Button("Close", ImVec2(close_w, 0.0f)) || ImGui::IsKeyPressed(ImGuiKey_Escape, false)) {
		ImGui::CloseCurrentPopup();
	}

	ImGui::EndPopup();
}

bool HasLauncherFlag(int argc, char **argv)
{
	bool found = false;
	for (int i = 1; i < argc; ++i) {
		if (!argv[i]) {
			continue;
		}
		if (std::strcmp(argv[i], "--help") == 0) {
			return false;
		}
		if (std::strcmp(argv[i], "--launcher") == 0) {
			found = true;
		}
	}
	return found;
}

int RunMacEmuLauncher(int argc, char **argv)
{
	LauncherApp app;
	return app.Run(argc, argv);
}
