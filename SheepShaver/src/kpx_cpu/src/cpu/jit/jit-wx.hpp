// jit-wx.hpp - W^X code-memory primitives for JIT backends
// (C) 2026 Sierra Burkhart (PocketShaver arm64 JIT backend)
// SPDX-License-Identifier: GPL-2.0-or-later

#ifndef JIT_WX_H
#define JIT_WX_H

/*
 *  On Apple Silicon (macOS / Mac Catalyst), executable memory must be
 *  mapped with MAP_JIT and is write-protected per-thread by default:
 *  writes land only inside pthread_jit_write_with_callback_np (or
 *  pthread_jit_write_protect_np), and every write must be followed by
 *  sys_icache_invalidate before execution. Backends therefore assemble
 *  each block into a plain-RW shadow buffer and publish it with
 *  jit_wx_publish; chain backpatches are small publishes.
 *
 *  On non-Apple hosts these degrade to a plain RWX mapping, memcpy, and
 *  instruction cache invalidation where required (e.g. Linux AArch64).
 */

// Map a code region of `size` bytes (page-rounded). NULL on failure.
extern void *jit_wx_map(uint32 size);
extern void jit_wx_unmap(void *base, uint32 size);

// Copy `len` bytes from `src` (plain memory) to `dst` inside a mapped
// code region, then invalidate the instruction cache for that range
extern bool jit_wx_publish(void *dst, const void *src, uint32 len);

// Map + publish + execute + republish + re-execute probe
extern bool jit_wx_selftest(void);

/*
 *  Shadow registration for backends that assemble through a plain-RW
 *  mirror of the code region: emitters write at execute-address +
 *  delta, and a finished range is pushed through jit_wx_publish once.
 */

// Register/replace the (single) shadowed code region
extern void jit_wx_register_shadow(void *exec_base, void *write_base, uint32 size);

// Translate an execute-view address to its writable counterpart
// (identity when the address is outside the registered region)
extern uint8 *jit_wx_writable(void *exec_addr);

// Publish [start, stop) from the shadow into the executable region
// (and flush icache on hosts that require it)
extern void jit_wx_publish_range(uintptr start, uintptr stop);

#endif /* JIT_WX_H */
