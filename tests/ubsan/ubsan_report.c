/*
 * Copyright (c) 2026 Hexminds Technology Co., Ltd.
 * SPDX-License-Identifier: Apache-2.0
 */

/* UBSan report 模式的自定义 handler（ADR-0107 / TC-148）。
 *
 * 本机 LLVM 23 的 clang_rt.ubsan_standalone 链不上（ADR-0067 §2.5、ADR-0107
 * §2）：它引用了 MSVC 私有的 __coe_win 符号，且按动态 CRT 编译。这里不链它，
 * 而是自己实现 __ubsan_handle_*，从第一个参数（x64 上是
 * { const char *file; unsigned line; unsigned column; }）取源码位置。
 *
 * 输出前缀刻意与 UBSan 标准一致（`runtime error: ... at file:line:col`），
 * 这样 ADR-0055 的 fuzz_smoke.py 里 SANITIZER_MARKERS 无需改动即可识别。
 * 写完 abort()：Windows 上退出码 0xC0000409，仍不属于契约集合 {0,1,2}。
 *
 * 本文件用 -fno-sanitize=undefined 编译，避免 handler 自身被插桩（自举）。
 * 只在 TATUM_SANITIZE=undefined-report 的树里构建，发布树看不到它。
 */

#include <stdio.h>
#include <stdlib.h>

typedef struct {
    const char *file;
    unsigned   line;
    unsigned   column;
} UbsanLoc;

static void ubsan_fail(const void *data, const char *check) {
    const UbsanLoc *loc = (const UbsanLoc *)data;
    fflush(stdout);
    fprintf(stderr, "runtime error: %s at %s:%u:%u\n", check,
            loc && loc->file ? loc->file : "<unknown>",
            loc ? loc->line : 0u, loc ? loc->column : 0u);
    fflush(stderr);
    abort();
}

/* 所有 handler 只需要第一个参数（源码位置）；其余参数按 x64 Windows 调用
 * 约定经 rdx/r8/r9 传入，不读即可。函数定义取单参数形式，与编译器生成的
 * 调用点在同一 ABI 上兼容。 */
#define UBSAN_HANDLER(sym, text) \
    void sym(void *data) { ubsan_fail(data, text); }

UBSAN_HANDLER(__ubsan_handle_add_overflow, "signed integer overflow")
UBSAN_HANDLER(__ubsan_handle_sub_overflow, "signed integer overflow")
UBSAN_HANDLER(__ubsan_handle_mul_overflow, "signed integer overflow")
UBSAN_HANDLER(__ubsan_handle_divrem_overflow, "signed integer overflow")
UBSAN_HANDLER(__ubsan_handle_negate_overflow, "signed integer overflow")
UBSAN_HANDLER(__ubsan_handle_type_mismatch_v1, "type mismatch")
UBSAN_HANDLER(__ubsan_handle_function_type_mismatch, "function type mismatch")
UBSAN_HANDLER(__ubsan_handle_out_of_bounds, "index out of bounds")
UBSAN_HANDLER(__ubsan_handle_shift_out_of_bounds, "shift out of bounds")
UBSAN_HANDLER(__ubsan_handle_builtin_unreachable, "unreachable executed")
UBSAN_HANDLER(__ubsan_handle_load_invalid_value, "load of invalid value")
UBSAN_HANDLER(__ubsan_handle_invalid_builtin, "invalid builtin")
UBSAN_HANDLER(__ubsan_handle_nonnull_arg, "nonnull argument violated")
UBSAN_HANDLER(__ubsan_handle_nonnull_return_v1, "nonnull return violated")
UBSAN_HANDLER(__ubsan_handle_pointer_overflow, "pointer overflow")
UBSAN_HANDLER(__ubsan_handle_vla_bound_not_positive, "VLA bound not positive")
UBSAN_HANDLER(__ubsan_handle_float_cast_overflow, "float cast overflow")
UBSAN_HANDLER(__ubsan_handle_float_divide_by_zero, "float divide by zero")
