---
title: "磁盘上没有 dylib 时从 SDK .tbd 文本存根解析 macOS 系统库"
adr_id: ADR-0273
version: 0.1
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-27
category: decision
source_of_truth: false
---

# ADR-0273 磁盘上没有 dylib 时从 SDK `.tbd` 文本存根解析 macOS 系统库

## 背景

ADR-0221 D3 把 `-l system` / `-l System` / `-l libSystem` 特判到 `/usr/lib/libSystem.B.dylib`，并从其 Mach-O 符号表读取导出。自 macOS 11（Big Sur）起，系统库只存在于 dyld 共享缓存中；`/usr/lib/libSystem.B.dylib` 不再是磁盘上的文件。在 macOS 11.7.11 上，`tatum-link -o dynamic -e _start -l system macho64_system_exit.o` 失败：

```
/usr/lib/libSystem.B.dylib: error[LK019]: cannot open dynamic library
```

即使 ADR-0272 修好了静态映像，这仍阻止每个现代 macOS 主机上的 `macho64_e2e` 动态一半。Command Line Tools 与 Xcode SDK 附带 TAPI 文本存根（`usr/lib/libSystem.B.tbd`，格式 `!tapi-tbd-v3` / `!tapi-tbd-v4`），列出已安装库名与导出符号名；它们正是现代 macOS 上 `ld64` 链接系统库所用的来源。

## 决策

1. 在 `resolve_macho_lib()` 中，`system` / `System` / `libSystem` 仍首选 `/usr/lib/libSystem.B.dylib`。若该路径不是可读的普通文件，按以下顺序探测 TAPI 存根并使用第一个存在的：
   - `$SDKROOT/usr/lib/libSystem.B.tbd`
   - `/Library/Developer/CommandLineTools/SDKs/MacOSX.sdk/usr/lib/libSystem.B.tbd`
   - `/Applications/Xcode.app/Contents/Developer/Platforms/MacOSX.platform/Developer/SDKs/MacOSX.sdk/usr/lib/libSystem.B.tbd`
   - `<每个 -L 目录>/libSystem.B.tbd`
2. 让 `link_macho_lib_load_mem()` 识别 TAPI 文本存根：当缓冲区以 `--- !tapi-tbd` 开头时，把 YAML 文本的一个严格有界子集解析进现有 `LinkMachLib` 导出表，而不是读取 Mach-O 二进制：
   - `install-name:` 设置记录的库名（因此 `LC_LOAD_DYLIB` 与绑定序数仍用 `/usr/lib/libSystem.B.dylib`）；
   - `symbols:` / `weak-symbols:` 数组中的符号字符串是函数导出（kind 2）；
   - `data:` / `thread-local:` 数组中的符号字符串是数据导出（kind 1），保留 data/TLS 导入的 `LK017`；
   - 含 TAPI 标记但解析出零个符号项的存根报 `LK019`；`$ld$...$` 链接器指令被跳过。
3. 只新增查找回退与文本存根读取。显式 `.dylib` 文件、非系统库的 `-L` 查找顺序、bind 操作码、ad-hoc 签名、既有路径的全部诊断以及 CLI 契约不变。

## 备选方案

- **把 `-l system` 当作抽象的运行时库并跳过导出校验**：会接受任意未定义名为 libSystem 导入，丢失 `LK020`（缺失导出）与 `LK017`（data/TLS 导入）检查。否决。
- **要求用户用外部工具从共享缓存提取 dylib**：引入外部运行时依赖，违反 INV-05，且 `-l system` 开箱不可用。否决。
- **在 macOS 11+ 上保持失败**：让 ADR-0221 D3 契约在所有现代 macOS 主机上失效，并让 `macho64_e2e` 动态一半持续红。否决。

## 兼容性与影响

- macOS 11+：`-l system` 无需外部工具即可工作；`LC_LOAD_DYLIB` 仍记录 `/usr/lib/libSystem.B.dylib`（来自 `install-name`），现有结构检查与运行时绑定不变。
- 更早的 macOS 与所有非 macOS 主机：先找到磁盘 `.dylib` 路径，行为逐字节不变。
- 单元测试在 `test_link_macho_dyn.c` 中增加合成的 v3/v4 存根输入；`macho64_e2e` 动态结构检查与运行时断言（`exit 42`）必须在 macOS 上通过；Debug/Release 全量 ctest 与文档门禁保持全绿。

## 验证

- `test_link_macho_dyn` 覆盖 v3 与 v4 存根解析（`install-name`、函数符号、数据符号、`$ld$` 跳过、畸形存根 `LK019`）。
- macOS 真机：`ctest -R macho64_e2e` 静态与动态运行均通过（`exit 42`），`otool -l` 显示 `LC_LOAD_DYLIB` 中的 `/usr/lib/libSystem.B.dylib`。
- Debug/Release 全量 clean 构建零告警、固定 NASM 3.02 的完整 `ctest`、`python tools/verify.py --docs-only`。
