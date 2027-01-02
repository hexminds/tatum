/*
 * Copyright (c) 2026 Hexminds Technology Co., Ltd.
 * SPDX-License-Identifier: Apache-2.0
 */

/* Internal execution engine module: exec_core.c (ADR-0324 M1 / TC-554). */

#include "exec_internal.h"

#include <ctype.h>
#include <stdio.h>
#include <string.h>

/* ================================================================
 * State and registers
 * ================================================================ */

bool exec_init_mem(ExecCpu *cpu, int bits, uint64_t org, uint8_t *mem, size_t mem_size) {
    if (!cpu) {
        return false;
    }
    memset(cpu, 0, sizeof *cpu);
    if (!mem || (bits != 16 && bits != 32 && bits != 64) || mem_size < EXEC_MEM_SIZE) {
        return false;
    }
    cpu->bits = bits;
    cpu->ip = bits == 16 ? (uint64_t)(uint16_t)org : org;
    cpu->gpr[EXEC_SP] = bits == 64 ? 0xFFFFFFFFFFFFFFF8ULL : bits == 32 ? 0xFFFFFFFCULL : 0xFFFE;
    cpu->mem = mem;
    cpu->mem_size = mem_size;
    cpu->image_start = org;
    cpu->image_len = 0;
    exec_i_pm_init_defaults(cpu);
    return true;
}

void exec_init(ExecCpu *cpu, int bits, uint16_t org, uint8_t *mem) {
    (void)exec_init_mem(cpu, bits, org, mem, EXEC_MEM_SIZE);
    if (cpu) {
        cpu->wrap_64k = true; /* legacy 64 KiB wrap semantics for tatum-dbg */
    }
}

void exec_load_image(ExecCpu *cpu, const uint8_t *bytes, size_t len) {
    if (!cpu || !cpu->mem) {
        return;
    }
    if (cpu->wrap_64k) {
        if (len > EXEC_MEM_SIZE) {
            len = EXEC_MEM_SIZE;
        }
        if (bytes) {
            for (size_t i = 0; i < len; i++) {
                cpu->mem[(cpu->image_start + i) & 0xFFFF] = bytes[i];
            }
        } else {
            len = 0;
        }
        cpu->image_len = (uint64_t)len;
        return;
    }
    size_t cap = cpu->image_start >= (uint64_t)cpu->mem_size
                     ? 0
                     : (size_t)((uint64_t)cpu->mem_size - cpu->image_start);
    if (len > cap) {
        len = cap;
    }
    if (len > 0 && bytes) {
        memcpy(cpu->mem + cpu->image_start, bytes, len);
    } else {
        len = 0;
    }
    cpu->image_len = (uint64_t)len;
}

void exec_set_mem_write_cb(ExecCpu *cpu, ExecMemWriteFn fn, void *user) {
    if (!cpu) {
        return;
    }
    cpu->on_mem_write = fn;
    cpu->on_mem_write_user = user;
}

void exec_set_port_cb(ExecCpu *cpu, ExecPortInFn in_fn, ExecPortOutFn out_fn, void *user) {
    if (!cpu) {
        return;
    }
    cpu->on_port_in = in_fn;
    cpu->on_port_out = out_fn;
    cpu->on_port_user = user;
}

void exec_set_mmio_cb(ExecCpu *cpu, ExecMmioReadFn read_fn, ExecMmioWriteFn write_fn, void *user) {
    if (!cpu) {
        return;
    }
    cpu->on_mmio_read = read_fn;
    cpu->on_mmio_write = write_fn;
    cpu->on_mmio_user = user;
}

void exec_set_trap_cb(ExecCpu *cpu, ExecTrapFn fn, void *user) {
    if (!cpu) {
        return;
    }
    cpu->on_trap = fn;
    cpu->on_trap_user = user;
}

uint64_t exec_i_width_mask(int w) {
    return w == 8 ? 0xFFFFFFFFFFFFFFFFULL : w == 4 ? 0xFFFFFFFFULL : w == 2 ? 0xFFFFULL : 0xFFULL;
}

uint64_t exec_i_reg_get(const ExecCpu *c, int r, int w) {
    uint64_t v = c->gpr[r & 15];
    return w >= 8 ? v : v & exec_i_width_mask(w);
}

void exec_i_reg_set(ExecCpu *c, int r, int w, uint64_t v) {
    if (c->bits == 64 && w == 4) {
        /* Intel SDM Vol. 1 §3.4.1.1: 32-bit GPR writes in 64-bit mode
         * zero-extend into the 64-bit register (ADR-0300). */
        c->gpr[r & 15] = v & 0xFFFFFFFFULL;
        return;
    }
    uint64_t m = exec_i_width_mask(w);
    c->gpr[r & 15] = (c->gpr[r & 15] & ~m) | (v & m);
}

