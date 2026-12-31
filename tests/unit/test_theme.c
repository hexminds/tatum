/*
 * Copyright (c) 2026 Hexminds Technology Co., Ltd.
 * SPDX-License-Identifier: Apache-2.0
 */

/* 终端配色模块的单测（ADR-0103 / TC-142）。
 *
 * 覆盖：默认角色表、角色名双向映射、扁平 JSONC 的接受与拒绝路径、
 * `--show-colors` 的往返可读性、显示级分类器的分段角色。
 *
 * 分类器按「段 + SGR」断言：它是显示级近似，断言的是**本实现**的
 * 确定行为，不是语言语义——语义由汇编器的单测负责。 */

#include "test.h"

#include "lang_vocab.h"
#include "theme.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* 把一次 theme_text 渲染进缓冲区（tmpfile 在 Windows/POSIX 都在）。 */
static size_t render(const TatumTheme *t, TatumTextMode mode, const char *text, char *out,
                     size_t cap) {
    FILE *f = tmpfile();
    size_t n;

    if (!f) {
        out[0] = '\0';
        return 0;
    }
    theme_text(f, t, 1, mode, text);
    rewind(f);
    n = fread(out, 1, cap - 1, f);
    out[n] = '\0';
    fclose(f);
    return n;
}

/* 把 theme_print 的输出读回字符串。 */
static size_t print_theme(const TatumTheme *t, char *out, size_t cap) {
    FILE *f = tmpfile();
    size_t n;

    if (!f) {
        out[0] = '\0';
        return 0;
    }
    theme_print(f, t);
    rewind(f);
    n = fread(out, 1, cap - 1, f);
    out[n] = '\0';
    fclose(f);
    return n;
}

/* ---------------------------------------------------------------- 角色表 */

static void defaults_are_complete(void) {
    TatumTheme t;

    theme_defaults(&t);
    CHECK_I64(TATUM_ROLE_COUNT, 18);
    CHECK(t.mode == TATUM_COLOR_AUTO);
    CHECK_I64(t.mode_from_file, 0);
    CHECK_I64(t.tab_width, 4);
    CHECK_I64(t.tab_from_file, 0);
    CHECK_STR(t.style[TATUM_ROLE_PROMPT], "1;32");
    CHECK_STR(t.style[TATUM_ROLE_ADDRESS], "90");
    CHECK_STR(t.style[TATUM_ROLE_BYTES], ""); /* 默认不着色 */
    CHECK_STR(t.style[TATUM_ROLE_ASCII], "90");
    CHECK_STR(t.style[TATUM_ROLE_MNEMONIC], "1;94");
    CHECK_STR(t.style[TATUM_ROLE_REGISTER], "36");
    CHECK_STR(t.style[TATUM_ROLE_IMMEDIATE], "35");
    CHECK_STR(t.style[TATUM_ROLE_KEYWORD], "1;34");
    CHECK_STR(t.style[TATUM_ROLE_LABEL], "33");
    CHECK_STR(t.style[TATUM_ROLE_STRING], "32");
    CHECK_STR(t.style[TATUM_ROLE_COMMENT], "2");
    CHECK_STR(t.style[TATUM_ROLE_PUNCT], "");
    CHECK_STR(t.style[TATUM_ROLE_COMMAND], "1;36");
    CHECK_STR(t.style[TATUM_ROLE_ERROR], "1;31");
    CHECK_STR(t.style[TATUM_ROLE_WARNING], "1;33");
    CHECK_STR(t.style[TATUM_ROLE_NOTE], "1;36");
    CHECK_STR(t.style[TATUM_ROLE_CODE], "2");
    /* ADR-0110：交互提示用亮黑（address 的灰），不依赖 faint 是否生效。 */
    CHECK_STR(t.style[TATUM_ROLE_HINT], "90");
}

