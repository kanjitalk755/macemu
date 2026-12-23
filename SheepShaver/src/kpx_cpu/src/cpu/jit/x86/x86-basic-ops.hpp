// x86-basic-ops.hpp - Pure-C++ x86_64 & x86_32 basic Kheperix JIT backend ops
// SPDX-License-Identifier: GPL-2.0-or-later

#ifdef DYNGEN_IMPL
#include "cpu/jit/x86/x86-emit.hpp"

static inline void x86_emit_mem_load(basic_jit_cache &c, int sz, bool is_signed, uintptr helper)
{
#if defined(__x86_64__)
	uint8 *j_slow = x86_emit_fastmem_guard(c);
	if (sz == 1) {
		if (is_signed) x86_movsx_r32_m8_bi(c, XE_T0, XE_VMBASE, XE_RAX);
		else           x86_movzx_r32_m8_bi(c, XE_T0, XE_VMBASE, XE_RAX);
	} else if (sz == 2) {
		x86_movzx_r32_m16_bi(c, XE_T0, XE_VMBASE, XE_RAX);
		x86_bswap_r32(c, XE_T0);
		x86_shift_imm(c, is_signed ? 7 : 5, XE_T0, 16);
	} else {
		x86_mov_r32_m32_bi(c, XE_T0, XE_VMBASE, XE_RAX);
		x86_bswap_r32(c, XE_T0);
	}
	uint8 *j_done = c.code_ptr();
	x86_jmp_rel8(c, 0);
	x86_patch_rel8(c, j_slow);
	x86_call_1u(c, helper, XE_RAX);
	if (is_signed && sz == 1)      x86_movsx_r32_r8(c, XE_T0, XE_RAX);
	else if (is_signed && sz == 2) x86_movsx_r32_r16(c, XE_T0, XE_RAX);
	else                           x86_mov_r32_r32(c, XE_T0, XE_RAX);
	x86_patch_rel8(c, j_done);
#else
	x86_call_1u(c, helper, XE_RAX);
	if (is_signed && sz == 1)      x86_movsx_r32_r8(c, XE_T0, XE_RAX);
	else if (is_signed && sz == 2) x86_movsx_r32_r16(c, XE_T0, XE_RAX);
	else                           x86_mov_r32_r32(c, XE_T0, XE_RAX);
#endif
}

