/*
 *  video_sdl_dynamic.h - Dynamic refresh (frameskip 0) helper for SDL video drivers
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */

#ifndef VIDEO_SDL_DYNAMIC_H
#define VIDEO_SDL_DYNAMIC_H

#include <string.h>

// Dynamic refresh (frameskip 0): once the screen has not changed for a
// while and no events came in, each tick compares only every 8th row, a
// different one each tick. A change is still found within 8 ticks, and
// from then on every row is compared again.
struct DynamicRefreshState {
	static const uint32 QUIET_TICKS = 30;
	static const uint32 ROW_STEP = 8;

	uint32 quiet_ticks;
	uint32 phase;
	uint32 row_step;
	uint32 row_phase;

	DynamicRefreshState()
	{
		reset();
	}

	void reset()
	{
		quiet_ticks = 0;
		phase = 0;
		row_step = 1;
		row_phase = 0;
	}

	void on_event()
	{
		quiet_ticks = 0;
	}

	void begin_frame(uint32 frame_skip)
	{
		if (frame_skip == 0 && quiet_ticks >= QUIET_TICKS) {
			row_step = ROW_STEP;
			row_phase = phase++ % ROW_STEP;
		} else {
			row_step = 1;
			row_phase = 0;
		}
	}

	bool band_has_changes(const uint8 *buf, const uint8 *buf_copy,
		uint32 y, uint32 h, uint32 bytes_per_row, uint32 row_bytes) const
	{
		// Most frames change nothing: one compare per row finds the rows
		// that changed, and only bands with such rows are compared per box.
		for (uint32 j = y + row_phase; j < (y + h); j += row_step) {
			const uint32 yb = j * bytes_per_row;
			if (memcmp(&buf[yb], &buf_copy[yb], row_bytes) != 0) {
				return true;
			}
		}
		return false;
	}

	void end_frame(uint32 frame_skip, bool had_updates)
	{
		if (frame_skip == 0) {
			if (had_updates) {
				quiet_ticks = 0;
			} else if (quiet_ticks < QUIET_TICKS) {
				quiet_ticks++;
			}
		}
	}
};

#endif // VIDEO_SDL_DYNAMIC_H
