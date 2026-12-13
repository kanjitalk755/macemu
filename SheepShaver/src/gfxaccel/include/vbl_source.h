// vbl_source.h - VBL tick source and 3D frame deadline pacing
// (C) 2026 Sierra Burkhart (sierra760)
// SPDX-License-Identifier: GPL-2.0-or-later

#ifndef VBL_SOURCE_H
#define VBL_SOURCE_H

#include <stdint.h>

enum GfxFramePacingEngine {
	kGfxFramePacingEngineRAVE = 0,
	kGfxFramePacingEngineCount = 1
};

// Per-engine adaptive deadline pacing: if a vblank boundary already passed
// since the engine's last sync, advance without sleeping; clamp cadence to [30, 120] Hz.
static inline uint64_t GfxFramePacingClampCadenceUsec(uint64_t cadence_usec)
{
	return cadence_usec < 8333 ? 8333 : (cadence_usec > 33333 ? 33333 : cadence_usec);
}

#define GFX_FRAME_PACING_STALE_TICKS  4

#ifdef __cplusplus
extern "C" {
#endif

enum GfxAccelVBLError {
	kGfxAccelErrVBLNotInitialized = -4009,
	kGfxAccelErrVBLAlreadyRunning = -4011
};

typedef void (*VBLSourceCallbackFn)(void *ctx,
                                    void *drawable,
                                    double target_presentation_ts);

int32_t vbl_source_init(void *host_layer,
                        VBLSourceCallbackFn callback,
                        void *ctx);
void    vbl_source_shutdown(void);
int32_t vbl_source_sync_3d_pacing_for_engine(int32_t engine_id);
void    vbl_source_signal_3d_pacing(void);

#ifdef __cplusplus
}
#endif

#endif // VBL_SOURCE_H
