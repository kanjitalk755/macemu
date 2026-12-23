// jit-target-cache.hpp - ARM64 translation cache flush
// (C) 2026 Sierra Burkhart (PocketShaver arm64 JIT backend)
// SPDX-License-Identifier: GPL-2.0-or-later

#ifndef JIT_TARGET_CACHE_H
#define JIT_TARGET_CACHE_H

#include "cpu/jit/jit-wx.hpp"

/*
 *  On Apple Silicon the emitters assemble into a plain-RW shadow buffer
 *  (see basic_jit_cache::wx_write_delta); gen_end() lands here and is the
 *  single point where a finished block is copied into the MAP_JIT region
 *  and the instruction cache is invalidated. On Linux AArch64 this flushes
 *  the instruction cache for the directly-written range.
 */
static inline void flush_icache_range(unsigned long start, unsigned long stop)
{
	jit_wx_publish_range((uintptr)start, (uintptr)stop);
}

#endif /* JIT_TARGET_CACHE_H */
