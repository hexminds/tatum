---
title: "围绕 `--syntax` 方言统一 CLI，移除 `--frontend` 与 `-a`/`--assemble`（L2）"
adr_id: ADR-0260
version: 0.4
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-23
category: decision
source_of_truth: false
---

# ADR-0260 围绕 `--syntax` 方言统一 CLI，移除 `--frontend` 与 `-a`/`--assemble`（L2）

- **状态**：Accepted（2026-12-23）
- **日期**：2026-12-23
- **范围**：CLI 契约（INV-07）、公开 C API（`include/tatum/tatum.h`）、方言/宏隔离、原生 `-D` 与 `-E` 支持、`asm86` 预处理器对齐、诊断、测试 harness，以及前端文档（`docs/design-frontends.md`、`docs/keywords.md`、`docs/macro-system.md`）。
- **取代**：ADR-0006（单二进制两个前端）、ADR-0071（`--frontend=asm` / `-a` 管线标志）、ADR-0072（默认前端选择）。
- **相关**：ADR-0074（`--syntax=nasm`）、ADR-0162（`--syntax=asm86`）、ADR-0217（`--syntax=masm`）、ADR-0231（MASM 预处理器）、ADR-0241（`#include`/`#import`/`-M`）、ADR-0243（操作数参数类别）、ADR-0244（`#ident` 推迟）、ADR-0258（`design-frontends.md`）、ADR-0259（`.asm`/`.ttm` 扩展名与 `CL025`）。

## 1. 背景与问题

Tatum 目前暴露了两个相互重叠的 CLI 轴：

- `--frontend <preproc|lang|asm>`（外加别名 `-a`/`--assemble` 与 `-E`/`--preprocess`），默认为 `lang`。
- `--syntax <tatum|nasm|asm86|masm>`，默认为 `tatum`。

这个 3 × 4 矩阵是从仓库历史中自然生长出来的（先是 `%` 预处理器，接着是原生 `#` 语言前端，然后是内存内管线，再是方言切换），如今制造了五个面向用户的问题：

1. **兼容方言的默认值失效**：CLI 默认值从 `asm` 切换到 `lang` 之后（2026-12-18），`tatum --syntax=nasm a.asm` 不再运行 `%` 预处理器（在 `%define`/`%macro` 上报 `AS165` 失败），`tatum --syntax=masm a.asm` 也不再运行 MASM 预处理器（在 `MACRO`/`REPT`/`IF` 上报 `AS282` 失败）。用户必须记住在 `--syntax=nasm|masm` 之外再传 `-a`。
2. **宏系统混淆（`%macro` 对 `#macro`）**：Tatum 有两套刻意不同的宏架构 —— 文本级兼容预处理器（NASM 3.02 的 `%`；MASM 的 `MACRO`/`IF`/`REPT`）与 `#` 前缀的卫生 AST/语句元编程（面向原生 `tatum`）。由于宏选择没有绑定到 `--syntax`，用户会在文档里看到 `%macro` 而默认模式却拒绝它，且 `--frontend=asm` 允许在同一个源文件里混用 `%macro` 与 `#macro`。
3. **`lang` 命名不透明**：`--frontend=lang` 对 `--frontend=asm` 把两个无关概念混在一起（管线停止点 vs 运行哪套宏语言）。对用户而言，`lang` 是个不直观的名字，与 `--syntax=tatum` 概念上重叠。
4. **原生 `tatum` 可用性缺口**：没有 `-a` 时，原生 `tatum` 目前忽略 CLI 的 `-D NAME[=VAL]` 定义（`src/lang_*.c` 从不读取 `opt->defines`），且 `-E` 无法为原生 `tatum` 源转储 `#` 展开后的汇编文本。
5. **文档与默认值漂移**：C API 里 `TatumOptions.frontend` 默认为 `TATUM_FRONTEND_PREPROC`（0），而 CLI 默认为 `lang`。同时，`docs/design-frontends.md` §1/§2 仍把 `lang` 描述为共享 `%` 宏、把 `--syntax=nasm` 描述为包含宏展开，与 `docs/macro-system.md` §1 及实现相矛盾。

由于 tatum 尚未切出第一个公开发布标签（`0.1.0`），这是在下游脚本锁定 `--frontend` 之前简化 CLI 与库契约的最低成本窗口。

## 2. 决策

