/*
 * Copyright (c) 2026 Hexminds Technology Co., Ltd.
 * SPDX-License-Identifier: Apache-2.0
 */

/* Internal execution engine module: exec_lm.c (ADR-0324 M4 / TC-558).
 *
 * Clean-room C11 64-bit long-mode system state:
 *   - IA32_EFER lifecycle (LME/LMA/SCE/NXE) and core MSR table (RDMSR/WRMSR)
 *   - 48-bit canonical address checking
 *   - 64-bit IDT interrupt/trap gates (16-byte) with TSS64 IST1..7 / RSP0..2
 *   - SWAPGS, SYSCALL/SYSRET, SYSENTER/SYSEXIT, IRETQ
 *   - Full-width PUSHFQ/POPFQ with CPL/IOPL masking
 *
 * Semantics follow Intel SDM Vol. 3A Ch. 2, 4, 5, 6 and Vol. 2B. Zero global
 * mutable state, zero dynamic allocation (INV-05, INV-08). */

#include "exec_internal.h"

#define CR0_PE_BIT (1ULL << 0)
#define CR0_PG_BIT (1ULL << 31)
#define CR4_PAE_BIT (1ULL << 5)

#define EFER_SCE_BIT (1ULL << 0)
#define EFER_LME_BIT (1ULL << 8)
#define EFER_LMA_BIT (1ULL << 10)
#define EFER_NXE_BIT (1ULL << 11)
#define EFER_SUPPORTED_MASK (EFER_SCE_BIT | EFER_LME_BIT | EFER_LMA_BIT | EFER_NXE_BIT)
#define EFER_WRITABLE_MASK (EFER_SCE_BIT | EFER_LME_BIT | EFER_NXE_BIT)

#define MSR_APIC_BASE 0x0000001Bu
#define MSR_SYSENTER_CS 0x00000174u
#define MSR_SYSENTER_ESP 0x00000175u
#define MSR_SYSENTER_EIP 0x00000176u
#define MSR_PAT 0x00000277u
#define MSR_EFER 0xC0000080u
#define MSR_STAR 0xC0000081u
#define MSR_LSTAR 0xC0000082u
#define MSR_CSTAR 0xC0000083u
#define MSR_SFMASK 0xC0000084u
#define MSR_FS_BASE 0xC0000100u
#define MSR_GS_BASE 0xC0000101u
#define MSR_KERNEL_GS_BASE 0xC0000102u

#define RFLAGS_TF_BIT (1ULL << 8)
#define RFLAGS_IF_BIT (1ULL << 9)
#define RFLAGS_IOPL_MASK (3ULL << 12)
#define RFLAGS_NT_BIT (1ULL << 14)
#define RFLAGS_RF_BIT (1ULL << 16)
#define RFLAGS_VM_BIT (1ULL << 17)
#define RFLAGS_VIF_BIT (1ULL << 19)
#define RFLAGS_VIP_BIT (1ULL << 20)
#define RFLAGS_RESERVED_ONE (1ULL << 1)
#define RFLAGS_SYSRET_MASK 0x00000000003C7FD7ULL
#define RFLAGS_POP_MASK 0x0000000000257FD7ULL

bool exec_i_lm_active(const ExecCpu *c) { return c != NULL && (c->efer & EFER_LMA_BIT) != 0; }

bool exec_i_is_canonical(uint64_t addr) {
    uint64_t top = addr >> 47;
    return top == 0ULL || top == 0x1FFFFULL;
}

void exec_i_lm_update_lma(ExecCpu *c) {
    if (!c) {
        return;
    }
    if ((c->cr[0] & CR0_PG_BIT) != 0 && (c->cr[4] & CR4_PAE_BIT) != 0 &&
        (c->efer & EFER_LME_BIT) != 0) {
        c->efer |= EFER_LMA_BIT;
    } else {
        c->efer &= ~EFER_LMA_BIT;
    }
}

static bool lm_push64(ExecCpu *c, uint64_t *rsp, uint64_t val) {
    uint64_t nsp = *rsp - 8u;
    exec_i_mem_put(c, nsp, 8, val);
    if (c->step_err != EXEC_OK) {
        return false;
    }
    *rsp = nsp;
    return true;
}

