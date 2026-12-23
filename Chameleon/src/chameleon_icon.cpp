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
	const unsigned char *pixels = is_ppc ? kSheepShaverIconRGBA : kBasiliskIIIconRGBA;
#if !defined(USE_SDL3) && !SDL_VERSION_ATLEAST(2, 0, 0)
	(void)window;
#if SDL_BYTEORDER == SDL_BIG_ENDIAN
	const Uint32 rmask = 0xff000000, gmask = 0x00ff0000, bmask = 0x0000ff00, amask = 0x000000ff;
#else
	const Uint32 rmask = 0x000000ff, gmask = 0x0000ff00, bmask = 0x00ff0000, amask = 0xff000000;
#endif
	SDL_Surface *surf = SDL_CreateRGBSurfaceFrom(
		const_cast<unsigned char *>(pixels),
		CHAMELEON_ICON_WIDTH,
		CHAMELEON_ICON_HEIGHT,
		32,
		CHAMELEON_ICON_WIDTH * 4,
		rmask, gmask, bmask, amask);
	if (surf) {
		SDL_WM_SetIcon(surf, NULL);
		SDL_FreeSurface(surf);
	}
#else
	if (!window) {
		return;
	}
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
#endif
}
