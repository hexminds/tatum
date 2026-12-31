/*
 * Copyright (c) 2026 Hexminds Technology Co., Ltd.
 * SPDX-License-Identifier: Apache-2.0
 */

#include "lang_asm_internal.h"

/* lang_asm_names.c: statement prefix tables (rep/lock and segment overrides)
 * and prefix validation. Register and mnemonic name tables live in
 * src/lang_vocab.c (TC-419). */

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