static void role_names_roundtrip(void) {
    for (int r = 0; r < TATUM_ROLE_COUNT; r++) {
        const char *name = theme_role_name((TatumRole)r);
        CHECK(name[0] != '\0');
        CHECK_I64(theme_role_from_name(name), r);
    }
    CHECK_I64(theme_role_from_name("nope"), -1);
    CHECK_I64(theme_role_from_name("Prompt"), -1); /* 键名大小写敏感 */
}

static void mode_names_roundtrip(void) {
    CHECK_STR(theme_mode_name(TATUM_COLOR_AUTO), "auto");
    CHECK_STR(theme_mode_name(TATUM_COLOR_ALWAYS), "always");
    CHECK_STR(theme_mode_name(TATUM_COLOR_NEVER), "never");
    CHECK_I64(theme_mode_from_name("auto"), TATUM_COLOR_AUTO);
    CHECK_I64(theme_mode_from_name("always"), TATUM_COLOR_ALWAYS);
    CHECK_I64(theme_mode_from_name("never"), TATUM_COLOR_NEVER);
    CHECK_I64(theme_mode_from_name("AUTO"), -1);
}

/* ---------------------------------------------------------------- 解析 */

static void parse_accepts_jsonc_subset(void) {
    const char *text = "/* header */\n"
                       "{\n"
                       "  // line comment\n"
                       "  \"color\": \"always\",\n"
                       "  \"register\": \"36;1\",\n"
                       "  \"immediate\": \"38;5;214\",\n"
                       "  \"bytes\": \"\",\n"
                       "  \"punct\": \"38;2;1;2;3\",\n" /* 真彩色：仍是 SGR 参数 */
                       "}\n";
    TatumTheme t;
    ThemeError err;
    ThemeStatus st = theme_parse_text(text, &t, &err);

    CHECK(st == THEME_OK);
    if (st != THEME_OK) {
        fprintf(stderr, "  parse failed at %d: %s\n", err.line, err.message);
        return;
    }
    CHECK(t.mode == TATUM_COLOR_ALWAYS);
    CHECK_I64(t.mode_from_file, 1);
    CHECK_STR(t.style[TATUM_ROLE_REGISTER], "36;1");
    CHECK_STR(t.style[TATUM_ROLE_IMMEDIATE], "38;5;214");
    CHECK_STR(t.style[TATUM_ROLE_BYTES], "");
    CHECK_STR(t.style[TATUM_ROLE_PUNCT], "38;2;1;2;3");
    /* 未出现的角色仍用默认值 */
    CHECK_STR(t.style[TATUM_ROLE_MNEMONIC], "1;94");
}

static void parse_accepts_bom_and_trailing_comma(void) {
    const char *text = "\xEF\xBB\xBF{\n  \"label\": \"33\",\n}\n";
    TatumTheme t;
    ThemeError err;

    CHECK(theme_parse_text(text, &t, &err) == THEME_OK);
    CHECK_STR(t.style[TATUM_ROLE_LABEL], "33");

    /* 空对象：全是默认值 */
    CHECK(theme_parse_text("{}", &t, &err) == THEME_OK);
    CHECK_STR(t.style[TATUM_ROLE_PROMPT], "1;32");
    CHECK_I64(t.mode_from_file, 0);
}

static void parse_rejects_unknown_key(void) {
    TatumTheme t;
    ThemeError err;

    CHECK(theme_parse_text("{\n  \"registr\": \"36\"\n}", &t, &err) == THEME_ERROR);
    CHECK_I64(err.line, 2);
    CHECK(strstr(err.message, "unknown theme key") != NULL);
}

static void parse_rejects_duplicate_key(void) {
    TatumTheme t;
    ThemeError err;

    CHECK(theme_parse_text("{\"label\": \"33\", \"label\": \"32\"}", &t, &err) == THEME_ERROR);
    CHECK(strstr(err.message, "duplicate theme key") != NULL);
}

static void parse_rejects_bad_mode(void) {
    TatumTheme t;
    ThemeError err;

    CHECK(theme_parse_text("{\"color\": \"sometimes\"}", &t, &err) == THEME_ERROR);
    CHECK(strstr(err.message, "invalid color mode") != NULL);
}

