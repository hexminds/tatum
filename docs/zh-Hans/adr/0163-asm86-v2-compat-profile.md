---
title: ASM86 V2.0 兼容档 --compat asm86-v2
adr_id: ADR-0163
version: 0.1
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-01
source_of_truth: true
---

# ADR-0163 ASM86 V2.0 兼容档 `--compat asm86-v2`

- **状态**：Accepted（2026-12-01 用户选定「新增 `--compat asm86-v2`」）
- **日期**：2026-12-01
- **影响范围**：`include/tatum/tatum.h`、`src/cli.c`、`src/lang_run.c`、
  `src/lang_asm.c`、`src/lang_asm.h`、`tests/unit/test_lang_asm.c`、
  `docs/syntax-v0.1.md`、`docs/keywords.md`、`docs/comparison/bios-5150-port-report.md`
- **相关**：ADR-0162（`--syntax asm86` / `--compat asm86` / ROM 映像）

## 1. 背景与问题

ADR-0162 的 `--compat asm86` 复刻 1981 年 ASM86 V1.0 的编码偏好，
使 `temp/BIOS/1981-04-24/PCBIOS.ASM` 与原 ROM 逐字节一致。

1982-10-27 的 `PCBIOSV3.ASM` 由 ASM86 **V2.0** 汇编，同一语句产生不同字节：

| 语句 | V1.0（1981 ROM） | V2.0（1982 ROM） |
| --- | --- | --- |
| `MOV PRINTER_BASE[SI],DX` | `89 94 08 00`（disp16） | `89 54 08`（disp8） |
| `MOV DX,PRINTER_BASE[SI]` | `8B 94 08 00` | `8B 54 08` |

源码文本完全相同（`PRINTER_BASE` 在 `DATA SEGMENT AT 40H` 内，
偏移 8）。V2.0 在符号值已知且落在有符号 8 位时把 16 位寻址的位移压成 disp8；
V1.0 对含符号的位移一律用 disp16。单一口径无法同时匹配两版。

## 2. 决策

新增兼容档 `TATUM_COMPAT_ASM86_V2 = 2`：

- CLI 取值 `asm86-v2`；必须与 `--syntax asm86` 同用（沿用 `CL006`）。
- `LangAsmOptions.compat_asm86` 由「布尔」
  改为「级别」：`0` = 无，`1` = V1.0，`2` = V2.0。
  既有判断按「非 0」保持不变，V2 专属行为按「>= 2」启用。
- V2 专属行为（首批）：16 位寻址、`bin` 输出、含符号位移且**值已知** 时，
  若落在有符号 8 位则选 `mod=01 + disp8`；值未知（前向符号）
  不参与压缩（该写法在当前 ASM86 解析里报 `AS012`，本档不涉及）。
- ADR-0162 已有的兼容行为（方向位、`81/83`、分支相位、前向 `OFFSET` 补 `nop`、
  `ORG` 空洞填 `--rom-fill`）在 `asm86-v2` 下全部沿用。

## 3. 被否决的方案

- **直接改 `asm86` 档**：1981 ROM 会新增 disp8 编码，破坏已验收的逐字节一致。
- **按源码内容嗅探版本**：两版源文本高度相似，没有可靠的版本声明可供判定。
- **新增独立方言 `--syntax asm86-v2`**：差异只在后端编码，
  不改词法/语法，放进 `--compat` 才与 ADR-0162 的正交拆分一致。

## 4. 后果

- 默认 `--compat none` 与 `--syntax nasm` 的字节不变。
- `--show-config`、`docs/keywords.md`、`docs/syntax-v0.1.md` 需同步新取值。
- 1982 ROM 的逐字节验收以本档为准；1981 仍以 `asm86` 档验收。
- 后续如发现更多 V2.0 专属差异，按同一级别追加，不另开档。