退役 `--frontend`、`-a`/`--assemble` 以及面向用户的 `lang` 前端概念。保留 `--syntax` 作为汇编方言与宏/展开管线的唯一选择器，让四个方言在 `-E` 与 `-M` 上对称，并把 `-D` 接入原生 `tatum`。

### D1 直接移除 `--frontend` 与 `-a`/`--assemble`

- 从 `src/cli_args.c` 与 `src/cli_run.c` 移除 `--frontend`、`-a` 与 `--assemble`。
- 传入其中任何一个都作为未识别选项失败（`CL002`，退出码 2）。不保留任何兼容别名或弃用垫片。
- 在 `--help`、诊断与用户文档中退役 `preproc` / `lang` / `asm` 作为面向用户的模式名。

### D2 把宏系统与管线对称绑定到 `--syntax`

每个 `--syntax` 取值唯一决定汇编方言及其宏/展开阶段：

| `--syntax` | 目标源 | 生效的宏 / 展开阶段 | 默认管线 | `-E` 输出 | `-M` 依赖 |
| --- | --- | --- | --- | --- | --- |
| `tatum`（默认） | 原生 tatum（`.ttm`） | 卫生 `#` 展开（`#macro`、`#const`、`#var`、`#if`、`#for`、`#while`、`#include`、`#import`） | `#` 展开 → 汇编 | 展开后的纯汇编文本 | `#include` / `#import` |
| `nasm` | NASM 3.02 兼容（`.asm`） | NASM `%` 文本预处理器（`%define`、`%macro`、`%rep`、`%include`、…） | `%` 预处理器 → 内存内汇编 | `%` 展开后的文本 | `%include` |
| `masm` | MASM 兼容（`.asm`） | MASM 文本预处理器（`MACRO`、`REPT`、`IF`、`INCLUDE`、…） | MASM 预处理器 → 内存内汇编 | MASM 展开后的文本 | `INCLUDE` |
| `asm86` | IBM PC 5150 BIOS / ASM86（`.asm`） | MASM 文本预处理器（`masm` 与 `asm86` 都启用 `pp_set_masm`） | MASM 预处理器 → 内存内汇编 | MASM 展开后的文本 | `INCLUDE` |

**严格的宏隔离**：

- 在 `--syntax=tatum` 下，`%` 前缀指令（`%define`、`%macro`、`%include` 等，除适用的 `%line` 位置标记外）以 `AS165` 拒绝，并更新文案引导用户使用原生 `#` 指令或 `--syntax=nasm`。
- 在 `--syntax=nasm`、`--syntax=masm` 与 `--syntax=asm86` 下，tatum 原生的 `#` 元指令（`#macro`、`#const`、`#var`、`#if`、`#for`、`#while`、`#include`、`#import` 等）在词法器中被禁用（`meta_enabled = 0` 门控 `LANG_TOK_META` 的发射；`meta_prefix` 仍是元语句字符选择器且不动；注意按 ADR-0074，`#` 在 NASM 中仍是合法标识符字符）。在非 `tatum` 方言下使用 `#` 指令不得静默执行原生元编程。
- 在 `--syntax=asm86` 下，启用 MASM 文本预处理器（`src/preproc.c`：`syntax == TATUM_SYNTAX_MASM || syntax == TATUM_SYNTAX_ASM86`）**必须保持 IBM PC 5150 BIOS ROM 回归测试逐字节一致**（`--compat=asm86`、`--compat=asm86-v2`、`--rom-*`）。现有的、断言 `MACRO`/`IF`/`INCLUDE` 被拒绝的 `asm86` 负向测试需更新为反映共享的 MASM 预处理。
- `.ttm` + `--syntax=nasm|masm` 警告（`CL025`，ADR-0259）继续生效。

### D3 原生 `tatum` 的 `-D` 定义与 `-E` 卫生展开输出

- **`--syntax=tatum` 下的 `-D NAME` / `-D NAME=VAL`**：
  - 在 `lang_exec` 执行顶层模块之前，把每个 CLI/库定义（`opt->defines[0..n_defines-1]`）作为 `#const` 绑定注入顶层作用域。
  - `-D NAME`（不带 `=`）绑定 `NAME = 1`（int64），符合标准 C/NASM 惯例，并启用 `#if (defined(NAME))` 与 `#if (NAME)`。
  - `-D NAME=VAL` 用 tatum 整数字面量语法（十进制、`0x`/`0b`/`0o`、可选的 `-`/`+` 前缀）把 `VAL` 解析为整数常量。非法的标识符名或非整数值报告清晰诊断（`CL001` / `EX` 错误，非零退出），而不是被静默忽略。
  - 同名重复 `-D` 遵循 last-wins CLI 语义（与 `preproc` 一致）。
