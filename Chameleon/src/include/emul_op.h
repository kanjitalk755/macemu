// emul_op.h - Unified 68k opcodes for Chameleon shared drivers
// SPDX-License-Identifier: GPL-2.0-or-later

#ifndef EMUL_OP_H
#define EMUL_OP_H

#include "emu_runtime.h"

// Standard 68k opcodes
const uint16 M68K_ILLEGAL = 0x4afc;
const uint16 M68K_NOP = 0x4e71;
const uint16 M68K_RTS = 0x4e75;
const uint16 M68K_RTD = 0x4e74;
const uint16 M68K_RTR = 0x4e77;
const uint16 M68K_JMP = 0x4ef9;
const uint16 M68K_JMP_A0 = 0x4ed0;
const uint16 M68K_JSR = 0x4eb9;
const uint16 M68K_JSR_A0 = 0x4e90;

// Runtime-resolved ExtFS EmulOp opcodes (B2 uses 0x71xx, SS uses 0xfe7x)
#define M68K_EMUL_OP_EXTFS_COMM (g_emu.emul_op_extfs_comm)
#define M68K_EMUL_OP_EXTFS_HFS  (g_emu.emul_op_extfs_hfs)

#endif /* EMUL_OP_H */
