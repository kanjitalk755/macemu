// x86-emit.hpp - x86_64 and x86_32 instruction builders for Kheperix JIT ops
// SPDX-License-Identifier: GPL-2.0-or-later

#ifndef X86_EMIT_H
#define X86_EMIT_H

#if defined(__x86_64__) && (defined(_WIN32) || defined(__CYGWIN__))
#error "x86-emit.hpp implements SysV AMD64 on x86_64, not the Windows x64 ABI"
#endif

#include <assert.h>
#include "cpu/jit/jit-helpers.hpp"

/*
 *  Register plan:
 *    x86_64 (SysV AMD64 — Linux & macOS):
 *      rbx (3)  = VMBASE (VMBaseDiff for inline fastmem)
 *      rbp (5)  = CPU (powerpc_cpu *)
 *      r12 (12) = T0 / A0 / V0
 *      r13 (13) = T1 / A1 / V1
 *      r14 (14) = T2 / A2 / V2
 *      r15 (15) = VD (AltiVec dest pointer)
 *      rax, rcx, rdx, rsi, rdi, r8-r11 = intra-op scratch
 *      xmm4..xmm7 = F0, F1, F2, FD
 *
 *    x86_32 (cdecl — Windows MinGW32 & Linux i386):
 *      ebp (5)  = CPU (powerpc_cpu *)
 *      ebx (3)  = T0 / A0 / V0
 *      esi (6)  = T1 / A1 / V1
 *      edi (7)  = T2 / A2 / V2
 *      [esp+32] = VD (AltiVec dest pointer, in op_execute's 44-byte frame)
 *      [esp+36] = 8-byte double transfer scratch (x87 ST(0) <-> xmm)
 *      eax, ecx, edx = intra-op scratch
 *      xmm4..xmm7 = F0, F1, F2, FD
 *
 *  Fixed op_execute prologue sizes: 29B (0x1d) on x86_64, 17B (0x11) on
 *  x86_32; both maintain 16-byte stack alignment before every C helper call.
 */

enum {
	XE_RAX = 0, XE_RCX = 1, XE_RDX = 2, XE_RBX = 3,
	XE_RSP = 4, XE_RBP = 5, XE_RSI = 6, XE_RDI = 7,
#if defined(__x86_64__)
	XE_R8  = 8, XE_R9  = 9, XE_R10 = 10, XE_R11 = 11,
	XE_R12 = 12, XE_R13 = 13, XE_R14 = 14, XE_R15 = 15,
	XE_CPU = XE_RBP,
	XE_T0  = XE_R12,
	XE_T1  = XE_R13,
	XE_T2  = XE_R14,
	XE_VD  = XE_R15,
	XE_VMBASE = XE_RBX,
#else
	XE_CPU = XE_RBP,
	XE_T0  = XE_RBX,
	XE_T1  = XE_RSI,
	XE_T2  = XE_RDI,
#endif
	XE_F0  = 4, XE_F1 = 5, XE_F2 = 6, XE_FD = 7
};

// x86 condition codes (low 4 bits of Jcc / SETcc / CMOVcc)
enum {
	XE_CC_O  = 0x0, XE_CC_NO = 0x1,
	XE_CC_B  = 0x2, XE_CC_AE = 0x3,
	XE_CC_E  = 0x4, XE_CC_NE = 0x5,
	XE_CC_BE = 0x6, XE_CC_A  = 0x7,
	XE_CC_S  = 0x8, XE_CC_NS = 0x9,
	XE_CC_L  = 0xc, XE_CC_GE = 0xd,
	XE_CC_LE = 0xe, XE_CC_G  = 0xf
};

// ---- Low-level REX + ModRM + SIB encoders ----------------------------------

static inline void x86_rex(basic_jit_cache &c, bool w, int r, int x, int b)
{
#if defined(__x86_64__)
	uint8 v = 0x40 | (w ? 8 : 0) | ((r & 8) ? 4 : 0) | ((x & 8) ? 2 : 0) | ((b & 8) ? 1 : 0);
	if (v != 0x40)
		c.emit_8(v);
#else
	(void)c; (void)w; (void)r; (void)x; (void)b;
#endif
}

static inline void x86_rex_byte(basic_jit_cache &c, int r, int b)
{
#if defined(__x86_64__)
	// Force REX when addressing SPL/BPL/SIL/DIL (regs 4..7) or r8b..r15b
	uint8 v = 0x40 | ((r & 8) ? 4 : 0) | ((b & 8) ? 1 : 0);
	if (v != 0x40 || (r >= 4 && r <= 7) || (b >= 4 && b <= 7))
		c.emit_8(v);
#else
	(void)c; (void)r; (void)b;
#endif
}

