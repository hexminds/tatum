---
title: 新增 --syntax masm 独立 MASM 兼容方言（首批）
adr_id: ADR-0217
version: 0.2
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-10
source_of_truth: true
---

# ADR-0217 新增 `--syntax masm` 独立 MASM 兼容方言（首批）

- **状态**：Accepted（2026-12-10 用户要求「增加 `--syntax masm` 兼容实现」，
  并选定「独立扩展方言 / 基础兼容批 / 16/32/64 位」；同日确认按本 ADR 开工）
- **日期**：2026-12-10
- **影响范围**：`include/tatum/tatum.h`、`src/cli_args.c`、`src/cli_run.c`、
  `src/lang_run.c`、`src/lang_lexer.c`、`src/lang_parser.c`、
  `src/lang_asm.c`、`src/lang_asm_directive.c`、`src/lang_asm_data.c`、
  `src/lang_asm_symbol.c`、`src/lang_asm_eval.c`、
  `src/lang_asm_output.c`、`src/diag_codes.def`、`tests/unit/`、`docs/`
- **相关**：ADR-0162（`--syntax asm86` 先例与白名单）、
  ADR-0163（`--compat asm86-v2`）、ADR-0074（`--syntax nasm` 形态）、
  ADR-0002（首匹配与数据行序）、AGENTS.md §5（L2 需 ADR）

## 1. 背景与问题

`--syntax asm86` 是 ADR-0162 为 IBM 5150 BIOS 引入的**冻结子集**：
只实现 `PCBIOS.ASM` 用到的构造，并要求 `-f bin` 与 16 位。它不是通用 MASM 方言：

- 用户输入 `--syntax masm` 时，CLI 直接报 `CL001`
  （`expected 'tatum', 'nasm' or 'asm86'`）；
- `.MODEL`、宏、条件汇编、`INCLUDE`、`SEG`/`TYPE` 运算符、
  `n DUP(初值)`、`ALIGN`/`EVEN` 等常见 MASM 构造均不可用；
- 符号名大小写不敏感是 ADR-0162 D1 的承诺，
  但实现只在助记符/寄存器/ 伪指令层面使用 `strcasecmp`，标签与 `EQU` 仍是 `strcmp`。

用户已确认：新增**独立方言** `--syntax masm`，
首批只做「基础兼容批」，并支持 16/32/64 位；
不把 `asm86` 改名为 `masm`，也不在本批实现宏、条件汇编、`.MODEL` 与简化段。

## 2. 决策

### D1 新增第四个方言取值 `masm`

- `TATUM_SYNTAX_MASM = 3`，CLI 取值 `masm`；
  `--syntax <tatum|nasm|asm86|masm>`，默认仍是 `tatum`。
- `masm` 复用 `asm86` 的词法/表达式/操作数与绝对段语义内核，
  但两者是 **不同方言**：`asm86` 的行为（16 位、`-f bin`、白名单、诊断）保持不变。
- 内部标志分为两层：
  - `Asm.asm86`：方言族标记，`asm86` 与 `masm` 都为真，
    控制 `;` 注释、数字后缀、`OFFSET`/`NOT`、
    裸数据符号=内存、`SEGMENT AT` 等共享语义；
  - `Asm.masm`：扩展方言标记，只在 `--syntax masm` 时为真，
    控制本 ADR D3 的新增构造与 AS282 诊断。
- `--compat asm86|asm86-v2` 与 `--rom-size/--rom-fill/--rom-checksum`
  与 `masm` 正交：前者允许，后者要求 `masm + -f bin`。
- `masm` **本批仍只允许 `-f bin`**（`CL006`），
  与 `asm86` 相同；对象格式、`SEGMENT` 无 `AT` 的链接器模型留给后续批次。

### D2 位宽：16/32/64 位由格式与处理器伪指令共同决定

`masm` 不强制 16 位。取值规则：

| 场景 | 默认位宽 |
| --- | --- |
| `-f bin` | 16 |
| `-f elf32/win32/macho32` | 32（本批不允许，`CL006`） |
| `-f elf64/win64/macho64` | 64（本批不允许，`CL006`） |

首批允许的切换方式：

- `.8086` / `.186` / `.286`：切到 16 位，不产生字节；
- `.386` / `.486` / `.586` / `.686`：切到 32 位，不产生字节；
- `bits 16|32|64`：作为 Tatum 扩展继续可用，
  规则与默认方言的 `asm_bits()` 相同（格式要求优先，冲突报既有诊断）。

`asm86` 的「强制 16 位」不变；
`masm` 的默认 16 位只影响未写处理器伪指令的 `-f bin` 源。

### D3 首批新增构造（白名单）

在 `asm86` 白名单之上增加以下构造；
其余 MASM 构造报 `AS282`，带源位置，不静默：

| 类别 | 新增 | 语义 |
| --- | --- | --- |
| 符号 | 大小写不敏感 | 标签、`EQU`、段名按 ASCII 大小写折叠查找；仅大小写不同的重复定义报 `SY001`。`asm86` 同步修复（ADR-0162 D1 的承诺） |
| 声明 | `PUBLIC name[, …]`、`EXTRN/EXTERN name[:type][, …]` | `-f bin` 下接受、不产生字节；未知外部符号在被引用时仍按 `AS012` 报错 |
| 对齐 | `ALIGN n`、`EVEN` | 在当前段补到 `n` / 2 的边界；`n` 必须是正的 2 的幂；`-f bin` 的 masm 模式下补 `0x00` |
| 列表/标题 | `TITLE`、`SUBTITLE`、`PAGE`、`ECHO`、`NAME` | 接受、不产生字节 |
| 块注释 | `COMMENT <分隔符>` | 从该行起注释，直到某一行首个非空白字符再次为 `<分隔符>`；由词法层吞掉 |
| 数据 | `n DUP(初值)` | 初值可为 `?`、整数/字符串表达式或逗号列表；不支持嵌套 `DUP`（报 `AS282`） |
| 运算符 | `SEG`、`TYPE`、`LENGTH`、`SIZE` | `SEG sym` 仅对绝对段返回段落值；`TYPE` 返回数据元素宽度（1/2/4/8），代码标签 `NEAR`=0xFFFE、`FAR`=0xFFFD；`LENGTH` 返回首个初始化器的外层 `DUP` 计数（无 `DUP` 为 1）；`SIZE = TYPE × LENGTH` |
| 位置 | `$` | 当前段内偏移；沿用现有 `LANG_EXPR_CURRENT` 求值 |
| 结束 | `END [start]` | `start` 接受并忽略（`-f bin` 无入口点概念） |

