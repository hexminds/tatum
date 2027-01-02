/*
 * Copyright (c) 2026 Hexminds Technology Co., Ltd.
 * SPDX-License-Identifier: Apache-2.0
 */

/* Internal execution engine module: exec_decode.c (ADR-0324 M1 / TC-554). */

#include "exec_internal.h"

const int exec_i_seg_slot[4] = {2, 0, 3, 1};

/* Image fetch bounds: inside loaded image span, and every byte < mem_size.
 * 16-bit IP arithmetic wraps at 64 KiB (offset relative to low 16 bits of org). */
int exec_i_image_ok(const ExecCpu *c, uint64_t ip, int n) {
    if (!c->mem || n <= 0) {
        return 0;
    }
    if (c->segmented && c->bits == 16) {
        for (int k = 0; k < n; k++) {
            uint64_t lin = exec_i_seg_lin(c, 0, (uint16_t)(ip + (uint64_t)k));
            if (lin < c->image_start) {
                return 0;
            }
            uint64_t off = lin - c->image_start;
            if (off >= c->image_len || lin >= (uint64_t)c->mem_size) {
                return 0;
            }
        }
        return 1;
    }
    if (c->wrap_64k) {
        if (c->bits == 16) {
            uint32_t off = (uint16_t)((uint16_t)ip - (uint16_t)c->image_start);
            return (int)off + n <= (int)c->image_len;
        }
        uint64_t off = ip - c->image_start;
        return off + (uint64_t)n <= c->image_len;
    }
    if (c->mem_size < EXEC_MEM_SIZE) {
        return 0;
    }
    if (c->bits == 16) {
        uint64_t off = (uint64_t)(uint16_t)((uint16_t)ip - (uint16_t)c->image_start);
        if (off > c->image_len || (uint64_t)n > c->image_len - off) {
            return 0;
        }
        return (uint64_t)(uint16_t)ip < (uint64_t)c->mem_size;
    }
    if (ip < c->image_start) {
        return 0;
    }
    uint64_t off = ip - c->image_start;
    if (off > c->image_len || (uint64_t)n > c->image_len - off) {
        return 0;
    }
    if (ip >= (uint64_t)c->mem_size || (uint64_t)n > (uint64_t)c->mem_size - ip) {
        return 0;
    }
    return 1;
}

/* Little-endian immediate/displacement fetch (n = 1/2/4/8); IP wraps at 16 bits. */
uint64_t exec_i_fetch_le(const ExecCpu *c, uint64_t *ip, int n, int bits) {
    uint64_t v = 0;
    for (int i = 0; i < n; i++) {
        uint64_t idx;
        if (c->segmented && bits == 16) {
            idx = exec_i_seg_lin(c, 0, (uint16_t)(*ip + (uint64_t)i));
        } else if (c->wrap_64k) {
            idx = (*ip + (uint64_t)i) & 0xFFFF;
        } else {
            idx = bits == 16 ? (uint64_t)(uint16_t)(*ip + (uint64_t)i) : (*ip + (uint64_t)i);
        }
        v |= (uint64_t)c->mem[idx] << (8 * i);
    }
    *ip += (uint64_t)n;
    if (bits == 16) {
        *ip = (uint16_t)*ip;
    }
    return v;
}

/* Single instruction-stream byte fetch (CS-relative in segmented mode). */
uint8_t exec_i_fetch_peek8(const ExecCpu *c, uint64_t ip) {
    if (c->segmented && c->bits == 16) {
        return c->mem[exec_i_seg_lin(c, 0, (uint16_t)ip)];
    }
    return c->mem[c->wrap_64k ? (ip & 0xFFFF) : ip];
}

uint64_t exec_i_sign_extend(uint64_t v, int bytes) {
    uint64_t sign;
    if (bytes >= 8) {
        return v;
    }
    sign = 1ULL << (bytes * 8 - 1);
    return (v ^ sign) - sign;
}

/* Single ModRM decoder. 16-bit mode uses the SDM §2.1.5 16-bit table; 32/64-bit
 * modes use SIB, disp8/disp32 and RIP-relative addressing (SDM §2.1.5/§2.1.7).
 * Returns 1 when the displacement bytes extend past the loaded image. */