static bool lm_pop64(ExecCpu *c, uint64_t *rsp, uint64_t *out) {
    uint64_t v = exec_i_mem_get(c, *rsp, 8);
    if (c->step_err != EXEC_OK) {
        return false;
    }
    *out = v;
    *rsp += 8u;
    return true;
}

static void lm_set_seg_flat64(ExecCpu *c, int slot, uint16_t sel, bool is_code, int dpl) {
    ExecSegCache *sc = &c->seg_cache[slot];
    sc->sel = sel;
    sc->base = 0;
    sc->limit = 0xFFFFFFFFu;
    sc->attr = is_code ? (uint16_t)(0xAF9Au | ((uint16_t)(dpl & 3) << 5))
                       : (uint16_t)(0xCF92u | ((uint16_t)(dpl & 3) << 5));
    sc->valid = true;
    if (slot == EXEC_SEG_CS) {
        c->seg[0] = sel;
    } else if (slot == EXEC_SEG_SS) {
        c->seg[3] = sel;
    }
}

ExecResult exec_i_lm_rdmsr(const ExecCpu *c, uint32_t msr, uint64_t *out) {
    if ((exec_i_pm_active(c) || exec_i_lm_active(c)) && c->cpl != 0) {
        return EXEC_ERR_GP;
    }
    switch (msr) {
    case MSR_EFER:
        *out = c->efer;
        return EXEC_OK;
    case MSR_STAR:
        *out = c->msr_star;
        return EXEC_OK;
    case MSR_LSTAR:
        *out = c->msr_lstar;
        return EXEC_OK;
    case MSR_CSTAR:
        *out = c->msr_cstar;
        return EXEC_OK;
    case MSR_SFMASK:
        *out = c->msr_sfmask;
        return EXEC_OK;
    case MSR_FS_BASE:
        *out = c->fs_base;
        return EXEC_OK;
    case MSR_GS_BASE:
        *out = c->gs_base;
        return EXEC_OK;
    case MSR_KERNEL_GS_BASE:
        *out = c->kernel_gs_base;
        return EXEC_OK;
    case MSR_SYSENTER_CS:
        *out = c->msr_sysenter_cs;
        return EXEC_OK;
    case MSR_SYSENTER_ESP:
        *out = c->msr_sysenter_esp;
        return EXEC_OK;
    case MSR_SYSENTER_EIP:
        *out = c->msr_sysenter_eip;
        return EXEC_OK;
    case MSR_PAT:
        *out = c->msr_pat;
        return EXEC_OK;
    case MSR_APIC_BASE:
        *out = c->msr_apic_base;
        return EXEC_OK;
    default:
        return (exec_i_pm_active(c) || exec_i_lm_active(c)) ? EXEC_ERR_GP : EXEC_ERR_UNSUPPORTED;
    }
}

