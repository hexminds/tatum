---
title: "UTF-8 端到端跨平台支持：路径、命令行与控制台（L2）"
adr_id: ADR-0252
version: 0.2
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-21
category: decision
source_of_truth: false
---

# ADR-0252 UTF-8 端到端跨平台支持（L2）

- **状态**：Accepted（2026-12-20）
- **日期**：2026-12-20
- **范围**：`src/compat.{h,c}`（新增）、`src/console.{h,c}`、`src/outfile.c`、`src/lang_exec.c`、`src/preproc_func.c`、`src/preproc_cond.c`、`src/config.c`、`src/disasm_cmd.c`、`src/theme.c`、`src/preproc*.c`、`src/lang_asm_data.c`、所有 `src/link/*.c`（经 `link_internal.h`）与 `src/ar/*.c`（经 `ar_internal.h`）、四个可执行入口点（`src/main.c`、`src/link/link_main.c`、`src/ar/ar_main.c`、`src/dbg.c`）、`src/CMakeLists.txt`、`tests/unit/CMakeLists.txt`。
- **相关**：ADR-0052（交互式前端）、TC-147（控制台代码页对齐）、`docs/operations.md` §2（构建树）。约束：必须在 Windows 7、936（GBK）代码页控制台与 POSIX 上继续工作。

## 1. 背景与问题

整个代码库在内部把文本视为 UTF-8 字节，但 Windows 入口点与文件 API 是**窄字节 ANSI**：C 运行时用活动 ANSI 代码页（`CP_ACP`，中文系统上是 936）转换 `int main(int argc, char **argv)`，而 `fopen`、`_fullpath` 与 `_stat64` 都以 `CP_ACP` 解释其窄路径参数。任何非 ASCII 路径（例如位于 CJK 字符命名的目录下的源文件）因此在入口处或首次文件打开处损坏，之后无法恢复。

存在三个相互独立的层次，各有不同的失败模式：

1. **路径层** —— Windows 上的 `fopen` / `_fullpath` / `_stat64` 是 ANSI；传入的 UTF-8 路径被误按 GBK 解码，得到的宽路径不再指向同一文件。
2. **命令行层** —— `main` 的 `argv` 在我们任何代码运行前就已丢失非 ASCII 字符，因此再多的进程内路径修复都无法恢复原始命令行。
3. **控制台层** —— 程序写 UTF-8 字节，但 936 控制台把它们按 GBK 解码，故诊断与回显源码渲染为乱码。

内容层（从源/对象文件读取和写出的字节）**不是**转码层，这是有意的：tatum 是面向字节的。包含 `db "好的"` 的 UTF-8 源文件必须原样发射 `好的` 的 UTF-8 字节 —— 汇编器不得解释、重编码或规范化它们。因此内容处理不在转码范围内，除显式排除外不构成本决策的一部分。

## 2. 决策

采用**内部全 UTF-8，转码仅局限于平台非原生 UTF-8 的边界**。具体地，新增 `compat` 模块（`src/compat.{h,c}`）成为「UTF-8 ↔ 平台原生」转换发生的唯一位置；其余一切都调用其包装。

### D1 路径层 —— UTF-8 安全包装替换每个 ANSI 调用点

- `fopen_utf8(path, mode)` —— Windows 经 `MultiByteToWideChar (CP_UTF8, …)` 把 `path`/`mode` 转为宽字符并调用 `_wfopen`；POSIX 原样透传到 `fopen`。
- `tatum_fullpath_utf8(path)` —— Windows 用 `_wfullpath`（宽）替代 ANSI `_fullpath`；POSIX 用 `realpath`。
- `tatum_stat_isreg(path)` —— Windows 用 `_wstat64`；POSIX 用 `stat` + `S_ISREG`。

全树所有 38 个 `fopen` 调用点，以及三个规范化/stat 助手（`lang_exec.c` 的 `canonicalize_path`、`preproc_func.c` 的 `pf_abs_if_exists`、`preproc_cond.c` 的 `file_is_readable`），都切换为这些包装。`outfile.c` 的 `same-file` 检查与临时/原子写路径从 `CP_ACP`/`*A` Win32 API 切换到 `CP_UTF8`/`*W` API。

