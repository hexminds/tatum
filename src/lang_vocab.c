/*
 * Copyright (c) 2026 Hexminds Technology Co., Ltd.
 * SPDX-License-Identifier: Apache-2.0
 */

#include "lang_vocab.h"

#include "compat.h"
#include "lang_insn_tables.h"

#include <string.h>

/* lang_vocab.c: register and mnemonic vocabulary shared by the assembler,
 * the compile-time executor and the display classifier (TC-419). The logic
 * was moved unchanged from lang_asm_names.c and lang_asm_parse.c. */

/* Compare-alias predicate token (file-local). */
typedef struct {
    const char *tok;
    int imm;
    unsigned flags;
} CmpPredToken;

/* APX SCC condition suffix (ADR-0196): `p/np/pe/po` are not SCC members;
 * t/f are 0xA/0xB; the bare ccmp/ctest name equals f. */
typedef struct {
    const char *suf;
    int scc;
} SccSuffix;

/* ================================================================
 * Register lookup (tools/regs.dat -> REGS[])
 * ================================================================ */

/* ASCII case-insensitive string comparison (ADR-0029 D2, TC-436). Binary
 * search needs a strict weak order independent of the process locale; all
 * register, string-instruction, and rename-alias keys are lowercase ASCII. */
static int ascii_strcasecmp(const char *a, const char *b) {
    for (;;) {
        unsigned char ca = (unsigned char)*a++;
        unsigned char cb = (unsigned char)*b++;
        ca = (unsigned char)(ca >= 'A' && ca <= 'Z' ? ca - 'A' + 'a' : ca);
        cb = (unsigned char)(cb >= 'A' && cb <= 'Z' ? cb - 'A' + 'a' : cb);
        if (ca != cb) {
            return ca < cb ? -1 : 1;
        }
        if (!ca) {
            return 0;
        }
    }
}

/* Binary search on REG_NAME_ORDER (ADR-0029 D1): REGS[] keeps declaration
 * order for readers to compare with regs.dat; name lookup does not scan it. */
const RegDef *reg_lookup(const char *name) {
    size_t lo = 0;
    size_t hi = sizeof REG_NAME_ORDER / sizeof REG_NAME_ORDER[0];
    while (lo < hi) {
        size_t mid = lo + (hi - lo) / 2;
        const RegDef *r = &REGS[REG_NAME_ORDER[mid]];
        int c = ascii_strcasecmp(r->name, name);
        if (c == 0) {
            return r;
        }
        if (c < 0) {
            lo = mid + 1;
        } else {
            hi = mid;
        }
    }
    return NULL;
}

/* ================================================================
 * Mnemonic name tables and source-level aliases
 * ================================================================ */

/* Sorted strictly by ASCII lowercase mnemonic for binary search (TC-436). */
static const StrInsnDef STR_INSNS[] = {
    {"cmpsb", 1, 0xA6, true},  {"cmpsd", 4, 0xA7, true},  {"cmpsq", 8, 0xA7, true},
    {"cmpsw", 2, 0xA7, true},  {"lodsb", 1, 0xAC, false}, {"lodsd", 4, 0xAD, false},
    {"lodsq", 8, 0xAD, false}, {"lodsw", 2, 0xAD, false}, {"movsb", 1, 0xA4, false},
    {"movsd", 4, 0xA5, false}, {"movsq", 8, 0xA5, false}, {"movsw", 2, 0xA5, false},
    {"scasb", 1, 0xAE, true},  {"scasd", 4, 0xAF, true},  {"scasq", 8, 0xAF, true},
    {"scasw", 2, 0xAF, true},  {"stosb", 1, 0xAA, false}, {"stosd", 4, 0xAB, false},
    {"stosq", 8, 0xAB, false}, {"stosw", 2, 0xAB, false},
};

const StrInsnDef *string_lookup(const char *mn) {
    if (mn == NULL || mn[0] == '\0') {
        return NULL;
    }
    size_t lo = 0;
    size_t hi = sizeof STR_INSNS / sizeof STR_INSNS[0];
    while (lo < hi) {
        size_t mid = lo + (hi - lo) / 2;
        int c = ascii_strcasecmp(STR_INSNS[mid].mn, mn);
        if (c == 0) {
            return &STR_INSNS[mid];
        }
        if (c < 0) {
            lo = mid + 1;
        } else {
            hi = mid;
        }
    }
    return NULL;
}

