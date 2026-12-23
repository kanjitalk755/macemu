// jit-op-macros.hpp - Preprocessor helpers for pure-C++ dyngen op headers
// SPDX-License-Identifier: GPL-2.0-or-later
//
// Included at the top of basic-dyngen-ops.hpp and ppc-dyngen-ops.hpp.
// In declaration mode (DYNGEN_IMPL unset), KPX_OP* expands to a member
// function declaration via DEFINE_GEN and discards the body.
// In definition mode (DYNGEN_IMPL set), KPX_OP* expands to the out-of-line
// member function definition with its body.

#ifndef DEFINE_CST
#define DEFINE_CST(NAME, VALUE)
#endif

#ifdef DYNGEN_IMPL
#define KPX_OP0(NAME, ...) DEFINE_GEN(NAME, void, (void)) { __VA_ARGS__ }
#define KPX_OP1(NAME, ...) DEFINE_GEN(NAME, void, (long param1)) { __VA_ARGS__ }
#define KPX_OP2(NAME, ...) DEFINE_GEN(NAME, void, (long param1, long param2)) { __VA_ARGS__ }
#define KPX_OP3(NAME, ...) DEFINE_GEN(NAME, void, (long param1, long param2, long param3)) { __VA_ARGS__ }
#else
#define KPX_OP0(NAME, ...) DEFINE_GEN(NAME, void, (void))
#define KPX_OP1(NAME, ...) DEFINE_GEN(NAME, void, (long param1))
#define KPX_OP2(NAME, ...) DEFINE_GEN(NAME, void, (long param1, long param2))
#define KPX_OP3(NAME, ...) DEFINE_GEN(NAME, void, (long param1, long param2, long param3))
#endif

#define KPX_REP8(M, ...) \
	M(0, __VA_ARGS__) M(1, __VA_ARGS__) M(2, __VA_ARGS__) M(3, __VA_ARGS__) \
	M(4, __VA_ARGS__) M(5, __VA_ARGS__) M(6, __VA_ARGS__) M(7, __VA_ARGS__)

#define KPX_REP32(M, ...) \
	M( 0, __VA_ARGS__) M( 1, __VA_ARGS__) M( 2, __VA_ARGS__) M( 3, __VA_ARGS__) \
	M( 4, __VA_ARGS__) M( 5, __VA_ARGS__) M( 6, __VA_ARGS__) M( 7, __VA_ARGS__) \
	M( 8, __VA_ARGS__) M( 9, __VA_ARGS__) M(10, __VA_ARGS__) M(11, __VA_ARGS__) \
	M(12, __VA_ARGS__) M(13, __VA_ARGS__) M(14, __VA_ARGS__) M(15, __VA_ARGS__) \
	M(16, __VA_ARGS__) M(17, __VA_ARGS__) M(18, __VA_ARGS__) M(19, __VA_ARGS__) \
	M(20, __VA_ARGS__) M(21, __VA_ARGS__) M(22, __VA_ARGS__) M(23, __VA_ARGS__) \
	M(24, __VA_ARGS__) M(25, __VA_ARGS__) M(26, __VA_ARGS__) M(27, __VA_ARGS__) \
	M(28, __VA_ARGS__) M(29, __VA_ARGS__) M(30, __VA_ARGS__) M(31, __VA_ARGS__)