/* 8-bit register: without REX, 4..7 are AH/CH/DH/BH; with REX they are low bytes. */
static uint64_t reg8_get(const ExecCpu *c, int r, int rex) {
    r &= 15;
    if (r >= 4 && !rex) {
        return (c->gpr[r - 4] >> 8) & 0xFFu;
    }
    return c->gpr[r] & 0xFFu;
}

static void reg8_set(ExecCpu *c, int r, int rex, uint64_t v) {
    r &= 15;
    if (r >= 4 && !rex) {
        c->gpr[r - 4] = (c->gpr[r - 4] & ~0xFF00ULL) | ((v & 0xFFULL) << 8);
    } else {
        c->gpr[r] = (c->gpr[r] & ~0xFFULL) | (v & 0xFFULL);
    }
}

/* Operand access: width 1 selects the 8-bit register bank, other widths the
 * masked GPR. `rex` is 0 in 16-bit and 32-bit modes. */
uint64_t exec_i_op_get(const ExecCpu *c, int r, int w, int rex) {
    return w == 1 ? reg8_get(c, r, rex) : exec_i_reg_get(c, r, w);
}

void exec_i_op_set(ExecCpu *c, int r, int w, int rex, uint64_t v) {
    if (w == 1) {
        reg8_set(c, r, rex, v);
    } else {
        exec_i_reg_set(c, r, w, v);
    }
}

int exec_i_mem_range_ok(const ExecCpu *c, uint64_t a, int w) {
    if (w <= 0 || a >= (uint64_t)c->mem_size) {
        return 0;
    }
    return (uint64_t)w <= (uint64_t)c->mem_size - a;
}

uint64_t exec_i_mem_get(ExecCpu *c, uint64_t a, int w) {
    uint64_t v = 0;
    if (c->on_mmio_read != NULL) {
        uint32_t mmio_v = 0;
        if (c->on_mmio_read(c->on_mmio_user, a, w, &mmio_v)) {
            c->step_data_bytes += (uint64_t)w;
            return (uint64_t)mmio_v & exec_i_width_mask(w);
        }
    }
    if (exec_i_page_active(c)) {
        for (int i = 0; i < w; i++) {
            uint64_t pa = 0;
            ExecResult pr = exec_i_page_walk(c, a + (uint64_t)i, false, false, &pa);
            if (pr != EXEC_OK) {
                if (c->step_err == EXEC_OK) {
                    c->step_err = pr;
                }
                return 0;
            }
            if (!exec_i_mem_range_ok(c, pa, 1)) {
                if (c->step_err == EXEC_OK) {
                    c->step_err = EXEC_ERR_MEM_RANGE;
                }
                return 0;
            }
            v |= (uint64_t)c->mem[pa] << (8 * i);
        }
        c->step_data_bytes += (uint64_t)w;
        return v;
    }
    if (c->wrap_64k) {
        for (int i = 0; i < w; i++) {
            v |= (uint64_t)c->mem[(a + (uint64_t)i) & 0xFFFF] << (8 * i);
        }
        c->step_data_bytes += (uint64_t)w;
        return v;
    }
    if (!exec_i_mem_range_ok(c, a, w)) {
        if (c->step_err == EXEC_OK) {
            c->step_err = EXEC_ERR_MEM_RANGE;
        }
        return 0;
    }
    for (int i = 0; i < w; i++) {
        v |= (uint64_t)c->mem[a + (uint64_t)i] << (8 * i);
    }
    c->step_data_bytes += (uint64_t)w;
    return v;
}