`DUP(初值)`、`LENGTH`、`SIZE` 需要为数据标签记录「元素宽度 + 外层计数」；
沿用 `asm86_width` 表并新增长度表，不改变既有符号表布局。

### D4 本批不做（报 `AS282`）

- `MACRO/ENDM/LOCAL/REPT/IRP/IRPC/WHILE` 与 `IF/IFE/IFDEF/IFNDEF/IFB/
  IFNB/IFIDN/IFIDNI/ELSE/ELSEIF/ENDIF`；
- `INCLUDE`/`INCLUDELIB`；
- `.MODEL` 与 `.CODE/.DATA/.DATA?/.STACK/.CONST/.FARDATA` 简化段；
- `STRUCT/STRUC/UNION/RECORD/TYPEDEF/MASK/WIDTH`；
- `PROC` 形参、`LOCAL`、`USES`、`INVOKE`；
- `SEGMENT` 不带 `AT` 的链接器段属性、`GROUP`/`DGROUP`；
- 浮点字面量、嵌套 `DUP`、对非绝对符号使用 `SEG`。

这些构造一旦出现在 `masm` 源中，统一报
`AS282 unsupported MASM construct '<构造>' in the implemented subset`，
不落回通用 `AS121`/`PA006`。`asm86` 的诊断保持现状（本批不统一）。

### D5 诊断与契约

- 新增 `AS282`（error）：MASM 子集不支持的语句/修饰词；
  重生成 `src/diag_codes_table.h`、`docs/diagnostics.md` 与诊断覆盖率门禁。
- `--syntax` 取值、`--compat` 与 `--rom-*` 的组合规则属于 CLI 公开契约（INV-07）：
  同步 usage、帮助 Golden、`syntax-v0.1.md`、
  `keywords.md`、`guide-user-manual.md`。
- 默认方言与 `--syntax nasm` 的字节、符号值与诊断不变；
  `asm86` 只增加大小写不敏感查找（同拼写源产物零变化）。

## 3. 被否决的方案与理由

| 方案 | 否决理由 |
| --- | --- |
| A 把 `masm` 做成 `asm86` 的别名 | 用户明确选择「独立扩展方言」；别名无法承载 32/64 位与新增构造，也会让 `asm86` 的冻结验收失去边界 |
| B 改名替换 `asm86` | 破坏既有 CLI 契约、三份 5150 BIOS 验收命令与 ADR-0162/0163 |
| C 首批直接实现宏、条件汇编与 `.MODEL` | 等于重做一个 MASM 预处理器；范围与风险远超「基础兼容批」，应独立 ADR/任务卡 |
| D `masm` 继续强制 16 位 | 与用户选定的 16/32/64 位目标冲突；32 位 MASM 源只需 `.386` 即可 |
| E 用 `#include`/Tatum 宏语法翻译 MASM 宏 | 只覆盖个别写法，无法对 `MACRO/ENDM` 的局部标签与展开语义负责 |

## 4. 后果

**正面**

- `--syntax masm` 从「不存在」变为可用的独立方言，
  覆盖常见 16/32/64 位 MASM 语法骨架；`asm86` 的逐字节验收不受影响。
- 大小写不敏感补齐 ADR-0162 D1 的承诺，消除规范与实现的漂移。
- 新增构造集中在 `asm86_stmt` 的 `a->masm` 分支，默认/nasm 路径零改动。

**负面 / 风险**

- `masm` 仍不是完整 MASM：宏、条件汇编、
  `.MODEL` 与链接器模型缺失，必须明确标注「首批」。
- `SEG/TYPE/LENGTH/SIZE` 的语义按本 ADR 收窄（`SEG` 仅绝对段），
  与完整 MASM 有差异，需在 `syntax-v0.1.md` 写清。
- 大小写不敏感会改变 `asm86` 的重复定义判定；
  仅大小写不同的符号从「两个符号」变为「`SY001`」，属于有意的行为修正。
- 新增诊断码与帮助文本需要同步 Golden 与诊断覆盖率门禁。

## 5. 复审触发条件

- 出现需要 `masm` 宏/条件汇编/`.MODEL` 的真实源；
- 需要 `masm` 输出对象文件或链接器段属性；
- `asm86` 的三份 5150 BIOS 验收出现字节差；
- 本 ADR 的 `SEG/TYPE/LENGTH/SIZE` 语义与真实 MASM 源冲突。

## 6. 依据

- 用户 2026-12-10 的选择：独立扩展方言、基础兼容批、16/32/64 位。
- ADR-0162 §D1/D2（asm86 词法与白名单）、ADR-0163（`--compat` 正交）、
  ADR-0074（`--syntax` 形态）。
- `docs/comparison/masm-matching-model-2026-11.md`（MASM
  的尺寸门与运算符行为取证）。
- AGENTS.md §5 L2 与 INV-01/INV-07。
