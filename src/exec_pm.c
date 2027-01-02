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
    if (idx != 0 && idx != 2 && idx != 3 && idx != 4) {
        return EXEC_ERR_UD;
    }
    c->cr[idx] = val & 0xFFFFFFFFULL;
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
        pm_write_u64_le(c, addr + 2, 4,
                        md->width == 2 ? (c->gdtr.base & 0x00FFFFFFULL) : c->gdtr.base);
        return c->step_err;
    case 1: /* SIDT m */
        pm_write_u64_le(c, addr, 2, c->idtr.limit);
        pm_write_u64_le(c, addr + 2, 4,
                        md->width == 2 ? (c->idtr.base & 0x00FFFFFFULL) : c->idtr.base);
        return c->step_err;
    case 2: /* LGDT m */
        lim = (uint16_t)pm_read_u64_le(c, addr, 2);
        base = pm_read_u64_le(c, addr + 2, 4);
        if (c->step_err != EXEC_OK) {
            return c->step_err;
        }
        if (md->width == 2) {
            base &= 0x00FFFFFFULL;
        }
        c->gdtr.limit = lim;
        c->gdtr.base = base;
        return EXEC_OK;
    case 3: /* LIDT m */
        lim = (uint16_t)pm_read_u64_le(c, addr, 2);
        base = pm_read_u64_le(c, addr + 2, 4);
        if (c->step_err != EXEC_OK) {
            return c->step_err;
        }
        if (md->width == 2) {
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
    default:
        return EXEC_ERR_UNSUPPORTED;
    }
}