static inline void x86_modrm_rr(basic_jit_cache &c, int reg, int rm)
{
	c.emit_8((uint8)(0xc0 | ((reg & 7) << 3) | (rm & 7)));
}

static inline void x86_modrm_disp(basic_jit_cache &c, int reg, int base, int32 disp)
{
	int b = base & 7;
	if (disp == 0 && b != 5) {
		c.emit_8((uint8)(((reg & 7) << 3) | b));
		if (b == 4) c.emit_8(0x24); // SIB for RSP/R12
	} else if (disp >= -128 && disp <= 127) {
		c.emit_8((uint8)(0x40 | ((reg & 7) << 3) | b));
		if (b == 4) c.emit_8(0x24);
		c.emit_8((uint8)(int8)disp);
	} else {
		c.emit_8((uint8)(0x80 | ((reg & 7) << 3) | b));
		if (b == 4) c.emit_8(0x24);
		c.emit_32((uint32)disp);
	}
}

// ModRM + SIB for [base + idx] (scale=1, disp=0; requires (base & 7) != 5 and idx != 4)
static inline void x86_modrm_sib_bi(basic_jit_cache &c, int reg, int base, int idx)
{
	assert((base & 7) != 5 && (idx & 7) != 4);
	c.emit_8((uint8)(((reg & 7) << 3) | 4));
	c.emit_8((uint8)(((idx & 7) << 3) | (base & 7)));
}

static inline void x86_xor_zero(basic_jit_cache &c, int r)
{
	x86_rex(c, false, r, 0, r);
	c.emit_8(0x31);
	x86_modrm_rr(c, r, r);
}

// ---- Core integer & pointer moves ------------------------------------------

static inline void x86_mov_r32_r32(basic_jit_cache &c, int dst, int src)
{
	if (dst == src) return;
	x86_rex(c, false, src, 0, dst);
	c.emit_8(0x89);
	x86_modrm_rr(c, src, dst);
}

static inline void x86_mov_p_p(basic_jit_cache &c, int dst, int src)
{
	if (dst == src) return;
#if defined(__x86_64__)
	x86_rex(c, true, src, 0, dst);
#endif
	c.emit_8(0x89);
	x86_modrm_rr(c, src, dst);
}

static inline void x86_mov_r32_imm(basic_jit_cache &c, int dst, uint32 imm)
{
	x86_rex(c, false, 0, 0, dst);
	c.emit_8((uint8)(0xb8 | (dst & 7)));
	c.emit_32(imm);
}

static inline void x86_mov_p_imm(basic_jit_cache &c, int dst, uintptr imm)
{
#if defined(__x86_64__)
	x86_rex(c, true, 0, 0, dst);
	c.emit_8((uint8)(0xb8 | (dst & 7)));
	c.emit_64((uint64)imm);
#else
	c.emit_8((uint8)(0xb8 | (dst & 7)));
	c.emit_32((uint32)imm);
#endif
}

static inline void x86_mov_r32_m32(basic_jit_cache &c, int dst, int base, int32 disp)
{
	x86_rex(c, false, dst, 0, base);
	c.emit_8(0x8b);
	x86_modrm_disp(c, dst, base, disp);
}

static inline void x86_mov_m32_r32(basic_jit_cache &c, int base, int32 disp, int src)
{
	x86_rex(c, false, src, 0, base);
	c.emit_8(0x89);
	x86_modrm_disp(c, src, base, disp);
}

static inline void x86_mov_p_mp(basic_jit_cache &c, int dst, int base, int32 disp)
{
#if defined(__x86_64__)
	x86_rex(c, true, dst, 0, base);
#endif
	c.emit_8(0x8b);
	x86_modrm_disp(c, dst, base, disp);
}

static inline void x86_mov_mp_p(basic_jit_cache &c, int base, int32 disp, int src)
{
#if defined(__x86_64__)
	x86_rex(c, true, src, 0, base);
#endif
	c.emit_8(0x89);
	x86_modrm_disp(c, src, base, disp);
}

static inline void x86_mov_m32_imm(basic_jit_cache &c, int base, int32 disp, uint32 imm)
{
	x86_rex(c, false, 0, 0, base);
	c.emit_8(0xc7);
	x86_modrm_disp(c, 0, base, disp);
	c.emit_32(imm);
}

static inline void x86_lea_p(basic_jit_cache &c, int dst, int base, int32 disp)
{
#if defined(__x86_64__)
	x86_rex(c, true, dst, 0, base);
#endif
	c.emit_8(0x8d);
	x86_modrm_disp(c, dst, base, disp);
}

static inline void x86_movzx_r32_m8(basic_jit_cache &c, int dst, int base, int32 disp)
{
	x86_rex(c, false, dst, 0, base);
	c.emit_8(0x0f); c.emit_8(0xb6);
	x86_modrm_disp(c, dst, base, disp);
}

