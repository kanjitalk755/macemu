// imgui_backend_sdl1.cpp - SDL 1.2 + OpenGL 1.1/2.0 backend for Dear ImGui UI
// SPDX-License-Identifier: GPL-2.0-or-later

#include "imgui_backend.h"
#define MACEMU_UI_LOAD_EMBEDDED_FONT
#include "imgui_style.h"

#if defined(__has_include)
#  if __has_include(<SDL.h>)
#    include <SDL.h>
#  else
#    include <SDL/SDL.h>
#  endif
#else
#  include <SDL.h>
#endif

#if defined(__APPLE__)
#  include <OpenGL/gl.h>
#elif defined(_WIN32)
#  ifndef WIN32_LEAN_AND_MEAN
#    define WIN32_LEAN_AND_MEAN
#  endif
#  include <windows.h>
#  include <GL/gl.h>
#else
#  include <GL/gl.h>
#endif

#include "imgui.h"

#include <cfloat>
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace {

#ifdef __APPLE__
void SetMacOSClipboardText(ImGuiContext *, const char *text)
{
	if (!text) {
		return;
	}
	FILE *p = popen("/usr/bin/pbcopy", "w");
	if (p) {
		std::fwrite(text, 1, std::strlen(text), p);
		pclose(p);
	}
}

const char *GetMacOSClipboardText(ImGuiContext *)
{
	static std::string clipboard;
	clipboard.clear();
	FILE *p = popen("/usr/bin/pbpaste", "r");
	if (!p) {
		return nullptr;
	}
	char buf[1024];
	size_t n = 0;
	while ((n = std::fread(buf, 1, sizeof(buf), p)) > 0) {
		clipboard.append(buf, n);
	}
	pclose(p);
	return clipboard.c_str();
}
#endif

ImGuiKey Sdl1KeyToImGuiKey(SDLKey key)
{
	if (key >= SDLK_a && key <= SDLK_z) {
		return static_cast<ImGuiKey>(ImGuiKey_A + (key - SDLK_a));
	}
	if (key >= SDLK_0 && key <= SDLK_9) {
		return static_cast<ImGuiKey>(ImGuiKey_0 + (key - SDLK_0));
	}
	if (key >= SDLK_F1 && key <= SDLK_F12) {
		return static_cast<ImGuiKey>(ImGuiKey_F1 + (key - SDLK_F1));
	}
	if (key >= SDLK_KP0 && key <= SDLK_KP9) {
		return static_cast<ImGuiKey>(ImGuiKey_Keypad0 + (key - SDLK_KP0));
	}
	switch (key) {
		case SDLK_TAB:          return ImGuiKey_Tab;
		case SDLK_LEFT:         return ImGuiKey_LeftArrow;
		case SDLK_RIGHT:        return ImGuiKey_RightArrow;
		case SDLK_UP:           return ImGuiKey_UpArrow;
		case SDLK_DOWN:         return ImGuiKey_DownArrow;
		case SDLK_PAGEUP:       return ImGuiKey_PageUp;
		case SDLK_PAGEDOWN:     return ImGuiKey_PageDown;
		case SDLK_HOME:         return ImGuiKey_Home;
		case SDLK_END:          return ImGuiKey_End;
		case SDLK_INSERT:       return ImGuiKey_Insert;
		case SDLK_DELETE:       return ImGuiKey_Delete;
		case SDLK_BACKSPACE:    return ImGuiKey_Backspace;
		case SDLK_SPACE:        return ImGuiKey_Space;
		case SDLK_RETURN:       return ImGuiKey_Enter;
		case SDLK_ESCAPE:       return ImGuiKey_Escape;
		case SDLK_QUOTE:        return ImGuiKey_Apostrophe;
		case SDLK_COMMA:        return ImGuiKey_Comma;
		case SDLK_MINUS:        return ImGuiKey_Minus;
		case SDLK_PERIOD:       return ImGuiKey_Period;
		case SDLK_SLASH:        return ImGuiKey_Slash;
		case SDLK_SEMICOLON:    return ImGuiKey_Semicolon;
		case SDLK_EQUALS:       return ImGuiKey_Equal;
		case SDLK_LEFTBRACKET:  return ImGuiKey_LeftBracket;
		case SDLK_BACKSLASH:    return ImGuiKey_Backslash;
		case SDLK_RIGHTBRACKET: return ImGuiKey_RightBracket;
		case SDLK_BACKQUOTE:    return ImGuiKey_GraveAccent;
		case SDLK_CAPSLOCK:     return ImGuiKey_CapsLock;
		case SDLK_SCROLLOCK:    return ImGuiKey_ScrollLock;
		case SDLK_NUMLOCK:      return ImGuiKey_NumLock;
		case SDLK_PRINT:        return ImGuiKey_PrintScreen;
		case SDLK_PAUSE:        return ImGuiKey_Pause;
		case SDLK_KP_PERIOD:    return ImGuiKey_KeypadDecimal;
		case SDLK_KP_DIVIDE:    return ImGuiKey_KeypadDivide;
		case SDLK_KP_MULTIPLY:  return ImGuiKey_KeypadMultiply;
		case SDLK_KP_MINUS:     return ImGuiKey_KeypadSubtract;
		case SDLK_KP_PLUS:      return ImGuiKey_KeypadAdd;
		case SDLK_KP_ENTER:     return ImGuiKey_KeypadEnter;
		case SDLK_KP_EQUALS:    return ImGuiKey_KeypadEqual;
		case SDLK_LCTRL:        return ImGuiKey_LeftCtrl;
		case SDLK_LSHIFT:       return ImGuiKey_LeftShift;
		case SDLK_LALT:         return ImGuiKey_LeftAlt;
		case SDLK_LMETA:        return ImGuiKey_LeftSuper;
		case SDLK_LSUPER:       return ImGuiKey_LeftSuper;
		case SDLK_RCTRL:        return ImGuiKey_RightCtrl;
		case SDLK_RSHIFT:       return ImGuiKey_RightShift;
		case SDLK_RALT:         return ImGuiKey_RightAlt;
		case SDLK_RMETA:        return ImGuiKey_RightSuper;
		case SDLK_RSUPER:       return ImGuiKey_RightSuper;
		case SDLK_MENU:         return ImGuiKey_Menu;
		default:                return ImGuiKey_None;
	}
}

void UpdateKeyModifiers(ImGuiIO &io, SDLMod mod)
{
	io.AddKeyEvent(ImGuiMod_Ctrl,  (mod & KMOD_CTRL)  != 0);
	io.AddKeyEvent(ImGuiMod_Shift, (mod & KMOD_SHIFT) != 0);
	io.AddKeyEvent(ImGuiMod_Alt,   (mod & KMOD_ALT)   != 0);
	io.AddKeyEvent(ImGuiMod_Super, (mod & KMOD_META)  != 0);
}

// SDL 1.2 populates keysym.mod before toggling the current key's own modifier bit.
// Derive the post-event modifier mask so both fast shortcuts and Shift/Ctrl+Click work.
SDLMod EffectiveKeyMod(const SDL_keysym &ks, bool down)
{
	unsigned int mod = static_cast<unsigned int>(ks.mod);
	unsigned int bit = 0;
	switch (ks.sym) {
		case SDLK_LCTRL:  bit = KMOD_LCTRL;  break;
		case SDLK_RCTRL:  bit = KMOD_RCTRL;  break;
		case SDLK_LSHIFT: bit = KMOD_LSHIFT; break;
		case SDLK_RSHIFT: bit = KMOD_RSHIFT; break;
		case SDLK_LALT:   bit = KMOD_LALT;   break;
		case SDLK_RALT:   bit = KMOD_RALT;   break;
		case SDLK_LMETA:  bit = KMOD_LMETA;  break;
		case SDLK_RMETA:  bit = KMOD_RMETA;  break;
		default: break;
	}
	if (bit) {
		mod = down ? (mod | bit) : (mod & ~bit);
	}
	return static_cast<SDLMod>(mod);
}

} // namespace

