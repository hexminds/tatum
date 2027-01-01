/*
 * Copyright (c) 2026 Hexminds Technology Co., Ltd.
 * SPDX-License-Identifier: Apache-2.0
 */

#ifndef TATUM_ISA_AUDIT_H
#define TATUM_ISA_AUDIT_H

/* `tatum --report-isa` / `--target-cpu`（TC-531 / ADR-0311）：整份源文件
 * 的最小 ISA 审计报告。公共契约见 ADR-0311 D1–D4。
 *
 * 分层：收集器挂在 lang 汇编器的 `Asm` 上下文上（第二趟逐语句记录门控
 * 或手写未决桶），聚合与报告渲染在本文件；CLI 驱动 `isa_audit_run` 走
 * 与 `tatum_embed_assemble` 相同的内存汇编通路（不写任何输出文件）。 */

#include "lang_cpu_tables.h"
#include "lang_lexer.h"
#include "tatum/tatum.h"
#include "theme.h"
#include <stdbool.h>
#include <stddef.h>
#include <stdio.h>

typedef struct IsaAuditCollector IsaAuditCollector;

/* 生命周期：new/free 成对；失败路径调用方直接 free。 */
IsaAuditCollector *isa_audit_new(void);
void isa_audit_free(IsaAuditCollector *c);

/* ---- 编码器侧钩子（a->audit 为 NULL 时全部无操作、零分配） ---- */

/* 每条指令语句编码前清空 pending 槽（encode_insn 包装层调用）。 */
void isa_audit_begin(IsaAuditCollector *c);

/* 数据行胜出点（enc_insn_db 的 emit_insn_form 成功处）登记门控：
 * 形式级与定义级 feat 的并集，正是 cpu 门控所用判据。 */
void isa_audit_note_gate(IsaAuditCollector *c, CpuFeat form_feat, CpuFeat def_feat);

/* 语句编码成功后落一条记录：pending 有门控走 gated 桶，否则进手写
 * 未决桶（no-data-row，不归因 ISA 键）。text 由记号切片确定性重建。 */
void isa_audit_commit(IsaAuditCollector *c, const char *mn, int line, int col, const LangTok *v,
                      size_t n);

/* 报告渲染（公共契约 ADR-0311 D3，Golden 由 tests/cli/audit_e2e.py 锁定）。
 * target 非 NULL 时追加 target/violation 行；收集器只读。 */
void isa_audit_render(FILE *out, const IsaAuditCollector *c, const char *source_name,
                      const CpuDef *target);

/* ---- CLI 驱动（isa_audit_cmd.c，仅 tatum 可执行链接） ---- */

/* 读取 input（'-' = stdin），按 opt 经内存管线装配（nasm/masm/asm86 先
 * 过文本预处理器，tatum 直接进 lang），成功则把审计报告写到 out 并返回
 * 0；装配失败沿用已上报诊断返回 2（不打印报告）。target_cpu 非 NULL 时
 * 必须已由调用方通过 cpu_lookup 校验。 */
int isa_audit_run(const char *input, const char *target_cpu, const TatumOptions *opt,
                  const TatumTheme *theme, int color_err, FILE *out);

#endif /* TATUM_ISA_AUDIT_H */
