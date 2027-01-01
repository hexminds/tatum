/*
 * Copyright (c) 2026 Hexminds Technology Co., Ltd.
 * SPDX-License-Identifier: Apache-2.0
 */

#include "cli_internal.h"

#include "config.h"
#include "diag.h"
#include "diag_suppress.h"
#include "theme.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* cli_config.c：主题/配色与配置文件合并（TC-265）。 */

/* 把一批规格并入配置：去重 + 容量检查（并集语义，ADR-0057 D3）。 */
DiagSuppressStatus merge_suppress(TatumConfig *cfg, char (*src)[6], int n) {
    for (int i = 0; i < n; i++) {
        bool dup = false;
        for (int j = 0; j < cfg->n_suppress; j++) {
            if (strcmp(cfg->suppress[j], src[i]) == 0) {
                dup = true;
                break;
            }
        }
        if (dup) {
            continue;
        }
        if (cfg->n_suppress >= TATUM_MAX_SUPPRESS) {
            return DIAG_SUPPRESS_FULL;
        }
        memcpy(cfg->suppress[cfg->n_suppress], src[i], strlen(src[i]) + 1);
        cfg->n_suppress++;
    }
    return DIAG_SUPPRESS_OK;
}

int cli_resolve_config(CliArgs *a) {
    theme_defaults(&a->theme);
    {
        ThemeError terr;
        terr.line = 0;
        terr.message[0] = '\0';
        const char *active_theme =
            a->theme_path ? a->theme_path : (a->no_theme ? NULL : THEME_DEFAULT_FILE);
        if (active_theme) {
            ThemeStatus ts = theme_load_file(active_theme, &a->theme, &terr);
            if (ts == THEME_NOT_FOUND) {
                if (a->theme_path) {
                    diag_tool_error_c("CL012", "cannot open theme file '%s'", a->theme_path);
                    return 2;
                }
            } else if (ts == THEME_ERROR) {
                if (terr.line > 0) {
                    diag_error_c("CL013", active_theme, terr.line, "%s", terr.message);
                } else {
                    diag_error_c("CL013", active_theme, 0, "%s", terr.message);
                }
                return 2;
            }
        }
    }

    if (a->show_colors) {
        /* 打印**生效**主题：命令行 --color 也并进去，输出可以直接当配置
         * 模板被 --theme 重读（往返断言见 unit_tests.py）。 */
        if (a->color_given) {
            a->theme.mode = (TatumColorMode)a->color_mode;
            a->theme.mode_from_file = 1;
        }
        theme_print(stdout, &a->theme);
        return 0;
    }

    TatumColorMode active_mode =
        theme_resolve_mode((TatumColorMode)a->color_mode, a->color_given, &a->theme);
    bool vt_out_failed = false;
    bool vt_err_failed = false;
    a->color_out = theme_stream_enabled(stdout, active_mode, &vt_out_failed);
    a->color_err = theme_stream_enabled(stderr, active_mode, &vt_err_failed);

    a->diag_ctx.theme = &a->theme;
    a->diag_ctx.enabled = a->color_err ? 1 : 0;
    if (vt_out_failed || vt_err_failed) {
        /* 请求了彩色、但该流是控制台且 VT 启用失败：退回单色并告知一次。
         * 此处 stderr 已判定为无色，警告本身就是纯文本。 */
        diag_warn_c("CL024", NULL, 0, "terminal does not support ANSI colours; output stays plain");
    }

    /* --show-config default：输出内置默认配置，不读取配置文件/输入文件 */
    if (a->show_config == 1) {
        TatumConfig def;
        config_defaults(&def);
        config_print(stdout, &def);
        return 0;
    }

    /* --explain / --explain-bytes（TC-527 / ADR-0310）与 --show-config 一样
     * 不读输入文件；互斥校验已在 cli_validate_args 做过。 */
    if (!a->input && !a->show_config && !a->explain_text && !a->explain_bytes) {
        diag_tool_error_c("CL008", "no input file");
        usage(stderr);
        return 2;
    }

    /* GNU 惯例：-o - 表示 stdout。与「没给 -o」必须分开（ADR-0072 D3）：
     * 前者是用户点名要 stdout，后者才按输入名派生。 */
    if (a->output && strcmp(a->output, "-") == 0) {
        a->output = NULL;
        a->output_stdout = true;
    }
    if (a->output && a->output[0] == '\0') {
        diag_tool_error_c("CL008", "empty output file name");
        usage(stderr);
        return 2;
    }

    /* -M 且无 -o 时依赖目标由输入文件名推导；标准输入没有文件名 */
    if (a->dependencies && !a->output && a->input && strcmp(a->input, "-") == 0) {
        diag_tool_error_c(
            "CL008", "dependency output requires an output file when reading from standard input");
        usage(stderr);
        return 2;
    }

    /* 配置优先级：命令行 > 配置文件 > 内置默认 */
    TatumConfig *cfg = &a->cfg;
    config_defaults(cfg);
    ConfigError cfg_err = {0, {0}};
    const char *active_config = NULL;
    ConfigStatus cfg_status = CONFIG_NOT_FOUND;
    if (a->config_path) {
        active_config = a->config_path;
        cfg_status = config_load_file(a->config_path, cfg, &cfg_err);
        if (cfg_status == CONFIG_NOT_FOUND) {
            diag_tool_error_c("CL012", "cannot open configuration file '%s'", a->config_path);
            return 2;
        }
    } else if (!a->no_config) {
        active_config = CONFIG_DEFAULT_FILE;
        cfg_status = config_load_file(CONFIG_DEFAULT_FILE, cfg, &cfg_err);
    }
    if (cfg_status == CONFIG_ERROR) {
        if (cfg_err.line > 0) {
            diag_error_c("CL013", active_config, cfg_err.line, "%s", cfg_err.message);
        } else {
            diag_error_c("CL013", active_config, 0, "%s", cfg_err.message);
        }
        return 2;
    }

    if (a->prefix) {
        cfg->directive_prefix = a->prefix;
    }
    if (a->comment) {
        /* --comment 改写首条行注释规则；没有行注释规则时追加一条（保留原文） */
        int idx = -1;
        for (int i = 0; i < cfg->n_comments; i++) {
            if (!cfg->comments[i].is_block) {
                idx = i;
                break;
            }
        }
        if (idx < 0) {
            if (cfg->n_comments >= TATUM_MAX_COMMENTS) {
                diag_tool_error_c("CL015", "too many comment entries (at most %d)",
                                  TATUM_MAX_COMMENTS);
                return 2;
            }
            idx = cfg->n_comments++;
            memset(&cfg->comments[idx], 0, sizeof cfg->comments[idx]);
            cfg->comments[idx].is_block = 0;
            cfg->comments[idx].keep = 1;
        }
        cfg->comments[idx].start[0] = a->comment;
        cfg->comments[idx].start[1] = '\0';
    }
    if (a->comment_keep_priority >= 0) {
        cfg->comment_keep_priority = a->comment_keep_priority;
    }
    if (a->whitespace_preserve >= 0) {
        cfg->whitespace_preserve = a->whitespace_preserve;
    }
    if (a->empty_ws_drop >= 0) {
        cfg->empty_ws_drop = a->empty_ws_drop;
    }
    if (a->comment_nesting >= 0) {
        cfg->comment_nesting = a->comment_nesting;
    }
    if (a->max_depth > 0) {
        cfg->max_depth = a->max_depth;
    }
    if (a->max_include > 0) {
        cfg->max_include = a->max_include;
    }
    if (a->max_rep > 0) {
        cfg->max_rep = a->max_rep;
    }
    if (a->read_buffer >= 0) {
        cfg->read_buffer = a->read_buffer;
    }
    if (a->max_input_bytes_set) {
        cfg->max_input_bytes = a->max_input_bytes;
    }
    if (a->max_line_bytes_set) {
        cfg->max_line_bytes = a->max_line_bytes;
    }
    if (a->debug_info) {
        cfg->debug_info = 1;
    }
    if (a->branch_relax >= 0) {
        cfg->branch_relax = a->branch_relax;
    }
    if (a->number_overflow >= 0) {
        cfg->number_overflow = a->number_overflow;
    }

    /* 抑制表（ADR-0057 D3）：环境变量 → 配置文件 → 命令行，只做并集。 */
    {
        char bad[16] = "";
        char env_specs[TATUM_MAX_SUPPRESS][6];
        int n_env = 0;
        const char *env = getenv("TATUM_SUPPRESS");
        DiagSuppressStatus st = DIAG_SUPPRESS_OK;

        if (env && env[0] != '\0') {
            st = parse_suppress_value(env, env_specs, &n_env, bad, sizeof bad);
            if (st == DIAG_SUPPRESS_OK) {
                st = merge_suppress(cfg, env_specs, n_env);
            }
        }
        if (st == DIAG_SUPPRESS_OK) {
            st = merge_suppress(cfg, a->suppress_cli, a->n_suppress_cli);
        }
        if (st != DIAG_SUPPRESS_OK) {
            report_suppress_error(st, bad);
            return 2;
        }
    }
    if (!config_comments_valid(cfg, &cfg_err)) {
        diag_tool_error_c("CL013", "%s", cfg_err.message);
        return 2;
    }

    if (cfg->line_markers) {
        a->line_markers = true;
    } else if (a->line_markers) {
        cfg->line_markers = 1;
    }

    /* --show-config actual：输出命令行与配置文件合并后的实际配置 */
    if (a->show_config == 2) {
        config_print(stdout, cfg);
        return 0;
    }

    return -1;
}
