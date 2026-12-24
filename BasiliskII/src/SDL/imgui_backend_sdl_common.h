/*
 *  imgui_backend_sdl_common.h - Shared SDL2/SDL3 + SDL_Renderer backend for Dear ImGui UI
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */

#ifndef IMGUI_BACKEND_SDL_COMMON_H
#define IMGUI_BACKEND_SDL_COMMON_H

#ifndef MACEMU_IMGUI_SDL3
#error "Define MACEMU_IMGUI_SDL3 to 0 (SDL2) or 1 (SDL3) before including imgui_backend_sdl_common.h"
#endif

#include "imgui_backend.h"
#define MACEMU_UI_LOAD_EMBEDDED_FONT
#include "imgui_style.h"

#include "imgui.h"
#if MACEMU_IMGUI_SDL3
#include <SDL3/SDL.h>
#include "imgui_impl_sdl3.h"
#include "imgui_impl_sdlrenderer3.h"
#else
#if defined(__has_include)
#  if __has_include(<SDL2/SDL.h>)
#    include <SDL2/SDL.h>
#  else
#    include <SDL.h>
#  endif
#else
#  include <SDL2/SDL.h>
#endif
#include "imgui_impl_sdl2.h"
#include "imgui_impl_sdlrenderer2.h"
#endif

#include <cstdio>
#if !MACEMU_IMGUI_SDL3
#include <cstring>
#ifdef _WIN32
#  ifndef WIN32_LEAN_AND_MEAN
#    define WIN32_LEAN_AND_MEAN
#  endif
#  include <windows.h>
#endif
#endif

struct ImGuiBackend::Impl {
	SDL_Window *window = nullptr;
	SDL_Renderer *renderer = nullptr;
	ImGuiContext *imgui_ctx = nullptr;
	bool owned_sdl_video = false;
	bool sdl_inited = false;
	bool sdlrenderer_inited = false;
	bool vsync_enabled = false;
#if MACEMU_IMGUI_SDL3
	bool scale_dirty = false;
	int base_min_width = 0;
	int base_min_height = 0;
#endif
	int active_frames = 4;
	std::string ini_filename;
	std::vector<std::string> dropped_paths;

#if MACEMU_IMGUI_SDL3
	float ComputeUiScale() const;
	void RebuildFontsAndStyle(ImGuiTheme theme);
#endif
};

#if MACEMU_IMGUI_SDL3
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
#endif

ImGuiBackend::ImGuiBackend() : impl_(std::make_unique<Impl>()) {}

ImGuiBackend::~ImGuiBackend()
{
	Shutdown();
}