### D2 命令行层 —— `GetCommandLineW` + `CommandLineToArgvW`，保留 `main`

`tatum_argv_utf8(argc, argv, &n)` 用 `GetCommandLineW()` 重新获取命令行并用 `CommandLineToArgvW()` 拆分，然后用 `WideCharToMultiByte(CP_UTF8, …)` 把每个宽参数转为 UTF-8。这完全绕开 CRT 的 ANSI 转换并恢复原始字符。在 POSIX 上原样返回 `argv`（已是 UTF-8）。`tatum_argv_free` 在 Windows 上释放数组，在 POSIX 上是空操作。

四个可执行程序保持其 `int main(int argc, char **argv)` 签名：每个 `main` 成为薄包装，获取 UTF-8 argv 后委托给先前的函数体（重命名为 `<tool>_main_run`）。无 `wmain`，无 `/SUBSYSTEM:WINDOWS` / `WinMain` —— 二进制保持控制台子系统程序。

### D3 控制台层 —— 输出用 `_O_U8TEXT`，输入用 `SetConsoleCP`

`tatum_console_utf8()`（由 `cli.c` 与 `dbg.c` 早期各调用一次）把控制台视为约束不同的两半：

**输出（stdout/stderr）** —— 仅当底层句柄是控制台时（对 `_get_osfhandle` 的 `GetConsoleMode` 成功）设置 UCRT 的 `_O_U8TEXT` 流模式：

- 控制台句柄：CRT 把窄 UTF-8 字节转码为 UTF-16 并经 `WriteConsoleW` 写出，因此无论控制台代码页（936 或 65001）显示都正确，且输出代码页不被改动；
- 重定向/管道句柄：**不**设置该模式，字节原样写出（UTF-8）。这还绕开一个 UCRT 缺陷——`_O_U8TEXT` 写路径在非控制台句柄上崩溃（`corecrt_internal_stdio.h` 的 `write_text` 内部）。

**输入（stdin）** —— 设置 `SetConsoleCP(CP_UTF8)`，记录旧值并经 `atexit` 恢复。这是控制台全局状态，但不可避免：raw 模式经 `ReadConsoleInputW`（UTF-16，与代码页无关）读取，而 VT 字节路径（`ReadFile`）与行模式 `fgets` 回退都以控制台**输入**代码页交付字节；没有 65001 它们会把 GBK 字节喂给解析 UTF-8 的前端。被 kill 的进程会留下已设置的输入代码页 —— 与先前实现相同的已知限制。

`_O_U8TEXT` 需要 UCRT（MSVC 2015+ / clang-cl）；在旧 msvcrt（MinGW 默认）上 `_setmode` 失败且输出静默回退到旧行为。在 POSIX 上该函数是空操作（终端是字节流；编码由 locale 负责）。

## 3. 替代方案与拒绝理由

| 方案 | 拒绝理由 |
| --- | --- |
| `wmain` / `wWinMain` 入口点 | 改变全部四个二进制的公开入口签名；对期望标准 `main` 的任何工具或调用者无帮助；恢复 argv 但 `fopen`/`_fullpath`/`_stat64` 仍是 ANSI，故路径层反正仍需 D1 包装。 |
| `/SUBSYSTEM:WINDOWS` + `WinMain` + `GetCommandLineW` | 需要把子系统切离控制台，改变进程与控制台的附着并使 stdio 设置复杂化；当普通 `main` 中的 `GetCommandLineW` 即可工作时，明确拒绝为不必要重构。 |
| 全局**输出**代码页切换（`SetConsoleOutputCP(65001)` + `atexit` 恢复） | 输出代码页是跨进程共享状态：改动它污染调用者的 shell 显示，进程崩溃或被 kill 时无法恢复，且 Windows 7 的 65001 输出代码页有历史渲染 bug。`_O_U8TEXT` 的 `WriteConsoleW` 路径在不触碰代码页的情况下产生同样逐流的显示结果。（**输入**代码页切换 `SetConsoleCP(65001)` 保留 —— 见 D3 —— 因为 raw `ReadFile`/`fgets` 控制台路径没有流模式等价物。） |
| 读取时转码源内容 / `db` 操作数 | 违反面向字节模型：UTF-8 源中的 `db "好的"` 必须原样发射 UTF-8 字节。重编码源或字符串操作数会静默改变发射字节并破坏往返保真。 |
| `_O_U16TEXT`（UTF-16 流模式） | 迫使程序向 stdout 写 UTF-16 宽字符串，与内部 UTF-8 不变式矛盾，且仍需在每个写出点做 UTF-8→UTF-16 转换而非在边界做一次。 |