void exec_i_mem_put(ExecCpu *c, uint64_t a, int w, uint64_t v) {
    if (c->on_mmio_write != NULL) {
        if (c->on_mmio_write(c->on_mmio_user, a, w, (uint32_t)(v & 0xFFFFFFFFULL))) {
            c->step_data_bytes += (uint64_t)w;
            return;
        }
    }
    if (exec_i_page_active(c)) {
        for (int i = 0; i < w; i++) {
            uint64_t pa = 0;
            ExecResult pr = exec_i_page_walk(c, a + (uint64_t)i, true, false, &pa);
            if (pr != EXEC_OK) {
                if (c->step_err == EXEC_OK) {
                    c->step_err = pr;
                }
                return;
            }
            if (!exec_i_mem_range_ok(c, pa, 1)) {
                if (c->step_err == EXEC_OK) {
                    c->step_err = EXEC_ERR_MEM_RANGE;
                }
                return;
            }
            if (c->n_step_writes + 1u > EXEC_STEP_WRITE_CAP) {
                if (c->step_err == EXEC_OK) {
                    c->step_err = EXEC_ERR_UNSUPPORTED;
                }
                return;
            }
            uint8_t old_b = c->mem[pa];
            uint8_t new_b = (uint8_t)(v >> (8 * i));
            c->step_writes[c->n_step_writes].addr = pa;
            c->step_writes[c->n_step_writes].old_byte = old_b;
            c->step_writes[c->n_step_writes].new_byte = new_b;
            c->n_step_writes++;
            c->mem[pa] = new_b;
        }
        c->step_data_bytes += (uint64_t)w;
        return;
    }
    if (!exec_i_mem_range_ok(c, a, w) && !c->wrap_64k) {
        if (c->step_err == EXEC_OK) {
            c->step_err = EXEC_ERR_MEM_RANGE;
        }
        return;
    }
    if (c->n_step_writes + (size_t)w > EXEC_STEP_WRITE_CAP) {
        if (c->step_err == EXEC_OK) {
            c->step_err = EXEC_ERR_UNSUPPORTED; /* log capacity guard */
        }
        return;
    }
    for (int i = 0; i < w; i++) {
        uint64_t addr = c->wrap_64k ? ((a + (uint64_t)i) & 0xFFFF) : (a + (uint64_t)i);
        uint8_t old_b = c->mem[addr];
        uint8_t new_b = (uint8_t)(v >> (8 * i));
        c->step_writes[c->n_step_writes].addr = addr;
        c->step_writes[c->n_step_writes].old_byte = old_b;
        c->step_writes[c->n_step_writes].new_byte = new_b;
        c->n_step_writes++;
        c->mem[addr] = new_b;
    }
    c->step_data_bytes += (uint64_t)w;
}

/* Segmented 16-bit linear translation (ADR-0284 D5): segment base << 4 plus
 * 16-bit offset; A20 off forces bit 20 to zero. */
uint64_t exec_i_seg_lin(const ExecCpu *c, int seg_idx, uint16_t off) {
    /* FS/GS use seg_cache[4/5].sel (ADR-0325 D4); CS/DS/ES/SS are unchanged. */
    uint32_t base = seg_idx >= 4 ? (uint32_t)c->seg_cache[seg_idx].sel : (uint32_t)c->seg[seg_idx];
    uint32_t a = (base << 4) + (uint32_t)off;
    if (!c->a20_enabled) {
        a &= 0xFFFFFu;
    }
    return (uint64_t)a;
}

uint64_t exec_i_mem_get_seg(ExecCpu *c, int seg_idx, uint16_t off, int w) {
    if (!(c->segmented && c->bits == 16)) {
        return exec_i_mem_get(c, (uint64_t)off, w);
    }
    uint64_t v = 0;
    for (int i = 0; i < w; i++) {
        uint64_t a = exec_i_seg_lin(c, seg_idx, (uint16_t)(off + (uint16_t)i));
        if (!exec_i_mem_range_ok(c, a, 1)) {
            if (c->step_err == EXEC_OK) {
                c->step_err = EXEC_ERR_MEM_RANGE;
            }
            return 0;
        }
        v |= (uint64_t)c->mem[a] << (8 * i);
        c->step_data_bytes += 1;
    }
    return v;
}

void exec_i_mem_put_seg(ExecCpu *c, int seg_idx, uint16_t off, int w, uint64_t v) {
    if (!(c->segmented && c->bits == 16)) {
        exec_i_mem_put(c, (uint64_t)off, w, v);
        return;
    }
    for (int i = 0; i < w; i++) {
        uint64_t a = exec_i_seg_lin(c, seg_idx, (uint16_t)(off + (uint16_t)i));
        if (!exec_i_mem_range_ok(c, a, 1)) {
            if (c->step_err == EXEC_OK) {
                c->step_err = EXEC_ERR_MEM_RANGE;
            }
            return;
        }
    }
    if (c->n_step_writes + (size_t)w > EXEC_STEP_WRITE_CAP) {
        if (c->step_err == EXEC_OK) {
            c->step_err = EXEC_ERR_UNSUPPORTED;
        }
        return;
    }
    for (int i = 0; i < w; i++) {
        uint64_t a = exec_i_seg_lin(c, seg_idx, (uint16_t)(off + (uint16_t)i));
        uint8_t old_b = c->mem[a];
        uint8_t new_b = (uint8_t)(v >> (8 * i));
        c->step_writes[c->n_step_writes].addr = a;
        c->step_writes[c->n_step_writes].old_byte = old_b;
        c->step_writes[c->n_step_writes].new_byte = new_b;
        c->n_step_writes++;
        c->mem[a] = new_b;
    }
    c->step_data_bytes += (uint64_t)w;
}