static void parse_rejects_bad_sgr(void) {
    static const char *const bad[] = {
        "{\"label\": \"33;\"}",         /* 尾分号 */
        "{\"label\": \";33\"}",         /* 首分号 */
        "{\"label\": \"3;;3\"}",        /* 双分号 */
        "{\"label\": \"3a\"}",          /* 非数字 */
        "{\"label\": \"\\u001b[31m\"}", /* 反斜杠：拒绝转义 */
        "{\"label\": \""
        "1234567890123456789012345678901\"}", /* 31 位：允许 */
        "{\"label\": \""
        "12345678901234567890123456789012\"}", /* 32 位：超长 */
    };
    TatumTheme t;
    ThemeError err;

    for (size_t i = 0; i < 5; i++) {
        ThemeStatus st = theme_parse_text(bad[i], &t, &err);
        CHECK(st == THEME_ERROR);
    }
    /* 31 个字符合法、32 个字符超限（THEME_STYLE_MAX - 1 = 31） */
    CHECK(theme_parse_text(bad[5], &t, &err) == THEME_OK);
    CHECK(theme_parse_text(bad[6], &t, &err) == THEME_ERROR);
}

static void parse_rejects_non_string_value(void) {
    TatumTheme t;
    ThemeError err;

    CHECK(theme_parse_text("{\"label\": 33}", &t, &err) == THEME_ERROR);
    CHECK(theme_parse_text("{\"label\": \"33\"", &t, &err) == THEME_ERROR);
    CHECK(theme_parse_text("{\"label\": \"33\"} tail", &t, &err) == THEME_ERROR);
    CHECK(theme_parse_text("[]", &t, &err) == THEME_ERROR);
}

/* ---------------------------------------------------------------- 往返 */

static void parse_tab_key(void) {
    TatumTheme t;
    ThemeError err;

    /* 裸整数：1..16 接受，记下来源。 */
    CHECK(theme_parse_text("{\"tab\": 8}", &t, &err) == THEME_OK);
    CHECK_I64(t.tab_width, 8);
    CHECK_I64(t.tab_from_file, 1);
    CHECK(theme_parse_text("{\"tab\": 1}", &t, &err) == THEME_OK);
    CHECK_I64(t.tab_width, 1);
    CHECK(theme_parse_text("{\"tab\": 16}", &t, &err) == THEME_OK);
    CHECK_I64(t.tab_width, 16);

    /* 未出现时是默认值 4。 */
    CHECK(theme_parse_text("{}", &t, &err) == THEME_OK);
    CHECK_I64(t.tab_width, 4);
    CHECK_I64(t.tab_from_file, 0);

    /* 越界、写成字符串、重复、半截数字都要拒收。 */
    CHECK(theme_parse_text("{\"tab\": 0}", &t, &err) == THEME_ERROR);
    CHECK(err.line == 1);
    CHECK(theme_parse_text("{\"tab\": 17}", &t, &err) == THEME_ERROR);
    CHECK(theme_parse_text("{\"tab\": \"8\"}", &t, &err) == THEME_ERROR);
    CHECK(strstr(err.message, "number") != NULL);
    CHECK(theme_parse_text("{\"tab\": 4, \"tab\": 8}", &t, &err) == THEME_ERROR);
    CHECK(strstr(err.message, "duplicate") != NULL);
    CHECK(theme_parse_text("{\"tab\": 4x}", &t, &err) == THEME_ERROR);
    CHECK(theme_parse_text("{\"tab\": }", &t, &err) == THEME_ERROR);
    /* 角色键不允许裸整数（只有 `tab` 是数值键）。 */
    CHECK(theme_parse_text("{\"label\": 33}", &t, &err) == THEME_ERROR);
    CHECK(strstr(err.message, "quoted string") != NULL);
}

