/*
 * Copyright (c) 2026 Hexminds Technology Co., Ltd.
 * SPDX-License-Identifier: Apache-2.0
 */

#include "test.h"

#include "config.h"

#include <stdio.h>
#include <string.h>

static char first_line_comment(const TatumConfig *cfg) {
    for (int i = 0; i < cfg->n_comments; i++) {
        if (!cfg->comments[i].is_block) {
            return cfg->comments[i].start[0];
        }
    }
    return 0;
}

/* 把 config_print 的输出读入缓冲区（未截断时以 '\0' 结尾） */
static size_t print_to_buf(const TatumConfig *cfg, char *buf, size_t cap) {
    FILE *fp = tmpfile();
    CHECK(fp != NULL);
    if (!fp) {
        return 0;
    }
    config_print(fp, cfg);
    rewind(fp);
    size_t n = fread(buf, 1, cap - 1, fp);
    fclose(fp);
    buf[n] = '\0';
    return n;
}

/* 逐字段比较两份配置（用于 config_print → config_parse_text 回读校验） */
static bool same_config(const TatumConfig *a, const TatumConfig *b) {
    if (a->n_comments != b->n_comments || a->directive_prefix != b->directive_prefix ||
        a->line_markers != b->line_markers ||
        a->comment_keep_priority != b->comment_keep_priority ||
        a->whitespace_preserve != b->whitespace_preserve || a->empty_ws_drop != b->empty_ws_drop ||
        a->comment_nesting != b->comment_nesting || a->max_depth != b->max_depth ||
        a->max_include != b->max_include || a->max_rep != b->max_rep ||
        a->read_buffer != b->read_buffer || a->max_input_bytes != b->max_input_bytes ||
        a->max_line_bytes != b->max_line_bytes || a->branch_relax != b->branch_relax ||
        a->number_overflow != b->number_overflow || a->n_suppress != b->n_suppress) {
        return false;
    }
    for (int i = 0; i < a->n_suppress; i++) {
        if (strcmp(a->suppress[i], b->suppress[i]) != 0) {
            return false;
        }
    }
    for (int i = 0; i < a->n_comments; i++) {
        const TatumComment *ca = &a->comments[i];
        const TatumComment *cb = &b->comments[i];
        if (ca->is_block != cb->is_block || ca->keep != cb->keep ||
            strcmp(ca->start, cb->start) != 0 || strcmp(ca->end, cb->end) != 0) {
            return false;
        }
    }
    return true;
}

static void expect_ok(const char *text, TatumConfig *cfg) {
    ConfigError err;
    CHECK(config_parse_text(text, cfg, &err) == CONFIG_OK);
}

static void expect_error(const char *text, int want_line, const char *want_msg) {
    TatumConfig cfg;
    ConfigError err;
    ConfigStatus st = config_parse_text(text, &cfg, &err);
    CHECK(st == CONFIG_ERROR);
    CHECK_I64(err.line, want_line);
    if (want_msg) {
        CHECK(strstr(err.message, want_msg) != NULL);
    }
}