uint64_t exec_i_stack_get(ExecCpu *c, const StepMode *md, uint64_t sp, int w) {
    if (c->segmented && md->bits == 16) {
        int seg_idx = md->seg_override >= 0 ? md->seg_override : 3; /* SS */
        return exec_i_mem_get_seg(c, seg_idx, (uint16_t)sp, w);
    }
    return exec_i_mem_get(c, sp, w);
}

void exec_i_stack_put(ExecCpu *c, const StepMode *md, uint64_t sp, int w, uint64_t v) {
    if (c->segmented && md->bits == 16) {
        int seg_idx = md->seg_override >= 0 ? md->seg_override : 3; /* SS */
        exec_i_mem_put_seg(c, seg_idx, (uint16_t)sp, w, v);
        return;
    }
    exec_i_mem_put(c, sp, w, v);
}

/* Profile-derived XCR0 mask for XGETBV/XSETBV (ADR-0291 D3):
 * bit 0 x87, bit 1 SSE, bit 2 AVX, bits 5/6/7 AVX-512; NULL profile -> 0xE7. */
uint64_t exec_i_xcr0_mask(const CpuDef *prof) {
    uint64_t m = 0;
    if (!prof) {
        return 0xE7ULL;
    }
    if (cpu_feat_contains(prof->feat, CPU_FEAT_X87)) {
        m |= 1ULL << 0;
    }
    if (cpu_feat_contains(prof->feat, CPU_FEAT_SSE)) {
        m |= 1ULL << 1;
    }
    if (cpu_feat_contains(prof->feat, CPU_FEAT_AVX)) {
        m |= 1ULL << 2;
    }
    if (cpu_feat_contains(prof->feat, CPU_FEAT_AVX512F)) {
        m |= (1ULL << 5) | (1ULL << 6) | (1ULL << 7);
    }
    return m;
}

/* Real-mode IVT delivery (ADR-0285 D3 rule 2): push FLAGS, CS, IP on the SS
 * stack, clear IF/TF, load CS:IP from the raw linear IVT at vector*4. Every
 * stack/IVT byte is range-checked before the first write so a failure leaves
 * CPU state, memory and the write log untouched. Returns the new IP. */
static bool ivt_deliver(ExecCpu *c, int vector, uint64_t ret_ip, uint64_t *out_ip) {
    uint16_t sp = (uint16_t)exec_i_reg_get(c, EXEC_SP, 2);
    uint16_t offs[3] = {(uint16_t)(sp - 2), (uint16_t)(sp - 4), (uint16_t)(sp - 6)};
    uint64_t ivt = (uint64_t)(unsigned)vector * 4u;
    uint16_t new_ip, new_cs, vals[3];

    for (int k = 0; k < 3; k++) {
        for (int i = 0; i < 2; i++) {
            uint64_t a = exec_i_seg_lin(c, 3, (uint16_t)(offs[k] + (uint16_t)i));
            if (!exec_i_mem_range_ok(c, a, 1)) {
                return false;
            }
        }
    }
    for (int i = 0; i < 4; i++) {
        if (!exec_i_mem_range_ok(c, ivt + (uint64_t)i, 1)) {
            return false;
        }
    }
    if (c->n_step_writes + 6 > EXEC_STEP_WRITE_CAP) {
        return false;
    }
    new_ip = (uint16_t)(c->mem[ivt] | ((uint16_t)c->mem[ivt + 1] << 8));
    new_cs = (uint16_t)(c->mem[ivt + 2] | ((uint16_t)c->mem[ivt + 3] << 8));
    c->step_data_bytes += 4; /* raw linear IVT reads count as data bytes */
    vals[0] = (uint16_t)c->flags;
    vals[1] = c->seg[0];
    vals[2] = (uint16_t)ret_ip;
    for (int k = 0; k < 3; k++) {
        exec_i_mem_put_seg(c, 3, offs[k], 2, vals[k]);
    }
    exec_i_reg_set(c, EXEC_SP, 2, (uint16_t)(sp - 6));
    c->flags = (uint16_t)(c->flags & ~(uint16_t)((1u << EXEC_F_IF) | (1u << EXEC_F_TF)));
    c->seg[0] = new_cs;
    *out_ip = new_ip;
    return true;
}

/* Shared INT/INT3/INTO delivery (ADR-0285 D3 / ADR-0286 D3): consult the host
 * trap override first; a non-zero return means handled (IP already advanced).
 * Otherwise segmented 16-bit mode delivers the real-mode IVT frame; every
 * other mode or vector is unsupported with zero state change. */