struct ImGuiBackend::Impl {
	SDL_Surface *surface = nullptr;
	ImGuiContext *imgui_ctx = nullptr;
	GLuint font_texture = 0;
	bool owned_sdl_video = false;
	bool inited = false;
	bool vsync_enabled = false;
	bool fallback_video_mode = false;
	int prev_unicode = 0;
	int width = 900;
	int height = 640;
	int min_width = 0;
	int min_height = 0;
	Uint32 last_ticks = 0;
	Uint32 frame_start_ticks = 0;
	int active_frames = 4;
	std::string ini_filename;
#if SDL_BYTEORDER == SDL_BIG_ENDIAN
	std::vector<ImU32> swapped_colors;
#endif

	SDL_Surface *SetGlVideoMode(int w, int h)
	{
		const Uint32 video_flags = SDL_OPENGL | SDL_RESIZABLE;
		SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
#if SDL_VERSION_ATLEAST(1, 2, 10)
		SDL_GL_SetAttribute(SDL_GL_SWAP_CONTROL, 1);
#endif
		SDL_Surface *s = nullptr;
		if (!fallback_video_mode) {
			SDL_GL_SetAttribute(SDL_GL_RED_SIZE, 5);
			SDL_GL_SetAttribute(SDL_GL_GREEN_SIZE, 5);
			SDL_GL_SetAttribute(SDL_GL_BLUE_SIZE, 5);
			s = SDL_SetVideoMode(w, h, 32, video_flags);
		}
		if (!s) {
			SDL_GL_SetAttribute(SDL_GL_RED_SIZE, 0);
			SDL_GL_SetAttribute(SDL_GL_GREEN_SIZE, 0);
			SDL_GL_SetAttribute(SDL_GL_BLUE_SIZE, 0);
			s = SDL_SetVideoMode(w, h, 0, video_flags);
			if (s) {
				fallback_video_mode = true;
			}
		}
		if (s) {
			vsync_enabled = false;
#if SDL_VERSION_ATLEAST(1, 2, 10)
			int swap_ctrl = 0;
			if (SDL_GL_GetAttribute(SDL_GL_SWAP_CONTROL, &swap_ctrl) == 0 && swap_ctrl > 0) {
				vsync_enabled = true;
			}
#endif
		}
		return s;
	}

