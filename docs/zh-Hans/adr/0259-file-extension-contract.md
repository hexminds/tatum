---
title: "把源扩展名标准化为 .asm/.ttm，并对带 NASM/MASM 方言的 .ttm 给出警告（L2）"
adr_id: ADR-0259
version: 0.1
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-22
category: decision
source_of_truth: false
---

# ADR-0259 把源扩展名标准化为 `.asm`/`.ttm`，并对带 NASM/MASM 方言的 `.ttm` 给出警告（L2）

- **状态**：Accepted（2026-12-22）
- **日期**：2026-12-22
- **范围**：CLI 契约 + 仓库测试文件命名 —— 源文件扩展名、`.ttm` + `--syntax=nasm|masm` 警告，以及移除遗留的 `.tasm` 扩展名。
- **相关**：ADR-0072（默认前端为 `lang`）、ADR-0074 / ADR-0162 / ADR-0217（`--syntax` 方言）、ADR-0241（lang `#include`/`#import`）、ADR-0258（`design-frontends.md` 拥有输出/CLI 契约）。

## 1. 背景与问题

仓库混用了三种源文件扩展名。`.ttm` 已是 tatum 原生扩展名 —— `tests/manual/boot_atalanta/{mbr,loader}.ttm` 与 VSCode 语法（`tools/gen_vscode_grammar.py`，`fileTypes: ["ttm"]`）都在用 —— 而 `.asm` 已用于 NASM 方言源（`tests/fuzz/seeds/*.asm`、`tests/corpus/**/*.asm`）。但黄金测试语料在 `tests/golden/cases/` 与 `tests/golden/fail_cases/` 中仍对约 160 个用例文件使用第三种遗留扩展名 `.tasm`，且多份文档把 `.tasm` 当作规范名引用。

随之有两个问题。第一，扩展名集合不一致：读者无法从扩展名判断文件是 tatum 原生（用 `#` 指令）还是 NASM 方言兼容，而 `.tasm` 两者都不是。第二，CLI 从不警告用户对 `.ttm` 文件最可能犯的错 —— 用 `--syntax=nasm` 或 `--syntax=masm` 覆盖其方言，这对 tatum 原生源几乎总是错的，但目前被静默接受。工具已接受任意扩展名（CLI 从不校验它；`derive_output_name()` 仅剥离最后一个扩展名），所以「支持 `.asm`/`.ttm`」是命名与警告契约，而非新解析器。

## 2. 决策

把源扩展名标准化为两种、移除 `.tasm`，并新增一条非致命警告。

1. **两种规范源扩展名**：`.asm`（NASM 方言兼容汇编）与 `.ttm`（tatum 原生源，可用 `#` 指令）。`.tasm` 全仓库移除。
2. **前端从不按扩展名选择**（与 ADR-0072 不变）：`.asm` 与 `.ttm` 都默认 `lang` 前端；`--frontend`/`-a`/`-E` 保持其既有的显式含义。不新增隐式分发。
3. **`.ttm` + NASM/MASM 方言警告**：当输入文件路径以 `.ttm` 结尾（大小写不敏感）且 `--syntax=nasm` 或 `--syntax=masm` 生效时，发出警告 `CL025`（严重级 `DIAG_WARNING`）但继续编译；退出码不变。对标准输入（`-`）跳过该警告，因为无文件名可判断。

### D1 重命名规则（按内容）

现有 `.tasm` 文件按内容重命名：文本含 tatum `#` 指令（`#macro`、`#for`、`#while`、`#const`、`#var`、`#import`、`#if`、`#break`、…）的文件变为 `.ttm`；其余文件变为 `.asm`。这会把 8 个文件归类为 `.ttm`（`cases/lang_basic`、`cases/lang_doc`、`cases/lang_dump_tokens`、`fail_cases/lang_break_outside`、`fail_cases/lang_multi_exec`、`fail_cases/lang_multi_parse`、`fail_cases/lang_redefinition`、`fail_cases/lang_trace`），其余约 160 个为 `.asm`。模板 `cases/include_abs.tasm.in` 变为 `include_abs.asm.in`。

### D2 警告实现

- 新诊断码 `CL025` 在 `src/diag_codes.def`（事实源；`src/diag_codes_table.h` 由 `tests/gen_diag_codes.py` 重新生成）中登记为 `DIAG_WARNING`。
- 在 `cli_run()` 中于前端归一化之后、现有 `--syntax`/格式校验之后，经 `diag_warn_c("CL025", a->input, -1, ...)` 发出 —— 与反汇编器（`DS005`）相同的无行号模式。

## 3. 替代方案与拒绝理由

| 选项 | 拒绝理由 |
| --- | --- |
| 把 `.ttm` + `--syntax=nasm|masm` 设为硬错误 | 需求明确是「警告但允许」；硬错误会破坏有意覆盖方言的现有 tatum 原生文件，并把可恢复的错误变成失败的构建。 |
| 按扩展名自动选 `--syntax`（`.ttm` 强制 `tatum`，`.asm` 强制 `nasm`） | 隐式魔法：它会静默覆盖显式 `--syntax`，并违背 ADR-0072/ADR-0074「方言是显式覆盖，前端从不从名字推断」的模型。 |
| 保留 `.tasm` 与 `.asm`/`.ttm` 并列 | `.tasm` 既非已确立的 tatum 原生扩展名（`ttm`），也非 NASM 惯例；保留它会延续本决策要消除的三扩展名歧义。 |
| 对每个 `.ttm` 文件无条件警告，不管 `--syntax` | 默认 `tatum` 方言下的 `.ttm` 文件是正常情形，必须保持静默；警告只针对几乎肯定错误的方言覆盖。 |

## 4. 影响

**正面**

- 一套规范命名约定：`.asm` = NASM 方言源，`.ttm` = tatum 原生源，与 `tests/manual/boot_atalanta/`、VSCode 语法和 `tests/fuzz/seeds/` 已用的相符。
- `.ttm` + NASM/MASM 不匹配 —— tatum 原生文件最可能的单一误配置 —— 现在在不阻断编译的情况下浮出。

**负面**

- 一次性改动：约 160 个用例文件被重命名，`tests/golden/CMakeLists.txt`、`tests/test-cases.cmake`（及其分文件）以及重新生成的 `docs/test-cases.md` 中对它们的每处引用在同一提交中变更。
- 合法地用 `--syntax=nasm|masm` 跑 `.ttm` 源的用户现会在 stderr 看到警告；若确是有意，可经现有警告抑制机制（ADR-0057）抑制。

## 5. 复审触发条件

满足以下任一条件时重新评估本决策：

- 引入第三种源扩展名，或 `.tasm` 在测试用例或文档中重现。
- `.ttm` + `--syntax=nasm|masm` 组合被报告为合法且常见的工作流（则警告可能需要收窄或可移除）。
- 前端某天按文件扩展名自动选择（那将取代 D2 与 ADR-0072 的默认）。

## 6. 依据

- `src/cli_run.c` —— `derive_output_name()`（扩展名剥离）及前端/`--syntax` 归一化与校验序列。
- `src/cli_args.c` —— `--syntax <tatum|nasm|asm86|masm>` 选项（默认 `tatum`）。
- `src/diag_codes.def` —— 诊断码登记表；`CL024` 是当前最大 `CL` 码（`DIAG_WARNING`）。
- `tests/manual/boot_atalanta/*.ttm`、`tools/gen_vscode_grammar.py` —— 既有的 `.ttm` 约定。