ExecResult exec_i_lm_wrmsr(ExecCpu *c, uint32_t msr, uint64_t val) {
    if ((exec_i_pm_active(c) || exec_i_lm_active(c)) && c->cpl != 0) {
        return EXEC_ERR_GP;
    }
    switch (msr) {
    case MSR_EFER: {
        uint64_t old_lme = c->efer & EFER_LME_BIT;
        uint64_t new_lme = val & EFER_LME_BIT;
        if ((val & ~EFER_SUPPORTED_MASK) != 0) {
            return EXEC_ERR_GP;
        }
        if ((c->cr[0] & CR0_PG_BIT) != 0 && old_lme != new_lme) {
            return EXEC_ERR_GP;
        }
        c->efer = (c->efer & EFER_LMA_BIT) | (val & EFER_WRITABLE_MASK);
        exec_i_lm_update_lma(c);
        exec_i_page_flush_tlb(c);
        return EXEC_OK;
    }
    case MSR_STAR:
        c->msr_star = val;
        return EXEC_OK;
    case MSR_LSTAR:
        if (!exec_i_is_canonical(val)) {
            return EXEC_ERR_GP;
        }
        c->msr_lstar = val;
        return EXEC_OK;
    case MSR_CSTAR:
        if (!exec_i_is_canonical(val)) {
            return EXEC_ERR_GP;
        }
        c->msr_cstar = val;
        return EXEC_OK;
    case MSR_SFMASK:
        c->msr_sfmask = val & 0xFFFFFFFFULL;
        return EXEC_OK;
    case MSR_FS_BASE:
        if (!exec_i_is_canonical(val)) {
            return EXEC_ERR_GP;
        }
        c->fs_base = val;
        return EXEC_OK;
    case MSR_GS_BASE:
        if (!exec_i_is_canonical(val)) {
            return EXEC_ERR_GP;
        }
        c->gs_base = val;
        return EXEC_OK;
    case MSR_KERNEL_GS_BASE:
        if (!exec_i_is_canonical(val)) {
            return EXEC_ERR_GP;
        }
        c->kernel_gs_base = val;
        return EXEC_OK;
    case MSR_SYSENTER_CS:
        c->msr_sysenter_cs = val & 0xFFFFULL;
        return EXEC_OK;
    case MSR_SYSENTER_ESP:
        if (!exec_i_is_canonical(val)) {
            return EXEC_ERR_GP;
        }
        c->msr_sysenter_esp = val;
        return EXEC_OK;
    case MSR_SYSENTER_EIP:
        if (!exec_i_is_canonical(val)) {
            return EXEC_ERR_GP;
        }
        c->msr_sysenter_eip = val;
        return EXEC_OK;
    case MSR_PAT:
        c->msr_pat = val;
        return EXEC_OK;
    case MSR_APIC_BASE:
        c->msr_apic_base = val;
        return EXEC_OK;
    default:
        return (exec_i_pm_active(c) || exec_i_lm_active(c)) ? EXEC_ERR_GP : EXEC_ERR_UNSUPPORTED;
    }
}

ExecResult exec_i_lm_swapgs(ExecCpu *c, int bits) {
    uint64_t tmp;
    if (!exec_i_pm_active(c) && !exec_i_lm_active(c)) {
        return EXEC_ERR_UNSUPPORTED;
    }
    if (bits != 64) {
        return EXEC_ERR_UD;
    }
    if (c->cpl != 0) {
        return EXEC_ERR_GP;
    }
    tmp = c->gs_base;
    c->gs_base = c->kernel_gs_base;
    c->kernel_gs_base = tmp;
    return EXEC_OK;
}

ExecResult exec_i_lm_syscall(ExecCpu *c, uint64_t next_rip, uint64_t *out_ip) {
    uint16_t kcs;
    if (!exec_i_lm_active(c)) {
        return EXEC_ERR_UNSUPPORTED;
    }
    if ((c->efer & EFER_SCE_BIT) == 0) {
        return EXEC_ERR_UD;
    }
    if (!exec_i_is_canonical(c->msr_lstar)) {
        return EXEC_ERR_GP;
    }
    kcs = (uint16_t)((c->msr_star >> 32) & 0xFFFCu);
    c->gpr[EXEC_CX] = next_rip;
    c->gpr[EXEC_R11] = c->flags;
    c->flags = (c->flags & ~c->msr_sfmask) | RFLAGS_RESERVED_ONE;
    c->cpl = 0;
    lm_set_seg_flat64(c, EXEC_SEG_CS, kcs, true, 0);
    lm_set_seg_flat64(c, EXEC_SEG_SS, (uint16_t)(kcs + 8u), false, 0);
    *out_ip = c->msr_lstar;
    return EXEC_OK;
}

ExecResult exec_i_lm_sysret(ExecCpu *c, bool is_64, uint64_t *out_ip) {
    uint16_t star_hi;
    uint16_t ucs;
    uint16_t uss;
    uint64_t target;
    if (!exec_i_lm_active(c) || (c->efer & EFER_SCE_BIT) == 0) {
        return EXEC_ERR_UD;
    }
    if (c->cpl != 0) {
        return EXEC_ERR_GP;
    }
    target = is_64 ? c->gpr[EXEC_CX] : (c->gpr[EXEC_CX] & 0xFFFFFFFFULL);
    if (!exec_i_is_canonical(target)) {
        return EXEC_ERR_GP;
    }
    star_hi = (uint16_t)((c->msr_star >> 48) & 0xFFFFu);
    ucs = (uint16_t)((is_64 ? (star_hi + 16u) : star_hi) | 3u);
    uss = (uint16_t)((star_hi + 8u) | 3u);
    c->flags = (c->gpr[EXEC_R11] & RFLAGS_SYSRET_MASK) | RFLAGS_RESERVED_ONE;
    c->cpl = 3;
    lm_set_seg_flat64(c, EXEC_SEG_CS, ucs, true, 3);
    lm_set_seg_flat64(c, EXEC_SEG_SS, uss, false, 3);
    *out_ip = target;
    return EXEC_OK;
}

