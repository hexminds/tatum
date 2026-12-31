/*
 * Copyright (c) 2026 Hexminds Technology Co., Ltd.
 * SPDX-License-Identifier: Apache-2.0
 */

/* 汇编器单元测试共享助手（由 test_lang_asm.c 拆分）。
 *
 * data / expr / symbol / reloc 四个拆分文件共用：文本驻留池、诊断捕获、
 * 汇编驱动（asm_ok / asm_fail 族）、清单解析与目标文件解析助手。 */

#ifndef TATUM_TEST_LANG_ASM_COMMON_H
#define TATUM_TEST_LANG_ASM_COMMON_H

#include "test.h"

#include "diag.h"
#include "lang_asm.h"
#include "lang_ast.h"
#include "lang_cpu_tables.h"
#include "lang_exec.h"
#include "lang_ir.h"
#include "lang_lexer.h"
#include "lang_obj.h"
#include "lang_parser.h"
#include "strutil.h"

#include <stdio.h>
#include <string.h>
#ifdef _MSC_VER
#include <direct.h>
#define TATUM_TEST_MKDIR(d) _mkdir(d)
#define TATUM_TEST_RMDIR(d) _rmdir(d)
#else
#include <sys/stat.h>
#include <unistd.h>  /* rmdir：严格 C11 下不由 sys/stat.h 声明 */
#define TATUM_TEST_MKDIR(d) mkdir(d, 0700)
#define TATUM_TEST_RMDIR(d) rmdir(d)
#endif

/* 文本驻留池：整份单测共用一个，晚于记号/AST/IR 释放（ADR-0037）。 */
static LangPool *g_pool;

static Diag g_diag;

static void quiet_sink(void *user, int level, const char *code,
                       const char *file, int line,
                       int col, const char *message) {
    (void)code;
    (void)user;
    (void)level;
    (void)file;
    (void)line;
    (void)col;
    (void)message;
}

/* 汇编源码；成功时 out 为 flat binary 字节。aopt 为 NULL 时使用默认
 * 选项（分支自动松弛）。 */
static bool asm_src_opt(const char *src, const LangAsmOptions *aopt,
                        SBuf *out) {
    LangLexOptions lex_opt;
    LangTokVec     tv;
    LangModule     mod;
    LangIr         ir;
    TatumOptions   opt;
    LangObj        obj;
    bool           ok;

    memset(&opt, 0, sizeof opt);
    sbuf_init(out);
    lang_lex_options_init(&lex_opt);
    /* NASM 方言必须同时传给词法/执行/汇编三段；只给 aopt.nasm 会让
     * `.x` 裸标签与 `struc` 的解析仍走 tatum 方言（TC-116 踩过）。 */
    if (aopt && aopt->nasm) {
        opt.syntax = TATUM_SYNTAX_NASM;
        lex_opt.nasm = 1;
    }
    if (aopt && aopt->masm) {
        opt.syntax = TATUM_SYNTAX_MASM;
        lex_opt.asm86 = 1;
        lex_opt.masm = 1;
    } else if (aopt && aopt->asm86) {
        opt.syntax = TATUM_SYNTAX_ASM86;
        lex_opt.asm86 = 1;
    }
    lang_tokvec_init(&tv);
    diag_reset();
    if (!lang_lex("<test>", src, &lex_opt, g_pool, &tv)) {
        lang_tokvec_free(&tv);
        return false;
    }
    if (!lang_parse("<test>", &tv, &mod)) {
        lang_module_free(&mod);
        lang_tokvec_free(&tv);
        return false;
    }
    lang_tokvec_free(&tv);

    lang_ir_init(&ir);
    ok = lang_exec("<test>", &mod, &opt, g_pool, &ir);
    if (ok) {
        lang_obj_init(&obj);
        ok = lang_asm_assemble("<test>", &ir, aopt, g_pool, &obj);
        if (ok) {
            lang_obj_write_bin(&obj, out);
        }
        lang_obj_free(&obj);
    }
    lang_ir_free(&ir);
    lang_module_free(&mod);
    return ok;
}

static bool asm_src(const char *src, SBuf *out) {
    return asm_src_opt(src, NULL, out);
}

/* 汇编源码并取清单（listing）文本。lst 由本函数初始化、调用方释放；
 * bin 为 NULL 时只取清单，否则同时返回 flat binary 字节（同样由调用方
 * 释放）。 */
