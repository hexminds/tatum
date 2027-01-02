/*
 * Copyright (c) 2026 Hexminds Technology Co., Ltd.
 * SPDX-License-Identifier: Apache-2.0
 */

/* Internal execution engine module: exec_pm.c (ADR-0324 M2a / TC-555).
 *
 * Clean-room C11 32-bit protected-mode state, control registers (CR0-CR4),
 * descriptor tables (GDTR/IDTR/LDTR/TR), hidden segment descriptor caches,
 * and segment translation. Semantics follow Intel SDM Vol. 3A Ch. 2-5. */

#include "exec_internal.h"

bool exec_i_pm_active(const ExecCpu *c) { return c != NULL && (c->cr[0] & 1ULL) != 0; }

void exec_i_pm_init_defaults(ExecCpu *c) {
    c->cr[0] = 0;
    c->cr[1] = 0;
    c->cr[2] = 0;
    c->cr[3] = 0;
    c->cr[4] = 0;
    c->gdtr.base = 0;
    c->gdtr.limit = 0xFFFFu;
    c->idtr.base = 0;
    c->idtr.limit = 0x03FFu;
    c->ldtr.sel = 0;
    c->ldtr.base = 0;
    c->ldtr.limit = 0xFFFFu;
    c->ldtr.attr = 0x0082u;
    c->ldtr.valid = false;
    c->tr.sel = 0;
    c->tr.base = 0;
    c->tr.limit = 0xFFFFu;
    c->tr.attr = 0x008Bu;
    c->tr.valid = false;
    c->cpl = 0;
    for (int i = 0; i < 6; i++) {
        c->seg_cache[i].sel = 0;
        c->seg_cache[i].base = 0;
        c->seg_cache[i].limit = 0xFFFFu;
        c->seg_cache[i].attr = (i == EXEC_SEG_CS) ? 0x009Bu : 0x0093u;
        c->seg_cache[i].valid = true;
    }
}

static uint64_t pm_read_u64_le(ExecCpu *c, uint64_t addr, int width) {
    return exec_i_mem_get(c, addr, width);
}

static void pm_write_u64_le(ExecCpu *c, uint64_t addr, int width, uint64_t val) {
    exec_i_mem_put(c, addr, width, val);
}

static void pm_decode_desc(uint64_t raw, ExecSegCache *out) {
    uint32_t lim_lo = (uint32_t)(raw & 0xFFFFULL);
    uint32_t lim_hi = (uint32_t)((raw >> 48) & 0x0FULL);
    uint32_t limit = lim_lo | (lim_hi << 16);
    uint64_t base = ((raw >> 16) & 0xFFFFFFULL) | (((raw >> 56) & 0xFFULL) << 24);
    uint16_t attr = (uint16_t)((raw >> 40) & 0xFFFFULL);
    if ((attr & 0x8000u) != 0) { /* G=1: 4 KiB granularity */
        limit = (limit << 12) | 0x0FFFu;
    }
    out->base = base;
    out->limit = limit;
    out->attr = attr;
    out->valid = (attr & 0x0080u) != 0; /* P=1 */
}

static ExecResult pm_fetch_raw_desc(ExecCpu *c, uint16_t sel, uint64_t *out_addr,
                                    uint64_t *out_raw) {
    uint16_t ti = (uint16_t)((sel >> 2) & 1u);
    uint32_t off = (uint32_t)(sel & ~7u);
    uint64_t tbl_base;
    uint32_t tbl_limit;
    if (ti == 0) {
        tbl_base = c->gdtr.base;
        tbl_limit = c->gdtr.limit;
    } else {
        if (!c->ldtr.valid) {
            return EXEC_ERR_GP;
        }
        tbl_base = c->ldtr.base;
        tbl_limit = c->ldtr.limit;
    }
    if (off + 7u > tbl_limit) {
        return EXEC_ERR_GP;
    }
    if (!exec_i_mem_range_ok(c, tbl_base + off, 8)) {
        return EXEC_ERR_MEM_RANGE;
    }
    *out_addr = tbl_base + off;
    *out_raw = pm_read_u64_le(c, *out_addr, 8);
    return c->step_err;
}