static inline void x86_movzx_r32_r8(basic_jit_cache &c, int dst, int src)
{
#if !defined(__x86_64__)
	if (src >= 4) { x86_mov_r32_r32(c, XE_RAX, src); src = XE_RAX; }
#endif
	x86_rex_byte(c, dst, src);
	c.emit_8(0x0f); c.emit_8(0xb6);
	x86_modrm_rr(c, dst, src);
}

static inline void x86_movsx_r32_r8(basic_jit_cache &c, int dst, int src)
{
#if !defined(__x86_64__)
	if (src >= 4) { x86_mov_r32_r32(c, XE_RAX, src); src = XE_RAX; }
#endif
	x86_rex_byte(c, dst, src);
	c.emit_8(0x0f); c.emit_8(0xbe);
	x86_modrm_rr(c, dst, src);
}

static inline void x86_movzx_r32_r16(basic_jit_cache &c, int dst, int src)
{
	x86_rex(c, false, dst, 0, src);
	c.emit_8(0x0f); c.emit_8(0xb7);
	x86_modrm_rr(c, dst, src);
}

static inline void x86_movsx_r32_r16(basic_jit_cache &c, int dst, int src)
{
	x86_rex(c, false, dst, 0, src);
	c.emit_8(0x0f); c.emit_8(0xbf);
	x86_modrm_rr(c, dst, src);
}

// ---- ALU (32-bit) ----------------------------------------------------------
// op: 0=ADD, 1=OR, 2=ADC, 3=SBB, 4=AND, 5=SUB, 6=XOR, 7=CMP
static inline void x86_alu_r32_r32(basic_jit_cache &c, int op, int dst, int src)
{
	x86_rex(c, false, src, 0, dst);
	c.emit_8((uint8)((op << 3) | 1));
	x86_modrm_rr(c, src, dst);
}

static inline void x86_alu_r32_imm(basic_jit_cache &c, int op, int dst, uint32 imm)
{
	x86_rex(c, false, 0, 0, dst);
	int32 simm = (int32)imm;
	if (simm >= -128 && simm <= 127) {
		c.emit_8(0x83);
		x86_modrm_rr(c, op, dst);
		c.emit_8((uint8)(int8)simm);
	} else {
		c.emit_8(0x81);
		x86_modrm_rr(c, op, dst);
		c.emit_32(imm);
	}
}

static inline void x86_test_r32_r32(basic_jit_cache &c, int a, int b)
{
	x86_rex(c, false, b, 0, a);
	c.emit_8(0x85);
	x86_modrm_rr(c, b, a);
}

static inline void x86_test_r32_imm(basic_jit_cache &c, int a, uint32 imm)
{
	x86_rex(c, false, 0, 0, a);
	c.emit_8(0xf7);
	x86_modrm_rr(c, 0, a);
	c.emit_32(imm);
}

static inline void x86_not_r32(basic_jit_cache &c, int r)
{
	x86_rex(c, false, 0, 0, r);
	c.emit_8(0xf7);
	x86_modrm_rr(c, 2, r);
}

static inline void x86_neg_r32(basic_jit_cache &c, int r)
{
	x86_rex(c, false, 0, 0, r);
	c.emit_8(0xf7);
	x86_modrm_rr(c, 3, r);
}

static inline void x86_bswap_r32(basic_jit_cache &c, int r)
{
	x86_rex(c, false, 0, 0, r);
	c.emit_8(0x0f);
	c.emit_8((uint8)(0xc8 | (r & 7)));
}

#if defined(__x86_64__)
static inline void x86_bswap_r64(basic_jit_cache &c, int r)
{
	x86_rex(c, true, 0, 0, r);
	c.emit_8(0x0f);
	c.emit_8((uint8)(0xc8 | (r & 7)));
}
#endif

static inline void x86_rol_r16_8(basic_jit_cache &c, int r)
{
	c.emit_8(0x66);
	x86_rex(c, false, 0, 0, r);
	c.emit_8(0xc1);
	x86_modrm_rr(c, 0, r);
	c.emit_8(8);
}