static TATUM_TEST_UNUSED bool asm_listing(const char *src, LangAsmFormat fmt, SBuf *lst,
                        SBuf *bin) {
    LangAsmOptions aopt;
    SBuf           tmp;
    memset(&aopt, 0, sizeof aopt);
    aopt.format = fmt;
    aopt.listing = lst;
    sbuf_init(lst);
    bool ok = asm_src_opt(src, &aopt, bin ? bin : &tmp);
    if (!bin) {
        sbuf_free(&tmp);
    }
    return ok;
}

/* 同 asm_listing，但走 `--syntax=nasm`（TC-298 的 [list] 用例）。 */
static TATUM_TEST_UNUSED bool asm_listing_nasm(const char *src, LangAsmFormat fmt, SBuf *lst,
                             SBuf *bin) {
    LangAsmOptions aopt;
    SBuf           tmp;
    memset(&aopt, 0, sizeof aopt);
    aopt.format = fmt;
    aopt.nasm = 1;
    aopt.listing = lst;
    sbuf_init(lst);
    bool ok = asm_src_opt(src, &aopt, bin ? bin : &tmp);
    if (!bin) {
        sbuf_free(&tmp);
    }
    return ok;
}

/* 清单第 n 行（0 起）的起始指针；越界（或已到串尾）返回 NULL。 */
static const char *list_nth_line(const char *text, size_t n) {
    const char *p = text;
    for (size_t i = 0; i < n; i++) {
        const char *nl = strchr(p, '\n');
        if (!nl) {
            return NULL;
        }
        p = nl + 1;
    }
    return *p ? p : NULL;
}

/* 清单里第一条以 `prefix` 开头的节的表头行号（0 起）；找不到返回 -1。
 *
 * 附录是「逐段追加」的结构（ADR-0028 加了两节、ADR-0060 又加一节），
 * 断言若写死「第 N 行」，每加一节都得改一遍——所以从这里起按节头定位。 */
static TATUM_TEST_UNUSED int list_find_section(const char *text, const char *prefix) {
    size_t plen = strlen(prefix);
    for (size_t i = 0;; i++) {
        const char *p = list_nth_line(text, i);
        if (!p) {
            return -1;
        }
        if (strncmp(p, prefix, plen) == 0) {
            return (int)i;
        }
    }
}

/* 清单第 n 行的文本副本（去掉行尾换行；超长截断）。返回静态缓冲区，
 * 仅用于比较与打印，下一次调用即失效。 */
static TATUM_TEST_UNUSED const char *list_line_copy(const char *text, size_t n) {
    static char buf[512];
    const char *p = list_nth_line(text, n);
    if (!p) {
        buf[0] = '\0';
        return buf;
    }
    const char *nl = strchr(p, '\n');
    size_t      len = nl ? (size_t)(nl - p) : strlen(p);
    if (len >= sizeof buf) {
        len = sizeof buf - 1;
    }
    memcpy(buf, p, len);
    buf[len] = '\0';
    return buf;
}

/* 行是否以 want 结尾（不含换行）。 */
static TATUM_TEST_UNUSED bool line_ends_with(const char *line, const char *want) {
    if (!line) {
        return false;
    }
    const char *nl = strchr(line, '\n');
    size_t      len = nl ? (size_t)(nl - line) : strlen(line);
    size_t      wlen = strlen(want);
    if (len < wlen) {
        return false;
    }
    return memcmp(line + len - wlen, want, wlen) == 0;
}

static void asm_ok_opt(const char *src, const LangAsmOptions *aopt,
                       const unsigned char *want, size_t want_len) {
    SBuf out;
    bool ok = asm_src_opt(src, aopt, &out);

    CHECK(ok);
    if (!ok) {
        fprintf(stderr, "  source:\n%s\n", src);
    }
    if (ok) {
        g_checks++;
        if (out.len != want_len ||
            (want_len > 0 && memcmp(out.data, want, want_len) != 0)) {
            g_failures++;
            fprintf(stderr,
                    "FAIL %s:%d: byte mismatch (got %zu bytes, want %zu)\n",
                    __FILE__, __LINE__, out.len, want_len);
            fprintf(stderr, "  got: ");
            for (size_t i = 0; i < out.len; i++) {
                fprintf(stderr, "%02x", (unsigned char)out.data[i]);
            }
            fprintf(stderr, "\n  want: ");
            for (size_t i = 0; i < want_len; i++) {
                fprintf(stderr, "%02x", want[i]);
            }
            fprintf(stderr, "\n  source:\n%s\n", src);
        }
    }
    sbuf_free(&out);
}

static void asm_ok(const char *src, const unsigned char *want,
                   size_t want_len) {
    asm_ok_opt(src, NULL, want, want_len);
}

