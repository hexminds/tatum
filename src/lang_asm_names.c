#include "lang_asm_internal.h"

/* lang_asm_names.c: 助记符/别名/前缀/段超越名字表与只读名字判定。 */

static const StrInsnDef STR_INSNS[] = {
    {"movsb", 1, 0xA4, false}, {"movsw", 2, 0xA5, false}, {"movsd", 4, 0xA5, false},
    {"movsq", 8, 0xA5, false}, {"stosb", 1, 0xAA, false}, {"stosw", 2, 0xAB, false},
    {"stosd", 4, 0xAB, false}, {"stosq", 8, 0xAB, false}, {"lodsb", 1, 0xAC, false},
    {"lodsw", 2, 0xAD, false}, {"lodsd", 4, 0xAD, false}, {"lodsq", 8, 0xAD, false},
    {"cmpsb", 1, 0xA6, true},  {"cmpsw", 2, 0xA7, true},  {"cmpsd", 4, 0xA7, true},
    {"cmpsq", 8, 0xA7, true},  {"scasb", 1, 0xAE, true},  {"scasw", 2, 0xAF, true},
    {"scasd", 4, 0xAF, true},  {"scasq", 8, 0xAF, true},
};

const StrInsnDef *string_lookup(const char *mn) {
    for (size_t i = 0; i < sizeof STR_INSNS / sizeof STR_INSNS[0]; i++) {
        if (strcasecmp(STR_INSNS[i].mn, mn) == 0) {
            return &STR_INSNS[i];
        }
    }
    return NULL;
}

/* TC-166 / ADR-0118：SSE/VEX 谓词比较别名。名字形状是
 * `[v]cmp<token><type>`，imm8 取 SDM 的谓词编号（EQ_OQ=0 … TRUE_US=31）。
 * 短名是规范名的别名（eq≡EQ_OQ、lt≡LT_OS…）。传统 SSE 的立即数只有
 * 0–7，故只认 8 个短名；VEX 形式除 `EQ_OQ` 外 NASM 3.02 全部接受
 * （`vcmpeq_oq*` 的 VEX 写法 NASM 自己就拒绝）。编码与 CPU 门控原样
 * 复用基础指令，不在 insns.dat 增加隐含立即数规格。 */
#define CMP_TOK_LEGACY 0x1u

#define CMP_TOK_VEX 0x2u

/* 只接受 k 目标（EVEX）形式：NASM 3.02 拒绝 `eq_oq` 的 VEX 形式，只接受
 * `vcmpeq_oqps k1, xmm0, xmm1` 这类掩码目的写法（ADR-0191 D1）。 */
#define CMP_TOK_KONLY 0x4u