// Fastmem [base + idx] loads/stores (used on x86_64 under DIRECT/REAL_ADDRESSING)
static inline void x86_movzx_r32_m8_bi(basic_jit_cache &c, int dst, int base, int idx)
{
	x86_rex(c, false, dst, idx, base);
	c.emit_8(0x0f); c.emit_8(0xb6);
	x86_modrm_sib_bi(c, dst, base, idx);
}
static inline void x86_movsx_r32_m8_bi(basic_jit_cache &c, int dst, int base, int idx)
{
	x86_rex(c, false, dst, idx, base);
	c.emit_8(0x0f); c.emit_8(0xbe);
	x86_modrm_sib_bi(c, dst, base, idx);
}
static inline void x86_movzx_r32_m16_bi(basic_jit_cache &c, int dst, int base, int idx)
{
	x86_rex(c, false, dst, idx, base);
	c.emit_8(0x0f); c.emit_8(0xb7);
	x86_modrm_sib_bi(c, dst, base, idx);
}
static inline void x86_mov_r32_m32_bi(basic_jit_cache &c, int dst, int base, int idx)
{
	x86_rex(c, false, dst, idx, base);
	c.emit_8(0x8b);
	x86_modrm_sib_bi(c, dst, base, idx);
}
static inline void x86_mov_m8_r8_bi(basic_jit_cache &c, int base, int idx, int src)
{
	assert((idx & 8) == 0);
	x86_rex_byte(c, src, base);
	c.emit_8(0x88);
	x86_modrm_sib_bi(c, src, base, idx);
}
static inline void x86_mov_m16_r16_bi(basic_jit_cache &c, int base, int idx, int src)
{
	c.emit_8(0x66);
	x86_rex(c, false, src, idx, base);
	c.emit_8(0x89);
	x86_modrm_sib_bi(c, src, base, idx);
}
static inline void x86_mov_m32_r32_bi(basic_jit_cache &c, int base, int idx, int src)
{
	x86_rex(c, false, src, idx, base);
	c.emit_8(0x89);
	x86_modrm_sib_bi(c, src, base, idx);
}
#if defined(__x86_64__)
static inline void x86_mov_r64_m64_bi(basic_jit_cache &c, int dst, int base, int idx)
{
	x86_rex(c, true, dst, idx, base);
	c.emit_8(0x8b);
	x86_modrm_sib_bi(c, dst, base, idx);
}
static inline void x86_mov_m64_r64_bi(basic_jit_cache &c, int base, int idx, int src)
{
	x86_rex(c, true, src, idx, base);
	c.emit_8(0x89);
	x86_modrm_sib_bi(c, src, base, idx);
}
#endif

// Memory byte ops for XER.CA (setcc [base+disp], cmp byte [base+disp], imm8, cmc)
static inline void x86_setcc_m8(basic_jit_cache &c, int cc, int base, int32 disp)
{
	x86_rex(c, false, 0, 0, base);
	c.emit_8(0x0f); c.emit_8((uint8)(0x90 | cc));
	x86_modrm_disp(c, 0, base, disp);
}
static inline void x86_cmp_m8_imm(basic_jit_cache &c, int base, int32 disp, uint8 imm)
{
	x86_rex(c, false, 0, 0, base);
	c.emit_8(0x80);
	x86_modrm_disp(c, 7, base, disp);
	c.emit_8(imm);
}
static inline void x86_cmp_m32_r32(basic_jit_cache &c, int base, int32 disp, int r)
{
	x86_rex(c, false, r, 0, base);
	c.emit_8(0x39);
	x86_modrm_disp(c, r, base, disp);
}
static inline void x86_cmc(basic_jit_cache &c) { c.emit_8(0xf5); }

static inline void x86_imul_r32_r32(basic_jit_cache &c, int dst, int src)
{
	x86_rex(c, false, dst, 0, src);
	c.emit_8(0x0f); c.emit_8(0xaf);
	x86_modrm_rr(c, dst, src);
}

static inline void x86_imul_r32_imm(basic_jit_cache &c, int dst, int src, uint32 imm)
{
	x86_rex(c, false, dst, 0, src);
	c.emit_8(0x69);
	x86_modrm_rr(c, dst, src);
	c.emit_32(imm);
}

// EDX:EAX = EAX * r (signed=true -> IMUL, signed=false -> MUL)
static inline void x86_mul_edx_eax(basic_jit_cache &c, int r, bool is_signed)
{
	x86_rex(c, false, 0, 0, r);
	c.emit_8(0xf7);
	x86_modrm_rr(c, is_signed ? 5 : 4, r);
}

// Shifts/rotates: op 0=ROL, 1=ROR, 4=SHL, 5=SHR, 7=SAR
static inline void x86_shift_imm(basic_jit_cache &c, int op, int dst, uint8 cnt)
{
	if ((cnt & 31) == 0) return;
	x86_rex(c, false, 0, 0, dst);
	c.emit_8(0xc1);
	x86_modrm_rr(c, op, dst);
	c.emit_8(cnt & 31);
}

static inline void x86_shift_cl(basic_jit_cache &c, int op, int dst)
{
	x86_rex(c, false, 0, 0, dst);
	c.emit_8(0xd3);
	x86_modrm_rr(c, op, dst);
}

static inline void x86_bsr_r32_r32(basic_jit_cache &c, int dst, int src)
{
	x86_rex(c, false, dst, 0, src);
	c.emit_8(0x0f); c.emit_8(0xbd);
	x86_modrm_rr(c, dst, src);
}

