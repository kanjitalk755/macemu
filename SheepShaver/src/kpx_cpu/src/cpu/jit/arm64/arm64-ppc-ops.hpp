// arm64-ppc-ops.hpp - Pure-C++ ARM64 PowerPC Kheperix JIT backend ops
// (C) 2026 Sierra Burkhart (PocketShaver arm64 JIT backend)
// SPDX-License-Identifier: GPL-2.0-or-later

#ifdef DYNGEN_IMPL
#include "cpu/jit/arm64/arm64-emit.hpp"

static inline void a64_emit_cr_nibble(basic_jit_cache &c, void *cpu_p, int gt_cond, int lt_cond)
{
	c.emit_32(a64_movz_w(A64_X16, 2, 0));
	c.emit_32(a64_movz_w(A64_X17, 4, 0));
	c.emit_32(a64_csel(A64_X16, A64_X17, A64_X16, gt_cond));
	c.emit_32(a64_movz_w(A64_X17, 8, 0));
	c.emit_32(a64_csel(A64_X16, A64_X17, A64_X16, lt_cond));
	c.emit_32(a64_ldrb(A64_X17, A64_CPU, (uint32)kpx_jit_xer_offset(cpu_p)));
	c.emit_32(a64_orr_reg(A64_T0, A64_X16, A64_X17));
}

static inline void a64_emit_prep_branch(basic_jit_cache &c, void *cpu_p, bool dec, int ctr_cond, int cond_cond)
{
	if (dec) {
		c.emit_32(a64_ldr_w(A64_T2, A64_CPU, (uint32)kpx_jit_ctr_offset(cpu_p)));
		c.emit_32(a64_sub_imm(A64_T2, A64_T2, 1));
		c.emit_32(a64_str_w(A64_T2, A64_CPU, (uint32)kpx_jit_ctr_offset(cpu_p)));
	}
	if (ctr_cond >= 0 && cond_cond >= 0) {
		c.emit_32(a64_cmp_imm(A64_T2, 0)); c.emit_32(a64_cset(A64_X16, ctr_cond));
		c.emit_32(a64_cmp_imm(A64_T1, 0)); c.emit_32(a64_cset(A64_X17, cond_cond));
		c.emit_32(a64_and_reg(A64_T1, A64_X16, A64_X17));
	} else if (ctr_cond >= 0) {
		c.emit_32(a64_cmp_imm(A64_T2, 0)); c.emit_32(a64_cset(A64_T1, ctr_cond));
	} else if (cond_cond >= 0) {
		c.emit_32(a64_cmp_imm(A64_T1, 0)); c.emit_32(a64_cset(A64_T1, cond_cond));
	} else {
		c.emit_32(a64_movz_w(A64_T1, 1, 0));
	}
}

static inline void a64_emit_fp_load_double(basic_jit_cache &c)
{
	a64_emit_fastmem_guard(c, 2);
	c.emit_32(a64_ldr_x_uxtw(0, A64_VMBASE, 0));
	c.emit_32(a64_rev_x(0, 0));
	c.emit_32(a64_b(6 * 4));
	a64_emit_call(c, (uintptr)&kpx_vm_read_8);
	c.emit_32(a64_fmov_d_x(11, 0));
}

static inline void a64_emit_fp_load_single(basic_jit_cache &c)
{
	a64_emit_fastmem_guard(c, 4);
	c.emit_32(a64_ldr_w_uxtw(0, A64_VMBASE, 0));
	c.emit_32(a64_rev(0, 0));
	c.emit_32(a64_fmov_s_w(0, 0));
	c.emit_32(a64_fcvt_d_s(11, 0));
	c.emit_32(a64_b(7 * 4));
	a64_emit_call(c, (uintptr)&kpx_fp_load_single);
	c.emit_32(a64_fmov_d_x(11, 0));
}

static inline void a64_emit_fp_store_double(basic_jit_cache &c)
{
	c.emit_32(a64_fmov_x_d(1, 8));
	a64_emit_fastmem_guard(c, 2);
	c.emit_32(a64_rev_x(A64_X16, 1));
	c.emit_32(a64_str_x_uxtw(A64_X16, A64_VMBASE, 0));
	c.emit_32(a64_b(6 * 4));
	a64_emit_call(c, (uintptr)&kpx_vm_write_8);
}

static inline void a64_emit_vr_addr(basic_jit_cache &c, void *cpu_p, int reg, int vr)
{
	const uint32 off = (uint32)kpx_jit_vr_offset(cpu_p, vr);
	if (off < 4096) c.emit_32(a64_add_imm_x(reg, A64_CPU, off));
	else { a64_emit_mov_imm32(c, A64_X16, off); c.emit_32(a64_add_reg_x(reg, A64_CPU, A64_X16)); }
}
#endif // DYNGEN_IMPL

// ---- Control / PC / spcflags / jump_next -----------------------------------
KPX_OP1(gen_op_set_PC_im, a64_emit_mov_imm32(*this, A64_X16, (uint32)param1); emit_32(a64_str_w(A64_X16, A64_CPU, (uint32)kpx_jit_pc_offset(cpu())));)
KPX_OP0(gen_op_set_PC_T0, emit_32(a64_str_w(A64_T0, A64_CPU, (uint32)kpx_jit_pc_offset(cpu())));)
KPX_OP1(gen_op_inc_PC,
	emit_32(a64_ldr_w(A64_X16, A64_CPU, (uint32)kpx_jit_pc_offset(cpu())));
	a64_emit_mov_imm32(*this, A64_X17, (uint32)param1);
	emit_32(a64_add_reg(A64_X16, A64_X16, A64_X17));
	emit_32(a64_str_w(A64_X16, A64_CPU, (uint32)kpx_jit_pc_offset(cpu())));)
KPX_OP0(gen_op_spcflags_check,
	emit_32(a64_ldr_w(A64_X16, A64_CPU, (uint32)kpx_jit_spcflags_offset(cpu())));
	jmp_addr[0] = code_ptr();
	emit_32(a64_cbz_w(A64_X16, 0));)