/* TC-166 / ADR-0118: SSE/VEX predicate compare aliases. The name shape is
 * `[v]cmp<token><type>`, where imm8 is the SDM predicate number
 * (EQ_OQ=0 ... TRUE_US=31). Short names are aliases of the canonical names
 * (eq=EQ_OQ, lt=LT_OS, ...). Legacy SSE immediates are only 0-7, so only the
 * 8 short names apply there; VEX forms accept all names except `EQ_OQ` in
 * NASM 3.02 (NASM itself rejects the VEX spelling of `vcmpeq_oq*`). Encoding
 * and CPU gating reuse the base instruction; insns.dat gains no implicit
 * immediate spec. */
#define CMP_TOK_LEGACY 0x1u

#define CMP_TOK_VEX 0x2u

/* k-destination (EVEX) only: NASM 3.02 rejects the VEX form of `eq_oq` and
 * accepts only mask destinations such as `vcmpeq_oqps k1, xmm0, xmm1`
 * (ADR-0191 D1). */
#define CMP_TOK_KONLY 0x4u

static const CmpPredToken CMP_PRED_TOKENS[] = {
    /* The 8 short names legacy SSE accepts (imm 0-7). */
    {"eq", 0, CMP_TOK_LEGACY | CMP_TOK_VEX},
    {"lt", 1, CMP_TOK_LEGACY | CMP_TOK_VEX},
    {"le", 2, CMP_TOK_LEGACY | CMP_TOK_VEX},
    {"unord", 3, CMP_TOK_LEGACY | CMP_TOK_VEX},
    {"neq", 4, CMP_TOK_LEGACY | CMP_TOK_VEX},
    {"nlt", 5, CMP_TOK_LEGACY | CMP_TOK_VEX},
    {"nle", 6, CMP_TOK_LEGACY | CMP_TOK_VEX},
    {"ord", 7, CMP_TOK_LEGACY | CMP_TOK_VEX},
    /* The other short names apply to VEX forms only. */
    {"false", 11, CMP_TOK_VEX},
    {"true", 15, CMP_TOK_VEX},
    {"ge", 13, CMP_TOK_VEX},
    {"gt", 14, CMP_TOK_VEX},
    {"nge", 9, CMP_TOK_VEX},
    {"ngt", 10, CMP_TOK_VEX},
    /* The 32 canonical names. NASM 3.02 itself rejects the VEX form of
     * `eq_oq` and accepts only k-destination (EVEX) spellings, so it is
     * marked CMP_TOK_KONLY (ADR-0191). */
    {"eq_oq", 0, CMP_TOK_VEX | CMP_TOK_KONLY},
    {"lt_os", 1, CMP_TOK_VEX},
    {"le_os", 2, CMP_TOK_VEX},
    {"unord_q", 3, CMP_TOK_VEX},
    {"neq_uq", 4, CMP_TOK_VEX},
    {"nlt_us", 5, CMP_TOK_VEX},
    {"nle_us", 6, CMP_TOK_VEX},
    {"ord_q", 7, CMP_TOK_VEX},
    {"eq_uq", 8, CMP_TOK_VEX},
    {"nge_us", 9, CMP_TOK_VEX},
    {"ngt_us", 10, CMP_TOK_VEX},
    {"false_oq", 11, CMP_TOK_VEX},
    {"neq_oq", 12, CMP_TOK_VEX},
    {"ge_os", 13, CMP_TOK_VEX},
    {"gt_os", 14, CMP_TOK_VEX},
    {"true_uq", 15, CMP_TOK_VEX},
    {"eq_os", 16, CMP_TOK_VEX},
    {"lt_oq", 17, CMP_TOK_VEX},
    {"le_oq", 18, CMP_TOK_VEX},
    {"unord_s", 19, CMP_TOK_VEX},
    {"neq_us", 20, CMP_TOK_VEX},
    {"nlt_uq", 21, CMP_TOK_VEX},
    {"nle_uq", 22, CMP_TOK_VEX},
    {"ord_s", 23, CMP_TOK_VEX},
    {"eq_us", 24, CMP_TOK_VEX},
    {"nge_uq", 25, CMP_TOK_VEX},
    {"ngt_uq", 26, CMP_TOK_VEX},
    {"false_os", 27, CMP_TOK_VEX},
    {"neq_os", 28, CMP_TOK_VEX},
    {"ge_oq", 29, CMP_TOK_VEX},
    {"gt_oq", 30, CMP_TOK_VEX},
    {"true_us", 31, CMP_TOK_VEX},
};

