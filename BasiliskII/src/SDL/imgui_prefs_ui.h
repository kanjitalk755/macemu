/*
 *  imgui_prefs_ui.h - Shared Dear ImGui Preferences UI for Basilisk II & SheepShaver
 *
 *  Powers both the in-core PrefsEditor() and the embedded Unified VM Launcher (--launcher).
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

#ifndef IMGUI_PREFS_UI_H
#define IMGUI_PREFS_UI_H

#include "vm_bundle.h"

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

class NativeFileDialog;

enum class VmArch {
	Unknown = 0,
	M68k,   // Basilisk II
	PPC     // SheepShaver
};

struct RomInspection {
	bool readable = false;
	uint64_t file_size = 0;
	VmArch detected_arch = VmArch::Unknown;
	std::string description;
};

RomInspection InspectRomFile(const std::string &rom_path);
VmArch DetectVmArch(const std::string &vmdir,
                    const std::string &arch_pref,
                    const std::string &rom_pref);
const char *VmArchToPrefString(VmArch arch);
const char *VmArchDisplayName(VmArch arch);
std::string MakeRelativeToBundle(const std::string &vmdir, const std::string &abs_path);
bool CreateRawDiskImage(const std::string &path, uint64_t size_mb, std::string *error_out = nullptr);

class PrefsDocument;

// Attaches a dropped disk image, CD-ROM image, or ROM file to 'doc' (relative to bundle_dir).
// Returns true if the file matched a recognized media type; writes a human-readable status to status_out if attached.
bool AttachDroppedMediaToPrefs(PrefsDocument &doc,
                               const std::string &bundle_dir,
                               const std::string &path,
                               std::string *status_out = nullptr);

// In-memory representation of a macemu prefs file (compatible with both Basilisk II & SheepShaver).
// Preserves order and unknown keys on file round-trip.
class PrefsDocument {
public:
	struct Entry {
		std::string key;
		std::string value;
	};

	void Clear();
	void PopulateDefaults(VmArch arch);

	bool LoadFromFile(const std::string &path);
	bool SaveToFile(const std::string &path) const;

	// Bindings to macemu's global PrefsFind*/PrefsReplace*/SavePrefs API
	void LoadFromGlobalPrefs(VmArch arch);
	void CommitToGlobalPrefs(VmArch arch) const;

	bool HasKey(const std::string &key) const;
	std::string GetString(const std::string &key, const std::string &def = "") const;
	std::vector<std::string> GetStrings(const std::string &key) const;
	bool GetBool(const std::string &key, bool def = false) const;
	int32_t GetInt(const std::string &key, int32_t def = 0) const;

	void SetString(const std::string &key, const std::string &value);
	void SetStrings(const std::string &key, const std::vector<std::string> &values);
	void SetBool(const std::string &key, bool value);
	void SetInt(const std::string &key, int32_t value);
	void RemoveKey(const std::string &key);

	bool IsDirty() const { return dirty_; }
	void ClearDirty() { dirty_ = false; }
	void MarkDirty() { dirty_ = true; }

private:
	const Entry *FindEntry(const std::string &key) const;
	bool EraseKey(const std::string &key);

	std::vector<Entry> entries_;
	bool dirty_ = false;
};

enum class PrefsCategory {
	Volumes = 0,
	GraphicsSound,
	KeyboardMouse,
	MemoryCpuRom,
	NetworkSerial,
	JitMisc,
	Count
};

struct PrefsPanelCallbacks {
	std::function<void()> on_zap_pram;
	std::function<void()> on_toggle_theme;
	bool is_dark_theme = true;
	bool read_only = false;
	bool is_launcher = false;
};

class ImGuiPrefsPanel {
public:
	ImGuiPrefsPanel();

	// Renders the left category sidebar + active settings pane inside the current ImGui region.
	// If bundle_dir is non-empty, file pickers default to bundle_dir and normalize paths inside it.
	// Takes a shared_ptr<PrefsDocument> so async native file dialogs safely hold a weak_ptr.
	void Draw(const std::shared_ptr<PrefsDocument> &doc,
	          VmArch arch,
	          const std::string &bundle_dir,
	          NativeFileDialog &dialogs,
	          void *native_window,
	          const PrefsPanelCallbacks &callbacks = {});

	void SetCategory(PrefsCategory cat) { active_category_ = cat; }
	PrefsCategory GetCategory() const { return active_category_; }

	// Reset transient UI state (selection, cached ROM inspection) when switching VMs in Launcher.
	void ResetTransientState();

private:
	struct DrawContext {
		const std::shared_ptr<PrefsDocument> &doc;
		VmArch arch;
		const std::string &bundle_dir;
		NativeFileDialog &dialogs;
		void *native_window;
		const PrefsPanelCallbacks &callbacks;
		std::function<bool()> can_mutate;
	};

	void DrawSidebar(const DrawContext &ctx);
	void DrawVolumesTab(const DrawContext &ctx);
	void DrawGraphicsSoundTab(const DrawContext &ctx);
	void DrawKeyboardMouseTab(const DrawContext &ctx);
	void DrawMemoryCpuRomTab(const DrawContext &ctx);
	void DrawNetworkSerialTab(const DrawContext &ctx);
	void DrawJitMiscTab(const DrawContext &ctx);
	void DrawCreateDiskModal(const DrawContext &ctx);
	bool TryCopyIntoBundle(const std::string &bundle_dir, const std::string &resolved_src, std::string &out_rel);
	void DrawCopyFeedback() const;

	PrefsCategory active_category_ = PrefsCategory::MemoryCpuRom;
	int selected_disk_idx_ = -1;
	int selected_cdrom_idx_ = -1;
	int selected_redir_idx_ = -1;
	int selected_host_domain_idx_ = -1;

	// Create disk modal state
	bool open_create_disk_modal_ = false;
	std::string new_disk_path_;
	int new_disk_size_mb_ = 500;
	bool new_disk_overwrite_ = false;
	std::string create_disk_error_;

	// Inline status feedback (e.g. copy to bundle)
	std::string copy_feedback_;
	bool copy_feedback_is_error_ = false;
	double copy_feedback_until_ = 0.0;

	// Add redir / host_domain inputs
	std::string new_redir_input_;
	std::string new_host_domain_input_;
	bool custom_ether_mode_ = false;
	bool custom_serial_mode_[2] = {false, false};

	// Zap PRAM confirmation feedback
	double zap_pram_feedback_until_ = 0.0;

	// Cached ROM inspection
	std::string cached_rom_path_;
	RomInspection cached_rom_info_;

	// Guards in-flight async file dialog callbacks against VM switch, read-only, or destruction
	struct DialogGuard {
		uint64_t generation = 0;
		bool read_only = false;
	};
	std::shared_ptr<DialogGuard> dialog_guard_ = std::make_shared<DialogGuard>();
};

#endif // IMGUI_PREFS_UI_H
