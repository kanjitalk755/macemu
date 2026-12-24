// video_sdl2_gfxaccel.h - Optional gfxaccel hooks for SDL2 video driver
// (C) 2026 Sierra Burkhart (sierra760) and RandoOnSteam
// SPDX-License-Identifier: GPL-2.0-or-later

#ifndef VIDEO_SDL2_GFXACCEL_H
#define VIDEO_SDL2_GFXACCEL_H

#if defined(ENABLE_GFXACCEL) && defined(SHEEPSHAVER)

SS_NS_END
#include <algorithm>
#include "gfx_compositor.h"
#include "display_mode_controller.h"
SS_NS_BEGIN

// Persistent 80 MB framebuffer so the guest base stays stable across mode switches
// on platforms without vm_acquire_reserved().
static void *gfxaccel_fb_aperture = VM_MAP_FAILED;
static const uint32 gfxaccel_fb_aperture_size = 80 * 1024 * 1024;

static inline void *gfxaccel_sdl_acquire_fb(uint32 size)
{
	if (size > gfxaccel_fb_aperture_size) {
		return VM_MAP_FAILED;
	}
	if (gfxaccel_fb_aperture == VM_MAP_FAILED) {
		gfxaccel_fb_aperture = vm_acquire(gfxaccel_fb_aperture_size, VM_MAP_DEFAULT | VM_MAP_32BIT);
	}
	return gfxaccel_fb_aperture;
}

static inline bool gfxaccel_sdl_owns_fb(void *fb)
{
	return fb != VM_MAP_FAILED && fb == gfxaccel_fb_aperture;
}

static inline void gfxaccel_sdl_free_fb_aperture(void)
{
	if (gfxaccel_fb_aperture != VM_MAP_FAILED) {
		vm_release(gfxaccel_fb_aperture, gfxaccel_fb_aperture_size);
		gfxaccel_fb_aperture = VM_MAP_FAILED;
	}
}

static inline bool gfxaccel_sdl_uses_compositor(void)
{
	return true;
}

static inline void gfxaccel_sdl_shutdown(void)
{
	GfxCompositorShutdown();
}

static inline Uint32 gfxaccel_sdl_window_flags(void)
{
	GfxAccelSetGLAttributes();
	return SDL_WINDOW_OPENGL;
}

static inline bool gfxaccel_sdl_resize_window(SDL_Window *win, Uint32 old_flags,
                                              Uint32 new_flags, Uint32 flags_mask,
                                              int new_w, int new_h)
{
	if ((old_flags & flags_mask) != (new_flags & flags_mask)) {
		SDL_SetWindowFullscreen(win, new_flags & SDL_WINDOW_FULLSCREEN_DESKTOP);
	}
	if (!(new_flags & SDL_WINDOW_FULLSCREEN_DESKTOP)) {
		int old_w = 0, old_h = 0;
		int old_x = 0, old_y = 0;
		SDL_GetWindowSize(win, &old_w, &old_h);
		SDL_GetWindowPosition(win, &old_x, &old_y);
		SDL_SetWindowSize(win, new_w, new_h);
		if (!(old_flags & SDL_WINDOW_FULLSCREEN) && (old_w != new_w || old_h != new_h)) {
			int new_x = old_x + (old_w - new_w) / 2;
			int new_y = old_y + (old_h - new_h) / 2;
			SDL_Rect usable;
			int disp = SDL_GetWindowDisplayIndex(win);
			if (disp >= 0 && SDL_GetDisplayUsableBounds(disp, &usable) == 0) {
				int top_border = 0;
				SDL_GetWindowBordersSize(win, &top_border, NULL, NULL, NULL);
				int min_y = usable.y + top_border;
				if (new_y < min_y) {
					new_y = min_y;
				}
			}
			SDL_SetWindowPosition(win, new_x, new_y);
		}
	}
	return true;
}

static inline void gfxaccel_sdl_dmc_mode_from_vmodes(int idx, DMCModeDesc *out)
{
	out->width = (uint32_t)VModes[idx].viXsize;
	out->height = (uint32_t)VModes[idx].viYsize;
	out->depth = (uint32_t)PixelDepthForDepthMode((int)VModes[idx].viAppleMode, 8);
	out->row_bytes = (uint32_t)VModes[idx].viRowBytes;
	out->pitch = (out->depth < 8) ? out->width : out->row_bytes;
	out->vbl_usec = 0;
	out->screen_base_mac = 0;
	out->screen_base_host = NULL;
}

static inline void gfxaccel_sdl_on_mode_init(int w, int h, int depth, int row_bytes,
                                             int pitch, void *buf)
{
	if (!dmc_current_snapshot()) {
		DMCModeDesc initial = {};
		initial.width = (uint32_t)w;
		initial.height = (uint32_t)h;
		initial.depth = (uint32_t)PixelDepthForDepthMode(depth, 8);
		initial.row_bytes = (uint32_t)row_bytes;
		initial.pitch = (uint32_t)(pitch >= row_bytes ? pitch : row_bytes);
		initial.screen_base_mac = screen_base;
		initial.screen_base_host = screen_base ? Mac2HostAddr(screen_base) : NULL;
		int32_t dmc_err = dmc_create(&initial);
		if (dmc_err != kDMCNoErr) {
			bug("[DMC] dmc_create failed (err=%d)\n", (int)dmc_err);
		}
	}
	int rc = GfxCompositorResize(w, h, depth, row_bytes, buf);
	if (rc != 0) {
		bug("[compositor] init/resize failed (err=%d) for %dx%d depth=%d\n",
		    rc, w, h, depth);
	}
}

