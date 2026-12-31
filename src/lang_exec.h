/*
 * Copyright (c) 2026 Hexminds Technology Co., Ltd.
 * SPDX-License-Identifier: Apache-2.0
 */

#ifndef TATUM_LANG_EXEC_H
#define TATUM_LANG_EXEC_H

/* tatum 新语言（docs/syntax-v0.1.md）的执行器。
 *
 * 输入为 lang_parse 产出的模块级语法树，输出为语句 IR。执行器负责：
 * 词法作用域与 #const/#var/赋值、int64 表达式求值、#expr 与 #macro
 * 展开、#local 新鲜名、控制流以及展开/迭代上限。普通汇编语句按原样
 * 进入 IR，标签与指令语义留给后续编码阶段。
 *
 * 诊断经当前绑定的 Diag 上下文上报；文件路径与上限取自 TatumOptions。 */

#include "lang_ast.h"
#include "lang_ir.h"
#include "lang_pool.h"
#include "tatum/tatum.h"

#include <stdbool.h>

/* 执行 mod，把结果语句追加到 out（out 由调用方初始化）。失败时返回
 * false，out 中已生成的部分语句仍然有效，由调用方释放。
 * 展开产生的新文本（新鲜名、重写后的记号）驻留在 pool 里；pool 必须
 * 晚于 out 与 mod 释放（ADR-0037）。 */
bool lang_exec(const char *file, const LangModule *mod, const TatumOptions *opt, LangPool *pool,
               LangIr *out);

#endif /* TATUM_LANG_EXEC_H */
