/*
 * Copyright (c) 2026 Hexminds Technology Co., Ltd.
 * SPDX-License-Identifier: Apache-2.0
 */

#ifndef TATUM_AR_INTERNAL_H
#define TATUM_AR_INTERNAL_H

/* tatum-ar 内部接口（ADR-0226 / TC-321）。
 *
 * 只处理 Microsoft Library（`!<arch>` 归档），成员是 16 或 32 位 OMF
 * 目标文件。模块边界：
 *   ar_omf.c  OMF 记录框架校验与 PUBDEF/COMDEF 符号收集
 *   ar_lib.c  归档写出与读取（r / t / x）
 *   ar_main.c 子命令、参数校验与退出码
 *
 * 诊断前缀 AR001–AR008。 */

#include "compat.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* 一个待打包的 OMF 成员。name 是输入路径的 basename；data 由调用方
 * 持有，归档写出前一直有效。 */
typedef struct {
    char *name;
    uint8_t *data;
    size_t len;
    char **syms;
    size_t n_syms, cap_syms;
} ArMember;

typedef enum {
    AR_KIND_NONE = 0,
    AR_KIND_OMF = 1,
    AR_KIND_COFF = 2,
    AR_KIND_ELF = 3,
    AR_KIND_MACHO = 4, /* Darwin/BSD archive (ADR-0283 D7) */
} ArKind;

/* OMF 记录框架校验，并把 PUBDEF/COMDEF 的符号名追加到 member->syms。
 * 同一成员内重复符号只记一次。失败时已报 AR002。 */
bool ar_omf_scan(const char *path, ArMember *member);

/* COFF (win32/win64) 目标文件校验，并把已定义外部符号追加到 member->syms。 */
bool ar_coff_scan(const char *path, ArMember *member);

/* ELF64 ET_REL 目标文件校验，并把已定义的全局/弱符号追加到 member->syms。 */
bool ar_elf_scan(const char *path, ArMember *member);

/* Thin little-endian Mach-O 32/64 MH_OBJECT validation and defined external
 * symbol collection (ADR-0283 D7). */
bool ar_macho_scan(const char *path, ArMember *member);

/* 自动识别 OMF / COFF 并扫描符号；若 *kind 非 NONE 且与本次类型不一致则报 AR008。 */
bool ar_member_scan(const char *path, ArMember *member, ArKind *kind);

/* 追加一个符号（内部去重）；失败只可能来自分配失败（不会返回 false
 * 以外的路径，保留布尔形态供调用链使用）。 */
bool ar_member_add_sym(ArMember *member, const char *name);

void ar_member_free(ArMember *member);

/* 归档写出：成员顺序即命令行顺序。跨成员同名成员报 AR005、跨成员
 * 重复符号报 AR006。kind=AR_KIND_ELF 写 GNU/SVR4 布局（单个 `/`
 * 符号索引、`//` 长名表 name/\n、成员名 name/ 或 /offset），其余
 * 写 Microsoft Library 双链接成员布局（ADR-0248 D2）。成功时 *out
 * 由调用方 free。 */
bool ar_lib_build(ArMember *members, size_t n_members, ArKind kind, uint8_t **out, size_t *out_len);

/* 归档读取：entries 指向 buf 内部，buf 由调用方 free（见
 * ar_archive_free）。 */
typedef struct {
    char *name;
    const uint8_t *data;
    size_t len;
} ArEntry;

typedef struct {
    uint8_t *buf;
    size_t size;
    ArEntry *entries;
    size_t n_entries, cap_entries;
    bool gnu; /* 单个 `/` 链接成员：GNU/SVR4 布局（ADR-0248 D3） */
    bool bsd; /* Darwin/BSD 布局（__.SYMDEF 索引与 #1/ 长名，ADR-0283 D7） */
} ArArchive;

bool ar_lib_parse_mem(const char *name, const uint8_t *data, size_t len, ArArchive *out);
bool ar_lib_parse_file(const char *path, ArArchive *out);
void ar_archive_free(ArArchive *archive);

/* `x` 只允许 basename：空名、`.`/`..` 或含路径分隔符均判不安全。 */
bool ar_member_name_safe(const char *name);

#endif /* TATUM_AR_INTERNAL_H */
