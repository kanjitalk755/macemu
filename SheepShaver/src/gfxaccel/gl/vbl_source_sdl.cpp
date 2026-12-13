// vbl_source_sdl.cpp - Timer-based VBL source (OpenGL backend)
// (C) 2026 RandoOnSteam (battlemageloveryt@gmail.com)
// SPDX-License-Identifier: GPL-2.0-or-later

#include "sysdeps.h"
#ifdef ENABLE_GFXACCEL
#include "gfx_compositor.h"
#include "vbl_source.h"

#include <atomic>
#include <cstring>

static const uint64_t kDefaultCadenceUsec = 16667;

static std::atomic<uint64_t> s_last_tick_usec(0);
static std::atomic<bool> s_initialized(false);
static uint64_t s_engine_deadline_usec[kGfxFramePacingEngineCount] = {};

int32_t vbl_source_init(void *, VBLSourceCallbackFn, void *)
{
	if (s_initialized.load()) {
		return kGfxAccelErrVBLAlreadyRunning;
	}
	s_last_tick_usec.store(0);
	std::memset(s_engine_deadline_usec, 0, sizeof(s_engine_deadline_usec));
	s_initialized.store(true);
	return kGfxAccelNoErr;
}

void vbl_source_shutdown(void)
{
	s_initialized.store(false);
	s_last_tick_usec.store(0);
	std::memset(s_engine_deadline_usec, 0, sizeof(s_engine_deadline_usec));
}

void vbl_source_signal_3d_pacing(void)
{
	if (s_initialized.load()) {
		s_last_tick_usec.store((uint64_t)GetTicks_usec());
	}
}

int32_t vbl_source_sync_3d_pacing_for_engine(int32_t engine_id)
{
	if (!s_initialized.load()) {
		return kGfxAccelErrVBLNotInitialized;
	}
	if (engine_id < 0 || engine_id >= kGfxFramePacingEngineCount) {
		engine_id = 0;
	}

	uint64_t now = (uint64_t)GetTicks_usec();
	uint64_t deadline = s_engine_deadline_usec[engine_id];
	const uint64_t cad = GfxFramePacingClampCadenceUsec(kDefaultCadenceUsec);
	const uint64_t last_tick = s_last_tick_usec.load();
	const bool tick_is_fresh = last_tick != 0 &&
		now <= last_tick + cad * GFX_FRAME_PACING_STALE_TICKS;
	if (!tick_is_fresh) {
		const uint64_t fallback_deadline = now + cad;
		if (deadline == 0 || deadline <= now || deadline > fallback_deadline + cad) {
			deadline = fallback_deadline;
		}
	} else if (deadline == 0 || deadline > last_tick + 2u * cad) {
		deadline = last_tick + cad;
	}

	if (tick_is_fresh && deadline <= now) {
		deadline += ((now - deadline) / cad + 1u) * cad;
		s_engine_deadline_usec[engine_id] = deadline;
		return kGfxAccelNoErr;
	}

	while (deadline > now + 1000) {
		Delay_usec(deadline - now);
		now = (uint64_t)GetTicks_usec();
	}
	s_engine_deadline_usec[engine_id] = deadline + cad;
	return kGfxAccelNoErr;
}
#endif // ENABLE_GFXACCEL