static inline void x86_emit_mem_store(basic_jit_cache &c, int sz, uintptr helper)
{
#if defined(__x86_64__)
	uint8 *j_slow = x86_emit_fastmem_guard(c);
	if (sz == 1) {
		x86_mov_m8_r8_bi(c, XE_VMBASE, XE_RAX, XE_T0);
	} else if (sz == 2) {
		x86_mov_r32_r32(c, XE_RCX, XE_T0);
		x86_rol_r16_8(c, XE_RCX);
		x86_mov_m16_r16_bi(c, XE_VMBASE, XE_RAX, XE_RCX);
	} else {
		x86_mov_r32_r32(c, XE_RCX, XE_T0);
		x86_bswap_r32(c, XE_RCX);
		x86_mov_m32_r32_bi(c, XE_VMBASE, XE_RAX, XE_RCX);
	}
	uint8 *j_done = c.code_ptr();
	x86_jmp_rel8(c, 0);
	x86_patch_rel8(c, j_slow);
	x86_call_2uu(c, helper, XE_RAX, XE_T0);
	x86_patch_rel8(c, j_done);
#else
	x86_call_2uu(c, helper, XE_RAX, XE_T0);
#endif
}
static inline void x86_emit_execute(basic_jit_cache &c, unsigned long expected_offset)
{
	const uint8 *prologue_start = c.code_ptr();
#if defined(__x86_64__)
	// push rbx; push rbp; push r12..r15; sub rsp,8; mov rbp,rsi; movabs rbx,VMBaseDiff; jmp rdi
	c.emit_8(0x53); c.emit_8(0x55);
	c.emit_8(0x41); c.emit_8(0x54); c.emit_8(0x41); c.emit_8(0x55);
	c.emit_8(0x41); c.emit_8(0x56); c.emit_8(0x41); c.emit_8(0x57);
	c.emit_8(0x48); c.emit_8(0x83); c.emit_8(0xec); c.emit_8(0x08);
	c.emit_8(0x48); c.emit_8(0x89); c.emit_8(0xf5);
	{
		uintptr vmbase = kpx_vm_base();
#if DIRECT_ADDRESSING
		if (!vmbase) kpx_jit_unimplemented_op("x86_64 fastmem: VMBaseDiff is 0");
#endif
		x86_mov_p_imm(c, XE_VMBASE, vmbase);
	}
	c.emit_8(0xff); c.emit_8(0xe7);
	assert((unsigned long)(c.code_ptr() - prologue_start) == expected_offset);
	// epilogue: add rsp,8; pop r15..r12; pop rbp; pop rbx; ret
	c.emit_8(0x48); c.emit_8(0x83); c.emit_8(0xc4); c.emit_8(0x08);
	c.emit_8(0x41); c.emit_8(0x5f); c.emit_8(0x41); c.emit_8(0x5e);
	c.emit_8(0x41); c.emit_8(0x5d); c.emit_8(0x41); c.emit_8(0x5c);
	c.emit_8(0x5d); c.emit_8(0x5b); c.emit_8(0xc3);
#else
	// push ebp; push ebx; push esi; push edi; mov eax,[esp+20]; mov ebp,[esp+24]; sub esp,44; jmp eax (17 bytes)
	c.emit_8(0x55); c.emit_8(0x53); c.emit_8(0x56); c.emit_8(0x57);
	c.emit_8(0x8b); c.emit_8(0x44); c.emit_8(0x24); c.emit_8(0x14);
	c.emit_8(0x8b); c.emit_8(0x6c); c.emit_8(0x24); c.emit_8(0x18);
	c.emit_8(0x83); c.emit_8(0xec); c.emit_8(0x2c);
	c.emit_8(0xff); c.emit_8(0xe0);
	assert((unsigned long)(c.code_ptr() - prologue_start) == expected_offset);
	// epilogue: add esp,44; pop edi; pop esi; pop ebx; pop ebp; ret
	c.emit_8(0x83); c.emit_8(0xc4); c.emit_8(0x2c);
	c.emit_8(0x5f); c.emit_8(0x5e); c.emit_8(0x5b); c.emit_8(0x5d); c.emit_8(0xc3);
#endif
}
#endif // DYNGEN_IMPL

#if defined(__x86_64__)
DEFINE_CST(op_exec_return_offset, 0x1dL)
#else
DEFINE_CST(op_exec_return_offset, 0x11L)
#endif

