/*
 *  video_sdl_refresh_common.h - Shared SDL2/SDL3 static display update and redraw loop helpers
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */

#ifndef VIDEO_SDL_REFRESH_COMMON_H
#define VIDEO_SDL_REFRESH_COMMON_H

#include <string.h>

// Static display update for sub-byte (1/2/4-bit) depths (fixed frame rate, incremental)
static inline void sdl_update_display_static(
	SDL_Surface *s, const VIDEO_MODE &mode,
	uint8 *the_buffer, uint8 *the_buffer_copy, int mac_depth,
	void (*update_rect)(SDL_Surface *, Sint32, Sint32, Sint32, Sint32))
{
	const int bytes_per_row = VIDEO_MODE_ROW_BYTES;

	// Check for first line from top and first line from bottom that have changed
	uint32 y1 = VIDEO_MODE_Y;
	for (uint32 j = 0; j < VIDEO_MODE_Y; j++) {
		if (memcmp(&the_buffer[j * bytes_per_row], &the_buffer_copy[j * bytes_per_row], bytes_per_row)) {
			y1 = j;
			break;
		}
	}
	if (y1 == VIDEO_MODE_Y) {
		return;
	}
	uint32 y2 = y1;
	for (uint32 j = VIDEO_MODE_Y; j-- > y1; ) {
		if (memcmp(&the_buffer[j * bytes_per_row], &the_buffer_copy[j * bytes_per_row], bytes_per_row)) {
			y2 = j;
			break;
		}
	}
	const int high = y2 - y1 + 1;

	// Check for first column from left and first column from right that have changed
	const int dst_bytes_per_row = s->pitch;
	const int pixels_per_byte = 8 / mac_depth;
	const uint32 line_len = TrivialBytesPerRow(VIDEO_MODE_X, VIDEO_MODE_DEPTH);

	uint32 x1 = line_len;
	for (uint32 j = y1; j <= y2; j++) {
		uint8 *p = &the_buffer[j * bytes_per_row];
		uint8 *p2 = &the_buffer_copy[j * bytes_per_row];
		for (uint32 i = 0; i < x1; i++) {
			if (*p != *p2) {
				x1 = i;
				break;
			}
			p++;
			p2++;
		}
	}
	uint32 x2 = x1;
	for (uint32 j = y1; j <= y2; j++) {
		uint8 *p = &the_buffer[j * bytes_per_row] + line_len;
		uint8 *p2 = &the_buffer_copy[j * bytes_per_row] + line_len;
		for (uint32 i = line_len; i > x2; i--) {
			p--;
			p2--;
			if (*p != *p2) {
				x2 = i;
				break;
			}
		}
	}

	x1 *= pixels_per_byte;
	x2 *= pixels_per_byte;
	const int wide = x2 - x1;
	if (wide <= 0) {
		return;
	}
	const uint32 x2_clipped = x2 > VIDEO_MODE_X ? VIDEO_MODE_X : x2;
	const uint32 wide_clipped = x2_clipped - x1;

	// Lock surface, if required
	if (SDL_MUSTLOCK(s)) {
		SDL_LockSurface(s);
	}

	// Blit to screen surface
	int si = y1 * bytes_per_row + (x1 / pixels_per_byte);
	int di = y1 * dst_bytes_per_row + x1;
	for (uint32 j = y1; j <= y2; j++) {
		memcpy(the_buffer_copy + si, the_buffer + si, wide / pixels_per_byte);
		Screen_blit((uint8 *)s->pixels + di, the_buffer + si, wide / pixels_per_byte);
		si += bytes_per_row;
		di += dst_bytes_per_row;
	}

	// Unlock surface, if required
	if (SDL_MUSTLOCK(s)) {
		SDL_UnlockSurface(s);
	}

	// Refresh display
	update_rect(s, x1, y1, wide_clipped, high);
}

static inline int sdl_redraw_loop(
	volatile bool &cancel, volatile bool &stop_req, volatile bool &stop_ack,
	void (*do_refresh)(void))
{
	const int refresh_hz = 60;
	const int refresh_delay = 1000000 / refresh_hz;
	uint64 start = GetTicks_usec();
	int64 ticks = 0;
	uint64 next = start + refresh_delay;

	while (!cancel) {
		// Wait
		next += refresh_delay;
		int32 delay = int32(next - GetTicks_usec());
		if (delay > 0) {
			Delay_usec(delay);
		} else if (delay < -refresh_delay) {
			next = GetTicks_usec();
		}
		ticks++;

		// Pause if requested (during video mode switches)
		if (stop_req) {
			stop_ack = true;
			continue;
		}

		// Process pending events and update display
		do_refresh();
	}

#if DEBUG
	uint64 end = GetTicks_usec();
	D(bug("%lld refreshes in %lld usec = %f refreshes/sec\n", ticks, end - start, ticks * 1000000.0 / (end - start)));
#endif
	return 0;
}

#endif // VIDEO_SDL_REFRESH_COMMON_H