	bool CreateFontTexture()
	{
		ImGuiIO &io = ImGui::GetIO();
		unsigned char *alpha_pixels = nullptr;
		int tex_w = 0;
		int tex_h = 0;
		// Use Alpha8 and expand to [R,G,B,A] bytes explicitly so uploads are endian-independent.
		io.Fonts->GetTexDataAsAlpha8(&alpha_pixels, &tex_w, &tex_h);
		if (!alpha_pixels || tex_w <= 0 || tex_h <= 0) {
			return false;
		}

		const size_t pixel_count = static_cast<size_t>(tex_w) * static_cast<size_t>(tex_h);
		std::vector<unsigned char> rgba(pixel_count * 4u);
		for (size_t i = 0; i < pixel_count; ++i) {
			rgba[i * 4 + 0] = 255;
			rgba[i * 4 + 1] = 255;
			rgba[i * 4 + 2] = 255;
			rgba[i * 4 + 3] = alpha_pixels[i];
		}

		GLint last_texture = 0;
		glGetIntegerv(GL_TEXTURE_BINDING_2D, &last_texture);

		if (font_texture) {
			glDeleteTextures(1, &font_texture);
			font_texture = 0;
		}
		glGenTextures(1, &font_texture);
		if (font_texture == 0) {
			return false;
		}
		glBindTexture(GL_TEXTURE_2D, font_texture);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
		glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
		glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
		glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, tex_w, tex_h, 0, GL_RGBA, GL_UNSIGNED_BYTE, rgba.data());