## 4. 影响

**正面**

- 非 ASCII（CJK 等）源路径、`--include`/`-I`/输出路径、归档成员与命令行参数在 936 系统、Windows 7 与 10/11 上都得以保留。
- UTF-8 源中的 `db "好的"` 原样发射 UTF-8 字节 —— 无内容转码。
- 重定向/管道输出保持逐字节 UTF-8（脚本与 golden 文件不受影响），而交互控制台输出在 936 终端上正确渲染。
- 输出代码页永不被改；唯一全局改动是输入代码页，正常退出时恢复。（被 kill 的进程只留下已设置的输入代码页。）
- 所有转码局限于 `compat.c`，使平台边界可在单一文件中审计。

**负面**

- `_O_U8TEXT` 仅 UCRT：在 MinGW 旧 msvcrt 上控制台路径静默回退到旧（936 上乱码）行为，故 Windows 控制台正确性并非跨所有工具链一致。（MSVC 构建 —— 项目主要与 CI 基线 —— 不受影响。）
- 输入代码页仍被全局改动（`SetConsoleCP`），仅正常退出时恢复；被硬 kill 的交互会话会留下已设置值（raw `ReadFile` 输入路径的既有局限）。
- `tatum_argv_utf8` 在 Windows 上分配第二个 argv 数组（每进程一份额外拷贝）；`CommandLineToArgvW`/`LocalFree` 依赖给 Windows 链接行增加 `shell32`。
- 多两个概念需区分（`fopen_utf8` vs `fopen`、`tatum_argv_utf8` vs 原始 `argv`）；未来编辑若重新引入裸 `fopen` 或 `_fullpath`，只在 Windows 上静默重开 bug，而那正是 CI 最难捕获之处。

## 5. 复审触发条件

满足以下任一条件时重新评估本决策：

- `src/` 中出现新的裸 `fopen`、`_fullpath`、`_stat64` 或 `*A` 后缀 Win32 路径调用（对 `\bfopen\(` / `_fullpath` / `_stat64` / `CP_ACP` / `CreateFileA` / `MoveFileA` 等的 grep 在 `compat.c` 之外应保持为空）。
- 项目放弃 Windows 7 支持，此时 UTF-8 ACP（`setlocale` / manifest `activeCodePage`）成为 D2/D3 边界工作的可行更简替代。
- 新增可执行入口点却未把其 argv 路由经过 `tatum_argv_utf8`。
- MinGW 成为受支持的 Windows 构建目标（此时必须重新审视 D3 中的 `_O_U8TEXT` 回退，因为旧 msvcrt 会让 936 控制台误解码）。

## 6. 依据

- `src/compat.h` / `src/compat.c` —— 单一转码边界。
- `src/console.c` / `src/console.h` —— `_O_U8TEXT` 流模式理据。
- `src/main.c`、`src/link/link_main.c`、`src/ar/ar_main.c`、`src/dbg.c` —— 入口包装。
- `src/CMakeLists.txt` —— `CommandLineToArgvW` 的 `shell32` 链接依赖。
- `tests/unit/CMakeLists.txt` —— `test_config` 直接编译 `compat.c`。