ExecResult exec_i_lm_sysenter(ExecCpu *c, uint64_t *out_ip) {
    uint16_t kcs;
    if (!exec_i_pm_active(c) && !exec_i_lm_active(c)) {
        return EXEC_ERR_UNSUPPORTED;
    }
    kcs = (uint16_t)(c->msr_sysenter_cs & 0xFFFCu);
    if (kcs == 0) {
        return EXEC_ERR_GP;
    }
    c->flags &= ~(RFLAGS_VM_BIT | RFLAGS_IF_BIT | RFLAGS_RF_BIT);
    c->cpl = 0;
    lm_set_seg_flat64(c, EXEC_SEG_CS, kcs, true, 0);
    lm_set_seg_flat64(c, EXEC_SEG_SS, (uint16_t)(kcs + 8u), false, 0);
    if (exec_i_lm_active(c)) {
        c->gpr[EXEC_SP] = c->msr_sysenter_esp;
        *out_ip = c->msr_sysenter_eip;
    } else {
        c->gpr[EXEC_SP] = c->msr_sysenter_esp & 0xFFFFFFFFULL;
        *out_ip = c->msr_sysenter_eip & 0xFFFFFFFFULL;
    }
    return EXEC_OK;
}

ExecResult exec_i_lm_sysexit(ExecCpu *c, bool is_64, uint64_t *out_ip) {
    uint16_t base_cs;
    uint16_t ucs;
    uint16_t uss;
    uint64_t target_ip;
    uint64_t target_sp;
    if (!exec_i_pm_active(c) && !exec_i_lm_active(c)) {
        return EXEC_ERR_UNSUPPORTED;
    }
    base_cs = (uint16_t)(c->msr_sysenter_cs & 0xFFFCu);
    if (c->cpl != 0 || base_cs == 0) {
        return EXEC_ERR_GP;
    }
    if (is_64) {
        target_ip = c->gpr[EXEC_DX];
        target_sp = c->gpr[EXEC_CX];
        if (!exec_i_is_canonical(target_ip) || !exec_i_is_canonical(target_sp)) {
            return EXEC_ERR_GP;
        }
        ucs = (uint16_t)((base_cs + 32u) | 3u);
        uss = (uint16_t)((base_cs + 40u) | 3u);
    } else {
        target_ip = c->gpr[EXEC_DX] & 0xFFFFFFFFULL;
        target_sp = c->gpr[EXEC_CX] & 0xFFFFFFFFULL;
        ucs = (uint16_t)((base_cs + 16u) | 3u);
        uss = (uint16_t)((base_cs + 24u) | 3u);
    }
    c->cpl = 3;
    lm_set_seg_flat64(c, EXEC_SEG_CS, ucs, true, 3);
    lm_set_seg_flat64(c, EXEC_SEG_SS, uss, false, 3);
    c->gpr[EXEC_SP] = target_sp;
    *out_ip = target_ip;
    return EXEC_OK;
}

