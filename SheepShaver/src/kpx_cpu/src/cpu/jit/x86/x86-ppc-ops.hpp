// x86-ppc-ops.hpp - Pure-C++ x86_64 & x86_32 PowerPC Kheperix JIT backend ops
// SPDX-License-Identifier: GPL-2.0-or-later

#ifdef DYNGEN_IMPL
#include "cpu/jit/x86/x86-emit.hpp"

static inline void x86_emit_cmp_nibble(basic_jit_cache &c, void *cpu_p, int lt_cc, int gt_cc)
{
	x86_cmovcc(c, lt_cc, XE_RAX, XE_RCX);
	x86_cmovcc(c, gt_cc, XE_RAX, XE_RDX);
	x86_movzx_r32_m8(c, XE_RCX, XE_CPU, (int32)kpx_jit_xer_offset(cpu_p));
	x86_alu_r32_r32(c, 1, XE_RAX, XE_RCX);
	x86_mov_r32_r32(c, XE_T0, XE_RAX);
}

static inline void x86_emit_prep_branch(basic_jit_cache &c, void *cpu_p, bool test_cond, bool cond_true, bool dec_ctr, bool ctr_zero)
{
	if (test_cond && !dec_ctr) {
		if (!cond_true) x86_alu_r32_imm(c, 6, XE_T1, 1);
		return;
	}
	if (test_cond) {
		x86_mov_r32_r32(c, XE_RDX, XE_T1);
		if (!cond_true) x86_alu_r32_imm(c, 6, XE_RDX, 1);
	}
	if (dec_ctr) {
		x86_xor_zero(c, XE_RCX);
		x86_mov_r32_m32(c, XE_RAX, XE_CPU, (int32)kpx_jit_ctr_offset(cpu_p));
		x86_alu_r32_imm(c, 5, XE_RAX, 1);
		x86_mov_m32_r32(c, XE_CPU, (int32)kpx_jit_ctr_offset(cpu_p), XE_RAX);
		x86_setcc(c, ctr_zero ? XE_CC_E : XE_CC_NE, XE_RCX);
	}
	if (test_cond && dec_ctr) {
		x86_alu_r32_r32(c, 4, XE_RDX, XE_RCX);
		x86_mov_r32_r32(c, XE_T1, XE_RDX);
	} else if (dec_ctr) {
		x86_mov_r32_r32(c, XE_T1, XE_RCX);
	} else {
		x86_mov_r32_imm(c, XE_T1, 1);
	}
}

static inline void x86_emit_fp_load_double(basic_jit_cache &c)
{
#if defined(__x86_64__)
	uint8 *j_slow = x86_emit_fastmem_guard(c);
	x86_mov_r64_m64_bi(c, XE_RCX, XE_VMBASE, XE_RAX);
	x86_bswap_r64(c, XE_RCX);
	x86_movq_xmm_r64(c, XE_FD, XE_RCX);
	uint8 *j_done = c.code_ptr();
	x86_jmp_rel8(c, 0);
	x86_patch_rel8(c, j_slow);
	x86_call_u64_to_xmm(c, (uintptr)&kpx_vm_read_8, XE_RAX, XE_FD);
	x86_patch_rel8(c, j_done);
#else
	x86_call_u64_to_xmm(c, (uintptr)&kpx_vm_read_8, XE_RAX, XE_FD);
#endif
}

static inline void x86_emit_fp_store_double(basic_jit_cache &c)
{
#if defined(__x86_64__)
	uint8 *j_slow = x86_emit_fastmem_guard(c);
	x86_movq_r64_xmm(c, XE_RCX, XE_F0);
	x86_bswap_r64(c, XE_RCX);
	x86_mov_m64_r64_bi(c, XE_VMBASE, XE_RAX, XE_RCX);
	uint8 *j_done = c.code_ptr();
	x86_jmp_rel8(c, 0);
	x86_patch_rel8(c, j_slow);
	x86_call_u32_xmm64(c, (uintptr)&kpx_vm_write_8, XE_RAX, XE_F0);
	x86_patch_rel8(c, j_done);
#else
	x86_call_u32_xmm64(c, (uintptr)&kpx_vm_write_8, XE_RAX, XE_F0);
#endif
}

static inline void x86_store_xmm_to_vd(basic_jit_cache &c, int xmm)
{
#if defined(__x86_64__)
	x86_movdqu_m_xmm(c, XE_VD, 0, xmm);
#else
	x86_load_vd(c, XE_RAX);
	x86_movdqu_m_xmm(c, XE_RAX, 0, xmm);
#endif
}
static inline void x86_emit_jump_next_A0(basic_jit_cache &c, void *cpu_p)
{
	x86_mov_r32_m32(c, XE_RAX, XE_CPU, (int32)kpx_jit_pc_offset(cpu_p));
	x86_cmp_m32_r32(c, XE_T0, (int32)kpx_jit_bi_pc_offset(), XE_RAX);
	uint8 *j_miss = c.code_ptr();
	x86_jcc_rel8(c, XE_CC_NE, 0);
	x86_mov_p_mp(c, XE_RAX, XE_T0, (int32)kpx_jit_bi_entry_offset());
	x86_jmp_r(c, XE_RAX);
	x86_patch_rel8(c, j_miss);
	x86_call_2pp(c, (uintptr)&kpx_jit_jump_next, XE_CPU, XE_T0);
#if defined(__x86_64__)
	x86_rex(c, true, XE_RAX, 0, XE_RAX); c.emit_8(0x85); x86_modrm_rr(c, XE_RAX, XE_RAX);
#else
	x86_test_r32_r32(c, XE_RAX, XE_RAX);
#endif
	x86_jcc_rel8(c, XE_CC_E, 2);
	x86_jmp_r(c, XE_RAX);
}

