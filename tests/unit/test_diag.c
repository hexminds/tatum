/*
 * Copyright (c) 2026 Hexminds Technology Co., Ltd.
 * SPDX-License-Identifier: Apache-2.0
 */

#include "test.h"

#include "diag.h"
#include "tatum/tatum.h"

#include <stdio.h>

/* 捕获的诊断记录 */
typedef struct {
    int errors;
    int warnings;
    int notes;
    int missing_code; /* code == NULL 的次数：收紧 D2 后必须恒为 0 */
    int last_line;
    int last_col;
    char last_file[64];
    char last_code[16];
    char last_msg[2048];
} Capture;

static void capture_sink(void *user, int level, const char *code, const char *file, int line,
                         int col, const char *message) {
    Capture *c = (Capture *)user;
    if (level > 0) {
        c->errors++;
    } else if (level == 0) {
        c->warnings++;
    } else {
        c->notes++;
    }
    if (!code) {
        c->missing_code++;
    }
    c->last_line = line;
    c->last_col = col;
    snprintf(c->last_file, sizeof c->last_file, "%s", file ? file : "");
    snprintf(c->last_code, sizeof c->last_code, "%s", code ? code : "");
    snprintf(c->last_msg, sizeof c->last_msg, "%s", message);
}

/* 回溯钩子测试：记录触发次数并输出一条 note */
static void trace_cb(void *user) {
    int *count = (int *)user;
    (*count)++;
    diag_note_c("PP073", "t.s", 1, "trace note");
}

