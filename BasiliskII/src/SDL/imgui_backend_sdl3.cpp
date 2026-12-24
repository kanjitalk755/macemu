/*
 *  imgui_backend_sdl3.cpp - SDL3 + SDL_Renderer backend for Dear ImGui UI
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

#include "imgui_backend.h"
#define MACEMU_UI_LOAD_EMBEDDED_FONT
#include "imgui_style.h"

#include <SDL3/SDL.h>

#include "imgui.h"
#include "imgui_impl_sdl3.h"
#include "imgui_impl_sdlrenderer3.h"

#include <cstdio>

struct ImGuiBackend::Impl {
	SDL_Window *window = nullptr;
	SDL_Renderer *renderer = nullptr;
	ImGuiContext *imgui_ctx = nullptr;
	bool owned_sdl_video = false;
	bool sdl3_inited = false;
	bool sdlrenderer3_inited = false;
	bool vsync_enabled = false;
	bool scale_dirty = false;
	int base_min_width = 0;
	int base_min_height = 0;
	int active_frames = 4;
	std::string ini_filename;
	std::vector<std::string> dropped_paths;

	float ComputeUiScale() const;
	void RebuildFontsAndStyle(ImGuiTheme theme);
};

float ImGuiBackend::Impl::ComputeUiScale() const
{
	if (!window) {
		return 1.0f;
	}
	float pixel_density = SDL_GetWindowPixelDensity(window);
	float display_scale = SDL_GetWindowDisplayScale(window);
	if (pixel_density <= 0.0f) {
		pixel_density = 1.0f;
	}
	if (display_scale <= 0.0f) {
		display_scale = 1.0f;
	}
	float ui_scale = display_scale / pixel_density;
	return (ui_scale < 1.0f) ? 1.0f : ui_scale;
}

void ImGuiBackend::Impl::RebuildFontsAndStyle(ImGuiTheme theme)
{
	if (!window || !imgui_ctx) {
		return;
	}
	ImGui::SetCurrentContext(imgui_ctx);
	float ui_scale = ComputeUiScale();

	if (base_min_width > 0 && base_min_height > 0) {
		SDL_SetWindowMinimumSize(window,
		                         static_cast<int>(base_min_width * ui_scale + 0.5f),
		                         static_cast<int>(base_min_height * ui_scale + 0.5f));
	}

	ImGuiStyle &style = ImGui::GetStyle();
	style = ImGuiStyle();
	macemu_ui::ConfigureStyleGeometry(style, ui_scale);
	macemu_ui::ApplyPalette(style, theme);
	active_frames = 4;
}

ImGuiBackend::ImGuiBackend() : impl_(std::make_unique<Impl>()) {}

ImGuiBackend::~ImGuiBackend()
{
	Shutdown();
}

bool ImGuiBackend::Init(const ImGuiBackendConfig &cfg)
{
	if (impl_->sdlrenderer3_inited) {
		return true;
	}

	if (!SDL_WasInit(SDL_INIT_VIDEO)) {
#if defined(_WIN32) && defined(CHAMELEON_UNIFIED)
#ifdef SDL_HINT_WINDOWS_INTRESOURCE_ICON
		SDL_SetHint(SDL_HINT_WINDOWS_INTRESOURCE_ICON, "1");
#endif
#ifdef SDL_HINT_WINDOWS_INTRESOURCE_ICON_SMALL
		SDL_SetHint(SDL_HINT_WINDOWS_INTRESOURCE_ICON_SMALL, "1");
#endif
#endif
		if (!SDL_InitSubSystem(SDL_INIT_VIDEO)) {
			fprintf(stderr, "ImGuiBackend: SDL_InitSubSystem(VIDEO) failed: %s\n", SDL_GetError());
			return false;
		}
		impl_->owned_sdl_video = true;
	}

	const SDL_WindowFlags win_flags = SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY;
	impl_->window = SDL_CreateWindow(cfg.title ? cfg.title : "Preferences",
	                                 cfg.width, cfg.height, win_flags);
	if (!impl_->window) {
		fprintf(stderr, "ImGuiBackend: SDL_CreateWindow failed: %s\n", SDL_GetError());
		Shutdown();
		return false;
	}

	impl_->base_min_width = cfg.min_width;
	impl_->base_min_height = cfg.min_height;
	float init_ui_scale = impl_->ComputeUiScale();
	if (init_ui_scale > 1.01f) {
		SDL_SetWindowSize(impl_->window,
		                  static_cast<int>(cfg.width * init_ui_scale + 0.5f),
		                  static_cast<int>(cfg.height * init_ui_scale + 0.5f));
	}
	SDL_SetWindowPosition(impl_->window, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED);

	impl_->renderer = SDL_CreateRenderer(impl_->window, nullptr);
	if (!impl_->renderer) {
		fprintf(stderr, "ImGuiBackend: SDL_CreateRenderer failed: %s\n", SDL_GetError());
		Shutdown();
		return false;
	}
	impl_->vsync_enabled = SDL_SetRenderVSync(impl_->renderer, 1);

	IMGUI_CHECKVERSION();
	impl_->imgui_ctx = ImGui::CreateContext();
	ImGui::SetCurrentContext(impl_->imgui_ctx);

	ImGuiIO &io = ImGui::GetIO();
	io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
	if (cfg.ini_filename) {
		impl_->ini_filename = cfg.ini_filename;
		io.IniFilename = impl_->ini_filename.c_str();
	} else {
		impl_->ini_filename.clear();
		io.IniFilename = nullptr;
	}

	current_theme_ = ImGuiTheme::Dark;
	macemu_ui::LoadEmbeddedFont(io);
	impl_->RebuildFontsAndStyle(current_theme_);

	if (!ImGui_ImplSDL3_InitForSDLRenderer(impl_->window, impl_->renderer)) {
		fprintf(stderr, "ImGuiBackend: ImGui_ImplSDL3_InitForSDLRenderer failed\n");
		Shutdown();
		return false;
	}
	impl_->sdl3_inited = true;

	if (!ImGui_ImplSDLRenderer3_Init(impl_->renderer)) {
		fprintf(stderr, "ImGuiBackend: ImGui_ImplSDLRenderer3_Init failed\n");
		Shutdown();
		return false;
	}
	impl_->sdlrenderer3_inited = true;

	return true;
}

void ImGuiBackend::Shutdown()
{
	if (!impl_) {
		return;
	}

	if (impl_->imgui_ctx) {
		ImGui::SetCurrentContext(impl_->imgui_ctx);
		if (impl_->sdlrenderer3_inited) {
			ImGui_ImplSDLRenderer3_Shutdown();
			impl_->sdlrenderer3_inited = false;
		}
		if (impl_->sdl3_inited) {
			ImGui_ImplSDL3_Shutdown();
			impl_->sdl3_inited = false;
		}
		ImGui::DestroyContext(impl_->imgui_ctx);
		impl_->imgui_ctx = nullptr;
	}

	if (impl_->renderer) {
		SDL_DestroyRenderer(impl_->renderer);
		impl_->renderer = nullptr;
	}
	if (impl_->window) {
		SDL_DestroyWindow(impl_->window);
		impl_->window = nullptr;
	}
	if (impl_->owned_sdl_video) {
		SDL_QuitSubSystem(SDL_INIT_VIDEO);
		impl_->owned_sdl_video = false;
	} else if (SDL_WasInit(SDL_INIT_VIDEO)) {
		// Flush stale events from the destroyed prefs window before emulator video starts
		SDL_PumpEvents();
		SDL_FlushEvents(SDL_EVENT_FIRST, SDL_EVENT_LAST);
	}
	impl_->scale_dirty = false;
	impl_->active_frames = 4;
	impl_->dropped_paths.clear();
}

bool ImGuiBackend::PollEvents()
{
	const SDL_WindowID win_id = SDL_GetWindowID(impl_->window);
	SDL_Event ev;
	bool got_event = false;
	const bool mouse_down = (SDL_GetMouseState(nullptr, nullptr) != 0);
	if (impl_->active_frames > 0 || mouse_down) {
		if (impl_->active_frames > 0) {
			--impl_->active_frames;
		}
		got_event = SDL_PollEvent(&ev);
	} else {
		got_event = SDL_WaitEventTimeout(&ev, 100);
	}
	while (got_event) {
		impl_->active_frames = 4;
		ImGui_ImplSDL3_ProcessEvent(&ev);
		switch (ev.type) {
			case SDL_EVENT_QUIT:
				return false;
			case SDL_EVENT_WINDOW_CLOSE_REQUESTED:
				if (ev.window.windowID == win_id) {
					return false;
				}
				break;
			case SDL_EVENT_WINDOW_DISPLAY_SCALE_CHANGED:
				if (ev.window.windowID == win_id) {
					impl_->scale_dirty = true;
				}
				break;
			case SDL_EVENT_DROP_FILE:
				if (ev.drop.data) {
					impl_->dropped_paths.emplace_back(ev.drop.data);
				}
				break;
			default:
				break;
		}
		got_event = SDL_PollEvent(&ev);
	}
	return true;
}

void ImGuiBackend::BeginFrame()
{
	if (impl_->scale_dirty) {
		impl_->scale_dirty = false;
		impl_->RebuildFontsAndStyle(current_theme_);
	}
	ImGui_ImplSDLRenderer3_NewFrame();
	ImGui_ImplSDL3_NewFrame();
	ImGui::NewFrame();
}

void ImGuiBackend::EndFrame()
{
	ImGui::Render();
	ImGuiIO &io = ImGui::GetIO();
	const ImVec4 &bg = ImGui::GetStyle().Colors[ImGuiCol_WindowBg];
	SDL_SetRenderScale(impl_->renderer, io.DisplayFramebufferScale.x, io.DisplayFramebufferScale.y);
	SDL_SetRenderDrawColorFloat(impl_->renderer, bg.x, bg.y, bg.z, bg.w);
	SDL_RenderClear(impl_->renderer);
	ImGui_ImplSDLRenderer3_RenderDrawData(ImGui::GetDrawData(), impl_->renderer);
	SDL_RenderPresent(impl_->renderer);
	if (!impl_->vsync_enabled || (SDL_GetWindowFlags(impl_->window) & SDL_WINDOW_MINIMIZED)) {
		SDL_Delay(16);
	}
}

std::vector<std::string> ImGuiBackend::TakeDroppedPaths()
{
	std::vector<std::string> out;
	out.swap(impl_->dropped_paths);
	return out;
}

void *ImGuiBackend::GetNativeWindowHandle() const
{
	return impl_ ? impl_->window : nullptr;
}

void ImGuiBackend::SetWindowTitle(const char *title)
{
	if (impl_ && impl_->window && title) {
		SDL_SetWindowTitle(impl_->window, title);
	}
}

void ImGuiBackend::ApplyTheme(ImGuiTheme theme)
{
	current_theme_ = theme;
	if (!impl_ || !impl_->imgui_ctx) {
		return;
	}
	ImGui::SetCurrentContext(impl_->imgui_ctx);
	macemu_ui::ApplyPalette(ImGui::GetStyle(), theme);
}

bool ImGuiBackend::IsSystemDarkTheme() const
{
	SDL_SystemTheme sys_theme = SDL_GetSystemTheme();
	return sys_theme != SDL_SYSTEM_THEME_LIGHT;
}
