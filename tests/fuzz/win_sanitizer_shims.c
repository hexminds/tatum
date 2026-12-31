/*
 * Copyright (c) 2026 Hexminds Technology Co., Ltd.
 * SPDX-License-Identifier: Apache-2.0
 */

/* TC-149 / ADR-0107 §8：clang-cl + libFuzzer 树的 Windows sanitizer 符号桩。
 *
 * 本机 LLVM 23 的 clang_rt.ubsan_standalone 引用了 MSVC 私有 C++ 符号
 * （__coe_win::ContinueOnError / RawWrite、QueryVirtualMemoryInformation），
 * 随包发布时并不提供；libFuzzer 又需要该库的 sancov 边界符号，所以不能
 * 简单排除它。另一方面，混链 libFuzzer 与 ubsan 时库里的 UnmapOrDie /
 * ReportMunmapFailureAndDie 会把合法的 VirtualFree 判为失败，导致 2 万轮
 * 基线在第 3 个输入就报 "ERROR: Failed to munmap"。
 *
 * 本文件只在 TATUM_FUZZ=ON 的 Windows 树上编译，不进产品产物。GNU 汇编
 * 别名把 C 函数导出成上游的 C++ 修饰名；覆盖的释放逻辑沿用上游实现
 * （先 MEM_RELEASE，失败再 MEM_DECOMMIT，仍失败才报告）。
 */
#include <windows.h>
#include <winternl.h>
#include <stdio.h>
#include <stdlib.h>

extern long __stdcall NtQueryVirtualMemory(HANDLE, PVOID, int, PVOID, SIZE_T,
                                           PSIZE_T);

int tatum_coe_continue(void) { return 1; }
void tatum_coe_rawwrite(const char *text) { (void)text; }
__asm__(".globl \"?ContinueOnError@__coe_win@@YA_NXZ\"\n"
        "\"?ContinueOnError@__coe_win@@YA_NXZ\" = tatum_coe_continue\n"
        ".globl \"?RawWrite@__coe_win@@YAXPEBD@Z\"\n"
        "\"?RawWrite@__coe_win@@YAXPEBD@Z\" = tatum_coe_rawwrite");

/* 上游按 Win32 BOOL 检查返回值；NtQueryVirtualMemory 的 NTSTATUS 0 必须
 * 转成 TRUE，否则 sanitizer 会再触发一次 CHECK 失败。 */
long __stdcall tatum_qvmi_stub(HANDLE process, PVOID address, int info_class,
                               PVOID info, SIZE_T length, PSIZE_T return_length) {
    long status = NtQueryVirtualMemory(process, address, info_class, info, length,
                                       return_length);
    if (status >= 0) {
        if (return_length) *return_length = length;
        return 1;
    }
    SetLastError(ERROR_INVALID_PARAMETER);
    return 0;
}
void *__imp_QueryVirtualMemoryInformation = (void *)tatum_qvmi_stub;

_Noreturn void tatum_report_munmap(void *addr, unsigned long long size,
                                   unsigned int err, unsigned char raw) {
    fprintf(stderr,
            "ERROR: libFuzzer sanitizer shim failed to deallocate 0x%llx (%llu bytes) at %p (error %u, raw %u)\n",
            size, size, addr, err, raw);
    abort();
}
__asm__(".globl \"?ReportMunmapFailureAndDie@__sanitizer@@YAXPEAX_KI_N@Z\"\n"
        "\"?ReportMunmapFailureAndDie@__sanitizer@@YAXPEAX_KI_N@Z\" = tatum_report_munmap");

void tatum_unmap_or_die(void *addr, unsigned long long size, unsigned char raw) {
    if (!size || !addr) return;
    MEMORY_BASIC_INFORMATION mbi;
    VirtualQuery(addr, &mbi, sizeof(mbi));
    if (VirtualFree(addr, 0, MEM_RELEASE) == 0) {
        if (VirtualFree(addr, size, MEM_DECOMMIT) == 0)
            tatum_report_munmap(addr, size, GetLastError(), raw);
    }
}
__asm__(".globl \"?UnmapOrDie@__sanitizer@@YAXPEAX_K_N@Z\"\n"
        "\"?UnmapOrDie@__sanitizer@@YAXPEAX_K_N@Z\" = tatum_unmap_or_die");
