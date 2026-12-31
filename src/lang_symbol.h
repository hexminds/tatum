/*
 * Copyright (c) 2026 Hexminds Technology Co., Ltd.
 * SPDX-License-Identifier: Apache-2.0
 */

#ifndef TATUM_LANG_SYMBOL_H
#define TATUM_LANG_SYMBOL_H

/* tatum 新语言的汇编符号表（docs/syntax-v0.1.md 9.1、9.4）。
 *
 * 符号按完整名存储：普通标签即其名，局部标签为 `<归属基>.name`，
 * `#local` 新鲜名 `..@N.name` 本身已是完整名。符号值不在此处解析为
 * 绝对地址——表项记录定义时的段下标、org 基址与段内偏移，由汇编器在
 * 段的输出偏移确定后折算为地址。
 *
 * 链式哈希实现，FNV-1a；桶数组在堆上，初始 1024，装载因子到 1 时
 * 翻倍 rehash（ADR-0033 D1）——固定桶数会让 16 万标签退化成近似线性。
 * 诊断经当前绑定的 Diag 上下文上报。 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct {
    char *name;      /* 完整名，拥有所有权 */
    int section;     /* 所在段下标（由汇编器解释） */
    uint64_t base;   /* 定义时的 org 基址 */
    uint64_t offset; /* 段内偏移 */
    int line;
    int col;
} LangSymbol;

typedef struct LangSymNode {
    LangSymbol sym;
    struct LangSymNode *next;
} LangSymNode;

typedef struct {
    LangSymNode **buckets; /* 堆数组，长度 nbuckets（2 的幂，起始 1024） */
    size_t nbuckets;
    size_t n;
} LangSymtab;

void lang_symtab_init(LangSymtab *tab);
void lang_symtab_free(LangSymtab *tab);

/* 定义符号；name 会被复制。重复定义时报 `duplicate symbol` 并附首次
 * 定义位置的 note，返回 false。内存分配失败经 diag_oom 终止。 */
bool lang_symtab_define(LangSymtab *tab, const char *file, const char *name, int section,
                        uint64_t base, uint64_t offset, int line, int col);

/* 按完整名查找；未找到返回 NULL。 */
const LangSymbol *lang_symtab_find(const LangSymtab *tab, const char *name);

#endif /* TATUM_LANG_SYMBOL_H */