ExecResult exec_i_lm_deliver_vec(ExecCpu *c, int vector, bool is_sw_int, bool has_err,
                                 uint32_t err_code, uint64_t ret_ip, uint64_t *out_ip) {
    uint64_t gate_addr;
    uint64_t lo;
    uint64_t hi;
    uint64_t target_rip;
    uint16_t target_cs;
    uint8_t ist;
    uint8_t type_attr;
    uint8_t gate_type;
    uint8_t gate_dpl;
    uint8_t old_cpl = c->cpl;
    uint16_t old_cs = c->seg[0];
    uint16_t old_ss = c->seg[3];
    uint64_t old_rsp = c->gpr[EXEC_SP];
    uint64_t old_rflags = c->flags;
    uint64_t new_rsp = old_rsp;
    uint8_t target_cpl = 0;

    if (vector < 0 || vector > 255) {
        return EXEC_ERR_GP;
    }
    if ((uint64_t)vector * 16u + 15u > (uint64_t)c->idtr.limit) {
        return EXEC_ERR_GP;
    }
    gate_addr = c->idtr.base + (uint64_t)vector * 16u;
    lo = exec_i_mem_get(c, gate_addr, 8);
    hi = exec_i_mem_get(c, gate_addr + 8u, 8);
    if (c->step_err != EXEC_OK) {
        return c->step_err;
    }
    type_attr = (uint8_t)((lo >> 40) & 0xFFu);
    if ((type_attr & 0x80u) == 0) {
        return EXEC_ERR_NP;
    }
    gate_type = (uint8_t)(type_attr & 0x0Fu);
    if (gate_type != 0x0Eu && gate_type != 0x0Fu) {
        return EXEC_ERR_GP;
    }
    gate_dpl = (uint8_t)((type_attr >> 5) & 3u);
    if (is_sw_int && old_cpl > gate_dpl) {
        return EXEC_ERR_GP;
    }
    target_cs = (uint16_t)((lo >> 16) & 0xFFFFu);
    ist = (uint8_t)((lo >> 32) & 0x07u);
    target_rip = (lo & 0xFFFFULL) | (((lo >> 48) & 0xFFFFULL) << 16) | (hi << 32);
    if (!exec_i_is_canonical(target_rip)) {
        return EXEC_ERR_GP;
    }

    target_cpl = (uint8_t)(target_cs & 3u);
    if (ist != 0) {
        uint64_t ist_off = 0x24u + (uint64_t)(ist - 1u) * 8u;
        if (!c->tr.valid || ist_off + 7u > (uint64_t)c->tr.limit) {
            return EXEC_ERR_TS;
        }
        new_rsp = exec_i_mem_get(c, c->tr.base + ist_off, 8);
        if (c->step_err != EXEC_OK) {
            return c->step_err;
        }
    } else if (target_cpl < old_cpl) {
        uint64_t rsp_off = 0x04u + (uint64_t)target_cpl * 8u;
        if (!c->tr.valid || rsp_off + 7u > (uint64_t)c->tr.limit) {
            return EXEC_ERR_TS;
        }
        new_rsp = exec_i_mem_get(c, c->tr.base + rsp_off, 8);
        if (c->step_err != EXEC_OK) {
            return c->step_err;
        }
    }
    new_rsp &= ~0x0FULL; /* SDM Vol. 3A §6.14.2: align RSP to 16 bytes */

    if (!lm_push64(c, &new_rsp, old_ss) || !lm_push64(c, &new_rsp, old_rsp) ||
        !lm_push64(c, &new_rsp, old_rflags) || !lm_push64(c, &new_rsp, old_cs) ||
        !lm_push64(c, &new_rsp, ret_ip)) {
        return c->step_err;
    }
    if (has_err) {
        c->last_error_code = err_code;
        if (!lm_push64(c, &new_rsp, (uint64_t)err_code)) {
            return c->step_err;
        }
    }

    c->gpr[EXEC_SP] = new_rsp;
    c->cpl = target_cpl;
    lm_set_seg_flat64(c, EXEC_SEG_CS, target_cs, true, target_cpl);
    if (target_cpl != old_cpl || ist != 0) {
        lm_set_seg_flat64(c, EXEC_SEG_SS, 0, false, target_cpl);
    }
    c->flags &= ~(RFLAGS_TF_BIT | RFLAGS_NT_BIT | RFLAGS_RF_BIT);
    if (gate_type == 0x0Eu) {
        c->flags &= ~RFLAGS_IF_BIT;
    }
    *out_ip = target_rip;
    return EXEC_OK;
}