static const char *const CMP_BASE_NAMES[4] = {"cmpps", "cmppd", "cmpss", "cmpsd"};

static const char *const VCMP_BASE_NAMES[4] = {"vcmpps", "vcmppd", "vcmpss", "vcmpsd"};

static const char *const CMP_TYPE_NAMES[4] = {"ps", "pd", "ss", "sd"};

static const char *const CMP_IMM_TEXT[32] = {
    "0",  "1",  "2",  "3",  "4",  "5",  "6",  "7",  "8",  "9",  "10", "11", "12", "13", "14", "15",
    "16", "17", "18", "19", "20", "21", "22", "23", "24", "25", "26", "27", "28", "29", "30", "31"};

static char ascii_lower(char c) { return (c >= 'A' && c <= 'Z') ? (char)(c - 'A' + 'a') : c; }

static bool ci_prefix(const char *s, const char *prefix) {
    while (*prefix) {
        if (ascii_lower(*s) != ascii_lower(*prefix)) {
            return false;
        }
        s++;
        prefix++;
    }
    return true;
}

static bool ci_equal_n(const char *a, const char *b, size_t n) {
    for (size_t i = 0; i < n; i++) {
        if (ascii_lower(a[i]) != ascii_lower(b[i])) {
            return false;
        }
    }
    return true;
}

/* Parse `[v]cmp<token><type>`; on success fill out and return true. */
bool cmp_alias_parse(const char *mn, InsnAlias *out) {
    if (mn == NULL || mn[0] == '\0') {
        return false;
    }
    bool vex = false;
    const char *p = mn;
    if (ci_prefix(p, "vcmp")) {
        vex = true;
        p += 4;
    } else if (ci_prefix(p, "cmp")) {
        p += 3;
    } else {
        return false;
    }

    size_t len = strlen(p);
    if (len < 3) { /* at least one token char plus the 2-char type; empty token is base */
        return false;
    }
    const char *tok = p;
    size_t tok_len = len - 2;
    const char *typ = p + tok_len;

    int type_idx = -1;
    for (int i = 0; i < 4; i++) {
        if (ci_prefix(typ, CMP_TYPE_NAMES[i]) && typ[2] == '\0') {
            type_idx = i;
            break;
        }
    }
    if (type_idx < 0) {
        return false;
    }

    unsigned want = vex ? CMP_TOK_VEX : CMP_TOK_LEGACY;
    for (size_t i = 0; i < sizeof CMP_PRED_TOKENS / sizeof CMP_PRED_TOKENS[0]; i++) {
        const CmpPredToken *t = &CMP_PRED_TOKENS[i];
        if (!(t->flags & want)) {
            continue;
        }
        if (strlen(t->tok) == tok_len && ci_equal_n(t->tok, tok, tok_len)) {
            out->base = vex ? VCMP_BASE_NAMES[type_idx] : CMP_BASE_NAMES[type_idx];
            out->imm = CMP_IMM_TEXT[t->imm];
            out->vex = vex;
            out->k_only = (t->flags & CMP_TOK_KONLY) != 0;
            return true;
        }
    }
    return false;
}

/* TC-275 / ADR-0200: AVX-512 integer compare predicate aliases. The name
 * shape is `vpcmp<token><type>`, with type b/w/d/q or ub/uw/ud/uq; the base
 * name `vpcmp<type>` is a real encoding row that takes imm8. imm8 is the SDM
 * integer predicate number; `ngt` is 2 (same as le), not 5, as measured
 * against NASM 3.02. Call sites MUST come after the data-table lookup fails:
 * `vpcmpeqb`/`vpcmpgt*` are both base instructions and matches here, so
 * parsing first would shadow them. */
static const CmpPredToken INT_CMP_TOKENS[] = {
    {"eq", 0, 0},  {"lt", 1, 0},  {"le", 2, 0}, {"neq", 4, 0}, {"nlt", 5, 0},
    {"nle", 6, 0}, {"ngt", 2, 0}, {"ge", 5, 0}, {"gt", 6, 0},
};

/* One-to-one with INT_CMP_TYPES; 2-char suffixes come first so the unsigned
 * forms match before the signed ones. */
static const char *const INT_CMP_TYPES[8] = {"ub", "uw", "ud", "uq", "b", "w", "d", "q"};
static const char *const INT_CMP_BASES[8] = {"vpcmpub", "vpcmpuw", "vpcmpud", "vpcmpuq",
                                             "vpcmpb",  "vpcmpw",  "vpcmpd",  "vpcmpq"};