ExecResult exec_i_pm_load_seg(ExecCpu *c, int seg_slot_idx, uint16_t sel) {
    uint64_t daddr = 0;
    uint64_t raw = 0;
    ExecSegCache cache;
    ExecResult r;
    int rpl = sel & 3;
    int access;
    int dpl;
    bool is_sys;

    if (seg_slot_idx < 0 || seg_slot_idx >= 6) {
        return EXEC_ERR_GP;
    }
    /* Null selector: forbidden for CS and SS; allowed for DS/ES/FS/GS (marks invalid). */
    if ((sel & 0xFFFCu) == 0) {
        if (seg_slot_idx == EXEC_SEG_CS || seg_slot_idx == EXEC_SEG_SS) {
            return EXEC_ERR_GP;
        }
        c->seg_cache[seg_slot_idx].sel = sel;
        c->seg_cache[seg_slot_idx].base = 0;
        c->seg_cache[seg_slot_idx].limit = 0;
        c->seg_cache[seg_slot_idx].attr = 0;
        c->seg_cache[seg_slot_idx].valid = false;
        if (seg_slot_idx < 4) {
            c->seg[seg_slot_idx] = sel;
        }
        return EXEC_OK;
    }

    r = pm_fetch_raw_desc(c, sel, &daddr, &raw);
    if (r != EXEC_OK) {
        return r;
    }
    pm_decode_desc(raw, &cache);
    cache.sel = sel;
    access = (int)(cache.attr & 0xFFu);
    is_sys = (access & 0x10) == 0; /* S=0 => system descriptor */
    dpl = (access >> 5) & 3;

    if (is_sys) {
        return EXEC_ERR_GP;
    }
    if (seg_slot_idx == EXEC_SEG_SS) {
        /* SS must be writable data segment with DPL == CPL == RPL. */
        if ((access & 0x08) != 0 || (access & 0x02) == 0 || dpl != c->cpl || rpl != c->cpl) {
            return EXEC_ERR_GP;
        }
        if ((access & 0x80) == 0) {
            return EXEC_ERR_SS;
        }
    } else if (seg_slot_idx == EXEC_SEG_CS) {
        if ((access & 0x08) == 0) {
            return EXEC_ERR_GP;
        }
        if ((access & 0x80) == 0) {
            return EXEC_ERR_NP;
        }
    } else {
        /* DS/ES/FS/GS: data or readable code segment. */
        if ((access & 0x08) != 0 && (access & 0x02) == 0) {
            return EXEC_ERR_GP; /* execute-only code segment */
        }
        bool conforming = (access & 0x08) != 0 && (access & 0x04) != 0;
        if (!conforming && (c->cpl > dpl || rpl > dpl)) {
            return EXEC_ERR_GP;
        }
        if ((access & 0x80) == 0) {
            return EXEC_ERR_NP;
        }
    }

    /* Set accessed bit (bit 0 of access byte) transactionally if not yet set. */
    if ((access & 0x01) == 0) {
        pm_write_u64_le(c, daddr + 5, 1, (uint64_t)(access | 0x01));
        if (c->step_err != EXEC_OK) {
            return c->step_err;
        }
        cache.attr |= 0x0001u;
    }
    c->seg_cache[seg_slot_idx] = cache;
    if (seg_slot_idx < 4) {
        c->seg[seg_slot_idx] = sel;
    }
    return EXEC_OK;
}

ExecResult exec_i_pm_load_ldtr(ExecCpu *c, uint16_t sel) {
    uint64_t daddr = 0;
    uint64_t raw = 0;
    ExecSegCache cache;
    ExecResult r;
    int access;

    if ((sel & 0xFFFCu) == 0) {
        c->ldtr.sel = 0;
        c->ldtr.base = 0;
        c->ldtr.limit = 0;
        c->ldtr.attr = 0;
        c->ldtr.valid = false;
        return EXEC_OK;
    }
    if ((sel & 0x0004u) != 0) {
        return EXEC_ERR_GP; /* TI=1 forbidden for LLDT */
    }
    r = pm_fetch_raw_desc(c, sel, &daddr, &raw);
    if (r != EXEC_OK) {
        return r;
    }
    pm_decode_desc(raw, &cache);
    cache.sel = sel;
    access = (int)(cache.attr & 0xFFu);
    if ((access & 0x10) != 0 || (access & 0x0F) != 0x02) {
        return EXEC_ERR_GP; /* must be system LDT descriptor (type 2) */
    }
    if ((access & 0x80) == 0) {
        return EXEC_ERR_NP;
    }
    c->ldtr = cache;
    return EXEC_OK;
}