static inline void x86_setcc(basic_jit_cache &c, int cc, int dst8)
{
#if !defined(__x86_64__)
	assert(dst8 < 4);
#endif
	x86_rex_byte(c, 0, dst8);
	c.emit_8(0x0f); c.emit_8((uint8)(0x90 | cc));
	x86_modrm_rr(c, 0, dst8);
}

static inline void x86_cmovcc(basic_jit_cache &c, int cc, int dst, int src)
{
	x86_rex(c, false, dst, 0, src);
	c.emit_8(0x0f); c.emit_8((uint8)(0x40 | cc));
	x86_modrm_rr(c, dst, src);
}

// ---- Branches & Calls ------------------------------------------------------

static inline void x86_jmp_rel32(basic_jit_cache &c, int32 rel)
{
	c.emit_8(0xe9);
	c.emit_32((uint32)rel);
}

static inline void x86_jmp_rel8(basic_jit_cache &c, int8 rel)
{
	c.emit_8(0xeb);
	c.emit_8((uint8)rel);
}

static inline void x86_jcc_rel8(basic_jit_cache &c, int cc, int8 rel)
{
	c.emit_8((uint8)(0x70 | cc));
	c.emit_8((uint8)rel);
}

static inline void x86_jcc_rel32(basic_jit_cache &c, int cc, int32 rel)
{
	c.emit_8(0x0f);
	c.emit_8((uint8)(0x80 | cc));
	c.emit_32((uint32)rel);
}

static inline void x86_jmp_r(basic_jit_cache &c, int r)
{
	x86_rex(c, false, 0, 0, r);
	c.emit_8(0xff);
	x86_modrm_rr(c, 4, r);
}

static inline void x86_call_r(basic_jit_cache &c, int r)
{
	x86_rex(c, false, 0, 0, r);
	c.emit_8(0xff);
	x86_modrm_rr(c, 2, r);
}

static inline void x86_emit_jmp_target(basic_jit_cache &c, uintptr target)
{
	intptr rel = (intptr)target - (intptr)(c.code_ptr() + 5);
#if defined(__x86_64__)
	if (rel >= -(intptr)0x80000000LL && rel <= (intptr)0x7fffffffLL) {
		x86_jmp_rel32(c, (int32)rel);
	} else {
		x86_mov_p_imm(c, XE_RAX, target);
		x86_jmp_r(c, XE_RAX);
	}
#else
	x86_jmp_rel32(c, (int32)rel);
#endif
}

static inline void x86_emit_call_target(basic_jit_cache &c, uintptr target)
{
	intptr rel = (intptr)target - (intptr)(c.code_ptr() + 5);
#if defined(__x86_64__)
	if (rel >= -(intptr)0x80000000LL && rel <= (intptr)0x7fffffffLL) {
		c.emit_8(0xe8);
		c.emit_32((uint32)(int32)rel);
	} else {
		x86_mov_p_imm(c, XE_RAX, target);
		x86_call_r(c, XE_RAX);
	}
#else
	c.emit_8(0xe8);
	c.emit_32((uint32)(int32)rel);
#endif
}

// ---- VD access (register r15 on x86_64, [esp+32] on x86_32) ----------------

static inline void x86_load_vd(basic_jit_cache &c, int dst)
{
#if defined(__x86_64__)
	x86_mov_p_p(c, dst, XE_VD);
#else
	x86_mov_p_mp(c, dst, XE_RSP, 32);
#endif
}

static inline void x86_store_vd(basic_jit_cache &c, int src)
{
#if defined(__x86_64__)
	x86_mov_p_p(c, XE_VD, src);
#else
	x86_mov_mp_p(c, XE_RSP, 32, src);
#endif
}

// ---- SSE2 scalar double & 128-bit vector ops -------------------------------

static inline void x86_movsd_xmm_m(basic_jit_cache &c, int xmm, int base, int32 disp)
{
	c.emit_8(0xf2); x86_rex(c, false, xmm, 0, base);
	c.emit_8(0x0f); c.emit_8(0x10);
	x86_modrm_disp(c, xmm, base, disp);
}

static inline void x86_movsd_m_xmm(basic_jit_cache &c, int base, int32 disp, int xmm)
{
	c.emit_8(0xf2); x86_rex(c, false, xmm, 0, base);
	c.emit_8(0x0f); c.emit_8(0x11);
	x86_modrm_disp(c, xmm, base, disp);
}

static inline void x86_movsd_xmm_xmm(basic_jit_cache &c, int dst, int src)
{
	if (dst == src) return;
	c.emit_8(0xf2); x86_rex(c, false, dst, 0, src);
	c.emit_8(0x0f); c.emit_8(0x10);
	x86_modrm_rr(c, dst, src);
}

