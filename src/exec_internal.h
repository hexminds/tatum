/*
 * Copyright (c) 2026 Hexminds Technology Co., Ltd.
 * SPDX-License-Identifier: Apache-2.0
 */

#ifndef TATUM_EXEC_INTERNAL_H
#define TATUM_EXEC_INTERNAL_H

/* Internal declarations shared among src/exec*.c translation units (ADR-0324 M1).
 * Never include from public headers or outside the execution engine. */

#include "exec.h"

typedef struct {
    int bits;  /* 16 / 32 / 64 */
    int width; /* effective operand width: 1/2/4/8 */
    int rex;   /* REX byte, 0 = none */
    int rex_r, rex_x, rex_b, rex_w;
    int op66;
    int op67;         /* 67 address-size override prefix seen (ADR-0318 D1) */
    int addr_w;       /* effective address width: 2/4/8 (ADR-0318 D1) */
    int stack_w;      /* stack slot width: 2 in 16/66-bit, 8 in 64-bit mode, else width */
    int seg_override; /* 16-bit: 0..3 (CS/DS/ES/SS); 64-bit: 4=FS, 5=GS; -1 = none */
    int rep;          /* 0 none, 1 REP/REPE (F3), 2 REPNE (F2); last prefix wins */
    int lock;         /* F0 LOCK prefix seen (ADR-0290 D2) */
} StepMode;

typedef struct {
    int mod;
    int reg;
    int rm;
    int seg;    /* segmented mode default/override segment index */
    int addr_w; /* effective address width for this EA (ADR-0318 D2) */
    uint64_t addr;
} ModRM;

/* exec_core.c */
uint64_t exec_i_width_mask(int w);
uint64_t exec_i_reg_get(const ExecCpu *c, int r, int w);
void exec_i_reg_set(ExecCpu *c, int r, int w, uint64_t v);
uint64_t exec_i_op_get(const ExecCpu *c, int r, int w, int rex);
void exec_i_op_set(ExecCpu *c, int r, int w, int rex, uint64_t v);
int exec_i_mem_range_ok(const ExecCpu *c, uint64_t a, int w);
uint64_t exec_i_mem_get(ExecCpu *c, uint64_t a, int w);
void exec_i_mem_put(ExecCpu *c, uint64_t a, int w, uint64_t v);
uint64_t exec_i_seg_lin(const ExecCpu *c, int seg_idx, uint16_t off);
uint64_t exec_i_mem_get_seg(ExecCpu *c, int seg_idx, uint16_t off, int w);
void exec_i_mem_put_seg(ExecCpu *c, int seg_idx, uint16_t off, int w, uint64_t v);
uint64_t exec_i_stack_get(ExecCpu *c, const StepMode *md, uint64_t sp, int w);
void exec_i_stack_put(ExecCpu *c, const StepMode *md, uint64_t sp, int w, uint64_t v);
uint64_t exec_i_xcr0_mask(const CpuDef *prof);
ExecResult exec_i_int_deliver(ExecCpu *c, int vector, uint64_t *ip);
ExecResult exec_i_raise_fault(ExecCpu *c, int vector, uint64_t fault_ip, uint64_t *new_ip,
                              ExecResult fallback);
ExecResult exec_i_raise_ud(ExecCpu *c, uint64_t fault_ip, uint64_t *new_ip);
void exec_i_commit_step_writes(ExecCpu *cpu);

/* exec_alu.c */
static inline int bit(const ExecCpu *c, int b) { return (c->flags & (1ULL << b)) != 0; }
void exec_i_set_flag(ExecCpu *c, int bit, int on);
int exec_i_parity8(uint8_t v);
void exec_i_add_flags_carry(ExecCpu *c, uint64_t a, uint64_t b, int w, int carry);
void exec_i_add_flags(ExecCpu *c, uint64_t a, uint64_t b, uint64_t sum, int w);
void exec_i_sub_flags_carry(ExecCpu *c, uint64_t a, uint64_t b, int w, int borrow);
void exec_i_sub_flags(ExecCpu *c, uint64_t a, uint64_t b, uint64_t d, int w);
void exec_i_mul_u64(uint64_t a, uint64_t b, uint64_t *hi, uint64_t *lo);
void exec_i_mul_s64(uint64_t a, uint64_t b, uint64_t *hi, uint64_t *lo);
void exec_i_imul_prod(uint64_t a, uint64_t b, int w, uint64_t *lo, uint64_t *hi);
bool exec_i_div_u128_u64(uint64_t hi, uint64_t lo, uint64_t d, uint64_t *q, uint64_t *r);
bool exec_i_div_s128_s64(uint64_t hi, uint64_t lo, uint64_t d, uint64_t *q, uint64_t *r);
void exec_i_logic_flags(ExecCpu *c, uint64_t result, int w);
uint64_t exec_i_shift_flags(ExecCpu *c, int kind, uint64_t v, int count, int w);
uint64_t exec_i_rotate_flags(ExecCpu *c, int kind, uint64_t v, int count, int w);
uint64_t exec_i_shld_shrd_flags(ExecCpu *c, int kind, uint64_t dest, uint64_t src, int count,
                                int w);
int exec_i_jcc_taken(const ExecCpu *c, int cc);
uint64_t exec_i_bswap(uint64_t v, int width);
uint32_t exec_i_crc32c_byte(uint32_t crc, uint8_t b);
uint64_t exec_i_add_carry(uint64_t a, uint64_t b, int cin, int width, int *cout);