/* warn 档（--number-overflow warn，ADR-0068）：断言产物字节、警告条数，
 * 且**没有错误**。A 族越界在这一档报 AS241 后按字段宽度截断，照常出产物。 */
static TATUM_TEST_UNUSED void asm_warn_ok(const char *src, const LangAsmOptions *aopt,
                        const unsigned char *want, size_t want_len,
                        int n_warn) {
    SBuf out;
    bool ok = asm_src_opt(src, aopt, &out);

    CHECK(ok);
    if (!ok) {
        fprintf(stderr, "  unexpected failure:\n%s\n", src);
    }
    CHECK(diag_warning_count() == n_warn);
    CHECK(diag_error_count() == 0);
    if (ok) {
        CHECK(out.len == want_len);
        if (out.len == want_len) {
            CHECK(want_len == 0 || memcmp(out.data, want, want_len) == 0);
        }
        if (out.len != want_len) {
            fprintf(stderr, "  got %zu bytes, want %zu\n", out.len, want_len);
        }
    }
    sbuf_free(&out);
}

static TATUM_TEST_UNUSED void asm_fail(const char *src) {
    SBuf out;
    bool ok = asm_src(src, &out);

    CHECK(!ok);
    if (ok) {
        fprintf(stderr, "  unexpected success:\n%s\n", src);
    }
    CHECK(diag_error_count() >= 1);
    sbuf_free(&out);
}

/* 断言恰好 n 条汇编期错误（多错误恢复：一条失败语句只报一条）。 */
static TATUM_TEST_UNUSED void asm_fail_n(const char *src, int n) {
    SBuf out;
    bool ok = asm_src(src, &out);

    CHECK(!ok);
    if (ok) {
        fprintf(stderr, "  unexpected success:\n%s\n", src);
    }
    CHECK(diag_error_count() == n);
    sbuf_free(&out);
}

/* 累积本次汇编的全部诊断文案，供 asm_fail_msg 做子串断言。诊断是用户可见
 * 接口（见 docs/testing.md §7），能力缺口的文案要能说清缺哪几位扩展。
 * 多错误恢复（ADR-0039 D5）之后一次汇编可能报多条，「最后一条」不再是
 * 断言目标，故整批累积。 */
static char g_last_diag[8192];
static char g_last_code[16];
static int g_last_line;
static int g_last_col;

static void capture_sink(void *user, int level, const char *code,
                         const char *file, int line,
                         int col, const char *message) {
    size_t n;
    (void)user;
    (void)level;
    (void)file;
    if (g_last_diag[0] == '\0' && code) {
        snprintf(g_last_code, sizeof g_last_code, "%s", code);
        g_last_line = line;
        g_last_col = col;
    }
    n = strlen(g_last_diag);
    if (n + 2 < sizeof g_last_diag) {
        snprintf(g_last_diag + n, sizeof g_last_diag - n, "%s\n", message);
    }
}

/* Assemble and require one diagnostic with the given code and source position. */
static void asm_fail_code_pos_opt(const char *src, const LangAsmOptions *aopt,
                                  const char *code, int line, int col,
                                  const char *needle) {
    SBuf out;

    g_last_diag[0] = '\0';
    g_last_code[0] = '\0';
    g_last_line = 0;
    g_last_col = 0;
    diag_init(&g_diag, capture_sink, NULL);
    diag_bind(&g_diag);
    bool ok = asm_src_opt(src, aopt, &out);
    diag_init(&g_diag, quiet_sink, NULL);
    diag_bind(&g_diag);

    CHECK(!ok);
    CHECK(strcmp(g_last_code, code) == 0);
    CHECK(g_last_line == line && g_last_col == col);
    g_checks++;
    if (strstr(g_last_diag, needle) == NULL) {
        g_failures++;
        fprintf(stderr, "FAIL %s:%d: diagnostic mismatch\n  got: %s\n  want: %s\n",
                __FILE__, __LINE__, g_last_diag, needle);
    }
    sbuf_free(&out);
}

static TATUM_TEST_UNUSED void asm_fail_code_pos(const char *src, const char *code, int line, int col,
                              const char *needle) {
    asm_fail_code_pos_opt(src, NULL, code, line, col, needle);
}