ExecResult exec_i_int_deliver(ExecCpu *c, int vector, uint64_t *ip) {
    uint64_t nip = 0;
    if (c->on_trap && c->on_trap(c->on_trap_user, EXEC_TRAP_INT, vector) != 0) {
        return EXEC_OK;
    }
    if (exec_i_pm_active(c)) {
        ExecResult pr = exec_i_pm_deliver_vec(c, vector, true, false, 0u, *ip, &nip);
        if (pr == EXEC_OK || pr == EXEC_ERR_FAULT) {
            *ip = nip;
        }
        return pr;
    }
    if (!(c->segmented && c->bits == 16)) {
        return EXEC_ERR_UNSUPPORTED;
    }
    if (!ivt_deliver(c, vector, *ip, &nip)) {
        return EXEC_ERR_MEM_RANGE;
    }
    *ip = nip;
    return EXEC_OK;
}

/* Real-mode fault delivery: only segmented 16-bit mode pushes the vector
 * frame (FLAGS/CS/faulting IP) and reports EXEC_ERR_FAULT; flat and 32/64-bit
 * modes return flat_result with zero state change (ADR-0286 D4, ADR-0287 D1). */
ExecResult exec_i_raise_fault(ExecCpu *c, int vector, uint64_t fault_ip, uint64_t *new_ip,
                              ExecResult flat_result) {
    if (exec_i_pm_active(c)) {
        return exec_i_pm_raise_exc(c, vector, false, 0u, fault_ip, new_ip, flat_result);
    }
    if (c->segmented && c->bits == 16) {
        if (!ivt_deliver(c, vector, fault_ip, new_ip)) {
            return EXEC_ERR_MEM_RANGE;
        }
        return EXEC_ERR_FAULT;
    }
    return flat_result;
}

/* Real-mode #UD delivery (ADR-0286 D4): vector 6 in segmented 16-bit mode. */
ExecResult exec_i_raise_ud(ExecCpu *c, uint64_t fault_ip, uint64_t *new_ip) {
    return exec_i_raise_fault(c, 6, fault_ip, new_ip, EXEC_ERR_UD);
}

/* Segment register mapping between ModRM/opcode numbering (0=ES, 1=CS,
 * 2=SS, 3=DS) and ExecCpu.seg[] order (CS=0, DS=1, ES=2, SS=3). */

void exec_i_commit_step_writes(ExecCpu *cpu) {
    if (cpu->on_mem_write) {
        for (size_t i = 0; i < cpu->n_step_writes; i++) {
            uint64_t addr = cpu->step_writes[i].addr;
            bool seen = false;
            for (size_t j = 0; j < i; j++) {
                if (cpu->step_writes[j].addr == addr) {
                    seen = true;
                    break;
                }
            }
            if (seen) {
                continue;
            }
            uint8_t old_b = cpu->step_writes[i].old_byte;
            uint8_t new_b = cpu->step_writes[i].new_byte;
            for (size_t k = i + 1; k < cpu->n_step_writes; k++) {
                if (cpu->step_writes[k].addr == addr) {
                    new_b = cpu->step_writes[k].new_byte;
                }
            }
            if (old_b != new_b) {
                cpu->on_mem_write(cpu->on_mem_write_user, addr, old_b, new_b);
            }
        }
    }
    cpu->n_step_writes = 0;
}

/* MOVS/CMPS/STOS/LODS/SCAS (A4..A7, AA..AF) with optional REP (ADR-0287 D3).
 * Memory failures stop the loop via step_err; the caller's rollback restores
 * registers, flags and any partial writes. Non-REP forms execute once even
 * when CX is zero; REP with a zero count performs no memory access. */

ExecResult exec_step(ExecCpu *cpu) {
    if (!cpu || !cpu->mem) {
        return EXEC_ERR_UNSUPPORTED;
    }
    if (cpu->in_step) {
        return EXEC_ERR_UNSUPPORTED; /* reject re-entrant step from write callback */
    }
    cpu->in_step = true;
    ExecResult r = exec_i_step_core(cpu);
    cpu->in_step = false;
    return r;
}