static inline void x86_movdqu_xmm_m(basic_jit_cache &c, int xmm, int base, int32 disp)
{
	c.emit_8(0xf3); x86_rex(c, false, xmm, 0, base);
	c.emit_8(0x0f); c.emit_8(0x6f);
	x86_modrm_disp(c, xmm, base, disp);
}

static inline void x86_movdqu_m_xmm(basic_jit_cache &c, int base, int32 disp, int xmm)
{
	c.emit_8(0xf3); x86_rex(c, false, xmm, 0, base);
	c.emit_8(0x0f); c.emit_8(0x7f);
	x86_modrm_disp(c, xmm, base, disp);
}

// 66 0F <op> dst, src
static inline void x86_sse2_rr(basic_jit_cache &c, uint8 op, int dst, int src)
{
	c.emit_8(0x66); x86_rex(c, false, dst, 0, src);
	c.emit_8(0x0f); c.emit_8(op);
	x86_modrm_rr(c, dst, src);
}

// 0F <op> dst, src (packed single-precision FP: addps=0x58, subps=0x5c, mulps=0x59)
static inline void x86_sse_rr(basic_jit_cache &c, uint8 op, int dst, int src)
{
	x86_rex(c, false, dst, 0, src);
	c.emit_8(0x0f); c.emit_8(op);
	x86_modrm_rr(c, dst, src);
}

static inline void x86_movq_xmm_r64(basic_jit_cache &c, int xmm, int r)
{
#if defined(__x86_64__)
	c.emit_8(0x66); x86_rex(c, true, xmm, 0, r);
	c.emit_8(0x0f); c.emit_8(0x6e);
	x86_modrm_rr(c, xmm, r);
#else
	(void)c; (void)xmm; (void)r;
#endif
}

static inline void x86_movq_r64_xmm(basic_jit_cache &c, int r, int xmm)
{
#if defined(__x86_64__)
	c.emit_8(0x66); x86_rex(c, true, xmm, 0, r);
	c.emit_8(0x0f); c.emit_8(0x7e);
	x86_modrm_rr(c, xmm, r);
#else
	(void)c; (void)r; (void)xmm;
#endif
}

static inline void x86_pmovmskb(basic_jit_cache &c, int dst32, int xmm)
{
	c.emit_8(0x66); x86_rex(c, false, dst32, 0, xmm);
	c.emit_8(0x0f); c.emit_8(0xd7);
	x86_modrm_rr(c, dst32, xmm);
}

static inline void x86_psllq_imm(basic_jit_cache &c, int xmm, uint8 imm)
{
	c.emit_8(0x66); x86_rex(c, false, 0, 0, xmm);
	c.emit_8(0x0f); c.emit_8(0x73);
	x86_modrm_rr(c, 6, xmm);
	c.emit_8(imm);
}

static inline void x86_psrlq_imm(basic_jit_cache &c, int xmm, uint8 imm)
{
	c.emit_8(0x66); x86_rex(c, false, 0, 0, xmm);
	c.emit_8(0x0f); c.emit_8(0x73);
	x86_modrm_rr(c, 2, xmm);
	c.emit_8(imm);
}

// ---- ABI-portable C helper call builders (SysV AMD64 vs cdecl x86_32) ------

static inline void x86_call_0(basic_jit_cache &c, uintptr fn)
{
	x86_emit_call_target(c, fn);
}

static inline void x86_call_1p(basic_jit_cache &c, uintptr fn, int r0)
{
#if defined(__x86_64__)
	x86_mov_p_p(c, XE_RDI, r0);
#else
	x86_mov_mp_p(c, XE_RSP, 0, r0);
#endif
	x86_emit_call_target(c, fn);
}

static inline void x86_call_1u(basic_jit_cache &c, uintptr fn, int r0)
{
#if defined(__x86_64__)
	x86_mov_r32_r32(c, XE_RDI, r0);
#else
	x86_mov_m32_r32(c, XE_RSP, 0, r0);
#endif
	x86_emit_call_target(c, fn);
}

static inline void x86_call_1i(basic_jit_cache &c, uintptr fn, uint32 imm0)
{
#if defined(__x86_64__)
	x86_mov_r32_imm(c, XE_RDI, imm0);
#else
	x86_mov_m32_imm(c, XE_RSP, 0, imm0);
#endif
	x86_emit_call_target(c, fn);
}

static inline void x86_call_2pp(basic_jit_cache &c, uintptr fn, int r0, int r1)
{
#if defined(__x86_64__)
	x86_mov_p_p(c, XE_RDI, r0);
	x86_mov_p_p(c, XE_RSI, r1);
#else
	x86_mov_mp_p(c, XE_RSP, 0, r0);
	x86_mov_mp_p(c, XE_RSP, 4, r1);
#endif
	x86_emit_call_target(c, fn);
}