static void run_tests(void) {
    int trace_calls = 0;
    Capture cap = {0};
    Diag d;
    diag_init(&d, capture_sink, &cap);
    Diag *prev = diag_bind(&d);

    /* 基本上报与计数 */
    diag_error_c("AS014", "a.s", 3, "boom %d", 7);
    diag_warn_c("PP072", "b.s", 4, "careful");

    CHECK_I64(d.errors, 1);
    CHECK_I64(d.warnings, 1);
    CHECK_I64(cap.errors, 1);
    CHECK_I64(cap.warnings, 1);
    CHECK_STR(cap.last_file, "b.s");
    CHECK_I64(cap.last_line, 4);
    CHECK_STR(cap.last_msg, "careful");
    CHECK_I64(diag_error_count(), 1);

    /* diag_reset 清零计数但不解除 sink 绑定 */
    diag_reset();
    CHECK_I64(diag_error_count(), 0);
    CHECK_I64(d.errors, 0);
    CHECK_I64(d.warnings, 0);
    diag_error_c("AS014", "c.s", 5, "again");
    CHECK_STR(cap.last_msg, "again");
    CHECK_STR(cap.last_file, "c.s");

    /* 嵌套绑定：内层结束后恢复外层上下文 */
    Capture inner = {0};
    Diag d2;
    diag_init(&d2, capture_sink, &inner);
    Diag *prev2 = diag_bind(&d2);
    diag_error_c("AS014", "d.s", 6, "inner");
    CHECK_I64(d2.errors, 1);
    CHECK_I64(inner.errors, 1);
    CHECK_I64(d.errors, 1);
    diag_unbind(prev2);
    diag_error_c("AS014", "e.s", 7, "outer");
    CHECK_I64(d.errors, 2);
    CHECK_I64(inner.errors, 1);
    CHECK_STR(cap.last_msg, "outer");

    /* note 附注：经 sink 送达但不计入错误/警告 */
    diag_note_c("PP073", "n.s", 9, "detail %d", 1);
    CHECK_I64(d.errors, 2);
    CHECK_I64(d.warnings, 0);
    CHECK_I64(cap.notes, 1);
    CHECK_STR(cap.last_msg, "detail 1");
    CHECK_STR(cap.last_file, "n.s");
    CHECK_I64(cap.last_line, 9);

    /* 回溯钩子：错误后触发一次（钩子内的 note 不再触发钩子） */
    diag_set_trace(trace_cb, &trace_calls);
    diag_error_c("AS014", "h.s", 11, "with trace");
    CHECK_I64(trace_calls, 1);
    CHECK_I64(cap.notes, 2);
    CHECK_STR(cap.last_msg, "trace note");
    CHECK_I64(d.errors, 3);
    diag_note_c("PP073", "n2.s", 12, "no trigger");
    CHECK_I64(trace_calls, 1);
    CHECK_I64(cap.notes, 3);

    /* 清除钩子后不再触发 */
    diag_set_trace(NULL, NULL);
    diag_error_c("AS014", "i.s", 13, "no trace");
    CHECK_I64(trace_calls, 1);
    CHECK_I64(d.errors, 4);
    CHECK_STR(cap.last_msg, "no trace");

    /* 带列号的诊断：sink 收到 col 并计入错误 */
    diag_error_c_at("AS014", "j.s", 14, 7, "at column");
    CHECK_I64(cap.last_col, 7);
    CHECK_STR(cap.last_file, "j.s");
    CHECK_I64(cap.last_line, 14);
    CHECK_I64(d.errors, 5);
    /* 码是必需契约（ADR-0056 D9）：位置参数不影响码的送达 */
    CHECK_STR(cap.last_code, "AS014");

    /* 稳定错误码（ADR-0056 D1/D4）：码与消息分开送达，互不污染 */
    diag_error_c("CL005", "k.s", 15, "duplicate %s", "option");
    CHECK_STR(cap.last_code, "CL005");
    CHECK_STR(cap.last_msg, "duplicate option");
    CHECK_STR(cap.last_file, "k.s");
    CHECK_I64(cap.last_line, 15);
    CHECK_I64(cap.last_col, 0);
    CHECK_I64(d.errors, 6);

    diag_warn_c_at("IO002", "k.s", 16, 3, "warn with code");
    CHECK_STR(cap.last_code, "IO002");
    CHECK_STR(cap.last_msg, "warn with code");
    CHECK_I64(cap.last_col, 3);
    CHECK_I64(d.warnings, 1);

    /* 工具级诊断：无文件上下文，码照常送达 */
    diag_tool_error_c("CL008", "no input file");
    CHECK_STR(cap.last_code, "CL008");
    CHECK_STR(cap.last_file, "");
    CHECK_STR(cap.last_msg, "no input file");
    CHECK_I64(cap.last_line, 0);
    CHECK_I64(d.errors, 7);

    /* 分级常量是公开契约（ADR-0056 D3），内部别名必须与之一致 */
    CHECK_I64(DIAG_NOTE, TATUM_DIAG_NOTE);
    CHECK_I64(DIAG_WARNING, TATUM_DIAG_WARNING);
    CHECK_I64(DIAG_ERROR, TATUM_DIAG_ERROR);

    /* 端到端：tatum_run_stream 通过 TatumOptions.diag_sink 上报，
     * 返回后恢复调用方的诊断上下文 */
    FILE *in = tmpfile();
    CHECK(in != NULL);
    if (in) {
        fputs("%error boom\n", in);
        rewind(in);

        Capture run_cap = {0};
        TatumOptions opt;
        tatum_options_init(&opt);
        opt.preproc.prefix = '%';
        opt.syntax = TATUM_SYNTAX_NASM;
        opt.mode = TATUM_MODE_PREPROCESS;
        opt.diag.sink = capture_sink;
        opt.diag.user = &run_cap;

        const char *out_name = "test_diag_output.txt";
        int rc = tatum_run_stream(in, "input.s", out_name, &opt);
        fclose(in);
        remove(out_name);
        remove("test_diag_output.txt.tmp");

        CHECK_I64(rc, 1);
        CHECK_I64(run_cap.errors, 1);
        CHECK_I64(run_cap.warnings, 0);
        CHECK_I64(run_cap.notes, 0); /* 顶层 %error 不在宏内：无附注 */
        CHECK_STR(run_cap.last_file, "input.s");
        CHECK_I64(run_cap.last_line, 1);
        CHECK_I64(run_cap.last_col, 1);
        CHECK_STR(run_cap.last_msg, "boom");

        /* 运行结束后回到外层上下文 */
        diag_error_c("AS014", "f.s", 8, "restored");
        CHECK_I64(d.errors, 8);
        CHECK_STR(cap.last_msg, "restored");
        CHECK_I64(run_cap.errors, 1);
    }

    /* 公共 API 的警告提升（ADR-0100 D5 / TC-137）：命令行之外，库调用方
     * 用 TatumOptions.warn_error 与 warn_error_specs 也能改级别。 */
    {
        const char *warn_src = "%warning hello\n";
        const char *demote[] = {"-PP072"};

        FILE *w = tmpfile();
        CHECK(w != NULL);
        if (w) {
            fputs(warn_src, w);
            rewind(w);
            Capture wc = {0};
            TatumOptions wo;
            tatum_options_init(&wo);
            wo.preproc.prefix = '%';
            wo.syntax = TATUM_SYNTAX_NASM;
            wo.mode = TATUM_MODE_PREPROCESS;
            wo.diag.warn_error = 1;
            wo.diag.sink = capture_sink;
            wo.diag.user = &wc;
            int wrc = tatum_run_stream(w, "warn.s", "test_warn_output.txt", &wo);
            fclose(w);
            remove("test_warn_output.txt");
            remove("test_warn_output.txt.tmp");
            CHECK_I64(wrc, 1);
            CHECK_I64(wc.errors, 1);
            CHECK_I64(wc.warnings, 0);
            CHECK_STR(wc.last_code, "PP072");
        }

        FILE *wd = tmpfile();
        CHECK(wd != NULL);
        if (wd) {
            fputs(warn_src, wd);
            rewind(wd);
            Capture dc = {0};
            TatumOptions dop;
            tatum_options_init(&dop);
            dop.preproc.prefix = '%';
            dop.syntax = TATUM_SYNTAX_NASM;
            dop.mode = TATUM_MODE_PREPROCESS;
            dop.diag.warn_error = 1;
            dop.diag.warn_error_specs = demote;
            dop.diag.n_warn_error_specs = 1;
            dop.diag.sink = capture_sink;
            dop.diag.user = &dc;
            int drc = tatum_run_stream(wd, "warn.s", "test_warn_output2.txt", &dop);
            fclose(wd);
            remove("test_warn_output2.txt");
            remove("test_warn_output2.txt.tmp");
            CHECK_I64(drc, 0);
            CHECK_I64(dc.errors, 0);
            CHECK_I64(dc.warnings, 1);
        }
    }

    /* 超过 1024 字节的消息完整上报（堆缓冲路径） */
    char longmsg[1300];
    memset(longmsg, 'x', sizeof longmsg - 1);
    longmsg[sizeof longmsg - 1] = '\0';
    diag_error_c("AS014", "long.s", 10, "%s", longmsg);
    CHECK_I64((int)strlen(cap.last_msg), 1299);
    CHECK_STR(cap.last_file, "long.s");
    CHECK_I64(cap.last_line, 10);

    /* 错误上限（ADR-0039 D6）：达到上限后仍计数，但不再输出，并补一条
     * 终止说明；diag_reset 复位输出开关，但上限本身属于配置。 */
    {
        Capture lim = {0};
        Diag ld;
        diag_init(&ld, capture_sink, &lim);
        diag_set_max_errors(&ld, 2);
        Diag *limit_prev = diag_bind(&ld);

        diag_error_c("AS014", "l.s", 1, "e1");
        diag_error_c("AS014", "l.s", 2, "e2");
        CHECK_I64(lim.errors, 2);
        CHECK(diag_over_limit() == 0);

        diag_error_c("AS014", "l.s", 3, "e3"); /* 第 3 条：改报终止说明 */
        CHECK_I64(lim.errors, 3);
        CHECK_STR(lim.last_msg, "too many errors (limit 2), stopping");
        CHECK_STR(lim.last_code, "CL016"); /* 终止说明也带码（D9） */
        CHECK(diag_over_limit() != 0);

        diag_error_c("AS014", "l.s", 4, "e4"); /* 之后只计数、不输出 */
        CHECK_I64(lim.errors, 3);
        CHECK_I64(diag_error_count(), 4);

        diag_reset();
        CHECK(diag_over_limit() == 0); /* 计数复位后重新开始输出 */
        CHECK_I64(diag_error_count(), 0);

        diag_set_max_errors(&ld, 0); /* 0 = 不限制 */
        diag_error_c("AS014", "l.s", 5, "e5");
        CHECK_I64(diag_error_count(), 1);
        CHECK(diag_over_limit() == 0);

        diag_unbind(limit_prev);
        CHECK_I64(lim.missing_code, 0);
    }

    /* 按码抑制（ADR-0057）：只作用于 warning/note，被抑制即完全丢弃；
     * error 码拒绝抑制（返回 IS_ERROR，调用方据此报 CL017）。 */
    {
        Capture sc = {0};
        Diag sd;
        diag_init(&sd, capture_sink, &sc);
        CHECK_I64(diag_add_suppress(&sd, "PP073"), DIAG_SUPPRESS_OK);
        CHECK_I64(diag_add_suppress(&sd, "PP073"), DIAG_SUPPRESS_OK); /* 幂等 */
        CHECK_I64(diag_add_suppress(&sd, "AS014"), DIAG_SUPPRESS_IS_ERROR);
        CHECK_I64(diag_add_suppress(&sd, "ZZ999"), DIAG_SUPPRESS_BAD_SPEC);
        CHECK_I64(diag_add_suppress(&sd, "as014"), DIAG_SUPPRESS_BAD_SPEC);
        CHECK_I64(diag_add_suppress(&sd, "P"), DIAG_SUPPRESS_BAD_SPEC);
        CHECK_I64(diag_add_suppress(&sd, "PP"), DIAG_SUPPRESS_OK);
        CHECK_I64(sd.n_suppress, 2);

        Diag *sp = diag_bind(&sd);
        diag_note_c("PP073", "s.s", 1, "note dropped");
        diag_warn_c("PP072", "s.s", 2, "warn dropped by prefix");
        diag_error_c("AS014", "s.s", 3, "error kept");
        CHECK_I64(sc.notes, 0);
        CHECK_I64(sc.warnings, 0);
        CHECK_I64(sc.errors, 1);
        CHECK_STR(sc.last_msg, "error kept");
        CHECK_I64(sd.suppressed, 2); /* 两条被丢弃 */
        CHECK_I64(sd.warnings, 0);

        /* 抑制统计（ADR-0059 D4）：按**命中的码**分档，顺序为首次命中 */
        CHECK_I64(sd.n_supp_slot, 2);
        CHECK_STR(sd.supp_slot[0].code, "PP073");
        CHECK_I64(sd.supp_slot[0].n, 1);
        CHECK_STR(sd.supp_slot[1].code, "PP072");
        CHECK_I64(sd.supp_slot[1].n, 1);
        diag_report_suppressed();
        CHECK_I64(sc.notes, 1);
        CHECK_STR(sc.last_code, "CL020");
        CHECK_STR(sc.last_msg, "suppressed 2 diagnostics: PP073 x1, PP072 x1");
        diag_unbind(sp);
    }

    /* 抑制统计（ADR-0059 D2/D3）：单数形态；且汇总行**绕过抑制表**——
     * 抑制了 CL 前缀也照发，否则「自查」会被「抑制」关掉。 */
    {
        Capture sc = {0};
        Diag sd;
        diag_init(&sd, capture_sink, &sc);
        CHECK_I64(diag_add_suppress(&sd, "CL"), DIAG_SUPPRESS_OK);
        Diag *sp = diag_bind(&sd);
        diag_warn_c("CL020", NULL, 0, "a warning that happens to use CL020");
        CHECK_I64(sd.suppressed, 1);
        CHECK_I64(sc.warnings, 0);
        diag_report_suppressed();
        CHECK_I64(sc.notes, 1);
        CHECK_STR(sc.last_code, "CL020");
        CHECK_STR(sc.last_msg, "suppressed 1 diagnostic: CL020 x1");
        diag_unbind(sp);
    }

    /* 抑制统计（ADR-0059 D4）：不同码超过槽位数时总数仍正确，
     * 汇总末尾标 +N more codes。 */
    {
        Capture sc = {0};
        Diag sd;
        diag_init(&sd, capture_sink, &sc);
        CHECK_I64(diag_add_suppress(&sd, "PP"), DIAG_SUPPRESS_OK);
        Diag *sp = diag_bind(&sd);
        char code[8];
        for (int i = 1; i <= 40; i++) {
            snprintf(code, sizeof code, "PP%03d", i);
            diag_warn_c(code, "o.s", i, "dropped");
        }
        CHECK_I64(sd.suppressed, 40);
        CHECK_I64(sd.n_supp_slot, DIAG_SUPPRESS_SLOTS);
        CHECK_I64(sd.supp_overflow, 40 - DIAG_SUPPRESS_SLOTS);
        diag_report_suppressed();
        CHECK_STR(sc.last_code, "CL020");
        CHECK_I64(sc.notes, 1);
        CHECK(strstr(sc.last_msg, "suppressed 40 diagnostics: PP001 x1") != NULL);
        CHECK(strstr(sc.last_msg, ", +8 more codes") != NULL);
        diag_unbind(sp);
    }

    /* 没有丢弃过任何诊断时汇总整行不出现（ADR-0059 D2）。 */
    {
        Capture sc = {0};
        Diag sd;
        diag_init(&sd, capture_sink, &sc);
        Diag *sp = diag_bind(&sd);
        diag_warn_c("PP072", "n.s", 1, "not suppressed");
        diag_report_suppressed();
        CHECK_I64(sc.notes, 0);
        CHECK_I64(sc.warnings, 1);
        diag_unbind(sp);
    }

    /* ADR-0269 / TC-444: TatumOptions struct_size ABI guard tests. */
    {
        TatumOptions init_opt;
        tatum_options_init(&init_opt);
        CHECK_I64((long long)init_opt.struct_size, (long long)sizeof(TatumOptions));
        CHECK_I64(init_opt.output.emit_doc, -1);

        /* 1. Oversized struct_size (> sizeof(TatumOptions)) is rejected with CL011. */
        FILE *f = tmpfile();
        CHECK(f != NULL);
        if (f) {
            fputs("nop\n", f);
            rewind(f);
            TatumOptions bad_opt;
            tatum_options_init(&bad_opt);
            bad_opt.struct_size = sizeof(TatumOptions) + 8;
            int brc = tatum_run_stream(f, "abi.asm", "test_abi_out.bin", &bad_opt);
            fclose(f);
            remove("test_abi_out.bin");
            CHECK_I64(brc, 1);
            CHECK_STR(cap.last_code, "CL011");
        }

        /* 2. Smaller older struct_size (prefix only) succeeds with zeroed trailing fields. */
        FILE *f2 = tmpfile();
        CHECK(f2 != NULL);
        if (f2) {
            fputs("bits 64\nnop\n", f2);
            rewind(f2);
            TatumOptions old_opt;
            tatum_options_init(&old_opt);
            old_opt.struct_size = offsetof(TatumOptions, diag);
            int orc = tatum_run_stream(f2, "abi_old.asm", "test_abi_old.bin", &old_opt);
            fclose(f2);
            remove("test_abi_old.bin");
            CHECK_I64(orc, 0);
        }
    }

    /* 整轮下来没有任何一条诊断以 NULL 码送出（ADR-0056 D9） */
    CHECK_I64(cap.missing_code, 0);
    diag_unbind(prev);
}

TEST_MAIN()
