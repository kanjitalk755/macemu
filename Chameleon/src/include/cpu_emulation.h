// cpu_emulation.h - Unified CPU/memory dispatch interface for Chameleon shared drivers
// SPDX-License-Identifier: GPL-2.0-or-later

#ifndef CPU_EMULATION_H
#define CPU_EMULATION_H

#include <string.h>
#include "emu_runtime.h"

// Mac memory access functions (dispatched via g_emu)
static inline uint32 ReadMacInt8(uint32 addr)  { return g_emu.read8(addr); }
static inline uint32 ReadMacInt16(uint32 addr) { return g_emu.read16(addr); }
static inline uint32 ReadMacInt32(uint32 addr) { return g_emu.read32(addr); }
static inline void WriteMacInt8(uint32 addr, uint32 v)  { g_emu.write8(addr, v); }
static inline void WriteMacInt16(uint32 addr, uint32 v) { g_emu.write16(addr, v); }
static inline void WriteMacInt32(uint32 addr, uint32 v) { g_emu.write32(addr, v); }
static inline uint8 *Mac2HostAddr(uint32 addr)  { return g_emu.mac2host(addr); }
static inline uint32 Host2MacAddr(uint8 *addr)  { return g_emu.host2mac(addr); }

static inline void *Mac_memset(uint32 addr, int c, size_t n) { return memset(Mac2HostAddr(addr), c, n); }
static inline void *Mac2Host_memcpy(void *dest, uint32 src, size_t n) { return memcpy(dest, Mac2HostAddr(src), n); }
static inline void *Host2Mac_memcpy(uint32 dest, const void *src, size_t n) { return memcpy(Mac2HostAddr(dest), src, n); }
static inline void *Mac2Mac_memcpy(uint32 dest, uint32 src, size_t n) { return memcpy(Mac2HostAddr(dest), Mac2HostAddr(src), n); }

// 68k / PowerPC byte-order helpers
#ifdef WORDS_BIGENDIAN
#define PW(W) W
#define PL(X) X
#else
#define PW(X) ((((X) >> 8) & 0xff) | (((X) & 0xff) << 8))
#define PL(X) \
	((((X) & 0xff000000) >> 24) | (((X) & 0x00ff0000) >> 8) | \
	 (((X) & 0x0000ff00) << 8)  | (((X) & 0x000000ff) << 24))
#endif

// 68k execution & interrupts (dispatched via g_emu)
struct M68kRegisters;
static inline void Execute68k(uint32 addr, M68kRegisters *r) { g_emu.execute68k(addr, r); }
static inline void Execute68kTrap(uint16 trap, M68kRegisters *r) { g_emu.execute68k_trap(trap, r); }
static inline void TriggerInterrupt(void) { g_emu.trigger_interrupt(); }

#endif /* CPU_EMULATION_H */