static const CmpPredToken CMP_PRED_TOKENS[] = {
    /* 传统 SSE 可用的 8 个短名（imm 0–7）。 */
    {"eq", 0, CMP_TOK_LEGACY | CMP_TOK_VEX},
    {"lt", 1, CMP_TOK_LEGACY | CMP_TOK_VEX},
    {"le", 2, CMP_TOK_LEGACY | CMP_TOK_VEX},
    {"unord", 3, CMP_TOK_LEGACY | CMP_TOK_VEX},
    {"neq", 4, CMP_TOK_LEGACY | CMP_TOK_VEX},
    {"nlt", 5, CMP_TOK_LEGACY | CMP_TOK_VEX},
    {"nle", 6, CMP_TOK_LEGACY | CMP_TOK_VEX},
    {"ord", 7, CMP_TOK_LEGACY | CMP_TOK_VEX},
    /* 其余短名只在 VEX 形式成立。 */
    {"false", 11, CMP_TOK_VEX},
    {"true", 15, CMP_TOK_VEX},
    {"ge", 13, CMP_TOK_VEX},
    {"gt", 14, CMP_TOK_VEX},
    {"nge", 9, CMP_TOK_VEX},
    {"ngt", 10, CMP_TOK_VEX},
    /* 32 个规范名。`eq_oq` 的 VEX 形式 NASM 3.02 本身拒绝，只接受 k 目标
     * （EVEX）写法，故单独标 CMP_TOK_KONLY（ADR-0191）。 */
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

/* 解析 `[v]cmp<token><type>`；成功时填 out 并返回 true。 */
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
    if (len < 3) { /* 至少一个字符的 token + 两字符类型；空 token 是基础指令 */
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

/* TC-275 / ADR-0200：AVX-512 整数比较的谓词别名。
 * 名字形状是 `vpcmp<token><type>`，type 为 b/w/d/q 或 ub/uw/ud/uq，
 * 基础名 `vpcmp<type>` 是带 imm8 的真编码行。imm8 取 SDM 的整数
 * 谓词编号；`ngt` 是 2（等于 le）不是 5，以 NASM 3.02 实测为准。
 * 调用点**必须**在数据表查找失败之后：`vpcmpeqb`/`vpcmpgt*` 既是
 * 基础指令又能被本解析器匹配，先解析会遮蔽它们。 */
static const CmpPredToken INT_CMP_TOKENS[] = {
    {"eq", 0, 0},  {"lt", 1, 0},  {"le", 2, 0}, {"neq", 4, 0}, {"nlt", 5, 0},
    {"nle", 6, 0}, {"ngt", 2, 0}, {"ge", 5, 0}, {"gt", 6, 0},
};

/* 与 INT_CMP_TYPES 一一对应；两字符后缀排在前，便于先匹配无符号。 */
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

/* 命中 `[v]pclmul{lq,hq}{lq,hq}dq` 时填 out 并返回 true。 */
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

static const RenameAlias RENAME_ALIASES[] = {
    {"movsxb", "movsx", 1},
    {"movsxw", "movsx", 2},
    {"movzxb", "movzx", 1},
    {"movzxw", "movzx", 2},
    {"salx", "shlx", 0},
    {"vbcstnebf16ps", "vbcstnebf162ps", 0},

    /* TC-278：FMA 三种累加顺序的 AMD 记法置换名。NASM 定义为**纯改名**
     * （123→213、312→132、321→231），操作数顺序不变；因此直接复用既有
     * 编码行，不复制字节定义（INV-01/INV-03）。 */
    {"vfmadd123ps", "vfmadd213ps", 0},
    {"vfmadd123pd", "vfmadd213pd", 0},
    {"vfmadd123ss", "vfmadd213ss", 0},
    {"vfmadd123sd", "vfmadd213sd", 0},
    {"vfmadd312ps", "vfmadd132ps", 0},
    {"vfmadd312pd", "vfmadd132pd", 0},
    {"vfmadd312ss", "vfmadd132ss", 0},
    {"vfmadd312sd", "vfmadd132sd", 0},
    {"vfmadd321ps", "vfmadd231ps", 0},
    {"vfmadd321pd", "vfmadd231pd", 0},
    {"vfmadd321ss", "vfmadd231ss", 0},
    {"vfmadd321sd", "vfmadd231sd", 0},
    {"vfmsub123ps", "vfmsub213ps", 0},
    {"vfmsub123pd", "vfmsub213pd", 0},
    {"vfmsub123ss", "vfmsub213ss", 0},
    {"vfmsub123sd", "vfmsub213sd", 0},
    {"vfmsub312ps", "vfmsub132ps", 0},
    {"vfmsub312pd", "vfmsub132pd", 0},
    {"vfmsub312ss", "vfmsub132ss", 0},
    {"vfmsub312sd", "vfmsub132sd", 0},
    {"vfmsub321ps", "vfmsub231ps", 0},
    {"vfmsub321pd", "vfmsub231pd", 0},
    {"vfmsub321ss", "vfmsub231ss", 0},
    {"vfmsub321sd", "vfmsub231sd", 0},
    {"vfnmadd123ps", "vfnmadd213ps", 0},
    {"vfnmadd123pd", "vfnmadd213pd", 0},
    {"vfnmadd123ss", "vfnmadd213ss", 0},
    {"vfnmadd123sd", "vfnmadd213sd", 0},
    {"vfnmadd312ps", "vfnmadd132ps", 0},
    {"vfnmadd312pd", "vfnmadd132pd", 0},
    {"vfnmadd312ss", "vfnmadd132ss", 0},
    {"vfnmadd312sd", "vfnmadd132sd", 0},
    {"vfnmadd321ps", "vfnmadd231ps", 0},
    {"vfnmadd321pd", "vfnmadd231pd", 0},
    {"vfnmadd321ss", "vfnmadd231ss", 0},
    {"vfnmadd321sd", "vfnmadd231sd", 0},
    {"vfnmsub123ps", "vfnmsub213ps", 0},
    {"vfnmsub123pd", "vfnmsub213pd", 0},
    {"vfnmsub123ss", "vfnmsub213ss", 0},
    {"vfnmsub123sd", "vfnmsub213sd", 0},
    {"vfnmsub312ps", "vfnmsub132ps", 0},
    {"vfnmsub312pd", "vfnmsub132pd", 0},
    {"vfnmsub312ss", "vfnmsub132ss", 0},
    {"vfnmsub312sd", "vfnmsub132sd", 0},
    {"vfnmsub321ps", "vfnmsub231ps", 0},
    {"vfnmsub321pd", "vfnmsub231pd", 0},
    {"vfnmsub321ss", "vfnmsub231ss", 0},
    {"vfnmsub321sd", "vfnmsub231sd", 0},
    {"vfmaddsub123ps", "vfmaddsub213ps", 0},
    {"vfmaddsub123pd", "vfmaddsub213pd", 0},
    {"vfmaddsub312ps", "vfmaddsub132ps", 0},
    {"vfmaddsub312pd", "vfmaddsub132pd", 0},
    {"vfmaddsub321ps", "vfmaddsub231ps", 0},
    {"vfmaddsub321pd", "vfmaddsub231pd", 0},
    {"vfmsubadd123ps", "vfmsubadd213ps", 0},
    {"vfmsubadd123pd", "vfmsubadd213pd", 0},
    {"vfmsubadd312ps", "vfmsubadd132ps", 0},
    {"vfmsubadd312pd", "vfmsubadd132pd", 0},
    {"vfmsubadd321ps", "vfmsubadd231ps", 0},
    {"vfmsubadd321pd", "vfmsubadd231pd", 0},

    /* TC-278：杂项别名。vldqqu 的编码是 VLDDQU 的 256 位形式
     * （F2 0F F0），不是 VMOVDQU；其余为真正的纯改名。 */
    {"brkpt", "int3", 0},
    {"int01", "int1", 0},
    {"int03", "int3", 0},
    {"ud2a", "ud2", 0},
    {"ud2b", "ud1", 0},
    {"vldqqu", "vlddqu", 0, 32},
    {"vmovqqa", "vmovdqa", 0, 32},
    {"vmovqqu", "vmovdqu", 0, 32},
    {"vmovntqq", "vmovntdq", 0, 32},
};

const RenameAlias *rename_alias_lookup(const char *mn) {
    if (mn == NULL || mn[0] == '\0') {
        return NULL;
    }
    for (size_t i = 0; i < sizeof RENAME_ALIASES / sizeof RENAME_ALIASES[0]; i++) {
        if (strcasecmp(mn, RENAME_ALIASES[i].alias) == 0) {
            return &RENAME_ALIASES[i];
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

/* 返回 SCC 值 0..15；不是 ccmp/ctest 或后缀非法时返回 -1。 */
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
        return 11; /* 裸 ccmp/ctest == f */
    }
    for (size_t i = 0; i < sizeof SCC_SUFFIXES / sizeof SCC_SUFFIXES[0]; i++) {
        if (strcasecmp(suf, SCC_SUFFIXES[i].suf) == 0) {
            return SCC_SUFFIXES[i].scc;
        }
    }
    return -1;
}

const char *ccmp_base_mnemonic(const char *mn) { return ci_prefix(mn, "ctest") ? "ctest" : "ccmp"; }

/* 只读名字判定（ADR-0103 D6）：显示层（配色分类器）复用这里的表，
 * 不再维护第二份寄存器/助记符名单。两个查找都忽略大小写，与汇编器
 * 的接受口径一致；不检查 CPU 能力，也不产生诊断。 */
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

/* repz/repnz 是 repe/repne 的 MASM 写法（8086 手册即用 repz/repnz），
 * 与后者同字节（F3/F2）。诊断文案仍用规范名 repe/repne。
 * 段寄存器名走 regs.dat（es/cs/ss/ds/fs/gs 的编码域 0..5），避免与寄存器表
 * 出现第二份名单。fs/gs 是 386 起才有的（ADR-0017），能力检查在调用点。 */
bool prefix_kind(const char *mn, PrefixKind *out) {
    if (strcasecmp(mn, "rep") == 0) {
        *out = PFX_REP;
    } else if (strcasecmp(mn, "repe") == 0 || strcasecmp(mn, "repz") == 0) {
        *out = PFX_REPE;
    } else if (strcasecmp(mn, "repne") == 0 || strcasecmp(mn, "repnz") == 0) {
        *out = PFX_REPNE;
    } else if (strcasecmp(mn, "lock") == 0) {
        *out = PFX_LOCK;
    } else {
        const RegDef *sr = reg_lookup(mn);
        if (!sr || !sr->sreg) {
            return false;
        }
        switch (sr->code) {
        case 0:
            *out = PFX_ES;
            break;
        case 1:
            *out = PFX_CS;
            break;
        case 2:
            *out = PFX_SS;
            break;
        case 3:
            *out = PFX_DS;
            break;
        case 4:
            *out = PFX_FS;
            break;
        case 5:
            *out = PFX_GS;
            break;
        default:
            /* regs.dat 只有 0..5 六个段寄存器；多出来的是数据错误。 */
            return false;
        }
    }
    return true;
}

bool is_seg_prefix(PrefixKind pfx) { return pfx >= PFX_ES; }

/* 必须穷举：原先的 `default: return "lock"` 会把段前缀在诊断里叫成 lock。 */
const char *prefix_name(PrefixKind pfx) {
    switch (pfx) {
    case PFX_REP:
        return "rep";
    case PFX_REPE:
        return "repe";
    case PFX_REPNE:
        return "repne";
    case PFX_LOCK:
        return "lock";
    case PFX_ES:
        return "es";
    case PFX_CS:
        return "cs";
    case PFX_SS:
        return "ss";
    case PFX_DS:
        return "ds";
    case PFX_FS:
        return "fs";
    case PFX_GS:
        return "gs";
    default:
        return "prefix";
    }
}

/* 段前缀可作用的指令：内存操作数由指令**隐含**，源码里没有方括号可挂
 * `es:[...]`（ADR-0013 §2(2)）。
 *   xlat / xlatb      AL ← DS:[BX+AL]
 *   lods*             AL/AX/EAX/RAX ← DS:[SI]
 *   movs 与 cmps      源操作数 DS:[SI]（目的是 ES:[DI]，不可超越）
 */
static bool seg_overridable(const char *mn) {
    static const char *const ALLOWED[] = {
        "xlat",  "xlatb", "lodsb", "lodsw", "lodsd", "lodsq", "movsb",
        "movsw", "movsd", "movsq", "cmpsb", "cmpsw", "cmpsd", "cmpsq",
    };

    for (size_t i = 0; i < sizeof ALLOWED / sizeof ALLOWED[0]; i++) {
        if (strcasecmp(ALLOWED[i], mn) == 0) {
            return true;
        }
    }
    return false;
}

/* 有隐含内存访问但段**不可超越**的指令：stos/scas 的唯一访问是
 * ES:[DI]，而 ES 段不能改（SDM Vol.1 3.7.1.1）。前缀会被硬件忽略，
 * 所以拒绝而不是静默编出 `2E AA`（ADR-0013 §2(3)）。 */
static bool seg_fixed_es(const char *mn) {
    static const char *const FIXED[] = {
        "stosb", "stosw", "stosd", "stosq", "scasb", "scasw", "scasd", "scasq",
    };

    for (size_t i = 0; i < sizeof FIXED / sizeof FIXED[0]; i++) {
        if (strcasecmp(FIXED[i], mn) == 0) {
            return true;
        }
    }
    return false;
}

/* lock 允许的指令集合。 */
static bool lock_allowed_mnemonic(const char *mn) {
    static const char *const ALLOWED[] = {
        "add", "adc", "and", "btc", "btr", "bts", "cmpxchg", "cmpxchg8b", "cmpxchg16b", "dec",
        "inc", "neg", "not", "or",  "sbb", "sub", "xadd",    "xchg",      "xor",
    };

    for (size_t i = 0; i < sizeof ALLOWED / sizeof ALLOWED[0]; i++) {
        if (strcasecmp(ALLOWED[i], mn) == 0) {
            return true;
        }
    }
    return false;
}

/* 前缀与指令组合的合法性检查。operands 已完成解析。 */
bool validate_prefix(Asm *a, PrefixKind pfx, const LangTok *mn, const OperandList *ol, int line,
                     int col) {
    if (pfx == PFX_LOCK) {
        if (!lock_allowed_mnemonic(mn->text)) {
            diag_error_c_at("AS169", a->file, line, col,
                            "instruction '%s' cannot be used with 'lock'", mn->text);
            return false;
        }
        if (ol->n < 1 || ol->ops[0].kind != OP_MEM) {
            diag_error_c_at("AS170", a->file, line, col,
                            "'lock' requires a memory destination operand");
            return false;
        }
        return true;
    }

    /* 段前缀：只服务隐含内存访问的指令（ADR-0013）。有显式操作数的写法
     * 仍要求把段写在方括号外（ADR-0009 §2(1)），避免同一件事两种拼法。
     * 长模式的段寄存器不再有「默认段」语义（除 fs/gs），故只在 16/32 位
     * 模式可用（ADR-0024 D5）。 */
    if (is_seg_prefix(pfx)) {
        if (a->bits == 64) {
            diag_error_c_at("AS171", a->file, line, col,
                            "segment prefix '%s' is only available in 16- and "
                            "32-bit modes",
                            prefix_name(pfx));
            return false;
        }
        if (seg_fixed_es(mn->text)) {
            diag_error_c_at("AS172", a->file, line, col,
                            "the ES segment of '%s' cannot be overridden: its "
                            "only memory access is ES:[DI]",
                            mn->text);
            return false;
        }
        if (!seg_overridable(mn->text)) {
            /* 有内存操作数 → 指引写到方括号外的那种写法；纯寄存器操作数
             * 与无操作数指令一样，是「没有可超越的内存访问」。 */
            bool has_mem = false;
            for (int k = 0; k < ol->n; k++) {
                if (ol->ops[k].kind == OP_MEM) {
                    has_mem = true;
                }
            }
            if (has_mem) {
                diag_error_c_at("AS173", a->file, line, col,
                                "instruction '%s' has explicit operands: write "
                                "the segment override on the operand ('%s:[...]')",
                                mn->text, prefix_name(pfx));
            } else {
                diag_error_c_at("AS174", a->file, line, col,
                                "instruction '%s' has no implicit memory access, "
                                "so it cannot take segment prefix '%s'",
                                mn->text, prefix_name(pfx));
            }
            return false;
        }
        return true;
    }

    const StrInsnDef *d = string_lookup(mn->text);
    if (ol->n != 0) {
        diag_error_c_at("AS175", a->file, line, col,
                        "'%s' requires a string instruction without operands", prefix_name(pfx));
        return false;
    }
    if (!d || (pfx == PFX_REP) == d->cond) {
        diag_error_c_at("AS176", a->file, line, col, "'%s' cannot be used with instruction '%s'",
                        prefix_name(pfx), mn->text);
        return false;
    }
    return true;
}

/* 写出发射顺序中的前缀字节：rep/repe 均编码为 F3；段前缀按 SDM 的
 * 26/2E/36/3E/64/65（与 es/cs/ss/ds/fs/gs 的编码域 0..5 同序）。 */
unsigned prefix_byte(PrefixKind pfx) {
    switch (pfx) {
    case PFX_REPNE:
        return 0xF2;
    case PFX_LOCK:
        return 0xF0;
    case PFX_ES:
        return 0x26;
    case PFX_CS:
        return 0x2E;
    case PFX_SS:
        return 0x36;
    case PFX_DS:
        return 0x3E;
    case PFX_FS:
        return 0x64;
    case PFX_GS:
        return 0x65;
    default:
        return 0xF3;
    }
}