		io.Fonts->SetTexID(static_cast<ImTextureID>(font_texture));
		glBindTexture(GL_TEXTURE_2D, static_cast<GLuint>(last_texture));
		return true;
	}

	void DestroyFontTexture()
	{
		if (font_texture) {
			if (surface) {
				glDeleteTextures(1, &font_texture);
			}
			font_texture = 0;
			if (imgui_ctx) {
				ImGui::GetIO().Fonts->SetTexID(0);
			}
		}
	}

	void RenderDrawData(ImDrawData *draw_data)
	{
		if (!draw_data) {
			return;
		}
		const int fb_width = static_cast<int>(draw_data->DisplaySize.x * draw_data->FramebufferScale.x);
		const int fb_height = static_cast<int>(draw_data->DisplaySize.y * draw_data->FramebufferScale.y);
		if (fb_width <= 0 || fb_height <= 0) {
			return;
		}

		glPushAttrib(GL_ENABLE_BIT | GL_COLOR_BUFFER_BIT | GL_TRANSFORM_BIT |
		             GL_TEXTURE_BIT | GL_LIGHTING_BIT | GL_POLYGON_BIT |
		             GL_VIEWPORT_BIT | GL_SCISSOR_BIT);
		glEnable(GL_BLEND);
		glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
		glDisable(GL_CULL_FACE);
		glDisable(GL_DEPTH_TEST);
		glDisable(GL_STENCIL_TEST);
		glDisable(GL_LIGHTING);
		glDisable(GL_COLOR_MATERIAL);
		glEnable(GL_SCISSOR_TEST);
		glEnableClientState(GL_VERTEX_ARRAY);
		glEnableClientState(GL_TEXTURE_COORD_ARRAY);
		glEnableClientState(GL_COLOR_ARRAY);
		glDisableClientState(GL_NORMAL_ARRAY);
		glEnable(GL_TEXTURE_2D);
		glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
		glShadeModel(GL_SMOOTH);
		glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_MODULATE);

		glViewport(0, 0, static_cast<GLsizei>(fb_width), static_cast<GLsizei>(fb_height));
		glMatrixMode(GL_PROJECTION);
		glPushMatrix();
		glLoadIdentity();
		glOrtho(draw_data->DisplayPos.x,
		        draw_data->DisplayPos.x + draw_data->DisplaySize.x,
		        draw_data->DisplayPos.y + draw_data->DisplaySize.y,
		        draw_data->DisplayPos.y,
		        -1.0, 1.0);
		glMatrixMode(GL_MODELVIEW);
		glPushMatrix();
		glLoadIdentity();

		const ImVec2 clip_off = draw_data->DisplayPos;
		const ImVec2 clip_scale = draw_data->FramebufferScale;

		for (int n = 0; n < draw_data->CmdListsCount; ++n) {
			const ImDrawList *cmd_list = draw_data->CmdLists[n];
			const ImDrawVert *vtx_buffer = cmd_list->VtxBuffer.Data;
			const ImDrawIdx *idx_buffer = cmd_list->IdxBuffer.Data;

			glVertexPointer(2, GL_FLOAT, sizeof(ImDrawVert),
			                reinterpret_cast<const GLvoid *>(reinterpret_cast<const char *>(vtx_buffer) + offsetof(ImDrawVert, pos)));
			glTexCoordPointer(2, GL_FLOAT, sizeof(ImDrawVert),
			                  reinterpret_cast<const GLvoid *>(reinterpret_cast<const char *>(vtx_buffer) + offsetof(ImDrawVert, uv)));

#if SDL_BYTEORDER == SDL_BIG_ENDIAN
			const int vtx_count = cmd_list->VtxBuffer.Size;
			swapped_colors.resize(static_cast<size_t>(vtx_count));
			for (int i = 0; i < vtx_count; ++i) {
				swapped_colors[static_cast<size_t>(i)] = SDL_Swap32(vtx_buffer[i].col);
			}
			glColorPointer(4, GL_UNSIGNED_BYTE, sizeof(ImU32), swapped_colors.data());
#else
			glColorPointer(4, GL_UNSIGNED_BYTE, sizeof(ImDrawVert),
			               reinterpret_cast<const GLvoid *>(reinterpret_cast<const char *>(vtx_buffer) + offsetof(ImDrawVert, col)));
#endif

			for (int cmd_i = 0; cmd_i < cmd_list->CmdBuffer.Size; ++cmd_i) {
				const ImDrawCmd *pcmd = &cmd_list->CmdBuffer[cmd_i];
				if (pcmd->UserCallback) {
					if (pcmd->UserCallback != ImDrawCallback_ResetRenderState) {
						pcmd->UserCallback(cmd_list, pcmd);
					}
				} else {
					ImVec2 clip_min((pcmd->ClipRect.x - clip_off.x) * clip_scale.x,
					                (pcmd->ClipRect.y - clip_off.y) * clip_scale.y);
					ImVec2 clip_max((pcmd->ClipRect.z - clip_off.x) * clip_scale.x,
					                (pcmd->ClipRect.w - clip_off.y) * clip_scale.y);
					if (clip_max.x <= clip_min.x || clip_max.y <= clip_min.y) {
						continue;
					}

					glScissor(static_cast<GLint>(clip_min.x),
					          static_cast<GLint>(fb_height - clip_max.y),
					          static_cast<GLsizei>(clip_max.x - clip_min.x),
					          static_cast<GLsizei>(clip_max.y - clip_min.y));

					glBindTexture(GL_TEXTURE_2D, static_cast<GLuint>(pcmd->GetTexID()));
					glDrawElements(GL_TRIANGLES,
					               static_cast<GLsizei>(pcmd->ElemCount),
					               sizeof(ImDrawIdx) == 2 ? GL_UNSIGNED_SHORT : GL_UNSIGNED_INT,
					               idx_buffer + pcmd->IdxOffset);
				}
			}
		}

		glDisableClientState(GL_COLOR_ARRAY);
		glDisableClientState(GL_TEXTURE_COORD_ARRAY);
		glDisableClientState(GL_VERTEX_ARRAY);
		glMatrixMode(GL_MODELVIEW);
		glPopMatrix();
		glMatrixMode(GL_PROJECTION);
		glPopMatrix();
		glPopAttrib();
	}
};

