/*
 *  imgui_file_dialog.cpp - Thread-safe async native file/folder dialog wrapper (SDL3)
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

#include <SDL3/SDL.h>

#include <filesystem>

static std::string NormalizeDialogLocation(const std::string &loc)
{
	if (loc.empty()) {
		return {};
	}
	std::error_code ec;
	if (std::filesystem::is_directory(std::filesystem::u8path(loc), ec) && loc.back() != '/' && loc.back() != '\\') {
		return loc + "/";
	}
	return loc;
}

struct NativeFileDialog::DialogRequest {
	std::shared_ptr<SharedState> state;
	Callback callback;
	// SDL3 requires the SDL_DialogFileFilter array and its strings to remain valid
	// at least until the callback is invoked.
	std::vector<NativeFileFilter> owned_filters;
	std::vector<SDL_DialogFileFilter> sdl_filters;

	void Complete(std::string path)
	{
		std::lock_guard<std::mutex> lock(state->mutex);
		if (!state->alive) {
			return;
		}
		state->completed.push_back(PendingResult{std::move(callback), std::move(path)});
	}

	static DialogRequest *Create(const std::shared_ptr<SharedState> &state,
	                             Callback on_selected,
	                             const std::vector<NativeFileFilter> &filters = {})
	{
		state->open_count.fetch_add(1);
		auto *req = new DialogRequest();
		req->state = state;
		req->callback = std::move(on_selected);
		req->owned_filters = filters;
		req->sdl_filters.reserve(req->owned_filters.size());
		for (const auto &f : req->owned_filters) {
			req->sdl_filters.push_back(SDL_DialogFileFilter{f.name.c_str(), f.pattern.c_str()});
		}
		return req;
	}

	static void SDLCALL OnComplete(void *userdata, const char *const *filelist, int /*filter*/)
	{
		std::unique_ptr<DialogRequest> req(static_cast<DialogRequest *>(userdata));
		if (!req) {
			return;
		}
		req->state->open_count.fetch_sub(1);
		if (!filelist || !filelist[0] || !filelist[0][0]) {
			return;
		}
		req->Complete(std::string(filelist[0]));
	}
};

NativeFileDialog::NativeFileDialog() : state_(std::make_shared<SharedState>()) {}

NativeFileDialog::~NativeFileDialog()
{
	std::lock_guard<std::mutex> lock(state_->mutex);
	state_->alive = false;
	state_->completed.clear();
}

void NativeFileDialog::OpenFile(void *native_window,
                                const std::string &default_location,
                                const std::vector<NativeFileFilter> &filters,
                                Callback on_selected)
{
	auto *req = DialogRequest::Create(state_, std::move(on_selected), filters);
	std::string loc = NormalizeDialogLocation(default_location);
	SDL_ShowOpenFileDialog(
		DialogRequest::OnComplete,
		req,
		static_cast<SDL_Window *>(native_window),
		req->sdl_filters.empty() ? nullptr : req->sdl_filters.data(),
		static_cast<int>(req->sdl_filters.size()),
		loc.empty() ? nullptr : loc.c_str(),
		false);
}

void NativeFileDialog::OpenFolder(void *native_window,
                                  const std::string &default_location,
                                  Callback on_selected)
{
	auto *req = DialogRequest::Create(state_, std::move(on_selected));
	std::string loc = NormalizeDialogLocation(default_location);
	SDL_ShowOpenFolderDialog(
		DialogRequest::OnComplete,
		req,
		static_cast<SDL_Window *>(native_window),
		loc.empty() ? nullptr : loc.c_str(),
		false);
}

void NativeFileDialog::SaveFile(void *native_window,
                                const std::string &default_location,
                                const std::vector<NativeFileFilter> &filters,
                                Callback on_selected)
{
	auto *req = DialogRequest::Create(state_, std::move(on_selected), filters);
	std::string loc = NormalizeDialogLocation(default_location);
	SDL_ShowSaveFileDialog(
		DialogRequest::OnComplete,
		req,
		static_cast<SDL_Window *>(native_window),
		req->sdl_filters.empty() ? nullptr : req->sdl_filters.data(),
		static_cast<int>(req->sdl_filters.size()),
		loc.empty() ? nullptr : loc.c_str());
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
