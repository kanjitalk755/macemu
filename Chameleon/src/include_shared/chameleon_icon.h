// chameleon_icon.h - Dynamic app/window icon switching for Chameleon VM processes
// SPDX-License-Identifier: GPL-2.0-or-later

#ifndef CHAMELEON_ICON_H
#define CHAMELEON_ICON_H

struct SDL_Window;

// Apply the active VM architecture icon (SheepShaver for PPC, Basilisk II for 68k)
// to the macOS Dock (NSApplication) and/or SDL window (Linux/Windows).
void ChameleonApplyVmWindowIcon(SDL_Window *window, bool is_ppc);

#ifdef __APPLE__
// Sets the macOS Dock icon directly via AppKit (full-resolution .icns from bundle
// Resources, falling back to embedded 64x64 RGBA data if run outside an .app bundle).
void ChameleonSetMacOSDockIcon(bool is_ppc);
#endif

#endif // CHAMELEON_ICON_H