- **`--syntax=tatum` 下的 `-E` / `--preprocess`**：
  - 运行原生卫生 `#` 展开阶段（`lang_lex` → `lang_parse` → `lang_exec`），并把生成的 `LangIr` 语句列表渲染为展开后的纯汇编文本（复用 `--emit-asm` 使用的现有 `LangIr` 文本渲染器），写入 stdout，除非给了 `-o`。
  - 由于 `#macro`、`#for`、`#while`、`#if`、`#include` 与 `#import` 都在 `LangIr` 发射之前解析完毕，输出是自包含的汇编文本，不再含任何 `#` 指令，使原生 `tatum` 获得与 `nasm -E` / `gcc -E` 相同的检视工作流。
  - `--emit-asm` 仍作为显式的 IR 诊断转储受支持，使现有工具/测试继续干净地工作。

### D4 阶段与动作标志（`-E`、`--no-preprocess`、`-M`、`--emit-doc`、`-l`）

- **默认（无阶段标志）**：汇编到产物（`.bin` / `.o` / `.obj`），保留派生输出命名（ADR-0072 D2）与无 `-o` 时 stdin 的 `CL021`。
- **`-E`、`--preprocess`**：在方言的宏/展开阶段之后停止，写出展开文本（stdout，除非给 `-o`）。
  - 对**全部四个** `--syntax` 方言（`tatum`、`nasm`、`masm`、`asm86`）有效。
  - 与 `--no-preprocess`、`--emit-asm`、`--dump-tokens`、`--emit-doc`、`-g`、`-f <非 bin>`、`-M` 互斥（`CL006`）。
- **`--no-preprocess`**：跳过文本预处理阶段，直接汇编已展开的输入（用于两阶段流程，如 `tatum --syntax=nasm -E --line-markers a.asm -o a.pp && tatum --syntax=nasm --no-preprocess -l a.lst a.pp`）。
  - 对文本预处理方言（`nasm`、`masm`、`asm86`）有效。
  - 在 `--syntax=tatum` 下以 `CL007` 拒绝（没有可跳过的独立文本预处理阶段）；与 `-E` 或 `-M` 组合时以 `CL006` 拒绝。
- **`-M`、`--dependencies`**：发射去重后的 Make 依赖规则，而不是汇编。
  - 对**全部四个** `--syntax` 方言有效（`tatum`：`#include`/`#import`；`nasm`：`%include`；`masm`/`asm86`：`INCLUDE`）。
  - 与 `-E`、`--no-preprocess`、`--emit-asm`、`--dump-tokens`、`--emit-doc`、`-l`、`-g`、`-f <非 bin>` 互斥（`CL006`）。
- **`--emit-doc <html|markdown|json>`**：仅在 `--syntax=tatum` 下有效（取代原先的 `--frontend=lang` 检查；在 `nasm`/`masm`/`asm86` 下以 `CL007` 拒绝）。
- **`-l`、`--list <file>`**：当 `-E` 在文本预处理方言（`nasm`/`masm`/`asm86`）上生效时，发射预处理器列表；否则发射汇编列表（`tatum` 下的 `-E` 与 `-l` 互斥 `CL006`，同 `--emit-asm`）。

### D5 公开 C API（`include/tatum/tatum.h`）

用显式的执行模式枚举替换 `TatumOptions.frontend` 与 `TATUM_FRONTEND_*` 宏，其零值为默认的汇编模式：

```c
/* Execution mode (TatumOptions.mode, ADR-0260).
 * Expansion/preprocessing pipeline is selected by syntax:
 *   syntax = TATUM               -> hygienic '#' expansion then assemble
 *   syntax = NASM | MASM | ASM86 -> text preprocess then assemble in memory */
#define TATUM_MODE_ASSEMBLE 0            /* default: assemble to artifact */
#define TATUM_MODE_PREPROCESS 1          /* -E: stop after macro/expansion stage */
#define TATUM_MODE_ASSEMBLE_NO_PREPROC 2 /* --no-preprocess: assemble pre-expanded input (nasm/masm/asm86) */
```

