// chameleon_icon.cpp - Cross-platform SDL window / macOS Dock icon switcher
// SPDX-License-Identifier: GPL-2.0-or-later

#include "sysdeps.h"
#include "chameleon_icon.h"

#ifndef __APPLE__
#include "chameleon_icon_data.h"
#include "my_sdl.h"
#endif

void ChameleonApplyVmWindowIcon(SDL_Window *window, bool is_ppc)
{
#ifdef __APPLE__
	(void)window;
	ChameleonSetMacOSDockIcon(is_ppc);
#else
	if (!window) {
		return;
	}
	const unsigned char *pixels = is_ppc ? kSheepShaverIconRGBA : kBasiliskIIIconRGBA;
#ifdef USE_SDL3
	SDL_Surface *surf = SDL_CreateSurfaceFrom(
		CHAMELEON_ICON_WIDTH,
		CHAMELEON_ICON_HEIGHT,
		SDL_PIXELFORMAT_RGBA32,
		const_cast<unsigned char *>(pixels),
		CHAMELEON_ICON_WIDTH * 4);
	if (surf) {
		SDL_SetWindowIcon(window, surf);
		SDL_DestroySurface(surf);
	}
#else
	SDL_Surface *surf = SDL_CreateRGBSurfaceWithFormatFrom(
		const_cast<unsigned char *>(pixels),
		CHAMELEON_ICON_WIDTH,
		CHAMELEON_ICON_HEIGHT,
		32,
		CHAMELEON_ICON_WIDTH * 4,
		SDL_PIXELFORMAT_RGBA32);
	if (surf) {
		SDL_SetWindowIcon(window, surf);
		SDL_FreeSurface(surf);
	}
#endif
#endif
}