static void run_tests(void) {
    TatumConfig cfg;
    ConfigError err;

    /* 内置默认：四种注释表示方式，冲突时不可保留注释优先 */
    config_defaults(&cfg);
    CHECK_I64(cfg.n_comments, 4);
    CHECK(first_line_comment(&cfg) == ';');
    CHECK(cfg.comments[0].is_block == 0 && cfg.comments[0].keep == 1);
    CHECK(strcmp(cfg.comments[0].start, ";") == 0);
    CHECK(cfg.comments[1].is_block == 0 && cfg.comments[1].keep == 0);
    CHECK(strcmp(cfg.comments[1].start, ";;") == 0);
    CHECK(cfg.comments[2].is_block == 1 && cfg.comments[2].keep == 1);
    CHECK(strcmp(cfg.comments[2].start, "/*") == 0);
    CHECK(strcmp(cfg.comments[2].end, "*/") == 0);
    CHECK(cfg.comments[3].is_block == 1 && cfg.comments[3].keep == 0);
    CHECK(strcmp(cfg.comments[3].start, "/**") == 0);
    CHECK(strcmp(cfg.comments[3].end, "**/") == 0);
    CHECK(cfg.directive_prefix == '%');
    CHECK_I64(cfg.line_markers, 0);
    CHECK_I64(cfg.comment_keep_priority, 0);
    CHECK_I64(cfg.whitespace_preserve, 1);
    CHECK_I64(cfg.empty_ws_drop, 0);
    CHECK_I64(cfg.comment_nesting, 0);
    CHECK_I64(cfg.max_depth, TATUM_DEFAULT_MAX_DEPTH);
    CHECK_I64(cfg.max_include, TATUM_DEFAULT_MAX_INCLUDE);
    CHECK_I64(cfg.max_rep, TATUM_DEFAULT_MAX_REP);
    CHECK_I64(cfg.branch_relax, TATUM_BRANCH_RELAX_AUTO);

    /* 空对象：全部使用默认值 */
    expect_ok("{}", &cfg);
    CHECK_I64(cfg.n_comments, 4);
    CHECK(first_line_comment(&cfg) == ';');
    CHECK(cfg.directive_prefix == '%');
    CHECK_I64(cfg.line_markers, 0);
    CHECK_I64(cfg.comment_keep_priority, 0);
    CHECK_I64(cfg.whitespace_preserve, 1);
    CHECK_I64(cfg.empty_ws_drop, 0);
    CHECK_I64(cfg.comment_nesting, 0);
    CHECK_I64(cfg.max_depth, TATUM_DEFAULT_MAX_DEPTH);
    CHECK_I64(cfg.max_include, TATUM_DEFAULT_MAX_INCLUDE);
    CHECK_I64(cfg.max_rep, TATUM_DEFAULT_MAX_REP);
    CHECK_I64(cfg.branch_relax, TATUM_BRANCH_RELAX_AUTO);

    /* 注释优先级 */
    expect_ok("{\"comment-priority\": \"keep\"}", &cfg);
    CHECK_I64(cfg.comment_keep_priority, 1);
    expect_ok("{\"comment-priority\": \"discard\"}", &cfg);
    CHECK_I64(cfg.comment_keep_priority, 0);
    expect_error("{\"comment-priority\": \"bogus\"}", 1, "invalid value of 'comment-priority'");
    expect_error("{\n  \"comment-priority\": \"keep\",\n"
                 "  \"comment-priority\": \"discard\"\n}\n",
                 3, "duplicate key 'comment-priority'");
    expect_error("{\"comment-priority\": 1}", 1, "must be a string");

    /* 空白模式：preserve（默认）/ normalize */
    expect_ok("{\"whitespace\": \"preserve\"}", &cfg);
    CHECK_I64(cfg.whitespace_preserve, 1);
    expect_ok("{\"whitespace\": \"normalize\"}", &cfg);
    CHECK_I64(cfg.whitespace_preserve, 0);
    expect_error("{\"whitespace\": \"bogus\"}", 1, "invalid value of 'whitespace'");
    expect_error("{\n  \"whitespace\": \"preserve\",\n"
                 "  \"whitespace\": \"normalize\"\n}\n",
                 3, "duplicate key 'whitespace'");
    expect_error("{\"whitespace\": 1}", 1, "must be a string");

    /* 空宏空白：keep（默认）/ drop */
    expect_ok("{\"empty-ws\": \"drop\"}", &cfg);
    CHECK_I64(cfg.empty_ws_drop, 1);
    expect_ok("{\"empty-ws\": \"keep\"}", &cfg);
    CHECK_I64(cfg.empty_ws_drop, 0);
    expect_error("{\"empty-ws\": \"bogus\"}", 1, "invalid value of 'empty-ws'");
    expect_error("{\n  \"empty-ws\": \"keep\",\n"
                 "  \"empty-ws\": \"drop\"\n}\n",
                 3, "duplicate key 'empty-ws'");
    expect_error("{\"empty-ws\": 1}", 1, "must be a string");

    /* 块注释嵌套：布尔值 */
    expect_ok("{\"comment-nesting\": true}", &cfg);
    CHECK_I64(cfg.comment_nesting, 1);
    expect_ok("{\"comment-nesting\": false}", &cfg);
    CHECK_I64(cfg.comment_nesting, 0);
    expect_error("{\"comment-nesting\": \"yes\"}", 1, "must be a boolean");
    expect_error("{\n  \"comment-nesting\": true,\n"
                 "  \"comment-nesting\": false\n}\n",
                 3, "duplicate key 'comment-nesting'");

    /* 预处理器上限：正整数，1..1000000000 */
    expect_ok("{\"max-depth\": 64, \"max-include\": 8, \"max-rep\": 100}", &cfg);
    CHECK_I64(cfg.max_depth, 64);
    CHECK_I64(cfg.max_include, 8);
    CHECK_I64(cfg.max_rep, 100);
    expect_ok("{\"max-depth\": 1000000000}", &cfg);
    CHECK_I64(cfg.max_depth, 1000000000);
    expect_error("{\"max-depth\": 0}", 1, "between 1 and");
    expect_error("{\"max-include\": -1}", 1, "must be an integer");
    expect_error("{\"max-rep\": 1.5}", 1, "must be an integer");
    expect_error("{\"max-rep\": \"100\"}", 1, "must be an integer");
    expect_error("{\"max-depth\": 1000000001}", 1, "between 1 and");
    expect_error("{\n  \"max-depth\": 1,\n  \"max-depth\": 2\n}\n", 3, "duplicate key 'max-depth'");
    expect_error("{\n  \"max-include\": 1,\n  \"max-include\": 2\n}\n", 3,
                 "duplicate key 'max-include'");
    expect_error("{\n  \"max-rep\": 1,\n  \"max-rep\": 2\n}\n", 3, "duplicate key 'max-rep'");

    /* 流读入块大小（ADR-0096）：0..16777216，0 = 按行读入 */
    expect_ok("{\"read-buffer\": 0}", &cfg);
    CHECK_I64(cfg.read_buffer, 0);
    expect_ok("{\"read-buffer\": 1}", &cfg);
    CHECK_I64(cfg.read_buffer, 1);
    expect_ok("{\"read-buffer\": 16777216}", &cfg);
    CHECK_I64(cfg.read_buffer, 16777216);
    expect_error("{\"read-buffer\": -1}", 1, "must be an integer");
    expect_error("{\"read-buffer\": 1.5}", 1, "must be an integer");
    expect_error("{\"read-buffer\": 16777217}", 1, "between 0 and");
    expect_error("{\n  \"read-buffer\": 8,\n  \"read-buffer\": 16\n}\n", 3,
                 "duplicate key 'read-buffer'");

    /* 输入字节数与单行长度上限（ADR-0301）：0 = 不限制 */
    expect_ok("{\"max-input-bytes\": 0, \"max-line-bytes\": 0}", &cfg);
    CHECK_I64(cfg.max_input_bytes, 0);
    CHECK_I64(cfg.max_line_bytes, 0);
    expect_ok("{\"max-input-bytes\": 1024, \"max-line-bytes\": 128}", &cfg);
    CHECK_I64(cfg.max_input_bytes, 1024);
    CHECK_I64(cfg.max_line_bytes, 128);
    expect_error("{\"max-input-bytes\": -1}", 1, "must be an integer");
    expect_error("{\"max-input-bytes\": 1.5}", 1, "must be an integer");
    expect_error("{\"max-line-bytes\": -1}", 1, "must be an integer");
    expect_error("{\"max-line-bytes\": 1.5}", 1, "must be an integer");
    expect_error("{\n  \"max-input-bytes\": 8,\n  \"max-input-bytes\": 16\n}\n", 3,
                 "duplicate key 'max-input-bytes'");
    expect_error("{\n  \"max-line-bytes\": 8,\n  \"max-line-bytes\": 16\n}\n", 3,
                 "duplicate key 'max-line-bytes'");

    /* 分支位移策略：auto / none */
    expect_ok("{\"branch-relax\": \"none\"}", &cfg);
    CHECK_I64(cfg.branch_relax, TATUM_BRANCH_RELAX_NONE);
    expect_ok("{\"branch-relax\": \"auto\"}", &cfg);
    CHECK_I64(cfg.branch_relax, TATUM_BRANCH_RELAX_AUTO);
    expect_error("{\"branch-relax\": \"short\"}", 1, "expected 'auto' or 'none'");
    expect_error("{\n  \"branch-relax\": \"auto\",\n"
                 "  \"branch-relax\": \"none\"\n}\n",
                 3, "duplicate key 'branch-relax'");

    /* 收窄点越界策略（ADR-0068）：error / warn */
    expect_ok("{\"number-overflow\": \"warn\"}", &cfg);
    CHECK_I64(cfg.number_overflow, TATUM_NUMBER_OVERFLOW_WARN);
    expect_ok("{\"number-overflow\": \"error\"}", &cfg);
    CHECK_I64(cfg.number_overflow, TATUM_NUMBER_OVERFLOW_ERROR);
    expect_error("{\"number-overflow\": \"silent\"}", 1, "expected 'error' or 'warn'");
    expect_error("{\n  \"number-overflow\": \"warn\",\n"
                 "  \"number-overflow\": \"error\"\n}\n",
                 3, "duplicate key 'number-overflow'");

    /* 完整配置：旧键 comment、指令前缀与尾逗号 */
    expect_ok("// header\n"
              "{\n"
              "  /* block */\n"
              "  \"comment\": \"#\",\n"
              "  \"directive-prefix\": \"!\",\n"
              "  \"line-markers\": true,\n"
              "}\n",
              &cfg);
    CHECK(first_line_comment(&cfg) == '#');
    CHECK(cfg.directive_prefix == '!');
    CHECK_I64(cfg.line_markers, 1);

    /* line-markers 关闭 */
    expect_ok("{\"comment\": \";\", \"line-markers\": false}", &cfg);
    CHECK_I64(cfg.line_markers, 0);

    /* 转义：\/ 解码为 '/' */
    expect_ok("{\"comment\": \"\\/\"}", &cfg);
    CHECK(first_line_comment(&cfg) == '/');

    /* 可选 UTF-8 BOM（八进制转义避免编译器对超范围十六进制转义告警） */
    expect_ok("\357\273\277{\"directive-prefix\": \"!\"}", &cfg);
    CHECK(cfg.directive_prefix == '!');

    /* comments 数组：行/块 × 保留/丢弃 四种组合 */
    expect_ok("{\"comments\": ["
              "{\"line\": \";\"},"
              "{\"start\": \"/*\", \"end\": \"*/\"},"
              "{\"line\": \"//\", \"keep\": false},"
              "{\"start\": \"<#\", \"end\": \"#>\", \"keep\": true}"
              "]}",
              &cfg);
    CHECK_I64(cfg.n_comments, 4);
    CHECK(cfg.comments[0].is_block == 0 && cfg.comments[0].keep == 1);
    CHECK(strcmp(cfg.comments[1].start, "/*") == 0);
    CHECK(strcmp(cfg.comments[1].end, "*/") == 0);
    CHECK(cfg.comments[1].is_block == 1 && cfg.comments[1].keep == 0);
    CHECK(strcmp(cfg.comments[2].start, "//") == 0);
    CHECK(cfg.comments[2].is_block == 0 && cfg.comments[2].keep == 0);
    CHECK(strcmp(cfg.comments[3].start, "<#") == 0);
    CHECK(strcmp(cfg.comments[3].end, "#>") == 0);
    CHECK(cfg.comments[3].is_block == 1 && cfg.comments[3].keep == 1);

    /* 空 comments 数组：无任何注释规则 */
    expect_ok("{\"comments\": []}", &cfg);
    CHECK_I64(cfg.n_comments, 0);

    /* 未知键 */
    expect_error("{\n  \"bogus\": 1\n}\n", 2, "unknown key 'bogus'");

    /* 重复键 */
    expect_error("{\n  \"comment\": \";\",\n  \"comment\": \"#\"\n}\n", 3,
                 "duplicate key 'comment'");
    expect_error("{\n  \"comments\": [],\n  \"comments\": []\n}\n", 3, "duplicate key 'comments'");

    /* 类型错误 */
    expect_error("{\n  \"line-markers\": \"yes\"\n}\n", 2, "must be a boolean");
    expect_error("{\n  \"line-markers\": 1\n}\n", 2, "must be a boolean");
    expect_error("{\n  \"comment\": true\n}\n", 2, "must be a string");
    expect_error("{\n  \"comments\": \"/*\"\n}\n", 2, "must be an array");

    /* 字符值错误 */
    expect_error("{\"comment\": \"ab\"}", 1, "single character");
    expect_error("{\"comment\": \"a\"}", 1, "invalid comment character");
    expect_error("{\"directive-prefix\": \"#\"}", 1, "invalid directive prefix character");

    /* \u 转义明确拒绝 */
    expect_error("{\"comment\": \"\\u003b\"}", 1, "\\u escape");

    /* 注释符与前缀不得相同 */
    expect_error("{\"comment\": \"%\"}", 1, "must differ");
    expect_error("{\"directive-prefix\": \";\"}", 1, "invalid directive");
    expect_error("{\"comment\": \"!\", \"directive-prefix\": \"!\"}", 1, "must differ");
    expect_error("{\"directive-prefix\": \"/\","
                 " \"comments\": [{\"start\": \"/*\", \"end\": \"*/\"}]}",
                 1, "must differ");

    /* comments 条目合法性 */
    expect_error("{\"comment\": \";\", \"comments\": []}", 1, "mutually exclusive");
    expect_error("{\"comments\": [{\"bogus\": \"x\"}]}", 1, "unknown key");
    expect_error("{\"comments\": [{\"line\": \";\", \"start\": \"//\"}]}", 1,
                 "either 'line' or 'start'");
    expect_error("{\"comments\": [{\"line\": \";\", \"end\": \"*/\"}]}", 1, "must not have 'end'");
    expect_error("{\"comments\": [{\"start\": \"/*\"}]}", 1, "requires 'end'");
    expect_error("{\"comments\": [{\"start\": \"/***\", \"end\": \"*/\"}]}", 1,
                 "1-3 comment characters");
    expect_error("{\"comments\": [{\"line\": \";\"}, {\"line\": \";\"}]}", 1,
                 "duplicate comment delimiter");
    expect_error("{\"comments\": [{\"line\": \";\", \"keep\": 1}]}", 1, "must be a boolean");

    /* 语法错误 */
    expect_error("{", 1, "expected");
    expect_error("{\"comment\" \"x\"}", 1, "expected ':'");
    expect_error("{\"comment\": ", 1, "must be a string");
    expect_error("{/* x", 1, "unterminated block comment");
    expect_error("}x", 1, "expected '{'");
    expect_error("{} x", 1, "unexpected trailing characters");
    expect_error("{\"comment\": \";\",,\"x\": 1}", 1, "expected a string");

    /* 字符校验函数 */
    CHECK(config_comment_char_ok(';'));
    CHECK(config_comment_char_ok('#'));
    CHECK(!config_comment_char_ok('a'));
    CHECK(!config_comment_char_ok('_'));
    CHECK(!config_comment_char_ok('\\'));
    CHECK(!config_comment_char_ok(' '));
    CHECK(config_prefix_char_ok('%'));
    CHECK(config_prefix_char_ok('!'));
    CHECK(!config_prefix_char_ok(';'));
    CHECK(!config_prefix_char_ok('#'));
    CHECK(!config_prefix_char_ok('1'));

    /* config_comments_valid：前缀冲突与重复起始符 */
    config_defaults(&cfg);
    CHECK(config_comments_valid(&cfg, &err));
    cfg.comments[0].start[0] = '%';
    CHECK(!config_comments_valid(&cfg, &err));
    CHECK(strstr(err.message, "must differ") != NULL);
    config_defaults(&cfg);
    cfg.comments[1].start[0] = ';';
    cfg.comments[1].start[1] = '\0';
    CHECK(!config_comments_valid(&cfg, &err));
    CHECK(strstr(err.message, "duplicate") != NULL);

    /* config_print：默认配置 JSON 输出可被重新解析且字段一致 */
    char json[1024];
    TatumConfig def;
    config_defaults(&def);
    size_t jlen = print_to_buf(&def, json, sizeof json);
    CHECK(jlen > 0);
    CHECK(strstr(json, "\"comments\"") != NULL);
    CHECK(strstr(json, "\"directive-prefix\": \"%\"") != NULL);
    CHECK(strstr(json, "\"line-markers\": false") != NULL);
    CHECK(strstr(json, "\"comment-priority\": \"discard\"") != NULL);
    CHECK(strstr(json, "\"whitespace\": \"preserve\"") != NULL);
    CHECK(strstr(json, "\"empty-ws\": \"keep\"") != NULL);
    CHECK(strstr(json, "\"comment-nesting\": false") != NULL);
    CHECK(strstr(json, "\"max-depth\": 256") != NULL);
    CHECK(strstr(json, "\"max-include\": 64") != NULL);
    CHECK(strstr(json, "\"max-rep\": 1000000") != NULL);
    CHECK(strstr(json, "\"branch-relax\": \"auto\"") != NULL);
    CHECK(strstr(json, "\"number-overflow\": \"error\"") != NULL);
    CHECK(config_parse_text(json, &cfg, &err) == CONFIG_OK);
    CHECK(same_config(&def, &cfg));

    /* config_print：自定义配置（前缀/行标记/优先级/空白/规则表）回读一致 */
    expect_ok("{\"comments\": ["
              "{\"line\": \";\"},"
              "{\"line\": \"//\", \"keep\": false},"
              "{\"start\": \"<#\", \"end\": \"#>\", \"keep\": true}"
              "],"
              "\"directive-prefix\": \"!\","
              "\"line-markers\": true,"
              "\"comment-priority\": \"keep\","
              "\"whitespace\": \"preserve\","
              "\"empty-ws\": \"drop\","
              "\"comment-nesting\": true,"
              "\"max-depth\": 32,"
              "\"max-include\": 4,"
              "\"max-rep\": 500}",
              &cfg);
    print_to_buf(&cfg, json, sizeof json);
    CHECK(config_parse_text(json, &def, &err) == CONFIG_OK);
    CHECK(same_config(&cfg, &def));

    /* config_print：空注释规则表输出 \"comments\": [] 并可回读 */
    expect_ok("{\"comments\": []}", &cfg);
    print_to_buf(&cfg, json, sizeof json);
    CHECK(strstr(json, "\"comments\": []") != NULL);
    CHECK(config_parse_text(json, &def, &err) == CONFIG_OK);
    CHECK_I64(def.n_comments, 0);

    /* 抑制表（ADR-0057）：数组解析、去重、回显与非法规格 */
    {
        TatumConfig sc;
        expect_ok("{\"suppress\": [\"PP072\", \"SY\", \"PP072\"]}", &sc);
        CHECK_I64(sc.n_suppress, 2); /* 去重 */
        CHECK_STR(sc.suppress[0], "PP072");
        CHECK_STR(sc.suppress[1], "SY");
        print_to_buf(&sc, json, sizeof json);
        CHECK(strstr(json, "\"suppress\": [\"PP072\", \"SY\"]") != NULL);
        CHECK(config_parse_text(json, &def, &err) == CONFIG_OK);
        CHECK(same_config(&sc, &def));

        /* 空数组合法 */
        expect_ok("{\"suppress\": []}", &sc);
        CHECK_I64(sc.n_suppress, 0);

        /* error 码不可抑制；未登记与长度非法都报错 */
        ConfigError serr;
        CHECK(config_parse_text("{\"suppress\": [\"PP071\"]}", &sc, &serr) == CONFIG_ERROR);
        CHECK(strstr(serr.message, "cannot be suppressed") != NULL);
        CHECK(config_parse_text("{\"suppress\": [\"ZZ999\"]}", &sc, &serr) == CONFIG_ERROR);
        CHECK(config_parse_text("{\"suppress\": [\"as014\"]}", &sc, &serr) == CONFIG_ERROR);
        CHECK(config_parse_text("{\"suppress\": [\"P\"]}", &sc, &serr) == CONFIG_ERROR);
        /* 必须是非空字符串数组 */
        CHECK(config_parse_text("{\"suppress\": \"PP\"}", &sc, &serr) == CONFIG_ERROR);
    }

    /* 文件读取：不存在 → NOT_FOUND；存在则解析 */
    const char *tmp = "test_config_tmp.jsonc";
    CHECK(config_load_file("test_config_missing.jsonc", &cfg, &err) == CONFIG_NOT_FOUND);

    FILE *fp = fopen(tmp, "wb");
    CHECK(fp != NULL);
    if (fp) {
        fputs("{\"comment\": \"#\", \"line-markers\": true}\n", fp);
        CHECK(fclose(fp) == 0);
        config_defaults(&cfg);
        CHECK(config_load_file(tmp, &cfg, &err) == CONFIG_OK);
        CHECK(first_line_comment(&cfg) == '#');
        CHECK_I64(cfg.line_markers, 1);
        CHECK(remove(tmp) == 0);
    }
}

TEST_MAIN()