bool int_cmp_alias_parse(const char *mn, InsnAlias *out) {
    if (mn == NULL || mn[0] == '\0' || !ci_prefix(mn, "vpcmp")) {
        return false;
    }
    const char *p = mn + 5;
    size_t len = strlen(p);
    for (size_t ti = 0; ti < 8; ti++) {
        size_t tl = strlen(INT_CMP_TYPES[ti]);
        if (len <= tl || !ci_equal_n(p + len - tl, INT_CMP_TYPES[ti], tl)) {
            continue;
        }
        size_t tok_len = len - tl;
        for (size_t k = 0; k < sizeof INT_CMP_TOKENS / sizeof INT_CMP_TOKENS[0]; k++) {
            const CmpPredToken *t = &INT_CMP_TOKENS[k];
            if (strlen(t->tok) == tok_len && ci_equal_n(t->tok, p, tok_len)) {
                out->base = INT_CMP_BASES[ti];
                out->imm = CMP_IMM_TEXT[t->imm];
                out->vex = false;
                out->k_only = false;
                return true;
            }
        }
    }
    return false;
}

static const PclmulAlias PCLMUL_ALIASES[] = {
    {"pclmullqlqdq", "pclmulqdq", "0", false},   {"pclmulhqlqdq", "pclmulqdq", "1", false},
    {"pclmullqhqdq", "pclmulqdq", "16", false},  {"pclmulhqhqdq", "pclmulqdq", "17", false},
    {"vpclmullqlqdq", "vpclmulqdq", "0", true},  {"vpclmulhqlqdq", "vpclmulqdq", "1", true},
    {"vpclmullqhqdq", "vpclmulqdq", "16", true}, {"vpclmulhqhqdq", "vpclmulqdq", "17", true},
};

/* Fill out and return true on `[v]pclmul{lq,hq}{lq,hq}dq`. */
bool pclmul_alias_parse(const char *mn, InsnAlias *out) {
    if (mn == NULL || mn[0] == '\0') {
        return false;
    }
    for (size_t i = 0; i < sizeof PCLMUL_ALIASES / sizeof PCLMUL_ALIASES[0]; i++) {
        const PclmulAlias *t = &PCLMUL_ALIASES[i];
        if (strcasecmp(mn, t->mn) == 0) {
            out->base = t->base;
            out->imm = t->imm;
            out->vex = t->vex;
            out->k_only = false;
            return true;
        }
    }
    return false;
}

/* Sorted strictly by ASCII lowercase alias for binary search (TC-436).
 * Includes TC-278 AMD FMA permutation renames (123->213, 312->132, 321->231)
 * and miscellaneous aliases (vldqqu/vmovqqa/vmovqqu/vmovntqq encode 256-bit). */
