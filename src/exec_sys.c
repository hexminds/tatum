/*
 * Copyright (c) 2026 Hexminds Technology Co., Ltd.
 * SPDX-License-Identifier: Apache-2.0
 */

/* Internal execution engine module: exec_sys.c (ADR-0324 M1 / TC-554). */

#include "exec_internal.h"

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

void exec_i_cpuid_eval(const CpuDef *p, uint32_t leaf, uint32_t subleaf, uint32_t *eax,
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
