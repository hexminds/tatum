/*
 * Copyright (c) 2026 Hexminds Technology Co., Ltd.
 * SPDX-License-Identifier: Apache-2.0
 */

#ifndef TATUM_LANG_VOCAB_H
#define TATUM_LANG_VOCAB_H

/* Register and mnemonic vocabulary for the new language (TC-419).
 *
 * Leaf module: it depends only on the generated table headers
 * (lang_cpu_tables.h and lang_insn_tables.h) and standard headers. The
 * assembler, the compile-time executor and the display classifier all read
 * names from here, so none of them includes the assembler header.
 *
 * Every lookup is case-insensitive, performs no CPU capability check and
 * produces no diagnostic. Name data comes from tools/regs.dat and
 * tools/insns.dat through the generators; there is no second name list. */

#include "lang_cpu_tables.h"

#include <stdbool.h>
#include <stdint.h>

/* String instruction descriptor. cond marks the instruction as pairing with
 * repe/repne (F3/F2), otherwise only rep (F3) applies. movsd/cmpsd collide
 * with SSE mnemonics: only the no-operand form is a string instruction. */
typedef struct {
    const char *mn;
    int width;
    unsigned char opc;
    bool cond;
} StrInsnDef;

/* Source-level compare alias: base mnemonic plus a fixed imm8 (ADR-0118). */
typedef struct {
    const char *base; /* base mnemonic, e.g. "vcmpps" */
    const char *imm;  /* static imm8 decimal text */
    bool vex;         /* VEX family: 3 operands, also accepts the 2-operand form */
    bool k_only;      /* EVEX k-destination only (ADR-0191) */
} InsnAlias;

/* PCLMULQDQ equivalent aliases (ADR-0121): fixed name shapes, 8 entries. */
typedef struct {
    const char *mn;   /* alias text, e.g. "pclmulhqhqdq" */
    const char *base; /* base mnemonic */
    const char *imm;  /* fixed imm8 decimal text */
    bool vex;
} PclmulAlias;

/* NASM source-level rename aliases (ADR-0167, TC-278). */
typedef struct {
    const char *alias;
    const char *base;
    int src_w; /* 0=pure rename; 1/2=fixed source operand width (bytes) */
    int vec_w; /* 0=any width; 16/32=vector operand must have that byte width */
} RenameAlias;

/* ---- register names (tools/regs.dat -> REGS[]) ---- */
const RegDef *reg_lookup(const char *name);
bool lang_is_register(const char *name);
bool lang_is_segment_register(const char *name);

/* ADR-0250 D1: read-only register metadata for assembly-time introspection.
 * Return 0 when `name` is not a register.
 *
 *   lang_reg_width(name)  byte width (RegDef.width), 0 for special registers
 *   lang_reg_class(name)  1 GPR / 2 vector / 3 x87-MMX / 4 mask / 5 segment /
 *                         6 control-debug-test-tile, 0 for non-registers
 *   lang_reg_id(name)     stable id (code plus a class discriminator) for
 *                         comparing two spellings of the same register
 */
int lang_reg_width(const char *name);
int lang_reg_class(const char *name);
int64_t lang_reg_id(const char *name);

/* ---- mnemonic names (tools/insns.dat and the source-level aliases) ---- */
bool lang_is_mnemonic(const char *name);
const StrInsnDef *string_lookup(const char *mn);
bool cmp_alias_parse(const char *mn, InsnAlias *out);
bool int_cmp_alias_parse(const char *mn, InsnAlias *out);
bool pclmul_alias_parse(const char *mn, InsnAlias *out);
const RenameAlias *rename_alias_lookup(const char *mn);
int ccmp_alias_scc(const char *mn);
const char *ccmp_base_mnemonic(const char *mn);

#endif /* TATUM_LANG_VOCAB_H */