KPX_OP1(gen_op_spcflags_init,  emit_32(a64_mov_x(0, A64_CPU)); a64_emit_mov_imm32(*this, 1, (uint32)param1); a64_emit_call(*this, (uintptr)&kpx_op_spcflags_init);)
KPX_OP1(gen_op_spcflags_set,   emit_32(a64_mov_x(0, A64_CPU)); a64_emit_mov_imm32(*this, 1, (uint32)param1); a64_emit_call(*this, (uintptr)&kpx_op_spcflags_set);)
KPX_OP1(gen_op_spcflags_clear, emit_32(a64_mov_x(0, A64_CPU)); a64_emit_mov_imm32(*this, 1, (uint32)param1); a64_emit_call(*this, (uintptr)&kpx_op_spcflags_clear);)
KPX_OP0(gen_op_jump_next_A0,
	emit_32(a64_mov_x(0, A64_CPU));
	emit_32(a64_mov_x(1, A64_T0));
	a64_emit_call(*this, (uintptr)&kpx_jit_jump_next);
	emit_32(a64_cbz_x(0, 8));
	emit_32(a64_br(0));)
KPX_OP1(gen_op_inc_32_mem,
	a64_emit_mov_imm64(*this, A64_X16, (uint64)(uintptr)param1);
	emit_32(a64_ldr_w(A64_X17, A64_X16, 0));
	emit_32(a64_add_imm(A64_X17, A64_X17, 1));
	emit_32(a64_str_w(A64_X17, A64_X16, 0));)
KPX_OP0(gen_op_emms, )

