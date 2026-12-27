---
title: "在静态 MH_EXECUTE 映像中写出空的 LC_DYLD_INFO_ONLY"
adr_id: ADR-0272
version: 0.1
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-27
category: decision
source_of_truth: false
---

# ADR-0272 在静态 `MH_EXECUTE` 映像中写出空的 `LC_DYLD_INFO_ONLY`

## 背景

`tatum-link` 为 macOS 生成 `MH_EXECUTE` Mach-O 映像（`src/link/link_macho_out.c`，TC-310）。48 字节的 `LC_DYLD_INFO_ONLY` 加载命令只在 `img->n_imports > 0` 时写出。因此无导入的静态映像只有 `__PAGEZERO`、`__TEXT`、`__LINKEDIT`、`LC_LOAD_DYLINKER`、`LC_MAIN`、`LC_BUILD_VERSION` 与 `LC_CODE_SIGNATURE`，没有符号/绑定/修正类加载命令。

在 macOS 11.7.11（x86_64）上，`dyld` 以如下信息拒绝该静态映像：

```
dyld: malformed mach-o image: missing LC_SYMTAB, LC_DYLD_INFO, or LC_DYLD_CHAINED_FIXUPS
```

进程中止（退出 -6 / SIGABRT），所以 `macho64_e2e` 的静态运行时断言（`exit 42`）在 macOS 上失败，而结构检查通过。

## 决策

1. 对静态与动态 `MH_EXECUTE` 映像都无条件写出一条 48 字节的 `LC_DYLD_INFO_ONLY`。
2. 同时无条件写出 80 字节全零的 `LC_DYSYMTAB` 与 24 字节全零的 `LC_SYMTAB`：`LC_DYLD_INFO_ONLY` 存在时，macOS dyld 接着报 `dyld: malformed mach-o image: missing LC_DYSYMTAB`，而 `otool` 拒绝没有 `LC_SYMTAB` 的 `LC_DYSYMTAB`。
3. 当 `img->n_imports == 0` 时，`LC_DYLD_INFO_ONLY` 的十个偏移/大小字段、`LC_DYSYMTAB` 的全部字段与 `LC_SYMTAB` 的四个字段都写 0（没有 rebase、bind、weak bind、lazy bind、export 或符号表项）。
4. 静态映像（`img->n_imports == 0`）另外写出 `LC_LOAD_DYLIB "/usr/lib/libSystem.B.dylib"`：否则 macOS dyld 以 `dyld: libdyld.dylib support not present for LC_MAIN` 拒绝 `LC_MAIN`。这只声明系统运行时依赖，不加任何 bind 操作码；映像对用户库仍是静态链接并用直接系统调用。
5. 在布局阶段为这四条命令更新 `ncmds` 与 `sizeofcmds`，使头部与写出的命令一致。
6. 保留动态映像现有的 `LC_DYLD_INFO_ONLY` 字段、ad-hoc `LC_CODE_SIGNATURE` 以及所有节布局不变。

## 备选方案

- **写出空 `LC_SYMTAB` 代替 `LC_DYSYMTAB`**：有了 `LC_DYLD_INFO_ONLY` 之后单写 `LC_SYMTAB` 不能满足 dyld；dyld 明确报 `missing LC_DYSYMTAB`，随后 `otool` 又要求 `LC_DYSYMTAB` 必须伴随 `LC_SYMTAB`。三者都需要。否决。
- **为 `LC_MAIN` 支持错误声明 `/usr/lib/libdyld.dylib`**：dyld 报 `Library not loaded: /usr/lib/libdyld.dylib`，因为该路径不在 macOS 11 的 dyld 共享缓存中；有效的运行时路径是 `/usr/lib/libSystem.B.dylib`。否决。
- **在 macOS 上跳过运行时断言 / 接受中止**：违反 AGENTS.md §8（不得删除用例、放宽判据或跳过测试来让红色结果变绿），且真实 macOS 运行时缺陷仍在。否决。

## 兼容性与影响

- 动态映像增加全零的 `LC_SYMTAB` 与 `LC_DYSYMTAB`；静态映像增加三条空加载命令与 `LC_LOAD_DYLIB /usr/lib/libSystem.B.dylib`，并重算 ad-hoc `LC_CODE_SIGNATURE`。不改变 CLI、诊断或 C 源码汇编行为。
- `macho64_struct` 与 `macho64_e2e` 的加载命令解析器容忍多出的命令；`macho64_e2e.check_static` 必须更新为断言唯一的 `libSystem.B.dylib` 依赖与三条全零命令。
- `macho32` 静态映像输出：`link_macho_out.c` 走同一路径；i386 静态执行没有结构测试。

## 验证

- macOS 真机：`macho64_e2e` 静态映像的结构检查与运行时断言都通过（`exit 42`），动态映像仍通过（`exit 42`），`otool -l` 显示空的 `LC_DYLD_INFO_ONLY`。
- Debug 与 Release Ninja 全量构建零告警、完整 `ctest`（差分用例使用固定 NASM 3.02）、`python tools/verify.py --docs-only` 全绿。