static inline void x86_call_2pu(basic_jit_cache &c, uintptr fn, int r0, int r1)
{
#if defined(__x86_64__)
	x86_mov_p_p(c, XE_RDI, r0);
	x86_mov_r32_r32(c, XE_RSI, r1);
#else
	x86_mov_mp_p(c, XE_RSP, 0, r0);
	x86_mov_m32_r32(c, XE_RSP, 4, r1);
#endif
	x86_emit_call_target(c, fn);
}

static inline void x86_call_2pi(basic_jit_cache &c, uintptr fn, int r0, uint32 imm1)
{
#if defined(__x86_64__)
	x86_mov_p_p(c, XE_RDI, r0);
	x86_mov_r32_imm(c, XE_RSI, imm1);
#else
	x86_mov_mp_p(c, XE_RSP, 0, r0);
	x86_mov_m32_imm(c, XE_RSP, 4, imm1);
#endif
	x86_emit_call_target(c, fn);
}

static inline void x86_call_2uu(basic_jit_cache &c, uintptr fn, int r0, int r1)
{
#if defined(__x86_64__)
	x86_mov_r32_r32(c, XE_RDI, r0);
	x86_mov_r32_r32(c, XE_RSI, r1);
#else
	x86_mov_m32_r32(c, XE_RSP, 0, r0);
	x86_mov_m32_r32(c, XE_RSP, 4, r1);
#endif
	x86_emit_call_target(c, fn);
}

static inline void x86_call_3puu(basic_jit_cache &c, uintptr fn, int r0, int r1, int r2)
{
#if defined(__x86_64__)
	x86_mov_p_p(c, XE_RDI, r0);
	x86_mov_r32_r32(c, XE_RSI, r1);
	x86_mov_r32_r32(c, XE_RDX, r2);
#else
	x86_mov_mp_p(c, XE_RSP, 0, r0);
	x86_mov_m32_r32(c, XE_RSP, 4, r1);
	x86_mov_m32_r32(c, XE_RSP, 8, r2);
#endif
	x86_emit_call_target(c, fn);
}

static inline void x86_call_3pui(basic_jit_cache &c, uintptr fn, int r0, int r1, uint32 imm2)
{
#if defined(__x86_64__)
	x86_mov_p_p(c, XE_RDI, r0);
	x86_mov_r32_r32(c, XE_RSI, r1);
	x86_mov_r32_imm(c, XE_RDX, imm2);
#else
	x86_mov_mp_p(c, XE_RSP, 0, r0);
	x86_mov_m32_r32(c, XE_RSP, 4, r1);
	x86_mov_m32_imm(c, XE_RSP, 8, imm2);
#endif
	x86_emit_call_target(c, fn);
}

static inline void x86_call_3pii(basic_jit_cache &c, uintptr fn, int r0, uint32 imm1, uint32 imm2)
{
#if defined(__x86_64__)
	x86_mov_p_p(c, XE_RDI, r0);
	x86_mov_r32_imm(c, XE_RSI, imm1);
	x86_mov_r32_imm(c, XE_RDX, imm2);
#else
	x86_mov_mp_p(c, XE_RSP, 0, r0);
	x86_mov_m32_imm(c, XE_RSP, 4, imm1);
	x86_mov_m32_imm(c, XE_RSP, 8, imm2);
#endif
	x86_emit_call_target(c, fn);
}

static inline void x86_call_3uuu(basic_jit_cache &c, uintptr fn, int r0, int r1, int r2)
{
#if defined(__x86_64__)
	x86_mov_r32_r32(c, XE_RDI, r0);
	x86_mov_r32_r32(c, XE_RSI, r1);
	x86_mov_r32_r32(c, XE_RDX, r2);
#else
	x86_mov_m32_r32(c, XE_RSP, 0, r0);
	x86_mov_m32_r32(c, XE_RSP, 4, r1);
	x86_mov_m32_r32(c, XE_RSP, 8, r2);
#endif
	x86_emit_call_target(c, fn);
}

// Call uint64 fn(uint32 ea) and land 64-bit bit-pattern into xmm dst (FD)
static inline void x86_call_u64_to_xmm(basic_jit_cache &c, uintptr fn, int ea_reg, int xmm_dst)
{
	x86_call_1u(c, fn, ea_reg);
#if defined(__x86_64__)
	x86_movq_xmm_r64(c, xmm_dst, XE_RAX);
#else
	// cdecl returns uint64 in edx:eax
	x86_mov_m32_r32(c, XE_RSP, 36, XE_RAX);
	x86_mov_m32_r32(c, XE_RSP, 40, XE_RDX);
	x86_movsd_xmm_m(c, xmm_dst, XE_RSP, 36);
#endif
}

