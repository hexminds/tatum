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

static void run_tests(void) {
    test_bin_writer_concat();
    test_bin_writer_empty();
}