- 移除 `TATUM_FRONTEND_PREPROC`、`TATUM_FRONTEND_LANG`、`TATUM_FRONTEND_ASM` 与 `TatumOptions.frontend`。
- 给 `TatumOptions` 增加 `int mode;`。零初始化的 `TatumOptions`（`mode = 0`、`syntax = 0`）现在表示「汇编原生 tatum 源」，把库默认值与 CLI 默认值统一起来。
- `src/preproc.c` 中的分发（`tatum_run_file` / `tatum_run_stream`）：
  - `syntax == TATUM_SYNTAX_TATUM`：
    - `TATUM_MODE_PREPROCESS` → `lang_run_stream()`，展开文本输出（与 `emit_asm` 相同的 IR 渲染路径）
    - `TATUM_MODE_ASSEMBLE` → `lang_run_stream()`
  - `syntax == TATUM_SYNTAX_NASM | TATUM_SYNTAX_MASM | TATUM_SYNTAX_ASM86`：
    - `TATUM_MODE_PREPROCESS` → `run_stream()`（`MASM` 与 `ASM86` 启用 `pp_set_masm`）
    - `TATUM_MODE_ASSEMBLE` → `run_pipeline()`（内存内 `run_stream_into` → `lang_run_text`）
    - `TATUM_MODE_ASSEMBLE_NO_PREPROC` → `lang_run_stream()`
- **内部命名边界**：内部 C 源文件名（`src/lang_*.c`、`src/lang_*.h`）与内部函数（`lang_run_stream`、`lang_lex`、`lang_parse` 等）**不**被本 ADR 重命名。退役 `lang` 适用于 CLI、公开 C API（`include/tatum/tatum.h`）、诊断文本与面向用户的文档；内部模块重构如需要可作为独立的 L1 工作另做。

### D6 诊断更新

- 更新 `src/cli_run.c` 中目前提及 `--frontend=lang`、`--frontend=asm` 或 `--assemble` 的 `CL006` / `CL007` 消息，改为引用汇编模式、`--syntax=<...>`、`-E` 或 `--no-preprocess`。
- 更新 `AS165`（当 `%` 前缀指令出现在 `--syntax=tatum` 下时），建议使用原生 `#` 指令或 `--syntax=nasm`。
- 当 `#` 元指令在 `nasm`/`masm`/`asm86` 下被禁用时，确保诊断干净（不崩溃、不静默执行 `#macro`）。

### D7 文档同步与测试套件迁移

本 ADR 一旦 `Accepted`，在同一实现批次中更新以下内容：

- **受控文档**（以及适用的 `docs/zh-Hans/` 镜像）：
  - `docs/design-frontends.md`：围绕方言驱动管线（`--syntax` + `TatumOptions.mode`）重写 §1，移除三前端表，修正过时的 `lang` / `%` 文字。
  - `docs/keywords.md` §7：移除 `--frontend`、`-a`/`--assemble`；记录 `--no-preprocess`、原生 `-D`/`-E` 以及更新后的 `-M`/`--emit-doc` 规则。
  - `docs/macro-system.md` §1：澄清 `%` 宏（`--syntax=nasm`）、MASM 宏（`--syntax=masm|asm86`）与卫生 `#` 展开（`--syntax=tatum`）。
  - `docs/high-level-design.md`、`docs/guide-user-manual.md`、`docs/requirements.md`、`docs/traceability.md`：替换 `--frontend` / `-a` 引用，并在用户手册中加入简洁的 `#macro` vs `%macro` vs MASM `MACRO` 对比表。
  - 把 `ADR-0006`、`ADR-0071`、`ADR-0072` 标记为被 `ADR-0260` `Superseded`。
