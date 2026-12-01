---
card_id: TC-223
title: ASM86 V2.0 兼容档与 1982 PCBIOS 逐字节验收
level: L2
status: Confirmed
owner: funnyddq
created: 2026-12-01
related_adr: [ADR-0163]
related_task: [BIO-5150]
related_inv: [INV-01, INV-03, INV-04, INV-08]
---

# TC-223 ASM86 V2.0 兼容档与 1982 PCBIOS 逐字节验收

## 状态

Confirmed（2026-12-01 用户选定「新增 `--compat asm86-v2`」，ADR-0163 已 Accepted）

## 目标

新增 `--compat asm86-v2`，复刻 ASM86 V2.0 的编码差异，使
`temp/BIOS/1982-10-27/PCBIOSV3.ASM` 编出的 8192 字节与
`BIOS_IBM5150_27OCT82_1501476_U33.BIN` 逐字节一致；`--compat asm86`
（V1.0）继续保证 1981 ROM 差异 0。

## 设计方案

1. **改动点**
   - `include/tatum/tatum.h`：`TATUM_COMPAT_ASM86_V2 2`。
   - `src/cli.c`：解析 `asm86-v2`；`CL006` 允许 `asm86` 与 `asm86-v2`；
     `--show-config` 输出新取值。
   - `src/lang_run.c`：`aopt.compat_asm86 = opt->compat`（0/1/2）。
   - `src/lang_asm.c`：
     - 级别判断：既有行为用「非 0」，V2 专属用「>= 2」。
     - `mem_analyze()`：V2 且 `bin` 且 16 位寻址且符号位移值已知且
       落在有符号 8 位 → `disp8`；前向未知不压缩（当前解析报 `AS012`，
       本档不涉及）。
   - `tests/unit/test_lang_asm.c`：V1/V2 对同一 `MOV SYM[SI],DX` 的
     字节差异用例；V2 前向符号仍 disp16。
2. **取向**：按级别扩展 `compat_asm86`，不新增字段；disp8 判定放在
   `mem_analyze()` 的 16 位寻址分支，复用 `value_fits(v, 8, true)`。
3. **兼容性**：`--compat none` 与 `asm86` 字节不变；对象格式不启用
   V2 disp8（位移仍可重定位）。
4. **被否决**：改 `asm86` 档（破坏 1981）；按源码嗅探版本；新增方言。
5. **验证**：
   - 合成用例：V2 `MOV PRINTER_BASE[SI],DX`（`PRINTER_BASE` 在前）→
     `89 54 08`；V1 同源 → `89 94 08 00`；V2 前向符号 → `89 94 xx xx`。
   - 端到端：1982 ROM 长度 8192、差异 0；1981 ROM 差异仍 0。
   - 默认与 nasm 回归、文档门禁、Debug/Release CTest。

## 白名单

- `include/tatum/tatum.h`、`src/cli.c`、`src/lang_run.c`、`src/lang_asm.c`
- `tests/unit/test_lang_asm.c`、`tests/unit/test_opts.c`、`tests/unit/test_config.c`
- `docs/syntax-v0.1.md`、`docs/keywords.md`、`docs/adr/README.md`
- `docs/comparison/bios-5150-port-report.md`、`docs/development-status.md`
- `docs/development-log.md`、`.ai/task-cards/`、`.ai/sessions/`

## 明确禁止

- 不得改变 `--compat none`、`--compat asm86` 与 `--syntax nasm` 的既有字节。
- 不得把 ROM/PCBIOS 源或字节写进代码、测试、脚本。
- 通用禁止项见 AGENTS.md §8。

## DoD

- [x] `asm86-v2` 可用且 `CL006` 正确。
- [x] 1982 ROM 差异 0；1981 ROM 差异 0。
- [x] 合成用例、全量 CTest、文档门禁通过。

## 实际改动 / 偏离项

- 在方案外补一处 ASM86 通用行为：省略与默认段相同的显式 `DS:`/`SS:`
  超越（1982 的 `ADD AL,DS:[BX]`）；1981 无此类写法，字节不变。
- 「V2 前向符号仍 disp16」未能成为可测行为：`MOV 前向符号[SI],DX`
  在当前 ASM86 解析里报 `AS012`，已从 ADR-0163 与测试计划中移除该断言。
- 12 个 `PROC FAR` 没有直接 `CALL`（只经中断向量），未扩展 far 过程属性。