ImGuiBackend::ImGuiBackend() : impl_(std::make_unique<Impl>()) {}

ImGuiBackend::~ImGuiBackend()
{
	Shutdown();
}

bool ImGuiBackend::Init(const ImGuiBackendConfig &cfg)
{
	if (impl_->inited) {
		return true;
	}

	if (!SDL_WasInit(SDL_INIT_VIDEO)) {
		if (SDL_InitSubSystem(SDL_INIT_VIDEO) != 0) {
			fprintf(stderr, "ImGuiBackend(SDL1): SDL_InitSubSystem(VIDEO) failed: %s\n", SDL_GetError());
			return false;
		}
		impl_->owned_sdl_video = true;
	}

	impl_->width = cfg.width > 0 ? cfg.width : 900;
	impl_->height = cfg.height > 0 ? cfg.height : 640;
	impl_->min_width = cfg.min_width;
	impl_->min_height = cfg.min_height;

	impl_->surface = impl_->SetGlVideoMode(impl_->width, impl_->height);
	if (!impl_->surface) {
		fprintf(stderr, "ImGuiBackend(SDL1): SDL_SetVideoMode(SDL_OPENGL) failed: %s\n", SDL_GetError());
		Shutdown();
		return false;
	}

	const char *title = cfg.title ? cfg.title : "Preferences";
	SDL_WM_SetCaption(title, title);

	IMGUI_CHECKVERSION();
	impl_->imgui_ctx = ImGui::CreateContext();
	ImGui::SetCurrentContext(impl_->imgui_ctx);

	ImGuiIO &io = ImGui::GetIO();
	io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
	io.BackendPlatformName = "imgui_impl_sdl1";
	io.BackendRendererName = "imgui_impl_opengl2_sdl1";
#ifdef __APPLE__
	ImGuiPlatformIO &platform_io = ImGui::GetPlatformIO();
	platform_io.Platform_SetClipboardTextFn = SetMacOSClipboardText;
	platform_io.Platform_GetClipboardTextFn = GetMacOSClipboardText;
#endif
	if (cfg.ini_filename) {
		impl_->ini_filename = cfg.ini_filename;
		io.IniFilename = impl_->ini_filename.c_str();
	} else {
		impl_->ini_filename.clear();
		io.IniFilename = nullptr;
	}

	current_theme_ = ImGuiTheme::Dark;
	macemu_ui::LoadEmbeddedFont(io);
	ImGuiStyle &style = ImGui::GetStyle();
	style = ImGuiStyle();
	macemu_ui::ConfigureStyleGeometry(style, 1.0f);
	macemu_ui::ApplyPalette(style, current_theme_);

	if (!impl_->CreateFontTexture()) {
		fprintf(stderr, "ImGuiBackend(SDL1): failed to upload font texture\n");
		Shutdown();
		return false;
	}

	impl_->prev_unicode = SDL_EnableUNICODE(1);
	SDL_EnableKeyRepeat(SDL_DEFAULT_REPEAT_DELAY, SDL_DEFAULT_REPEAT_INTERVAL);
	impl_->last_ticks = SDL_GetTicks();
	impl_->active_frames = 4;
	impl_->inited = true;
	return true;
}

