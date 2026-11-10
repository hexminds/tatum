/* 目标对象中间表示与 bin/elf64 writer 单元测试。
 * 直接构建 IR 或经 lex -> parse -> exec -> assemble 全链路。 */

#include "test.h"

#include "diag.h"
#include "lang_asm.h"
#include "lang_ast.h"
#include "lang_exec.h"
#include "lang_ir.h"
#include "lang_lexer.h"
#include "lang_obj.h"
#include "lang_parser.h"
#include "strutil.h"

#include <string.h>

static Diag g_diag;

static void quiet_sink(void *user, int level, const char *file, int line,
                       int col, const char *message) {
    (void)user; (void)level; (void)file; (void)line; (void)col; (void)message;
}

static void run_tests(void);

int main(void) {
    memset(&g_diag, 0, sizeof g_diag);
    g_diag.sink = quiet_sink;
    diag_bind(&g_diag);
    run_tests();
    if (g_failures) {
        fprintf(stderr, "%d of %d checks failed\n", g_failures, g_checks);
        return 1;
    }
    printf("%d checks passed\n", g_checks);
    return 0;
}

static void test_bin_writer_concat(void) {
    LangObj obj;
    lang_obj_init(&obj);
    int s0 = lang_obj_add_section(&obj, ".text");
    int s1 = lang_obj_add_section(&obj, ".data");
    CHECK_I64(s0, 0);
    CHECK_I64(s1, 1);
    sbuf_putn(&obj.secs[s0].bytes, "\x90\x90", 2);
    sbuf_putn(&obj.secs[s1].bytes, "\x41\x42", 2);

    SBuf out;
    sbuf_init(&out);
    lang_obj_write_bin(&obj, &out);
    CHECK_I64(out.len, 4);
    CHECK(memcmp(out.data, "\x90\x90\x41\x42", 4) == 0);
    sbuf_free(&out);
    lang_obj_free(&obj);
}

static void test_bin_writer_empty(void) {
    LangObj obj;
    lang_obj_init(&obj);
    SBuf out;
    sbuf_init(&out);
    lang_obj_write_bin(&obj, &out);
    CHECK_I64(out.len, 0);
    sbuf_free(&out);
    lang_obj_free(&obj); /* 空对象释放不崩溃 */
    CHECK(1);
}

/* ---------- 全链路 harness：lex -> parse -> exec -> assemble ---------- */

/* 汇编源码为 LangObj；aopt 为 NULL 时默认 bin。 */
static bool asm_obj_opt(const char *src, const LangAsmOptions *aopt,
                        LangObj *obj) {
    LangLexOptions lex_opt;
    LangTokVec     tv;
    LangModule     mod;
    LangIr         ir;
    TatumOptions   opt;
    bool           ok;

    memset(&opt, 0, sizeof opt);
    lang_obj_init(obj);
    lang_lex_options_init(&lex_opt);
    lang_tokvec_init(&tv);
    diag_reset();
    if (!lang_lex("<test>", src, &lex_opt, &tv)) {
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
    ok = lang_exec("<test>", &mod, &opt, &ir);
    if (ok) {
        ok = lang_asm_assemble("<test>", &ir, aopt, obj);
    }
    lang_ir_free(&ir);
    lang_module_free(&mod);
    return ok;
}

static bool asm_obj(const char *src, LangObj *obj) {
    LangAsmOptions aopt;
    memset(&aopt, 0, sizeof aopt);
    return asm_obj_opt(src, &aopt, obj);
}

static bool asm_obj_elf64(const char *src, LangObj *obj) {
    LangAsmOptions aopt;
    memset(&aopt, 0, sizeof aopt);
    aopt.format = LANG_FMT_ELF64;
    return asm_obj_opt(src, &aopt, obj);
}

static void elf64_ok(const char *src, LangObj *obj) {
    bool ok = asm_obj_elf64(src, obj);
    CHECK(ok);
    if (!ok) {
        fprintf(stderr, "  source:\n%s\n", src);
    }
}

static void elf64_fail(const char *src) {
    LangObj obj;
    bool ok = asm_obj_elf64(src, &obj);
    CHECK(!ok);
    if (ok) {
        fprintf(stderr, "  unexpected success:\n%s\n", src);
    }
    CHECK(diag_error_count() >= 1);
    lang_obj_free(&obj);
}

/* 按名查找符号；未找到返回 NULL。 */
static const LangObjSym *find_sym(const LangObj *obj, const char *name) {
    for (size_t i = 0; i < obj->n_syms; i++) {
        if (strcmp(obj->syms[i].name, name) == 0) {
            return &obj->syms[i];
        }
    }
    return NULL;
}

/* ---------- global/extern ---------- */

static void test_global_extern_basic(void) {
    LangObj obj;
    elf64_ok("global main\n"
             "extern ext\n"
             "section .text\n"
             "main: nop\n",
             &obj);
    const LangObjSym *m = find_sym(&obj, "main");
    CHECK(m != NULL);
    CHECK(m->global);
    CHECK(!m->section_sym);
    CHECK_I64(m->section, 0);
    CHECK_I64(m->offset, 0);
    const LangObjSym *e = find_sym(&obj, "ext");
    CHECK(e != NULL);
    CHECK(e->global);
    CHECK_I64(e->section, -1); /* SHN_UNDEF */
    lang_obj_free(&obj);
}

static void test_global_extern_errors(void) {
    /* bin 模式一律报错 */
    LangObj obj;
    bool ok = asm_obj("global x\nx: nop\n", &obj);
    CHECK(!ok);
    CHECK(diag_error_count() >= 1);
    lang_obj_free(&obj);
    ok = asm_obj("extern x\n", &obj);
    CHECK(!ok);
    lang_obj_free(&obj);

    /* global 未定义 */
    elf64_fail("global x\n");
    /* extern 与定义冲突 */
    elf64_fail("extern x\nx: nop\n");
    /* global 与 extern 冲突 */
    elf64_fail("global x\nextern x\n");
    /* 声明引用顺序无关：extern 可后置 */
    LangObj obj2;
    elf64_ok("dq 0\n"
             "extern ext\n",
             &obj2);
    lang_obj_free(&obj2);
    /* 重复声明幂等 */
    LangObj obj3;
    elf64_ok("global x\nglobal x\nextern e\nextern e\nx: nop\n", &obj3);
    CHECK_I64(obj3.n_syms, 4); /* NULL + 节符号 + x + e */
    lang_obj_free(&obj3);
    /* 局部标签归属 */
    LangObj obj4;
    elf64_ok("base:\n.l1: nop\nglobal .l1\n", &obj4);
    const LangObjSym *l = find_sym(&obj4, "base.l1");
    CHECK(l != NULL);
    CHECK(l->global);
    lang_obj_free(&obj4);
}

static void run_tests(void) {
    test_bin_writer_concat();
    test_bin_writer_empty();
    test_global_extern_basic();
    test_global_extern_errors();
}
