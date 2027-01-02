/*
 * Copyright (c) 2026 Hexminds Technology Co., Ltd.
 * SPDX-License-Identifier: Apache-2.0
 */

/* Offline integer execution engine (ADR-0112 / docs/design-execution-engine.md).
 *
 * One execution core parameterised by operand width (16/32/64) serves all
 * three modes, so flag computation, ModRM decoding, register and memory access
 * each exist in exactly one place (TC-418). Opcode semantics follow SDM Vol.2
 * each instruction page's Operation / Flags Affected; byte layouts match
 * NASM 3.02. Decoding is read-only and execution writes state only after every
 * opcode byte is confirmed readable, so a failed step leaves the CPU snapshot
 * unchanged. */

#include "exec.h"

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

void exec_set_trap_cb(ExecCpu *cpu, ExecTrapFn fn, void *user) {
    if (!cpu) {
        return;
    }
    cpu->on_trap = fn;
    cpu->on_trap_user = user;
}

static uint64_t width_mask(int w) {
    return w == 8 ? 0xFFFFFFFFFFFFFFFFULL : w == 4 ? 0xFFFFFFFFULL : w == 2 ? 0xFFFFULL : 0xFFULL;
}

static uint64_t reg_get(const ExecCpu *c, int r, int w) {
    uint64_t v = c->gpr[r & 15];
    return w >= 8 ? v : v & width_mask(w);
}

