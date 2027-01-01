<!-- markdownlint-disable MD033 -->
<div align="right">

[English](README.md) · **简体中文**

</div>

# Tatum

[![License](https://img.shields.io/badge/license-Proprietary-red.svg)](LICENSE) [![Version](https://img.shields.io/badge/version-0.1.0-blue.svg)](docs/development-status.md)

[![Build Status](https://img.shields.io/github/actions/workflow/status/hexminds/tatum/ci.yml?label=build)](https://github.com/hexminds/tatum/actions/workflows/ci.yml) [![Tests](https://img.shields.io/github/actions/workflow/status/hexminds/tatum/ci.yml?label=tests)](https://github.com/hexminds/tatum/actions/workflows/ci.yml)

![Language: C](https://img.shields.io/badge/language-C-orange.svg) ![C Standard](https://img.shields.io/badge/C-C11-orange.svg) ![Language: Python](https://img.shields.io/badge/language-Python-blue.svg) ![CMake](https://img.shields.io/badge/CMake-%E2%89%A53.21-blue.svg) ![Platforms](https://img.shields.io/badge/platform-Windows%20%7C%20Linux%20%7C%20macOS-lightgrey.svg)

Tatum 是一个用 C11 实现的 x86 汇编工具链：`tatum` 完成宏预处理、汇编、目标文件生成与反汇编，`tatum-dbg` 提供交互式前端，`tatum-link` 负责链接，`tatum-ar` 负责把 OMF 目标文件打成 Microsoft Library。不引入第三方运行时依赖，可在 Windows / Linux / macOS 上构建使用。设计目标是同一份源码在任何平台上产出同一份字节。

> 设计取向：**语法清晰、行为可解释、易于扩展**。不追求与既有汇编器语法兼容，但提供可选的 NASM 方言（`--syntax nasm`），以逐字节对拍为判据。

- 版本：`0.1.0`（pre-1.0，命令行与目标文件细节仍可能调整）
- 状态快照：2026-12-23 — 1873 个助记符 / 4243 个编码形式、8 种输出格式、602 个带码诊断、CTest 324 项。当前进度见 [`docs/development-status.md`](docs/development-status.md)。
- 文档中心：<https://tatum.hexminds.com>
- 社区：见 [`COMMUNITY.md`](COMMUNITY.md)。首期只运营 GitHub Discussions/ Issues；当前不接收外部代码贡献，安全漏洞走私密报告。
- 参与开发：先读 [`CONTRIBUTING.md`](CONTRIBUTING.md)、[`docs/onboarding/README.md`](docs/onboarding/README.md) 与[`docs/roles.md`](docs/roles.md)。外部开发者先确认许可与书面授权边界。

## 能力

| 领域 | 说明 |
| --- | --- |
| 执行模式 | 默认（预处理 + 汇编）、`-E`/`--preprocess`（只展开并写出文本）、`--no-preprocess`（直接汇编已展开输入，仅 `nasm`/`masm`/`asm86`）、`--emit-asm`（输出规范化语句 IR） |
| 宏系统 | `%define`、`%macro`、`%assign`、`%rep`、`%include`、条件汇编、上下文栈、字符串指令、预处理器函数与谓词 |
| 指令编码 | 16 / 32 / 64 位模式；传统映射 + VEX + EVEX；AVX-512F 主体与 BW/DQ/CD/VL 扩展、掩码寄存器、元组类型、gather/scatter；x87、SSE、3DNow!、`0F` 多字节映射 |
| CPU 门控 | `cpu 8086` / `286` / `386` 等能力分级，超范围指令按级拒绝 |
| 输出格式 | `bin`、`elf32`、`elf64`、`win32`、`win64`、`macho32`、`macho64`、`omf`；节、符号、重定位、`global`/`extern` 与符号类型 |
| 调试信息 | `-g`：ELF / Mach-O 用 DWARF 3，COFF 用 CodeView 8；`llvm-symbolizer` 与 `link.exe /DEBUG` 可直接消费 |
| 诊断 | 602 个带码诊断（`AR`/`AS`/`CL`/`DB`/`DC`/`DS`/`EX`/`IO`/`LK`/`LX`/`OB`/`PA`/`PP`/`SY` 共 14 个阶段前缀）；warning/note 可按码或前缀抑制，error 不可抑制 |
| 辅助输出 | `-l` 清单（地址、字节、符号表、交叉引用）、`-M` Make 依赖、`--emit-asm`、`--dump-tokens`、`--show-config` |
| 配置 | `tatum.jsonc`（默认读取，`--no-config` 关闭）+ 同名命令行选项覆盖 |
| 链接 | `tatum-link`：COFF/ELF/Mach-O 与 16/32 位 OMF 输入，输出 PE32/PE32+、ELF32/ELF64、Mach-O 32/64、MZ EXE 与 `.COM`；PE 的 DLL 直接导入桩（含 `-L`/`System32` `-l <name>[.dll]`）、PE32+ SEH 异常目录（`.pdata`/`.xdata`）与 OMF 的 `-l` 按需拉取（ADR-0219～ADR-0225） |
| 归档 | `tatum-ar`：`r` 创建或合并（同名成员原位替换）、`d` 删除、`t` 列成员、`x` 提取；把 OMF、COFF 与 ELF64 成员打成 `!<arch>` 归档，产物供 `tatum-link -l` 直接消费（ADR-0226/0227） |
| 反汇编 | `--disasm` 处理 flat binary（16/32/64 位）；`tatum-dbg` 是 DOS DEBUG 风格的交互式前端 |
| 终端配色 | 诊断与 `--disasm` 可按 17 个角色着色；`./tatum-theme.jsonc`（JSONC）覆盖任意角色的 SGR；默认 `auto`，管道/重定向/`NO_COLOR` 下自动关闭、输出逐字节不变（ADR-0103） |
| 交互行编辑 | `tatum-dbg` 在终端里自己做行编辑与**实时高亮**：方向键/Home/End/Ctrl-A-E-K-U-W、`↑` 历史、UTF-8 宽字符折行、括号粘贴；非终端时整条退回 `fgets`（ADR-0104） |
| NASM 方言 | `--syntax nasm`：对齐 NASM 3.02 的词法与伪指令（`equ`、`section align=`、`[es:di]`、`default rel`、`wrt ..gotpc`、`struc`、`incbin` 等），少数刻意偏离登记在 ADR |
| MASM 方言 | `--syntax masm`：ASM86 内核 + 大小写不敏感符号、`MACRO`/`LOCAL`/`FOR`/`FORC`/`REPEAT`/`IF`/`IFDEF`、`STRUCT`/`UNION`/`RECORD`/`TYPEDEF`、`PROC`/`LOCAL`/`USES`/`PROTO`/`INVOKE`/`ADDR`、`.MODEL`/简化段/`GROUP`、HLL（`.IF`/`.WHILE`/`.REPEAT`）、`OPTION`、`PROC FRAME`/SEH（`.pdata`/`.xdata`）及 `-f omf`/`win32`/`win64` 目标文件输出（`ADR-0217`、`ADR-0231`、`ADR-0236`、`ADR-0237`） |

## 快速开始

环境要求：C 编译器（MSVC 2019+ / GCC 9+ / Clang 10+）、CMake ≥ 3.21、Python 3.10+（仅生成器与检查脚本，只用标准库）。

```sh
# 统一入口：固化并行度、清理代理与 PYTHONPATH（推荐）
python tools/build.py            # Debug 全量（Ninja 预设 `debug`）
python tools/build.py -c release # Release 全量（Ninja 预设 `release`）

# 等价的 CMake 预设命令（首次配置会自动启用本地 git core.hooksPath=.githooks）
cmake --preset debug             # 配置 build/debug（Ninja 单配置）
cmake --build --preset debug     # 构建

# 若仅修改文档、不运行 CMake，可直接启用提交钩子：
#   git clone -c core.hooksPath=.githooks <repo-url>   # 或运行 python tools/setup_hooks.py
```

产物：`build/debug/bin/`（或 `build/release/bin/`）下的 `tatum`、`tatum-dbg`、
`tatum-link` 与 `tatum-ar`（Windows 带 `.exe`），均为单文件、静态链接、只依赖 C 运行库。

### 第一个程序

```asm
// hi.asm
// 默认方言中 ; 是同行语句分隔符，行注释用 // 或 /* */；
// 使用 --syntax nasm 时 ; 才按 NASM 习惯作为行注释。
bits 16
db "Hi"
```

```sh
tatum hi.asm                 # 无 -o 时按输入名派生：hi.bin
od -An -tx1 hi.bin           # 48 69
```

### 生成 64 位 ELF 目标文件

```asm
// hello.asm
bits 64
global _start
section .text
_start:
        mov eax, 60
        ret
```

```sh
tatum -f elf64 -g -o hello.o hello.asm
tatum -f elf64 -g -l hello.lst hello.asm   # 同时写清单 hello.lst
```

清单节选：

```text
    4  00000000                           _start:
    5  00000000  B8 3C 00 00 00           mov eax, 60
    6  00000005  C3                       ret
```

### 宏展开与反汇编

```asm
// macro.asm
%define GREETING "Hi"

db GREETING
```

```sh
tatum -E macro.asm                        # 只做宏展开：db GREETING → db "Hi"
tatum --disasm --disasm-bits 64 code.bin  # 反汇编 64 位 flat binary
tatum-dbg                                 # 交互式逐行汇编（DEBUG 风格）
```

## 常用选项

| 选项 | 作用 |
| --- | --- |
| `-f, --format <fmt>` | `bin`（默认）/ `elf32` / `elf64` / `win32` / `win64` / `macho32` / `macho64` / `omf` |
| `-E, --preprocess` / `--no-preprocess` | 展开后即停并写文本 / 直接汇编已展开输入（仅 `nasm`/`masm`/`asm86`） |
| `--syntax <tatum\|nasm\|asm86\|masm>` | 默认 `tatum`；`nasm` 切换为 NASM 3.02 对齐方言，`asm86` 为 ASM86/PCBIOS 子集，`masm` 为 MASM 兼容方言 |
| `--compat <none\|asm86\|asm86-v2>` | 与 `--syntax` 正交的编码兼容（`asm86`/`asm86-v2` 复现 ASM86 形式选择） |
| `--rom-size` / `--rom-fill` / `--rom-checksum` | `asm86`/`masm` + `-f bin` 的 ROM 映像控制（尺寸窗口、填充字节、末尾校验和） |
| `--emit-doc <html\|markdown\|json>` | `--syntax=tatum`：扫描文档注释并输出 API 参考而非汇编 |
| `-g, --debug-info` | 生成 DWARF（ELF/Mach-O）或 CodeView（COFF）调试信息 |
| `-l, --list <file>` | 写清单；`-` 表示 stdout |
| `-I` / `-D` / `-p` | 包含目录 / 预定义宏 / 元语句前缀 |
| `--suppress <spec>`、`-Wno-<spec>`、`-Werror=<spec>` | 按码或前缀抑制、降级、升级诊断 |
| `--max-depth` / `--max-include` / `--max-rep` / `--max-errors` | 递归、包含、重复与报错数量上限 |
| `--show-config <default\|actual>` | 输出内置默认配置或生效配置（JSON） |
| `--branch-relax <auto\|none>` | 分支是否自动松弛到最短编码 |
| `-O <n>` | 优化档位：`0`、`1` 或 `2` 及以上（默认 `-O2` 档；`-O0`/`-O1` 复现 NASM 更严的形式选择） |

完整选项见 `tatum --help`，语义与示例见
[`docs/guide-user-manual.md`](docs/guide-user-manual.md) 第 2 章。

## 目录结构

```text
src/            C 源码：preproc、lexer、parser、IR、执行器、编码器、对象格式、
                DWARF / CodeView、反汇编、诊断、配置、tatum-dbg、链接器与归档工具
include/tatum/  公共 API 头（库化预留）
tools/          insns.dat / regs.dat / cpus.dat 数据表与生成器、build.py、
                基准脚本、语料与探针
tests/          C 单元测试、Python 黑盒测试（unit_tests.py 等）、golden、
                NASM 对拍矩阵、fuzz
docs/           规范、设计、ADR、计划、流程与开发状态（入口 index.md）
website/        VitePress 文档中心
.ai/            任务卡、会话交接、Bug 台账（版本受控）
```

## 构建与测试

```sh
python tools/build.py -c both --test   # Debug + Release 构建并各跑全量 CTest
ctest --test-dir build/debug --output-on-failure
python tests/unit_tests.py             # 黑盒测试，自动查找最近构建的 tatum
python tests/unit_tests.py -k aranges  # 按名称过滤
python tools/build.py --asan --test    # ASan 树（build-asan）+ fuzz_smoke
```

提交门禁（提交前必须全绿）。`python tools/verify.py --docs-only` 跑权威的 T0 八道门禁，
也是 pre-commit 钩子实际执行的内容；其背后的单个脚本如下：

```sh
python tools/check_docs.py               # 文档结构、frontmatter、ID 引用
python tools/doc_version.py --check      # 版本号递增规则
python tests/gen_diag_codes.py --check   # 诊断码表与调用点覆盖
python tools/gen_test_docs.py --check    # 测试用例索引为最新
python tests/check_doc_cpu_names.py      # 文档中的 CPU 名合法
python tests/check_insn_tables.py        # 指令表与生成物一致
python tests/check_lexer_dfa.py          # 词法 DFA 文档与实现一致
python tools/check_arch_docs.py          # src/ 编译单元与可执行目标与设计文档一致
```

NASM 兼容性三判据（需要本机有 `nasm`）：

```sh
python tests/compare_nasm/nasm_syntax_matrix.py
python tests/compare_nasm/nasm_macro_matrix.py
python tools/e2e/nasm_syntax_corpus.py
```

CI 在 Ubuntu 上跑 Debug/Release 双配置构建与全量 CTest；文档由 `docs-ci`
做校验，文档中心统一发布到 <https://tatum.hexminds.com>（hexminds.com
服务器，见 [`docs/operations.md`](docs/operations.md) §5.1），
不依赖 GitHub Actions 发布。

## 文档

| 文档 | 内容 |
| --- | --- |
| [`docs/index.md`](docs/index.md) | 文档地图与阅读顺序 |
| [`docs/charter.md`](docs/charter.md) | 愿景、范围、Non-goals、不变量 |
| [`docs/guide-user-manual.md`](docs/guide-user-manual.md) | 用户手册：命令行、宏、伪指令、寻址、示例 |
| [`docs/syntax-v0.1.md`](docs/syntax-v0.1.md) | 语法与语义规范（权威） |
| [`docs/macro-system.md`](docs/macro-system.md) | 宏系统语义与展开算法 |
| [`docs/design-object-files.md`](docs/design-object-files.md) | 目标文件与调试信息布局 |
| [`docs/design-disassembler.md`](docs/design-disassembler.md) | 反汇编器设计 |
| [`docs/diagnostics.md`](docs/diagnostics.md) | 诊断码表（生成物） |
| [`docs/adr/`](docs/adr/) | 架构决策记录（当前 261 条） |
| [`docs/development-status.md`](docs/development-status.md) | 当前阶段、下一步与关键数字 |

## 参与开发

本仓库以「决策先于实现」组织：

1. 先读 [`AGENTS.md`](AGENTS.md)（协作契约、优先级、变更分级）与
   `docs/development-status.md`，再读最新交接 `.ai/sessions/`。
2. 黄区及以上改动必须先有 `Accepted` 的 ADR 与 `status: Confirmed` 的任务卡（`tracking/task-cards/TC-<三位>-<slug>.md`），卡内写清改动点、取向、影响面、被否方案与验证方式。
3. 正确性相关改动先写失败测试；提交前跑构建、测试与全部提交门禁。
4. 提交信息格式：`<type>(<scope>): <编号锚点> <描述>`，type 取
   `feat`/`fix`/`perf`/`refactor`/`test`/`docs`/`build`/`ci`/`chore` 等，
   编号锚点（TC / ADR）必须保留。

本机环境相关的坑（代理变量、`PYTHONPATH`、CMake 路径、并行构建）见
[`docs/operations.md`](docs/operations.md) §3。

## 已知限制

- 链接器覆盖 PE32/PE32+、ELF32/ELF64、Mach-O 32/64、MZ EXE 与 `.COM`；不做 `.reloc`/ASLR、增量链接、异常/展开表与调试信息生成。归档工具 `tatum-ar` 可打包 OMF、COFF 与 ELF64 成员；`u`/`q`/`s` 成员与 Mach-O 归档不支持。
- `-O <n>` 接受 `0`、`1` 或 `2` 及以上（默认 `-O2` 档）；`-O0`/`-O1` 复现 NASM 更严的形式选择。
- 默认方言中 `;` 是同行语句分隔符而非注释，行注释用 `//` 或 `/* */`；需要 NASM 习惯时用 `tatum --syntax nasm`（`tatum-dbg` 目前没有该选项）。
- `--syntax nasm` 是逐字节对齐的方言，不是完整兼容层；刻意偏离见 [`docs/syntax-v0.1.md`](docs/syntax-v0.1.md) 与相关 ADR。
- 反汇编只接受 flat binary，默认 16 位，需显式 `--disasm-bits 32|64`。
- 未链接的 COFF 对象单独交给 `llvm-symbolizer` 只能得到 `??:0:0`（缺节基址），经 `link.exe /DEBUG` 链接后可解析出源码行。
- 调试信息的收口情况：`.file` aux 的文件名只有 18 字节，长路径会截断（完整路径保留在 f3，见 [`ADR-0102`](docs/adr/0102-debug-consumer-compatibility.md) §6）；PDB 侧只用 `link.exe /DEBUG` + `llvm-symbolizer` 验证到「链接产物能读出源码行」，尚未做 `llvm-pdbutil` 或调试器单步的深度核对。

## 许可

Tatum 是**专有软件**，保留所有权利。仓库根目录的 [`LICENSE`](LICENSE) 是唯一的授权依据：除版权持有人另行签署的书面协议外，不授予使用、复制、修改、分发、再许可或出售本软件及其衍生作品的任何权利。许可咨询请联系 Hexminds Corporation（北京海客汇智科技有限公司）。

仓库内含两处第三方组件，按其自身许可授权，就这两处而言**优先于** `LICENSE`：

- `src/nasm_use_pkgs.h` —— NASM 标准宏包，BSD-2-Clause（Copyright 1996-2025
  The NASM Authors）；文件头的许可与版权声明不得删除或修改。
- `tests/corpus/libjpeg-turbo-simd/` —— 测试语料，zlib License，组件级说明见
  该目录下的 `LICENSE.md`。
