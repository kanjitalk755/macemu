// jit-helpers.hpp - Arch-independent C helper declarations for JIT backends
// (C) 2026 Sierra Burkhart (PocketShaver arm64 JIT backend)
// SPDX-License-Identifier: GPL-2.0-or-later

#ifndef JIT_HELPERS_H
#define JIT_HELPERS_H

// Gen-time services provided by the C++ side of the engine
extern "C" void kpx_jit_unimplemented_op(const char *name);
extern "C" void *kpx_jit_jump_next(void *cpu, void *bi);
extern "C" uintptr kpx_vm_base(void);	// VMBaseDiff (0 under REAL_ADDRESSING)
extern "C" unsigned long kpx_jit_pc_offset(void *cpu);
extern "C" unsigned long kpx_jit_spcflags_offset(void *cpu);
extern "C" unsigned long kpx_jit_gpr_offset(void *cpu, int i);
extern "C" unsigned long kpx_jit_cr_offset(void *cpu);
extern "C" unsigned long kpx_jit_xer_offset(void *cpu);
extern "C" unsigned long kpx_jit_lr_offset(void *cpu);
extern "C" unsigned long kpx_jit_ctr_offset(void *cpu);
extern "C" unsigned long kpx_jit_vrsave_offset(void *cpu);
extern "C" unsigned long kpx_jit_vscr_offset(void *cpu);
extern "C" unsigned long kpx_jit_fpr_offset(void *cpu, int i);
extern "C" unsigned long kpx_jit_fpscr_offset(void *cpu);
extern "C" unsigned long kpx_jit_vr_offset(void *cpu, int i);
extern "C" unsigned long kpx_jit_bi_pc_offset(void);
extern "C" unsigned long kpx_jit_bi_entry_offset(void);

// Runtime helpers called by generated code (jit-helpers.cpp).
class powerpc_cpu;
extern "C" {
void   kpx_op_spcflags_init(void *cpu, uint32 v);
void   kpx_op_spcflags_set(void *cpu, uint32 v);
void   kpx_op_spcflags_clear(void *cpu, uint32 v);
uint32 kpx_op_addo(powerpc_cpu*,uint32,uint32);   uint32 kpx_op_addc(powerpc_cpu*,uint32,uint32);
uint32 kpx_op_addco(powerpc_cpu*,uint32,uint32);  uint32 kpx_op_adde(powerpc_cpu*,uint32,uint32);
uint32 kpx_op_addeo(powerpc_cpu*,uint32,uint32);  uint32 kpx_op_addc_im(powerpc_cpu*,uint32,uint32);
uint32 kpx_op_addme(powerpc_cpu*,uint32);         uint32 kpx_op_addmeo(powerpc_cpu*,uint32);
uint32 kpx_op_addze(powerpc_cpu*,uint32);         uint32 kpx_op_addzeo(powerpc_cpu*,uint32);
uint32 kpx_op_subfo(powerpc_cpu*,uint32,uint32);  uint32 kpx_op_subfc(powerpc_cpu*,uint32,uint32);
uint32 kpx_op_subfco(powerpc_cpu*,uint32,uint32); uint32 kpx_op_subfc_im(powerpc_cpu*,uint32,uint32);
uint32 kpx_op_subfe(powerpc_cpu*,uint32,uint32);  uint32 kpx_op_subfeo(powerpc_cpu*,uint32,uint32);
uint32 kpx_op_subfme(powerpc_cpu*,uint32);        uint32 kpx_op_subfmeo(powerpc_cpu*,uint32);
uint32 kpx_op_subfze(powerpc_cpu*,uint32);        uint32 kpx_op_subfzeo(powerpc_cpu*,uint32);
uint32 kpx_op_nego(powerpc_cpu*,uint32);          uint32 kpx_op_mullwo(powerpc_cpu*,uint32,uint32);
uint32 kpx_op_divw(powerpc_cpu*,uint32,uint32);   uint32 kpx_op_divwo(powerpc_cpu*,uint32,uint32);
uint32 kpx_op_divwu(powerpc_cpu*,uint32,uint32);  uint32 kpx_op_divwuo(powerpc_cpu*,uint32,uint32);
uint32 kpx_op_sraw(powerpc_cpu*,uint32,uint32);   uint32 kpx_op_srawi(powerpc_cpu*,uint32,uint32);
uint32 kpx_op_load_xer(powerpc_cpu*);             void   kpx_op_store_xer(powerpc_cpu*,uint32);
uint32 kpx_vm_read_1(uint32);                     void   kpx_vm_write_1(uint32,uint32);
uint32 kpx_vm_read_2(uint32);                     void   kpx_vm_write_2(uint32,uint32);
uint32 kpx_vm_read_4(uint32);                     void   kpx_vm_write_4(uint32,uint32);
uint64 kpx_vm_read_8(uint32);                     void   kpx_vm_write_8(uint32,uint64);
void   kpx_op_lmw(powerpc_cpu*,uint32,uint32);    void   kpx_op_stmw(powerpc_cpu*,uint32,uint32);
uint32 kpx_op_lwarx(powerpc_cpu*,uint32);         void   kpx_op_stwcx(powerpc_cpu*,uint32,uint32);
void   kpx_op_dcbz(uint32);
uint64 kpx_fp_load_single(uint32);                void   kpx_fp_store_single(uint32,uint64);
double kpx_fp_fadd(powerpc_cpu*,double,double);   double kpx_fp_fadds(powerpc_cpu*,double,double);
double kpx_fp_fsub(powerpc_cpu*,double,double);   double kpx_fp_fsubs(powerpc_cpu*,double,double);
double kpx_fp_fmul(powerpc_cpu*,double,double);   double kpx_fp_fmuls(powerpc_cpu*,double,double);
double kpx_fp_fdiv(powerpc_cpu*,double,double);   double kpx_fp_fdivs(powerpc_cpu*,double,double);
double kpx_fp_fmadd(powerpc_cpu*,double,double,double);   double kpx_fp_fmadds(powerpc_cpu*,double,double,double);
double kpx_fp_fmsub(powerpc_cpu*,double,double,double);   double kpx_fp_fmsubs(powerpc_cpu*,double,double,double);
double kpx_fp_fnmadd(powerpc_cpu*,double,double,double);  double kpx_fp_fnmadds(powerpc_cpu*,double,double,double);
double kpx_fp_fnmsub(powerpc_cpu*,double,double,double);  double kpx_fp_fnmsubs(powerpc_cpu*,double,double,double);
void   kpx_op_load_vect(void *vr, uint32 ea);
void   kpx_op_store_vect(void *vr, uint32 ea);
void   kpx_op_load_word_vect(void *vr, uint32 ea);
void   kpx_op_store_word_vect(void *vr, uint32 ea);
}

#endif /* JIT_HELPERS_H */