// ---- Invokes (normal & direct) ---------------------------------------------
#define KPX_X86_INV1(NAME, ...) \
	KPX_OP1(gen_op_invoke##NAME, __VA_ARGS__) \
	KPX_OP1(gen_op_invoke_direct##NAME, __VA_ARGS__)
#define KPX_X86_INV2(NAME, ...) \
	KPX_OP2(gen_op_invoke##NAME, __VA_ARGS__) \
	KPX_OP2(gen_op_invoke_direct##NAME, __VA_ARGS__)
#define KPX_X86_INV3(NAME, ...) \
	KPX_OP3(gen_op_invoke##NAME, __VA_ARGS__) \
	KPX_OP3(gen_op_invoke_direct##NAME, __VA_ARGS__)

KPX_X86_INV1(, x86_call_0(*this, (uintptr)param1);)
KPX_X86_INV1(_T0, x86_call_1u(*this, (uintptr)param1, XE_T0);)
KPX_X86_INV1(_T0_T1, x86_call_2uu(*this, (uintptr)param1, XE_T0, XE_T1);)
KPX_X86_INV1(_T0_T1_T2, x86_call_3uuu(*this, (uintptr)param1, XE_T0, XE_T1, XE_T2);)
KPX_X86_INV1(_T0_ret_T0, x86_call_1u(*this, (uintptr)param1, XE_T0); x86_mov_r32_r32(*this, XE_T0, XE_RAX);)
KPX_X86_INV2(_im, x86_call_1i(*this, (uintptr)param1, (uint32)param2);)
KPX_X86_INV1(_CPU, x86_call_1p(*this, (uintptr)param1, XE_CPU);)
KPX_X86_INV1(_CPU_T0, x86_call_2pu(*this, (uintptr)param1, XE_CPU, XE_T0);)
KPX_X86_INV2(_CPU_im, x86_call_2pi(*this, (uintptr)param1, XE_CPU, (uint32)param2);)
KPX_X86_INV3(_CPU_im_im, x86_call_3pii(*this, (uintptr)param1, XE_CPU, (uint32)param2, (uint32)param3);)
KPX_X86_INV1(_CPU_A0_ret_A0, x86_call_2pp(*this, (uintptr)param1, XE_CPU, XE_T0); x86_mov_p_p(*this, XE_T0, XE_RAX);)
#undef KPX_X86_INV1
#undef KPX_X86_INV2
#undef KPX_X86_INV3

// ---- Control & execute prologue/epilogue -----------------------------------
KPX_OP1(gen_op_jmp_fast, x86_emit_jmp_target(*this, (uintptr)param1);)
KPX_OP1(gen_op_jmp_slow, x86_emit_jmp_target(*this, (uintptr)param1);)
KPX_OP0(gen_op_jmp_A0,   x86_jmp_r(*this, XE_T0);)
KPX_OP0(gen_op_execute, x86_emit_execute(*this, op_exec_return_offset);)

// ---- Moves & extends -------------------------------------------------------
KPX_OP0(gen_op_mov_32_T0_0,  x86_xor_zero(*this, XE_T0);)
KPX_OP0(gen_op_mov_32_T1_0,  x86_xor_zero(*this, XE_T1);)
KPX_OP0(gen_op_mov_32_T2_0,  x86_xor_zero(*this, XE_T2);)
KPX_OP0(gen_op_mov_32_T0_T1, x86_mov_r32_r32(*this, XE_T0, XE_T1);)
KPX_OP0(gen_op_mov_32_T0_T2, x86_mov_r32_r32(*this, XE_T0, XE_T2);)
KPX_OP0(gen_op_mov_32_T1_T0, x86_mov_r32_r32(*this, XE_T1, XE_T0);)
KPX_OP0(gen_op_mov_32_T1_T2, x86_mov_r32_r32(*this, XE_T1, XE_T2);)
KPX_OP0(gen_op_mov_32_T2_T0, x86_mov_r32_r32(*this, XE_T2, XE_T0);)
KPX_OP0(gen_op_mov_32_T2_T1, x86_mov_r32_r32(*this, XE_T2, XE_T1);)
KPX_OP1(gen_op_mov_32_T0_im, x86_mov_r32_imm(*this, XE_T0, (uint32)param1);)
KPX_OP1(gen_op_mov_32_T1_im, x86_mov_r32_imm(*this, XE_T1, (uint32)param1);)
KPX_OP1(gen_op_mov_32_T2_im, x86_mov_r32_imm(*this, XE_T2, (uint32)param1);)
KPX_OP1(gen_op_mov_ad_A0_im, x86_mov_p_imm(*this, XE_T0, (uintptr)param1);)
KPX_OP1(gen_op_mov_ad_A1_im, x86_mov_p_imm(*this, XE_T1, (uintptr)param1);)
KPX_OP1(gen_op_mov_ad_A2_im, x86_mov_p_imm(*this, XE_T2, (uintptr)param1);)

KPX_OP0(gen_op_se_8_32_T0,  x86_movsx_r32_r8(*this, XE_T0, XE_T0);)
KPX_OP0(gen_op_se_16_32_T0, x86_movsx_r32_r16(*this, XE_T0, XE_T0);)
KPX_OP0(gen_op_se_16_32_T1, x86_movsx_r32_r16(*this, XE_T1, XE_T1);)
KPX_OP0(gen_op_ze_8_32_T0,  x86_movzx_r32_r8(*this, XE_T0, XE_T0);)
KPX_OP0(gen_op_ze_16_32_T0, x86_movzx_r32_r16(*this, XE_T0, XE_T0);)
KPX_OP0(gen_op_bswap_16_T0, x86_bswap_r32(*this, XE_T0); x86_shift_imm(*this, 5, XE_T0, 16);)
KPX_OP0(gen_op_bswap_32_T0, x86_bswap_r32(*this, XE_T0);)

// ---- ALU -------------------------------------------------------------------
KPX_OP0(gen_op_add_32_T0_1, x86_alu_r32_imm(*this, 0, XE_T0, 1);)
KPX_OP0(gen_op_add_32_T0_2, x86_alu_r32_imm(*this, 0, XE_T0, 2);)
KPX_OP0(gen_op_add_32_T0_4, x86_alu_r32_imm(*this, 0, XE_T0, 4);)
KPX_OP0(gen_op_add_32_T0_8, x86_alu_r32_imm(*this, 0, XE_T0, 8);)
KPX_OP0(gen_op_add_32_T1_1, x86_alu_r32_imm(*this, 0, XE_T1, 1);)
KPX_OP0(gen_op_add_32_T1_2, x86_alu_r32_imm(*this, 0, XE_T1, 2);)
KPX_OP0(gen_op_add_32_T1_4, x86_alu_r32_imm(*this, 0, XE_T1, 4);)
KPX_OP0(gen_op_add_32_T1_8, x86_alu_r32_imm(*this, 0, XE_T1, 8);)
KPX_OP0(gen_op_sub_32_T0_1, x86_alu_r32_imm(*this, 5, XE_T0, 1);)
KPX_OP0(gen_op_sub_32_T0_2, x86_alu_r32_imm(*this, 5, XE_T0, 2);)
KPX_OP0(gen_op_sub_32_T0_4, x86_alu_r32_imm(*this, 5, XE_T0, 4);)
KPX_OP0(gen_op_sub_32_T0_8, x86_alu_r32_imm(*this, 5, XE_T0, 8);)
KPX_OP0(gen_op_sub_32_T1_1, x86_alu_r32_imm(*this, 5, XE_T1, 1);)
KPX_OP0(gen_op_sub_32_T1_2, x86_alu_r32_imm(*this, 5, XE_T1, 2);)
KPX_OP0(gen_op_sub_32_T1_4, x86_alu_r32_imm(*this, 5, XE_T1, 4);)
KPX_OP0(gen_op_sub_32_T1_8, x86_alu_r32_imm(*this, 5, XE_T1, 8);)

KPX_OP0(gen_op_add_32_T0_T1, x86_alu_r32_r32(*this, 0, XE_T0, XE_T1);)
KPX_OP0(gen_op_add_32_T0_T2, x86_alu_r32_r32(*this, 0, XE_T0, XE_T2);)
KPX_OP0(gen_op_add_32_T1_T0, x86_alu_r32_r32(*this, 0, XE_T1, XE_T0);)
KPX_OP0(gen_op_add_32_T1_T2, x86_alu_r32_r32(*this, 0, XE_T1, XE_T2);)
KPX_OP1(gen_op_add_32_T0_im, x86_alu_r32_imm(*this, 0, XE_T0, (uint32)param1);)
KPX_OP1(gen_op_add_32_T1_im, x86_alu_r32_imm(*this, 0, XE_T1, (uint32)param1);)
KPX_OP0(gen_op_sub_32_T0_T1, x86_alu_r32_r32(*this, 5, XE_T0, XE_T1);)
KPX_OP0(gen_op_sub_32_T0_T2, x86_alu_r32_r32(*this, 5, XE_T0, XE_T2);)
KPX_OP0(gen_op_sub_32_T1_T0, x86_alu_r32_r32(*this, 5, XE_T1, XE_T0);)
KPX_OP0(gen_op_sub_32_T1_T2, x86_alu_r32_r32(*this, 5, XE_T1, XE_T2);)
KPX_OP1(gen_op_sub_32_T0_im, x86_alu_r32_imm(*this, 5, XE_T0, (uint32)param1);)
KPX_OP1(gen_op_sub_32_T1_im, x86_alu_r32_imm(*this, 5, XE_T1, (uint32)param1);)

KPX_OP0(gen_op_and_32_T0_T1,  x86_alu_r32_r32(*this, 4, XE_T0, XE_T1);)
KPX_OP1(gen_op_and_32_T0_im,  x86_alu_r32_imm(*this, 4, XE_T0, (uint32)param1);)
KPX_OP0(gen_op_or_32_T0_T1,   x86_alu_r32_r32(*this, 1, XE_T0, XE_T1);)
KPX_OP1(gen_op_or_32_T0_im,   x86_alu_r32_imm(*this, 1, XE_T0, (uint32)param1);)
KPX_OP0(gen_op_xor_32_T0_T1,  x86_alu_r32_r32(*this, 6, XE_T0, XE_T1);)
KPX_OP1(gen_op_xor_32_T0_im,  x86_alu_r32_imm(*this, 6, XE_T0, (uint32)param1);)
KPX_OP0(gen_op_andc_32_T0_T1, x86_mov_r32_r32(*this, XE_RAX, XE_T1); x86_not_r32(*this, XE_RAX); x86_alu_r32_r32(*this, 4, XE_T0, XE_RAX);)
KPX_OP0(gen_op_orc_32_T0_T1,  x86_mov_r32_r32(*this, XE_RAX, XE_T1); x86_not_r32(*this, XE_RAX); x86_alu_r32_r32(*this, 1, XE_T0, XE_RAX);)
KPX_OP0(gen_op_nand_32_T0_T1, x86_alu_r32_r32(*this, 4, XE_T0, XE_T1); x86_not_r32(*this, XE_T0);)
KPX_OP0(gen_op_nor_32_T0_T1,  x86_alu_r32_r32(*this, 1, XE_T0, XE_T1); x86_not_r32(*this, XE_T0);)
KPX_OP0(gen_op_eqv_32_T0_T1,  x86_alu_r32_r32(*this, 6, XE_T0, XE_T1); x86_not_r32(*this, XE_T0);)
KPX_OP0(gen_op_neg_32_T0,     x86_neg_r32(*this, XE_T0);)
KPX_OP0(gen_op_not_32_T0,     x86_xor_zero(*this, XE_RAX); x86_test_r32_r32(*this, XE_T0, XE_T0); x86_setcc(*this, XE_CC_E, XE_RAX); x86_mov_r32_r32(*this, XE_T0, XE_RAX);)
KPX_OP0(gen_op_not_32_T1,     x86_xor_zero(*this, XE_RAX); x86_test_r32_r32(*this, XE_T1, XE_T1); x86_setcc(*this, XE_CC_E, XE_RAX); x86_mov_r32_r32(*this, XE_T1, XE_RAX);)
KPX_OP0(gen_op_smul_32_T0_T1, x86_imul_r32_r32(*this, XE_T0, XE_T1);)
KPX_OP0(gen_op_umul_32_T0_T1, x86_imul_r32_r32(*this, XE_T0, XE_T1);)
KPX_OP0(gen_op_sdiv_32_T0_T1, x86_call_3puu(*this, (uintptr)&kpx_op_divw, XE_CPU, XE_T0, XE_T1); x86_mov_r32_r32(*this, XE_T0, XE_RAX);)
KPX_OP0(gen_op_udiv_32_T0_T1, x86_call_3puu(*this, (uintptr)&kpx_op_divwu, XE_CPU, XE_T0, XE_T1); x86_mov_r32_r32(*this, XE_T0, XE_RAX);)
KPX_OP0(gen_op_xchg_32_T0_T1, x86_mov_r32_r32(*this, XE_RAX, XE_T0); x86_mov_r32_r32(*this, XE_T0, XE_T1); x86_mov_r32_r32(*this, XE_T1, XE_RAX);)

// ---- Shifts & rotates ------------------------------------------------------
KPX_OP0(gen_op_lsl_32_T0_T1, x86_mov_r32_r32(*this, XE_RCX, XE_T1); x86_shift_cl(*this, 4, XE_T0);)
KPX_OP1(gen_op_lsl_32_T0_im, x86_shift_imm(*this, 4, XE_T0, (uint8)param1);)
KPX_OP0(gen_op_lsr_32_T0_T1, x86_mov_r32_r32(*this, XE_RCX, XE_T1); x86_shift_cl(*this, 5, XE_T0);)
KPX_OP1(gen_op_lsr_32_T0_im, x86_shift_imm(*this, 5, XE_T0, (uint8)param1);)
KPX_OP0(gen_op_asr_32_T0_T1, x86_mov_r32_r32(*this, XE_RCX, XE_T1); x86_shift_cl(*this, 7, XE_T0);)
KPX_OP1(gen_op_asr_32_T0_im, x86_shift_imm(*this, 7, XE_T0, (uint8)param1);)
KPX_OP0(gen_op_rol_32_T0_T1, x86_mov_r32_r32(*this, XE_RCX, XE_T1); x86_shift_cl(*this, 0, XE_T0);)
KPX_OP1(gen_op_rol_32_T0_im, x86_shift_imm(*this, 0, XE_T0, (uint8)param1);)
KPX_OP0(gen_op_ror_32_T0_T1, x86_mov_r32_r32(*this, XE_RCX, XE_T1); x86_shift_cl(*this, 1, XE_T0);)
KPX_OP1(gen_op_ror_32_T0_im, x86_shift_imm(*this, 1, XE_T0, (uint8)param1);)

// ---- Memory loads & stores -------------------------------------------------
#define KPX_X86_LOAD(SFX, SZ, SIGNED, HELPER) \
	KPX_OP0(gen_op_load_##SFX##_T0_T1_0,  x86_ea_eax_0(*this); x86_emit_mem_load(*this, SZ, SIGNED, (uintptr)&HELPER);) \
	KPX_OP0(gen_op_load_##SFX##_T0_T1_T2, x86_ea_eax_T2(*this); x86_emit_mem_load(*this, SZ, SIGNED, (uintptr)&HELPER);) \
	KPX_OP1(gen_op_load_##SFX##_T0_T1_im, x86_ea_eax_im(*this, (uint32)param1); x86_emit_mem_load(*this, SZ, SIGNED, (uintptr)&HELPER);)

#define KPX_X86_STORE(SFX, SZ, HELPER) \
	KPX_OP0(gen_op_store_##SFX##_T0_T1_0,  x86_ea_eax_0(*this); x86_emit_mem_store(*this, SZ, (uintptr)&HELPER);) \
	KPX_OP0(gen_op_store_##SFX##_T0_T1_T2, x86_ea_eax_T2(*this); x86_emit_mem_store(*this, SZ, (uintptr)&HELPER);) \
	KPX_OP1(gen_op_store_##SFX##_T0_T1_im, x86_ea_eax_im(*this, (uint32)param1); x86_emit_mem_store(*this, SZ, (uintptr)&HELPER);)

KPX_X86_LOAD(u8,  1, false, kpx_vm_read_1)
KPX_X86_LOAD(s8,  1, true,  kpx_vm_read_1)
KPX_X86_LOAD(u16, 2, false, kpx_vm_read_2)
KPX_X86_LOAD(s16, 2, true,  kpx_vm_read_2)
KPX_X86_LOAD(u32, 4, false, kpx_vm_read_4)
KPX_X86_LOAD(s32, 4, false, kpx_vm_read_4)
KPX_X86_STORE(8,  1, kpx_vm_write_1)
KPX_X86_STORE(16, 2, kpx_vm_write_2)
KPX_X86_STORE(32, 4, kpx_vm_write_4)
#undef KPX_X86_LOAD
#undef KPX_X86_STORE