ExecResult exec_i_pm_load_tr(ExecCpu *c, uint16_t sel) {
    uint64_t daddr = 0;
    uint64_t raw = 0;
    ExecSegCache cache;
    ExecResult r;
    int access;
    int type;

    if ((sel & 0xFFFCu) == 0 || (sel & 0x0004u) != 0) {
        return EXEC_ERR_GP; /* null or LDT selector forbidden for LTR */
    }
    r = pm_fetch_raw_desc(c, sel, &daddr, &raw);
    if (r != EXEC_OK) {
        return r;
    }
    pm_decode_desc(raw, &cache);
    cache.sel = sel;
    access = (int)(cache.attr & 0xFFu);
    type = access & 0x0F;
    if ((access & 0x10) != 0 || (type != 0x01 && type != 0x09)) {
        return EXEC_ERR_GP; /* must be available 16/32-bit TSS */
    }
    if ((access & 0x80) == 0) {
        return EXEC_ERR_NP;
    }
    if (exec_i_lm_active(c)) {
        uint64_t raw_hi = pm_read_u64_le(c, daddr + 8u, 8);
        if (c->step_err != EXEC_OK) {
            return c->step_err;
        }
        cache.base |= (raw_hi & 0xFFFFFFFFULL) << 32;
    }
    /* Mark TSS descriptor busy (bit 1 of access byte) transactionally. */
    pm_write_u64_le(c, daddr + 5, 1, (uint64_t)(access | 0x02));
    if (c->step_err != EXEC_OK) {
        return c->step_err;
    }
    cache.attr |= 0x0002u;
    c->tr = cache;
    return EXEC_OK;
}

ExecResult exec_i_pm_translate(const ExecCpu *c, int seg_slot_idx, uint64_t offset, int width,
                               uint64_t *out_lin) {
    const ExecSegCache *sc;
    if (seg_slot_idx < 0 || seg_slot_idx >= 6) {
        return EXEC_ERR_GP;
    }
    sc = &c->seg_cache[seg_slot_idx];
    if (!sc->valid) {
        return seg_slot_idx == EXEC_SEG_SS ? EXEC_ERR_SS : EXEC_ERR_GP;
    }
    if (width < 1 || offset > sc->limit || (uint64_t)(width - 1) > (uint64_t)sc->limit - offset) {
        return seg_slot_idx == EXEC_SEG_SS ? EXEC_ERR_SS : EXEC_ERR_GP;
    }
    *out_lin = (sc->base + offset) & 0xFFFFFFFFULL;
    return EXEC_OK;
}

ExecResult exec_i_pm_get_cr(const ExecCpu *c, int idx, uint64_t *out) {
    if (idx != 0 && idx != 2 && idx != 3 && idx != 4) {
        return EXEC_ERR_UD;
    }
    *out = c->cr[idx];
    return EXEC_OK;
}

ExecResult exec_i_pm_set_cr(ExecCpu *c, int idx, uint64_t val) {
    uint64_t old;
    if (idx != 0 && idx != 2 && idx != 3 && idx != 4) {
        return EXEC_ERR_UD;
    }
    old = c->cr[idx];
    if (idx == 4 && exec_i_lm_active(c) && (val & (1ULL << 5)) == 0) {
        return EXEC_ERR_GP; /* cannot clear CR4.PAE while EFER.LMA=1 */
    }
    c->cr[idx] = val & 0xFFFFFFFFULL;
    if (idx == 0 || idx == 4) {
        exec_i_lm_update_lma(c);
    }
    if (idx == 3 || (idx == 0 && ((old ^ c->cr[0]) & (1ULL << 31)) != 0) ||
        (idx == 4 && ((old ^ c->cr[4]) & ((1ULL << 4) | (1ULL << 5))) != 0)) {
        exec_i_page_flush_tlb(c);
    }
    return EXEC_OK;
}

ExecResult exec_i_pm_exec_0f00(ExecCpu *c, const StepMode *md, const ModRM *rm) {
    uint16_t sel;
    switch (rm->reg) {
    case 0: /* SLDT r/m16 */
        exec_i_rm_put(c, rm, rm->mod == 3 ? md->width : 2, md->rex, c->ldtr.sel);
        return c->step_err;
    case 1: /* STR r/m16 */
        exec_i_rm_put(c, rm, rm->mod == 3 ? md->width : 2, md->rex, c->tr.sel);
        return c->step_err;
    case 2: /* LLDT r/m16 */
        sel = (uint16_t)exec_i_rm_get(c, rm, 2, md->rex);
        if (c->step_err != EXEC_OK) {
            return c->step_err;
        }
        return exec_i_pm_load_ldtr(c, sel);
    case 3: /* LTR r/m16 */
        sel = (uint16_t)exec_i_rm_get(c, rm, 2, md->rex);
        if (c->step_err != EXEC_OK) {
            return c->step_err;
        }
        return exec_i_pm_load_tr(c, sel);
    default:
        return EXEC_ERR_UNSUPPORTED;
    }
}