- **测试**：
  - `tests/golden/run_case.cmake` 与 `tests/unit_tests.py`：
    - 把 `%` 预处理器测试注入的 `-E` 替换为 `--syntax=nasm -E`（MASM 预处理器用例用 `--syntax=masm -E`）。
    - 把 `--frontend=asm` / `-a` / `--assemble` 替换为 `--syntax=nasm`（或 `--syntax=masm`）。
    - 从原生 `tatum` 测试调用中移除 `--frontend=lang`（现在为默认）；`nasm`/`masm`/`asm86` 下预展开 `.pp` 汇编测试传 `--no-preprocess`。
  - 更新 `tests/test-cases.cmake` 并重新生成 `docs/test-cases.md`（`gen_test_docs.py --check`）。
  - 新增 CLI 与集成测试，覆盖：
    1. `--frontend=...`、`-a` 与 `--assemble` 以 `CL002` 失败（退出码 2）。
    2. `tatum --syntax=nasm` 无需额外标志即可展开 `%macro` / `%define` 并一步汇编。
    3. `tatum --syntax=masm` 与 `tatum --syntax=asm86` 运行 MASM 预处理器并一步汇编；IBM PC 5150 BIOS ROM 输出保持逐字节一致。
    4. `tatum -DDEBUG=1 -DFLAG main.ttm` 在原生 `tatum` 中把 `DEBUG`（`1`）与 `FLAG`（`1`）暴露为顶层 `#const`。
    5. `tatum -E main.ttm` 发射不含 `#` 指令的展开纯汇编文本。
    6. `tatum --syntax=nasm --no-preprocess` 汇编带 `%line` 标记的预展开 `.pp` 输入；`tatum --no-preprocess`（默认 `tatum`）以 `CL007` 失败。
    7. `--syntax=nasm|masm|asm86` 下的 `#macro` 不作为 tatum 指令执行；`--syntax=tatum` 下的 `%macro` 报告 `AS165` 并给出可操作的引导。

## 3. 替代方案与拒绝理由

| 选项 | 拒绝理由 |
| --- | --- |
| 把 `--frontend` 与 `-a`/`--assemble` 保留为弃用别名 | 保留令人困惑的心智模型，在 `cli_run.c` 中重复选项校验分支，并让 `lang`/`asm` 继续活在代码与帮助文本里。由于 tatum 仍是预发布（`0.1.0`，无公开标签），现在干净地切断比长期背负 CLI 债务更便宜。 |
| 把 `--syntax` 改名为 `--dialect` | 虽然 `dialect` 稍更准确，但 `--syntax` 已在文档、测试与用户记忆中确立；保留 `--syntax` 避免了不必要的翻动，同时仍消除了双轴冲突。 |
| 在 `lang_parser` 之前再建一个独立的卫生文本预处理器 | 重复了 `lang_exec` 已实现的词法、作用域、模块闭包与源映射，制造出第三套宏系统。加强 `#` 展开（从 `-D` 与 `-E` 开始，以及按 ADR-0244 未来的 `#ident`）用一套原生宏系统即可干净地达成卫生性。 |
| 把 `%macro` 与 `#macro` 合并为一套宏语言 | `%macro` 必须保留 NASM 3.02 的令牌拼接、惰性展开与无作用域文本语义，以实现逐字节兼容；`#macro` 提供词法作用域的 AST 元编程与模块导入。合并二者会两败俱伤。 |
| 把 `asm86` 排除在 MASM 预处理之外 | 让 `asm86` 成为唯一没有 `-E`/`-M`/`--no-preprocess` 对称性的方言，尽管它已共享 MASM 词法器/表达式/段核心（ADR-0217）且面向 IBM PC BIOS 源。 |
| 按文件扩展名（`.ttm` vs `.asm`）自动选择 `--syntax` | 被 ADR-0259 否决：隐式魔法覆盖显式意图，并破坏 stdin（`-`）与非标准扩展名。显式 `--syntax` 加上对 `.ttm` 不匹配的 `CL025` 警告更清晰。 |

## 4. 影响

### 正面

- **单一对称的心智模型**：用户选择一个 `--syntax` 方言（`tatum`、`nasm`、`masm` 或 `asm86`）；每个方言恰好有一套宏/展开系统，且都支持 `-E` 与 `-M`。
- **不再有 `-a` 陷阱**：`tatum --syntax=nasm a.asm`、`tatum --syntax=masm a.asm` 与 `tatum --syntax=asm86 a.asm` 开箱即用。
- **原生 `tatum` 自足**：`-D` 构建标志与 `-E` 展开检视无需回退到 `%` 预处理器即可原生工作。
- **从 CLI、公开 C API、诊断与用户文档中退役了别扭的 `lang` 名字**。
- **库与 CLI 默认值一致**：零初始化的 `TatumOptions` 汇编原生 tatum 源，正如 `tatum file.ttm`。