int exec_i_decode_modrm(const ExecCpu *c, uint64_t *ip, uint8_t byte, const StepMode *md,
                        ModRM *out) {
    int rm_low = byte & 7, mod = (byte >> 6) & 3;

    out->mod = mod;
    out->reg = ((byte >> 3) & 7) | (md->rex_r ? 8 : 0);
    out->rm = rm_low | (md->rex_b ? 8 : 0);
    out->seg = 1; /* DS default */
    out->addr_w = md->addr_w;
    out->addr = 0;
    if (mod == 3) {
        return 0;
    }

    if (md->addr_w == 2) {
        uint64_t base = 0, d = 0;
        int defseg = 1; /* DS */
        if (!(mod == 0 && rm_low == 6) && (rm_low == 2 || rm_low == 3 || rm_low == 6)) {
            defseg = 3; /* SS: BP-based forms */
        }
        out->seg = md->seg_override >= 0 ? md->seg_override : defseg;
        switch (rm_low) {
        case 0:
            base = exec_i_reg_get(c, EXEC_BX, 2) + exec_i_reg_get(c, EXEC_SI, 2);
            break;
        case 1:
            base = exec_i_reg_get(c, EXEC_BX, 2) + exec_i_reg_get(c, EXEC_DI, 2);
            break;
        case 2:
            base = exec_i_reg_get(c, EXEC_BP, 2) + exec_i_reg_get(c, EXEC_SI, 2);
            break;
        case 3:
            base = exec_i_reg_get(c, EXEC_BP, 2) + exec_i_reg_get(c, EXEC_DI, 2);
            break;
        case 4:
            base = exec_i_reg_get(c, EXEC_SI, 2);
            break;
        case 5:
            base = exec_i_reg_get(c, EXEC_DI, 2);
            break;
        case 6:
            base = exec_i_reg_get(c, EXEC_BP, 2);
            break;
        default:
            base = exec_i_reg_get(c, EXEC_BX, 2);
            break;
        }
        if (mod == 0 && rm_low == 6) {
            /* disp16 direct address, no base register. */
            if (!exec_i_image_ok(c, *ip, 2)) {
                return 1;
            }
            out->addr = exec_i_fetch_le(c, ip, 2, 16);
            return 0;
        }
        if (mod == 1) {
            if (!exec_i_image_ok(c, *ip, 1)) {
                return 1;
            }
            d = (uint16_t)(int16_t)(int8_t)exec_i_fetch_le(c, ip, 1, 16);
        } else if (mod == 2) {
            if (!exec_i_image_ok(c, *ip, 2)) {
                return 1;
            }
            d = exec_i_fetch_le(c, ip, 2, 16);
        }
        out->addr = (uint16_t)(base + d);
        return 0;
    }

    {
        uint64_t base = 0, index = 16; /* 16 = no index unless SIB says otherwise */
        int scale = 1;
        int dbytes = 0;
        if (rm_low == 4) {
            uint8_t sib;
            if (!exec_i_image_ok(c, *ip, 1)) {
                return 1;
            }
            sib = c->mem[c->wrap_64k ? (*ip & 0xFFFF) : *ip];
            (*ip)++;
            scale = 1 << (sib >> 6);
            index = ((sib >> 3) & 7) | (md->rex_x ? 8 : 0);
            if (index == 4 && !md->rex_x) {
                index = 16; /* no index */
            }
            base = (sib & 7) | (md->rex_b ? 8 : 0);
            if (mod == 0 && (sib & 7) == 5) {
                base = 16;  /* no base */
                dbytes = 4; /* disp32 follows SIB */
            }
        } else {
            base = out->rm;
        }

        uint64_t disp = 0;
        if (mod == 0 && rm_low == 5) {
            dbytes = 4;
            if (md->bits == 64) {
                base = 17; /* RIP-relative: target = end of instruction + disp32 */
            } else {
                base = 16; /* absolute disp32 */
            }
        } else if (mod == 1) {
            dbytes = 1;
        } else if (mod == 2) {
            dbytes = 4;
        }
        if (dbytes) {
            if (!exec_i_image_ok(c, *ip, dbytes)) {
                return 1;
            }
            uint64_t d = exec_i_fetch_le(c, ip, dbytes, md->bits);
            disp = dbytes == 1 ? exec_i_sign_extend(d, 1) : exec_i_sign_extend(d, 4);
        }
        uint64_t ea = base == 16 ? 0 : base == 17 ? *ip : exec_i_reg_get(c, (int)base, md->addr_w);
        if (index < 16) {
            ea += exec_i_reg_get(c, (int)index, md->addr_w) * (uint64_t)scale;
        }
        uint64_t seg_base = 0;
        if (md->bits == 64 && md->seg_override == 4) {
            seg_base = c->fs_base;
        } else if (md->bits == 64 && md->seg_override == 5) {
            seg_base = c->gs_base;
        }
        if (md->addr_w == 4) {
            out->addr = (uint64_t)(uint32_t)(ea + disp) + seg_base;
        } else {
            out->addr = ea + disp + seg_base;
        }
        return 0;
    }
}