ExecResult exec_i_pm_exec_0f01_mem(ExecCpu *c, const StepMode *md, const ModRM *rm) {
    uint64_t addr = rm->addr;
    uint16_t lim;
    uint64_t base;
    uint16_t msw;

    switch (rm->reg) {
    case 0: /* SGDT m */
        pm_write_u64_le(c, addr, 2, c->gdtr.limit);
        if (md->bits == 64) {
            pm_write_u64_le(c, addr + 2, 8, c->gdtr.base);
        } else {
            pm_write_u64_le(c, addr + 2, 4,
                            md->width == 2 ? (c->gdtr.base & 0x00FFFFFFULL) : c->gdtr.base);
        }
        return c->step_err;
    case 1: /* SIDT m */
        pm_write_u64_le(c, addr, 2, c->idtr.limit);
        if (md->bits == 64) {
            pm_write_u64_le(c, addr + 2, 8, c->idtr.base);
        } else {
            pm_write_u64_le(c, addr + 2, 4,
                            md->width == 2 ? (c->idtr.base & 0x00FFFFFFULL) : c->idtr.base);
        }
        return c->step_err;
    case 2: /* LGDT m */
        lim = (uint16_t)pm_read_u64_le(c, addr, 2);
        base = pm_read_u64_le(c, addr + 2, md->bits == 64 ? 8 : 4);
        if (c->step_err != EXEC_OK) {
            return c->step_err;
        }
        if (md->bits == 64 && !exec_i_is_canonical(base)) {
            return EXEC_ERR_GP;
        }
        if (md->bits != 64 && md->width == 2) {
            base &= 0x00FFFFFFULL;
        }
        c->gdtr.limit = lim;
        c->gdtr.base = base;
        return EXEC_OK;
    case 3: /* LIDT m */
        lim = (uint16_t)pm_read_u64_le(c, addr, 2);
        base = pm_read_u64_le(c, addr + 2, md->bits == 64 ? 8 : 4);
        if (c->step_err != EXEC_OK) {
            return c->step_err;
        }
        if (md->bits == 64 && !exec_i_is_canonical(base)) {
            return EXEC_ERR_GP;
        }
        if (md->bits != 64 && md->width == 2) {
            base &= 0x00FFFFFFULL;
        }
        c->idtr.limit = lim;
        c->idtr.base = base;
        return EXEC_OK;
    case 4: /* SMSW r/m16 */
        exec_i_rm_put(c, rm, rm->mod == 3 ? md->width : 2, md->rex, (uint16_t)c->cr[0]);
        return c->step_err;
    case 6: /* LMSW r/m16 (cannot clear CR0.PE once set, SDM Vol. 2) */
        msw = (uint16_t)exec_i_rm_get(c, rm, 2, md->rex);
        if (c->step_err != EXEC_OK) {
            return c->step_err;
        }
        c->cr[0] = (c->cr[0] & ~0x000EULL) | (uint64_t)(msw & 0x000Fu);
        return EXEC_OK;
    case 7: /* INVLPG m (ADR-0324 M3) */
        exec_i_page_invlpg(c, addr);
        return EXEC_OK;
    default:
        return EXEC_ERR_UNSUPPORTED;
    }
}

/* ---- M2b: 32-bit IDT gates, unified exception delivery, TSS stack switch, far transfers ---- */

static bool pm_idtr_is_default(const ExecCpu *c) {
    return c->idtr.base == 0 && c->idtr.limit == 0x03FFu;
}

static bool pm_exc_has_error_code(int vec) {
    return vec == 8 || vec == 10 || vec == 11 || vec == 12 || vec == 13 || vec == 14 || vec == 17;
}

int exec_i_pm_err_to_vec(ExecResult r) {
    switch (r) {
    case EXEC_ERR_TS:
        return 10;
    case EXEC_ERR_NP:
        return 11;
    case EXEC_ERR_SS:
        return 12;
    case EXEC_ERR_GP:
        return 13;
    case EXEC_ERR_DF:
        return 8;
    case EXEC_ERR_DIVIDE:
        return 0;
    case EXEC_ERR_UD:
        return 6;
    case EXEC_ERR_PF:
        return 14;
    default:
        return -1;
    }
}

