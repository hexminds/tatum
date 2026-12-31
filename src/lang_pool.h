/*
 * Copyright (c) 2026 Hexminds Technology Co., Ltd.
 * SPDX-License-Identifier: Apache-2.0
 */

#ifndef TATUM_LANG_POOL_H
#define TATUM_LANG_POOL_H

/* 前端文本驻留池（docs/design-text-pool.md、ADR-0037）。
 *
 * 词法、解析、执行产生的每一段文本都从这里取：相同内容返回**同一个指针**
 * （开放寻址去重，FNV-1a），字符串本体从分块 arena 分配，整池一次性释放。
 *
 * 所有权契约：池里的文本不可写、不单独释放。所有借用它的结构（`LangTok`、
 * `LangExpr`、AST/IR 语句的记号、模块里的名字、`Exec` 的绑定）都把字段写成
 * `const char *`，并在释放路径里**不再** free 文本。
 *
 * 生命周期：由 `lang_run_stream` 在最外层建立，晚于所有借用者释放。
 * 不含锁——一个翻译单元一份，不要跨线程共享。 */

#include <stddef.h>

typedef struct LangPool LangPool;

LangPool *lang_pool_new(void);

/* 释放整池（字符串与哈希表一并回收）。NULL 安全。 */
void lang_pool_free(LangPool *pool);

/* 驻留 [s, s+n)：相同内容返回同一指针；s 可含 '\0' 之前的内容。
 * 返回值永不返回 NULL（分配失败经 diag_oom 终止）。 */
const char *lang_pool_intern(LangPool *pool, const char *s, size_t n);

/* 已驻留文本的数量与不同串数（测试与诊断用）。 */
size_t lang_pool_entries(const LangPool *pool);
size_t lang_pool_bytes(const LangPool *pool);

#endif /* TATUM_LANG_POOL_H */
