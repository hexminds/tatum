/*
 * Copyright (c) 2026 Hexminds Technology Co., Ltd.
 * SPDX-License-Identifier: Apache-2.0
 */

/* Internal execution engine module: exec_alu.c (ADR-0324 M1 / TC-554). */

#include "exec_internal.h"

/* ================================================================
 * Flags (SDM Vol.1 §3.4.3)
 * ================================================================ */

void exec_i_set_flag(ExecCpu *c, int bit, int on) {
    if (on) {
        c->flags = (uint16_t)(c->flags | (1u << bit));
    } else {
        c->flags = (uint16_t)(c->flags & ~(uint16_t)(1u << bit));
    }
}

int exec_i_parity8(uint8_t v) {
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
void exec_i_add_flags_carry(ExecCpu *c, uint64_t a, uint64_t b, int w, int carry) {
    uint64_t m = exec_i_width_mask(w), sign = 1ULL << (w * 8 - 1);
    uint64_t ab = a + b;
    int c1 = ab < a;
    uint64_t sum = ab + (uint64_t)carry;
    int c2 = sum < ab;
    uint64_t rv = sum & m;
    exec_i_set_flag(c, EXEC_F_CF, w == 8 ? (c1 || c2) : ((sum & ~m) != 0));
    exec_i_set_flag(c, EXEC_F_OF, ((~(a ^ b) & (a ^ rv)) & sign) != 0);
    exec_i_set_flag(c, EXEC_F_SF, (rv & sign) != 0);
    exec_i_set_flag(c, EXEC_F_ZF, rv == 0);
    exec_i_set_flag(c, EXEC_F_PF, exec_i_parity8((uint8_t)rv));
    exec_i_set_flag(c, EXEC_F_AF, ((a ^ b ^ rv) & 0x10ULL) != 0);
}

void exec_i_add_flags(ExecCpu *c, uint64_t a, uint64_t b, uint64_t sum, int w) {
    (void)sum;
    exec_i_add_flags_carry(c, a, b, w, 0);
}

void exec_i_sub_flags_carry(ExecCpu *c, uint64_t a, uint64_t b, int w, int borrow) {
    uint64_t m = exec_i_width_mask(w), sign = 1ULL << (w * 8 - 1);
    uint64_t ab = a - b;
    int b1 = a < b;
    uint64_t d = ab - (uint64_t)borrow;
    int b2 = ab < (uint64_t)borrow;
    uint64_t rv = d & m;
    exec_i_set_flag(c, EXEC_F_CF, b1 || b2);
    exec_i_set_flag(c, EXEC_F_OF, (((a ^ b) & (a ^ rv)) & sign) != 0);
    exec_i_set_flag(c, EXEC_F_SF, (rv & sign) != 0);
    exec_i_set_flag(c, EXEC_F_ZF, rv == 0);
    exec_i_set_flag(c, EXEC_F_PF, exec_i_parity8((uint8_t)rv));
    exec_i_set_flag(c, EXEC_F_AF, ((a ^ b ^ rv) & 0x10ULL) != 0);
}

void exec_i_sub_flags(ExecCpu *c, uint64_t a, uint64_t b, uint64_t d, int w) {
    (void)d;
    exec_i_sub_flags_carry(c, a, b, w, 0);
}

/* Portable 64x64 -> 128-bit unsigned multiply (C11, no __int128). */
void exec_i_mul_u64(uint64_t a, uint64_t b, uint64_t *hi, uint64_t *lo) {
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
void exec_i_mul_s64(uint64_t a, uint64_t b, uint64_t *hi, uint64_t *lo) {
    int neg = (int)((a >> 63) ^ (b >> 63));
    uint64_t ua = (a >> 63) ? (uint64_t)0 - a : a;
    uint64_t ub = (b >> 63) ? (uint64_t)0 - b : b;
    exec_i_mul_u64(ua, ub, hi, lo);
    if (neg) {
        uint64_t nlo = (uint64_t)0 - *lo;
        uint64_t nhi = ~*hi + (nlo == 0 ? 1u : 0u);
        *lo = nlo;
        *hi = nhi;
    }
}

/* Two-/three-operand IMUL signed product at width w (ADR-0288 D3): lo holds the
 * low half, hi the upper half used for the CF/OF truncation test. */
void exec_i_imul_prod(uint64_t a, uint64_t b, int w, uint64_t *lo, uint64_t *hi) {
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
        exec_i_mul_s64(a, b, hi, lo);
    }
}

/* Portable unsigned 128/64 division; false on divisor 0 or quotient overflow. */
bool exec_i_div_u128_u64(uint64_t hi, uint64_t lo, uint64_t d, uint64_t *q, uint64_t *r) {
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
bool exec_i_div_s128_s64(uint64_t hi, uint64_t lo, uint64_t d, uint64_t *q, uint64_t *r) {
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
    if (!exec_i_div_u128_u64(uhi, ulo, ud, &uq, &ur)) {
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
void exec_i_logic_flags(ExecCpu *c, uint64_t result, int w) {
    uint64_t m = exec_i_width_mask(w), sign = 1ULL << (w * 8 - 1), rv = result & m;
    exec_i_set_flag(c, EXEC_F_CF, 0);
    exec_i_set_flag(c, EXEC_F_OF, 0);
    exec_i_set_flag(c, EXEC_F_SF, (rv & sign) != 0);
    exec_i_set_flag(c, EXEC_F_ZF, rv == 0);
    exec_i_set_flag(c, EXEC_F_PF, exec_i_parity8((uint8_t)rv));
}

/* SHL (/4), SHR (/5), SAR (/7) core (ADR-0286 D2 rule 4). `count` is already
 * masked to 5 bits (6 for 64-bit operands) and is non-zero. CF is the last
 * bit shifted out; SF/ZF/PF follow the result; AF is unchanged; OF is updated
 * only for count == 1. Counts at or above the operand size follow the same
 * per-bit simulation (deterministic extension of SDM "undefined" cases). */
uint64_t exec_i_shift_flags(ExecCpu *c, int kind, uint64_t v, int count, int w) {
    uint64_t m = exec_i_width_mask(w), rv = v & m, orig = rv, cf = 0;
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
    exec_i_set_flag(c, EXEC_F_CF, (int)cf);
    exec_i_set_flag(c, EXEC_F_SF, (rv & sign) != 0);
    exec_i_set_flag(c, EXEC_F_ZF, rv == 0);
    exec_i_set_flag(c, EXEC_F_PF, exec_i_parity8((uint8_t)rv));
    if (count == 1) {
        int of;
        if (kind == 0) {
            of = ((rv & sign) != 0) ^ (cf != 0);
        } else if (kind == 1) {
            of = (orig & sign) != 0;
        } else {
            of = 0;
        }
        exec_i_set_flag(c, EXEC_F_OF, of);
    }
    return rv;
}

/* ROL (/0), ROR (/1), RCL (/2), RCR (/3) core (ADR-0287 D2). `count` is
 * already masked/reduced and non-zero. CF is the last bit rotated out;
 * SF/ZF/AF/PF are unchanged; OF is updated only for count == 1. */
uint64_t exec_i_rotate_flags(ExecCpu *c, int kind, uint64_t v, int count, int w) {
    uint64_t m = exec_i_width_mask(w), sign = 1ULL << (w * 8 - 1), rv = v & m;
    uint64_t cf = 0;
    if (kind == 0) { /* ROL */
        for (int i = 0; i < count; i++) {
            cf = (rv & sign) != 0;
            rv = ((rv << 1) | cf) & m;
        }
        exec_i_set_flag(c, EXEC_F_CF, (int)cf);
        if (count == 1) {
            exec_i_set_flag(c, EXEC_F_OF, (((rv & sign) != 0) ^ (cf != 0)));
        }
    } else if (kind == 1) { /* ROR */
        for (int i = 0; i < count; i++) {
            cf = rv & 1u;
            rv = (rv >> 1) | (cf ? sign : 0);
        }
        exec_i_set_flag(c, EXEC_F_CF, (int)cf);
        if (count == 1) {
            int msb = (rv & sign) != 0;
            int msb1 = (rv & (sign >> 1)) != 0;
            exec_i_set_flag(c, EXEC_F_OF, msb ^ msb1);
        }
    } else if (kind == 2) { /* RCL */
        uint64_t carry = (c->flags >> EXEC_F_CF) & 1u;
        for (int i = 0; i < count; i++) {
            uint64_t newcf = (rv & sign) != 0;
            rv = ((rv << 1) | carry) & m;
            carry = newcf;
        }
        cf = carry;
        exec_i_set_flag(c, EXEC_F_CF, (int)cf);
        if (count == 1) {
            exec_i_set_flag(c, EXEC_F_OF, (((rv & sign) != 0) ^ (cf != 0)));
        }
    } else { /* RCR */
        uint64_t carry = (c->flags >> EXEC_F_CF) & 1u;
        for (int i = 0; i < count; i++) {
            uint64_t newcf = rv & 1u;
            rv = (rv >> 1) | (carry ? sign : 0);
            carry = newcf;
        }
        cf = carry;
        exec_i_set_flag(c, EXEC_F_CF, (int)cf);
        if (count == 1) {
            int msb = (rv & sign) != 0;
            int msb1 = (rv & (sign >> 1)) != 0;
            exec_i_set_flag(c, EXEC_F_OF, msb ^ msb1);
        }
    }
    return rv;
}

/* SHLD/SHRD core (ADR-0289 D3 rule 4): 2*width-bit concatenation shift.
 * kind 0 = SHLD, 1 = SHRD; count is already masked and non-zero. CF is the
 * last bit shifted out; SF/ZF/PF follow the result; AF is unchanged; OF is
 * updated only for count == 1. Counts above the operand size (16-bit only)
 * use the deterministic 2*width continuation with CF = 0. */
uint64_t exec_i_shld_shrd_flags(ExecCpu *c, int kind, uint64_t dest, uint64_t src, int count,
                                int w) {
    int width = w * 8;
    uint64_t m = exec_i_width_mask(w), sign = 1ULL << (width - 1);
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
    exec_i_set_flag(c, EXEC_F_CF, (int)cf);
    exec_i_set_flag(c, EXEC_F_SF, (rv & sign) != 0);
    exec_i_set_flag(c, EXEC_F_ZF, rv == 0);
    exec_i_set_flag(c, EXEC_F_PF, exec_i_parity8((uint8_t)rv));
    if (count == 1) {
        int of;
        if (kind == 0) {
            of = ((rv & sign) != 0) ^ (cf != 0);
        } else {
            of = ((dest & sign) != 0) ^ ((rv & sign) != 0);
        }
        exec_i_set_flag(c, EXEC_F_OF, of);
    }
    return rv;
}

/* SDM Vol.2 `Jcc` condition table (cc = op & 0xF). */
int exec_i_jcc_taken(const ExecCpu *c, int cc) {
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

uint64_t exec_i_bswap(uint64_t v, int width) {
    uint64_t out = 0;
    for (int i = 0; i < width; i++) {
        out = (out << 8) | ((v >> (i * 8)) & 0xFFu);
    }
    return out;
}

uint32_t exec_i_crc32c_byte(uint32_t crc, uint8_t b) {
    crc ^= b;
    for (int i = 0; i < 8; i++) {
        crc = (crc >> 1) ^ ((crc & 1u) ? 0x82F63B78u : 0u);
    }
    return crc;
}

uint64_t exec_i_add_carry(uint64_t a, uint64_t b, int cin, int width, int *cout) {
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