/* exec_decode.c */
extern const int exec_i_seg_slot[4];
int exec_i_image_ok(const ExecCpu *c, uint64_t ip, int n);
uint64_t exec_i_fetch_le(const ExecCpu *c, uint64_t *ip, int n, int bits);
uint8_t exec_i_fetch_peek8(const ExecCpu *c, uint64_t ip);
uint64_t exec_i_sign_extend(uint64_t v, int bytes);
int exec_i_decode_modrm(const ExecCpu *c, uint64_t *ip, uint8_t byte, const StepMode *md,
                        ModRM *out);
uint64_t exec_i_rm_get(ExecCpu *c, const ModRM *m, int w, int rex);
void exec_i_rm_put(ExecCpu *c, const ModRM *m, int w, int rex, uint64_t v);
int exec_i_lock_opcode_allowed(int op);
int exec_i_lock_0f_allowed(int cc);

/* exec_sys.c */
void exec_i_cpuid_eval(const CpuDef *p, uint32_t leaf, uint32_t subleaf, uint32_t *eax,
                       uint32_t *ebx, uint32_t *ecx, uint32_t *edx);

/* exec_string.c */
void exec_i_string(ExecCpu *c, const StepMode *md, uint8_t op);

/* exec.c */
ExecResult exec_i_step_core(ExecCpu *cpu);

/* exec_pm.c */
bool exec_i_pm_active(const ExecCpu *c);
void exec_i_pm_init_defaults(ExecCpu *c);
ExecResult exec_i_pm_load_seg(ExecCpu *c, int seg_slot_idx, uint16_t sel);
ExecResult exec_i_pm_load_ldtr(ExecCpu *c, uint16_t sel);
ExecResult exec_i_pm_load_tr(ExecCpu *c, uint16_t sel);
ExecResult exec_i_pm_translate(const ExecCpu *c, int seg_slot_idx, uint64_t offset, int width,
                               uint64_t *out_lin);
ExecResult exec_i_pm_get_cr(const ExecCpu *c, int idx, uint64_t *out);
ExecResult exec_i_pm_set_cr(ExecCpu *c, int idx, uint64_t val);
ExecResult exec_i_pm_exec_0f00(ExecCpu *c, const StepMode *md, const ModRM *rm);
ExecResult exec_i_pm_exec_0f01_mem(ExecCpu *c, const StepMode *md, const ModRM *rm);
int exec_i_pm_err_to_vec(ExecResult r);
ExecResult exec_i_pm_deliver_vec(ExecCpu *c, int vector, bool is_sw_int, bool has_err,
                                 uint32_t err_code, uint64_t ret_ip, uint64_t *out_ip);
ExecResult exec_i_pm_raise_exc(ExecCpu *c, int vector, bool has_err, uint32_t err_code,
                               uint64_t fault_ip, uint64_t *out_ip, ExecResult fallback);
ExecResult exec_i_pm_iret(ExecCpu *c, uint64_t *out_ip);
ExecResult exec_i_pm_far_jmp(ExecCpu *c, uint16_t sel, uint64_t off, uint64_t fault_ip,
                             uint64_t *out_ip);
ExecResult exec_i_pm_far_call(ExecCpu *c, uint16_t sel, uint64_t off, uint64_t ret_ip,
                              uint64_t fault_ip, uint64_t *out_ip);
ExecResult exec_i_pm_far_ret(ExecCpu *c, uint64_t imm, uint64_t fault_ip, uint64_t *out_ip);

/* exec_page.c */
bool exec_i_page_active(const ExecCpu *c);
ExecResult exec_i_page_walk(ExecCpu *c, uint64_t linear_addr, bool is_write, bool is_fetch,
                            uint64_t *out_pa);
void exec_i_page_invlpg(ExecCpu *c, uint64_t linear_addr);
void exec_i_page_flush_tlb(ExecCpu *c);

/* exec_lm.c */
bool exec_i_lm_active(const ExecCpu *c);
bool exec_i_is_canonical(uint64_t addr);
void exec_i_lm_update_lma(ExecCpu *c);
ExecResult exec_i_lm_rdmsr(const ExecCpu *c, uint32_t msr, uint64_t *out);
ExecResult exec_i_lm_wrmsr(ExecCpu *c, uint32_t msr, uint64_t val);
ExecResult exec_i_lm_swapgs(ExecCpu *c, int bits);
ExecResult exec_i_lm_syscall(ExecCpu *c, uint64_t next_rip, uint64_t *out_ip);
ExecResult exec_i_lm_sysret(ExecCpu *c, bool is_64, uint64_t *out_ip);
ExecResult exec_i_lm_sysenter(ExecCpu *c, uint64_t *out_ip);
ExecResult exec_i_lm_sysexit(ExecCpu *c, bool is_64, uint64_t *out_ip);
ExecResult exec_i_lm_deliver_vec(ExecCpu *c, int vector, bool is_sw_int, bool has_err,
                                 uint32_t err_code, uint64_t ret_ip, uint64_t *out_ip);
ExecResult exec_i_lm_iretq(ExecCpu *c, uint64_t *out_ip);
void exec_i_lm_pushfq(ExecCpu *c, const StepMode *md);
void exec_i_lm_popfq(ExecCpu *c, const StepMode *md);

#endif /* TATUM_EXEC_INTERNAL_H */
