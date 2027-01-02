/*
 * Copyright (c) 2026 Hexminds Technology Co., Ltd.
 * SPDX-License-Identifier: Apache-2.0
 */

/* Internal execution engine module: exec_string.c (ADR-0324 M1 / TC-554). */

#include "exec_internal.h"

void exec_i_string(ExecCpu *c, const StepMode *md, uint8_t op) {
    int kind; /* 0 movs, 1 cmps, 2 stos, 3 lods, 4 scas */
    int w;
    int addr_w = md->addr_w;
    uint64_t amask = exec_i_width_mask(addr_w);
    int segmented = c->segmented && md->bits == 16;
    int src_seg = md->seg_override >= 0 ? md->seg_override : 1; /* DS slot */
    uint64_t si, di, count;
    int step;

    switch (op) {
    case 0xA4:
        kind = 0;
        w = 1;
        break;
    case 0xA5:
        kind = 0;
        w = md->width;
        break;
    case 0xA6:
        kind = 1;
        w = 1;
        break;
    case 0xA7:
        kind = 1;
        w = md->width;
        break;
    case 0xAA:
        kind = 2;
        w = 1;
        break;
    case 0xAB:
        kind = 2;
        w = md->width;
        break;
    case 0xAC:
        kind = 3;
        w = 1;
        break;
    case 0xAD:
        kind = 3;
        w = md->width;
        break;
    case 0xAE:
        kind = 4;
        w = 1;
        break;
    default: /* 0xAF */
        kind = 4;
        w = md->width;
        break;
    }

    si = exec_i_reg_get(c, EXEC_SI, addr_w);
    di = exec_i_reg_get(c, EXEC_DI, addr_w);
    count = exec_i_reg_get(c, EXEC_CX, addr_w);
    step = bit(c, EXEC_F_DF) ? -w : w;
    if (md->rep && count == 0) {
        return; /* zero count: no memory access, flags unchanged */
    }
    for (;;) {
        uint64_t a = 0, b = 0, v = 0;
        if (kind == 0 || kind == 1 || kind == 3) { /* source read (DS:SI) */
            a = segmented ? exec_i_mem_get_seg(c, src_seg, (uint16_t)si, w)
                          : exec_i_mem_get(c, si, w);
        }
        if (kind == 1 || kind == 4) { /* destination read (ES:DI) */
            b = segmented ? exec_i_mem_get_seg(c, 2, (uint16_t)di, w) : exec_i_mem_get(c, di, w);
        }
        if (c->step_err != EXEC_OK) {
            break;
        }
        if (kind == 0) { /* MOVS */
            if (segmented) {
                exec_i_mem_put_seg(c, 2, (uint16_t)di, w, a);
            } else {
                exec_i_mem_put(c, di, w, a);
            }
        } else if (kind == 2) { /* STOS */
            v = exec_i_reg_get(c, 0, w);
            if (segmented) {
                exec_i_mem_put_seg(c, 2, (uint16_t)di, w, v);
            } else {
                exec_i_mem_put(c, di, w, v);
            }
        }
        if (c->step_err != EXEC_OK) {
            break;
        }
        if (kind == 1) { /* CMPS */
            exec_i_sub_flags(c, a, b, a - b, w);
        } else if (kind == 3) { /* LODS */
            exec_i_reg_set(c, 0, w, a);
        } else if (kind == 4) { /* SCAS */
            v = exec_i_reg_get(c, 0, w);
            exec_i_sub_flags(c, v, b, v - b, w);
        }
        if (kind == 0 || kind == 1 || kind == 3) {
            si = (si + (uint64_t)step) & amask;
        }
        if (kind == 0 || kind == 1 || kind == 2 || kind == 4) {
            di = (di + (uint64_t)step) & amask;
        }
        if (!md->rep) {
            break;
        }
        count = (count - 1) & amask;
        if (count == 0) {
            break;
        }
        if (kind == 1 || kind == 4) {
            if (md->rep == 1 && !bit(c, EXEC_F_ZF)) {
                break; /* REPE/REPZ stops on mismatch */
            }
            if (md->rep == 2 && bit(c, EXEC_F_ZF)) {
                break; /* REPNE/REPNZ stops on match */
            }
        }
    }
    exec_i_reg_set(c, EXEC_SI, addr_w, si);
    exec_i_reg_set(c, EXEC_DI, addr_w, di);
    if (md->rep) {
        exec_i_reg_set(c, EXEC_CX, addr_w, count);
    }
}
