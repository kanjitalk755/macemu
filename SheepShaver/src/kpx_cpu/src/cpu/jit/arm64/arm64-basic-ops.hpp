// arm64-basic-ops.hpp - Pure-C++ ARM64 basic Kheperix JIT backend ops
// (C) 2026 Sierra Burkhart (PocketShaver arm64 JIT backend)
// SPDX-License-Identifier: GPL-2.0-or-later

#ifdef DYNGEN_IMPL
#include "cpu/jit/arm64/arm64-emit.hpp"

static inline void a64_emit_mem_load(basic_jit_cache &c, int sz, bool is_signed, uintptr helper)
{
	a64_emit_fastmem_guard(c, (sz == 1) ? 1 : 2);
	if (sz == 1) {
		c.emit_32(a64_ldrb_uxtw(0, A64_VMBASE, 0));
	} else if (sz == 2) {
		c.emit_32(a64_ldrh_uxtw(0, A64_VMBASE, 0));
		c.emit_32(a64_rev16(0, 0));
	} else {
		c.emit_32(a64_ldr_w_uxtw(0, A64_VMBASE, 0));
		c.emit_32(a64_rev(0, 0));
	}
	c.emit_32(a64_b(6 * 4));
	a64_emit_call(c, helper);
	if (is_signed && sz == 1) c.emit_32(a64_sxtb(A64_T0, 0));
	else if (is_signed && sz == 2) c.emit_32(a64_sxth(A64_T0, 0));
	else c.emit_32(a64_mov_w(A64_T0, 0));
}

static inline void a64_emit_mem_store(basic_jit_cache &c, int sz, uintptr helper)
{
	c.emit_32(a64_mov_w(1, A64_T0));
	a64_emit_fastmem_guard(c, (sz == 1) ? 1 : 2);
	if (sz == 1) {
		c.emit_32(a64_strb_uxtw(1, A64_VMBASE, 0));
	} else if (sz == 2) {
		c.emit_32(a64_rev16(A64_X16, 1));
		c.emit_32(a64_strh_uxtw(A64_X16, A64_VMBASE, 0));
	} else {
		c.emit_32(a64_rev(A64_X16, 1));
		c.emit_32(a64_str_w_uxtw(A64_X16, A64_VMBASE, 0));
	}
	c.emit_32(a64_b(6 * 4));
	a64_emit_call(c, helper);
}
static inline void a64_emit_execute(basic_jit_cache &c, unsigned long expected_offset)
{
	const uint8 *prologue_start = c.code_ptr();
	const uintptr vmbase = kpx_vm_base();
#if DIRECT_ADDRESSING
	if (!vmbase) kpx_jit_unimplemented_op("op_execute: vm_init() must precede JIT construction");
#endif
	c.emit_32(a64_stp_x_pre(A64_FP, A64_LR, A64_SP, -0x60));
	c.emit_32(a64_mov_from_sp(A64_FP));
	c.emit_32(a64_stp_x(A64_CPU, A64_T0, A64_SP, 0x10));
	c.emit_32(a64_stp_x(A64_T1, A64_T2, A64_SP, 0x20));
	c.emit_32(a64_stp_x(A64_VMBASE, A64_VD, A64_SP, 0x30));
	c.emit_32(a64_stp_d(8, 9, A64_SP, 0x40));
	c.emit_32(a64_stp_d(10, 11, A64_SP, 0x50));
	c.emit_32(a64_mov_x(A64_CPU, 1));
	a64_emit_mov_imm64(c, A64_VMBASE, (uint64)vmbase);
	c.emit_32(a64_br(0));
	assert((unsigned long)(c.code_ptr() - prologue_start) == expected_offset);
	c.emit_32(a64_ldp_d(10, 11, A64_SP, 0x50));
	c.emit_32(a64_ldp_d(8, 9, A64_SP, 0x40));
	c.emit_32(a64_ldp_x(A64_VMBASE, A64_VD, A64_SP, 0x30));
	c.emit_32(a64_ldp_x(A64_T1, A64_T2, A64_SP, 0x20));
	c.emit_32(a64_ldp_x(A64_CPU, A64_T0, A64_SP, 0x10));
	c.emit_32(a64_ldp_x_post(A64_FP, A64_LR, A64_SP, 0x60));
	c.emit_32(a64_ret());
}
#endif // DYNGEN_IMPL

DEFINE_CST(op_exec_return_offset, 0x34L)