int exec_inject_irq(ExecCpu *cpu, int vector) {
    uint64_t snap_ip, snap_sp, new_ip = 0;
    uint16_t snap_flags, snap_seg[4];
    bool snap_halted;

    if (!cpu || !cpu->mem) {
        return -1;
    }
    if (vector < 0 || vector > 255) {
        return -1;
    }
    if (cpu->in_step) {
        return -1;
    }
    /* TC-564: protected / long mode deliver through the M2/M4 IDT machinery
     * (exec_i_pm_deliver_vec dispatches to the long-mode path internally).
     * Hardware interrupts bypass gate DPL (is_sw_int=false, SDM Vol. 3
     * Ch. 6); IF clearing follows the gate type. Failure rolls the whole
     * architectural state back; #DF escalation counts as a delivered frame;
     * triple fault is the terminal halt and is reported as-is. */
    if (exec_i_pm_active(cpu)) {
        if ((cpu->flags & (1ULL << EXEC_F_IF)) == 0) {
            return EXEC_ERR_IRQ_MASKED;
        }
        cpu->in_step = true;
        uint64_t snap_gpr[EXEC_GPR_COUNT];
        uint16_t pm_snap_seg[4];
        uint64_t snap_fs_base, snap_gs_base, snap_flags, snap_cr[5];
        ExecDescTable snap_gdtr, snap_idtr;
        ExecSegCache snap_ldtr, snap_tr, snap_seg_cache[6];
        uint8_t snap_cpl;
        memcpy(snap_gpr, cpu->gpr, sizeof snap_gpr);
        memcpy(pm_snap_seg, cpu->seg, sizeof pm_snap_seg);
        snap_fs_base = cpu->fs_base;
        snap_gs_base = cpu->gs_base;
        snap_flags = cpu->flags;
        memcpy(snap_cr, cpu->cr, sizeof snap_cr);
        snap_gdtr = cpu->gdtr;
        snap_idtr = cpu->idtr;
        snap_ldtr = cpu->ldtr;
        snap_tr = cpu->tr;
        memcpy(snap_seg_cache, cpu->seg_cache, sizeof snap_seg_cache);
        snap_cpl = cpu->cpl;
        snap_ip = cpu->ip;
        snap_halted = cpu->halted;
        cpu->n_step_writes = 0;
        cpu->step_err = EXEC_OK;
        cpu->step_data_bytes = 0;
        cpu->step_port_accesses = 0;
        ExecResult r = exec_i_pm_deliver_vec(cpu, vector, false, false, 0u, cpu->ip, &new_ip);
        if (r == EXEC_OK || r == EXEC_ERR_FAULT) {
            cpu->ip = new_ip;
            cpu->halted = false; /* wake HLT (ADR-0285 D4 rule 3) */
            exec_i_commit_step_writes(cpu);
            cpu->step_data_bytes = 0;
            cpu->step_port_accesses = 0;
            cpu->step_err = EXEC_OK;
            cpu->in_step = false;
            return EXEC_OK;
        }
        if (r == EXEC_ERR_TRIPLE_FAULT) {
            /* delivery already halted the CPU: terminal, no rollback */
            cpu->n_step_writes = 0;
            cpu->in_step = false;
            return EXEC_ERR_TRIPLE_FAULT;
        }
        for (size_t k = cpu->n_step_writes; k > 0; k--) {
            cpu->mem[cpu->step_writes[k - 1].addr] = cpu->step_writes[k - 1].old_byte;
        }
        cpu->n_step_writes = 0;
        memcpy(cpu->gpr, snap_gpr, sizeof snap_gpr);
        memcpy(cpu->seg, pm_snap_seg, sizeof pm_snap_seg);
        cpu->fs_base = snap_fs_base;
        cpu->gs_base = snap_gs_base;
        cpu->flags = snap_flags;
        memcpy(cpu->cr, snap_cr, sizeof snap_cr);
        cpu->gdtr = snap_gdtr;
        cpu->idtr = snap_idtr;
        cpu->ldtr = snap_ldtr;
        cpu->tr = snap_tr;
        memcpy(cpu->seg_cache, snap_seg_cache, sizeof snap_seg_cache);
        cpu->cpl = snap_cpl;
        cpu->ip = snap_ip;
        cpu->halted = snap_halted;
        cpu->step_err = EXEC_OK;
        cpu->step_data_bytes = 0;
        cpu->step_port_accesses = 0;
        cpu->in_step = false;
        return -1;
    }
    if (!cpu->segmented || cpu->bits != 16) {
        return -1;
    }
    if ((cpu->flags & (uint16_t)(1u << EXEC_F_IF)) == 0) {
        return EXEC_ERR_IRQ_MASKED;
    }
    cpu->in_step = true;
    snap_ip = cpu->ip;
    snap_flags = (uint16_t)cpu->flags;
    memcpy(snap_seg, cpu->seg, sizeof snap_seg);
    snap_sp = cpu->gpr[EXEC_SP];
    snap_halted = cpu->halted;
    cpu->n_step_writes = 0;
    cpu->step_err = EXEC_OK;
    cpu->step_data_bytes = 0;
    cpu->step_port_accesses = 0;
    if (!ivt_deliver(cpu, vector, cpu->ip, &new_ip)) {
        for (size_t k = cpu->n_step_writes; k > 0; k--) {
            cpu->mem[cpu->step_writes[k - 1].addr] = cpu->step_writes[k - 1].old_byte;
        }
        cpu->n_step_writes = 0;
        cpu->ip = snap_ip;
        cpu->flags = snap_flags;
        memcpy(cpu->seg, snap_seg, sizeof snap_seg);
        cpu->gpr[EXEC_SP] = snap_sp;
        cpu->halted = snap_halted;
        cpu->step_err = EXEC_OK;
        cpu->step_data_bytes = 0;
        cpu->step_port_accesses = 0;
        cpu->in_step = false;
        return EXEC_ERR_MEM_RANGE;
    }
    cpu->ip = (uint16_t)new_ip;
    cpu->halted = false; /* wake HLT (ADR-0285 D4 rule 3) */
    exec_i_commit_step_writes(cpu);
    cpu->step_data_bytes = 0;
    cpu->step_port_accesses = 0;
    cpu->step_err = EXEC_OK;
    cpu->in_step = false;
    return EXEC_OK;
}

