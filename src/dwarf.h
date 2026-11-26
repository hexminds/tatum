#ifndef TATUM_DWARF_H
#define TATUM_DWARF_H

/* DWARF 3 调试节编码（ADR-0099 / TC-136）。只覆盖 ELF32/ELF64：
 * 调试节作为普通 LangObjSection 追加到 obj，重定位由现有 ELF writer
 * 的 `.rela.*` 路径生成。坐标来自 LangAsmSpans + LangSrcMap，不解析
 * 源码文本，也不新立 `%line` 判据。 */

#include "lang_asm.h"
#include "lang_obj.h"
#include "strutil.h"

#include <stdbool.h>

/* 成功返回 true 且 obj 追加 4 个调试节；失败不修改 obj。
 * spans 可为 NULL（此时只生成 CU 与空行表）。 */
bool dwarf_emit_elf(LangObj *obj, const LangAsmSpans *spans,
                    const LangSrcMap *srcmap, const char *name, bool is64);

#endif /* TATUM_DWARF_H */
