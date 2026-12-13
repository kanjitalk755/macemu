// gfx_compositor.h - Shared compositor interface
// (C) 2026 Sierra Burkhart (sierra760)
// SPDX-License-Identifier: GPL-2.0-or-later

#ifndef GFX_COMPOSITOR_H
#define GFX_COMPOSITOR_H

#include <stdint.h>

enum GfxAccelError {
	kGfxAccelNoErr                  =     0,
	kGfxAccelErrInvalidDescriptor   = -4001,
	kGfxAccelErrStaleGeneration     = -4002,
	kGfxAccelErrDrawableUnavailable = -4004,
	kGfxAccelErrPipelineUnavailable = -4005
};

#ifdef __cplusplus
extern "C" {
#endif

void   *GfxSharedDevice(void);
void    GfxCompositorUpdatePalette(const uint8_t *pal, int num_colors);
void    GfxCompositorPresent(void);
void    GfxCompositorShutdown(void);
int     GfxCompositorResize(int width, int height, int depth, int row_bytes,
                            void *buffer);
int32_t GfxCompositorSubmitOverlay(void *source, uint32_t src_w, uint32_t src_h,
                                     float dst_x, float dst_y, float dst_w, float dst_h,
                                     uint32_t generation);
void    GfxCompositorFlushDeferredPresent(void);
void    GfxCompositorScreenPublishSuspend(void);
void    GfxCompositorScreenPublishResume(void);
void    GfxCompositorScreenPublishBegin(void);
void    GfxCompositorScreenPublishEnd(void);
void    GfxCompositorResetForReboot(void);
void    GfxAccelSetGLAttributes(void);
void    GfxAccelAspectFitRect(int container_w, int container_h,
                              int guest_w, int guest_h,
                              int *out_x, int *out_y, int *out_w, int *out_h);

struct GfxAccelScreenSurface {
	uint32_t mac_base;
	void    *host_base;
	int      width;
	int      height;
	int      depth;
	int      row_bytes;
};

int GfxCompositorGetScreenSurface(struct GfxAccelScreenSurface *out_surface);

#ifdef __cplusplus
}
#endif

#endif // GFX_COMPOSITOR_H