/* Read/write a ModRM operand at operand width w (1 = 8-bit register bank). */
uint64_t exec_i_rm_get(ExecCpu *c, const ModRM *m, int w, int rex) {
    if (m->mod == 3) {
        return exec_i_op_get(c, m->rm, w, rex);
    }
    if (c->segmented && c->bits == 16) {
        if (m->addr_w == 4 && (m->addr >= 0x10000ULL || (uint64_t)w > 0x10000ULL - m->addr)) {
            if (c->step_err == EXEC_OK) {
                c->step_err = EXEC_ERR_MEM_RANGE;
            }
            return 0;
        }
        return exec_i_mem_get_seg(c, m->seg, (uint16_t)m->addr, w);
    }
    return exec_i_mem_get(c, m->addr, w);
}

void exec_i_rm_put(ExecCpu *c, const ModRM *m, int w, int rex, uint64_t v) {
    if (m->mod == 3) {
        exec_i_op_set(c, m->rm, w, rex, v);
    } else if (c->segmented && c->bits == 16) {
        if (m->addr_w == 4 && (m->addr >= 0x10000ULL || (uint64_t)w > 0x10000ULL - m->addr)) {
            if (c->step_err == EXEC_OK) {
                c->step_err = EXEC_ERR_MEM_RANGE;
            }
            return;
        }
        exec_i_mem_put_seg(c, m->seg, (uint16_t)m->addr, w, v);
    } else {
        exec_i_mem_put(c, m->addr, w, v);
    }
}

/* ADR-0290 D2: opcodes that can carry a LOCK (F0) prefix on a memory
 * destination, mirroring lock_allowed_mnemonic + the AS170 memory-first rule
 * in src/lang_asm_names.c. Sub-opcode checks (group-1 /7, F6/F7 /2../3,
 * 0F BA /4, 0F C7 /1) happen inside the arms after the ModRM reg field is
 * known. */
int exec_i_lock_opcode_allowed(int op) {
    switch (op) {
    case 0x00:
    case 0x01: /* ADD r/m, r */
    case 0x08:
    case 0x09: /* OR r/m, r */
    case 0x10:
    case 0x11: /* ADC r/m, r */
    case 0x18:
    case 0x19: /* SBB r/m, r */
    case 0x20:
    case 0x21: /* AND r/m, r */
    case 0x28:
    case 0x29: /* SUB r/m, r */
    case 0x30:
    case 0x31: /* XOR r/m, r */
    case 0x80:
    case 0x81:
    case 0x82:
    case 0x83: /* group 1 immediates */
    case 0x86:
    case 0x87: /* XCHG r/m, r */
    case 0xFE:
    case 0xFF: /* INC/DEC r/m */
    case 0xF6:
    case 0xF7: /* NEG/NOT r/m (/2, /3) */
    case 0x0F: /* BTS/BTR/BTC, XADD, CMPXCHG, CMPXCHG8B/16B */
        return 1;
    default:
        return 0;
    }
}

int exec_i_lock_0f_allowed(int cc) {
    switch (cc) {
    case 0xAB:
    case 0xB3:
    case 0xBB: /* BTS/BTR/BTC r/m, r */
    case 0xBA: /* BTS/BTR/BTC r/m, imm8 (/4 BT checked in the arm) */
    case 0xC0:
    case 0xC1: /* XADD */
    case 0xB0:
    case 0xB1: /* CMPXCHG */
    case 0xC7: /* CMPXCHG8B/16B (/1 checked in the arm) */
        return 1;
    default:
        return 0;
    }
}