static inline void x86_emit_record_cr6_VD(basic_jit_cache &c, void *cpu_p)
{
#if defined(__x86_64__)
	x86_movdqu_xmm_m(c, 0, XE_VD, 0);
#else
	x86_load_vd(c, XE_RAX);
	x86_movdqu_xmm_m(c, 0, XE_RAX, 0);
#endif
	x86_pmovmskb(c, XE_RDX, 0);
	x86_xor_zero(c, XE_RAX); x86_xor_zero(c, XE_RCX);
	x86_alu_r32_imm(c, 7, XE_RDX, 0xffffu); x86_setcc(c, XE_CC_E, XE_RAX); x86_shift_imm(c, 4, XE_RAX, 7);
	x86_test_r32_r32(c, XE_RDX, XE_RDX);    x86_setcc(c, XE_CC_E, XE_RCX); x86_shift_imm(c, 4, XE_RCX, 5);
	x86_alu_r32_r32(c, 1, XE_RAX, XE_RCX);
	x86_mov_r32_m32(c, XE_RCX, XE_CPU, (int32)kpx_jit_cr_offset(cpu_p));
	x86_alu_r32_imm(c, 4, XE_RCX, ~0xf0u);
	x86_alu_r32_r32(c, 1, XE_RCX, XE_RAX);
	x86_mov_m32_r32(c, XE_CPU, (int32)kpx_jit_cr_offset(cpu_p), XE_RCX);
}
#endif // DYNGEN_IMPL

// ---- Control / PC / spcflags / jump_next -----------------------------------
KPX_OP1(gen_op_set_PC_im, x86_mov_m32_imm(*this, XE_CPU, (int32)kpx_jit_pc_offset(cpu()), (uint32)param1);)
KPX_OP0(gen_op_set_PC_T0, x86_mov_m32_r32(*this, XE_CPU, (int32)kpx_jit_pc_offset(cpu()), XE_T0);)
KPX_OP1(gen_op_inc_PC,
	x86_mov_r32_m32(*this, XE_RAX, XE_CPU, (int32)kpx_jit_pc_offset(cpu()));
	x86_alu_r32_imm(*this, 0, XE_RAX, (uint32)param1);
	x86_mov_m32_r32(*this, XE_CPU, (int32)kpx_jit_pc_offset(cpu()), XE_RAX);)
KPX_OP0(gen_op_spcflags_check,
	x86_mov_r32_m32(*this, XE_RAX, XE_CPU, (int32)kpx_jit_spcflags_offset(cpu()));
	x86_test_r32_r32(*this, XE_RAX, XE_RAX);
	x86_jcc_rel32(*this, XE_CC_E, 0);
	jmp_addr[0] = code_ptr() - 4;)
KPX_OP1(gen_op_spcflags_init,  x86_call_2pi(*this, (uintptr)&kpx_op_spcflags_init, XE_CPU, (uint32)param1);)
KPX_OP1(gen_op_spcflags_set,   x86_call_2pi(*this, (uintptr)&kpx_op_spcflags_set, XE_CPU, (uint32)param1);)
KPX_OP1(gen_op_spcflags_clear, x86_call_2pi(*this, (uintptr)&kpx_op_spcflags_clear, XE_CPU, (uint32)param1);)
KPX_OP0(gen_op_jump_next_A0, x86_emit_jump_next_A0(*this, cpu());)
KPX_OP1(gen_op_inc_32_mem,
	x86_mov_p_imm(*this, XE_RAX, (uintptr)param1);
	x86_mov_r32_m32(*this, XE_RCX, XE_RAX, 0);
	x86_alu_r32_imm(*this, 0, XE_RCX, 1);
	x86_mov_m32_r32(*this, XE_RAX, 0, XE_RCX);)
KPX_OP0(gen_op_emms, )