### 负面 / 迁移成本

- **破坏性的 CLI 与 C API 变更**：使用 `--frontend`、`-a`/`--assemble`，或未带 `--syntax=nasm` 就 `tatum -E` 处理 NASM `%` 宏的既有调用必须更新：

| 旧命令 | 新命令 |
| --- | --- |
| `tatum a.ttm` / `tatum --frontend=lang a.ttm` | `tatum a.ttm` |
| `tatum -a --syntax=nasm a.asm` | `tatum --syntax=nasm a.asm` |
| `tatum -a --syntax=masm a.asm` | `tatum --syntax=masm a.asm` |
| `tatum --syntax=asm86 pcbios.asm` | `tatum --syntax=asm86 pcbios.asm`（现在也支持 MASM 宏/`-E`/`-M`） |
| `tatum -E a.asm`（NASM `%` 预处理器） | `tatum --syntax=nasm -E a.asm` |
| `tatum --emit-asm a.ttm` | `tatum -E a.ttm`（或 `--emit-asm` 做归一化 IR 转储） |
| `tatum --syntax=nasm --frontend=lang a.pp` | `tatum --syntax=nasm --no-preprocess a.pp` |
| `tatum -M a.asm`（NASM `%include`） | `tatum --syntax=nasm -M a.asm` |
| `tatum -M a.ttm`（tatum `#include`/`#import`） | `tatum -M a.ttm` |

- **一次性测试迁移**：`tests/golden/run_case.cmake`、`tests/unit_tests.py` 与 `tests/test-cases.cmake` 中约 170 处测试调用需要机械更新。

## 5. 复审触发条件

满足以下任一条件时重新评估本决策：

- 原生 `tatum` 需要卫生标识符合成（`#ident(...)`）或编译期字符串运算 —— 在专门的后续 ADR 中处理（重开 ADR-0244 附录 A），而不改变此处确立的 CLI 契约。
- 未来某次大重构决定为代码级一致性重命名内部 `src/lang_*.c` 文件。
- `--emit-asm` 变得与 `tatum -E` 完全冗余，可在后续版本退役。

## 6. 依据与实现清单

已对照 HEAD 核实代码与测试触点：

1. **公开 API**：`include/tatum/tatum.h`（`TATUM_FRONTEND_*` → `TATUM_MODE_*`，`TatumOptions.frontend` → `TatumOptions.mode`）。
2. **CLI 解析与分发**：`src/cli_args.c`（移除 `--frontend`、`-a`、`--assemble`；增加 `--no-preprocess`；更新 `usage()`）、`src/cli_internal.h`、`src/cli_run.c`（按 D2–D6 重写归一化/校验）。
3. **核心分发与方言隔离**：
   - `src/preproc.c`：按 `opt->mode` 与 `opt->syntax` 分发；为 `TATUM_SYNTAX_MASM` 与 `TATUM_SYNTAX_ASM86` 都启用 `pp_set_masm`。
   - `src/lang_exec.c` / `src/lang_run.c`：在原生 `tatum` 中把 `opt->defines` 注入为顶层 `#const` 绑定；把 `TATUM_SYNTAX_TATUM` 下的 `TATUM_MODE_PREPROCESS` 接为发射展开汇编文本。
   - `src/lang_lexer.c` / `src/lang_run.c` / `src/lang_exec.c`：当 `syntax != TATUM_SYNTAX_TATUM` 时禁用 `#` 元指令。
   - `src/lang_asm_directive.c`：更新 `AS165` 文案，指向 `#` 指令或 `--syntax=nasm`。
4. **测试**：`tests/golden/run_case.cmake`、`tests/unit_tests.py`、`tests/test-cases.cmake`（+ 重新生成的 `docs/test-cases.md`）、引用 `TATUM_FRONTEND_*` 或 `opt.frontend` 的 C 单元测试，外加 IBM PC 5150 BIOS 逐字节一致校验。
5. **文档**：`docs/design-frontends.md`、`docs/keywords.md`、`docs/macro-system.md`、`docs/high-level-design.md`、`docs/guide-user-manual.md`、`docs/requirements.md`、`docs/traceability.md`、`docs/adr/README.md`，以及 ADR-0006 / ADR-0071 / ADR-0072 上的取代头注。