// rave_renderer.h - GPU rendering interface for RAVE
// (C) 2026 Sierra Burkhart (sierra760)
// SPDX-License-Identifier: GPL-2.0-or-later

#ifndef RAVE_RENDERER_H
#define RAVE_RENDERER_H

#include <stdint.h>

struct RaveDrawPrivate;

void rave_release_overlay_for_detach(void);

// Per-context renderer resource management
extern void RaveInitRendererResources(struct RaveDrawPrivate *priv);
extern void RaveReleaseRendererResources(struct RaveDrawPrivate *priv, bool for_reboot = false);
extern void RaveResetRendererForReboot(void);

// Render method implementations (called from rave_dispatch.cpp)
extern int32_t NativeRenderStart(uint32_t drawContextAddr, uint32_t dirtyRectAddr, uint32_t initialContextAddr);
extern int32_t NativeRenderEnd(uint32_t drawContextAddr, uint32_t modifiedRectAddr);
extern int32_t NativeRenderAbort(uint32_t drawContextAddr);
extern int32_t NativeFlush(uint32_t drawContextAddr);
extern int32_t NativeSync(uint32_t drawContextAddr);

// Draw method implementations (called from rave_dispatch.cpp)
extern int32_t NativeDrawTri(uint32_t drawContextAddr, uint32_t v0, uint32_t v1,
							 uint32_t v2, uint32_t flags, bool textured);
extern int32_t NativeDrawVertexArray(uint32_t drawContextAddr, uint32_t nVertices,
									 uint32_t vertexMode, uint32_t verticesAddr,
									 uint32_t flagsAddr, bool textured);
extern int32_t NativeSubmitVertices(uint32_t drawContextAddr, uint32_t nVertices,
									uint32_t verticesAddr, bool textured);
extern int32_t NativeDrawLine(uint32_t drawContextAddr, uint32_t v0Addr, uint32_t v1Addr);

// Multi-texture vertex submission (RAVE 1.6 extension)
extern int32_t NativeSubmitMultiTextureParams(uint32_t drawContextAddr,
	uint32_t nVertices, uint32_t multiTexParamsAddr);

// Bitmap draw method (2D sprite/HUD rendering)
extern int32_t NativeDrawBitmap(uint32_t drawContextAddr, uint32_t vertexAddr, uint32_t bitmapMacAddr);

// Indexed triangle mesh drawing (uses previously submitted vertices from staging buffer)
extern int32_t NativeDrawTriMesh(uint32_t drawContextAddr, uint32_t numTriangles,
								 uint32_t trianglesAddr, bool textured);

// Notice method implementations (called from rave_dispatch.cpp)
extern int32_t NativeSetNoticeMethod(uint32_t drawContextAddr, uint32_t method,
                                      uint32_t callback, uint32_t refCon);
extern int32_t NativeGetNoticeMethod(uint32_t drawContextAddr, uint32_t method,
                                      uint32_t callbackOutPtr, uint32_t refConOutPtr);

// RAVE 1.6 mid-frame buffer clear (sub-rect clear)
extern int32_t NativeClearBuffer(uint32_t drawContextAddr, uint32_t rectAddr,
								 uint32_t initialContextAddr, bool isZ);

// GPU texture creation/upload functions (called from rave_engine.cpp via void* handle)
extern void *RaveCreateTexture(uint32_t width, uint32_t height, uint32_t mipLevels,
							   const uint8_t *pixelData);
extern void RaveUpdateTexture(void *gpuTexture, uint32_t width, uint32_t height,
							  uint32_t mipLevels, const uint8_t *pixelData);
extern void RaveReleaseTexture(void *gpuTexture);

#endif // RAVE_RENDERER_H
