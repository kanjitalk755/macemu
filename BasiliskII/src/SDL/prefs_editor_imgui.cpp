/*
 *  prefs_editor_imgui.cpp - In-core Dear ImGui Preferences Editor
 *
 *  Implements bool PrefsEditor(void) for both Basilisk II (68k) and SheepShaver (PPC).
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

#include "sysdeps.h"
#include "prefs.h"
#include "prefs_editor.h"
#include "user_strings.h"
#include "xpram.h"

#include "emu_mode.h"
#include "imgui_backend.h"
#include "imgui_file_dialog.h"
#include "imgui_prefs_ui.h"
#include "vm_bundle.h"
#include "imgui.h"

#include <cstdio>
#include <string>

bool PrefsEditor(void)
{
	const VmArch kArch = IsPPCMode() ? VmArch::PPC : VmArch::M68k;
	const char *kTitle = GetString(STR_PREFS_TITLE);

	ImGuiBackend backend;
	ImGuiBackendConfig cfg;
	cfg.title = kTitle;
	cfg.width = 900;
	cfg.height = 640;
	cfg.min_width = 720;
	cfg.min_height = 480;
	cfg.ini_filename = nullptr;

	if (!backend.Init(cfg)) {
		fprintf(stderr, "PrefsEditor: Failed to initialize Dear ImGui backend; continuing without GUI.\n");
		return true;
	}

	auto doc = std::make_shared<PrefsDocument>();
	doc->LoadFromGlobalPrefs(kArch);

	NativeFileDialog dialogs;
	ImGuiPrefsPanel panel;

	const char *active_vmdir = GetActiveVmBundleDir();
	const std::string bundle_dir = active_vmdir ? std::string(active_vmdir) : std::string();

	enum class EditorResult { Running, Start, SaveQuit, Cancel };
	EditorResult result = EditorResult::Running;
	std::string footer_error;
	std::string footer_info;
	double info_until = 0.0;

	auto save_now = [&]() {
		doc->CommitToGlobalPrefs(kArch);
		SavePrefs();
		doc->ClearDirty();
		footer_error.clear();
		footer_info = "Preferences saved.";
		info_until = ImGui::GetTime() + 3.0;
	};

	auto handle_dropped_path = [&](const std::string &path) {
		std::string msg;
		if (AttachDroppedMediaToPrefs(*doc, bundle_dir, path, &msg) && !msg.empty()) {
			footer_error.clear();
			footer_info = std::move(msg);
			info_until = ImGui::GetTime() + 3.0;
		}
	};

	auto try_start = [&]() {
		std::string rom = doc->GetString("rom");
		if (rom.empty()) {
			// Basilisk II falls back to "ROM"; SheepShaver tries "ROM" then "Mac OS ROM"
			bool has_default_rom = InspectRomFile("ROM").readable ||
			                       (kArch == VmArch::PPC && InspectRomFile("Mac OS ROM").readable);
			if (has_default_rom) {
				footer_error.clear();
				result = EditorResult::Start;
				return;
			}
			footer_error = "Please select a valid ROM file before starting.";
			panel.SetCategory(PrefsCategory::MemoryCpuRom);
			return;
		}
		if (!InspectRomFile(rom).readable) {
			footer_error = "Selected ROM file was not found or is unreadable.";
			panel.SetCategory(PrefsCategory::MemoryCpuRom);
			return;
		}
		footer_error.clear();
		result = EditorResult::Start;
	};

	PrefsPanelCallbacks callbacks;
	callbacks.is_dark_theme = (backend.GetTheme() == ImGuiTheme::Dark);
	callbacks.on_zap_pram = [doc]() {
		if (!IsPPCMode()) {
			std::string custom_xpram = doc->GetString("xpram");
			if (!custom_xpram.empty()) {
				PrefsReplaceString("xpram", custom_xpram.c_str());
			} else {
				PrefsRemoveItem("xpram");
			}
		}
		ZapPRAM();
	};
	callbacks.on_toggle_theme = [&backend, &callbacks]() {
		ImGuiTheme next = (backend.GetTheme() == ImGuiTheme::Dark)
			? ImGuiTheme::Light
			: ImGuiTheme::Dark;
		backend.ApplyTheme(next);
		callbacks.is_dark_theme = (next == ImGuiTheme::Dark);
	};

	while (result == EditorResult::Running) {
		if (!backend.PollEvents()) {
			result = EditorResult::Cancel;
			break;
		}
		dialogs.PumpCallbacks();
		for (const auto &dropped : backend.TakeDroppedPaths()) {
			handle_dropped_path(dropped);
		}

		backend.BeginFrame();

		// Keyboard shortcuts (Cmd on macOS, Ctrl on Windows/Linux) when no modal popup is open
		if (!ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopupId)) {
			const ImGuiIO &io = ImGui::GetIO();
			const bool mod = io.KeySuper || io.KeyCtrl;
			if (mod && ImGui::IsKeyPressed(ImGuiKey_S, false)) {
				save_now();
			}
			if (mod && ImGui::IsKeyPressed(ImGuiKey_Q, false)) {
				result = EditorResult::Cancel;
			}
			if (mod && ImGui::IsKeyPressed(ImGuiKey_Enter, false)) {
				try_start();
			}
		}

		const ImGuiViewport *vp = ImGui::GetMainViewport();
		ImGui::SetNextWindowPos(vp->WorkPos);
		ImGui::SetNextWindowSize(vp->WorkSize);
		ImGuiWindowFlags root_flags =
			ImGuiWindowFlags_NoDecoration |
			ImGuiWindowFlags_NoMove |
			ImGuiWindowFlags_NoResize |
			ImGuiWindowFlags_NoBringToFrontOnFocus;

		ImGui::Begin("##PrefsEditorRoot", nullptr, root_flags);

		// Reserve space for the bottom action bar
		const float footer_h = ImGui::GetFrameHeightWithSpacing() + ImGui::GetStyle().ItemSpacing.y + 6.0f;
		ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));
		ImGui::BeginChild("##PrefsBody", ImVec2(0.0f, -footer_h), ImGuiChildFlags_None,
		                  ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
		ImGui::PopStyleColor();
		panel.Draw(doc, kArch, bundle_dir, dialogs, backend.GetNativeWindowHandle(), callbacks);
		ImGui::EndChild();

		ImGui::Separator();
		ImGui::Spacing();

		// Left side status text
		if (!footer_error.empty()) {
			ImGui::TextColored(ImVec4(0.95f, 0.42f, 0.42f, 1.0f), "%s", footer_error.c_str());
		} else if (ImGui::GetTime() < info_until && !footer_info.empty()) {
			ImGui::TextColored(ImVec4(0.38f, 0.82f, 0.52f, 1.0f), "%s", footer_info.c_str());
		} else if (doc->IsDirty()) {
			ImGui::TextColored(ImVec4(0.95f, 0.72f, 0.25f, 1.0f), "Unsaved changes");
		} else {
			ImGui::TextDisabled("%s", kTitle);
		}

		// Right-aligned action buttons
		const float ui_s = ImGui::GetFontSize() / 15.0f;
		const float btn_cancel_w = 88.0f * ui_s;
		const float btn_save_w = 78.0f * ui_s;
		const float btn_savequit_w = 112.0f * ui_s;
		const float btn_start_w = 104.0f * ui_s;
		const float spacing = ImGui::GetStyle().ItemSpacing.x;
		const float total_w = btn_cancel_w + btn_save_w + btn_savequit_w + btn_start_w + spacing * 3.0f;
		ImGui::SameLine(ImGui::GetWindowWidth() - ImGui::GetStyle().WindowPadding.x - total_w);

		if (ImGui::Button("Cancel", ImVec2(btn_cancel_w, 0.0f))) {
			result = EditorResult::Cancel;
		}

		ImGui::SameLine();
		ImGui::BeginDisabled(!doc->IsDirty());
		if (ImGui::Button("Save", ImVec2(btn_save_w, 0.0f))) {
			save_now();
		}
		ImGui::EndDisabled();

		ImGui::SameLine();
		if (ImGui::Button("Save & Quit", ImVec2(btn_savequit_w, 0.0f))) {
			result = EditorResult::SaveQuit;
		}

		ImGui::SameLine();
		ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.18f, 0.49f, 0.88f, 1.0f));
		ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.24f, 0.56f, 0.96f, 1.0f));
		ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(0.14f, 0.41f, 0.78f, 1.0f));
		ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.0f, 1.0f, 1.0f, 1.0f));
		if (ImGui::Button("Start", ImVec2(btn_start_w, 0.0f))) {
			try_start();
		}
		ImGui::PopStyleColor(4);

		ImGui::End();
		backend.EndFrame();
	}

	if (result == EditorResult::Start || result == EditorResult::SaveQuit) {
		doc->CommitToGlobalPrefs(kArch);
		SavePrefs();
	}

	backend.Shutdown();
	return (result == EditorResult::Start);
}