uint64_t exec_insn_count(const ExecCpu *cpu) { return cpu ? cpu->insn_count : 0; }
uint64_t exec_cycle_count(const ExecCpu *cpu) { return cpu ? cpu->cycle_count : 0; }

/* ================================================================
 * Diagnostics text and register access
 * ================================================================ */

const char *exec_result_message(ExecResult r) {
    switch (r) {
    case EXEC_OK:
        return "ok";
    case EXEC_ERR_UNSUPPORTED:
        return "unsupported opcode in execution whitelist";
    case EXEC_ERR_TRUNCATED:
        return "instruction extends beyond loaded image";
    case EXEC_ERR_BITS:
        return "execution supports only 16-bit mode in this batch";
    case EXEC_ERR_HALTED:
        return "CPU is halted";
    case EXEC_ERR_MEM_RANGE:
        return "memory access outside configured flat memory";
    case EXEC_ERR_UD:
        return "undefined instruction for configured CPU profile";
    case EXEC_ERR_IRQ_MASKED:
        return "interrupt masked by IF=0";
    case EXEC_ERR_FAULT:
        return "instruction fault delivered through real-mode IVT";
    case EXEC_ERR_DIVIDE:
        return "divide error (no real-mode IVT delivery)";
    case EXEC_ERR_GP:
        return "general protection fault (#GP)";
    case EXEC_ERR_SS:
        return "stack segment fault (#SS)";
    case EXEC_ERR_NP:
        return "segment not present (#NP)";
    case EXEC_ERR_TS:
        return "invalid TSS (#TS)";
    case EXEC_ERR_DF:
        return "double fault (#DF)";
    default:
        return "execution error";
    }
}

/* Thin accessors for the debug command set (ADR-0113 / TC-161). */
uint8_t exec_mem_peek(const ExecCpu *cpu, uint64_t addr) {
    if (!cpu || !cpu->mem || addr >= (uint64_t)cpu->mem_size) {
        return 0;
    }
    return cpu->mem[addr];
}

bool exec_mem_poke(ExecCpu *cpu, uint64_t addr, uint8_t value) {
    if (!cpu || !cpu->mem || addr >= (uint64_t)cpu->mem_size) {
        return false;
    }
    cpu->mem[addr] = value;
    return true;
}

uint8_t exec_mem_get(const ExecCpu *cpu, uint16_t addr) { return exec_mem_peek(cpu, addr); }

void exec_mem_set(ExecCpu *cpu, uint16_t addr, uint8_t value) {
    (void)exec_mem_poke(cpu, addr, value);
}

int exec_flag_get(const ExecCpu *cpu, int bit) {
    if (!cpu || bit < 0 || bit > 15) {
        return 0;
    }
    return (cpu->flags >> bit) & 1u;
}

void exec_flag_set(ExecCpu *cpu, int bit, int value) {
    uint16_t mask;

    if (!cpu || bit < 0 || bit > 15) {
        return;
    }
    mask = (uint16_t)(1u << bit);
    if (value) {
        cpu->flags = (uint16_t)(cpu->flags | mask);
    } else {
        cpu->flags = (uint16_t)(cpu->flags & (uint16_t)~mask);
    }
}