bool ImGuiBackend::Init(const ImGuiBackendConfig &cfg)
{
	if (impl_->sdlrenderer_inited) {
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
#if MACEMU_IMGUI_SDL3
		if (!SDL_InitSubSystem(SDL_INIT_VIDEO)) {
			fprintf(stderr, "ImGuiBackend: SDL_InitSubSystem(VIDEO) failed: %s\n", SDL_GetError());
			return false;
		}
#else
		if (SDL_InitSubSystem(SDL_INIT_VIDEO) != 0) {
			fprintf(stderr, "ImGuiBackend(SDL2): SDL_InitSubSystem(VIDEO) failed: %s\n", SDL_GetError());
			return false;
		}
#endif
		impl_->owned_sdl_video = true;
	}

#if MACEMU_IMGUI_SDL3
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
#else
	const Uint32 win_flags = SDL_WINDOW_RESIZABLE | SDL_WINDOW_ALLOW_HIGHDPI;
	impl_->window = SDL_CreateWindow(cfg.title ? cfg.title : "Preferences",
	                                 SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
	                                 cfg.width, cfg.height, win_flags);
	if (!impl_->window) {
		fprintf(stderr, "ImGuiBackend(SDL2): SDL_CreateWindow failed: %s\n", SDL_GetError());
		Shutdown();
		return false;
	}

	if (cfg.min_width > 0 && cfg.min_height > 0) {
		SDL_SetWindowMinimumSize(impl_->window, cfg.min_width, cfg.min_height);
	}

	impl_->renderer = SDL_CreateRenderer(impl_->window, -1,
	                                     SDL_RENDERER_PRESENTVSYNC | SDL_RENDERER_ACCELERATED);
	if (impl_->renderer) {
		impl_->vsync_enabled = true;
	} else {
		impl_->renderer = SDL_CreateRenderer(impl_->window, -1, SDL_RENDERER_SOFTWARE);
		impl_->vsync_enabled = false;
	}
	if (!impl_->renderer) {
		fprintf(stderr, "ImGuiBackend(SDL2): SDL_CreateRenderer failed: %s\n", SDL_GetError());
		Shutdown();
		return false;
	}
#endif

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
#if MACEMU_IMGUI_SDL3
	impl_->RebuildFontsAndStyle(current_theme_);

	if (!ImGui_ImplSDL3_InitForSDLRenderer(impl_->window, impl_->renderer)) {
		fprintf(stderr, "ImGuiBackend: ImGui_ImplSDL3_InitForSDLRenderer failed\n");
		Shutdown();
		return false;
	}
	impl_->sdl_inited = true;

	if (!ImGui_ImplSDLRenderer3_Init(impl_->renderer)) {
		fprintf(stderr, "ImGuiBackend: ImGui_ImplSDLRenderer3_Init failed\n");
		Shutdown();
		return false;
	}
	impl_->sdlrenderer_inited = true;
#else
	ImGuiStyle &style = ImGui::GetStyle();
	style = ImGuiStyle();
	macemu_ui::ConfigureStyleGeometry(style, 1.0f);
	macemu_ui::ApplyPalette(style, current_theme_);
	impl_->active_frames = 4;

	if (!ImGui_ImplSDL2_InitForSDLRenderer(impl_->window, impl_->renderer)) {
		fprintf(stderr, "ImGuiBackend(SDL2): ImGui_ImplSDL2_InitForSDLRenderer failed\n");
		Shutdown();
		return false;
	}
	impl_->sdl_inited = true;

	if (!ImGui_ImplSDLRenderer2_Init(impl_->renderer)) {
		fprintf(stderr, "ImGuiBackend(SDL2): ImGui_ImplSDLRenderer2_Init failed\n");
		Shutdown();
		return false;
	}
	impl_->sdlrenderer_inited = true;
#endif

	return true;
}

