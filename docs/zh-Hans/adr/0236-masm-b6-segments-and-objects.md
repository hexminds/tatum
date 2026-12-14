---
title: "MASM B6：段模型、启动伪指令与目标文件输出（L3）"
adr_id: ADR-0236
version: 0.1
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-15
source_of_truth: false
---

# ADR-0236 MASM B6：段模型、启动伪指令与目标文件输出（L3）

- **状态**：Accepted（2026-12-15 用户批准）
- **日期**：2026-12-15
- **范围**：`--syntax masm` 段模型（`.MODEL`、`GROUP`、`.STARTUP`、`.EXIT`、`.DOSSEG`、`.RADIX`）、
  符号声明（`PUBLIC`、`EXTERN`/`EXTRN`、`EXTERNDEF`、`END [entry]`）以及目标文件输出
  （`-f omf`、`-f win32`、`-f win64`）与 `tatum-link` 联调。
- **前序**：ADR-0217、ADR-0218、ADR-0223、ADR-0224、ADR-0225、ADR-0231（D2/D6）。

## 1. 背景

`ADR-0231` D2/D6 将 B6 留待独立 L3 ADR 决策（B1–B5 仅覆盖 `-f bin` 与 `.MODEL tiny|small`）。
真实 MASM 6.11 与 ML64 源码需要：
1. 完整 `.MODEL` 变体（`compact`、`medium`、`large`、`huge`、`flat`）与 `GROUP`/`DGROUP`。
2. 程序启动与基数伪指令（`.STARTUP`、`.EXIT`、`.DOSSEG`、`.RADIX`）。
3. 目标文件输出（`-f omf` 16/32 位、`-f win32`、`-f win64`），将 `PUBLIC`/`EXTERN`/`EXTERNDEF`
   接入目标文件符号表，并支持 `END [entry]` 与 `tatum-link` 链接。
4. 64 位目标模式（`-f win64`，ML64 语义）下，简化段（`.code`/`.data`/`.data?`/`.const`）
   无需 `.MODEL` 即可直接使用。

## 2. 决策

### D1 `.MODEL` 扩展与 64 位简化段

- `.MODEL` 接受 `tiny`、`small`、`compact`、`medium`、`large`、`huge`、`flat`（及可选调用约定/系统限定，如 `, C` / `, STDCALL`）。
- 在第一趟填充 `@CodeSize` 与 `@DataSize`。
- `.MODEL flat` 将默认模式切为 32 位（`bits 32`）。
- 在 64 位模式（`a->bits == 64` 或 `-f win64`）下，`.code`/`.data`/`.data?`/`.const` 无需 `.MODEL`，直接映射到 `.text`/`.data`/`.bss`/`.rdata`。

### D2 `GROUP` / `DGROUP`

- `name GROUP seg1, seg2, ...` 复用既有 `Asm.groups` 表与 OMF `GRPDEF` 生成器（ADR-0223/0224）。
- 在 `small|compact|medium|large|huge` 模型下，简化段自动登记进 `DGROUP`（`_DATA`、`CONST`、`_BSS`、`STACK`）。

### D3 `.STARTUP`、`.EXIT`、`.DOSSEG`、`.RADIX`

- `.STARTUP` 在 16 位 DOS 模型下定义入口标签并生成 `DS`/`SS` 初始化序列；`flat` 下仅定义入口。
- `.EXIT [code]` 在 16 位 DOS 模型下生成 `mov ah, 4Ch; int 21h`；`flat` 下生成 `ret`。
- `.DOSSEG` 标记 DOS 段序；`.RADIX n`（2..16）设置 MASM 无后缀数字字面量的默认进制。

### D4 目标文件输出与符号声明

- `--syntax masm` 开放 `-f omf`（16/32 位）、`-f win32` 与 `-f win64`（复用既有 OMF/COFF 写出器）。
- `PUBLIC`、`EXTERN`/`EXTRN`、`EXTERNDEF` 接入 `global_decls`/`extern_decls`；`END [entry]` 在 `-f omf` 下记录 `MODEND` 入口。

## 3. 被否决方案

| 方案 | 否决理由 |
| --- | --- |
| 为 MASM 单独写一套 OMF/COFF 写出器 | 与 ADR-0219/0224 重复，复用节表与符号表可保证一致 |
| 64 位 ML64 模式也强制要求 `.MODEL flat` | 真实 ML64 源码省略 `.MODEL` |

## 4. 影响与复审

- **正面**：补齐 `ADR-0231` B6，打通 16/32 位 MASM 与 64 位 ML64 目标文件输出与链接。
- **负面**：MASM 简化段与 OMF/COFF 节命名耦合度增加。
- **复审条件**：需要 OMF CodeView `/Zi` 调试信息、或 `HLL`（`.IF`/`.WHILE`）/ `OPTION` 开关时。