static void print_output_can_be_reparsed(void) {
    TatumTheme a;
    TatumTheme b;
    ThemeError err;
    char text[4096];

    theme_defaults(&a);
    memcpy(a.style[TATUM_ROLE_REGISTER], "38;5;45", sizeof "38;5;45");
    a.mode = TATUM_COLOR_NEVER;
    a.mode_from_file = 1;
    a.tab_width = 8;
    a.tab_from_file = 1;

    CHECK(print_theme(&a, text, sizeof text) > 0);
    CHECK(strstr(text, "\"tab\": 8") != NULL);
    CHECK(theme_parse_text(text, &b, &err) == THEME_OK);
    CHECK(b.mode == TATUM_COLOR_NEVER);
    CHECK_I64(b.mode_from_file, 1);
    CHECK_I64(b.tab_width, 8);
    CHECK_I64(b.tab_from_file, 1);
    for (int r = 0; r < TATUM_ROLE_COUNT; r++) {
        CHECK_STR(b.style[r], a.style[r]);
    }
}

/* ---------------------------------------------------------------- 分类器 */

static void classify_disasm_line(void) {
    TatumTheme t;
    char out[1024];

    theme_defaults(&t);
    render(&t, TATUM_TEXT_DISASM, "mov eax, 0x3c", out, sizeof out);
    CHECK_STR(out, "\x1b[1;94mmov\x1b[0m \x1b[36meax\x1b[0m, "
                   "\x1b[35m0x3c\x1b[0m");
}

static void classify_source_line(void) {
    TatumTheme t;
    char out[2048];

    theme_defaults(&t);

    /* 标签定义 + 助记符 + 寄存器 + 立即数 */
    render(&t, TATUM_TEXT_SOURCE, "start: mov ax, 1", out, sizeof out);
    CHECK_STR(out, "\x1b[33mstart\x1b[0m: \x1b[1;94mmov\x1b[0m "
                   "\x1b[36max\x1b[0m, \x1b[35m1\x1b[0m");

    /* 段寄存器后随 ':' 仍是寄存器，不是标签定义 */
    render(&t, TATUM_TEXT_SOURCE, "es:", out, sizeof out);
    CHECK_STR(out, "\x1b[36mes\x1b[0m:");

    /* 数据伪指令按关键字、字符串单独着色 */
    render(&t, TATUM_TEXT_SOURCE, "db \"Hi\"", out, sizeof out);
    CHECK_STR(out, "\x1b[1;34mdb\x1b[0m \x1b[32m\"Hi\"\x1b[0m");

    /* 行注释到行尾整体是 comment */
    render(&t, TATUM_TEXT_SOURCE, "nop // why", out, sizeof out);
    CHECK_STR(out, "\x1b[1;94mnop\x1b[0m \x1b[2m// why\x1b[0m");

    /* `;` 在源码里是语句分隔符：不着色为注释，且其后重置「语句首」 */
    render(&t, TATUM_TEXT_SOURCE, "nop;ret", out, sizeof out);
    CHECK_STR(out, "\x1b[1;94mnop\x1b[0m;\x1b[1;94mret\x1b[0m");

    /* rep 前缀不消耗「语句首」 */
    render(&t, TATUM_TEXT_SOURCE, "rep movsb", out, sizeof out);
    CHECK_STR(out, "\x1b[1;94mrep\x1b[0m \x1b[1;94mmovsb\x1b[0m");

    /* 元前缀与其后的词整体是关键字 */
    render(&t, TATUM_TEXT_SOURCE, "#include \"x\"", out, sizeof out);
    CHECK_STR(out, "\x1b[1;34m#include\x1b[0m \x1b[32m\"x\"\x1b[0m");

    /* 局部标签 */
    render(&t, TATUM_TEXT_SOURCE, ".loop:", out, sizeof out);
    CHECK_STR(out, "\x1b[33m.loop\x1b[0m:");
}

/* TC-419: the vocabulary leaf module keeps the same syntax-highlight roles
 * for registers, segment registers and mnemonics (including source-level
 * alias mnemonics) as before the move. */
