// xpram.h - Dispatch header forwarding ZapPRAM() to the active Chameleon core
// SPDX-License-Identifier: GPL-2.0-or-later

#ifndef CHAMELEON_DISPATCH_XPRAM_H
#define CHAMELEON_DISPATCH_XPRAM_H

#include "emu_runtime.h"

inline void ZapPRAM(void)
{
	g_emu.zap_pram();
}

#endif /* CHAMELEON_DISPATCH_XPRAM_H */