static ExecResult pm_load_code_desc(ExecCpu *c, uint16_t sel, bool check_priv, bool is_iret,
                                    ExecSegCache *out, uint64_t *out_daddr) {
    uint64_t daddr = 0;
    uint64_t raw = 0;
    ExecResult r;
    int access;
    int dpl;
    int rpl = sel & 3;
    bool conforming;

    if ((sel & 0xFFFCu) == 0) {
        return EXEC_ERR_GP;
    }
    r = pm_fetch_raw_desc(c, sel, &daddr, &raw);
    if (r != EXEC_OK) {
        return r;
    }
    pm_decode_desc(raw, out);
    out->sel = sel;
    access = (int)(out->attr & 0xFFu);
    if ((access & 0x10) == 0 || (access & 0x08) == 0) {
        return EXEC_ERR_GP; /* must be code segment (S=1, E=1) */
    }
    if ((access & 0x80) == 0) {
        return EXEC_ERR_NP;
    }
    dpl = (access >> 5) & 3;
    conforming = (access & 0x04) != 0;
    if (check_priv) {
        if (is_iret) {
            if (rpl < c->cpl) {
                return EXEC_ERR_GP;
            }
            if (conforming && dpl > rpl) {
                return EXEC_ERR_GP;
            }
            if (!conforming && dpl != rpl) {
                return EXEC_ERR_GP;
            }
        } else {
            if (conforming) {
                if (dpl > c->cpl) {
                    return EXEC_ERR_GP;
                }
            } else {
                if (dpl != c->cpl || rpl > c->cpl) {
                    return EXEC_ERR_GP;
                }
            }
        }
    }
    if (out_daddr) {
        *out_daddr = daddr;
    }
    return EXEC_OK;
}

static ExecResult pm_load_ss_for_ring(ExecCpu *c, uint16_t sel, uint8_t target_cpl,
                                      ExecSegCache *out) {
    uint64_t daddr = 0;
    uint64_t raw = 0;
    ExecResult r;
    int access;
    int dpl;
    int rpl = sel & 3;

    if ((sel & 0xFFFCu) == 0) {
        return EXEC_ERR_TS;
    }
    r = pm_fetch_raw_desc(c, sel, &daddr, &raw);
    if (r != EXEC_OK) {
        return r;
    }
    pm_decode_desc(raw, out);
    out->sel = sel;
    access = (int)(out->attr & 0xFFu);
    dpl = (access >> 5) & 3;
    if ((access & 0x10) == 0 || (access & 0x08) != 0 || (access & 0x02) == 0 || dpl != target_cpl ||
        rpl != target_cpl) {
        return EXEC_ERR_TS;
    }
    if ((access & 0x80) == 0) {
        return EXEC_ERR_SS;
    }
    if ((access & 0x01) == 0) {
        pm_write_u64_le(c, daddr + 5, 1, (uint64_t)(access | 0x01));
        if (c->step_err != EXEC_OK) {
            return c->step_err;
        }
        out->attr |= 0x0001u;
    }
    return EXEC_OK;
}

static ExecResult pm_push32(ExecCpu *c, uint32_t *esp, uint32_t val) {
    uint32_t next = *esp - 4u;
    uint64_t lin = 0;
    ExecResult r = exec_i_pm_translate(c, EXEC_SEG_SS, next, 4, &lin);
    if (r != EXEC_OK) {
        return r;
    }
    pm_write_u64_le(c, lin, 4, val);
    if (c->step_err != EXEC_OK) {
        return c->step_err;
    }
    *esp = next;
    return EXEC_OK;
}

static ExecResult pm_pop32(ExecCpu *c, uint32_t *esp, uint32_t *out) {
    uint64_t lin = 0;
    ExecResult r = exec_i_pm_translate(c, EXEC_SEG_SS, *esp, 4, &lin);
    if (r != EXEC_OK) {
        return r;
    }
    *out = (uint32_t)pm_read_u64_le(c, lin, 4);
    if (c->step_err != EXEC_OK) {
        return c->step_err;
    }
    *esp += 4u;
    return EXEC_OK;
}

/* Deliver a 32-bit IDT gate (interrupt/trap). Bounded escalation handles
 * contributory faults -> #DF(0) -> EXEC_ERR_TRIPLE_FAULT without recursion. */