// ---- GPR / SPR loads & stores ----------------------------------------------
#define KPX_A64_GPR(N, TNAME, TREG) \
	KPX_OP0(gen_op_load_##TNAME##_GPR##N,  emit_32(a64_ldr_w(TREG, A64_CPU, (uint32)kpx_jit_gpr_offset(cpu(), N)));) \
	KPX_OP0(gen_op_store_##TNAME##_GPR##N, emit_32(a64_str_w(TREG, A64_CPU, (uint32)kpx_jit_gpr_offset(cpu(), N)));)
KPX_REP32(KPX_A64_GPR, T0, A64_T0)
KPX_REP32(KPX_A64_GPR, T1, A64_T1)
KPX_REP32(KPX_A64_GPR, T2, A64_T2)
#undef KPX_A64_GPR

KPX_OP0(gen_op_load_T0_LR,          emit_32(a64_ldr_w(A64_T0, A64_CPU, (uint32)kpx_jit_lr_offset(cpu())));)
KPX_OP0(gen_op_store_T0_LR,         emit_32(a64_str_w(A64_T0, A64_CPU, (uint32)kpx_jit_lr_offset(cpu())));)
KPX_OP0(gen_op_load_T0_LR_aligned,  emit_32(a64_ldr_w(A64_T0, A64_CPU, (uint32)kpx_jit_lr_offset(cpu()))); emit_32(a64_movz_w(A64_X16, 3, 0)); emit_32(a64_bic_reg(A64_T0, A64_T0, A64_X16));)
KPX_OP1(gen_op_store_im_LR,         a64_emit_mov_imm32(*this, A64_X16, (uint32)param1); emit_32(a64_str_w(A64_X16, A64_CPU, (uint32)kpx_jit_lr_offset(cpu())));)
KPX_OP0(gen_op_load_T0_CTR,         emit_32(a64_ldr_w(A64_T0, A64_CPU, (uint32)kpx_jit_ctr_offset(cpu())));)
KPX_OP0(gen_op_store_T0_CTR,        emit_32(a64_str_w(A64_T0, A64_CPU, (uint32)kpx_jit_ctr_offset(cpu())));)
KPX_OP0(gen_op_load_T0_CTR_aligned, emit_32(a64_ldr_w(A64_T0, A64_CPU, (uint32)kpx_jit_ctr_offset(cpu()))); emit_32(a64_movz_w(A64_X16, 3, 0)); emit_32(a64_bic_reg(A64_T0, A64_T0, A64_X16));)
KPX_OP0(gen_op_load_T0_CR,          emit_32(a64_ldr_w(A64_T0, A64_CPU, (uint32)kpx_jit_cr_offset(cpu())));)
KPX_OP0(gen_op_store_T0_CR,         emit_32(a64_str_w(A64_T0, A64_CPU, (uint32)kpx_jit_cr_offset(cpu())));)
KPX_OP0(gen_op_load_T0_VRSAVE,      emit_32(a64_ldr_w(A64_T0, A64_CPU, (uint32)kpx_jit_vrsave_offset(cpu())));)
KPX_OP0(gen_op_store_T0_VRSAVE,     emit_32(a64_str_w(A64_T0, A64_CPU, (uint32)kpx_jit_vrsave_offset(cpu())));)
KPX_OP0(gen_op_load_T0_PC,          emit_32(a64_ldr_w(A64_T0, A64_CPU, (uint32)kpx_jit_pc_offset(cpu())));)
KPX_OP0(gen_op_store_T0_PC,         emit_32(a64_str_w(A64_T0, A64_CPU, (uint32)kpx_jit_pc_offset(cpu())));)
KPX_OP0(gen_op_load_T0_XER,         emit_32(a64_mov_x(0, A64_CPU)); a64_emit_call(*this, (uintptr)&kpx_op_load_xer); emit_32(a64_mov_w(A64_T0, 0));)
KPX_OP0(gen_op_store_T0_XER,        emit_32(a64_mov_x(0, A64_CPU)); emit_32(a64_mov_w(1, A64_T0)); a64_emit_call(*this, (uintptr)&kpx_op_store_xer);)

// ---- PPC ALU / shifts / rotates / XER --------------------------------------
KPX_OP0(gen_op_subf_T0_T1,   emit_32(a64_sub_reg(A64_T0, A64_T1, A64_T0));)
KPX_OP0(gen_op_cntlzw_32_T0, emit_32(a64_clz(A64_T0, A64_T0));)
KPX_OP0(gen_op_mulhw_T0_T1,  emit_32(a64_smull(A64_X16, A64_T0, A64_T1)); emit_32(a64_lsr_imm_x(A64_X16, A64_X16, 32)); emit_32(a64_mov_w(A64_T0, A64_X16));)
KPX_OP0(gen_op_mulhwu_T0_T1, emit_32(a64_umull(A64_X16, A64_T0, A64_T1)); emit_32(a64_lsr_imm_x(A64_X16, A64_X16, 32)); emit_32(a64_mov_w(A64_T0, A64_X16));)
KPX_OP1(gen_op_mulli_T0_im,  a64_emit_mov_imm32(*this, A64_X16, (uint32)param1); emit_32(a64_mul(A64_T0, A64_T0, A64_X16));)
KPX_OP0(gen_op_slw_T0_T1,    emit_32(a64_movz_w(A64_X17, 0x3f, 0)); emit_32(a64_and_reg(A64_X16, A64_T1, A64_X17)); emit_32(a64_lslv_x(A64_X16, A64_T0, A64_X16)); emit_32(a64_mov_w(A64_T0, A64_X16));)
KPX_OP0(gen_op_srw_T0_T1,    emit_32(a64_movz_w(A64_X17, 0x3f, 0)); emit_32(a64_and_reg(A64_X16, A64_T1, A64_X17)); emit_32(a64_lsrv_x(A64_X16, A64_T0, A64_X16)); emit_32(a64_mov_w(A64_T0, A64_X16));)
KPX_OP0(gen_op_sraw_T0_T1,   emit_32(a64_mov_x(0, A64_CPU)); emit_32(a64_mov_w(1, A64_T0)); emit_32(a64_mov_w(2, A64_T1)); a64_emit_call(*this, (uintptr)&kpx_op_sraw); emit_32(a64_mov_w(A64_T0, 0));)
KPX_OP1(gen_op_sraw_T0_im,   emit_32(a64_mov_x(0, A64_CPU)); emit_32(a64_mov_w(1, A64_T0)); a64_emit_mov_imm32(*this, 2, (uint32)param1); a64_emit_call(*this, (uintptr)&kpx_op_srawi); emit_32(a64_mov_w(A64_T0, 0));)
KPX_OP2(gen_op_rlwinm_T0_T1, { int sh = (int)param1 & 31; if (sh) emit_32(a64_ror_imm(A64_T0, A64_T0, 32 - sh)); } a64_emit_mov_imm32(*this, A64_X16, (uint32)param2); emit_32(a64_and_reg(A64_T0, A64_T0, A64_X16));)
KPX_OP1(gen_op_rlwnm_T0_T1,  emit_32(a64_neg_reg(A64_X16, A64_T1)); emit_32(a64_rorv(A64_T0, A64_T0, A64_X16)); a64_emit_mov_imm32(*this, A64_X17, (uint32)param1); emit_32(a64_and_reg(A64_T0, A64_T0, A64_X17));)
KPX_OP2(gen_op_rlwimi_T0_T1,
	{ int sh = (int)param1 & 31; if (sh) emit_32(a64_ror_imm(A64_X16, A64_T1, 32 - sh)); else emit_32(a64_mov_w(A64_X16, A64_T1)); }
	a64_emit_mov_imm32(*this, A64_X17, (uint32)param2);
	emit_32(a64_and_reg(A64_X16, A64_X16, A64_X17));
	emit_32(a64_bic_reg(A64_T0, A64_T0, A64_X17));
	emit_32(a64_orr_reg(A64_T0, A64_T0, A64_X16));)

#define KPX_A64_XER2(OP) KPX_OP0(gen_op_##OP##_T0_T1, emit_32(a64_mov_x(0, A64_CPU)); emit_32(a64_mov_w(1, A64_T0)); emit_32(a64_mov_w(2, A64_T1)); a64_emit_call(*this, (uintptr)&kpx_op_##OP); emit_32(a64_mov_w(A64_T0, 0));)
#define KPX_A64_XER1(OP) KPX_OP0(gen_op_##OP##_T0,    emit_32(a64_mov_x(0, A64_CPU)); emit_32(a64_mov_w(1, A64_T0)); a64_emit_call(*this, (uintptr)&kpx_op_##OP); emit_32(a64_mov_w(A64_T0, 0));)
KPX_A64_XER2(addo)  KPX_A64_XER2(addc)  KPX_A64_XER2(addco) KPX_A64_XER2(adde)  KPX_A64_XER2(addeo)
KPX_A64_XER2(subfo) KPX_A64_XER2(subfc) KPX_A64_XER2(subfco) KPX_A64_XER2(subfe) KPX_A64_XER2(subfeo)
KPX_A64_XER2(mullwo) KPX_A64_XER2(divw) KPX_A64_XER2(divwo) KPX_A64_XER2(divwu) KPX_A64_XER2(divwuo)
KPX_A64_XER1(addme) KPX_A64_XER1(addmeo) KPX_A64_XER1(addze) KPX_A64_XER1(addzeo)
KPX_A64_XER1(subfme) KPX_A64_XER1(subfmeo) KPX_A64_XER1(subfze) KPX_A64_XER1(subfzeo) KPX_A64_XER1(nego)
KPX_OP1(gen_op_addc_T0_im,  emit_32(a64_mov_x(0, A64_CPU)); emit_32(a64_mov_w(1, A64_T0)); a64_emit_mov_imm32(*this, 2, (uint32)param1); a64_emit_call(*this, (uintptr)&kpx_op_addc_im);  emit_32(a64_mov_w(A64_T0, 0));)
KPX_OP1(gen_op_subfc_T0_im, emit_32(a64_mov_x(0, A64_CPU)); emit_32(a64_mov_w(1, A64_T0)); a64_emit_mov_imm32(*this, 2, (uint32)param1); a64_emit_call(*this, (uintptr)&kpx_op_subfc_im); emit_32(a64_mov_w(A64_T0, 0));)
#undef KPX_A64_XER2
#undef KPX_A64_XER1

// ---- Compares & CR ---------------------------------------------------------
KPX_OP0(gen_op_compare_T0_T1,          emit_32(a64_cmp_reg(A64_T0, A64_T1)); a64_emit_cr_nibble(*this, cpu(), A64_GT, A64_LT);)
KPX_OP0(gen_op_compare_logical_T0_T1,  emit_32(a64_cmp_reg(A64_T0, A64_T1)); a64_emit_cr_nibble(*this, cpu(), A64_HI, A64_LO);)
KPX_OP1(gen_op_compare_T0_im,          a64_emit_mov_imm32(*this, A64_X9, (uint32)param1); emit_32(a64_cmp_reg(A64_T0, A64_X9)); a64_emit_cr_nibble(*this, cpu(), A64_GT, A64_LT);)
KPX_OP1(gen_op_compare_logical_T0_im,  a64_emit_mov_imm32(*this, A64_X9, (uint32)param1); emit_32(a64_cmp_reg(A64_T0, A64_X9)); a64_emit_cr_nibble(*this, cpu(), A64_HI, A64_LO);)
KPX_OP0(gen_op_compare_T0_0,           emit_32(a64_cmp_imm(A64_T0, 0)); a64_emit_cr_nibble(*this, cpu(), A64_GT, A64_LT);)
KPX_OP0(gen_op_compare_logical_T0_0,   emit_32(a64_cmp_imm(A64_T0, 0)); a64_emit_cr_nibble(*this, cpu(), A64_HI, A64_LO);)

KPX_OP0(gen_op_record_cr0_T0,
	emit_32(a64_ldr_w(A64_X16, A64_CPU, (uint32)kpx_jit_cr_offset(cpu())));
	emit_32(a64_lsl_imm(A64_X16, A64_X16, 4)); emit_32(a64_lsr_imm(A64_X16, A64_X16, 4));
	emit_32(a64_ldrb(A64_X9, A64_CPU, (uint32)kpx_jit_xer_offset(cpu())));
	emit_32(a64_lsl_imm(A64_X9, A64_X9, 28));
	emit_32(a64_cmp_imm(A64_T0, 0));
	emit_32(a64_movz_w(A64_X10, 0x2000, 1));
	emit_32(a64_movz_w(A64_X11, 0x4000, 1)); emit_32(a64_csel(A64_X10, A64_X11, A64_X10, A64_GT));
	emit_32(a64_movz_w(A64_X11, 0x8000, 1)); emit_32(a64_csel(A64_X10, A64_X11, A64_X10, A64_LT));
	emit_32(a64_orr_reg(A64_X16, A64_X16, A64_X10)); emit_32(a64_orr_reg(A64_X16, A64_X16, A64_X9));
	emit_32(a64_str_w(A64_X16, A64_CPU, (uint32)kpx_jit_cr_offset(cpu())));)
KPX_OP0(gen_op_record_cr1,
	emit_32(a64_ldr_w(A64_X16, A64_CPU, (uint32)kpx_jit_cr_offset(cpu())));
	emit_32(a64_movz_w(A64_X9, 0x0f00, 1)); emit_32(a64_bic_reg(A64_X16, A64_X16, A64_X9));
	emit_32(a64_ldr_w(A64_X10, A64_CPU, (uint32)kpx_jit_fpscr_offset(cpu())));
	emit_32(a64_lsr_imm(A64_X10, A64_X10, 4)); emit_32(a64_and_reg(A64_X10, A64_X10, A64_X9));
	emit_32(a64_orr_reg(A64_X16, A64_X16, A64_X10));
	emit_32(a64_str_w(A64_X16, A64_CPU, (uint32)kpx_jit_cr_offset(cpu())));)
KPX_OP1(gen_op_mtcrf_T0_im,
	emit_32(a64_ldr_w(A64_X16, A64_CPU, (uint32)kpx_jit_cr_offset(cpu())));
	a64_emit_mov_imm32(*this, A64_X9, (uint32)param1);
	emit_32(a64_bic_reg(A64_X16, A64_X16, A64_X9));
	emit_32(a64_and_reg(A64_X10, A64_T0, A64_X9));
	emit_32(a64_orr_reg(A64_X16, A64_X16, A64_X10));
	emit_32(a64_str_w(A64_X16, A64_CPU, (uint32)kpx_jit_cr_offset(cpu())));)

#define KPX_A64_CR(N, unused) \
	KPX_OP0(gen_op_load_T0_cr##N, \
		emit_32(a64_ldr_w(A64_X16, A64_CPU, (uint32)kpx_jit_cr_offset(cpu()))); \
		if (28 - 4 * (N)) emit_32(a64_lsr_imm(A64_T0, A64_X16, 28 - 4 * (N))); else emit_32(a64_mov_w(A64_T0, A64_X16)); \
		emit_32(a64_movz_w(A64_X17, 0xf, 0)); emit_32(a64_and_reg(A64_T0, A64_T0, A64_X17));) \
	KPX_OP0(gen_op_store_T0_cr##N, \
		emit_32(a64_ldr_w(A64_X16, A64_CPU, (uint32)kpx_jit_cr_offset(cpu()))); \
		emit_32(a64_movz_w(A64_X9, 0xf, 0)); \
		if (28 - 4 * (N)) emit_32(a64_lsl_imm(A64_X9, A64_X9, 28 - 4 * (N))); \
		emit_32(a64_bic_reg(A64_X16, A64_X16, A64_X9)); \
		emit_32(a64_movz_w(A64_X10, 0xf, 0)); emit_32(a64_and_reg(A64_X10, A64_T0, A64_X10)); \
		if (28 - 4 * (N)) emit_32(a64_lsl_imm(A64_X10, A64_X10, 28 - 4 * (N))); \
		emit_32(a64_orr_reg(A64_X16, A64_X16, A64_X10)); \
		emit_32(a64_str_w(A64_X16, A64_CPU, (uint32)kpx_jit_cr_offset(cpu())));)
KPX_REP8(KPX_A64_CR, 0)
#undef KPX_A64_CR

#define KPX_A64_CRB(N, TNAME, TREG) \
	KPX_OP0(gen_op_load_##TNAME##_crb##N, \
		emit_32(a64_ldr_w(A64_X16, A64_CPU, (uint32)kpx_jit_cr_offset(cpu()))); \
		if (31 - (N)) emit_32(a64_lsr_imm(TREG, A64_X16, 31 - (N))); else emit_32(a64_mov_w(TREG, A64_X16)); \
		emit_32(a64_movz_w(A64_X17, 1, 0)); emit_32(a64_and_reg(TREG, TREG, A64_X17));) \
	KPX_OP0(gen_op_store_##TNAME##_crb##N, \
		emit_32(a64_ldr_w(A64_X16, A64_CPU, (uint32)kpx_jit_cr_offset(cpu()))); \
		emit_32(a64_movz_w(A64_X9, 1, 0)); \
		if (31 - (N)) emit_32(a64_lsl_imm(A64_X9, A64_X9, 31 - (N))); \
		emit_32(a64_bic_reg(A64_X16, A64_X16, A64_X9)); \
		emit_32(a64_movz_w(A64_X10, 1, 0)); emit_32(a64_and_reg(A64_X10, TREG, A64_X10)); \
		if (31 - (N)) emit_32(a64_lsl_imm(A64_X10, A64_X10, 31 - (N))); \
		emit_32(a64_orr_reg(A64_X16, A64_X16, A64_X10)); \
		emit_32(a64_str_w(A64_X16, A64_CPU, (uint32)kpx_jit_cr_offset(cpu())));)
KPX_REP32(KPX_A64_CRB, T0, A64_T0)
KPX_REP32(KPX_A64_CRB, T1, A64_T1)
#undef KPX_A64_CRB

// ---- Special memory (lmw, stmw, lwarx, stwcx., dcbz) -----------------------
#define KPX_A64_MW(N) \
	KPX_OP0(gen_op_lmw_T0_##N,  emit_32(a64_mov_x(0, A64_CPU)); emit_32(a64_mov_w(1, A64_T0)); emit_32(a64_movz_w(2, N, 0)); a64_emit_call(*this, (uintptr)&kpx_op_lmw);) \
	KPX_OP0(gen_op_stmw_T0_##N, emit_32(a64_mov_x(0, A64_CPU)); emit_32(a64_mov_w(1, A64_T0)); emit_32(a64_movz_w(2, N, 0)); a64_emit_call(*this, (uintptr)&kpx_op_stmw);)
KPX_A64_MW(26) KPX_A64_MW(27) KPX_A64_MW(28) KPX_A64_MW(29) KPX_A64_MW(30) KPX_A64_MW(31)
#undef KPX_A64_MW
KPX_OP1(gen_op_lmw_T0_im,  emit_32(a64_mov_x(0, A64_CPU)); emit_32(a64_mov_w(1, A64_T0)); a64_emit_mov_imm32(*this, 2, (uint32)param1); a64_emit_call(*this, (uintptr)&kpx_op_lmw);)
KPX_OP1(gen_op_stmw_T0_im, emit_32(a64_mov_x(0, A64_CPU)); emit_32(a64_mov_w(1, A64_T0)); a64_emit_mov_imm32(*this, 2, (uint32)param1); a64_emit_call(*this, (uintptr)&kpx_op_stmw);)
KPX_OP0(gen_op_lwarx_T0_T1, emit_32(a64_mov_x(0, A64_CPU)); emit_32(a64_mov_w(1, A64_T1)); a64_emit_call(*this, (uintptr)&kpx_op_lwarx); emit_32(a64_mov_w(A64_T0, 0));)
KPX_OP0(gen_op_stwcx_T0_T1, emit_32(a64_mov_x(0, A64_CPU)); emit_32(a64_mov_w(1, A64_T0)); emit_32(a64_mov_w(2, A64_T1)); a64_emit_call(*this, (uintptr)&kpx_op_stwcx);)
KPX_OP0(gen_op_dcbz_T0,     emit_32(a64_mov_w(0, A64_T0)); a64_emit_call(*this, (uintptr)&kpx_op_dcbz);)

// ---- Branches --------------------------------------------------------------
KPX_OP0(gen_op_prep_branch_bo_0000, a64_emit_prep_branch(*this, cpu(), true,  A64_NE, A64_EQ);)
KPX_OP0(gen_op_prep_branch_bo_0001, a64_emit_prep_branch(*this, cpu(), true,  A64_EQ, A64_EQ);)
KPX_OP0(gen_op_prep_branch_bo_001x, a64_emit_prep_branch(*this, cpu(), false, -1,     A64_EQ);)
KPX_OP0(gen_op_prep_branch_bo_0100, a64_emit_prep_branch(*this, cpu(), true,  A64_NE, A64_NE);)
KPX_OP0(gen_op_prep_branch_bo_0101, a64_emit_prep_branch(*this, cpu(), true,  A64_EQ, A64_NE);)
KPX_OP0(gen_op_prep_branch_bo_011x, a64_emit_prep_branch(*this, cpu(), false, -1,     A64_NE);)
KPX_OP0(gen_op_prep_branch_bo_1x00, a64_emit_prep_branch(*this, cpu(), true,  A64_NE, -1);)
KPX_OP0(gen_op_prep_branch_bo_1x01, a64_emit_prep_branch(*this, cpu(), true,  A64_EQ, -1);)
KPX_OP0(gen_op_prep_branch_bo_1x1x, a64_emit_prep_branch(*this, cpu(), false, -1,     -1);)

KPX_OP0(gen_op_branch_1_T0,    emit_32(a64_str_w(A64_T0, A64_CPU, (uint32)kpx_jit_pc_offset(cpu())));)
KPX_OP1(gen_op_branch_1_im,    a64_emit_mov_imm32(*this, A64_X16, (uint32)param1); emit_32(a64_str_w(A64_X16, A64_CPU, (uint32)kpx_jit_pc_offset(cpu())));)
KPX_OP1(gen_op_branch_2_T0_im, a64_emit_mov_imm32(*this, A64_X16, (uint32)param1); emit_32(a64_cmp_imm(A64_T1, 0)); emit_32(a64_csel(A64_X16, A64_T0, A64_X16, A64_NE)); emit_32(a64_str_w(A64_X16, A64_CPU, (uint32)kpx_jit_pc_offset(cpu())));)
KPX_OP2(gen_op_branch_2_im_im, a64_emit_mov_imm32(*this, A64_X16, (uint32)param1); a64_emit_mov_imm32(*this, A64_X17, (uint32)param2); emit_32(a64_cmp_imm(A64_T1, 0)); emit_32(a64_csel(A64_X16, A64_X16, A64_X17, A64_NE)); emit_32(a64_str_w(A64_X16, A64_CPU, (uint32)kpx_jit_pc_offset(cpu())));)
KPX_OP0(gen_op_branch_chain_1, jmp_addr[0] = code_ptr(); emit_32(a64_b(0));)
KPX_OP0(gen_op_branch_chain_2, emit_32(a64_cbz_w(A64_T1, 8)); jmp_addr[0] = code_ptr(); emit_32(a64_b(0)); jmp_addr[1] = code_ptr(); emit_32(a64_b(0));)

// ---- Floating point (d8=F0, d9=F1, d10=F2, d11=FD) -------------------------
#define KPX_A64_FPR_L(N, FNAME, DREG) KPX_OP0(gen_op_load_##FNAME##_FPR##N,  emit_32(a64_ldr_d(DREG, A64_CPU, (uint32)kpx_jit_fpr_offset(cpu(), N)));)
#define KPX_A64_FPR_S(N, FNAME, DREG) KPX_OP0(gen_op_store_##FNAME##_FPR##N, emit_32(a64_str_d(DREG, A64_CPU, (uint32)kpx_jit_fpr_offset(cpu(), N)));)
KPX_REP32(KPX_A64_FPR_L, F0, 8)  KPX_REP32(KPX_A64_FPR_L, F1, 9)  KPX_REP32(KPX_A64_FPR_L, F2, 10)
KPX_REP32(KPX_A64_FPR_S, F0, 8)  KPX_REP32(KPX_A64_FPR_S, F1, 9)  KPX_REP32(KPX_A64_FPR_S, F2, 10) KPX_REP32(KPX_A64_FPR_S, FD, 11)
#undef KPX_A64_FPR_L
#undef KPX_A64_FPR_S

KPX_OP0(gen_op_fmov_F0_F1, emit_32(a64_fmov_d(8, 9));)
KPX_OP0(gen_op_fmov_F0_F2, emit_32(a64_fmov_d(8, 10));)
KPX_OP0(gen_op_fmov_F1_F0, emit_32(a64_fmov_d(9, 8));)
KPX_OP0(gen_op_fmov_F1_F2, emit_32(a64_fmov_d(9, 10));)
KPX_OP0(gen_op_fmov_F2_F0, emit_32(a64_fmov_d(10, 8));)
KPX_OP0(gen_op_fmov_F2_F1, emit_32(a64_fmov_d(10, 9));)
KPX_OP0(gen_op_fmov_FD_F0, emit_32(a64_fmov_d(11, 8));)
KPX_OP0(gen_op_fmov_FD_F1, emit_32(a64_fmov_d(11, 9));)
KPX_OP0(gen_op_fmov_FD_F2, emit_32(a64_fmov_d(11, 10));)
KPX_OP0(gen_op_fabs_FD_F0,  emit_32(a64_fabs_d(11, 8));)
KPX_OP0(gen_op_fneg_FD_F0,  emit_32(a64_fneg_d(11, 8));)
KPX_OP0(gen_op_fnabs_FD_F0, emit_32(a64_fabs_d(11, 8)); emit_32(a64_fneg_d(11, 11));)

#define KPX_A64_FP2(OP) KPX_OP0(gen_op_##OP##_FD_F0_F1,    emit_32(a64_mov_x(0, A64_CPU)); emit_32(a64_fmov_d(0, 8)); emit_32(a64_fmov_d(1, 9)); a64_emit_call(*this, (uintptr)&kpx_fp_##OP); emit_32(a64_fmov_d(11, 0));)
#define KPX_A64_FP3(OP) KPX_OP0(gen_op_##OP##_FD_F0_F1_F2, emit_32(a64_mov_x(0, A64_CPU)); emit_32(a64_fmov_d(0, 8)); emit_32(a64_fmov_d(1, 9)); emit_32(a64_fmov_d(2, 10)); a64_emit_call(*this, (uintptr)&kpx_fp_##OP); emit_32(a64_fmov_d(11, 0));)
KPX_A64_FP2(fadd) KPX_A64_FP2(fadds) KPX_A64_FP2(fsub) KPX_A64_FP2(fsubs)
KPX_A64_FP2(fmul) KPX_A64_FP2(fmuls) KPX_A64_FP2(fdiv) KPX_A64_FP2(fdivs)
KPX_A64_FP3(fmadd) KPX_A64_FP3(fmadds) KPX_A64_FP3(fmsub) KPX_A64_FP3(fmsubs)
KPX_A64_FP3(fnmadd) KPX_A64_FP3(fnmadds) KPX_A64_FP3(fnmsub) KPX_A64_FP3(fnmsubs)
#undef KPX_A64_FP2
#undef KPX_A64_FP3

KPX_OP0(gen_op_load_double_FD_T1_0,   a64_ea_w0_0(*this); a64_emit_fp_load_double(*this);)
KPX_OP0(gen_op_load_double_FD_T1_T2,  a64_ea_w0_T2(*this); a64_emit_fp_load_double(*this);)
KPX_OP1(gen_op_load_double_FD_T1_im,  a64_ea_w0_im(*this, (uint32)param1); a64_emit_fp_load_double(*this);)
KPX_OP0(gen_op_load_single_FD_T1_0,   a64_ea_w0_0(*this); a64_emit_fp_load_single(*this);)
KPX_OP0(gen_op_load_single_FD_T1_T2,  a64_ea_w0_T2(*this); a64_emit_fp_load_single(*this);)
KPX_OP1(gen_op_load_single_FD_T1_im,  a64_ea_w0_im(*this, (uint32)param1); a64_emit_fp_load_single(*this);)
KPX_OP0(gen_op_store_double_F0_T1_0,  a64_ea_w0_0(*this); a64_emit_fp_store_double(*this);)
KPX_OP0(gen_op_store_double_F0_T1_T2, a64_ea_w0_T2(*this); a64_emit_fp_store_double(*this);)
KPX_OP1(gen_op_store_double_F0_T1_im, a64_ea_w0_im(*this, (uint32)param1); a64_emit_fp_store_double(*this);)
KPX_OP0(gen_op_store_single_F0_T1_0,  a64_ea_w0_0(*this); emit_32(a64_fmov_x_d(1, 8)); a64_emit_call(*this, (uintptr)&kpx_fp_store_single);)
KPX_OP0(gen_op_store_single_F0_T1_T2, a64_ea_w0_T2(*this); emit_32(a64_fmov_x_d(1, 8)); a64_emit_call(*this, (uintptr)&kpx_fp_store_single);)
KPX_OP1(gen_op_store_single_F0_T1_im, a64_ea_w0_im(*this, (uint32)param1); emit_32(a64_fmov_x_d(1, 8)); a64_emit_call(*this, (uintptr)&kpx_fp_store_single);)

// ---- AltiVec / NEON --------------------------------------------------------
#define KPX_A64_VR(N, VNAME, REG) KPX_OP0(gen_op_load_ad_##VNAME##_VR##N, a64_emit_vr_addr(*this, cpu(), REG, N);)
KPX_REP32(KPX_A64_VR, V0, A64_T0) KPX_REP32(KPX_A64_VR, V1, A64_T1)
KPX_REP32(KPX_A64_VR, V2, A64_T2) KPX_REP32(KPX_A64_VR, VD, A64_VD)
#undef KPX_A64_VR

#define KPX_A64_VEC2(NAME, ...) KPX_OP0(NAME, emit_32(a64_ldr_q(0, A64_T0, 0)); emit_32(a64_ldr_q(1, A64_T1, 0)); __VA_ARGS__ emit_32(a64_str_q(0, A64_VD, 0));)
KPX_A64_VEC2(gen_op_vand_VD_V0_V1,   emit_32(a64_neon_and(0, 0, 1));)
KPX_A64_VEC2(gen_op_mmx_vand,        emit_32(a64_neon_and(0, 0, 1));)
KPX_A64_VEC2(gen_op_vandc_VD_V0_V1,  emit_32(a64_neon_bic(0, 0, 1));)
KPX_A64_VEC2(gen_op_mmx_vandc,       emit_32(a64_neon_bic(0, 0, 1));)
KPX_A64_VEC2(gen_op_vor_VD_V0_V1,    emit_32(a64_neon_orr(0, 0, 1));)
KPX_A64_VEC2(gen_op_mmx_vor,         emit_32(a64_neon_orr(0, 0, 1));)
KPX_A64_VEC2(gen_op_vxor_VD_V0_V1,   emit_32(a64_neon_eor(0, 0, 1));)
KPX_A64_VEC2(gen_op_mmx_vxor,        emit_32(a64_neon_eor(0, 0, 1));)
KPX_A64_VEC2(gen_op_vnor_VD_V0_V1,   emit_32(a64_neon_orr(0, 0, 1)); emit_32(a64_neon_not(0, 0));)
KPX_A64_VEC2(gen_op_vaddfp_VD_V0_V1, emit_32(a64_neon_fadd(0, 0, 1));)
KPX_A64_VEC2(gen_op_vsubfp_VD_V0_V1, emit_32(a64_neon_fsub(0, 0, 1));)
KPX_A64_VEC2(gen_op_mmx_vaddubm,     emit_32(a64_neon_add(0, 0, 0, 1));)
KPX_A64_VEC2(gen_op_mmx_vadduhm,     emit_32(a64_neon_add(1, 0, 0, 1));)
KPX_A64_VEC2(gen_op_mmx_vadduwm,     emit_32(a64_neon_add(2, 0, 0, 1));)
KPX_A64_VEC2(gen_op_mmx_vsububm,     emit_32(a64_neon_sub(0, 0, 0, 1));)
KPX_A64_VEC2(gen_op_mmx_vsubuhm,     emit_32(a64_neon_sub(1, 0, 0, 1));)
KPX_A64_VEC2(gen_op_mmx_vsubuwm,     emit_32(a64_neon_sub(2, 0, 0, 1));)
KPX_A64_VEC2(gen_op_mmx_vcmpequb,    emit_32(a64_neon_cmeq(0, 0, 0, 1));)
KPX_A64_VEC2(gen_op_mmx_vcmpequh,    emit_32(a64_neon_cmeq(1, 0, 0, 1));)
KPX_A64_VEC2(gen_op_mmx_vcmpequw,    emit_32(a64_neon_cmeq(2, 0, 0, 1));)
KPX_A64_VEC2(gen_op_mmx_vcmpgtsb,    emit_32(a64_neon_cmgt(0, 0, 0, 1));)
KPX_A64_VEC2(gen_op_mmx_vcmpgtsh,    emit_32(a64_neon_cmgt(1, 0, 0, 1));)
KPX_A64_VEC2(gen_op_mmx_vcmpgtsw,    emit_32(a64_neon_cmgt(2, 0, 0, 1));)
KPX_A64_VEC2(gen_op_mmx_vmaxsh,      emit_32(a64_neon_smax(1, 0, 0, 1));)
KPX_A64_VEC2(gen_op_mmx_vmaxub,      emit_32(a64_neon_umax(0, 0, 0, 1));)
KPX_A64_VEC2(gen_op_mmx_vminsh,      emit_32(a64_neon_smin(1, 0, 0, 1));)
KPX_A64_VEC2(gen_op_mmx_vminub,      emit_32(a64_neon_umin(0, 0, 0, 1));)
KPX_A64_VEC2(gen_op_neon_vavgub,     emit_32(a64_neon_urhadd(0, 0, 0, 1));)
KPX_A64_VEC2(gen_op_neon_vavguh,     emit_32(a64_neon_urhadd(1, 0, 0, 1));)
KPX_A64_VEC2(gen_op_neon_vcmpeqfp,   emit_32(a64_neon_fcmeq(0, 0, 1));)
KPX_A64_VEC2(gen_op_neon_vcmpgefp,   emit_32(a64_neon_fcmge(0, 0, 1));)
KPX_A64_VEC2(gen_op_neon_vcmpgtfp,   emit_32(a64_neon_fcmgt(0, 0, 1));)
#undef KPX_A64_VEC2

KPX_OP0(gen_op_vmaddfp_VD_V0_V1_V2,  emit_32(a64_ldr_q(0, A64_T0, 0)); emit_32(a64_ldr_q(1, A64_T1, 0)); emit_32(a64_ldr_q(2, A64_T2, 0)); emit_32(a64_neon_fmla(1, 0, 2)); emit_32(a64_str_q(1, A64_VD, 0));)
KPX_OP0(gen_op_vnmsubfp_VD_V0_V1_V2, emit_32(a64_ldr_q(0, A64_T0, 0)); emit_32(a64_ldr_q(1, A64_T1, 0)); emit_32(a64_ldr_q(2, A64_T2, 0)); emit_32(a64_neon_fmls(1, 0, 2)); emit_32(a64_str_q(1, A64_VD, 0));)
KPX_OP0(gen_op_neon_vsel,            emit_32(a64_ldr_q(0, A64_T0, 0)); emit_32(a64_ldr_q(1, A64_T1, 0)); emit_32(a64_ldr_q(2, A64_T2, 0)); emit_32(a64_neon_bsl(2, 1, 0)); emit_32(a64_str_q(2, A64_VD, 0));)
KPX_OP0(gen_op_neon_vperm,
	emit_32(a64_ldr_q(0, A64_T0, 0)); emit_32(a64_ldr_q(1, A64_T1, 0)); emit_32(a64_ldr_q(2, A64_T2, 0));
	emit_32(a64_neon_movi_b(3, 0x1f)); emit_32(a64_neon_and(2, 2, 3));
	emit_32(a64_neon_movi_b(3, 3)); emit_32(a64_neon_eor(2, 2, 3));
	emit_32(a64_neon_tbl2(0, 0, 2)); emit_32(a64_str_q(0, A64_VD, 0));)
KPX_OP1(gen_op_neon_vsplat_b_im,   emit_32(a64_ldr_q(0, A64_T0, 0)); emit_32(a64_neon_dup_elem_b(0, 0, (int)param1)); emit_32(a64_str_q(0, A64_VD, 0));)
KPX_OP1(gen_op_neon_vsplat_h_im,   emit_32(a64_ldr_q(0, A64_T0, 0)); emit_32(a64_neon_dup_elem_h(0, 0, (int)param1)); emit_32(a64_str_q(0, A64_VD, 0));)
KPX_OP1(gen_op_neon_vsplat_w_im,   emit_32(a64_ldr_q(0, A64_T0, 0)); emit_32(a64_neon_dup_elem_s(0, 0, (int)param1)); emit_32(a64_str_q(0, A64_VD, 0));)
KPX_OP1(gen_op_neon_vsplatis_b_im, a64_emit_mov_imm32(*this, A64_X16, (uint32)param1); emit_32(a64_neon_dup_gen_b(0, A64_X16)); emit_32(a64_str_q(0, A64_VD, 0));)
KPX_OP1(gen_op_neon_vsplatis_h_im, a64_emit_mov_imm32(*this, A64_X16, (uint32)param1); emit_32(a64_neon_dup_gen_h(0, A64_X16)); emit_32(a64_str_q(0, A64_VD, 0));)
KPX_OP1(gen_op_neon_vsplatis_w_im, a64_emit_mov_imm32(*this, A64_X16, (uint32)param1); emit_32(a64_neon_dup_gen_s(0, A64_X16)); emit_32(a64_str_q(0, A64_VD, 0));)

KPX_OP0(gen_op_record_cr6_VD,
	emit_32(a64_ldr_q(0, A64_VD, 0));
	emit_32(a64_neon_uminv_b(1, 0)); emit_32(a64_neon_umaxv_b(2, 0));
	emit_32(a64_neon_umov_b0(A64_X16, 1)); emit_32(a64_neon_umov_b0(A64_X17, 2));
	emit_32(a64_cmp_imm(A64_X16, 0xff)); emit_32(a64_cset(A64_X16, A64_EQ)); emit_32(a64_lsl_imm(A64_X16, A64_X16, 7));
	emit_32(a64_cmp_imm(A64_X17, 0)); emit_32(a64_cset(A64_X17, A64_EQ)); emit_32(a64_lsl_imm(A64_X17, A64_X17, 5));
	emit_32(a64_orr_reg(A64_X16, A64_X16, A64_X17));
	emit_32(a64_ldr_w(A64_X17, A64_CPU, (uint32)kpx_jit_cr_offset(cpu())));
	emit_32(a64_movz_w(A64_X9, 0xf0, 0)); emit_32(a64_bic_reg(A64_X17, A64_X17, A64_X9));
	emit_32(a64_orr_reg(A64_X17, A64_X17, A64_X16));
	emit_32(a64_str_w(A64_X17, A64_CPU, (uint32)kpx_jit_cr_offset(cpu())));)
KPX_OP0(gen_op_mfvscr_VD,
	emit_32(a64_ldr_w(A64_X16, A64_CPU, (uint32)kpx_jit_vscr_offset(cpu())));
	emit_32(a64_str_w(A64_X16, A64_VD, 12));
	emit_32(a64_movz_w(A64_X16, 0, 0));
	emit_32(a64_str_w(A64_X16, A64_VD, 0)); emit_32(a64_str_w(A64_X16, A64_VD, 4)); emit_32(a64_str_w(A64_X16, A64_VD, 8));)
KPX_OP0(gen_op_mtvscr_V0,
	emit_32(a64_ldr_w(A64_X16, A64_VD, 12));
	emit_32(a64_str_w(A64_X16, A64_CPU, (uint32)kpx_jit_vscr_offset(cpu())));)
KPX_OP0(gen_op_load_vect_VD_T0,  emit_32(a64_mov_x(0, A64_VD)); emit_32(a64_mov_w(1, A64_T0)); a64_emit_call(*this, (uintptr)&kpx_op_load_vect);)
KPX_OP0(gen_op_store_vect_VD_T0, emit_32(a64_mov_x(0, A64_VD)); emit_32(a64_mov_w(1, A64_T0)); a64_emit_call(*this, (uintptr)&kpx_op_store_vect);)
KPX_OP0(gen_op_load_word_VD_T0,  emit_32(a64_mov_x(0, A64_VD)); emit_32(a64_mov_w(1, A64_T0)); a64_emit_call(*this, (uintptr)&kpx_op_load_word_vect);)
KPX_OP0(gen_op_store_word_VD_T0, emit_32(a64_mov_x(0, A64_VD)); emit_32(a64_mov_w(1, A64_T0)); a64_emit_call(*this, (uintptr)&kpx_op_store_word_vect);)

// ---- ARM64-only trap-chaining guard ----------------------------------------
KPX_OP1(gen_op_sheep_guard_im,
	a64_emit_mov_imm32(*this, A64_X16, (uint32)param1);
	emit_32(a64_ldr_w(A64_X17, A64_CPU, (uint32)kpx_jit_pc_offset(cpu())));
	emit_32(a64_eor_reg(A64_X16, A64_X16, A64_X17));
	emit_32(a64_ldr_w(A64_X17, A64_CPU, (uint32)kpx_jit_spcflags_offset(cpu())));
	emit_32(a64_orr_reg(A64_X16, A64_X16, A64_X17));
	jmp_addr[0] = code_ptr();
	emit_32(a64_cbz_w(A64_X16, 0));)
