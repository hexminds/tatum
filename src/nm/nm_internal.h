/*
 * Copyright (c) 2026 Hexminds Technology Co., Ltd.
 * SPDX-License-Identifier: Apache-2.0
 */

#ifndef TATUM_NM_INTERNAL_H
#define TATUM_NM_INTERNAL_H

/* tatum-nm 内部接口（ADR-0262 / TC-416）。
 *
 * 只读符号检查：复用 src/link/link_elf.c 的 ELF 读路径列印符号表，本模块
 * 只在读路径之上加一层薄的类型映射与打印。诊断统一走 diag_*_c，码段
 * NM001–NM004；文件级错误传输入路径，工具级错误传 "tatum-nm"。
 *
 * Phase 1 范围：ELF64/ELF32 重定位目标文件（.o），旗标子集 -S -g -u -n。 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct {
    bool print_size;     /* -S */
    bool extern_only;    /* -g */
    bool undefined_only; /* -u */
    bool numeric_sort;   /* -n */
} NmOpts;

/* Symbol views remain valid until the corresponding listing call returns. */
typedef struct {
    const char *name;
    uint64_t addr, size;
    int bind;
    char type;
    bool defined;
} NmSym;

void nm_print_symbols(NmSym *syms, size_t count, unsigned width, const NmOpts *opts,
                      const char *header);
bool nm_coff_list(const char *path, const NmOpts *opts);
bool nm_coff_list_mem(const char *name, const uint8_t *data, size_t len, const NmOpts *opts,
                      const char *header);

/* 载入并打印 path 的符号表；成功返回 true。 */
bool nm_elf_list(const char *path, const NmOpts *opts);
bool nm_elf_list_mem(const char *name, const uint8_t *data, size_t len, const NmOpts *opts,
                     const char *header);
bool nm_macho_list(const char *path, const NmOpts *opts);
bool nm_macho_list_mem(const char *name, const uint8_t *data, size_t len, const NmOpts *opts,
                       const char *header);
bool nm_omf_list(const char *path, const NmOpts *opts);
bool nm_omf_list_mem(const char *name, const uint8_t *data, size_t len, const NmOpts *opts,
                     const char *header);
bool nm_list_file(const char *path, const NmOpts *opts, bool multiple);

#endif /* TATUM_NM_INTERNAL_H */