static ExecResult pm_deliver_once(ExecCpu *c, int vector, bool is_sw_int, bool has_err,
                                  uint32_t err_code, uint64_t ret_ip, uint64_t *out_ip) {
    if (exec_i_lm_active(c)) {
        return exec_i_lm_deliver_vec(c, vector, is_sw_int, has_err, err_code, ret_ip, out_ip);
    }
    uint64_t gate_off = (uint64_t)(unsigned)vector * 8u;
    uint64_t gate_raw;
    uint16_t gate_sel;
    uint32_t gate_eip;
    uint8_t type_attr;
    int gate_type;
    int gate_dpl;
    ExecSegCache new_cs;
    uint64_t cs_daddr = 0;
    uint8_t target_cpl;
    uint8_t old_cpl = c->cpl;
    uint16_t old_cs = c->seg[0];
    uint16_t old_ss = c->seg[3];
    uint32_t old_esp = (uint32_t)c->gpr[EXEC_SP];
    uint32_t old_eflags = (uint32_t)(c->flags & 0xFFFFFFFFULL);
    uint32_t new_esp = old_esp;
    ExecResult r;

    if (vector < 0 || vector > 255 || gate_off + 7u > (uint64_t)c->idtr.limit) {
        return EXEC_ERR_GP;
    }
    if (!exec_i_mem_range_ok(c, c->idtr.base + gate_off, 8)) {
        return EXEC_ERR_GP;
    }
    gate_raw = pm_read_u64_le(c, c->idtr.base + gate_off, 8);
    if (c->step_err != EXEC_OK) {
        return c->step_err;
    }
    gate_eip = (uint32_t)((gate_raw & 0xFFFFULL) | (((gate_raw >> 48) & 0xFFFFULL) << 16));
    gate_sel = (uint16_t)((gate_raw >> 16) & 0xFFFFULL);
    type_attr = (uint8_t)((gate_raw >> 40) & 0xFFULL);
    gate_type = type_attr & 0x0F;
    gate_dpl = (type_attr >> 5) & 3;

    if ((type_attr & 0x80) == 0) {
        return EXEC_ERR_NP;
    }
    /* Support 32-bit interrupt gate (0xE) and 32-bit trap gate (0xF). */
    if (gate_type != 0x0E && gate_type != 0x0F) {
        return EXEC_ERR_GP;
    }
    if (is_sw_int && old_cpl > gate_dpl) {
        return EXEC_ERR_GP;
    }

    r = pm_load_code_desc(c, gate_sel, false, false, &new_cs, &cs_daddr);
    if (r != EXEC_OK) {
        return r;
    }
    target_cpl = (uint8_t)((new_cs.attr >> 5) & 3);
    if ((new_cs.attr & 0x04) == 0 && target_cpl > old_cpl) {
        return EXEC_ERR_GP;
    }
    if ((new_cs.attr & 0x04) != 0) {
        target_cpl = old_cpl;
    }

    /* Inter-privilege transition: load SS{target_cpl}:ESP{target_cpl} from 32-bit TSS. */
    if (target_cpl < old_cpl) {
        uint64_t tss_off = 4u + (uint64_t)target_cpl * 8u;
        uint32_t tss_esp;
        uint16_t tss_ss;
        ExecSegCache new_ss;
        if (!c->tr.valid || tss_off + 5u > c->tr.limit) {
            return EXEC_ERR_TS;
        }
        if (!exec_i_mem_range_ok(c, c->tr.base + tss_off, 6)) {
            return EXEC_ERR_TS;
        }
        tss_esp = (uint32_t)pm_read_u64_le(c, c->tr.base + tss_off, 4);
        tss_ss = (uint16_t)pm_read_u64_le(c, c->tr.base + tss_off + 4, 2);
        if (c->step_err != EXEC_OK) {
            return c->step_err;
        }
        r = pm_load_ss_for_ring(c, tss_ss, target_cpl, &new_ss);
        if (r != EXEC_OK) {
            return r;
        }
        c->seg[3] = (uint16_t)((tss_ss & ~3u) | target_cpl);
        c->seg_cache[EXEC_SEG_SS] = new_ss;
        c->seg_cache[EXEC_SEG_SS].sel = c->seg[3];
        new_esp = tss_esp;

        r = pm_push32(c, &new_esp, old_ss);
        if (r != EXEC_OK) {
            return r;
        }
        r = pm_push32(c, &new_esp, old_esp);
        if (r != EXEC_OK) {
            return r;
        }
    }

    r = pm_push32(c, &new_esp, old_eflags);
    if (r != EXEC_OK) {
        return r;
    }
    r = pm_push32(c, &new_esp, old_cs);
    if (r != EXEC_OK) {
        return r;
    }
    r = pm_push32(c, &new_esp, (uint32_t)ret_ip);
    if (r != EXEC_OK) {
        return r;
    }
    if (has_err) {
        r = pm_push32(c, &new_esp, err_code);
        if (r != EXEC_OK) {
            return r;
        }
    }

    if ((new_cs.attr & 0x01) == 0) {
        pm_write_u64_le(c, cs_daddr + 5, 1, (uint64_t)((new_cs.attr & 0xFFu) | 0x01u));
        if (c->step_err != EXEC_OK) {
            return c->step_err;
        }
        new_cs.attr |= 0x0001u;
    }

    c->cpl = target_cpl;
    c->seg[0] = (uint16_t)((gate_sel & ~3u) | target_cpl);
    c->seg_cache[EXEC_SEG_CS] = new_cs;
    c->seg_cache[EXEC_SEG_CS].sel = c->seg[0];
    c->gpr[EXEC_SP] = new_esp;
    if (gate_type == 0x0E) {
        c->flags &= ~(1ULL << EXEC_F_IF);
    }
    c->flags &= ~(1ULL << EXEC_F_TF);
    c->last_error_code = has_err ? err_code : 0u;
    *out_ip = gate_eip;
    return EXEC_OK;
}