// ---- Invokes (normal & direct) ---------------------------------------------
#define KPX_A64_INV1(NAME, ...) \
	KPX_OP1(gen_op_invoke##NAME, __VA_ARGS__) \
	KPX_OP1(gen_op_invoke_direct##NAME, __VA_ARGS__)
#define KPX_A64_INV2(NAME, ...) \
	KPX_OP2(gen_op_invoke##NAME, __VA_ARGS__) \
	KPX_OP2(gen_op_invoke_direct##NAME, __VA_ARGS__)
#define KPX_A64_INV3(NAME, ...) \
	KPX_OP3(gen_op_invoke##NAME, __VA_ARGS__) \
	KPX_OP3(gen_op_invoke_direct##NAME, __VA_ARGS__)

KPX_A64_INV1(, a64_emit_call(*this, (uintptr)param1);)
KPX_A64_INV1(_T0, emit_32(a64_mov_w(0, A64_T0)); a64_emit_call(*this, (uintptr)param1);)
KPX_A64_INV1(_T0_T1, emit_32(a64_mov_w(0, A64_T0)); emit_32(a64_mov_w(1, A64_T1)); a64_emit_call(*this, (uintptr)param1);)
KPX_A64_INV1(_T0_T1_T2, emit_32(a64_mov_w(0, A64_T0)); emit_32(a64_mov_w(1, A64_T1)); emit_32(a64_mov_w(2, A64_T2)); a64_emit_call(*this, (uintptr)param1);)
KPX_A64_INV1(_T0_ret_T0, emit_32(a64_mov_w(0, A64_T0)); a64_emit_call(*this, (uintptr)param1); emit_32(a64_mov_w(A64_T0, 0));)
KPX_A64_INV2(_im, a64_emit_mov_imm32(*this, 0, (uint32)param2); a64_emit_call(*this, (uintptr)param1);)
KPX_A64_INV1(_CPU, emit_32(a64_mov_x(0, A64_CPU)); a64_emit_call(*this, (uintptr)param1);)
KPX_A64_INV1(_CPU_T0, emit_32(a64_mov_x(0, A64_CPU)); emit_32(a64_mov_w(1, A64_T0)); a64_emit_call(*this, (uintptr)param1);)
KPX_A64_INV2(_CPU_im, emit_32(a64_mov_x(0, A64_CPU)); a64_emit_mov_imm32(*this, 1, (uint32)param2); a64_emit_call(*this, (uintptr)param1);)
KPX_A64_INV3(_CPU_im_im, emit_32(a64_mov_x(0, A64_CPU)); a64_emit_mov_imm32(*this, 1, (uint32)param2); a64_emit_mov_imm32(*this, 2, (uint32)param3); a64_emit_call(*this, (uintptr)param1);)
KPX_A64_INV1(_CPU_A0_ret_A0, emit_32(a64_mov_x(0, A64_CPU)); emit_32(a64_mov_x(1, A64_T0)); a64_emit_call(*this, (uintptr)param1); emit_32(a64_mov_x(A64_T0, 0));)
#undef KPX_A64_INV1
#undef KPX_A64_INV2
#undef KPX_A64_INV3

// ---- Control & execute prologue/epilogue -----------------------------------
KPX_OP1(gen_op_jmp_fast, { intptr rel = (intptr)param1 - (intptr)code_ptr(); if (rel >= -(intptr)0x8000000 && rel < (intptr)0x8000000) emit_32(a64_b(rel)); else a64_emit_jmp_abs(*this, (uintptr)param1); })
KPX_OP1(gen_op_jmp_slow, a64_emit_jmp_abs(*this, (uintptr)param1);)
KPX_OP0(gen_op_jmp_A0, emit_32(a64_br(A64_T0));)
KPX_OP0(gen_op_execute, a64_emit_execute(*this, op_exec_return_offset);)

// ---- Moves & extends -------------------------------------------------------
KPX_OP0(gen_op_mov_32_T0_0, emit_32(a64_mov_w(A64_T0, A64_ZR));)
KPX_OP0(gen_op_mov_32_T1_0, emit_32(a64_mov_w(A64_T1, A64_ZR));)
KPX_OP0(gen_op_mov_32_T2_0, emit_32(a64_mov_w(A64_T2, A64_ZR));)
KPX_OP0(gen_op_mov_32_T0_T1, emit_32(a64_mov_w(A64_T0, A64_T1));)
KPX_OP0(gen_op_mov_32_T0_T2, emit_32(a64_mov_w(A64_T0, A64_T2));)
KPX_OP0(gen_op_mov_32_T1_T0, emit_32(a64_mov_w(A64_T1, A64_T0));)
KPX_OP0(gen_op_mov_32_T1_T2, emit_32(a64_mov_w(A64_T1, A64_T2));)
KPX_OP0(gen_op_mov_32_T2_T0, emit_32(a64_mov_w(A64_T2, A64_T0));)
KPX_OP0(gen_op_mov_32_T2_T1, emit_32(a64_mov_w(A64_T2, A64_T1));)
KPX_OP1(gen_op_mov_32_T0_im, a64_emit_mov_imm32(*this, A64_T0, (uint32)param1);)
KPX_OP1(gen_op_mov_32_T1_im, a64_emit_mov_imm32(*this, A64_T1, (uint32)param1);)
KPX_OP1(gen_op_mov_32_T2_im, a64_emit_mov_imm32(*this, A64_T2, (uint32)param1);)
KPX_OP1(gen_op_mov_ad_A0_im, a64_emit_mov_imm64(*this, A64_T0, (uint64)(uintptr)param1);)
KPX_OP1(gen_op_mov_ad_A1_im, a64_emit_mov_imm64(*this, A64_T1, (uint64)(uintptr)param1);)
KPX_OP1(gen_op_mov_ad_A2_im, a64_emit_mov_imm64(*this, A64_T2, (uint64)(uintptr)param1);)

KPX_OP0(gen_op_se_8_32_T0,  emit_32(a64_sxtb(A64_T0, A64_T0));)
KPX_OP0(gen_op_se_16_32_T0, emit_32(a64_sxth(A64_T0, A64_T0));)
KPX_OP0(gen_op_se_16_32_T1, emit_32(a64_sxth(A64_T1, A64_T1));)
KPX_OP0(gen_op_ze_8_32_T0,  emit_32(a64_uxtb(A64_T0, A64_T0));)
KPX_OP0(gen_op_ze_16_32_T0, emit_32(a64_uxth(A64_T0, A64_T0));)
KPX_OP0(gen_op_bswap_16_T0, emit_32(a64_uxth(A64_T0, A64_T0)); emit_32(a64_rev16(A64_T0, A64_T0));)
KPX_OP0(gen_op_bswap_32_T0, emit_32(a64_rev(A64_T0, A64_T0));)

// ---- ALU -------------------------------------------------------------------
KPX_OP0(gen_op_add_32_T0_1, emit_32(a64_add_imm(A64_T0, A64_T0, 1));)
KPX_OP0(gen_op_add_32_T0_2, emit_32(a64_add_imm(A64_T0, A64_T0, 2));)
KPX_OP0(gen_op_add_32_T0_4, emit_32(a64_add_imm(A64_T0, A64_T0, 4));)
KPX_OP0(gen_op_add_32_T0_8, emit_32(a64_add_imm(A64_T0, A64_T0, 8));)
KPX_OP0(gen_op_add_32_T1_1, emit_32(a64_add_imm(A64_T1, A64_T1, 1));)
KPX_OP0(gen_op_add_32_T1_2, emit_32(a64_add_imm(A64_T1, A64_T1, 2));)
KPX_OP0(gen_op_add_32_T1_4, emit_32(a64_add_imm(A64_T1, A64_T1, 4));)
KPX_OP0(gen_op_add_32_T1_8, emit_32(a64_add_imm(A64_T1, A64_T1, 8));)
KPX_OP0(gen_op_sub_32_T0_1, emit_32(a64_sub_imm(A64_T0, A64_T0, 1));)
KPX_OP0(gen_op_sub_32_T0_2, emit_32(a64_sub_imm(A64_T0, A64_T0, 2));)
KPX_OP0(gen_op_sub_32_T0_4, emit_32(a64_sub_imm(A64_T0, A64_T0, 4));)
KPX_OP0(gen_op_sub_32_T0_8, emit_32(a64_sub_imm(A64_T0, A64_T0, 8));)
KPX_OP0(gen_op_sub_32_T1_1, emit_32(a64_sub_imm(A64_T1, A64_T1, 1));)
KPX_OP0(gen_op_sub_32_T1_2, emit_32(a64_sub_imm(A64_T1, A64_T1, 2));)
KPX_OP0(gen_op_sub_32_T1_4, emit_32(a64_sub_imm(A64_T1, A64_T1, 4));)
KPX_OP0(gen_op_sub_32_T1_8, emit_32(a64_sub_imm(A64_T1, A64_T1, 8));)

KPX_OP0(gen_op_add_32_T0_T1, emit_32(a64_add_reg(A64_T0, A64_T0, A64_T1));)
KPX_OP0(gen_op_add_32_T0_T2, emit_32(a64_add_reg(A64_T0, A64_T0, A64_T2));)
KPX_OP0(gen_op_add_32_T1_T0, emit_32(a64_add_reg(A64_T1, A64_T1, A64_T0));)
KPX_OP0(gen_op_add_32_T1_T2, emit_32(a64_add_reg(A64_T1, A64_T1, A64_T2));)
KPX_OP1(gen_op_add_32_T0_im, a64_emit_mov_imm32(*this, A64_X16, (uint32)param1); emit_32(a64_add_reg(A64_T0, A64_T0, A64_X16));)
KPX_OP1(gen_op_add_32_T1_im, a64_emit_mov_imm32(*this, A64_X16, (uint32)param1); emit_32(a64_add_reg(A64_T1, A64_T1, A64_X16));)
KPX_OP0(gen_op_sub_32_T0_T1, emit_32(a64_sub_reg(A64_T0, A64_T0, A64_T1));)
KPX_OP0(gen_op_sub_32_T0_T2, emit_32(a64_sub_reg(A64_T0, A64_T0, A64_T2));)
KPX_OP0(gen_op_sub_32_T1_T0, emit_32(a64_sub_reg(A64_T1, A64_T1, A64_T0));)
KPX_OP0(gen_op_sub_32_T1_T2, emit_32(a64_sub_reg(A64_T1, A64_T1, A64_T2));)
KPX_OP1(gen_op_sub_32_T0_im, a64_emit_mov_imm32(*this, A64_X16, (uint32)param1); emit_32(a64_sub_reg(A64_T0, A64_T0, A64_X16));)
KPX_OP1(gen_op_sub_32_T1_im, a64_emit_mov_imm32(*this, A64_X16, (uint32)param1); emit_32(a64_sub_reg(A64_T1, A64_T1, A64_X16));)

KPX_OP0(gen_op_and_32_T0_T1,  emit_32(a64_and_reg(A64_T0, A64_T0, A64_T1));)
KPX_OP1(gen_op_and_32_T0_im,  a64_emit_mov_imm32(*this, A64_X16, (uint32)param1); emit_32(a64_and_reg(A64_T0, A64_T0, A64_X16));)
KPX_OP0(gen_op_or_32_T0_T1,   emit_32(a64_orr_reg(A64_T0, A64_T0, A64_T1));)
KPX_OP1(gen_op_or_32_T0_im,   a64_emit_mov_imm32(*this, A64_X16, (uint32)param1); emit_32(a64_orr_reg(A64_T0, A64_T0, A64_X16));)
KPX_OP0(gen_op_xor_32_T0_T1,  emit_32(a64_eor_reg(A64_T0, A64_T0, A64_T1));)
KPX_OP1(gen_op_xor_32_T0_im,  a64_emit_mov_imm32(*this, A64_X16, (uint32)param1); emit_32(a64_eor_reg(A64_T0, A64_T0, A64_X16));)
KPX_OP0(gen_op_orc_32_T0_T1,  emit_32(a64_orn_reg(A64_T0, A64_T0, A64_T1));)
KPX_OP0(gen_op_andc_32_T0_T1, emit_32(a64_bic_reg(A64_T0, A64_T0, A64_T1));)
KPX_OP0(gen_op_nand_32_T0_T1, emit_32(a64_and_reg(A64_T0, A64_T0, A64_T1)); emit_32(a64_mvn_reg(A64_T0, A64_T0));)
KPX_OP0(gen_op_nor_32_T0_T1,  emit_32(a64_orr_reg(A64_T0, A64_T0, A64_T1)); emit_32(a64_mvn_reg(A64_T0, A64_T0));)
KPX_OP0(gen_op_eqv_32_T0_T1,  emit_32(a64_eor_reg(A64_T0, A64_T0, A64_T1)); emit_32(a64_mvn_reg(A64_T0, A64_T0));)
KPX_OP0(gen_op_neg_32_T0,     emit_32(a64_neg_reg(A64_T0, A64_T0));)
KPX_OP0(gen_op_not_32_T0,     emit_32(a64_cmp_imm(A64_T0, 0)); emit_32(a64_cset(A64_T0, A64_EQ));)
KPX_OP0(gen_op_not_32_T1,     emit_32(a64_cmp_imm(A64_T1, 0)); emit_32(a64_cset(A64_T1, A64_EQ));)
KPX_OP0(gen_op_smul_32_T0_T1, emit_32(a64_mul(A64_T0, A64_T0, A64_T1));)
KPX_OP0(gen_op_umul_32_T0_T1, emit_32(a64_mul(A64_T0, A64_T0, A64_T1));)
KPX_OP0(gen_op_sdiv_32_T0_T1, emit_32(a64_sdiv(A64_T0, A64_T0, A64_T1));)
KPX_OP0(gen_op_udiv_32_T0_T1, emit_32(a64_udiv(A64_T0, A64_T0, A64_T1));)
KPX_OP0(gen_op_xchg_32_T0_T1, emit_32(a64_mov_w(A64_X16, A64_T0)); emit_32(a64_mov_w(A64_T0, A64_T1)); emit_32(a64_mov_w(A64_T1, A64_X16));)

// ---- Shifts & rotates ------------------------------------------------------
KPX_OP0(gen_op_lsl_32_T0_T1, emit_32(a64_lslv(A64_T0, A64_T0, A64_T1));)
KPX_OP1(gen_op_lsl_32_T0_im, { int sh = (int)param1 & 31; if (sh) emit_32(a64_lsl_imm(A64_T0, A64_T0, sh)); })
KPX_OP0(gen_op_lsr_32_T0_T1, emit_32(a64_lsrv(A64_T0, A64_T0, A64_T1));)
KPX_OP1(gen_op_lsr_32_T0_im, { int sh = (int)param1 & 31; if (sh) emit_32(a64_lsr_imm(A64_T0, A64_T0, sh)); })
KPX_OP0(gen_op_asr_32_T0_T1, emit_32(a64_asrv(A64_T0, A64_T0, A64_T1));)
KPX_OP1(gen_op_asr_32_T0_im, { int sh = (int)param1 & 31; if (sh) emit_32(a64_asr_imm(A64_T0, A64_T0, sh)); })
KPX_OP0(gen_op_rol_32_T0_T1, emit_32(a64_neg_reg(A64_X16, A64_T1)); emit_32(a64_rorv(A64_T0, A64_T0, A64_X16));)
KPX_OP1(gen_op_rol_32_T0_im, { int sh = (int)param1 & 31; if (sh) emit_32(a64_ror_imm(A64_T0, A64_T0, 32 - sh)); })
KPX_OP0(gen_op_ror_32_T0_T1, emit_32(a64_rorv(A64_T0, A64_T0, A64_T1));)
KPX_OP1(gen_op_ror_32_T0_im, { int sh = (int)param1 & 31; if (sh) emit_32(a64_ror_imm(A64_T0, A64_T0, sh)); })

// ---- Memory loads & stores -------------------------------------------------
#define KPX_A64_LOAD(SFX, SZ, SIGNED, HELPER) \
	KPX_OP0(gen_op_load_##SFX##_T0_T1_0,  a64_ea_w0_0(*this); a64_emit_mem_load(*this, SZ, SIGNED, (uintptr)&HELPER);) \
	KPX_OP0(gen_op_load_##SFX##_T0_T1_T2, a64_ea_w0_T2(*this); a64_emit_mem_load(*this, SZ, SIGNED, (uintptr)&HELPER);) \
	KPX_OP1(gen_op_load_##SFX##_T0_T1_im, a64_ea_w0_im(*this, (uint32)param1); a64_emit_mem_load(*this, SZ, SIGNED, (uintptr)&HELPER);)

#define KPX_A64_STORE(SFX, SZ, HELPER) \
	KPX_OP0(gen_op_store_##SFX##_T0_T1_0,  a64_ea_w0_0(*this); a64_emit_mem_store(*this, SZ, (uintptr)&HELPER);) \
	KPX_OP0(gen_op_store_##SFX##_T0_T1_T2, a64_ea_w0_T2(*this); a64_emit_mem_store(*this, SZ, (uintptr)&HELPER);) \
	KPX_OP1(gen_op_store_##SFX##_T0_T1_im, a64_ea_w0_im(*this, (uint32)param1); a64_emit_mem_store(*this, SZ, (uintptr)&HELPER);)

KPX_A64_LOAD(u8,  1, false, kpx_vm_read_1)
KPX_A64_LOAD(s8,  1, true,  kpx_vm_read_1)
KPX_A64_LOAD(u16, 2, false, kpx_vm_read_2)
KPX_A64_LOAD(s16, 2, true,  kpx_vm_read_2)
KPX_A64_LOAD(u32, 4, false, kpx_vm_read_4)
KPX_A64_LOAD(s32, 4, false, kpx_vm_read_4)
KPX_A64_STORE(8,  1, kpx_vm_write_1)
KPX_A64_STORE(16, 2, kpx_vm_write_2)
KPX_A64_STORE(32, 4, kpx_vm_write_4)
#undef KPX_A64_LOAD
#undef KPX_A64_STORE
