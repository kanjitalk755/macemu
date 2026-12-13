// gfx_log.h - Portable logging for gfxaccel (routes through debug.h bug())
// (C) 2026 Sierra Burkhart (sierra760)
// SPDX-License-Identifier: GPL-2.0-or-later

#ifndef GFX_LOG_H
#define GFX_LOG_H
#include "sysdeps.h"
#include "debug.h"

#ifdef __cplusplus

#include <stdarg.h>
#include <stdio.h>

#ifndef ACCEL_LOGGING_ENABLED
#define ACCEL_LOGGING_ENABLED 0
#endif
#if ACCEL_LOGGING_ENABLED

#include <stdlib.h>
#include <string.h>

// True if GFXACCEL_LOG is unset, "all", or a comma list containing `name`.
inline bool accel_log_subsystem_on(const char *name)
{
	const char *env = getenv("GFXACCEL_LOG");
	if (!env || !*env) {
		return true;
	}
	char hay[256], needle[40];
	snprintf(hay, sizeof(hay), ",%s,", env);
	if (strstr(hay, ",all,")) {
		return true;
	}
	snprintf(needle, sizeof(needle), ",%s,", name);
	return strstr(hay, needle) != NULL;
}

// True if GFXACCEL_LOG_VERBOSE is truthy (1/t/y), cached on first use.
inline bool accel_log_verbose()
{
	static bool v = []() {
		const char *e = getenv("GFXACCEL_LOG_VERBOSE");
		return e && (e[0] == '1' || e[0] == 't' || e[0] == 'T' || e[0] == 'y' || e[0] == 'Y');
	}();
	return v;
}

#define ACCEL_LOG_VERBOSE (accel_log_verbose())
#define GFX_DEBUG_EMIT(prefix, ...) gfx_log_emit((prefix), __VA_ARGS__)
#else  // !ACCEL_LOGGING_ENABLED
#define ACCEL_LOG_VERBOSE false
#define GFX_DEBUG_EMIT(prefix, ...) do { } while (0)
#endif

static inline void gfx_log_emit(const char *prefix, const char *format, ...)
{
	char body[2048];
	va_list args;
	va_start(args, format);
	vsnprintf(body, sizeof(body), format, args);
	va_end(args);

	bug("%s%s\n", prefix ? prefix : "", body);
}

#endif // __cplusplus

#endif // GFX_LOG_H