void ImGuiBackend::Shutdown()
{
	if (!impl_) {
		return;
	}

	if (impl_->imgui_ctx) {
		ImGui::SetCurrentContext(impl_->imgui_ctx);
		impl_->DestroyFontTexture();
		ImGui::DestroyContext(impl_->imgui_ctx);
		impl_->imgui_ctx = nullptr;
	}

	if (impl_->inited) {
		SDL_EnableUNICODE(impl_->prev_unicode);
		SDL_EnableKeyRepeat(0, 0);
		impl_->inited = false;
	}

	impl_->surface = nullptr;

	if (impl_->owned_sdl_video) {
		SDL_QuitSubSystem(SDL_INIT_VIDEO);
		impl_->owned_sdl_video = false;
	} else if (SDL_WasInit(SDL_INIT_VIDEO)) {
		SDL_Event ev;
		while (SDL_PollEvent(&ev)) {
		}
	}

	impl_->active_frames = 4;
}

bool ImGuiBackend::PollEvents()
{
	ImGuiIO &io = ImGui::GetIO();
	SDL_Event ev;
	bool got_event = false;
	const bool mouse_down = (SDL_GetMouseState(nullptr, nullptr) != 0);

	if (impl_->active_frames > 0 || mouse_down) {
		if (impl_->active_frames > 0) {
			--impl_->active_frames;
		}
		got_event = (SDL_PollEvent(&ev) != 0);
	} else {
		// Sleep in short slices up to ~100ms when idle so input wakes promptly
		// while keeping idle redraws at ~10 Hz (matching SDL_WaitEventTimeout(100)).
		const Uint32 wait_start = SDL_GetTicks();
		got_event = (SDL_PollEvent(&ev) != 0);
		while (!got_event && (SDL_GetTicks() - wait_start) < 100u) {
			SDL_Delay(16);
			got_event = (SDL_PollEvent(&ev) != 0);
		}
	}

	bool pending_resize = false;
	int pending_w = 0;
	int pending_h = 0;

	while (got_event) {
		impl_->active_frames = 4;
		switch (ev.type) {
			case SDL_QUIT:
				return false;

			case SDL_VIDEORESIZE:
				pending_resize = true;
				pending_w = ev.resize.w;
				pending_h = ev.resize.h;
				break;

			case SDL_MOUSEMOTION:
				io.AddMousePosEvent(static_cast<float>(ev.motion.x), static_cast<float>(ev.motion.y));
				break;

			case SDL_MOUSEBUTTONDOWN:
			case SDL_MOUSEBUTTONUP: {
				const bool down = (ev.type == SDL_MOUSEBUTTONDOWN);
				UpdateKeyModifiers(io, SDL_GetModState());
				io.AddMousePosEvent(static_cast<float>(ev.button.x), static_cast<float>(ev.button.y));
				if (ev.button.button == SDL_BUTTON_LEFT) {
					io.AddMouseButtonEvent(0, down);
				} else if (ev.button.button == SDL_BUTTON_RIGHT) {
					io.AddMouseButtonEvent(1, down);
				} else if (ev.button.button == SDL_BUTTON_MIDDLE) {
					io.AddMouseButtonEvent(2, down);
				} else if (down && ev.button.button == SDL_BUTTON_WHEELUP) {
					io.AddMouseWheelEvent(0.0f, 1.0f);
				} else if (down && ev.button.button == SDL_BUTTON_WHEELDOWN) {
					io.AddMouseWheelEvent(0.0f, -1.0f);
				}
				break;
			}

			case SDL_KEYDOWN:
			case SDL_KEYUP: {
				const bool down = (ev.type == SDL_KEYDOWN);
				const SDLMod mod = EffectiveKeyMod(ev.key.keysym, down);
#ifdef __APPLE__
				if (down && ev.key.keysym.sym == SDLK_q &&
				    (mod & KMOD_META) != 0 && (mod & (KMOD_SHIFT | KMOD_CTRL | KMOD_ALT)) == 0) {
					return false;
				}
#endif
				UpdateKeyModifiers(io, mod);
				const ImGuiKey key = Sdl1KeyToImGuiKey(ev.key.keysym.sym);
				if (key != ImGuiKey_None) {
					io.AddKeyEvent(key, down);
				}
				if (down) {
					const Uint16 ch = ev.key.keysym.unicode;
					const bool shortcut_mod = (mod & KMOD_META) != 0 ||
					                          ((mod & KMOD_CTRL) != 0 && (mod & KMOD_ALT) == 0);
					// Exclude C0/DEL and Unicode PUA (macOS Cocoa NSFunctionKey 0xF700..0xF8FF).
					if (!shortcut_mod && ch >= 0x20 && ch != 0x7F && (ch < 0xE000 || ch > 0xF8FF)) {
						io.AddInputCharacter(static_cast<unsigned int>(ch));
					}
				}
				break;
			}

			case SDL_ACTIVEEVENT:
				if (ev.active.state & SDL_APPINPUTFOCUS) {
					io.AddFocusEvent(ev.active.gain != 0);
				}
				if ((ev.active.state & SDL_APPMOUSEFOCUS) && ev.active.gain == 0) {
					io.AddMousePosEvent(-FLT_MAX, -FLT_MAX);
				}
				break;

			default:
				break;
		}
		got_event = (SDL_PollEvent(&ev) != 0);
	}

	if (pending_resize) {
		int w = pending_w;
		int h = pending_h;
		if (impl_->min_width > 0 && w < impl_->min_width) {
			w = impl_->min_width;
		}
		if (impl_->min_height > 0 && h < impl_->min_height) {
			h = impl_->min_height;
		}
		SDL_Surface *resized = impl_->SetGlVideoMode(w, h);
		if (resized) {
			impl_->surface = resized;
			impl_->width = resized->w;
			impl_->height = resized->h;
			if (!impl_->font_texture || !glIsTexture(impl_->font_texture)) {
				// Context may have been recreated; don't delete a stale ID.
				impl_->font_texture = 0;
				impl_->CreateFontTexture();
			}
		} else {
			impl_->surface = SDL_GetVideoSurface();
		}
	}
	return true;
}