static void asm_fail_msg_opt(const char *src, const LangAsmOptions *aopt,
                             const char *needle) {
    SBuf out;
    bool ok;

    g_last_diag[0] = '\0';
    diag_init(&g_diag, capture_sink, NULL);
    diag_bind(&g_diag);
    ok = asm_src_opt(src, aopt, &out);
    diag_init(&g_diag, quiet_sink, NULL);
    diag_bind(&g_diag);

    CHECK(!ok);
    if (ok) {
        fprintf(stderr, "  unexpected success:\n%s\n", src);
    }
    g_checks++;
    if (strstr(g_last_diag, needle) == NULL) {
        g_failures++;
        fprintf(stderr, "FAIL %s:%d: diagnostic mismatch\n", __FILE__,
                __LINE__);
        fprintf(stderr, "  got:  %s\n  want substring: %s\n  source:\n%s\n",
                g_last_diag, needle, src);
    }
    sbuf_free(&out);
}

static void asm_fail_msg(const char *src, const char *needle) {
    asm_fail_msg_opt(src, NULL, needle);
}

/* 汇编成功，并断言诊断里出现/不出现 needle（用于 AS241 一类警告开关）。 */
static TATUM_TEST_UNUSED void asm_ok_diag_opt(const char *src, const LangAsmOptions *aopt,
                            const char *needle, bool present) {
    SBuf out;
    g_last_diag[0] = '\0';
    diag_init(&g_diag, capture_sink, NULL);
    diag_bind(&g_diag);
    bool ok = asm_src_opt(src, aopt, &out);
    diag_init(&g_diag, quiet_sink, NULL);
    diag_bind(&g_diag);
    CHECK(ok);
    g_checks++;
    bool found = strstr(g_last_diag, needle) != NULL;
    if (found != present) {
        g_failures++;
        fprintf(stderr, "FAIL %s:%d: diagnostic %s mismatch\n", __FILE__,
                __LINE__, present ? "missing" : "unexpected");
        fprintf(stderr, "  got:  %s\n  needle: %s\n  source:\n%s\n",
                g_last_diag, needle, src);
    }
    sbuf_free(&out);
}

/* Assemble into a LangObj without writing it (TC-402): lets a test inspect
 * section contents, attributes and relocations directly. */
static TATUM_TEST_UNUSED bool asm_src_obj(const char *src, const LangAsmOptions *aopt, LangObj *obj) {
    LangLexOptions lex_opt;
    LangTokVec tv;
    LangModule mod;
    LangIr ir;
    TatumOptions opt;
    bool ok;

    memset(&opt, 0, sizeof opt);
    lang_lex_options_init(&lex_opt);
    if (aopt && aopt->nasm) {
        opt.syntax = TATUM_SYNTAX_NASM;
        lex_opt.nasm = 1;
    }
    if (aopt && aopt->masm) {
        opt.syntax = TATUM_SYNTAX_MASM;
        lex_opt.asm86 = 1;
        lex_opt.masm = 1;
    } else if (aopt && aopt->asm86) {
        opt.syntax = TATUM_SYNTAX_ASM86;
        lex_opt.asm86 = 1;
    }
    lang_tokvec_init(&tv);
    diag_reset();
    if (!lang_lex("<test>", src, &lex_opt, g_pool, &tv)) {
        lang_tokvec_free(&tv);
        return false;
    }
    if (!lang_parse("<test>", &tv, &mod)) {
        lang_module_free(&mod);
        lang_tokvec_free(&tv);
        return false;
    }
    lang_tokvec_free(&tv);
    lang_ir_init(&ir);
    ok = lang_exec("<test>", &mod, &opt, g_pool, &ir);
    if (ok) {
        lang_obj_init(obj);
        ok = lang_asm_assemble("<test>", &ir, aopt, g_pool, obj);
    }
    lang_ir_free(&ir);
    lang_module_free(&mod);
    return ok;
}

static TATUM_TEST_UNUSED LangObjSection *obj_find_sec(LangObj *obj, const char *name) {
    for (size_t i = 0; i < obj->n_secs; i++) {
        if (strcmp(obj->secs[i].name, name) == 0) {
            return &obj->secs[i];
        }
    }
    return NULL;
}

static uint32_t obj_rd32(const char *p) {
    return (uint32_t)(unsigned char)p[0] | ((uint32_t)(unsigned char)p[1] << 8) |
           ((uint32_t)(unsigned char)p[2] << 16) | ((uint32_t)(unsigned char)p[3] << 24);
}

static TATUM_TEST_UNUSED uint64_t obj_rd64(const char *p) {
    return (uint64_t)obj_rd32(p) | ((uint64_t)obj_rd32(p + 4) << 32);
}


#endif /* TATUM_TEST_LANG_ASM_COMMON_H */