// Call void fn(uint32 ea, uint64 val_bits_from_xmm)
static inline void x86_call_u32_xmm64(basic_jit_cache &c, uintptr fn, int ea_reg, int xmm_src)
{
#if defined(__x86_64__)
	x86_mov_r32_r32(c, XE_RDI, ea_reg);
	x86_movq_r64_xmm(c, XE_RSI, xmm_src);
#else
	x86_mov_m32_r32(c, XE_RSP, 0, ea_reg);
	x86_movsd_m_xmm(c, XE_RSP, 4, xmm_src);
#endif
	x86_emit_call_target(c, fn);
}

// Call double fn(powerpc_cpu *, double, double) -> FD (xmm7)
static inline void x86_call_fp2(basic_jit_cache &c, uintptr fn, int xmm_a, int xmm_b)
{
#if defined(__x86_64__)
	x86_mov_p_p(c, XE_RDI, XE_CPU);
	x86_movsd_xmm_xmm(c, 0, xmm_a);
	x86_movsd_xmm_xmm(c, 1, xmm_b);
	x86_emit_call_target(c, fn);
	x86_movsd_xmm_xmm(c, XE_FD, 0);
#else
	x86_mov_mp_p(c, XE_RSP, 0, XE_CPU);
	x86_movsd_m_xmm(c, XE_RSP, 4, xmm_a);
	x86_movsd_m_xmm(c, XE_RSP, 12, xmm_b);
	x86_emit_call_target(c, fn);
	// cdecl returns double in x87 ST(0): fstpl [esp+36]
	c.emit_8(0xdd); c.emit_8(0x5c); c.emit_8(0x24); c.emit_8(36);
	x86_movsd_xmm_m(c, XE_FD, XE_RSP, 36);
#endif
}

// Call double fn(powerpc_cpu *, double, double, double) -> FD (xmm7)
static inline void x86_call_fp3(basic_jit_cache &c, uintptr fn, int xmm_a, int xmm_b, int xmm_c)
{
#if defined(__x86_64__)
	x86_mov_p_p(c, XE_RDI, XE_CPU);
	x86_movsd_xmm_xmm(c, 0, xmm_a);
	x86_movsd_xmm_xmm(c, 1, xmm_b);
	x86_movsd_xmm_xmm(c, 2, xmm_c);
	x86_emit_call_target(c, fn);
	x86_movsd_xmm_xmm(c, XE_FD, 0);
#else
	x86_mov_mp_p(c, XE_RSP, 0, XE_CPU);
	x86_movsd_m_xmm(c, XE_RSP, 4, xmm_a);
	x86_movsd_m_xmm(c, XE_RSP, 12, xmm_b);
	x86_movsd_m_xmm(c, XE_RSP, 20, xmm_c);
	x86_emit_call_target(c, fn);
	// cdecl returns double in x87 ST(0): fstpl [esp+36]
	c.emit_8(0xdd); c.emit_8(0x5c); c.emit_8(0x24); c.emit_8(36);
	x86_movsd_xmm_m(c, XE_FD, XE_RSP, 36);
#endif
}

static inline void x86_ea_eax_0(basic_jit_cache &c)  { x86_mov_r32_r32(c, XE_RAX, XE_T1); }
static inline void x86_ea_eax_T2(basic_jit_cache &c) { x86_mov_r32_r32(c, XE_RAX, XE_T1); x86_alu_r32_r32(c, 0, XE_RAX, XE_T2); }
static inline void x86_ea_eax_im(basic_jit_cache &c, uint32 imm)
{
	x86_mov_r32_r32(c, XE_RAX, XE_T1);
	if (imm) x86_alu_r32_imm(c, 0, XE_RAX, imm);
}

static inline void x86_patch_rel8(basic_jit_cache &c, uint8 *j)
{
	intptr d = c.code_ptr() - (j + 2);
	assert(d >= -128 && d <= 127);
	j[1] = (uint8)d;
}

#if defined(__x86_64__)
static inline uint8 *x86_emit_fastmem_guard(basic_jit_cache &c)
{
#if defined(__APPLE__) && !defined(MEM_BULK)
	x86_mov_r32_r32(c, XE_RCX, XE_RAX);
	x86_alu_r32_imm(c, 5, XE_RCX, 0x3000u);
	x86_alu_r32_imm(c, 7, XE_RCX, 0x5ff80000u - 0x3000u);
#else
	x86_alu_r32_imm(c, 7, XE_RAX, 0x5ff80000u);
#endif
	uint8 *j_slow = c.code_ptr();
	x86_jcc_rel8(c, XE_CC_AE, 0);
	return j_slow;
}
#endif

#endif /* X86_EMIT_H */