int exec_reg_index(const char *name) {
    static const char *gpr[] = {"ax", "cx", "dx", "bx", "sp", "bp", "si", "di"};
    char buf[8] = {0};
    size_t i, n = 0;

    if (!name) {
        return -1;
    }
    while (*name && n < sizeof buf - 1) {
        buf[n++] = (char)tolower((unsigned char)*name++);
    }
    buf[n] = '\0';

    for (i = 0; i < 8; i++) {
        if (strcmp(buf, gpr[i]) == 0) {
            return (int)i;
        }
        /* AH/CH/DH/BH and AL/CL/DL/BL fold onto the GPR; `high` selects AH..BH. */
        if (n == 2 && (buf[1] == 'h' || buf[1] == 'l') && buf[0] == gpr[i][0]) {
            return (int)i;
        }
    }
    if (n >= 2 && n <= 3 && buf[0] == 'r' && buf[1] >= '8' && buf[1] <= '9' &&
        (n == 2 || buf[2] == 'd' || buf[2] == 'w')) {
        return EXEC_R8 + (buf[1] - '8');
    }
    if (strcmp(buf, "cs") == 0)
        return EXEC_CS;
    if (strcmp(buf, "ds") == 0)
        return EXEC_DS;
    if (strcmp(buf, "es") == 0)
        return EXEC_ES;
    if (strcmp(buf, "ss") == 0)
        return EXEC_SS;
    if (strcmp(buf, "ip") == 0)
        return EXEC_IP;
    if (strcmp(buf, "flags") == 0)
        return EXEC_FLAGS;
    return -1;
}

int exec_reg_is_high_byte(const char *name) {
    if (!name || name[1] == '\0' || name[2] != '\0') {
        return 0;
    }
    return tolower((unsigned char)name[1]) == 'h';
}

uint64_t exec_reg_get(const ExecCpu *cpu, int index, int high_byte) {
    if (index >= 0 && index < 8) {
        uint64_t mask = (cpu->bits == 16) ? 0xFFFFULL : (cpu->bits == 32) ? 0xFFFFFFFFULL : ~0ULL;
        return high_byte ? (cpu->gpr[index] >> 8) & 0xFFu : cpu->gpr[index] & mask;
    }
    if (index >= EXEC_R8 && index <= EXEC_R15) {
        return cpu->gpr[index - EXEC_R8 + 8];
    }
    if (index >= EXEC_CS && index <= EXEC_SS) {
        return cpu->seg[index - EXEC_CS];
    }
    if (index == EXEC_IP) {
        return cpu->ip;
    }
    if (index == EXEC_FLAGS) {
        return cpu->flags;
    }
    return 0;
}

void exec_reg_set(ExecCpu *cpu, int index, int high_byte, uint64_t value) {
    if (index >= 0 && index < 8) {
        if (high_byte) {
            cpu->gpr[index] = (cpu->gpr[index] & ~0xFF00ULL) | ((value & 0xFFULL) << 8);
        } else {
            uint64_t mask = (cpu->bits == 16)   ? 0xFFFFULL
                            : (cpu->bits == 32) ? 0xFFFFFFFFULL
                                                : ~0ULL;
            cpu->gpr[index] = value & mask;
        }
    } else if (index >= EXEC_R8 && index <= EXEC_R15) {
        cpu->gpr[index - EXEC_R8 + 8] = value;
    } else if (index >= EXEC_CS && index <= EXEC_SS) {
        cpu->seg[index - EXEC_CS] = (uint16_t)value;
    } else if (index == EXEC_IP) {
        cpu->ip = (uint16_t)value;
    } else if (index == EXEC_FLAGS) {
        cpu->flags = (uint16_t)value;
    }
}

const char *exec_reg_name(int index, int bits, int high_byte) {
    static const char *names16[] = {"AX", "CX", "DX", "BX", "SP", "BP", "SI", "DI"};
    static const char *names32[] = {"EAX", "ECX", "EDX", "EBX", "ESP", "EBP", "ESI", "EDI"};
    static const char *names64[] = {"RAX", "RCX", "RDX", "RBX", "RSP", "RBP", "RSI", "RDI"};
    static const char *high16[] = {"AH", "CH", "DH", "BH"};

    if (index >= 0 && index < 8) {
        if (high_byte && index < 4) {
            return high16[index];
        }
        return bits == 64 ? names64[index] : bits == 32 ? names32[index] : names16[index];
    }
    if (index >= EXEC_R8 && index <= EXEC_R15) {
        static char ext[8][8];
        static int used = 0;
        int i = index - EXEC_R8;
        if (!used) {
            for (i = 0; i < 8; i++) {
                snprintf(ext[i], sizeof ext[i], "R%d", i + 8);
            }
            used = 1;
        }
        i = index - EXEC_R8;
        return ext[i];
    }
    switch (index) {
    case EXEC_CS:
        return "CS";
    case EXEC_DS:
        return "DS";
    case EXEC_ES:
        return "ES";
    case EXEC_SS:
        return "SS";
    case EXEC_IP:
        return bits == 64 ? "RIP" : bits == 32 ? "EIP" : "IP";
    case EXEC_FLAGS:
        return bits == 64 ? "RFLAGS" : bits == 32 ? "EFLAGS" : "FLAGS";
    default:
        return "?";
    }
}