static const RenameAlias RENAME_ALIASES[] = {
    {"brkpt", "int3", 0, 0},
    {"int01", "int1", 0, 0},
    {"int03", "int3", 0, 0},
    {"movsxb", "movsx", 1, 0},
    {"movsxw", "movsx", 2, 0},
    {"movzxb", "movzx", 1, 0},
    {"movzxw", "movzx", 2, 0},
    {"salx", "shlx", 0, 0},
    {"ud2a", "ud2", 0, 0},
    {"ud2b", "ud1", 0, 0},
    {"vbcstnebf16ps", "vbcstnebf162ps", 0, 0},
    {"vfmadd123pd", "vfmadd213pd", 0, 0},
    {"vfmadd123ps", "vfmadd213ps", 0, 0},
    {"vfmadd123sd", "vfmadd213sd", 0, 0},
    {"vfmadd123ss", "vfmadd213ss", 0, 0},
    {"vfmadd312pd", "vfmadd132pd", 0, 0},
    {"vfmadd312ps", "vfmadd132ps", 0, 0},
    {"vfmadd312sd", "vfmadd132sd", 0, 0},
    {"vfmadd312ss", "vfmadd132ss", 0, 0},
    {"vfmadd321pd", "vfmadd231pd", 0, 0},
    {"vfmadd321ps", "vfmadd231ps", 0, 0},
    {"vfmadd321sd", "vfmadd231sd", 0, 0},
    {"vfmadd321ss", "vfmadd231ss", 0, 0},
    {"vfmaddsub123pd", "vfmaddsub213pd", 0, 0},
    {"vfmaddsub123ps", "vfmaddsub213ps", 0, 0},
    {"vfmaddsub312pd", "vfmaddsub132pd", 0, 0},
    {"vfmaddsub312ps", "vfmaddsub132ps", 0, 0},
    {"vfmaddsub321pd", "vfmaddsub231pd", 0, 0},
    {"vfmaddsub321ps", "vfmaddsub231ps", 0, 0},
    {"vfmsub123pd", "vfmsub213pd", 0, 0},
    {"vfmsub123ps", "vfmsub213ps", 0, 0},
    {"vfmsub123sd", "vfmsub213sd", 0, 0},
    {"vfmsub123ss", "vfmsub213ss", 0, 0},
    {"vfmsub312pd", "vfmsub132pd", 0, 0},
    {"vfmsub312ps", "vfmsub132ps", 0, 0},
    {"vfmsub312sd", "vfmsub132sd", 0, 0},
    {"vfmsub312ss", "vfmsub132ss", 0, 0},
    {"vfmsub321pd", "vfmsub231pd", 0, 0},
    {"vfmsub321ps", "vfmsub231ps", 0, 0},
    {"vfmsub321sd", "vfmsub231sd", 0, 0},
    {"vfmsub321ss", "vfmsub231ss", 0, 0},
    {"vfmsubadd123pd", "vfmsubadd213pd", 0, 0},
    {"vfmsubadd123ps", "vfmsubadd213ps", 0, 0},
    {"vfmsubadd312pd", "vfmsubadd132pd", 0, 0},
    {"vfmsubadd312ps", "vfmsubadd132ps", 0, 0},
    {"vfmsubadd321pd", "vfmsubadd231pd", 0, 0},
    {"vfmsubadd321ps", "vfmsubadd231ps", 0, 0},
    {"vfnmadd123pd", "vfnmadd213pd", 0, 0},
    {"vfnmadd123ps", "vfnmadd213ps", 0, 0},
    {"vfnmadd123sd", "vfnmadd213sd", 0, 0},
    {"vfnmadd123ss", "vfnmadd213ss", 0, 0},
    {"vfnmadd312pd", "vfnmadd132pd", 0, 0},
    {"vfnmadd312ps", "vfnmadd132ps", 0, 0},
    {"vfnmadd312sd", "vfnmadd132sd", 0, 0},
    {"vfnmadd312ss", "vfnmadd132ss", 0, 0},
    {"vfnmadd321pd", "vfnmadd231pd", 0, 0},
    {"vfnmadd321ps", "vfnmadd231ps", 0, 0},
    {"vfnmadd321sd", "vfnmadd231sd", 0, 0},
    {"vfnmadd321ss", "vfnmadd231ss", 0, 0},
    {"vfnmsub123pd", "vfnmsub213pd", 0, 0},
    {"vfnmsub123ps", "vfnmsub213ps", 0, 0},
    {"vfnmsub123sd", "vfnmsub213sd", 0, 0},
    {"vfnmsub123ss", "vfnmsub213ss", 0, 0},
    {"vfnmsub312pd", "vfnmsub132pd", 0, 0},
    {"vfnmsub312ps", "vfnmsub132ps", 0, 0},
    {"vfnmsub312sd", "vfnmsub132sd", 0, 0},
    {"vfnmsub312ss", "vfnmsub132ss", 0, 0},
    {"vfnmsub321pd", "vfnmsub231pd", 0, 0},
    {"vfnmsub321ps", "vfnmsub231ps", 0, 0},
    {"vfnmsub321sd", "vfnmsub231sd", 0, 0},
    {"vfnmsub321ss", "vfnmsub231ss", 0, 0},
    {"vldqqu", "vlddqu", 0, 32},
    {"vmovntqq", "vmovntdq", 0, 32},
    {"vmovqqa", "vmovdqa", 0, 32},
    {"vmovqqu", "vmovdqu", 0, 32},
};

const RenameAlias *rename_alias_lookup(const char *mn) {
    if (mn == NULL || mn[0] == '\0') {
        return NULL;
    }
    size_t lo = 0;
    size_t hi = sizeof RENAME_ALIASES / sizeof RENAME_ALIASES[0];
    while (lo < hi) {
        size_t mid = lo + (hi - lo) / 2;
        int c = ascii_strcasecmp(RENAME_ALIASES[mid].alias, mn);
        if (c == 0) {
            return &RENAME_ALIASES[mid];
        }
        if (c < 0) {
            lo = mid + 1;
        } else {
            hi = mid;
        }
    }
    return NULL;
}

