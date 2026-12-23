// basic-dyngen-ops.hpp - Pure-C++ basic Kheperix JIT backend ops dispatcher
// SPDX-License-Identifier: GPL-2.0-or-later

#include "cpu/jit/jit-op-macros.hpp"

#if defined(__aarch64__)
#include "cpu/jit/arm64/arm64-basic-ops.hpp"
#elif defined(__x86_64__) || defined(__i386__)
#include "cpu/jit/x86/x86-basic-ops.hpp"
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