ExecResult exec_i_lm_iretq(ExecCpu *c, uint64_t *out_ip) {
    uint64_t rsp = c->gpr[EXEC_SP];
    uint64_t new_rip = 0;
    uint64_t new_cs = 0;
    uint64_t new_rflags = 0;
    uint64_t new_rsp = 0;
    uint64_t new_ss = 0;
    uint8_t old_cpl = c->cpl;
    uint8_t target_cpl;
    uint64_t old_flags = c->flags;

    if (!lm_pop64(c, &rsp, &new_rip) || !lm_pop64(c, &rsp, &new_cs) ||
        !lm_pop64(c, &rsp, &new_rflags) || !lm_pop64(c, &rsp, &new_rsp) ||
        !lm_pop64(c, &rsp, &new_ss)) {
        return c->step_err;
    }
    if (!exec_i_is_canonical(new_rip)) {
        return EXEC_ERR_GP;
    }
    target_cpl = (uint8_t)(new_cs & 3u);
    if (target_cpl < old_cpl) {
        return EXEC_ERR_GP;
    }

    if (old_cpl == 0) {
        c->flags = (new_rflags & RFLAGS_POP_MASK) | RFLAGS_RESERVED_ONE;
    } else {
        uint64_t iopl = (old_flags & RFLAGS_IOPL_MASK) >> 12;
        uint64_t keep = RFLAGS_IOPL_MASK | RFLAGS_VIP_BIT | RFLAGS_VIF_BIT;
        if ((uint64_t)old_cpl > iopl) {
            keep |= RFLAGS_IF_BIT;
        }
        c->flags =
            ((new_rflags & RFLAGS_POP_MASK & ~keep) | (old_flags & keep)) | RFLAGS_RESERVED_ONE;
    }

    c->cpl = target_cpl;
    lm_set_seg_flat64(c, EXEC_SEG_CS, (uint16_t)new_cs, true, target_cpl);
    lm_set_seg_flat64(c, EXEC_SEG_SS, (uint16_t)new_ss, false, target_cpl);
    c->gpr[EXEC_SP] = new_rsp;
    *out_ip = new_rip;
    return EXEC_OK;
}

void exec_i_lm_pushfq(ExecCpu *c, const StepMode *md) {
    int sp_w = md->bits == 16 ? 2 : (md->bits == 32 ? 4 : 8);
    uint64_t step = (uint64_t)md->stack_w;
    uint64_t sp = exec_i_reg_get(c, EXEC_SP, sp_w) - step;
    uint64_t val = c->flags;
    if (md->bits != 16) {
        /* SDM Vol. 2B PUSHF/PUSHFD/PUSHFQ: RF (16) and VM (17) are cleared on push. */
        val &= ~(RFLAGS_RF_BIT | RFLAGS_VM_BIT);
    }
    exec_i_stack_put(c, md, sp, md->stack_w, val);
    exec_i_reg_set(c, EXEC_SP, sp_w, sp);
}

void exec_i_lm_popfq(ExecCpu *c, const StepMode *md) {
    int sp_w = md->bits == 16 ? 2 : (md->bits == 32 ? 4 : 8);
    uint64_t step = (uint64_t)md->stack_w;
    uint64_t sp = exec_i_reg_get(c, EXEC_SP, sp_w);
    uint64_t raw = exec_i_stack_get(c, md, sp, md->stack_w);
    if (md->bits == 16 || (!exec_i_pm_active(c) && !exec_i_lm_active(c))) {
        c->flags = (uint16_t)raw;
    } else {
        uint64_t old_flags = c->flags;
        uint64_t iopl = (old_flags & RFLAGS_IOPL_MASK) >> 12;
        uint64_t keep = RFLAGS_VIP_BIT | RFLAGS_VIF_BIT | RFLAGS_VM_BIT | RFLAGS_RF_BIT;
        if (c->cpl != 0) {
            keep |= RFLAGS_IOPL_MASK;
        }
        if ((uint64_t)c->cpl > iopl) {
            keep |= RFLAGS_IF_BIT;
        }
        c->flags = ((raw & RFLAGS_POP_MASK & ~keep) | (old_flags & keep)) | RFLAGS_RESERVED_ONE;
    }
    exec_i_reg_set(c, EXEC_SP, sp_w, sp + step);
}
