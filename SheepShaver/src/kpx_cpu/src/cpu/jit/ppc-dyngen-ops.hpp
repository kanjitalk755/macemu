// ppc-dyngen-ops.hpp - Pure-C++ PowerPC Kheperix JIT backend ops dispatcher
// SPDX-License-Identifier: GPL-2.0-or-later

#include "cpu/jit/jit-op-macros.hpp"

#if defined(__aarch64__)
#include "cpu/jit/arm64/arm64-ppc-ops.hpp"
#elif defined(__x86_64__) || defined(__i386__)
#include "cpu/jit/x86/x86-ppc-ops.hpp"
#else
#error "Unsupported host architecture for Kheperix JIT"
#endif

#undef KPX_OP0
#undef KPX_OP1
#undef KPX_OP2
#undef KPX_OP3
#undef KPX_REP8
#undef KPX_REP32
#undef DEFINE_CST
#undef DEFINE_GEN
