---
title: "MASM 第四阶段：HLL 控制流、OPTION 开关与 ML64 SEH（L2）"
adr_id: ADR-0237
version: 0.1
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-15
source_of_truth: false
---

# ADR-0237 MASM 第四阶段：HLL 控制流、OPTION 开关与 ML64 SEH（L2）

- **状态**：Accepted（2026-12-15 用户批准）
- **日期**：2026-12-15
- **范围**：`--syntax masm` HLL 伪指令（`.IF`/`.ELSEIF`/`.ELSE`/`.ENDIF`、`.WHILE`/`.ENDW`、
  `.REPEAT`/`.UNTIL`/`.UNTILCXZ`、`.BREAK`/`.CONTINUE`）、`OPTION` 开关（`CASEMAP`、`DOTNAME`、
  `EXPR16`/`EXPR32`、`PROC`）以及 ML64 `PROC FRAME` / SEH 展开伪指令。
- **前序**：ADR-0231（D7）、ADR-0236。

## 1. 背景

`ADR-0231` D7 将 HLL 结构化控制流、`OPTION` 开关表与 ML64 SEH 留待后续复审；B1–B6 落地后，
本阶段补齐上述 MASM 6.11 / ML64 兼容能力。

## 2. 决策

### D1 HLL 结构化控制流

- 在汇编层新增 `src/lang_asm_masm_hll.c`，实现 `.IF`/`.ELSEIF`/`.ELSE`/`.ENDIF`、`.WHILE`/`.ENDW`、
  `.REPEAT`/`.UNTIL`/`.UNTILCXZ` 与 `.BREAK`/`.CONTINUE`（支持 `.IF cond` 后缀），复用
  `asm_encode_synthetic` 与唯一标号（`@@HLL_...`）参与两趟分支松弛。
- 支持条件：`==`、`!=`、`<`、`<=`、`>`、`>=`、`&`、`!`、`&&`、`||` 及 `ZERO?`/`CARRY?`/
  `SIGN?`/`OVERFLOW?`/`PARITY?` 标志谓词。

### D2 `OPTION` 开关

- 在 `src/lang_asm_directive.c` 实现 `OPTION`：
  - `CASEMAP:NONE | NOTPUBLIC | ALL`
  - `DOTNAME` / `NODOTNAME`
  - `EXPR16` / `EXPR32`
  - `PROC:PRIVATE | PUBLIC | EXPORT`

### D3 ML64 `PROC FRAME` 与 SEH

- 在 64 位 COFF（`-f win64`）模式下支持 `PROC FRAME` 及 `.ALLOCSTACK`、`.PUSHREG`、`.SAVEREG`、
  `.SETFRAME`、`.ENDPROLOG`，生成 `.pdata` 与 `.xdata` 展开表。

## 3. 被否决方案

| 方案 | 否决理由 |
| --- | --- |
| 在预处理器阶段展开 HLL 伪指令 | HLL 条件生成（`cmp`/`test` 宽度）依赖汇编期寄存器与类型宽度信息 |

## 4. 影响与复审

- **正面**：补齐 MASM 6.11 HLL/`OPTION` 与 ML64 SEH 兼容。
- **负面**：新增 HLL 栈与 `win64` `.pdata`/`.xdata` 生成逻辑。
- **复审条件**：需要自定义 `OPTION PROLOGUE:macro` / `EPILOGUE:macro` 钩子时。