static inline bool gfxaccel_sdl_skip_mode(int w, int h, int default_w, int default_h)
{
	return w == default_w && h == default_h;
}

static inline bool gfxaccel_sdl_present(void)
{
	GfxCompositorPresent();
	return true;
}

static inline void gfxaccel_sdl_update_palette(const uint8 *pal, int num_in)
{
	GfxCompositorUpdatePalette(pal, num_in);
}

static inline void gfxaccel_sdl_map_mouse(SDL_Window *win, int guest_w, int guest_h,
                                          int *x, int *y)
{
	int win_w = 0, win_h = 0;
	if (win) {
		SDL_GetWindowSize(win, &win_w, &win_h);
	}
	int left = 0, top = 0, width = 0, height = 0;
	GfxAccelAspectFitRect(win_w, win_h, guest_w, guest_h, &left, &top, &width, &height);
	if (width <= 0 || height <= 0) {
		return;
	}
	int mx = (int)((float)(*x - left) * guest_w / width);
	int my = (int)((float)(*y - top) * guest_h / height);
	*x = guest_w > 0 ? std::max(0, std::min(guest_w - 1, mx)) : mx;
	*y = guest_h > 0 ? std::max(0, std::min(guest_h - 1, my)) : my;
}

static inline void gfxaccel_sdl_mode_switch_suspend(void)
{
	GfxCompositorScreenPublishSuspend();
}

static inline void gfxaccel_sdl_mode_switch_resume(void)
{
	GfxCompositorScreenPublishResume();
}

static inline bool gfxaccel_sdl_mode_switch_prepare(int mode_idx)
{
	DMCModeDesc new_mode;
	gfxaccel_sdl_dmc_mode_from_vmodes(mode_idx, &new_mode);
	int32_t err = dmc_prepare_mode_switch(&new_mode);
	if (err != kDMCNoErr) {
		bug("[DMC] dmc_prepare_mode_switch failed (err=%d)\n", (int)err);
		return false;
	}
	return true;
}

static inline bool gfxaccel_sdl_mode_switch_commit(int mode_idx, uint32 screen_base_mac)
{
	DMCModeDesc bound_mode;
	gfxaccel_sdl_dmc_mode_from_vmodes(mode_idx, &bound_mode);
	bound_mode.screen_base_mac = screen_base_mac;
	bound_mode.screen_base_host = screen_base_mac ? Mac2HostAddr(screen_base_mac) : NULL;
	if (!bound_mode.screen_base_mac || !bound_mode.screen_base_host) {
		(void)dmc_cancel_prepared_mode_switch();
		return false;
	}
	int32_t err = dmc_request_mode_switch(&bound_mode);
	if (err != kDMCNoErr) {
		bug("[DMC] dmc_request_mode_switch failed (err=%d) for %dx%d\n",
		    (int)err, (int)bound_mode.width, (int)bound_mode.height);
		return false;
	}
	return true;
}

#else // !ENABLE_GFXACCEL

static inline void *gfxaccel_sdl_acquire_fb(uint32)
{
	return VM_MAP_FAILED;
}
static inline bool gfxaccel_sdl_owns_fb(void *)
{
	return false;
}
static inline void gfxaccel_sdl_free_fb_aperture(void)
{
}
static inline bool gfxaccel_sdl_uses_compositor(void)
{
	return false;
}
static inline void gfxaccel_sdl_shutdown(void)
{
}
static inline Uint32 gfxaccel_sdl_window_flags(void)
{
#if defined(__MACOSX__) && SDL_VERSION_ATLEAST(2,0,14)
	if (MetalIsAvailable()) {
		return SDL_WINDOW_METAL;
	}
#endif
	return 0;
}
static inline bool gfxaccel_sdl_resize_window(SDL_Window *, Uint32, Uint32, Uint32, int, int)
{
	return false;
}
static inline void gfxaccel_sdl_on_mode_init(int, int, int, int, int, void *)
{
}
static inline bool gfxaccel_sdl_skip_mode(int w, int h, int default_w, int default_h)
{
	return w >= default_w || h >= default_h;
}
static inline bool gfxaccel_sdl_present(void)
{
	return false;
}
static inline void gfxaccel_sdl_update_palette(const uint8 *, int)
{
}
static inline void gfxaccel_sdl_map_mouse(SDL_Window *, int, int, int *, int *)
{
}
static inline void gfxaccel_sdl_mode_switch_suspend(void)
{
}
static inline void gfxaccel_sdl_mode_switch_resume(void)
{
}
static inline bool gfxaccel_sdl_mode_switch_prepare(int)
{
	return true;
}
static inline bool gfxaccel_sdl_mode_switch_commit(int, uint32)
{
	return true;
}

#endif // ENABLE_GFXACCEL

#endif // VIDEO_SDL2_GFXACCEL_H
