// emu_runtime.cpp - Global runtime state & shared platform helpers for Chameleon
// SPDX-License-Identifier: GPL-2.0-or-later

#include "sysdeps.h"

#include <cstdio>

#include "my_sdl.h"
#include "emu_mode.h"
#include "emu_runtime.h"
#include "main.h"
#include "serial.h"
#include "user_strings.h"

EmuArch g_emu_arch = EmuArch::M68k;
EmuRuntime g_emu = {};

// Shared globals referenced by platform drivers
SERDPort *the_serd_port[2] = {NULL, NULL};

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

bool ChoiceAlert(const char *text, const char *pos, const char *neg)
{
	printf(GetString(STR_SHELL_WARNING_PREFIX), text);
	return false;
}