static const SccSuffix SCC_SUFFIXES[] = {
    {"o", 0},    {"no", 1},  {"b", 2},   {"c", 2},   {"nae", 2}, {"ae", 3}, {"nb", 3},
    {"nc", 3},   {"e", 4},   {"z", 4},   {"ne", 5},  {"nz", 5},  {"be", 6}, {"na", 6},
    {"a", 7},    {"nbe", 7}, {"s", 8},   {"ns", 9},  {"t", 10},  {"f", 11}, {"l", 12},
    {"nge", 12}, {"ge", 13}, {"nl", 13}, {"le", 14}, {"ng", 14}, {"g", 15}, {"nle", 15},
};

/* Return the SCC value 0..15; -1 when not ccmp/ctest or the suffix is
 * invalid. */
int ccmp_alias_scc(const char *mn) {
    if (mn == NULL) {
        return -1;
    }
    size_t base;
    if (ci_prefix(mn, "ccmp")) {
        base = 4;
    } else if (ci_prefix(mn, "ctest")) {
        base = 5;
    } else {
        return -1;
    }
    const char *suf = mn + base;
    if (*suf == '\0') {
        return 11; /* bare ccmp/ctest == f */
    }
    for (size_t i = 0; i < sizeof SCC_SUFFIXES / sizeof SCC_SUFFIXES[0]; i++) {
        if (strcasecmp(suf, SCC_SUFFIXES[i].suf) == 0) {
            return SCC_SUFFIXES[i].scc;
        }
    }
    return -1;
}

const char *ccmp_base_mnemonic(const char *mn) { return ci_prefix(mn, "ctest") ? "ctest" : "ccmp"; }

/* Read-only name predicates (ADR-0103 D6): the display layer (theme
 * classifier) reuses these tables and keeps no second register/mnemonic
 * list. Both lookups ignore case, matching assembler acceptance; they
 * check no CPU capability and produce no diagnostic. */
bool lang_is_register(const char *name) {
    return name != NULL && name[0] != '\0' && reg_lookup(name) != NULL;
}

bool lang_is_segment_register(const char *name) {
    const RegDef *r = name != NULL && name[0] != '\0' ? reg_lookup(name) : NULL;
    return r != NULL && r->sreg;
}

/* ADR-0250 D1: register metadata for Tier A introspection. One read-only
 * table (REGS via reg_lookup); no new name list. Class numbering is fixed by
 * ADR-0250 §D1 and must not be reordered. */
int lang_reg_width(const char *name) {
    const RegDef *r = name != NULL && name[0] != '\0' ? reg_lookup(name) : NULL;
    return r ? r->width : 0;
}

int lang_reg_class(const char *name) {
    const RegDef *r = name != NULL && name[0] != '\0' ? reg_lookup(name) : NULL;
    if (!r) {
        return 0;
    }
    if (r->sreg) {
        return 5;
    }
    if (r->creg || r->dreg || r->treg || r->tmm) {
        return 6;
    }
    if (r->mmx) {
        return 3;
    }
    if (r->width == 0) {
        return 4; /* k-registers: zero width, no other special flag */
    }
    if (r->width >= 16) {
        return 2; /* vector: xmm/ymm/zmm */
    }
    return 1; /* 1/2/4/8-byte GPR */
}

int64_t lang_reg_id(const char *name) {
    const RegDef *r = name != NULL && name[0] != '\0' ? reg_lookup(name) : NULL;
    if (!r) {
        return 0;
    }
    /* Class discriminator in the high bits keeps rax and xmm0 distinct even
     * though both have code 0; the low bits allow rax/eax (code 0) to compare
     * equal. high8 halves carry different codes in regs.dat already. */
    return ((int64_t)lang_reg_class(name) << 8) | (r->code & 0xFF);
}

bool lang_is_mnemonic(const char *name) {
    if (name == NULL || name[0] == '\0') {
        return false;
    }
    InsnAlias alias;
    return insn_db_lookup(name) != NULL || string_lookup(name) != NULL ||
           cmp_alias_parse(name, &alias) || int_cmp_alias_parse(name, &alias) ||
           pclmul_alias_parse(name, &alias) || rename_alias_lookup(name) != NULL ||
           ccmp_alias_scc(name) >= 0;
}