void ImGuiBackend::BeginFrame()
{
	ImGuiIO &io = ImGui::GetIO();
	const int w = impl_->surface ? impl_->surface->w : impl_->width;
	const int h = impl_->surface ? impl_->surface->h : impl_->height;
	io.DisplaySize = ImVec2(static_cast<float>(w), static_cast<float>(h));
	io.DisplayFramebufferScale = ImVec2(1.0f, 1.0f);

	const Uint32 now = SDL_GetTicks();
	const Uint32 elapsed = now - impl_->last_ticks;
	impl_->last_ticks = now;
	impl_->frame_start_ticks = now;
	io.DeltaTime = elapsed > 0 ? (static_cast<float>(elapsed) / 1000.0f) : (1.0f / 60.0f);

	ImGui::NewFrame();
}

void ImGuiBackend::EndFrame()
{
	ImGui::Render();
	if (impl_->surface) {
		const ImVec4 &bg = ImGui::GetStyle().Colors[ImGuiCol_WindowBg];
		glClearColor(bg.x, bg.y, bg.z, bg.w);
		glClear(GL_COLOR_BUFFER_BIT);
		impl_->RenderDrawData(ImGui::GetDrawData());
		SDL_GL_SwapBuffers();
	}

	const bool minimized = (SDL_GetAppState() & SDL_APPACTIVE) == 0;
	if (!impl_->vsync_enabled || minimized) {
		const Uint32 frame_ms = SDL_GetTicks() - impl_->frame_start_ticks;
		if (frame_ms < 16u) {
			SDL_Delay(16u - frame_ms);
		}
	}
}

std::vector<std::string> ImGuiBackend::TakeDroppedPaths()
{
	return {};
}

void *ImGuiBackend::GetNativeWindowHandle() const
{
	return impl_ ? impl_->surface : nullptr;
}

void ImGuiBackend::SetWindowTitle(const char *title)
{
	if (title) {
		SDL_WM_SetCaption(title, title);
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
	return true;
}