ExecResult exec_i_pm_deliver_vec(ExecCpu *c, int vector, bool is_sw_int, bool has_err,
                                 uint32_t err_code, uint64_t ret_ip, uint64_t *out_ip) {
    ExecResult r;
    uint8_t saved_depth = c->fault_depth;

    c->fault_depth = 1;
    r = pm_deliver_once(c, vector, is_sw_int, has_err, err_code, ret_ip, out_ip);
    if (r == EXEC_OK) {
        c->fault_depth = 0;
        return EXEC_OK;
    }
    /* First failure during delivery escalates to #DF (vector 8, error code 0). */
    c->fault_depth = 2;
    r = pm_deliver_once(c, 8, false, true, 0u, ret_ip, out_ip);
    if (r == EXEC_OK) {
        c->fault_depth = 0;
        return EXEC_ERR_FAULT;
    }
    c->fault_depth = saved_depth;
    c->halted = true;
    return EXEC_ERR_TRIPLE_FAULT;
}

ExecResult exec_i_pm_raise_exc(ExecCpu *c, int vector, bool has_err, uint32_t err_code,
                               uint64_t fault_ip, uint64_t *out_ip, ExecResult fallback) {
    ExecResult r;
    if (pm_idtr_is_default(c)) {
        return fallback;
    }
    r = exec_i_pm_deliver_vec(c, vector, false, has_err || pm_exc_has_error_code(vector), err_code,
                              fault_ip, out_ip);
    if (r == EXEC_OK) {
        return EXEC_ERR_FAULT;
    }
    return r;
}

ExecResult exec_i_pm_iret(ExecCpu *c, uint64_t *out_ip) {
    if (exec_i_lm_active(c)) {
        return exec_i_lm_iretq(c, out_ip);
    }
    uint32_t esp = (uint32_t)c->gpr[EXEC_SP];
    uint32_t new_eip = 0;
    uint32_t new_cs_sel = 0;
    uint32_t new_eflags = 0;
    uint32_t new_esp = 0;
    uint32_t new_ss_sel = 0;
    uint8_t old_cpl = c->cpl;
    uint8_t target_cpl;
    ExecSegCache new_cs;
    ExecSegCache new_ss;
    ExecResult r;

    r = pm_pop32(c, &esp, &new_eip);
    if (r != EXEC_OK) {
        return r;
    }
    r = pm_pop32(c, &esp, &new_cs_sel);
    if (r != EXEC_OK) {
        return r;
    }
    r = pm_pop32(c, &esp, &new_eflags);
    if (r != EXEC_OK) {
        return r;
    }
    r = pm_load_code_desc(c, (uint16_t)new_cs_sel, true, true, &new_cs, NULL);
    if (r != EXEC_OK) {
        return r;
    }
    target_cpl = (uint8_t)(new_cs_sel & 3u);
    if (target_cpl > old_cpl) {
        r = pm_pop32(c, &esp, &new_esp);
        if (r != EXEC_OK) {
            return r;
        }
        r = pm_pop32(c, &esp, &new_ss_sel);
        if (r != EXEC_OK) {
            return r;
        }
        r = pm_load_ss_for_ring(c, (uint16_t)new_ss_sel, target_cpl, &new_ss);
        if (r != EXEC_OK) {
            return r;
        }
        c->seg[3] = (uint16_t)new_ss_sel;
        c->seg_cache[EXEC_SEG_SS] = new_ss;
        c->seg_cache[EXEC_SEG_SS].sel = (uint16_t)new_ss_sel;
        c->gpr[EXEC_SP] = new_esp;
        c->cpl = target_cpl;
    } else {
        c->gpr[EXEC_SP] = esp;
    }

    c->seg[0] = (uint16_t)new_cs_sel;
    c->seg_cache[EXEC_SEG_CS] = new_cs;
    c->seg_cache[EXEC_SEG_CS].sel = (uint16_t)new_cs_sel;
    if (old_cpl == 0) {
        c->flags = (uint64_t)(new_eflags & 0x003FFFFFu);
    } else {
        uint64_t keep_mask = (3ULL << 12) | (1ULL << 17) | (1ULL << 19) | (1ULL << 20);
        uint64_t iopl = (c->flags >> 12) & 3ULL;
        if (old_cpl > iopl) {
            keep_mask |= (1ULL << EXEC_F_IF);
        }
        c->flags = (c->flags & keep_mask) | ((uint64_t)new_eflags & ~keep_mask & 0x003FFFFFu);
    }
    *out_ip = new_eip;
    return EXEC_OK;
}