static void reg_set(ExecCpu *c, int r, int w, uint64_t v) {
    if (c->bits == 64 && w == 4) {
        /* Intel SDM Vol. 1 §3.4.1.1: 32-bit GPR writes in 64-bit mode
         * zero-extend into the 64-bit register (ADR-0300). */
        c->gpr[r & 15] = v & 0xFFFFFFFFULL;
        return;
    }
    uint64_t m = width_mask(w);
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
static uint64_t op_get(const ExecCpu *c, int r, int w, int rex) {
    return w == 1 ? reg8_get(c, r, rex) : reg_get(c, r, w);
}

static void op_set(ExecCpu *c, int r, int w, int rex, uint64_t v) {
    if (w == 1) {
        reg8_set(c, r, rex, v);
    } else {
        reg_set(c, r, w, v);
    }
}

static int mem_range_ok(const ExecCpu *c, uint64_t a, int w) {
    if (w <= 0 || a >= (uint64_t)c->mem_size) {
        return 0;
    }
    return (uint64_t)w <= (uint64_t)c->mem_size - a;
}

static uint64_t mem_get(ExecCpu *c, uint64_t a, int w) {
    uint64_t v = 0;
    if (c->wrap_64k) {
        for (int i = 0; i < w; i++) {
            v |= (uint64_t)c->mem[(a + (uint64_t)i) & 0xFFFF] << (8 * i);
        }
        c->step_data_bytes += (uint64_t)w;
        return v;
    }
    if (!mem_range_ok(c, a, w)) {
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

static void mem_put(ExecCpu *c, uint64_t a, int w, uint64_t v) {
    if (!mem_range_ok(c, a, w) && !c->wrap_64k) {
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

/* ================================================================
 * Flags (SDM Vol.1 §3.4.3)
 * ================================================================ */

static void set_flag(ExecCpu *c, int bit, int on) {
    if (on) {
        c->flags = (uint16_t)(c->flags | (1u << bit));
    } else {
        c->flags = (uint16_t)(c->flags & ~(uint16_t)(1u << bit));
    }
}

static int parity8(uint8_t v) {
    int n = 0;
    for (int i = 0; i < 8; i++) {
        if (v & (1u << i)) {
            n++;
        }
    }
    return (n & 1) == 0;
}

/* One flag helper per operation for every operand width (1/2/4/8 bytes).
 * The *_carry variants take a 0/1 carry-in/borrow-in for ADC/SBB (ADR-0287). */
static void add_flags_carry(ExecCpu *c, uint64_t a, uint64_t b, int w, int carry) {
    uint64_t m = width_mask(w), sign = 1ULL << (w * 8 - 1);
    uint64_t ab = a + b;
    int c1 = ab < a;
    uint64_t sum = ab + (uint64_t)carry;
    int c2 = sum < ab;
    uint64_t rv = sum & m;
    set_flag(c, EXEC_F_CF, w == 8 ? (c1 || c2) : ((sum & ~m) != 0));
    set_flag(c, EXEC_F_OF, ((~(a ^ b) & (a ^ rv)) & sign) != 0);
    set_flag(c, EXEC_F_SF, (rv & sign) != 0);
    set_flag(c, EXEC_F_ZF, rv == 0);
    set_flag(c, EXEC_F_PF, parity8((uint8_t)rv));
    set_flag(c, EXEC_F_AF, ((a ^ b ^ rv) & 0x10ULL) != 0);
}

static void add_flags(ExecCpu *c, uint64_t a, uint64_t b, uint64_t sum, int w) {
    (void)sum;
    add_flags_carry(c, a, b, w, 0);
}

static void sub_flags_carry(ExecCpu *c, uint64_t a, uint64_t b, int w, int borrow) {
    uint64_t m = width_mask(w), sign = 1ULL << (w * 8 - 1);
    uint64_t ab = a - b;
    int b1 = a < b;
    uint64_t d = ab - (uint64_t)borrow;
    int b2 = ab < (uint64_t)borrow;
    uint64_t rv = d & m;
    set_flag(c, EXEC_F_CF, b1 || b2);
    set_flag(c, EXEC_F_OF, (((a ^ b) & (a ^ rv)) & sign) != 0);
    set_flag(c, EXEC_F_SF, (rv & sign) != 0);
    set_flag(c, EXEC_F_ZF, rv == 0);
    set_flag(c, EXEC_F_PF, parity8((uint8_t)rv));
    set_flag(c, EXEC_F_AF, ((a ^ b ^ rv) & 0x10ULL) != 0);
}

static void sub_flags(ExecCpu *c, uint64_t a, uint64_t b, uint64_t d, int w) {
    (void)d;
    sub_flags_carry(c, a, b, w, 0);
}

/* Portable 64x64 -> 128-bit unsigned multiply (C11, no __int128). */
static void mul_u64(uint64_t a, uint64_t b, uint64_t *hi, uint64_t *lo) {
    uint64_t a0 = a & 0xFFFFFFFFULL, a1 = a >> 32;
    uint64_t b0 = b & 0xFFFFFFFFULL, b1 = b >> 32;
    uint64_t p00 = a0 * b0;
    uint64_t p01 = a0 * b1;
    uint64_t p10 = a1 * b0;
    uint64_t p11 = a1 * b1;
    uint64_t mid = (p00 >> 32) + (p01 & 0xFFFFFFFFULL) + (p10 & 0xFFFFFFFFULL);
    *lo = (p00 & 0xFFFFFFFFULL) | (mid << 32);
    *hi = p11 + (p01 >> 32) + (p10 >> 32) + (mid >> 32);
}

/* Signed 64x64 -> 128-bit product, returned as two's-complement hi:lo. */
static void mul_s64(uint64_t a, uint64_t b, uint64_t *hi, uint64_t *lo) {
    int neg = (int)((a >> 63) ^ (b >> 63));
    uint64_t ua = (a >> 63) ? (uint64_t)0 - a : a;
    uint64_t ub = (b >> 63) ? (uint64_t)0 - b : b;
    mul_u64(ua, ub, hi, lo);
    if (neg) {
        uint64_t nlo = (uint64_t)0 - *lo;
        uint64_t nhi = ~*hi + (nlo == 0 ? 1u : 0u);
        *lo = nlo;
        *hi = nhi;
    }
}

/* Two-/three-operand IMUL signed product at width w (ADR-0288 D3): lo holds the
 * low half, hi the upper half used for the CF/OF truncation test. */
static void imul_prod(uint64_t a, uint64_t b, int w, uint64_t *lo, uint64_t *hi) {
    if (w == 2) {
        int32_t p = (int32_t)(int16_t)a * (int32_t)(int16_t)b;
        uint32_t u = (uint32_t)p;
        *lo = u & 0xFFFFu;
        *hi = (u >> 16) & 0xFFFFu;
    } else if (w == 4) {
        int64_t p = (int64_t)(int32_t)a * (int64_t)(int32_t)b;
        uint64_t u = (uint64_t)p;
        *lo = u & 0xFFFFFFFFULL;
        *hi = u >> 32;
    } else {
        mul_s64(a, b, hi, lo);
    }
}

/* Portable unsigned 128/64 division; false on divisor 0 or quotient overflow. */
static bool div_u128_u64(uint64_t hi, uint64_t lo, uint64_t d, uint64_t *q, uint64_t *r) {
    if (d == 0 || hi >= d) {
        return false;
    }
    uint64_t qv = 0, rem = hi;
    for (int i = 63; i >= 0; i--) {
        uint64_t bitv = (lo >> i) & 1u;
        uint64_t carry = rem >> 63;
        uint64_t nr = (rem << 1) | bitv;
        if (carry || nr >= d) {
            nr -= d;
            qv |= 1ULL << i;
        }
        rem = nr;
    }
    *q = qv;
    *r = rem;
    return true;
}

/* Portable signed 128/64 division; false on #DE (zero divisor or overflow). */
static bool div_s128_s64(uint64_t hi, uint64_t lo, uint64_t d, uint64_t *q, uint64_t *r) {
    int neg_num = (hi >> 63) != 0;
    int neg_den = (d >> 63) != 0;
    int neg_q = neg_num ^ neg_den;
    uint64_t uhi, ulo, ud, uq, ur;
    if (d == 0) {
        return false;
    }
    if (neg_num) {
        uint64_t nlo = (uint64_t)0 - lo;
        uhi = ~hi + (nlo == 0 ? 1u : 0u);
        ulo = nlo;
    } else {
        uhi = hi;
        ulo = lo;
    }
    ud = neg_den ? (uint64_t)0 - d : d;
    if (!div_u128_u64(uhi, ulo, ud, &uq, &ur)) {
        return false;
    }
    if (neg_q) {
        if (uq > 0x8000000000000000ULL) {
            return false;
        }
        *q = (uint64_t)0 - uq;
    } else {
        if (uq > 0x7FFFFFFFFFFFFFFFULL) {
            return false;
        }
        *q = uq;
    }
    *r = neg_num ? (uint64_t)0 - ur : ur;
    return true;
}

/* Logic/test flags (ADR-0286 D2 rule 2): CF=0, OF=0, SF/ZF/PF from the
 * result; AF is undefined in the SDM and stays unchanged. */
static void logic_flags(ExecCpu *c, uint64_t result, int w) {
    uint64_t m = width_mask(w), sign = 1ULL << (w * 8 - 1), rv = result & m;
    set_flag(c, EXEC_F_CF, 0);
    set_flag(c, EXEC_F_OF, 0);
    set_flag(c, EXEC_F_SF, (rv & sign) != 0);
    set_flag(c, EXEC_F_ZF, rv == 0);
    set_flag(c, EXEC_F_PF, parity8((uint8_t)rv));
}

/* SHL (/4), SHR (/5), SAR (/7) core (ADR-0286 D2 rule 4). `count` is already
 * masked to 5 bits (6 for 64-bit operands) and is non-zero. CF is the last
 * bit shifted out; SF/ZF/PF follow the result; AF is unchanged; OF is updated
 * only for count == 1. Counts at or above the operand size follow the same
 * per-bit simulation (deterministic extension of SDM "undefined" cases). */
static uint64_t shift_flags(ExecCpu *c, int kind, uint64_t v, int count, int w) {
    uint64_t m = width_mask(w), rv = v & m, orig = rv, cf = 0;
    uint64_t sign = 1ULL << (w * 8 - 1);

    for (int i = 0; i < count; i++) {
        if (kind == 0) { /* SHL */
            cf = (rv & sign) != 0;
            rv = (rv << 1) & m;
        } else if (kind == 1) { /* SHR */
            cf = (rv & 1) != 0;
            rv >>= 1;
        } else { /* SAR */
            cf = (rv & 1) != 0;
            rv = (rv >> 1) | (rv & sign);
        }
    }
    set_flag(c, EXEC_F_CF, (int)cf);
    set_flag(c, EXEC_F_SF, (rv & sign) != 0);
    set_flag(c, EXEC_F_ZF, rv == 0);
    set_flag(c, EXEC_F_PF, parity8((uint8_t)rv));
    if (count == 1) {
        int of;
        if (kind == 0) {
            of = ((rv & sign) != 0) ^ (cf != 0);
        } else if (kind == 1) {
            of = (orig & sign) != 0;
        } else {
            of = 0;
        }
        set_flag(c, EXEC_F_OF, of);
    }
    return rv;
}

/* ROL (/0), ROR (/1), RCL (/2), RCR (/3) core (ADR-0287 D2). `count` is
 * already masked/reduced and non-zero. CF is the last bit rotated out;
 * SF/ZF/AF/PF are unchanged; OF is updated only for count == 1. */
static uint64_t rotate_flags(ExecCpu *c, int kind, uint64_t v, int count, int w) {
    uint64_t m = width_mask(w), sign = 1ULL << (w * 8 - 1), rv = v & m;
    uint64_t cf = 0;
    if (kind == 0) { /* ROL */
        for (int i = 0; i < count; i++) {
            cf = (rv & sign) != 0;
            rv = ((rv << 1) | cf) & m;
        }
        set_flag(c, EXEC_F_CF, (int)cf);
        if (count == 1) {
            set_flag(c, EXEC_F_OF, (((rv & sign) != 0) ^ (cf != 0)));
        }
    } else if (kind == 1) { /* ROR */
        for (int i = 0; i < count; i++) {
            cf = rv & 1u;
            rv = (rv >> 1) | (cf ? sign : 0);
        }
        set_flag(c, EXEC_F_CF, (int)cf);
        if (count == 1) {
            int msb = (rv & sign) != 0;
            int msb1 = (rv & (sign >> 1)) != 0;
            set_flag(c, EXEC_F_OF, msb ^ msb1);
        }
    } else if (kind == 2) { /* RCL */
        uint64_t carry = (c->flags >> EXEC_F_CF) & 1u;
        for (int i = 0; i < count; i++) {
            uint64_t newcf = (rv & sign) != 0;
            rv = ((rv << 1) | carry) & m;
            carry = newcf;
        }
        cf = carry;
        set_flag(c, EXEC_F_CF, (int)cf);
        if (count == 1) {
            set_flag(c, EXEC_F_OF, (((rv & sign) != 0) ^ (cf != 0)));
        }
    } else { /* RCR */
        uint64_t carry = (c->flags >> EXEC_F_CF) & 1u;
        for (int i = 0; i < count; i++) {
            uint64_t newcf = rv & 1u;
            rv = (rv >> 1) | (carry ? sign : 0);
            carry = newcf;
        }
        cf = carry;
        set_flag(c, EXEC_F_CF, (int)cf);
        if (count == 1) {
            int msb = (rv & sign) != 0;
            int msb1 = (rv & (sign >> 1)) != 0;
            set_flag(c, EXEC_F_OF, msb ^ msb1);
        }
    }
    return rv;
}

/* SHLD/SHRD core (ADR-0289 D3 rule 4): 2*width-bit concatenation shift.
 * kind 0 = SHLD, 1 = SHRD; count is already masked and non-zero. CF is the
 * last bit shifted out; SF/ZF/PF follow the result; AF is unchanged; OF is
 * updated only for count == 1. Counts above the operand size (16-bit only)
 * use the deterministic 2*width continuation with CF = 0. */
static uint64_t shld_shrd_flags(ExecCpu *c, int kind, uint64_t dest, uint64_t src, int count,
                                int w) {
    int width = w * 8;
    uint64_t m = width_mask(w), sign = 1ULL << (width - 1);
    uint64_t rv, cf = 0;
    dest &= m;
    src &= m;
    if (count <= width) {
        if (kind == 0) {
            rv = ((dest << count) | (src >> (width - count))) & m;
            cf = (dest >> (width - count)) & 1u;
        } else {
            rv = ((dest >> count) | (src << (width - count))) & m;
            cf = (dest >> (count - 1)) & 1u;
        }
    } else {
        /* 16-bit operands only: masked count 17..31 continues into src. */
        if (kind == 0) {
            rv = (src << (count - width)) & m;
        } else {
            rv = (src >> (count - width)) & m;
        }
        cf = 0;
    }
    set_flag(c, EXEC_F_CF, (int)cf);
    set_flag(c, EXEC_F_SF, (rv & sign) != 0);
    set_flag(c, EXEC_F_ZF, rv == 0);
    set_flag(c, EXEC_F_PF, parity8((uint8_t)rv));
    if (count == 1) {
        int of;
        if (kind == 0) {
            of = ((rv & sign) != 0) ^ (cf != 0);
        } else {
            of = ((dest & sign) != 0) ^ ((rv & sign) != 0);
        }
        set_flag(c, EXEC_F_OF, of);
    }
    return rv;
}

static int bit(const ExecCpu *c, int b) { return (c->flags & (1u << b)) != 0; }

/* SDM Vol.2 `Jcc` condition table (cc = op & 0xF). */
static int jcc_taken(const ExecCpu *c, int cc) {
    int cf = bit(c, EXEC_F_CF), zf = bit(c, EXEC_F_ZF);
    int sf = bit(c, EXEC_F_SF), of = bit(c, EXEC_F_OF);
    int pf = bit(c, EXEC_F_PF);

    switch (cc) {
    case 0x0:
        return of; /* JO  */
    case 0x1:
        return !of; /* JNO */
    case 0x2:
        return cf; /* JB/JC/JNAE */
    case 0x3:
        return !cf; /* JAE/JNB */
    case 0x4:
        return zf; /* JZ/JE */
    case 0x5:
        return !zf; /* JNZ/JNE */
    case 0x6:
        return cf || zf; /* JBE/JNA */
    case 0x7:
        return !cf && !zf; /* JA/JNBE */
    case 0x8:
        return sf; /* JS */
    case 0x9:
        return !sf; /* JNS */
    case 0xA:
        return pf; /* JP/JPE */
    case 0xB:
        return !pf; /* JNP/JPO */
    case 0xC:
        return sf != of; /* JL/JNGE */
    case 0xD:
        return sf == of; /* JGE/JNL */
    case 0xE:
        return zf || (sf != of); /* JLE/JNG */
    default:
        return !zf && (sf == of); /* JG/JNLE */
    }
}

/* ================================================================
 * Pending-instruction state, fetch and ModRM
 * ================================================================ */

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

/* Segmented 16-bit linear translation (ADR-0284 D5): segment base << 4 plus
 * 16-bit offset; A20 off forces bit 20 to zero. */
static uint64_t seg_lin(const ExecCpu *c, int seg_idx, uint16_t off) {
    uint32_t a = ((uint32_t)c->seg[seg_idx] << 4) + (uint32_t)off;
    if (!c->a20_enabled) {
        a &= 0xFFFFFu;
    }
    return (uint64_t)a;
}

static uint64_t mem_get_seg(ExecCpu *c, int seg_idx, uint16_t off, int w) {
    if (!(c->segmented && c->bits == 16)) {
        return mem_get(c, (uint64_t)off, w);
    }
    uint64_t v = 0;
    for (int i = 0; i < w; i++) {
        uint64_t a = seg_lin(c, seg_idx, (uint16_t)(off + (uint16_t)i));
        if (!mem_range_ok(c, a, 1)) {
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

static void mem_put_seg(ExecCpu *c, int seg_idx, uint16_t off, int w, uint64_t v) {
    if (!(c->segmented && c->bits == 16)) {
        mem_put(c, (uint64_t)off, w, v);
        return;
    }
    for (int i = 0; i < w; i++) {
        uint64_t a = seg_lin(c, seg_idx, (uint16_t)(off + (uint16_t)i));
        if (!mem_range_ok(c, a, 1)) {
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
        uint64_t a = seg_lin(c, seg_idx, (uint16_t)(off + (uint16_t)i));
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

static uint64_t stack_get(ExecCpu *c, const StepMode *md, uint64_t sp, int w) {
    if (c->segmented && md->bits == 16) {
        int seg_idx = md->seg_override >= 0 ? md->seg_override : 3; /* SS */
        return mem_get_seg(c, seg_idx, (uint16_t)sp, w);
    }
    return mem_get(c, sp, w);
}

static void stack_put(ExecCpu *c, const StepMode *md, uint64_t sp, int w, uint64_t v) {
    if (c->segmented && md->bits == 16) {
        int seg_idx = md->seg_override >= 0 ? md->seg_override : 3; /* SS */
        mem_put_seg(c, seg_idx, (uint16_t)sp, w, v);
        return;
    }
    mem_put(c, sp, w, v);
}

/* Profile-derived XCR0 mask for XGETBV/XSETBV (ADR-0291 D3):
 * bit 0 x87, bit 1 SSE, bit 2 AVX, bits 5/6/7 AVX-512; NULL profile -> 0xE7. */
static uint64_t exec_xcr0_mask(const CpuDef *prof) {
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
    uint16_t sp = (uint16_t)reg_get(c, EXEC_SP, 2);
    uint16_t offs[3] = {(uint16_t)(sp - 2), (uint16_t)(sp - 4), (uint16_t)(sp - 6)};
    uint64_t ivt = (uint64_t)(unsigned)vector * 4u;
    uint16_t new_ip, new_cs, vals[3];

    for (int k = 0; k < 3; k++) {
        for (int i = 0; i < 2; i++) {
            uint64_t a = seg_lin(c, 3, (uint16_t)(offs[k] + (uint16_t)i));
            if (!mem_range_ok(c, a, 1)) {
                return false;
            }
        }
    }
    for (int i = 0; i < 4; i++) {
        if (!mem_range_ok(c, ivt + (uint64_t)i, 1)) {
            return false;
        }
    }
    if (c->n_step_writes + 6 > EXEC_STEP_WRITE_CAP) {
        return false;
    }
    new_ip = (uint16_t)(c->mem[ivt] | ((uint16_t)c->mem[ivt + 1] << 8));
    new_cs = (uint16_t)(c->mem[ivt + 2] | ((uint16_t)c->mem[ivt + 3] << 8));
    c->step_data_bytes += 4; /* raw linear IVT reads count as data bytes */
    vals[0] = c->flags;
    vals[1] = c->seg[0];
    vals[2] = (uint16_t)ret_ip;
    for (int k = 0; k < 3; k++) {
        mem_put_seg(c, 3, offs[k], 2, vals[k]);
    }
    reg_set(c, EXEC_SP, 2, (uint16_t)(sp - 6));
    c->flags = (uint16_t)(c->flags & ~(uint16_t)((1u << EXEC_F_IF) | (1u << EXEC_F_TF)));
    c->seg[0] = new_cs;
    *out_ip = new_ip;
    return true;
}

/* Shared INT/INT3/INTO delivery (ADR-0285 D3 / ADR-0286 D3): consult the host
 * trap override first; a non-zero return means handled (IP already advanced).
 * Otherwise segmented 16-bit mode delivers the real-mode IVT frame; every
 * other mode or vector is unsupported with zero state change. */
static ExecResult int_deliver(ExecCpu *c, int vector, uint64_t *ip) {
    uint64_t nip = 0;
    if (c->on_trap && c->on_trap(c->on_trap_user, EXEC_TRAP_INT, vector) != 0) {
        return EXEC_OK;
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
static ExecResult raise_fault(ExecCpu *c, int vector, uint64_t fault_ip, uint64_t *new_ip,
                              ExecResult flat_result) {
    if (c->segmented && c->bits == 16) {
        if (!ivt_deliver(c, vector, fault_ip, new_ip)) {
            return EXEC_ERR_MEM_RANGE;
        }
        return EXEC_ERR_FAULT;
    }
    return flat_result;
}

/* Real-mode #UD delivery (ADR-0286 D4): vector 6 in segmented 16-bit mode. */
static ExecResult raise_ud(ExecCpu *c, uint64_t fault_ip, uint64_t *new_ip) {
    return raise_fault(c, 6, fault_ip, new_ip, EXEC_ERR_UD);
}

/* Segment register mapping between ModRM/opcode numbering (0=ES, 1=CS,
 * 2=SS, 3=DS) and ExecCpu.seg[] order (CS=0, DS=1, ES=2, SS=3). */
static const int seg_slot[4] = {2, 0, 3, 1};

/* Image fetch bounds: inside loaded image span, and every byte < mem_size.
 * 16-bit IP arithmetic wraps at 64 KiB (offset relative to low 16 bits of org). */
static int image_ok(const ExecCpu *c, uint64_t ip, int n) {
    if (!c->mem || n <= 0) {
        return 0;
    }
    if (c->segmented && c->bits == 16) {
        for (int k = 0; k < n; k++) {
            uint64_t lin = seg_lin(c, 0, (uint16_t)(ip + (uint64_t)k));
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
static uint64_t fetch_le(const ExecCpu *c, uint64_t *ip, int n, int bits) {
    uint64_t v = 0;
    for (int i = 0; i < n; i++) {
        uint64_t idx;
        if (c->segmented && bits == 16) {
            idx = seg_lin(c, 0, (uint16_t)(*ip + (uint64_t)i));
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
static uint8_t fetch_peek8(const ExecCpu *c, uint64_t ip) {
    if (c->segmented && c->bits == 16) {
        return c->mem[seg_lin(c, 0, (uint16_t)ip)];
    }
    return c->mem[c->wrap_64k ? (ip & 0xFFFF) : ip];
}

static uint64_t sign_extend(uint64_t v, int bytes) {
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
static int decode_modrm(const ExecCpu *c, uint64_t *ip, uint8_t byte, const StepMode *md,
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
            base = reg_get(c, EXEC_BX, 2) + reg_get(c, EXEC_SI, 2);
            break;
        case 1:
            base = reg_get(c, EXEC_BX, 2) + reg_get(c, EXEC_DI, 2);
            break;
        case 2:
            base = reg_get(c, EXEC_BP, 2) + reg_get(c, EXEC_SI, 2);
            break;
        case 3:
            base = reg_get(c, EXEC_BP, 2) + reg_get(c, EXEC_DI, 2);
            break;
        case 4:
            base = reg_get(c, EXEC_SI, 2);
            break;
        case 5:
            base = reg_get(c, EXEC_DI, 2);
            break;
        case 6:
            base = reg_get(c, EXEC_BP, 2);
            break;
        default:
            base = reg_get(c, EXEC_BX, 2);
            break;
        }
        if (mod == 0 && rm_low == 6) {
            /* disp16 direct address, no base register. */
            if (!image_ok(c, *ip, 2)) {
                return 1;
            }
            out->addr = fetch_le(c, ip, 2, 16);
            return 0;
        }
        if (mod == 1) {
            if (!image_ok(c, *ip, 1)) {
                return 1;
            }
            d = (uint16_t)(int16_t)(int8_t)fetch_le(c, ip, 1, 16);
        } else if (mod == 2) {
            if (!image_ok(c, *ip, 2)) {
                return 1;
            }
            d = fetch_le(c, ip, 2, 16);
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
            if (!image_ok(c, *ip, 1)) {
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
            if (!image_ok(c, *ip, dbytes)) {
                return 1;
            }
            uint64_t d = fetch_le(c, ip, dbytes, md->bits);
            disp = dbytes == 1 ? sign_extend(d, 1) : sign_extend(d, 4);
        }
        uint64_t ea = base == 16 ? 0 : base == 17 ? *ip : reg_get(c, (int)base, md->addr_w);
        if (index < 16) {
            ea += reg_get(c, (int)index, md->addr_w) * (uint64_t)scale;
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
static uint64_t rm_get(ExecCpu *c, const ModRM *m, int w, int rex) {
    if (m->mod == 3) {
        return op_get(c, m->rm, w, rex);
    }
    if (c->segmented && c->bits == 16) {
        if (m->addr_w == 4 && (m->addr >= 0x10000ULL || (uint64_t)w > 0x10000ULL - m->addr)) {
            if (c->step_err == EXEC_OK) {
                c->step_err = EXEC_ERR_MEM_RANGE;
            }
            return 0;
        }
        return mem_get_seg(c, m->seg, (uint16_t)m->addr, w);
    }
    return mem_get(c, m->addr, w);
}

static void rm_put(ExecCpu *c, const ModRM *m, int w, int rex, uint64_t v) {
    if (m->mod == 3) {
        op_set(c, m->rm, w, rex, v);
    } else if (c->segmented && c->bits == 16) {
        if (m->addr_w == 4 && (m->addr >= 0x10000ULL || (uint64_t)w > 0x10000ULL - m->addr)) {
            if (c->step_err == EXEC_OK) {
                c->step_err = EXEC_ERR_MEM_RANGE;
            }
            return;
        }
        mem_put_seg(c, m->seg, (uint16_t)m->addr, w, v);
    } else {
        mem_put(c, m->addr, w, v);
    }
}

/* ADR-0290 D2: opcodes that can carry a LOCK (F0) prefix on a memory
 * destination, mirroring lock_allowed_mnemonic + the AS170 memory-first rule
 * in src/lang_asm_names.c. Sub-opcode checks (group-1 /7, F6/F7 /2../3,
 * 0F BA /4, 0F C7 /1) happen inside the arms after the ModRM reg field is
 * known. */
static int lock_opcode_allowed(int op) {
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

static uint64_t exec_bswap(uint64_t v, int width) {
    uint64_t out = 0;
    for (int i = 0; i < width; i++) {
        out = (out << 8) | ((v >> (i * 8)) & 0xFFu);
    }
    return out;
}

static uint32_t exec_crc32c_byte(uint32_t crc, uint8_t b) {
    crc ^= b;
    for (int i = 0; i < 8; i++) {
        crc = (crc >> 1) ^ ((crc & 1u) ? 0x82F63B78u : 0u);
    }
    return crc;
}

static uint64_t exec_add_carry(uint64_t a, uint64_t b, int cin, int width, int *cout) {
    uint64_t mask = (width == 8) ? UINT64_MAX : 0xFFFFFFFFull;
    uint64_t ua = a & mask;
    uint64_t ub = b & mask;
    uint64_t s1 = (ua + ub) & mask;
    int c1 = (s1 < ua);
    uint64_t s2 = (s1 + (uint64_t)(cin ? 1 : 0)) & mask;
    int c2 = (s2 < s1);
    *cout = c1 | c2;
    return s2;
}

/* ADR-0290 D2: second opcode bytes of 0F that can be locked. */
static int lock_0f_allowed(int cc) {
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

/* ================================================================
 * Single step
 * ================================================================ */

/* ================================================================
 * CPUID (ADR-0284 D4): deterministic leaf table driven by CpuFeat keys
 * ================================================================ */

static bool feat_has(const CpuDef *p, CpuFeat bit) { return cpu_feat_contains(p->feat, bit); }

static void cpuid_vendor(const CpuDef *p, uint32_t *ebx, uint32_t *edx, uint32_t *ecx) {
    const char *v =
        p->vendor == 1 ? "GenuineIntel" : (p->vendor == 2 ? "AuthenticAMD" : "TatumGeneric");
    *ebx = (uint32_t)(unsigned char)v[0] | ((uint32_t)(unsigned char)v[1] << 8) |
           ((uint32_t)(unsigned char)v[2] << 16) | ((uint32_t)(unsigned char)v[3] << 24);
    *edx = (uint32_t)(unsigned char)v[4] | ((uint32_t)(unsigned char)v[5] << 8) |
           ((uint32_t)(unsigned char)v[6] << 16) | ((uint32_t)(unsigned char)v[7] << 24);
    *ecx = (uint32_t)(unsigned char)v[8] | ((uint32_t)(unsigned char)v[9] << 8) |
           ((uint32_t)(unsigned char)v[10] << 16) | ((uint32_t)(unsigned char)v[11] << 24);
}

static void cpuid_leaf1(const CpuDef *p, uint32_t *eax, uint32_t *ebx, uint32_t *ecx,
                        uint32_t *edx) {
    uint32_t fam = 0, model = 0;
    if (feat_has(p, CPU_FEAT_X8664)) {
        fam = 6;
        model = 0x0F;
    } else if (feat_has(p, CPU_FEAT_I686)) {
        fam = 6;
        model = 0x0E;
    } else if (feat_has(p, CPU_FEAT_I586)) {
        fam = 5;
        model = 0;
    } else if (feat_has(p, CPU_FEAT_I486)) {
        fam = 4;
        model = 0;
    }
    *eax = (fam << 8) | (model << 4);
    *ebx = 0;
    uint32_t c = 0, d = 0;
    if (feat_has(p, CPU_FEAT_X87))
        d |= 1u << 0;
    if (feat_has(p, CPU_FEAT_CX8))
        d |= 1u << 8;
    if (feat_has(p, CPU_FEAT_MMX))
        d |= 1u << 23;
    if (feat_has(p, CPU_FEAT_FXSR))
        d |= 1u << 24;
    if (feat_has(p, CPU_FEAT_SSE))
        d |= 1u << 25;
    if (feat_has(p, CPU_FEAT_SSE2))
        d |= 1u << 26;
    if (feat_has(p, CPU_FEAT_SSE3))
        c |= 1u << 0;
    if (feat_has(p, CPU_FEAT_PCLMUL))
        c |= 1u << 1;
    if (feat_has(p, CPU_FEAT_SSSE3))
        c |= 1u << 9;
    if (feat_has(p, CPU_FEAT_FMA))
        c |= 1u << 12;
    if (feat_has(p, CPU_FEAT_CX16))
        c |= 1u << 13;
    if (feat_has(p, CPU_FEAT_SSE41))
        c |= 1u << 19;
    if (feat_has(p, CPU_FEAT_SSE42))
        c |= 1u << 20;
    if (feat_has(p, CPU_FEAT_MOVBE))
        c |= 1u << 22;
    if (feat_has(p, CPU_FEAT_POPCNT))
        c |= 1u << 23;
    if (feat_has(p, CPU_FEAT_AES))
        c |= 1u << 25;
    if (feat_has(p, CPU_FEAT_XSAVE)) {
        c |= 1u << 26;
        c |= 1u << 27;
    }
    if (feat_has(p, CPU_FEAT_AVX))
        c |= 1u << 28;
    if (feat_has(p, CPU_FEAT_F16C))
        c |= 1u << 29;
    if (feat_has(p, CPU_FEAT_RDRAND))
        c |= 1u << 30;
    *ecx = c;
    *edx = d;
}

static void cpuid_leaf7(const CpuDef *p, uint32_t subleaf, uint32_t *eax, uint32_t *ebx,
                        uint32_t *ecx, uint32_t *edx) {
    *eax = 0;
    *ebx = 0;
    *ecx = 0;
    *edx = 0;
    if (subleaf != 0) {
        return;
    }
    uint32_t b = 0, c = 0, d = 0;
    if (feat_has(p, CPU_FEAT_FSGSBASE))
        b |= 1u << 0;
    if (feat_has(p, CPU_FEAT_BMI1))
        b |= 1u << 3;
    if (feat_has(p, CPU_FEAT_AVX2))
        b |= 1u << 5;
    if (feat_has(p, CPU_FEAT_BMI2))
        b |= 1u << 8;
    if (feat_has(p, CPU_FEAT_AVX512F))
        b |= 1u << 16;
    if (feat_has(p, CPU_FEAT_AVX512DQ))
        b |= 1u << 17;
    if (feat_has(p, CPU_FEAT_RDSEED))
        b |= 1u << 18;
    if (feat_has(p, CPU_FEAT_ADX))
        b |= 1u << 19;
    if (feat_has(p, CPU_FEAT_AVX512IFMA))
        b |= 1u << 21;
    if (feat_has(p, CPU_FEAT_AVX512PF))
        b |= 1u << 26;
    if (feat_has(p, CPU_FEAT_AVX512ER))
        b |= 1u << 27;
    if (feat_has(p, CPU_FEAT_AVX512CD))
        b |= 1u << 28;
    if (feat_has(p, CPU_FEAT_SHA))
        b |= 1u << 29;
    if (feat_has(p, CPU_FEAT_AVX512BW))
        b |= 1u << 30;
    if (feat_has(p, CPU_FEAT_AVX512VL))
        b |= 1u << 31;
    if (feat_has(p, CPU_FEAT_AVX512VBMI))
        c |= 1u << 1;
    if (feat_has(p, CPU_FEAT_PKU))
        c |= 1u << 3;
    if (feat_has(p, CPU_FEAT_AVX512VBMI2))
        c |= 1u << 6;
    if (feat_has(p, CPU_FEAT_GFNI))
        c |= 1u << 8;
    if (feat_has(p, CPU_FEAT_VAES))
        c |= 1u << 9;
    if (feat_has(p, CPU_FEAT_VPCLMULQDQ))
        c |= 1u << 10;
    if (feat_has(p, CPU_FEAT_AVX512VNNI))
        c |= 1u << 11;
    if (feat_has(p, CPU_FEAT_AVX512BITALG))
        c |= 1u << 12;
    if (feat_has(p, CPU_FEAT_AVX512VPOPCNTDQ))
        c |= 1u << 14;
    if (feat_has(p, CPU_FEAT_RDPID))
        c |= 1u << 22;
    if (feat_has(p, CPU_FEAT_CLDEMOTE))
        c |= 1u << 25;
    if (feat_has(p, CPU_FEAT_MOVDIR))
        c |= 1u << 27;
    if (feat_has(p, CPU_FEAT_ENQCMD))
        c |= 1u << 29;
    if (feat_has(p, CPU_FEAT_AVX5124VNNIW))
        d |= 1u << 2;
    if (feat_has(p, CPU_FEAT_AVX5124FMAPS))
        d |= 1u << 3;
    if (feat_has(p, CPU_FEAT_AVX512VP2INTERSECT))
        d |= 1u << 8;
    if (feat_has(p, CPU_FEAT_SERIALIZE))
        d |= 1u << 18;
    if (feat_has(p, CPU_FEAT_AMXBF16))
        d |= 1u << 22;
    if (feat_has(p, CPU_FEAT_AVX512FP16))
        d |= 1u << 23;
    if (feat_has(p, CPU_FEAT_AMXTILE))
        d |= 1u << 24;
    if (feat_has(p, CPU_FEAT_AMXINT8))
        d |= 1u << 25;
    *ebx = b;
    *ecx = c;
    *edx = d;
}

static void cpuid_ext1(const CpuDef *p, uint32_t *eax, uint32_t *ebx, uint32_t *ecx,
                       uint32_t *edx) {
    *eax = 0;
    *ebx = 0;
    uint32_t c = 0, d = 0;
    if (feat_has(p, CPU_FEAT_X8664)) {
        d |= 1u << 11;
        d |= 1u << 29;
    }
    if (feat_has(p, CPU_FEAT_AMD3DNOW))
        d |= 1u << 31;
    if (feat_has(p, CPU_FEAT_ABM))
        c |= 1u << 5;
    if (feat_has(p, CPU_FEAT_SSE4A))
        c |= 1u << 6;
    if (feat_has(p, CPU_FEAT_XOP))
        c |= 1u << 11;
    if (feat_has(p, CPU_FEAT_FMA4))
        c |= 1u << 16;
    if (feat_has(p, CPU_FEAT_TBM))
        c |= 1u << 21;
    *ecx = c;
    *edx = d;
}

static void cpuid_eval(const CpuDef *p, uint32_t leaf, uint32_t subleaf, uint32_t *eax,
                       uint32_t *ebx, uint32_t *ecx, uint32_t *edx) {
    *eax = 0;
    *ebx = 0;
    *ecx = 0;
    *edx = 0;
    if (!p) {
        return;
    }
    if (leaf == 0) {
        uint32_t l7a, l7b, l7c, l7d;
        cpuid_leaf7(p, 0, &l7a, &l7b, &l7c, &l7d);
        *eax = (l7b | l7c | l7d) != 0 ? 7u : 1u;
        cpuid_vendor(p, ebx, edx, ecx);
    } else if (leaf == 1) {
        cpuid_leaf1(p, eax, ebx, ecx, edx);
    } else if (leaf == 7) {
        cpuid_leaf7(p, subleaf, eax, ebx, ecx, edx);
    } else if (leaf == 0x80000000u) {
        *eax = 0x80000001u;
    } else if (leaf == 0x80000001u) {
        cpuid_ext1(p, eax, ebx, ecx, edx);
    }
}

/* Commit the per-step write log to on_mem_write (coalesced, first-touch
 * order, only changed bytes) and clear it. */
static void commit_step_writes(ExecCpu *cpu) {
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
static void exec_string(ExecCpu *c, const StepMode *md, uint8_t op) {
    int kind; /* 0 movs, 1 cmps, 2 stos, 3 lods, 4 scas */
    int w;
    int addr_w = md->addr_w;
    uint64_t amask = width_mask(addr_w);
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

    si = reg_get(c, EXEC_SI, addr_w);
    di = reg_get(c, EXEC_DI, addr_w);
    count = reg_get(c, EXEC_CX, addr_w);
    step = bit(c, EXEC_F_DF) ? -w : w;
    if (md->rep && count == 0) {
        return; /* zero count: no memory access, flags unchanged */
    }
    for (;;) {
        uint64_t a = 0, b = 0, v = 0;
        if (kind == 0 || kind == 1 || kind == 3) { /* source read (DS:SI) */
            a = segmented ? mem_get_seg(c, src_seg, (uint16_t)si, w) : mem_get(c, si, w);
        }
        if (kind == 1 || kind == 4) { /* destination read (ES:DI) */
            b = segmented ? mem_get_seg(c, 2, (uint16_t)di, w) : mem_get(c, di, w);
        }
        if (c->step_err != EXEC_OK) {
            break;
        }
        if (kind == 0) { /* MOVS */
            if (segmented) {
                mem_put_seg(c, 2, (uint16_t)di, w, a);
            } else {
                mem_put(c, di, w, a);
            }
        } else if (kind == 2) { /* STOS */
            v = reg_get(c, 0, w);
            if (segmented) {
                mem_put_seg(c, 2, (uint16_t)di, w, v);
            } else {
                mem_put(c, di, w, v);
            }
        }
        if (c->step_err != EXEC_OK) {
            break;
        }
        if (kind == 1) { /* CMPS */
            sub_flags(c, a, b, a - b, w);
        } else if (kind == 3) { /* LODS */
            reg_set(c, 0, w, a);
        } else if (kind == 4) { /* SCAS */
            v = reg_get(c, 0, w);
            sub_flags(c, v, b, v - b, w);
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
    reg_set(c, EXEC_SI, addr_w, si);
    reg_set(c, EXEC_DI, addr_w, di);
    if (md->rep) {
        reg_set(c, EXEC_CX, addr_w, count);
    }
}

static ExecResult exec_step_core(ExecCpu *cpu) {
    ExecCpu *c = cpu;
    uint64_t snap_gpr[EXEC_GPR_COUNT];
    uint16_t snap_seg[4];
    uint64_t snap_fs_base, snap_gs_base;
    uint16_t snap_flags;
    uint64_t snap_ip = cpu->ip;
    bool snap_halted = cpu->halted;
    ExecResult r = EXEC_OK;
    uint64_t ip = cpu->ip;
    StepMode md;
    uint8_t op = 0;

#define NEED(n)                                                                                    \
    do {                                                                                           \
        if (!image_ok(c, ip, (n))) {                                                               \
            r = EXEC_ERR_TRUNCATED;                                                                \
            goto done;                                                                             \
        }                                                                                          \
    } while (0)

#define FETCH8(v)                                                                                  \
    do {                                                                                           \
        (v) = fetch_peek8(c, ip);                                                                  \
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
        if (decode_modrm(c, &ip, mb_, &md, &rm)) {                                                 \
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
            r = raise_ud(c, snap_ip, &nip_);                                                       \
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
            r = raise_ud(c, snap_ip, &nip);
            if (r == EXEC_ERR_FAULT) {
                ip = nip;
            }
            goto done;
        }
    }

    /* Prefixes exist only in 32/64-bit modes; 16-bit mode reads the opcode
     * directly (0x40..4x are INC/DEC there, and 0x66/0x67 are unsupported). */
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
            p = fetch_peek8(c, ip);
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
    md.stack_w = md.width == 2 || md.op66 ? 2 : (cpu->bits == 64 ? 8 : md.width);
    if (md.bits == 16 && md.op67 && cpu->profile &&
        !cpu_feat_contains(cpu->profile->feat, CPU_FEAT_I386)) {
        uint64_t nip = 0;
        r = raise_ud(c, snap_ip, &nip);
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
    if (md.lock && !lock_opcode_allowed(op)) {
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
        addr = fetch_le(c, &ip, aw, md.bits);
        if (c->segmented && md.bits == 16) {
            int seg_idx = md.seg_override >= 0 ? md.seg_override : 1; /* DS */
            if (aw == 4 && (addr >= 0x10000ULL || (uint64_t)w > 0x10000ULL - addr)) {
                r = EXEC_ERR_MEM_RANGE;
                goto done;
            }
            if (op == 0xA0 || op == 0xA1) {
                reg_set(cpu, 0, w, mem_get_seg(c, seg_idx, (uint16_t)addr, w));
            } else {
                mem_put_seg(c, seg_idx, (uint16_t)addr, w, reg_get(cpu, 0, w));
            }
        } else {
            if (md.bits == 64 && md.seg_override == 4) {
                addr += c->fs_base;
            } else if (md.bits == 64 && md.seg_override == 5) {
                addr += c->gs_base;
            }
            if (op == 0xA0 || op == 0xA1) {
                reg_set(cpu, 0, w, mem_get(c, addr, w));
            } else {
                mem_put(c, addr, w, reg_get(cpu, 0, w));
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
        exec_string(cpu, &md, op);
        break;

    case 0xFC: /* CLD */
        set_flag(cpu, EXEC_F_DF, 0);
        break;
    case 0xFD: /* STD */
        set_flag(cpu, EXEC_F_DF, 1);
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
            uint64_t a = reg_get(cpu, 0, md.width);
            uint64_t b = reg_get(cpu, reg, md.width);
            reg_set(cpu, 0, md.width, b);
            reg_set(cpu, reg, md.width, a);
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
        a = rm_get(cpu, &rm, w, md.rex);
        b = op_get(cpu, rm.reg, w, md.rex);
        rm_put(cpu, &rm, w, md.rex, b);
        op_set(cpu, rm.reg, w, md.rex, a);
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
        v = fetch_le(c, &ip, 1, md.bits);
        op_set(cpu, (op & 7) | (md.rex_b ? 8 : 0), 1, md.rex, v);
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
        v = fetch_le(c, &ip, nb, md.bits);
        reg_set(cpu, (op & 7) | (md.rex_b ? 8 : 0), md.width, v);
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
            rm_put(cpu, &rm, w, md.rex, op_get(c, rm.reg, w, md.rex));
        } else {
            op_set(cpu, rm.reg, w, md.rex, rm_get(c, &rm, w, md.rex));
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
        v = fetch_le(c, &ip, nb, md.bits);
        if (!width8 && md.width == 8) {
            v = sign_extend(v, 4);
        }
        rm_put(cpu, &rm, w, md.rex, v);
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
            v = fetch_le(c, &ip, nb, md.bits);
            b = width8 ? v : (md.width == 8 ? sign_extend(v, 4) : v);
            a = reg_get(c, 0, w);
            rm.mod = 3;
            rm.reg = 0;
        } else {
            DECODE_RM();
            if (md.lock && rm.mod == 3) {
                r = EXEC_ERR_UNSUPPORTED; /* LOCK requires a memory destination */
                goto done;
            }
            a = to_rm ? rm_get(c, &rm, w, md.rex) : op_get(c, rm.reg, w, md.rex);
            b = to_rm ? op_get(c, rm.reg, w, md.rex) : rm_get(c, &rm, w, md.rex);
        }
        if (kind == 0 || kind == 1) {
            carry = kind == 1 ? bit(cpu, EXEC_F_CF) : 0;
            out = a + b + (uint64_t)carry;
            add_flags_carry(cpu, a, b, w, carry);
        } else {
            carry = kind == 2 ? bit(cpu, EXEC_F_CF) : 0;
            out = a - b - (uint64_t)carry;
            sub_flags_carry(cpu, a, b, w, carry);
        }
        if (kind != 4) {
            if (imm) {
                reg_set(cpu, 0, w, out);
            } else if (to_rm) {
                rm_put(cpu, &rm, w, md.rex, out);
            } else {
                op_set(cpu, rm.reg, w, md.rex, out);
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
            a = rm_get(c, &rm, w, md.rex);
            b = op_get(c, rm.reg, w, md.rex);
        } else {
            a = op_get(c, rm.reg, w, md.rex);
            b = rm_get(c, &rm, w, md.rex);
        }
        out = family == 0x08 ? (a | b) : family == 0x20 ? (a & b) : (a ^ b);
        logic_flags(c, out, w);
        if (to_rm) {
            rm_put(c, &rm, w, md.rex, out);
        } else {
            op_set(c, rm.reg, w, md.rex, out);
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
        b = fetch_le(c, &ip, nb, md.bits);
        if (!width8 && md.width == 8) {
            b = sign_extend(b, 4);
        }
        a = reg_get(c, 0, w);
        out = family == 0x08 ? (a | b) : family == 0x20 ? (a & b) : (a ^ b);
        logic_flags(c, out, w);
        reg_set(c, 0, w, out);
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
        b = fetch_le(c, &ip, nb, md.bits);
        if (op == 0x83) {
            b = sign_extend(b, 1) & width_mask(w);
        } else if (op == 0x81 && md.width == 8) {
            b = sign_extend(b, 4);
        }
        a = rm_get(c, &rm, w, md.rex);
        if (rm.reg == 0 || rm.reg == 2) {
            carry = rm.reg == 2 ? bit(cpu, EXEC_F_CF) : 0;
            out = a + b + (uint64_t)carry;
            add_flags_carry(cpu, a, b, w, carry);
        } else if (rm.reg == 3 || rm.reg == 5 || rm.reg == 7) {
            carry = rm.reg == 3 ? bit(cpu, EXEC_F_CF) : 0;
            out = a - b - (uint64_t)carry;
            sub_flags_carry(cpu, a, b, w, carry);
        } else {
            out = rm.reg == 1 ? (a | b) : rm.reg == 4 ? (a & b) : (a ^ b);
            logic_flags(cpu, out, w);
        }
        if (rm.reg != 7) {
            rm_put(cpu, &rm, w, md.rex, out);
        }
        break;
    }

    case 0x84:
    case 0x85: { /* TEST r/m, r (ADR-0286 D2) */
        int w = op == 0x84 ? 1 : md.width;
        ModRM rm;
        uint64_t a, b;
        DECODE_RM();
        a = rm_get(c, &rm, w, md.rex);
        b = op_get(c, rm.reg, w, md.rex);
        logic_flags(c, a & b, w);
        break;
    }

    case 0x8D: { /* LEA r, m (ADR-0286 D2 rule 5) */
        ModRM rm;
        DECODE_RM();
        if (rm.mod == 3) {
            r = EXEC_ERR_UNSUPPORTED; /* register form is not LEA */
            goto done;
        }
        reg_set(c, rm.reg, md.width, rm.addr);
        break;
    }

    case 0xA8:
    case 0xA9: { /* TEST AL|AX|EAX|RAX, imm (ADR-0286 D2) */
        int width8 = op == 0xA8;
        int w = width8 ? 1 : md.width;
        int nb = width8 ? 1 : (md.width == 2 ? 2 : 4);
        uint64_t b;
        NEED(nb);
        b = fetch_le(c, &ip, nb, md.bits);
        if (!width8 && md.width == 8) {
            b = sign_extend(b, 4);
        }
        logic_flags(c, reg_get(c, 0, w) & b, w);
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
            count = (int)fetch_le(c, &ip, 1, md.bits);
        } else if (from_cl) {
            count = (int)(reg_get(c, EXEC_CX, 1) & 0xFFu);
        } else {
            count = 1;
        }
        a = rm_get(c, &rm, w, md.rex);
        count &= (w == 8) ? 0x3F : 0x1F;
        if (rm.reg <= 3) { /* rotates (ADR-0287 D2) */
            /* Intel SDM Vol. 2B: RCL/RCR mod (size + 1); ROL/ROR mod size. */
            count %= (rm.reg >= 2) ? (w * 8 + 1) : (w * 8);
            if (count == 0) {
                break; /* masked/reduced count 0: value and flags unchanged */
            }
            out = rotate_flags(cpu, rm.reg, a, count, w);
            rm_put(cpu, &rm, w, md.rex, out);
            break;
        }
        if (count == 0) {
            break; /* masked count 0: value and flags unchanged */
        }
        out = shift_flags(cpu, rm.reg == 4 ? 0 : rm.reg == 5 ? 1 : 2, a, count, w);
        rm_put(cpu, &rm, w, md.rex, out);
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
            b = fetch_le(c, &ip, nb, md.bits);
            if (!width8 && md.width == 8) {
                b = sign_extend(b, 4);
            }
            logic_flags(c, rm_get(c, &rm, w, md.rex) & b, w);
            break;
        }
        a = rm_get(c, &rm, w, md.rex);
        if (rm.reg == 2) { /* NOT */
            out = ~a;
            rm_put(c, &rm, w, md.rex, out);
            break;
        }
        if (rm.reg == 3) { /* NEG: flags as SUB 0 - operand, CF = (operand != 0) */
            out = (uint64_t)0 - a;
            sub_flags(cpu, 0, a, out, w);
            set_flag(cpu, EXEC_F_CF, (a & width_mask(w)) != 0);
            rm_put(c, &rm, w, md.rex, out);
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
                uint64_t acc = op_get(cpu, 0, 1, 0); /* AL */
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
                reg_set(cpu, 0, 2, (lo & 0xFFu) | ((hi & 0xFFu) << 8));
            } else if (w == 2) {
                uint64_t acc = reg_get(cpu, 0, 2);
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
                reg_set(cpu, 0, 2, lo);
                reg_set(cpu, EXEC_DX, 2, hi);
            } else if (w == 4) {
                uint64_t acc = reg_get(cpu, 0, 4);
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
                reg_set(cpu, 0, 4, lo);
                reg_set(cpu, EXEC_DX, 4, hi);
            } else {
                uint64_t acc = reg_get(cpu, 0, 8);
                if (is_signed) {
                    mul_s64(acc, a, &hi, &lo);
                } else {
                    mul_u64(acc, a, &hi, &lo);
                }
                reg_set(cpu, 0, 8, lo);
                reg_set(cpu, EXEC_DX, 8, hi);
            }
            if (is_signed) {
                expect_hi = (lo & (1ULL << (w * 8 - 1))) ? width_mask(w) : 0;
                set_flag(cpu, EXEC_F_CF, hi != expect_hi);
                set_flag(cpu, EXEC_F_OF, hi != expect_hi);
            } else {
                set_flag(cpu, EXEC_F_CF, hi != 0);
                set_flag(cpu, EXEC_F_OF, hi != 0);
            }
            break;
        }
        /* DIV /6 and IDIV /7 (ADR-0287 D1): #DE on zero divisor or overflow. */
        {
            int is_signed = rm.reg == 7;
            int bad = 0;
            uint64_t q = 0, rem = 0;
            if (w == 1) {
                uint64_t ax = reg_get(cpu, 0, 2);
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
                    reg_set(cpu, 0, 2, (q & 0xFF) | ((rem & 0xFF) << 8));
                }
            } else if (w == 2) {
                uint64_t dividend = (reg_get(cpu, EXEC_DX, 2) << 16) | reg_get(cpu, 0, 2);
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
                    reg_set(cpu, 0, 2, q);
                    reg_set(cpu, EXEC_DX, 2, rem);
                }
            } else if (w == 4) {
                uint64_t dividend = (reg_get(cpu, EXEC_DX, 4) << 32) | reg_get(cpu, 0, 4);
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
                    reg_set(cpu, 0, 4, q);
                    reg_set(cpu, EXEC_DX, 4, rem);
                }
            } else { /* w == 8 */
                uint64_t lo = reg_get(cpu, 0, 8), hi = reg_get(cpu, EXEC_DX, 8);
                if (is_signed) {
                    if (!div_s128_s64(hi, lo, a, &q, &rem)) {
                        bad = 1;
                    }
                } else {
                    if (!div_u128_u64(hi, lo, a, &q, &rem)) {
                        bad = 1;
                    }
                }
                if (!bad) {
                    reg_set(cpu, 0, 8, q);
                    reg_set(cpu, EXEC_DX, 8, rem);
                }
            }
            if (bad) {
                uint64_t nip = 0;
                r = raise_fault(cpu, 0, snap_ip, &nip, EXEC_ERR_DIVIDE);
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
        a = reg_get(c, idx, w);
        cf = cpu->flags & (1u << EXEC_F_CF);
        out = inc ? a + 1 : a - 1;
        if (inc) {
            add_flags(cpu, a, 1, out, w);
        } else {
            sub_flags(cpu, a, 1, out, w);
        }
        cpu->flags = (uint16_t)((cpu->flags & ~(1u << EXEC_F_CF)) | cf);
        reg_set(cpu, idx, w, out);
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
                target = rm_get(c, &rm, ew, md.rex);
                sp = reg_get(c, EXEC_SP, sp_w) - step;
                stack_put(cpu, &md, sp, md.stack_w, ip);
                reg_set(cpu, EXEC_SP, sp_w, sp);
                ip = target & width_mask(ew);
                break;
            }
            if (rm.reg == 4) { /* JMP r/m (ADR-0317 D1) */
                target = rm_get(c, &rm, ew, md.rex);
                ip = target & width_mask(ew);
                break;
            }
            if (rm.reg == 6) { /* PUSH r/m (ADR-0317 D1) */
                a = rm_get(c, &rm, ew, md.rex);
                sp = reg_get(c, EXEC_SP, sp_w) - step;
                stack_put(cpu, &md, sp, md.stack_w, a);
                reg_set(cpu, EXEC_SP, sp_w, sp);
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
                new_ip = mem_get_seg(c, rm.seg, (uint16_t)rm.addr, 2);
                new_cs = mem_get_seg(c, rm.seg, (uint16_t)(rm.addr + 2), 2);
                if (c->step_err != EXEC_OK) {
                    r = c->step_err;
                    goto done;
                }
                if (rm.reg == 3) {
                    uint64_t cur_sp = reg_get(c, EXEC_SP, 2);
                    uint16_t sp1 = (uint16_t)(cur_sp - 2);
                    uint16_t sp2 = (uint16_t)(cur_sp - 4);
                    stack_put(cpu, &md, sp1, 2, c->seg[0]);
                    stack_put(cpu, &md, sp2, 2, (uint16_t)ip);
                    reg_set(cpu, EXEC_SP, 2, sp2);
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
        a = rm_get(c, &rm, w, md.rex);
        out = rm.reg == 0 ? a + 1 : a - 1;
        cf = cpu->flags & (1u << EXEC_F_CF);
        if (rm.reg == 0) {
            add_flags(cpu, a, 1, out, w);
        } else {
            sub_flags(cpu, a, 1, out, w);
        }
        cpu->flags = (uint16_t)((cpu->flags & ~(1u << EXEC_F_CF)) | cf);
        rm_put(cpu, &rm, w, md.rex, out);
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
        if (decode_modrm(c, &ip, mb, &md, &rm)) {
            r = EXEC_ERR_TRUNCATED;
            goto done;
        }
        step = (uint64_t)md.stack_w;
        sp = reg_get(c, EXEC_SP, sp_w);
        val = stack_get(cpu, &md, sp, md.stack_w);
        reg_set(cpu, EXEC_SP, sp_w, sp + step);
        if (rm.mod != 3) {
            uint64_t tmp_ip = rm_ip;
            if (decode_modrm(c, &tmp_ip, mb, &md, &rm)) {
                r = EXEC_ERR_TRUNCATED;
                goto done;
            }
        }
        rm_put(cpu, &rm, dst_w, md.rex, val);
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
        v = rm_get(cpu, &rm, src_w, md.rex);
        if (md.width == 8) {
            v = sign_extend(v, 4);
        }
        op_set(cpu, rm.reg, md.width, md.rex, v);
        break;
    }

    case 0x6C:
    case 0x6D:
    case 0x6E:
    case 0x6F: { /* INSB/INSW/INSD/OUTSB/OUTSW/OUTSD (ADR-0320 D2) */
        int is_out = (op & 2) != 0;
        int width8 = (op & 1) == 0;
        int w = width8 ? 1 : (md.bits == 16 || md.op66 ? 2 : 4);
        int addr_w = md.addr_w;
        uint64_t amask = width_mask(addr_w);
        int segmented = c->segmented && md.bits == 16;
        int src_seg = md.seg_override >= 0 ? md.seg_override : 1; /* DS slot */
        uint16_t port = (uint16_t)(reg_get(c, EXEC_DX, 2) & 0xFFFFu);
        uint64_t si = reg_get(c, EXEC_SI, addr_w);
        uint64_t di = reg_get(c, EXEC_DI, addr_w);
        uint64_t count = reg_get(c, EXEC_CX, addr_w);
        int step = bit(c, EXEC_F_DF) ? -w : w;

        GATE_FEAT(CPU_FEAT_I80186);
        if (md.rep && count == 0) {
            break; /* zero count: no memory access or port callback */
        }
        for (;;) {
            if (is_out) {
                uint64_t v =
                    segmented ? mem_get_seg(c, src_seg, (uint16_t)si, w) : mem_get(c, si, w);
                if (c->step_err != EXEC_OK) {
                    r = c->step_err;
                    goto done;
                }
                if (!c->on_port_out) {
                    r = EXEC_ERR_UNSUPPORTED;
                    goto done;
                }
                c->on_port_out(c->on_port_user, port, w, (uint32_t)(v & width_mask(w)));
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
                    mem_put_seg(c, 2, (uint16_t)di, w, v);
                } else {
                    mem_put(c, di, w, v);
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
            reg_set(c, EXEC_SI, addr_w, si);
        } else {
            reg_set(c, EXEC_DI, addr_w, di);
        }
        if (md.rep) {
            reg_set(c, EXEC_CX, addr_w, count);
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
        old_al = (uint8_t)(reg_get(c, EXEC_AX, 1) & 0xFFu);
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
            set_flag(c, EXEC_F_AF, 1);
        } else {
            set_flag(c, EXEC_F_AF, 0);
        }
        if ((old_al > 0x99u) || old_cf) {
            al = (uint8_t)((op == 0x27 ? (al + 0x60u) : (al - 0x60u)) & 0xFFu);
            cf = 1;
        }
        reg_set(c, EXEC_AX, 1, al);
        set_flag(c, EXEC_F_CF, cf);
        set_flag(c, EXEC_F_SF, (al & 0x80u) != 0);
        set_flag(c, EXEC_F_ZF, al == 0);
        set_flag(c, EXEC_F_PF, parity8(al));
        break;
    }

    case 0x37:   /* AAA (ADR-0321 D3) */
    case 0x3F: { /* AAS (ADR-0321 D3) */
        uint16_t ax;
        if (md.bits == 64) {
            r = EXEC_ERR_UNSUPPORTED;
            goto done;
        }
        ax = (uint16_t)(reg_get(c, EXEC_AX, 2) & 0xFFFFu);
        if (((ax & 0x0Fu) > 9u) || bit(c, EXEC_F_AF)) {
            ax = (uint16_t)((op == 0x37 ? (ax + 0x0106u) : (ax - 0x0106u)) & 0xFFFFu);
            set_flag(c, EXEC_F_AF, 1);
            set_flag(c, EXEC_F_CF, 1);
        } else {
            set_flag(c, EXEC_F_AF, 0);
            set_flag(c, EXEC_F_CF, 0);
        }
        ax = (uint16_t)(ax & 0xFF0Fu);
        reg_set(c, EXEC_AX, 2, ax);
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
        al = (uint8_t)(reg_get(c, EXEC_AX, 1) & 0xFFu);
        ah = (uint8_t)((reg_get(c, EXEC_AX, 2) >> 8) & 0xFFu);
        if (op == 0xD4) {
            if (base == 0) {
                uint64_t nip = ip;
                r = raise_fault(c, 0, snap_ip, &nip, EXEC_ERR_DIVIDE);
                ip = nip;
                goto done;
            }
            res_ah = (uint8_t)(al / base);
            res_al = (uint8_t)(al % base);
        } else {
            res_al = (uint8_t)((al + (uint32_t)ah * base) & 0xFFu);
            res_ah = 0;
        }
        reg_set(c, EXEC_AX, 2, ((uint64_t)res_ah << 8) | res_al);
        set_flag(c, EXEC_F_SF, (res_al & 0x80u) != 0);
        set_flag(c, EXEC_F_ZF, res_al == 0);
        set_flag(c, EXEC_F_PF, parity8(res_al));
        break;
    }

    case 0xE4:
    case 0xE5:
    case 0xE6:
    case 0xE7: { /* IN/OUT AL|AX|EAX, imm8 (ADR-0285 D2) */
        int is_out = (op & 2) != 0;
        int width8 = (op & 1) == 0;
        int w = width8 ? 1 : (md.bits == 16 || md.op66 ? 2 : 4);
        uint64_t port;
        NEED(1);
        port = fetch_le(c, &ip, 1, md.bits);
        if (is_out) {
            if (!c->on_port_out) {
                r = EXEC_ERR_UNSUPPORTED;
                goto done;
            }
            c->on_port_out(c->on_port_user, (uint16_t)port, w,
                           (uint32_t)(reg_get(c, 0, w) & width_mask(w)));
        } else {
            uint32_t v;
            if (!c->on_port_in) {
                r = EXEC_ERR_UNSUPPORTED;
                goto done;
            }
            v = c->on_port_in(c->on_port_user, (uint16_t)port, w);
            reg_set(c, 0, w, v);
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
        int w = width8 ? 1 : (md.bits == 16 || md.op66 ? 2 : 4);
        uint16_t port = (uint16_t)(reg_get(c, EXEC_DX, 2) & 0xFFFFu);
        if (is_out) {
            if (!c->on_port_out) {
                r = EXEC_ERR_UNSUPPORTED;
                goto done;
            }
            c->on_port_out(c->on_port_user, port, w, (uint32_t)(reg_get(c, 0, w) & width_mask(w)));
        } else {
            uint32_t v;
            if (!c->on_port_in) {
                r = EXEC_ERR_UNSUPPORTED;
                goto done;
            }
            v = c->on_port_in(c->on_port_user, port, w);
            reg_set(c, 0, w, v);
        }
        c->step_port_accesses++;
        break;
    }

    case 0xCD: { /* INT imm8 (ADR-0285 D3) */
        uint64_t v;
        int vector;
        NEED(1);
        v = fetch_le(c, &ip, 1, md.bits);
        vector = (int)(v & 0xFF);
        r = int_deliver(c, vector, &ip);
        if (r != EXEC_OK) {
            goto done;
        }
        break;
    }
    case 0xCC: /* INT3 (vector 3) */
        r = int_deliver(c, 3, &ip);
        if (r != EXEC_OK) {
            goto done;
        }
        break;
    case 0xF1: /* INT1 / ICEBP (vector 1; ADR-0322 D3) */
        if (md.lock || md.rep) {
            r = EXEC_ERR_UNSUPPORTED;
            goto done;
        }
        r = int_deliver(c, 1, &ip);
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
        addr2 = (rm.addr + (uint64_t)w) & width_mask(rm.addr_w);
        lo_u = (c->segmented && md.bits == 16) ? mem_get_seg(c, rm.seg, (uint16_t)rm.addr, w)
                                               : mem_get(c, rm.addr, w);
        hi_u = (c->segmented && md.bits == 16) ? mem_get_seg(c, rm.seg, (uint16_t)addr2, w)
                                               : mem_get(c, addr2, w);
        if (c->step_err != EXEC_OK) {
            r = c->step_err;
            goto done;
        }
        idx = (int64_t)sign_extend(reg_get(c, rm.reg, w), w);
        lo = (int64_t)sign_extend(lo_u, w);
        hi = (int64_t)sign_extend(hi_u, w);
        if (idx < lo || idx > hi) {
            r = raise_fault(c, 5, snap_ip, &ip, EXEC_ERR_UNSUPPORTED);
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
        r = int_deliver(c, 4, &ip);
        if (r != EXEC_OK) {
            goto done;
        }
        break;
    }
    case 0x9B: /* WAIT / FWAIT: deterministic no-op (ADR-0295 D4) */
        break;
    case 0x9C: { /* PUSHF/PUSHFD/PUSHFQ (ADR-0286 D3 rule 1) */
        int sp_w = md.bits == 16 ? 2 : (md.bits == 32 ? 4 : 8);
        uint64_t step = (uint64_t)md.stack_w;
        uint64_t sp = reg_get(c, EXEC_SP, sp_w) - step;
        stack_put(c, &md, sp, md.stack_w, (uint64_t)c->flags);
        reg_set(c, EXEC_SP, sp_w, sp);
        break;
    }
    case 0x9D: { /* POPF/POPFD/POPFQ: low 16 bits into FLAGS */
        int sp_w = md.bits == 16 ? 2 : (md.bits == 32 ? 4 : 8);
        uint64_t step = (uint64_t)md.stack_w;
        uint64_t sp = reg_get(c, EXEC_SP, sp_w);
        c->flags = (uint16_t)stack_get(c, &md, sp, md.stack_w);
        reg_set(c, EXEC_SP, sp_w, sp + step);
        break;
    }
    case 0x98: { /* CBW / CWDE / CDQE (operand size follows md.width) */
        int w = md.width;
        uint64_t src = reg_get(cpu, 0, w / 2);
        reg_set(cpu, 0, w, sign_extend(src, w / 2));
        break;
    }
    case 0x99: { /* CWD / CDQ / CQO */
        int w = md.width;
        uint64_t src = reg_get(cpu, 0, w);
        uint64_t sgn = (src >> (w * 8 - 1)) & 1u;
        reg_set(cpu, EXEC_DX, w, sgn ? width_mask(w) : 0);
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
        set_flag(cpu, EXEC_F_SF, (ah & 0x80u) != 0);
        set_flag(cpu, EXEC_F_ZF, (ah & 0x40u) != 0);
        set_flag(cpu, EXEC_F_AF, (ah & 0x10u) != 0);
        set_flag(cpu, EXEC_F_PF, (ah & 0x04u) != 0);
        set_flag(cpu, EXEC_F_CF, (ah & 0x01u) != 0);
        break;
    }
    case 0xD7: { /* XLAT/XLATB: AL = [seg:BX/EBX/RBX + AL] (ADR-0288 D2) */
        int addr_w = md.addr_w;
        uint64_t base = reg_get(cpu, EXEC_BX, addr_w);
        uint64_t al = op_get(cpu, 0, 1, 0);
        uint64_t off = (base + al) & width_mask(addr_w);
        int seg = md.seg_override >= 0 ? md.seg_override : 1; /* DS */
        uint64_t v = (c->segmented && md.bits == 16) ? mem_get_seg(c, seg, (uint16_t)off, 1)
                                                     : mem_get(c, off, 1);
        op_set(cpu, 0, 1, 0, v);
        break;
    }
    case 0xF5: /* CMC */
        set_flag(cpu, EXEC_F_CF, !bit(cpu, EXEC_F_CF));
        break;
    case 0xF8: /* CLC */
        set_flag(cpu, EXEC_F_CF, 0);
        break;
    case 0xF9: /* STC */
        set_flag(cpu, EXEC_F_CF, 1);
        break;
    case 0x8C: { /* MOV r/m16, Sreg (ADR-0286 D3 rule 3) */
        ModRM rm;
        DECODE_RM();
        if (rm.reg > 3) {
            r = EXEC_ERR_UNSUPPORTED; /* FS/GS/reserved */
            goto done;
        }
        rm_put(c, &rm, 2, md.rex, c->seg[seg_slot[rm.reg]]);
        break;
    }
    case 0x8E: { /* MOV Sreg, r/m16 (ADR-0286 D3 rule 3) */
        ModRM rm;
        DECODE_RM();
        if (rm.reg > 3 || rm.reg == 1) {
            r = EXEC_ERR_UNSUPPORTED; /* CS load and FS/GS/reserved */
            goto done;
        }
        c->seg[seg_slot[rm.reg]] = (uint16_t)rm_get(c, &rm, 2, md.rex);
        break;
    }
    case 0x06:
    case 0x0E:
    case 0x16:
    case 0x1E: { /* PUSH ES/CS/SS/DS (ADR-0286 D3 rule 4) */
        int sp_w = md.bits == 16 ? 2 : (md.bits == 32 ? 4 : 8);
        uint64_t step = (uint64_t)md.stack_w;
        uint64_t sp;
        if (md.bits == 64) {
            r = EXEC_ERR_UNSUPPORTED;
            goto done;
        }
        sp = reg_get(c, EXEC_SP, sp_w) - step;
        stack_put(c, &md, sp, md.stack_w, c->seg[seg_slot[(op >> 3) & 3]]);
        reg_set(c, EXEC_SP, sp_w, sp);
        break;
    }
    case 0x07:
    case 0x17:
    case 0x1F: { /* POP ES/SS/DS (ADR-0286 D3 rule 4) */
        int sp_w = md.bits == 16 ? 2 : (md.bits == 32 ? 4 : 8);
        uint64_t step = (uint64_t)md.stack_w;
        uint64_t sp;
        if (md.bits == 64) {
            r = EXEC_ERR_UNSUPPORTED;
            goto done;
        }
        sp = reg_get(c, EXEC_SP, sp_w);
        c->seg[seg_slot[(op >> 3) & 3]] = (uint16_t)stack_get(c, &md, sp, md.stack_w);
        reg_set(c, EXEC_SP, sp_w, sp + step);
        break;
    }
    case 0xCF: { /* IRET (segmented 16-bit only) */
        uint16_t sp;
        uint64_t nip, ncs, nfl;
        if (!(c->segmented && md.bits == 16)) {
            r = EXEC_ERR_UNSUPPORTED;
            goto done;
        }
        sp = (uint16_t)reg_get(c, EXEC_SP, 2);
        nip = stack_get(c, &md, sp, 2);
        ncs = stack_get(c, &md, (uint16_t)(sp + 2), 2);
        nfl = stack_get(c, &md, (uint16_t)(sp + 4), 2);
        if (c->step_err != EXEC_OK) {
            r = c->step_err;
            goto done;
        }
        reg_set(c, EXEC_SP, 2, (uint16_t)(sp + 6));
        c->seg[0] = (uint16_t)ncs;
        c->flags = (uint16_t)nfl;
        ip = (uint16_t)nip;
        break;
    }
    case 0xFA: /* CLI */
        set_flag(c, EXEC_F_IF, 0);
        break;
    case 0xFB: /* STI */
        set_flag(c, EXEC_F_IF, 1);
        break;

    case 0xE0:
    case 0xE1:
    case 0xE2: { /* LOOPNE / LOOPE / LOOP rel8 (ADR-0287 D4) */
        int addr_w = md.addr_w;
        uint64_t d, count;
        int taken;
        NEED(1);
        d = fetch_le(c, &ip, 1, md.bits);
        count = (reg_get(cpu, EXEC_CX, addr_w) - 1) & width_mask(addr_w);
        reg_set(cpu, EXEC_CX, addr_w, count);
        taken = count != 0;
        if (op == 0xE1) {
            taken = taken && bit(cpu, EXEC_F_ZF);
        } else if (op == 0xE0) {
            taken = taken && !bit(cpu, EXEC_F_ZF);
        }
        if (taken) {
            ip = (uint64_t)((int64_t)ip + (int64_t)sign_extend(d, 1));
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
        d = fetch_le(c, &ip, 1, md.bits);
        if (reg_get(cpu, EXEC_CX, addr_w) == 0) {
            ip = (uint64_t)((int64_t)ip + (int64_t)sign_extend(d, 1));
            if (md.bits == 16) {
                ip = (uint16_t)ip;
            }
        }
        break;
    }
    case 0xEB: { /* JMP rel8 */
        uint64_t d;
        NEED(1);
        d = fetch_le(c, &ip, 1, md.bits);
        ip = (uint64_t)((int64_t)ip + (int64_t)sign_extend(d, 1));
        if (md.bits == 16) {
            ip = (uint16_t)ip;
        }
        break;
    }
    case 0xE9: { /* JMP rel16 (16-bit mode) / rel32 */
        int nb = md.bits == 16 ? 2 : 4;
        uint64_t d;
        NEED(nb);
        d = fetch_le(c, &ip, nb, md.bits);
        ip = (uint64_t)((int64_t)ip + (int64_t)sign_extend(d, nb));
        if (md.bits == 16) {
            ip = (uint16_t)ip;
        }
        break;
    }
    case 0x0F: { /* CPUID (0F A2) or Jcc rel32 (80..8F) */
        uint8_t cc;
        NEED(1);
        FETCH8(cc);
        if (md.lock && !lock_0f_allowed(cc)) {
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
            cpuid_eval(cpu->profile, leaf, subleaf, &eax, &ebx, &ecx, &edx);
            cpu->gpr[EXEC_AX] = eax;
            cpu->gpr[EXEC_BX] = ebx;
            cpu->gpr[EXEC_CX] = ecx;
            cpu->gpr[EXEC_DX] = edx;
            break;
        }
        if (cc == 0xB2) { /* LSS r16, m16:16 (segmented 16-bit real mode; ADR-0322 D4) */
            ModRM rm;
            uint64_t off16, seg16;
            if (!c->segmented || md.bits != 16 || md.lock || md.rep || md.op66) {
                r = EXEC_ERR_UNSUPPORTED;
                goto done;
            }
            GATE_FEAT(CPU_FEAT_I386);
            DECODE_RM();
            if (rm.mod == 3) {
                r = EXEC_ERR_UNSUPPORTED;
                goto done;
            }
            if (rm.addr_w == 4 && rm.addr > 0xFFFCu) {
                r = EXEC_ERR_MEM_RANGE;
                goto done;
            }
            off16 = mem_get_seg(c, rm.seg, (uint16_t)rm.addr, 2);
            seg16 = mem_get_seg(c, rm.seg, (uint16_t)(rm.addr + 2), 2);
            if (c->step_err != EXEC_OK) {
                r = c->step_err;
                goto done;
            }
            reg_set(c, rm.reg, 2, off16);
            c->seg[3] = (uint16_t)seg16; /* SS */
            break;
        }
        if (cc == 0xB6 || cc == 0xB7 || cc == 0xBE || cc == 0xBF) {
            /* MOVZX/MOVSX (ADR-0288 D3): dest md.width, source 8 or 16 bits. */
            ModRM rm;
            int src_w = (cc == 0xB6 || cc == 0xBE) ? 1 : 2;
            uint64_t v;
            GATE_FEAT(CPU_FEAT_I386);
            DECODE_RM();
            v = rm_get(cpu, &rm, src_w, md.rex);
            if (cc == 0xBE || cc == 0xBF) {
                v = sign_extend(v, src_w);
            }
            op_set(cpu, rm.reg, md.width, md.rex, v);
            break;
        }
        if (cc == 0xAF) { /* IMUL r, r/m (ADR-0288 D3) */
            ModRM rm;
            uint64_t a, b, lo, hi, expect_hi;
            GATE_FEAT(CPU_FEAT_I386);
            DECODE_RM();
            a = rm_get(cpu, &rm, md.width, md.rex);
            b = op_get(cpu, rm.reg, md.width, md.rex);
            imul_prod(b, a, md.width, &lo, &hi);
            op_set(cpu, rm.reg, md.width, md.rex, lo);
            expect_hi = (lo & (1ULL << (md.width * 8 - 1))) ? width_mask(md.width) : 0;
            set_flag(cpu, EXEC_F_CF, hi != expect_hi);
            set_flag(cpu, EXEC_F_OF, hi != expect_hi);
            break;
        }
        if (cc == 0x05) { /* SYSCALL (64-bit host trap only, ADR-0285 D3) */
            if (md.bits != 64) {
                r = EXEC_ERR_UNSUPPORTED;
                goto done;
            }
            if (c->on_trap && c->on_trap(c->on_trap_user, EXEC_TRAP_SYSCALL, 0) != 0) {
                break; /* host handled: IP already advanced by 2 */
            }
            r = EXEC_ERR_UNSUPPORTED;
            goto done;
        }
        if (cc >= 0x40 && cc <= 0x4F) { /* CMOVcc (SDM Vol.2 CMOVcc); requires i686 */
            ModRM rm;
            uint64_t src;
            GATE_FEAT(CPU_FEAT_I686);
            DECODE_RM();
            src = rm_get(cpu, &rm, md.width, md.rex);
            if (cpu->step_err != EXEC_OK) {
                goto done;
            }
            if (jcc_taken(cpu, cc & 0x0F)) {
                op_set(cpu, rm.reg, md.width, md.rex, src);
            } else if (md.bits == 64 && md.width == 4) {
                /* Intel SDM Vol. 2A CMOVcc: 32-bit dest in 64-bit mode still
                 * zero-extends into 64 bits when the condition is false (ADR-0300). */
                reg_set(cpu, rm.reg, 4, reg_get(cpu, rm.reg, 4));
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
            rm_put(cpu, &rm, 1, md.rex, jcc_taken(cpu, cc & 0x0F) ? 1 : 0);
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
            off = op_get(cpu, rm.reg, md.width, md.rex);
            bitidx = off & (uint64_t)(nbits - 1);
            if (rm.mod != 3) {
                /* SDM bit-string addressing (Vol.1 §3.1.2.5): the signed bit
                 * offset displaces the addressed word. */
                int shift = md.width == 2 ? 4 : md.width == 4 ? 5 : 6;
                int64_t delta = (int64_t)sign_extend(off, md.width) >> shift;
                uint64_t naddr = rm.addr + (uint64_t)delta * (uint64_t)md.width;
                if (md.bits == 16) {
                    naddr = (uint16_t)naddr;
                }
                mem = rm;
                mem.addr = naddr;
                tp = &mem;
            }
            v = rm_get(cpu, tp, md.width, md.rex);
            if (cpu->step_err != EXEC_OK) {
                goto done;
            }
            set_flag(cpu, EXEC_F_CF, (int)((v >> bitidx) & 1u));
            if (kind != 0) {
                uint64_t mask = 1ULL << bitidx;
                if (kind == 1) {
                    v |= mask;
                } else if (kind == 2) {
                    v &= ~mask;
                } else {
                    v ^= mask;
                }
                rm_put(cpu, tp, md.width, md.rex, v);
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
            imm = fetch_le(c, &ip, 1, md.bits);
            kind = rm.reg - 4;
            bitidx = imm & (uint64_t)(nbits - 1);
            v = rm_get(cpu, &rm, md.width, md.rex);
            if (cpu->step_err != EXEC_OK) {
                goto done;
            }
            set_flag(cpu, EXEC_F_CF, (int)((v >> bitidx) & 1u));
            if (kind != 0) {
                uint64_t mask = 1ULL << bitidx;
                if (kind == 1) {
                    v |= mask;
                } else if (kind == 2) {
                    v &= ~mask;
                } else {
                    v ^= mask;
                }
                rm_put(cpu, &rm, md.width, md.rex, v);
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
            src = rm_get(cpu, &rm, md.width, md.rex);
            if (cpu->step_err != EXEC_OK) {
                goto done;
            }
            if (cc == 0xB8) { /* POPCNT */
                for (int i = 0; i < nbits; i++) {
                    if ((src >> i) & 1u) {
                        count++;
                    }
                }
                set_flag(cpu, EXEC_F_CF, 0);
            } else if (cc == 0xBC) { /* TZCNT */
                while (count < (uint64_t)nbits && ((src >> count) & 1u) == 0) {
                    count++;
                }
                set_flag(cpu, EXEC_F_CF, src == 0);
            } else { /* LZCNT */
                while (count < (uint64_t)nbits && ((src >> (nbits - 1 - (int)count)) & 1u) == 0) {
                    count++;
                }
                set_flag(cpu, EXEC_F_CF, src == 0);
            }
            set_flag(cpu, EXEC_F_ZF, count == 0);
            set_flag(cpu, EXEC_F_OF, 0);
            set_flag(cpu, EXEC_F_SF, 0);
            set_flag(cpu, EXEC_F_AF, 0);
            set_flag(cpu, EXEC_F_PF, 0);
            op_set(cpu, rm.reg, md.width, md.rex, count);
            break;
        }
        if (cc == 0xBC || cc == 0xBD) { /* BSF/BSR (SDM Vol.2); requires i386 */
            ModRM rm;
            uint64_t src, idx = 0;
            int nbits = md.width * 8;
            GATE_FEAT(CPU_FEAT_I386);
            DECODE_RM();
            src = rm_get(cpu, &rm, md.width, md.rex);
            if (cpu->step_err != EXEC_OK) {
                goto done;
            }
            if (src == 0) {
                set_flag(cpu, EXEC_F_ZF, 1); /* destination unchanged (ADR-0289 D3) */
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
            set_flag(cpu, EXEC_F_ZF, 0);
            op_set(cpu, rm.reg, md.width, md.rex, idx);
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
                count = (int)(reg_get(cpu, EXEC_CX, 1) & 0xFFu);
            } else {
                NEED(1);
                count = (int)fetch_le(c, &ip, 1, md.bits);
            }
            count &= (md.width == 8) ? 0x3F : 0x1F;
            dest = rm_get(cpu, &rm, md.width, md.rex);
            if (cpu->step_err != EXEC_OK) {
                goto done;
            }
            if (count == 0) {
                break; /* masked count 0: value and flags unchanged */
            }
            src = op_get(cpu, rm.reg, md.width, md.rex);
            out = shld_shrd_flags(cpu, kind, dest, src, count, md.width);
            rm_put(cpu, &rm, md.width, md.rex, out);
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
            dst = rm_get(cpu, &rm, w, md.rex);
            src = op_get(cpu, rm.reg, w, md.rex);
            if (cpu->step_err != EXEC_OK) {
                goto done;
            }
            sum = (dst + src) & width_mask(w);
            add_flags_carry(cpu, dst, src, w, 0);
            /* Intel SDM Vol. 2C XADD: SRC := old_DEST; DEST := TEMP. */
            op_set(cpu, rm.reg, w, md.rex, dst);
            rm_put(cpu, &rm, w, md.rex, sum);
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
            acc = op_get(cpu, 0, w, md.rex);
            dst = rm_get(cpu, &rm, w, md.rex);
            src = op_get(cpu, rm.reg, w, md.rex);
            if (cpu->step_err != EXEC_OK) {
                goto done;
            }
            sub_flags_carry(cpu, acc, dst, w, 0);
            if (acc == dst) {
                rm_put(cpu, &rm, w, md.rex, src);
            } else {
                op_set(cpu, 0, w, md.rex, dst);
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
            v = reg_get(cpu, reg, md.width);
            for (int i = 0; i < md.width; i++) {
                out = (out << 8) | ((v >> (8 * i)) & 0xFFu);
            }
            reg_set(cpu, reg, md.width, out);
            break;
        }
        if (cc == 0xC7) { /* 0F C7 /1 CMPXCHG8B/16B, /6 RDRAND, /7 RDSEED (ADR-0290) */
            uint8_t mb;
            int reg;
            ModRM rm;
            NEED(1);
            mb = fetch_peek8(c, ip);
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
                reg_set(cpu, (mb & 7) | (md.rex_b ? 8 : 0), md.bits == 64 ? 8 : 4, 0);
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
            if (decode_modrm(c, &ip, mb, &md, &rm)) {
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
                    uint64_t lo = seg16 ? mem_get_seg(c, rm.seg, a0, 8) : mem_get(c, rm.addr, 8);
                    uint64_t hi;
                    if (c->step_err != EXEC_OK) {
                        goto done;
                    }
                    hi = seg16 ? mem_get_seg(c, rm.seg, (uint16_t)(a0 + 8), 8)
                               : mem_get(c, rm.addr + 8, 8);
                    if (c->step_err != EXEC_OK) {
                        goto done;
                    }
                    if (c->gpr[EXEC_AX] == lo && c->gpr[EXEC_DX] == hi) {
                        set_flag(cpu, EXEC_F_ZF, 1);
                        if (seg16) {
                            mem_put_seg(c, rm.seg, a0, 8, c->gpr[EXEC_BX]);
                            mem_put_seg(c, rm.seg, (uint16_t)(a0 + 8), 8, c->gpr[EXEC_CX]);
                        } else {
                            mem_put(c, rm.addr, 8, c->gpr[EXEC_BX]);
                            mem_put(c, rm.addr + 8, 8, c->gpr[EXEC_CX]);
                        }
                        if (c->step_err != EXEC_OK) {
                            goto done;
                        }
                    } else {
                        set_flag(cpu, EXEC_F_ZF, 0);
                        c->gpr[EXEC_AX] = lo;
                        c->gpr[EXEC_DX] = hi;
                    }
                } else {
                    /* CMPXCHG8B: EDX:EAX vs m64; equal writes ECX:EBX. */
                    uint64_t v = seg16 ? mem_get_seg(c, rm.seg, a0, 8) : mem_get(c, rm.addr, 8);
                    uint32_t lo, hi;
                    if (c->step_err != EXEC_OK) {
                        goto done;
                    }
                    lo = (uint32_t)v;
                    hi = (uint32_t)(v >> 32);
                    if ((uint32_t)c->gpr[EXEC_AX] == lo && (uint32_t)c->gpr[EXEC_DX] == hi) {
                        uint64_t repl = (uint64_t)(uint32_t)c->gpr[EXEC_BX] |
                                        ((uint64_t)(uint32_t)c->gpr[EXEC_CX] << 32);
                        set_flag(cpu, EXEC_F_ZF, 1);
                        if (seg16) {
                            mem_put_seg(c, rm.seg, a0, 8, repl);
                        } else {
                            mem_put(c, rm.addr, 8, repl);
                        }
                        if (c->step_err != EXEC_OK) {
                            goto done;
                        }
                    } else {
                        set_flag(cpu, EXEC_F_ZF, 0);
                        reg_set(cpu, EXEC_AX, 4, lo);
                        reg_set(cpu, EXEC_DX, 4, hi);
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
                x &= width_mask(md.width);
                reg_set(cpu, rm.rm, md.width, x);
                set_flag(cpu, EXEC_F_CF, 1);
                set_flag(cpu, EXEC_F_OF, 0);
                set_flag(cpu, EXEC_F_SF, 0);
                set_flag(cpu, EXEC_F_ZF, 0);
                set_flag(cpu, EXEC_F_AF, 0);
                set_flag(cpu, EXEC_F_PF, 0);
            }
            break;
        }
        if (cc == 0x0B) { /* UD2 (SDM Vol.2 UD2); requires i386 (ADR-0291 D2) */
            uint64_t nip = 0;
            GATE_FEAT(CPU_FEAT_I386);
            r = raise_ud(c, snap_ip, &nip);
            if (r == EXEC_ERR_FAULT) {
                ip = nip;
            }
            goto done;
        }
        if (cc == 0xB9 || cc == 0xFF) { /* UD1 / UD0 (ADR-0323 D3); requires i80186 */
            uint64_t nip = 0;
            GATE_FEAT(CPU_FEAT_I80186);
            r = raise_ud(c, snap_ip, &nip);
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
            v = reg_get(cpu, rm.reg, w);
            if (seg16) {
                mem_put_seg(c, rm.seg, (uint16_t)rm.addr, w, v);
            } else {
                mem_put(c, rm.addr, w, v);
            }
            if (c->step_err != EXEC_OK) {
                goto done;
            }
            break;
        }
        if (cc == 0x31) { /* RDTSC (SDM Vol.2 RDTSC); requires i586 (ADR-0291 D2) */
            uint64_t tsc = cpu->cycle_count;
            GATE_FEAT(CPU_FEAT_I586);
            reg_set(cpu, EXEC_AX, 4, (uint32_t)tsc);
            reg_set(cpu, EXEC_DX, 4, (uint32_t)(tsc >> 32));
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
            reg_set(cpu, EXEC_AX, 4, (uint32_t)val);
            reg_set(cpu, EXEC_DX, 4, (uint32_t)(val >> 32));
            break;
        }
        if (cc == 0x34 || cc == 0x35) { /* SYSENTER/SYSEXIT (ADR-0291 D3); i686 */
            GATE_FEAT(CPU_FEAT_I686);
            if (c->on_trap && c->on_trap(c->on_trap_user, EXEC_TRAP_SYSCALL, 0) != 0) {
                break; /* host handled: IP already advanced by 2 */
            }
            r = EXEC_ERR_UNSUPPORTED;
            goto done;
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
            mb = fetch_peek8(c, ip);
            reg = ((mb >> 3) & 7) | (md.rex_r ? 8 : 0);
            if (reg != 0) {
                r = EXEC_ERR_UNSUPPORTED;
                goto done;
            }
            GATE_FEAT(CPU_FEAT_I686);
            FETCH8(mb);
            if (decode_modrm(c, &ip, mb, &md, &rm)) {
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
            mb = fetch_peek8(c, ip);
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
            if (decode_modrm(c, &ip, mb, &md, &rm)) {
                r = EXEC_ERR_TRUNCATED;
                goto done;
            }
            if (seg16) {
                uint64_t a = seg_lin(c, rm.seg, (uint16_t)rm.addr);
                if (!mem_range_ok(c, a, 1)) {
                    r = EXEC_ERR_MEM_RANGE;
                    goto done;
                }
            } else if (!c->wrap_64k && !mem_range_ok(c, rm.addr, 1)) {
                r = EXEC_ERR_MEM_RANGE;
                goto done;
            }
            break; /* bounds-checked no-op */
        }
        if (cc == 0x01) { /* 0F 01: XGETBV (D0), XSETBV (D1), RDTSCP (F9) (ADR-0291) */
            uint8_t mb = 0;
            int mod, reg, rm;
            NEED(1);
            FETCH8(mb);
            mod = (mb >> 6) & 3;
            reg = ((mb >> 3) & 7) | (md.rex_r ? 8 : 0);
            rm = (mb & 7) | (md.rex_b ? 8 : 0);
            if (mod == 3 && reg == 5 && rm == 0) { /* SERIALIZE (0F 01 E8) (ADR-0294) */
                GATE_FEAT(CPU_FEAT_SERIALIZE);
                break;
            }
            if (mod == 3 && reg == 7 && rm == 1) { /* RDTSCP (0F 01 F9) */
                uint64_t tsc = cpu->cycle_count;
                GATE_FEAT(CPU_FEAT_RDTSCP);
                reg_set(cpu, EXEC_AX, 4, (uint32_t)tsc);
                reg_set(cpu, EXEC_DX, 4, (uint32_t)(tsc >> 32));
                reg_set(cpu, EXEC_CX, 4, 0);
                break;
            }
            if (mod == 3 && reg == 2 && rm == 0) { /* XGETBV (0F 01 D0) */
                uint64_t xcr0;
                GATE_FEAT(CPU_FEAT_XSAVE);
                if ((uint32_t)cpu->gpr[EXEC_CX] != 0) {
                    r = EXEC_ERR_UNSUPPORTED;
                    goto done;
                }
                xcr0 = exec_xcr0_mask(cpu->profile);
                reg_set(cpu, EXEC_AX, 4, (uint32_t)xcr0);
                reg_set(cpu, EXEC_DX, 4, (uint32_t)(xcr0 >> 32));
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
                sup = exec_xcr0_mask(cpu->profile);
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
                src = rm_get(cpu, &rm, src_w, md.rex);
                if (cpu->step_err != EXEC_OK) {
                    goto done;
                }
                crc = (uint32_t)op_get(cpu, rm.reg, dst_w, md.rex);
                for (int i = 0; i < src_w; i++) {
                    crc = exec_crc32c_byte(crc, (uint8_t)((src >> (i * 8)) & 0xFFu));
                }
                op_set(cpu, rm.reg, dst_w, md.rex, (uint64_t)crc);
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
                src = rm_get(cpu, &rm, w, md.rex);
                if (cpu->step_err != EXEC_OK) {
                    goto done;
                }
                dst = op_get(cpu, rm.reg, w, md.rex);
                cin = is_adcx ? exec_flag_get(cpu, EXEC_F_CF) : exec_flag_get(cpu, EXEC_F_OF);
                res = exec_add_carry(dst, src, cin, w, &cout);
                op_set(cpu, rm.reg, w, md.rex, res);
                set_flag(cpu, is_adcx ? EXEC_F_CF : EXEC_F_OF, cout);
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
                uint64_t v = rm_get(cpu, &rm, md.width, md.rex);
                if (cpu->step_err != EXEC_OK) {
                    goto done;
                }
                op_set(cpu, rm.reg, md.width, md.rex, exec_bswap(v, md.width));
            } else {
                uint64_t v = op_get(cpu, rm.reg, md.width, md.rex);
                rm_put(cpu, &rm, md.width, md.rex, exec_bswap(v, md.width));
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
            mb = fetch_peek8(c, ip);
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
                    reg_set(cpu, rm_idx, w, c->fs_base);
                } else if (raw_reg == 1) {
                    reg_set(cpu, rm_idx, w, c->gs_base);
                } else if (raw_reg == 2) {
                    c->fs_base = reg_get(cpu, rm_idx, w);
                } else {
                    c->gs_base = reg_get(cpu, rm_idx, w);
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
                if (decode_modrm(c, &ip, mb, &md, &rm)) {
                    r = EXEC_ERR_TRUNCATED;
                    goto done;
                }
                if (seg16) {
                    uint64_t a = seg_lin(c, rm.seg, (uint16_t)rm.addr);
                    if (!mem_range_ok(c, a, 1)) {
                        r = EXEC_ERR_MEM_RANGE;
                        goto done;
                    }
                } else if (!c->wrap_64k && !mem_range_ok(c, rm.addr, 1)) {
                    r = EXEC_ERR_MEM_RANGE;
                    goto done;
                }
                break; /* bounds-checked no-op */
            }
            if (mod != 3 && (reg == 2 || reg == 3)) { /* LDMXCSR (/2), STMXCSR (/3) */
                GATE_FEAT(CPU_FEAT_SSE);
                FETCH8(mb);
                if (decode_modrm(c, &ip, mb, &md, &rm)) {
                    r = EXEC_ERR_TRUNCATED;
                    goto done;
                }
                if (seg16) {
                    uint16_t a0 = (uint16_t)rm.addr;
                    for (uint16_t k = 0; k < 4; k++) {
                        uint64_t a = seg_lin(c, rm.seg, (uint16_t)(a0 + k));
                        if (!mem_range_ok(c, a, 1)) {
                            r = EXEC_ERR_MEM_RANGE;
                            goto done;
                        }
                    }
                    if (reg == 3) {
                        mem_put_seg(c, rm.seg, a0, 4, 0x00001F80u);
                    } else {
                        (void)mem_get_seg(c, rm.seg, a0, 4);
                    }
                } else {
                    if (!c->wrap_64k && !mem_range_ok(c, rm.addr, 4)) {
                        r = EXEC_ERR_MEM_RANGE;
                        goto done;
                    }
                    if (reg == 3) {
                        mem_put(c, rm.addr, 4, 0x00001F80u);
                    } else {
                        (void)mem_get(c, rm.addr, 4);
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
            if (decode_modrm(c, &ip, mb, &md, &rm)) {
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
                    uint64_t a = seg_lin(c, rm.seg, (uint16_t)(a0 + k));
                    if (!mem_range_ok(c, a, 1)) {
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
                        mem_put_seg(c, rm.seg, (uint16_t)(a0 + k), 8, w);
                        if (c->step_err != EXEC_OK) {
                            goto done;
                        }
                    }
                } else {
                    for (uint16_t k = 0; k < 512; k += 8) {
                        (void)mem_get_seg(c, rm.seg, (uint16_t)(a0 + k), 8);
                        if (c->step_err != EXEC_OK) {
                            goto done;
                        }
                    }
                }
            } else {
                if (!c->wrap_64k && !mem_range_ok(c, rm.addr, 512)) {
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
                        mem_put(c, rm.addr + k, 8, w);
                        if (c->step_err != EXEC_OK) {
                            goto done;
                        }
                    }
                } else {
                    for (uint64_t k = 0; k < 512; k += 8) {
                        (void)mem_get(c, rm.addr + k, 8);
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
            d = fetch_le(c, &ip, dw, md.bits);
            if (jcc_taken(cpu, cc & 0x0F)) {
                ip = (uint64_t)((int64_t)ip + (int64_t)sign_extend(d, dw));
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
        d = fetch_le(c, &ip, 1, md.bits);
        if (jcc_taken(cpu, op & 0x0F)) {
            ip = (uint64_t)((int64_t)ip + (int64_t)sign_extend(d, 1));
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
        d = fetch_le(c, &ip, nb, md.bits);
        d = sign_extend(d, nb);
        step = (uint64_t)md.stack_w;
        sp = reg_get(c, EXEC_SP, sp_w) - step;
        stack_put(cpu, &md, sp, md.stack_w, ip);
        reg_set(cpu, EXEC_SP, sp_w, sp);
        ip = (uint64_t)((int64_t)ip + (int64_t)d);
        if (md.bits == 16) {
            ip = (uint16_t)ip;
        }
        break;
    }
    case 0x9A:
    case 0xEA: { /* far CALL/JMP ptr16:16 (ADR-0319 D2, segmented 16-bit only) */
        uint64_t new_ip, new_cs;
        if (!(c->segmented && md.bits == 16)) {
            r = EXEC_ERR_UNSUPPORTED;
            goto done;
        }
        NEED(4);
        new_ip = fetch_le(c, &ip, 2, 16);
        new_cs = fetch_le(c, &ip, 2, 16);
        if (op == 0x9A) {
            uint64_t cur_sp = reg_get(cpu, EXEC_SP, 2);
            uint16_t sp1 = (uint16_t)(cur_sp - 2);
            uint16_t sp2 = (uint16_t)(cur_sp - 4);
            stack_put(cpu, &md, sp1, 2, c->seg[0]);
            stack_put(cpu, &md, sp2, 2, (uint16_t)ip);
            reg_set(cpu, EXEC_SP, 2, sp2);
        }
        c->seg[0] = (uint16_t)new_cs;
        ip = (uint16_t)new_ip;
        break;
    }
    case 0xCA:
    case 0xCB: { /* RETF [imm16] (ADR-0319 D4, segmented 16-bit only) */
        uint64_t imm = 0, sp, new_ip, new_cs;
        if (!(c->segmented && md.bits == 16)) {
            r = EXEC_ERR_UNSUPPORTED;
            goto done;
        }
        if (op == 0xCA) {
            NEED(2);
            imm = fetch_le(c, &ip, 2, 16);
        }
        sp = reg_get(cpu, EXEC_SP, 2);
        new_ip = stack_get(cpu, &md, sp, 2);
        new_cs = stack_get(cpu, &md, (uint16_t)(sp + 2), 2);
        reg_set(cpu, EXEC_SP, 2, (uint16_t)(sp + 4 + imm));
        c->seg[0] = (uint16_t)new_cs;
        ip = (uint16_t)new_ip;
        break;
    }
    case 0xC2: { /* RET imm16 (ADR-0287 D4) */
        int sp_w = md.bits == 16 ? 2 : (md.bits == 32 ? 4 : 8);
        uint64_t imm, sp, target;
        NEED(2);
        imm = fetch_le(c, &ip, 2, md.bits);
        sp = reg_get(cpu, EXEC_SP, sp_w);
        target = stack_get(cpu, &md, sp, md.stack_w);
        reg_set(cpu, EXEC_SP, sp_w, sp + (uint64_t)md.stack_w + imm);
        ip = target;
        break;
    }
    case 0xC3: { /* RET */
        int sp_w = md.bits == 16 ? 2 : (md.bits == 32 ? 4 : 8);
        uint64_t sp = reg_get(c, EXEC_SP, sp_w);
        uint64_t target = stack_get(cpu, &md, sp, md.stack_w);
        reg_set(cpu, EXEC_SP, sp_w, sp + (uint64_t)md.stack_w);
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
        uint64_t sp = reg_get(c, EXEC_SP, sp_w) - step;
        stack_put(cpu, &md, sp, md.stack_w, reg_get(c, (op & 7) | (md.rex_b ? 8 : 0), src_w));
        reg_set(cpu, EXEC_SP, sp_w, sp);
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
        uint64_t sp = reg_get(c, EXEC_SP, sp_w);
        uint64_t val = stack_get(cpu, &md, sp, md.stack_w);
        /* Intel SDM Vol. 2B POP: advance SP before writing dst so POP SP/ESP/RSP
         * keeps the popped value rather than sp + step. */
        reg_set(cpu, EXEC_SP, sp_w, sp + step);
        reg_set(cpu, dst, dst_w, val);
        break;
    }
    case 0x60: { /* PUSHA (ADR-0288 D3): 16/32-bit modes only */
        static const int order[8] = {EXEC_AX, EXEC_CX, EXEC_DX, EXEC_BX,
                                     -1,      EXEC_BP, EXEC_SI, EXEC_DI};
        int sp_w = md.bits == 16 ? 2 : (md.bits == 32 ? 4 : 8);
        int w = md.width;
        uint64_t step = (uint64_t)md.stack_w;
        uint64_t sp = reg_get(cpu, EXEC_SP, sp_w);
        uint64_t orig_sp = sp;
        if (md.bits == 64) {
            r = EXEC_ERR_UNSUPPORTED;
            goto done;
        }
        GATE_FEAT(CPU_FEAT_I80186);
        for (int i = 0; i < 8; i++) {
            uint64_t v = order[i] < 0 ? orig_sp : reg_get(cpu, order[i], w);
            sp = (sp - step) & width_mask(sp_w);
            stack_put(cpu, &md, sp, md.stack_w, v);
        }
        reg_set(cpu, EXEC_SP, sp_w, sp);
        break;
    }
    case 0x61: { /* POPA (ADR-0288 D3): 16/32-bit modes only */
        static const int order[8] = {EXEC_DI, EXEC_SI, EXEC_BP, -1,
                                     EXEC_BX, EXEC_DX, EXEC_CX, EXEC_AX};
        int sp_w = md.bits == 16 ? 2 : (md.bits == 32 ? 4 : 8);
        int w = md.width;
        uint64_t step = (uint64_t)md.stack_w;
        uint64_t sp = reg_get(cpu, EXEC_SP, sp_w);
        if (md.bits == 64) {
            r = EXEC_ERR_UNSUPPORTED;
            goto done;
        }
        GATE_FEAT(CPU_FEAT_I80186);
        for (int i = 0; i < 8; i++) {
            uint64_t v = stack_get(cpu, &md, sp, md.stack_w);
            sp = (sp + step) & width_mask(sp_w);
            if (order[i] >= 0) {
                reg_set(cpu, order[i], w, v);
            }
        }
        reg_set(cpu, EXEC_SP, sp_w, sp);
        break;
    }
    case 0x6A: { /* PUSH imm8 (ADR-0288 D3): sign-extended to the stack slot */
        int sp_w = md.bits == 16 ? 2 : (md.bits == 32 ? 4 : 8);
        uint64_t step = (uint64_t)md.stack_w;
        uint64_t v, sp;
        GATE_FEAT(CPU_FEAT_I80186);
        NEED(1);
        v = fetch_le(c, &ip, 1, md.bits);
        v = sign_extend(v, 1) & width_mask(md.stack_w);
        sp = (reg_get(cpu, EXEC_SP, sp_w) - step) & width_mask(sp_w);
        stack_put(cpu, &md, sp, md.stack_w, v);
        reg_set(cpu, EXEC_SP, sp_w, sp);
        break;
    }
    case 0x68: { /* PUSH imm16/imm32 (ADR-0288 D3) */
        int sp_w = md.bits == 16 ? 2 : (md.bits == 32 ? 4 : 8);
        int nb = md.width == 2 ? 2 : 4;
        uint64_t step = (uint64_t)md.stack_w;
        uint64_t v, sp;
        GATE_FEAT(CPU_FEAT_I80186);
        NEED(nb);
        v = fetch_le(c, &ip, nb, md.bits);
        if (nb == 4) {
            v = sign_extend(v, 4);
        }
        v &= width_mask(md.stack_w);
        sp = (reg_get(cpu, EXEC_SP, sp_w) - step) & width_mask(sp_w);
        stack_put(cpu, &md, sp, md.stack_w, v);
        reg_set(cpu, EXEC_SP, sp_w, sp);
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
        imm = sign_extend(fetch_le(c, &ip, nb, md.bits), nb);
        a = rm_get(cpu, &rm, md.width, md.rex);
        imul_prod(a, imm, md.width, &lo, &hi);
        op_set(cpu, rm.reg, md.width, md.rex, lo);
        expect_hi = (lo & (1ULL << (md.width * 8 - 1))) ? width_mask(md.width) : 0;
        set_flag(cpu, EXEC_F_CF, hi != expect_hi);
        set_flag(cpu, EXEC_F_OF, hi != expect_hi);
        break;
    }
    case 0xC8: { /* ENTER imm16, imm8 (ADR-0288 D3): frame width = stack slot */
        int sp_w = md.bits == 16 ? 2 : (md.bits == 32 ? 4 : 8);
        int w = md.stack_w;
        uint64_t step = (uint64_t)md.stack_w;
        uint64_t alloc, level, sp, bp, frame_temp;
        GATE_FEAT(CPU_FEAT_I80186);
        NEED(3);
        alloc = fetch_le(c, &ip, 2, md.bits);
        level = fetch_le(c, &ip, 1, md.bits) & 31u;
        bp = reg_get(cpu, EXEC_BP, w);
        sp = (reg_get(cpu, EXEC_SP, sp_w) - step) & width_mask(sp_w);
        stack_put(cpu, &md, sp, md.stack_w, bp);
        frame_temp = sp;
        if (level > 0) {
            for (uint64_t i = 1; i < level; i++) {
                uint64_t v;
                bp = (bp - step) & width_mask(w);
                v = stack_get(cpu, &md, bp, md.stack_w);
                sp = (sp - step) & width_mask(sp_w);
                stack_put(cpu, &md, sp, md.stack_w, v);
            }
            sp = (sp - step) & width_mask(sp_w);
            stack_put(cpu, &md, sp, md.stack_w, frame_temp);
        }
        reg_set(cpu, EXEC_BP, w, frame_temp);
        sp = (sp - alloc) & width_mask(sp_w);
        reg_set(cpu, EXEC_SP, sp_w, sp);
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
            if (decode_modrm(c, &ip, mb, &md, &rm)) {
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
            off16 = mem_get_seg(c, rm.seg, (uint16_t)rm.addr, 2);
            seg16 = mem_get_seg(c, rm.seg, (uint16_t)(rm.addr + 2), 2);
            if (c->step_err != EXEC_OK) {
                r = c->step_err;
                goto done;
            }
            reg_set(c, rm.reg, 2, off16);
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
        mask = width_mask(md.width);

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
            src = rm_get(cpu, &rm, md.width, md.rex);
            if (cpu->step_err != EXEC_OK) {
                goto done;
            }
            cnt = (int)(imm8 & (wbits - 1));
            dst = (cnt == 0) ? (src & mask) : (((src >> cnt) | (src << (wbits - cnt))) & mask);
            reg_set(cpu, rm.reg, md.width, dst);
            break;
        }
        if (vop == 0xF2 && pp == 0) { /* ANDN r, vvvv, r/m (BMI1) */
            uint64_t s1;
            GATE_FEAT(CPU_FEAT_BMI1);
            DECODE_RM();
            src = rm_get(cpu, &rm, md.width, md.rex);
            if (cpu->step_err != EXEC_OK) {
                goto done;
            }
            s1 = reg_get(cpu, vvvv, md.width);
            dst = (~s1 & src) & mask;
            set_flag(cpu, EXEC_F_OF, 0);
            set_flag(cpu, EXEC_F_CF, 0);
            set_flag(cpu, EXEC_F_SF, (dst >> (md.width * 8 - 1)) & 1);
            set_flag(cpu, EXEC_F_ZF, dst == 0);
            /* AF and PF are undefined in SDM Vol.2; leave unchanged. */
            reg_set(cpu, rm.reg, md.width, dst);
            break;
        }
        if (vop == 0xF7) { /* BEXTR (pp=0, BMI1) / SHLX,SARX,SHRX (pp=1..3, BMI2) */
            int wbits = md.width * 8;
            if (pp == 0) { /* BEXTR r, r/m, vvvv */
                uint64_t ctrl;
                int start, len;
                GATE_FEAT(CPU_FEAT_BMI1);
                DECODE_RM();
                src = rm_get(cpu, &rm, md.width, md.rex);
                if (cpu->step_err != EXEC_OK) {
                    goto done;
                }
                ctrl = reg_get(cpu, vvvv, md.width);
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
                set_flag(cpu, EXEC_F_OF, 0);
                set_flag(cpu, EXEC_F_CF, 0);
                set_flag(cpu, EXEC_F_ZF, dst == 0);
                /* AF, SF and PF are undefined in SDM Vol.2; leave unchanged. */
            } else { /* SHLX (pp=1), SARX (pp=2), SHRX (pp=3) */
                int cnt;
                GATE_FEAT(CPU_FEAT_BMI2);
                DECODE_RM();
                src = rm_get(cpu, &rm, md.width, md.rex);
                if (cpu->step_err != EXEC_OK) {
                    goto done;
                }
                cnt = (int)(reg_get(cpu, vvvv, md.width) & (uint64_t)(wbits - 1));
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
            reg_set(cpu, rm.reg, md.width, dst);
            break;
        }
        if (vop == 0xF5 && pp != 1) { /* BZHI (pp=0), PEXT (pp=2), PDEP (pp=3) — BMI2 */
            int wbits = md.width * 8;
            GATE_FEAT(CPU_FEAT_BMI2);
            DECODE_RM();
            src = rm_get(cpu, &rm, md.width, md.rex);
            if (cpu->step_err != EXEC_OK) {
                goto done;
            }
            if (pp == 0) { /* BZHI r, r/m, vvvv */
                int index = (int)(reg_get(cpu, vvvv, md.width) & 0xFF);
                if (index >= wbits) {
                    dst = src & mask;
                    set_flag(cpu, EXEC_F_CF, 1);
                } else {
                    dst = (index == 0) ? 0ULL : (src & ((1ULL << index) - 1ULL));
                    set_flag(cpu, EXEC_F_CF, 0);
                }
                set_flag(cpu, EXEC_F_OF, 0);
                set_flag(cpu, EXEC_F_SF, (dst >> (wbits - 1)) & 1);
                set_flag(cpu, EXEC_F_ZF, dst == 0);
                /* AF and PF are undefined in SDM Vol.2; leave unchanged. */
            } else if (pp == 2) { /* PEXT r, vvvv, r/m */
                uint64_t s1 = reg_get(cpu, vvvv, md.width);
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
                uint64_t s1 = reg_get(cpu, vvvv, md.width);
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
            reg_set(cpu, rm.reg, md.width, dst);
            break;
        }
        if (vop == 0xF6 && pp == 3) { /* MULX hi=reg, lo=vvvv, r/m (implicit RDX/EDX) — BMI2 */
            uint64_t hi, lo, s1;
            GATE_FEAT(CPU_FEAT_BMI2);
            DECODE_RM();
            src = rm_get(cpu, &rm, md.width, md.rex);
            if (cpu->step_err != EXEC_OK) {
                goto done;
            }
            s1 = reg_get(cpu, EXEC_DX, md.width);
            if (md.width == 8) {
                mul_u64(s1, src, &hi, &lo);
            } else {
                uint64_t prod = (s1 & 0xFFFFFFFFULL) * (src & 0xFFFFFFFFULL);
                lo = prod & 0xFFFFFFFFULL;
                hi = (prod >> 32) & 0xFFFFFFFFULL;
            }
            /* Per SDM Vol.2, if both dests name the same register, high half wins. */
            reg_set(cpu, vvvv, md.width, lo);
            reg_set(cpu, rm.reg, md.width, hi);
            break;
        }
        if (vop == 0xF3 && pp == 0) { /* BLSR (/1), BLSMSK (/2), BLSI (/3) — ModRM-first */
            uint8_t mb;
            int reg3;
            NEED(1);
            mb = fetch_peek8(c, ip);
            reg3 = (mb >> 3) & 7;
            if (md.rex_r || reg3 < 1 || reg3 > 3) {
                r = EXEC_ERR_UNSUPPORTED;
                goto done;
            }
            GATE_FEAT(CPU_FEAT_BMI1);
            FETCH8(mb);
            if (decode_modrm(c, &ip, mb, &md, &rm)) {
                r = EXEC_ERR_TRUNCATED;
                goto done;
            }
            src = rm_get(cpu, &rm, md.width, md.rex);
            if (cpu->step_err != EXEC_OK) {
                goto done;
            }
            if (reg3 == 1) { /* BLSR */
                dst = ((src - 1ULL) & src) & mask;
                set_flag(cpu, EXEC_F_CF, src == 0);
                set_flag(cpu, EXEC_F_ZF, dst == 0);
            } else if (reg3 == 2) { /* BLSMSK */
                dst = ((src - 1ULL) ^ src) & mask;
                set_flag(cpu, EXEC_F_CF, src == 0);
                set_flag(cpu, EXEC_F_ZF, 0);
            } else { /* BLSI */
                dst = ((0ULL - src) & src) & mask;
                set_flag(cpu, EXEC_F_CF, src != 0);
                set_flag(cpu, EXEC_F_ZF, dst == 0);
            }
            set_flag(cpu, EXEC_F_OF, 0);
            set_flag(cpu, EXEC_F_SF, (dst >> (md.width * 8 - 1)) & 1);
            /* AF and PF are undefined in SDM Vol.2; leave unchanged. */
            reg_set(cpu, vvvv, md.width, dst);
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
        sp = reg_get(cpu, EXEC_BP, w);
        bp = stack_get(cpu, &md, sp, md.stack_w);
        reg_set(cpu, EXEC_BP, w, bp);
        reg_set(cpu, EXEC_SP, sp_w, (sp + step) & width_mask(sp_w));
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
        /* Delivered #UD frame (ADR-0286 D4): the one non-OK result that commits
         * state. Frame writes go to the write callbacks; no instruction
         * completed, so insn_count/cycle_count stay unchanged. */
        cpu->ip = (uint16_t)ip;
        commit_step_writes(cpu);
        cpu->step_err = EXEC_OK;
        cpu->step_data_bytes = 0;
        cpu->step_port_accesses = 0;
        return r;
    }
    if (r != EXEC_OK) {
        for (size_t k = cpu->n_step_writes; k > 0; k--) {
            cpu->mem[cpu->step_writes[k - 1].addr] = cpu->step_writes[k - 1].old_byte;
        }
        cpu->n_step_writes = 0;
        memcpy(cpu->gpr, snap_gpr, sizeof snap_gpr);
        memcpy(cpu->seg, snap_seg, sizeof snap_seg);
        cpu->fs_base = snap_fs_base;
        cpu->gs_base = snap_gs_base;
        cpu->flags = snap_flags;
        cpu->ip = snap_ip;
        cpu->halted = snap_halted;
        cpu->step_err = EXEC_OK;
        cpu->step_data_bytes = 0;
        cpu->step_port_accesses = 0;
        return r;
    }
    if (md.bits == 16) {
        cpu->ip = (uint16_t)ip;
    } else if (md.bits == 32) {
        cpu->ip = ip & 0xFFFFFFFFULL;
    } else {
        cpu->ip = ip;
    }
    commit_step_writes(cpu);
    /* Counters advance only on EXEC_OK (ADR-0285 D4 rule 6):
     * 1 base + data-memory bytes + port accesses. */
    cpu->insn_count += 1;
    cpu->cycle_count += 1 + cpu->step_data_bytes + cpu->step_port_accesses;
    cpu->step_data_bytes = 0;
    cpu->step_port_accesses = 0;
    return r;
}

ExecResult exec_step(ExecCpu *cpu) {
    if (!cpu || !cpu->mem) {
        return EXEC_ERR_UNSUPPORTED;
    }
    if (cpu->in_step) {
        return EXEC_ERR_UNSUPPORTED; /* reject re-entrant step from write callback */
    }
    cpu->in_step = true;
    ExecResult r = exec_step_core(cpu);
    cpu->in_step = false;
    return r;
}

int exec_inject_irq(ExecCpu *cpu, int vector) {
    uint64_t snap_ip, snap_sp, new_ip = 0;
    uint16_t snap_flags, snap_seg[4];
    bool snap_halted;

    if (!cpu || !cpu->mem || !cpu->segmented || cpu->bits != 16) {
        return -1;
    }
    if (vector < 0 || vector > 255) {
        return -1;
    }
    if (cpu->in_step) {
        return -1;
    }
    if ((cpu->flags & (uint16_t)(1u << EXEC_F_IF)) == 0) {
        return EXEC_ERR_IRQ_MASKED;
    }
    cpu->in_step = true;
    snap_ip = cpu->ip;
    snap_flags = cpu->flags;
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
    commit_step_writes(cpu);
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
        return high_byte ? (cpu->gpr[index] >> 8) & 0xFFu : cpu->gpr[index] & 0xFFFFu;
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
            cpu->gpr[index] = value & 0xFFFFu;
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
