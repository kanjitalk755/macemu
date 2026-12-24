// emu_runtime.cpp - Global runtime state & shared platform helpers for Chameleon
// SPDX-License-Identifier: GPL-2.0-or-later

#include "sysdeps.h"

#include <cstdio>

#include "my_sdl.h"
#ifdef _WIN32
#if !SDL_VERSION_ATLEAST(3, 0, 0)
#include <SDL_mutex.h>
#include <SDL_syswm.h>
#endif
#include "user_strings_windows.h"
#endif
#include "emu_mode.h"
#include "emu_runtime.h"
#include "main.h"
#include "serial.h"
#include "user_strings.h"

EmuArch g_emu_arch = EmuArch::M68k;
EmuRuntime g_emu = {};

// Shared globals referenced by platform drivers
SERDPort *the_serd_port[2] = {NULL, NULL};

#ifdef _WIN32
struct B2_mutex {
	B2_mutex() { m = SDL_CreateMutex(); }
	~B2_mutex() { if (m) SDL_DestroyMutex(m); }
#if SDL_VERSION_ATLEAST(3, 0, 0)
	SDL_Mutex *m;
#else
	SDL_mutex *m;
#endif
};

B2_mutex *B2_create_mutex(void)
{
	return new B2_mutex;
}

void B2_lock_mutex(B2_mutex *mutex)
{
	if (mutex)
		SDL_LockMutex(mutex->m);
}

void B2_unlock_mutex(B2_mutex *mutex)
{
	if (mutex)
		SDL_UnlockMutex(mutex->m);
}

void B2_delete_mutex(B2_mutex *mutex)
{
	delete mutex;
}

extern SDL_Window *sdl_window;
namespace ss {
extern SDL_Window *sdl_window;
}

HWND GetMainWindowHandle(void)
{
	SDL_Window *win = IsPPCMode() ? ss::sdl_window : ::sdl_window;
	if (!win) {
		return NULL;
	}
#if SDL_VERSION_ATLEAST(3, 0, 0)
	SDL_PropertiesID props = SDL_GetWindowProperties(win);
	return (HWND)SDL_GetPointerProperty(props, SDL_PROP_WINDOW_WIN32_HWND_POINTER, NULL);
#else
	SDL_SysWMinfo wmInfo;
	SDL_VERSION(&wmInfo.version);
	return SDL_GetWindowWMInfo(win, &wmInfo) ? wmInfo.info.win.window : NULL;
#endif
}

void enqueue_packet(const uint8 *buf, int sz)
{
	if (g_emu.slirp_output) {
		g_emu.slirp_output(buf, sz);
	}
}
#endif // _WIN32

void SerialInterrupt(void)
{
	if (g_emu.serial_interrupt) {
		g_emu.serial_interrupt();
	}
}

// Slirp C callbacks dispatched to the active core's ether_unix
extern "C" int slirp_can_output(void)
{
	return 1;
}

extern "C" void slirp_output(const uint8 *pkt, int pkt_len)
{
	if (g_emu.slirp_output) {
		g_emu.slirp_output(pkt, pkt_len);
	}
}

/*
 *  Alerts
 */
void ErrorAlert(const char *text)
{
	printf(GetString(STR_SHELL_ERROR_PREFIX), text);
#if defined(USE_SDL) && defined(USE_SDL_VIDEO)
#if SDL_VERSION_ATLEAST(2, 0, 0)
	if (g_emu.video_quit_fullscreen) {
		g_emu.video_quit_fullscreen();
	}
	SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, GetString(STR_ERROR_ALERT_TITLE), text, NULL);
#endif
#endif
}

void ErrorAlert(int string_id)
{
	ErrorAlert(GetString(string_id));
}

#ifdef _WIN32
void ErrorAlert(const wchar_t *text)
{
	if (g_emu.video_quit_fullscreen) {
		g_emu.video_quit_fullscreen();
	}
	MessageBoxW(GetMainWindowHandle(), text, GetStringW(STR_ERROR_ALERT_TITLE).get(), MB_OK | MB_ICONSTOP);
}
#endif

void WarningAlert(const char *text)
{
	printf(GetString(STR_SHELL_WARNING_PREFIX), text);
#if defined(USE_SDL) && defined(USE_SDL_VIDEO)
#if SDL_VERSION_ATLEAST(2, 0, 0)
	SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_WARNING, GetString(STR_WARNING_ALERT_TITLE), text, NULL);
#endif
#endif
}

void WarningAlert(int string_id)
{
	WarningAlert(GetString(string_id));
}

#ifdef _WIN32
void WarningAlert(const wchar_t *text)
{
	MessageBoxW(GetMainWindowHandle(), text, GetStringW(STR_WARNING_ALERT_TITLE).get(), MB_OK | MB_ICONINFORMATION);
}
#endif

bool ChoiceAlert(const char *text, const char *pos, const char *neg)
{
	printf(GetString(STR_SHELL_WARNING_PREFIX), text);
	return false;
}
