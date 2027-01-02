/*
 * Copyright (c) 2026 Hexminds Technology Co., Ltd.
 * SPDX-License-Identifier: Apache-2.0
 */

/* Internal execution engine module: exec.c (ADR-0324 M1 / TC-554). */

#include "exec_internal.h"

#include <string.h>

ExecResult exec_i_step_core(ExecCpu *cpu) {
    ExecCpu *c = cpu;
    uint64_t snap_gpr[EXEC_GPR_COUNT];
    uint16_t snap_seg[4];
    uint64_t snap_fs_base, snap_gs_base;
    uint64_t snap_flags;
    uint64_t snap_cr[5];
    ExecDescTable snap_gdtr, snap_idtr;
    ExecSegCache snap_ldtr, snap_tr, snap_seg_cache[6];
    uint8_t snap_cpl;
    uint64_t snap_ip = cpu->ip;
    bool snap_halted = cpu->halted;
    ExecResult r = EXEC_OK;
    uint64_t ip = cpu->ip;
    StepMode md;
    uint8_t op = 0;

#define NEED(n)                                                                                    \
    do {                                                                                           \
        if (!exec_i_image_ok(c, ip, (n))) {                                                        \
            r = EXEC_ERR_TRUNCATED;                                                                \
            goto done;                                                                             \
        }                                                                                          \
    } while (0)

#define FETCH8(v)                                                                                  \
    do {                                                                                           \
        (v) = exec_i_fetch_peek8(c, ip);                                                           \
        ip++;                                                                                      \
        if (md.bits == 16) {                                                                       \
            ip = (uint16_t)ip;                                                                     \
        }                                                                                          \
    } while (0)

#define DECODE_RM()                                                                                \
    do {                                                                                           \
        uint8_t mb_ = 0;                                                                           \
        NEED(1);                                                                                   \
        FETCH8(mb_);                                                                               \
        if (exec_i_decode_modrm(c, &ip, mb_, &md, &rm)) {                                          \
            r = EXEC_ERR_TRUNCATED;                                                                \
            goto done;                                                                             \
        }                                                                                          \
    } while (0)

/* Per-instruction CPU profile gate (ADR-0288 D4): a profile lacking the key
 * raises #UD through the shared fault path; no profile means no gate. */
#define GATE_FEAT(feat_bit)                                                                        \
    do {                                                                                           \
        if (cpu->profile && !cpu_feat_contains(cpu->profile->feat, (feat_bit))) {                  \
            uint64_t nip_ = 0;                                                                     \
            r = exec_i_raise_ud(c, snap_ip, &nip_);                                                \
            if (r == EXEC_ERR_FAULT) {                                                             \
                ip = nip_;                                                                         \
            }                                                                                      \
            goto done;                                                                             \
        }                                                                                          \
    } while (0)

    memset(&md, 0, sizeof md);
    md.bits = cpu->bits;
    md.addr_w = md.bits == 16 ? 2 : (md.bits == 32 ? 4 : 8);
    md.seg_override = -1;
    if (cpu->halted) {
        return EXEC_ERR_HALTED; /* halted enforcement in all modes (ADR-0285 D4) */
    }

    memcpy(snap_gpr, cpu->gpr, sizeof snap_gpr);
    memcpy(snap_seg, cpu->seg, sizeof snap_seg);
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

    /* CPU profile gate (ADR-0284 D3): the mode baseline key is required for
     * every whitelisted instruction; per-instruction keys are checked at
     * their arm through GATE_FEAT (ADR-0288 D4). Failure leaves state
     * untouched. */
    if (cpu->profile) {
        CpuFeat base =
            md.bits == 16 ? CPU_FEAT_I8086 : (md.bits == 32 ? CPU_FEAT_I386 : CPU_FEAT_X8664);
        if (!cpu_feat_contains(cpu->profile->feat, base)) {
            uint64_t nip = 0;
            r = exec_i_raise_ud(c, snap_ip, &nip);
            if (r == EXEC_ERR_FAULT) {
                ip = nip;
            }
            goto done;
        }
    }

    /* Prefixes exist only in 32/64-bit modes; 16-bit mode reads the opcode
     * directly (0x40..4x are INC/DEC there, and 0x66/0x67 are unsupported). */
    if (exec_i_page_active(cpu)) {
        uint64_t fetch_pa = 0;
        ExecResult pr = exec_i_page_walk(cpu, ip, false, true, &fetch_pa);
        if (pr != EXEC_OK) {
            r = pr;
            goto done;
        }
    }
    if (md.bits != 16) {
        for (;;) {
            uint8_t p;
            NEED(1);
            p = c->mem[c->wrap_64k ? (ip & 0xFFFF) : ip];
            if (p == 0x66) {
                ip++;
                md.width = 2;
                md.op66 = 1;
                continue;
            }
            if (cpu->bits == 64 && p >= 0x40 && p <= 0x4F) {
                ip++;
                md.rex = p;
                md.rex_w = (p & 8) != 0;
                md.rex_r = (p & 4) != 0;
                md.rex_x = (p & 2) != 0;
                md.rex_b = (p & 1) != 0;
                continue;
            }
            if (p == 0xF2 || p == 0xF3) {
                ip++;
                md.rep = (p == 0xF3) ? 1 : 2;
                continue;
            }
            if (p == 0x67) { /* ADR-0318 D1: idempotent address-size override */
                ip++;
                md.op67 = 1;
                md.addr_w = (md.bits == 32) ? 2 : 4;
                continue;
            }
            if (p == 0xF0) { /* LOCK (ADR-0290 D2) */
                ip++;
                md.lock = 1;
                continue;
            }
            if (cpu->bits == 64 && (p == 0x64 || p == 0x65)) { /* FS:/GS: (ADR-0316 D3) */
                ip++;
                md.seg_override = (p == 0x64) ? 4 : 5;
                continue;
            }
            break;
        }
        if (!md.width) {
            md.width = md.rex_w ? 8 : 4;
        }
        if (md.rex_w) {
            md.width = 8;
        }
    } else {
        md.width = 2;
        for (;;) {
            uint8_t p;
            int so = -1;
            NEED(1);
            p = exec_i_fetch_peek8(c, ip);
            if (p == 0xF2 || p == 0xF3) {
                ip++;
                ip = (uint16_t)ip;
                md.rep = (p == 0xF3) ? 1 : 2;
                continue;
            }
            if (p == 0xF0) { /* LOCK (ADR-0290 D2) */
                ip++;
                ip = (uint16_t)ip;
                md.lock = 1;
                continue;
            }
            if (p == 0x66) { /* BUG-097 (TC-561): 16-bit -> 32-bit operand-size override */
                ip++;
                ip = (uint16_t)ip;
                md.op66 = 1;
                md.width = 4;
                continue;
            }
            if (p == 0x67) { /* ADR-0318 D1: 16-bit -> 32-bit address override (i386) */
                ip++;
                ip = (uint16_t)ip;
                md.op67 = 1;
                md.addr_w = 4;
                continue;
            }
            if (cpu->segmented) {
                if (p == 0x26) {
                    so = 2; /* ES */
                } else if (p == 0x2E) {
                    so = 0; /* CS */
                } else if (p == 0x36) {
                    so = 3; /* SS */
                } else if (p == 0x3E) {
                    so = 1; /* DS */
                } else if (p == 0x64) {
                    so = EXEC_SEG_FS; /* FS: (ADR-0325 D4) */
                } else if (p == 0x65) {
                    so = EXEC_SEG_GS; /* GS: (ADR-0325 D4) */
                }
            }
            if (so < 0) {
                break;
            }
            ip++;
            ip = (uint16_t)ip;
            md.seg_override = so;
        }
    }
    md.stack_w = md.width == 2 ? 2 : (cpu->bits == 64 ? 8 : md.width);
    if (md.bits == 16 && md.op67 && cpu->profile &&
        !cpu_feat_contains(cpu->profile->feat, CPU_FEAT_I386)) {
        uint64_t nip = 0;
        r = exec_i_raise_ud(c, snap_ip, &nip);
        if (r == EXEC_ERR_FAULT) {
            ip = nip;
        }
        goto done;
    }
    NEED(1);
    FETCH8(op);
    if (md.rep != 0) {
        if (op == 0x90 && md.rep == 1 && !md.rex_b) {
            /* F3 90 without REX.B is PAUSE (ADR-0291 D2 rule 4). */
        } else if (op == 0x0F && (md.rep == 1 || md.rep == 2)) {
            /* F3 0F B8/BC/BD (ADR-0292 D3); F2/F3 0F 38 (ADR-0293 D3/D4). */
        } else {
            switch (op) {
            case 0x6C:
            case 0x6D:
            case 0x6E:
            case 0x6F:
            case 0xA4:
            case 0xA5:
            case 0xA6:
            case 0xA7:
            case 0xAA:
            case 0xAB:
            case 0xAC:
            case 0xAD:
            case 0xAE:
            case 0xAF:
                break; /* REP is only defined for the string instructions */
            default:
                r = EXEC_ERR_UNSUPPORTED;
                goto done;
            }
        }
    }
    if (md.lock && !exec_i_lock_opcode_allowed(op)) {
        r = EXEC_ERR_UNSUPPORTED; /* non-lockable opcode (ADR-0290 D2 rule 4) */
        goto done;
    }

    switch (op) {
    case 0xA0:
    case 0xA1:
    case 0xA2:
    case 0xA3: { /* MOV AL/rAX, moffs and MOV moffs, AL/rAX */
        int aw = md.addr_w;
        int w = (op == 0xA0 || op == 0xA2) ? 1 : md.width;
        uint64_t addr;
        NEED(aw);
        addr = exec_i_fetch_le(c, &ip, aw, md.bits);
        if (c->segmented && md.bits == 16) {
            int seg_idx = md.seg_override >= 0 ? md.seg_override : 1; /* DS */
            if (aw == 4 && (addr >= 0x10000ULL || (uint64_t)w > 0x10000ULL - addr)) {
                r = EXEC_ERR_MEM_RANGE;
                goto done;
            }
            if (op == 0xA0 || op == 0xA1) {
                exec_i_reg_set(cpu, 0, w, exec_i_mem_get_seg(c, seg_idx, (uint16_t)addr, w));
            } else {
                exec_i_mem_put_seg(c, seg_idx, (uint16_t)addr, w, exec_i_reg_get(cpu, 0, w));
            }
        } else {
            if (md.bits == 64 && md.seg_override == 4) {
                addr += c->fs_base;
            } else if (md.bits == 64 && md.seg_override == 5) {
                addr += c->gs_base;
            }
            if (op == 0xA0 || op == 0xA1) {
                exec_i_reg_set(cpu, 0, w, exec_i_mem_get(c, addr, w));
            } else {
                exec_i_mem_put(c, addr, w, exec_i_reg_get(cpu, 0, w));
            }
        }
        break;
    }

    case 0xA4:
    case 0xA5:
    case 0xA6:
    case 0xA7:
    case 0xAA:
    case 0xAB:
    case 0xAC:
    case 0xAD:
    case 0xAE:
    case 0xAF: /* MOVS/CMPS/STOS/LODS/SCAS with optional REP */
        exec_i_string(cpu, &md, op);
        break;

    case 0xFC: /* CLD */
        exec_i_set_flag(cpu, EXEC_F_DF, 0);
        break;
    case 0xFD: /* STD */
        exec_i_set_flag(cpu, EXEC_F_DF, 1);
        break;

    case 0x90:
    case 0x91:
    case 0x92:
    case 0x93:
    case 0x94:
    case 0x95:
    case 0x96:
    case 0x97: { /* PAUSE (F3 90) / NOP (90 without REX.B) / XCHG rAX, r16/32/64 */
        int reg = (op & 7) | (md.rex_b ? 8 : 0);
        if (op == 0x90 && md.rep == 1 && !md.rex_b) {
            GATE_FEAT(CPU_FEAT_SSE2);
            break; /* PAUSE no-op hint (ADR-0291 D2 rule 4) */
        }
        if (reg != 0) {
            uint64_t a = exec_i_reg_get(cpu, 0, md.width);
            uint64_t b = exec_i_reg_get(cpu, reg, md.width);
            exec_i_reg_set(cpu, 0, md.width, b);
            exec_i_reg_set(cpu, reg, md.width, a);
        }
        break;
    }

    case 0x86:
    case 0x87: { /* XCHG r/m, r (ADR-0287 D1) */
        int w = op == 0x86 ? 1 : md.width;
        ModRM rm;
        uint64_t a, b;
        DECODE_RM();
        if (md.lock && rm.mod == 3) {
            r = EXEC_ERR_UNSUPPORTED; /* LOCK requires a memory destination */
            goto done;
        }
        a = exec_i_rm_get(cpu, &rm, w, md.rex);
        b = exec_i_op_get(cpu, rm.reg, w, md.rex);
        exec_i_rm_put(cpu, &rm, w, md.rex, b);
        exec_i_op_set(cpu, rm.reg, w, md.rex, a);
        break;
    }

    case 0xF4: /* HLT */
        cpu->halted = true;
        break;

    case 0xB0:
    case 0xB1:
    case 0xB2:
    case 0xB3:
    case 0xB4:
    case 0xB5:
    case 0xB6:
    case 0xB7: {
        uint64_t v;
        NEED(1);
        v = exec_i_fetch_le(c, &ip, 1, md.bits);
        exec_i_op_set(cpu, (op & 7) | (md.rex_b ? 8 : 0), 1, md.rex, v);
        break;
    }
    case 0xB8:
    case 0xB9:
    case 0xBA:
    case 0xBB:
    case 0xBC:
    case 0xBD:
    case 0xBE:
    case 0xBF: {
        int nb = md.width == 8 ? 8 : md.width == 2 ? 2 : 4;
        uint64_t v;
        NEED(nb);
        v = exec_i_fetch_le(c, &ip, nb, md.bits);
        exec_i_reg_set(cpu, (op & 7) | (md.rex_b ? 8 : 0), md.width, v);
        break;
    }

    case 0x88:
    case 0x8A:
    case 0x89:
    case 0x8B: {
        int width8 = (op & 1) == 0;
        int w = width8 ? 1 : md.width;
        int to_rm = (op & 2) == 0;
        ModRM rm;
        DECODE_RM();
        if (to_rm) {
            exec_i_rm_put(cpu, &rm, w, md.rex, exec_i_op_get(c, rm.reg, w, md.rex));
        } else {
            exec_i_op_set(cpu, rm.reg, w, md.rex, exec_i_rm_get(c, &rm, w, md.rex));
        }
        break;
    }

    case 0xC6:
    case 0xC7: {
        int width8 = op == 0xC6;
        int w = width8 ? 1 : md.width;
        int nb = width8 ? 1 : (md.width == 2 ? 2 : 4);
        ModRM rm;
        uint64_t v;
        DECODE_RM();
        if (rm.reg != 0) {
            r = EXEC_ERR_UNSUPPORTED;
            goto done;
        }
        NEED(nb);
        v = exec_i_fetch_le(c, &ip, nb, md.bits);
        if (!width8 && md.width == 8) {
            v = exec_i_sign_extend(v, 4);
        }
        exec_i_rm_put(cpu, &rm, w, md.rex, v);
        break;
    }

    case 0x00:
    case 0x01:
    case 0x02:
    case 0x03:
    case 0x04:
    case 0x05:
    case 0x10:
    case 0x11:
    case 0x12:
    case 0x13:
    case 0x14:
    case 0x15:
    case 0x18:
    case 0x19:
    case 0x1A:
    case 0x1B:
    case 0x1C:
    case 0x1D:
    case 0x28:
    case 0x29:
    case 0x2A:
    case 0x2B:
    case 0x2C:
    case 0x2D:
    case 0x38:
    case 0x39:
    case 0x3A:
    case 0x3B:
    case 0x3C:
    case 0x3D: { /* ADD/ADC/SBB/SUB/CMP r/m, r; r, r/m; accumulator, imm */
        int width8 = (op & 1) == 0;
        int imm = (op & 4) != 0;
        int to_rm = (op & 2) == 0;
        int family = op & 0xF8; /* 00 ADD, 10 ADC, 18 SBB, 28 SUB, 38 CMP */
        int kind = family == 0x00   ? 0
                   : family == 0x10 ? 1
                   : family == 0x18 ? 2
                   : family == 0x28 ? 3
                                    : 4;
        int w = width8 ? 1 : md.width;
        ModRM rm;
        uint64_t a, b, out;
        int carry;

        memset(&rm, 0, sizeof rm);
        if (imm) {
            int nb = width8 ? 1 : (md.width == 2 ? 2 : 4);
            uint64_t v;
            NEED(nb);
            v = exec_i_fetch_le(c, &ip, nb, md.bits);
            b = width8 ? v : (md.width == 8 ? exec_i_sign_extend(v, 4) : v);
            a = exec_i_reg_get(c, 0, w);
            rm.mod = 3;
            rm.reg = 0;
        } else {
            DECODE_RM();
            if (md.lock && rm.mod == 3) {
                r = EXEC_ERR_UNSUPPORTED; /* LOCK requires a memory destination */
                goto done;
            }
            a = to_rm ? exec_i_rm_get(c, &rm, w, md.rex) : exec_i_op_get(c, rm.reg, w, md.rex);
            b = to_rm ? exec_i_op_get(c, rm.reg, w, md.rex) : exec_i_rm_get(c, &rm, w, md.rex);
        }
        if (kind == 0 || kind == 1) {
            carry = kind == 1 ? bit(cpu, EXEC_F_CF) : 0;
            out = a + b + (uint64_t)carry;
            exec_i_add_flags_carry(cpu, a, b, w, carry);
        } else {
            carry = kind == 2 ? bit(cpu, EXEC_F_CF) : 0;
            out = a - b - (uint64_t)carry;
            exec_i_sub_flags_carry(cpu, a, b, w, carry);
        }
        if (kind != 4) {
            if (imm) {
                exec_i_reg_set(cpu, 0, w, out);
            } else if (to_rm) {
                exec_i_rm_put(cpu, &rm, w, md.rex, out);
            } else {
                exec_i_op_set(cpu, rm.reg, w, md.rex, out);
            }
        }
        break;
    }

    case 0x08:
    case 0x09:
    case 0x0A:
    case 0x0B:
    case 0x20:
    case 0x21:
    case 0x22:
    case 0x23:
    case 0x30:
    case 0x31:
    case 0x32:
    case 0x33: { /* OR/AND/XOR r/m, r and r, r/m (ADR-0286 D2) */
        int width8 = (op & 1) == 0;
        int to_rm = (op & 2) == 0;
        int w = width8 ? 1 : md.width;
        int family = op & 0xF8; /* 0x08 OR, 0x20 AND, 0x30 XOR */
        ModRM rm;
        uint64_t a, b, out;
        DECODE_RM();
        if (md.lock && rm.mod == 3) {
            r = EXEC_ERR_UNSUPPORTED; /* LOCK requires a memory destination */
            goto done;
        }
        if (to_rm) {
            a = exec_i_rm_get(c, &rm, w, md.rex);
            b = exec_i_op_get(c, rm.reg, w, md.rex);
        } else {
            a = exec_i_op_get(c, rm.reg, w, md.rex);
            b = exec_i_rm_get(c, &rm, w, md.rex);
        }
        out = family == 0x08 ? (a | b) : family == 0x20 ? (a & b) : (a ^ b);
        exec_i_logic_flags(c, out, w);
        if (to_rm) {
            exec_i_rm_put(c, &rm, w, md.rex, out);
        } else {
            exec_i_op_set(c, rm.reg, w, md.rex, out);
        }
        break;
    }

    case 0x0C:
    case 0x0D:
    case 0x24:
    case 0x25:
    case 0x34:
    case 0x35: { /* OR/AND/XOR AL|AX|EAX|RAX, imm (ADR-0286 D2) */
        int width8 = (op & 1) == 0;
        int w = width8 ? 1 : md.width;
        int family = op & 0xF8; /* 0x08 OR, 0x20 AND, 0x30 XOR */
        int nb = width8 ? 1 : (md.width == 2 ? 2 : 4);
        uint64_t a, b, out;
        NEED(nb);
        b = exec_i_fetch_le(c, &ip, nb, md.bits);
        if (!width8 && md.width == 8) {
            b = exec_i_sign_extend(b, 4);
        }
        a = exec_i_reg_get(c, 0, w);
        out = family == 0x08 ? (a | b) : family == 0x20 ? (a & b) : (a ^ b);
        exec_i_logic_flags(c, out, w);
        exec_i_reg_set(c, 0, w, out);
        break;
    }

    case 0x80:
    case 0x81:
    case 0x82:
    case 0x83: { /* group 1: ADD/OR/ADC/SBB/AND/SUB/XOR/CMP r/m, imm */
        int w = (op == 0x80 || op == 0x82) ? 1 : md.width;
        ModRM rm;
        uint64_t a, b, out;
        int nb, carry;
        if (op == 0x82 && md.bits == 64) {
            r = EXEC_ERR_UNSUPPORTED; /* 0x82 invalid in 64-bit mode (ADR-0322 D1) */
            goto done;
        }
        DECODE_RM();
        if (rm.reg > 7) {
            r = EXEC_ERR_UNSUPPORTED; /* REX.R on opcode-extension group */
            goto done;
        }
        if (md.lock && (rm.reg == 7 || rm.mod == 3)) {
            r = EXEC_ERR_UNSUPPORTED; /* CMP (/7) and registers are not lockable */
            goto done;
        }
        nb = (op == 0x80 || op == 0x82 || op == 0x83) ? 1 : (md.width == 2 ? 2 : 4);
        NEED(nb);
        b = exec_i_fetch_le(c, &ip, nb, md.bits);
        if (op == 0x83) {
            b = exec_i_sign_extend(b, 1) & exec_i_width_mask(w);
        } else if (op == 0x81 && md.width == 8) {
            b = exec_i_sign_extend(b, 4);
        }
        a = exec_i_rm_get(c, &rm, w, md.rex);
        if (rm.reg == 0 || rm.reg == 2) {
            carry = rm.reg == 2 ? bit(cpu, EXEC_F_CF) : 0;
            out = a + b + (uint64_t)carry;
            exec_i_add_flags_carry(cpu, a, b, w, carry);
        } else if (rm.reg == 3 || rm.reg == 5 || rm.reg == 7) {
            carry = rm.reg == 3 ? bit(cpu, EXEC_F_CF) : 0;
            out = a - b - (uint64_t)carry;
            exec_i_sub_flags_carry(cpu, a, b, w, carry);
        } else {
            out = rm.reg == 1 ? (a | b) : rm.reg == 4 ? (a & b) : (a ^ b);
            exec_i_logic_flags(cpu, out, w);
        }
        if (rm.reg != 7) {
            exec_i_rm_put(cpu, &rm, w, md.rex, out);
        }
        break;
    }

    case 0x84:
    case 0x85: { /* TEST r/m, r (ADR-0286 D2) */
        int w = op == 0x84 ? 1 : md.width;
        ModRM rm;
        uint64_t a, b;
        DECODE_RM();
        a = exec_i_rm_get(c, &rm, w, md.rex);
        b = exec_i_op_get(c, rm.reg, w, md.rex);
        exec_i_logic_flags(c, a & b, w);
        break;
    }

    case 0x8D: { /* LEA r, m (ADR-0286 D2 rule 5) */
        ModRM rm;
        DECODE_RM();
        if (rm.mod == 3) {
            r = EXEC_ERR_UNSUPPORTED; /* register form is not LEA */
            goto done;
        }
        exec_i_reg_set(c, rm.reg, md.width, rm.addr);
        break;
    }

    case 0xA8:
    case 0xA9: { /* TEST AL|AX|EAX|RAX, imm (ADR-0286 D2) */
        int width8 = op == 0xA8;
        int w = width8 ? 1 : md.width;
        int nb = width8 ? 1 : (md.width == 2 ? 2 : 4);
        uint64_t b;
        NEED(nb);
        b = exec_i_fetch_le(c, &ip, nb, md.bits);
        if (!width8 && md.width == 8) {
            b = exec_i_sign_extend(b, 4);
        }
        exec_i_logic_flags(c, exec_i_reg_get(c, 0, w) & b, w);
        break;
    }

    case 0xC0:
    case 0xC1:
    case 0xD0:
    case 0xD1:
    case 0xD2:
    case 0xD3: { /* ROL /0, ROR /1, RCL /2, RCR /3, SHL /4, SHR /5, SAR /7 */
        int width8 = (op & 1) == 0;
        int w = width8 ? 1 : md.width;
        int from_imm = op <= 0xC1;
        int from_cl = op >= 0xD2;
        ModRM rm;
        uint64_t a, out;
        int count;
        DECODE_RM();
        if (rm.reg > 7 || rm.reg == 6) {
            r = EXEC_ERR_UNSUPPORTED; /* REX.R or undefined /6 */
            goto done;
        }
        if (from_imm) {
            NEED(1);
            count = (int)exec_i_fetch_le(c, &ip, 1, md.bits);
        } else if (from_cl) {
            count = (int)(exec_i_reg_get(c, EXEC_CX, 1) & 0xFFu);
        } else {
            count = 1;
        }
        a = exec_i_rm_get(c, &rm, w, md.rex);
        count &= (w == 8) ? 0x3F : 0x1F;
        if (rm.reg <= 3) { /* rotates (ADR-0287 D2) */
            /* Intel SDM Vol. 2B: RCL/RCR mod (size + 1); ROL/ROR mod size. */
            count %= (rm.reg >= 2) ? (w * 8 + 1) : (w * 8);
            if (count == 0) {
                break; /* masked/reduced count 0: value and flags unchanged */
            }
            out = exec_i_rotate_flags(cpu, rm.reg, a, count, w);
            exec_i_rm_put(cpu, &rm, w, md.rex, out);
            break;
        }
        if (count == 0) {
            break; /* masked count 0: value and flags unchanged */
        }
        out = exec_i_shift_flags(cpu, rm.reg == 4 ? 0 : rm.reg == 5 ? 1 : 2, a, count, w);
        exec_i_rm_put(cpu, &rm, w, md.rex, out);
        break;
    }

    case 0xF6:
    case 0xF7: { /* TEST /0,/1; NOT /2; NEG /3; MUL /4; IMUL /5; DIV /6; IDIV /7 */
        int width8 = op == 0xF6;
        int w = width8 ? 1 : md.width;
        ModRM rm;
        uint64_t a, out;
        DECODE_RM();
        if (rm.reg > 7) {
            r = EXEC_ERR_UNSUPPORTED; /* REX.R on opcode-extension group */
            goto done;
        }
        if (md.lock && (rm.reg < 2 || rm.reg > 3 || rm.mod == 3)) {
            r = EXEC_ERR_UNSUPPORTED; /* only NOT/NEG memory forms are lockable */
            goto done;
        }
        if (rm.reg <= 1) { /* TEST r/m, imm */
            int nb = width8 ? 1 : (md.width == 2 ? 2 : 4);
            uint64_t b;
            NEED(nb);
            b = exec_i_fetch_le(c, &ip, nb, md.bits);
            if (!width8 && md.width == 8) {
                b = exec_i_sign_extend(b, 4);
            }
            exec_i_logic_flags(c, exec_i_rm_get(c, &rm, w, md.rex) & b, w);
            break;
        }
        a = exec_i_rm_get(c, &rm, w, md.rex);
        if (rm.reg == 2) { /* NOT */
            out = ~a;
            exec_i_rm_put(c, &rm, w, md.rex, out);
            break;
        }
        if (rm.reg == 3) { /* NEG: flags as SUB 0 - operand, CF = (operand != 0) */
            out = (uint64_t)0 - a;
            exec_i_sub_flags(cpu, 0, a, out, w);
            exec_i_set_flag(cpu, EXEC_F_CF, (a & exec_i_width_mask(w)) != 0);
            exec_i_rm_put(c, &rm, w, md.rex, out);
            break;
        }
        if (cpu->step_err != EXEC_OK) {
            goto done; /* operand read failed: error takes precedence */
        }
        if (rm.reg == 4 || rm.reg == 5) { /* MUL /4, IMUL /5 */
            uint64_t lo = 0, hi = 0;
            int is_signed = rm.reg == 5;
            uint64_t expect_hi;
            if (w == 1) {
                uint64_t acc = exec_i_op_get(cpu, 0, 1, 0); /* AL */
                if (is_signed) {
                    int32_t p = (int32_t)(int8_t)acc * (int32_t)(int8_t)(a & 0xFF);
                    uint32_t u = (uint32_t)p & 0xFFFFu;
                    lo = u & 0xFFu;
                    hi = (u >> 8) & 0xFFu;
                } else {
                    uint64_t p = acc * (a & 0xFFu);
                    lo = p & 0xFFu;
                    hi = (p >> 8) & 0xFFu;
                }
                exec_i_reg_set(cpu, 0, 2, (lo & 0xFFu) | ((hi & 0xFFu) << 8));
            } else if (w == 2) {
                uint64_t acc = exec_i_reg_get(cpu, 0, 2);
                if (is_signed) {
                    int32_t p = (int32_t)(int16_t)acc * (int32_t)(int16_t)(a & 0xFFFFu);
                    uint32_t u = (uint32_t)p;
                    lo = u & 0xFFFFu;
                    hi = (u >> 16) & 0xFFFFu;
                } else {
                    uint64_t p = acc * (a & 0xFFFFu);
                    lo = p & 0xFFFFu;
                    hi = (p >> 16) & 0xFFFFu;
                }
                exec_i_reg_set(cpu, 0, 2, lo);
                exec_i_reg_set(cpu, EXEC_DX, 2, hi);
            } else if (w == 4) {
                uint64_t acc = exec_i_reg_get(cpu, 0, 4);
                if (is_signed) {
                    int64_t p = (int64_t)(int32_t)acc * (int64_t)(int32_t)(a & 0xFFFFFFFFu);
                    uint64_t u = (uint64_t)p;
                    lo = u & 0xFFFFFFFFULL;
                    hi = u >> 32;
                } else {
                    uint64_t p = acc * (a & 0xFFFFFFFFULL);
                    lo = p & 0xFFFFFFFFULL;
                    hi = p >> 32;
                }
                exec_i_reg_set(cpu, 0, 4, lo);
                exec_i_reg_set(cpu, EXEC_DX, 4, hi);
            } else {
                uint64_t acc = exec_i_reg_get(cpu, 0, 8);
                if (is_signed) {
                    exec_i_mul_s64(acc, a, &hi, &lo);
                } else {
                    exec_i_mul_u64(acc, a, &hi, &lo);
                }
                exec_i_reg_set(cpu, 0, 8, lo);
                exec_i_reg_set(cpu, EXEC_DX, 8, hi);
            }
            if (is_signed) {
                expect_hi = (lo & (1ULL << (w * 8 - 1))) ? exec_i_width_mask(w) : 0;
                exec_i_set_flag(cpu, EXEC_F_CF, hi != expect_hi);
                exec_i_set_flag(cpu, EXEC_F_OF, hi != expect_hi);
            } else {
                exec_i_set_flag(cpu, EXEC_F_CF, hi != 0);
                exec_i_set_flag(cpu, EXEC_F_OF, hi != 0);
            }
            break;
        }
        /* DIV /6 and IDIV /7 (ADR-0287 D1): #DE on zero divisor or overflow. */
        {
            int is_signed = rm.reg == 7;
            int bad = 0;
            uint64_t q = 0, rem = 0;
            if (w == 1) {
                uint64_t ax = exec_i_reg_get(cpu, 0, 2);
                if (is_signed) {
                    int32_t num = (int16_t)ax;
                    int32_t den = (int8_t)(a & 0xFF);
                    if (den == 0) {
                        bad = 1;
                    } else {
                        int32_t qq = num / den;
                        int32_t rr = num % den;
                        if (qq < -128 || qq > 127) {
                            bad = 1;
                        } else {
                            q = (uint64_t)qq & 0xFF;
                            rem = (uint64_t)rr & 0xFF;
                        }
                    }
                } else {
                    uint64_t den = a & 0xFF;
                    if (den == 0) {
                        bad = 1;
                    } else {
                        q = ax / den;
                        rem = ax % den;
                        if (q > 0xFF) {
                            bad = 1;
                        }
                    }
                }
                if (!bad) {
                    exec_i_reg_set(cpu, 0, 2, (q & 0xFF) | ((rem & 0xFF) << 8));
                }
            } else if (w == 2) {
                uint64_t dividend =
                    (exec_i_reg_get(cpu, EXEC_DX, 2) << 16) | exec_i_reg_get(cpu, 0, 2);
                if (is_signed) {
                    int64_t num = (int32_t)dividend;
                    int64_t den = (int16_t)(a & 0xFFFF);
                    if (den == 0) {
                        bad = 1;
                    } else {
                        int64_t qq = num / den;
                        int64_t rr = num % den;
                        if (qq < -32768 || qq > 32767) {
                            bad = 1;
                        } else {
                            q = (uint64_t)qq & 0xFFFF;
                            rem = (uint64_t)rr & 0xFFFF;
                        }
                    }
                } else {
                    uint64_t den = a & 0xFFFF;
                    if (den == 0) {
                        bad = 1;
                    } else {
                        q = dividend / den;
                        rem = dividend % den;
                        if (q > 0xFFFF) {
                            bad = 1;
                        }
                    }
                }
                if (!bad) {
                    exec_i_reg_set(cpu, 0, 2, q);
                    exec_i_reg_set(cpu, EXEC_DX, 2, rem);
                }
            } else if (w == 4) {
                uint64_t dividend =
                    (exec_i_reg_get(cpu, EXEC_DX, 4) << 32) | exec_i_reg_get(cpu, 0, 4);
                if (is_signed) {
                    int64_t num = (int64_t)dividend;
                    int64_t den = (int32_t)(uint32_t)a;
                    if (den == 0) {
                        bad = 1;
                    } else if (num == INT64_MIN && den == -1) {
                        bad = 1; /* avoid signed division overflow UB */
                    } else {
                        int64_t qq = num / den;
                        int64_t rr = num % den;
                        if (qq < INT32_MIN || qq > INT32_MAX) {
                            bad = 1;
                        } else {
                            q = (uint64_t)qq & 0xFFFFFFFFULL;
                            rem = (uint64_t)rr & 0xFFFFFFFFULL;
                        }
                    }
                } else {
                    uint64_t den = a & 0xFFFFFFFFULL;
                    if (den == 0) {
                        bad = 1;
                    } else {
                        q = dividend / den;
                        rem = dividend % den;
                        if (q > 0xFFFFFFFFULL) {
                            bad = 1;
                        }
                    }
                }
                if (!bad) {
                    exec_i_reg_set(cpu, 0, 4, q);
                    exec_i_reg_set(cpu, EXEC_DX, 4, rem);
                }
            } else { /* w == 8 */
                uint64_t lo = exec_i_reg_get(cpu, 0, 8), hi = exec_i_reg_get(cpu, EXEC_DX, 8);
                if (is_signed) {
                    if (!exec_i_div_s128_s64(hi, lo, a, &q, &rem)) {
                        bad = 1;
                    }
                } else {
                    if (!exec_i_div_u128_u64(hi, lo, a, &q, &rem)) {
                        bad = 1;
                    }
                }
                if (!bad) {
                    exec_i_reg_set(cpu, 0, 8, q);
                    exec_i_reg_set(cpu, EXEC_DX, 8, rem);
                }
            }
            if (bad) {
                uint64_t nip = 0;
                r = exec_i_raise_fault(cpu, 0, snap_ip, &nip, EXEC_ERR_DIVIDE);
                if (r == EXEC_ERR_FAULT) {
                    ip = nip;
                }
                goto done;
            }
            break;
        }
    }

    /* INC/DEC r16/r32 short forms: 40..4F. In 64-bit mode these bytes are REX
     * prefixes consumed before the opcode fetch, so this arm cannot be reached. */
    case 0x40:
    case 0x41:
    case 0x42:
    case 0x43:
    case 0x44:
    case 0x45:
    case 0x46:
    case 0x47:
    case 0x48:
    case 0x49:
    case 0x4A:
    case 0x4B:
    case 0x4C:
    case 0x4D:
    case 0x4E:
    case 0x4F: {
        int w = md.bits == 16 ? 2 : 4;
        int inc = (op & 8) == 0, idx = op & 7;
        uint64_t a, out, cf;
        if (md.bits == 64) {
            r = EXEC_ERR_UNSUPPORTED;
            goto done;
        }
        a = exec_i_reg_get(c, idx, w);
        cf = cpu->flags & (1u << EXEC_F_CF);
        out = inc ? a + 1 : a - 1;
        if (inc) {
            exec_i_add_flags(cpu, a, 1, out, w);
        } else {
            exec_i_sub_flags(cpu, a, 1, out, w);
        }
        cpu->flags = (uint16_t)((cpu->flags & ~(1u << EXEC_F_CF)) | cf);
        exec_i_reg_set(cpu, idx, w, out);
        break;
    }
    case 0xFE:
    case 0xFF: {
        int width8 = op == 0xFE;
        int w = width8 ? 1 : md.width;
        ModRM rm;
        uint64_t a, out, cf;
        DECODE_RM();
        if (rm.reg > 1) {
            int sp_w, ew;
            uint64_t step, sp, target;
            if (width8 || md.lock) {
                r = EXEC_ERR_UNSUPPORTED;
                goto done;
            }
            ew = md.stack_w == 8 ? 8 : md.width;
            sp_w = md.bits == 16 ? 2 : (md.bits == 32 ? 4 : 8);
            step = (uint64_t)md.stack_w;
            if (rm.reg == 2) { /* CALL r/m (ADR-0317 D1) */
                target = exec_i_rm_get(c, &rm, ew, md.rex);
                sp = exec_i_reg_get(c, EXEC_SP, sp_w) - step;
                exec_i_stack_put(cpu, &md, sp, md.stack_w, ip);
                exec_i_reg_set(cpu, EXEC_SP, sp_w, sp);
                ip = target & exec_i_width_mask(ew);
                break;
            }
            if (rm.reg == 4) { /* JMP r/m (ADR-0317 D1) */
                target = exec_i_rm_get(c, &rm, ew, md.rex);
                ip = target & exec_i_width_mask(ew);
                break;
            }
            if (rm.reg == 6) { /* PUSH r/m (ADR-0317 D1) */
                a = exec_i_rm_get(c, &rm, ew, md.rex);
                sp = exec_i_reg_get(c, EXEC_SP, sp_w) - step;
                exec_i_stack_put(cpu, &md, sp, md.stack_w, a);
                exec_i_reg_set(cpu, EXEC_SP, sp_w, sp);
                break;
            }
            if (rm.reg == 3 || rm.reg == 5) { /* far CALL/JMP m16:16 (ADR-0319 D3) */
                uint64_t new_ip, new_cs;
                if (!(c->segmented && md.bits == 16) || rm.mod == 3) {
                    r = EXEC_ERR_UNSUPPORTED;
                    goto done;
                }
                if (rm.addr_w == 4 && rm.addr > 0xFFFCULL) {
                    r = EXEC_ERR_MEM_RANGE;
                    goto done;
                }
                new_ip = exec_i_mem_get_seg(c, rm.seg, (uint16_t)rm.addr, 2);
                new_cs = exec_i_mem_get_seg(c, rm.seg, (uint16_t)(rm.addr + 2), 2);
                if (c->step_err != EXEC_OK) {
                    r = c->step_err;
                    goto done;
                }
                if (rm.reg == 3) {
                    uint64_t cur_sp = exec_i_reg_get(c, EXEC_SP, 2);
                    uint16_t sp1 = (uint16_t)(cur_sp - 2);
                    uint16_t sp2 = (uint16_t)(cur_sp - 4);
                    exec_i_stack_put(cpu, &md, sp1, 2, c->seg[0]);
                    exec_i_stack_put(cpu, &md, sp2, 2, (uint16_t)ip);
                    exec_i_reg_set(cpu, EXEC_SP, 2, sp2);
                }
                c->seg[0] = (uint16_t)new_cs;
                ip = (uint16_t)new_ip;
                break;
            }
            r = EXEC_ERR_UNSUPPORTED; /* FF /7 or REX.R */
            goto done;
        }
        if (md.lock && rm.mod == 3) {
            r = EXEC_ERR_UNSUPPORTED; /* LOCK requires a memory destination */
            goto done;
        }
        a = exec_i_rm_get(c, &rm, w, md.rex);
        out = rm.reg == 0 ? a + 1 : a - 1;
        cf = cpu->flags & (1u << EXEC_F_CF);
        if (rm.reg == 0) {
            exec_i_add_flags(cpu, a, 1, out, w);
        } else {
            exec_i_sub_flags(cpu, a, 1, out, w);
        }
        cpu->flags = (uint16_t)((cpu->flags & ~(1u << EXEC_F_CF)) | cf);
        exec_i_rm_put(cpu, &rm, w, md.rex, out);
        break;
    }

    case 0x8F: { /* POP r/m (ADR-0317 D2): /0 only, post-increment SP for EA */
        uint8_t mb;
        uint64_t rm_ip, sp, step, val;
        int sp_w = md.bits == 16 ? 2 : (md.bits == 32 ? 4 : 8);
        int dst_w = md.stack_w == 8 ? 8 : md.width;
        ModRM rm;
        if (md.lock) {
            r = EXEC_ERR_UNSUPPORTED;
            goto done;
        }
        NEED(1);
        FETCH8(mb);
        if (((mb >> 3) & 7) != 0 || md.rex_r) {
            r = EXEC_ERR_UNSUPPORTED;
            goto done;
        }
        rm_ip = ip;
        if (exec_i_decode_modrm(c, &ip, mb, &md, &rm)) {
            r = EXEC_ERR_TRUNCATED;
            goto done;
        }
        step = (uint64_t)md.stack_w;
        sp = exec_i_reg_get(c, EXEC_SP, sp_w);
        val = exec_i_stack_get(cpu, &md, sp, md.stack_w);
        exec_i_reg_set(cpu, EXEC_SP, sp_w, sp + step);
        if (rm.mod != 3) {
            uint64_t tmp_ip = rm_ip;
            if (exec_i_decode_modrm(c, &tmp_ip, mb, &md, &rm)) {
                r = EXEC_ERR_TRUNCATED;
                goto done;
            }
        }
        exec_i_rm_put(cpu, &rm, dst_w, md.rex, val);
        break;
    }

    case 0x63: { /* MOVSXD (ADR-0317 D3): 64-bit mode only */
        ModRM rm;
        int src_w;
        uint64_t v;
        if (md.bits != 64 || md.lock) {
            r = EXEC_ERR_UNSUPPORTED;
            goto done;
        }
        DECODE_RM();
        src_w = md.width == 8 ? 4 : md.width;
        v = exec_i_rm_get(cpu, &rm, src_w, md.rex);
        if (md.width == 8) {
            v = exec_i_sign_extend(v, 4);
        }
        exec_i_op_set(cpu, rm.reg, md.width, md.rex, v);
        break;
    }

    case 0x6C:
    case 0x6D:
    case 0x6E:
    case 0x6F: { /* INSB/INSW/INSD/OUTSB/OUTSW/OUTSD (ADR-0320 D2) */
        int is_out = (op & 2) != 0;
        int width8 = (op & 1) == 0;
        int w = width8 ? 1 : (((md.bits == 16) != (md.op66 != 0)) ? 2 : 4);
        int addr_w = md.addr_w;
        uint64_t amask = exec_i_width_mask(addr_w);
        int segmented = c->segmented && md.bits == 16;
        int src_seg = md.seg_override >= 0 ? md.seg_override : 1; /* DS slot */
        uint16_t port = (uint16_t)(exec_i_reg_get(c, EXEC_DX, 2) & 0xFFFFu);
        uint64_t si = exec_i_reg_get(c, EXEC_SI, addr_w);
        uint64_t di = exec_i_reg_get(c, EXEC_DI, addr_w);
        uint64_t count = exec_i_reg_get(c, EXEC_CX, addr_w);
        int step = bit(c, EXEC_F_DF) ? -w : w;

        GATE_FEAT(CPU_FEAT_I80186);
        if (md.rep && count == 0) {
            break; /* zero count: no memory access or port callback */
        }
        for (;;) {
            if (is_out) {
                uint64_t v = segmented ? exec_i_mem_get_seg(c, src_seg, (uint16_t)si, w)
                                       : exec_i_mem_get(c, si, w);
                if (c->step_err != EXEC_OK) {
                    r = c->step_err;
                    goto done;
                }
                if (!c->on_port_out) {
                    r = EXEC_ERR_UNSUPPORTED;
                    goto done;
                }
                c->on_port_out(c->on_port_user, port, w, (uint32_t)(v & exec_i_width_mask(w)));
                c->step_port_accesses++;
                si = (si + (uint64_t)step) & amask;
            } else {
                uint32_t v;
                if (!c->on_port_in) {
                    r = EXEC_ERR_UNSUPPORTED;
                    goto done;
                }
                v = c->on_port_in(c->on_port_user, port, w);
                if (segmented) {
                    exec_i_mem_put_seg(c, 2, (uint16_t)di, w, v);
                } else {
                    exec_i_mem_put(c, di, w, v);
                }
                if (c->step_err != EXEC_OK) {
                    r = c->step_err;
                    goto done;
                }
                c->step_port_accesses++;
                di = (di + (uint64_t)step) & amask;
            }
            if (!md.rep) {
                break;
            }
            count = (count - 1) & amask;
            if (count == 0) {
                break;
            }
        }
        if (is_out) {
            exec_i_reg_set(c, EXEC_SI, addr_w, si);
        } else {
            exec_i_reg_set(c, EXEC_DI, addr_w, di);
        }
        if (md.rep) {
            exec_i_reg_set(c, EXEC_CX, addr_w, count);
        }
        break;
    }

    case 0x27:   /* DAA (ADR-0321 D2) */
    case 0x2F: { /* DAS (ADR-0321 D2) */
        uint8_t old_al, al;
        int old_cf, old_af, cf;
        if (md.bits == 64) {
            r = EXEC_ERR_UNSUPPORTED;
            goto done;
        }
        old_al = (uint8_t)(exec_i_reg_get(c, EXEC_AX, 1) & 0xFFu);
        al = old_al;
        old_cf = bit(c, EXEC_F_CF);
        old_af = bit(c, EXEC_F_AF);
        cf = 0;
        if (((old_al & 0x0Fu) > 9u) || old_af) {
            if (op == 0x27) {
                uint16_t sum = (uint16_t)old_al + 6u;
                al = (uint8_t)(sum & 0xFFu);
                cf = old_cf || (sum > 0xFFu);
            } else {
                al = (uint8_t)((old_al - 6u) & 0xFFu);
                cf = old_cf || (old_al < 6u);
            }
            exec_i_set_flag(c, EXEC_F_AF, 1);
        } else {
            exec_i_set_flag(c, EXEC_F_AF, 0);
        }
        if ((old_al > 0x99u) || old_cf) {
            al = (uint8_t)((op == 0x27 ? (al + 0x60u) : (al - 0x60u)) & 0xFFu);
            cf = 1;
        }
        exec_i_reg_set(c, EXEC_AX, 1, al);
        exec_i_set_flag(c, EXEC_F_CF, cf);
        exec_i_set_flag(c, EXEC_F_SF, (al & 0x80u) != 0);
        exec_i_set_flag(c, EXEC_F_ZF, al == 0);
        exec_i_set_flag(c, EXEC_F_PF, exec_i_parity8(al));
        break;
    }

    case 0x37:   /* AAA (ADR-0321 D3) */
    case 0x3F: { /* AAS (ADR-0321 D3) */
        uint16_t ax;
        if (md.bits == 64) {
            r = EXEC_ERR_UNSUPPORTED;
            goto done;
        }
        ax = (uint16_t)(exec_i_reg_get(c, EXEC_AX, 2) & 0xFFFFu);
        if (((ax & 0x0Fu) > 9u) || bit(c, EXEC_F_AF)) {
            ax = (uint16_t)((op == 0x37 ? (ax + 0x0106u) : (ax - 0x0106u)) & 0xFFFFu);
            exec_i_set_flag(c, EXEC_F_AF, 1);
            exec_i_set_flag(c, EXEC_F_CF, 1);
        } else {
            exec_i_set_flag(c, EXEC_F_AF, 0);
            exec_i_set_flag(c, EXEC_F_CF, 0);
        }
        ax = (uint16_t)(ax & 0xFF0Fu);
        exec_i_reg_set(c, EXEC_AX, 2, ax);
        break;
    }

    case 0xD4:   /* AAM imm8 (ADR-0321 D4) */
    case 0xD5: { /* AAD imm8 (ADR-0321 D4) */
        uint8_t base, al, ah, res_al, res_ah;
        if (md.bits == 64) {
            r = EXEC_ERR_UNSUPPORTED;
            goto done;
        }
        NEED(1);
        FETCH8(base);
        al = (uint8_t)(exec_i_reg_get(c, EXEC_AX, 1) & 0xFFu);
        ah = (uint8_t)((exec_i_reg_get(c, EXEC_AX, 2) >> 8) & 0xFFu);
        if (op == 0xD4) {
            if (base == 0) {
                uint64_t nip = ip;
                r = exec_i_raise_fault(c, 0, snap_ip, &nip, EXEC_ERR_DIVIDE);
                ip = nip;
                goto done;
            }
            res_ah = (uint8_t)(al / base);
            res_al = (uint8_t)(al % base);
        } else {
            res_al = (uint8_t)((al + (uint32_t)ah * base) & 0xFFu);
            res_ah = 0;
        }
        exec_i_reg_set(c, EXEC_AX, 2, ((uint64_t)res_ah << 8) | res_al);
        exec_i_set_flag(c, EXEC_F_SF, (res_al & 0x80u) != 0);
        exec_i_set_flag(c, EXEC_F_ZF, res_al == 0);
        exec_i_set_flag(c, EXEC_F_PF, exec_i_parity8(res_al));
        break;
    }

    case 0xE4:
    case 0xE5:
    case 0xE6:
    case 0xE7: { /* IN/OUT AL|AX|EAX, imm8 (ADR-0285 D2) */
        int is_out = (op & 2) != 0;
        int width8 = (op & 1) == 0;
        int w = width8 ? 1 : (((md.bits == 16) != (md.op66 != 0)) ? 2 : 4);
        uint64_t port;
        NEED(1);
        port = exec_i_fetch_le(c, &ip, 1, md.bits);
        if (is_out) {
            if (!c->on_port_out) {
                r = EXEC_ERR_UNSUPPORTED;
                goto done;
            }
            c->on_port_out(c->on_port_user, (uint16_t)port, w,
                           (uint32_t)(exec_i_reg_get(c, 0, w) & exec_i_width_mask(w)));
        } else {
            uint32_t v;
            if (!c->on_port_in) {
                r = EXEC_ERR_UNSUPPORTED;
                goto done;
            }
            v = c->on_port_in(c->on_port_user, (uint16_t)port, w);
            exec_i_reg_set(c, 0, w, v);
        }
        c->step_port_accesses++;
        break;
    }
    case 0xEC:
    case 0xED:
    case 0xEE:
    case 0xEF: { /* IN/OUT AL|AX|EAX, DX */
        int is_out = (op & 2) != 0;
        int width8 = (op & 1) == 0;
        int w = width8 ? 1 : (((md.bits == 16) != (md.op66 != 0)) ? 2 : 4);
        uint16_t port = (uint16_t)(exec_i_reg_get(c, EXEC_DX, 2) & 0xFFFFu);
        if (is_out) {
            if (!c->on_port_out) {
                r = EXEC_ERR_UNSUPPORTED;
                goto done;
            }
            c->on_port_out(c->on_port_user, port, w,
                           (uint32_t)(exec_i_reg_get(c, 0, w) & exec_i_width_mask(w)));
        } else {
            uint32_t v;
            if (!c->on_port_in) {
                r = EXEC_ERR_UNSUPPORTED;
                goto done;
            }
            v = c->on_port_in(c->on_port_user, port, w);
            exec_i_reg_set(c, 0, w, v);
        }
        c->step_port_accesses++;
        break;
    }

    case 0xCD: { /* INT imm8 (ADR-0285 D3) */
        uint64_t v;
        int vector;
        NEED(1);
        v = exec_i_fetch_le(c, &ip, 1, md.bits);
        vector = (int)(v & 0xFF);
        r = exec_i_int_deliver(c, vector, &ip);
        if (r != EXEC_OK) {
            goto done;
        }
        break;
    }
    case 0xCC: /* INT3 (vector 3) */
        r = exec_i_int_deliver(c, 3, &ip);
        if (r != EXEC_OK) {
            goto done;
        }
        break;
    case 0xF1: /* INT1 / ICEBP (vector 1; ADR-0322 D3) */
        if (md.lock || md.rep) {
            r = EXEC_ERR_UNSUPPORTED;
            goto done;
        }
        r = exec_i_int_deliver(c, 1, &ip);
        if (r != EXEC_OK) {
            goto done;
        }
        break;
    case 0x62: { /* BOUND r16/r32, m (16/32-bit only, i80186-gated; ADR-0322 D2) */
        ModRM rm;
        int w = md.width;
        int64_t idx, lo, hi;
        uint64_t lo_u, hi_u, addr2;
        if (md.bits == 64 || md.lock || md.rep) {
            r = EXEC_ERR_UNSUPPORTED;
            goto done;
        }
        GATE_FEAT(CPU_FEAT_I80186);
        DECODE_RM();
        if (rm.mod == 3) {
            r = EXEC_ERR_UNSUPPORTED;
            goto done;
        }
        if (c->segmented && md.bits == 16 && rm.addr_w == 4 &&
            rm.addr > 0x10000u - (uint32_t)(2 * w)) {
            r = EXEC_ERR_MEM_RANGE;
            goto done;
        }
        addr2 = (rm.addr + (uint64_t)w) & exec_i_width_mask(rm.addr_w);
        lo_u = (c->segmented && md.bits == 16) ? exec_i_mem_get_seg(c, rm.seg, (uint16_t)rm.addr, w)
                                               : exec_i_mem_get(c, rm.addr, w);
        hi_u = (c->segmented && md.bits == 16) ? exec_i_mem_get_seg(c, rm.seg, (uint16_t)addr2, w)
                                               : exec_i_mem_get(c, addr2, w);
        if (c->step_err != EXEC_OK) {
            r = c->step_err;
            goto done;
        }
        idx = (int64_t)exec_i_sign_extend(exec_i_reg_get(c, rm.reg, w), w);
        lo = (int64_t)exec_i_sign_extend(lo_u, w);
        hi = (int64_t)exec_i_sign_extend(hi_u, w);
        if (idx < lo || idx > hi) {
            r = exec_i_raise_fault(c, 5, snap_ip, &ip, EXEC_ERR_UNSUPPORTED);
            goto done;
        }
        break;
    }
    case 0xCE: { /* INTO (vector 4 on OF=1; ADR-0286 D3 rule 2) */
        if (md.bits == 64) {
            r = EXEC_ERR_UNSUPPORTED; /* CE is invalid in 64-bit mode */
            goto done;
        }
        if (!bit(c, EXEC_F_OF)) {
            break; /* OF=0: one-byte no-op, flags unchanged */
        }
        r = exec_i_int_deliver(c, 4, &ip);
        if (r != EXEC_OK) {
            goto done;
        }
        break;
    }
    case 0x9B: /* WAIT / FWAIT: deterministic no-op (ADR-0295 D4) */
        break;
    case 0x9C: /* PUSHF/PUSHFD/PUSHFQ (ADR-0286 D3 / ADR-0324 M4) */
        exec_i_lm_pushfq(c, &md);
        break;
    case 0x9D: /* POPF/POPFD/POPFQ (ADR-0324 M4) */
        exec_i_lm_popfq(c, &md);
        break;
    case 0x98: { /* CBW / CWDE / CDQE (operand size follows md.width) */
        int w = md.width;
        uint64_t src = exec_i_reg_get(cpu, 0, w / 2);
        exec_i_reg_set(cpu, 0, w, exec_i_sign_extend(src, w / 2));
        break;
    }
    case 0x99: { /* CWD / CDQ / CQO */
        int w = md.width;
        uint64_t src = exec_i_reg_get(cpu, 0, w);
        uint64_t sgn = (src >> (w * 8 - 1)) & 1u;
        exec_i_reg_set(cpu, EXEC_DX, w, sgn ? exec_i_width_mask(w) : 0);
        break;
    }
    case 0x9F: { /* LAHF: AH = SF:ZF:0:AF:0:PF:1:CF (ADR-0288 D2) */
        uint64_t ah = (bit(cpu, EXEC_F_SF) ? 0x80u : 0u) | (bit(cpu, EXEC_F_ZF) ? 0x40u : 0u) |
                      (bit(cpu, EXEC_F_AF) ? 0x10u : 0u) | (bit(cpu, EXEC_F_PF) ? 0x04u : 0u) |
                      0x02u | (bit(cpu, EXEC_F_CF) ? 0x01u : 0u);
        cpu->gpr[EXEC_AX] = (cpu->gpr[EXEC_AX] & ~0xFF00ULL) | (ah << 8);
        break;
    }
    case 0x9E: { /* SAHF: SF/ZF/AF/PF/CF from AH[7,6,4,2,0] (ADR-0288 D2) */
        uint8_t ah = (uint8_t)((cpu->gpr[EXEC_AX] >> 8) & 0xFFu);
        exec_i_set_flag(cpu, EXEC_F_SF, (ah & 0x80u) != 0);
        exec_i_set_flag(cpu, EXEC_F_ZF, (ah & 0x40u) != 0);
        exec_i_set_flag(cpu, EXEC_F_AF, (ah & 0x10u) != 0);
        exec_i_set_flag(cpu, EXEC_F_PF, (ah & 0x04u) != 0);
        exec_i_set_flag(cpu, EXEC_F_CF, (ah & 0x01u) != 0);
        break;
    }
    case 0xD7: { /* XLAT/XLATB: AL = [seg:BX/EBX/RBX + AL] (ADR-0288 D2) */
        int addr_w = md.addr_w;
        uint64_t base = exec_i_reg_get(cpu, EXEC_BX, addr_w);
        uint64_t al = exec_i_op_get(cpu, 0, 1, 0);
        uint64_t off = (base + al) & exec_i_width_mask(addr_w);
        int seg = md.seg_override >= 0 ? md.seg_override : 1; /* DS */
        uint64_t v = (c->segmented && md.bits == 16) ? exec_i_mem_get_seg(c, seg, (uint16_t)off, 1)
                                                     : exec_i_mem_get(c, off, 1);
        exec_i_op_set(cpu, 0, 1, 0, v);
        break;
    }
    case 0xF5: /* CMC */
        exec_i_set_flag(cpu, EXEC_F_CF, !bit(cpu, EXEC_F_CF));
        break;
    case 0xF8: /* CLC */
        exec_i_set_flag(cpu, EXEC_F_CF, 0);
        break;
    case 0xF9: /* STC */
        exec_i_set_flag(cpu, EXEC_F_CF, 1);
        break;
    case 0x8C: { /* MOV r/m16, Sreg (ADR-0286 D3 rule 3; ADR-0326 D1 / BUG-098) */
        ModRM rm;
        uint64_t sel;
        DECODE_RM();
        if (rm.reg > 5) {
            r = EXEC_ERR_UNSUPPORTED; /* reserved reg fields 6/7 */
            goto done;
        }
        sel = rm.reg < 4 ? (uint64_t)c->seg[exec_i_seg_slot[rm.reg]]
                         : (uint64_t)c->seg_cache[rm.reg == 4 ? EXEC_SEG_FS : EXEC_SEG_GS].sel;
        if (rm.mod == 3) {
            /* Register destination: operand-size write, zero-extended (SDM). */
            exec_i_op_set(c, rm.rm, md.width, md.rex, sel);
        } else {
            exec_i_rm_put(c, &rm, 2, md.rex, sel); /* m16 memory destination */
        }
        break;
    }
    case 0x8E: { /* MOV Sreg, r/m16 (ADR-0286 D3 rule 3; ADR-0324 M2a; ADR-0326 D1) */
        ModRM rm;
        uint16_t sel;
        DECODE_RM();
        if (rm.reg > 5 || rm.reg == 1) {
            r = EXEC_ERR_UNSUPPORTED; /* CS load and reserved reg fields */
            goto done;
        }
        sel = (uint16_t)exec_i_rm_get(c, &rm, 2, md.rex);
        if (exec_i_pm_active(c)) {
            static const int slot_map[6] = {EXEC_SEG_ES, EXEC_SEG_CS, EXEC_SEG_SS,
                                            EXEC_SEG_DS, EXEC_SEG_FS, EXEC_SEG_GS};
            int slot = slot_map[rm.reg];
            r = exec_i_pm_load_seg(c, slot, sel);
            if (r != EXEC_OK) {
                int vec = exec_i_pm_err_to_vec(r);
                if (vec >= 0) {
                    r = exec_i_pm_raise_exc(c, vec, true, sel, snap_ip, &ip, r);
                }
                goto done;
            }
            if (exec_i_lm_active(c) && slot >= EXEC_SEG_FS) {
                if (slot == EXEC_SEG_FS) {
                    c->fs_base = c->seg_cache[EXEC_SEG_FS].base;
                } else {
                    c->gs_base = c->seg_cache[EXEC_SEG_GS].base;
                }
            }
        } else if (rm.reg < 4) {
            c->seg[exec_i_seg_slot[rm.reg]] = sel;
        } else {
            int slot = rm.reg == 4 ? EXEC_SEG_FS : EXEC_SEG_GS;
            c->seg_cache[slot].sel = sel;
            if (c->segmented && c->bits == 16) {
                if (slot == EXEC_SEG_FS) {
                    c->fs_base = (uint64_t)sel << 4;
                } else {
                    c->gs_base = (uint64_t)sel << 4;
                }
            }
        }
        break;
    }
    case 0x06:
    case 0x0E:
    case 0x16:
    case 0x1E: { /* PUSH ES/CS/SS/DS (ADR-0286 D3 rule 4; ADR-0326 D3) */
        int sp_w = md.bits == 16 ? 2 : (md.bits == 32 ? 4 : 8);
        uint64_t step = (uint64_t)md.stack_w;
        uint64_t sp;
        if (md.bits == 64) {
            uint64_t nip_ = 0;
            r = exec_i_raise_ud(c, snap_ip, &nip_);
            if (r == EXEC_ERR_FAULT) {
                ip = nip_;
            }
            goto done;
        }
        sp = exec_i_reg_get(c, EXEC_SP, sp_w) - step;
        exec_i_stack_put(c, &md, sp, md.stack_w, c->seg[exec_i_seg_slot[(op >> 3) & 3]]);
        exec_i_reg_set(c, EXEC_SP, sp_w, sp);
        break;
    }
    case 0x07:
    case 0x17:
    case 0x1F: { /* POP ES/SS/DS (ADR-0286 D3 rule 4; ADR-0326 D3) */
        int sp_w = md.bits == 16 ? 2 : (md.bits == 32 ? 4 : 8);
        uint64_t step = (uint64_t)md.stack_w;
        uint64_t sp;
        if (md.bits == 64) {
            uint64_t nip_ = 0;
            r = exec_i_raise_ud(c, snap_ip, &nip_);
            if (r == EXEC_ERR_FAULT) {
                ip = nip_;
            }
            goto done;
        }
        sp = exec_i_reg_get(c, EXEC_SP, sp_w);
        c->seg[exec_i_seg_slot[(op >> 3) & 3]] = (uint16_t)exec_i_stack_get(c, &md, sp, md.stack_w);
        exec_i_reg_set(c, EXEC_SP, sp_w, sp + step);
        break;
    }
    case 0xCF: { /* IRET / IRETD */
        uint16_t sp;
        uint64_t nip, ncs, nfl;
        if (exec_i_pm_active(c)) {
            r = exec_i_pm_iret(c, &nip);
            if (r != EXEC_OK) {
                int vec = exec_i_pm_err_to_vec(r);
                if (vec >= 0) {
                    r = exec_i_pm_raise_exc(c, vec, false, 0u, snap_ip, &ip, r);
                }
                goto done;
            }
            ip = nip;
            break;
        }
        if (!(c->segmented && md.bits == 16)) {
            r = EXEC_ERR_UNSUPPORTED;
            goto done;
        }
        sp = (uint16_t)exec_i_reg_get(c, EXEC_SP, 2);
        nip = exec_i_stack_get(c, &md, sp, 2);
        ncs = exec_i_stack_get(c, &md, (uint16_t)(sp + 2), 2);
        nfl = exec_i_stack_get(c, &md, (uint16_t)(sp + 4), 2);
        if (c->step_err != EXEC_OK) {
            r = c->step_err;
            goto done;
        }
        exec_i_reg_set(c, EXEC_SP, 2, (uint16_t)(sp + 6));
        c->seg[0] = (uint16_t)ncs;
        c->flags = (uint16_t)nfl;
        ip = (uint16_t)nip;
        break;
    }
    case 0xFA: /* CLI */
        exec_i_set_flag(c, EXEC_F_IF, 0);
        break;
    case 0xFB: /* STI */
        exec_i_set_flag(c, EXEC_F_IF, 1);
        break;

    case 0xE0:
    case 0xE1:
    case 0xE2: { /* LOOPNE / LOOPE / LOOP rel8 (ADR-0287 D4) */
        int addr_w = md.addr_w;
        uint64_t d, count;
        int taken;
        NEED(1);
        d = exec_i_fetch_le(c, &ip, 1, md.bits);
        count = (exec_i_reg_get(cpu, EXEC_CX, addr_w) - 1) & exec_i_width_mask(addr_w);
        exec_i_reg_set(cpu, EXEC_CX, addr_w, count);
        taken = count != 0;
        if (op == 0xE1) {
            taken = taken && bit(cpu, EXEC_F_ZF);
        } else if (op == 0xE0) {
            taken = taken && !bit(cpu, EXEC_F_ZF);
        }
        if (taken) {
            ip = (uint64_t)((int64_t)ip + (int64_t)exec_i_sign_extend(d, 1));
            if (md.bits == 16) {
                ip = (uint16_t)ip;
            }
        }
        break;
    }
    case 0xE3: { /* JCXZ / JECXZ / JRCXZ rel8 */
        int addr_w = md.addr_w;
        uint64_t d;
        NEED(1);
        d = exec_i_fetch_le(c, &ip, 1, md.bits);
        if (exec_i_reg_get(cpu, EXEC_CX, addr_w) == 0) {
            ip = (uint64_t)((int64_t)ip + (int64_t)exec_i_sign_extend(d, 1));
            if (md.bits == 16) {
                ip = (uint16_t)ip;
            }
        }
        break;
    }
    case 0xEB: { /* JMP rel8 */
        uint64_t d;
        NEED(1);
        d = exec_i_fetch_le(c, &ip, 1, md.bits);
        ip = (uint64_t)((int64_t)ip + (int64_t)exec_i_sign_extend(d, 1));
        if (md.bits == 16) {
            ip = (uint16_t)ip;
        }
        break;
    }
    case 0xE9: { /* JMP rel16 (16-bit mode) / rel32 */
        int nb = md.bits == 16 ? 2 : 4;
        uint64_t d;
        NEED(nb);
        d = exec_i_fetch_le(c, &ip, nb, md.bits);
        ip = (uint64_t)((int64_t)ip + (int64_t)exec_i_sign_extend(d, nb));
        if (md.bits == 16) {
            ip = (uint16_t)ip;
        }
        break;
    }
    case 0x0F: { /* CPUID (0F A2) or Jcc rel32 (80..8F) */
        uint8_t cc;
        NEED(1);
        FETCH8(cc);
        if (md.lock && !exec_i_lock_0f_allowed(cc)) {
            r = EXEC_ERR_UNSUPPORTED; /* non-lockable 0F opcode (ADR-0290 D2) */
            goto done;
        }
        if (md.rep != 0 &&
            !((md.rep == 1 && (cc == 0xB8 || cc == 0xBC || cc == 0xBD || cc == 0x38 || cc == 0x1E ||
                               cc == 0xC7 || cc == 0xAE)) ||
              (md.rep == 2 && cc == 0x38))) {
            r = EXEC_ERR_UNSUPPORTED; /* F3/F2 0F only for Phase 10/11/12/16 opcodes
                                         (ADR-0292/0293/0294/0316) */
            goto done;
        }
        if (cc == 0xA2) { /* CPUID (SDM Vol.2 CPUID); requires i486 */
            GATE_FEAT(CPU_FEAT_I486);
            uint32_t eax, ebx, ecx, edx;
            uint32_t leaf = (uint32_t)cpu->gpr[EXEC_AX];
            uint32_t subleaf = (uint32_t)cpu->gpr[EXEC_CX];
            exec_i_cpuid_eval(cpu->profile, leaf, subleaf, &eax, &ebx, &ecx, &edx);
            cpu->gpr[EXEC_AX] = eax;
            cpu->gpr[EXEC_BX] = ebx;
            cpu->gpr[EXEC_CX] = ecx;
            cpu->gpr[EXEC_DX] = edx;
            break;
        }
        if (cc == 0xB2) { /* LSS r16/32, m16:16/m16:32 (ADR-0322 D4; ADR-0326 D2) */
            ModRM rm;
            uint64_t off16, seg16;
            int pm32 = exec_i_pm_active(c) && md.bits == 32;
            if ((!pm32 && !(c->segmented && md.bits == 16)) || md.lock || md.rep ||
                (!pm32 && md.op66)) {
                r = EXEC_ERR_UNSUPPORTED;
                goto done;
            }
            GATE_FEAT(CPU_FEAT_I386);
            DECODE_RM();
            if (rm.mod == 3) {
                r = EXEC_ERR_UNSUPPORTED;
                goto done;
            }
            if (pm32) {
                int w = md.width;
                uint64_t offset, sel;
                offset = exec_i_mem_get(c, rm.addr, w);
                if (c->step_err != EXEC_OK) {
                    r = c->step_err;
                    goto done;
                }
                sel = exec_i_mem_get(c, rm.addr + (uint64_t)w, 2);
                if (c->step_err != EXEC_OK) {
                    r = c->step_err;
                    goto done;
                }
                r = exec_i_pm_load_seg(c, EXEC_SEG_SS, (uint16_t)sel);
                if (r != EXEC_OK) {
                    int vec = exec_i_pm_err_to_vec(r);
                    if (vec >= 0) {
                        r = exec_i_pm_raise_exc(c, vec, true, (uint32_t)(uint16_t)sel, snap_ip, &ip,
                                                r);
                    }
                    goto done;
                }
                exec_i_reg_set(c, rm.reg, w, offset);
                break;
            }
            if (rm.addr_w == 4 && rm.addr > 0xFFFCu) {
                r = EXEC_ERR_MEM_RANGE;
                goto done;
            }
            off16 = exec_i_mem_get_seg(c, rm.seg, (uint16_t)rm.addr, 2);
            seg16 = exec_i_mem_get_seg(c, rm.seg, (uint16_t)(rm.addr + 2), 2);
            if (c->step_err != EXEC_OK) {
                r = c->step_err;
                goto done;
            }
            exec_i_reg_set(c, rm.reg, 2, off16);
            c->seg[3] = (uint16_t)seg16; /* SS */
            break;
        }
        if (cc == 0xB4 ||
            cc == 0xB5) { /* LFS/LGS r16/32, m16:16/m16:32 (ADR-0325 D2; ADR-0326 D2) */
            ModRM rm;
            uint64_t off16, seg16;
            int seg_slot = cc == 0xB4 ? EXEC_SEG_FS : EXEC_SEG_GS;
            int pm32 = exec_i_pm_active(c) && md.bits == 32;
            if ((!pm32 && !(c->segmented && md.bits == 16)) || md.lock || md.rep ||
                (!pm32 && md.op66)) {
                r = EXEC_ERR_UNSUPPORTED;
                goto done;
            }
            GATE_FEAT(CPU_FEAT_I386);
            DECODE_RM();
            if (rm.mod == 3) {
                r = EXEC_ERR_UNSUPPORTED;
                goto done;
            }
            if (pm32) {
                int w = md.width;
                uint64_t offset, sel;
                offset = exec_i_mem_get(c, rm.addr, w);
                if (c->step_err != EXEC_OK) {
                    r = c->step_err;
                    goto done;
                }
                sel = exec_i_mem_get(c, rm.addr + (uint64_t)w, 2);
                if (c->step_err != EXEC_OK) {
                    r = c->step_err;
                    goto done;
                }
                r = exec_i_pm_load_seg(c, seg_slot, (uint16_t)sel);
                if (r != EXEC_OK) {
                    int vec = exec_i_pm_err_to_vec(r);
                    if (vec >= 0) {
                        r = exec_i_pm_raise_exc(c, vec, true, (uint32_t)(uint16_t)sel, snap_ip, &ip,
                                                r);
                    }
                    goto done;
                }
                exec_i_reg_set(c, rm.reg, w, offset);
                break;
            }
            if (rm.addr_w == 4 && rm.addr > 0xFFFCu) {
                r = EXEC_ERR_MEM_RANGE;
                goto done;
            }
            off16 = exec_i_mem_get_seg(c, rm.seg, (uint16_t)rm.addr, 2);
            seg16 = exec_i_mem_get_seg(c, rm.seg, (uint16_t)(rm.addr + 2), 2);
            if (c->step_err != EXEC_OK) {
                r = c->step_err;
                goto done;
            }
            exec_i_reg_set(c, rm.reg, 2, off16);
            c->seg_cache[seg_slot].sel = (uint16_t)seg16;
            if (seg_slot == EXEC_SEG_FS) {
                c->fs_base = (uint64_t)(uint16_t)seg16 << 4;
            } else {
                c->gs_base = (uint64_t)(uint16_t)seg16 << 4;
            }
            break;
        }
        if (cc == 0xA0 || cc == 0xA1 || cc == 0xA8 || cc == 0xA9) {
            /* PUSH/POP FS/GS (ADR-0325 D3; ADR-0326 D3 for 64-bit mode) */
            int sp_w = md.bits == 16 ? 2 : (md.bits == 32 ? 4 : 8);
            uint64_t step = (uint64_t)md.stack_w;
            uint64_t sp;
            int seg_slot = (cc & 0x08) ? EXEC_SEG_GS : EXEC_SEG_FS;
            GATE_FEAT(CPU_FEAT_I386);
            if (cc == 0xA0 || cc == 0xA8) {
                sp = exec_i_reg_get(c, EXEC_SP, sp_w) - step;
                exec_i_stack_put(c, &md, sp, md.stack_w, c->seg_cache[seg_slot].sel);
                if (c->step_err != EXEC_OK) {
                    r = c->step_err;
                    goto done;
                }
                exec_i_reg_set(c, EXEC_SP, sp_w, sp);
            } else {
                uint16_t sel;
                sp = exec_i_reg_get(c, EXEC_SP, sp_w);
                sel = (uint16_t)exec_i_stack_get(c, &md, sp, md.stack_w);
                if (c->step_err != EXEC_OK) {
                    r = c->step_err;
                    goto done;
                }
                if (exec_i_pm_active(c)) {
                    r = exec_i_pm_load_seg(c, seg_slot, sel);
                    if (r != EXEC_OK) {
                        int vec = exec_i_pm_err_to_vec(r);
                        if (vec >= 0) {
                            r = exec_i_pm_raise_exc(c, vec, true, sel, snap_ip, &ip, r);
                        }
                        goto done;
                    }
                    if (exec_i_lm_active(c)) {
                        if (seg_slot == EXEC_SEG_FS) {
                            c->fs_base = c->seg_cache[EXEC_SEG_FS].base;
                        } else {
                            c->gs_base = c->seg_cache[EXEC_SEG_GS].base;
                        }
                    }
                } else {
                    c->seg_cache[seg_slot].sel = sel;
                    if (c->segmented && c->bits == 16) {
                        if (seg_slot == EXEC_SEG_FS) {
                            c->fs_base = (uint64_t)sel << 4;
                        } else {
                            c->gs_base = (uint64_t)sel << 4;
                        }
                    }
                }
                exec_i_reg_set(c, EXEC_SP, sp_w, sp + step);
            }
            break;
        }
        if (cc == 0xB6 || cc == 0xB7 || cc == 0xBE || cc == 0xBF) {
            /* MOVZX/MOVSX (ADR-0288 D3): dest md.width, source 8 or 16 bits. */
            ModRM rm;
            int src_w = (cc == 0xB6 || cc == 0xBE) ? 1 : 2;
            uint64_t v;
            GATE_FEAT(CPU_FEAT_I386);
            DECODE_RM();
            v = exec_i_rm_get(cpu, &rm, src_w, md.rex);
            if (cc == 0xBE || cc == 0xBF) {
                v = exec_i_sign_extend(v, src_w);
            }
            exec_i_op_set(cpu, rm.reg, md.width, md.rex, v);
            break;
        }
        if (cc == 0xAF) { /* IMUL r, r/m (ADR-0288 D3) */
            ModRM rm;
            uint64_t a, b, lo, hi, expect_hi;
            GATE_FEAT(CPU_FEAT_I386);
            DECODE_RM();
            a = exec_i_rm_get(cpu, &rm, md.width, md.rex);
            b = exec_i_op_get(cpu, rm.reg, md.width, md.rex);
            exec_i_imul_prod(b, a, md.width, &lo, &hi);
            exec_i_op_set(cpu, rm.reg, md.width, md.rex, lo);
            expect_hi = (lo & (1ULL << (md.width * 8 - 1))) ? exec_i_width_mask(md.width) : 0;
            exec_i_set_flag(cpu, EXEC_F_CF, hi != expect_hi);
            exec_i_set_flag(cpu, EXEC_F_OF, hi != expect_hi);
            break;
        }
        if (cc == 0x05) { /* SYSCALL (host trap override or ADR-0324 M4) */
            if (md.bits != 64) {
                r = EXEC_ERR_UNSUPPORTED;
                goto done;
            }
            if (c->on_trap && c->on_trap(c->on_trap_user, EXEC_TRAP_SYSCALL, 0) != 0) {
                break; /* host handled: IP already advanced by 2 */
            }
            r = exec_i_lm_syscall(c, ip, &ip);
            if (r != EXEC_OK) {
                int vec = exec_i_pm_err_to_vec(r);
                if (vec >= 0 && exec_i_pm_active(c)) {
                    r = exec_i_pm_raise_exc(c, vec, vec == 13, 0u, snap_ip, &ip, r);
                }
                goto done;
            }
            break;
        }
        if (cc == 0x07) { /* SYSRET (ADR-0324 M4) */
            if (md.bits != 64) {
                r = EXEC_ERR_UNSUPPORTED;
                goto done;
            }
            r = exec_i_lm_sysret(c, md.rex_w != 0, &ip);
            if (r != EXEC_OK) {
                int vec = exec_i_pm_err_to_vec(r);
                if (vec >= 0 && exec_i_pm_active(c)) {
                    r = exec_i_pm_raise_exc(c, vec, vec == 13, 0u, snap_ip, &ip, r);
                }
                goto done;
            }
            break;
        }
        if (cc >= 0x40 && cc <= 0x4F) { /* CMOVcc (SDM Vol.2 CMOVcc); requires i686 */
            ModRM rm;
            uint64_t src;
            GATE_FEAT(CPU_FEAT_I686);
            DECODE_RM();
            src = exec_i_rm_get(cpu, &rm, md.width, md.rex);
            if (cpu->step_err != EXEC_OK) {
                goto done;
            }
            if (exec_i_jcc_taken(cpu, cc & 0x0F)) {
                exec_i_op_set(cpu, rm.reg, md.width, md.rex, src);
            } else if (md.bits == 64 && md.width == 4) {
                /* Intel SDM Vol. 2A CMOVcc: 32-bit dest in 64-bit mode still
                 * zero-extends into 64 bits when the condition is false (ADR-0300). */
                exec_i_reg_set(cpu, rm.reg, 4, exec_i_reg_get(cpu, rm.reg, 4));
            }
            break;
        }
        if (cc >= 0x90 && cc <= 0x9F) { /* SETcc (SDM Vol.2 SETcc); requires i386 */
            ModRM rm;
            GATE_FEAT(CPU_FEAT_I386);
            DECODE_RM();
            if (rm.reg != 0) {
                r = EXEC_ERR_UNSUPPORTED; /* /1../7 or REX.R */
                goto done;
            }
            exec_i_rm_put(cpu, &rm, 1, md.rex, exec_i_jcc_taken(cpu, cc & 0x0F) ? 1 : 0);
            break;
        }
        if (cc == 0xA3 || cc == 0xAB || cc == 0xB3 || cc == 0xBB) {
            /* BT/BTS/BTR/BTC r/m, r (SDM Vol.2); requires i386. */
            ModRM rm, mem;
            const ModRM *tp = &rm;
            int kind = cc == 0xA3 ? 0 : cc == 0xAB ? 1 : cc == 0xB3 ? 2 : 3;
            int nbits = md.width * 8;
            uint64_t off, bitidx, v;
            GATE_FEAT(CPU_FEAT_I386);
            DECODE_RM();
            if (md.lock && rm.mod == 3) {
                r = EXEC_ERR_UNSUPPORTED; /* LOCK requires a memory destination */
                goto done;
            }
            off = exec_i_op_get(cpu, rm.reg, md.width, md.rex);
            bitidx = off & (uint64_t)(nbits - 1);
            if (rm.mod != 3) {
                /* SDM bit-string addressing (Vol.1 §3.1.2.5): the signed bit
                 * offset displaces the addressed word. */
                int shift = md.width == 2 ? 4 : md.width == 4 ? 5 : 6;
                int64_t delta = (int64_t)exec_i_sign_extend(off, md.width) >> shift;
                uint64_t naddr = rm.addr + (uint64_t)delta * (uint64_t)md.width;
                if (md.bits == 16) {
                    naddr = (uint16_t)naddr;
                }
                mem = rm;
                mem.addr = naddr;
                tp = &mem;
            }
            v = exec_i_rm_get(cpu, tp, md.width, md.rex);
            if (cpu->step_err != EXEC_OK) {
                goto done;
            }
            exec_i_set_flag(cpu, EXEC_F_CF, (int)((v >> bitidx) & 1u));
            if (kind != 0) {
                uint64_t mask = 1ULL << bitidx;
                if (kind == 1) {
                    v |= mask;
                } else if (kind == 2) {
                    v &= ~mask;
                } else {
                    v ^= mask;
                }
                exec_i_rm_put(cpu, tp, md.width, md.rex, v);
            }
            break;
        }
        if (cc == 0xBA) { /* BT/BTS/BTR/BTC r/m, imm8 (/4../7); requires i386 */
            ModRM rm;
            int kind;
            int nbits = md.width * 8;
            uint64_t imm, bitidx, v;
            GATE_FEAT(CPU_FEAT_I386);
            DECODE_RM();
            if (rm.reg < 4 || rm.reg > 7) {
                r = EXEC_ERR_UNSUPPORTED; /* /0../3 or REX.R */
                goto done;
            }
            if (md.lock && (rm.reg == 4 || rm.mod == 3)) {
                r = EXEC_ERR_UNSUPPORTED; /* BT (/4) and registers are not lockable */
                goto done;
            }
            NEED(1);
            imm = exec_i_fetch_le(c, &ip, 1, md.bits);
            kind = rm.reg - 4;
            bitidx = imm & (uint64_t)(nbits - 1);
            v = exec_i_rm_get(cpu, &rm, md.width, md.rex);
            if (cpu->step_err != EXEC_OK) {
                goto done;
            }
            exec_i_set_flag(cpu, EXEC_F_CF, (int)((v >> bitidx) & 1u));
            if (kind != 0) {
                uint64_t mask = 1ULL << bitidx;
                if (kind == 1) {
                    v |= mask;
                } else if (kind == 2) {
                    v &= ~mask;
                } else {
                    v ^= mask;
                }
                exec_i_rm_put(cpu, &rm, md.width, md.rex, v);
            }
            break;
        }
        if (cc == 0xB8 || (md.rep == 1 && (cc == 0xBC || cc == 0xBD))) {
            /* POPCNT (F3 0F B8), TZCNT (F3 0F BC), LZCNT (F3 0F BD) (ADR-0292 D3). */
            ModRM rm;
            uint64_t src, count = 0;
            int nbits = md.width * 8;
            if (md.rep != 1) {
                r = EXEC_ERR_UNSUPPORTED;
                goto done;
            }
            if (cc == 0xB8) {
                GATE_FEAT(CPU_FEAT_POPCNT);
            } else if (cc == 0xBC) {
                GATE_FEAT(CPU_FEAT_BMI1);
            } else {
                GATE_FEAT(CPU_FEAT_ABM);
            }
            DECODE_RM();
            src = exec_i_rm_get(cpu, &rm, md.width, md.rex);
            if (cpu->step_err != EXEC_OK) {
                goto done;
            }
            if (cc == 0xB8) { /* POPCNT */
                for (int i = 0; i < nbits; i++) {
                    if ((src >> i) & 1u) {
                        count++;
                    }
                }
                exec_i_set_flag(cpu, EXEC_F_CF, 0);
            } else if (cc == 0xBC) { /* TZCNT */
                while (count < (uint64_t)nbits && ((src >> count) & 1u) == 0) {
                    count++;
                }
                exec_i_set_flag(cpu, EXEC_F_CF, src == 0);
            } else { /* LZCNT */
                while (count < (uint64_t)nbits && ((src >> (nbits - 1 - (int)count)) & 1u) == 0) {
                    count++;
                }
                exec_i_set_flag(cpu, EXEC_F_CF, src == 0);
            }
            exec_i_set_flag(cpu, EXEC_F_ZF, count == 0);
            exec_i_set_flag(cpu, EXEC_F_OF, 0);
            exec_i_set_flag(cpu, EXEC_F_SF, 0);
            exec_i_set_flag(cpu, EXEC_F_AF, 0);
            exec_i_set_flag(cpu, EXEC_F_PF, 0);
            exec_i_op_set(cpu, rm.reg, md.width, md.rex, count);
            break;
        }
        if (cc == 0xBC || cc == 0xBD) { /* BSF/BSR (SDM Vol.2); requires i386 */
            ModRM rm;
            uint64_t src, idx = 0;
            int nbits = md.width * 8;
            GATE_FEAT(CPU_FEAT_I386);
            DECODE_RM();
            src = exec_i_rm_get(cpu, &rm, md.width, md.rex);
            if (cpu->step_err != EXEC_OK) {
                goto done;
            }
            if (src == 0) {
                exec_i_set_flag(cpu, EXEC_F_ZF, 1); /* destination unchanged (ADR-0289 D3) */
                break;
            }
            if (cc == 0xBC) { /* BSF: least significant set bit */
                while (idx < (uint64_t)nbits && ((src >> idx) & 1u) == 0) {
                    idx++;
                }
            } else { /* BSR: most significant set bit */
                for (idx = (uint64_t)nbits; idx > 0; idx--) {
                    if ((src >> (idx - 1)) & 1u) {
                        break;
                    }
                }
                idx--;
            }
            exec_i_set_flag(cpu, EXEC_F_ZF, 0);
            exec_i_op_set(cpu, rm.reg, md.width, md.rex, idx);
            break;
        }
        if (cc == 0xA4 || cc == 0xA5 || cc == 0xAC || cc == 0xAD) {
            /* SHLD (A4 imm8, A5 CL) / SHRD (AC imm8, AD CL); requires i386. */
            ModRM rm;
            int kind = (cc == 0xA4 || cc == 0xA5) ? 0 : 1;
            int from_cl = (cc == 0xA5 || cc == 0xAD);
            int count;
            uint64_t dest, src, out;
            GATE_FEAT(CPU_FEAT_I386);
            DECODE_RM();
            if (from_cl) {
                count = (int)(exec_i_reg_get(cpu, EXEC_CX, 1) & 0xFFu);
            } else {
                NEED(1);
                count = (int)exec_i_fetch_le(c, &ip, 1, md.bits);
            }
            count &= (md.width == 8) ? 0x3F : 0x1F;
            dest = exec_i_rm_get(cpu, &rm, md.width, md.rex);
            if (cpu->step_err != EXEC_OK) {
                goto done;
            }
            if (count == 0) {
                break; /* masked count 0: value and flags unchanged */
            }
            src = exec_i_op_get(cpu, rm.reg, md.width, md.rex);
            out = exec_i_shld_shrd_flags(cpu, kind, dest, src, count, md.width);
            exec_i_rm_put(cpu, &rm, md.width, md.rex, out);
            break;
        }
        if (cc == 0xC0 || cc == 0xC1) { /* XADD (SDM Vol.2 XADD); requires i486 */
            int w = cc == 0xC0 ? 1 : md.width;
            ModRM rm;
            uint64_t dst, src, sum;
            GATE_FEAT(CPU_FEAT_I486);
            DECODE_RM();
            if (md.lock && rm.mod == 3) {
                r = EXEC_ERR_UNSUPPORTED; /* LOCK requires a memory destination */
                goto done;
            }
            dst = exec_i_rm_get(cpu, &rm, w, md.rex);
            src = exec_i_op_get(cpu, rm.reg, w, md.rex);
            if (cpu->step_err != EXEC_OK) {
                goto done;
            }
            sum = (dst + src) & exec_i_width_mask(w);
            exec_i_add_flags_carry(cpu, dst, src, w, 0);
            /* Intel SDM Vol. 2C XADD: SRC := old_DEST; DEST := TEMP. */
            exec_i_op_set(cpu, rm.reg, w, md.rex, dst);
            exec_i_rm_put(cpu, &rm, w, md.rex, sum);
            break;
        }
        if (cc == 0xB0 || cc == 0xB1) { /* CMPXCHG (SDM Vol.2 CMPXCHG); requires i486 */
            int w = cc == 0xB0 ? 1 : md.width;
            ModRM rm;
            uint64_t acc, dst, src;
            GATE_FEAT(CPU_FEAT_I486);
            DECODE_RM();
            if (md.lock && rm.mod == 3) {
                r = EXEC_ERR_UNSUPPORTED; /* LOCK requires a memory destination */
                goto done;
            }
            acc = exec_i_op_get(cpu, 0, w, md.rex);
            dst = exec_i_rm_get(cpu, &rm, w, md.rex);
            src = exec_i_op_get(cpu, rm.reg, w, md.rex);
            if (cpu->step_err != EXEC_OK) {
                goto done;
            }
            exec_i_sub_flags_carry(cpu, acc, dst, w, 0);
            if (acc == dst) {
                exec_i_rm_put(cpu, &rm, w, md.rex, src);
            } else {
                exec_i_op_set(cpu, 0, w, md.rex, dst);
            }
            break;
        }
        if (cc >= 0xC8 && cc <= 0xCF) { /* BSWAP (SDM Vol.2 BSWAP); requires i486 */
            int reg = (cc & 7) | (md.rex_b ? 8 : 0);
            uint64_t v, out = 0;
            if (md.width == 2) {
                r = EXEC_ERR_UNSUPPORTED; /* 16-bit operand size rejected (ADR-0289 D4) */
                goto done;
            }
            GATE_FEAT(CPU_FEAT_I486);
            v = exec_i_reg_get(cpu, reg, md.width);
            for (int i = 0; i < md.width; i++) {
                out = (out << 8) | ((v >> (8 * i)) & 0xFFu);
            }
            exec_i_reg_set(cpu, reg, md.width, out);
            break;
        }
        if (cc == 0xC7) { /* 0F C7 /1 CMPXCHG8B/16B, /6 RDRAND, /7 RDSEED (ADR-0290) */
            uint8_t mb;
            int reg;
            ModRM rm;
            NEED(1);
            mb = exec_i_fetch_peek8(c, ip);
            reg = ((mb >> 3) & 7) | (md.rex_r ? 8 : 0);
            if (md.lock && reg != 1) {
                r = EXEC_ERR_UNSUPPORTED; /* RDRAND/RDSEED are not lockable */
                goto done;
            }
            if (md.rep == 1) { /* F3 0F C7 /7: RDPID (ADR-0294) */
                if (md.bits == 16 || ((mb >> 6) & 3) != 3 || reg != 7) {
                    r = EXEC_ERR_UNSUPPORTED;
                    goto done;
                }
                GATE_FEAT(CPU_FEAT_RDPID);
                FETCH8(mb);
                exec_i_reg_set(cpu, (mb & 7) | (md.rex_b ? 8 : 0), md.bits == 64 ? 8 : 4, 0);
                break;
            }
            if (reg == 1) {
                if (md.width == 8) {
                    GATE_FEAT(CPU_FEAT_CX16);
                } else {
                    GATE_FEAT(CPU_FEAT_CX8);
                }
            } else if (reg == 6) {
                GATE_FEAT(CPU_FEAT_RDRAND);
            } else if (reg == 7) {
                GATE_FEAT(CPU_FEAT_RDSEED);
            } else {
                r = EXEC_ERR_UNSUPPORTED; /* /0, /2../5 or REX.R */
                goto done;
            }
            FETCH8(mb);
            if (exec_i_decode_modrm(c, &ip, mb, &md, &rm)) {
                r = EXEC_ERR_TRUNCATED;
                goto done;
            }
            if (reg == 1) {
                int seg16 = c->segmented && c->bits == 16;
                uint16_t a0 = (uint16_t)rm.addr;
                if (rm.mod == 3) {
                    r = EXEC_ERR_UNSUPPORTED; /* CMPXCHG8B/16B need memory */
                    goto done;
                }
                if (md.width == 8) {
                    /* CMPXCHG16B: RDX:RAX vs m128; equal writes RCX:RBX. */
                    uint64_t lo = seg16 ? exec_i_mem_get_seg(c, rm.seg, a0, 8)
                                        : exec_i_mem_get(c, rm.addr, 8);
                    uint64_t hi;
                    if (c->step_err != EXEC_OK) {
                        goto done;
                    }
                    hi = seg16 ? exec_i_mem_get_seg(c, rm.seg, (uint16_t)(a0 + 8), 8)
                               : exec_i_mem_get(c, rm.addr + 8, 8);
                    if (c->step_err != EXEC_OK) {
                        goto done;
                    }
                    if (c->gpr[EXEC_AX] == lo && c->gpr[EXEC_DX] == hi) {
                        exec_i_set_flag(cpu, EXEC_F_ZF, 1);
                        if (seg16) {
                            exec_i_mem_put_seg(c, rm.seg, a0, 8, c->gpr[EXEC_BX]);
                            exec_i_mem_put_seg(c, rm.seg, (uint16_t)(a0 + 8), 8, c->gpr[EXEC_CX]);
                        } else {
                            exec_i_mem_put(c, rm.addr, 8, c->gpr[EXEC_BX]);
                            exec_i_mem_put(c, rm.addr + 8, 8, c->gpr[EXEC_CX]);
                        }
                        if (c->step_err != EXEC_OK) {
                            goto done;
                        }
                    } else {
                        exec_i_set_flag(cpu, EXEC_F_ZF, 0);
                        c->gpr[EXEC_AX] = lo;
                        c->gpr[EXEC_DX] = hi;
                    }
                } else {
                    /* CMPXCHG8B: EDX:EAX vs m64; equal writes ECX:EBX. */
                    uint64_t v = seg16 ? exec_i_mem_get_seg(c, rm.seg, a0, 8)
                                       : exec_i_mem_get(c, rm.addr, 8);
                    uint32_t lo, hi;
                    if (c->step_err != EXEC_OK) {
                        goto done;
                    }
                    lo = (uint32_t)v;
                    hi = (uint32_t)(v >> 32);
                    if ((uint32_t)c->gpr[EXEC_AX] == lo && (uint32_t)c->gpr[EXEC_DX] == hi) {
                        uint64_t repl = (uint64_t)(uint32_t)c->gpr[EXEC_BX] |
                                        ((uint64_t)(uint32_t)c->gpr[EXEC_CX] << 32);
                        exec_i_set_flag(cpu, EXEC_F_ZF, 1);
                        if (seg16) {
                            exec_i_mem_put_seg(c, rm.seg, a0, 8, repl);
                        } else {
                            exec_i_mem_put(c, rm.addr, 8, repl);
                        }
                        if (c->step_err != EXEC_OK) {
                            goto done;
                        }
                    } else {
                        exec_i_set_flag(cpu, EXEC_F_ZF, 0);
                        exec_i_reg_set(cpu, EXEC_AX, 4, lo);
                        exec_i_reg_set(cpu, EXEC_DX, 4, hi);
                    }
                }
                break;
            }
            {
                /* RDRAND (/6) / RDSEED (/7): register destination only;
                 * deterministic value from counters, IP and form selector. */
                uint64_t x;
                if (rm.mod != 3) {
                    r = EXEC_ERR_UNSUPPORTED;
                    goto done;
                }
                x = snap_ip ^ (cpu->insn_count * 0x9E3779B97F4A7C15ULL) ^ (cpu->cycle_count << 32) ^
                    (0xC7ULL << 8) ^ (uint64_t)reg;
                x ^= x >> 30;
                x *= 0xBF58476D1CE4E5B9ULL;
                x ^= x >> 27;
                x *= 0x94D049BB133111EBULL;
                x ^= x >> 31;
                x &= exec_i_width_mask(md.width);
                exec_i_reg_set(cpu, rm.rm, md.width, x);
                exec_i_set_flag(cpu, EXEC_F_CF, 1);
                exec_i_set_flag(cpu, EXEC_F_OF, 0);
                exec_i_set_flag(cpu, EXEC_F_SF, 0);
                exec_i_set_flag(cpu, EXEC_F_ZF, 0);
                exec_i_set_flag(cpu, EXEC_F_AF, 0);
                exec_i_set_flag(cpu, EXEC_F_PF, 0);
            }
            break;
        }
        if (cc == 0x0B) { /* UD2 (SDM Vol.2 UD2); requires i386 (ADR-0291 D2) */
            uint64_t nip = 0;
            GATE_FEAT(CPU_FEAT_I386);
            r = exec_i_raise_ud(c, snap_ip, &nip);
            if (r == EXEC_ERR_FAULT) {
                ip = nip;
            }
            goto done;
        }
        if (cc == 0xB9 || cc == 0xFF) { /* UD1 / UD0 (ADR-0323 D3); requires i80186 */
            uint64_t nip = 0;
            GATE_FEAT(CPU_FEAT_I80186);
            r = exec_i_raise_ud(c, snap_ip, &nip);
            if (r == EXEC_ERR_FAULT) {
                ip = nip;
            }
            goto done;
        }
        if (cc == 0xC3) { /* MOVNTI m32/m64, r32/r64 (ADR-0323 D2); requires sse2 */
            ModRM rm;
            int seg16 = (c->segmented && md.bits == 16);
            int w;
            uint64_t v;
            if (md.op66) {
                r = EXEC_ERR_UNSUPPORTED;
                goto done;
            }
            GATE_FEAT(CPU_FEAT_SSE2);
            DECODE_RM();
            if (rm.mod == 3) {
                r = EXEC_ERR_UNSUPPORTED;
                goto done;
            }
            w = (md.bits == 64 && md.rex_w) ? 8 : 4;
            if (seg16 && rm.addr_w == 4 && rm.addr > 0x10000u - (uint32_t)w) {
                r = EXEC_ERR_MEM_RANGE;
                goto done;
            }
            v = exec_i_reg_get(cpu, rm.reg, w);
            if (seg16) {
                exec_i_mem_put_seg(c, rm.seg, (uint16_t)rm.addr, w, v);
            } else {
                exec_i_mem_put(c, rm.addr, w, v);
            }
            if (c->step_err != EXEC_OK) {
                goto done;
            }
            break;
        }
        if (cc == 0x31) { /* RDTSC (SDM Vol.2 RDTSC); requires i586 (ADR-0291 D2) */
            uint64_t tsc = cpu->cycle_count;
            GATE_FEAT(CPU_FEAT_I586);
            exec_i_reg_set(cpu, EXEC_AX, 4, (uint32_t)tsc);
            exec_i_reg_set(cpu, EXEC_DX, 4, (uint32_t)(tsc >> 32));
            break;
        }
        if (cc == 0x33) { /* RDPMC (SDM Vol.2 RDPMC); requires i686 (ADR-0291 D2) */
            uint32_t sel = (uint32_t)cpu->gpr[EXEC_CX];
            uint64_t val;
            GATE_FEAT(CPU_FEAT_I686);
            if (sel == 0) {
                val = cpu->cycle_count;
            } else if (sel == 1) {
                val = cpu->insn_count;
            } else {
                r = EXEC_ERR_UNSUPPORTED;
                goto done;
            }
            exec_i_reg_set(cpu, EXEC_AX, 4, (uint32_t)val);
            exec_i_reg_set(cpu, EXEC_DX, 4, (uint32_t)(val >> 32));
            break;
        }
        if (cc == 0x30) { /* WRMSR (ADR-0324 M4) */
            uint32_t msr = (uint32_t)c->gpr[EXEC_CX];
            uint64_t val =
                (c->gpr[EXEC_AX] & 0xFFFFFFFFULL) | ((c->gpr[EXEC_DX] & 0xFFFFFFFFULL) << 32);
            r = exec_i_lm_wrmsr(c, msr, val);
            if (r != EXEC_OK) {
                int vec = exec_i_pm_err_to_vec(r);
                if (vec >= 0 && exec_i_pm_active(c)) {
                    r = exec_i_pm_raise_exc(c, vec, vec == 13, 0u, snap_ip, &ip, r);
                }
                goto done;
            }
            break;
        }
        if (cc == 0x32) { /* RDMSR (ADR-0324 M4) */
            uint32_t msr = (uint32_t)c->gpr[EXEC_CX];
            uint64_t val = 0;
            r = exec_i_lm_rdmsr(c, msr, &val);
            if (r != EXEC_OK) {
                int vec = exec_i_pm_err_to_vec(r);
                if (vec >= 0 && exec_i_pm_active(c)) {
                    r = exec_i_pm_raise_exc(c, vec, vec == 13, 0u, snap_ip, &ip, r);
                }
                goto done;
            }
            exec_i_reg_set(cpu, EXEC_AX, 4, (uint32_t)val);
            exec_i_reg_set(cpu, EXEC_DX, 4, (uint32_t)(val >> 32));
            break;
        }
        if (cc == 0x34 || cc == 0x35) { /* SYSENTER/SYSEXIT (ADR-0291 D3 / ADR-0324 M4) */
            GATE_FEAT(CPU_FEAT_I686);
            if (c->on_trap && c->on_trap(c->on_trap_user, EXEC_TRAP_SYSCALL, 0) != 0) {
                break; /* host handled: IP already advanced by 2 */
            }
            r = (cc == 0x34) ? exec_i_lm_sysenter(c, &ip)
                             : exec_i_lm_sysexit(c, md.rex_w != 0, &ip);
            if (r != EXEC_OK) {
                int vec = exec_i_pm_err_to_vec(r);
                if (vec >= 0 && exec_i_pm_active(c)) {
                    r = exec_i_pm_raise_exc(c, vec, vec == 13, 0u, snap_ip, &ip, r);
                }
                goto done;
            }
            break;
        }
        if (cc == 0x1E) { /* F3 0F 1E FA/FB: ENDBR64 / ENDBR32 (ADR-0294) */
            uint8_t mb = 0;
            if (md.rep != 1) {
                r = EXEC_ERR_UNSUPPORTED;
                goto done;
            }
            NEED(1);
            FETCH8(mb);
            if (mb != 0xFA && mb != 0xFB) {
                r = EXEC_ERR_UNSUPPORTED;
                goto done;
            }
            GATE_FEAT(CPU_FEAT_CET);
            break;
        }
        if (cc == 0x1F) { /* 0F 1F /0: multi-byte NOP r/m (ADR-0295 D2) */
            uint8_t mb = 0;
            int reg;
            ModRM rm;
            NEED(1);
            mb = exec_i_fetch_peek8(c, ip);
            reg = ((mb >> 3) & 7) | (md.rex_r ? 8 : 0);
            if (reg != 0) {
                r = EXEC_ERR_UNSUPPORTED;
                goto done;
            }
            GATE_FEAT(CPU_FEAT_I686);
            FETCH8(mb);
            if (exec_i_decode_modrm(c, &ip, mb, &md, &rm)) {
                r = EXEC_ERR_TRUNCATED;
                goto done;
            }
            break; /* no memory access / no bounds check */
        }
        if (cc == 0x18 || cc == 0x0D || cc == 0x1C) {
            /* PREFETCHh / PREFETCH / PREFETCHW / PREFETCHWT1 / CLDEMOTE (ADR-0294/0295) */
            uint8_t mb = 0;
            int mod, reg;
            ModRM rm;
            int seg16 = c->segmented && c->bits == 16;
            NEED(1);
            mb = exec_i_fetch_peek8(c, ip);
            mod = (mb >> 6) & 3;
            reg = ((mb >> 3) & 7) | (md.rex_r ? 8 : 0);
            if (mod == 3) {
                r = EXEC_ERR_UNSUPPORTED;
                goto done;
            }
            if (cc == 0x18) {
                if (reg > 3) {
                    r = EXEC_ERR_UNSUPPORTED;
                    goto done;
                }
                GATE_FEAT(CPU_FEAT_SSE);
            } else if (cc == 0x1C) {
                if (reg != 0) {
                    r = EXEC_ERR_UNSUPPORTED;
                    goto done;
                }
                GATE_FEAT(CPU_FEAT_CLDEMOTE);
            } else if (reg == 0) {
                GATE_FEAT(CPU_FEAT_AMD3DNOW);
            } else if (reg == 1) {
                GATE_FEAT(CPU_FEAT_PREFETCHW);
            } else if (reg == 2) {
                GATE_FEAT(CPU_FEAT_PREFETCHWT1);
            } else {
                r = EXEC_ERR_UNSUPPORTED;
                goto done;
            }
            FETCH8(mb);
            if (exec_i_decode_modrm(c, &ip, mb, &md, &rm)) {
                r = EXEC_ERR_TRUNCATED;
                goto done;
            }
            if (seg16) {
                uint64_t a = exec_i_seg_lin(c, rm.seg, (uint16_t)rm.addr);
                if (!exec_i_mem_range_ok(c, a, 1)) {
                    r = EXEC_ERR_MEM_RANGE;
                    goto done;
                }
            } else if (!c->wrap_64k && !exec_i_mem_range_ok(c, rm.addr, 1)) {
                r = EXEC_ERR_MEM_RANGE;
                goto done;
            }
            break; /* bounds-checked no-op */
        }
        if (cc == 0x00) { /* 0F 00: SLDT/STR/LLDT/LTR (ADR-0324 M2a) */
            ModRM rm;
            uint8_t mb0 = 0;
            NEED(1);
            FETCH8(mb0);
            if (exec_i_decode_modrm(c, &ip, mb0, &md, &rm)) {
                r = EXEC_ERR_TRUNCATED;
                goto done;
            }
            r = exec_i_pm_exec_0f00(c, &md, &rm);
            if (r != EXEC_OK) {
                goto done;
            }
            break;
        }
        if (cc == 0x20 || cc == 0x22) { /* MOV r32/64, CRn / MOV CRn, r32/64 (ADR-0324 M2a) */
            uint8_t mbc = 0;
            int cr_idx, gpr_idx;
            NEED(1);
            FETCH8(mbc);
            cr_idx = ((mbc >> 3) & 7) | (md.rex_r ? 8 : 0);
            gpr_idx = (mbc & 7) | (md.rex_b ? 8 : 0);
            if (cc == 0x20) {
                uint64_t val = 0;
                r = exec_i_pm_get_cr(c, cr_idx, &val);
                if (r != EXEC_OK) {
                    goto done;
                }
                exec_i_reg_set(c, gpr_idx, md.bits == 64 ? 8 : 4, val);
            } else {
                uint64_t val = exec_i_reg_get(c, gpr_idx, md.bits == 64 ? 8 : 4);
                r = exec_i_pm_set_cr(c, cr_idx, val);
                if (r != EXEC_OK) {
                    goto done;
                }
            }
            break;
        }
        if (cc == 0x01) { /* 0F 01: XGETBV (D0), XSETBV (D1), RDTSCP (F9) (ADR-0291) */
            uint8_t mb = 0;
            int mod, reg, rm;
            uint64_t ip_saved = ip;
            NEED(1);
            FETCH8(mb);
            mod = (mb >> 6) & 3;
            reg = ((mb >> 3) & 7) | (md.rex_r ? 8 : 0);
            rm = (mb & 7) | (md.rex_b ? 8 : 0);
            if (reg == 4 || reg == 6 || (mod != 3 && (reg <= 3 || reg == 7))) {
                ModRM mrm;
                ip = ip_saved;
                NEED(1);
                FETCH8(mb);
                if (exec_i_decode_modrm(c, &ip, mb, &md, &mrm)) {
                    r = EXEC_ERR_TRUNCATED;
                    goto done;
                }
                r = exec_i_pm_exec_0f01_mem(c, &md, &mrm);
                if (r != EXEC_OK) {
                    goto done;
                }
                break;
            }
            if (mod == 3 && reg == 5 && rm == 0) { /* SERIALIZE (0F 01 E8) (ADR-0294) */
                GATE_FEAT(CPU_FEAT_SERIALIZE);
                break;
            }
            if (mod == 3 && reg == 7 && rm == 0) { /* SWAPGS (0F 01 F8, ADR-0324 M4) */
                r = exec_i_lm_swapgs(c, md.bits);
                if (r != EXEC_OK) {
                    int vec = exec_i_pm_err_to_vec(r);
                    if (vec >= 0 && exec_i_pm_active(c)) {
                        r = exec_i_pm_raise_exc(c, vec, vec == 13, 0u, snap_ip, &ip, r);
                    }
                    goto done;
                }
                break;
            }
            if (mod == 3 && reg == 7 && rm == 1) { /* RDTSCP (0F 01 F9) */
                uint64_t tsc = cpu->cycle_count;
                GATE_FEAT(CPU_FEAT_RDTSCP);
                exec_i_reg_set(cpu, EXEC_AX, 4, (uint32_t)tsc);
                exec_i_reg_set(cpu, EXEC_DX, 4, (uint32_t)(tsc >> 32));
                exec_i_reg_set(cpu, EXEC_CX, 4, 0);
                break;
            }
            if (mod == 3 && reg == 2 && rm == 0) { /* XGETBV (0F 01 D0) */
                uint64_t xcr0;
                GATE_FEAT(CPU_FEAT_XSAVE);
                if ((uint32_t)cpu->gpr[EXEC_CX] != 0) {
                    r = EXEC_ERR_UNSUPPORTED;
                    goto done;
                }
                xcr0 = exec_i_xcr0_mask(cpu->profile);
                exec_i_reg_set(cpu, EXEC_AX, 4, (uint32_t)xcr0);
                exec_i_reg_set(cpu, EXEC_DX, 4, (uint32_t)(xcr0 >> 32));
                break;
            }
            if (mod == 3 && reg == 2 && rm == 1) { /* XSETBV (0F 01 D1) */
                uint64_t val, sup;
                GATE_FEAT(CPU_FEAT_XSAVE);
                if ((uint32_t)cpu->gpr[EXEC_CX] != 0) {
                    r = EXEC_ERR_UNSUPPORTED;
                    goto done;
                }
                val = (uint64_t)(uint32_t)cpu->gpr[EXEC_AX] |
                      ((uint64_t)(uint32_t)cpu->gpr[EXEC_DX] << 32);
                sup = exec_i_xcr0_mask(cpu->profile);
                if ((val & 1ULL) == 0 || (val & ~sup) != 0 ||
                    ((val & (1ULL << 2)) != 0 && (val & (1ULL << 1)) == 0) ||
                    ((val & 0xE0ULL) != 0 && (val & 0x06ULL) != 0x06ULL)) {
                    r = EXEC_ERR_UNSUPPORTED;
                    goto done;
                }
                break; /* validated no-op */
            }
            r = EXEC_ERR_UNSUPPORTED;
            goto done;
        }
        if (cc == 0x38) { /* 0F 38: MOVBE, CRC32, ADCX/ADOX (ADR-0292/0293) */
            uint8_t op3 = 0;
            ModRM rm;
            NEED(1);
            FETCH8(op3);
            if (md.rep == 2 && (op3 == 0xF0 || op3 == 0xF1)) {
                /* F2 0F 38 F0/F1: CRC32 (ADR-0293 D3); sse42 */
                int dst_w, src_w;
                uint64_t src;
                uint32_t crc;
                if (cpu->bits == 16 || (op3 == 0xF0 && md.op66) ||
                    (op3 == 0xF1 && md.op66 && md.rex_w)) {
                    r = EXEC_ERR_UNSUPPORTED;
                    goto done;
                }
                dst_w = md.rex_w ? 8 : 4;
                if (op3 == 0xF0) {
                    src_w = 1;
                } else if (md.op66) {
                    src_w = 2;
                } else {
                    src_w = dst_w;
                }
                GATE_FEAT(CPU_FEAT_SSE42);
                DECODE_RM();
                src = exec_i_rm_get(cpu, &rm, src_w, md.rex);
                if (cpu->step_err != EXEC_OK) {
                    goto done;
                }
                crc = (uint32_t)exec_i_op_get(cpu, rm.reg, dst_w, md.rex);
                for (int i = 0; i < src_w; i++) {
                    crc = exec_i_crc32c_byte(crc, (uint8_t)((src >> (i * 8)) & 0xFFu));
                }
                exec_i_op_set(cpu, rm.reg, dst_w, md.rex, (uint64_t)crc);
                break;
            }
            if (op3 == 0xF6) {
                /* 66 0F 38 F6: ADCX; F3 0F 38 F6: ADOX (ADR-0293 D4); adx */
                int is_adcx = (md.op66 && md.rep == 0);
                int is_adox = (md.rep == 1 && !md.op66);
                int w, cin, cout = 0;
                uint64_t dst, src, res;
                if (cpu->bits == 16 || (!is_adcx && !is_adox)) {
                    r = EXEC_ERR_UNSUPPORTED;
                    goto done;
                }
                w = md.rex_w ? 8 : 4;
                GATE_FEAT(CPU_FEAT_ADX);
                DECODE_RM();
                src = exec_i_rm_get(cpu, &rm, w, md.rex);
                if (cpu->step_err != EXEC_OK) {
                    goto done;
                }
                dst = exec_i_op_get(cpu, rm.reg, w, md.rex);
                cin = is_adcx ? exec_flag_get(cpu, EXEC_F_CF) : exec_flag_get(cpu, EXEC_F_OF);
                res = exec_i_add_carry(dst, src, cin, w, &cout);
                exec_i_op_set(cpu, rm.reg, w, md.rex, res);
                exec_i_set_flag(cpu, is_adcx ? EXEC_F_CF : EXEC_F_OF, cout);
                break;
            }
            if (md.rep != 0 || (op3 != 0xF0 && op3 != 0xF1)) {
                r = EXEC_ERR_UNSUPPORTED;
                goto done;
            }
            GATE_FEAT(CPU_FEAT_MOVBE);
            DECODE_RM();
            if (rm.mod == 3) {
                r = EXEC_ERR_UNSUPPORTED; /* memory operand only */
                goto done;
            }
            if (op3 == 0xF0) {
                uint64_t v = exec_i_rm_get(cpu, &rm, md.width, md.rex);
                if (cpu->step_err != EXEC_OK) {
                    goto done;
                }
                exec_i_op_set(cpu, rm.reg, md.width, md.rex, exec_i_bswap(v, md.width));
            } else {
                uint64_t v = exec_i_op_get(cpu, rm.reg, md.width, md.rex);
                exec_i_rm_put(cpu, &rm, md.width, md.rex, exec_i_bswap(v, md.width));
                if (cpu->step_err != EXEC_OK) {
                    goto done;
                }
            }
            break;
        }
        if (cc ==
            0xAE) { /* 0F AE: FXSAVE/FXRSTOR, LDMXCSR/STMXCSR, fences, CLFLUSH (ADR-0291/0292) */
            uint8_t mb = 0;
            int mod, reg, rm_idx;
            ModRM rm;
            int seg16 = c->segmented && c->bits == 16;
            NEED(1);
            mb = exec_i_fetch_peek8(c, ip);
            mod = (mb >> 6) & 3;
            reg = ((mb >> 3) & 7) | (md.rex_r ? 8 : 0);
            rm_idx = (mb & 7) | (md.rex_b ? 8 : 0);
            if (md.rep == 1 && mod == 3 && ((mb >> 3) & 7) <= 3) {
                /* F3 0F AE /0..3: RDFSBASE/RDGSBASE/WRFSBASE/WRGSBASE (ADR-0316 D2). */
                int raw_reg = (mb >> 3) & 7;
                int w = md.rex_w ? 8 : 4;
                if (md.bits != 64) {
                    r = EXEC_ERR_UNSUPPORTED;
                    goto done;
                }
                GATE_FEAT(CPU_FEAT_FSGSBASE);
                FETCH8(mb);
                if (raw_reg == 0) {
                    exec_i_reg_set(cpu, rm_idx, w, c->fs_base);
                } else if (raw_reg == 1) {
                    exec_i_reg_set(cpu, rm_idx, w, c->gs_base);
                } else if (raw_reg == 2) {
                    c->fs_base = exec_i_reg_get(cpu, rm_idx, w);
                } else {
                    c->gs_base = exec_i_reg_get(cpu, rm_idx, w);
                }
                break;
            }
            if (md.rep != 0) {
                r = EXEC_ERR_UNSUPPORTED; /* F3 0F AE only for FSGSBASE (ADR-0316 D2) */
                goto done;
            }
            if (mod == 3 && (reg == 5 || reg == 6 || reg == 7) && rm_idx == 0) {
                /* LFENCE (E8), MFENCE (F0), SFENCE (F8) */
                GATE_FEAT(CPU_FEAT_SSE2);
                FETCH8(mb);
                break; /* no-op in single-threaded interpreter */
            }
            if (mod != 3 && (reg == 7 || (reg == 6 && md.op66))) {
                /* CLFLUSH / CLFLUSHOPT (/7), CLWB (66 /6) (ADR-0292/0293) */
                GATE_FEAT(CPU_FEAT_SSE2);
                FETCH8(mb);
                if (exec_i_decode_modrm(c, &ip, mb, &md, &rm)) {
                    r = EXEC_ERR_TRUNCATED;
                    goto done;
                }
                if (seg16) {
                    uint64_t a = exec_i_seg_lin(c, rm.seg, (uint16_t)rm.addr);
                    if (!exec_i_mem_range_ok(c, a, 1)) {
                        r = EXEC_ERR_MEM_RANGE;
                        goto done;
                    }
                } else if (!c->wrap_64k && !exec_i_mem_range_ok(c, rm.addr, 1)) {
                    r = EXEC_ERR_MEM_RANGE;
                    goto done;
                }
                break; /* bounds-checked no-op */
            }
            if (mod != 3 && (reg == 2 || reg == 3)) { /* LDMXCSR (/2), STMXCSR (/3) */
                GATE_FEAT(CPU_FEAT_SSE);
                FETCH8(mb);
                if (exec_i_decode_modrm(c, &ip, mb, &md, &rm)) {
                    r = EXEC_ERR_TRUNCATED;
                    goto done;
                }
                if (seg16) {
                    uint16_t a0 = (uint16_t)rm.addr;
                    for (uint16_t k = 0; k < 4; k++) {
                        uint64_t a = exec_i_seg_lin(c, rm.seg, (uint16_t)(a0 + k));
                        if (!exec_i_mem_range_ok(c, a, 1)) {
                            r = EXEC_ERR_MEM_RANGE;
                            goto done;
                        }
                    }
                    if (reg == 3) {
                        exec_i_mem_put_seg(c, rm.seg, a0, 4, 0x00001F80u);
                    } else {
                        (void)exec_i_mem_get_seg(c, rm.seg, a0, 4);
                    }
                } else {
                    if (!c->wrap_64k && !exec_i_mem_range_ok(c, rm.addr, 4)) {
                        r = EXEC_ERR_MEM_RANGE;
                        goto done;
                    }
                    if (reg == 3) {
                        exec_i_mem_put(c, rm.addr, 4, 0x00001F80u);
                    } else {
                        (void)exec_i_mem_get(c, rm.addr, 4);
                    }
                }
                if (c->step_err != EXEC_OK) {
                    goto done;
                }
                break;
            }
            if (reg != 0 && reg != 1) {
                r = EXEC_ERR_UNSUPPORTED; /* remaining 0F AE forms rejected before gate */
                goto done;
            }
            GATE_FEAT(CPU_FEAT_FXSR);
            FETCH8(mb);
            if (exec_i_decode_modrm(c, &ip, mb, &md, &rm)) {
                r = EXEC_ERR_TRUNCATED;
                goto done;
            }
            if (rm.mod == 3) {
                r = EXEC_ERR_UNSUPPORTED; /* memory operand only (AS103) */
                goto done;
            }
            if (seg16) {
                uint16_t a0 = (uint16_t)rm.addr;
                for (uint16_t k = 0; k < 512; k++) {
                    uint64_t a = exec_i_seg_lin(c, rm.seg, (uint16_t)(a0 + k));
                    if (!exec_i_mem_range_ok(c, a, 1)) {
                        r = EXEC_ERR_MEM_RANGE;
                        goto done;
                    }
                }
                if (reg == 0) {
                    for (uint16_t k = 0; k < 512; k += 8) {
                        uint64_t w = 0;
                        if (k == 0) {
                            w = 0x000000FF0000037FULL; /* FCW=0x037F @0, FTW=0xFF @4 */
                        } else if (k == 24) {
                            w = 0x0000FFFF00001F80ULL; /* MXCSR=0x1F80 @24, MASK=0xFFFF @28 */
                        }
                        exec_i_mem_put_seg(c, rm.seg, (uint16_t)(a0 + k), 8, w);
                        if (c->step_err != EXEC_OK) {
                            goto done;
                        }
                    }
                } else {
                    for (uint16_t k = 0; k < 512; k += 8) {
                        (void)exec_i_mem_get_seg(c, rm.seg, (uint16_t)(a0 + k), 8);
                        if (c->step_err != EXEC_OK) {
                            goto done;
                        }
                    }
                }
            } else {
                if (!c->wrap_64k && !exec_i_mem_range_ok(c, rm.addr, 512)) {
                    r = EXEC_ERR_MEM_RANGE;
                    goto done;
                }
                if (reg == 0) {
                    for (uint64_t k = 0; k < 512; k += 8) {
                        uint64_t w = 0;
                        if (k == 0) {
                            w = 0x000000FF0000037FULL;
                        } else if (k == 24) {
                            w = 0x0000FFFF00001F80ULL;
                        }
                        exec_i_mem_put(c, rm.addr + k, 8, w);
                        if (c->step_err != EXEC_OK) {
                            goto done;
                        }
                    }
                } else {
                    for (uint64_t k = 0; k < 512; k += 8) {
                        (void)exec_i_mem_get(c, rm.addr + k, 8);
                        if (c->step_err != EXEC_OK) {
                            goto done;
                        }
                    }
                }
            }
            break;
        }
        if (cc >= 0x80 && cc <= 0x8F) { /* Jcc rel16 / rel32 (ADR-0323 D1) */
            uint64_t d;
            int dw;
            if (md.bits == 16) {
                GATE_FEAT(CPU_FEAT_I386);
            }
            dw = (md.bits != 64 && md.width == 2) ? 2 : 4;
            NEED(dw);
            d = exec_i_fetch_le(c, &ip, dw, md.bits);
            if (exec_i_jcc_taken(cpu, cc & 0x0F)) {
                ip = (uint64_t)((int64_t)ip + (int64_t)exec_i_sign_extend(d, dw));
                if (dw == 2) {
                    ip &= 0xFFFFu;
                }
            }
            break;
        }
        r = EXEC_ERR_UNSUPPORTED;
        goto done;
    }
    case 0x70:
    case 0x71:
    case 0x72:
    case 0x73:
    case 0x74:
    case 0x75:
    case 0x76:
    case 0x77:
    case 0x78:
    case 0x79:
    case 0x7A:
    case 0x7B:
    case 0x7C:
    case 0x7D:
    case 0x7E:
    case 0x7F: { /* Jcc rel8 */
        uint64_t d;
        NEED(1);
        d = exec_i_fetch_le(c, &ip, 1, md.bits);
        if (exec_i_jcc_taken(cpu, op & 0x0F)) {
            ip = (uint64_t)((int64_t)ip + (int64_t)exec_i_sign_extend(d, 1));
            if (md.bits == 16) {
                ip = (uint16_t)ip;
            }
        }
        break;
    }
    case 0xE8: { /* CALL rel16/rel32 */
        int nb = md.bits == 16 ? 2 : (md.width == 2 ? 2 : 4);
        int sp_w = md.bits == 16 ? 2 : (md.bits == 32 ? 4 : 8);
        uint64_t d, step, sp;
        NEED(nb);
        d = exec_i_fetch_le(c, &ip, nb, md.bits);
        d = exec_i_sign_extend(d, nb);
        step = (uint64_t)md.stack_w;
        sp = exec_i_reg_get(c, EXEC_SP, sp_w) - step;
        exec_i_stack_put(cpu, &md, sp, md.stack_w, ip);
        exec_i_reg_set(cpu, EXEC_SP, sp_w, sp);
        ip = (uint64_t)((int64_t)ip + (int64_t)d);
        if (md.bits == 16) {
            ip = (uint16_t)ip;
        }
        break;
    }
    case 0x9A:
    case 0xEA: { /* far CALL/JMP ptr16:16 / ptr16:32 */
        uint64_t new_ip, new_cs;
        if (exec_i_pm_active(c)) {
            int off_w = md.width == 2 ? 2 : 4;
            NEED(off_w + 2);
            new_ip = exec_i_fetch_le(c, &ip, off_w, md.bits);
            new_cs = exec_i_fetch_le(c, &ip, 2, 16);
            if (op == 0x9A) {
                r = exec_i_pm_far_call(c, (uint16_t)new_cs, new_ip, ip, snap_ip, &ip);
            } else {
                r = exec_i_pm_far_jmp(c, (uint16_t)new_cs, new_ip, snap_ip, &ip);
            }
            if (r != EXEC_OK) {
                goto done;
            }
            break;
        }
        if (!(c->segmented && md.bits == 16)) {
            r = EXEC_ERR_UNSUPPORTED;
            goto done;
        }
        NEED(4);
        new_ip = exec_i_fetch_le(c, &ip, 2, 16);
        new_cs = exec_i_fetch_le(c, &ip, 2, 16);
        if (op == 0x9A) {
            uint64_t cur_sp = exec_i_reg_get(cpu, EXEC_SP, 2);
            uint16_t sp1 = (uint16_t)(cur_sp - 2);
            uint16_t sp2 = (uint16_t)(cur_sp - 4);
            exec_i_stack_put(cpu, &md, sp1, 2, c->seg[0]);
            exec_i_stack_put(cpu, &md, sp2, 2, (uint16_t)ip);
            exec_i_reg_set(cpu, EXEC_SP, 2, sp2);
        }
        c->seg[0] = (uint16_t)new_cs;
        ip = (uint16_t)new_ip;
        break;
    }
    case 0xCA:
    case 0xCB: { /* RETF [imm16] */
        uint64_t imm = 0, sp, new_ip, new_cs;
        if (exec_i_pm_active(c)) {
            if (op == 0xCA) {
                NEED(2);
                imm = exec_i_fetch_le(c, &ip, 2, 16);
            }
            r = exec_i_pm_far_ret(c, imm, snap_ip, &ip);
            if (r != EXEC_OK) {
                goto done;
            }
            break;
        }
        if (!(c->segmented && md.bits == 16)) {
            r = EXEC_ERR_UNSUPPORTED;
            goto done;
        }
        if (op == 0xCA) {
            NEED(2);
            imm = exec_i_fetch_le(c, &ip, 2, 16);
        }
        sp = exec_i_reg_get(cpu, EXEC_SP, 2);
        new_ip = exec_i_stack_get(cpu, &md, sp, 2);
        new_cs = exec_i_stack_get(cpu, &md, (uint16_t)(sp + 2), 2);
        exec_i_reg_set(cpu, EXEC_SP, 2, (uint16_t)(sp + 4 + imm));
        c->seg[0] = (uint16_t)new_cs;
        ip = (uint16_t)new_ip;
        break;
    }
    case 0xC2: { /* RET imm16 (ADR-0287 D4) */
        int sp_w = md.bits == 16 ? 2 : (md.bits == 32 ? 4 : 8);
        uint64_t imm, sp, target;
        NEED(2);
        imm = exec_i_fetch_le(c, &ip, 2, md.bits);
        sp = exec_i_reg_get(cpu, EXEC_SP, sp_w);
        target = exec_i_stack_get(cpu, &md, sp, md.stack_w);
        exec_i_reg_set(cpu, EXEC_SP, sp_w, sp + (uint64_t)md.stack_w + imm);
        ip = target;
        break;
    }
    case 0xC3: { /* RET */
        int sp_w = md.bits == 16 ? 2 : (md.bits == 32 ? 4 : 8);
        uint64_t sp = exec_i_reg_get(c, EXEC_SP, sp_w);
        uint64_t target = exec_i_stack_get(cpu, &md, sp, md.stack_w);
        exec_i_reg_set(cpu, EXEC_SP, sp_w, sp + (uint64_t)md.stack_w);
        ip = target;
        break;
    }
    case 0x50:
    case 0x51:
    case 0x52:
    case 0x53:
    case 0x54:
    case 0x55:
    case 0x56:
    case 0x57: { /* PUSH r16/r32/r64 */
        int sp_w = md.bits == 16 ? 2 : (md.bits == 32 ? 4 : 8);
        int src_w = md.stack_w == 8 ? 8 : md.width;
        uint64_t step = (uint64_t)md.stack_w;
        uint64_t sp = exec_i_reg_get(c, EXEC_SP, sp_w) - step;
        exec_i_stack_put(cpu, &md, sp, md.stack_w,
                         exec_i_reg_get(c, (op & 7) | (md.rex_b ? 8 : 0), src_w));
        exec_i_reg_set(cpu, EXEC_SP, sp_w, sp);
        break;
    }
    case 0x58:
    case 0x59:
    case 0x5A:
    case 0x5B:
    case 0x5C:
    case 0x5D:
    case 0x5E:
    case 0x5F: { /* POP r16/r32/r64 */
        int sp_w = md.bits == 16 ? 2 : (md.bits == 32 ? 4 : 8);
        int dst_w = md.stack_w == 8 ? 8 : md.width;
        int dst = (op & 7) | (md.rex_b ? 8 : 0);
        uint64_t step = (uint64_t)md.stack_w;
        uint64_t sp = exec_i_reg_get(c, EXEC_SP, sp_w);
        uint64_t val = exec_i_stack_get(cpu, &md, sp, md.stack_w);
        /* Intel SDM Vol. 2B POP: advance SP before writing dst so POP SP/ESP/RSP
         * keeps the popped value rather than sp + step. */
        exec_i_reg_set(cpu, EXEC_SP, sp_w, sp + step);
        exec_i_reg_set(cpu, dst, dst_w, val);
        break;
    }
    case 0x60: { /* PUSHA (ADR-0288 D3): 16/32-bit modes only */
        static const int order[8] = {EXEC_AX, EXEC_CX, EXEC_DX, EXEC_BX,
                                     -1,      EXEC_BP, EXEC_SI, EXEC_DI};
        int sp_w = md.bits == 16 ? 2 : (md.bits == 32 ? 4 : 8);
        int w = md.width;
        uint64_t step = (uint64_t)md.stack_w;
        uint64_t sp = exec_i_reg_get(cpu, EXEC_SP, sp_w);
        uint64_t orig_sp = sp;
        if (md.bits == 64) {
            r = EXEC_ERR_UNSUPPORTED;
            goto done;
        }
        GATE_FEAT(CPU_FEAT_I80186);
        for (int i = 0; i < 8; i++) {
            uint64_t v = order[i] < 0 ? orig_sp : exec_i_reg_get(cpu, order[i], w);
            sp = (sp - step) & exec_i_width_mask(sp_w);
            exec_i_stack_put(cpu, &md, sp, md.stack_w, v);
        }
        exec_i_reg_set(cpu, EXEC_SP, sp_w, sp);
        break;
    }
    case 0x61: { /* POPA (ADR-0288 D3): 16/32-bit modes only */
        static const int order[8] = {EXEC_DI, EXEC_SI, EXEC_BP, -1,
                                     EXEC_BX, EXEC_DX, EXEC_CX, EXEC_AX};
        int sp_w = md.bits == 16 ? 2 : (md.bits == 32 ? 4 : 8);
        int w = md.width;
        uint64_t step = (uint64_t)md.stack_w;
        uint64_t sp = exec_i_reg_get(cpu, EXEC_SP, sp_w);
        if (md.bits == 64) {
            r = EXEC_ERR_UNSUPPORTED;
            goto done;
        }
        GATE_FEAT(CPU_FEAT_I80186);
        for (int i = 0; i < 8; i++) {
            uint64_t v = exec_i_stack_get(cpu, &md, sp, md.stack_w);
            sp = (sp + step) & exec_i_width_mask(sp_w);
            if (order[i] >= 0) {
                exec_i_reg_set(cpu, order[i], w, v);
            }
        }
        exec_i_reg_set(cpu, EXEC_SP, sp_w, sp);
        break;
    }
    case 0x6A: { /* PUSH imm8 (ADR-0288 D3): sign-extended to the stack slot */
        int sp_w = md.bits == 16 ? 2 : (md.bits == 32 ? 4 : 8);
        uint64_t step = (uint64_t)md.stack_w;
        uint64_t v, sp;
        GATE_FEAT(CPU_FEAT_I80186);
        NEED(1);
        v = exec_i_fetch_le(c, &ip, 1, md.bits);
        v = exec_i_sign_extend(v, 1) & exec_i_width_mask(md.stack_w);
        sp = (exec_i_reg_get(cpu, EXEC_SP, sp_w) - step) & exec_i_width_mask(sp_w);
        exec_i_stack_put(cpu, &md, sp, md.stack_w, v);
        exec_i_reg_set(cpu, EXEC_SP, sp_w, sp);
        break;
    }
    case 0x68: { /* PUSH imm16/imm32 (ADR-0288 D3) */
        int sp_w = md.bits == 16 ? 2 : (md.bits == 32 ? 4 : 8);
        int nb = md.width == 2 ? 2 : 4;
        uint64_t step = (uint64_t)md.stack_w;
        uint64_t v, sp;
        GATE_FEAT(CPU_FEAT_I80186);
        NEED(nb);
        v = exec_i_fetch_le(c, &ip, nb, md.bits);
        if (nb == 4) {
            v = exec_i_sign_extend(v, 4);
        }
        v &= exec_i_width_mask(md.stack_w);
        sp = (exec_i_reg_get(cpu, EXEC_SP, sp_w) - step) & exec_i_width_mask(sp_w);
        exec_i_stack_put(cpu, &md, sp, md.stack_w, v);
        exec_i_reg_set(cpu, EXEC_SP, sp_w, sp);
        break;
    }
    case 0x69:
    case 0x6B: { /* IMUL r, r/m, imm16/32 or imm8 (ADR-0288 D3) */
        ModRM rm;
        int nb = op == 0x6B ? 1 : (md.width == 2 ? 2 : 4);
        uint64_t imm, a, lo, hi, expect_hi;
        GATE_FEAT(CPU_FEAT_I80186);
        DECODE_RM();
        NEED(nb);
        imm = exec_i_sign_extend(exec_i_fetch_le(c, &ip, nb, md.bits), nb);
        a = exec_i_rm_get(cpu, &rm, md.width, md.rex);
        exec_i_imul_prod(a, imm, md.width, &lo, &hi);
        exec_i_op_set(cpu, rm.reg, md.width, md.rex, lo);
        expect_hi = (lo & (1ULL << (md.width * 8 - 1))) ? exec_i_width_mask(md.width) : 0;
        exec_i_set_flag(cpu, EXEC_F_CF, hi != expect_hi);
        exec_i_set_flag(cpu, EXEC_F_OF, hi != expect_hi);
        break;
    }
    case 0xC8: { /* ENTER imm16, imm8 (ADR-0288 D3): frame width = stack slot */
        int sp_w = md.bits == 16 ? 2 : (md.bits == 32 ? 4 : 8);
        int w = md.stack_w;
        uint64_t step = (uint64_t)md.stack_w;
        uint64_t alloc, level, sp, bp, frame_temp;
        GATE_FEAT(CPU_FEAT_I80186);
        NEED(3);
        alloc = exec_i_fetch_le(c, &ip, 2, md.bits);
        level = exec_i_fetch_le(c, &ip, 1, md.bits) & 31u;
        bp = exec_i_reg_get(cpu, EXEC_BP, w);
        sp = (exec_i_reg_get(cpu, EXEC_SP, sp_w) - step) & exec_i_width_mask(sp_w);
        exec_i_stack_put(cpu, &md, sp, md.stack_w, bp);
        frame_temp = sp;
        if (level > 0) {
            for (uint64_t i = 1; i < level; i++) {
                uint64_t v;
                bp = (bp - step) & exec_i_width_mask(w);
                v = exec_i_stack_get(cpu, &md, bp, md.stack_w);
                sp = (sp - step) & exec_i_width_mask(sp_w);
                exec_i_stack_put(cpu, &md, sp, md.stack_w, v);
            }
            sp = (sp - step) & exec_i_width_mask(sp_w);
            exec_i_stack_put(cpu, &md, sp, md.stack_w, frame_temp);
        }
        exec_i_reg_set(cpu, EXEC_BP, w, frame_temp);
        sp = (sp - alloc) & exec_i_width_mask(sp_w);
        exec_i_reg_set(cpu, EXEC_SP, sp_w, sp);
        break;
    }
    case 0xC5:   /* LDS r16, m16:16 (segmented 16-bit real mode, ADR-0320 D1) */
    case 0xC4: { /* LES r16, m16:16 (16-bit real mode) / VEX3 GPR (32/64-bit) */
        uint8_t b1, b2, vop;
        int mmmmm, vex_w, vvvv, raw_vvvv, vex_l, pp;
        ModRM rm;
        uint64_t src, dst, mask;
        if (op == 0xC5 || md.bits == 16) {
            uint64_t off16, seg16;
            uint8_t mb;
            if (!c->segmented || md.bits != 16 || md.lock || md.rep || md.op66) {
                r = EXEC_ERR_UNSUPPORTED;
                goto done;
            }
            NEED(1);
            FETCH8(mb);
            if (exec_i_decode_modrm(c, &ip, mb, &md, &rm)) {
                r = EXEC_ERR_TRUNCATED;
                goto done;
            }
            if (rm.mod == 3) {
                r = EXEC_ERR_UNSUPPORTED;
                goto done;
            }
            if (rm.addr_w == 4 && rm.addr > 0xFFFCu) {
                r = EXEC_ERR_MEM_RANGE;
                goto done;
            }
            off16 = exec_i_mem_get_seg(c, rm.seg, (uint16_t)rm.addr, 2);
            seg16 = exec_i_mem_get_seg(c, rm.seg, (uint16_t)(rm.addr + 2), 2);
            if (c->step_err != EXEC_OK) {
                r = c->step_err;
                goto done;
            }
            exec_i_reg_set(c, rm.reg, 2, off16);
            c->seg[op == 0xC5 ? 1 : 2] = (uint16_t)seg16;
            break;
        }
        if (md.op66 || md.rex || md.rep || md.lock) {
            r = EXEC_ERR_UNSUPPORTED;
            goto done;
        }
        NEED(2);
        FETCH8(b1);
        FETCH8(b2);
        if (cpu->bits != 64 && (b1 & 0xC0) != 0xC0) {
            r = EXEC_ERR_UNSUPPORTED; /* LES in 32-bit mode */
            goto done;
        }
        mmmmm = b1 & 0x1F;
        vex_w = (b2 >> 7) & 1;
        raw_vvvv = (~b2 >> 3) & 0x0F;
        vvvv = raw_vvvv & (cpu->bits == 64 ? 0x0F : 0x07);
        vex_l = (b2 >> 2) & 1;
        pp = b2 & 3;
        if ((mmmmm != 2 && mmmmm != 3) || vex_l != 0 || (vex_w != 0 && cpu->bits != 64)) {
            r = EXEC_ERR_UNSUPPORTED;
            goto done;
        }
        md.rex_r = (cpu->bits == 64) ? ((~b1 >> 7) & 1) : 0;
        md.rex_x = (cpu->bits == 64) ? ((~b1 >> 6) & 1) : 0;
        md.rex_b = (cpu->bits == 64) ? ((~b1 >> 5) & 1) : 0;
        md.width = (cpu->bits == 64 && vex_w) ? 8 : 4;
        mask = exec_i_width_mask(md.width);

        NEED(1);
        FETCH8(vop);
        if (mmmmm == 3) { /* 0F3A: RORX (VEX.L0.F2.0F3A F0 /r ib, BMI2) */
            uint8_t imm8;
            int wbits = md.width * 8;
            int cnt;
            if (pp != 3 || vop != 0xF0 || raw_vvvv != 0) {
                r = EXEC_ERR_UNSUPPORTED;
                goto done;
            }
            GATE_FEAT(CPU_FEAT_BMI2);
            DECODE_RM();
            NEED(1);
            FETCH8(imm8);
            src = exec_i_rm_get(cpu, &rm, md.width, md.rex);
            if (cpu->step_err != EXEC_OK) {
                goto done;
            }
            cnt = (int)(imm8 & (wbits - 1));
            dst = (cnt == 0) ? (src & mask) : (((src >> cnt) | (src << (wbits - cnt))) & mask);
            exec_i_reg_set(cpu, rm.reg, md.width, dst);
            break;
        }
        if (vop == 0xF2 && pp == 0) { /* ANDN r, vvvv, r/m (BMI1) */
            uint64_t s1;
            GATE_FEAT(CPU_FEAT_BMI1);
            DECODE_RM();
            src = exec_i_rm_get(cpu, &rm, md.width, md.rex);
            if (cpu->step_err != EXEC_OK) {
                goto done;
            }
            s1 = exec_i_reg_get(cpu, vvvv, md.width);
            dst = (~s1 & src) & mask;
            exec_i_set_flag(cpu, EXEC_F_OF, 0);
            exec_i_set_flag(cpu, EXEC_F_CF, 0);
            exec_i_set_flag(cpu, EXEC_F_SF, (dst >> (md.width * 8 - 1)) & 1);
            exec_i_set_flag(cpu, EXEC_F_ZF, dst == 0);
            /* AF and PF are undefined in SDM Vol.2; leave unchanged. */
            exec_i_reg_set(cpu, rm.reg, md.width, dst);
            break;
        }
        if (vop == 0xF7) { /* BEXTR (pp=0, BMI1) / SHLX,SARX,SHRX (pp=1..3, BMI2) */
            int wbits = md.width * 8;
            if (pp == 0) { /* BEXTR r, r/m, vvvv */
                uint64_t ctrl;
                int start, len;
                GATE_FEAT(CPU_FEAT_BMI1);
                DECODE_RM();
                src = exec_i_rm_get(cpu, &rm, md.width, md.rex);
                if (cpu->step_err != EXEC_OK) {
                    goto done;
                }
                ctrl = exec_i_reg_get(cpu, vvvv, md.width);
                start = (int)(ctrl & 0xFF);
                len = (int)((ctrl >> 8) & 0xFF);
                if (start >= wbits || len == 0) {
                    dst = 0;
                } else {
                    int avail = wbits - start;
                    if (len >= avail) {
                        dst = (src >> start) & mask;
                    } else {
                        dst = ((src >> start) & ((1ULL << len) - 1ULL)) & mask;
                    }
                }
                exec_i_set_flag(cpu, EXEC_F_OF, 0);
                exec_i_set_flag(cpu, EXEC_F_CF, 0);
                exec_i_set_flag(cpu, EXEC_F_ZF, dst == 0);
                /* AF, SF and PF are undefined in SDM Vol.2; leave unchanged. */
            } else { /* SHLX (pp=1), SARX (pp=2), SHRX (pp=3) */
                int cnt;
                GATE_FEAT(CPU_FEAT_BMI2);
                DECODE_RM();
                src = exec_i_rm_get(cpu, &rm, md.width, md.rex);
                if (cpu->step_err != EXEC_OK) {
                    goto done;
                }
                cnt = (int)(exec_i_reg_get(cpu, vvvv, md.width) & (uint64_t)(wbits - 1));
                if (pp == 1) { /* SHLX */
                    dst = (src << cnt) & mask;
                } else if (pp == 2) { /* SARX: portable unsigned sign-fill */
                    uint64_t sign = (src >> (wbits - 1)) & 1ULL;
                    dst = (src >> cnt) & mask;
                    if (sign && cnt > 0) {
                        dst |= (~((1ULL << (wbits - cnt)) - 1ULL)) & mask;
                    }
                } else { /* SHRX */
                    dst = (src >> cnt) & mask;
                }
            }
            exec_i_reg_set(cpu, rm.reg, md.width, dst);
            break;
        }
        if (vop == 0xF5 && pp != 1) { /* BZHI (pp=0), PEXT (pp=2), PDEP (pp=3) — BMI2 */
            int wbits = md.width * 8;
            GATE_FEAT(CPU_FEAT_BMI2);
            DECODE_RM();
            src = exec_i_rm_get(cpu, &rm, md.width, md.rex);
            if (cpu->step_err != EXEC_OK) {
                goto done;
            }
            if (pp == 0) { /* BZHI r, r/m, vvvv */
                int index = (int)(exec_i_reg_get(cpu, vvvv, md.width) & 0xFF);
                if (index >= wbits) {
                    dst = src & mask;
                    exec_i_set_flag(cpu, EXEC_F_CF, 1);
                } else {
                    dst = (index == 0) ? 0ULL : (src & ((1ULL << index) - 1ULL));
                    exec_i_set_flag(cpu, EXEC_F_CF, 0);
                }
                exec_i_set_flag(cpu, EXEC_F_OF, 0);
                exec_i_set_flag(cpu, EXEC_F_SF, (dst >> (wbits - 1)) & 1);
                exec_i_set_flag(cpu, EXEC_F_ZF, dst == 0);
                /* AF and PF are undefined in SDM Vol.2; leave unchanged. */
            } else if (pp == 2) { /* PEXT r, vvvv, r/m */
                uint64_t s1 = exec_i_reg_get(cpu, vvvv, md.width);
                int i, k = 0;
                dst = 0;
                for (i = 0; i < wbits; i++) {
                    uint64_t m = 1ULL << i;
                    if (src & m) {
                        if (s1 & m) {
                            dst |= (1ULL << k);
                        }
                        k++;
                    }
                }
                dst &= mask;
            } else { /* PDEP r, vvvv, r/m */
                uint64_t s1 = exec_i_reg_get(cpu, vvvv, md.width);
                int i, k = 0;
                dst = 0;
                for (i = 0; i < wbits; i++) {
                    uint64_t m = 1ULL << i;
                    if (src & m) {
                        if ((s1 >> k) & 1ULL) {
                            dst |= m;
                        }
                        k++;
                    }
                }
                dst &= mask;
            }
            exec_i_reg_set(cpu, rm.reg, md.width, dst);
            break;
        }
        if (vop == 0xF6 && pp == 3) { /* MULX hi=reg, lo=vvvv, r/m (implicit RDX/EDX) — BMI2 */
            uint64_t hi, lo, s1;
            GATE_FEAT(CPU_FEAT_BMI2);
            DECODE_RM();
            src = exec_i_rm_get(cpu, &rm, md.width, md.rex);
            if (cpu->step_err != EXEC_OK) {
                goto done;
            }
            s1 = exec_i_reg_get(cpu, EXEC_DX, md.width);
            if (md.width == 8) {
                exec_i_mul_u64(s1, src, &hi, &lo);
            } else {
                uint64_t prod = (s1 & 0xFFFFFFFFULL) * (src & 0xFFFFFFFFULL);
                lo = prod & 0xFFFFFFFFULL;
                hi = (prod >> 32) & 0xFFFFFFFFULL;
            }
            /* Per SDM Vol.2, if both dests name the same register, high half wins. */
            exec_i_reg_set(cpu, vvvv, md.width, lo);
            exec_i_reg_set(cpu, rm.reg, md.width, hi);
            break;
        }
        if (vop == 0xF3 && pp == 0) { /* BLSR (/1), BLSMSK (/2), BLSI (/3) — ModRM-first */
            uint8_t mb;
            int reg3;
            NEED(1);
            mb = exec_i_fetch_peek8(c, ip);
            reg3 = (mb >> 3) & 7;
            if (md.rex_r || reg3 < 1 || reg3 > 3) {
                r = EXEC_ERR_UNSUPPORTED;
                goto done;
            }
            GATE_FEAT(CPU_FEAT_BMI1);
            FETCH8(mb);
            if (exec_i_decode_modrm(c, &ip, mb, &md, &rm)) {
                r = EXEC_ERR_TRUNCATED;
                goto done;
            }
            src = exec_i_rm_get(cpu, &rm, md.width, md.rex);
            if (cpu->step_err != EXEC_OK) {
                goto done;
            }
            if (reg3 == 1) { /* BLSR */
                dst = ((src - 1ULL) & src) & mask;
                exec_i_set_flag(cpu, EXEC_F_CF, src == 0);
                exec_i_set_flag(cpu, EXEC_F_ZF, dst == 0);
            } else if (reg3 == 2) { /* BLSMSK */
                dst = ((src - 1ULL) ^ src) & mask;
                exec_i_set_flag(cpu, EXEC_F_CF, src == 0);
                exec_i_set_flag(cpu, EXEC_F_ZF, 0);
            } else { /* BLSI */
                dst = ((0ULL - src) & src) & mask;
                exec_i_set_flag(cpu, EXEC_F_CF, src != 0);
                exec_i_set_flag(cpu, EXEC_F_ZF, dst == 0);
            }
            exec_i_set_flag(cpu, EXEC_F_OF, 0);
            exec_i_set_flag(cpu, EXEC_F_SF, (dst >> (md.width * 8 - 1)) & 1);
            /* AF and PF are undefined in SDM Vol.2; leave unchanged. */
            exec_i_reg_set(cpu, vvvv, md.width, dst);
            break;
        }
        r = EXEC_ERR_UNSUPPORTED;
        goto done;
    }
    case 0xC9: { /* LEAVE (ADR-0288 D3): frame width = stack slot */
        int sp_w = md.bits == 16 ? 2 : (md.bits == 32 ? 4 : 8);
        int w = md.stack_w;
        uint64_t step = (uint64_t)md.stack_w;
        uint64_t sp, bp;
        GATE_FEAT(CPU_FEAT_I80186);
        sp = exec_i_reg_get(cpu, EXEC_BP, w);
        bp = exec_i_stack_get(cpu, &md, sp, md.stack_w);
        exec_i_reg_set(cpu, EXEC_BP, w, bp);
        exec_i_reg_set(cpu, EXEC_SP, sp_w, (sp + step) & exec_i_width_mask(sp_w));
        break;
    }
    default:
        r = EXEC_ERR_UNSUPPORTED;
        goto done;
    }

#undef GATE_FEAT
#undef DECODE_RM
#undef FETCH8
#undef NEED

done:
    if (r == EXEC_OK && cpu->step_err != EXEC_OK) {
        r = cpu->step_err;
    }
    if (r == EXEC_ERR_FAULT) {
        /* Delivered #UD frame (ADR-0286 D4) or protected-mode IDT fault (ADR-0324 M2b):
         * commits state; no instruction completed, so insn_count/cycle_count stay unchanged. */
        if (md.bits == 16) {
            cpu->ip = (uint16_t)ip;
        } else if (md.bits == 32) {
            cpu->ip = ip & 0xFFFFFFFFULL;
        } else {
            cpu->ip = ip;
        }
        exec_i_commit_step_writes(cpu);
        cpu->step_err = EXEC_OK;
        cpu->step_data_bytes = 0;
        cpu->step_port_accesses = 0;
        return r;
    }
    if (r != EXEC_OK) {
        bool keep_halted = (r == EXEC_ERR_TRIPLE_FAULT);
        bool is_pf = (r == EXEC_ERR_PF);
        uint64_t pf_cr2 = cpu->cr[2];
        uint32_t pf_err = cpu->last_error_code;
        for (size_t k = cpu->n_step_writes; k > 0; k--) {
            cpu->mem[cpu->step_writes[k - 1].addr] = cpu->step_writes[k - 1].old_byte;
        }
        cpu->n_step_writes = 0;
        memcpy(cpu->gpr, snap_gpr, sizeof snap_gpr);
        memcpy(cpu->seg, snap_seg, sizeof snap_seg);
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
        cpu->halted = keep_halted ? true : snap_halted;
        cpu->step_err = EXEC_OK;
        cpu->step_data_bytes = 0;
        cpu->step_port_accesses = 0;
        if (is_pf) {
            cpu->cr[2] = pf_cr2;
            cpu->last_error_code = pf_err;
            if (exec_i_pm_active(cpu)) {
                uint64_t nip = snap_ip;
                ExecResult dr =
                    exec_i_pm_raise_exc(cpu, 14, true, pf_err, snap_ip, &nip, EXEC_ERR_PF);
                if (dr == EXEC_ERR_FAULT) {
                    cpu->ip = md.bits == 32 ? (nip & 0xFFFFFFFFULL) : nip;
                    exec_i_commit_step_writes(cpu);
                    return dr;
                }
                if (dr == EXEC_ERR_TRIPLE_FAULT) {
                    cpu->halted = true;
                    return dr;
                }
            }
        } else if (r == EXEC_ERR_GP && exec_i_lm_active(cpu)) {
            uint64_t nip = snap_ip;
            ExecResult dr = exec_i_pm_raise_exc(cpu, 13, true, 0u, snap_ip, &nip, EXEC_ERR_GP);
            if (dr == EXEC_ERR_FAULT) {
                cpu->ip = md.bits == 32 ? (nip & 0xFFFFFFFFULL) : nip;
                exec_i_commit_step_writes(cpu);
                return dr;
            }
            if (dr == EXEC_ERR_TRIPLE_FAULT) {
                cpu->halted = true;
                return dr;
            }
        }
        return r;
    }
    if (md.bits == 16) {
        cpu->ip = (uint16_t)ip;
    } else if (md.bits == 32) {
        cpu->ip = ip & 0xFFFFFFFFULL;
    } else {
        cpu->ip = ip;
    }
    exec_i_commit_step_writes(cpu);
    /* Counters advance only on EXEC_OK (ADR-0285 D4 rule 6):
     * 1 base + data-memory bytes + port accesses. */
    cpu->insn_count += 1;
    cpu->cycle_count += 1 + cpu->step_data_bytes + cpu->step_port_accesses;
    cpu->step_data_bytes = 0;
    cpu->step_port_accesses = 0;
    return r;
}