ExecResult exec_i_pm_far_jmp(ExecCpu *c, uint16_t sel, uint64_t off, uint64_t fault_ip,
                             uint64_t *out_ip) {
    ExecSegCache new_cs;
    ExecResult r = pm_load_code_desc(c, sel, true, false, &new_cs, NULL);
    if (r != EXEC_OK) {
        int vec = exec_i_pm_err_to_vec(r);
        if (vec >= 0) {
            return exec_i_pm_raise_exc(c, vec, true, sel, fault_ip, out_ip, r);
        }
        return r;
    }
    c->seg[0] = (uint16_t)((sel & ~3u) | c->cpl);
    c->seg_cache[EXEC_SEG_CS] = new_cs;
    c->seg_cache[EXEC_SEG_CS].sel = c->seg[0];
    *out_ip = off & 0xFFFFFFFFULL;
    return EXEC_OK;
}

ExecResult exec_i_pm_far_call(ExecCpu *c, uint16_t sel, uint64_t off, uint64_t ret_ip,
                              uint64_t fault_ip, uint64_t *out_ip) {
    ExecSegCache new_cs;
    uint32_t esp = (uint32_t)c->gpr[EXEC_SP];
    ExecResult r = pm_load_code_desc(c, sel, true, false, &new_cs, NULL);
    if (r != EXEC_OK) {
        int vec = exec_i_pm_err_to_vec(r);
        if (vec >= 0) {
            return exec_i_pm_raise_exc(c, vec, true, sel, fault_ip, out_ip, r);
        }
        return r;
    }
    r = pm_push32(c, &esp, c->seg[0]);
    if (r != EXEC_OK) {
        return r;
    }
    r = pm_push32(c, &esp, (uint32_t)ret_ip);
    if (r != EXEC_OK) {
        return r;
    }
    c->gpr[EXEC_SP] = esp;
    c->seg[0] = (uint16_t)((sel & ~3u) | c->cpl);
    c->seg_cache[EXEC_SEG_CS] = new_cs;
    c->seg_cache[EXEC_SEG_CS].sel = c->seg[0];
    *out_ip = off & 0xFFFFFFFFULL;
    return EXEC_OK;
}

ExecResult exec_i_pm_far_ret(ExecCpu *c, uint64_t imm, uint64_t fault_ip, uint64_t *out_ip) {
    uint32_t esp = (uint32_t)c->gpr[EXEC_SP];
    uint32_t new_eip = 0;
    uint32_t new_cs_sel = 0;
    uint8_t target_cpl;
    ExecSegCache new_cs;
    ExecResult r;

    r = pm_pop32(c, &esp, &new_eip);
    if (r != EXEC_OK) {
        return r;
    }
    r = pm_pop32(c, &esp, &new_cs_sel);
    if (r != EXEC_OK) {
        return r;
    }
    r = pm_load_code_desc(c, (uint16_t)new_cs_sel, true, true, &new_cs, NULL);
    if (r != EXEC_OK) {
        int vec = exec_i_pm_err_to_vec(r);
        if (vec >= 0) {
            return exec_i_pm_raise_exc(c, vec, true, (uint16_t)new_cs_sel, fault_ip, out_ip, r);
        }
        return r;
    }
    esp += (uint32_t)imm;
    target_cpl = (uint8_t)(new_cs_sel & 3u);
    if (target_cpl > c->cpl) {
        uint32_t new_esp = 0;
        uint32_t new_ss_sel = 0;
        ExecSegCache new_ss;
        r = pm_pop32(c, &esp, &new_esp);
        if (r != EXEC_OK) {
            return r;
        }
        r = pm_pop32(c, &esp, &new_ss_sel);
        if (r != EXEC_OK) {
            return r;
        }
        r = pm_load_ss_for_ring(c, (uint16_t)new_ss_sel, target_cpl, &new_ss);
        if (r != EXEC_OK) {
            return r;
        }
        c->seg[3] = (uint16_t)new_ss_sel;
        c->seg_cache[EXEC_SEG_SS] = new_ss;
        c->seg_cache[EXEC_SEG_SS].sel = (uint16_t)new_ss_sel;
        c->gpr[EXEC_SP] = new_esp + (uint32_t)imm;
        c->cpl = target_cpl;
    } else {
        c->gpr[EXEC_SP] = esp;
    }
    c->seg[0] = (uint16_t)new_cs_sel;
    c->seg_cache[EXEC_SEG_CS] = new_cs;
    c->seg_cache[EXEC_SEG_CS].sel = (uint16_t)new_cs_sel;
    *out_ip = new_eip;
    return EXEC_OK;
}