// ---- GPR / SPR loads & stores ----------------------------------------------
#define KPX_X86_GPR(N, TNAME, TREG) \
	KPX_OP0(gen_op_load_##TNAME##_GPR##N,  x86_mov_r32_m32(*this, TREG, XE_CPU, (int32)kpx_jit_gpr_offset(cpu(), N));) \
	KPX_OP0(gen_op_store_##TNAME##_GPR##N, x86_mov_m32_r32(*this, XE_CPU, (int32)kpx_jit_gpr_offset(cpu(), N), TREG);)
KPX_REP32(KPX_X86_GPR, T0, XE_T0)
KPX_REP32(KPX_X86_GPR, T1, XE_T1)
KPX_REP32(KPX_X86_GPR, T2, XE_T2)
#undef KPX_X86_GPR

KPX_OP0(gen_op_load_T0_LR,          x86_mov_r32_m32(*this, XE_T0, XE_CPU, (int32)kpx_jit_lr_offset(cpu()));)
KPX_OP0(gen_op_store_T0_LR,         x86_mov_m32_r32(*this, XE_CPU, (int32)kpx_jit_lr_offset(cpu()), XE_T0);)
KPX_OP0(gen_op_load_T0_LR_aligned,  x86_mov_r32_m32(*this, XE_T0, XE_CPU, (int32)kpx_jit_lr_offset(cpu())); x86_alu_r32_imm(*this, 4, XE_T0, ~3u);)
KPX_OP1(gen_op_store_im_LR,         x86_mov_m32_imm(*this, XE_CPU, (int32)kpx_jit_lr_offset(cpu()), (uint32)param1);)
KPX_OP0(gen_op_load_T0_CTR,         x86_mov_r32_m32(*this, XE_T0, XE_CPU, (int32)kpx_jit_ctr_offset(cpu()));)
KPX_OP0(gen_op_store_T0_CTR,        x86_mov_m32_r32(*this, XE_CPU, (int32)kpx_jit_ctr_offset(cpu()), XE_T0);)
KPX_OP0(gen_op_load_T0_CTR_aligned, x86_mov_r32_m32(*this, XE_T0, XE_CPU, (int32)kpx_jit_ctr_offset(cpu())); x86_alu_r32_imm(*this, 4, XE_T0, ~3u);)
KPX_OP0(gen_op_load_T0_CR,          x86_mov_r32_m32(*this, XE_T0, XE_CPU, (int32)kpx_jit_cr_offset(cpu()));)
KPX_OP0(gen_op_store_T0_CR,         x86_mov_m32_r32(*this, XE_CPU, (int32)kpx_jit_cr_offset(cpu()), XE_T0);)
KPX_OP0(gen_op_load_T0_VRSAVE,      x86_mov_r32_m32(*this, XE_T0, XE_CPU, (int32)kpx_jit_vrsave_offset(cpu()));)
KPX_OP0(gen_op_store_T0_VRSAVE,     x86_mov_m32_r32(*this, XE_CPU, (int32)kpx_jit_vrsave_offset(cpu()), XE_T0);)
KPX_OP0(gen_op_load_T0_PC,          x86_mov_r32_m32(*this, XE_T0, XE_CPU, (int32)kpx_jit_pc_offset(cpu()));)
KPX_OP0(gen_op_store_T0_PC,         x86_mov_m32_r32(*this, XE_CPU, (int32)kpx_jit_pc_offset(cpu()), XE_T0);)
KPX_OP0(gen_op_load_T0_XER,         x86_call_1p(*this, (uintptr)&kpx_op_load_xer, XE_CPU); x86_mov_r32_r32(*this, XE_T0, XE_RAX);)
KPX_OP0(gen_op_store_T0_XER,        x86_call_2pu(*this, (uintptr)&kpx_op_store_xer, XE_CPU, XE_T0);)

// ---- PPC ALU / shifts / rotates / XER --------------------------------------
KPX_OP0(gen_op_subf_T0_T1,   x86_mov_r32_r32(*this, XE_RAX, XE_T1); x86_alu_r32_r32(*this, 5, XE_RAX, XE_T0); x86_mov_r32_r32(*this, XE_T0, XE_RAX);)
KPX_OP0(gen_op_cntlzw_32_T0,
	x86_bsr_r32_r32(*this, XE_RCX, XE_T0);
	x86_mov_r32_imm(*this, XE_RAX, 31);
	x86_alu_r32_r32(*this, 5, XE_RAX, XE_RCX);
	x86_mov_r32_imm(*this, XE_RCX, 32);
	x86_test_r32_r32(*this, XE_T0, XE_T0);
	x86_cmovcc(*this, XE_CC_E, XE_RAX, XE_RCX);
	x86_mov_r32_r32(*this, XE_T0, XE_RAX);)
KPX_OP0(gen_op_mulhw_T0_T1,  x86_mov_r32_r32(*this, XE_RAX, XE_T0); x86_mul_edx_eax(*this, XE_T1, true);  x86_mov_r32_r32(*this, XE_T0, XE_RDX);)
KPX_OP0(gen_op_mulhwu_T0_T1, x86_mov_r32_r32(*this, XE_RAX, XE_T0); x86_mul_edx_eax(*this, XE_T1, false); x86_mov_r32_r32(*this, XE_T0, XE_RDX);)
KPX_OP1(gen_op_mulli_T0_im,  x86_imul_r32_imm(*this, XE_T0, XE_T0, (uint32)param1);)
KPX_OP0(gen_op_slw_T0_T1,    x86_mov_r32_r32(*this, XE_RCX, XE_T1); x86_shift_cl(*this, 4, XE_T0); x86_xor_zero(*this, XE_RAX); x86_test_r32_imm(*this, XE_RCX, 0x20); x86_cmovcc(*this, XE_CC_NE, XE_T0, XE_RAX);)
KPX_OP0(gen_op_srw_T0_T1,    x86_mov_r32_r32(*this, XE_RCX, XE_T1); x86_shift_cl(*this, 5, XE_T0); x86_xor_zero(*this, XE_RAX); x86_test_r32_imm(*this, XE_RCX, 0x20); x86_cmovcc(*this, XE_CC_NE, XE_T0, XE_RAX);)
KPX_OP0(gen_op_sraw_T0_T1,   x86_call_3puu(*this, (uintptr)&kpx_op_sraw, XE_CPU, XE_T0, XE_T1); x86_mov_r32_r32(*this, XE_T0, XE_RAX);)
KPX_OP1(gen_op_sraw_T0_im,   x86_call_3pui(*this, (uintptr)&kpx_op_srawi, XE_CPU, XE_T0, (uint32)param1); x86_mov_r32_r32(*this, XE_T0, XE_RAX);)
KPX_OP2(gen_op_rlwinm_T0_T1, x86_shift_imm(*this, 0, XE_T0, (uint8)param1); x86_alu_r32_imm(*this, 4, XE_T0, (uint32)param2);)
KPX_OP1(gen_op_rlwnm_T0_T1,  x86_mov_r32_r32(*this, XE_RCX, XE_T1); x86_shift_cl(*this, 0, XE_T0); x86_alu_r32_imm(*this, 4, XE_T0, (uint32)param1);)
KPX_OP2(gen_op_rlwimi_T0_T1,
	x86_mov_r32_r32(*this, XE_RAX, XE_T1);
	x86_shift_imm(*this, 0, XE_RAX, (uint8)param1);
	x86_alu_r32_imm(*this, 4, XE_RAX, (uint32)param2);
	x86_alu_r32_imm(*this, 4, XE_T0, ~(uint32)param2);
	x86_alu_r32_r32(*this, 1, XE_T0, XE_RAX);)

// Inline hot XER.CA (offset +2 in powerpc_xer_register) ops
KPX_OP0(gen_op_addc_T0_T1,  x86_alu_r32_r32(*this, 0, XE_T0, XE_T1); x86_setcc_m8(*this, XE_CC_B, XE_CPU, (int32)kpx_jit_xer_offset(cpu()) + 2);)
KPX_OP1(gen_op_addc_T0_im,  x86_alu_r32_imm(*this, 0, XE_T0, (uint32)param1); x86_setcc_m8(*this, XE_CC_B, XE_CPU, (int32)kpx_jit_xer_offset(cpu()) + 2);)
KPX_OP0(gen_op_adde_T0_T1,  x86_cmp_m8_imm(*this, XE_CPU, (int32)kpx_jit_xer_offset(cpu()) + 2, 1); x86_cmc(*this); x86_alu_r32_r32(*this, 2, XE_T0, XE_T1); x86_setcc_m8(*this, XE_CC_B, XE_CPU, (int32)kpx_jit_xer_offset(cpu()) + 2);)
KPX_OP0(gen_op_addze_T0,    x86_cmp_m8_imm(*this, XE_CPU, (int32)kpx_jit_xer_offset(cpu()) + 2, 1); x86_cmc(*this); x86_alu_r32_imm(*this, 2, XE_T0, 0); x86_setcc_m8(*this, XE_CC_B, XE_CPU, (int32)kpx_jit_xer_offset(cpu()) + 2);)
KPX_OP0(gen_op_subfc_T0_T1, x86_mov_r32_r32(*this, XE_RAX, XE_T1); x86_alu_r32_r32(*this, 5, XE_RAX, XE_T0); x86_setcc_m8(*this, XE_CC_AE, XE_CPU, (int32)kpx_jit_xer_offset(cpu()) + 2); x86_mov_r32_r32(*this, XE_T0, XE_RAX);)
KPX_OP1(gen_op_subfc_T0_im, x86_mov_r32_imm(*this, XE_RAX, (uint32)param1); x86_alu_r32_r32(*this, 5, XE_RAX, XE_T0); x86_setcc_m8(*this, XE_CC_AE, XE_CPU, (int32)kpx_jit_xer_offset(cpu()) + 2); x86_mov_r32_r32(*this, XE_T0, XE_RAX);)
KPX_OP0(gen_op_subfe_T0_T1, x86_mov_r32_r32(*this, XE_RAX, XE_T1); x86_cmp_m8_imm(*this, XE_CPU, (int32)kpx_jit_xer_offset(cpu()) + 2, 1); x86_alu_r32_r32(*this, 3, XE_RAX, XE_T0); x86_setcc_m8(*this, XE_CC_AE, XE_CPU, (int32)kpx_jit_xer_offset(cpu()) + 2); x86_mov_r32_r32(*this, XE_T0, XE_RAX);)

#define KPX_X86_XER2(OP) KPX_OP0(gen_op_##OP##_T0_T1, x86_call_3puu(*this, (uintptr)&kpx_op_##OP, XE_CPU, XE_T0, XE_T1); x86_mov_r32_r32(*this, XE_T0, XE_RAX);)
#define KPX_X86_XER1(OP) KPX_OP0(gen_op_##OP##_T0,    x86_call_2pu(*this, (uintptr)&kpx_op_##OP, XE_CPU, XE_T0); x86_mov_r32_r32(*this, XE_T0, XE_RAX);)
KPX_X86_XER2(addo)  KPX_X86_XER2(addco) KPX_X86_XER2(addeo)
KPX_X86_XER2(subfo) KPX_X86_XER2(subfco) KPX_X86_XER2(subfeo)
KPX_X86_XER2(mullwo) KPX_X86_XER2(divw) KPX_X86_XER2(divwo) KPX_X86_XER2(divwu) KPX_X86_XER2(divwuo)
KPX_X86_XER1(addme) KPX_X86_XER1(addmeo) KPX_X86_XER1(addzeo)
KPX_X86_XER1(subfme) KPX_X86_XER1(subfmeo) KPX_X86_XER1(subfze) KPX_X86_XER1(subfzeo) KPX_X86_XER1(nego)
#undef KPX_X86_XER2
#undef KPX_X86_XER1

// ---- Compares & CR ---------------------------------------------------------
#define KPX_X86_CMP_PROLOGUE x86_mov_r32_imm(*this, XE_RAX, 2); x86_mov_r32_imm(*this, XE_RCX, 8); x86_mov_r32_imm(*this, XE_RDX, 4);
KPX_OP0(gen_op_compare_T0_T1,          KPX_X86_CMP_PROLOGUE x86_alu_r32_r32(*this, 7, XE_T0, XE_T1); x86_emit_cmp_nibble(*this, cpu(), XE_CC_L, XE_CC_G);)
KPX_OP0(gen_op_compare_T0_0,           KPX_X86_CMP_PROLOGUE x86_alu_r32_imm(*this, 7, XE_T0, 0);     x86_emit_cmp_nibble(*this, cpu(), XE_CC_L, XE_CC_G);)
KPX_OP1(gen_op_compare_T0_im,          KPX_X86_CMP_PROLOGUE x86_alu_r32_imm(*this, 7, XE_T0, (uint32)param1); x86_emit_cmp_nibble(*this, cpu(), XE_CC_L, XE_CC_G);)
KPX_OP0(gen_op_compare_logical_T0_T1,  KPX_X86_CMP_PROLOGUE x86_alu_r32_r32(*this, 7, XE_T0, XE_T1); x86_emit_cmp_nibble(*this, cpu(), XE_CC_B, XE_CC_A);)
KPX_OP0(gen_op_compare_logical_T0_0,   KPX_X86_CMP_PROLOGUE x86_alu_r32_imm(*this, 7, XE_T0, 0);     x86_emit_cmp_nibble(*this, cpu(), XE_CC_B, XE_CC_A);)
KPX_OP1(gen_op_compare_logical_T0_im,  KPX_X86_CMP_PROLOGUE x86_alu_r32_imm(*this, 7, XE_T0, (uint32)param1); x86_emit_cmp_nibble(*this, cpu(), XE_CC_B, XE_CC_A);)
KPX_OP0(gen_op_record_cr0_T0,
	KPX_X86_CMP_PROLOGUE
	x86_test_r32_r32(*this, XE_T0, XE_T0);
	x86_cmovcc(*this, XE_CC_L, XE_RAX, XE_RCX);
	x86_cmovcc(*this, XE_CC_G, XE_RAX, XE_RDX);
	x86_movzx_r32_m8(*this, XE_RCX, XE_CPU, (int32)kpx_jit_xer_offset(cpu()));
	x86_alu_r32_r32(*this, 1, XE_RAX, XE_RCX);
	x86_shift_imm(*this, 4, XE_RAX, 28);
	x86_mov_r32_m32(*this, XE_RCX, XE_CPU, (int32)kpx_jit_cr_offset(cpu()));
	x86_alu_r32_imm(*this, 4, XE_RCX, 0x0fffffffu);
	x86_alu_r32_r32(*this, 1, XE_RCX, XE_RAX);
	x86_mov_m32_r32(*this, XE_CPU, (int32)kpx_jit_cr_offset(cpu()), XE_RCX);)
#undef KPX_X86_CMP_PROLOGUE

KPX_OP0(gen_op_record_cr1,
	x86_mov_r32_m32(*this, XE_RAX, XE_CPU, (int32)kpx_jit_fpscr_offset(cpu()));
	x86_shift_imm(*this, 5, XE_RAX, 4);
	x86_alu_r32_imm(*this, 4, XE_RAX, 0x0f000000u);
	x86_mov_r32_m32(*this, XE_RCX, XE_CPU, (int32)kpx_jit_cr_offset(cpu()));
	x86_alu_r32_imm(*this, 4, XE_RCX, 0xf0ffffffu);
	x86_alu_r32_r32(*this, 1, XE_RCX, XE_RAX);
	x86_mov_m32_r32(*this, XE_CPU, (int32)kpx_jit_cr_offset(cpu()), XE_RCX);)
KPX_OP1(gen_op_mtcrf_T0_im,
	x86_mov_r32_m32(*this, XE_RAX, XE_CPU, (int32)kpx_jit_cr_offset(cpu()));
	x86_alu_r32_imm(*this, 4, XE_RAX, ~(uint32)param1);
	x86_mov_r32_r32(*this, XE_RCX, XE_T0);
	x86_alu_r32_imm(*this, 4, XE_RCX, (uint32)param1);
	x86_alu_r32_r32(*this, 1, XE_RAX, XE_RCX);
	x86_mov_m32_r32(*this, XE_CPU, (int32)kpx_jit_cr_offset(cpu()), XE_RAX);)

#define KPX_X86_CR(N, unused) \
	KPX_OP0(gen_op_load_T0_cr##N, \
		x86_mov_r32_m32(*this, XE_T0, XE_CPU, (int32)kpx_jit_cr_offset(cpu())); \
		x86_shift_imm(*this, 5, XE_T0, 28 - 4 * (N)); \
		x86_alu_r32_imm(*this, 4, XE_T0, 0xf);) \
	KPX_OP0(gen_op_store_T0_cr##N, \
		x86_mov_r32_r32(*this, XE_RAX, XE_T0); \
		x86_alu_r32_imm(*this, 4, XE_RAX, 0xf); \
		x86_shift_imm(*this, 4, XE_RAX, 28 - 4 * (N)); \
		x86_mov_r32_m32(*this, XE_RCX, XE_CPU, (int32)kpx_jit_cr_offset(cpu())); \
		x86_alu_r32_imm(*this, 4, XE_RCX, ~(0xfu << (28 - 4 * (N)))); \
		x86_alu_r32_r32(*this, 1, XE_RCX, XE_RAX); \
		x86_mov_m32_r32(*this, XE_CPU, (int32)kpx_jit_cr_offset(cpu()), XE_RCX);)
KPX_REP8(KPX_X86_CR, 0)
#undef KPX_X86_CR

#define KPX_X86_CRB(N, TNAME, TREG) \
	KPX_OP0(gen_op_load_##TNAME##_crb##N, \
		x86_mov_r32_m32(*this, TREG, XE_CPU, (int32)kpx_jit_cr_offset(cpu())); \
		x86_shift_imm(*this, 5, TREG, 31 - (N)); \
		x86_alu_r32_imm(*this, 4, TREG, 1);) \
	KPX_OP0(gen_op_store_##TNAME##_crb##N, \
		x86_mov_r32_r32(*this, XE_RAX, TREG); \
		x86_alu_r32_imm(*this, 4, XE_RAX, 1); \
		x86_shift_imm(*this, 4, XE_RAX, 31 - (N)); \
		x86_mov_r32_m32(*this, XE_RCX, XE_CPU, (int32)kpx_jit_cr_offset(cpu())); \
		x86_alu_r32_imm(*this, 4, XE_RCX, ~(1u << (31 - (N)))); \
		x86_alu_r32_r32(*this, 1, XE_RCX, XE_RAX); \
		x86_mov_m32_r32(*this, XE_CPU, (int32)kpx_jit_cr_offset(cpu()), XE_RCX);)
KPX_REP32(KPX_X86_CRB, T0, XE_T0)
KPX_REP32(KPX_X86_CRB, T1, XE_T1)
#undef KPX_X86_CRB

// ---- Special memory (lmw, stmw, lwarx, stwcx., dcbz) -----------------------
#define KPX_X86_MW(N) \
	KPX_OP0(gen_op_lmw_T0_##N,  x86_call_3pui(*this, (uintptr)&kpx_op_lmw, XE_CPU, XE_T0, N);) \
	KPX_OP0(gen_op_stmw_T0_##N, x86_call_3pui(*this, (uintptr)&kpx_op_stmw, XE_CPU, XE_T0, N);)
KPX_X86_MW(26) KPX_X86_MW(27) KPX_X86_MW(28) KPX_X86_MW(29) KPX_X86_MW(30) KPX_X86_MW(31)
#undef KPX_X86_MW
KPX_OP1(gen_op_lmw_T0_im,  x86_call_3pui(*this, (uintptr)&kpx_op_lmw, XE_CPU, XE_T0, (uint32)param1);)
KPX_OP1(gen_op_stmw_T0_im, x86_call_3pui(*this, (uintptr)&kpx_op_stmw, XE_CPU, XE_T0, (uint32)param1);)
KPX_OP0(gen_op_lwarx_T0_T1, x86_call_2pu(*this, (uintptr)&kpx_op_lwarx, XE_CPU, XE_T1); x86_mov_r32_r32(*this, XE_T0, XE_RAX);)
KPX_OP0(gen_op_stwcx_T0_T1, x86_call_3puu(*this, (uintptr)&kpx_op_stwcx, XE_CPU, XE_T0, XE_T1);)
KPX_OP0(gen_op_dcbz_T0,     x86_call_1u(*this, (uintptr)&kpx_op_dcbz, XE_T0);)

// ---- Branches --------------------------------------------------------------
KPX_OP0(gen_op_prep_branch_bo_0000, x86_emit_prep_branch(*this, cpu(), true,  false, true,  false);)
KPX_OP0(gen_op_prep_branch_bo_0001, x86_emit_prep_branch(*this, cpu(), true,  false, true,  true);)
KPX_OP0(gen_op_prep_branch_bo_001x, x86_emit_prep_branch(*this, cpu(), true,  false, false, false);)
KPX_OP0(gen_op_prep_branch_bo_0100, x86_emit_prep_branch(*this, cpu(), true,  true,  true,  false);)
KPX_OP0(gen_op_prep_branch_bo_0101, x86_emit_prep_branch(*this, cpu(), true,  true,  true,  true);)
KPX_OP0(gen_op_prep_branch_bo_011x, x86_emit_prep_branch(*this, cpu(), true,  true,  false, false);)
KPX_OP0(gen_op_prep_branch_bo_1x00, x86_emit_prep_branch(*this, cpu(), false, false, true,  false);)
KPX_OP0(gen_op_prep_branch_bo_1x01, x86_emit_prep_branch(*this, cpu(), false, false, true,  true);)
KPX_OP0(gen_op_prep_branch_bo_1x1x, x86_emit_prep_branch(*this, cpu(), false, false, false, false);)

KPX_OP0(gen_op_branch_1_T0, x86_mov_m32_r32(*this, XE_CPU, (int32)kpx_jit_pc_offset(cpu()), XE_T0);)
KPX_OP1(gen_op_branch_1_im, x86_mov_m32_imm(*this, XE_CPU, (int32)kpx_jit_pc_offset(cpu()), (uint32)param1);)
KPX_OP1(gen_op_branch_2_T0_im,
	x86_mov_r32_imm(*this, XE_RAX, (uint32)param1);
	x86_test_r32_r32(*this, XE_T1, XE_T1);
	x86_cmovcc(*this, XE_CC_NE, XE_RAX, XE_T0);
	x86_mov_m32_r32(*this, XE_CPU, (int32)kpx_jit_pc_offset(cpu()), XE_RAX);)
KPX_OP2(gen_op_branch_2_im_im,
	x86_mov_r32_imm(*this, XE_RAX, (uint32)param2);
	x86_mov_r32_imm(*this, XE_RCX, (uint32)param1);
	x86_test_r32_r32(*this, XE_T1, XE_T1);
	x86_cmovcc(*this, XE_CC_NE, XE_RAX, XE_RCX);
	x86_mov_m32_r32(*this, XE_CPU, (int32)kpx_jit_pc_offset(cpu()), XE_RAX);)
KPX_OP0(gen_op_branch_chain_1, x86_jmp_rel32(*this, 0); jmp_addr[0] = code_ptr() - 4;)
KPX_OP0(gen_op_branch_chain_2,
	x86_test_r32_r32(*this, XE_T1, XE_T1);
	x86_jcc_rel8(*this, XE_CC_E, 5);
	x86_jmp_rel32(*this, 0); jmp_addr[0] = code_ptr() - 4;
	x86_jmp_rel32(*this, 0); jmp_addr[1] = code_ptr() - 4;)

// ---- Floating point (xmm4=F0, xmm5=F1, xmm6=F2, xmm7=FD) -------------------
#define KPX_X86_FPR_L(N, FNAME, XREG) KPX_OP0(gen_op_load_##FNAME##_FPR##N,  x86_movsd_xmm_m(*this, XREG, XE_CPU, (int32)kpx_jit_fpr_offset(cpu(), N));)
#define KPX_X86_FPR_S(N, FNAME, XREG) KPX_OP0(gen_op_store_##FNAME##_FPR##N, x86_movsd_m_xmm(*this, XE_CPU, (int32)kpx_jit_fpr_offset(cpu(), N), XREG);)
KPX_REP32(KPX_X86_FPR_L, F0, XE_F0) KPX_REP32(KPX_X86_FPR_L, F1, XE_F1) KPX_REP32(KPX_X86_FPR_L, F2, XE_F2)
KPX_REP32(KPX_X86_FPR_S, F0, XE_F0) KPX_REP32(KPX_X86_FPR_S, F1, XE_F1) KPX_REP32(KPX_X86_FPR_S, F2, XE_F2) KPX_REP32(KPX_X86_FPR_S, FD, XE_FD)
#undef KPX_X86_FPR_L
#undef KPX_X86_FPR_S

KPX_OP0(gen_op_fmov_F0_F1, x86_movsd_xmm_xmm(*this, XE_F0, XE_F1);)
KPX_OP0(gen_op_fmov_F0_F2, x86_movsd_xmm_xmm(*this, XE_F0, XE_F2);)
KPX_OP0(gen_op_fmov_F1_F0, x86_movsd_xmm_xmm(*this, XE_F1, XE_F0);)
KPX_OP0(gen_op_fmov_F1_F2, x86_movsd_xmm_xmm(*this, XE_F1, XE_F2);)
KPX_OP0(gen_op_fmov_F2_F0, x86_movsd_xmm_xmm(*this, XE_F2, XE_F0);)
KPX_OP0(gen_op_fmov_F2_F1, x86_movsd_xmm_xmm(*this, XE_F2, XE_F1);)
KPX_OP0(gen_op_fmov_FD_F0, x86_movsd_xmm_xmm(*this, XE_FD, XE_F0);)
KPX_OP0(gen_op_fmov_FD_F1, x86_movsd_xmm_xmm(*this, XE_FD, XE_F1);)
KPX_OP0(gen_op_fmov_FD_F2, x86_movsd_xmm_xmm(*this, XE_FD, XE_F2);)
KPX_OP0(gen_op_fabs_FD_F0,  x86_movsd_xmm_xmm(*this, XE_FD, XE_F0); x86_sse2_rr(*this, 0x76, 0, 0); x86_psrlq_imm(*this, 0, 1);  x86_sse2_rr(*this, 0xdb, XE_FD, 0);)
KPX_OP0(gen_op_fnabs_FD_F0, x86_movsd_xmm_xmm(*this, XE_FD, XE_F0); x86_sse2_rr(*this, 0x76, 0, 0); x86_psllq_imm(*this, 0, 63); x86_sse2_rr(*this, 0xeb, XE_FD, 0);)
KPX_OP0(gen_op_fneg_FD_F0,  x86_movsd_xmm_xmm(*this, XE_FD, XE_F0); x86_sse2_rr(*this, 0x76, 0, 0); x86_psllq_imm(*this, 0, 63); x86_sse2_rr(*this, 0xef, XE_FD, 0);)

#define KPX_X86_FP2(OP) KPX_OP0(gen_op_##OP##_FD_F0_F1,    x86_call_fp2(*this, (uintptr)&kpx_fp_##OP, XE_F0, XE_F1);)
#define KPX_X86_FP3(OP) KPX_OP0(gen_op_##OP##_FD_F0_F1_F2, x86_call_fp3(*this, (uintptr)&kpx_fp_##OP, XE_F0, XE_F1, XE_F2);)
KPX_X86_FP2(fadd) KPX_X86_FP2(fadds) KPX_X86_FP2(fsub) KPX_X86_FP2(fsubs)
KPX_X86_FP2(fmul) KPX_X86_FP2(fmuls) KPX_X86_FP2(fdiv) KPX_X86_FP2(fdivs)
KPX_X86_FP3(fmadd) KPX_X86_FP3(fmadds) KPX_X86_FP3(fmsub) KPX_X86_FP3(fmsubs)
KPX_X86_FP3(fnmadd) KPX_X86_FP3(fnmadds) KPX_X86_FP3(fnmsub) KPX_X86_FP3(fnmsubs)
#undef KPX_X86_FP2
#undef KPX_X86_FP3

KPX_OP0(gen_op_load_double_FD_T1_0,   x86_ea_eax_0(*this); x86_emit_fp_load_double(*this);)
KPX_OP0(gen_op_load_double_FD_T1_T2,  x86_ea_eax_T2(*this); x86_emit_fp_load_double(*this);)
KPX_OP1(gen_op_load_double_FD_T1_im,  x86_ea_eax_im(*this, (uint32)param1); x86_emit_fp_load_double(*this);)
KPX_OP0(gen_op_load_single_FD_T1_0,   x86_ea_eax_0(*this); x86_call_u64_to_xmm(*this, (uintptr)&kpx_fp_load_single, XE_RAX, XE_FD);)
KPX_OP0(gen_op_load_single_FD_T1_T2,  x86_ea_eax_T2(*this); x86_call_u64_to_xmm(*this, (uintptr)&kpx_fp_load_single, XE_RAX, XE_FD);)
KPX_OP1(gen_op_load_single_FD_T1_im,  x86_ea_eax_im(*this, (uint32)param1); x86_call_u64_to_xmm(*this, (uintptr)&kpx_fp_load_single, XE_RAX, XE_FD);)
KPX_OP0(gen_op_store_double_F0_T1_0,  x86_ea_eax_0(*this); x86_emit_fp_store_double(*this);)
KPX_OP0(gen_op_store_double_F0_T1_T2, x86_ea_eax_T2(*this); x86_emit_fp_store_double(*this);)
KPX_OP1(gen_op_store_double_F0_T1_im, x86_ea_eax_im(*this, (uint32)param1); x86_emit_fp_store_double(*this);)
KPX_OP0(gen_op_store_single_F0_T1_0,  x86_ea_eax_0(*this); x86_call_u32_xmm64(*this, (uintptr)&kpx_fp_store_single, XE_RAX, XE_F0);)
KPX_OP0(gen_op_store_single_F0_T1_T2, x86_ea_eax_T2(*this); x86_call_u32_xmm64(*this, (uintptr)&kpx_fp_store_single, XE_RAX, XE_F0);)
KPX_OP1(gen_op_store_single_F0_T1_im, x86_ea_eax_im(*this, (uint32)param1); x86_call_u32_xmm64(*this, (uintptr)&kpx_fp_store_single, XE_RAX, XE_F0);)

// ---- AltiVec / SSE2 --------------------------------------------------------
#define KPX_X86_VR(N, VNAME, REG) KPX_OP0(gen_op_load_ad_##VNAME##_VR##N, x86_lea_p(*this, REG, XE_CPU, (int32)kpx_jit_vr_offset(cpu(), N));)
KPX_REP32(KPX_X86_VR, V0, XE_T0) KPX_REP32(KPX_X86_VR, V1, XE_T1) KPX_REP32(KPX_X86_VR, V2, XE_T2)
#undef KPX_X86_VR

#if defined(__x86_64__)
#define KPX_X86_VRD(N, unused) KPX_OP0(gen_op_load_ad_VD_VR##N, x86_lea_p(*this, XE_VD, XE_CPU, (int32)kpx_jit_vr_offset(cpu(), N));)
#else
#define KPX_X86_VRD(N, unused) KPX_OP0(gen_op_load_ad_VD_VR##N, x86_lea_p(*this, XE_RAX, XE_CPU, (int32)kpx_jit_vr_offset(cpu(), N)); x86_store_vd(*this, XE_RAX);)
#endif
KPX_REP32(KPX_X86_VRD, 0)
#undef KPX_X86_VRD

#define KPX_X86_VEC2(NAME, ...) KPX_OP0(NAME, x86_movdqu_xmm_m(*this, 0, XE_T0, 0); x86_movdqu_xmm_m(*this, 1, XE_T1, 0); __VA_ARGS__ x86_store_xmm_to_vd(*this, 0);)
KPX_X86_VEC2(gen_op_vaddfp_VD_V0_V1, x86_sse_rr(*this, 0x58, 0, 1);)
KPX_X86_VEC2(gen_op_vsubfp_VD_V0_V1, x86_sse_rr(*this, 0x5c, 0, 1);)
KPX_X86_VEC2(gen_op_vand_VD_V0_V1,   x86_sse2_rr(*this, 0xdb, 0, 1);)
KPX_X86_VEC2(gen_op_mmx_vand,        x86_sse2_rr(*this, 0xdb, 0, 1);)
KPX_X86_VEC2(gen_op_vandc_VD_V0_V1,  x86_sse2_rr(*this, 0xdf, 1, 0); x86_sse2_rr(*this, 0x6f, 0, 1);)
KPX_X86_VEC2(gen_op_mmx_vandc,       x86_sse2_rr(*this, 0xdf, 1, 0); x86_sse2_rr(*this, 0x6f, 0, 1);)
KPX_X86_VEC2(gen_op_vor_VD_V0_V1,    x86_sse2_rr(*this, 0xeb, 0, 1);)
KPX_X86_VEC2(gen_op_mmx_vor,         x86_sse2_rr(*this, 0xeb, 0, 1);)
KPX_X86_VEC2(gen_op_vxor_VD_V0_V1,   x86_sse2_rr(*this, 0xef, 0, 1);)
KPX_X86_VEC2(gen_op_mmx_vxor,        x86_sse2_rr(*this, 0xef, 0, 1);)
KPX_X86_VEC2(gen_op_vnor_VD_V0_V1,   x86_sse2_rr(*this, 0xeb, 0, 1); x86_sse2_rr(*this, 0x76, 1, 1); x86_sse2_rr(*this, 0xef, 0, 1);)
KPX_X86_VEC2(gen_op_mmx_vaddubm,     x86_sse2_rr(*this, 0xfc, 0, 1);)
KPX_X86_VEC2(gen_op_mmx_vadduhm,     x86_sse2_rr(*this, 0xfd, 0, 1);)
KPX_X86_VEC2(gen_op_mmx_vadduwm,     x86_sse2_rr(*this, 0xfe, 0, 1);)
KPX_X86_VEC2(gen_op_mmx_vsububm,     x86_sse2_rr(*this, 0xf8, 0, 1);)
KPX_X86_VEC2(gen_op_mmx_vsubuhm,     x86_sse2_rr(*this, 0xf9, 0, 1);)
KPX_X86_VEC2(gen_op_mmx_vsubuwm,     x86_sse2_rr(*this, 0xfa, 0, 1);)
KPX_X86_VEC2(gen_op_mmx_vmaxsh,      x86_sse2_rr(*this, 0xee, 0, 1);)
KPX_X86_VEC2(gen_op_mmx_vmaxub,      x86_sse2_rr(*this, 0xde, 0, 1);)
KPX_X86_VEC2(gen_op_mmx_vminsh,      x86_sse2_rr(*this, 0xea, 0, 1);)
KPX_X86_VEC2(gen_op_mmx_vminub,      x86_sse2_rr(*this, 0xda, 0, 1);)
KPX_X86_VEC2(gen_op_mmx_vcmpequb,    x86_sse2_rr(*this, 0x74, 0, 1);)
KPX_X86_VEC2(gen_op_mmx_vcmpequh,    x86_sse2_rr(*this, 0x75, 0, 1);)
KPX_X86_VEC2(gen_op_mmx_vcmpequw,    x86_sse2_rr(*this, 0x76, 0, 1);)
KPX_X86_VEC2(gen_op_mmx_vcmpgtsb,    x86_sse2_rr(*this, 0x64, 0, 1);)
KPX_X86_VEC2(gen_op_mmx_vcmpgtsh,    x86_sse2_rr(*this, 0x65, 0, 1);)
KPX_X86_VEC2(gen_op_mmx_vcmpgtsw,    x86_sse2_rr(*this, 0x66, 0, 1);)
#undef KPX_X86_VEC2

KPX_OP0(gen_op_vmaddfp_VD_V0_V1_V2,
	x86_movdqu_xmm_m(*this, 0, XE_T0, 0); x86_movdqu_xmm_m(*this, 1, XE_T2, 0);
	x86_sse_rr(*this, 0x59, 0, 1);
	x86_movdqu_xmm_m(*this, 2, XE_T1, 0);
	x86_sse_rr(*this, 0x58, 0, 2);
	x86_store_xmm_to_vd(*this, 0);)
KPX_OP0(gen_op_vnmsubfp_VD_V0_V1_V2,
	x86_movdqu_xmm_m(*this, 0, XE_T0, 0); x86_movdqu_xmm_m(*this, 1, XE_T2, 0);
	x86_sse_rr(*this, 0x59, 0, 1);
	x86_movdqu_xmm_m(*this, 2, XE_T1, 0);
	x86_sse_rr(*this, 0x5c, 2, 0);
	x86_store_xmm_to_vd(*this, 2);)
KPX_OP0(gen_op_record_cr6_VD, x86_emit_record_cr6_VD(*this, cpu());)
KPX_OP0(gen_op_mfvscr_VD,
	x86_load_vd(*this, XE_RAX);
	x86_mov_r32_m32(*this, XE_RCX, XE_CPU, (int32)kpx_jit_vscr_offset(cpu()));
	x86_mov_m32_r32(*this, XE_RAX, 12, XE_RCX);
	x86_mov_m32_imm(*this, XE_RAX, 0, 0); x86_mov_m32_imm(*this, XE_RAX, 4, 0); x86_mov_m32_imm(*this, XE_RAX, 8, 0);)
KPX_OP0(gen_op_mtvscr_V0,
	x86_load_vd(*this, XE_RAX);
	x86_mov_r32_m32(*this, XE_RCX, XE_RAX, 12);
	x86_mov_m32_r32(*this, XE_CPU, (int32)kpx_jit_vscr_offset(cpu()), XE_RCX);)
KPX_OP0(gen_op_load_vect_VD_T0,  x86_load_vd(*this, XE_RAX); x86_call_2pu(*this, (uintptr)&kpx_op_load_vect, XE_RAX, XE_T0);)
KPX_OP0(gen_op_store_vect_VD_T0, x86_load_vd(*this, XE_RAX); x86_call_2pu(*this, (uintptr)&kpx_op_store_vect, XE_RAX, XE_T0);)
KPX_OP0(gen_op_load_word_VD_T0,  x86_load_vd(*this, XE_RAX); x86_call_2pu(*this, (uintptr)&kpx_op_load_word_vect, XE_RAX, XE_T0);)
KPX_OP0(gen_op_store_word_VD_T0, x86_load_vd(*this, XE_RAX); x86_call_2pu(*this, (uintptr)&kpx_op_store_word_vect, XE_RAX, XE_T0);)