static void classify_vocab_names(void) {
    TatumTheme t;
    char out[2048];

    theme_defaults(&t);

    /* Segment register followed by ':' stays a register, not a label. */
    render(&t, TATUM_TEXT_SOURCE, "fs:", out, sizeof out);
    CHECK_STR(out, "\x1b[36mfs\x1b[0m:");

    /* A register name after a mnemonic is classified as a register. */
    render(&t, TATUM_TEXT_SOURCE, "mov rax, r8", out, sizeof out);
    CHECK_STR(out, "\x1b[1;94mmov\x1b[0m \x1b[36mrax\x1b[0m, \x1b[36mr8\x1b[0m");

    /* Alias mnemonics are still classified as mnemonics at statement start. */
    render(&t, TATUM_TEXT_SOURCE, "movsxb rax, [rbx]", out, sizeof out);
    CHECK_STR(out, "\x1b[1;94mmovsxb\x1b[0m \x1b[36mrax\x1b[0m, "
                   "[\x1b[36mrbx\x1b[0m]");
    render(&t, TATUM_TEXT_SOURCE, "vfmadd312ps xmm0, xmm1, xmm2", out, sizeof out);
    CHECK_STR(out, "\x1b[1;94mvfmadd312ps\x1b[0m \x1b[36mxmm0\x1b[0m, "
                   "\x1b[36mxmm1\x1b[0m, \x1b[36mxmm2\x1b[0m");
}

static void classify_disasm_comment_suffix(void) {
    TatumTheme t;
    char out[1024];

    theme_defaults(&t);
    /* 反汇编模式：`;` 起到行尾是注释（`; rip-rel`） */
    render(&t, TATUM_TEXT_DISASM, "mov rax, [rip+8]  ; rip-rel", out, sizeof out);
    CHECK(strstr(out, "\x1b[2m; rip-rel\x1b[0m") != NULL);
}

static void disabled_path_writes_plain_text(void) {
    TatumTheme t;
    char out[1024];
    FILE *f;

    theme_defaults(&t);
    f = tmpfile();
    CHECK(f != NULL);
    if (!f) {
        return;
    }
    theme_text(f, &t, 0, TATUM_TEXT_SOURCE, "mov eax, 1 // x");
    rewind(f);
    {
        size_t n = fread(out, 1, sizeof out - 1, f);
        out[n] = '\0';
    }
    fclose(f);
    CHECK_STR(out, "mov eax, 1 // x");
    CHECK(strchr(out, 0x1b) == NULL);
}

static void primitive_is_noop_when_disabled(void) {
    TatumTheme t;
    FILE *f;
    char out[64];

    theme_defaults(&t);
    f = tmpfile();
    CHECK(f != NULL);
    if (!f) {
        return;
    }
    theme_begin(f, &t, TATUM_ROLE_ERROR, 0);
    fputs("x", f);
    theme_end(f, &t, TATUM_ROLE_ERROR, 0);
    rewind(f);
    {
        size_t n = fread(out, 1, sizeof out - 1, f);
        out[n] = '\0';
    }
    fclose(f);
    CHECK_STR(out, "x");

    /* 样式为空时即使开启也不写 ESC（bytes 默认空） */
    f = tmpfile();
    CHECK(f != NULL);
    if (!f) {
        return;
    }
    theme_begin(f, &t, TATUM_ROLE_BYTES, 1);
    fputs("y", f);
    theme_end(f, &t, TATUM_ROLE_BYTES, 1);
    rewind(f);
    {
        size_t n = fread(out, 1, sizeof out - 1, f);
        out[n] = '\0';
    }
    fclose(f);
    CHECK_STR(out, "y");
}