void ImGuiBackend::Shutdown()
{
	if (!impl_) {
		return;
	}

	if (impl_->imgui_ctx) {
		ImGui::SetCurrentContext(impl_->imgui_ctx);
		if (impl_->sdlrenderer_inited) {
#if MACEMU_IMGUI_SDL3
			ImGui_ImplSDLRenderer3_Shutdown();
#else
			ImGui_ImplSDLRenderer2_Shutdown();
#endif
			impl_->sdlrenderer_inited = false;
		}
		if (impl_->sdl_inited) {
#if MACEMU_IMGUI_SDL3
			ImGui_ImplSDL3_Shutdown();
#else
			ImGui_ImplSDL2_Shutdown();
#endif
			impl_->sdl_inited = false;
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
#if MACEMU_IMGUI_SDL3
		SDL_FlushEvents(SDL_EVENT_FIRST, SDL_EVENT_LAST);
#else
		SDL_FlushEvents(SDL_FIRSTEVENT, SDL_LASTEVENT);
#endif
	}
#if MACEMU_IMGUI_SDL3
	impl_->scale_dirty = false;
#endif
	impl_->active_frames = 4;
	impl_->dropped_paths.clear();
}

bool ImGuiBackend::PollEvents()
{
#if MACEMU_IMGUI_SDL3
	const SDL_WindowID win_id = SDL_GetWindowID(impl_->window);
#else
	const Uint32 win_id = SDL_GetWindowID(impl_->window);
#endif
	SDL_Event ev;
	bool got_event = false;
	const bool mouse_down = (SDL_GetMouseState(nullptr, nullptr) != 0);
	if (impl_->active_frames > 0 || mouse_down) {
		if (impl_->active_frames > 0) {
			--impl_->active_frames;
		}
		got_event = (SDL_PollEvent(&ev) != 0);
	} else {
		got_event = (SDL_WaitEventTimeout(&ev, 100) != 0);
	}
	while (got_event) {
		impl_->active_frames = 4;
#if MACEMU_IMGUI_SDL3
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
#else
		ImGui_ImplSDL2_ProcessEvent(&ev);
		switch (ev.type) {
		case SDL_QUIT:
			return false;
		case SDL_WINDOWEVENT:
			if (ev.window.windowID == win_id && ev.window.event == SDL_WINDOWEVENT_CLOSE) {
				return false;
			}
			break;
		case SDL_DROPFILE:
			if (ev.drop.file) {
				impl_->dropped_paths.emplace_back(ev.drop.file);
				SDL_free(ev.drop.file);
			}
			break;
		default:
			break;
		}
#endif
		got_event = (SDL_PollEvent(&ev) != 0);
	}
	return true;
}

void ImGuiBackend::BeginFrame()
{
#if MACEMU_IMGUI_SDL3
	if (impl_->scale_dirty) {
		impl_->scale_dirty = false;
		impl_->RebuildFontsAndStyle(current_theme_);
	}
	ImGui_ImplSDLRenderer3_NewFrame();
	ImGui_ImplSDL3_NewFrame();
#else
	ImGui_ImplSDLRenderer2_NewFrame();
	ImGui_ImplSDL2_NewFrame();
#endif
	ImGui::NewFrame();
}

void ImGuiBackend::EndFrame()
{
	ImGui::Render();
	ImGuiIO &io = ImGui::GetIO();
	const ImVec4 &bg = ImGui::GetStyle().Colors[ImGuiCol_WindowBg];
#if MACEMU_IMGUI_SDL3
	SDL_SetRenderScale(impl_->renderer, io.DisplayFramebufferScale.x, io.DisplayFramebufferScale.y);
	SDL_SetRenderDrawColorFloat(impl_->renderer, bg.x, bg.y, bg.z, bg.w);
	SDL_RenderClear(impl_->renderer);
	ImGui_ImplSDLRenderer3_RenderDrawData(ImGui::GetDrawData(), impl_->renderer);
#else
	SDL_RenderSetScale(impl_->renderer, io.DisplayFramebufferScale.x, io.DisplayFramebufferScale.y);
	SDL_SetRenderDrawColor(impl_->renderer,
	                       static_cast<Uint8>(bg.x * 255.0f),
	                       static_cast<Uint8>(bg.y * 255.0f),
	                       static_cast<Uint8>(bg.z * 255.0f),
	                       static_cast<Uint8>(bg.w * 255.0f));
	SDL_RenderClear(impl_->renderer);
	ImGui_ImplSDLRenderer2_RenderDrawData(ImGui::GetDrawData(), impl_->renderer);
#endif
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
#if MACEMU_IMGUI_SDL3
	SDL_SystemTheme sys_theme = SDL_GetSystemTheme();
	return sys_theme != SDL_SYSTEM_THEME_LIGHT;
#else
#ifdef _WIN32
	HKEY hkey = nullptr;
	if (RegOpenKeyExA(HKEY_CURRENT_USER,
	                  "Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
	                  0, KEY_READ, &hkey) == ERROR_SUCCESS) {
		DWORD type = 0;
		DWORD value = 1;
		DWORD size = sizeof(value);
		LONG res = RegQueryValueExA(hkey, "AppsUseLightTheme", nullptr, &type,
		                            reinterpret_cast<LPBYTE>(&value), &size);
		RegCloseKey(hkey);
		if (res == ERROR_SUCCESS && type == REG_DWORD) {
			return value == 0;
		}
	}
	return true;
#elif defined(__APPLE__)
	FILE *p = popen("defaults read -g AppleInterfaceStyle 2>/dev/null", "r");
	if (p) {
		char buf[32] = {};
		bool is_dark = (fgets(buf, sizeof(buf), p) != nullptr && std::strstr(buf, "Dark") != nullptr);
		pclose(p);
		return is_dark;
	}
	return true;
#else
	return true;
#endif
#endif
}

#endif // IMGUI_BACKEND_SDL_COMMON_H