static void vocab_binary_lookup(void) {
    static const struct {
        const char *lo;
        const char *mixed;
        int width;
        unsigned char opc;
        bool cond;
    } str_cases[] = {
        {"cmpsb", "CmPsB", 1, 0xA6, true},  {"cmpsd", "CMPSD", 4, 0xA7, true},
        {"cmpsq", "CmpsQ", 8, 0xA7, true},  {"cmpsw", "cmpsW", 2, 0xA7, true},
        {"lodsb", "LODSB", 1, 0xAC, false}, {"lodsd", "LodsD", 4, 0xAD, false},
        {"lodsq", "lodsQ", 8, 0xAD, false}, {"lodsw", "LoDsW", 2, 0xAD, false},
        {"movsb", "MOVSB", 1, 0xA4, false}, {"movsd", "MovSd", 4, 0xA5, false},
        {"movsq", "movsQ", 8, 0xA5, false}, {"movsw", "MoVsW", 2, 0xA5, false},
        {"scasb", "SCASB", 1, 0xAE, true},  {"scasd", "ScasD", 4, 0xAF, true},
        {"scasq", "scasQ", 8, 0xAF, true},  {"scasw", "ScAsW", 2, 0xAF, true},
        {"stosb", "STOSB", 1, 0xAA, false}, {"stosd", "StosD", 4, 0xAB, false},
        {"stosq", "stosQ", 8, 0xAB, false}, {"stosw", "StOsW", 2, 0xAB, false},
    };
    for (size_t i = 0; i < sizeof str_cases / sizeof str_cases[0]; i++) {
        const StrInsnDef *a = string_lookup(str_cases[i].lo);
        const StrInsnDef *b = string_lookup(str_cases[i].mixed);
        CHECK(a != NULL && a == b);
        if (a) {
            CHECK_I64(a->width, str_cases[i].width);
            CHECK_I64(a->opc, str_cases[i].opc);
            CHECK(a->cond == str_cases[i].cond);
        }
    }
    CHECK(string_lookup(NULL) == NULL);
    CHECK(string_lookup("") == NULL);
    CHECK(string_lookup("movsbx") == NULL);
    CHECK(string_lookup("cmps") == NULL);

    /* Rename aliases: start, middle, end of sorted table + mixed case + fields. */
    static const struct {
        const char *key;
        const char *base;
        int src_w;
        int vec_w;
    } alias_cases[] = {
        {"brkpt", "int3", 0, 0},
        {"BrKpT", "int3", 0, 0},
        {"movsxb", "movsx", 1, 0},
        {"MOVZXW", "movzx", 2, 0},
        {"vfmadd321ps", "vfmadd231ps", 0, 0},
        {"VFMSUBADD312PD", "vfmsubadd132pd", 0, 0},
        {"vldqqu", "vlddqu", 0, 32},
        {"vmovntqq", "vmovntdq", 0, 32},
        {"VMOVQQU", "vmovdqu", 0, 32},
    };
    for (size_t i = 0; i < sizeof alias_cases / sizeof alias_cases[0]; i++) {
        const RenameAlias *r = rename_alias_lookup(alias_cases[i].key);
        CHECK(r != NULL);
        if (r) {
            CHECK_STR(r->base, alias_cases[i].base);
            CHECK_I64(r->src_w, alias_cases[i].src_w);
            CHECK_I64(r->vec_w, alias_cases[i].vec_w);
        }
    }
    CHECK(rename_alias_lookup(NULL) == NULL);
    CHECK(rename_alias_lookup("") == NULL);
    CHECK(rename_alias_lookup("vfmadd321psx") == NULL);
    CHECK(rename_alias_lookup("brkpts") == NULL);
}

static void run_tests(void) {
    defaults_are_complete();
    role_names_roundtrip();
    mode_names_roundtrip();
    parse_accepts_jsonc_subset();
    parse_accepts_bom_and_trailing_comma();
    parse_rejects_unknown_key();
    parse_rejects_duplicate_key();
    parse_rejects_bad_mode();
    parse_rejects_bad_sgr();
    parse_rejects_non_string_value();
    parse_tab_key();
    print_output_can_be_reparsed();
    classify_disasm_line();
    classify_source_line();
    classify_vocab_names();
    classify_disasm_comment_suffix();
    disabled_path_writes_plain_text();
    primitive_is_noop_when_disabled();
    vocab_binary_lookup();
}

TEST_MAIN()
